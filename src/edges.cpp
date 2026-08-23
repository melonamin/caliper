/** @fileoverview Edge detection over a captured frame. */
#include "edges.hpp"

#include <algorithm>
#include <cstdlib>

namespace {

/**
 * A side is taken to sit at the outermost line that carries most of the edge
 * the best line carries. Requiring the strongest line outright would snap to
 * an object's inner detail whenever that detail is crisper than its outline.
 */
constexpr qreal kEdgeLineRelative = 0.6;
/** Below this share of the span, a line is texture rather than an edge. */
constexpr qreal kEdgeLineFloor = 0.15;

[[nodiscard]] const QRgb *scanline(const QImage &frame, int y) {
  return reinterpret_cast<const QRgb *>(frame.constScanLine(y));
}

[[nodiscard]] bool inside(const QImage &frame, int x, int y) {
  return x >= 0 && y >= 0 && x < frame.width() && y < frame.height();
}

/** Counts rows crossing a vertical edge at column `x`, within [top, bottom]. */
[[nodiscard]] int verticalEdgeScore(const QImage &frame, int x, int top,
                                    int bottom, int threshold) {
  if (x <= 0 || x >= frame.width())
    return 0;
  int score = 0;
  for (int y = top; y <= bottom; ++y) {
    const QRgb *row = scanline(frame, y);
    if (channelDelta(row[x], row[x - 1]) >= threshold)
      ++score;
  }
  return score;
}

/** Counts columns crossing a horizontal edge at row `y`, within [left, right]. */
[[nodiscard]] int horizontalEdgeScore(const QImage &frame, int y, int left,
                                      int right, int threshold) {
  if (y <= 0 || y >= frame.height())
    return 0;
  const QRgb *row = scanline(frame, y);
  const QRgb *previous = scanline(frame, y - 1);
  int score = 0;
  for (int x = left; x <= right; ++x) {
    if (channelDelta(row[x], previous[x]) >= threshold)
      ++score;
  }
  return score;
}

/**
 * Picks the outermost line carrying a real edge. `scoreAt` is evaluated for
 * each line from `from` toward `to`; the search runs inward from the side
 * being placed, so the first qualifying line is the outermost one.
 */
template <typename ScoreFn>
[[nodiscard]] bool findEdgeLine(int from, int to, int span, ScoreFn scoreAt,
                                int &line) {
  if (span <= 0)
    return false;
  const int step = to >= from ? 1 : -1;

  int best = 0;
  for (int candidate = from; candidate != to + step; candidate += step)
    best = std::max(best, scoreAt(candidate));

  const auto required =
      static_cast<int>(std::max(best * kEdgeLineRelative, span * kEdgeLineFloor));
  if (best <= 0 || best < span * kEdgeLineFloor)
    return false;

  for (int candidate = from; candidate != to + step; candidate += step) {
    if (scoreAt(candidate) >= required) {
      line = candidate;
      return true;
    }
  }
  return false;
}

} // namespace

int channelDelta(QRgb a, QRgb b) {
  const int deltaRed = std::abs(qRed(a) - qRed(b));
  const int deltaGreen = std::abs(qGreen(a) - qGreen(b));
  const int deltaBlue = std::abs(qBlue(a) - qBlue(b));
  return std::max({deltaRed, deltaGreen, deltaBlue});
}

int toleranceThreshold(int tolerance) {
  // 0 stays sensitive enough to ignore sensor-free noise but catch faint
  // borders; 100 walks past anything short of a hard edge.
  const int clamped = std::clamp(tolerance, 0, 100);
  return 8 + (clamped * 120) / 100;
}

EdgeHit scanToEdge(const QImage &frame, QPoint origin, QPoint direction,
                   int threshold) {
  EdgeHit hit;
  if (frame.isNull() || !inside(frame, origin.x(), origin.y()))
    return hit;
  if (direction.isNull())
    return hit;

  const bool horizontal = direction.x() != 0;
  hit.position = horizontal ? origin.x() : origin.y();

  const QRgb reference = scanline(frame, origin.y())[origin.x()];
  QPoint at = origin;
  while (true) {
    at += direction;
    if (!inside(frame, at.x(), at.y())) {
      hit.found = false;
      return hit;
    }
    if (channelDelta(scanline(frame, at.y())[at.x()], reference) >= threshold) {
      hit.found = true;
      return hit;
    }
    hit.position = horizontal ? at.x() : at.y();
  }
}

SnapResult snapRect(const QImage &frame, QPoint seed, int tolerance) {
  SnapResult result;
  if (frame.isNull() || !inside(frame, seed.x(), seed.y()))
    return result;

  const int threshold = toleranceThreshold(tolerance);
  const EdgeHit left = scanToEdge(frame, seed, QPoint(-1, 0), threshold);
  const EdgeHit right = scanToEdge(frame, seed, QPoint(1, 0), threshold);
  const EdgeHit top = scanToEdge(frame, seed, QPoint(0, -1), threshold);
  const EdgeHit bottom = scanToEdge(frame, seed, QPoint(0, 1), threshold);

  result.rect = QRect(QPoint(left.position, top.position),
                      QPoint(right.position, bottom.position));
  result.leftFound = left.found;
  result.rightFound = right.found;
  result.topFound = top.found;
  result.bottomFound = bottom.found;
  result.valid = !result.rect.isEmpty();
  return result;
}

SnapResult snapToBounds(const QImage &frame, const QRect &loose,
                        int tolerance) {
  SnapResult result;
  if (frame.isNull())
    return result;

  const QRect area =
      loose.normalized().intersected(QRect(QPoint(0, 0), frame.size()));
  if (area.width() < 2 || area.height() < 2)
    return result;

  const int threshold = toleranceThreshold(tolerance);
  const int height = area.height();
  const int width = area.width();

  const auto verticalAt = [&](int x) {
    return verticalEdgeScore(frame, x, area.top(), area.bottom(), threshold);
  };
  const auto horizontalAt = [&](int y) {
    return horizontalEdgeScore(frame, y, area.left(), area.right(), threshold);
  };

  // Each side searches inward from where the user drew it, so the first line
  // that qualifies is the object's outer boundary rather than its inner
  // detail.
  int left = area.left();
  int right = area.right();
  int top = area.top();
  int bottom = area.bottom();
  result.leftFound = findEdgeLine(area.left(), area.right(), height, verticalAt, left);
  result.rightFound = findEdgeLine(area.right(), area.left(), height, verticalAt, right);
  result.topFound = findEdgeLine(area.top(), area.bottom(), width, horizontalAt, top);
  result.bottomFound = findEdgeLine(area.bottom(), area.top(), width, horizontalAt, bottom);

  // A vertical edge at column x sits between x-1 and x, so the right side
  // belongs to the column before it; the left side keeps its own column.
  if (result.rightFound)
    right -= 1;
  if (result.bottomFound)
    bottom -= 1;

  if (right < left || bottom < top)
    return result;

  result.rect = QRect(QPoint(left, top), QPoint(right, bottom));
  result.valid = !result.rect.isEmpty();
  return result;
}
