#include <QtTest/QtTest>

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <epicsVersion.h>

#include "command_line_options.h"

namespace {

class ScopedEnvVar
{
public:
  explicit ScopedEnvVar(const char *name)
    : name_(name)
    , hadValue_(qEnvironmentVariableIsSet(name))
    , value_(qgetenv(name))
  {
  }

  ~ScopedEnvVar()
  {
    if (hadValue_) {
      qputenv(name_, value_);
    } else {
      qunsetenv(name_);
    }
  }

private:
  const char *name_;
  bool hadValue_ = false;
  QByteArray value_;
};

}  // namespace

class TestCommandLine : public QObject
{
  Q_OBJECT

private slots:
  void parsesCommonOptions();
  void parsesObserveOnly();
  void parsesSession();
  void restoresSessionArgumentsTakenByQt();
  void usesEnvironmentOverrides();
  void resolvesDisplayFilesFromSearchPath();
  void parsesPlatformSpecificDisplaySearchPaths();
  void parsesMacrosAndGeometry();
  void requiredOptionValuesAreNotSwallowed();
  void parsesTestAutomationOptions();
  void parsesRemoteDisplayOption();
  void recognizesNetworkedDisplayNames();
  void versionReportsBuildEpicsBase();
};

void TestCommandLine::parsesCommonOptions()
{
  const CommandLineOptions options = parseCommandLine(QStringList{
      QStringLiteral("/tmp/qtedm"),
      QStringLiteral("-x"),
      QStringLiteral("-displayFont"),
      QStringLiteral("scalable"),
      QStringLiteral("-macro"),
      QStringLiteral("A=1,B=two"),
      QStringLiteral("demo.adl"),
  });

  QVERIFY(options.startInExecuteMode);
  QCOMPARE(programName(QStringList{QStringLiteral("/tmp/qtedm")}),
      QStringLiteral("qtedm"));
  QCOMPARE(options.displayFont, QStringLiteral("scalable"));
  QCOMPARE(options.displayFiles, QStringList{QStringLiteral("demo.adl")});
  QCOMPARE(options.macroString, QStringLiteral("A=1,B=two"));
}

void TestCommandLine::parsesObserveOnly()
{
  const CommandLineOptions options = parseCommandLine(QStringList{
      QStringLiteral("qtedm"),
      QStringLiteral("--read-only"),
      QStringLiteral("demo.adl"),
  });

  QVERIFY(options.observeOnly);
  QVERIFY(options.startInExecuteMode);
  QCOMPARE(options.displayFiles, QStringList{QStringLiteral("demo.adl")});
}

void TestCommandLine::parsesSession()
{
  const CommandLineOptions options = parseCommandLine(QStringList{
      QStringLiteral("qtedm"),
      QStringLiteral("--session"),
      QStringLiteral("operator-layout"),
  });

  QCOMPARE(options.sessionName, QStringLiteral("operator-layout"));
  QVERIFY(options.startInExecuteMode);

  const CommandLineOptions missing = parseCommandLine(QStringList{
      QStringLiteral("qtedm"),
      QStringLiteral("--session"),
  });
  QCOMPARE(missing.invalidOption, QStringLiteral("--session"));

  const CommandLineOptions optionAsName = parseCommandLine(QStringList{
      QStringLiteral("qtedm"),
      QStringLiteral("--session"),
      QStringLiteral("--read-only"),
  });
  QCOMPARE(optionAsName.invalidOption, QStringLiteral("--session"));
}

void TestCommandLine::restoresSessionArgumentsTakenByQt()
{
  /* QApplication removes --session and the argument after it. */
  const char *argv[] = {"qtedm", "-x", "--session", "Tomography_1",
      "a.adl", "-dg"};
  const QStringList sessionArgs = sessionArguments(6, argv);
  QCOMPARE(sessionArgs, QStringList({QStringLiteral("--session"),
      QStringLiteral("Tomography_1")}));
  const QStringList left{QStringLiteral("qtedm"), QStringLiteral("-x"),
      QStringLiteral("a.adl"), QStringLiteral("-dg")};
  const CommandLineOptions options =
      parseCommandLine(restoreSessionArguments(left, sessionArgs));
  QCOMPARE(options.sessionName, QStringLiteral("Tomography_1"));
  QVERIFY(options.startInExecuteMode);
  QCOMPARE(options.displayFiles, QStringList{QStringLiteral("a.adl")});
  /* They do not become the value of the option that lacks one. */
  QCOMPARE(options.invalidOption, QStringLiteral("-dg"));

  /* An option taken as the name is reported, not lost. */
  const char *optionAsName[] = {"qtedm", "--session", "--read-only"};
  QCOMPARE(parseCommandLine(restoreSessionArguments(
      QStringList{QStringLiteral("qtedm")},
      sessionArguments(3, optionAsName))).invalidOption,
      QStringLiteral("--session"));

  /* Qt keeps a --session without a name, which must not be repeated. */
  const char *missing[] = {"qtedm", "--session"};
  const QStringList kept{QStringLiteral("qtedm"),
      QStringLiteral("--session")};
  QCOMPARE(restoreSessionArguments(kept, sessionArguments(2, missing)), kept);

  /* A session manager's own option stays with Qt. */
  const char *managed[] = {"qtedm", "-session", "117f_1", "a.adl"};
  QVERIFY(sessionArguments(4, managed).isEmpty());
}

