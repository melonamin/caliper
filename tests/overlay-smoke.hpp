/** @fileoverview Declares offscreen overlay interaction checks. */
#pragma once

#include <QString>

/** Checks the frozen frame is painted at logical size, unshifted. */
[[nodiscard]] bool runOverlayRenderSmoke(QString &error);

/** Checks cursor tracking lands in the right coordinate space. */
[[nodiscard]] bool runOverlayCursorSmoke(QString &error);

/** Checks hovering an element reports its exact size, in both units. */
[[nodiscard]] bool runOverlayHoverMeasureSmoke(QString &error);

/** Checks a rough drag snaps onto the object inside it and is held. */
[[nodiscard]] bool runOverlayDragSnapSmoke(QString &error);

/** Checks G reports the clear space around the measured element. */
[[nodiscard]] bool runOverlayGapsSmoke(QString &error);

/** Checks a shift-drag across a gap snaps onto the edges bounding it. */
[[nodiscard]] bool runOverlayRulerSmoke(QString &error);

/** Checks Z toggles the loupe and the colour under the cursor is right. */
[[nodiscard]] bool runOverlayLoupeSmoke(QString &error);

/** Checks the tolerance keys move and clamp. */
[[nodiscard]] bool runOverlayToleranceSmoke(QString &error);

/** Checks Escape ends the session, with a real event loop running. */
[[nodiscard]] bool runOverlayEscapeSmoke(QString &error);
