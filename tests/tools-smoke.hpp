/** @fileoverview Declares persistent-tool drawing and command checks. */
#pragma once

#include <QString>

/** Checks guides are drawn on the monitors they cross, and only those. */
[[nodiscard]] bool runSessionPaintSmoke(QString &error);

/** Checks the guide nearest a point is found, and none when too far. */
[[nodiscard]] bool runGuideNearSmoke(QString &error);

/** Checks frames draw, grid at the right fractions, and hit-test sanely. */
[[nodiscard]] bool runFrameSmoke(QString &error);

/** Checks ruler ticks step and grow correctly, and rulers draw where asked. */
[[nodiscard]] bool runRulerSmoke(QString &error);

/** Checks the mockup overlay's placement, scaling and opacity commands. */
[[nodiscard]] bool runOverlayImageSmoke(QString &error);

/** Checks device templates resolve, draw, and centre on the pointer. */
[[nodiscard]] bool runScreenTemplateSmoke(QString &error);

/** Checks the control panel's layout, hit-testing and button wiring. */
[[nodiscard]] bool runControlPanelSmoke(QString &error);

/** Checks a column grid divides its span exactly. */
[[nodiscard]] bool runGuideGridSmoke(QString &error);

/** Checks aspect lock, monitor confinement, ruler angle and loupe zoom. */
[[nodiscard]] bool runToolOptionsSmoke(QString &error);

/** Checks every control command's effect and reply. */
[[nodiscard]] bool runSessionCommandSmoke(QString &error);
