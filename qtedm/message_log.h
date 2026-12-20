#pragma once

#include <functional>

#include <QDateTime>
#include <QString>
#include <QVector>
#include <QtGlobal>

/* The messages shown in the QtEDM Message Window.
 *
 * MEDM posts its messages with medmPostMsg() and medmPrintf(), which append
 * to the text of the one Message Window and also print to stderr. This is
 * the QtEDM counterpart of the store behind that window. It is separate
 * from the window because messages arrive from any thread (Channel Access
 * calls back on its own threads) and from before the window exists. */
namespace MessageLog {

enum class Priority
{
  /* Shown in the window. */
  kNormal,
  /* Shown in the window, and raises it if the user has not turned that
   * off. This is MEDM's priority 1. */
  kImportant
};

struct Entry
{
  /* Counts up from 1 for the life of the process. Clearing the log does not
   * restart it. */
  quint64 sequence = 0;
  QDateTime time;
  Priority priority = Priority::kNormal;
  QString text;
};

/* The most entries kept. Older ones are dropped. */
constexpr int kMaxEntries = 2000;

/* Adds a message and prints it to stderr with its time, as medmPostMsg()
 * does. Safe to call from any thread. */
void post(Priority priority, const QString &text);

/* Adds a message without printing it. For text that reaches stderr some
 * other way. Safe to call from any thread. */
void append(Priority priority, const QString &text);

/* The retained entries whose sequence is greater than afterSequence, oldest
 * first. If missed is given, it receives the number of entries after
 * afterSequence that were dropped to stay within kMaxEntries, and so are
 * not in the result. Entries removed by clear() are not counted. */
QVector<Entry> entriesAfter(quint64 afterSequence,
    quint64 *missed = nullptr);

/* The sequence of the newest entry ever added, or 0. */
quint64 lastSequence();

/* The number of entries dropped to stay within kMaxEntries since the log
 * was last cleared. */
quint64 droppedCount();

/* Removes the retained entries. Returns the sequence of the newest entry
 * ever added, so a caller can tell which later entries are new. */
quint64 clear();

/* Asks for callback to be run on the calling thread, through its event
 * loop, after messages are added. Several messages may lead to one call.
 * Replaces any earlier listener. */
void setListener(std::function<void()> callback);

/* Stops the calls. Call it on the thread that called setListener(). */
void clearListener();

/* Copies Qt warnings and critical messages into the log, then hands every
 * message to the handler that was installed before, so stderr output is
 * unchanged. Warnings are kNormal and critical messages kImportant, and so
 * are warnings in the operator category of qtedm_logging.h.
 * Messages in Qt's own logging categories ("qt.*"), which describe the
 * toolkit and not the displays, go to stderr only. */
void installQtMessageHandler();

/* The time of an entry as MEDM writes it. */
QString formatTime(const QDateTime &time);

}  // namespace MessageLog
