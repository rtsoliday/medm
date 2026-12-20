#include "message_window.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QVBoxLayout>

#include "message_log.h"

namespace {

/* MEDM's text area is 80 columns by 10 rows. */
constexpr int kTextColumns = 80;
constexpr int kTextRows = 10;

/* The most lines the window keeps. The oldest are removed first. */
constexpr int kMaxTextLines = 20000;

}  // namespace

MessageWindow::MessageWindow(const QPalette &palette,
    const QFont &buttonFont, const QFont &textFont, QWidget *mainWindow)
  : QWidget(nullptr, Qt::Window)
  , mainWindow_(mainWindow)
{
  setWindowTitle(QStringLiteral("QtEDM Message Window"));
  setObjectName(QStringLiteral("messageWindow"));
  setPalette(palette);
  setAutoFillBackground(true);
  setFont(buttonFont);
  /* Closing the last display must still end QtEDM while this is open. */
  setAttribute(Qt::WA_QuitOnClose, false);
  setAttribute(Qt::WA_DeleteOnClose, false);

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(8);

  text_ = new QPlainTextEdit(this);
  text_->setObjectName(QStringLiteral("messageText"));
  text_->setReadOnly(true);
  text_->setFont(textFont);
  text_->setLineWrapMode(QPlainTextEdit::NoWrap);
  text_->setMaximumBlockCount(kMaxTextLines);
  const QFontMetrics metrics(textFont);
  text_->setMinimumSize(
      metrics.horizontalAdvance(QLatin1Char('M')) * kTextColumns / 2,
      metrics.lineSpacing() * 4);
  layout->addWidget(text_, 1);

  raiseCheckBox_ = new QCheckBox(QStringLiteral(
      "Raise Message Window When Important Message is Posted"), this);
  raiseCheckBox_->setObjectName(QStringLiteral("raiseMessageWindow"));
  raiseCheckBox_->setFont(buttonFont);
  raiseCheckBox_->setChecked(true);
  QObject::connect(raiseCheckBox_, &QCheckBox::toggled, this,
      [this](bool checked) {
        if (raiseChanged_) {
          raiseChanged_(checked);
        }
      });
  layout->addWidget(raiseCheckBox_);

  auto *buttonRow = new QHBoxLayout;
  buttonRow->setSpacing(8);

  auto *closeButton = new QPushButton(QStringLiteral("Close"), this);
  closeButton->setObjectName(QStringLiteral("messageCloseButton"));
  closeButton->setFont(buttonFont);
  QObject::connect(closeButton, &QPushButton::clicked, this,
      &MessageWindow::close);

  auto *clearButton = new QPushButton(QStringLiteral("Clear"), this);
  clearButton->setObjectName(QStringLiteral("messageClearButton"));
  clearButton->setFont(buttonFont);
  QObject::connect(clearButton, &QPushButton::clicked, this,
      &MessageWindow::clearMessages);

  auto *mainWindowButton =
      new QPushButton(QStringLiteral("Main Window"), this);
  mainWindowButton->setObjectName(QStringLiteral("messageMainWindowButton"));
  mainWindowButton->setFont(buttonFont);
  QObject::connect(mainWindowButton, &QPushButton::clicked, this,
      &MessageWindow::showMainWindow);

  auto *printButton = new QPushButton(QStringLiteral("Print"), this);
  printButton->setObjectName(QStringLiteral("messagePrintButton"));
  printButton->setFont(buttonFont);
  QObject::connect(printButton, &QPushButton::clicked, this,
      &MessageWindow::printMessages);

  buttonRow->addStretch();
  buttonRow->addWidget(closeButton);
  buttonRow->addWidget(clearButton);
  buttonRow->addWidget(mainWindowButton);
  buttonRow->addWidget(printButton);
  buttonRow->addStretch();
  layout->addLayout(buttonRow);

  const int frame = 2 * text_->frameWidth();
  resize(metrics.horizontalAdvance(QLatin1Char('M')) * kTextColumns
          + frame + 40,
      metrics.lineSpacing() * kTextRows + frame + 110);

  appendHeader(QStringLiteral("started"));
}

void MessageWindow::showAndRaise()
{
  setAttribute(Qt::WA_ShowWithoutActivating, false);
  if (isMinimized()) {
    showNormal();
  } else {
    show();
  }
  raise();
  activateWindow();
}

void MessageWindow::showWithoutActivating()
{
  setAttribute(Qt::WA_ShowWithoutActivating, true);
  if (isMinimized()) {
    showNormal();
  } else {
    show();
  }
  raise();
}

bool MessageWindow::syncFromLog()
{
  quint64 missed = 0;
  const QVector<MessageLog::Entry> entries =
      MessageLog::entriesAfter(lastShownSequence_, &missed);
  if (missed > 0) {
    /* More arrived between two calls than the log keeps. */
    text_->appendPlainText(QStringLiteral("\n(%1 messages were not kept)")
        .arg(missed));
    lastShownSequence_ += missed;
  }
  bool important = false;
  for (const MessageLog::Entry &entry : entries) {
    lastShownSequence_ = entry.sequence;
    if (entry.priority == MessageLog::Priority::kImportant) {
      important = true;
    }
    /* A blank line, the time, then the message, as medmPostMsg() writes
     * them. */
    text_->appendPlainText(QStringLiteral("\n%1\n%2")
        .arg(MessageLog::formatTime(entry.time), entry.text));
  }
  return important;
}

void MessageWindow::handleNewMessages()
{
  const bool important = syncFromLog();
  if (important && raiseOnImportant()) {
    showWithoutActivating();
  }
}

void MessageWindow::clearMessages()
{
  /* Messages posted before the Clear are not to come back. */
  lastShownSequence_ = MessageLog::clear();
  text_->clear();
  appendHeader(QStringLiteral("cleared"));
}

bool MessageWindow::raiseOnImportant() const
{
  return raiseCheckBox_->isChecked();
}

void MessageWindow::setRaiseOnImportant(bool enabled)
{
  raiseCheckBox_->setChecked(enabled);
}

void MessageWindow::setRaiseOnImportantChanged(
    std::function<void(bool)> callback)
{
  raiseChanged_ = std::move(callback);
}

QString MessageWindow::text() const
{
  return text_->toPlainText();
}

void MessageWindow::appendHeader(const QString &verb)
{
  text_->appendPlainText(QStringLiteral("Message Log %1 at %2\nQtEDM PID: %3")
      .arg(verb, MessageLog::formatTime(QDateTime::currentDateTime()))
      .arg(QCoreApplication::applicationPid()));
}

void MessageWindow::printMessages()
{
  QPrinter printer;
  printer.setDocName(windowTitle());
  QPrintDialog dialog(&printer, this);
  dialog.setWindowTitle(QStringLiteral("Print Messages"));
  if (dialog.exec() != QDialog::Accepted) {
    return;
  }
  text_->print(&printer);
}

void MessageWindow::showMainWindow()
{
  QWidget *mainWindow = mainWindow_.data();
  if (!mainWindow) {
    return;
  }
  if (mainWindow->isMinimized()) {
    mainWindow->showNormal();
  } else {
    mainWindow->show();
  }
  mainWindow->raise();
  mainWindow->activateWindow();
}
