/** @fileoverview The frozen-frame measuring overlay. */
#include "overlay.hpp"

#include "loupe.hpp"
#include "recognise.hpp"
#include "control.hpp"
#include "tools.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QFontMetricsF>
#include <QJsonObject>

#include <algorithm>
#include <cmath>

namespace {
/** A press that moves less than this is a click on the hovered element. */
constexpr qreal kDragSlop = 3.0;
/** Gap between a measured box and its dimension line. */
constexpr qreal kDimensionGap = 11.0;
/** Half-length of the tick closing each end of a dimension line. */
constexpr qreal kDimensionCap = 4.0;
/** A box smaller than this has no room for a dimension line beside it. */
constexpr qreal kMinimumDimensionSpan = 26.0;
/** How far a ruler endpoint will reach for an edge, in device pixels. */
constexpr int kEndpointSnapRadius = 12;
/** Half-length of the tick closing each end of a ruler. */
constexpr qreal kRulerCap = 5.0;
} // namespace

CaliperOverlay::CaliperOverlay(CaptureData capture, QWidget *parent)
    : QWidget(parent), capture_(std::move(capture)) {
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
  // Transparent, so the screen underneath stays live and visible. Only a
  // frozen session paints anything behind the marks.
  setAttribute(Qt::WA_TranslucentBackground, true);
  setCursor(Qt::CrossCursor);
}

CaliperOverlay::~CaliperOverlay() = default;

void CaliperOverlay::start() {
  if (started_)
    return;
  started_ = true;
  QString sessionError;
  static_cast<void>(loadSession(session_, sessionError));
  seedCursorFromPointer();
  updateHover();
  update();
  emit captureReady(true, QString());
}

void CaliperOverlay::setFrozen(bool frozen) {
  if (frozen == this->frozen())
    return;
  if (!frozen) {
    capture_.source = QImage();
    capture_.preview = QImage();
    live_.invalidate();
    setStatus(QString());
    updateHover();
    update();
    return;
  }

  // Freezing grabs the whole monitor once. It costs about 80ms, which is a
  // keypress, and afterwards nothing has to touch the compositor at all.
  QString error;
  CaptureData frame;
  if (!captureMonitorPixels(capture_.monitor, frame, error)) {
    setStatus(error);
    update();
    return;
  }
  capture_.source = frame.source;
  capture_.preview = frame.preview;
  setStatus(QString());
  updateHover();
  update();
}

bool CaliperOverlay::pixelsAround(QPoint deviceCursor, QImage &image,
                                  QPoint &origin) {
  if (frozen()) {
    image = capture_.source;
    origin = QPoint(0, 0);
    return true;
  }
  QString error;
  if (!live_.ensure(capture_.monitor, deviceCursor, error)) {
    setStatus(error);
    return false;
  }
  if (!live_.isValid())
    return false;
  image = live_.image();
  origin = live_.deviceRect().topLeft();
  return true;
}

void CaliperOverlay::setStatus(QString status) {
  if (status_ == status)
    return;
  status_ = std::move(status);
  update();
}

QRectF CaliperOverlay::logicalRectFor(const QRect &deviceRect) const {
  // A device rect names inclusive pixels, so it covers up to one past its last
  // one. Converting only the corners would draw the box a pixel short.
  const QPointF topLeft =
      capture_.toLogical(QPointF(deviceRect.left(), deviceRect.top()));
  const QPointF bottomRight = capture_.toLogical(
      QPointF(deviceRect.right() + 1, deviceRect.bottom() + 1));
  return QRectF(topLeft, bottomRight);
}

QRect CaliperOverlay::deviceRectFor(const QRectF &logicalRect) const {
  const QRectF normalized = logicalRect.normalized();
  const QPointF topLeft = capture_.toDevice(normalized.topLeft());
  const QPointF bottomRight = capture_.toDevice(normalized.bottomRight());
  return QRect(QPoint(qFloor(topLeft.x()), qFloor(topLeft.y())),
               QPoint(qCeil(bottomRight.x()) - 1, qCeil(bottomRight.y()) - 1));
}

QPoint CaliperOverlay::devicePointFor(const QPointF &logicalPoint) const {
  const QPointF device = capture_.toDevice(logicalPoint);
  return {qFloor(device.x()), qFloor(device.y())};
}

Qt::Orientation CaliperOverlay::rulerAxis(QPoint from, QPoint to) {
  const int dx = std::abs(to.x() - from.x());
  const int dy = std::abs(to.y() - from.y());
  return dx >= dy ? Qt::Horizontal : Qt::Vertical;
}

void CaliperOverlay::updateGaps() {
  const SnapResult shown = displayed();
  if (!showGaps_ || !shown.valid) {
    gaps_ = {};
    return;
  }
  QImage pixels;
  QPoint origin;
  // Gaps reach outward from every side, so the grab has to take in more than
  // the element itself.
  if (!pixelsCovering(shown.rect.adjusted(-400, -400, 400, 400), pixels,
                      origin)) {
    gaps_ = {};
    return;
  }
  gaps_ = measureGaps(pixels, shown.rect.translated(-origin), tolerance_);
}

QColor CaliperOverlay::currentColor() const {
  const QPoint device = devicePointFor(cursor_);
  if (frozen())
    return sampleColor(capture_.source, device);
  if (!live_.isValid() || !live_.covers(device))
    return {};
  return sampleColor(live_.image(), live_.toImage(device));
}

void CaliperOverlay::copyColor(bool asRgb) {
  const QColor color = currentColor();
  if (!color.isValid())
    return;
  const QString text = asRgb ? formatRgb(color) : formatHex(color);
  QString error;
  if (copyTextToClipboard(text, error)) {
    lastCopied_ = text;
    // Kept, so a palette can be gathered rather than one colour at a time.
    if (!swatches_.contains(color))
      swatches_.append(color);
    setStatus(QStringLiteral("Copied %1  ·  %2 kept")
                  .arg(text)
                  .arg(swatches_.size()));
  } else {
    setStatus(error);
  }
  update();
}

