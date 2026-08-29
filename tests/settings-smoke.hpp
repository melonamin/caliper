/** @fileoverview Declares settings-file checks. */
#pragma once

#include <QString>

/** Checks defaults, parsing, and what happens to nonsense values. */
[[nodiscard]] bool runSettingsSmoke(QString &error);
