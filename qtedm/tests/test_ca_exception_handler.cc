#include <QtTest/QtTest>

#include <cadef.h>

#include "ca_exception_handler.h"
#include "message_log.h"

namespace {

struct exception_handler_args makeArgs(long status, const char *context)
{
  struct exception_handler_args args;
  args.usr = nullptr;
  args.chid = nullptr;
  args.type = TYPENOTCONN;
  args.count = 0;
  args.addr = nullptr;
  args.stat = status;
  args.op = CA_OP_OTHER;
  args.ctx = context;
  args.pFile = "../cac.cpp";
  args.lineNo = 1238;
  return args;
}

}  // namespace

class TestCaExceptionHandler : public QObject
{
  Q_OBJECT

private slots:
  void limiterReportsUpToTheLimitThenAnnouncesOnce();
  void limiterResumesInTheNextWindowAndCountsWhatItDropped();
  void describeWithoutChannelGivesStatusContextAndSource();
  void describeGivesRequestedTypeWhenThereIsOne();
  void handlerReturnsFromAnErrorLevelException();
  void handlerStopsReportingAFloodButKeepsCounting();
  void serverIsReadFromTheContextOfAnUnmatchedError();
  void handlerPassesOnTheServerOfARefusedMonitor();
};

void TestCaExceptionHandler::limiterReportsUpToTheLimitThenAnnouncesOnce()
{
  CaExceptionRateLimiter limiter(3, 1000);
  for (int i = 0; i < 3; ++i) {
    const auto decision = limiter.next(100 + i);
    QVERIFY(decision.report);
    QVERIFY(!decision.announceLimit);
    QCOMPARE(decision.notShownBefore, quint64(0));
  }
  const auto fourth = limiter.next(200);
  QVERIFY(!fourth.report);
  QVERIFY(fourth.announceLimit);
  const auto fifth = limiter.next(300);
  QVERIFY(!fifth.report);
  QVERIFY(!fifth.announceLimit);
}

void TestCaExceptionHandler::
    limiterResumesInTheNextWindowAndCountsWhatItDropped()
{
  CaExceptionRateLimiter limiter(2, 1000);
  QVERIFY(limiter.next(0).report);
  QVERIFY(limiter.next(10).report);
  QVERIFY(!limiter.next(20).report);
  QVERIFY(!limiter.next(30).report);
  QVERIFY(!limiter.next(999).report);

  /* A new window starts 1000 ms after the first exception of the last one. */
  const auto resumed = limiter.next(1000);
  QVERIFY(resumed.report);
  QCOMPARE(resumed.notShownBefore, quint64(3));

  const auto next = limiter.next(1001);
  QVERIFY(next.report);
  QCOMPARE(next.notShownBefore, quint64(0));
}

void TestCaExceptionHandler::
    describeWithoutChannelGivesStatusContextAndSource()
{
  const struct exception_handler_args args =
      makeArgs(ECA_DISCONN, "ioc.example:5064");
  const QString text = CaExceptionHandler::describe(args);

  QVERIFY2(text.startsWith(
      QStringLiteral("QtEDM: Channel Access exception (Warning): ")),
      qPrintable(text));
  QVERIFY2(text.contains(QString::fromLocal8Bit(ca_message(ECA_DISCONN))),
      qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("\n  Context: ioc.example:5064")),
      qPrintable(text));
  QVERIFY2(text.contains(QStringLiteral("\n  Source: ../cac.cpp line 1238")),
      qPrintable(text));
  /* No channel and no request came with this exception. */
  QVERIFY2(!text.contains(QStringLiteral("Channel:")), qPrintable(text));
  QVERIFY2(!text.contains(QStringLiteral("Requested type")),
      qPrintable(text));
}

void TestCaExceptionHandler::describeGivesRequestedTypeWhenThereIsOne()
{
  struct exception_handler_args args = makeArgs(ECA_BADTYPE, nullptr);
  args.type = DBR_TIME_DOUBLE;
  args.count = 3;
  args.pFile = nullptr;
  const QString text = CaExceptionHandler::describe(args);

  QVERIFY2(text.startsWith(
      QStringLiteral("QtEDM: Channel Access exception (Error): ")),
      qPrintable(text));
  QVERIFY2(text.contains(
      QStringLiteral("\n  Requested type: DBR_TIME_DOUBLE, count 3")),
      qPrintable(text));
  QVERIFY2(!text.contains(QStringLiteral("Context:")), qPrintable(text));
  QVERIFY2(!text.contains(QStringLiteral("Source:")), qPrintable(text));
}

