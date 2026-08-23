/** @fileoverview Declares magnifier and colour readout checks. */
#pragma once

#include <QString>

/** Checks colour sampling and the two text forms it is copied in. */
[[nodiscard]] bool runColorSampleSmoke(QString &error);

/** Checks the magnified region is exact, centred, and padded at the edges. */
[[nodiscard]] bool runLoupeRegionSmoke(QString &error);

/** Checks colour-vision simulation behaves like the deficiency it names. */
[[nodiscard]] bool runColorVisionSmoke(QString &error);

/** Checks the loupe stays on screen and clear of the cursor. */
[[nodiscard]] bool runLoupePlacementSmoke(QString &error);
