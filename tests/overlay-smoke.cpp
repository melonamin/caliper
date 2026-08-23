/** @fileoverview Drives the overlay offscreen, with no compositor present. */
#include "overlay-smoke.hpp"

#include "overlay.hpp"

#include "edges.hpp"
#include "synthetic.hpp"

#include <QCoreApplication>
#include <QWidget>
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

/**
 * QTest::mouseMove does nothing when the target equals the last simulated
 * position, and that position is global state shared across checks — so a
 * check whose first move repeats the previous check's last one silently never
 * moves the cursor at all. Priming from a neighbouring point makes it land.
 */
void moveCursorTo(QWidget *widget, const QPoint &point) {
  QTest::mouseMove(widget, point + QPoint(1, 1));
  QTest::mouseMove(widget, point);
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

  moveCursorTo(&overlay, QPoint(160, 110));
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

bool runOverlayHoverMeasureSmoke(QString &error) {
  CaliperOverlay overlay(sceneCapture());
  overlay.resize(kLogicalSize);
  overlay.show();

  // The block sits at device 200,160 240x120, which is logical 100,80 120x60.
  moveCursorTo(&overlay, QPoint(160, 110));
  QCoreApplication::processEvents();

  const SnapResult hovered = overlay.hovered();
  if (!hovered.enclosed()) {
    error = QStringLiteral("Hovering the block did not report a closed "
                           "element: rect %1,%2 %3x%4 found l=%5 r=%6 t=%7 b=%8")
                .arg(hovered.rect.x()).arg(hovered.rect.y())
                .arg(hovered.rect.width()).arg(hovered.rect.height())
                .arg(hovered.leftFound).arg(hovered.rightFound)
                .arg(hovered.topFound).arg(hovered.bottomFound);
    return false;
  }
  if (hovered.rect != QRect(200, 160, 240, 120)) {
    error = QStringLiteral("Hover found device rect %1,%2 %3x%4, expected "
                           "200,160 240x120")
                .arg(hovered.rect.x())
                .arg(hovered.rect.y())
                .arg(hovered.rect.width())
                .arg(hovered.rect.height());
    return false;
  }
  if (overlay.currentMeasurement() != QStringLiteral("240 × 120 px")) {
    error = QStringLiteral("Measurement read \"%1\", expected \"240 × 120 px\"")
                .arg(overlay.currentMeasurement());
    return false;
  }

  // S switches to the points the application itself laid the block out in.
  QTest::keyClick(&overlay, Qt::Key_S);
  QCoreApplication::processEvents();
  if (overlay.currentMeasurement() != QStringLiteral("120 × 60 pt")) {
    error = QStringLiteral("After S the measurement read \"%1\", expected "
                           "\"120 × 60 pt\"")
                .arg(overlay.currentMeasurement());
    return false;
  }

  // Hovering blank page is not an element, so nothing should be reported.
  moveCursorTo(&overlay, QPoint(20, 20));
  QCoreApplication::processEvents();
  if (!overlay.currentMeasurement().isEmpty()) {
    error = QStringLiteral("Hovering blank page reported \"%1\"")
                .arg(overlay.currentMeasurement());
    return false;
  }
  return true;
}

bool runOverlayDragSnapSmoke(QString &error) {
  CaliperOverlay overlay(sceneCapture());
  overlay.resize(kLogicalSize);
  overlay.show();

  // A box drawn generously around the block must snap onto the block itself.
  QTest::mousePress(&overlay, Qt::LeftButton, Qt::KeyboardModifiers(),
                    QPoint(60, 50));
  moveCursorTo(&overlay, QPoint(280, 180));
  QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::KeyboardModifiers(),
                      QPoint(280, 180));
  QCoreApplication::processEvents();

  const SnapResult held = overlay.held();
  if (!held.valid) {
    error = QStringLiteral("A drag around the block held no measurement");
    return false;
  }
  if (held.rect != QRect(200, 160, 240, 120)) {
    error = QStringLiteral("Drag snapped to %1,%2 %3x%4, expected "
                           "200,160 240x120")
                .arg(held.rect.x())
                .arg(held.rect.y())
                .arg(held.rect.width())
                .arg(held.rect.height());
    return false;
  }

  // A held measurement must survive the cursor moving away, which is the
  // entire point of holding it.
  moveCursorTo(&overlay, QPoint(20, 20));
  QCoreApplication::processEvents();
  if (overlay.currentMeasurement() != QStringLiteral("240 × 120 px")) {
    error = QStringLiteral("Held measurement changed to \"%1\" when the "
                           "cursor moved away")
                .arg(overlay.currentMeasurement());
    return false;
  }

  // Escape drops the held measurement before it ends the session.
  QTest::keyClick(&overlay, Qt::Key_Escape);
  QCoreApplication::processEvents();
  if (overlay.held().valid) {
    error = QStringLiteral("Escape did not drop the held measurement");
    return false;
  }
  return true;
}

