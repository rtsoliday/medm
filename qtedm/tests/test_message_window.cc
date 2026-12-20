#include <QtTest/QtTest>

#include <thread>

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFontDatabase>
#include <QLoggingCategory>
#include <QMainWindow>
#include <QPushButton>
#include <QThread>

#include "message_log.h"
#include "qtedm_logging.h"
#include "message_window.h"

namespace {

using MessageLog::Priority;

QFont testFont()
{
  return QApplication::font();
}

}  // namespace

class TestMessageWindow : public QObject
{
  Q_OBJECT

private slots:
  void init();
  void cleanup();

  void logKeepsEntriesInOrder();
  void logDropsTheOldestBeyondItsLimit();
  void clearEmptiesTheLogButKeepsCounting();
  void timeIsWrittenAsMedmWritesIt();
  void qtWarningsAreCopiedIntoTheLog();
  void operatorWarningsAreImportant();
  void listenerRunsOnceOnItsOwnThreadForManyMessages();
  void listenerStopsWhenCleared();

  void windowStartsWithAHeaderAndShowsEarlierMessages();
  void windowAppendsOnlyNewMessages();
  void importantMessageRaisesTheWindow();
  void normalMessageDoesNotRaiseTheWindow();
  void importantMessageDoesNotRaiseWhenTurnedOff();
  void clearButtonEmptiesWindowAndLog();
  void checkBoxReportsChanges();
  void windowIsIndependentOfTheMainWindow();
  void mainWindowButtonShowsTheMainWindow();
  void windowReportsMessagesTheLogDidNotKeep();
};

void TestMessageWindow::init()
{
  MessageLog::clearListener();
  MessageLog::clear();
}

void TestMessageWindow::cleanup()
{
  MessageLog::clearListener();
}

void TestMessageWindow::logKeepsEntriesInOrder()
{
  const quint64 before = MessageLog::lastSequence();
  MessageLog::append(Priority::kNormal, QStringLiteral("first"));
  MessageLog::append(Priority::kImportant, QStringLiteral("second"));

  const QVector<MessageLog::Entry> entries = MessageLog::entriesAfter(before);
  QCOMPARE(entries.size(), 2);
  QCOMPARE(entries.at(0).sequence, before + 1);
  QCOMPARE(entries.at(0).text, QStringLiteral("first"));
  QVERIFY(entries.at(0).priority == Priority::kNormal);
  QVERIFY(entries.at(0).time.isValid());
  QCOMPARE(entries.at(1).sequence, before + 2);
  QCOMPARE(entries.at(1).text, QStringLiteral("second"));
  QVERIFY(entries.at(1).priority == Priority::kImportant);
  QCOMPARE(MessageLog::lastSequence(), before + 2);

  QCOMPARE(MessageLog::entriesAfter(before + 1).size(), 1);
  QCOMPARE(MessageLog::entriesAfter(before + 2).size(), 0);
}

void TestMessageWindow::logDropsTheOldestBeyondItsLimit()
{
  const quint64 before = MessageLog::lastSequence();
  const int extra = 7;
  for (int i = 0; i < MessageLog::kMaxEntries + extra; ++i) {
    MessageLog::append(Priority::kNormal, QString::number(i));
  }

  const QVector<MessageLog::Entry> entries = MessageLog::entriesAfter(0);
  QCOMPARE(entries.size(), MessageLog::kMaxEntries);
  QCOMPARE(MessageLog::droppedCount(), quint64(extra));
  QCOMPARE(entries.first().text, QString::number(extra));
  quint64 missed = 0;
  MessageLog::entriesAfter(before, &missed);
  QCOMPARE(missed, quint64(extra));
  /* A reader that had already seen some of the dropped ones missed fewer,
   * and one that starts after a clear() missed none of the cleared ones. */
  MessageLog::entriesAfter(before + 5, &missed);
  QCOMPARE(missed, quint64(extra - 5));
  MessageLog::entriesAfter(0, &missed);
  QCOMPARE(missed, quint64(extra));
  QCOMPARE(entries.first().sequence, before + quint64(extra) + 1);
  QCOMPARE(entries.last().text,
      QString::number(MessageLog::kMaxEntries + extra - 1));
}

