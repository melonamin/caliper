/** @fileoverview Drives the overlay offscreen, with no compositor present. */
#include "overlay-smoke.hpp"

#include "overlay.hpp"
#include "synthetic.hpp"

#include <QCoreApplication>
#include <QImage>
#include <QTimer>
#include <QtTest/QTest>

#include <cmath>

namespace {

constexpr QSize kLogicalSize(400, 300);
/** A saturated block the render check can look for by colour. */
const QColor kBlockFill = QColor(0x20, 0x90, 0xff);

CaptureData sceneCapture() {
  // The block sits at 100,80 logical, so at 2x its device rect is 200,160.
  return makeSyntheticCapture(kLogicalSize, 2.0, QColor(0xf0, 0xf0, 0xf0),
                              {SyntheticShape{QRect(200, 160, 240, 120),
                                              kBlockFill, QColor(), 0, 0}});
}

bool colorsClose(const QColor &a, const QColor &b, int tolerance) {
  return std::abs(a.red() - b.red()) <= tolerance &&
         std::abs(a.green() - b.green()) <= tolerance &&
         std::abs(a.blue() - b.blue()) <= tolerance;
}

} // namespace

bool runOverlayRenderSmoke(QString &error) {
  CaliperOverlay overlay(sceneCapture());
  overlay.resize(kLogicalSize);

  const QImage rendered = overlay.renderCurrentOutput();
  if (rendered.size() != kLogicalSize) {
    error = QStringLiteral("Overlay rendered %1x%2, expected %3x%4")
                .arg(rendered.width())
                .arg(rendered.height())
                .arg(kLogicalSize.width())
                .arg(kLogicalSize.height());
    return false;
  }

  // The frozen frame must land pixel-for-pixel where the live screen was, or
  // every measurement drawn on top of it points at the wrong thing. The block
  // occupies 100,80 to 220,140 in logical coordinates.
  const QColor inside = rendered.pixelColor(160, 110);
  if (!colorsClose(inside, kBlockFill, 40)) {
    error = QStringLiteral("Frozen frame is misplaced: (160,110) is %1, "
                           "expected the block colour %2")
                .arg(inside.name(), kBlockFill.name());
    return false;
  }
  const QColor outside = rendered.pixelColor(40, 40);
  if (colorsClose(outside, kBlockFill, 40)) {
    error = QStringLiteral("Frozen frame is misplaced: (40,40) is the block "
                           "colour but should be background");
    return false;
  }
  // Just past the block's right edge must be background, which catches a
  // frame drawn at device size and clipped rather than scaled.
  const QColor pastEdge = rendered.pixelColor(240, 110);
  if (colorsClose(pastEdge, kBlockFill, 40)) {
    error = QStringLiteral("Frozen frame is not scaled to logical size: "
                           "(240,110) still carries the block colour");
    return false;
  }
  return true;
}

bool runOverlayCursorSmoke(QString &error) {
  CaliperOverlay overlay(sceneCapture());
  overlay.resize(kLogicalSize);
  overlay.show();

  QTest::mouseMove(&overlay, QPoint(160, 110));
  QCoreApplication::processEvents();

  const QPointF cursor = overlay.cursorPosition();
  if (std::abs(cursor.x() - 160.0) > 1.0 || std::abs(cursor.y() - 110.0) > 1.0) {
    error = QStringLiteral("Cursor tracked to (%1,%2), expected (160,110)")
                .arg(cursor.x())
                .arg(cursor.y());
    return false;
  }

  // The cursor arrives in logical coordinates; measuring happens in device
  // pixels, and this is the conversion every later phase depends on.
  const QPointF device = overlay.captureData().toDevice(cursor);
  if (std::abs(device.x() - 320.0) > 2.0 || std::abs(device.y() - 220.0) > 2.0) {
    error = QStringLiteral("Cursor maps to device (%1,%2), expected (320,220)")
                .arg(device.x())
                .arg(device.y());
    return false;
  }
  return true;
}

bool runOverlayEscapeSmoke(QString &error) {
  CaliperOverlay overlay(sceneCapture());
  overlay.resize(kLogicalSize);
  overlay.show();
  overlay.setFocus();

  bool timedOut = false;
  QTimer watchdog;
  watchdog.setSingleShot(true);
  QObject::connect(&watchdog, &QTimer::timeout, [&timedOut] {
    timedOut = true;
    QCoreApplication::exit(2);
  });
  watchdog.start(3000);

  QTimer::singleShot(0, [&overlay] {
    QTest::keyClick(&overlay, Qt::Key_Escape);
  });

  const int code = QCoreApplication::exec();
  if (timedOut) {
    error = QStringLiteral("Escape did not end the session within 3s");
    return false;
  }
  if (code != 0) {
    error = QStringLiteral("Escape ended the session with exit code %1")
                .arg(code);
    return false;
  }
  return true;
}