void TestCommandLine::usesEnvironmentOverrides()
{
  ScopedEnvVar noLogEnv("QTEDM_NOLOG");
  ScopedEnvVar savePathEnv("QTEDM_TEST_SAVE_PATH");

  qputenv("QTEDM_NOLOG", "1");
  qputenv("QTEDM_TEST_SAVE_PATH", "/tmp/from-env.adl");

  const CommandLineOptions options = parseCommandLine(
      QStringList{QStringLiteral("qtedm")});

  QVERIFY(!options.enableAuditLog);
  QCOMPARE(options.testSaveOutputPath, QStringLiteral("/tmp/from-env.adl"));
}

void TestCommandLine::resolvesDisplayFilesFromSearchPath()
{
  ScopedEnvVar displayPathEnv("EPICS_DISPLAY_PATH");
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QFile file(dir.filePath(QStringLiteral("screen.adl")));
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
  QVERIFY(file.write("file {\n}\n") > 0);
  file.close();

  qputenv("EPICS_DISPLAY_PATH", dir.path().toLocal8Bit());

  const QStringList resolved = resolveDisplayArguments(
      QStringList{QStringLiteral("screen.adl")});

  QCOMPARE(resolved.size(), 1);
  QCOMPARE(resolved.first(), QFileInfo(file.fileName()).absoluteFilePath());
}

void TestCommandLine::parsesPlatformSpecificDisplaySearchPaths()
{
  QCOMPARE(parseDisplaySearchPath(
      QStringLiteral(" C:\\screens ; D:\\operator ;; "), QLatin1Char(';')),
      QStringList({QStringLiteral("C:\\screens"),
                   QStringLiteral("D:\\operator")}));
  QCOMPARE(parseDisplaySearchPath(
      QStringLiteral(" /opt/screens:/usr/local/screens "), QLatin1Char(':')),
      QStringList({QStringLiteral("/opt/screens"),
                   QStringLiteral("/usr/local/screens")}));
}

void TestCommandLine::parsesMacrosAndGeometry()
{
  const MacroMap macros = parseMacroDefinitionString(
      QStringLiteral("A=1, broken, B = two , =oops, C=3, A=4"));

  /* As in MEDM, the first definition of a name wins. */
  QCOMPARE(macros.value(QStringLiteral("A")), QStringLiteral("1"));
  QCOMPARE(macros.value(QStringLiteral("B")), QStringLiteral("two"));
  QCOMPARE(macros.value(QStringLiteral("C")), QStringLiteral("3"));
  QCOMPARE(macros.size(), 3);

  /* MEDM's generateNameValueTable() drops every whitespace character from
   * names and values, so a missing comma joins two definitions. */
  const MacroMap spaced = parseMacroDefinitionString(
      QStringLiteral("xx=05 yy=BM, D E = a\tb "));
  QCOMPARE(spaced.value(QStringLiteral("xx")), QStringLiteral("05yy=BM"));
  QCOMPARE(spaced.value(QStringLiteral("DE")), QStringLiteral("ab"));
  QCOMPARE(spaced.size(), 2);

  const std::optional<GeometrySpec> spec =
      geometrySpecFromString(QStringLiteral("640x480-15+25"));
  QVERIFY(spec.has_value());
  QVERIFY(spec->hasWidth);
  QVERIFY(spec->hasHeight);
  QVERIFY(spec->hasX);
  QVERIFY(spec->hasY);
  QCOMPARE(spec->width, 640);
  QCOMPARE(spec->height, 480);
  QCOMPARE(spec->x, 15);
  QCOMPARE(spec->y, 25);
  QVERIFY(spec->xFromRight);
  QVERIFY(!spec->yFromBottom);
  QVERIFY(!geometrySpecFromString(QStringLiteral("bogus")).has_value());
}