QString CaliperOverlay::currentRuler() const {
  if (!rulerValid_)
    return {};
  return formatLength(
      reportedDistance(QPointF(rulerFrom_), QPointF(rulerTo_), capture_, unit_),
      unit_);
}

void CaliperOverlay::seedCursorFromPointer() {
  QPoint global;
  QString error;
  if (!probeCursorPosition(global, error))
    return;
  // Hyprland reports layout coordinates; the widget covers one monitor.
  cursor_ = localCursorFor(global, capture_.monitor);
}

bool CaliperOverlay::pixelsCovering(const QRect &deviceRect, QImage &image,
                                    QPoint &origin) {
  if (frozen()) {
    image = capture_.source;
    origin = QPoint(0, 0);
    return true;
  }
  QString error;
  if (!live_.ensureCovering(capture_.monitor, deviceRect, error)) {
    setStatus(error);
    return false;
  }
  image = live_.image();
  origin = live_.deviceRect().topLeft();
  return true;
}

SnapResult CaliperOverlay::snapAt(QPoint deviceCursor) {
  QImage pixels;
  QPoint origin;
  if (!pixelsAround(deviceCursor, pixels, origin))
    return {};

  SnapResult result = snapRect(pixels, deviceCursor - origin, tolerance_);
  // A side that ran off the tile without meeting an edge has not been
  // measured, it has merely run out of pixels. Read the whole screen and ask
  // again rather than report an element that stops where the grab did.
  if (!result.enclosed() && !frozen() && !live_.isWhole(capture_.monitor)) {
    QString error;
    if (live_.captureWhole(capture_.monitor, error)) {
      origin = live_.deviceRect().topLeft();
      result = snapRect(live_.image(), deviceCursor - origin, tolerance_);
    }
  }
  result.rect.translate(origin);
  return result;
}

void CaliperOverlay::updateHover() {
  const QPointF devicePoint = capture_.toDevice(cursor_);
  const QPoint device(qFloor(devicePoint.x()), qFloor(devicePoint.y()));
  hovered_ = snapAt(device);
  updateGaps();
}

void CaliperOverlay::applySettings(const Settings &settings) {
  tolerance_ = settings.tolerance;
  unit_ = settings.points ? Unit::LogicalPoints : Unit::DevicePixels;
  loupeZoom_ = settings.loupeZoom;
  exportPadding_ = settings.exportPadding;
}

void CaliperOverlay::setTolerance(Tolerance tolerance) {
  if (tolerance == tolerance_)
    return;
  tolerance_ = tolerance;
  // A held measurement was taken at the old tolerance, so it no longer says
  // what the reading means. Re-take it rather than leave a stale number up.
  if (held_.valid && !dragging_) {
    QImage pixels;
    QPoint origin;
    if (pixelsCovering(held_.rect, pixels, origin)) {
      SnapResult retaken =
          snapToBounds(pixels, held_.rect.translated(-origin), tolerance_);
      retaken.rect.translate(origin);
      held_ = retaken;
    }
  }
  updateHover();
  update();
}

SnapResult CaliperOverlay::displayed() const {
  if (held_.valid)
    return held_;
  // An unenclosed hover is the surrounding page, not an element; measuring it
  // would report the distance to the screen edges as though it meant something.
  return hovered_.enclosed() ? hovered_ : SnapResult{};
}

QString CaliperOverlay::currentMeasurement() const {
  const SnapResult shown = displayed();
  if (!shown.valid)
    return {};
  return formatSize(shown.rect, capture_, unit_);
}

void CaliperOverlay::keyPressEvent(QKeyEvent *event) {
  switch (event->key()) {
  case Qt::Key_Escape:
  case Qt::Key_Q:
    event->accept();
    // Escape backs out one step at a time: it drops a held measurement first,
    // so a mis-drag does not cost the whole session.
    // Escape backs out of the marks first, so a session's work is never lost
    // to one keystroke aimed at a single stray measurement. q always quits.
    if (event->key() == Qt::Key_Escape && showKeys_) {
      showKeys_ = false;
      update();
      return;
    }
    if (event->key() == Qt::Key_Escape && hasMarks()) {
      clearMarks();
      return;
    }
    QCoreApplication::quit();
    return;
  case Qt::Key_T:
    event->accept();
    setTolerance(nextTolerance(tolerance_));
    return;
  case Qt::Key_F:
    event->accept();
    setFrozen(!frozen());
    return;
  case Qt::Key_S:
    event->accept();
    unit_ = unit_ == Unit::DevicePixels ? Unit::LogicalPoints
                                        : Unit::DevicePixels;
    update();
    return;
  case Qt::Key_Left:
  case Qt::Key_Right:
  case Qt::Key_Up:
  case Qt::Key_Down: {
    event->accept();
    // Ten with shift, for crossing a gap without forty presses.
    const int step = event->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1;
    const QPoint delta =
        event->key() == Qt::Key_Left    ? QPoint(-step, 0)
        : event->key() == Qt::Key_Right ? QPoint(step, 0)
        : event->key() == Qt::Key_Up    ? QPoint(0, -step)
                                        : QPoint(0, step);
    nudge(delta);
    return;
  }
  case Qt::Key_Question:
  case Qt::Key_Slash:
    event->accept();
    showKeys_ = !showKeys_;
    update();
    return;
  case Qt::Key_G:
    event->accept();
    showGaps_ = !showGaps_;
    updateGaps();
    update();
    return;
  case Qt::Key_Z:
    event->accept();
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
      // Magnification only means anything with the loupe up.
      loupeZoom_ = nextLoupeZoom(loupeZoom_);
      showLoupe_ = true;
    } else if (event->modifiers().testFlag(Qt::ShiftModifier)) {
      // Cycling only means anything while the loupe is up, so turn it on
      // rather than change a setting the user cannot see. V is already a
      // vertical guide, so this sits with the loupe it belongs to.
      colorVision_ = nextColorVision(colorVision_);
      showLoupe_ = true;
    } else {
      showLoupe_ = !showLoupe_;
    }
    update();
    return;
  case Qt::Key_C:
    event->accept();
    copyColor(event->modifiers().testFlag(Qt::ShiftModifier));
    return;
  case Qt::Key_O:
    event->accept();
    readText();
    return;
  case Qt::Key_X:
    event->accept();
    showCrosshair_ = !showCrosshair_;
    update();
    return;
  case Qt::Key_V:
    event->accept();
    addGuide(Qt::Horizontal);
    return;
  case Qt::Key_H:
    event->accept();
    addGuide(Qt::Vertical);
    return;
  case Qt::Key_Space:
    event->accept();
    pinCurrent();
    return;
  case Qt::Key_Return:
  case Qt::Key_Enter:
    event->accept();
    if (event->modifiers().testFlag(Qt::ShiftModifier))
      saveAnnotated();
    else
      copySummary();
    return;
  default:
    break;
  }
  QWidget::keyPressEvent(event);
}

