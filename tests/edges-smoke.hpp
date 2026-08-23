/** @fileoverview Declares edge-detection checks over synthetic frames. */
#pragma once

#include <QString>

/** Checks the tolerance mapping and pixel comparison primitives. */
[[nodiscard]] bool runEdgePrimitivesSmoke(QString &error);

/** Checks a crisp rectangle is detected to the exact pixel. */
[[nodiscard]] bool runSnapRectSmoke(QString &error);

/** Checks antialiased and gradient-filled shapes, and what tolerance does. */
[[nodiscard]] bool runSnapToleranceSmoke(QString &error);

/** Checks a loosely drawn rectangle snaps onto the object inside it. */
[[nodiscard]] bool runSnapToBoundsSmoke(QString &error);

/** Checks the clear space around an element is measured correctly. */
[[nodiscard]] bool runMeasureGapsSmoke(QString &error);

/** Checks a ruler endpoint lands on the nearest edge, or stays put. */
[[nodiscard]] bool runSnapEndpointSmoke(QString &error);

/** Checks degenerate inputs are refused rather than crashing. */
[[nodiscard]] bool runEdgeGuardSmoke(QString &error);
