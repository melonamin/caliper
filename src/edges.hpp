/** @fileoverview Declares edge detection over a captured frame. */
#pragma once

#include <QImage>
#include <QPoint>
#include <QRect>

#include <Qt>

/**
 * Edge detection reads the captured frame directly rather than precomputing a
 * gradient map. Every operation here is bounded by a ray or by the rectangle
 * it is given, never by the whole frame, so an on-demand comparison costs the
 * same as a table lookup would while avoiding a 30MB map and the pause to
 * build it.
 *
 * All coordinates are device pixels of the captured frame.
 */

/** Largest per-channel difference between two pixels, 0..255. */
[[nodiscard]] int channelDelta(QRgb a, QRgb b);

/**
 * Maps the user-facing 0..100 tolerance onto a channel-delta threshold.
 *
 * Tolerance is "how much variation still counts as the same surface": raising
 * it walks past shading, gradients, and drop shadows to stop only at hard
 * edges. Lowering it catches faint boundaries at the cost of stopping early on
 * textured content.
 */
[[nodiscard]] int toleranceThreshold(int tolerance);

/** The default tolerance, used until the user changes it. */
inline constexpr int kDefaultTolerance = 20;

struct EdgeHit {
  /** Coordinate along the scan axis of the last pixel matching the origin. */
  int position = 0;
  /** False when the scan ran off the frame without meeting an edge. */
  bool found = false;
};

/**
 * Walks from `origin` one pixel at a time along `direction` (one of the four
 * axis steps) until a pixel differs from the origin's colour by at least
 * `threshold`, and reports the last pixel that still matched.
 *
 * On an antialiased edge the blend pixels closest to the origin colour are
 * counted as matching, so a boundary can land up to a blend-width inside the
 * visual edge. Both edges of an element err the same way, so a measured width
 * stays correct even where an absolute position is a pixel soft.
 */
[[nodiscard]] EdgeHit scanToEdge(const QImage &frame, QPoint origin,
                                 QPoint direction, int threshold);

struct SnapResult {
  QRect rect;
  bool valid = false;
  /** Whether each side met a real edge rather than running off the frame. */
  bool leftFound = false;
  bool rightFound = false;
  bool topFound = false;
  bool bottomFound = false;

  /** True when every side met an edge, so the rect is a closed element. */
  [[nodiscard]] bool enclosed() const {
    return leftFound && rightFound && topFound && bottomFound;
  }
};

/**
 * Finds the element under `seed` by scanning outward along both axes. This is
 * what hovering reports: the extent of the surface the cursor is sitting on.
 */
[[nodiscard]] SnapResult snapRect(const QImage &frame, QPoint seed,
                                  int tolerance);

struct GapResult {
  bool valid = false;
  /** Clear space between the element's side and the next edge, in pixels. */
  int left = 0;
  int right = 0;
  int top = 0;
  int bottom = 0;
  /** Whether each direction met an edge rather than running off the frame. */
  bool leftFound = false;
  bool rightFound = false;
  bool topFound = false;
  bool bottomFound = false;
};

/**
 * Measures the clear space on each side of an element, from the middle of that
 * side outward to the next edge. This is what answers "how much padding is
 * around this".
 *
 * Each direction takes its reference colour from the pixel just outside the
 * element, so what is measured is the run of whatever surrounds it, not a
 * comparison against the element's own fill.
 */
[[nodiscard]] GapResult measureGaps(const QImage &frame, const QRect &element,
                                    int tolerance);

/**
 * Moves a point onto the nearest edge within `radius` along one axis, leaving
 * it alone when there is none. Ruler endpoints use this so a drag across a gap
 * lands on the two edges bounding it rather than wherever the mouse stopped.
 */
[[nodiscard]] QPoint snapEndpoint(const QImage &frame, QPoint point,
                                  Qt::Orientation axis, int radius,
                                  int tolerance);

/**
 * Shrinks a roughly drawn rectangle onto the object inside it, side by side,
 * by finding the outermost row or column that carries a continuous edge.
 * This is what dragging a loose box around something reports.
 */
[[nodiscard]] SnapResult snapToBounds(const QImage &frame, const QRect &loose,
                                      int tolerance);
