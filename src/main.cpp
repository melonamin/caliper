/**
 * @fileoverview Entry point: CLI, single-instance lock, layer-shell overlay.
 *
 * The POSIX signal plumbing and layer-shell setup are adapted from omasnap
 * (https://github.com/tobi/omasnap), MIT licensed.
 */
#include "capture.hpp"
#include "control.hpp"
#include "edges.hpp"
#include "loupe.hpp"
#include "measure.hpp"
#include "overlay.hpp"
#include "settings.hpp"
#include "persistent.hpp"
#include "theme.hpp"

#include <LayerShellQt/Window>

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QLockFile>
#include <QProcess>
#include <QThread>
#include <QScreen>
#include <QSocketNotifier>
#include <QWindow>

#include <cerrno>
#include <csignal>
#include <sys/types.h>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

namespace {

/**
 * Turns SIGINT/SIGTERM into a queued quit. The overlay holds the keyboard
 * exclusively, so without this a Ctrl-C in the launching terminal would leave
 * a full-screen surface up with no way to dismiss it.
 */
class PosixSignalNotifier final : public QObject {
public:
  explicit PosixSignalNotifier(QObject *parent = nullptr) : QObject(parent) {
    if (::socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0,
                     fds_) != 0)
      return; // Default signal disposition stays in effect.
    signalFd_ = fds_[0];

    struct sigaction sa{};
    sa.sa_handler = [](int) {
      const int savedErrno = errno;
      const char byte = 1;
      const int fd = signalFd_;
      if (fd >= 0)
        static_cast<void>(::write(fd, &byte, sizeof(byte)));
      errno = savedErrno;
    };
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigintInstalled_ = ::sigaction(SIGINT, &sa, &previousSigint_) == 0;
    sigtermInstalled_ = ::sigaction(SIGTERM, &sa, &previousSigterm_) == 0;
    if (!sigintInstalled_ && !sigtermInstalled_) {
      closeSockets();
      return;
    }

    notifier_ = new QSocketNotifier(fds_[1], QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, [this] {
      notifier_->setEnabled(false);
      char bytes[32];
      while (::read(fds_[1], bytes, sizeof(bytes)) > 0) {
      }
      QCoreApplication::quit();
    });
  }

  ~PosixSignalNotifier() override {
    if (sigintInstalled_)
      ::sigaction(SIGINT, &previousSigint_, nullptr);
    if (sigtermInstalled_)
      ::sigaction(SIGTERM, &previousSigterm_, nullptr);
    closeSockets();
  }

private:
  void closeSockets() {
    signalFd_ = -1;
    for (int &fd : fds_) {
      if (fd >= 0) {
        ::close(fd);
        fd = -1;
      }
    }
  }

  static inline int fds_[2]{-1, -1};
  static inline volatile sig_atomic_t signalFd_ = -1;
  struct sigaction previousSigint_{};
  struct sigaction previousSigterm_{};
  bool sigintInstalled_ = false;
  bool sigtermInstalled_ = false;
  QSocketNotifier *notifier_ = nullptr;
};

/** Captures once and reports what landed, without showing anything. */
int runProbe() {
  CaptureData capture;
  QString error;
  if (!captureFocusedMonitor(capture, error)) {
    std::fprintf(stderr, "%s\n", qPrintable(error));
    return 1;
  }

  QJsonObject report;
  report[QStringLiteral("monitor")] = capture.monitor.name;
  report[QStringLiteral("x")] = capture.monitor.geometry.x();
  report[QStringLiteral("y")] = capture.monitor.geometry.y();
  report[QStringLiteral("logicalWidth")] = capture.monitor.geometry.width();
  report[QStringLiteral("logicalHeight")] = capture.monitor.geometry.height();
  report[QStringLiteral("scale")] = capture.monitor.scale;
  report[QStringLiteral("capturedWidth")] = capture.source.width();
  report[QStringLiteral("capturedHeight")] = capture.source.height();
  report[QStringLiteral("workspace")] = capture.monitor.workspaceId;
  QPoint cursor;
  QString cursorError;
  if (probeCursorPosition(cursor, cursorError)) {
    report[QStringLiteral("cursorX")] = cursor.x();
    report[QStringLiteral("cursorY")] = cursor.y();
  }
  std::printf("%s\n",
              QJsonDocument(report).toJson(QJsonDocument::Compact).constData());
  return 0;
}

