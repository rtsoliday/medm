#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QColor>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QFont>
#include <QFontDatabase>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QKeySequence>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPageSetupDialog>
#include <QPalette>
#include <QPointer>
#include <QPoint>
#include <QPrintDialog>
#include <QPrinter>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScreen>
#include <QString>
#include <QStringList>
#include <QSizePolicy>
#include <QStackedLayout>
#include <QStyleFactory>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QResource>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <climits>
#include <cstring>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
#include <QAbstractNativeEventFilter>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <xcb/xcb.h>
#ifdef Status
#undef Status
typedef int Status;
#endif
#ifdef Bool
#undef Bool
#endif
#ifdef None
#undef None
#endif
#ifdef FocusIn
#undef FocusIn
#endif
#ifdef FocusOut
#undef FocusOut
#endif
#endif

#include "audit_logger.h"
#include "audit_log_viewer_dialog.h"
#include "command_line_options.h"
#include "remote_request_codec.h"
#include "display_common_properties.h"
#include "display_converter.h"
#include "display_state.h"
#include "display_list_dialog.h"
#include "display_window.h"
#include "find_pv_dialog.h"
#include "legacy_fonts.h"
#include "main_window_controller.h"
#include "memory_tracker.h"
#include "message_log.h"
#include "message_window.h"
#include "object_palette_dialog.h"
#include "plugin_manager.h"
#include "pv_channel_manager.h"
#include "session_manager.h"
#include "soft_pv_registry.h"
#include "startup_timing.h"
#include "statistics_window.h"
#include "update_coordinator.h"
#include "window_utils.h"
#include "help_dialog.h"
#include "cursor_utils.h"

namespace {

void printUsage(const QString &program)
{
  fprintf(stdout, "\n%s\n", kQtEdmVersionString);
  fprintf(stdout,
      "Usage:\n"
      "  %s [X options]\n"
      "  [-help | -h | -?]\n"
      "  [-version]\n"
      "  [-x]\n"
      "  [--read-only]\n"
      "  [--session name]\n"
      "  [-local | -attach | -cleanup]\n"
      "  [-macro \"xxx=aaa,yyy=bbb, ...\"]\n"
      "  [-dg geometry]\n"
      "  [-displayFont alias|scalable]\n"
      "  [-testSave]\n"
      "  [-testSaveOutput output-file]\n"
      "  [-testDumpState output-file]\n"
      "  [-testActions input-file]\n"
      "  [-testCaptureScreenshot output-file]\n"
      "  [-testSavePvSnapshot output-file]\n"
      "  [-testReadyFile output-file]\n"
      "  [-testExitAfterMs milliseconds]\n"
      "  [-testRetryConnectionsEveryMs milliseconds]\n"
      "  [-noMsg]\n"
      "  [-nolog]\n"
      "  [-remoteDisplay auto|on|off]\n"
      "  [display-files]\n"
      "  [&]\n"
      "\n"
      "Options:\n"
      "  --read-only\n"
      "            Start in execute mode and block CA, PVA, soft-PV, and\n"
      "            plugin-provider writes, snapshot restores, and shell\n"
      "            commands. Monitoring, navigation, and diagnostics\n"
      "            remain available.\n"
      "  --session name\n"
      "            Explicitly restore the named QtEDM session in execute mode.\n"
      "  -nolog    Disable audit logging of control widget value changes\n"
      "            (can also set QTEDM_NOLOG=1 environment variable)\n"
      "  -remoteDisplay auto|on|off\n"
      "            Repaint only the changed parts of a display, to send\n"
      "            less over a network connection such as ssh -X. The\n"
      "            default, auto, turns this on when DISPLAY names a host\n"
      "            (as ssh -X sets it). The QTEDM_REMOTE_DISPLAY\n"
      "            environment variable takes the same values.\n"
      "\n"
      "Environment Variables:\n"
      "  QTEDM_ARCHIVER_URL=https://host/retrieval\n"
      "            EPICS Archiver Appliance retrieval root used by\n"
      "            qtedm_archive_plot objects.\n"
      "\n"
      "  EPICS_DISPLAY_PATH=directory-list\n"
      "            Search path for ADL files and referenced images. Uses the\n"
      "            platform path-list separator (: on Unix, ; on Windows).\n"
      "\n"
      "  QTEDM_AUDIT_DIR=directory\n"
      "            Audit-log directory. The default is ~/.medm.\n"
      "\n"
      "  QTEDM_ARCHIVER_PROVIDER=provider-id\n"
      "            Archive-provider plugin ID. Empty or archiver-appliance\n"
      "            selects the built-in provider.\n"
      "\n"
      "  QTEDM_PLUGIN_PATH=directory-list\n"
      "            Absolute local plugin directories separated with the\n"
      "            platform path-list separator.\n"
      "\n"
      "  MEDM_EXEC_LIST=entries\n"
      "            MEDM-compatible colon-separated label;command entries\n"
      "            added to the execute-mode context menu.\n"
      "\n"
      "  QTEDM_NOLOG=1\n"
      "            Disable control-write audit logging.\n"
      "\n"
      "  QTEDM_REMOTE_DISPLAY=auto|on|off\n"
      "            Same as -remoteDisplay, which takes precedence.\n"
      "\n"
      "  QTEDM_NO_PROPERTY_HOSTS=host[:port],...\n"
      "            Channel Access servers that do not support property\n"
      "            monitors. QtEDM reads the limits, precision, units and\n"
      "            states of their channels once, when they connect.\n"
      "\n"
      "  QTEDM_TIMING_DIAGNOSTICS=1\n"
      "            Enable startup timing diagnostics. Prints timestamped\n"
      "            messages to stderr showing how long each startup phase\n"
      "            takes, from launch to display fully populated.\n"
      "\n"
      "  TRACK_MEM=[interval][:logfile]\n"
      "            Enable memory usage tracking for leak detection.\n"
      "            interval   Optional sampling interval in seconds (default: 60)\n"
      "            logfile    Optional path to CSV log file (default: stderr)\n"
      "            Examples:  TRACK_MEM=60       (log to stderr every 60 sec)\n"
      "                       TRACK_MEM=30       (log to stderr every 30 sec)\n"
      "                       TRACK_MEM=/tmp/mem.csv  (log to file every 60 sec)\n"
      "                       TRACK_MEM=10:/tmp/mem.csv  (file, every 10 sec)\n"
      "\n",
      program.toLocal8Bit().constData());
  fflush(stdout);
}

bool ensureParentDirectoryExists(const QString &path, QString *errorMessage)
{
  const QFileInfo info(path);
  const QString parentPath = info.absolutePath();
  if (parentPath.isEmpty()) {
    return true;
  }
  QDir dir;
  if (dir.mkpath(parentPath)) {
    return true;
  }
  if (errorMessage) {
    *errorMessage = QStringLiteral("Failed to create parent directory for %1")
        .arg(path);
  }
  return false;
}

bool writeTextFile(const QString &path, const QByteArray &data,
    QString *errorMessage)
{
  if (!ensureParentDirectoryExists(path, errorMessage)) {
    return false;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    if (errorMessage) {
      *errorMessage = QStringLiteral("Failed to open %1 for writing: %2")
          .arg(path, file.errorString());
    }
    return false;
  }
  if (file.write(data) != data.size() || !file.commit()) {
    if (errorMessage) {
      *errorMessage = QStringLiteral("Failed to write %1: %2")
          .arg(path, file.errorString());
    }
    return false;
  }
  return true;
}

bool writeReadyFile(const QString &path, QString *errorMessage)
{
  return writeTextFile(path, QByteArray("ready\n"), errorMessage);
}

bool writeTestStateFile(const QString &path,
    const std::shared_ptr<DisplayState> &state,
    const MessageWindow *messageWindow, QString *errorMessage)
{
  QJsonObject root;
  QJsonArray displays;
  if (state) {
    for (const QPointer<DisplayWindow> &displayPtr : state->displays) {
      if (!displayPtr.isNull()) {
        displays.append(displayPtr->testStateObject());
      }
    }
  }
  root[QStringLiteral("display_count")] = displays.size();
  root[QStringLiteral("displays")] = displays;
  QJsonObject messages;
  messages[QStringLiteral("exists")] = messageWindow != nullptr;
  messages[QStringLiteral("visible")] =
      messageWindow && messageWindow->isVisible();
  messages[QStringLiteral("raise_on_important")] =
      messageWindow ? messageWindow->raiseOnImportant()
                    : (state && state->raiseMessageWindow);
  messages[QStringLiteral("text")] =
      messageWindow ? messageWindow->text() : QString();
  root[QStringLiteral("message_window")] = messages;
  return writeTextFile(path, QJsonDocument(root).toJson(QJsonDocument::Indented),
      errorMessage);
}

bool applyTestActionsFile(const QString &path,
    const std::shared_ptr<DisplayState> &state, QString *errorMessage)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    if (errorMessage) {
      *errorMessage = QStringLiteral("Failed to open %1: %2")
          .arg(path, file.errorString());
    }
    return false;
  }

  QJsonParseError parseError;
  const QJsonDocument document =
      QJsonDocument::fromJson(file.readAll(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
    if (errorMessage) {
      *errorMessage = QStringLiteral("Invalid test action file %1: %2")
          .arg(path, parseError.errorString());
    }
    return false;
  }

  const QJsonArray actions = document.array();
  for (int actionIndex = 0; actionIndex < actions.size(); ++actionIndex) {
    if (!actions.at(actionIndex).isObject()) {
      if (errorMessage) {
        *errorMessage = QStringLiteral("Test action %1 is not an object.")
            .arg(actionIndex);
      }
      return false;
    }
    int matchCount = 0;
    if (state) {
      for (const QPointer<DisplayWindow> &displayPtr : state->displays) {
        if (displayPtr.isNull()) {
          continue;
        }
        QString actionError;
        const int result = displayPtr->applyTestAction(
            actions.at(actionIndex).toObject(), &actionError);
        if (result < 0) {
          if (errorMessage) {
            *errorMessage = QStringLiteral("Test action %1 failed: %2")
                .arg(actionIndex).arg(actionError);
          }
          return false;
        }
        matchCount += result;
      }
    }
    if (matchCount != 1) {
      if (errorMessage) {
        *errorMessage = QStringLiteral(
            "Test action %1 matched %2 widgets; exactly one is required.")
            .arg(actionIndex).arg(matchCount);
      }
      return false;
    }
  }
  return true;
}

bool areDisplaysReadyForAutomation(const std::shared_ptr<DisplayState> &state)
{
  if (!state) {
    return false;
  }

  bool hasLiveDisplay = false;
  for (const QPointer<DisplayWindow> &displayPtr : state->displays) {
    if (displayPtr.isNull()) {
      continue;
    }
    hasLiveDisplay = true;
    if (!displayPtr->isTestAutomationReady()) {
      return false;
    }
  }
  return hasLiveDisplay;
}

