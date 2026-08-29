/** @fileoverview Persistent-session checks. */
#include "session-smoke.hpp"

#include "session.hpp"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace {

Session populated() {
  Session session;
  session.guides = {Guide{100, Qt::Vertical}, Guide{240, Qt::Horizontal}};
  session.measurements = {Measurement{QRect(12, 24, 100, 80)},
                          Measurement{QRect(300, 40, 60, 60)}};
  session.frames = {Frame{QRect(10, 20, 300, 200), FrameGrid::Thirds,
                          QStringLiteral("hero")},
                    Frame{QRect(400, 50, 120, 90), FrameGrid::GoldenRatio, {}}};
  session.rulers = {Ruler{QPoint(5, 5), 800, Qt::Horizontal}};
  session.screens = {
      ScreenOutline{QStringLiteral("iPhone 15"), QSize(393, 852), QPoint(60, 60)}};
  session.mockup = MockupOverlay{QStringLiteral("/tmp/mockup.png"),
                                 QPoint(12, 34), 0.35, 2.0, true};
  return session;
}

} // namespace

bool runSessionRoundTripSmoke(QString &error) {
  const Session original = populated();
  const Session restored = Session::fromJson(original.toJson());

  if (restored.guides != original.guides) {
    error = QStringLiteral("Guides changed across a round trip");
    return false;
  }
  if (restored.measurements != original.measurements) {
    error = QStringLiteral("Measurements changed across a round trip");
    return false;
  }
  if (restored.frames != original.frames) {
    error = QStringLiteral("Frames changed across a round trip");
    return false;
  }
  if (restored.rulers != original.rulers) {
    error = QStringLiteral("Rulers changed across a round trip");
    return false;
  }
  if (restored.screens != original.screens) {
    error = QStringLiteral("Screens changed across a round trip");
    return false;
  }
  if (restored.mockup != original.mockup) {
    error = QStringLiteral("Mockup changed across a round trip: opacity %1, "
                           "scale %2, visible %3")
                .arg(restored.mockup.opacity)
                .arg(restored.mockup.scale)
                .arg(restored.mockup.visible);
    return false;
  }

  // Orientation is the field most easily lost to a default, and a guide that
  // flips axis on reload lands somewhere meaningless.
  if (restored.guides.at(0).orientation != Qt::Vertical ||
      restored.guides.at(1).orientation != Qt::Horizontal) {
    error = QStringLiteral("Guide orientations were not preserved");
    return false;
  }

  const Session empty;
  if (!empty.isEmpty() || !Session::fromJson(empty.toJson()).isEmpty()) {
    error = QStringLiteral("An empty session did not stay empty");
    return false;
  }
  return true;
}

bool runSessionSalvageSmoke(QString &error) {
  // One good guide, one with no position, and one that is not even an object.
  const QString json = QStringLiteral(R"({
    "guides": [
      {"position": 42, "orientation": "vertical"},
      {"orientation": "vertical"},
      "not an object"
    ],
    "measurements": [
      {"x": 1, "y": 1, "width": 0, "height": 10},
      {"x": 5, "y": 5, "width": 40, "height": 30}
    ],
    "frames": [
      {"x": 1, "y": 2, "width": 0, "height": 50},
      {"x": 5, "y": 6, "width": 30, "height": 40, "grid": "nonsense"}
    ],
    "rulers": [{"x": 1, "y": 1, "length": 0, "orientation": "horizontal"}],
    "screens": [{"name": "bad", "width": 0, "height": 100}],
    "mockup": {"path": "/tmp/x.png", "opacity": 5.0, "scale": 0, "visible": true}
  })");
  const Session session =
      Session::fromJson(QJsonDocument::fromJson(json.toUtf8()).object());

  if (session.guides.size() != 1 || session.guides.at(0).position != 42) {
    error = QStringLiteral("Expected the one good guide to survive, got %1")
                .arg(session.guides.size());
    return false;
  }
  // A zero-width frame would be invisible and impossible to grab again.
  if (session.frames.size() != 1 || session.frames.at(0).rect.width() != 30) {
    error = QStringLiteral("Expected one usable frame, got %1")
                .arg(session.frames.size());
    return false;
  }
  if (session.frames.at(0).grid != FrameGrid::None) {
    error = QStringLiteral("An unknown grid name should fall back to none");
    return false;
  }
  if (session.measurements.size() != 1 ||
      session.measurements.at(0).rect.width() != 40) {
    error = QStringLiteral("Expected one usable measurement, got %1")
                .arg(session.measurements.size());
    return false;
  }
  if (!session.rulers.isEmpty()) {
    error = QStringLiteral("A zero-length ruler was kept");
    return false;
  }
  if (!session.screens.isEmpty()) {
    error = QStringLiteral("A zero-width screen outline was kept");
    return false;
  }
  // Out-of-range values must be brought back into range, not stored as given:
  // a zero scale collapses the image and cannot be undone from the keyboard.
  if (session.mockup.opacity > 1.0 || session.mockup.opacity < 0.0) {
    error = QStringLiteral("Opacity %1 was not clamped")
                .arg(session.mockup.opacity);
    return false;
  }
  if (session.mockup.scale <= 0.0) {
    error = QStringLiteral("Scale %1 was accepted").arg(session.mockup.scale);
    return false;
  }

  // A mockup marked visible with no image behind it must not be shown.
  const Session pathless = Session::fromJson(
      QJsonDocument::fromJson(
          QByteArrayLiteral(R"({"mockup": {"visible": true}})"))
          .object());
  if (pathless.mockup.visible) {
    error = QStringLiteral("A mockup with no path was marked visible");
    return false;
  }
  return true;
}

bool runSessionFileSmoke(QString &error) {
  const QTemporaryDir directory;
  if (!directory.isValid()) {
    error = QStringLiteral("Could not create a temporary session directory");
    return false;
  }
  const QByteArray previous = qgetenv("CALIPER_SESSION_FILE");
  const QString path =
      QDir(directory.path()).filePath(QStringLiteral("nested/session.json"));
  qputenv("CALIPER_SESSION_FILE", path.toUtf8());

  bool ok = true;
  QString reason;

  // A missing file is a first run, not a failure.
  Session loaded;
  if (!loadSession(loaded, reason) || !loaded.isEmpty()) {
    error = QStringLiteral("A missing session file was not treated as empty: %1")
                .arg(reason);
    ok = false;
  }

  if (ok) {
    const Session original = populated();
    if (!saveSession(original, reason)) {
      error = QStringLiteral("Saving failed: %1").arg(reason);
      ok = false;
    } else if (!loadSession(loaded, reason)) {
      error = QStringLiteral("Loading failed: %1").arg(reason);
      ok = false;
    } else if (loaded.guides != original.guides ||
               loaded.frames != original.frames ||
               loaded.mockup != original.mockup) {
      error = QStringLiteral("The session came back different");
      ok = false;
    }
  }

  // Malformed JSON must be reported, not silently swallowed into an empty
  // session that loses everything the user had.
  if (ok) {
    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
      file.write(QByteArrayLiteral("{ this is not json"));
      file.close();
    }
    if (loadSession(loaded, reason)) {
      error = QStringLiteral("Malformed JSON loaded without complaint");
      ok = false;
    } else if (reason.isEmpty()) {
      error = QStringLiteral("Malformed JSON failed with no explanation");
      ok = false;
    }
  }

  if (previous.isEmpty())
    qunsetenv("CALIPER_SESSION_FILE");
  else
    qputenv("CALIPER_SESSION_FILE", previous);
  return ok;
}
