#include "ca_exception_handler.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>

#include <db_access.h>

#include "message_log.h"

namespace {

std::atomic<quint64> gExceptionCount{0};
std::atomic<CaExceptionHandler::WriteRejectedHook> gWriteRejectedHook{nullptr};
std::atomic<CaExceptionHandler::MonitorRefusedHook>
    gMonitorRefusedHook{nullptr};
std::mutex gLimiterMutex;

CaExceptionRateLimiter &limiter()
{
  static CaExceptionRateLimiter instance(
      CaExceptionHandler::kMaxReportsPerWindow,
      CaExceptionHandler::kWindowMs);
  return instance;
}

qint64 monotonicMs()
{
  using namespace std::chrono;
  return duration_cast<milliseconds>(
      steady_clock::now().time_since_epoch()).count();
}

const char *severityText(long status)
{
  switch (CA_EXTRACT_SEVERITY(status)) {
  case CA_K_SUCCESS:
    return "Success";
  case CA_K_INFO:
    return "Info";
  case CA_K_WARNING:
    return "Warning";
  case CA_K_ERROR:
    return "Error";
  case CA_K_SEVERE:
    return "Severe";
  case CA_K_FATAL:
    return "Fatal";
  default:
    return "Unknown";
  }
}

}  // namespace

CaExceptionRateLimiter::CaExceptionRateLimiter(int maxReportsPerWindow,
    qint64 windowMs)
  : maxReportsPerWindow_(maxReportsPerWindow)
  , windowMs_(windowMs)
{
}

CaExceptionRateLimiter::Decision CaExceptionRateLimiter::next(qint64 nowMs)
{
  if (!started_ || nowMs - windowStartMs_ >= windowMs_
      || nowMs < windowStartMs_) {
    started_ = true;
    windowStartMs_ = nowMs;
    countInWindow_ = 0;
  }

  Decision decision;
  ++countInWindow_;
  if (countInWindow_ <= maxReportsPerWindow_) {
    decision.report = true;
    decision.notShownBefore = notShown_;
    notShown_ = 0;
    return decision;
  }

  decision.announceLimit = (countInWindow_ == maxReportsPerWindow_ + 1);
  ++notShown_;
  return decision;
}

namespace CaExceptionHandler {

int install()
{
  return ca_add_exception_event(handle, nullptr);
}

quint64 exceptionCount()
{
  return gExceptionCount.load(std::memory_order_relaxed);
}

QString describe(const struct exception_handler_args &args)
{
  const char *message = ca_message(args.stat);
  QString text = QStringLiteral("QtEDM: Channel Access exception (%1): %2")
      .arg(QLatin1String(severityText(args.stat)),
          QString::fromLocal8Bit(message ? message : "Unavailable"));

  if (args.chid) {
    char host[256] = "";
    ca_get_host_name(args.chid, host, sizeof(host));
    const bool readable = ca_read_access(args.chid) != 0;
    const bool writable = ca_write_access(args.chid) != 0;
    const char *name = ca_name(args.chid);
    text += QStringLiteral("\n  Channel: %1")
        .arg(QString::fromLocal8Bit(name ? name : "Unavailable"));
    text += QStringLiteral("\n  Native type: %1, count %2")
        .arg(QLatin1String(dbf_type_to_text(ca_field_type(args.chid))))
        .arg(ca_element_count(args.chid));
    text += QStringLiteral("\n  Access: %1")
        .arg(readable ? (writable ? QStringLiteral("RW")
                                  : QStringLiteral("R"))
                      : (writable ? QStringLiteral("W")
                                  : QStringLiteral("None")));
    text += QStringLiteral("\n  Host: %1")
        .arg(QString::fromLocal8Bit(host[0] ? host : "Unavailable"));
  }
  if (args.ctx && args.ctx[0]) {
    text += QStringLiteral("\n  Context: %1")
        .arg(QString::fromLocal8Bit(args.ctx));
  }
  if (dbr_type_is_valid(args.type)) {
    text += QStringLiteral("\n  Requested type: %1, count %2")
        .arg(QLatin1String(dbr_type_to_text(args.type)))
        .arg(args.count);
  }
  if (args.pFile && args.pFile[0]) {
    text += QStringLiteral("\n  Source: %1 line %2")
        .arg(QString::fromLocal8Bit(args.pFile))
        .arg(args.lineNo);
  }
  return text;
}

void setWriteRejectedHook(WriteRejectedHook hook)
{
  gWriteRejectedHook.store(hook, std::memory_order_release);
}

bool isMonitorRefusal(long status)
{
  return status == ECA_BADMASK || status == ECA_BADMONID;
}

QString serverFromContext(const char *context)
{
  constexpr char kPrefix[] = "host=";
  constexpr size_t kPrefixLength = sizeof(kPrefix) - 1;
  if (!context || std::strncmp(context, kPrefix, kPrefixLength) != 0) {
    return QString();
  }
  const char *begin = context + kPrefixLength;
  const char *end = std::strstr(begin, " ctx=");
  if (!end) {
    return QString();
  }
  return QString::fromLatin1(begin, static_cast<int>(end - begin));
}

void setMonitorRefusedHook(MonitorRefusedHook hook)
{
  gMonitorRefusedHook.store(hook, std::memory_order_release);
}

void handle(struct exception_handler_args args)
{
  gExceptionCount.fetch_add(1, std::memory_order_relaxed);

  /* Not rate limited: a control left showing a value the server refused
   * misleads the operator however many exceptions came before. */
  if (args.op == CA_OP_PUT && args.chid) {
    if (const WriteRejectedHook hook
            = gWriteRejectedHook.load(std::memory_order_acquire)) {
      hook(args.chid);
    }
  }
  if (isMonitorRefusal(args.stat)) {
    const QString server = serverFromContext(args.ctx);
    const MonitorRefusedHook hook
        = gMonitorRefusedHook.load(std::memory_order_acquire);
    if (hook && !server.isEmpty()) {
      hook(server);
    }
  }

  CaExceptionRateLimiter::Decision decision;
  {
    std::lock_guard<std::mutex> lock(gLimiterMutex);
    decision = limiter().next(monotonicMs());
  }

  if (decision.report) {
    QString text = describe(args);
    if (decision.notShownBefore > 0) {
      text += QStringLiteral(
          "\n  (%1 earlier Channel Access exceptions were not shown)")
          .arg(decision.notShownBefore);
    }
    MessageLog::post(MessageLog::Priority::kImportant, text);
  } else if (decision.announceLimit) {
    MessageLog::post(MessageLog::Priority::kImportant, QStringLiteral(
        "QtEDM: more than %1 Channel Access exceptions in %2 seconds; "
        "further ones are counted but not shown until the rate drops")
        .arg(kMaxReportsPerWindow)
        .arg(kWindowMs / 1000));
  }
}

}  // namespace CaExceptionHandler
