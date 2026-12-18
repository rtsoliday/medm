/*
 * audit_logger.cc
 *
 * Audit logging for control widget value changes in QtEDM.
 * Logs ca_put operations to files in ~/.medm directory.
 */

#include "audit_logger.h"

#include <chrono>

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTextStream>
#include <QMutexLocker>

#ifdef Q_OS_UNIX
#include <pwd.h>
#include <unistd.h>
#endif

AuditLogger &AuditLogger::instance()
{
  static AuditLogger logger;
  return logger;
}

AuditLogger::AuditLogger()
  : enabled_(true)
  , initialized_(false)
  , sessionStart_(QDateTime::currentDateTime())
{
  currentUser_ = getCurrentUser();
}

AuditLogger::~AuditLogger()
{
  shutdown();
  stopWriter();
}

void AuditLogger::initialize(bool enabled)
{
  QMutexLocker lock(&mutex_);
  enabled_ = enabled;
  initialized_ = true;

  if (enabled_) {
    /* Pre-create the log directory if needed */
    QDir dir(getLogDirectory());
    if (!dir.exists()) {
      dir.mkpath(QStringLiteral("."));
    }
  }
}

void AuditLogger::shutdown()
{
  if (!waitForWrites()) {
    qWarning() << "AuditLogger: log directory did not accept queued records"
               << "within 5 s; closing without them.";
    return;
  }
  QMutexLocker lock(&mutex_);
  if (logFile_ && logFile_->isOpen()) {
    logFile_->close();
  }
  logFile_.reset();
}

bool AuditLogger::waitForWrites(int timeoutMs)
{
  std::unique_lock<std::mutex> lock(queueMutex_);
  return idleCondition_.wait_for(lock, std::chrono::milliseconds(timeoutMs),
      [this]() { return queue_.empty() && !writerBusy_; });
}

void AuditLogger::stopWriter()
{
  const bool drained = waitForWrites(2000);
  {
    std::lock_guard<std::mutex> lock(queueMutex_);
    stopWriter_ = true;
  }
  queueCondition_.notify_all();
  if (!writer_.joinable()) {
    return;
  }
  if (drained) {
    writer_.join();
  } else {
    /* A hung log directory must not hang the exit. */
    writer_.detach();
  }
}

void AuditLogger::enqueueRecord(QString record)
{
  {
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (stopWriter_) {
      return;
    }
    if (queue_.size() >= kMaximumQueuedRecords) {
      ++droppedRecords_;
      return;
    }
    if (droppedRecords_ > 0) {
      queue_.push_back(QStringLiteral(
          "# %1 records dropped: the log directory was too slow\n")
          .arg(droppedRecords_));
      droppedRecords_ = 0;
    }
    queue_.push_back(std::move(record));
    if (!writer_.joinable()) {
      writer_ = std::thread([this]() { writerLoop(); });
    }
  }
  queueCondition_.notify_one();
}

void AuditLogger::writerLoop()
{
  std::unique_lock<std::mutex> lock(queueMutex_);
  for (;;) {
    queueCondition_.wait(lock,
        [this]() { return stopWriter_ || !queue_.empty(); });
    if (queue_.empty()) {
      return;
    }
    /* Everything queued goes out in one write and one flush. */
    QString batch;
    while (!queue_.empty()) {
      batch += queue_.front();
      queue_.pop_front();
    }
    writerBusy_ = true;
    lock.unlock();
    {
      QMutexLocker fileLock(&mutex_);
      if (enabled_ && ensureLogFileOpen()) {
        writeLogText(batch, "record");
      }
    }
    lock.lock();
    writerBusy_ = false;
    if (queue_.empty()) {
      idleCondition_.notify_all();
    }
  }
}

QString AuditLogger::getLogDirectory() const
{
  const QString configured = qEnvironmentVariable("QTEDM_AUDIT_DIR").trimmed();
  if (!configured.isEmpty()) {
    return QDir(configured).absolutePath();
  }
  QString homeDir = QDir::homePath();
  return QDir(homeDir).filePath(QStringLiteral(".medm"));
}

QString AuditLogger::getLogFilePath() const
{
  QString dir = getLogDirectory();
  QString timestamp = sessionStart_.toString(QStringLiteral("yyyyMMdd_HHmmss"));
  /* Include PID to ensure unique filenames when multiple users run on
   * a shared group account simultaneously */
  qint64 pid = QCoreApplication::applicationPid();
  QString filename = QStringLiteral("audit_%1_%2.log").arg(timestamp).arg(pid);
  return QDir(dir).filePath(filename);
}

QString AuditLogger::getCurrentUser() const
{
#ifdef Q_OS_UNIX
  /* Try to get the real username */
  struct passwd *pw = getpwuid(getuid());
  if (pw && pw->pw_name) {
    return QString::fromLocal8Bit(pw->pw_name);
  }
#endif

  /* Fallback to environment variables */
  QString user = qEnvironmentVariable("USER");
  if (user.isEmpty()) {
    user = qEnvironmentVariable("USERNAME");
  }
  if (user.isEmpty()) {
    user = QStringLiteral("unknown");
  }
  return user;
}

