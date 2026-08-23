/** @fileoverview Persistent-tool drawing and command checks. */
#include "tools-smoke.hpp"

#include "theme.hpp"
#include "tools.hpp"

#include <QImage>
#include <QJsonObject>
#include <QPainter>

namespace {

/**
 * A three-monitor layout: two side by side and one stacked underneath. The
 * stacked one matters because a monitor with a non-zero `top` is the only way
 * to catch the vertical half of the origin conversion.
 */
const QRect kLeftMonitor(0, 0, 2560, 1440);
const QRect kRightMonitor(2560, 0, 1920, 1080);
const QRect kBelowMonitor(0, 1440, 2560, 1440);

QImage paintOn(const Session &session, const QRect &monitor) {
  QImage image(monitor.size(), QImage::Format_RGB32);
  image.fill(Qt::black);
  QPainter painter(&image);
  paintSession(painter, session, monitor);
  painter.end();
  return image;
}

/**
 * Whether a column carries a guide, rather than merely a lit pixel. A single
 * one proves nothing: a horizontal guide crosses every column, so counting
 * "any pixel" would call every column drawn. Guides are dashed, so a third of
 * the span is the bar to clear.
 */
bool columnDrawn(const QImage &image, int x) {
  if (x < 0 || x >= image.width())
    return false;
  int lit = 0;
  for (int y = 0; y < image.height(); ++y) {
    if (image.pixelColor(x, y) != QColor(Qt::black))
      ++lit;
  }
  return lit > image.height() / 3;
}

bool rowDrawn(const QImage &image, int y) {
  if (y < 0 || y >= image.height())
    return false;
  int lit = 0;
  for (int x = 0; x < image.width(); ++x) {
    if (image.pixelColor(x, y) != QColor(Qt::black))
      ++lit;
  }
  return lit > image.width() / 3;
}

} // namespace

bool runSessionPaintSmoke(QString &error) {
  Session session;
  session.guides = {Guide{300, Qt::Vertical},    // left monitor
                    Guide{3000, Qt::Vertical},   // right monitor
                    Guide{500, Qt::Horizontal}}; // both

  const QImage left = paintOn(session, kLeftMonitor);
  const QImage right = paintOn(session, kRightMonitor);

  // A guide at layout x=300 belongs on the left monitor at local x=300.
  if (!columnDrawn(left, 300)) {
    error = QStringLiteral("The guide at layout 300 was not drawn on the left "
                           "monitor");
    return false;
  }
  // A guide at layout x=3000 is 440 across the right monitor, and must not
  // appear on the left one at all.
  if (!columnDrawn(right, 440)) {
    error = QStringLiteral("The guide at layout 3000 was not drawn at local "
                           "440 on the right monitor");
    return false;
  }
  if (columnDrawn(left, 3000 - kLeftMonitor.left())) {
    error = QStringLiteral("A guide belonging to the right monitor was drawn "
                           "on the left one");
    return false;
  }
  // A horizontal guide crosses the whole layout, so it belongs on both.
  if (!rowDrawn(left, 500) || !rowDrawn(right, 500)) {
    error = QStringLiteral("A horizontal guide did not reach both monitors");
    return false;
  }

  // A horizontal guide at layout y=1600 falls on the stacked monitor at local
  // y=160, and must not appear on the one above it.
  Session stacked;
  stacked.guides = {Guide{1600, Qt::Horizontal}};
  const QImage below = paintOn(stacked, kBelowMonitor);
  if (!rowDrawn(below, 160)) {
    error = QStringLiteral("A guide at layout y=1600 was not drawn at local "
                           "y=160 on the monitor below");
    return false;
  }
  const QImage above = paintOn(stacked, kLeftMonitor);
  for (int y = 0; y < above.height(); y += 29) {
    if (rowDrawn(above, y)) {
      error = QStringLiteral("A guide belonging to the lower monitor was drawn "
                             "on the upper one at y=%1")
                  .arg(y);
      return false;
    }
  }

  // An empty session must leave the surface untouched, or a click-through
  // overlay with nothing on it would still tint the screen.
  const QImage blank = paintOn(Session{}, kLeftMonitor);
  for (int x = 0; x < blank.width(); x += 37) {
    if (columnDrawn(blank, x)) {
      error = QStringLiteral("An empty session drew something at x=%1").arg(x);
      return false;
    }
  }
  return true;
}

bool runGuideNearSmoke(QString &error) {
  Session session;
  session.guides = {Guide{300, Qt::Vertical}, Guide{500, Qt::Horizontal}};

  if (guideNear(session, QPoint(303, 900), 6) != 0) {
    error = QStringLiteral("A point 3px from a vertical guide did not find it");
    return false;
  }
  if (guideNear(session, QPoint(1000, 498), 6) != 1) {
    error = QStringLiteral("A point 2px from a horizontal guide did not find it");
    return false;
  }
  // Beyond the radius nothing should be grabbed, or a click anywhere would
  // drag the nearest guide across the screen.
  if (guideNear(session, QPoint(400, 900), 6) != -1) {
    error = QStringLiteral("A far-away point grabbed a guide anyway");
    return false;
  }
  if (guideNear(Session{}, QPoint(300, 300), 6) != -1) {
    error = QStringLiteral("An empty session returned a guide");
    return false;
  }
  return true;
}