void TestMessageWindow::clearEmptiesTheLogButKeepsCounting()
{
  MessageLog::append(Priority::kNormal, QStringLiteral("old"));
  const quint64 last = MessageLog::lastSequence();

  QCOMPARE(MessageLog::clear(), last);
  QCOMPARE(MessageLog::entriesAfter(0).size(), 0);
  QCOMPARE(MessageLog::droppedCount(), quint64(0));

  MessageLog::append(Priority::kNormal, QStringLiteral("new"));
  const QVector<MessageLog::Entry> entries = MessageLog::entriesAfter(0);
  QCOMPARE(entries.size(), 1);
  QCOMPARE(entries.first().sequence, last + 1);
}

void TestMessageWindow::timeIsWrittenAsMedmWritesIt()
{
  /* MEDM: "%a %b %d %H:%M:%S %Z %Y". 4 January 2027 is a Monday. */
  const QDateTime time(QDate(2027, 1, 4), QTime(9, 5, 3));
  const QString text = MessageLog::formatTime(time);
  QVERIFY2(text.startsWith(QStringLiteral("Mon Jan 04 09:05:03 ")),
      qPrintable(text));
  QVERIFY2(text.endsWith(QStringLiteral(" 2027")), qPrintable(text));
  QVERIFY2(text.contains(time.timeZoneAbbreviation()), qPrintable(text));
}

/* A warning in the operator category is one an operator has to see, so
 * it raises the window; any other warning is only listed. */
void TestMessageWindow::operatorWarningsAreImportant()
{
  MessageLog::installQtMessageHandler();
  const quint64 before = MessageLog::lastSequence();

  QTest::ignoreMessage(QtWarningMsg, "the valve did not open");
  qCWarning(qtedmOperatorLog, "the valve did not open");
  QTest::ignoreMessage(QtWarningMsg, "an ordinary warning");
  qWarning("an ordinary warning");

  const QVector<MessageLog::Entry> entries = MessageLog::entriesAfter(before);
  QCOMPARE(entries.size(), 2);
  QCOMPARE(entries.at(0).text, QStringLiteral("the valve did not open"));
  QVERIFY(entries.at(0).priority == Priority::kImportant);
  QVERIFY(entries.at(1).priority == Priority::kNormal);
}

void TestMessageWindow::qtWarningsAreCopiedIntoTheLog()
{
  MessageLog::installQtMessageHandler();
  const quint64 before = MessageLog::lastSequence();

  QTest::ignoreMessage(QtWarningMsg, "a warning for the window");
  qWarning("a warning for the window");
  QTest::ignoreMessage(QtCriticalMsg, "a critical message");
  qCritical("a critical message");
  qDebug("a debug message that stays out of the window");
  /* Qt's own complaints (fonts, platform plugins) are not for operators. */
  QLoggingCategory qtCategory("qt.qpa.fonts");
  QTest::ignoreMessage(QtWarningMsg, "a warning from Qt itself");
  qCWarning(qtCategory, "a warning from Qt itself");

  const QVector<MessageLog::Entry> entries = MessageLog::entriesAfter(before);
  QCOMPARE(entries.size(), 2);
  QCOMPARE(entries.at(0).text, QStringLiteral("a warning for the window"));
  QVERIFY(entries.at(0).priority == Priority::kNormal);
  QCOMPARE(entries.at(1).text, QStringLiteral("a critical message"));
  QVERIFY(entries.at(1).priority == Priority::kImportant);
}

void TestMessageWindow::listenerRunsOnceOnItsOwnThreadForManyMessages()
{
  int calls = 0;
  QThread *calledOn = nullptr;
  MessageLog::setListener([&]() {
    ++calls;
    calledOn = QThread::currentThread();
  });

  /* Channel Access posts from its own threads. */
  const quint64 before = MessageLog::lastSequence();
  std::thread poster([]() {
    for (int i = 0; i < 50; ++i) {
      MessageLog::append(Priority::kImportant, QString::number(i));
    }
  });
  poster.join();

  /* Nothing runs until this thread's event loop does. */
  QCOMPARE(calls, 0);
  QTRY_COMPARE(calls, 1);
  QCOMPARE(calledOn, QThread::currentThread());
  QCOMPARE(MessageLog::entriesAfter(before).size(), 50);

  /* A later message leads to a new call. */
  MessageLog::append(Priority::kNormal, QStringLiteral("later"));
  QTRY_COMPARE(calls, 2);
}

