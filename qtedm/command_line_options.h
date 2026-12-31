#pragma once

#include <QHash>
#include <QChar>
#include <QString>
#include <QStringList>

#include <optional>

extern const char kQtEdmVersionString[];

struct GeometrySpec
{
  bool hasWidth = false;
  bool hasHeight = false;
  bool hasX = false;
  bool hasY = false;
  int width = 0;
  int height = 0;
  int x = 0;
  int y = 0;
  bool xFromRight = false;
  bool yFromBottom = false;
};

enum class RemoteMode {
  kLocal,
  kAttach,
  kCleanup,
};

/* How QtEDM repaints when the X display is reached over a network, such as
 * an ssh -X session (see UpdateCoordinator::setRemoteDisplay). */
enum class RemoteDisplayOption {
  kAuto,
  kOn,
  kOff,
};

struct CommandLineOptions {
  bool startInExecuteMode = false;
  bool observeOnly = false;
  bool showHelp = false;
  bool showVersion = false;
  bool raiseMessageWindow = true;
  bool usePrivateColormap = false;
  bool useBigMousePointer = false;
  bool testSave = false;
  int testExitAfterMs = -1;
  int testRetryConnectionsEveryMs = -1;
  bool crashTest = false;
  bool enableAuditLog = true;
  QString invalidOption;
  QStringList displayFiles;
  QString displayGeometry;
  QString macroString;
  QString sessionName;
  RemoteMode remoteMode = RemoteMode::kLocal;
  RemoteDisplayOption remoteDisplay = RemoteDisplayOption::kAuto;
  QStringList resolvedDisplayFiles;
  QString displayFont = QStringLiteral("alias");
  QString testSaveOutputPath = QStringLiteral("/tmp/qtedmTest.adl");
  QString testDumpStatePath;
  QString testActionsPath;
  QString testCaptureScreenshotPath;
  QString testSavePvSnapshotPath;
  QString testReadyFilePath;
  QString testActiveTabId;
};

using MacroMap = QHash<QString, QString>;

QString programName(const QStringList &args);
/* Every --session in argv with the argument after it. QApplication removes
 * them, taking --session for its own -session option for X11 session
 * management, so main() collects them before it creates the QApplication and
 * puts them back with restoreSessionArguments(). A -session with one dash is
 * left to Qt: X11 session managers start programs with it. */
QStringList sessionArguments(int argc, const char *const *argv);
QStringList restoreSessionArguments(const QStringList &args,
    const QStringList &sessionArgs);
CommandLineOptions parseCommandLine(const QStringList &args);
QStringList parseDisplaySearchPath(const QString &value, QChar separator);
QStringList displaySearchPaths();
QString resolveDisplayFile(const QString &fileArgument);
QStringList resolveDisplayArguments(const QStringList &files);
MacroMap parseMacroDefinitionString(const QString &macroString);
std::optional<GeometrySpec> geometrySpecFromString(const QString &geometry);
std::optional<RemoteDisplayOption> remoteDisplayOptionFromString(
    const QString &value);
/* True when an X11 display name makes the X libraries use a network
 * connection ("host:0", or "localhost:10.0" as ssh -X sets it), false for
 * a local socket (":0", "unix:0"). */
bool x11DisplayNameIsNetworked(const QString &displayName);
/* Whether to repaint for a remote display: the option decides unless it is
 * automatic, and then only an X11 platform on a networked display counts. */
bool useRemoteDisplayPainting(RemoteDisplayOption option,
    const QString &platformName, const QString &displayName);