/**
 * Captures and reports what sits under one point, without showing anything.
 * Scriptable on its own, and the only way to check detection against real
 * screen content rather than a synthetic frame.
 */
int runMeasureAt(const QString &spec, Tolerance tolerance) {
  const QStringList parts = spec.split(QLatin1Char(','));
  bool xOk = false;
  bool yOk = false;
  const int x = parts.size() == 2 ? parts.at(0).trimmed().toInt(&xOk) : 0;
  const int y = parts.size() == 2 ? parts.at(1).trimmed().toInt(&yOk) : 0;
  if (!xOk || !yOk) {
    std::fprintf(stderr, "--measure-at wants logical coordinates as X,Y\n");
    return 2;
  }

  CaptureData capture;
  QString error;
  if (!captureFocusedMonitor(capture, error)) {
    std::fprintf(stderr, "%s\n", qPrintable(error));
    return 1;
  }

  // The point arrives in the layout coordinates hyprctl speaks, matching what
  // the overlay would see from the pointer.
  const QPointF local(x - capture.monitor.geometry.x(),
                      y - capture.monitor.geometry.y());
  const QPointF device = capture.toDevice(local);
  const SnapResult snapped =
      snapRect(capture.source, QPoint(qFloor(device.x()), qFloor(device.y())),
               tolerance);

  QJsonObject report;
  report[QStringLiteral("monitor")] = capture.monitor.name;
  report[QStringLiteral("tolerance")] = toleranceName(tolerance);
  report[QStringLiteral("deviceX")] = qFloor(device.x());
  report[QStringLiteral("deviceY")] = qFloor(device.y());
  report[QStringLiteral("valid")] = snapped.valid;
  report[QStringLiteral("enclosed")] = snapped.enclosed();
  report[QStringLiteral("x")] = snapped.rect.x();
  report[QStringLiteral("y")] = snapped.rect.y();
  report[QStringLiteral("width")] = snapped.rect.width();
  report[QStringLiteral("height")] = snapped.rect.height();
  report[QStringLiteral("pixels")] =
      formatSize(snapped.rect, capture, Unit::DevicePixels);
  report[QStringLiteral("points")] =
      formatSize(snapped.rect, capture, Unit::LogicalPoints);
  std::printf("%s\n",
              QJsonDocument(report).toJson(QJsonDocument::Compact).constData());
  return snapped.valid ? 0 : 1;
}

/** Reports the colour of one screen pixel, optionally copying it. */
int runColorAt(const QString &spec, bool copy, bool asRgb) {
  const QStringList parts = spec.split(QLatin1Char(','));
  bool xOk = false;
  bool yOk = false;
  const int x = parts.size() == 2 ? parts.at(0).trimmed().toInt(&xOk) : 0;
  const int y = parts.size() == 2 ? parts.at(1).trimmed().toInt(&yOk) : 0;
  if (!xOk || !yOk) {
    std::fprintf(stderr, "--color-at wants logical coordinates as X,Y\n");
    return 2;
  }

  CaptureData capture;
  QString error;
  if (!captureFocusedMonitor(capture, error)) {
    std::fprintf(stderr, "%s\n", qPrintable(error));
    return 1;
  }

  const QPointF local(x - capture.monitor.geometry.x(),
                      y - capture.monitor.geometry.y());
  const QPointF device = capture.toDevice(local);
  const QColor color =
      sampleColor(capture.source, QPoint(qFloor(device.x()), qFloor(device.y())));
  if (!color.isValid()) {
    std::fprintf(stderr, "%d,%d is not on monitor %s\n", x, y,
                 qPrintable(capture.monitor.name));
    return 1;
  }

  if (copy) {
    const QString text = asRgb ? formatRgb(color) : formatHex(color);
    QString copyError;
    if (!copyTextToClipboard(text, copyError)) {
      std::fprintf(stderr, "%s\n", qPrintable(copyError));
      return 1;
    }
  }

  QJsonObject report;
  report[QStringLiteral("hex")] = formatHex(color);
  report[QStringLiteral("rgb")] = formatRgb(color);
  report[QStringLiteral("r")] = color.red();
  report[QStringLiteral("g")] = color.green();
  report[QStringLiteral("b")] = color.blue();
  report[QStringLiteral("deviceX")] = qFloor(device.x());
  report[QStringLiteral("deviceY")] = qFloor(device.y());
  report[QStringLiteral("copied")] = copy;
  std::printf("%s\n",
              QJsonDocument(report).toJson(QJsonDocument::Compact).constData());
  return 0;
}

