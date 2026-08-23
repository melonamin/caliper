/** @fileoverview Caliper's palette, fonts, and label chip painter. */
#include "theme.hpp"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace {
constexpr qreal kLabelPaddingX = 7.0;
constexpr qreal kLabelPaddingY = 3.0;
constexpr qreal kLabelRadius = 4.0;
constexpr qreal kLabelGap = 8.0;
} // namespace

namespace theme {

QColor accent() { return QColor(0xff, 0x37, 0x5f); }

QColor accentSoft() {
  QColor color = accent();
  color.setAlphaF(0.18f);
  return color;
}

QColor labelBackground() { return QColor(0x11, 0x12, 0x16, 0xf2); }

QColor labelText() { return QColor(0xf5, 0xf6, 0xf8); }

QColor labelMuted() { return QColor(0x9a, 0x9d, 0xa8); }

QColor scrim() { return QColor(0, 0, 0, 0x18); }

QFont labelFont() {
  QFont font;
  font.setPixelSize(13);
  font.setWeight(QFont::DemiBold);
  // Digits are the whole point of every label, so keep them from reflowing as
  // a measurement ticks between widths.
  font.setStyleStrategy(QFont::PreferQuality);
  font.setFeature("tnum", 1);
  return font;
}

QFont hintFont() {
  QFont font;
  font.setPixelSize(12);
  font.setWeight(QFont::Medium);
  return font;
}

QRectF labelRect(const QString &text, const QFont &font,
                 const QPointF &anchorPoint, Anchor anchor) {
  const QFontMetricsF metrics(font);
  const qreal width = metrics.horizontalAdvance(text) + kLabelPaddingX * 2.0;
  const qreal height = metrics.height() + kLabelPaddingY * 2.0;

  QPointF topLeft;
  switch (anchor) {
  case Anchor::Above:
    topLeft = {anchorPoint.x() - width / 2.0, anchorPoint.y() - height - kLabelGap};
    break;
  case Anchor::Below:
    topLeft = {anchorPoint.x() - width / 2.0, anchorPoint.y() + kLabelGap};
    break;
  case Anchor::Left:
    topLeft = {anchorPoint.x() - width - kLabelGap, anchorPoint.y() - height / 2.0};
    break;
  case Anchor::Right:
    topLeft = {anchorPoint.x() + kLabelGap, anchorPoint.y() - height / 2.0};
    break;
  case Anchor::Centered:
    topLeft = {anchorPoint.x() - width / 2.0, anchorPoint.y() - height / 2.0};
    break;
  }
  return {topLeft, QSizeF(width, height)};
}

QRectF paintLabel(QPainter &painter, const QString &text,
                  const QPointF &anchorPoint, Anchor anchor,
                  const QRectF &bounds, const QColor &background) {
  const QFont font = labelFont();
  QRectF rect = labelRect(text, font, anchorPoint, anchor);

  if (!bounds.isEmpty()) {
    // A chip that would hang off the screen is useless; slide it back in
    // rather than clipping the number it carries.
    const qreal maxX = bounds.right() - rect.width();
    const qreal maxY = bounds.bottom() - rect.height();
    rect.moveLeft(std::clamp(rect.left(), bounds.left(), std::max(bounds.left(), maxX)));
    rect.moveTop(std::clamp(rect.top(), bounds.top(), std::max(bounds.top(), maxY)));
  }

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(Qt::NoPen);
  painter.setBrush(background.isValid() ? background : labelBackground());
  painter.drawRoundedRect(rect, kLabelRadius, kLabelRadius);
  painter.setPen(labelText());
  painter.setFont(font);
  painter.drawText(rect, Qt::AlignCenter, text);
  painter.restore();
  return rect;
}

} // namespace theme
