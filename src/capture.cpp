/**
 * @fileoverview Discovers the focused monitor and grabs one frozen frame.
 *
 * Monitor probing and the grim streaming grab are adapted from omasnap
 * (https://github.com/tobi/omasnap), MIT licensed.
 */
#include "capture.hpp"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QLocalSocket>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

struct ProcessResult {
  QByteArray output;
  QByteArray error;
  int exitCode = -1;
  bool finished = false;
};

ProcessResult runProcess(const QString &program, const QStringList &arguments,
                         const QByteArray &input = {}, int timeoutMs = 10000) {
  QProcess process;
  process.setProcessChannelMode(QProcess::SeparateChannels);
  process.start(program, arguments);
  if (!process.waitForStarted(2000))
    return {{}, process.errorString().toUtf8(), -1, false};

  if (!input.isEmpty())
    process.write(input);
  process.closeWriteChannel();
  const bool finished = process.waitForFinished(timeoutMs);
  if (!finished)
    process.kill();
  return {process.readAllStandardOutput(), process.readAllStandardError(),
          finished ? process.exitCode() : -1, finished};
}

/**
 * Runs a process whose stdout carries a large payload, draining the pipe as it
 * arrives into one buffer sized up front. Letting QProcess buffer the whole
 * payload first costs an extra copy of the full frame.
 */
ProcessResult runStreamingProcess(const QString &program,
                                  const QStringList &arguments,
                                  qsizetype expectedBytes, int timeoutMs) {
  QProcess process;
  process.setProcessChannelMode(QProcess::SeparateChannels);
  process.start(program, arguments, QIODevice::ReadOnly);
  if (!process.waitForStarted(2000))
    return {{}, process.errorString().toUtf8(), -1, false};

  QByteArray output;
  output.reserve(std::max<qsizetype>(expectedBytes, 0));
  const auto drain = [&process, &output] {
    const qint64 available = process.bytesAvailable();
    if (available <= 0)
      return;
    const qsizetype offset = output.size();
    output.resize(offset + available);
    const qint64 read = process.read(output.data() + offset, available);
    output.resize(offset + std::max<qint64>(read, 0));
  };

  QElapsedTimer clock;
  clock.start();
  const auto remainingMs = [&clock, timeoutMs] {
    return std::max<qint64>(0, timeoutMs - clock.elapsed());
  };
  while (remainingMs() > 0 &&
         process.waitForReadyRead(static_cast<int>(remainingMs())))
    drain();

  const bool finished =
      process.state() == QProcess::NotRunning ||
      process.waitForFinished(static_cast<int>(remainingMs()));
  if (!finished)
    process.kill();
  drain();
  return {std::move(output), process.readAllStandardError(),
          finished ? process.exitCode() : -1, finished};
}

/** Whether something is listening on a Hyprland control socket. */
bool socketAnswers(const QString &path) {
  QLocalSocket socket;
  socket.connectToServer(path);
  const bool connected = socket.waitForConnected(200);
  socket.abort();
  return connected;
}

bool parseMonitor(const QByteArray &json, MonitorInfo &monitor,
                  QString &error) {
  QJsonParseError parseError;
  const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
    error = QStringLiteral("Could not parse Hyprland monitors: %1")
                .arg(parseError.errorString());
    return false;
  }

  for (const QJsonValue value : document.array()) {
    const QJsonObject object = value.toObject();
    if (!object.value(QStringLiteral("focused")).toBool())
      continue;

    const qreal scale = object.value(QStringLiteral("scale")).toDouble(1.0);
    const int rawWidth = object.value(QStringLiteral("width")).toInt();
    const int rawHeight = object.value(QStringLiteral("height")).toInt();
    const int transform = object.value(QStringLiteral("transform")).toInt();
    int logicalWidth = qRound(rawWidth / std::max<qreal>(scale, 0.01));
    int logicalHeight = qRound(rawHeight / std::max<qreal>(scale, 0.01));
    if (transform == 1 || transform == 3 || transform == 5 || transform == 7)
      std::swap(logicalWidth, logicalHeight);

    monitor.name = object.value(QStringLiteral("name")).toString();
    monitor.geometry = {object.value(QStringLiteral("x")).toInt(),
                        object.value(QStringLiteral("y")).toInt(), logicalWidth,
                        logicalHeight};
    monitor.pixelSize = {rawWidth, rawHeight};
    monitor.scale = scale;
    monitor.workspaceId = object.value(QStringLiteral("activeWorkspace"))
                              .toObject()
                              .value(QStringLiteral("id"))
                              .toInt();
    return !monitor.name.isEmpty() && logicalWidth > 0 && logicalHeight > 0;
  }

  error = QStringLiteral("Hyprland did not report a focused monitor");
  return false;
}

} // namespace

