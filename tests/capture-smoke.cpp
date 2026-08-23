/** @fileoverview Capture-layer unit checks that need no compositor. */
#include "capture-smoke.hpp"

#include "capture.hpp"
#include "synthetic.hpp"

#include <QColor>
#include <QDir>
#include <QImage>
#include <QFileInfo>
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
