/** @fileoverview Declares capture-layer unit checks. */
#pragma once

#include <QString>

/** Checks logical/device coordinate conversion, including scaled displays. */
[[nodiscard]] bool runCoordinateSpaceSmoke(QString &error);

/** Checks an annotated image reaches disk without clobbering a sibling. */
[[nodiscard]] bool runSaveAnnotatedSmoke(QString &error);

/** Checks a stale compositor signature is replaced by one that answers. */
[[nodiscard]] bool runHyprlandInstanceSmoke(QString &error);

/** Checks the pointer maps onto the right monitor, including a second one. */
[[nodiscard]] bool runCursorSeedSmoke(QString &error);

/** Checks theme values are read out of a real Omarchy colors.toml. */
[[nodiscard]] bool runThemeParseSmoke(QString &error);

/** Checks the private runtime directory is created and owner-only. */
[[nodiscard]] bool runRuntimeDirectorySmoke(QString &error);