/**
 * Starts the tools instance and waits for it to answer. A keybind should place
 * a guide whether or not anything is running yet; making the user start the
 * tools first is ceremony that serves nobody.
 */
bool startToolsAndWait(QString &error) {
  if (!QProcess::startDetached(QCoreApplication::applicationFilePath(),
                               {QStringLiteral("tools")})) {
    error = QStringLiteral("Could not start the tools instance");
    return false;
  }
  QElapsedTimer clock;
  clock.start();
  while (clock.elapsed() < 4000) {
    if (controlServerRunning())
      return true;
    QThread::msleep(50);
  }
  error = QStringLiteral("The tools instance did not come up");
  return false;
}

/**
 * Takes the single-instance lock, clearing one left behind by a process that
 * is no longer running.
 *
 * A killed instance leaves its lock file on disk, and with stale detection off
 * Qt will not reclaim it — so one crash would wedge the app permanently. The
 * owner's liveness is the honest test, since a long measuring session is a
 * perfectly good reason for a lock to be old.
 */
bool acquireInstanceLock(QLockFile &lock) {
  if (lock.tryLock(0))
    return true;

  qint64 pid = 0;
  QString hostname;
  QString application;
  if (lock.getLockInfo(&pid, &hostname, &application) && pid > 0 &&
      ::kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH) {
    lock.removeStaleLockFile();
    return lock.tryLock(0);
  }
  return false;
}

/**
 * Whether a command should bring the tools up when nothing is running.
 *
 * Placing something should just work from a keybind. Asking after the state,
 * or telling it to stop, must not launch an app to answer — a `status` poll
 * that starts an instance is worse than one that says nothing is running.
 */
bool startsTools(const QString &name) {
  return name == QStringLiteral("guide") || name == QStringLiteral("frame") ||
         name == QStringLiteral("ruler") || name == QStringLiteral("screen") ||
         name == QStringLiteral("overlay") || name == QStringLiteral("grid");
}

/** Sends one command to a running tools instance and prints the reply. */
int forwardCommand(const QJsonObject &command) {
  QJsonObject reply;
  QString error;
  if (!sendControlCommand(command, reply, error)) {
    if (!startsTools(command.value(QStringLiteral("command")).toString())) {
      std::fprintf(stderr, "%s\n", qPrintable(error));
      return 1;
    }
    // Nothing listening yet, and this command makes something: start the tools
    // rather than refuse it.
    QString startError;
    if (!startToolsAndWait(startError)) {
      std::fprintf(stderr, "%s\n", qPrintable(startError));
      return 1;
    }
    if (!sendControlCommand(command, reply, error)) {
      std::fprintf(stderr, "%s\n", qPrintable(error));
      return 1;
    }
  }
  std::printf("%s\n",
              QJsonDocument(reply).toJson(QJsonDocument::Compact).constData());
  return reply.value(QStringLiteral("ok")).toBool() ? 0 : 1;
}

/**
 * Turns a subcommand into a control command, or returns an empty object when
 * the words do not name one.
 */