void CaliperOverlay::mouseMoveEvent(QMouseEvent *event) {
  cursor_ = event->position();
  if (movingHeld_) {
    const QPoint device = devicePointFor(cursor_);
    held_.rect.translate(device - moveAnchor_);
    moveAnchor_ = device;
    updateGaps();
    update();
    return;
  }
  if (dragging_) {
    dragCurrent_ = cursor_;
    if (rulerDragging_)
      rulerTo_ = devicePointFor(cursor_);
  } else {
    updateHover();
  }
  update();
  QWidget::mouseMoveEvent(event);
}

void CaliperOverlay::mousePressEvent(QMouseEvent *event) {
  if (event->button() != Qt::LeftButton) {
    QWidget::mousePressEvent(event);
    return;
  }
  event->accept();
  // A press inside the held measurement picks it up rather than starting a
  // new one, so a snapped result can be carried somewhere for comparison.
  const QPoint devicePress = devicePointFor(event->position());
  if (held_.valid && held_.rect.contains(devicePress) &&
      !event->modifiers().testFlag(Qt::ShiftModifier)) {
    movingHeld_ = true;
    moveAnchor_ = devicePress;
    return;
  }
  suspendSnapping_ = event->modifiers().testFlag(Qt::ControlModifier);
  dragging_ = true;
  rulerDragging_ = event->modifiers().testFlag(Qt::ShiftModifier);
  dragOrigin_ = event->position();
  dragCurrent_ = dragOrigin_;
  if (rulerDragging_) {
    rulerFrom_ = devicePointFor(dragOrigin_);
    rulerTo_ = rulerFrom_;
    rulerValid_ = false;
  } else {
    held_ = {};
    updateGaps();
  }
  update();
}

void CaliperOverlay::mouseReleaseEvent(QMouseEvent *event) {
  if (event->button() == Qt::LeftButton && movingHeld_) {
    event->accept();
    movingHeld_ = false;
    return;
  }
  if (event->button() != Qt::LeftButton || !dragging_) {
    QWidget::mouseReleaseEvent(event);
    return;
  }
  event->accept();
  const bool raw = suspendSnapping_;
  suspendSnapping_ = false;
  dragging_ = false;
  dragCurrent_ = event->position();

  if (rulerDragging_) {
    rulerDragging_ = false;
    rulerTo_ = devicePointFor(dragCurrent_);
    const QLineF span{QPointF(rulerFrom_), QPointF(rulerTo_)};
    if (span.length() < kDragSlop) {
      rulerValid_ = false;
    } else {
      // Both ends move onto the edges bounding what was dragged across, so a
      // gap reads as the gap rather than as wherever the mouse started.
      const Qt::Orientation axis = rulerAxis(rulerFrom_, rulerTo_);
      QImage pixels;
      QPoint origin;
      if (pixelsAround(rulerFrom_, pixels, origin)) {
        rulerFrom_ = snapEndpoint(pixels, rulerFrom_ - origin, axis,
                                  kEndpointSnapRadius, tolerance_) + origin;
      }
      if (pixelsAround(rulerTo_, pixels, origin)) {
        rulerTo_ = snapEndpoint(pixels, rulerTo_ - origin, axis,
                                kEndpointSnapRadius, tolerance_) + origin;
      }
      rulerValid_ = true;
    }
    update();
    return;
  }

  const QLineF travel(dragOrigin_, dragCurrent_);
  if (travel.length() < kDragSlop) {
    // A click keeps whatever the cursor was already measuring.
    cursor_ = dragCurrent_;
    updateHover();
    held_ = hovered_.enclosed() ? hovered_ : SnapResult{};
  } else if (raw) {
    // Measured exactly as drawn. Snapping is worse than useless on gradients
    // and photographs, where every pixel is an edge.
    SnapResult exact;
    exact.rect = deviceRectFor(QRectF(dragOrigin_, dragCurrent_));
    exact.valid = !exact.rect.isEmpty();
    exact.leftFound = exact.rightFound = exact.topFound = exact.bottomFound = true;
    held_ = exact;
  } else {
    const QRect loose = deviceRectFor(QRectF(dragOrigin_, dragCurrent_));
    QImage pixels;
    QPoint origin;
    if (pixelsCovering(loose, pixels, origin)) {
      SnapResult snapped =
          snapToBounds(pixels, loose.translated(-origin), tolerance_);
      snapped.rect.translate(origin);
      held_ = snapped;
    }
  }
  updateGaps();
  update();
}

void CaliperOverlay::wheelEvent(QWheelEvent *event) {
  const int steps = event->angleDelta().y() / 120;
  if (steps == 0) {
    QWidget::wheelEvent(event);
    return;
  }
  event->accept();
  // The wheel walks the same four steps the T key cycles.
  Tolerance moved = tolerance_;
  for (int i = 0; i < std::abs(steps); ++i)
    moved = nextTolerance(moved);
  setTolerance(moved);
}

void CaliperOverlay::paintEvent(QPaintEvent *) {
  QPainter painter(this);
  paintEverything(painter);
}