qreal CaptureData::deviceScaleX() const {
  if (monitor.geometry.width() <= 0)
    return 1.0;
  // Measured from the frame when there is one, since that is the ground truth
  // for anything counted in its pixels. Live measuring holds only a tile, so
  // the monitor's own resolution answers instead.
  const int devicePixels =
      !source.isNull() ? source.width() : monitor.pixelSize.width();
  if (devicePixels <= 0)
    return 1.0;
  return static_cast<qreal>(devicePixels) / monitor.geometry.width();
}

qreal CaptureData::deviceScaleY() const {
  if (monitor.geometry.height() <= 0)
    return 1.0;
  const int devicePixels =
      !source.isNull() ? source.height() : monitor.pixelSize.height();
  if (devicePixels <= 0)
    return 1.0;
  return static_cast<qreal>(devicePixels) / monitor.geometry.height();
}

QPointF CaptureData::toDevice(const QPointF &logical) const {
  return {logical.x() * deviceScaleX(), logical.y() * deviceScaleY()};
}

QPointF CaptureData::toLogical(const QPointF &device) const {
  const qreal scaleX = deviceScaleX();
  const qreal scaleY = deviceScaleY();
  if (scaleX <= 0 || scaleY <= 0)
    return device;
  return {device.x() / scaleX, device.y() / scaleY};
}

bool ensurePrivateDirectory(const QString &path) {
  if (path.isEmpty())
    return false;

  const QString cleanPath = QDir::cleanPath(path);
  const QByteArray encoded = QFile::encodeName(cleanPath);
  const int fd = ::open(encoded.constData(),
                        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd >= 0) {
    struct stat info{};
    const bool ownedDirectory = ::fstat(fd, &info) == 0 &&
                                S_ISDIR(info.st_mode) &&
                                info.st_uid == ::geteuid();
    const bool secured = ownedDirectory && ::fchmod(fd, S_IRWXU) == 0;
    ::close(fd);
    return secured;
  }
  if (errno != ENOENT)
    return false;

  const QString parent = QFileInfo(cleanPath).dir().absolutePath();
  if (parent.isEmpty() || parent == cleanPath)
    return false;
  if (!QFileInfo(parent).isDir() && !ensurePrivateDirectory(parent))
    return false;

  if (::mkdir(encoded.constData(), S_IRWXU) == 0)
    return true;
  return errno == EEXIST && ensurePrivateDirectory(cleanPath);
}

QString secureRuntimeDirectory() {
  QString runtime =
      QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  if (runtime.isEmpty()) {
    runtime = QDir(QDir::tempPath())
                  .filePath(QStringLiteral("caliper-%1").arg(::getuid()));
  } else {
    runtime = QDir(runtime).filePath(QStringLiteral("caliper"));
  }
  return ensurePrivateDirectory(runtime) ? QDir::cleanPath(runtime) : QString();
}

bool ensureHyprlandInstance(QString &error) {
  const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
  if (runtime.isEmpty()) {
    error = QStringLiteral("XDG_RUNTIME_DIR is not set; is this a session?");
    return false;
  }
  const QDir instances(QDir(runtime).filePath(QStringLiteral("hypr")));
  const auto socketFor = [&instances](const QString &signature) {
    return instances.filePath(signature + QStringLiteral("/.socket.sock"));
  };

  const QString current = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
  if (!current.isEmpty() && socketAnswers(socketFor(current)))
    return true;

  // Newest first: the live compositor is almost always the most recent, and
  // trying in that order keeps the common case to one connect.
  const QStringList candidates =
      instances.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
  for (const QString &candidate : candidates) {
    if (!socketAnswers(socketFor(candidate)))
      continue;
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", candidate.toUtf8());
    return true;
  }

  error = current.isEmpty()
              ? QStringLiteral("No running Hyprland found")
              : QStringLiteral("Hyprland instance %1 is gone, and no other is "
                               "running")
                    .arg(current);
  return false;
}

