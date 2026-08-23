/** @fileoverview Declares capture-layer unit checks. */
#pragma once

#include <QString>

/** Checks logical/device coordinate conversion, including scaled displays. */
[[nodiscard]] bool runCoordinateSpaceSmoke(QString &error);

/** Checks an annotated image reaches disk without clobbering a sibling. */
[[nodiscard]] bool runSaveAnnotatedSmoke(QString &error);

/** Checks the private runtime directory is created and owner-only. */
[[nodiscard]] bool runRuntimeDirectorySmoke(QString &error);