void CaliperOverlay::paintEverything(QPainter &painter) {
  // One path, used by the widget and by the headless render alike. Keeping two
  // in step by hand already failed once: the key card was drawn on screen but
  // missing from the render.
  paintFrozenFrame(painter);
  paintDragRect(painter);
  paintMarks(painter, QRectF(rect()));
  paintLoupePanel(painter);
  paintKeyCard(painter);
  paintHint(painter);
}

void CaliperOverlay::paintMarks(QPainter &painter, const QRectF &bounds) {
  paintCrosshair(painter, bounds);
  paintGuides(painter, bounds);
  paintPins(painter, bounds);
  paintMeasurement(painter, bounds);
  paintGaps(painter, bounds);
  paintRuler(painter, bounds);
}

void CaliperOverlay::paintFrozenFrame(QPainter &painter) {
  if (capture_.preview.isNull())
    return;
  painter.drawImage(rect(), capture_.preview);
  painter.fillRect(rect(), theme::scrim());
}

void CaliperOverlay::paintDragRect(QPainter &painter) {
  if (!dragging_ || rulerDragging_)
    return;
  const QRectF loose = QRectF(dragOrigin_, dragCurrent_).normalized();
  if (loose.isEmpty())
    return;

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.setPen(QPen(theme::labelMuted(), 1.0, Qt::DashLine));
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(loose);
  painter.restore();
}

void CaliperOverlay::paintMeasurement(QPainter &painter,
                                      const QRectF &bounds) {
  SnapResult shown = displayed();
  // While dragging, show what the drawn box would snap to, so the result is
  // visible before the button comes up.
  if (dragging_ && !rulerDragging_ && capture_.hasPixels()) {
    const QRectF loose = QRectF(dragOrigin_, dragCurrent_).normalized();
    shown = loose.width() >= kDragSlop && loose.height() >= kDragSlop
                ? snapToBounds(capture_.source, deviceRectFor(loose), tolerance_)
                : SnapResult{};
  }
  if (!shown.valid)
    return;

  const QRectF box = logicalRectFor(shown.rect);
  if (box.isEmpty())
    return;

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.fillRect(box, theme::accentSoft());
  painter.setPen(QPen(theme::accent(), 1.0));
  painter.setBrush(Qt::NoBrush);
  // A QRectF outline is drawn on the boundary, which would sit half a pixel
  // outside the region it describes.
  painter.drawRect(box.adjusted(0, 0, -1, -1));
  painter.restore();

  paintDimensions(painter, box, shown.rect, bounds);
}

void CaliperOverlay::paintDimensions(QPainter &painter, const QRectF &box,
                                     const QRect &deviceRect,
                                     const QRectF &bounds) {
  const QRectF reported = reportedRect(deviceRect, capture_, unit_);
  const qreal reportedWidth = unit_ == Unit::DevicePixels ? deviceRect.width()
                                                          : reported.width();
  const qreal reportedHeight = unit_ == Unit::DevicePixels ? deviceRect.height()
                                                           : reported.height();

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.setPen(QPen(theme::accent(), 1.0));

  if (box.width() >= kMinimumDimensionSpan) {
    qreal y = box.bottom() + kDimensionGap;
    if (y > bounds.bottom() - kMinimumDimensionSpan)
      y = box.top() - kDimensionGap;
    painter.drawLine(QPointF(box.left(), y), QPointF(box.right(), y));
    painter.drawLine(QPointF(box.left(), y - kDimensionCap),
                     QPointF(box.left(), y + kDimensionCap));
    painter.drawLine(QPointF(box.right(), y - kDimensionCap),
                     QPointF(box.right(), y + kDimensionCap));
    theme::paintLabel(painter, formatLength(reportedWidth, unit_),
                      QPointF(box.center().x(), y), theme::Anchor::Centered,
                      bounds);
  }

  if (box.height() >= kMinimumDimensionSpan) {
    qreal x = box.right() + kDimensionGap;
    if (x > bounds.right() - kMinimumDimensionSpan)
      x = box.left() - kDimensionGap;
    painter.drawLine(QPointF(x, box.top()), QPointF(x, box.bottom()));
    painter.drawLine(QPointF(x - kDimensionCap, box.top()),
                     QPointF(x + kDimensionCap, box.top()));
    painter.drawLine(QPointF(x - kDimensionCap, box.bottom()),
                     QPointF(x + kDimensionCap, box.bottom()));
    theme::paintLabel(painter, formatLength(reportedHeight, unit_),
                      QPointF(x, box.center().y()), theme::Anchor::Centered,
                      bounds);
  }
  painter.restore();

  // A box too small to carry dimension lines still needs its size shown.
  if (box.width() < kMinimumDimensionSpan && box.height() < kMinimumDimensionSpan) {
    theme::paintLabel(painter, formatSize(deviceRect, capture_, unit_),
                      QPointF(box.center().x(), box.top()),
                      theme::Anchor::Above, bounds);
  }
}

void CaliperOverlay::paintRuler(QPainter &painter,
                                const QRectF &bounds) {
  const bool live = rulerDragging_;
  if (!live && !rulerValid_)
    return;
  const QPointF from = capture_.toLogical(QPointF(rulerFrom_));
  const QPointF to = capture_.toLogical(QPointF(rulerTo_));
  const QLineF line(from, to);
  if (line.length() < 1.0)
    return;

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(QPen(theme::accent(), 1.0));
  painter.drawLine(line);
  // End caps sit across the line, so the two ends read as the thing measured
  // rather than as an arrow pointing somewhere.
  const QPointF across =
      QLineF(line).normalVector().unitVector().p2() - line.p1();
  painter.drawLine(from - across * kRulerCap, from + across * kRulerCap);
  painter.drawLine(to - across * kRulerCap, to + across * kRulerCap);
  painter.restore();

  const QString text = formatLength(
      reportedDistance(QPointF(rulerFrom_), QPointF(rulerTo_), capture_, unit_),
      unit_);
  theme::paintLabel(painter, text, line.center(), theme::Anchor::Centered,
                    bounds);
}