bool probeFocusedMonitor(MonitorInfo &monitor, QString &error) {
  if (!ensureHyprlandInstance(error))
    return false;
  const ProcessResult monitors =
      runProcess(QStringLiteral("hyprctl"),
                 {QStringLiteral("monitors"), QStringLiteral("-j")});
  if (!monitors.finished || monitors.exitCode != 0 ||
      !parseMonitor(monitors.output, monitor, error)) {
    if (error.isEmpty())
      error = QString::fromUtf8(monitors.error).trimmed();
    if (error.isEmpty())
      error = QStringLiteral("Could not reach Hyprland");
    return false;
  }
  return true;
}

QPointF localCursorFor(const QPoint &layoutPosition,
                       const MonitorInfo &monitor) {
  return QPointF(layoutPosition - monitor.geometry.topLeft());
}

bool probeCursorPosition(QPoint &position, QString &error) {
  if (!ensureHyprlandInstance(error))
    return false;
  const ProcessResult result =
      runProcess(QStringLiteral("hyprctl"), {QStringLiteral("cursorpos")}, {}, 2000);
  if (!result.finished || result.exitCode != 0) {
    error = QStringLiteral("Could not read the cursor position");
    return false;
  }
  // hyprctl prints "x, y".
  const QStringList parts =
      QString::fromUtf8(result.output).trimmed().split(QLatin1Char(','));
  if (parts.size() != 2) {
    error = QStringLiteral("Unexpected cursor position: %1")
                .arg(QString::fromUtf8(result.output).trimmed());
    return false;
  }
  bool xOk = false;
  bool yOk = false;
  const int x = parts.at(0).trimmed().toInt(&xOk);
  const int y = parts.at(1).trimmed().toInt(&yOk);
  if (!xOk || !yOk) {
    error = QStringLiteral("Unexpected cursor position: %1")
                .arg(QString::fromUtf8(result.output).trimmed());
    return false;
  }
  position = {x, y};
  return true;
}