void TestMessageWindow::listenerStopsWhenCleared()
{
  int calls = 0;
  MessageLog::setListener([&]() { ++calls; });
  MessageLog::append(Priority::kNormal, QStringLiteral("queued"));
  MessageLog::clearListener();
  MessageLog::append(Priority::kNormal, QStringLiteral("unheard"));

  QCoreApplication::sendPostedEvents();
  QCoreApplication::processEvents();
  QCOMPARE(calls, 0);
}

void TestMessageWindow::windowStartsWithAHeaderAndShowsEarlierMessages()
{
  /* Messages from before the window existed, MEDM's "early messages". */
  MessageLog::append(Priority::kNormal, QStringLiteral("posted early"));

  MessageWindow window(QApplication::palette(), testFont(), testFont(),
      nullptr);
  QCOMPARE(window.windowTitle(), QStringLiteral("QtEDM Message Window"));
  QVERIFY2(window.text().startsWith(QStringLiteral("Message Log started at ")),
      qPrintable(window.text()));
  QVERIFY2(window.text().contains(QStringLiteral("\nQtEDM PID: %1")
      .arg(QCoreApplication::applicationPid())), qPrintable(window.text()));
  QVERIFY(!window.text().contains(QStringLiteral("posted early")));

  QVERIFY(!window.syncFromLog());
  const MessageLog::Entry entry = MessageLog::entriesAfter(0).first();
  QVERIFY2(window.text().endsWith(QStringLiteral("\n\n%1\nposted early")
      .arg(MessageLog::formatTime(entry.time))), qPrintable(window.text()));
  QVERIFY(!window.isVisible());
}

void TestMessageWindow::windowAppendsOnlyNewMessages()
{
  MessageWindow window(QApplication::palette(), testFont(), testFont(),
      nullptr);
  MessageLog::append(Priority::kNormal, QStringLiteral("message one"));
  window.syncFromLog();
  window.syncFromLog();
  MessageLog::append(Priority::kNormal, QStringLiteral("message two"));
  window.syncFromLog();

  QCOMPARE(window.text().count(QStringLiteral("message one")), 1);
  QCOMPARE(window.text().count(QStringLiteral("message two")), 1);
  QVERIFY(window.text().indexOf(QStringLiteral("message one"))
      < window.text().indexOf(QStringLiteral("message two")));
}

void TestMessageWindow::importantMessageRaisesTheWindow()
{
  MessageWindow window(QApplication::palette(), testFont(),
      QFontDatabase::systemFont(QFontDatabase::FixedFont), nullptr);
  MessageLog::setListener([&]() { window.handleNewMessages(); });
  QVERIFY(window.raiseOnImportant());
  QVERIFY(!window.isVisible());

  std::thread poster([]() {
    MessageLog::append(Priority::kImportant, QStringLiteral(
        "QtEDM: Channel Access exception (Warning): test\n"
        "  Context: ioc.example:5064\n"
        "  Source: ../cac.cpp line 1238"));
  });
  poster.join();

  QTRY_VERIFY(window.isVisible());
  QVERIFY(window.text().contains(
      QStringLiteral("QtEDM: Channel Access exception (Warning): test")));
  /* It must not take the keyboard from what the operator is typing into. */
  QVERIFY(window.testAttribute(Qt::WA_ShowWithoutActivating));

  /* Several more go into the same window. */
  window.close();
  for (int i = 0; i < 5; ++i) {
    MessageLog::append(Priority::kImportant,
        QStringLiteral("exception number %1").arg(i));
  }
  QTRY_VERIFY(window.isVisible());
  for (int i = 0; i < 5; ++i) {
    QCOMPARE(window.text().count(
        QStringLiteral("exception number %1").arg(i)), 1);
  }

  /* Optional rendered artifact for reviewing the window's appearance. */
  const QString artifactDir = qEnvironmentVariable("QTEDM_TEST_ARTIFACT_DIR");
  if (!artifactDir.isEmpty()) {
    QVERIFY(QDir().mkpath(artifactDir));
    QVERIFY(window.grab().save(QDir(artifactDir).filePath(
        QStringLiteral("message_window.png"))));
  }
}

void TestMessageWindow::normalMessageDoesNotRaiseTheWindow()
{
  MessageWindow window(QApplication::palette(), testFont(), testFont(),
      nullptr);
  MessageLog::setListener([&]() { window.handleNewMessages(); });

  MessageLog::append(Priority::kNormal, QStringLiteral("only a warning"));
  QTRY_VERIFY(window.text().contains(QStringLiteral("only a warning")));
  QVERIFY(!window.isVisible());
}