QJsonObject commandFor(const QStringList &words) {
  const QString name = words.value(0);
  if (name == QStringLiteral("guide")) {
    const QString orientation = words.value(1);
    return {{QStringLiteral("command"), QStringLiteral("guide")},
            {QStringLiteral("orientation"),
             orientation.isEmpty() ? QStringLiteral("vertical") : orientation}};
  }
  if (name == QStringLiteral("grid")) {
    QJsonObject command{{QStringLiteral("command"), QStringLiteral("grid")}};
    if (!words.value(1).isEmpty())
      command[QStringLiteral("columns")] = words.value(1).toInt();
    if (!words.value(2).isEmpty())
      command[QStringLiteral("gutter")] = words.value(2).toInt();
    if (!words.value(3).isEmpty())
      command[QStringLiteral("margin")] = words.value(3).toInt();
    return command;
  }
  if (name == QStringLiteral("screen")) {
    return {{QStringLiteral("command"), QStringLiteral("screen")},
            {QStringLiteral("name"),
             words.value(1).isEmpty() ? QStringLiteral("list") : words.value(1)}};
  }
  if (name == QStringLiteral("overlay")) {
    QJsonObject command{{QStringLiteral("command"), QStringLiteral("overlay")}};
    const QString second = words.value(1);
    if (second.isEmpty())
      return {};
    if (second == QStringLiteral("hide")) {
      command[QStringLiteral("action")] = QStringLiteral("hide");
    } else if (second == QStringLiteral("opacity") ||
               second == QStringLiteral("scale")) {
      command[QStringLiteral("action")] = second;
      command[QStringLiteral("value")] = words.value(2).toDouble();
    } else if (second == QStringLiteral("nudge")) {
      command[QStringLiteral("action")] = QStringLiteral("nudge");
      command[QStringLiteral("dx")] = words.value(2).toInt();
      command[QStringLiteral("dy")] = words.value(3).toInt();
    } else {
      // Anything else is taken as the image to show.
      command[QStringLiteral("action")] = QStringLiteral("show");
      command[QStringLiteral("path")] = QFileInfo(second).absoluteFilePath();
    }
    return command;
  }
  if (name == QStringLiteral("ruler")) {
    const QString orientation = words.value(1);
    QJsonObject command{
        {QStringLiteral("command"), QStringLiteral("ruler")},
        {QStringLiteral("orientation"),
         orientation.isEmpty() ? QStringLiteral("horizontal") : orientation}};
    if (!words.value(2).isEmpty())
      command[QStringLiteral("angle")] = words.value(2).toDouble();
    return command;
  }
  if (name == QStringLiteral("frame")) {
    QJsonObject command{{QStringLiteral("command"), QStringLiteral("frame")}};
    const QString grid = words.value(1);
    if (!grid.isEmpty())
      command[QStringLiteral("grid")] = grid;
    // A ratio like 16:9 locks the frame's shape while it is resized.
    const QString ratio = words.value(2);
    if (ratio.contains(QLatin1Char(':'))) {
      const QStringList sides = ratio.split(QLatin1Char(':'));
      const qreal width = sides.value(0).toDouble();
      const qreal height = sides.value(1).toDouble();
      if (width > 0 && height > 0)
        command[QStringLiteral("aspect")] = width / height;
    }
    return command;
  }
  if (name == QStringLiteral("edit") || name == QStringLiteral("clear") ||
      name == QStringLiteral("status"))
    return {{QStringLiteral("command"), name}};
  if (name == QStringLiteral("stop"))
    return {{QStringLiteral("command"), QStringLiteral("quit")}};
  return {};
}

} // namespace

