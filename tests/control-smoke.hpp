/** @fileoverview Declares control-socket checks. */
#pragma once

#include <QString>

/** Checks a command reaches a running instance and its reply comes back. */
[[nodiscard]] bool runControlRoundTripSmoke(QString &error);

/** Checks the socket's failure modes: nobody home, stale file, second start. */
[[nodiscard]] bool runControlLifecycleSmoke(QString &error);