namespace {

/**
 * Two blocks with exactly 80 device pixels of page between them: A covers
 * device x 100..299, B covers 380..579, both at logical y 80..139.
 */
CaptureData gapScene() {
  return makeSyntheticCapture(
      kLogicalSize, 2.0, QColor(0xf0, 0xf0, 0xf0),
      {SyntheticShape{QRect(100, 160, 200, 120), kBlockFill, QColor(), 0, 0},
       SyntheticShape{QRect(380, 160, 200, 120), kBlockFill, QColor(), 0, 0}});
}

} // namespace

bool runOverlayGapsSmoke(QString &error) {
  CaliperOverlay overlay(gapScene());
  overlay.resize(kLogicalSize);
  overlay.show();

  // Hover the left block, at logical 100,110 — device 200,220.
  moveCursorTo(&overlay, QPoint(100, 110));
  QCoreApplication::processEvents();
  if (overlay.gapsShown()) {
    error = QStringLiteral("Gaps were on before G was pressed");
    return false;
  }

  QTest::keyClick(&overlay, Qt::Key_G);
  QCoreApplication::processEvents();
  if (!overlay.gapsShown()) {
    error = QStringLiteral("G did not turn gaps on");
    return false;
  }

  const GapResult gaps = overlay.gaps();
  if (!gaps.valid) {
    error = QStringLiteral("Gaps were on but nothing was measured");
    return false;
  }
  if (!gaps.rightFound || gaps.right != 80) {
    error = QStringLiteral("Right gap is %1 (found %2), expected 80 found")
                .arg(gaps.right)
                .arg(gaps.rightFound);
    return false;
  }
  // Nothing sits left of the first block, so that side reaches the frame.
  if (gaps.leftFound) {
    error = QStringLiteral("Left of the first block claimed an edge");
    return false;
  }

  QTest::keyClick(&overlay, Qt::Key_G);
  QCoreApplication::processEvents();
  if (overlay.gapsShown() || overlay.gaps().valid) {
    error = QStringLiteral("G did not turn gaps back off");
    return false;
  }
  return true;
}

bool runOverlayRulerSmoke(QString &error) {
  CaliperOverlay overlay(gapScene());
  overlay.resize(kLogicalSize);
  overlay.show();

  // Hover a block first, so that a shift-drag leaking the hovered element into
  // the held slot would be visible rather than hidden behind an empty hover.
  moveCursorTo(&overlay, QPoint(100, 110));
  QCoreApplication::processEvents();
  if (!overlay.hovered().enclosed()) {
    error = QStringLiteral("The ruler check could not hover a block to start");
    return false;
  }

  // Drag roughly across the gap: logical 155 to 185 is device 310 to 370,
  // each landing 10px shy of the edges at 300 and 380. Both ends should
  // snap outward onto those edges, so a sloppy drag measures the real gap.
  QTest::mousePress(&overlay, Qt::LeftButton, Qt::ShiftModifier,
                    QPoint(155, 110));
  QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::ShiftModifier,
                      QPoint(185, 110));
  QCoreApplication::processEvents();

  if (!overlay.rulerValid()) {
    error = QStringLiteral("A shift-drag produced no ruler");
    return false;
  }
  if (overlay.rulerFrom() != QPoint(300, 220) ||
      overlay.rulerTo() != QPoint(380, 220)) {
    error = QStringLiteral("Ruler runs %1,%2 to %3,%4, expected 300,220 to "
                           "380,220")
                .arg(overlay.rulerFrom().x())
                .arg(overlay.rulerFrom().y())
                .arg(overlay.rulerTo().x())
                .arg(overlay.rulerTo().y());
    return false;
  }
  if (overlay.currentRuler() != QStringLiteral("80 px")) {
    error = QStringLiteral("Ruler reads \"%1\", expected \"80 px\"")
                .arg(overlay.currentRuler());
    return false;
  }

  // A shift-drag measures a distance; it must not also frame a region.
  if (overlay.held().valid) {
    error = QStringLiteral("A shift-drag also held a region measurement");
    return false;
  }

  QTest::keyClick(&overlay, Qt::Key_S);
  QCoreApplication::processEvents();
  if (overlay.currentRuler() != QStringLiteral("40 pt")) {
    error = QStringLiteral("In points the ruler reads \"%1\", expected "
                           "\"40 pt\"")
                .arg(overlay.currentRuler());
    return false;
  }

  // Escape drops the ruler before anything else.
  QTest::keyClick(&overlay, Qt::Key_Escape);
  QCoreApplication::processEvents();
  if (overlay.rulerValid()) {
    error = QStringLiteral("Escape did not drop the ruler");
    return false;
  }
  return true;
}

