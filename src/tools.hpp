/** @fileoverview Declares session drawing and command handling, window-free. */
#pragma once

#include "session.hpp"

#include <QJsonObject>
#include <QPoint>
#include <QRect>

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