void TestMessageWindow::importantMessageDoesNotRaiseWhenTurnedOff()
{
  /* The -noMsg option and the check box. */
  MessageWindow window(QApplication::palette(), testFont(), testFont(),
      nullptr);
  window.setRaiseOnImportant(false);
  MessageLog::setListener([&]() { window.handleNewMessages(); });

  MessageLog::append(Priority::kImportant, QStringLiteral("kept quiet"));
  QTRY_VERIFY(window.text().contains(QStringLiteral("kept quiet")));
  QVERIFY(!window.isVisible());
}

void TestMessageWindow::clearButtonEmptiesWindowAndLog()
{
  MessageWindow window(QApplication::palette(), testFont(), testFont(),
      nullptr);
  MessageLog::append(Priority::kNormal, QStringLiteral("before the clear"));
  window.syncFromLog();

  auto *clearButton = window.findChild<QPushButton *>(
      QStringLiteral("messageClearButton"));
  QVERIFY(clearButton);
  /* Posted but not yet shown: Clear removes this one too. */
  MessageLog::append(Priority::kNormal, QStringLiteral("not yet shown"));
  QTest::mouseClick(clearButton, Qt::LeftButton);

  QVERIFY2(window.text().startsWith(QStringLiteral("Message Log cleared at ")),
      qPrintable(window.text()));
  QVERIFY(!window.text().contains(QStringLiteral("before the clear")));
  QCOMPARE(MessageLog::entriesAfter(0).size(), 0);

  MessageLog::append(Priority::kNormal, QStringLiteral("after the clear"));
  window.syncFromLog();
  QVERIFY(window.text().contains(QStringLiteral("after the clear")));
  QVERIFY(!window.text().contains(QStringLiteral("not yet shown")));
  QVERIFY(!window.text().contains(QStringLiteral("were not kept")));
}

void TestMessageWindow::checkBoxReportsChanges()
{
  MessageWindow window(QApplication::palette(), testFont(), testFont(),
      nullptr);
  int calls = 0;
  bool last = true;
  window.setRaiseOnImportantChanged([&](bool enabled) {
    ++calls;
    last = enabled;
  });

  auto *checkBox = window.findChild<QCheckBox *>(
      QStringLiteral("raiseMessageWindow"));
  QVERIFY(checkBox);
  QCOMPARE(checkBox->text(), QStringLiteral(
      "Raise Message Window When Important Message is Posted"));
  checkBox->click();
  QCOMPARE(calls, 1);
  QVERIFY(!last);
  QVERIFY(!window.raiseOnImportant());
}

void TestMessageWindow::windowIsIndependentOfTheMainWindow()
{
  QMainWindow mainWindow;
  MessageWindow window(QApplication::palette(), testFont(), testFont(),
      &mainWindow);
  /* Not a child: an iconified main window would take a dialog with it. */
  QVERIFY(window.isWindow());
  QVERIFY(!window.parentWidget());
  /* And it does not keep QtEDM running once the displays are closed. */
  QVERIFY(!window.testAttribute(Qt::WA_QuitOnClose));
}

void TestMessageWindow::mainWindowButtonShowsTheMainWindow()
{
  QMainWindow mainWindow;
  MessageWindow window(QApplication::palette(), testFont(), testFont(),
      &mainWindow);
  QVERIFY(!mainWindow.isVisible());

  auto *button = window.findChild<QPushButton *>(
      QStringLiteral("messageMainWindowButton"));
  QVERIFY(button);
  QTest::mouseClick(button, Qt::LeftButton);
  QVERIFY(mainWindow.isVisible());
}

void TestMessageWindow::windowReportsMessagesTheLogDidNotKeep()
{
  MessageWindow window(QApplication::palette(), testFont(), testFont(),
      nullptr);
  MessageLog::append(Priority::kNormal, QStringLiteral("seen"));
  window.syncFromLog();

  const int extra = 3;
  for (int i = 0; i < MessageLog::kMaxEntries + extra; ++i) {
    MessageLog::append(Priority::kNormal, QStringLiteral("flood"));
  }
  window.syncFromLog();
  QVERIFY2(window.text().contains(
      QStringLiteral("(%1 messages were not kept)").arg(extra)),
      "The gap in the log was not reported");
}

QTEST_MAIN(TestMessageWindow)

#include "test_message_window.moc"