void CaliperOverlay::paintGaps(QPainter &painter, const QRectF &bounds) {
  if (!showGaps_ || !gaps_.valid)
    return;
  const SnapResult shown = displayed();
  if (!shown.valid)
    return;

  const QRectF box = logicalRectFor(shown.rect);
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.setPen(QPen(theme::accent(), 1.0, Qt::DotLine));

  const auto drawGap = [&](bool found, int devicePixels, QPointF start,
                           QPointF end, bool horizontal) {
    if (!found || devicePixels <= 0)
      return;
    painter.drawLine(start, end);
    const qreal reported = horizontal
                               ? reportedWidth(devicePixels, capture_, unit_)
                               : reportedHeight(devicePixels, capture_, unit_);
    theme::paintLabel(painter, formatLength(reported, unit_),
                      QLineF(start, end).center(), theme::Anchor::Centered,
                      bounds);
  };

  const qreal midY = box.center().y();
  const qreal midX = box.center().x();
  drawGap(gaps_.leftFound, gaps_.left,
          QPointF(box.left() - reportedWidth(gaps_.left, capture_,
                                             Unit::LogicalPoints),
                  midY),
          QPointF(box.left(), midY), true);
  drawGap(gaps_.rightFound, gaps_.right, QPointF(box.right(), midY),
          QPointF(box.right() + reportedWidth(gaps_.right, capture_,
                                              Unit::LogicalPoints),
                  midY),
          true);
  drawGap(gaps_.topFound, gaps_.top,
          QPointF(midX, box.top() - reportedHeight(gaps_.top, capture_,
                                                   Unit::LogicalPoints)),
          QPointF(midX, box.top()), false);
  drawGap(gaps_.bottomFound, gaps_.bottom, QPointF(midX, box.bottom()),
          QPointF(midX, box.bottom() + reportedHeight(gaps_.bottom, capture_,
                                                      Unit::LogicalPoints)),
          false);
  painter.restore();
}

void CaliperOverlay::paintLoupePanel(QPainter &painter) {
  if (!showLoupe_)
    return;
  const QPoint device = devicePointFor(cursor_);
  const QImage &pixels = frozen() ? capture_.source : live_.image();
  const QPoint local = frozen() ? device : live_.toImage(device);
  if (pixels.isNull())
    return;
  const QRectF bounds(rect());
  const QRectF target = loupePlacement(cursor_, bounds, kLoupeSize);
  paintLoupe(painter, pixels, local, target, loupeZoom_, colorVision_);

  const QColor color = currentColor();
  if (!color.isValid())
    return;
  if (colorVision_ != ColorVision::Normal) {
    theme::paintLabel(painter, colorVisionName(colorVision_),
                      QPointF(target.center().x(), target.top()),
                      theme::Anchor::Above, bounds);
  }
  // The swatch sits beside the hex so a near-black and a near-grey are not
  // told apart by reading six digits.
  const QRectF chip =
      theme::paintLabel(painter, formatHex(color),
                        QPointF(target.center().x() + 8.0, target.bottom() + 14.0),
                        theme::Anchor::Centered, bounds);
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.setBrush(color);
  painter.setPen(QPen(theme::labelMuted(), 1.0));
  painter.drawRect(QRectF(chip.left() - 18.0, chip.center().y() - 6.0, 12.0, 12.0));

  // The colours kept so far, newest first, so a palette can be built up
  // without leaving the overlay to check what was copied.
  qreal x = target.left();
  const qreal y = chip.bottom() + 8.0;
  for (int i = static_cast<int>(swatches_.size()) - 1;
       i >= 0 && x < target.right() - 10.0; --i) {
    painter.setBrush(swatches_.at(i));
    painter.drawRect(QRectF(x, y, 12.0, 12.0));
    x += 15.0;
  }
  painter.restore();
}

void CaliperOverlay::paintGuides(QPainter &painter, const QRectF &bounds) {
  if (session_.guides.isEmpty())
    return;

  // Guides are in layout coordinates; this surface covers one monitor.
  const QPoint monitorOrigin = capture_.monitor.geometry.topLeft();
  QVector<int> verticalGuides;
  QVector<int> horizontalGuides;
  for (const Guide &guide : session_.guides) {
    if (guide.orientation == Qt::Vertical)
      verticalGuides.append(guide.position - monitorOrigin.x());
    else
      horizontalGuides.append(guide.position - monitorOrigin.y());
  }

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.setPen(QPen(theme::labelMuted(), 1.0, Qt::DashLine));
  for (const int guide : verticalGuides)
    painter.drawLine(QPointF(guide, bounds.top()), QPointF(guide, bounds.bottom()));
  for (const int guide : horizontalGuides)
    painter.drawLine(QPointF(bounds.left(), guide), QPointF(bounds.right(), guide));
  painter.restore();

  // The distance between neighbouring guides is the reason to drop a second
  // one, so it is labelled without being asked for.
  const auto labelSpans = [&](QVector<int> guides, bool horizontalAxis) {
    std::sort(guides.begin(), guides.end());
    for (int i = 1; i < guides.size(); ++i) {
      const int span = guides.at(i) - guides.at(i - 1);
      if (span <= 0)
        continue;
      // The span is in logical units; the reported number follows whichever
      // unit the rest of the session is using.
      const qreal device = horizontalAxis ? span * capture_.deviceScaleX()
                                          : span * capture_.deviceScaleY();
      const qreal reported = horizontalAxis
                                 ? reportedWidth(device, capture_, unit_)
                                 : reportedHeight(device, capture_, unit_);
      const qreal middle = guides.at(i - 1) + span / 2.0;
      const QPointF at = horizontalAxis
                             ? QPointF(middle, bounds.top() + 24.0)
                             : QPointF(bounds.left() + 34.0, middle);
      theme::paintLabel(painter, formatLength(reported, unit_), at,
                        theme::Anchor::Centered, bounds);
    }
  };
  labelSpans(verticalGuides, true);
  labelSpans(horizontalGuides, false);
}