bool captureMonitorPixels(const MonitorInfo &monitor, CaptureData &capture,
                          QString &error) {
  capture.monitor = monitor;
  const QRect geometry = monitor.geometry;
  if (geometry.isEmpty()) {
    error = QStringLiteral("Monitor %1 reported an empty geometry")
                .arg(monitor.name);
    return false;
  }

  const QString grimGeometry = QStringLiteral("%1,%2 %3x%4")
                                   .arg(geometry.x())
                                   .arg(geometry.y())
                                   .arg(geometry.width())
                                   .arg(geometry.height());
  // A PPM frame is three bytes per pixel plus a short header.
  const qsizetype expectedBytes =
      static_cast<qsizetype>(monitor.pixelSize.width()) *
          monitor.pixelSize.height() * 3 +
      64;
  const ProcessResult grim = runStreamingProcess(
      QStringLiteral("grim"),
      {QStringLiteral("-t"), QStringLiteral("ppm"), QStringLiteral("-s"),
       QString::number(monitor.scale, 'g', 8), QStringLiteral("-g"),
       grimGeometry, QStringLiteral("-")},
      expectedBytes, 10000);

  if (!grim.finished || grim.exitCode != 0) {
    QString detail = QString::fromUtf8(grim.error).trimmed();
    if (detail.isEmpty()) {
      detail = grim.finished
                   ? QStringLiteral("grim exited with code %1").arg(grim.exitCode)
                   : QStringLiteral("grim did not finish in time");
    }
    error = QStringLiteral("Screen capture failed: %1").arg(detail);
    return false;
  }
  if (!capture.source.loadFromData(grim.output, "PPM")) {
    error = QStringLiteral("Screen capture failed: could not decode %1 bytes "
                           "of PPM data from grim")
                .arg(grim.output.size());
    return false;
  }
  // Measuring reads individual pixels for the whole session; converting once
  // here beats paying a format conversion on every sample.
  capture.source =
      capture.source.convertToFormat(QImage::Format_RGB32);

  capture.preview = capture.source.scaled(
      geometry.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  if (capture.preview.isNull()) {
    error = QStringLiteral("Could not prepare the frozen frame");
    return false;
  }
  return true;
}

bool captureMonitorRegion(const MonitorInfo &monitor, const QRect &deviceRect,
                          QImage &image, QString &error) {
  if (deviceRect.isEmpty()) {
    error = QStringLiteral("Nothing to capture");
    return false;
  }
  const qreal scale = std::max<qreal>(monitor.scale, 0.01);

  // grim takes layout coordinates; the rect arrives in the monitor's device
  // pixels, so it is divided back down and offset by where the monitor sits.
  const QRect logical(
      monitor.geometry.x() + qRound(deviceRect.x() / scale),
      monitor.geometry.y() + qRound(deviceRect.y() / scale),
      qRound(deviceRect.width() / scale), qRound(deviceRect.height() / scale));
  if (logical.isEmpty()) {
    error = QStringLiteral("Region is smaller than one logical pixel");
    return false;
  }

  const QString geometry = QStringLiteral("%1,%2 %3x%4")
                               .arg(logical.x())
                               .arg(logical.y())
                               .arg(logical.width())
                               .arg(logical.height());
  const qsizetype expectedBytes =
      static_cast<qsizetype>(deviceRect.width()) * deviceRect.height() * 3 + 64;
  const ProcessResult grim = runStreamingProcess(
      QStringLiteral("grim"),
      {QStringLiteral("-t"), QStringLiteral("ppm"), QStringLiteral("-s"),
       QString::number(scale, 'g', 8), QStringLiteral("-g"), geometry,
       QStringLiteral("-")},
      expectedBytes, 4000);

  if (!grim.finished || grim.exitCode != 0) {
    error = QStringLiteral("Region capture failed: %1")
                .arg(QString::fromUtf8(grim.error).trimmed());
    return false;
  }
  if (!image.loadFromData(grim.output, "PPM")) {
    error = QStringLiteral("Region capture failed: could not decode %1 bytes")
                .arg(grim.output.size());
    return false;
  }
  image = image.convertToFormat(QImage::Format_RGB32);
  return true;
}

bool captureFocusedMonitor(CaptureData &capture, QString &error) {
  if (!probeFocusedMonitor(capture.monitor, error))
    return false;
  return captureMonitorPixels(capture.monitor, capture, error);
}

bool copyTextToClipboard(const QString &text, QString &error) {
  const QByteArray payload = text.toUtf8();
  const ProcessResult copied =
      runProcess(QStringLiteral("wl-copy"),
                 {QStringLiteral("--type"), QStringLiteral("text/plain")},
                 payload, 5000);
  if (!copied.finished || copied.exitCode != 0) {
    error = QStringLiteral("Could not reach wl-copy: %1")
                .arg(QString::fromUtf8(copied.error).trimmed());
    return false;
  }

  // wl-copy daemonises to serve the selection, so a clean exit says nothing
  // about whether the clipboard actually holds the text.
  const ProcessResult verified =
      runProcess(QStringLiteral("wl-paste"),
                 {QStringLiteral("--no-newline"), QStringLiteral("--type"),
                  QStringLiteral("text/plain")},
                 {}, 5000);
  if (!verified.finished || verified.exitCode != 0 ||
      verified.output != payload) {
    error = QStringLiteral("Clipboard did not take the text");
    return false;
  }
  return true;
}

QString saveAnnotatedImage(const QImage &image, QString &error) {
  if (image.isNull()) {
    error = QStringLiteral("Nothing to save");
    return {};
  }

  QString root = qEnvironmentVariable("CALIPER_SCREENSHOT_DIR");
  if (root.isEmpty()) {
    root = QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation))
               .filePath(QStringLiteral("Screenshots"));
  }
  if (!QDir().mkpath(root)) {
    error = QStringLiteral("Could not create %1").arg(root);
    return {};
  }

  const QString stem =
      QStringLiteral("caliper-%1")
          .arg(QDateTime::currentDateTime().toString(
              QStringLiteral("yyyy-MM-dd_HH-mm-ss")));
  QString path = QDir(root).filePath(stem + QStringLiteral(".png"));
  // Two measurements saved inside the same second must not overwrite one
  // another.
  for (int suffix = 2; QFile::exists(path); ++suffix)
    path = QDir(root).filePath(QStringLiteral("%1-%2.png").arg(stem).arg(suffix));

  if (!image.save(path, "PNG")) {
    error = QStringLiteral("Could not write %1").arg(path);
    return {};
  }
  return path;
}

void sendCaliperNotification(const QString &message) {
  const QString sender =
      QStandardPaths::findExecutable(QStringLiteral("omarchy-notification-send"));
  if (!sender.isEmpty()) {
    QProcess::startDetached(sender, {QStringLiteral("Caliper"), message});
    return;
  }
  const QString fallback =
      QStandardPaths::findExecutable(QStringLiteral("notify-send"));
  if (!fallback.isEmpty())
    QProcess::startDetached(fallback, {QStringLiteral("Caliper"), message});
}
