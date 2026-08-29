/** @fileoverview Text-recognition checks. */
#include "recognise-smoke.hpp"

#include "recognise.hpp"

#include <QFont>
#include <QImage>
#include <QColor>
#include <QPainter>

#include <cstdio>

namespace {

/** Whether anything was actually drawn, as opposed to left blank. */
bool hasInk(const QImage &image) {
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      if (image.pixelColor(x, y) != QColor(Qt::white))
        return true;
    }
  }
  return false;
}

} // namespace

bool runRecogniseSmoke(QString &error) {
  QString text;
  QString reason;

  // Degenerate input is refused whether or not OCR is installed.
  if (recogniseText(QImage(), text, reason)) {
    error = QStringLiteral("An empty image was read anyway");
    return false;
  }

  if (!textRecognitionAvailable()) {
    // The rest needs tesseract. Say so rather than pass quietly, so a machine
    // without it does not look like a machine where OCR works.
    std::fprintf(stdout, "caliper-smoke:   (tesseract absent, OCR check "
                         "limited to guards)\n");
    return true;
  }

  // Rendered text, read back. Black on white at a readable size is the
  // easiest case there is; if this fails, OCR is not usable at all.
  QImage page(420, 120, QImage::Format_RGB32);
  page.fill(Qt::white);
  {
    QPainter painter(&page);
    QFont font;
    font.setPixelSize(48);
    painter.setFont(font);
    painter.setPen(Qt::black);
    painter.drawText(QRect(0, 0, 420, 120), Qt::AlignCenter,
                     QStringLiteral("Caliper"));
  }
  // A machine with no fonts draws nothing, and OCR would then be blamed for
  // finding nothing. Tell the two apart before reading.
  if (!hasInk(page)) {
    std::fprintf(stdout, "caliper-smoke:   (no font to render with, OCR check "
                         "limited to guards)\n");
    return true;
  }
  if (!recogniseText(page, text, reason)) {
    error = QStringLiteral("Reading rendered text failed: %1").arg(reason);
    return false;
  }
  if (!text.contains(QStringLiteral("Caliper"), Qt::CaseInsensitive)) {
    error = QStringLiteral("OCR read \"%1\", expected it to contain \"Caliper\"")
                .arg(text);
    return false;
  }

  // A small region is the case upscaling exists for: a measured label is
  // often a hundred pixels wide, which OCR reads poorly at native size.
  QImage label(150, 40, QImage::Format_RGB32);
  label.fill(Qt::white);
  {
    QPainter painter(&label);
    QFont font;
    font.setPixelSize(15);
    painter.setFont(font);
    painter.setPen(Qt::black);
    painter.drawText(QRect(0, 0, 150, 40), Qt::AlignCenter,
                     QStringLiteral("Submit"));
  }
  QString small;
  if (!recogniseText(label, small, reason)) {
    error = QStringLiteral("Reading a small label failed: %1").arg(reason);
    return false;
  }
  if (!small.contains(QStringLiteral("Submit"), Qt::CaseInsensitive)) {
    error = QStringLiteral("A small label read as \"%1\", expected "
                           "\"Submit\" — small regions need upscaling before "
                           "OCR")
                .arg(small);
    return false;
  }

  // A blank region has no words, which is not a failure — the caller needs to
  // tell "nothing there" from "OCR broke".
  QImage blank(200, 80, QImage::Format_RGB32);
  blank.fill(Qt::white);
  QString empty;
  if (!recogniseText(blank, empty, reason)) {
    error = QStringLiteral("A blank region was reported as a failure: %1")
                .arg(reason);
    return false;
  }
  if (!empty.trimmed().isEmpty()) {
    error = QStringLiteral("A blank region produced \"%1\"").arg(empty);
    return false;
  }
  return true;
}
