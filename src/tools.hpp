/** @fileoverview Declares session drawing and command handling, window-free. */
#pragma once

#include "session.hpp"

#include <QJsonObject>
#include <QPoint>
#include <QRect>
#include <QVector>

#include <cstdint>

class QPainter;

/**
 * The persistent tools' logic, kept apart from the surfaces that show it so
 * both the drawing and the commands can be checked against images and values
 * without a compositor, a window, or a running instance.
 */

/**
 * Draws a session's items for one monitor. Items are stored in layout
 * coordinates; `monitorGeometry` says which slice of the layout this surface
 * covers, and painting happens in coordinates local to it.
 */
void paintSession(QPainter &painter, const Session &session,
                  const QRect &monitorGeometry, int highlightedGuide = -1);

/**
 * Finds the guide nearest a layout point, within `radius`, or -1. Used both
 * for grabbing one to drag and for deleting the one under the cursor.
 */
[[nodiscard]] int guideNear(const Session &session, const QPoint &layoutPoint,
                            int radius);

/** Which part of a frame a point has hold of. */
enum class FrameHandle : std::uint8_t {
  None,
  Body,
  TopLeft,
  TopRight,
  BottomLeft,
  BottomRight
};

struct FrameHit {
  int index = -1;
  FrameHandle handle = FrameHandle::None;
};

/**
 * Finds which frame a layout point has hold of, and by which part. Corners win
 * over the body so a frame can still be resized where the two overlap, and
 * later frames win over earlier ones so the one drawn on top is the one
 * grabbed.
 */
[[nodiscard]] FrameHit frameHitTest(const Session &session,
                                    const QPoint &layoutPoint,
                                    int handleRadius);

/** Moves or resizes a frame by a handle, keeping it a sane size. */
[[nodiscard]] QRect dragFrame(const QRect &frame, FrameHandle handle,
                              const QPoint &delta);

/** The fractions along an axis where a grid draws its lines. */
[[nodiscard]] QVector<qreal> gridFractions(FrameGrid grid);

/**
 * How tall a tick is at a given distance along a ruler, or 0 for none. Ticks
 * step by 10 with taller ones every 50 and full-height labelled ones every
 * 100, so a glance gives a scale without counting.
 */
[[nodiscard]] int rulerTickHeight(int offset, int barThickness);

/** Whether a ruler labels the tick at this offset. */
[[nodiscard]] bool rulerTickLabelled(int offset);

/** What the caller knows when a command arrives. */
struct CommandContext {
  /** Pointer position in layout coordinates. */
  QPoint cursor;
  /** False when the pointer could not be located, which some commands need. */
  bool cursorKnown = true;
  bool editing = false;
};

/** What a command asks the caller to do, alongside the reply to send back. */
struct CommandOutcome {
  QJsonObject reply;
  Session session;
  bool sessionChanged = false;
  bool editingRequested = false;
  bool editingValue = false;
  bool quitRequested = false;
};

/**
 * Applies one control command to a session. Pure: it reads nothing and writes
 * nothing, so every command can be checked by value.
 */
[[nodiscard]] CommandOutcome applySessionCommand(const Session &session,
                                                 const QJsonObject &command,
                                                 const CommandContext &context);
