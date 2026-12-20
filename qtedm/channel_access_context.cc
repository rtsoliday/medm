#include "channel_access_context.h"

#include <atomic>

#include <QCoreApplication>
#include <QSocketNotifier>
#include <QTimer>
#include <QDebug>

#include <cadef.h>

#include "ca_exception_handler.h"
#include "qtedm_logging.h"
#include "startup_timing.h"

namespace {
/* Timer interval for deferred operations. */
constexpr int kDeferredPollIntervalMs = 50;
std::atomic<ChannelAccessContext *> gChannelAccessContext{nullptr};

/* Track if we're currently inside pollOnce to prevent re-entrancy */
static bool inPollOnce = false;
}

ChannelAccessContext &ChannelAccessContext::instance()
{
  static ChannelAccessContext context;
  return context;
}

ChannelAccessContext *ChannelAccessContext::instanceIfExists()
{
  return gChannelAccessContext.load(std::memory_order_acquire);
}

ChannelAccessContext::ChannelAccessContext()
  : QObject(nullptr)
{
  gChannelAccessContext.store(this, std::memory_order_release);
  if (QCoreApplication *core = QCoreApplication::instance()) {
    connect(core, &QCoreApplication::aboutToQuit, this,
        &ChannelAccessContext::shutdown);
  }
}

ChannelAccessContext::~ChannelAccessContext()
{
  gChannelAccessContext.store(nullptr, std::memory_order_release);
  shutdown();
}

void ChannelAccessContext::ensureInitialized()
{
  if (initialized_) {
    return;
  }
  initialize();
}

bool ChannelAccessContext::isInitialized() const
{
  return initialized_;
}

void ChannelAccessContext::ensureInitializedForProtocol(PvProtocol protocol)
{
  if (protocol == PvProtocol::kCa) {
    ensureInitialized();
  }
}

bool ChannelAccessContext::isInitializedForProtocol(PvProtocol protocol) const
{
  if (protocol == PvProtocol::kCa) {
    return initialized_;
  }
  return true;
}

void ChannelAccessContext::initialize()
{
  if (shutdownComplete_) {
    return;
  }
  QTEDM_TIMING_MARK("Channel Access: Creating context with preemptive callbacks");
  /* Use preemptive callbacks so CA can process events on its own thread.
   * This means our CA callbacks will be invoked from a non-main thread,
   * so we must use thread-safe mechanisms (Qt signals/QueuedConnection)
   * to marshal data to the main Qt thread for UI updates. */
  int status = ca_context_create(ca_enable_preemptive_callback);
  if (status != ECA_NORMAL) {
    qCWarning(qtedmOperatorLog) << "Failed to initialize EPICS Channel Access context:" << ca_message(status);
    return;
  }

  initialized_ = true;

  /* Without a handler of our own, the CA library's default one calls abort()
   * on any exception that is not a warning, which would end every display
   * this process owns. Report exceptions and carry on, as MEDM does. */
  status = CaExceptionHandler::install();
  if (status != ECA_NORMAL) {
    qWarning() << "Failed to install the Channel Access exception handler:"
               << ca_message(status);
  }

  /* With preemptive callbacks, we don't need FD registration or polling.
   * CA will process events on its own thread and invoke our callbacks
   * asynchronously. We still set up a timer for deferred operations. */
  QTEDM_TIMING_MARK("Channel Access: Setting up deferred processing timer");
  
  /* Light-weight timer for deferred operations - no ca_poll needed */
  pollTimer_ = new QTimer(this);
  pollTimer_->setInterval(kDeferredPollIntervalMs);  /* 50ms for deferred processing */
  pollTimer_->setTimerType(Qt::CoarseTimer);
  QObject::connect(pollTimer_, &QTimer::timeout, this,
      &ChannelAccessContext::pollOnce);
  pollTimer_->start();
  QTEDM_TIMING_MARK("Channel Access: Initialization complete");
}

void ChannelAccessContext::pollOnce()
{
  if (shutdownComplete_ || !initialized_ || inPollOnce) {
    return;
  }
  inPollOnce = true;
  ++timerPollCount_;

  /* With preemptive callbacks, CA processes events on its own thread.
   * We only use this timer for deferred flush operations. 
   * Call ca_flush_io() to ensure any pending requests are sent. */
  ca_flush_io();
  inPollOnce = false;
}

void ChannelAccessContext::handleFdActivity(int fd)
{
  Q_UNUSED(fd);
  /* With preemptive callbacks, CA handles events on its own thread.
   * This function is kept for compatibility but does nothing. */
}

void ChannelAccessContext::maybeReportPollStats(const char *trigger)
{
  /* Only report when timing diagnostics are enabled */
  if (!StartupTiming::instance().isEnabled()) {
    return;
  }

  qint64 now = StartupTiming::instance().elapsedMs();
  /* Report every 500ms during startup */
  if (now - lastPollReportTime_ >= 500) {
    fprintf(stderr, "[TIMING] %8lld ms : ca_poll stats: timer=%d fd=%d (trigger=%s)\n",
        now, timerPollCount_, fdPollCount_, trigger);
    fflush(stderr);
    lastPollReportTime_ = now;
  }
}

void ChannelAccessContext::fdRegistrationCallback(void *user, int fd, int opened)
{
  auto *self = static_cast<ChannelAccessContext *>(user);
  if (!self || self->shutdownComplete_) {
    return;
  }

  /* Debug: report FD registration events */
  if (StartupTiming::instance().isEnabled()) {
    fprintf(stderr, "[TIMING] %8lld ms : CA FD %s: fd=%d\n",
        StartupTiming::instance().elapsedMs(),
        opened ? "opened" : "closed", fd);
    fflush(stderr);
  }

  if (opened) {
    /* New file descriptor opened - create a socket notifier for it */
    if (!self->socketNotifiers_.contains(fd)) {
      auto *notifier = new QSocketNotifier(fd, QSocketNotifier::Read, self);
      QObject::connect(notifier, &QSocketNotifier::activated, self,
          &ChannelAccessContext::handleFdActivity);
      self->socketNotifiers_.insert(fd, notifier);
    }
  } else {
    /* File descriptor closed - remove and delete the notifier */
    if (self->socketNotifiers_.contains(fd)) {
      auto *notifier = self->socketNotifiers_.take(fd);
      notifier->setEnabled(false);
      notifier->deleteLater();
    }
  }
}

void ChannelAccessContext::shutdown()
{
  if (shutdownComplete_) {
    return;
  }

  shutdownComplete_ = true;
  inPollOnce = false;

  for (auto *notifier : socketNotifiers_) {
    if (notifier) {
      notifier->setEnabled(false);
      delete notifier;
    }
  }
  socketNotifiers_.clear();

  if (pollTimer_) {
    pollTimer_->stop();
    delete pollTimer_;
    pollTimer_ = nullptr;
  }

  if (initialized_) {
    /* Unregister FD callback before destroying context. */
    ca_add_fd_registration(nullptr, nullptr);
    ca_context_destroy();
    initialized_ = false;
  }
}
