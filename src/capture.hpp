/**
 * @fileoverview Declares monitor discovery and frozen-frame screen capture.
 *
 * Monitor probing and the grim streaming grab are adapted from omasnap
 * (https://github.com/tobi/omasnap), MIT licensed.
 */
#pragma once

#include <QImage>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>

struct MonitorInfo {
  QString name;
  /** Logical layout coordinates, as Hyprland and the overlay see them. */
  QRect geometry;
  /** Device pixels in the captured buffer. */
  QSize pixelSize;
  qreal scale = 1.0;
  int workspaceId = 0;
};

/**
 * One frozen frame of a monitor. `source` is the measuring ground truth: every
 * dimension Caliper reports is counted in its pixels. `preview` is the same
 * frame at logical size, which is what the overlay paints, so that the frozen
 * image lands exactly where the live screen was.
 */
struct CaptureData {
  MonitorInfo monitor;
  QImage source;
  QImage preview;

  /** Device pixels per logical pixel, derived from the frame Caliper actually
   * received rather than the scale Hyprland reported. */
  [[nodiscard]] qreal deviceScaleX() const;
  [[nodiscard]] qreal deviceScaleY() const;
  [[nodiscard]] QPointF toDevice(const QPointF &logical) const;
  [[nodiscard]] QPointF toLogical(const QPointF &device) const;
  [[nodiscard]] bool hasPixels() const { return !source.isNull(); }
};

/**
 * Discovers the focused monitor (name, geometry, scale). Fast: one
 * `hyprctl monitors` call. Safe on the main thread, so the overlay can be
 * positioned before the pixel grab itself runs in the background.
 */
[[nodiscard]] bool probeFocusedMonitor(MonitorInfo &monitor, QString &error);

/**
 * Captures the given monitor's pixels. Pure I/O and image work with no GUI
 * objects: safe to run on any thread.
 */
[[nodiscard]] bool captureMonitorPixels(const MonitorInfo &monitor,
                                        CaptureData &capture, QString &error);

/** Convenience: probes the focused monitor, then captures its pixels. */
[[nodiscard]] bool captureFocusedMonitor(CaptureData &capture, QString &error);

/** Creates or repairs a private directory owned by the current user. */
[[nodiscard]] bool ensurePrivateDirectory(const QString &path);

/** Returns Caliper's private runtime directory, or empty on failure. */
[[nodiscard]] QString secureRuntimeDirectory();

/**
 * Puts text on the clipboard through wl-copy and confirms it landed with
 * wl-paste. The overlay holds the keyboard through a layer surface rather than
 * a focused window, so Qt's own clipboard cannot be relied on here.
 */
[[nodiscard]] bool copyTextToClipboard(const QString &text, QString &error);

/**
 * Writes an annotated frame to the screenshots directory and returns its path,
 * or an empty string with `error` set. Honours CALIPER_SCREENSHOT_DIR.
 */
[[nodiscard]] QString saveAnnotatedImage(const QImage &image, QString &error);

void sendCaliperNotification(const QString &message);
