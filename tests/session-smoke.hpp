/** @fileoverview Declares persistent-session checks. */
#pragma once

#include <QString>

/** Checks every item survives a round trip through JSON unchanged. */
[[nodiscard]] bool runSessionRoundTripSmoke(QString &error);

/** Checks a damaged session restores what it can instead of nothing. */
[[nodiscard]] bool runSessionSalvageSmoke(QString &error);

/** Checks the session reaches disk and comes back. */
[[nodiscard]] bool runSessionFileSmoke(QString &error);
