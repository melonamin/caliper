/** @fileoverview Declares unit-conversion and formatting checks. */
#pragma once

#include <QString>

/** Checks device pixels and logical points convert and format correctly. */
[[nodiscard]] bool runMeasureFormatSmoke(QString &error);