void TestCommandLine::requiredOptionValuesAreNotSwallowed()
{
  const CommandLineOptions missingMacro = parseCommandLine(QStringList{
      QStringLiteral("qtedm"), QStringLiteral("-macro"),
      QStringLiteral("-x"), QStringLiteral("screen.adl")});
  QCOMPARE(missingMacro.invalidOption, QStringLiteral("-macro"));
  QVERIFY(missingMacro.startInExecuteMode);
  QCOMPARE(missingMacro.displayFiles,
      QStringList({QStringLiteral("screen.adl")}));

  /* MEDM takes any argument after -macro, so a blank one defines no macros
   * instead of becoming a display file. */
  for (const QString &blank : {QString(), QStringLiteral(" ")}) {
    const CommandLineOptions blankMacro = parseCommandLine(QStringList{
        QStringLiteral("qtedm"), QStringLiteral("-x"),
        QStringLiteral("-macro"), blank, QStringLiteral("screen.adl")});
    QVERIFY(blankMacro.invalidOption.isEmpty());
    QVERIFY(blankMacro.macroString.isEmpty());
    QCOMPARE(blankMacro.displayFiles,
        QStringList({QStringLiteral("screen.adl")}));
  }

  const CommandLineOptions missingGeometry = parseCommandLine(QStringList{
      QStringLiteral("qtedm"), QStringLiteral("-dg"),
      QStringLiteral("-x"), QStringLiteral("screen.adl")});
  QCOMPARE(missingGeometry.invalidOption, QStringLiteral("-dg"));
  QVERIFY(missingGeometry.startInExecuteMode);
  QCOMPARE(missingGeometry.displayFiles,
      QStringList({QStringLiteral("screen.adl")}));

  const CommandLineOptions invalidGeometry = parseCommandLine(QStringList{
      QStringLiteral("qtedm"), QStringLiteral("-displayGeometry"),
      QStringLiteral("screen.adl")});
  QCOMPARE(invalidGeometry.invalidOption,
      QStringLiteral("-displayGeometry"));
  QCOMPARE(invalidGeometry.displayFiles,
      QStringList({QStringLiteral("screen.adl")}));

  const CommandLineOptions negativePosition = parseCommandLine(QStringList{
      QStringLiteral("qtedm"), QStringLiteral("-dg"),
      QStringLiteral("-15+25")});
  QVERIFY(negativePosition.invalidOption.isEmpty());
  QCOMPARE(negativePosition.displayGeometry, QStringLiteral("-15+25"));
}

void TestCommandLine::parsesTestAutomationOptions()
{
  const CommandLineOptions options = parseCommandLine(QStringList{
      QStringLiteral("qtedm"),
      QStringLiteral("-testSave"),
      QStringLiteral("-testSaveOutput"),
      QStringLiteral("/tmp/output.adl"),
      QStringLiteral("-testDumpState"),
      QStringLiteral("/tmp/state.json"),
      QStringLiteral("-testActions"),
      QStringLiteral("/tmp/actions.json"),
      QStringLiteral("-testCaptureScreenshot"),
      QStringLiteral("/tmp/screenshot.png"),
      QStringLiteral("-testSavePvSnapshot"),
      QStringLiteral("/tmp/snapshot.json"),
      QStringLiteral("-testReadyFile"),
      QStringLiteral("/tmp/ready.flag"),
      QStringLiteral("-testActiveTab"),
      QStringLiteral("diagnostics"),
      QStringLiteral("-testExitAfterMs"),
      QStringLiteral("250"),
      QStringLiteral("-testRetryConnectionsEveryMs"),
      QStringLiteral("400"),
      QStringLiteral("screen.adl"),
  });

  QVERIFY(options.testSave);
  QCOMPARE(options.testSaveOutputPath, QStringLiteral("/tmp/output.adl"));
  QCOMPARE(options.testDumpStatePath, QStringLiteral("/tmp/state.json"));
  QCOMPARE(options.testActionsPath, QStringLiteral("/tmp/actions.json"));
  QCOMPARE(options.testCaptureScreenshotPath,
      QStringLiteral("/tmp/screenshot.png"));
  QCOMPARE(options.testSavePvSnapshotPath,
      QStringLiteral("/tmp/snapshot.json"));
  QCOMPARE(options.testReadyFilePath, QStringLiteral("/tmp/ready.flag"));
  QCOMPARE(options.testActiveTabId, QStringLiteral("diagnostics"));
  QCOMPARE(options.testExitAfterMs, 250);
  QCOMPARE(options.testRetryConnectionsEveryMs, 400);
  QCOMPARE(options.displayFiles, QStringList{QStringLiteral("screen.adl")});
}

