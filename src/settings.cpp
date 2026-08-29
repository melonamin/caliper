/** @fileoverview The settings read from disk at startup. */
#include "settings.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

Settings Settings::fromJson(const QJsonObject &object) {
  Settings settings;

  const QString accent = object.value(QStringLiteral("accent")).toString();
  if (!accent.isEmpty()) {
    const QColor parsed(accent);
    // An unreadable colour falls back to the theme rather than to black,
    // which would make every mark invisible on a dark desktop.
    if (parsed.isValid())
      settings.accent = parsed;
  }

  const QString tolerance = object.value(QStringLiteral("tolerance")).toString();
  if (!tolerance.isEmpty())
    settings.tolerance = toleranceFromName(tolerance);

  settings.points = object.value(QStringLiteral("points")).toBool(false);

  const int zoom = object.value(QStringLiteral("loupeZoom")).toInt(11);
  settings.loupeZoom = zoom > 0 ? zoom : 11;

  const int padding = object.value(QStringLiteral("exportPadding")).toInt(48);
  settings.exportPadding = std::clamp(padding, 0, 512);
  return settings;
}

QString settingsPath() {
  if (QString override = qEnvironmentVariable("CALIPER_SETTINGS_FILE");
      !override.isEmpty())
    return override;
  const QString base =
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
  return QDir(base).filePath(QStringLiteral("caliper/settings.json"));
}

bool loadSettings(Settings &settings, QString &error) {
  const QString path = settingsPath();
  QFile file(path);
  if (!file.exists()) {
    settings = {};
    return true;
  }
  if (!file.open(QIODevice::ReadOnly)) {
    error = QStringLiteral("Could not read %1").arg(path);
    return false;
  }

  QJsonParseError parseError;
  const QJsonDocument document =
      QJsonDocument::fromJson(file.readAll(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
    error = QStringLiteral("%1 is not valid JSON: %2")
                .arg(path, parseError.errorString());
    return false;
  }
  settings = Settings::fromJson(document.object());
  return true;
}

bool saveSettings(const Settings &settings, QString &error) {
  const QString path = settingsPath();
  if (!QDir().mkpath(QFileInfo(path).dir().absolutePath())) {
    error = QStringLiteral("Could not create the directory for %1").arg(path);
    return false;
  }

  QJsonObject object{
      {QStringLiteral("tolerance"), toleranceName(settings.tolerance)},
      {QStringLiteral("points"), settings.points},
      {QStringLiteral("loupeZoom"), settings.loupeZoom},
      {QStringLiteral("exportPadding"), settings.exportPadding}};
  // Only written when set, so the file says "follow the theme" by omission
  // rather than by pinning whatever the theme happened to be.
  if (settings.accent.isValid())
    object[QStringLiteral("accent")] = settings.accent.name(QColor::HexRgb);

  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    error = QStringLiteral("Could not write %1").arg(path);
    return false;
  }
  file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
  if (!file.commit()) {
    error = QStringLiteral("Could not finish writing %1").arg(path);
    return false;
  }
  return true;
}