void CaliperOverlay::paintCrosshair(QPainter &painter, const QRectF &bounds) {
  if (!showCrosshair_)
    return;
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.setPen(QPen(theme::accentSoft(), 1.0));
  painter.drawLine(QPointF(bounds.left(), cursor_.y()),
                   QPointF(bounds.right(), cursor_.y()));
  painter.drawLine(QPointF(cursor_.x(), bounds.top()),
                   QPointF(cursor_.x(), bounds.bottom()));
  painter.restore();

  // Coordinates are reported in the same unit as every other measurement, so
  // switching units does not leave one number in a different space.
  const QPointF device = capture_.toDevice(cursor_);
  const QPointF reported =
      unit_ == Unit::DevicePixels ? device : QPointF(cursor_);
  theme::paintLabel(painter,
                    QStringLiteral("%1, %2  %3")
                        .arg(qRound(reported.x()))
                        .arg(qRound(reported.y()))
                        .arg(unitSuffix(unit_)),
                    QPointF(cursor_.x(), cursor_.y()), theme::Anchor::Below,
                    bounds);
}

void CaliperOverlay::paintPins(QPainter &painter, const QRectF &bounds) {
  for (const Measurement &pin : session_.measurements) {
    const QRect deviceRect = toDeviceRect(pin.rect);
    if (deviceRect.isEmpty())
      continue;
    const QRectF box = logicalRectFor(deviceRect);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, false);
    // Pinned measurements are drawn without a fill, so several of them stacked
    // do not tint the frame darker and darker.
    painter.setPen(QPen(theme::accent(), 1.0, Qt::DashLine));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(box.adjusted(0, 0, -1, -1));
    painter.restore();
    theme::paintLabel(painter, formatSize(deviceRect, capture_, unit_),
                      QPointF(box.center().x(), box.top()),
                      theme::Anchor::Below, bounds);
  }
}

void CaliperOverlay::addGuide(Qt::Orientation orientation) {
  const QPoint device = devicePointFor(cursor_);
  QPoint snapped = device;
  QImage pixels;
  QPoint origin;
  // A guide that lands a pixel off the edge it was aimed at is worse than no
  // guide, so it snaps the same way a ruler endpoint does.
  if (pixelsAround(device, pixels, origin)) {
    snapped = snapEndpoint(pixels, device - origin, orientation,
                           kEndpointSnapRadius, tolerance_) +
              origin;
  }

  // Stored in layout coordinates, because this is the same guide the
  // persistent tools draw and the session file keeps.
  const QPointF logical = capture_.toLogical(QPointF(snapped));
  const QPoint layoutPoint =
      capture_.monitor.geometry.topLeft() +
      QPoint(qRound(logical.x()), qRound(logical.y()));
  // Unconfined: a guide dropped while measuring should behave like every
  // other guide and run across the layout.
  const Guide guide{orientation == Qt::Horizontal ? layoutPoint.x()
                                                  : layoutPoint.y(),
                    orientation == Qt::Horizontal ? Qt::Vertical
                                                  : Qt::Horizontal,
                    QString()};
  if (session_.guides.contains(guide))
    return;
  session_.guides.append(guide);
  persistSession();
  update();
}

void CaliperOverlay::persistSession() {
  QString error;
  if (!saveSession(session_, error)) {
    setStatus(error);
    return;
  }
  // Nudge a running tools instance so the guide appears there too rather than
  // only after its next restart.
  if (controlServerRunning()) {
    QJsonObject reply;
    QString sendError;
    static_cast<void>(sendControlCommand(
        QJsonObject{{QStringLiteral("command"), QStringLiteral("reload")}},
        reply, sendError));
  }
}

QRect CaliperOverlay::toLayoutRect(const QRect &deviceRect) const {
  const QRectF logical = reportedRect(deviceRect, capture_, Unit::LogicalPoints);
  return QRect(capture_.monitor.geometry.topLeft() +
                   QPoint(qRound(logical.left()), qRound(logical.top())),
               QSize(qRound(logical.width()), qRound(logical.height())));
}

QRect CaliperOverlay::toDeviceRect(const QRect &layoutRect) const {
  const QPoint local = layoutRect.topLeft() - capture_.monitor.geometry.topLeft();
  const QPointF topLeft = capture_.toDevice(QPointF(local));
  const QPointF size = capture_.toDevice(
      QPointF(layoutRect.width(), layoutRect.height()));
  return QRect(QPoint(qRound(topLeft.x()), qRound(topLeft.y())),
               QSize(qRound(size.x()), qRound(size.y())));
}

void CaliperOverlay::nudge(QPoint step) {
  // The held measurement takes precedence: it is the thing being worked on.
  if (held_.valid) {
    held_.rect.translate(step);
    updateGaps();
    update();
    return;
  }
  // Otherwise the guide nearest the cursor moves, which is how a guide gets
  // placed exactly rather than approximately.
  if (session_.guides.isEmpty())
    return;
  const QPointF logical = capture_.toLogical(QPointF(devicePointFor(cursor_)));
  const QPoint layoutPoint =
      capture_.monitor.geometry.topLeft() +
      QPoint(qRound(logical.x()), qRound(logical.y()));
  const int index = guideNear(session_, layoutPoint, 24);
  if (index < 0)
    return;
  Guide &guide = session_.guides[index];
  guide.position += guide.orientation == Qt::Vertical ? step.x() : step.y();
  persistSession();
  update();
}

void CaliperOverlay::pinCurrent() {
  const SnapResult shown = displayed();
  if (!shown.valid)
    return;
  const Measurement pin{toLayoutRect(shown.rect)};
  if (session_.measurements.contains(pin))
    return;
  session_.measurements.append(pin);
  persistSession();
  update();
}

bool CaliperOverlay::hasMarks() const {
  return rulerValid_ || held_.valid || !session_.measurements.isEmpty() ||
         !session_.guides.isEmpty();
}

