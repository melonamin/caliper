/** @fileoverview The frozen-frame measuring overlay. */
#include "overlay.hpp"

#include "loupe.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <cmath>

namespace {
/** A press that moves less than this is a click on the hovered element. */
constexpr qreal kDragSlop = 3.0;
constexpr int kToleranceStep = 5;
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
  setAttribute(Qt::WA_OpaquePaintEvent, true);
  setCursor(Qt::CrossCursor);

  connect(&captureWatcher_, &QFutureWatcher<CaptureJob>::finished, this, [this] {
    const CaptureJob job = captureWatcher_.result();
    busy_ = false;
    if (job.ok) {
      capture_ = job.capture;
      setStatus(QString());
      seedCursorFromPointer();
      updateHover();
    } else {
      setStatus(job.error);
    }
    update();
    emit captureReady(job.ok, job.error);
  });
}

CaliperOverlay::~CaliperOverlay() {
  if (captureWatcher_.isRunning())
    captureWatcher_.waitForFinished();
}

void CaliperOverlay::startCapture() {
  if (captureStarted_)
    return;
  captureStarted_ = true;
  busy_ = true;
  setStatus(QStringLiteral("Capturing…"));

  const MonitorInfo monitor = capture_.monitor;
  captureWatcher_.setFuture(QtConcurrent::run([monitor] {
    CaptureJob job;
    job.ok = captureMonitorPixels(monitor, job.capture, job.error);
    return job;
  }));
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
  if (!showGaps_ || !shown.valid || !capture_.hasPixels()) {
    gaps_ = {};
    return;
  }
  gaps_ = measureGaps(capture_.source, shown.rect, tolerance_);
}

QColor CaliperOverlay::currentColor() const {
  if (!capture_.hasPixels())
    return {};
  return sampleColor(capture_.source, devicePointFor(cursor_));
}

