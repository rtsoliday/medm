/*
 * audit_logger.h
 *
 * Audit logging for control widget value changes in QtEDM.
 * Logs ca_put operations to files in ~/.medm directory.
 *
 * Logging is enabled by default and can be disabled via:
 *   - Command line option: -nolog
 *   - Environment variable: QTEDM_NOLOG=1
 */

#ifndef AUDIT_LOGGER_H
#define AUDIT_LOGGER_H

#include <QString>
#include <QIODevice>
#include <QMutex>
#include <QDateTime>
#include <QStringList>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

class AuditLogger
{
public:
  static AuditLogger &instance();

  /* Initialize the logger. Call once at startup after parsing command line. */
  void initialize(bool enabled);

  /* Check if logging is enabled */
  bool isEnabled() const { return enabled_; }

  /* Log a value write operation
   * @param pvName     The process variable name
   * @param value      The value written (as string representation)
   * @param widgetType The type of control widget (e.g., "TextEntry", "Slider")
   * @param displayFile The .adl file containing the widget (optional)
   */
  void logPut(const QString &pvName,
              const QString &value,
              const QString &widgetType,
              const QString &displayFile = QString());

  /* Convenience overloads for numeric types */
  void logPut(const QString &pvName,
              double value,
              const QString &widgetType,
              const QString &displayFile = QString());

  void logPut(const QString &pvName,
              int value,
              const QString &widgetType,
              const QString &displayFile = QString());

  /* Log a write rejected before transport dispatch. */
  void logBlockedPut(const QString &pvName,
                     const QString &value,
                     const QString &reason);

  /* Encode and decode the pipe-delimited audit record format. */
  static QString encodeLogField(const QString &value);
  static bool decodeLogRecord(const QString &line, QStringList *fields);

  /* Wait until every queued record has been written. Records are written
   * by a background thread, so a slow or hung log directory (an NFS home)
   * cannot stall the control that logged them. Returns false on timeout. */
  bool waitForWrites(int timeoutMs = 5000);

  /* Write what is queued and close the log file. */
  void shutdown();

private:
  friend class TestDiagnosticsTracking;

  AuditLogger();
  ~AuditLogger();

  /* Non-copyable */
  AuditLogger(const AuditLogger &) = delete;
  AuditLogger &operator=(const AuditLogger &) = delete;

  bool ensureLogFileOpen();
  bool writeLogText(const QString &text, const char *section);
  void enqueueRecord(QString record);
  void writerLoop();
  void stopWriter();
  QString getLogFilePath() const;
  QString getLogDirectory() const;
  QString getCurrentUser() const;

  std::atomic<bool> enabled_{true};
  std::atomic<bool> initialized_{false};
  std::unique_ptr<QIODevice> logFile_;
  /* Guards logFile_ and the file state; held by the writer during I/O. */
  QMutex mutex_;
  QString currentUser_;
  QDateTime sessionStart_;

  /* Records waiting for the writer thread. queueMutex_ is never held
   * during I/O, so logging never waits for the disk. */
  static constexpr std::size_t kMaximumQueuedRecords = 10000;
  std::mutex queueMutex_;
  std::condition_variable queueCondition_;
  std::condition_variable idleCondition_;
  std::deque<QString> queue_;
  std::thread writer_;
  bool writerBusy_ = false;
  bool stopWriter_ = false;
  quint64 droppedRecords_ = 0;
};

#endif /* AUDIT_LOGGER_H */
