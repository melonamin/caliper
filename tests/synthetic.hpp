/** @fileoverview Declares synthetic captures for compositor-free testing. */
#pragma once

#include "capture.hpp"

#include <QColor>
#include <QRect>
#include <QSize>

/** A rectangle to paint into a synthetic frame, in device pixels. */
struct SyntheticShape {
  QRect rect;
  QColor fill;
  QColor border = QColor();
  int borderWidth = 0;
  /** Softens the shape's edges over this many pixels, imitating antialiasing. */
  int feather = 0;
};

/**
 * Builds a CaptureData with no compositor involved. `logicalSize` is what the
 * overlay lays out in; the frame itself is that size times `scale`, so tests
 * can exercise the scaled-display path that is easy to get wrong.
 */
[[nodiscard]] CaptureData makeSyntheticCapture(
    const QSize &logicalSize, qreal scale, const QColor &background,
    const QVector<SyntheticShape> &shapes = {});