void CaliperOverlay::copyColor(bool asRgb) {
  const QColor color = currentColor();
  if (!color.isValid())
    return;
  const QString text = asRgb ? formatRgb(color) : formatHex(color);
  QString error;
  if (copyTextToClipboard(text, error)) {
    lastCopied_ = text;
    setStatus(QStringLiteral("Copied %1").arg(text));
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

void CaliperOverlay::updateHover() {
  if (!capture_.hasPixels()) {
    hovered_ = {};
    return;
  }
  const QPointF device = capture_.toDevice(cursor_);
  hovered_ = snapRect(capture_.source,
                      QPoint(qFloor(device.x()), qFloor(device.y())), tolerance_);
  updateGaps();
}

void CaliperOverlay::setTolerance(int tolerance) {
  const int clamped = std::clamp(tolerance, 0, 100);
  if (clamped == tolerance_)
    return;
  tolerance_ = clamped;
  // A held measurement was taken at the old tolerance, so it no longer says
  // what the reading means. Re-take it rather than leave a stale number up.
  if (held_.valid && !dragging_)
    held_ = snapToBounds(capture_.source, held_.rect, tolerance_);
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
    if (event->key() == Qt::Key_Escape && hasMarks()) {
      clearMarks();
      return;
    }
    QCoreApplication::quit();
    return;
  case Qt::Key_BracketLeft:
    event->accept();
    setTolerance(tolerance_ - kToleranceStep);
    return;
  case Qt::Key_BracketRight:
    event->accept();
    setTolerance(tolerance_ + kToleranceStep);
    return;
  case Qt::Key_S:
    event->accept();
    unit_ = unit_ == Unit::DevicePixels ? Unit::LogicalPoints
                                        : Unit::DevicePixels;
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
    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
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
  if (event->button() != Qt::LeftButton || !dragging_) {
    QWidget::mouseReleaseEvent(event);
    return;
  }
  event->accept();
  dragging_ = false;
  dragCurrent_ = event->position();

  if (rulerDragging_) {
    rulerDragging_ = false;
    rulerTo_ = devicePointFor(dragCurrent_);
    const QLineF span{QPointF(rulerFrom_), QPointF(rulerTo_)};
    if (span.length() < kDragSlop) {
      rulerValid_ = false;
    } else if (capture_.hasPixels()) {
      // Both ends move onto the edges bounding what was dragged across, so a
      // gap reads as the gap rather than as wherever the mouse started.
      const Qt::Orientation axis = rulerAxis(rulerFrom_, rulerTo_);
      rulerFrom_ = snapEndpoint(capture_.source, rulerFrom_, axis,
                                kEndpointSnapRadius, tolerance_);
      rulerTo_ = snapEndpoint(capture_.source, rulerTo_, axis,
                              kEndpointSnapRadius, tolerance_);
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
  } else if (capture_.hasPixels()) {
    held_ = snapToBounds(capture_.source,
                         deviceRectFor(QRectF(dragOrigin_, dragCurrent_)),
                         tolerance_);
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
  setTolerance(tolerance_ + steps * kToleranceStep);
}

void CaliperOverlay::paintEvent(QPaintEvent *) {
  QPainter painter(this);
  paintFrozenFrame(painter);
  if (busy_) {
    paintWaiting(painter);
  } else {
    paintDragRect(painter);
    paintMarks(painter, QRectF(rect()));
    paintLoupePanel(painter);
  }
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
  if (capture_.preview.isNull()) {
    painter.fillRect(rect(), QColor(0x0d, 0x0e, 0x12));
    return;
  }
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
  if (!showLoupe_ || !capture_.hasPixels())
    return;
  const QRectF bounds(rect());
  const QRectF target = loupePlacement(cursor_, bounds, kLoupeSize);
  paintLoupe(painter, capture_.source, devicePointFor(cursor_), target,
             kLoupeZoom, colorVision_);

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
  painter.restore();
}

void CaliperOverlay::paintGuides(QPainter &painter, const QRectF &bounds) {
  if (verticalGuides_.isEmpty() && horizontalGuides_.isEmpty())
    return;

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.setPen(QPen(theme::labelMuted(), 1.0, Qt::DashLine));
  for (const int guide : verticalGuides_) {
    const qreal x = capture_.toLogical(QPointF(guide, 0)).x();
    painter.drawLine(QPointF(x, bounds.top()), QPointF(x, bounds.bottom()));
  }
  for (const int guide : horizontalGuides_) {
    const qreal y = capture_.toLogical(QPointF(0, guide)).y();
    painter.drawLine(QPointF(bounds.left(), y), QPointF(bounds.right(), y));
  }
  painter.restore();

  // The distance between neighbouring guides is the reason to drop a second
  // one, so it is labelled without being asked for.
  const auto labelSpans = [&](QVector<int> guides, bool horizontalAxis) {
    std::sort(guides.begin(), guides.end());
    for (int i = 1; i < guides.size(); ++i) {
      const int span = guides.at(i) - guides.at(i - 1);
      if (span <= 0)
        continue;
      const qreal reported = horizontalAxis
                                 ? reportedWidth(span, capture_, unit_)
                                 : reportedHeight(span, capture_, unit_);
      const qreal middle =
          horizontalAxis
              ? capture_.toLogical(QPointF(guides.at(i - 1) + span / 2.0, 0)).x()
              : capture_.toLogical(QPointF(0, guides.at(i - 1) + span / 2.0)).y();
      const QPointF at = horizontalAxis
                             ? QPointF(middle, bounds.top() + 24.0)
                             : QPointF(bounds.left() + 34.0, middle);
      theme::paintLabel(painter, formatLength(reported, unit_), at,
                        theme::Anchor::Centered, bounds);
    }
  };
  labelSpans(verticalGuides_, true);
  labelSpans(horizontalGuides_, false);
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
  for (const SnapResult &pin : pinned_) {
    if (!pin.valid)
      continue;
    const QRectF box = logicalRectFor(pin.rect);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, false);
    // Pinned measurements are drawn without a fill, so several of them stacked
    // do not tint the frame darker and darker.
    painter.setPen(QPen(theme::accent(), 1.0, Qt::DashLine));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(box.adjusted(0, 0, -1, -1));
    painter.restore();
    theme::paintLabel(painter, formatSize(pin.rect, capture_, unit_),
                      QPointF(box.center().x(), box.top()),
                      theme::Anchor::Below, bounds);
  }
}

void CaliperOverlay::addGuide(Qt::Orientation orientation) {
  if (!capture_.hasPixels())
    return;
  const QPoint device = devicePointFor(cursor_);
  // A guide that lands a pixel off the edge it was aimed at is worse than no
  // guide, so it snaps the same way a ruler endpoint does.
  const QPoint snapped = snapEndpoint(capture_.source, device, orientation,
                                      kEndpointSnapRadius, tolerance_);
  if (orientation == Qt::Horizontal) {
    if (!verticalGuides_.contains(snapped.x()))
      verticalGuides_.append(snapped.x());
  } else {
    if (!horizontalGuides_.contains(snapped.y()))
      horizontalGuides_.append(snapped.y());
  }
  update();
}

void CaliperOverlay::pinCurrent() {
  const SnapResult shown = displayed();
  if (!shown.valid)
    return;
  for (const SnapResult &pin : pinned_) {
    if (pin.rect == shown.rect)
      return;
  }
  pinned_.append(shown);
  update();
}

bool CaliperOverlay::hasMarks() const {
  return rulerValid_ || held_.valid || !pinned_.isEmpty() ||
         !verticalGuides_.isEmpty() || !horizontalGuides_.isEmpty();
}

void CaliperOverlay::clearMarks() {
  rulerValid_ = false;
  held_ = {};
  pinned_.clear();
  verticalGuides_.clear();
  horizontalGuides_.clear();
  updateGaps();
  update();
}

QString CaliperOverlay::summaryText() const {
  QStringList lines;
  for (const SnapResult &pin : pinned_)
    lines << formatSize(pin.rect, capture_, unit_);
  const SnapResult shown = displayed();
  if (shown.valid) {
    const QString size = formatSize(shown.rect, capture_, unit_);
    if (!lines.contains(size) || pinned_.isEmpty())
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
  QVector<int> vertical = verticalGuides_;
  std::sort(vertical.begin(), vertical.end());
  for (int i = 1; i < vertical.size(); ++i)
    lines << QStringLiteral("guides %1")
                 .arg(formatLength(
                     reportedWidth(vertical.at(i) - vertical.at(i - 1), capture_, unit_),
                     unit_));
  QVector<int> horizontal = horizontalGuides_;
  std::sort(horizontal.begin(), horizontal.end());
  for (int i = 1; i < horizontal.size(); ++i)
    lines << QStringLiteral("guides %1")
                 .arg(formatLength(
                     reportedHeight(horizontal.at(i) - horizontal.at(i - 1), capture_, unit_),
                     unit_));
  return lines.join(QLatin1Char('\n'));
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
  const QImage annotated = renderAnnotated();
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

void CaliperOverlay::paintWaiting(QPainter &painter) {
  theme::paintLabel(painter, QStringLiteral("Capturing…"),
                    QRectF(rect()).center(), theme::Anchor::Centered,
                    QRectF(rect()));
}

QString CaliperOverlay::hintText() const {
  if (!status_.isEmpty())
    return status_;

  QStringList parts;
  parts << (hasMarks() ? QStringLiteral("Esc clears")
                       : QStringLiteral("hover or drag to measure"));
  parts << QStringLiteral("shift-drag measures");
  parts << QStringLiteral("Z loupe %1")
               .arg(showLoupe_ ? QStringLiteral("off") : QStringLiteral("on"));
  parts << QStringLiteral("space pins");
  parts << QStringLiteral("V H guides");
  parts << QStringLiteral("X crosshair");
  if (showLoupe_) {
    parts << QStringLiteral("V vision %1").arg(colorVisionName(colorVision_));
  }
  parts << QStringLiteral("enter copies");
  parts << QStringLiteral("G gaps %1")
               .arg(showGaps_ ? QStringLiteral("off") : QStringLiteral("on"));
  parts << QStringLiteral("[ ] tolerance %1").arg(tolerance_);
  parts << QStringLiteral("S %1")
               .arg(unit_ == Unit::DevicePixels ? QStringLiteral("points")
                                                : QStringLiteral("pixels"));
  parts << QStringLiteral("q quits");
  return parts.join(QStringLiteral("  ·  "));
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
  paintFrozenFrame(painter);
  if (busy_) {
    paintWaiting(painter);
  } else {
    paintDragRect(painter);
    paintMarks(painter, QRectF(rect()));
    paintLoupePanel(painter);
  }
  paintHint(painter);
  painter.end();
  return output;
}

QImage CaliperOverlay::renderAnnotated() {
  if (!capture_.hasPixels())
    return {};
  QImage output = capture_.source.copy();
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