void TestCommandLine::parsesRemoteDisplayOption()
{
  ScopedEnvVar remoteEnv("QTEDM_REMOTE_DISPLAY");
  qunsetenv("QTEDM_REMOTE_DISPLAY");

  const QStringList bare{QStringLiteral("qtedm")};
  QCOMPARE(parseCommandLine(bare).remoteDisplay, RemoteDisplayOption::kAuto);

  auto withValue = [](const char *value) {
    return parseCommandLine(QStringList{
        QStringLiteral("qtedm"),
        QStringLiteral("-remoteDisplay"),
        QString::fromLatin1(value),
        QStringLiteral("demo.adl"),
    });
  };
  QCOMPARE(withValue("on").remoteDisplay, RemoteDisplayOption::kOn);
  QCOMPARE(withValue("off").remoteDisplay, RemoteDisplayOption::kOff);
  QCOMPARE(withValue("auto").remoteDisplay, RemoteDisplayOption::kAuto);
  QCOMPARE(withValue("on").displayFiles,
      QStringList{QStringLiteral("demo.adl")});
  QVERIFY(withValue("on").invalidOption.isEmpty());

  /* A missing or unknown value is an error and is not swallowed. */
  const CommandLineOptions unknown = withValue("sometimes");
  QCOMPARE(unknown.invalidOption, QStringLiteral("-remoteDisplay"));
  const CommandLineOptions missing = parseCommandLine(QStringList{
      QStringLiteral("qtedm"),
      QStringLiteral("-remoteDisplay"),
  });
  QCOMPARE(missing.invalidOption, QStringLiteral("-remoteDisplay"));

  /* The environment applies only when the option is absent. */
  qputenv("QTEDM_REMOTE_DISPLAY", "on");
  QCOMPARE(parseCommandLine(bare).remoteDisplay, RemoteDisplayOption::kOn);
  QCOMPARE(withValue("off").remoteDisplay, RemoteDisplayOption::kOff);
  QCOMPARE(withValue("auto").remoteDisplay, RemoteDisplayOption::kAuto);
  qputenv("QTEDM_REMOTE_DISPLAY", "0");
  QCOMPARE(parseCommandLine(bare).remoteDisplay, RemoteDisplayOption::kOff);
  qputenv("QTEDM_REMOTE_DISPLAY", "bogus");
  QCOMPARE(parseCommandLine(bare).remoteDisplay, RemoteDisplayOption::kAuto);
  QVERIFY(parseCommandLine(bare).invalidOption.isEmpty());
}

void TestCommandLine::recognizesNetworkedDisplayNames()
{
  /* Local sockets. */
  QVERIFY(!x11DisplayNameIsNetworked(QString()));
  QVERIFY(!x11DisplayNameIsNetworked(QStringLiteral(":0")));
  QVERIFY(!x11DisplayNameIsNetworked(QStringLiteral(":1001.0")));
  QVERIFY(!x11DisplayNameIsNetworked(QStringLiteral("unix:0")));
  QVERIFY(!x11DisplayNameIsNetworked(QStringLiteral("unix/:0")));
  QVERIFY(!x11DisplayNameIsNetworked(
      QStringLiteral("/private/tmp/launch/org.xquartz:0")));
  QVERIFY(!x11DisplayNameIsNetworked(QStringLiteral("nonsense")));

  /* Network connections, including the name ssh -X sets. */
  QVERIFY(x11DisplayNameIsNetworked(QStringLiteral("localhost:10.0")));
  QVERIFY(x11DisplayNameIsNetworked(QStringLiteral("console7:0")));
  QVERIFY(x11DisplayNameIsNetworked(QStringLiteral("192.0.2.7:0.0")));
  QVERIFY(x11DisplayNameIsNetworked(QStringLiteral("tcp/console7:0")));
  QVERIFY(x11DisplayNameIsNetworked(QStringLiteral("[::1]:11")));
  QVERIFY(x11DisplayNameIsNetworked(QStringLiteral("console7::0")));

  const QString xcb = QStringLiteral("xcb");
  const QString sshName = QStringLiteral("localhost:10.0");
  QVERIFY(useRemoteDisplayPainting(RemoteDisplayOption::kAuto, xcb, sshName));
  QVERIFY(!useRemoteDisplayPainting(RemoteDisplayOption::kAuto, xcb,
      QStringLiteral(":0")));
  /* A stale DISPLAY means nothing on another platform. */
  QVERIFY(!useRemoteDisplayPainting(RemoteDisplayOption::kAuto,
      QStringLiteral("offscreen"), sshName));
  QVERIFY(!useRemoteDisplayPainting(RemoteDisplayOption::kOff, xcb, sshName));
  QVERIFY(useRemoteDisplayPainting(RemoteDisplayOption::kOn,
      QStringLiteral("offscreen"), QStringLiteral(":0")));
}

void TestCommandLine::versionReportsBuildEpicsBase()
{
  /* -version and the usage banner must name the EPICS Base the binary was
   * built against, matching the About dialog footer. */
  const QString version = QString::fromLatin1(kQtEdmVersionString);
  QVERIFY2(version.startsWith(QStringLiteral("QtEDM Version ")),
      qPrintable(version));
  QVERIFY2(version.endsWith(
               QStringLiteral("(" EPICS_VERSION_STRING ")")),
      qPrintable(version));
}

QTEST_APPLESS_MAIN(TestCommandLine)

#include "test_command_line.moc"
