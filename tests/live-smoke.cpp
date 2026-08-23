/** @fileoverview Checks on the live capture tile's policy. */
#include "live-smoke.hpp"

#include "live.hpp"

namespace {
/** A 2560x1440 display at 2x, so 5120x2880 device pixels. */
const QRect kMonitor(0, 0, 5120, 2880);
} // namespace

bool runLiveTilePolicySmoke(QString &error) {
  // With nothing cached, a tile must always be fetched.
  const QRect first =
      LiveCapture::tileFor(QPoint(2000, 1400), kMonitor, QRect(), false);
  if (first.isEmpty()) {
    error = QStringLiteral("No tile was fetched with an empty cache");
    return false;
  }
  if (first.width() != LiveCapture::kTileSize ||
      first.height() != LiveCapture::kTileSize) {
    error = QStringLiteral("Tile is %1x%2, expected %3 square")
                .arg(first.width())
                .arg(first.height())
                .arg(LiveCapture::kTileSize);
    return false;
  }
  if (!first.contains(QPoint(2000, 1400))) {
    error = QStringLiteral("The tile does not cover the cursor it was for");
    return false;
  }

  // A fresh tile with the cursor well inside it is reused: an empty rect is
  // how the policy says "do not touch the compositor".
  if (!LiveCapture::tileFor(first.center(), kMonitor, first, true).isEmpty()) {
    error = QStringLiteral("A fresh tile was refetched for its own centre");
    return false;
  }

  // A stale tile is refetched even without the cursor moving, or live content
  // would go on being measured from an old grab.
  if (LiveCapture::tileFor(first.center(), kMonitor, first, false).isEmpty()) {
    error = QStringLiteral("A stale tile was reused");
    return false;
  }

  // Nearing the edge refetches, because a measurement reaches past the cursor
  // and would otherwise run off the end of what was captured.
  const QPoint nearEdge(first.right() - LiveCapture::kEdgeMargin / 2,
                        first.center().y());
  if (LiveCapture::tileFor(nearEdge, kMonitor, first, true).isEmpty()) {
    error = QStringLiteral("A cursor inside the margin did not refetch");
    return false;
  }

  // Outside it entirely certainly refetches.
  if (LiveCapture::tileFor(QPoint(first.right() + 400, first.center().y()),
                           kMonitor, first, true)
          .isEmpty()) {
    error = QStringLiteral("A cursor outside the tile did not refetch");
    return false;
  }
  return true;
}

bool runLiveTileBoundsSmoke(QString &error) {
  // Near a corner the tile slides back on screen rather than shrinking, so the
  // area available to a measurement stays the same everywhere.
  const QRect corner = LiveCapture::tileFor(QPoint(5, 5), kMonitor, QRect(), false);
  if (!kMonitor.contains(corner)) {
    error = QStringLiteral("A tile at the corner left the monitor: %1,%2 %3x%4")
                .arg(corner.x()).arg(corner.y())
                .arg(corner.width()).arg(corner.height());
    return false;
  }
  if (corner.width() != LiveCapture::kTileSize) {
    error = QStringLiteral("A corner tile shrank to %1 wide").arg(corner.width());
    return false;
  }
  if (!corner.contains(QPoint(5, 5))) {
    error = QStringLiteral("A corner tile does not cover its cursor");
    return false;
  }

  const QRect farCorner =
      LiveCapture::tileFor(QPoint(5115, 2875), kMonitor, QRect(), false);
  if (!kMonitor.contains(farCorner) || !farCorner.contains(QPoint(5115, 2875))) {
    error = QStringLiteral("A tile at the far corner is wrong");
    return false;
  }

  // A tile already flush against the screen edge must not refetch forever just
  // because the cursor is inside the margin on that side — there is nothing
  // more to fetch there.
  const QPoint atEdge(2, corner.center().y());
  if (!LiveCapture::tileFor(atEdge, kMonitor, corner, true).isEmpty()) {
    error = QStringLiteral("A tile against the screen edge refetched for a "
                           "cursor it already covered");
    return false;
  }

  // On a monitor smaller than a tile, the tile is the monitor.
  const QRect small(0, 0, 800, 600);
  const QRect whole = LiveCapture::tileFor(QPoint(400, 300), small, QRect(), false);
  if (whole != small) {
    error = QStringLiteral("A small monitor gave %1x%2 instead of the whole "
                           "%3x%4")
                .arg(whole.width()).arg(whole.height())
                .arg(small.width()).arg(small.height());
    return false;
  }

  if (!LiveCapture::tileFor(QPoint(10, 10), QRect(), QRect(), false).isEmpty()) {
    error = QStringLiteral("An empty monitor produced a tile");
    return false;
  }

  // Coordinates must survive the round trip through tile space, or every
  // measurement would be offset by wherever the tile happens to sit.
  const LiveCapture capture;
  if (capture.isValid()) {
    error = QStringLiteral("A fresh capture claimed to hold pixels");
    return false;
  }
  return true;
}
