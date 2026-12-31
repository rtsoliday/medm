#include "command_line_options.h"

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <cstdio>

#include <epicsVersion.h>

#include "macro_utils.h"

/* Report the EPICS Base this binary was built against, as the About dialog
 * does, rather than a hard-coded release. */
const char kQtEdmVersionString[] =
    "QtEDM Version 1.2.1  (" EPICS_VERSION_STRING ")";

QString programName(const QStringList &args)
{
  if (args.isEmpty()) {
    return QStringLiteral("qtedm");
  }
  return QFileInfo(args.first()).fileName();
}

QStringList sessionArguments(int argc, const char *const *argv)
{
  QStringList sessionArgs;
  for (int i = 1; i < argc; ++i) {
    if (qstrcmp(argv[i], "--session") == 0) {
      sessionArgs.append(QStringLiteral("--session"));
      if ((i + 1) < argc) {
        sessionArgs.append(QString::fromLocal8Bit(argv[++i]));
      }
    }
  }
  return sessionArgs;
}

QStringList restoreSessionArguments(const QStringList &args,
    const QStringList &sessionArgs)
{
  /* Qt keeps a --session that has no argument after it. */
  if (sessionArgs.isEmpty() || args.contains(QStringLiteral("--session"))) {
    return args;
  }
  /* Right after the program name, where they cannot become the value of an
   * option that lacks one. */
  return args.mid(0, 1) + sessionArgs + args.mid(1);
}

