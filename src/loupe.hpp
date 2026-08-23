/** @fileoverview Declares the magnifier and colour readout. */
#pragma once

#include <QColor>
#include <QImage>
#include <QPoint>
#include <QRectF>
#include <QString>

class QPainter;

/** Side of the loupe in logical pixels. */
inline constexpr qreal kLoupeSize = 132.0;
/** Logical pixels each frame pixel is blown up to. */
inline constexpr int kLoupeZoom = 11;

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
                const QRectF &target, int zoom);
