/** @fileoverview Builds synthetic captures for compositor-free testing. */
#include "synthetic.hpp"

#include <QPainter>

#include <algorithm>

namespace {

void paintShape(QPainter &painter, const SyntheticShape &shape) {
  painter.setRenderHint(QPainter::Antialiasing, shape.feather > 0);
  if (shape.feather <= 0) {
    painter.fillRect(shape.rect, shape.fill);
  } else {
    // A feathered shape is drawn as concentric rings fading outward, which
    // gives the detector the same gradual edge a real antialiased widget has.
    for (int step = shape.feather; step >= 1; --step) {
      QColor blended = shape.fill;
      blended.setAlphaF(static_cast<float>(step) /
                        static_cast<float>(shape.feather + 1));
      painter.fillRect(shape.rect.adjusted(-step, -step, step, step), blended);
    }
    painter.fillRect(shape.rect, shape.fill);
  }

  if (shape.borderWidth > 0 && shape.border.isValid()) {
    QPen pen(shape.border);
    pen.setWidth(shape.borderWidth);
    pen.setJoinStyle(Qt::MiterJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    const qreal inset = shape.borderWidth / 2.0;
    painter.drawRect(QRectF(shape.rect).adjusted(inset, inset, -inset, -inset));
  }
}

} // namespace

CaptureData makeSyntheticCapture(const QSize &logicalSize, qreal scale,
                                 const QColor &background,
                                 const QVector<SyntheticShape> &shapes) {
  CaptureData capture;
  const qreal safeScale = std::max<qreal>(scale, 0.01);
  const QSize pixelSize(qRound(logicalSize.width() * safeScale),
                        qRound(logicalSize.height() * safeScale));

  capture.monitor.name = QStringLiteral("SYNTHETIC-1");
  capture.monitor.geometry = QRect(QPoint(0, 0), logicalSize);
  capture.monitor.pixelSize = pixelSize;
  capture.monitor.scale = safeScale;
  capture.monitor.workspaceId = 1;

  QImage frame(pixelSize, QImage::Format_RGB32);
  frame.fill(background);
  {
    QPainter painter(&frame);
    for (const SyntheticShape &shape : shapes)
      paintShape(painter, shape);
  }
  capture.source = frame;
  // Nearest-neighbour keeps the preview a faithful downscale of known shapes;
  // smooth scaling would blur the very edges some tests assert on.
  capture.preview =
      frame.scaled(logicalSize, Qt::IgnoreAspectRatio, Qt::FastTransformation);
  return capture;
}
