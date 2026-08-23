/** @fileoverview Capture-layer unit checks that need no compositor. */
#include "capture-smoke.hpp"

#include "capture.hpp"
#include "synthetic.hpp"
#include "theme.hpp"

#include <QColor>
#include <QDir>
#include <QImage>
#include <QFileInfo>
#include <QLocalServer>
#include <QTemporaryDir>

#include <cmath>

namespace {

bool nearlyEqual(qreal a, qreal b, qreal tolerance = 0.0001) {
  return std::abs(a - b) <= tolerance;
}

} // namespace

bool runCoordinateSpaceSmoke(QString &error) {
  // A 2x display is where logical and device pixels diverge, and where a
  // measurement reported in the wrong space would be off by exactly double.
  const CaptureData scaled =
      makeSyntheticCapture(QSize(400, 300), 2.0, Qt::white);
  if (scaled.source.size() != QSize(800, 600)) {
    error = QStringLiteral("Synthetic 2x frame is %1x%2, expected 800x600")
                .arg(scaled.source.width())
                .arg(scaled.source.height());
    return false;
  }
  if (scaled.preview.size() != QSize(400, 300)) {
    error = QStringLiteral("Preview is %1x%2, expected the logical 400x300")
                .arg(scaled.preview.width())
                .arg(scaled.preview.height());
    return false;
  }
  if (!nearlyEqual(scaled.deviceScaleX(), 2.0) ||
      !nearlyEqual(scaled.deviceScaleY(), 2.0)) {
    error = QStringLiteral("Device scale is %1x%2, expected 2x2")
                .arg(scaled.deviceScaleX())
                .arg(scaled.deviceScaleY());
    return false;
  }

  const QPointF device = scaled.toDevice(QPointF(200.0, 150.0));
  if (!nearlyEqual(device.x(), 400.0) || !nearlyEqual(device.y(), 300.0)) {
    error = QStringLiteral("toDevice(200,150) gave (%1,%2), expected (400,300)")
                .arg(device.x())
                .arg(device.y());
    return false;
  }
  const QPointF roundTrip = scaled.toLogical(device);
  if (!nearlyEqual(roundTrip.x(), 200.0) || !nearlyEqual(roundTrip.y(), 150.0)) {
    error = QStringLiteral("Round trip gave (%1,%2), expected (200,150)")
                .arg(roundTrip.x())
                .arg(roundTrip.y());
    return false;
  }

  // An unscaled display must stay an identity mapping.
  const CaptureData plain =
      makeSyntheticCapture(QSize(640, 480), 1.0, Qt::white);
  const QPointF identity = plain.toDevice(QPointF(123.0, 45.0));
  if (!nearlyEqual(identity.x(), 123.0) || !nearlyEqual(identity.y(), 45.0)) {
    error = QStringLiteral("1x toDevice(123,45) gave (%1,%2)")
                .arg(identity.x())
                .arg(identity.y());
    return false;
  }

  // A capture with no pixels yet must not divide by zero while the grab is
  // still in flight and the overlay is already tracking the cursor.
  CaptureData empty;
  empty.monitor.geometry = QRect(0, 0, 100, 100);
  const QPointF safe = empty.toDevice(QPointF(10.0, 10.0));
  if (!nearlyEqual(safe.x(), 10.0) || !nearlyEqual(safe.y(), 10.0)) {
    error = QStringLiteral("Empty capture toDevice gave (%1,%2), expected "
                           "an identity fallback")
                .arg(safe.x())
                .arg(safe.y());
    return false;
  }
  return true;
}

