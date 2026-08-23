/** @fileoverview The cached screen tile that live measuring reads. */
#include "live.hpp"

#include <algorithm>

QRect LiveCapture::tileFor(QPoint deviceCursor, const QRect &monitorDevice,
                           const QRect &cached, bool cacheFresh) {
  if (monitorDevice.isEmpty())
    return {};

  // A tile still serves while the cursor is well inside it and it has not gone
  // stale. Checking the margin rather than mere containment keeps a
  // measurement from reaching past the edge of what was captured.
  if (cacheFresh && !cached.isEmpty()) {
    const QRect comfortable =
        cached.adjusted(kEdgeMargin, kEdgeMargin, -kEdgeMargin, -kEdgeMargin);
    // Where the tile is already flush against the screen edge there is no more
    // to fetch on that side, so the margin there is not worth honouring.
    const bool atLeft = cached.left() <= monitorDevice.left();
    const bool atTop = cached.top() <= monitorDevice.top();
    const bool atRight = cached.right() >= monitorDevice.right();
    const bool atBottom = cached.bottom() >= monitorDevice.bottom();
    const bool inside =
        (deviceCursor.x() >= comfortable.left() || atLeft) &&
        (deviceCursor.y() >= comfortable.top() || atTop) &&
        (deviceCursor.x() <= comfortable.right() || atRight) &&
        (deviceCursor.y() <= comfortable.bottom() || atBottom) &&
        cached.contains(deviceCursor);
    if (inside)
      return {};
  }

  QRect wanted(deviceCursor.x() - kTileSize / 2, deviceCursor.y() - kTileSize / 2,
               kTileSize, kTileSize);
  // Slide the tile back onto the screen rather than shrinking it, so the area
  // available for a measurement stays the same near an edge.
  if (wanted.width() >= monitorDevice.width()) {
    wanted.setLeft(monitorDevice.left());
    wanted.setRight(monitorDevice.right());
  } else if (wanted.left() < monitorDevice.left()) {
    wanted.moveLeft(monitorDevice.left());
  } else if (wanted.right() > monitorDevice.right()) {
    wanted.moveRight(monitorDevice.right());
  }
  if (wanted.height() >= monitorDevice.height()) {
    wanted.setTop(monitorDevice.top());
    wanted.setBottom(monitorDevice.bottom());
  } else if (wanted.top() < monitorDevice.top()) {
    wanted.moveTop(monitorDevice.top());
  } else if (wanted.bottom() > monitorDevice.bottom()) {
    wanted.moveBottom(monitorDevice.bottom());
  }
  return wanted;
}

bool LiveCapture::ensure(const MonitorInfo &monitor, QPoint deviceCursor,
                         QString &error) {
  const QRect monitorDevice(QPoint(0, 0), monitor.pixelSize);
  const bool fresh = age_.isValid() && age_.elapsed() < kFreshMs;
  const QRect wanted =
      tileFor(deviceCursor, monitorDevice, deviceRect_, fresh && isValid());
  if (wanted.isEmpty())
    return true;

  QImage grabbed;
  if (!captureMonitorRegion(monitor, wanted, grabbed, error))
    return false;
  image_ = grabbed;
  deviceRect_ = QRect(wanted.topLeft(), grabbed.size());
  age_.start();
  return true;
}

bool LiveCapture::ensureCovering(const MonitorInfo &monitor,
                                 const QRect &deviceRect, QString &error) {
  const QRect monitorDevice(QPoint(0, 0), monitor.pixelSize);
  const QRect wanted = deviceRect.intersected(monitorDevice);
  if (wanted.isEmpty()) {
    error = QStringLiteral("Nothing to measure there");
    return false;
  }
  const bool fresh = age_.isValid() && age_.elapsed() < kFreshMs;
  if (fresh && isValid() && deviceRect_.contains(wanted))
    return true;

  // Grown a little, so a measurement that reaches just past what was asked for
  // does not immediately need another grab.
  const QRect padded =
      wanted.adjusted(-kEdgeMargin, -kEdgeMargin, kEdgeMargin, kEdgeMargin)
          .intersected(monitorDevice);
  QImage grabbed;
  if (!captureMonitorRegion(monitor, padded, grabbed, error))
    return false;
  image_ = grabbed;
  deviceRect_ = QRect(padded.topLeft(), grabbed.size());
  age_.start();
  return true;
}

bool LiveCapture::captureWhole(const MonitorInfo &monitor, QString &error) {
  const QRect whole(QPoint(0, 0), monitor.pixelSize);
  QImage grabbed;
  if (!captureMonitorRegion(monitor, whole, grabbed, error))
    return false;
  image_ = grabbed;
  deviceRect_ = QRect(QPoint(0, 0), grabbed.size());
  age_.start();
  return true;
}

void LiveCapture::invalidate() {
  image_ = QImage();
  deviceRect_ = QRect();
  age_.invalidate();
}