void applyCommandLineGeometry(DisplayWindow *window, const GeometrySpec &spec)
{
  if (!window) {
    return;
  }

  auto resolveScreen = [window]() -> QScreen * {
    QScreen *screen = window->screen();
    if (!screen) {
      screen = QGuiApplication::primaryScreen();
    }
    return screen;
  };

  if (spec.hasWidth || spec.hasHeight) {
    if (auto *displayArea =
            window->findChild<QWidget *>(QStringLiteral("displayArea"))) {
      const QSize previousWindowSize = window->size();
      const QSize previousAreaSize = displayArea->size();
      const int extraWidth =
          previousWindowSize.width() - previousAreaSize.width();
      const int extraHeight =
          previousWindowSize.height() - previousAreaSize.height();
      int targetWidth = previousAreaSize.width();
      int targetHeight = previousAreaSize.height();
      if (spec.hasWidth && spec.width > 0) {
        targetWidth = spec.width;
      }
      if (spec.hasHeight && spec.height > 0) {
        targetHeight = spec.height;
      }
      displayArea->resize(targetWidth, targetHeight);
      window->resize(targetWidth + extraWidth, targetHeight + extraHeight);
    } else {
      QSize target = window->size();
      if (spec.hasWidth && spec.width > 0) {
        target.setWidth(spec.width);
      }
      if (spec.hasHeight && spec.height > 0) {
        target.setHeight(spec.height);
      }
      window->resize(target);
    }
  }

  if (spec.hasX || spec.hasY) {
    /* Capture by value: moveWindow() may run from the event loop after this
     * function returns, when the window parameter and the caller's spec are
     * gone. */
    auto computeTarget = [window, spec](const QSize &frameSize,
                             const QRect &screenGeometry) {
      QPoint target = window->pos();
      if (spec.hasX) {
        if (spec.xFromRight) {
          target.setX(screenGeometry.x() + screenGeometry.width() -
                      frameSize.width() - spec.x);
        } else {
          target.setX(screenGeometry.x() + spec.x);
        }
      }
      if (spec.hasY) {
        if (spec.yFromBottom) {
          target.setY(screenGeometry.y() + screenGeometry.height() -
                      frameSize.height() - spec.y);
        } else {
          target.setY(screenGeometry.y() + spec.y);
        }
      }
      return target;
    };

    if (QScreen *screen = resolveScreen(); screen && !spec.xFromRight &&
        !spec.yFromBottom) {
      const QRect screenGeometry = screen->geometry();
      const QSize frameSize = window->frameGeometry().size();
      window->move(computeTarget(frameSize, screenGeometry));
    }

    auto moveWindow = [window, resolveScreen, computeTarget]() {
      QScreen *screen = resolveScreen();
      if (!screen) {
        return;
      }
      const QRect screenGeometry = screen->geometry();
      const QSize frameSize = window->frameGeometry().size();
      window->move(computeTarget(frameSize, screenGeometry));
    };
    if (window->isVisible()) {
      moveWindow();
    } else {
      QTimer::singleShot(0, window, moveWindow);
    }
  }
}

class DemoSoftPvDriver : public QObject
{
public:
  explicit DemoSoftPvDriver(QObject *parent = nullptr)
    : QObject(parent)
  {
    auto registerChannel = [this](const QString &name, bool writable) {
      SoftPvRegistry::instance().registerName(name, writable);
      SoftPvRegistry::instance().setConnected(name, true);
      registeredChannels_.append({name, writable});
    };

    registerChannel(kWaveName, true);
    registerChannel(kRampName, true);
    registerChannel(kBinaryName, true);
    registerChannel(kButtonName, true);
    registerChannel(kToggleName, true);
    registerChannel(kModeName, true);
    registerChannel(kTextName, true);
    registerChannel(kSetpointName, true);
    registerChannel(kReadbackName, false);
    registerChannel(kBitsName, false);
    registerChannel(kProfileXName, false);
    registerChannel(kProfileYName, false);
    registerChannel(kHeatmapName, false);
    registerChannel(kWaterfallName, false);

    auto &registry = SoftPvRegistry::instance();
    registry.setControlInfo(kWaveName, 0.0, 100.0, kFloatingPrecision);
    registry.setControlInfo(kRampName, 0.0, 100.0, kFloatingPrecision);
    registry.setControlInfo(kBinaryName, 0.0, 1.0, 0);
    registry.setControlInfo(kButtonName, 0.0, 1.0, 0);
    registry.setControlInfo(kToggleName, 0.0, 1.0, 0);
    registry.setControlInfo(kSetpointName, 0.0, 100.0, kFloatingPrecision,
        QStringLiteral("V"));
    registry.setControlInfo(kReadbackName, 0.0, 100.0, kFloatingPrecision,
        QStringLiteral("V"));
    registry.setControlInfo(kBitsName, 0.0, 255.0, 0);
    registry.setControlInfo(kProfileXName, 0.0,
        static_cast<double>(kProfilePointCount - 1), 0);
    registry.setControlInfo(kProfileYName, 0.0, 100.0, kFloatingPrecision);
    registry.setControlInfo(kHeatmapName, 0.0, 100.0, kFloatingPrecision);
    registry.setControlInfo(kWaterfallName, 0.0, 100.0,
        kFloatingPrecision);
    QByteArray initialText(1024, '\0');
    const QByteArray textBytes = QByteArrayLiteral(
        "Demo text PV line 1.\n"
        "Demo text PV line 2.\n"
        "Demo text PV line 3.");
    std::copy(textBytes.constData(), textBytes.constData() + textBytes.size(),
        initialText.data());
    registry.publishCharArrayValue(kTextName, initialText);
    registry.publishValue(kButtonName, 0.0);
    registry.publishValue(kToggleName, 0.0);
    registry.publishValue(kSetpointName, setpointTarget_);
    registry.publishValue(kReadbackName, setpointReadback_);

    connect(&timer_, &QTimer::timeout, this,
        [this]() { publishFrame(); });
    publishFrame();
    timer_.start(500);
  }

  ~DemoSoftPvDriver() override
  {
    timer_.stop();
    for (int i = static_cast<int>(registeredChannels_.size()) - 1; i >= 0; --i) {
      const RegisteredChannel &channel = registeredChannels_.at(i);
      SoftPvRegistry::instance().setConnected(channel.name, false);
      SoftPvRegistry::instance().unregisterName(channel.name, channel.writable);
    }
  }

private:
  struct RegisteredChannel
  {
    QString name;
    bool writable = false;
  };

  void publishFrame()
  {
    phase_ += 0.22;
    const double wave = 50.0 + 35.0 * std::sin(phase_);
    const double ramp = std::fmod(phase_ * 12.0, 100.0);
    const double binary = std::sin(phase_ * 0.7) >= 0.0 ? 1.0 : 0.0;
    const dbr_enum_t mode =
        static_cast<dbr_enum_t>(static_cast<int>(phase_) % 3);

    auto &registry = SoftPvRegistry::instance();
    registry.publishValue(kWaveName, wave);
    registry.publishValue(kRampName, ramp);
    registry.publishValue(kBinaryName, binary);
    SoftPvInfoSnapshot setpointSnapshot;
    if (registry.infoSnapshot(kSetpointName, setpointSnapshot)
        && setpointSnapshot.hasValue) {
      setpointTarget_ = std::clamp(setpointSnapshot.value, 0.0, 100.0);
    }
    setpointReadback_ += (setpointTarget_ - setpointReadback_) * 0.35;
    registry.publishValue(kReadbackName, setpointReadback_);
    registry.publishValue(kBitsName,
        static_cast<double>((static_cast<int>(phase_ * 11.0) & 0xff)));
    registry.publishEnumValue(kModeName, mode,
        {QStringLiteral("Off"), QStringLiteral("Standby"),
            QStringLiteral("On")});

    QVector<double> xValues;
    QVector<double> yValues;
    xValues.reserve(kProfilePointCount);
    yValues.reserve(kProfilePointCount);
    for (int i = 0; i < kProfilePointCount; ++i) {
      const double x = static_cast<double>(i);
      xValues.append(x);
      yValues.append(50.0 + 35.0 * std::sin(phase_ + x / 6.0));
    }
    registry.publishArrayValue(kProfileXName, xValues);
    registry.publishArrayValue(kProfileYName, yValues);

    QVector<double> heatmap;
    heatmap.reserve(kHeatmapWidth * kHeatmapHeight);
    for (int y = 0; y < kHeatmapHeight; ++y) {
      for (int x = 0; x < kHeatmapWidth; ++x) {
        const double dx = static_cast<double>(x) - 3.5;
        const double dy = static_cast<double>(y) - 3.5;
        heatmap.append(50.0 + 45.0 * std::sin(
            phase_ + std::sqrt(dx * dx + dy * dy)));
      }
    }
    registry.publishArrayValue(kHeatmapName, heatmap);
    registry.publishArrayValue(kWaterfallName, yValues);
  }

  static constexpr int kProfilePointCount = 64;
  static constexpr int kHeatmapWidth = 8;
  static constexpr int kHeatmapHeight = 8;
  static constexpr short kFloatingPrecision = 6;
  static inline const QString kWaveName =
      QStringLiteral("__qtedm_demo:wave");
  static inline const QString kRampName =
      QStringLiteral("__qtedm_demo:ramp");
  static inline const QString kBinaryName =
      QStringLiteral("__qtedm_demo:binary");
  static inline const QString kButtonName =
      QStringLiteral("__qtedm_demo:button");
  static inline const QString kToggleName =
      QStringLiteral("__qtedm_demo:toggle");
  static inline const QString kModeName =
      QStringLiteral("__qtedm_demo:mode");
  static inline const QString kTextName =
      QStringLiteral("__qtedm_demo:text");
  static inline const QString kSetpointName =
      QStringLiteral("__qtedm_demo:setpoint");
  static inline const QString kReadbackName =
      QStringLiteral("__qtedm_demo:readback");
  static inline const QString kBitsName =
      QStringLiteral("__qtedm_demo:bits");
  static inline const QString kProfileXName =
      QStringLiteral("__qtedm_demo:profile:x");
  static inline const QString kProfileYName =
      QStringLiteral("__qtedm_demo:profile:y");
  static inline const QString kHeatmapName =
      QStringLiteral("__qtedm_demo:heatmap");
  static inline const QString kWaterfallName =
      QStringLiteral("__qtedm_demo:waterfall");

  QVector<RegisteredChannel> registeredChannels_;
  QTimer timer_;
  double phase_ = 0.0;
  double setpointTarget_ = 42.0;
  double setpointReadback_ = 40.0;
};

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
constexpr int kMaxCharsInClientMessage = 20;

int ignoreXErrorHandler(Display *, XErrorEvent *)
{
  return 0;
}

QByteArray remotePropertyName(const CommandLineOptions &options)
{
  const char *suffix = options.observeOnly
      ? "_EXEC_READONLY_FIXED"
      : (options.startInExecuteMode ? "_EXEC_FIXED" : "_EDIT_FIXED");
  // Keep the X11 property names shared with MEDM 3.1.22 and earlier QtEDM builds.
  return QByteArray("MEDM030122") + suffix;
}

struct RemoteContext {
  RemoteMode mode = RemoteMode::kLocal;
  Display *display = nullptr;
  Window rootWindow = 0;
  Atom propertyAtom = 0;
  Window existingWindow = 0;
  Window hostWindow = 0;
  bool active = false;
  bool propertyRegistered = false;
};

bool sendRemoteRequestMessages(Display *display, Window targetWindow, Atom atom,
    const QString &fullPathName, const QString &macroString,
    const QString &geometryString)
{
  if (!display || targetWindow == 0 || atom == 0) {
    return false;
  }

  XClientMessageEvent clientMessageEvent;
  std::memset(&clientMessageEvent, 0, sizeof(clientMessageEvent));
  clientMessageEvent.type = ClientMessage;
  clientMessageEvent.serial = 0;
  clientMessageEvent.send_event = True;
  clientMessageEvent.display = display;
  clientMessageEvent.window = targetWindow;
  clientMessageEvent.message_type = atom;
  clientMessageEvent.format = 8;

  const QByteArray encoded = encodeRemoteDisplayRequest(
      fullPathName, macroString, geometryString);
  if (encoded.isEmpty()) {
    return false;
  }
  const QVector<QByteArray> chunks =
      chunkRemoteDisplayRequest(encoded, kMaxCharsInClientMessage);
  for (const QByteArray &chunk : chunks) {
    std::memcpy(clientMessageEvent.data.b, chunk.constData(),
        static_cast<size_t>(kMaxCharsInClientMessage));
    XSendEvent(display, targetWindow, True, NoEventMask,
        reinterpret_cast<XEvent *>(&clientMessageEvent));
  }
  XFlush(display);
  return true;
}

class RemoteRequestFilter : public QAbstractNativeEventFilter {
 public:
  using RequestHandler =
      std::function<void(const QString &, const QString &, const QString &)>;