int main(int argc, char **argv) {
  QCoreApplication::setApplicationName(QStringLiteral("caliper"));
  QCoreApplication::setApplicationVersion(QString::fromLatin1(CALIPER_VERSION));
  QCoreApplication::setOrganizationName(QStringLiteral("Omarchy"));
  qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
  QGuiApplication::setDesktopFileName(QStringLiteral("caliper"));
  QApplication application(argc, argv);
  const PosixSignalNotifier signalNotifier(&application);

  QCommandLineParser parser;
  parser.setApplicationDescription(QStringLiteral(
      "Measure anything on screen, to the pixel. Native Wayland measuring "
      "overlay for Hyprland and Omarchy."));
  parser.addHelpOption();
  parser.addVersionOption();
  const QCommandLineOption probeOption(
      QStringLiteral("probe"),
      QStringLiteral("Capture the focused monitor and report what landed as "
                     "JSON, without showing the overlay."));
  parser.addOption(probeOption);
  const QCommandLineOption measureOption(
      QStringLiteral("measure-at"),
      QStringLiteral("Report the element under the given logical X,Y as JSON, "
                     "without showing the overlay."),
      QStringLiteral("x,y"));
  parser.addOption(measureOption);
  const QCommandLineOption toleranceOption(
      QStringLiteral("tolerance"),
      QStringLiteral("Edge tolerance: off, low, medium or high (default %1).")
          .arg(toleranceName(kDefaultTolerance)),
      QStringLiteral("level"), toleranceName(kDefaultTolerance));
  parser.addOption(toleranceOption);
  const QCommandLineOption colorOption(
      {QStringLiteral("color-at"), QStringLiteral("colour-at")},
      QStringLiteral("Report the colour at the given logical X,Y as JSON."),
      QStringLiteral("x,y"));
  parser.addOption(colorOption);
  const QCommandLineOption copyOption(
      QStringLiteral("copy"),
      QStringLiteral("With --color-at, also put the value on the clipboard."));
  parser.addOption(copyOption);
  const QCommandLineOption rgbOption(
      QStringLiteral("rgb"),
      QStringLiteral("With --color-at --copy, copy rgb(r, g, b) rather than hex."));
  parser.addOption(rgbOption);
  const QCommandLineOption accentOption(
      QStringLiteral("accent"),
      QStringLiteral("Colour for the measurement marks, as #rrggbb. Defaults "
                     "to the current Omarchy theme's accent."),
      QStringLiteral("colour"));
  parser.addOption(accentOption);
  parser.addPositionalArgument(
      QStringLiteral("command"),
      QStringLiteral("tools | guide [vertical|horizontal] | "
                     "frame [thirds|golden] [W:H] | ruler [horizontal|vertical] [angle] | "
                     "overlay <image|hide|opacity V|scale V|nudge DX DY> | "
                     "screen [name|list] | grid [columns gutter margin] | "
                     "edit | clear | status | stop. "
                     "With none, freezes the screen to measure."),
      QStringLiteral("[command]"));
  parser.process(application);

  // The settings file sets the defaults; a flag on the command line wins, so
  // one bind can differ from the rest without editing anything.
  Settings settings;
  QString settingsError;
  if (!loadSettings(settings, settingsError))
    std::fprintf(stderr, "%s\n", qPrintable(settingsError));

  const QColor accentOverride =
      parser.isSet(accentOption) ? QColor(parser.value(accentOption))
                                 : settings.accent;
  if (parser.isSet(accentOption) && !accentOverride.isValid()) {
    std::fprintf(stderr, "--accent wants a colour like #ff375f\n");
    return 2;
  }
  theme::loadOmarchyTheme(accentOverride);

  bool toleranceOk = false;
  const Tolerance flagTolerance =
      toleranceFromName(parser.value(toleranceOption), &toleranceOk);
  if (parser.isSet(toleranceOption) && !toleranceOk) {
    std::fprintf(stderr, "--tolerance wants off, low, medium or high\n");
    return 2;
  }
  const Tolerance tolerance =
      parser.isSet(toleranceOption) ? flagTolerance : settings.tolerance;

  if (parser.isSet(probeOption))
    return runProbe();
  if (parser.isSet(measureOption))
    return runMeasureAt(parser.value(measureOption), tolerance);
  if (parser.isSet(colorOption))
    return runColorAt(parser.value(colorOption), parser.isSet(copyOption),
                      parser.isSet(rgbOption));

  const QStringList words = parser.positionalArguments();
  if (!words.isEmpty() && words.first() != QStringLiteral("tools")) {
    const QJsonObject command = commandFor(words);
    if (command.isEmpty()) {
      std::fprintf(stderr, "Unknown command: %s\n",
                   qPrintable(words.first()));
      return 2;
    }
    // Every command but `tools` belongs to whichever instance is already up,
    // because a keybind can only ever start a new process.
    return forwardCommand(command);
  }
  const bool toolsMode = !words.isEmpty();

  if (toolsMode && controlServerRunning()) {
    std::fprintf(stderr, "Caliper tools are already running\n");
    return 0;
  }

  // Without the layer-shell integration plugin Qt quietly falls back to xcb
  // and opens an ordinary XWayland window: no overlay, no keyboard grab, and
  // a measuring surface that floats in the stack like any other window. That
  // failure is invisible unless it is checked for.
  if (!QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
    std::fprintf(stderr,
                 "Caliper needs the Wayland layer-shell integration, but Qt "
                 "loaded the \"%s\" platform plugin instead.\n"
                 "Install layer-shell-qt, then try again.\n",
                 qPrintable(QGuiApplication::platformName()));
    return 1;
  }

  const QString runtime = secureRuntimeDirectory();
  if (runtime.isEmpty()) {
    std::fprintf(stderr, "Could not create private runtime directory\n");
    return 1;
  }
  // A second press of the keybind should not stack a second overlay. The
  // tools have their own single-instance check on the control socket, and a
  // measuring session alongside them is perfectly reasonable, so the lock is
  // only for measuring.
  QLockFile instanceLock(
      QDir(runtime).filePath(QStringLiteral("caliper.instance")));
  instanceLock.setStaleLockTime(0);
  if (!toolsMode && !acquireInstanceLock(instanceLock))
    return 0;

  if (toolsMode) {
    application.setQuitOnLastWindowClosed(false);
    auto *tools = new PersistentOverlay(&application);
    QString toolsError;
    if (!tools->start(toolsError)) {
      std::fprintf(stderr, "%s\n", qPrintable(toolsError));
      return 1;
    }
    return application.exec();
  }

  CaptureData capture;
  QString error;
  if (!probeFocusedMonitor(capture.monitor, error)) {
    std::fprintf(stderr, "%s\n", qPrintable(error));
    sendCaliperNotification(QStringLiteral("Caliper failed: %1").arg(error));
    return 1;
  }

  QScreen *targetScreen = QGuiApplication::primaryScreen();
  for (QScreen *screen : QGuiApplication::screens()) {
    if (screen->name() == capture.monitor.name) {
      targetScreen = screen;
      break;
    }
  }
  if (!targetScreen) {
    std::fprintf(stderr, "No screen available for the overlay\n");
    return 1;
  }

  application.setQuitOnLastWindowClosed(true);

  CaliperOverlay overlay(std::move(capture));
  overlay.applySettings(settings);
  overlay.setTolerance(tolerance);
  QObject::connect(&overlay, &CaliperOverlay::captureReady, &overlay,
                   [](bool ok, const QString &captureError) {
                     if (ok)
                       return;
                     sendCaliperNotification(
                         QStringLiteral("Caliper failed: %1").arg(captureError));
                     QCoreApplication::exit(1);
                   });

  overlay.setScreen(targetScreen);
  overlay.setGeometry(targetScreen->geometry());
  overlay.winId();
  QWindow *window = overlay.windowHandle();
  LayerShellQt::Window *layerWindow =
      window ? LayerShellQt::Window::get(window) : nullptr;
  if (!layerWindow) {
    std::fprintf(stderr, "Could not create the measuring overlay layer\n");
    return 1;
  }
  layerWindow->setScope(QStringLiteral("caliper"));
  layerWindow->setScreen(targetScreen);
  layerWindow->setLayer(LayerShellQt::Window::LayerOverlay);
  LayerShellQt::Window::Anchors anchors;
  anchors.setFlag(LayerShellQt::Window::AnchorTop);
  anchors.setFlag(LayerShellQt::Window::AnchorBottom);
  anchors.setFlag(LayerShellQt::Window::AnchorLeft);
  anchors.setFlag(LayerShellQt::Window::AnchorRight);
  layerWindow->setAnchors(anchors);
  layerWindow->setExclusiveZone(-1);
  layerWindow->setKeyboardInteractivity(
      LayerShellQt::Window::KeyboardInteractivityExclusive);
  layerWindow->setActivateOnShow(true);

  overlay.show();
  overlay.setFocus(Qt::ActiveWindowFocusReason);
  overlay.start();

  return application.exec();
}
