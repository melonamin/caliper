/** @fileoverview The persistent items and their on-disk form. */
#include "session.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace {

QString orientationName(Qt::Orientation orientation) {
  return orientation == Qt::Horizontal ? QStringLiteral("horizontal")
                                       : QStringLiteral("vertical");
}

Qt::Orientation orientationFrom(const QString &name) {
  return name == QStringLiteral("vertical") ? Qt::Vertical : Qt::Horizontal;
}

QString gridName(FrameGrid grid) {
  switch (grid) {
  case FrameGrid::Thirds:
    return QStringLiteral("thirds");
  case FrameGrid::GoldenRatio:
    return QStringLiteral("golden");
  case FrameGrid::None:
    break;
  }
  return QStringLiteral("none");
}

FrameGrid gridFrom(const QString &name) {
  if (name == QStringLiteral("thirds"))
    return FrameGrid::Thirds;
  if (name == QStringLiteral("golden"))
    return FrameGrid::GoldenRatio;
  return FrameGrid::None;
}

QJsonObject rectToJson(const QRect &rect) {
  return {{QStringLiteral("x"), rect.x()},
          {QStringLiteral("y"), rect.y()},
          {QStringLiteral("width"), rect.width()},
          {QStringLiteral("height"), rect.height()}};
}

/** Returns false for a rect that would draw nothing, so it can be skipped. */
bool rectFromJson(const QJsonObject &object, QRect &rect) {
  rect = QRect(object.value(QStringLiteral("x")).toInt(),
               object.value(QStringLiteral("y")).toInt(),
               object.value(QStringLiteral("width")).toInt(),
               object.value(QStringLiteral("height")).toInt());
  return rect.width() > 0 && rect.height() > 0;
}

} // namespace

bool Session::isEmpty() const {
  return guides.isEmpty() && measurements.isEmpty() && frames.isEmpty() &&
         rulers.isEmpty() && screens.isEmpty() && !mockup.visible;
}

void Session::clear() {
  guides.clear();
  measurements.clear();
  frames.clear();
  rulers.clear();
  screens.clear();
  mockup = {};
}

QJsonObject Session::toJson() const {
  QJsonArray guideArray;
  for (const Guide &guide : guides) {
    QJsonObject entry{
        {QStringLiteral("position"), guide.position},
        {QStringLiteral("orientation"), orientationName(guide.orientation)}};
    if (!guide.monitor.isEmpty())
      entry[QStringLiteral("monitor")] = guide.monitor;
    guideArray.append(entry);
  }

  QJsonArray measurementArray;
  for (const Measurement &measurement : measurements)
    measurementArray.append(rectToJson(measurement.rect));

  QJsonArray frameArray;
  for (const Frame &frame : frames) {
    QJsonObject object = rectToJson(frame.rect);
    object[QStringLiteral("grid")] = gridName(frame.grid);
    if (!frame.label.isEmpty())
      object[QStringLiteral("label")] = frame.label;
    if (frame.aspect > 0.0)
      object[QStringLiteral("aspect")] = frame.aspect;
    frameArray.append(object);
  }

  QJsonArray rulerArray;
  for (const Ruler &ruler : rulers) {
    rulerArray.append(QJsonObject{
        {QStringLiteral("x"), ruler.at.x()},
        {QStringLiteral("y"), ruler.at.y()},
        {QStringLiteral("length"), ruler.length},
        {QStringLiteral("orientation"), orientationName(ruler.orientation)},
        {QStringLiteral("angle"), ruler.angle}});
  }

  QJsonArray screenArray;
  for (const ScreenOutline &screen : screens) {
    screenArray.append(QJsonObject{
        {QStringLiteral("name"), screen.name},
        {QStringLiteral("width"), screen.size.width()},
        {QStringLiteral("height"), screen.size.height()},
        {QStringLiteral("x"), screen.at.x()},
        {QStringLiteral("y"), screen.at.y()}});
  }

  QJsonObject mockupObject{
      {QStringLiteral("path"), mockup.path},
      {QStringLiteral("x"), mockup.at.x()},
      {QStringLiteral("y"), mockup.at.y()},
      {QStringLiteral("opacity"), mockup.opacity},
      {QStringLiteral("scale"), mockup.scale},
      {QStringLiteral("visible"), mockup.visible}};

  return {{QStringLiteral("version"), 1},
          {QStringLiteral("guides"), guideArray},
          {QStringLiteral("measurements"), measurementArray},
          {QStringLiteral("frames"), frameArray},
          {QStringLiteral("rulers"), rulerArray},
          {QStringLiteral("screens"), screenArray},
          {QStringLiteral("mockup"), mockupObject}};
}