bool runHyprlandInstanceSmoke(QString &error) {
  const QTemporaryDir runtime;
  if (!runtime.isValid()) {
    error = QStringLiteral("Could not create a temporary runtime directory");
    return false;
  }
  const QDir instances(QDir(runtime.path()).filePath(QStringLiteral("hypr")));
  if (!QDir().mkpath(instances.path())) {
    error = QStringLiteral("Could not create %1").arg(instances.path());
    return false;
  }

  // A dead instance leaves its socket file behind, which is exactly why
  // existence is not enough to go on.
  const QString deadDirectory = instances.filePath(QStringLiteral("dead"));
  QDir().mkpath(deadDirectory);
  QFile deadSocket(QDir(deadDirectory).filePath(QStringLiteral(".socket.sock")));
  if (!deadSocket.open(QIODevice::WriteOnly)) {
    error = QStringLiteral("Could not create the dead socket file");
    return false;
  }
  deadSocket.close();

  // A live one has something listening.
  const QString liveDirectory = instances.filePath(QStringLiteral("live"));
  QDir().mkpath(liveDirectory);
  const QString livePath =
      QDir(liveDirectory).filePath(QStringLiteral(".socket.sock"));
  QLocalServer server;
  if (!server.listen(livePath)) {
    error = QStringLiteral("Could not listen on %1: %2")
                .arg(livePath, server.errorString());
    return false;
  }

  const QByteArray savedRuntime = qgetenv("XDG_RUNTIME_DIR");
  const QByteArray savedSignature = qgetenv("HYPRLAND_INSTANCE_SIGNATURE");
  const auto restore = [&savedRuntime, &savedSignature] {
    qputenv("XDG_RUNTIME_DIR", savedRuntime);
    if (savedSignature.isEmpty())
      qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    else
      qputenv("HYPRLAND_INSTANCE_SIGNATURE", savedSignature);
  };

  qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
  qputenv("HYPRLAND_INSTANCE_SIGNATURE", QByteArrayLiteral("dead"));

  bool ok = true;
  QString reason;
  if (!ensureHyprlandInstance(reason)) {
    error = QStringLiteral("A live instance was there but not adopted: %1")
                .arg(reason);
    ok = false;
  } else if (qgetenv("HYPRLAND_INSTANCE_SIGNATURE") != QByteArrayLiteral("live")) {
    error = QStringLiteral("Signature is \"%1\", expected \"live\"")
                .arg(QString::fromUtf8(qgetenv("HYPRLAND_INSTANCE_SIGNATURE")));
    ok = false;
  }

  // An already-good signature must be left exactly as it is.
  if (ok) {
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", QByteArrayLiteral("live"));
    if (!ensureHyprlandInstance(reason) ||
        qgetenv("HYPRLAND_INSTANCE_SIGNATURE") != QByteArrayLiteral("live")) {
      error = QStringLiteral("A working signature was not left alone");
      ok = false;
    }
  }

  // With nothing listening at all it must fail rather than pick a corpse.
  if (ok) {
    server.close();
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", QByteArrayLiteral("dead"));
    if (ensureHyprlandInstance(reason)) {
      error = QStringLiteral("A dead instance was adopted as live");
      ok = false;
    }
  }

  restore();
  return ok;
}

bool runCursorSeedSmoke(QString &error) {
  MonitorInfo primary;
  primary.geometry = QRect(0, 0, 2560, 1440);
  const QPointF onPrimary = localCursorFor(QPoint(100, 200), primary);
  if (onPrimary != QPointF(100, 200)) {
    error = QStringLiteral("On the first monitor the cursor moved to %1,%2")
                .arg(onPrimary.x())
                .arg(onPrimary.y());
    return false;
  }

  // A second monitor starts partway across the layout. Without subtracting
  // its origin the cursor lands off the overlay and nothing is measured.
  MonitorInfo secondary;
  secondary.geometry = QRect(2560, 0, 1920, 1080);
  const QPointF onSecondary = localCursorFor(QPoint(2660, 200), secondary);
  if (onSecondary != QPointF(100, 200)) {
    error = QStringLiteral("On a monitor at x=2560 the cursor mapped to %1,%2, "
                           "expected 100,200")
                .arg(onSecondary.x())
                .arg(onSecondary.y());
    return false;
  }

  // A monitor stacked below behaves the same way on the other axis.
  MonitorInfo below;
  below.geometry = QRect(0, 1440, 2560, 1440);
  const QPointF onBelow = localCursorFor(QPoint(100, 1640), below);
  if (onBelow != QPointF(100, 200)) {
    error = QStringLiteral("On a monitor at y=1440 the cursor mapped to %1,%2")
                .arg(onBelow.x())
                .arg(onBelow.y());
    return false;
  }
  return true;
}

bool runThemeParseSmoke(QString &error) {
  // Shaped exactly like a shipped theme, including the near-miss keys that a
  // prefix match would pick up by mistake.
  const QString contents = QStringLiteral(
      "mode = \"dark\"\n"
      "\n"
      "accent = \"#7aa2f7\"\n"
      "selection = \"#292e42\"\n"
      "\n"
      // The longer keys come first on purpose: a loose match asked for
      // `background` would answer with whichever it reaches first, and only
      // this ordering makes that visible.
      "dark_background = \"#13141c\"\n"
      "lighter_background = \"#24283b\"\n"
      "background = \"#1a1b26\"\n");

  if (theme::parseThemeValue(contents, QStringLiteral("accent")) !=
      QStringLiteral("#7aa2f7")) {
    error = QStringLiteral("Accent read as \"%1\"")
                .arg(theme::parseThemeValue(contents, QStringLiteral("accent")));
    return false;
  }
  if (theme::parseThemeValue(contents, QStringLiteral("mode")) !=
      QStringLiteral("dark")) {
    error = QStringLiteral("Mode read as \"%1\"")
                .arg(theme::parseThemeValue(contents, QStringLiteral("mode")));
    return false;
  }
  // `background` must not answer with `dark_background`'s value, nor the
  // other way round.
  if (theme::parseThemeValue(contents, QStringLiteral("background")) !=
      QStringLiteral("#1a1b26")) {
    error = QStringLiteral("background matched a longer key: \"%1\"")
                .arg(theme::parseThemeValue(contents, QStringLiteral("background")));
    return false;
  }
  if (theme::parseThemeValue(contents, QStringLiteral("dark_background")) !=
      QStringLiteral("#13141c")) {
    error = QStringLiteral("dark_background was not found on its own line");
    return false;
  }
  if (!theme::parseThemeValue(contents, QStringLiteral("nonexistent")).isEmpty()) {
    error = QStringLiteral("A missing key returned a value");
    return false;
  }
  if (!theme::parseThemeValue(QString(), QStringLiteral("accent")).isEmpty()) {
    error = QStringLiteral("An empty file returned a value");
    return false;
  }
  return true;
}