bool runSessionCommandSmoke(QString &error) {
  CommandContext context;
  context.cursor = QPoint(1234, 567);

  // A guide with no position lands on the pointer, which is what a keybind
  // sends.
  const CommandOutcome outcome = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("guide")},
                  {QStringLiteral("orientation"), QStringLiteral("vertical")}},
      context);
  if (!outcome.reply.value(QStringLiteral("ok")).toBool() ||
      !outcome.sessionChanged) {
    error = QStringLiteral("Adding a guide at the pointer failed");
    return false;
  }
  if (outcome.session.guides.size() != 1 ||
      outcome.session.guides.at(0).position != 1234 ||
      outcome.session.guides.at(0).orientation != Qt::Vertical) {
    error = QStringLiteral("A vertical guide did not take the pointer's x");
    return false;
  }

  // A horizontal one takes the other axis.
  const CommandOutcome horizontal = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("guide")},
                  {QStringLiteral("orientation"), QStringLiteral("horizontal")}},
      context);
  if (horizontal.session.guides.at(0).position != 567) {
    error = QStringLiteral("A horizontal guide did not take the pointer's y");
    return false;
  }

  // Dropping the same guide twice must not stack two on one line.
  const CommandOutcome repeated = applySessionCommand(
      outcome.session,
      QJsonObject{{QStringLiteral("command"), QStringLiteral("guide")},
                  {QStringLiteral("orientation"), QStringLiteral("vertical")}},
      context);
  if (repeated.session.guides.size() != 1 || repeated.sessionChanged) {
    error = QStringLiteral("A duplicate guide was added");
    return false;
  }

  // An explicit position wins over the pointer, which is what a script sends.
  const CommandOutcome explicitPosition = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("guide")},
                  {QStringLiteral("orientation"), QStringLiteral("vertical")},
                  {QStringLiteral("position"), 42}},
      context);
  if (explicitPosition.session.guides.at(0).position != 42) {
    error = QStringLiteral("An explicit position was ignored");
    return false;
  }

  // With no pointer and no position there is nowhere to put it, and guessing
  // would drop a guide somewhere the user did not choose.
  CommandContext blind;
  blind.cursorKnown = false;
  const CommandOutcome nowhere = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("guide")},
                  {QStringLiteral("orientation"), QStringLiteral("vertical")}},
      blind);
  if (nowhere.reply.value(QStringLiteral("ok")).toBool() ||
      nowhere.sessionChanged) {
    error = QStringLiteral("A guide was placed with no pointer and no position");
    return false;
  }

  // A bad orientation is refused rather than defaulted.
  const CommandOutcome bogus = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("guide")},
                  {QStringLiteral("orientation"), QStringLiteral("sideways")}},
      context);
  if (bogus.reply.value(QStringLiteral("ok")).toBool()) {
    error = QStringLiteral("An unknown orientation was accepted");
    return false;
  }

  // clear empties everything and says so.
  const CommandOutcome cleared = applySessionCommand(
      outcome.session,
      QJsonObject{{QStringLiteral("command"), QStringLiteral("clear")}}, context);
  if (!cleared.session.isEmpty() || !cleared.sessionChanged) {
    error = QStringLiteral("clear left items behind");
    return false;
  }

  // edit with no argument toggles whatever the current state is.
  CommandContext editingNow;
  editingNow.editing = true;
  const CommandOutcome toggled = applySessionCommand(
      Session{}, QJsonObject{{QStringLiteral("command"), QStringLiteral("edit")}},
      editingNow);
  if (!toggled.editingRequested || toggled.editingValue) {
    error = QStringLiteral("edit did not toggle off while editing");
    return false;
  }

  const CommandOutcome status = applySessionCommand(
      outcome.session,
      QJsonObject{{QStringLiteral("command"), QStringLiteral("status")}}, context);
  if (status.reply.value(QStringLiteral("guides")).toInt() != 1 ||
      status.reply.value(QStringLiteral("empty")).toBool()) {
    error = QStringLiteral("status reported the wrong session");
    return false;
  }

  const CommandOutcome quit = applySessionCommand(
      Session{}, QJsonObject{{QStringLiteral("command"), QStringLiteral("quit")}},
      context);
  if (!quit.quitRequested) {
    error = QStringLiteral("quit did not ask to quit");
    return false;
  }

  const CommandOutcome unknown = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("nonsense")}},
      context);
  if (unknown.reply.value(QStringLiteral("ok")).toBool() ||
      !unknown.reply.value(QStringLiteral("error")).toString().contains(
          QStringLiteral("nonsense"))) {
    error = QStringLiteral("An unknown command was not reported by name");
    return false;
  }
  return true;
}
