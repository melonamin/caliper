/** @fileoverview Text recognition over a measured region. */
#include "recognise.hpp"

#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace {
/** Languages to read, overridable the way Omarchy's own OCR does it. */
QStringList recognitionLanguages() {
  const QString configured = qEnvironmentVariable("OMARCHY_OCR_LANGS");
  return {configured.isEmpty() ? QStringLiteral("eng") : configured};
}
} // namespace

bool textRecognitionAvailable() {
  return !QStandardPaths::findExecutable(QStringLiteral("tesseract")).isEmpty();
}

bool recogniseText(const QImage &image, QString &text, QString &error) {
  if (image.isNull()) {
    error = QStringLiteral("Nothing to read");
    return false;
  }
  const QString tesseract =
      QStandardPaths::findExecutable(QStringLiteral("tesseract"));
  if (tesseract.isEmpty()) {
    error = QStringLiteral("tesseract is not installed");
    return false;
  }

  const QTemporaryDir directory;
  if (!directory.isValid()) {
    error = QStringLiteral("Could not make room to read the text");
    return false;
  }
  const QString source = directory.filePath(QStringLiteral("region.png"));
  // Written at native size. Upscaling small regions first is the usual advice,
  // but measuring it here found no difference at all down to 8px text, so it
  // was only tripling the image and the time taken.
  if (!image.save(source, "PNG")) {
    error = QStringLiteral("Could not write the region to read");
    return false;
  }

  QProcess process;
  process.setProcessChannelMode(QProcess::SeparateChannels);
  process.start(tesseract, {source, QStringLiteral("stdout"),
                            QStringLiteral("-l"),
                            recognitionLanguages().join(QLatin1Char('+'))});
  if (!process.waitForStarted(2000)) {
    error = QStringLiteral("Could not start tesseract");
    return false;
  }
  if (!process.waitForFinished(15000)) {
    process.kill();
    error = QStringLiteral("tesseract did not finish in time");
    return false;
  }
  if (process.exitCode() != 0) {
    error = QStringLiteral("tesseract failed: %1")
                .arg(QString::fromUtf8(process.readAllStandardError()).trimmed());
    return false;
  }

  text = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
  return true;
}