bool runSaveAnnotatedSmoke(QString &error) {
  const QTemporaryDir directory;
  if (!directory.isValid()) {
    error = QStringLiteral("Could not create a temporary screenshots directory");
    return false;
  }
  const QByteArray previous = qgetenv("CALIPER_SCREENSHOT_DIR");
  qputenv("CALIPER_SCREENSHOT_DIR", directory.path().toUtf8());

  QImage image(64, 48, QImage::Format_RGB32);
  image.fill(QColor(0x20, 0x70, 0xd0));

  QString saveError;
  const QString first = saveAnnotatedImage(image, saveError);
  bool ok = true;
  if (first.isEmpty()) {
    error = QStringLiteral("First save failed: %1").arg(saveError);
    ok = false;
  } else if (!QFileInfo::exists(first)) {
    error = QStringLiteral("%1 was reported but does not exist").arg(first);
    ok = false;
  } else {
    const QImage loaded(first);
    if (loaded.size() != image.size()) {
      error = QStringLiteral("Saved image is %1x%2, expected 64x48")
                  .arg(loaded.width())
                  .arg(loaded.height());
      ok = false;
    }
  }

  // Two saves inside the same second must both survive, since the name is
  // built from a timestamp that only counts seconds.
  if (ok) {
    const QString second = saveAnnotatedImage(image, saveError);
    if (second.isEmpty()) {
      error = QStringLiteral("Second save failed: %1").arg(saveError);
      ok = false;
    } else if (second == first) {
      error = QStringLiteral("Second save reused the path %1").arg(first);
      ok = false;
    } else if (!QFileInfo::exists(first) || !QFileInfo::exists(second)) {
      error = QStringLiteral("A save overwrote its sibling");
      ok = false;
    }
  }

  if (ok && !saveAnnotatedImage(QImage(), saveError).isEmpty()) {
    error = QStringLiteral("A null image was written anyway");
    ok = false;
  }

  if (previous.isEmpty())
    qunsetenv("CALIPER_SCREENSHOT_DIR");
  else
    qputenv("CALIPER_SCREENSHOT_DIR", previous);
  return ok;
}

bool runRuntimeDirectorySmoke(QString &error) {
  const QTemporaryDir root;
  if (!root.isValid()) {
    error = QStringLiteral("Could not create a temporary root");
    return false;
  }

  const QString nested =
      QDir(root.path()).filePath(QStringLiteral("a/b/caliper"));
  if (!ensurePrivateDirectory(nested)) {
    error = QStringLiteral("ensurePrivateDirectory failed for %1").arg(nested);
    return false;
  }
  const QFileInfo info(nested);
  if (!info.isDir()) {
    error = QStringLiteral("%1 was not created as a directory").arg(nested);
    return false;
  }
  const QFile::Permissions permissions = QFile::permissions(nested);
  const QFile::Permissions groupOrOther =
      QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup |
      QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
  if ((permissions & groupOrOther) != QFile::Permissions()) {
    error = QStringLiteral("%1 is readable beyond its owner").arg(nested);
    return false;
  }
  // Calling it again on an existing directory must succeed, since every run
  // takes this path.
  if (!ensurePrivateDirectory(nested)) {
    error = QStringLiteral("ensurePrivateDirectory was not idempotent");
    return false;
  }

  const QString runtime = secureRuntimeDirectory();
  if (runtime.isEmpty()) {
    error = QStringLiteral("secureRuntimeDirectory returned nothing");
    return false;
  }
  if (!QFileInfo(runtime).isDir()) {
    error = QStringLiteral("Runtime directory %1 is not a directory")
                .arg(runtime);
    return false;
  }
  return true;
}
