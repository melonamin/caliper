/** @fileoverview Declares text-recognition checks. */
#pragma once

#include <QString>

/** Checks OCR reads rendered text back, and refuses what it cannot read. */
[[nodiscard]] bool runRecogniseSmoke(QString &error);