CommandLineOptions parseCommandLine(const QStringList &args)
{
  CommandLineOptions options;
  bool remoteDisplayFromArgs = false;

  const QByteArray testSavePathEnv = qgetenv("QTEDM_TEST_SAVE_PATH");
  if (!testSavePathEnv.isEmpty()) {
    options.testSaveOutputPath = QString::fromLocal8Bit(testSavePathEnv);
  }

  for (int i = 1; i < args.size(); ++i) {
    const QString &arg = args.at(i);
    if (arg == QLatin1String("-x")) {
      options.startInExecuteMode = true;
    } else if (arg == QLatin1String("--read-only")) {
      options.observeOnly = true;
      options.startInExecuteMode = true;
    } else if (arg == QLatin1String("--session")) {
      if ((i + 1) < args.size()) {
        const QString sessionName = args.at(++i).trimmed();
        if (sessionName.isEmpty()
            || sessionName.startsWith(QLatin1Char('-'))) {
          options.invalidOption = arg;
        } else {
          options.sessionName = sessionName;
          options.startInExecuteMode = true;
        }
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-local")) {
      options.remoteMode = RemoteMode::kLocal;
    } else if (arg == QLatin1String("-attach")) {
      options.remoteMode = RemoteMode::kAttach;
    } else if (arg == QLatin1String("-cleanup")) {
      options.remoteMode = RemoteMode::kCleanup;
    } else if (arg == QLatin1String("-help") ||
               arg == QLatin1String("-h") ||
               arg == QLatin1String("-?")) {
      options.showHelp = true;
    } else if (arg == QLatin1String("-version")) {
      options.showVersion = true;
    } else if (arg == QLatin1String("-noMsg")) {
      options.raiseMessageWindow = false;
    } else if (arg == QLatin1String("-nolog")) {
      options.enableAuditLog = false;
    } else if (arg == QLatin1String("-bigMousePointer")) {
      options.useBigMousePointer = true;
    } else if (arg == QLatin1String("-cmap")) {
      options.usePrivateColormap = true;
    } else if (arg == QLatin1String("-testSave")) {
      options.testSave = true;
    } else if (arg == QLatin1String("-testSaveOutput") ||
               arg == QLatin1String("--test-save-output")) {
      if ((i + 1) < args.size()) {
        options.testSaveOutputPath = args.at(++i);
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-testExitAfterMs") ||
               arg == QLatin1String("--test-exit-after-ms")) {
      if ((i + 1) < args.size()) {
        bool ok = false;
        const int value = args.at(++i).toInt(&ok);
        if (!ok || value < 0) {
          options.invalidOption = arg;
        } else {
          options.testExitAfterMs = value;
        }
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-testRetryConnectionsEveryMs") ||
               arg == QLatin1String("--test-retry-connections-every-ms")) {
      if ((i + 1) < args.size()) {
        bool ok = false;
        const int value = args.at(++i).toInt(&ok);
        if (!ok || value <= 0) {
          options.invalidOption = arg;
        } else {
          options.testRetryConnectionsEveryMs = value;
        }
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-testDumpState") ||
               arg == QLatin1String("--test-dump-state")) {
      if ((i + 1) < args.size()) {
        options.testDumpStatePath = args.at(++i);
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-testActions") ||
               arg == QLatin1String("--test-actions")) {
      if ((i + 1) < args.size()) {
        options.testActionsPath = args.at(++i);
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-testCaptureScreenshot") ||
               arg == QLatin1String("--test-capture-screenshot")) {
      if ((i + 1) < args.size()) {
        options.testCaptureScreenshotPath = args.at(++i);
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-testSavePvSnapshot") ||
               arg == QLatin1String("--test-save-pv-snapshot")) {
      if ((i + 1) < args.size()) {
        options.testSavePvSnapshotPath = args.at(++i);
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-testReadyFile") ||
               arg == QLatin1String("--test-ready-file")) {
      if ((i + 1) < args.size()) {
        options.testReadyFilePath = args.at(++i);
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-testActiveTab") ||
               arg == QLatin1String("--test-active-tab")) {
      if ((i + 1) < args.size()) {
        options.testActiveTabId = args.at(++i);
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-crashTest") ||
               arg == QLatin1String("--crash-test")) {
      options.crashTest = true;
    } else if (arg == QLatin1String("-macro")) {
      const bool hasValue = (i + 1) < args.size();
      const QString candidate = hasValue
          ? args.at(i + 1).trimmed()
          : QString();
      if (hasValue && candidate.isEmpty()) {
        /* MEDM takes the next argument as the macro string whatever it is,
         * so a blank one, as from a script without macros, defines none. */
        ++i;
        options.macroString.clear();
      } else if (!candidate.isEmpty()
          && !candidate.startsWith(QLatin1Char('-'))) {
        QString tmp = args.at(++i);
        if (!tmp.isEmpty() && tmp.front() == QLatin1Char('"')) {
          tmp.remove(0, 1);
        }
        if (!tmp.isEmpty() && tmp.back() == QLatin1Char('"')) {
          tmp.chop(1);
        }
        options.macroString = tmp.trimmed();
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-displayGeometry") ||
               arg == QLatin1String("-dg")) {
      const QString candidate = (i + 1) < args.size()
          ? args.at(i + 1).trimmed()
          : QString();
      if (geometrySpecFromString(candidate).has_value()) {
        options.displayGeometry = args.at(++i);
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-displayFont")) {
      if ((i + 1) < args.size()) {
        options.displayFont = args.at(++i).trimmed();
      } else {
        options.invalidOption = arg;
      }
    } else if (arg == QLatin1String("-remoteDisplay")) {
      const std::optional<RemoteDisplayOption> choice =
          (i + 1) < args.size()
              ? remoteDisplayOptionFromString(args.at(i + 1))
              : std::nullopt;
      if (choice.has_value()) {
        options.remoteDisplay = *choice;
        remoteDisplayFromArgs = true;
        ++i;
      } else {
        options.invalidOption = arg;
      }
    } else if (arg.startsWith(QLatin1Char('-'))) {
      options.invalidOption = arg;
    } else {
      options.displayFiles.push_back(arg);
    }
  }

  /* The command line wins over the environment. An unrecognized
   * environment value leaves the automatic choice in place. */
  if (!remoteDisplayFromArgs) {
    const std::optional<RemoteDisplayOption> choice =
        remoteDisplayOptionFromString(
            QString::fromLocal8Bit(qgetenv("QTEDM_REMOTE_DISPLAY")));
    if (choice.has_value()) {
      options.remoteDisplay = *choice;
    }
  }

  const QByteArray noLogEnv = qgetenv("QTEDM_NOLOG");
  if (!noLogEnv.isEmpty() && noLogEnv != "0") {
    options.enableAuditLog = false;
  }

  if (!options.invalidOption.isEmpty()) {
    options.showHelp = true;
  }
  if (options.showHelp) {
    options.showVersion = true;
  }
  return options;
}

std::optional<RemoteDisplayOption> remoteDisplayOptionFromString(
    const QString &value)
{
  const QString choice = value.trimmed().toLower();
  if (choice == QLatin1String("auto")) {
    return RemoteDisplayOption::kAuto;
  }
  if (choice == QLatin1String("on") || choice == QLatin1String("1")) {
    return RemoteDisplayOption::kOn;
  }
  if (choice == QLatin1String("off") || choice == QLatin1String("0")) {
    return RemoteDisplayOption::kOff;
  }
  return std::nullopt;
}

/* Follows the rule libxcb and Xlib use to pick a transport: an explicit
 * tcp or inet protocol, or any host name other than "unix", means a
 * network connection. A name that is a path is a local socket. */
bool x11DisplayNameIsNetworked(const QString &displayName)
{
  QString name = displayName.trimmed();
  if (name.isEmpty() || name.startsWith(QLatin1Char('/'))) {
    return false;
  }
  const int colon = name.lastIndexOf(QLatin1Char(':'));
  if (colon < 0) {
    return false;
  }
  QString host = name.left(colon);
  /* DECnet-style "host::0" leaves one colon on the host. */
  if (host.endsWith(QLatin1Char(':'))) {
    host.chop(1);
  }
  const int slash = host.indexOf(QLatin1Char('/'));
  if (slash >= 0) {
    const QString protocol = host.left(slash).toLower();
    if (protocol == QLatin1String("unix")) {
      return false;
    }
    if (protocol == QLatin1String("tcp")
        || protocol == QLatin1String("inet")
        || protocol == QLatin1String("inet6")) {
      return true;
    }
    host = host.mid(slash + 1);
  }
  return !host.isEmpty() && host != QLatin1String("unix");
}

bool useRemoteDisplayPainting(RemoteDisplayOption option,
    const QString &platformName, const QString &displayName)
{
  switch (option) {
  case RemoteDisplayOption::kOn:
    return true;
  case RemoteDisplayOption::kOff:
    return false;
  case RemoteDisplayOption::kAuto:
    break;
  }
  return platformName == QLatin1String("xcb")
      && x11DisplayNameIsNetworked(displayName);
}

QStringList parseDisplaySearchPath(const QString &value, QChar separator)
{
  QStringList searchPaths;
  const QStringList parts = value.split(separator, Qt::SkipEmptyParts);
  for (const QString &part : parts) {
    const QString trimmed = part.trimmed();
    if (!trimmed.isEmpty()) {
      searchPaths.push_back(trimmed);
    }
  }
  return searchPaths;
}

QStringList displaySearchPaths()
{
  const QByteArray env = qgetenv("EPICS_DISPLAY_PATH");
  if (env.isEmpty()) {
    return QStringList();
  }
  return parseDisplaySearchPath(QString::fromLocal8Bit(env),
      QDir::listSeparator());
}

QString resolveDisplayFile(const QString &fileArgument)
{
  QFileInfo directInfo(fileArgument);
  if (directInfo.exists() && directInfo.isFile()) {
    return directInfo.absoluteFilePath();
  }
  const QStringList searchPaths = displaySearchPaths();
  for (const QString &basePath : searchPaths) {
    QFileInfo candidate(QDir(basePath), fileArgument);
    if (candidate.exists() && candidate.isFile()) {
      return candidate.absoluteFilePath();
    }
  }
  return QString();
}

QStringList resolveDisplayArguments(const QStringList &files)
{
  QStringList resolved;
  for (const QString &file : files) {
    if (!file.endsWith(QStringLiteral(".adl"), Qt::CaseInsensitive)) {
      fprintf(stderr, "\nFile has wrong suffix: %s\n",
          file.toLocal8Bit().constData());
      fflush(stderr);
      continue;
    }
    const QString resolvedPath = resolveDisplayFile(file);
    if (resolvedPath.isEmpty()) {
      fprintf(stderr, "\nCannot access file: %s\n",
          file.toLocal8Bit().constData());
      fflush(stderr);
      continue;
    }
    resolved.push_back(resolvedPath);
  }
  return resolved;
}

MacroMap parseMacroDefinitionString(const QString &macroString)
{
  MacroMap macros;
  if (macroString.isEmpty()) {
    return macros;
  }
  const QStringList entries = macroString.split(QLatin1Char(','),
      Qt::KeepEmptyParts);
  for (const QString &entry : entries) {
    const QString trimmedEntry = entry.trimmed();
    if (trimmedEntry.isEmpty()) {
      continue;
    }
    const int equalsIndex = trimmedEntry.indexOf(QLatin1Char('='));
    if (equalsIndex <= 0) {
      fprintf(stderr, "\nInvalid macro definition: %s\n",
          trimmedEntry.toLocal8Bit().constData());
      continue;
    }
    const QString name = removeMacroWhitespace(trimmedEntry.left(equalsIndex));
    const QString value =
        removeMacroWhitespace(trimmedEntry.mid(equalsIndex + 1));
    if (name.isEmpty()) {
      fprintf(stderr, "\nInvalid macro definition: %s\n",
          trimmedEntry.toLocal8Bit().constData());
      continue;
    }
    /* MEDM's lookupNameValue returns the first definition of a name. */
    if (!macros.contains(name)) {
      macros.insert(name, value);
    }
  }
  return macros;
}

std::optional<GeometrySpec> geometrySpecFromString(const QString &geometry)
{
  const QString trimmed = geometry.trimmed();
  if (trimmed.isEmpty()) {
    return std::nullopt;
  }
  QString effective = trimmed;
  if (effective.startsWith(QLatin1Char('='))) {
    effective.remove(0, 1);
  }
  static const QRegularExpression kGeometryPattern(
      QStringLiteral(R"(^\s*(?:(\d+))?(?:x(\d+))?([+-]\d+)?([+-]\d+)?\s*$)"));
  const QRegularExpressionMatch match = kGeometryPattern.match(effective);
  if (!match.hasMatch()) {
    return std::nullopt;
  }

  GeometrySpec spec;
  if (!match.captured(1).isEmpty()) {
    spec.hasWidth = true;
    spec.width = match.captured(1).toInt();
  }
  if (!match.captured(2).isEmpty()) {
    spec.hasHeight = true;
    spec.height = match.captured(2).toInt();
  }
  if (!match.captured(3).isEmpty()) {
    spec.hasX = true;
    const QString xStr = match.captured(3);
    spec.xFromRight = xStr.startsWith(QLatin1Char('-'));
    spec.x = xStr.mid(1).toInt();
  }
  if (!match.captured(4).isEmpty()) {
    spec.hasY = true;
    const QString yStr = match.captured(4);
    spec.yFromBottom = yStr.startsWith(QLatin1Char('-'));
    spec.y = yStr.mid(1).toInt();
  }
  return spec;
}
