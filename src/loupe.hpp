/** @fileoverview Declares the magnifier and colour readout. */
#pragma once

#include <QColor>
#include <QImage>
#include <QPoint>
#include <QRectF>
#include <QString>
#include <QVector>

#include <cstdint>

class QPainter;

/** Side of the loupe in logical pixels. */
inline constexpr qreal kLoupeSize = 132.0;

/**
 * Magnification steps. Low shows enough context to find an edge; high shows
 * few enough pixels to count them.
 */
[[nodiscard]] QVector<int> loupeZoomSteps();
/** The next magnification when cycling, wrapping round. */
[[nodiscard]] int nextLoupeZoom(int zoom);
/** The starting magnification. */
inline constexpr int kLoupeZoom = 11;

/**
 * Colour-vision deficiencies the loupe can simulate, so a palette can be
 * checked for pairs that stop being distinguishable.
 */
enum class ColorVision : std::uint8_t {
  Normal,
  /** Red-blind, about 1% of men. */
  Protanopia,
  /** Green-blind, the most common, about 1% of men. */
  Deuteranopia,
  /** Blue-blind, rare and not sex-linked. */
  Tritanopia
};

/** The name shown in the readout for each. */
[[nodiscard]] QString colorVisionName(ColorVision vision);

/** The next mode when cycling through them. */
[[nodiscard]] ColorVision nextColorVision(ColorVision vision);

/** How a colour appears to someone with the given deficiency. */
[[nodiscard]] QColor simulateColorVision(const QColor &color,
                                         ColorVision vision);

/** The frame pixel under a point, or an invalid colour when off-frame. */
[[nodiscard]] QColor sampleColor(const QImage &frame, QPoint devicePoint);

/** `#rrggbb`, the form that can be pasted straight into stylesheets. */
[[nodiscard]] QString formatHex(const QColor &color);

/** `rgb(r, g, b)`. */
[[nodiscard]] QString formatRgb(const QColor &color);

/**
 * Copies the square of frame pixels centred on `center`, `cells` on a side,
 * padding anything past the frame edge so the loupe shows where the screen
 * ends rather than wrapping or clamping onto it.
 */
[[nodiscard]] QImage sampleRegion(const QImage &frame, QPoint center,
                                  int cells);

/**
 * Chooses where the loupe sits: offset from the cursor so it never covers what
 * is being inspected, flipped to whichever side has room near a screen edge.
 */
[[nodiscard]] QRectF loupePlacement(const QPointF &cursor,
                                    const QRectF &bounds, qreal size);

/**
 * Draws the magnified frame, a grid once the cells are large enough to carry
 * one, and the centre cell picked out so the sampled pixel is unambiguous.
 */
void paintLoupe(QPainter &painter, const QImage &frame, QPoint devicePoint,
                const QRectF &target, int zoom,
                ColorVision vision = ColorVision::Normal);
