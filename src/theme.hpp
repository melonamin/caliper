/** @fileoverview Declares Caliper's palette, fonts, and label chip painter. */
#pragma once

#include <QColor>
#include <QFont>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <cstdint>

class QPainter;

namespace theme {

/** Where a label chip sits relative to the point it annotates. */
enum class Anchor : std::uint8_t { Above, Below, Left, Right, Centered };

[[nodiscard]] QColor accent();
/** The accent at low alpha, for fills and inactive strokes. */
[[nodiscard]] QColor accentSoft();
[[nodiscard]] QColor labelBackground();
[[nodiscard]] QColor labelText();
[[nodiscard]] QColor labelMuted();
/** Scrim laid over the frozen frame so overlay marks stay readable. */
[[nodiscard]] QColor scrim();

[[nodiscard]] QFont labelFont();
[[nodiscard]] QFont hintFont();

/** Size of the chip `paintLabel` would draw, for callers that lay out first. */
[[nodiscard]] QRectF labelRect(const QString &text, const QFont &font,
                               const QPointF &anchorPoint, Anchor anchor);

/**
 * Draws a rounded chip carrying `text`, nudged so it stays inside `bounds`.
 * Returns the rectangle it occupied.
 */
QRectF paintLabel(QPainter &painter, const QString &text,
                  const QPointF &anchorPoint, Anchor anchor,
                  const QRectF &bounds, const QColor &background = {});

} // namespace theme