void CaliperOverlay::clearMarks() {
  rulerValid_ = false;
  held_ = {};
  if (!session_.guides.isEmpty() || !session_.measurements.isEmpty()) {
    session_.guides.clear();
    session_.measurements.clear();
    persistSession();
  }
  updateGaps();
  update();
}

QString CaliperOverlay::summaryText() const {
  QStringList lines;
  for (const Measurement &pin : session_.measurements)
    lines << formatSize(toDeviceRect(pin.rect), capture_, unit_);
  const SnapResult shown = displayed();
  if (shown.valid) {
    const QString size = formatSize(shown.rect, capture_, unit_);
    if (!lines.contains(size) || session_.measurements.isEmpty())
      lines << size;
  }
  if (rulerValid_)
    lines << QStringLiteral("distance %1").arg(currentRuler());
  if (showGaps_ && gaps_.valid) {
    QStringList sides;
    if (gaps_.leftFound)
      sides << QStringLiteral("left %1")
                   .arg(formatLength(reportedWidth(gaps_.left, capture_, unit_), unit_));
    if (gaps_.rightFound)
      sides << QStringLiteral("right %1")
                   .arg(formatLength(reportedWidth(gaps_.right, capture_, unit_), unit_));
    if (gaps_.topFound)
      sides << QStringLiteral("top %1")
                   .arg(formatLength(reportedHeight(gaps_.top, capture_, unit_), unit_));
    if (gaps_.bottomFound)
      sides << QStringLiteral("bottom %1")
                   .arg(formatLength(reportedHeight(gaps_.bottom, capture_, unit_), unit_));
    if (!sides.isEmpty())
      lines << QStringLiteral("gaps %1").arg(sides.join(QStringLiteral(", ")));
  }
  QVector<int> vertical;
  QVector<int> horizontal;
  for (const Guide &guide : session_.guides) {
    if (guide.orientation == Qt::Vertical)
      vertical.append(guide.position);
    else
      horizontal.append(guide.position);
  }
  std::sort(vertical.begin(), vertical.end());
  for (int i = 1; i < vertical.size(); ++i) {
    const qreal device =
        (vertical.at(i) - vertical.at(i - 1)) * capture_.deviceScaleX();
    lines << QStringLiteral("guides %1")
                 .arg(formatLength(reportedWidth(device, capture_, unit_), unit_));
  }
  std::sort(horizontal.begin(), horizontal.end());
  for (int i = 1; i < horizontal.size(); ++i) {
    const qreal device =
        (horizontal.at(i) - horizontal.at(i - 1)) * capture_.deviceScaleY();
    lines << QStringLiteral("guides %1")
                 .arg(formatLength(reportedHeight(device, capture_, unit_), unit_));
  }
  return lines.join(QLatin1Char('\n'));
}

void CaliperOverlay::readText() {
  const SnapResult shown = displayed();
  if (!shown.valid) {
    setStatus(QStringLiteral("Measure something to read first"));
    update();
    return;
  }
  QImage pixels;
  QPoint origin;
  if (!pixelsCovering(shown.rect, pixels, origin)) {
    update();
    return;
  }

  const QImage region = pixels.copy(shown.rect.translated(-origin));
  QString text;
  QString error;
  if (!recogniseText(region, text, error)) {
    setStatus(error);
    update();
    return;
  }
  if (text.isEmpty()) {
    setStatus(QStringLiteral("No text in that"));
    update();
    return;
  }
  if (copyTextToClipboard(text, error)) {
    lastCopied_ = text;
    setStatus(QStringLiteral("Copied %1 character%2 of text")
                  .arg(text.size())
                  .arg(text.size() == 1 ? QString() : QStringLiteral("s")));
  } else {
    setStatus(error);
  }
  update();
}

void CaliperOverlay::copySummary() {
  const QString summary = summaryText();
  if (summary.isEmpty()) {
    setStatus(QStringLiteral("Nothing measured yet"));
    update();
    return;
  }
  QString error;
  if (copyTextToClipboard(summary, error)) {
    lastCopied_ = summary;
    setStatus(QStringLiteral("Copied %1 measurement%2")
                  .arg(summary.count(QLatin1Char('\n')) + 1)
                  .arg(summary.contains(QLatin1Char('\n')) ? QStringLiteral("s")
                                                          : QString()));
  } else {
    setStatus(error);
  }
  update();
}

void CaliperOverlay::saveAnnotated() {
  QImage annotated = renderAnnotated();
  // What was measured is the point; the rest of the screen is context nobody
  // asked for. A little padding keeps the marks and labels in frame.
  const SnapResult shown = displayed();
  if (!annotated.isNull() && shown.valid) {
    const int padding = exportPadding_;
    const QRect area =
        shown.rect.adjusted(-padding, -padding, padding, padding)
            .intersected(QRect(QPoint(0, 0), annotated.size()));
    if (!area.isEmpty())
      annotated = annotated.copy(area);
  }
  QString error;
  const QString path = saveAnnotatedImage(annotated, error);
  if (path.isEmpty()) {
    setStatus(error);
  } else {
    setStatus(QStringLiteral("Saved %1").arg(path));
    sendCaliperNotification(QStringLiteral("Measurement saved to %1").arg(path));
  }
  update();
}

QString CaliperOverlay::hintText() const {
  if (!status_.isEmpty())
    return status_;

  // Only what changes and cannot be read off the screen itself. Everything
  // else lives behind ? — a bar listing a dozen keys is read once and then
  // ignored forever.
  QStringList parts;
  parts << toleranceName(tolerance_);
  parts << unitSuffix(unit_);
  if (frozen())
    parts << QStringLiteral("frozen");
  if (colorVision_ != ColorVision::Normal)
    parts << colorVisionName(colorVision_);
  parts << QStringLiteral("? keys");
  return parts.join(QStringLiteral("  ·  "));
}