void TestCaExceptionHandler::handlerReturnsFromAnErrorLevelException()
{
  /* The CA library's own handler calls abort() for these two. Reaching the
   * checks below at all is the point of the test. */
  const quint64 logBefore = MessageLog::lastSequence();
  const quint64 before = CaExceptionHandler::exceptionCount();

  CaExceptionHandler::handle(makeArgs(ECA_INTERNAL, "Bad Resource ID"));
  CaExceptionHandler::handle(makeArgs(ECA_BADTYPE, "bad request type"));

  QCOMPARE(CaExceptionHandler::exceptionCount(), before + 2);

  /* Both are posted for the Message Window, as important messages, which
   * is what raises it. */
  const QVector<MessageLog::Entry> messages =
      MessageLog::entriesAfter(logBefore);
  QCOMPARE(messages.size(), 2);
  QVERIFY2(messages.at(0).text.contains(QStringLiteral("(Fatal)")),
      qPrintable(messages.at(0).text));
  QVERIFY2(messages.at(0).text.contains(QStringLiteral("Bad Resource ID")),
      qPrintable(messages.at(0).text));
  QVERIFY(messages.at(0).priority == MessageLog::Priority::kImportant);
  QVERIFY2(messages.at(1).text.contains(QStringLiteral("(Error)")),
      qPrintable(messages.at(1).text));
  QVERIFY(messages.at(1).priority == MessageLog::Priority::kImportant);
}

void TestCaExceptionHandler::handlerStopsReportingAFloodButKeepsCounting()
{
  const quint64 logBefore = MessageLog::lastSequence();
  const quint64 before = CaExceptionHandler::exceptionCount();

  /* Earlier tests in this process used part of the current window, so send
   * enough to pass the limit whatever was used. */
  const int sent = 3 * CaExceptionHandler::kMaxReportsPerWindow;
  for (int i = 0; i < sent; ++i) {
    CaExceptionHandler::handle(makeArgs(ECA_DISCONN, "ioc.example:5064"));
  }

  QCOMPARE(CaExceptionHandler::exceptionCount(), before + quint64(sent));

  const QVector<MessageLog::Entry> messages =
      MessageLog::entriesAfter(logBefore);
  int reports = 0;
  int notices = 0;
  for (const MessageLog::Entry &message : messages) {
    if (message.text.startsWith(
            QStringLiteral("QtEDM: Channel Access exception"))) {
      ++reports;
    } else if (message.text.contains(
                   QStringLiteral("further ones are counted"))) {
      ++notices;
    }
  }
  QVERIFY2(reports >= 1, "No exception was reported");
  QVERIFY2(reports <= CaExceptionHandler::kMaxReportsPerWindow,
      "More exceptions were reported than the limit allows");
  QCOMPARE(notices, 1);
  QCOMPARE(messages.size(), reports + notices);
}

void TestCaExceptionHandler::serverIsReadFromTheContextOfAnUnmatchedError()
{
  using CaExceptionHandler::serverFromContext;
  QCOMPARE(serverFromContext("host=ioc.example:5064 ctx=event add req"),
      QStringLiteral("ioc.example:5064"));
  QCOMPARE(serverFromContext("host=192.0.2.7:5064 ctx="),
      QStringLiteral("192.0.2.7:5064"));
  QVERIFY(serverFromContext("ioc.example:5064").isEmpty());
  QVERIFY(serverFromContext("host=ioc.example:5064").isEmpty());
  QVERIFY(serverFromContext("").isEmpty());
  QVERIFY(serverFromContext(nullptr).isEmpty());
}

void TestCaExceptionHandler::handlerPassesOnTheServerOfARefusedMonitor()
{
  static QStringList servers;
  servers.clear();
  CaExceptionHandler::setMonitorRefusedHook([](const QString &server) {
    servers.append(server);
  });
  CaExceptionHandler::handle(
      makeArgs(ECA_BADMONID, "host=a.example:5064 ctx=mask=8"));
  CaExceptionHandler::handle(
      makeArgs(ECA_BADMASK, "host=b.example:5064 ctx=mask=8"));
  /* Another error, and one that names no server, are not refusals. */
  CaExceptionHandler::handle(
      makeArgs(ECA_GETFAIL, "host=c.example:5064 ctx=read"));
  CaExceptionHandler::handle(makeArgs(ECA_BADMONID, "d.example:5064"));
  CaExceptionHandler::setMonitorRefusedHook(nullptr);
  CaExceptionHandler::handle(
      makeArgs(ECA_BADMONID, "host=e.example:5064 ctx=mask=8"));
  QCOMPARE(servers, QStringList({QStringLiteral("a.example:5064"),
      QStringLiteral("b.example:5064")}));
}

QTEST_APPLESS_MAIN(TestCaExceptionHandler)

#include "test_ca_exception_handler.moc"
