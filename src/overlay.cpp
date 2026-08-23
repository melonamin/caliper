/** @fileoverview The frozen-frame measuring overlay. */
#include "overlay.hpp"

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

void CaliperOverlay::updateHover() {
  if (!capture_.hasPixels()) {
    hovered_ = {};
    return;
  }
  const QPointF device = capture_.toDevice(cursor_);
  hovered_ = snapRect(capture_.source,
                      QPoint(qFloor(device.x()), qFloor(device.y())), tolerance_);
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
    if (held_.valid && event->key() == Qt::Key_Escape) {
      held_ = {};
      update();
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
  default:
    break;
  }
  QWidget::keyPressEvent(event);
}

void CaliperOverlay::mouseMoveEvent(QMouseEvent *event) {
  cursor_ = event->position();
  if (dragging_)
    dragCurrent_ = cursor_;
  else
    updateHover();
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
  dragOrigin_ = event->position();
  dragCurrent_ = dragOrigin_;
  held_ = {};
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
    paintMeasurement(painter);
  }
  paintHint(painter);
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
  if (!dragging_)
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

void CaliperOverlay::paintMeasurement(QPainter &painter) {
  SnapResult shown = displayed();
  // While dragging, show what the drawn box would snap to, so the result is
  // visible before the button comes up.
  if (dragging_ && capture_.hasPixels()) {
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

  paintDimensions(painter, box, shown.rect);
}

void CaliperOverlay::paintDimensions(QPainter &painter, const QRectF &box,
                                     const QRect &deviceRect) {
  const QRectF bounds(rect());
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

void CaliperOverlay::paintWaiting(QPainter &painter) {
  theme::paintLabel(painter, QStringLiteral("Capturing…"),
                    QRectF(rect()).center(), theme::Anchor::Centered,
                    QRectF(rect()));
}

QString CaliperOverlay::hintText() const {
  if (!status_.isEmpty())
    return status_;

  QStringList parts;
  parts << (held_.valid ? QStringLiteral("Esc clears")
                        : QStringLiteral("hover or drag to measure"));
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
    paintMeasurement(painter);
  }
  paintHint(painter);
  painter.end();
  return output;
}