  RemoteRequestFilter(Atom propertyAtom, Window hostWindow,
      RequestHandler handler)
    : propertyAtom_(propertyAtom)
    , hostWindow_(hostWindow)
    , handler_(std::move(handler))
  {}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  bool nativeEventFilter(const QByteArray &eventType, void *message,
      qintptr *result) override
#else
  bool nativeEventFilter(const QByteArray &eventType, void *message,
      long *result) override
#endif
  {
    Q_UNUSED(result);
    if (eventType != QByteArrayLiteral("xcb_generic_event_t")) {
      return false;
    }
    auto *genericEvent =
        static_cast<xcb_generic_event_t *>(message);
    const uint8_t responseType = genericEvent->response_type & ~0x80;
    if (responseType != XCB_CLIENT_MESSAGE) {
      return false;
    }
    auto *clientMessage =
        reinterpret_cast<xcb_client_message_event_t *>(genericEvent);
    if (clientMessage->type != propertyAtom_) {
      return false;
    }
    if (clientMessage->window != hostWindow_) {
      return false;
    }
    const QByteArray chunk(
        reinterpret_cast<const char *>(clientMessage->data.data8),
        kMaxCharsInClientMessage);
    const QVector<RemoteDisplayRequest> requests = decoder_.consume(chunk);
    for (const RemoteDisplayRequest &request : requests) {
      if (handler_) {
        handler_(request.filePath, request.macros, request.geometry);
      }
    }
    return false;
  }

 private:
  Atom propertyAtom_ = 0;
  Window hostWindow_ = 0;
  RequestHandler handler_;
  RemoteDisplayRequestDecoder decoder_;
};
#endif  // defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)

}  // namespace