Session Session::fromJson(const QJsonObject &object) {
  Session session;

  const QJsonArray guideArray = object.value(QStringLiteral("guides")).toArray();
  for (const QJsonValue value : guideArray) {
    if (!value.isObject())
      continue;
    const QJsonObject entry = value.toObject();
    if (!entry.value(QStringLiteral("position")).isDouble())
      continue;
    session.guides.append(
        Guide{entry.value(QStringLiteral("position")).toInt(),
              orientationFrom(
                  entry.value(QStringLiteral("orientation")).toString()),
              entry.value(QStringLiteral("monitor")).toString()});
  }

  const QJsonArray measurementArray =
      object.value(QStringLiteral("measurements")).toArray();
  for (const QJsonValue value : measurementArray) {
    if (!value.isObject())
      continue;
    QRect rect;
    // A measurement with no area would draw nothing and could never be
    // cleared by pointing at it.
    if (!rectFromJson(value.toObject(), rect))
      continue;
    session.measurements.append(Measurement{rect});
  }

  const QJsonArray frameArray = object.value(QStringLiteral("frames")).toArray();
  for (const QJsonValue value : frameArray) {
    if (!value.isObject())
      continue;
    const QJsonObject entry = value.toObject();
    QRect rect;
    // A frame with no area would be invisible and undeletable by dragging.
    if (!rectFromJson(entry, rect))
      continue;
    const qreal aspect = entry.value(QStringLiteral("aspect")).toDouble(0.0);
    session.frames.append(
        Frame{rect, gridFrom(entry.value(QStringLiteral("grid")).toString()),
              entry.value(QStringLiteral("label")).toString(),
              aspect > 0.0 ? aspect : 0.0});
  }

  const QJsonArray rulerArray = object.value(QStringLiteral("rulers")).toArray();
  for (const QJsonValue value : rulerArray) {
    if (!value.isObject())
      continue;
    const QJsonObject entry = value.toObject();
    const int length = entry.value(QStringLiteral("length")).toInt();
    if (length <= 0)
      continue;
    session.rulers.append(
        Ruler{QPoint(entry.value(QStringLiteral("x")).toInt(),
                     entry.value(QStringLiteral("y")).toInt()),
              length,
              orientationFrom(
                  entry.value(QStringLiteral("orientation")).toString()),
              entry.value(QStringLiteral("angle")).toDouble(0.0)});
  }

  const QJsonArray screenArray =
      object.value(QStringLiteral("screens")).toArray();
  for (const QJsonValue value : screenArray) {
    if (!value.isObject())
      continue;
    const QJsonObject entry = value.toObject();
    const QSize size(entry.value(QStringLiteral("width")).toInt(),
                     entry.value(QStringLiteral("height")).toInt());
    if (size.width() <= 0 || size.height() <= 0)
      continue;
    session.screens.append(
        ScreenOutline{entry.value(QStringLiteral("name")).toString(), size,
                      QPoint(entry.value(QStringLiteral("x")).toInt(),
                             entry.value(QStringLiteral("y")).toInt())});
  }

  const QJsonObject mockupObject =
      object.value(QStringLiteral("mockup")).toObject();
  session.mockup.path = mockupObject.value(QStringLiteral("path")).toString();
  session.mockup.at = QPoint(mockupObject.value(QStringLiteral("x")).toInt(),
                             mockupObject.value(QStringLiteral("y")).toInt());
  session.mockup.opacity =
      qBound(0.0, mockupObject.value(QStringLiteral("opacity")).toDouble(0.5), 1.0);
  const qreal scale = mockupObject.value(QStringLiteral("scale")).toDouble(1.0);
  // A zero or negative scale would collapse the image and cannot be undone
  // from the keyboard, so it is refused rather than stored.
  session.mockup.scale = scale > 0.0 ? scale : 1.0;
  session.mockup.visible =
      mockupObject.value(QStringLiteral("visible")).toBool() &&
      !session.mockup.path.isEmpty();
  return session;
}

QString sessionPath() {
  if (QString override = qEnvironmentVariable("CALIPER_SESSION_FILE");
      !override.isEmpty())
    return override;
  const QString base =
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
  return QDir(base).filePath(QStringLiteral("caliper/session.json"));
}

bool loadSession(Session &session, QString &error) {
  const QString path = sessionPath();
  QFile file(path);
  if (!file.exists()) {
    // No session yet is the normal first run, not a failure.
    session = {};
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
  session = Session::fromJson(document.object());
  return true;
}

bool saveSession(const Session &session, QString &error) {
  const QString path = sessionPath();
  if (!QDir().mkpath(QFileInfo(path).dir().absolutePath())) {
    error = QStringLiteral("Could not create the directory for %1").arg(path);
    return false;
  }

  // QSaveFile so an interrupted write cannot leave a truncated session that
  // fails to parse on the next start.
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    error = QStringLiteral("Could not write %1").arg(path);
    return false;
  }
  file.write(QJsonDocument(session.toJson()).toJson(QJsonDocument::Indented));
  if (!file.commit()) {
    error = QStringLiteral("Could not finish writing %1").arg(path);
    return false;
  }
  return true;
}
