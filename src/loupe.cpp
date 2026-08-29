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

QVector<int> loupeZoomSteps() { return {6, 11, 18, 28}; }

int nextLoupeZoom(int zoom) {
  const QVector<int> steps = loupeZoomSteps();
  const qsizetype at = steps.indexOf(zoom);
  return at < 0 ? steps.first() : steps.at((at + 1) % steps.size());
}

QString colorVisionName(ColorVision vision) {
  switch (vision) {
  case ColorVision::Protanopia:
    return QStringLiteral("protanopia");
  case ColorVision::Deuteranopia:
    return QStringLiteral("deuteranopia");
  case ColorVision::Tritanopia:
    return QStringLiteral("tritanopia");
  case ColorVision::Normal:
    break;
  }
  return QStringLiteral("normal");
}

ColorVision nextColorVision(ColorVision vision) {
  switch (vision) {
  case ColorVision::Normal:
    return ColorVision::Protanopia;
  case ColorVision::Protanopia:
    return ColorVision::Deuteranopia;
  case ColorVision::Deuteranopia:
    return ColorVision::Tritanopia;
  case ColorVision::Tritanopia:
    break;
  }
  return ColorVision::Normal;
}

QColor simulateColorVision(const QColor &color, ColorVision vision) {
  if (!color.isValid() || vision == ColorVision::Normal)
    return color;

  // Brettel/Viénot-style simulation in linear RGB. sRGB is gamma-encoded, so
  // mixing channels without linearising first exaggerates dark colours and
  // would make the simulation look worse than the deficiency is.
  const auto toLinear = [](int value) {
    const qreal channel = value / 255.0;
    return channel <= 0.04045 ? channel / 12.92
                              : std::pow((channel + 0.055) / 1.055, 2.4);
  };
  const auto toSrgb = [](qreal channel) {
    const qreal clamped = std::clamp(channel, 0.0, 1.0);
    const qreal encoded = clamped <= 0.0031308
                              ? clamped * 12.92
                              : 1.055 * std::pow(clamped, 1.0 / 2.4) - 0.055;
    return static_cast<int>(std::lround(std::clamp(encoded, 0.0, 1.0) * 255.0));
  };

  const qreal red = toLinear(color.red());
  const qreal green = toLinear(color.green());
  const qreal blue = toLinear(color.blue());

  qreal outRed = red;
  qreal outGreen = green;
  qreal outBlue = blue;
  switch (vision) {
  case ColorVision::Protanopia:
    outRed = 0.170556992 * red + 0.829443014 * green;
    outGreen = 0.170556991 * red + 0.829443008 * green;
    outBlue = -0.004517144 * red + 0.004517144 * green + blue;
    break;
  case ColorVision::Deuteranopia:
    outRed = 0.33066007 * red + 0.66933993 * green;
    outGreen = 0.33066007 * red + 0.66933993 * green;
    outBlue = -0.02785538 * red + 0.02785538 * green + blue;
    break;
  case ColorVision::Tritanopia:
    outRed = 1.255528 * red - 0.076749 * green - 0.178779 * blue;
    outGreen = -0.078411 * red + 0.930809 * green + 0.147602 * blue;
    outBlue = 0.004733 * red + 0.691367 * green + 0.303900 * blue;
    break;
  case ColorVision::Normal:
    break;
  }
  return {toSrgb(outRed), toSrgb(outGreen), toSrgb(outBlue)};
}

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
                const QRectF &target, int zoom, ColorVision vision) {
  if (target.isEmpty() || zoom <= 0)
    return;
  const int cells = std::max(3, static_cast<int>(std::floor(target.width() / zoom)));
  QImage region = sampleRegion(frame, devicePoint, cells);
  if (region.isNull())
    return;
  if (vision != ColorVision::Normal) {
    // The magnified square is small, so this stays cheap even per frame.
    for (int y = 0; y < region.height(); ++y) {
      for (int x = 0; x < region.width(); ++x) {
        region.setPixelColor(
            x, y, simulateColorVision(region.pixelColor(x, y), vision));
      }
    }
  }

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