int main(int argc, char *argv[])
{
  /* Initialize timing diagnostics as early as possible */
  QTEDM_TIMING_MARK("Entering main()");

  /* A Qt built with journald support sends warnings to the system journal
   * whenever stderr is not a terminal, so a QtEDM started from a script or
   * a menu showed none of them. Write them to stderr, as MEDM does its
   * messages, unless the environment chooses otherwise. */
  if (!qEnvironmentVariableIsSet("QT_FORCE_STDERR_LOGGING")) {
    qputenv("QT_FORCE_STDERR_LOGGING", "1");
  }
  /* Keep a copy of every warning for the Message Window, from the start. */
  MessageLog::installQtMessageHandler();

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  // High-DPI is on by default in Qt6
#else
  // Opt-in for sensible DPI scaling on Qt5
  QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
  QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif

  /* QApplication removes --session from the arguments. */
  const QStringList sessionArgs = sessionArguments(argc, argv);
  QTEDM_TIMING_MARK("Creating QApplication");
  QApplication app(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("QtEDM"));
  QCoreApplication::setOrganizationName(QStringLiteral("EPICS"));
  QTEDM_TIMING_MARK("QApplication created");
  Q_INIT_RESOURCE(icons);
  Q_INIT_RESOURCE(demo);

  const QStringList args = restoreSessionArguments(
      QCoreApplication::arguments(), sessionArgs);
  CommandLineOptions options = parseCommandLine(args);
  QTEDM_TIMING_MARK("Command line parsed");
  options.resolvedDisplayFiles = resolveDisplayArguments(options.displayFiles);
  const std::optional<GeometrySpec> geometrySpec =
      geometrySpecFromString(options.displayGeometry);
  if (options.testSave) {
    options.startInExecuteMode = false;
    options.remoteMode = RemoteMode::kLocal;
  }
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
  RemoteContext remoteContext;
  remoteContext.mode = options.remoteMode;
  std::unique_ptr<RemoteRequestFilter> remoteFilter;
#else
  if (options.remoteMode != RemoteMode::kLocal) {
    fprintf(stdout,
        "\nRemote control options are only supported on X11 platforms."
        " Proceeding in local mode.\n");
    fflush(stdout);
    options.remoteMode = RemoteMode::kLocal;
  }
#endif

  if (!options.invalidOption.isEmpty()) {
    fprintf(stderr, "\nInvalid option: %s\n",
        options.invalidOption.toLocal8Bit().constData());
    fflush(stderr);
  }

  if (options.showHelp) {
    printUsage(programName(args));
    return 0;
  }

  if (options.crashTest) {
    fprintf(stdout, "Forcing crash to test core dump generation...\n");
    fflush(stdout);
    volatile int *crash = nullptr;
    *crash = 42;  // Deliberate null pointer dereference
  }

  if (!options.macroString.isEmpty() && !options.startInExecuteMode) {
    fprintf(stdout, "\nIgnored -macro command line option\n"
                    "  (Only valid for Execute (-x) mode operation)\n");
    fflush(stdout);
    options.macroString.clear();
  }
  CursorUtils::setUseBigCursor(options.useBigMousePointer);

  if (!options.displayGeometry.isEmpty() && !options.displayFiles.isEmpty() &&
      !geometrySpec) {
    fprintf(stderr, "\nInvalid geometry: %s\n",
        options.displayGeometry.toLocal8Bit().constData());
    fflush(stderr);
    printUsage(programName(args));
    return 1;
  }

  if (options.testSave && options.resolvedDisplayFiles.isEmpty()) {
    fprintf(stderr, "\n-testSave requires at least one ADL file argument\n");
    fflush(stderr);
    return 1;
  }

  if (!options.testDumpStatePath.isEmpty() && !options.testSave
      && options.testExitAfterMs < 0) {
    fprintf(stderr,
        "\n-testDumpState requires -testExitAfterMs when not used with -testSave\n");
    fflush(stderr);
    return 1;
  }

  if (!options.testCaptureScreenshotPath.isEmpty()
      && options.testExitAfterMs < 0) {
    fprintf(stderr,
        "\n-testCaptureScreenshot requires -testExitAfterMs\n");
    fflush(stderr);
    return 1;
  }

  if (!options.testSavePvSnapshotPath.isEmpty()
      && options.testExitAfterMs < 0) {
    fprintf(stderr,
        "\n-testSavePvSnapshot requires -testExitAfterMs\n");
    fflush(stderr);
    return 1;
  }

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
  if (!options.showVersion && remoteContext.mode != RemoteMode::kLocal) {
    if (QGuiApplication::platformName() != QLatin1String("xcb")) {
      fprintf(stdout,
          "\nRemote control options require an X11 platform. Proceeding in local mode.\n");
      fflush(stdout);
      options.remoteMode = RemoteMode::kLocal;
      remoteContext.mode = RemoteMode::kLocal;
    } else {
      remoteContext.display = XOpenDisplay(nullptr);
      if (!remoteContext.display) {
        fprintf(stdout,
            "\nCannot access X11 display connection. Proceeding in local mode.\n");
        fflush(stdout);
        options.remoteMode = RemoteMode::kLocal;
        remoteContext.mode = RemoteMode::kLocal;
      } else {
        remoteContext.active = true;
        remoteContext.rootWindow = DefaultRootWindow(remoteContext.display);
        const QByteArray propertyName = remotePropertyName(options);
        remoteContext.propertyAtom = XInternAtom(remoteContext.display,
            propertyName.constData(), False);
        Atom type = 0;
        int format = 0;
        unsigned long nitems = 0;
        unsigned long bytesAfter = 0;
        unsigned char *propertyData = nullptr;
        Status status = XGetWindowProperty(remoteContext.display,
            remoteContext.rootWindow, remoteContext.propertyAtom, 0, PATH_MAX,
            False, AnyPropertyType, &type, &format, &nitems, &bytesAfter,
            &propertyData);
        if (status == Success && type != 0 && propertyData &&
            format == 32 && nitems > 0) {
          remoteContext.existingWindow =
              reinterpret_cast<Window *>(propertyData)[0];
        }
        if (propertyData) {
          XFree(propertyData);
        }

        bool attachToExisting =
            remoteContext.mode == RemoteMode::kAttach &&
            remoteContext.existingWindow != 0;
        if (attachToExisting) {
          XWindowAttributes attributes;
          auto previousHandler =
              XSetErrorHandler(ignoreXErrorHandler);
          Status attributeStatus = XGetWindowAttributes(remoteContext.display,
              remoteContext.existingWindow, &attributes);
          XSetErrorHandler(previousHandler);
          if (!attributeStatus) {
            /* Stale property from a previous QtEDM - continue silently */
          } else {
            if (options.resolvedDisplayFiles.isEmpty()) {
              fprintf(stdout,
                  "\nAborting: No valid display specified and already "
                  "a remote QtEDM running.\n");
              fprintf(stdout,
                  "(Use -local to not use existing QtEDM or be available as an existing QtEDM\n"
                  "  or -cleanup to set this QtEDM as the existing one)\n");
              fflush(stdout);
              return 0;
            }
            fprintf(stdout, "\nAttaching to existing QtEDM\n");
            bool allDispatched = true;
            for (const QString &resolved : options.resolvedDisplayFiles) {
              const bool dispatched = sendRemoteRequestMessages(remoteContext.display,
                  remoteContext.existingWindow, remoteContext.propertyAtom,
                  resolved, options.macroString, options.displayGeometry);
              if (!dispatched) allDispatched = false;
              fprintf(dispatched ? stdout : stderr,
                  dispatched ? "  Dispatched: %s\n" : "  Remote request too large or unavailable: %s\n",
                  resolved.toLocal8Bit().constData());
            }
            fprintf(stdout,
                "(Use -local to not use existing QtEDM or be available as an existing QtEDM\n"
                "  or -cleanup to set this QtEDM as the existing one)\n");
            fflush(stdout);
            if (remoteContext.display) {
              XCloseDisplay(remoteContext.display);
              remoteContext.display = nullptr;
            }
            return allDispatched ? 0 : 1;
          }
        }
      }
    }
  }
#endif

  if (options.showVersion) {
    fprintf(stdout, "\n%s\n\n", kQtEdmVersionString);
    fflush(stdout);
    return 0;
  }

  QTEDM_TIMING_MARK("Initializing fonts");
  if (options.displayFont.compare(QStringLiteral("scalable"), Qt::CaseInsensitive) == 0) {
    LegacyFonts::setWidgetDMAliasMode(LegacyFonts::WidgetDMAliasMode::kScalable);
  } else if (options.displayFont.isEmpty() ||
             options.displayFont.compare(QStringLiteral("alias"), Qt::CaseInsensitive) == 0) {
    LegacyFonts::setWidgetDMAliasMode(LegacyFonts::WidgetDMAliasMode::kFixed);
  } else {
    fprintf(stdout, "\nUnsupported display font specification: %s\n"
                    "  Falling back to alias fonts.\n",
        options.displayFont.toLocal8Bit().constData());
    fflush(stdout);
    LegacyFonts::setWidgetDMAliasMode(LegacyFonts::WidgetDMAliasMode::kFixed);
  }

  /* Over a network X connection Qt sends every repainted pixel, so repaint
   * no more than what changed. */
  UpdateCoordinator::instance().setRemoteDisplay(useRemoteDisplayPainting(
      options.remoteDisplay, QGuiApplication::platformName(),
      QString::fromLocal8Bit(qgetenv("DISPLAY"))));

  /* Initialize audit logging for control widget value changes */
  AuditLogger::instance().initialize(options.enableAuditLog);
  PvChannelManager::instance().setObserveOnly(options.observeOnly);
  QtedmPluginManager::instance().loadConfiguredPlugins();

  /* Start memory tracking if TRACK_MEM environment variable is set */
  if (MemoryTracker::instance().isEnabled()) {
    MemoryTracker::instance().start();
  }

  QTEDM_TIMING_MARK("Setting application style");
  if (auto *fusionStyle =
          QStyleFactory::create(QStringLiteral("Fusion"))) {
    app.setStyle(fusionStyle);
  }

  QTEDM_TIMING_MARK("Creating application palette");
  /* Create a complete palette to ensure QtEDM looks the same regardless of
   * the user's desktop theme (dark mode, light mode, etc.) */
  const QColor backgroundColor(0xb0, 0xc3, 0xca);
  const QColor highlightColor = backgroundColor.lighter(120);
  const QColor midHighlightColor = backgroundColor.lighter(108);
  const QColor shadowColor = backgroundColor.darker(120);
  const QColor midShadowColor = backgroundColor.darker(140);
  const QColor disabledTextColor(0x64, 0x64, 0x64);
  const QColor selectionColor(0x30, 0x80, 0xc0);
  const QColor linkColor(0x00, 0x00, 0xff);

  /* Start with a fresh palette rather than inheriting from system theme */
  QPalette palette;
  palette.setColor(QPalette::Window, backgroundColor);
  palette.setColor(QPalette::WindowText, Qt::black);
  palette.setColor(QPalette::Base, backgroundColor);
  palette.setColor(QPalette::AlternateBase, backgroundColor);
  palette.setColor(QPalette::Text, Qt::black);
  palette.setColor(QPalette::Button, backgroundColor);
  palette.setColor(QPalette::ButtonText, Qt::black);
  palette.setColor(QPalette::Light, highlightColor);
  palette.setColor(QPalette::Midlight, midHighlightColor);
  palette.setColor(QPalette::Dark, shadowColor);
  palette.setColor(QPalette::Mid, midShadowColor);
  palette.setColor(QPalette::Shadow, Qt::black);
  palette.setColor(QPalette::Highlight, selectionColor);
  palette.setColor(QPalette::HighlightedText, Qt::white);
  palette.setColor(QPalette::Link, linkColor);
  palette.setColor(QPalette::LinkVisited, linkColor.darker(120));
  palette.setColor(QPalette::ToolTipBase, QColor(0xff, 0xff, 0xdc));
  palette.setColor(QPalette::ToolTipText, Qt::black);
#if QT_VERSION >= QT_VERSION_CHECK(5, 12, 0)
  palette.setColor(QPalette::PlaceholderText, disabledTextColor);
#endif
  palette.setColor(QPalette::BrightText, Qt::white);

  /* Disabled state */
  palette.setColor(QPalette::Disabled, QPalette::Window, backgroundColor);
  palette.setColor(QPalette::Disabled, QPalette::WindowText, disabledTextColor);
  palette.setColor(QPalette::Disabled, QPalette::Base, backgroundColor);
  palette.setColor(QPalette::Disabled, QPalette::Text, disabledTextColor);
  palette.setColor(QPalette::Disabled, QPalette::Button, backgroundColor);
  palette.setColor(QPalette::Disabled, QPalette::ButtonText, disabledTextColor);
  palette.setColor(QPalette::Disabled, QPalette::Highlight, shadowColor);
  palette.setColor(QPalette::Disabled, QPalette::HighlightedText, disabledTextColor);

  /* Apply palette to entire application before creating any widgets */
  app.setPalette(palette);
  QTEDM_TIMING_MARK("Application palette applied");

  /*
   * Preload the small legacy-font set after installing the application style.
   * Several embedded bitmap faces share family metadata, so registering them
   * lazily can make font selection depend on the order widgets are created.
   * Preloading also avoids a second, deferred family-alias scan on Cocoa.
   */
  LegacyFonts::all();

  const QFont fixed10Font = LegacyFonts::fontOrDefault(
      QStringLiteral("widgetDM_10"),
      QFontDatabase::systemFont(QFontDatabase::FixedFont));
  app.setFont(fixed10Font);

  const QFont fixed13Font = LegacyFonts::fontOrDefault(
      QStringLiteral("miscFixed13"), fixed10Font);
  QTEDM_TIMING_MARK("Fonts configured");

  QTEDM_TIMING_MARK("Creating main window");
  QMainWindow win;
  win.setObjectName("QtedmMainWindow");
  win.setWindowTitle("QtEDM");
  win.setPalette(palette);

  QTEDM_TIMING_MARK("Setting up menu bar");
  auto *menuBar = win.menuBar();
  menuBar->setAutoFillBackground(true);
  menuBar->setPalette(palette);
  menuBar->setFont(fixed13Font);

  auto *fileMenu = menuBar->addMenu("&File");
  fileMenu->setFont(fixed13Font);
  auto *newAct = fileMenu->addAction("&New");
  newAct->setShortcut(QKeySequence::New);
  auto *openAct = fileMenu->addAction("&Open...");
  openAct->setShortcut(QKeySequence::Open);
  auto *importAct = fileMenu->addAction("&Import Display...");
  auto *saveAct = fileMenu->addAction("&Save");
  saveAct->setShortcut(QKeySequence::Save);
  auto *saveAsAct = fileMenu->addAction("Save &As...");
  auto *closeAct = fileMenu->addAction("&Close");
  fileMenu->addSeparator();
  auto *saveSessionAct = fileMenu->addAction("Save &Session...");
  auto *restoreSessionAct = fileMenu->addAction("&Restore Session...");
  fileMenu->addSeparator();
  auto *saveSnapshotAct = fileMenu->addAction("Save PV S&napshot...");
  auto *restoreSnapshotAct =
      fileMenu->addAction("&Compare / Restore PV Snapshot...");
  fileMenu->addSeparator();
  auto *printSetupAct = fileMenu->addAction("Print Set&up...");
  auto *printAct = fileMenu->addAction("&Print");
  printAct->setShortcut(QKeySequence::Print);
  fileMenu->addSeparator();
  auto *exitAct = fileMenu->addAction("E&xit");
  exitAct->setShortcut(QKeySequence::Quit);
  QObject::connect(exitAct, &QAction::triggered, &app, &QApplication::quit);
  saveAct->setEnabled(false);
  saveAsAct->setEnabled(false);
  closeAct->setEnabled(false);

  auto *editMenu = menuBar->addMenu("&Edit");
  editMenu->setFont(fixed13Font);
  auto *undoAct = editMenu->addAction("&Undo");
  undoAct->setShortcut(QKeySequence::Undo);
  undoAct->setEnabled(false);
  auto *redoAct = editMenu->addAction("&Redo");
  redoAct->setShortcut(QKeySequence::Redo);
  redoAct->setEnabled(false);
  editMenu->addSeparator();
  auto *cutAct = editMenu->addAction("Cu&t");
  cutAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_X));
  auto *copyAct = editMenu->addAction("&Copy");
  copyAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_C));
  auto *pasteAct = editMenu->addAction("&Paste");
  pasteAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_V));
  editMenu->addSeparator();
  auto *raiseAct = editMenu->addAction("&Raise");
  auto *lowerAct = editMenu->addAction("&Lower");
  editMenu->addSeparator();
  auto *groupAct = editMenu->addAction("&Group");
  auto *ungroupAct = editMenu->addAction("&Ungroup");
  editMenu->addSeparator();
  auto *alignMenu = editMenu->addMenu("&Align");
  alignMenu->setFont(fixed13Font);
  auto *alignLeftAct = alignMenu->addAction("&Left");
  auto *alignHorizontalCenterAct = alignMenu->addAction("&Horizontal Center");
  auto *alignRightAct = alignMenu->addAction("&Right");
  auto *alignTopAct = alignMenu->addAction("&Top");
  auto *alignVerticalCenterAct = alignMenu->addAction("&Vertical Center");
  auto *alignBottomAct = alignMenu->addAction("&Bottom");
  auto *positionToGridAct = alignMenu->addAction("Position to &Grid");
  auto *edgesToGridAct = alignMenu->addAction("Ed&ges to Grid");

  auto *spaceMenu = editMenu->addMenu("Space &Evenly");
  spaceMenu->setFont(fixed13Font);
  auto *spaceHorizontalAct = spaceMenu->addAction("&Horizontal");
  auto *spaceVerticalAct = spaceMenu->addAction("&Vertical");
  auto *space2DAct = spaceMenu->addAction("&2-D");

  auto *centerMenu = editMenu->addMenu("&Center");
  centerMenu->setFont(fixed13Font);
  auto *centerHorizontalAct =
      centerMenu->addAction("&Horizontally in Display");
  auto *centerVerticalAct =
      centerMenu->addAction("&Vertically in Display");
  auto *centerBothAct = centerMenu->addAction("&Both");

  auto *orientMenu = editMenu->addMenu("&Orient");
  orientMenu->setFont(fixed13Font);
  auto *flipHorizontalAct = orientMenu->addAction("Flip &Horizontally");
  auto *flipVerticalAct = orientMenu->addAction("Flip &Vertically");
  auto *rotateClockwiseAct = orientMenu->addAction("Rotate &Clockwise");
  auto *rotateCounterclockwiseAct =
      orientMenu->addAction("Rotate &Counterclockwise");

  auto *sizeMenu = editMenu->addMenu("&Size");
  sizeMenu->setFont(fixed13Font);
  auto *sameSizeAct = sizeMenu->addAction("&Same Size");
  auto *textToContentsAct = sizeMenu->addAction("Text to &Contents");

  auto *gridMenu = editMenu->addMenu("&Grid");
  gridMenu->setFont(fixed13Font);
  auto *toggleGridAct = gridMenu->addAction("Toggle Show &Grid");
  auto *toggleSnapAct = gridMenu->addAction("Toggle &Snap To Grid");
  auto *gridSpacingAct = gridMenu->addAction("Grid &Spacing...");
  toggleGridAct->setCheckable(true);
  toggleSnapAct->setCheckable(true);

  editMenu->addSeparator();
  auto *unselectAct = editMenu->addAction("U&nselect");
  auto *selectAllAct = editMenu->addAction("Select &All");
  auto *selectDisplayAct = editMenu->addAction("Select &Display");
  editMenu->addSeparator();
  auto *findOutliersAct = editMenu->addAction("Find &Outliers");
  auto *refreshAct = editMenu->addAction("&Refresh");
  auto *editSummaryAct = editMenu->addAction("Edit &Summary...");

  editMenu->setEnabled(false);
  editMenu->menuAction()->setEnabled(false);

  auto *viewMenu = menuBar->addMenu("&View");
  viewMenu->setFont(fixed13Font);
  auto *messageWindowAct = viewMenu->addAction("&Message Window");
  auto *statisticsWindowAct = viewMenu->addAction("&Statistics Window");
  auto *viewDisplayListAct = viewMenu->addAction("&Display List");
  auto *findPvAct = viewMenu->addAction("&Find PV...");
  findPvAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_F));
  auto *auditLogAct = viewMenu->addAction("&Audit Logs...");

  auto *palettesMenu = menuBar->addMenu("&Palettes");
  palettesMenu->setFont(fixed13Font);
  auto *objectPaletteAct = palettesMenu->addAction("&Object");
  palettesMenu->addAction("&Resource");
  palettesMenu->addAction("&Color");
  palettesMenu->setEnabled(false);
  palettesMenu->menuAction()->setEnabled(false);

  auto *helpMenu = menuBar->addMenu("&Help");
  helpMenu->setFont(fixed13Font);
  auto *overviewAct = helpMenu->addAction("Help &Topics");
  overviewAct->setObjectName(QStringLiteral("helpTopicsAction"));
  auto helpKeys = QKeySequence::keyBindings(QKeySequence::HelpContents);
  if (!helpKeys.contains(QKeySequence(Qt::Key_F1))) {
    helpKeys.append(QKeySequence(Qt::Key_F1));
  }
  overviewAct->setShortcuts(helpKeys);
  QObject::connect(overviewAct, &QAction::triggered, &win,
      [&win]() {
        showQtEdmHelp(&win, QStringLiteral("Introduction"));
      });
  auto *shortcutsAct = helpMenu->addAction("&Keyboard Shortcuts");
  shortcutsAct->setObjectName(QStringLiteral("keyboardShortcutsAction"));
  QObject::connect(shortcutsAct, &QAction::triggered, &win, [&win]() {
    showQtEdmHelp(&win, QStringLiteral("KeyboardShortcuts"));
  });
  auto *onlineManualAct = helpMenu->addAction("&Online Manual");
  onlineManualAct->setObjectName(QStringLiteral("onlineManualAction"));
  QObject::connect(onlineManualAct, &QAction::triggered, &win, []() {
    QDesktopServices::openUrl(
        QUrl(QStringLiteral("https://ops.aps.anl.gov/manuals/QtEDM/")));
  });
  helpMenu->addSeparator();
  auto *demoAct = helpMenu->addAction("&Demo");
  helpMenu->addSeparator();
  auto *onVersionAct = helpMenu->addAction("&About QtEDM");
  onVersionAct->setObjectName(QStringLiteral("aboutAction"));
  QObject::connect(onVersionAct, &QAction::triggered, &win,
      [&win]() {
        showQtEdmAbout(&win);
      });
  QTEDM_TIMING_MARK("Menus created");

  auto *central = new QWidget;
  central->setObjectName("mainBB");
  central->setAutoFillBackground(true);
  central->setPalette(palette);
  central->setBackgroundRole(QPalette::Window);

  auto *layout = new QVBoxLayout;
  layout->setContentsMargins(10, 8, 10, 10);
  layout->setSpacing(10);

  auto *modePanel = new QFrame;
  modePanel->setFrameShape(QFrame::Panel);
  modePanel->setFrameShadow(QFrame::Sunken);
  modePanel->setLineWidth(2);
  modePanel->setMidLineWidth(1);
  modePanel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
  modePanel->setAutoFillBackground(true);
  modePanel->setPalette(palette);
  modePanel->setBackgroundRole(QPalette::Button);

  auto *panelLayout = new QVBoxLayout(modePanel);
  panelLayout->setContentsMargins(12, 8, 12, 12);
  panelLayout->setSpacing(6);
  QTEDM_TIMING_MARK("Mode panel frame created");

  auto *modeBox = new QGroupBox("Mode");
  modeBox->setFont(fixed13Font);
  modeBox->setAutoFillBackground(true);
  modeBox->setPalette(palette);
  modeBox->setBackgroundRole(QPalette::Window);
  modeBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  modeBox->setStyleSheet(
      "QGroupBox { border: 2px groove palette(mid); margin-top: 0.8em;"
      " padding: 6px 12px 8px 12px; }"
      " QGroupBox::title { subcontrol-origin: margin; left: 10px;"
      " padding: 0 4px; }");
  QTEDM_TIMING_MARK("Mode group box styled");

  auto *modeLayout = new QHBoxLayout;
  modeLayout->setContentsMargins(12, 8, 12, 8);
  modeLayout->setSpacing(14);
  auto *editModeButton = new QRadioButton("Edit");
  auto *executeModeButton = new QRadioButton("Execute");
  editModeButton->setFont(fixed13Font);
  executeModeButton->setFont(fixed13Font);
  modeLayout->addWidget(editModeButton);
  modeLayout->addWidget(executeModeButton);
  auto *modeButtonsWidget = new QWidget;
  modeButtonsWidget->setLayout(modeLayout);
  auto *executeOnlyLabel = new QLabel(options.observeOnly
      ? QStringLiteral("Execute-Only — OBSERVE ONLY")
      : QStringLiteral("Execute-Only"));
  executeOnlyLabel->setFont(fixed13Font);
  executeOnlyLabel->setAlignment(Qt::AlignCenter);
  if (options.observeOnly) {
    executeOnlyLabel->setStyleSheet(
        QStringLiteral("QLabel { color: #8b0000; font-weight: bold; }"));
    executeOnlyLabel->setToolTip(QStringLiteral(
        "CA, PVA, soft-PV, and plugin-provider writes, snapshot restores, "
        "and shell commands are blocked."));
  }
  auto *executeOnlyWidget = new QWidget;
  auto *executeOnlyLayout = new QHBoxLayout(executeOnlyWidget);
  executeOnlyLayout->setContentsMargins(12, 8, 12, 8);
  executeOnlyLayout->addStretch();
  executeOnlyLayout->addWidget(executeOnlyLabel, 0, Qt::AlignCenter);
  executeOnlyLayout->addStretch();
  QTEDM_TIMING_MARK("Mode panel controls created");
  auto *modeStack = new QStackedLayout;
  modeStack->setContentsMargins(0, 0, 0, 0);
  modeStack->addWidget(modeButtonsWidget);
  modeStack->addWidget(executeOnlyWidget);
  modeBox->setLayout(modeStack);
  QTEDM_TIMING_MARK("Mode panel created");

  QTEDM_TIMING_MARK("Creating display state");
  auto state = std::make_shared<DisplayState>();
  state->mainWindow = &win;
  state->observeOnly = options.observeOnly;
  auto *mainWindowController = new MainWindowController(&win,
      std::weak_ptr<DisplayState>(state));
  win.installEventFilter(mainWindowController);
  auto updateMenus = std::make_shared<std::function<void()>>();
  state->updateMenus = updateMenus;
  QTEDM_TIMING_MARK("Display state created");

