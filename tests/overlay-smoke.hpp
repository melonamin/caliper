/** @fileoverview Declares offscreen overlay interaction checks. */
#pragma once

#include <QString>

/** Checks the frozen frame is painted at logical size, unshifted. */
[[nodiscard]] bool runOverlayRenderSmoke(QString &error);

/** Checks cursor tracking lands in the right coordinate space. */
[[nodiscard]] bool runOverlayCursorSmoke(QString &error);

/** Checks Escape ends the session, with a real event loop running. */
[[nodiscard]] bool runOverlayEscapeSmoke(QString &error);
