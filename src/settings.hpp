/** @fileoverview Declares the settings read from disk at startup. */
#pragma once

#include "edges.hpp"

#include <QColor>
#include <QJsonObject>
#include <QString>

/**
 * What Caliper reads from `~/.config/caliper/settings.json`, or the defaults
 * when there is none.
 *
 * A file rather than a dialog: this is a keyboard tool, and everything here is
 * the sort of thing set once. Command-line flags still win, so a bind can
 * differ from the default without editing anything.
 */
struct Settings {
  /** Empty means follow the Omarchy theme. */
  QColor accent;
  Tolerance tolerance = kDefaultTolerance;
  /** True to report logical points rather than device pixels. */
  bool points = false;
  int loupeZoom = 11;
  /** Padding around a measurement when it is saved, in device pixels. */
  int exportPadding = 48;

  [[nodiscard]] static Settings fromJson(const QJsonObject &object);
};

/** Path of the settings file, honouring CALIPER_SETTINGS_FILE. */
[[nodiscard]] QString settingsPath();

/**
 * Reads the settings. A missing file is the normal case and yields defaults;
 * a malformed one is reported, because silently ignoring what someone wrote
 * is worse than telling them it did not parse.
 */
[[nodiscard]] bool loadSettings(Settings &settings, QString &error);

/** Writes the current settings, creating the file if it does not exist. */
[[nodiscard]] bool saveSettings(const Settings &settings, QString &error);