// ===========================================================================
// ADL-COMPATIBLE FEATURE ENHANCEMENTS (maintain MEDM file compatibility)
// ===========================================================================

//TODO: Implement plot crosshairs showing coordinates at cursor position.
//TODO: Add bezier curve support to polyline elements.
//TODO: Implement arc fill patterns (pie slice vs. chord fill styles).
//TODO: Implement embedded composite editing (edit children in place).
//TODO: Add composite file browser for selecting .adl files as composites.
//TODO: Implement "Flatten Composite" to inline composite contents.
//TODO: Add "Create Composite from Selection" with optional file save.

// ===========================================================================
// EXTENDED FUNCTIONALITY (new features, but ADL round-trip safe)
// ===========================================================================

//TODO: Add 2D contour / heatmap widget (like sddscontour) for SDDS or array PVs.
//TODO: Implement vector/arrow field widget for displaying field maps or quiver data.
//TODO: Add spectrogram / FFT display widget for frequency-domain visualization.
//TODO: Create scrolling log or mini-alarm panel widget with timestamps.
//TODO: Implement modern toggle switch and pushbutton styles (with LED indicators).
//TODO: Implement logarithmic slider / knob for wide dynamic-range parameters.
//TODO: Create rotary knob / dial widget for continuous analog setpoints.
//TODO: Implement PV table / matrix editor widget for grouped parameter control.
//TODO: Implement alarm summary / banner widget showing active alarms inline.
//TODO: Add PV tree / hierarchical browser widget for structured PV navigation.
//TODO: Implement SDDS table viewer widget for displaying tabular SDDS datasets.
//TODO: Add SDDS plot widget for static or live plotting of SDDS data columns.
//TODO: Create lattice / beamline schematic widget for visualizing beamline elements.
//TODO: Implement PV waveform scope widget for fast waveform diagnostics.

// ===========================================================================
// INFRASTRUCTURE AND INTEGRATION
// ===========================================================================