bool runOverlayLoupeSmoke(QString &error) {
  CaliperOverlay overlay(sceneCapture());
  overlay.resize(kLogicalSize);
  overlay.show();

  if (overlay.loupeShown()) {
    error = QStringLiteral("The loupe was on before Z was pressed");
    return false;
  }
  QTest::keyClick(&overlay, Qt::Key_Z);
  QCoreApplication::processEvents();
  if (!overlay.loupeShown()) {
    error = QStringLiteral("Z did not turn the loupe on");
    return false;
  }

  // Over the block, and then over the page: the readout must follow.
  moveCursorTo(&overlay, QPoint(160, 110));
  QCoreApplication::processEvents();
  if (overlay.currentColor() != kBlockFill) {
    error = QStringLiteral("Colour over the block is %1, expected %2")
                .arg(overlay.currentColor().name(), kBlockFill.name());
    return false;
  }
  moveCursorTo(&overlay, QPoint(20, 20));
  QCoreApplication::processEvents();
  if (overlay.currentColor() == kBlockFill) {
    error = QStringLiteral("Colour did not change when the cursor left the "
                           "block");
    return false;
  }

  // The loupe draws over everything else, so it must survive a render.
  const QImage rendered = overlay.renderCurrentOutput();
  if (rendered.size() != kLogicalSize) {
    error = QStringLiteral("Rendering with the loupe on changed the size");
    return false;
  }

  QTest::keyClick(&overlay, Qt::Key_Z);
  QCoreApplication::processEvents();
  if (overlay.loupeShown()) {
    error = QStringLiteral("Z did not turn the loupe back off");
    return false;
  }
  return true;
}

bool runOverlayToleranceSmoke(QString &error) {
  CaliperOverlay overlay(sceneCapture());
  overlay.resize(kLogicalSize);
  overlay.show();

  const int start = overlay.tolerance();
  QTest::keyClick(&overlay, Qt::Key_BracketRight);
  QCoreApplication::processEvents();
  if (overlay.tolerance() <= start) {
    error = QStringLiteral("] did not raise tolerance from %1").arg(start);
    return false;
  }
  QTest::keyClick(&overlay, Qt::Key_BracketLeft);
  QCoreApplication::processEvents();
  if (overlay.tolerance() != start) {
    error = QStringLiteral("[ did not undo ]: tolerance is %1, was %2")
                .arg(overlay.tolerance())
                .arg(start);
    return false;
  }

  // Tolerance is a percentage and must stay one however long a key is held.
  for (int i = 0; i < 40; ++i)
    QTest::keyClick(&overlay, Qt::Key_BracketLeft);
  QCoreApplication::processEvents();
  if (overlay.tolerance() != 0) {
    error = QStringLiteral("Tolerance floored at %1, expected 0")
                .arg(overlay.tolerance());
    return false;
  }
  for (int i = 0; i < 40; ++i)
    QTest::keyClick(&overlay, Qt::Key_BracketRight);
  QCoreApplication::processEvents();
  if (overlay.tolerance() != 100) {
    error = QStringLiteral("Tolerance capped at %1, expected 100")
                .arg(overlay.tolerance());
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
