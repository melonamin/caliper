/** @fileoverview Declares checks on the live capture tile's policy. */
#pragma once

#include <QString>

/** Checks when a tile is reused and when the screen is read again. */
[[nodiscard]] bool runLiveTilePolicySmoke(QString &error);

/** Checks tiles stay on the monitor and translate coordinates both ways. */
[[nodiscard]] bool runLiveTileBoundsSmoke(QString &error);
