/** @fileoverview Declares the persistent items and their on-disk form. */
#pragma once

#include <QJsonObject>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QVector>
#include <Qt>

#include <cstdint>

/**
 * Everything the persistent surface draws lives in Hyprland layout
 * coordinates, not in any one monitor's. A guide dropped on the left display
 * should keep its place when the surface is rebuilt, and should be able to
 * run across a second display rather than stopping at a bezel.
 */

/** A line across the whole layout, for aligning things against. */
struct Guide {
  int position = 0;
  Qt::Orientation orientation = Qt::Horizontal;
  /**
   * The monitor this guide is confined to, or empty to span the layout.
   * Named rather than indexed, so unplugging a display cannot silently move a
   * guide onto a different one.
   */
  QString monitor;

  bool operator==(const Guide &) const = default;
};

/** Grids a frame can carry, for composing rather than measuring. */
enum class FrameGrid : std::uint8_t { None, Thirds, GoldenRatio };

/** A marker box floating over the screen. */
struct Frame {
  QRect rect;
  FrameGrid grid = FrameGrid::None;
  QString label;
  /** Width divided by height to hold while resizing, or 0 for free. */
  qreal aspect = 0.0;

  bool operator==(const Frame &) const = default;
};

/** A mockup image laid over the screen to compare an implementation against. */
struct MockupOverlay {
  QString path;
  QPoint at;
  qreal opacity = 0.5;
  qreal scale = 1.0;
  bool visible = false;

  bool operator==(const MockupOverlay &) const = default;
};

/** A device or viewport outline drawn to check a responsive layout. */
struct ScreenOutline {
  QString name;
  QSize size;
  QPoint at;

  bool operator==(const ScreenOutline &) const = default;
};

/**
 * An on-screen ruler bar. `angle` turns it about its origin, in degrees
 * clockwise from the orientation's own axis, so a ruler can follow something
 * that is not square to the screen.
 */
struct Ruler {
  QPoint at;
  int length = 600;
  Qt::Orientation orientation = Qt::Horizontal;
  qreal angle = 0.0;

  bool operator==(const Ruler &) const = default;
};

/**
 * A measurement kept on screen. Stored in layout coordinates like everything
 * else, so it survives the session that took it and lands in the same place
 * on the display it was taken from.
 */
struct Measurement {
  QRect rect;

  bool operator==(const Measurement &) const = default;
};

/** Everything the persistent surface is currently showing. */
struct Session {
  QVector<Guide> guides;
  QVector<Measurement> measurements;
  QVector<Frame> frames;
  QVector<Ruler> rulers;
  QVector<ScreenOutline> screens;
  MockupOverlay mockup;

  [[nodiscard]] bool isEmpty() const;
  /** Drops every item, leaving a session that draws nothing. */
  void clear();

  [[nodiscard]] QJsonObject toJson() const;
  /**
   * Reads a session back, skipping anything malformed rather than refusing
   * the file. A hand-edited session with one bad entry should still restore
   * the rest instead of silently starting empty.
   */
  [[nodiscard]] static Session fromJson(const QJsonObject &object);
};

/** Path of the session file, honouring CALIPER_SESSION_FILE. */
[[nodiscard]] QString sessionPath();

[[nodiscard]] bool loadSession(Session &session, QString &error);
[[nodiscard]] bool saveSession(const Session &session, QString &error);
