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

/** Checks the tolerance keys move and clamp. */
[[nodiscard]] bool runOverlayToleranceSmoke(QString &error);

/** Checks Escape ends the session, with a real event loop running. */
[[nodiscard]] bool runOverlayEscapeSmoke(QString &error);
