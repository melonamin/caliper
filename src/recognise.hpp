/** @fileoverview Declares text recognition over a measured region. */
#pragma once

#include <QImage>
#include <QString>

/**
 * xScope's Text tool inspects glyphs through the accessibility layer. Wayland
 * offers nothing equivalent, so the honest Linux answer is to read the pixels:
 * OCR whatever was measured.
 *
 * This overlaps `omarchy-capture-text`, and earns its place only by working
 * inside a measurement — measure a label, take its words, without leaving.
 */

/** Whether OCR is available at all. */
[[nodiscard]] bool textRecognitionAvailable();

/**
 * Reads the text in an image. Returns false with `error` set when OCR is
 * missing or fails; an empty result with no error means it found no words.
 */
[[nodiscard]] bool recogniseText(const QImage &image, QString &text,
                                 QString &error);
