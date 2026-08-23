/** @fileoverview Declares the cached screen tile that live measuring reads. */
#pragma once

#include "capture.hpp"

#include <QElapsedTimer>
#include <QImage>
#include <QPoint>
#include <QRect>

/**
 * Measuring happens over the live screen, so there is no frozen frame to read.
 * Instead a tile of pixels around the cursor is captured on demand and kept
 * briefly: a tile costs about 25ms against 80 for a whole 5K frame, and most
 * of that is the round trip rather than the pixels.
 *
 * The tile is held in the monitor's device pixels. Its `deviceRect` says which
 * part of the monitor it covers, and coordinates are translated in and out.
 */
class LiveCapture {
public:
  /** Side of the tile grabbed around the cursor, in device pixels. */
  static constexpr int kTileSize = 1200;
  /**
   * How close the cursor may come to the tile's edge before more is fetched.
   * A measurement can reach past the cursor, so the tile has to extend well
   * beyond it or an element's far edge would fall outside what was captured.
   */
  static constexpr int kEdgeMargin = 220;
  /** How long a tile is trusted before the live screen is read again. */
  static constexpr int kFreshMs = 250;

  /**
   * The device rect to capture so `deviceCursor` is comfortably covered, or an
   * empty rect when `cached` already serves. Pure, so the policy that decides
   * when to hit the compositor can be checked without one.
   */
  [[nodiscard]] static QRect tileFor(QPoint deviceCursor,
                                     const QRect &monitorDevice,
                                     const QRect &cached, bool cacheFresh);

  /** Makes sure pixels around the cursor are on hand, capturing if needed. */
  [[nodiscard]] bool ensure(const MonitorInfo &monitor, QPoint deviceCursor,
                            QString &error);

  /**
   * Makes sure the tile covers all of `deviceRect`, widening the grab when the
   * area asked for is larger than a tile. Dragging a box bigger than the tile
   * would otherwise be measured against pixels that were never captured.
   */
  [[nodiscard]] bool ensureCovering(const MonitorInfo &monitor,
                                    const QRect &deviceRect, QString &error);

  /** Captures the whole monitor, for freezing and for export. */
  [[nodiscard]] bool captureWhole(const MonitorInfo &monitor, QString &error);

  /** Whether the tile already spans the entire monitor. */
  [[nodiscard]] bool isWhole(const MonitorInfo &monitor) const {
    return deviceRect_.contains(QRect(QPoint(0, 0), monitor.pixelSize));
  }

  /** Throws the tile away, so the next measurement reads the screen again. */
  void invalidate();

  [[nodiscard]] bool isValid() const { return !image_.isNull(); }
  [[nodiscard]] const QImage &image() const { return image_; }
  /** The part of the monitor the tile covers, in device pixels. */
  [[nodiscard]] QRect deviceRect() const { return deviceRect_; }
  [[nodiscard]] bool covers(QPoint devicePoint) const {
    return deviceRect_.contains(devicePoint);
  }

  /** Monitor device coordinates to coordinates within the tile, and back. */
  [[nodiscard]] QPoint toImage(QPoint devicePoint) const {
    return devicePoint - deviceRect_.topLeft();
  }
  [[nodiscard]] QRect toDevice(const QRect &imageRect) const {
    return imageRect.translated(deviceRect_.topLeft());
  }
  [[nodiscard]] QPoint toDevice(QPoint imagePoint) const {
    return imagePoint + deviceRect_.topLeft();
  }

private:
  QImage image_;
  QRect deviceRect_;
  QElapsedTimer age_;
};
