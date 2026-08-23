/** @fileoverview The magnifier and colour readout. */
#include "loupe.hpp"

#include "theme.hpp"

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace {
/** Distance from the cursor to the loupe's near corner. */
constexpr qreal kLoupeOffset = 22.0;
/** Below this cell size a grid would cost more pixels than it explains. */
constexpr int kGridMinimumCell = 4;
/** Shown for parts of the loupe that fall outside the captured frame. */
const QColor kOffFrame = QColor(0x1a, 0x1b, 0x20);
} // namespace

QColor sampleColor(const QImage &frame, QPoint devicePoint) {
  if (frame.isNull() || devicePoint.x() < 0 || devicePoint.y() < 0 ||
      devicePoint.x() >= frame.width() || devicePoint.y() >= frame.height())
    return {};
  const QColor sampled = frame.pixelColor(devicePoint);
  // The frame is opaque; carrying an alpha through would only produce
  // eight-digit hex nobody asked for.
  return {sampled.red(), sampled.green(), sampled.blue()};
}

QString formatHex(const QColor &color) {
  return color.isValid() ? color.name(QColor::HexRgb) : QString();
}

QString formatRgb(const QColor &color) {
  if (!color.isValid())
    return {};
  return QStringLiteral("rgb(%1, %2, %3)")
      .arg(color.red())
      .arg(color.green())
      .arg(color.blue());
}

QImage sampleRegion(const QImage &frame, QPoint center, int cells) {
  if (cells <= 0)
    return {};
  // An odd count guarantees a true middle cell for the sampled pixel.
  const int side = cells % 2 == 0 ? cells + 1 : cells;
  QImage region(side, side, QImage::Format_RGB32);
  region.fill(kOffFrame);
  if (frame.isNull())
    return region;

  const int half = side / 2;
  for (int y = 0; y < side; ++y) {
    const int sourceY = center.y() - half + y;
    if (sourceY < 0 || sourceY >= frame.height())
      continue;
    for (int x = 0; x < side; ++x) {
      const int sourceX = center.x() - half + x;
      if (sourceX < 0 || sourceX >= frame.width())
        continue;
      region.setPixel(x, y, frame.pixel(sourceX, sourceY));
    }
  }
  return region;
}

QRectF loupePlacement(const QPointF &cursor, const QRectF &bounds,
                      qreal size) {
  // Down and to the right by default, flipping only when that side has no
  // room, so the loupe stays where the eye expects it most of the time.
  qreal x = cursor.x() + kLoupeOffset;
  qreal y = cursor.y() + kLoupeOffset;
  if (x + size > bounds.right())
    x = cursor.x() - kLoupeOffset - size;
  if (y + size > bounds.bottom())
    y = cursor.y() - kLoupeOffset - size;
  // A cursor in a corner can leave neither side with room; staying inside the
  // screen matters more than staying clear of the cursor.
  x = std::clamp(x, bounds.left(), std::max(bounds.left(), bounds.right() - size));
  y = std::clamp(y, bounds.top(), std::max(bounds.top(), bounds.bottom() - size));
  return {x, y, size, size};
}

void paintLoupe(QPainter &painter, const QImage &frame, QPoint devicePoint,
                const QRectF &target, int zoom) {
  if (target.isEmpty() || zoom <= 0)
    return;
  const int cells = std::max(3, static_cast<int>(std::floor(target.width() / zoom)));
  const QImage region = sampleRegion(frame, devicePoint, cells);
  if (region.isNull())
    return;

  painter.save();
  painter.setClipRect(target);
  // Nearest-neighbour is the point: a magnifier that smooths its pixels hides
  // exactly the boundaries it exists to show.
  painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.drawImage(target, region);

  const qreal cell = target.width() / region.width();
  if (cell >= kGridMinimumCell) {
    const QColor grid(0, 0, 0, 40);
    painter.setPen(QPen(grid, 1.0));
    for (int i = 1; i < region.width(); ++i) {
      const qreal offset = i * cell;
      painter.drawLine(QPointF(target.left() + offset, target.top()),
                       QPointF(target.left() + offset, target.bottom()));
      painter.drawLine(QPointF(target.left(), target.top() + offset),
                       QPointF(target.right(), target.top() + offset));
    }
  }

  // The centre cell carries the colour every readout quotes, so it is marked
  // rather than left for the eye to find.
  const int middle = region.width() / 2;
  const QRectF centreCell(target.left() + middle * cell,
                          target.top() + middle * cell, cell, cell);
  painter.setBrush(Qt::NoBrush);
  painter.setPen(QPen(QColor(255, 255, 255, 220), 1.0));
  painter.drawRect(centreCell.adjusted(0, 0, -1, -1));
  painter.setPen(QPen(theme::accent(), 1.0));
  painter.drawRect(centreCell.adjusted(-1, -1, 0, 0));

  painter.setClipping(false);
  painter.setPen(QPen(theme::accent(), 1.0));
  painter.setBrush(Qt::NoBrush);
  painter.drawRect(target.adjusted(0, 0, -1, -1));
  painter.restore();
}