bool AuditLogger::ensureLogFileOpen()
{
  if (logFile_ && logFile_->isOpen()) {
    return true;
  }

  QString logPath = getLogFilePath();
  QString logDir = getLogDirectory();

  /* Ensure directory exists */
  QDir dir(logDir);
  if (!dir.exists()) {
    if (!dir.mkpath(QStringLiteral("."))) {
      qWarning() << "AuditLogger: Failed to create directory" << logDir;
      return false;
    }
  }

  logFile_ = std::make_unique<QFile>(logPath);
  if (!logFile_->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
    qWarning() << "AuditLogger: Failed to open log file" << logPath
               << logFile_->errorString();
    logFile_.reset();
    return false;
  }

  /* Write header for new file */
  QString header;
  QTextStream stream(&header);
  stream << "# QtEDM Audit Log\n";
  stream << "# Session started: " << sessionStart_.toString(Qt::ISODate) << "\n";
  stream << "# User: " << currentUser_ << "\n";
  stream << "# Format: timestamp|user|widgetType|pvName|value|displayFile\n";
  stream << "#\n";
  stream.flush();
  return writeLogText(header, "header");
}

bool AuditLogger::writeLogText(const QString &text, const char *section)
{
  bool written = false;
  {
    QTextStream stream(logFile_.get());
    stream << text;
    stream.flush();
    written = stream.status() == QTextStream::Ok;
  }
  if (auto *file = qobject_cast<QFile *>(logFile_.get())) {
    const bool flushed = file->flush();
    written = written && flushed && file->error() == QFileDevice::NoError;
  }
  if (!written) {
    qWarning() << "AuditLogger: Failed to write" << section << "to"
               << getLogFilePath() << logFile_->errorString()
               << "Audit logging disabled for this session.";
    /* A short write may leave an incomplete record. Do not append another
     * record to it, or retry a failed device on every control operation. */
    logFile_->close();
    logFile_.reset();
    enabled_ = false;
  }
  return written;
}

void AuditLogger::logPut(const QString &pvName,
                         const QString &value,
                         const QString &widgetType,
                         const QString &displayFile)
{
  if (!enabled_ || !initialized_) {
    return;
  }

  QString timestamp = QDateTime::currentDateTime().toString(Qt::ISODate);
  QString display = displayFile.isEmpty() ? QStringLiteral("-") : displayFile;

  QString record;
  QTextStream stream(&record);
  stream << encodeLogField(timestamp) << "|"
         << encodeLogField(currentUser_) << "|"
         << encodeLogField(widgetType) << "|"
         << encodeLogField(pvName) << "|"
         << encodeLogField(value) << "|"
         << encodeLogField(display) << "\n";
  stream.flush();
  enqueueRecord(std::move(record));
}

QString AuditLogger::encodeLogField(const QString &value)
{
  QString encoded;
  encoded.reserve(value.size());
  for (QChar ch : value) {
    if (ch == QLatin1Char('\\')) {
      encoded.append(QStringLiteral("\\\\"));
    } else if (ch == QLatin1Char('|')) {
      encoded.append(QStringLiteral("\\|"));
    } else if (ch == QLatin1Char('\n')) {
      encoded.append(QStringLiteral("\\n"));
    } else if (ch == QLatin1Char('\r')) {
      encoded.append(QStringLiteral("\\r"));
    } else {
      encoded.append(ch);
    }
  }
  return encoded;
}

bool AuditLogger::decodeLogRecord(const QString &line, QStringList *fields)
{
  if (!fields) {
    return false;
  }

  fields->clear();
  QString field;
  bool escaped = false;
  for (QChar ch : line) {
    if (escaped) {
      const bool valueField = fields->size() == 4;
      if (valueField && ch == QLatin1Char('n')) {
        field.append(QLatin1Char('\n'));
      } else if (valueField && ch == QLatin1Char('r')) {
        field.append(QLatin1Char('\r'));
      } else if (ch == QLatin1Char('|') || ch == QLatin1Char('\\')) {
        field.append(ch);
      } else {
        field.append(QLatin1Char('\\'));
        field.append(ch);
      }
      escaped = false;
    } else if (ch == QLatin1Char('\\')) {
      escaped = true;
    } else if (ch == QLatin1Char('|')) {
      fields->append(field);
      field.clear();
    } else {
      field.append(ch);
    }
  }
  if (escaped) {
    field.append(QLatin1Char('\\'));
  }
  fields->append(field);

  if (fields->size() < 6) {
    fields->clear();
    return false;
  }
  if (fields->size() > 6) {
    const QString display = fields->mid(5).join(QLatin1Char('|'));
    *fields = fields->mid(0, 5);
    fields->append(display);
  }
  return true;
}

void AuditLogger::logPut(const QString &pvName,
                         double value,
                         const QString &widgetType,
                         const QString &displayFile)
{
  logPut(pvName, QString::number(value, 'g', 15), widgetType, displayFile);
}

void AuditLogger::logPut(const QString &pvName,
                         int value,
                         const QString &widgetType,
                         const QString &displayFile)
{
  logPut(pvName, QString::number(value), widgetType, displayFile);
}

void AuditLogger::logBlockedPut(const QString &pvName,
                                const QString &value,
                                const QString &reason)
{
  const QString blockedType = QStringLiteral("BLOCKED:%1").arg(reason);
  logPut(pvName, value, blockedType);
}
