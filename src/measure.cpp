/** @fileoverview Measurement units and their presentation. */
#include "measure.hpp"

#include <QLineF>

#include <cmath>

namespace {
/** Below this the value is treated as whole, well inside display precision. */
constexpr qreal kWholeEpsilon = 0.005;

/**
 * Renders one number, dropping the decimal when it is whole. Each number is
 * judged on its own: a rect 120.5 points wide and 60 tall reads as
 * "120.5 × 60", not "120.5 × 60.0".
 */
[[nodiscard]] QString formatNumber(qreal value) {
  const qreal rounded = std::round(value * 100.0) / 100.0;
  if (std::abs(rounded - std::round(rounded)) < kWholeEpsilon)
    return QString::number(qRound(rounded));
  return QString::number(rounded, 'f', 1);
}
} // namespace

QString unitSuffix(Unit unit) {
  return unit == Unit::DevicePixels ? QStringLiteral("px")
                                    : QStringLiteral("pt");
}

QRectF reportedRect(const QRect &deviceRect, const CaptureData &capture,
                    Unit unit) {
  if (unit == Unit::DevicePixels)
    return QRectF(deviceRect);
  // A device rect names inclusive pixels, so its extent runs to one past the
  // last one. Converting the corners without that would lose a pixel of width.
  const QPointF topLeft =
      capture.toLogical(QPointF(deviceRect.left(), deviceRect.top()));
  const QPointF bottomRight = capture.toLogical(
      QPointF(deviceRect.right() + 1, deviceRect.bottom() + 1));
  return QRectF(topLeft, bottomRight);
}

qreal reportedWidth(qreal devicePixels, const CaptureData &capture, Unit unit) {
  if (unit == Unit::DevicePixels)
    return devicePixels;
  const qreal scale = capture.deviceScaleX();
  return scale > 0 ? devicePixels / scale : devicePixels;
}

qreal reportedHeight(qreal devicePixels, const CaptureData &capture,
                     Unit unit) {
  if (unit == Unit::DevicePixels)
    return devicePixels;
  const qreal scale = capture.deviceScaleY();
  return scale > 0 ? devicePixels / scale : devicePixels;
}

qreal reportedDistance(QPointF from, QPointF to, const CaptureData &capture,
                       Unit unit) {
  const QPointF start =
      unit == Unit::DevicePixels ? from : capture.toLogical(from);
  const QPointF end = unit == Unit::DevicePixels ? to : capture.toLogical(to);
  return QLineF(start, end).length();
}

QString formatLength(qreal value, Unit unit) {
  return QStringLiteral("%1 %2").arg(formatNumber(value), unitSuffix(unit));
}

QString formatSize(const QRect &deviceRect, const CaptureData &capture,
                   Unit unit) {
  const QRectF reported = reportedRect(deviceRect, capture, unit);
  return QStringLiteral("%1 × %2 %3")
      .arg(formatNumber(reported.width()), formatNumber(reported.height()),
           unitSuffix(unit));
}