//TODO: Implement dockable layouts so operators can rearrange displays.
//TODO: Add CSS .opi import and additional caQtDM custom-widget mappings.
//TODO: Add compressed areaDetector codecs and CA waveform-image compatibility.
//TODO: Implement versioned schema system for forward/backward compatibility.
//TODO: Add macro inheritance for related displays (pass parent macros).
//TODO: Implement display preloading for frequently-used related displays.
//TODO: Add command-line batch mode for automated display testing.
//TODO: Implement accessibility features (screen reader, high contrast).
//TODO: Add touch-screen friendly controls (larger hit targets, gestures).
//TODO: Add multi-monitor support with display placement preferences.
//TODO: Implement network-based display serving (load ADL from URL).




  state->raiseMessageWindow = options.raiseMessageWindow;
  QPointer<ObjectPaletteDialog> objectPaletteDialog;
  QPointer<StatisticsWindow> statisticsWindow;
  QPointer<AuditLogViewerDialog> auditLogViewer;

  /* The Message Window is created when the first message arrives or when
   * the user asks for it, whichever is first. It has no parent, so it is
   * owned here. The guard stops the log calling back before the window
   * and the other locals go away. */
  std::unique_ptr<MessageWindow> messageWindow;
  struct MessageListenerGuard
  {
    ~MessageListenerGuard() { MessageLog::clearListener(); }
  } messageListenerGuard;
  auto ensureMessageWindow = [&, palette, fixed13Font,
      fixed10Font]() -> MessageWindow * {
    if (!messageWindow) {
      messageWindow = std::make_unique<MessageWindow>(palette, fixed13Font,
          fixed10Font, &win);
      messageWindow->setRaiseOnImportant(state->raiseMessageWindow);
      messageWindow->setRaiseOnImportantChanged([state](bool enabled) {
        state->raiseMessageWindow = enabled;
      });
      messageWindow->syncFromLog();
    }
    return messageWindow.get();
  };
  QObject::connect(messageWindowAct, &QAction::triggered, &win,
      [&]() {
        MessageWindow *window = ensureMessageWindow();
        window->syncFromLog();
        window->showAndRaise();
      });
  MessageLog::setListener([&]() {
    ensureMessageWindow()->handleNewMessages();
  });

  QObject::connect(viewDisplayListAct, &QAction::triggered, &win,
      [&, palette, fixed13Font]() {
        if (!state->displayListDialog) {
          state->displayListDialog = new DisplayListDialog(palette, fixed13Font,
              std::weak_ptr<DisplayState>(state), &win);
        }
        if (auto *dialog = state->displayListDialog.data()) {
          dialog->showAndRaise();
        }
      });

  QObject::connect(findPvAct, &QAction::triggered, &win,
      [&, palette, fixed13Font]() {
        if (!state->findPvDialog) {
          state->findPvDialog = new FindPvDialog(palette, fixed13Font,
              std::weak_ptr<DisplayState>(state), &win);
        }
        if (auto *dialog = state->findPvDialog.data()) {
          dialog->showAndRaise();
        }
      });

  QObject::connect(auditLogAct, &QAction::triggered, &win,
      [&, palette, fixed13Font]() {
        if (!auditLogViewer) {
          auditLogViewer = new AuditLogViewerDialog(palette, fixed13Font,
              &win);
        }
        if (auditLogViewer) {
          auditLogViewer->showAndRaise();
        }
      });

  QObject::connect(objectPaletteAct, &QAction::triggered, &win,
      [&, palette, fixed13Font, fixed10Font]() {
        if (!objectPaletteDialog) {
          objectPaletteDialog = new ObjectPaletteDialog(palette, fixed13Font,
              fixed10Font, std::weak_ptr<DisplayState>(state), &win);
        }
        if (objectPaletteDialog) {
          objectPaletteDialog->showAndRaise();
        }
      });

  QObject::connect(statisticsWindowAct, &QAction::triggered, &win,
      [&, palette, fixed13Font, fixed10Font]() {
        if (!statisticsWindow) {
          statisticsWindow = new StatisticsWindow(palette, fixed13Font,
              fixed10Font, &win);
        }
        if (statisticsWindow) {
          statisticsWindow->showAndRaise();
        }
      });

  QObject::connect(saveAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->save();
        }
      });
  QObject::connect(saveSnapshotAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->savePvSnapshot();
        }
      });
  QObject::connect(restoreSnapshotAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->compareAndRestorePvSnapshot();
        }
      });
  QObject::connect(printSetupAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->showPrintSetup();
        } else if (!state->displays.isEmpty()) {
          if (auto firstDisplay = state->displays.first().data()) {
            firstDisplay->showPrintSetup();
          }
        }
      });
  QObject::connect(printAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->printDisplay();
        } else if (!state->displays.isEmpty()) {
          if (auto firstDisplay = state->displays.first().data()) {
            firstDisplay->printDisplay();
          }
        }
      });
  QObject::connect(undoAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->triggerUndo();
        }
      });
  QObject::connect(redoAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->triggerRedo();
        }
      });
  QObject::connect(cutAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->triggerCutFromMenu();
        }
      });
  QObject::connect(copyAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->triggerCopyFromMenu();
        }
      });
  QObject::connect(pasteAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->triggerPasteFromMenu();
        }
      });
  QObject::connect(raiseAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->raiseSelection();
        }
      });
  QObject::connect(lowerAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->lowerSelection();
        }
      });
  QObject::connect(groupAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->triggerGroupFromMenu();
        }
      });
  QObject::connect(ungroupAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->triggerUngroupFromMenu();
        }
      });
  QObject::connect(alignLeftAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->alignSelectionLeft();
        }
      });
  QObject::connect(alignHorizontalCenterAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->alignSelectionHorizontalCenter();
        }
      });
  QObject::connect(alignRightAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->alignSelectionRight();
        }
      });
  QObject::connect(alignTopAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->alignSelectionTop();
        }
      });
  QObject::connect(alignVerticalCenterAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->alignSelectionVerticalCenter();
        }
      });
  QObject::connect(alignBottomAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->alignSelectionBottom();
        }
      });
  QObject::connect(positionToGridAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->alignSelectionPositionToGrid();
        }
      });
  QObject::connect(edgesToGridAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->alignSelectionEdgesToGrid();
        }
      });
  QObject::connect(spaceHorizontalAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->spaceSelectionHorizontal();
        }
      });
  QObject::connect(spaceVerticalAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->spaceSelectionVertical();
        }
      });
  QObject::connect(space2DAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->spaceSelection2D();
        }
      });
  QObject::connect(centerHorizontalAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->centerSelectionHorizontallyInDisplay();
        }
      });
  QObject::connect(centerVerticalAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->centerSelectionVerticallyInDisplay();
        }
      });
  QObject::connect(centerBothAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->centerSelectionInDisplayBoth();
        }
      });
  QObject::connect(flipHorizontalAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->orientSelectionFlipHorizontal();
        }
      });
  QObject::connect(flipVerticalAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->orientSelectionFlipVertical();
        }
      });
  QObject::connect(rotateClockwiseAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->rotateSelectionClockwise();
        }
      });
  QObject::connect(rotateCounterclockwiseAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->rotateSelectionCounterclockwise();
        }
      });
  QObject::connect(sameSizeAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->sizeSelectionSameSize();
        }
      });
  QObject::connect(textToContentsAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->sizeSelectionTextToContents();
        }
      });
  QObject::connect(toggleGridAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->setGridOn(!active->isGridOn());
        }
      });
  QObject::connect(toggleSnapAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->setSnapToGrid(!active->isSnapToGridEnabled());
        }
      });
  QObject::connect(gridSpacingAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->promptForGridSpacing();
        }
      });
  QObject::connect(unselectAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->clearSelection();
        }
      });
  QObject::connect(selectAllAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->selectAllElements();
        }
      });
  QObject::connect(selectDisplayAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->selectDisplayElement();
        }
      });
  QObject::connect(findOutliersAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->findOutliers();
        }
      });
  QObject::connect(refreshAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->refreshDisplayView();
        }
      });
  QObject::connect(editSummaryAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->showEditSummaryDialog();
        }
      });
  QObject::connect(saveAsAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->saveAs();
        }
      });
  QObject::connect(closeAct, &QAction::triggered, &win,
      [state]() {
        if (auto active = state->activeDisplay.data()) {
          active->close();
        }
      });

  QPalette displayPalette = palette;
  const QColor displayBackgroundColor(0xbb, 0xbb, 0xbb);
  displayPalette.setColor(QPalette::Window, displayBackgroundColor);
  displayPalette.setColor(QPalette::Base, displayBackgroundColor);
  displayPalette.setColor(QPalette::AlternateBase, displayBackgroundColor);
  displayPalette.setColor(QPalette::Button, displayBackgroundColor);
  displayPalette.setColor(QPalette::Disabled, QPalette::Window,
      displayBackgroundColor);
  displayPalette.setColor(QPalette::Disabled, QPalette::Base,
      displayBackgroundColor);
  displayPalette.setColor(QPalette::Disabled, QPalette::AlternateBase,
      displayBackgroundColor);
  displayPalette.setColor(QPalette::Disabled, QPalette::Button,
      displayBackgroundColor);

  *updateMenus = [state, editMenu, palettesMenu, newAct, saveAct, saveAsAct,
    closeAct, undoAct, redoAct, cutAct, copyAct, pasteAct, raiseAct, lowerAct, groupAct,
    ungroupAct, alignLeftAct, alignHorizontalCenterAct, alignRightAct,
    alignTopAct, alignVerticalCenterAct, alignBottomAct, positionToGridAct,
    edgesToGridAct, spaceHorizontalAct, spaceVerticalAct, space2DAct,
    centerHorizontalAct, centerVerticalAct, centerBothAct,
    flipHorizontalAct, flipVerticalAct, rotateClockwiseAct,
    rotateCounterclockwiseAct, sameSizeAct, textToContentsAct, toggleGridAct, toggleSnapAct,
    gridSpacingAct, unselectAct, selectAllAct, selectDisplayAct,
    findOutliersAct, refreshAct, editSummaryAct,
    &objectPaletteDialog]() {
    auto &displays = state->displays;
    for (auto it = displays.begin(); it != displays.end();) {
      if (it->isNull()) {
        it = displays.erase(it);
      } else {
        ++it;
      }
    }

    if (!state->activeDisplay.isNull()) {
      bool found = false;
      for (const auto &display : displays) {
        if (display == state->activeDisplay) {
          found = true;
          break;
        }
      }
      if (!found) {
        state->activeDisplay.clear();
      }
    }

    DisplayWindow *active = state->activeDisplay.data();
    if (!active) {
      for (auto it = displays.crbegin(); it != displays.crend(); ++it) {
        if (!it->isNull()) {
          active = it->data();
          state->activeDisplay = active;
          break;
        }
      }
    }

    const bool hasDisplay = !displays.isEmpty();
    const bool enableEditing = hasDisplay && state->editMode;
    const bool canEditActive = enableEditing && active;

    editMenu->setEnabled(enableEditing);
    editMenu->menuAction()->setEnabled(enableEditing);
    palettesMenu->setEnabled(enableEditing);
    palettesMenu->menuAction()->setEnabled(enableEditing);
    newAct->setEnabled(state->editMode);
    saveAct->setEnabled(canEditActive && active->isDirty());
    saveAsAct->setEnabled(canEditActive);
    closeAct->setEnabled(active);
    QString undoTextLabel = QStringLiteral("&Undo");
    bool enableUndo = false;
    if (canEditActive && active) {
      if (auto *stack = active->undoStack()) {
        if (stack->canUndo()) {
          enableUndo = true;
          const QString stackText = stack->undoText();
          if (!stackText.isEmpty()) {
            undoTextLabel = QStringLiteral("&Undo %1").arg(stackText);
          }
        }
      }
    }
    undoAct->setEnabled(enableUndo);
    undoAct->setText(undoTextLabel);
    QString redoTextLabel = QStringLiteral("&Redo");
    bool enableRedo = false;
    if (canEditActive && active) {
      if (auto *stack = active->undoStack()) {
        if (stack->canRedo()) {
          enableRedo = true;
          const QString stackText = stack->redoText();
          if (!stackText.isEmpty()) {
            redoTextLabel = QStringLiteral("&Redo %1").arg(stackText);
          }
        }
      }
    }
    redoAct->setEnabled(enableRedo);
    redoAct->setText(redoTextLabel);
    const bool hasSelection = canEditActive && active
        && active->hasCopyableSelection();
    cutAct->setEnabled(hasSelection);
    copyAct->setEnabled(hasSelection);
    const bool canPaste = canEditActive && active && active->canPaste();
    pasteAct->setEnabled(canPaste);
    const bool canRaise = canEditActive && active && active->canRaiseSelection();
    const bool canLower = canEditActive && active && active->canLowerSelection();
    raiseAct->setEnabled(canRaise);
    lowerAct->setEnabled(canLower);
    const bool canGroup = canEditActive && active && active->canGroupSelection();
    toggleGridAct->setEnabled(canEditActive);
    toggleGridAct->setChecked(canEditActive && active && active->isGridOn());
    toggleSnapAct->setEnabled(canEditActive);
    toggleSnapAct->setChecked(canEditActive && active && active->isSnapToGridEnabled());
    gridSpacingAct->setEnabled(canEditActive);
    const bool canUngroup = canEditActive && active && active->canUngroupSelection();
    groupAct->setEnabled(canGroup);
    ungroupAct->setEnabled(canUngroup);
    const bool canAlign = canEditActive && active && active->canAlignSelection();
    alignLeftAct->setEnabled(canAlign);
    alignHorizontalCenterAct->setEnabled(canAlign);
    alignRightAct->setEnabled(canAlign);
    alignTopAct->setEnabled(canAlign);
    alignVerticalCenterAct->setEnabled(canAlign);
    alignBottomAct->setEnabled(canAlign);
    const bool canAlignToGrid = canEditActive && active
        && active->canAlignSelectionToGrid();
    positionToGridAct->setEnabled(canAlignToGrid);
    edgesToGridAct->setEnabled(canAlignToGrid);
    const bool canSpace = canEditActive && active
        && active->canSpaceSelection();
    const bool canSpace2D = canEditActive && active
        && active->canSpaceSelection2D();
    spaceHorizontalAct->setEnabled(canSpace);
    spaceVerticalAct->setEnabled(canSpace);
    space2DAct->setEnabled(canSpace2D);
    const bool canCenter = canEditActive && active
        && active->canCenterSelection();
    centerHorizontalAct->setEnabled(canCenter);
    centerVerticalAct->setEnabled(canCenter);
    centerBothAct->setEnabled(canCenter);
    const bool canOrient = canEditActive && active
        && active->canOrientSelection();
    flipHorizontalAct->setEnabled(canOrient);
    flipVerticalAct->setEnabled(canOrient);
    rotateClockwiseAct->setEnabled(canOrient);
    rotateCounterclockwiseAct->setEnabled(canOrient);
    const bool canSizeSame = canEditActive && active
        && active->canSizeSelectionSameSize();
    const bool canSizeContents = canEditActive && active
        && active->canSizeSelectionTextToContents();
    sameSizeAct->setEnabled(canSizeSame);
    textToContentsAct->setEnabled(canSizeContents);
    const bool canOperateSelection = canEditActive && active;
    unselectAct->setEnabled(canOperateSelection);
    selectAllAct->setEnabled(canOperateSelection);
    selectDisplayAct->setEnabled(canOperateSelection);
    findOutliersAct->setEnabled(canOperateSelection);
    refreshAct->setEnabled(canOperateSelection);
    editSummaryAct->setEnabled(canOperateSelection);

    if (auto *dialog = state->displayListDialog.data()) {
      dialog->handleStateChanged();
    }
    if (objectPaletteDialog) {
      objectPaletteDialog->refreshSelectionFromState();
    }
  };

  auto registerDisplayWindow = [state, updateMenus, &win](
      DisplayWindow *displayWin) {
    state->displays.append(displayWin);
    displayWin->syncCreateCursor();

    QObject::connect(displayWin, &QObject::destroyed, &win,
        [state, updateMenus,
            displayPtr = QPointer<DisplayWindow>(displayWin)]() {
          if (state) {
            if (state->activeDisplay == displayPtr) {
              state->activeDisplay.clear();
            }
            /* Explicitly remove this display from the list. We cannot rely on
             * QPointer::isNull() here because the destroyed signal is emitted
             * BEFORE QPointers are nullified (during QObject destructor).
             * We must compare pointers directly. */
            auto &displays = state->displays;
            for (auto it = displays.begin(); it != displays.end(); ++it) {
              if (*it == displayPtr) {
                displays.erase(it);
                break;
              }
            }
            bool hasLiveDisplay = false;
            for (auto &display : state->displays) {
              if (!display.isNull()) {
                hasLiveDisplay = true;
                break;
              }
            }
            if (!hasLiveDisplay) {
              state->createTool = CreateTool::kNone;
            }
          }
          if (updateMenus && *updateMenus) {
            (*updateMenus)();
          }
        });

    QTEDM_TIMING_MARK("Showing display window");
    displayWin->show();
    activateWindowWhenExposed(displayWin);
    QTEDM_TIMING_MARK("Entering execute mode for display");
    if (state->editMode) {
      displayWin->handleEditModeChanged(true);
    } else {
      QPointer<DisplayWindow> delayedDisplay(displayWin);
      runWhenWindowExposed(displayWin,
          [stateWeak = std::weak_ptr<DisplayState>(state), delayedDisplay]() {
            if (auto locked = stateWeak.lock();
                locked && !locked->editMode && delayedDisplay) {
              delayedDisplay->handleEditModeChanged(false);
            }
          });
    }
    QTEDM_TIMING_MARK("Display window ready");

    if (updateMenus && *updateMenus) {
      (*updateMenus)();
    }
  };

  SessionManager sessionManager;
  auto availableScreens = []() {
    QList<QPair<QString, QRect>> screens;
    for (QScreen *screen : QGuiApplication::screens()) {
      if (screen) {
        screens.append(qMakePair(screen->name(), screen->availableGeometry()));
      }
    }
    return screens;
  };

  auto restoreSession =
      [state, &win, displayPalette, &palette, fixed10Font, fixed13Font,
          registerDisplayWindow, &sessionManager, availableScreens](
          const QString &name, bool interactive) {
        QList<DisplayWindow *> restored;
        QtEdmSessionLoadResult result = sessionManager.load(name);
        if (!result.ok()) {
          if (interactive) {
            QMessageBox::critical(&win, QStringLiteral("Restore Session"),
                result.error);
          } else {
            fprintf(stderr, "QtEDM session restore failed: %s\n",
                result.error.toLocal8Bit().constData());
            fflush(stderr);
          }
          return restored;
        }

        QStringList warnings = result.warnings;
        for (const QtEdmSessionWindow &saved : result.session.windows) {
          QFileInfo info(saved.displayPath);
          if (!info.exists() || !info.isFile()
              || !saved.displayPath.endsWith(
                  QStringLiteral(".adl"), Qt::CaseInsensitive)) {
            warnings.append(QStringLiteral("Omitted missing or invalid display: %1")
                .arg(saved.displayPath));
            continue;
          }
          auto *displayWin = new DisplayWindow(displayPalette, palette,
              fixed10Font, fixed13Font,
              std::weak_ptr<DisplayState>(state));
          QString loadError;
          if (!displayWin->loadFromFile(
                  info.absoluteFilePath(), &loadError, saved.macros)) {
            warnings.append(QStringLiteral("Omitted %1: %2")
                .arg(saved.displayPath,
                    loadError.isEmpty() ? QStringLiteral("load failed")
                                        : loadError));
            delete displayWin;
            continue;
          }
          const QRect safeGeometry = SessionManager::clampGeometryToScreens(
              saved.geometry, saved.screenName, availableScreens());
          displayWin->setGeometry(safeGeometry);
          if (!saved.activeTabId.isEmpty()
              && !displayWin->setActiveTabbedPageId(saved.activeTabId)) {
            warnings.append(QStringLiteral(
                "Display %1 no longer contains tab '%2'; its default tab was used.")
                .arg(saved.displayPath, saved.activeTabId));
          }
          registerDisplayWindow(displayWin);
          /*
           * loadFromFile schedules a final ADL-size correction for ordinary
           * launches. Reapply the explicitly requested session geometry after
           * that correction so restored window sizes are not replaced by the
           * display's authored size.
           */
          QPointer<DisplayWindow> geometryTarget(displayWin);
          QTimer::singleShot(100, displayWin,
              [geometryTarget, safeGeometry]() {
                if (DisplayWindow *window = geometryTarget.data()) {
                  window->setGeometry(safeGeometry);
                }
              });
          restored.append(displayWin);
        }

        if (!warnings.isEmpty()) {
          const QString message = warnings.join(QLatin1Char('\n'));
          if (interactive) {
            QMessageBox::warning(&win, QStringLiteral("Restore Session"),
                QStringLiteral("The session was restored with omissions:\n\n%1")
                    .arg(message));
          } else {
            fprintf(stderr, "QtEDM session restore warnings:\n%s\n",
                message.toLocal8Bit().constData());
            fflush(stderr);
          }
        }
        if (interactive && !restored.isEmpty()) {
          QMessageBox::information(&win, QStringLiteral("Restore Session"),
              QStringLiteral("Restored %1 display window(s) from session “%2”.")
                  .arg(restored.size()).arg(name));
        }
        return restored;
      };

  QObject::connect(saveSessionAct, &QAction::triggered, &win,
      [state, &win, &sessionManager]() {
        bool accepted = false;
        const QString name = QInputDialog::getText(&win,
            QStringLiteral("Save Session"), QStringLiteral("Session name:"),
            QLineEdit::Normal, QString(), &accepted).trimmed();
        if (!accepted) {
          return;
        }
        QtEdmSession session;
        session.name = name;
        for (const QPointer<DisplayWindow> &pointer : state->displays) {
          DisplayWindow *display = pointer.data();
          if (!display || display->filePath().isEmpty()) {
            continue;
          }
          QtEdmSessionWindow saved;
          saved.displayPath = display->filePath();
          saved.macros = display->macroDefinitions();
          saved.geometry = display->geometry();
          saved.screenName = display->screen()
              ? display->screen()->name() : QString();
          saved.activeTabId = display->activeTabbedPageId();
          saved.editMode = state->editMode;
          session.windows.append(saved);
        }
        QString error;
        if (!sessionManager.save(session, &error)) {
          QMessageBox::critical(&win, QStringLiteral("Save Session"), error);
          return;
        }
        QMessageBox::information(&win, QStringLiteral("Save Session"),
            QStringLiteral("Saved session “%1” with %2 display window(s).")
                .arg(session.name).arg(session.windows.size()));
      });

  QObject::connect(restoreSessionAct, &QAction::triggered, &win,
      [state, &win, &sessionManager, restoreSession, executeModeButton]() {
        const QStringList names = sessionManager.sessionNames();
        if (names.isEmpty()) {
          QMessageBox::information(&win, QStringLiteral("Restore Session"),
              QStringLiteral("No saved QtEDM sessions were found."));
          return;
        }
        bool accepted = false;
        const QString name = QInputDialog::getItem(&win,
            QStringLiteral("Restore Session"), QStringLiteral("Session:"),
            names, 0, false, &accepted);
        if (!accepted || name.isEmpty()) {
          return;
        }
        if (state->editMode) {
          executeModeButton->setChecked(true);
        }
        restoreSession(name, true);
      });

  /* Set up drag-and-drop support for .adl files on main window */
  mainWindowController->setDisplayWindowFactory(
      [displayPalette, &palette, fixed10Font, fixed13Font](
          std::weak_ptr<DisplayState> weakState) -> DisplayWindow * {
        return new DisplayWindow(displayPalette, palette,
            fixed10Font, fixed13Font, weakState);
      });
  mainWindowController->setDisplayWindowRegistrar(registerDisplayWindow);

  QObject::connect(demoAct, &QAction::triggered, &win,
      [state, &win, displayPalette, &palette, fixed10Font, fixed13Font,
          registerDisplayWindow]() {
        auto *displayWin = new DisplayWindow(displayPalette, palette,
            fixed10Font, fixed13Font, std::weak_ptr<DisplayState>(state));
        new DemoSoftPvDriver(displayWin);

        QString errorMessage;
        if (!displayWin->loadFromFile(
                QStringLiteral(":/demo/QtEDM_Demo.adl"), &errorMessage)) {
          const QString message = errorMessage.isEmpty()
              ? QStringLiteral("Failed to open the QtEDM demo display.")
              : errorMessage;
          QMessageBox::critical(&win, QStringLiteral("Demo"), message);
          delete displayWin;
          return;
        }

        registerDisplayWindow(displayWin);
        QPointer<DisplayWindow> delayedDemo(displayWin);
        runWhenWindowExposed(displayWin, [delayedDemo]() {
          if (delayedDemo) {
            delayedDemo->enterExecuteMode();
          }
        });
      });

  QObject::connect(newAct, &QAction::triggered, &win,
      [state, displayPalette, fixed10Font, &palette, fixed13Font,
          registerDisplayWindow]() {
        if (!state->editMode) {
          return;
        }

        auto *displayWin = new DisplayWindow(displayPalette, palette,
            fixed10Font, fixed13Font, std::weak_ptr<DisplayState>(state));
        registerDisplayWindow(displayWin);
      });

  QObject::connect(openAct, &QAction::triggered, &win,
      [state, &win, displayPalette, &palette, fixed10Font, fixed13Font,
          registerDisplayWindow]() {
        static QString lastDirectory;
  QFileDialog dialog(&win, QStringLiteral("Open Display"));
  dialog.setOption(QFileDialog::DontUseNativeDialog, true);
        dialog.setAcceptMode(QFileDialog::AcceptOpen);
        dialog.setFileMode(QFileDialog::ExistingFile);
        dialog.setNameFilters({
            QStringLiteral("MEDM Display Files (*.adl)"),
            QStringLiteral("All Files (*)")});
        dialog.setWindowFlag(Qt::WindowStaysOnTopHint, true);
        dialog.setModal(true);
        dialog.setWindowModality(Qt::ApplicationModal);
        if (!lastDirectory.isEmpty()) {
          dialog.setDirectory(lastDirectory);
        }

        if (dialog.exec() != QDialog::Accepted) {
          return;
        }

        const QString selected = dialog.selectedFiles().value(0);
        if (selected.isEmpty()) {
          return;
        }

        lastDirectory = QFileInfo(selected).absolutePath();

        QString errorMessage;
        auto *displayWin = new DisplayWindow(displayPalette, palette,
            fixed10Font, fixed13Font, std::weak_ptr<DisplayState>(state));
        if (!displayWin->loadFromFile(selected, &errorMessage)) {
          const QString message = errorMessage.isEmpty()
              ? QStringLiteral("Failed to open display:\n%1").arg(selected)
              : errorMessage;
          QMessageBox::critical(&win, QStringLiteral("Open Display"),
              message);
          delete displayWin;
          return;
        }

        registerDisplayWindow(displayWin);
      });

  QObject::connect(importAct, &QAction::triggered, &win,
      [state, &win, displayPalette, &palette, fixed10Font, fixed13Font,
          registerDisplayWindow]() {
        const QString input = QFileDialog::getOpenFileName(&win,
            QStringLiteral("Import caQtDM / Qt Designer Display"), QString(),
            QStringLiteral("Qt Designer UI Files (*.ui);;All Files (*)"));
        if (input.isEmpty()) {
          return;
        }
        const QFileInfo inputInfo(input);
        const QString suggested = inputInfo.absoluteDir().filePath(
            inputInfo.completeBaseName() + QStringLiteral(".adl"));
        const QString output = QFileDialog::getSaveFileName(&win,
            QStringLiteral("Save Imported QtEDM Display"), suggested,
            QStringLiteral("MEDM Display Files (*.adl)"));
        if (output.isEmpty()) {
          return;
        }

        DisplayConversionOptions conversion;
        conversion.inputPath = input;
        conversion.outputPath = output;
        const DisplayConversionResult result =
            DisplayConverter::convert(conversion);
        if (!result.success) {
          QMessageBox::critical(&win, QStringLiteral("Import Display"),
              result.error);
          return;
        }

        QString loadError;
        auto *displayWin = new DisplayWindow(displayPalette, palette,
            fixed10Font, fixed13Font, std::weak_ptr<DisplayState>(state));
        if (!displayWin->loadFromFile(result.outputPath, &loadError)) {
          delete displayWin;
          QMessageBox::critical(&win, QStringLiteral("Import Display"),
              loadError.isEmpty()
                  ? QStringLiteral("The converted display could not be opened.")
                  : loadError);
          return;
        }
        registerDisplayWindow(displayWin);
        if (!state->editMode) {
          displayWin->enterExecuteMode();
        }

        QMessageBox message(
            result.hasWarnings ? QMessageBox::Warning
                               : QMessageBox::Information,
            QStringLiteral("Import Display"),
            result.hasWarnings
                ? QStringLiteral(
                      "The display was imported with warnings. "
                      "Unsupported objects are visible placeholders.")
                : QStringLiteral("The display was imported successfully."),
            QMessageBox::Ok, &win);
        message.setInformativeText(QStringLiteral(
            "Converted display: %1\nReport: %2\nPreserved source: %3")
            .arg(result.outputPath, result.reportPath,
                result.sourceCopyPath));
        message.exec();
      });

  QObject::connect(editModeButton, &QRadioButton::toggled, &win,
      [state, updateMenus, mainWindowController](bool checked) {
        state->editMode = checked;
        if (!checked) {
          state->createTool = CreateTool::kNone;
          for (auto &display : state->displays) {
            if (!display.isNull()) {
              display->handleEditModeChanged(checked);
              display->clearSelection();
              display->syncCreateCursor();
            }
          }
        } else {
          for (auto &display : state->displays) {
            if (!display.isNull()) {
              display->handleEditModeChanged(checked);
              display->syncCreateCursor();
            }
          }
        }
        if (updateMenus && *updateMenus) {
          (*updateMenus)();
        }
        mainWindowController->reactivateActiveDisplayAfterModeChange();
      });
  editModeButton->setChecked(true);
  modeStack->setCurrentWidget(modeButtonsWidget);
  if (options.startInExecuteMode) {
    executeModeButton->setChecked(true);
    editModeButton->setEnabled(false);
    executeModeButton->setEnabled(false);
    modeStack->setCurrentWidget(executeOnlyWidget);
  }

  if (updateMenus && *updateMenus) {
    (*updateMenus)();
  }

  panelLayout->addWidget(modeBox);

  layout->addWidget(modePanel, 0, Qt::AlignLeft);
  layout->addStretch();

  central->setLayout(layout);
  win.setCentralWidget(central);

  /* Opens a display that another QtEDM asked for with -attach. Defined
   * for every platform so that all of them compile it; only X11 has the
   * means to deliver a request. */
  auto remoteHandler =
      [state, displayPalette, &palette, fixed10Font, fixed13Font, &win,
          registerDisplayWindow](const QString &filename,
              const QString &macroString, const QString &geometryString) {
        fprintf(stdout, "\nFile Dispatch Request:\n");
        if (!filename.isEmpty()) {
          fprintf(stdout, "  filename = %s\n",
              filename.toLocal8Bit().constData());
        }
        if (!macroString.isEmpty()) {
          fprintf(stdout, "  macro = %s\n",
              macroString.toLocal8Bit().constData());
        }
        if (!geometryString.isEmpty()) {
          fprintf(stdout, "  geometry = %s\n",
              geometryString.toLocal8Bit().constData());
        }
        fflush(stdout);

        const QString resolved = resolveDisplayFile(filename);
        if (resolved.isEmpty()) {
          fprintf(stderr, "\nCannot access file: %s\n",
              filename.toLocal8Bit().constData());
          fflush(stderr);
          return;
        }

        const MacroMap macros = parseMacroDefinitionString(macroString);
        /* MEDM raises a display that is already open with these
         * parameters; a launcher button pressed again must not pile up
         * copies of it. */
        if (DisplayWindow *existing =
                DisplayWindow::findOpenDisplay(*state, resolved, macros)) {
          fprintf(stdout,
              "  Found existing display with same parameters\n");
          fflush(stdout);
          existing->bringToFront();
          return;
        }
        auto *displayWin = new DisplayWindow(displayPalette, palette,
            fixed10Font, fixed13Font,
            std::weak_ptr<DisplayState>(state));
        QString errorMessage;
        if (!displayWin->loadFromFile(resolved, &errorMessage, macros)) {
          const QString message = errorMessage.isEmpty()
              ? QStringLiteral("Failed to open display:\n%1").arg(resolved)
              : errorMessage;
          QMessageBox::critical(&win, QStringLiteral("Open Display"),
              message);
          delete displayWin;
          return;
        }

        if (!geometryString.isEmpty()) {
          const auto spec = geometrySpecFromString(geometryString);
          if (spec) {
            applyCommandLineGeometry(displayWin, *spec);
          } else {
            fprintf(stderr, "\nInvalid geometry: %s\n",
                geometryString.toLocal8Bit().constData());
            fflush(stderr);
          }
        }

        registerDisplayWindow(displayWin);
      };
  Q_UNUSED(remoteHandler);

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
  if (remoteContext.active) {
    remoteContext.hostWindow = static_cast<Window>(win.winId());
    XChangeProperty(remoteContext.display, remoteContext.rootWindow,
        remoteContext.propertyAtom, XA_WINDOW, 32, PropModeReplace,
        reinterpret_cast<const unsigned char *>(&remoteContext.hostWindow), 1);
    XFlush(remoteContext.display);
    remoteContext.propertyRegistered = true;
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &win,
        [remote = &remoteContext]() {
          if (remote->display && remote->propertyRegistered) {
            XDeleteProperty(remote->display, remote->rootWindow,
                remote->propertyAtom);
            XFlush(remote->display);
            remote->propertyRegistered = false;
          }
        });
    remoteFilter = std::make_unique<RemoteRequestFilter>(
        remoteContext.propertyAtom, remoteContext.hostWindow, remoteHandler);
    if (QCoreApplication *core = QCoreApplication::instance()) {
      core->installNativeEventFilter(remoteFilter.get());
    }
  }
