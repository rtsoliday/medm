#include "message_log.h"

#include <cstdio>
#include <deque>
#include <mutex>

#include <QByteArray>
#include <QLocale>
#include <QMetaObject>
#include <QObject>

#include "qtedm_logging.h"

namespace {

/* Everything the log owns. It is created on first use and never destroyed,
 * so that a message posted while the process is shutting down still finds
 * it. */
struct Store
{
  std::mutex mutex;
  std::deque<MessageLog::Entry> entries;
  quint64 lastSequence = 0;
  quint64 dropped = 0;
  /* The newest entry dropped to stay within the limit, and the newest
   * entry removed by clear(). */
  quint64 lastDroppedSequence = 0;
  quint64 clearedThrough = 0;

  /* Lives on the listener's thread. Queued calls are delivered through
   * it. */
  QObject *notifier = nullptr;
  std::function<void()> callback;
  /* A queued call has been posted and has not run yet. */
  bool notifyPending = false;
};

Store &store()
{
  static Store *instance = new Store;
  return *instance;
}

QtMessageHandler gPreviousHandler = nullptr;

void runListener()
{
  Store &s = store();
  std::function<void()> callback;
  {
    std::lock_guard<std::mutex> lock(s.mutex);
    s.notifyPending = false;
    callback = s.callback;
  }
  /* Called without the lock: the listener reads the log, and anything it
   * does may post a message of its own. */
  if (callback) {
    callback();
  }
}

void qtMessageHandler(QtMsgType type, const QMessageLogContext &context,
    const QString &message)
{
  /* A message produced while this handler is already running on this
   * thread is only passed on, so the log can never feed itself. */
  static thread_local bool active = false;
  const bool fromQtItself = context.category
      && qstrncmp(context.category, "qt.", 3) == 0;
  if (!active && !fromQtItself) {
    active = true;
    const bool forOperator = context.category
        && qstrcmp(context.category, qtedmOperatorLog().categoryName()) == 0;
    if (type == QtWarningMsg) {
      MessageLog::append(forOperator ? MessageLog::Priority::kImportant
                                     : MessageLog::Priority::kNormal,
          message);
    } else if (type == QtCriticalMsg) {
      MessageLog::append(MessageLog::Priority::kImportant, message);
    }
    active = false;
  }

  if (gPreviousHandler) {
    gPreviousHandler(type, context, message);
  } else {
    const QByteArray formatted =
        qFormatLogMessage(type, context, message).toLocal8Bit();
    std::fprintf(stderr, "%s\n", formatted.constData());
    std::fflush(stderr);
  }
}

}  // namespace

namespace MessageLog {

void append(Priority priority, const QString &text)
{
  /* Nothing below is expected to produce a message, but if something did
   * while the log is locked, adding it would wait on this thread's own
   * lock for ever. Such a message is left out. */
  static thread_local bool appending = false;
  if (appending) {
    return;
  }
  struct Guard
  {
    Guard() { appending = true; }
    ~Guard() { appending = false; }
  } guard;

  Entry entry;
  entry.time = QDateTime::currentDateTime();
  entry.priority = priority;
  entry.text = text;

  Store &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  entry.sequence = ++s.lastSequence;
  s.entries.push_back(std::move(entry));
  while (s.entries.size() > static_cast<size_t>(kMaxEntries)) {
    s.lastDroppedSequence = s.entries.front().sequence;
    s.entries.pop_front();
    ++s.dropped;
  }
  if (s.notifier && !s.notifyPending) {
    s.notifyPending = true;
    QMetaObject::invokeMethod(s.notifier, &runListener,
        Qt::QueuedConnection);
  }
}

void post(Priority priority, const QString &text)
{
  append(priority, text);

  const QByteArray stamp =
      formatTime(QDateTime::currentDateTime()).toLocal8Bit();
  const QByteArray body = text.toLocal8Bit();
  std::fprintf(stderr, "\n%s\n%s\n", stamp.constData(), body.constData());
  std::fflush(stderr);
}

QVector<Entry> entriesAfter(quint64 afterSequence, quint64 *missed)
{
  QVector<Entry> result;
  Store &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  if (missed) {
    const quint64 from = qMax(afterSequence, s.clearedThrough);
    *missed = s.lastDroppedSequence > from
        ? s.lastDroppedSequence - from : 0;
  }
  for (const Entry &entry : s.entries) {
    if (entry.sequence > afterSequence) {
      result.append(entry);
    }
  }
  return result;
}

quint64 lastSequence()
{
  Store &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  return s.lastSequence;
}

quint64 droppedCount()
{
  Store &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  return s.dropped;
}

quint64 clear()
{
  Store &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  s.entries.clear();
  s.dropped = 0;
  s.clearedThrough = s.lastSequence;
  return s.lastSequence;
}

void setListener(std::function<void()> callback)
{
  /* Created before the lock is taken, and the old one deleted after it is
   * released, so no QObject work happens while the log is locked. */
  QObject *created = new QObject;
  QObject *old = nullptr;
  {
    Store &s = store();
    std::lock_guard<std::mutex> lock(s.mutex);
    old = s.notifier;
    s.notifier = created;
    s.callback = std::move(callback);
    s.notifyPending = false;
  }
  delete old;
}

void clearListener()
{
  QObject *old = nullptr;
  {
    Store &s = store();
    std::lock_guard<std::mutex> lock(s.mutex);
    old = s.notifier;
    s.notifier = nullptr;
    s.callback = nullptr;
    s.notifyPending = false;
  }
  /* Deleting the notifier discards any call still queued for it. */
  delete old;
}

void installQtMessageHandler()
{
  static bool installed = false;
  if (installed) {
    return;
  }
  installed = true;
  gPreviousHandler = qInstallMessageHandler(qtMessageHandler);
}

QString formatTime(const QDateTime &time)
{
  /* MEDM's STRFTIME_FORMAT is "%a %b %d %H:%M:%S %Z %Y". */
  const QLocale c = QLocale::c();
  return QStringLiteral("%1 %2 %3")
      .arg(c.toString(time, QStringLiteral("ddd MMM dd HH:mm:ss")),
          time.timeZoneAbbreviation(),
          c.toString(time, QStringLiteral("yyyy")));
}

}  // namespace MessageLog