namespace {
/** The key list, grouped. An empty key marks a heading. */
QVector<QPair<QString, QString>> keyCardRows() {
  return {{{}, QStringLiteral("Measure")},
          {QStringLiteral("hover"), QStringLiteral("size of whatever is under the cursor")},
          {QStringLiteral("drag"), QStringLiteral("snap to the object inside")},
          {QStringLiteral("ctrl-drag"), QStringLiteral("measure exactly as drawn, no snapping")},
          {QStringLiteral("shift-drag"), QStringLiteral("distance between two points")},
          {QStringLiteral("drag inside"), QStringLiteral("carry the measurement somewhere else")},
          {QStringLiteral("arrows"), QStringLiteral("nudge it, or the nearest guide")},
          {QStringLiteral("space"), QStringLiteral("keep this measurement, even after quitting")},
          {{}, QStringLiteral("Show")},
          {QStringLiteral("G"), QStringLiteral("gaps around the element")},
          {QStringLiteral("X"), QStringLiteral("crosshair and coordinates")},
          {QStringLiteral("Z"), QStringLiteral("magnifier")},
          {QStringLiteral("ctrl-Z"), QStringLiteral("magnification")},
          {QStringLiteral("shift-Z"), QStringLiteral("colour-vision simulation")},
          {QStringLiteral("V   H"), QStringLiteral("drop a guide")},
          {{}, QStringLiteral("Set")},
          {QStringLiteral("T"), QStringLiteral("tolerance: off, low, medium, high")},
          {QStringLiteral("S"), QStringLiteral("device pixels or logical points")},
          {QStringLiteral("F"), QStringLiteral("freeze the screen, for moving content")},
          {{}, QStringLiteral("Take")},
          {QStringLiteral("C"), QStringLiteral("copy the colour, and keep it as a swatch")},
          {QStringLiteral("O"), QStringLiteral("read the text in the measurement")},
          {QStringLiteral("enter"), QStringLiteral("copy every measurement")},
          {QStringLiteral("shift-enter"), QStringLiteral("save an annotated picture")},
          {{}, QStringLiteral("Leave")},
          {QStringLiteral("Esc"), QStringLiteral("clear the marks, then quit")},
          {QStringLiteral("q"), QStringLiteral("quit")}};
}
} // namespace

void CaliperOverlay::paintKeyCard(QPainter &painter) {
  if (!showKeys_)
    return;
  const QVector<QPair<QString, QString>> rows = keyCardRows();
  const QFont keyFont = theme::labelFont();
  const QFont textFont = theme::hintFont();
  const QFontMetricsF keyMetrics(keyFont);
  const QFontMetricsF textMetrics(textFont);

  const qreal rowHeight = textMetrics.height() + 7.0;
  qreal keyColumn = 0;
  qreal textColumn = 0;
  for (const auto &[key, text] : rows) {
    keyColumn = std::max(keyColumn, keyMetrics.horizontalAdvance(key));
    textColumn = std::max(textColumn, textMetrics.horizontalAdvance(text));
  }

  constexpr qreal padding = 22.0;
  constexpr qreal gutter = 20.0;
  const QSizeF size(keyColumn + gutter + textColumn + padding * 2,
                    static_cast<qreal>(rows.size()) * rowHeight + padding * 2);
  const QRectF bounds(rect());
  const QRectF card(bounds.center().x() - size.width() / 2,
                    bounds.center().y() - size.height() / 2, size.width(),
                    size.height());

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(QPen(theme::accent(), 1.0));
  painter.setBrush(theme::labelBackground());
  painter.drawRoundedRect(card, 10.0, 10.0);

  qreal y = card.top() + padding;
  for (const auto &[key, text] : rows) {
    if (key.isEmpty()) {
      // A heading, set in the accent so the groups read apart at a glance.
      painter.setFont(textFont);
      painter.setPen(theme::accent());
      painter.drawText(QRectF(card.left() + padding, y, size.width(), rowHeight),
                       Qt::AlignVCenter | Qt::AlignLeft, text.toUpper());
    } else {
      painter.setFont(keyFont);
      painter.setPen(theme::labelText());
      painter.drawText(QRectF(card.left() + padding, y, keyColumn, rowHeight),
                       Qt::AlignVCenter | Qt::AlignLeft, key);
      painter.setFont(textFont);
      painter.setPen(theme::labelMuted());
      painter.drawText(QRectF(card.left() + padding + keyColumn + gutter, y,
                              textColumn, rowHeight),
                       Qt::AlignVCenter | Qt::AlignLeft, text);
    }
    y += rowHeight;
  }
  painter.restore();
}


void CaliperOverlay::paintHint(QPainter &painter) {
  const QString text = hintText();
  if (text.isEmpty())
    return;
  const QRectF bounds(rect());
  theme::paintLabel(painter, text,
                    QPointF(bounds.center().x(), bounds.bottom() - 28.0),
                    theme::Anchor::Centered, bounds);
}

QImage CaliperOverlay::renderCurrentOutput() {
  QImage output(size(), QImage::Format_RGB32);
  output.fill(Qt::black);
  QPainter painter(&output);
  paintEverything(painter);
  painter.end();
  return output;
}

QImage CaliperOverlay::renderAnnotated() {
  // Saving needs the whole screen, which a live session never holds. The grab
  // stays local: saving must not quietly freeze the session as a side effect.
  QImage whole = capture_.source;
  if (whole.isNull()) {
    QString error;
    CaptureData frame;
    if (!captureMonitorPixels(capture_.monitor, frame, error)) {
      setStatus(error);
      return {};
    }
    whole = frame.source;
  }
  QImage output = whole.copy();
  QPainter painter(&output);
  // Marks are laid out in logical coordinates, so the painter is scaled to
  // capture resolution rather than the marks being recomputed. The saved
  // image then carries every pixel that was measured, not a downscale of it.
  painter.scale(capture_.deviceScaleX(), capture_.deviceScaleY());
  const QRectF bounds(QPointF(), QSizeF(capture_.monitor.geometry.size()));
  // No hint bar and no loupe: both are aids for the person driving, and
  // neither means anything in a saved measurement.
  paintMarks(painter, bounds);
  painter.end();
  return output;
}