#endif

  QTEDM_TIMING_MARK("Preparing to load display files");
  const MacroMap macroDefinitions = parseMacroDefinitionString(options.macroString);
  bool loadedAnyDisplay = false;
  DisplayWindow *testSaveWindow = nullptr;
  DisplayWindow *testCaptureWindow = nullptr;

  if (!options.sessionName.isEmpty()) {
    const QList<DisplayWindow *> restored =
        restoreSession(options.sessionName, false);
    if (!restored.isEmpty()) {
      loadedAnyDisplay = true;
      testSaveWindow = restored.first();
      testCaptureWindow = restored.first();
    }
  }

  if (!options.resolvedDisplayFiles.isEmpty()) {
    QTEDM_TIMING_MARK_COUNT("Display files to load", options.resolvedDisplayFiles.size());
    for (const QString &resolved : options.resolvedDisplayFiles) {
      QTEDM_TIMING_MARK_DETAIL("Creating DisplayWindow for", resolved);
      auto *displayWin = new DisplayWindow(displayPalette, palette,
          fixed10Font, fixed13Font, std::weak_ptr<DisplayState>(state));
      QTEDM_TIMING_MARK_DETAIL("Loading ADL file", resolved);
      QString errorMessage;
      if (!displayWin->loadFromFile(resolved, &errorMessage, macroDefinitions)) {
        const QString message = errorMessage.isEmpty()
            ? QStringLiteral("Failed to open display:\n%1").arg(resolved)
            : errorMessage;
        QMessageBox::critical(&win, QStringLiteral("Open Display"),
            message);
        delete displayWin;
        continue;
      }
      if (!options.testActiveTabId.isEmpty()) {
        displayWin->setActiveTabbedPageId(options.testActiveTabId);
      }
      QTEDM_TIMING_MARK("ADL file loaded successfully");
      if (geometrySpec) {
        applyCommandLineGeometry(displayWin, *geometrySpec);
      }
      QTEDM_TIMING_MARK("Registering display window");
      registerDisplayWindow(displayWin);
      QTEDM_TIMING_MARK("Display window registered");
      loadedAnyDisplay = true;
      if (!testSaveWindow) {
        testSaveWindow = displayWin;
      }
      if (!testCaptureWindow) {
        testCaptureWindow = displayWin;
      }
      if (options.testSave) {
        break;
      }
    }
  }

  if (!options.testReadyFilePath.isEmpty() && loadedAnyDisplay) {
    auto *readyTimer = new QTimer(&app);
    readyTimer->setInterval(25);
    QObject::connect(readyTimer, &QTimer::timeout, &app,
        [readyTimer, state, readyPath = options.testReadyFilePath,
            actionsPath = options.testActionsPath]() {
          if (!areDisplaysReadyForAutomation(state)) {
            return;
          }
          readyTimer->stop();
          QString errorMessage;
          if (!actionsPath.isEmpty()
              && !applyTestActionsFile(actionsPath, state, &errorMessage)) {
            fprintf(stderr, "\n%s\n",
                errorMessage.toLocal8Bit().constData());
            fflush(stderr);
            QCoreApplication::exit(1);
            return;
          }
          if (!writeReadyFile(readyPath, &errorMessage)) {
            fprintf(stderr, "\n%s\n", errorMessage.toLocal8Bit().constData());
            fflush(stderr);
            QCoreApplication::exit(1);
          }
        });
    QTimer::singleShot(0, readyTimer, [readyTimer]() {
      readyTimer->start();
    });
  }

  if (options.testSave) {
    if (!testSaveWindow) {
      fprintf(stderr, "\nFailed to load ADL file for -testSave\n");
      fflush(stderr);
      return 1;
    }
    QPointer<DisplayWindow> target(testSaveWindow);
    QTimer::singleShot(0, &win, [target, options]() {
      const QString outputPath = options.testSaveOutputPath;
      if (DisplayWindow *window = target.data()) {
        if (!window->saveToPath(outputPath)) {
          fprintf(stderr, "\nFailed to save display to %s\n",
              outputPath.toLocal8Bit().constData());
          fflush(stderr);
          QCoreApplication::exit(1);
          return;
        }
      } else {
        fprintf(stderr, "\nDisplay window unavailable for test save\n");
        fflush(stderr);
        QCoreApplication::exit(1);
        return;
      }
      QCoreApplication::exit(0);
    });
  } else if (options.testExitAfterMs >= 0) {
    if (!options.resolvedDisplayFiles.isEmpty() && !loadedAnyDisplay) {
      fprintf(stderr, "\nFailed to load display file for automated test run\n");
      fflush(stderr);
      return 1;
    }
    QPointer<DisplayWindow> captureTarget(testCaptureWindow);
    if (options.testRetryConnectionsEveryMs > 0 && captureTarget) {
      /* Chooses Retry Connections over and over, so that a test can take
       * an IOC away and bring it back while channels are being replaced. */
      auto *retryTimer = new QTimer(&app);
      retryTimer->setInterval(options.testRetryConnectionsEveryMs);
      QObject::connect(retryTimer, &QTimer::timeout, &app,
          [captureTarget]() {
            if (captureTarget) {
              captureTarget->retryChannelConnections();
            }
          });
      retryTimer->start();
    }
    QTimer::singleShot(options.testExitAfterMs, &app,
        [state, dumpPath = options.testDumpStatePath,
            capturePath = options.testCaptureScreenshotPath,
            snapshotPath = options.testSavePvSnapshotPath,
            captureTarget, &messageWindow]() {
          QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
          QCoreApplication::processEvents();
          if (!capturePath.isEmpty()) {
            if (!captureTarget) {
              fprintf(stderr,
                  "\nDisplay window unavailable for test screenshot\n");
              fflush(stderr);
              QCoreApplication::exit(1);
              return;
            }
            if (!captureTarget->saveScreenshotToPath(capturePath)) {
              fprintf(stderr, "\nFailed to capture screenshot to %s\n",
                  capturePath.toLocal8Bit().constData());
              fflush(stderr);
              QCoreApplication::exit(1);
              return;
            }
          }
          if (!snapshotPath.isEmpty()) {
            /* The same capture as File > Save PV Snapshot, without its
             * file dialog. */
            QString errorMessage;
            if (!captureTarget
                || !captureTarget->savePvSnapshotToPath(snapshotPath,
                       nullptr, &errorMessage)) {
              fprintf(stderr, "\nFailed to save PV snapshot to %s: %s\n",
                  snapshotPath.toLocal8Bit().constData(),
                  errorMessage.toLocal8Bit().constData());
              fflush(stderr);
              QCoreApplication::exit(1);
              return;
            }
          }
          if (!dumpPath.isEmpty()) {
            QString errorMessage;
            if (!writeTestStateFile(dumpPath, state, messageWindow.get(),
                    &errorMessage)) {
              fprintf(stderr, "\n%s\n",
                  errorMessage.toLocal8Bit().constData());
              fflush(stderr);
              QCoreApplication::exit(1);
              return;
            }
          }
          QCoreApplication::exit(0);
    });
  }

  win.adjustSize();
  win.setFixedSize(win.sizeHint());
  const bool minimizeMainWindow =
      options.startInExecuteMode && loadedAnyDisplay;
  if (minimizeMainWindow) {
    /* Placed first, as MEDM's iconic main shell is ("Medm.geometry: -5+5"):
     * without a window manager nothing minimizes it, and at (0,0) it covered
     * the displays opened there. Restored later, it opens at the top right. */
    positionWindowTopRight(&win, kMainWindowRightMargin, kMainWindowTopMargin);
    win.showMinimized();
  } else {
    win.show();
    positionWindowTopRight(&win, kMainWindowRightMargin, kMainWindowTopMargin);
    QTimer::singleShot(0, &win,
        [&, rightMargin = kMainWindowRightMargin,
            topMargin = kMainWindowTopMargin]() {
          positionWindowTopRight(&win, rightMargin, topMargin);
        });
  }
  QTEDM_TIMING_MARK("Starting event loop");
  const int exitCode = app.exec();
  QTEDM_TIMING_MARK("Event loop exited");
  MessageLog::clearListener();
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
  if (remoteFilter) {
    if (QCoreApplication *core = QCoreApplication::instance()) {
      core->removeNativeEventFilter(remoteFilter.get());
    }
    remoteFilter.reset();
  }
  if (remoteContext.display) {
    if (remoteContext.propertyRegistered) {
      XDeleteProperty(remoteContext.display, remoteContext.rootWindow,
          remoteContext.propertyAtom);
      XFlush(remoteContext.display);
      remoteContext.propertyRegistered = false;
    }
    XCloseDisplay(remoteContext.display);
    remoteContext.display = nullptr;
  }
#endif
  return exitCode;
}
