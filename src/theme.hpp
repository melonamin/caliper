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

/**
 * Reads the accent and light/dark mode from the current Omarchy theme, so
 * Caliper's marks match the desktop they are drawn over. Falls back to a
 * built-in dark palette when there is no theme to read. Safe to call more than
 * once; the theme is read from disk only the first time.
 *
 * `accentOverride` takes precedence when it is a valid colour, for the
 * --accent flag.
 */
void loadOmarchyTheme(const QColor &accentOverride = {});

/**
 * Pulls one `key = "value"` out of an Omarchy colors.toml. Exposed because it
 * is the part that can be wrong; a whole TOML parser would be a dependency for
 * two lines of a file whose shape is fixed by the theme format.
 */
[[nodiscard]] QString parseThemeValue(const QString &contents,
                                      const QString &key);

/** Whether the loaded theme is a light one, which flips the chip palette. */
[[nodiscard]] bool isLightTheme();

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
