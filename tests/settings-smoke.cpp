/** @fileoverview Settings-file checks. */
#include "settings-smoke.hpp"

#include "settings.hpp"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>

bool runSettingsSmoke(QString &error) {
  // No file at all is the normal first run, and must give usable defaults
  // rather than an error or a black accent.
  const Settings defaults;
  if (defaults.accent.isValid()) {
    error = QStringLiteral("The default accent is pinned rather than following "
                           "the theme");
    return false;
  }
  if (defaults.tolerance != kDefaultTolerance || defaults.points ||
      defaults.loupeZoom <= 0 || defaults.exportPadding < 0) {
    error = QStringLiteral("The defaults are not usable");
    return false;
  }

  const QJsonObject full =
      QJsonDocument::fromJson(QByteArrayLiteral(R"({
        "accent": "#ff375f",
        "tolerance": "high",
        "points": true,
        "loupeZoom": 18,
        "exportPadding": 96
      })")).object();
  const Settings parsed = Settings::fromJson(full);
  if (parsed.accent.name() != QStringLiteral("#ff375f") ||
      parsed.tolerance != Tolerance::High || !parsed.points ||
      parsed.loupeZoom != 18 || parsed.exportPadding != 96) {
    error = QStringLiteral("A full settings file did not come back intact");
    return false;
  }

  // Nonsense must fall back rather than take effect. An unreadable colour in
  // particular must not become black, which would hide every mark on a dark
  // desktop.
  const QJsonObject rubbish =
      QJsonDocument::fromJson(QByteArrayLiteral(R"({
        "accent": "not a colour",
        "tolerance": "extremely",
        "loupeZoom": -4,
        "exportPadding": 99999
      })")).object();
  const Settings salvaged = Settings::fromJson(rubbish);
  if (salvaged.accent.isValid()) {
    error = QStringLiteral("An unreadable accent was accepted as %1")
                .arg(salvaged.accent.name());
    return false;
  }
  if (salvaged.tolerance != kDefaultTolerance) {
    error = QStringLiteral("An unknown tolerance name took effect");
    return false;
  }
  if (salvaged.loupeZoom <= 0) {
    error = QStringLiteral("A negative magnification was accepted");
    return false;
  }
  if (salvaged.exportPadding > 512) {
    error = QStringLiteral("Padding of %1 was accepted")
                .arg(salvaged.exportPadding);
    return false;
  }

  // Round trip through a real file.
  const QTemporaryDir directory;
  if (!directory.isValid()) {
    error = QStringLiteral("Could not create a temporary settings directory");
    return false;
  }
  const QByteArray previous = qgetenv("CALIPER_SETTINGS_FILE");
  const QString path =
      QDir(directory.path()).filePath(QStringLiteral("nested/settings.json"));
  qputenv("CALIPER_SETTINGS_FILE", path.toUtf8());

  bool ok = true;
  QString reason;
  Settings loaded;
  if (!loadSettings(loaded, reason) || loaded.accent.isValid()) {
    error = QStringLiteral("A missing settings file was not treated as "
                           "defaults: %1")
                .arg(reason);
    ok = false;
  }
  if (ok) {
    if (!saveSettings(parsed, reason)) {
      error = QStringLiteral("Saving settings failed: %1").arg(reason);
      ok = false;
    } else if (!loadSettings(loaded, reason)) {
      error = QStringLiteral("Loading settings failed: %1").arg(reason);
      ok = false;
    } else if (loaded.tolerance != parsed.tolerance ||
               loaded.points != parsed.points ||
               loaded.loupeZoom != parsed.loupeZoom ||
               loaded.accent.name() != parsed.accent.name()) {
      error = QStringLiteral("Settings came back different");
      ok = false;
    }
  }

  // Defaults written out must not pin an accent, so the file keeps following
  // the theme rather than freezing today's colour.
  if (ok) {
    if (!saveSettings(Settings{}, reason)) {
      error = QStringLiteral("Saving defaults failed: %1").arg(reason);
      ok = false;
    } else {
      QFile file(path);
      if (file.open(QIODevice::ReadOnly) &&
          QString::fromUtf8(file.readAll()).contains(QStringLiteral("accent"))) {
        error = QStringLiteral("Writing defaults pinned an accent");
        ok = false;
      }
    }
  }

  // A malformed file is reported rather than silently ignored.
  if (ok) {
    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
      file.write(QByteArrayLiteral("{ nope"));
      file.close();
    }
    if (loadSettings(loaded, reason)) {
      error = QStringLiteral("Malformed settings loaded without complaint");
      ok = false;
    }
  }

  if (previous.isEmpty())
    qunsetenv("CALIPER_SETTINGS_FILE");
  else
    qputenv("CALIPER_SETTINGS_FILE", previous);
  return ok;
}
