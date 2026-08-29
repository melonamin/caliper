/** @fileoverview Declares session drawing and command handling, window-free. */
#pragma once

#include "session.hpp"

#include <QJsonObject>
#include <QPoint>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QSizeF>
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
                  const QRect &monitorGeometry, int highlightedGuide = -1,
                  const QString &monitorName = {});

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

/**
 * Moves or resizes a frame by a handle, keeping it a sane size. A non-zero
 * `aspect` (width over height) is held while resizing, so a frame can stand in
 * for something with a fixed shape.
 */
[[nodiscard]] QRect dragFrame(const QRect &frame, FrameHandle handle,
                              const QPoint &delta, qreal aspect = 0.0);

/** Whether a guide belongs on a given monitor. */
[[nodiscard]] bool guideOnMonitor(const Guide &guide, const QString &monitor);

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

/** Where a mockup image lands, at its position and scale. */
[[nodiscard]] QRect mockupRect(const MockupOverlay &mockup,
                               const QSize &imageSize);

/** A named device or viewport size that can be drawn as an outline. */
struct ScreenTemplate {
  QString name;
  QSize size;
};

/**
 * The device and viewport sizes offered by name. Logical points as the device
 * reports them, which is what a responsive layout is written against — not
 * physical pixels.
 */
[[nodiscard]] QVector<ScreenTemplate> screenTemplates();

/** Looks a template up by name, case-insensitively. Empty name if unknown. */
[[nodiscard]] ScreenTemplate screenTemplateFor(const QString &name);

/** One line of the on-screen palette: the key, and what it does. */
struct PaletteRow {
  QString key;
  QString action;
};

/** The keys the edit surface responds to, listed on screen while editing. */
[[nodiscard]] QVector<PaletteRow> paletteRows();

/**
 * A button on the floating control panel. `command` and `argument` name the
 * control command it sends, so the panel and the CLI drive the same code.
 */
struct PanelButton {
  QString label;
  QString command;
  QString argument;
  /** Filled in by layoutPanel, in panel-local coordinates. */
  QRectF rect;
};

/** The panel's buttons, in the order they are shown. */
[[nodiscard]] QVector<PanelButton> panelButtons();

/** Common column counts as panel buttons, plus a way back. */
[[nodiscard]] QVector<PanelButton> gridPanelButtons();

/** The screen templates as panel buttons, plus a way back. */
[[nodiscard]] QVector<PanelButton> screenPanelButtons();

/** Height of the panel's draggable title bar. */
inline constexpr qreal kPanelTitleHeight = 26.0;
inline constexpr qreal kPanelWidth = 188.0;

/**
 * Lays buttons down the panel and returns the size it needs. Kept apart from
 * the widget so both the layout and the hit-testing can be checked by value.
 */
QSizeF layoutPanel(QVector<PanelButton> &buttons, qreal width = kPanelWidth);

/**
 * How far to offset the nth item added from the panel. Panel-added items land
 * in the middle of the screen, so without a cascade a second click would drop
 * one exactly on top of the first and look like nothing happened.
 */
[[nodiscard]] QPoint cascadeOffset(int existingCount);

/** Index of the button under a panel-local point, or -1. */
[[nodiscard]] int panelButtonAt(const QVector<PanelButton> &buttons,
                                const QPointF &local);

/** A column grid to lay down as guides. */
struct GuideGrid {
  /** The span the grid divides, in layout coordinates. */
  int start = 0;
  int length = 0;
  int columns = 12;
  int gutter = 24;
  int margin = 0;
  Qt::Orientation orientation = Qt::Vertical;
};

/**
 * The guide positions a column grid comes to. Two guides per column — its
 * leading and trailing edge — which is what makes a gutter visible.
 *
 * Pure, because the arithmetic is the whole feature: a grid that is a pixel
 * out is worse than no grid.
 */
[[nodiscard]] QVector<Guide> guidesForGrid(const GuideGrid &grid);

/** What the caller knows when a command arrives. */
struct CommandContext {
  /** Pointer position in layout coordinates. */
  QPoint cursor;
  /** False when the pointer could not be located, which some commands need. */
  bool cursorKnown = true;
  bool editing = false;
  /**
   * The display a command lands on, in layout coordinates. A grid divides the
   * screen unless told otherwise, and only the running instance knows how big
   * that is.
   */
  QRect monitorArea;
};

/** What a command asks the caller to do, alongside the reply to send back. */
struct CommandOutcome {
  QJsonObject reply;
  Session session;
  bool sessionChanged = false;
  /** Set when the session was re-read from disk rather than edited. */
  bool reloaded = false;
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
