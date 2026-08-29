/** @fileoverview Persistent-tool drawing and command checks. */
#include "tools-smoke.hpp"

#include "theme.hpp"
#include "loupe.hpp"
#include "tools.hpp"

#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QDir>
#include <QPainter>
#include <QTemporaryDir>

#include <algorithm>
#include <climits>
#include <cmath>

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

/**
 * Lit pixels in a column between two rows. Frames cover only part of a
 * monitor, so the whole-column test used for guides cannot see them.
 */
int columnLitBetween(const QImage &image, int x, int fromY, int toY) {
  if (x < 0 || x >= image.width())
    return 0;
  int lit = 0;
  for (int y = std::max(0, fromY); y <= std::min(image.height() - 1, toY); ++y) {
    if (image.pixelColor(x, y) != QColor(Qt::black))
      ++lit;
  }
  return lit;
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

bool runFrameSmoke(QString &error) {
  // Thirds must be exactly thirds, and golden must be the section and its
  // mirror — a grid that is merely close is worse than none.
  const QVector<qreal> thirds = gridFractions(FrameGrid::Thirds);
  if (thirds.size() != 2 || std::abs(thirds.at(0) - 1.0 / 3.0) > 0.0001 ||
      std::abs(thirds.at(1) - 2.0 / 3.0) > 0.0001) {
    error = QStringLiteral("Thirds are not at 1/3 and 2/3");
    return false;
  }
  const QVector<qreal> golden = gridFractions(FrameGrid::GoldenRatio);
  if (golden.size() != 2 ||
      std::abs(golden.at(0) + golden.at(1) - 1.0) > 0.0001 ||
      std::abs(golden.at(1) - 0.618034) > 0.0001) {
    error = QStringLiteral("Golden fractions are not the section and mirror");
    return false;
  }
  if (!gridFractions(FrameGrid::None).isEmpty()) {
    error = QStringLiteral("A frame with no grid produced lines");
    return false;
  }

  Session session;
  session.frames = {Frame{QRect(100, 200, 400, 300), FrameGrid::None, {}}};
  const QImage drawn = paintOn(session, kLeftMonitor);
  // The outline sits on the frame's own edges: a solid line down both sides
  // for the frame's full height.
  const int leftEdge = columnLitBetween(drawn, 100, 200, 499);
  const int rightEdge = columnLitBetween(drawn, 499, 200, 499);
  if (leftEdge < 250 || rightEdge < 250) {
    error = QStringLiteral("The frame outline is not on its edges: %1 lit on "
                           "the left, %2 on the right, of 300")
                .arg(leftEdge)
                .arg(rightEdge);
    return false;
  }
  // Just outside the frame there should be nothing.
  if (columnLitBetween(drawn, 90, 200, 499) != 0) {
    error = QStringLiteral("Something was drawn outside the frame");
    return false;
  }

  // A thirds grid puts an interior line a third of the way across.
  Session gridded;
  gridded.frames = {Frame{QRect(100, 200, 300, 300), FrameGrid::Thirds, {}}};
  const QImage withGrid = paintOn(gridded, kLeftMonitor);
  const int gridColumn = columnLitBetween(withGrid, 200, 200, 499);
  if (gridColumn < 100) {
    error = QStringLiteral("A thirds grid drew no line at one third across: "
                           "%1 lit")
                .arg(gridColumn);
    return false;
  }
  // Without a grid the same column holds only where the frame's own top and
  // bottom edges cross it, which is a couple of pixels rather than a line.
  Session plain;
  plain.frames = {Frame{QRect(100, 200, 300, 300), FrameGrid::None, {}}};
  const int plainColumn =
      columnLitBetween(paintOn(plain, kLeftMonitor), 200, 200, 499);
  if (plainColumn > 8) {
    error = QStringLiteral("A frame with no grid drew an interior line: %1 lit")
                .arg(plainColumn);
    return false;
  }

  // A frame on a monitor whose origin is not 0,0 must be shifted into that
  // monitor's own coordinates. Two monitors both starting at x=0 would never
  // show the difference.
  Session onRight;
  onRight.frames = {Frame{QRect(2700, 200, 300, 200), FrameGrid::None, {}}};
  const QImage right = paintOn(onRight, kRightMonitor);
  const int rightLeftEdge = columnLitBetween(right, 140, 200, 399);
  if (rightLeftEdge < 150) {
    error = QStringLiteral("A frame at layout x=2700 was not drawn at local "
                           "x=140 on the right monitor: %1 lit of 200")
                .arg(rightLeftEdge);
    return false;
  }

  // A frame on another monitor must not be drawn here.
  Session elsewhere;
  elsewhere.frames = {Frame{QRect(3000, 200, 400, 300), FrameGrid::None, {}}};
  const QImage blank = paintOn(elsewhere, kLeftMonitor);
  for (int x = 0; x < blank.width(); x += 41) {
    if (columnLitBetween(blank, x, 0, blank.height() - 1) > 0) {
      error = QStringLiteral("A frame on another monitor was drawn at x=%1")
                  .arg(x);
      return false;
    }
  }

  // Corners win over the body, or a frame could be moved but never resized.
  Session hit;
  hit.frames = {Frame{QRect(100, 100, 200, 200), FrameGrid::None, {}}};
  if (frameHitTest(hit, QPoint(200, 200), 6).handle != FrameHandle::Body) {
    error = QStringLiteral("The middle of a frame did not grab its body");
    return false;
  }
  if (frameHitTest(hit, QPoint(100, 100), 6).handle != FrameHandle::TopLeft) {
    error = QStringLiteral("A corner did not grab its handle");
    return false;
  }
  if (frameHitTest(hit, QPoint(900, 900), 6).index != -1) {
    error = QStringLiteral("A point outside every frame grabbed one");
    return false;
  }

  // The frame drawn on top is the one grabbed.
  Session stacked;
  stacked.frames = {Frame{QRect(0, 0, 400, 400), FrameGrid::None, {}},
                    Frame{QRect(100, 100, 100, 100), FrameGrid::None, {}}};
  if (frameHitTest(stacked, QPoint(150, 150), 6).index != 1) {
    error = QStringLiteral("The lower frame was grabbed through the upper one");
    return false;
  }

  // Dragging the body moves it without changing its size.
  const QRect body =
      dragFrame(QRect(100, 100, 200, 150), FrameHandle::Body, QPoint(30, -20));
  if (body != QRect(130, 80, 200, 150)) {
    error = QStringLiteral("Dragging the body gave %1,%2 %3x%4")
                .arg(body.x()).arg(body.y()).arg(body.width()).arg(body.height());
    return false;
  }

  // Dragging a corner past its opposite must pivot the frame to the other
  // side, keeping the size the drag describes. Merely refusing to invert
  // would collapse it to the minimum and lose the drag entirely.
  const QRect crossed = dragFrame(QRect(100, 100, 200, 150),
                                  FrameHandle::BottomRight, QPoint(-400, -400));
  if (!crossed.isValid() || crossed.normalized() != crossed) {
    error = QStringLiteral("The dragged frame is not normalised");
    return false;
  }
  if (crossed.width() < 150 || crossed.height() < 200) {
    error = QStringLiteral("A corner dragged past its opposite collapsed the "
                           "frame to %1x%2 instead of pivoting")
                .arg(crossed.width()).arg(crossed.height());
    return false;
  }

  // A drag that only shrinks must still stop at the minimum rather than
  // vanishing, so the corners stay grabbable.
  const QRect tiny = dragFrame(QRect(100, 100, 200, 150),
                               FrameHandle::BottomRight, QPoint(-195, -145));
  if (tiny.width() < 8 || tiny.height() < 8) {
    error = QStringLiteral("A shrinking drag left a frame of %1x%2")
                .arg(tiny.width()).arg(tiny.height());
    return false;
  }
  return true;
}

bool runRulerSmoke(QString &error) {
  constexpr int kThickness = 26;

  // Ticks step by ten and grow at fifty and a hundred, so the scale can be
  // read without counting.
  if (rulerTickHeight(0, kThickness) != kThickness ||
      rulerTickHeight(100, kThickness) != kThickness) {
    error = QStringLiteral("Hundreds are not full height");
    return false;
  }
  if (rulerTickHeight(50, kThickness) >= kThickness ||
      rulerTickHeight(50, kThickness) <= rulerTickHeight(10, kThickness)) {
    error = QStringLiteral("Fifties are not between tens and hundreds");
    return false;
  }
  if (rulerTickHeight(10, kThickness) <= 0) {
    error = QStringLiteral("Tens have no tick");
    return false;
  }
  for (const int between : {1, 7, 13, 49, 99}) {
    if (rulerTickHeight(between, kThickness) != 0) {
      error = QStringLiteral("Offset %1 drew a tick").arg(between);
      return false;
    }
  }
  if (!rulerTickLabelled(200) || rulerTickLabelled(50) ||
      rulerTickLabelled(10)) {
    error = QStringLiteral("Only hundreds should be labelled");
    return false;
  }

  // A ruler is drawn where it was put, in the coordinates of the monitor it
  // lands on rather than the layout's.
  Session session;
  session.rulers = {Ruler{QPoint(2700, 300), 400, Qt::Horizontal}};
  const QImage right = paintOn(session, kRightMonitor);
  const int inside = columnLitBetween(right, 200, 300, 300 + kThickness - 1);
  if (inside <= 0) {
    error = QStringLiteral("A ruler at layout x=2700 was not drawn on the "
                           "right monitor");
    return false;
  }
  // Past its end there should be nothing: 2700+400 is local 540.
  if (columnLitBetween(right, 600, 300, 300 + kThickness - 1) != 0) {
    error = QStringLiteral("The ruler was drawn past its length");
    return false;
  }
  if (columnLitBetween(paintOn(session, kLeftMonitor), 200, 300,
                       300 + kThickness - 1) != 0) {
    error = QStringLiteral("A ruler on the right monitor was drawn on the left");
    return false;
  }
  return true;
}

bool runOverlayImageSmoke(QString &error) {
  // Scale multiplies the image's own size; position is its top-left.
  const MockupOverlay placed{QStringLiteral("/tmp/x.png"), QPoint(100, 50), 0.5,
                             2.0, true};
  const QRect doubled = mockupRect(placed, QSize(200, 100));
  if (doubled != QRect(100, 50, 400, 200)) {
    error = QStringLiteral("A 2x mockup landed at %1,%2 %3x%4")
                .arg(doubled.x()).arg(doubled.y())
                .arg(doubled.width()).arg(doubled.height());
    return false;
  }
  // Even a tiny scale must leave something on screen to grab.
  MockupOverlay minute = placed;
  minute.scale = 0.0001;
  if (mockupRect(minute, QSize(200, 100)).width() < 1) {
    error = QStringLiteral("A tiny scale left nothing to see");
    return false;
  }
  if (!mockupRect(placed, QSize()).isEmpty()) {
    error = QStringLiteral("An empty image produced a rect");
    return false;
  }

  // Write a real image and check it actually reaches the surface.
  const QTemporaryDir directory;
  if (!directory.isValid()) {
    error = QStringLiteral("Could not create a temporary image directory");
    return false;
  }
  const QString path =
      QDir(directory.path()).filePath(QStringLiteral("mockup.png"));
  QImage source(80, 60, QImage::Format_RGB32);
  source.fill(QColor(0xff, 0xff, 0xff));
  if (!source.save(path, "PNG")) {
    error = QStringLiteral("Could not write a test mockup");
    return false;
  }

  Session session;
  session.mockup = MockupOverlay{path, QPoint(200, 300), 1.0, 1.0, true};
  const QImage drawn = paintOn(session, kLeftMonitor);
  if (drawn.pixelColor(240, 330) == QColor(Qt::black)) {
    error = QStringLiteral("The mockup was not drawn where it was placed");
    return false;
  }
  if (drawn.pixelColor(100, 100) != QColor(Qt::black)) {
    error = QStringLiteral("The mockup was drawn outside its own rect");
    return false;
  }

  // Hidden means hidden, even with a path still set.
  Session hidden = session;
  hidden.mockup.visible = false;
  if (paintOn(hidden, kLeftMonitor).pixelColor(240, 330) != QColor(Qt::black)) {
    error = QStringLiteral("A hidden mockup was still drawn");
    return false;
  }

  // Opacity has to reach the paint: a half-opaque white on black must land
  // grey rather than white.
  Session faint = session;
  faint.mockup.opacity = 0.5;
  const int lit = paintOn(faint, kLeftMonitor).pixelColor(240, 330).red();
  const int solid = drawn.pixelColor(240, 330).red();
  if (lit >= solid || lit < 40) {
    error = QStringLiteral("Opacity did not reach the paint: %1 against %2")
                .arg(lit).arg(solid);
    return false;
  }

  CommandContext context;
  context.cursor = QPoint(400, 500);

  // Showing an image with no path is refused rather than leaving an empty
  // overlay marked visible.
  const CommandOutcome pathless = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("overlay")},
                  {QStringLiteral("action"), QStringLiteral("show")}},
      context);
  if (pathless.reply.value(QStringLiteral("ok")).toBool()) {
    error = QStringLiteral("An overlay with no path was accepted");
    return false;
  }

  const CommandOutcome shown = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("overlay")},
                  {QStringLiteral("action"), QStringLiteral("show")},
                  {QStringLiteral("path"), path}},
      context);
  if (!shown.session.mockup.visible ||
      shown.session.mockup.at != context.cursor) {
    error = QStringLiteral("Showing a mockup did not place it at the pointer");
    return false;
  }

  // Nudging moves it by a delta, which is what an arrow-key bind sends.
  const CommandOutcome nudged = applySessionCommand(
      shown.session,
      QJsonObject{{QStringLiteral("command"), QStringLiteral("overlay")},
                  {QStringLiteral("action"), QStringLiteral("nudge")},
                  {QStringLiteral("dx"), -3}, {QStringLiteral("dy"), 5}},
      context);
  if (nudged.session.mockup.at != context.cursor + QPoint(-3, 5)) {
    error = QStringLiteral("Nudging moved the mockup to %1,%2")
                .arg(nudged.session.mockup.at.x())
                .arg(nudged.session.mockup.at.y());
    return false;
  }

  // Opacity is clamped; scale at or below zero is refused outright.
  const CommandOutcome loud = applySessionCommand(
      shown.session,
      QJsonObject{{QStringLiteral("command"), QStringLiteral("overlay")},
                  {QStringLiteral("action"), QStringLiteral("opacity")},
                  {QStringLiteral("value"), 4.0}},
      context);
  if (loud.session.mockup.opacity > 1.0) {
    error = QStringLiteral("Opacity was not clamped: %1")
                .arg(loud.session.mockup.opacity);
    return false;
  }
  const CommandOutcome collapsed = applySessionCommand(
      shown.session,
      QJsonObject{{QStringLiteral("command"), QStringLiteral("overlay")},
                  {QStringLiteral("action"), QStringLiteral("scale")},
                  {QStringLiteral("value"), 0.0}},
      context);
  if (collapsed.reply.value(QStringLiteral("ok")).toBool()) {
    error = QStringLiteral("A zero scale was accepted");
    return false;
  }

  const CommandOutcome hiddenAgain = applySessionCommand(
      shown.session,
      QJsonObject{{QStringLiteral("command"), QStringLiteral("overlay")},
                  {QStringLiteral("action"), QStringLiteral("hide")}},
      context);
  if (hiddenAgain.session.mockup.visible) {
    error = QStringLiteral("hide left the mockup visible");
    return false;
  }
  return true;
}

bool runScreenTemplateSmoke(QString &error) {
  const QVector<ScreenTemplate> templates = screenTemplates();
  if (templates.size() < 8) {
    error = QStringLiteral("Only %1 screen templates offered")
                .arg(templates.size());
    return false;
  }
  for (const ScreenTemplate &candidate : templates) {
    if (candidate.name.isEmpty() || candidate.size.width() <= 0 ||
        candidate.size.height() <= 0) {
      error = QStringLiteral("Template \"%1\" has no usable size")
                  .arg(candidate.name);
      return false;
    }
    // These are logical points, not device pixels. A phone listed at its
    // physical resolution would outline something no layout ever sees.
    if (candidate.size.width() > 4000) {
      error = QStringLiteral("Template \"%1\" is %2 wide, which looks like "
                             "device pixels rather than points")
                  .arg(candidate.name)
                  .arg(candidate.size.width());
      return false;
    }
  }

  // Names resolve regardless of case, and an unknown one resolves to nothing.
  if (screenTemplateFor(QStringLiteral("IPHONE")).size !=
      screenTemplateFor(QStringLiteral("iphone")).size) {
    error = QStringLiteral("Template lookup is case sensitive");
    return false;
  }
  if (!screenTemplateFor(QStringLiteral("nokia-3310")).name.isEmpty()) {
    error = QStringLiteral("An unknown template resolved to something");
    return false;
  }

  // The outline is drawn at the size it names.
  Session session;
  session.screens = {ScreenOutline{QStringLiteral("laptop"), QSize(1280, 800),
                                   QPoint(100, 100)}};
  const QImage drawn = paintOn(session, kLeftMonitor);
  if (columnLitBetween(drawn, 100, 100, 899) < 700) {
    error = QStringLiteral("The screen outline's left edge is missing");
    return false;
  }
  if (columnLitBetween(drawn, 1379, 100, 899) < 700) {
    error = QStringLiteral("The screen outline is not 1280 wide");
    return false;
  }

  // And on a monitor whose origin is not 0,0, which is the only way to catch
  // a missing layout-to-local conversion.
  Session onRight;
  onRight.screens = {ScreenOutline{QStringLiteral("laptop"), QSize(400, 300),
                                   QPoint(2700, 200)}};
  const QImage right = paintOn(onRight, kRightMonitor);
  if (columnLitBetween(right, 140, 200, 499) < 250) {
    error = QStringLiteral("A screen outline at layout x=2700 was not drawn at "
                           "local x=140 on the right monitor");
    return false;
  }

  CommandContext context;
  context.cursor = QPoint(1000, 800);
  const CommandOutcome added = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("screen")},
                  {QStringLiteral("name"), QStringLiteral("iphone")}},
      context);
  if (!added.reply.value(QStringLiteral("ok")).toBool() ||
      added.session.screens.size() != 1) {
    error = QStringLiteral("Adding a screen outline failed");
    return false;
  }
  const QRect placed(added.session.screens.at(0).at,
                     added.session.screens.at(0).size);
  const QPoint offset = placed.center() - context.cursor;
  if (std::abs(offset.x()) > 1 || std::abs(offset.y()) > 1) {
    error = QStringLiteral("A screen outline sits %1,%2 from the pointer")
                .arg(offset.x())
                .arg(offset.y());
    return false;
  }

  // Listing reports every template rather than adding anything.
  const CommandOutcome listed = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("screen")},
                  {QStringLiteral("name"), QStringLiteral("list")}},
      context);
  if (listed.sessionChanged ||
      listed.reply.value(QStringLiteral("templates")).toArray().size() !=
          templates.size()) {
    error = QStringLiteral("Listing templates did not report them all");
    return false;
  }

  const CommandOutcome unknown = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("screen")},
                  {QStringLiteral("name"), QStringLiteral("nokia-3310")}},
      context);
  if (unknown.reply.value(QStringLiteral("ok")).toBool()) {
    error = QStringLiteral("An unknown screen name was accepted");
    return false;
  }
  return true;
}

bool runControlPanelSmoke(QString &error) {
  QVector<PanelButton> buttons = panelButtons();
  if (buttons.size() < 6) {
    error = QStringLiteral("The panel offers only %1 buttons")
                .arg(buttons.size());
    return false;
  }

  // Every button must name a command the session actually understands, or the
  // panel would be a row of things that quietly do nothing.
  CommandContext context;
  context.cursor = QPoint(500, 500);
  for (const PanelButton &button : buttons) {
    if (button.label.isEmpty()) {
      error = QStringLiteral("A panel button has no label");
      return false;
    }
    if (button.command.endsWith(QStringLiteral("-menu")))
      continue;
    QJsonObject command{{QStringLiteral("command"), button.command}};
    if (!button.argument.isEmpty()) {
      command[QStringLiteral("orientation")] = button.argument;
      command[QStringLiteral("name")] = button.argument;
    }
    const CommandOutcome outcome =
        applySessionCommand(Session{}, command, context);
    if (!outcome.reply.value(QStringLiteral("ok")).toBool()) {
      error = QStringLiteral("Panel button \"%1\" sends a command the session "
                             "rejects: %2")
                  .arg(button.label,
                       outcome.reply.value(QStringLiteral("error")).toString());
      return false;
    }
  }

  const QSizeF size = layoutPanel(buttons);
  if (size.width() <= 0 || size.height() <= 0) {
    error = QStringLiteral("The panel laid out to nothing");
    return false;
  }

  // Buttons must sit below the title bar, inside the panel, and not overlap —
  // an overlap would make one of them unclickable.
  for (int i = 0; i < buttons.size(); ++i) {
    const QRectF rect = buttons.at(i).rect;
    if (rect.top() < kPanelTitleHeight) {
      error = QStringLiteral("Button %1 overlaps the title bar").arg(i);
      return false;
    }
    if (rect.right() > size.width() || rect.bottom() > size.height()) {
      error = QStringLiteral("Button %1 falls outside the panel").arg(i);
      return false;
    }
    for (int j = i + 1; j < buttons.size(); ++j) {
      if (rect.intersects(buttons.at(j).rect)) {
        error = QStringLiteral("Buttons %1 and %2 overlap").arg(i).arg(j);
        return false;
      }
    }
  }

  // Hit-testing finds each button by its own middle, and nothing in the title
  // bar, which is reserved for dragging the panel.
  for (int i = 0; i < buttons.size(); ++i) {
    if (panelButtonAt(buttons, buttons.at(i).rect.center()) != i) {
      error = QStringLiteral("Button %1 was not found at its own centre").arg(i);
      return false;
    }
  }
  if (panelButtonAt(buttons, QPointF(kPanelWidth / 2, kPanelTitleHeight / 2)) !=
      -1) {
    error = QStringLiteral("The title bar reported a button, so the panel "
                           "could not be dragged");
    return false;
  }
  if (panelButtonAt(buttons, QPointF(-10, -10)) != -1) {
    error = QStringLiteral("A point outside the panel found a button");
    return false;
  }

  // The screen list is reachable and offers a way back.
  QVector<PanelButton> screens = screenPanelButtons();
  if (screens.size() != screenTemplates().size() + 1) {
    error = QStringLiteral("The screen list has %1 entries for %2 templates")
                .arg(screens.size())
                .arg(screenTemplates().size());
    return false;
  }
  if (screens.last().command != QStringLiteral("tools-menu")) {
    error = QStringLiteral("The screen list has no way back");
    return false;
  }
  layoutPanel(screens);
  if (panelButtonAt(screens, screens.at(0).rect.center()) != 0) {
    error = QStringLiteral("The screen list does not hit-test");
    return false;
  }

  // Repeated additions must not land on top of one another: two clicks that
  // produce one visible item read as a broken button.
  if (cascadeOffset(0) != QPoint(0, 0)) {
    error = QStringLiteral("The first item was offset from where it belongs");
    return false;
  }
  if (cascadeOffset(1) == cascadeOffset(0) ||
      cascadeOffset(2) == cascadeOffset(1)) {
    error = QStringLiteral("Successive items were not cascaded");
    return false;
  }
  // The cascade has to wrap, or a long session walks items off the screen.
  int furthest = 0;
  for (int i = 0; i < 200; ++i)
    furthest = std::max(furthest, cascadeOffset(i).x());
  if (furthest > 400) {
    error = QStringLiteral("The cascade reaches %1px and never wraps")
                .arg(furthest);
    return false;
  }
  if (cascadeOffset(-5) != QPoint(0, 0)) {
    error = QStringLiteral("A negative count produced an offset");
    return false;
  }

  // Every list the panel can show must lay out and hit-test, and offer a way
  // back, or a button would strand whoever pressed it.
  for (QVector<PanelButton> menu : {screenPanelButtons(), gridPanelButtons()}) {
    if (menu.isEmpty() || menu.last().command != QStringLiteral("tools-menu")) {
      error = QStringLiteral("A panel list has no way back");
      return false;
    }
    layoutPanel(menu);
    if (panelButtonAt(menu, menu.at(0).rect.center()) != 0) {
      error = QStringLiteral("A panel list does not hit-test");
      return false;
    }
  }

  bool opensScreens = false;
  for (const PanelButton &button : panelButtons()) {
    if (button.command == QStringLiteral("screens-menu"))
      opensScreens = true;
  }
  if (!opensScreens) {
    error = QStringLiteral("Nothing on the panel opens the screen list");
    return false;
  }
  return true;
}

bool runGuideGridSmoke(QString &error) {
  GuideGrid grid;
  grid.start = 0;
  grid.length = 2560;
  grid.columns = 12;
  grid.gutter = 24;
  grid.margin = 40;

  const QVector<Guide> guides = guidesForGrid(grid);
  // Two guides per column: its leading and trailing edge. One per column
  // would show where columns start but never how wide the gutter is.
  if (guides.size() != 24) {
    error = QStringLiteral("A 12 column grid produced %1 guides, expected 24")
                .arg(guides.size());
    return false;
  }

  QVector<int> positions;
  for (const Guide &guide : guides) {
    if (guide.orientation != Qt::Vertical) {
      error = QStringLiteral("A vertical grid produced a horizontal guide");
      return false;
    }
    positions.append(guide.position);
  }
  std::sort(positions.begin(), positions.end());

  // The grid must sit inside its margins, to the pixel.
  if (positions.first() != 40 || positions.last() != 2520) {
    error = QStringLiteral("The grid spans %1 to %2, expected 40 to 2520")
                .arg(positions.first())
                .arg(positions.last());
    return false;
  }

  // Every gutter is the one that was asked for. A grid that is a pixel out is
  // worse than no grid, and rounding is where that happens.
  for (int i = 1; i + 1 < positions.size(); i += 2) {
    const int gutter = positions.at(i + 1) - positions.at(i);
    if (gutter != grid.gutter) {
      error = QStringLiteral("Gutter %1 is %2px, expected %3")
                  .arg(i / 2 + 1)
                  .arg(gutter)
                  .arg(grid.gutter);
      return false;
    }
  }

  // Columns divide an uneven remainder, so they may differ by a pixel — but
  // never by more, which is what an accumulating rounding error looks like.
  int narrowest = INT_MAX;
  int widest = 0;
  for (int i = 0; i + 1 < positions.size(); i += 2) {
    const int width = positions.at(i + 1) - positions.at(i);
    narrowest = std::min(narrowest, width);
    widest = std::max(widest, width);
  }
  if (widest - narrowest > 1) {
    error = QStringLiteral("Columns range from %1 to %2px wide")
                .arg(narrowest)
                .arg(widest);
    return false;
  }

  // A horizontal grid lays guides on the other axis.
  GuideGrid rows = grid;
  rows.orientation = Qt::Horizontal;
  rows.columns = 3;
  const QVector<Guide> rowGuides = guidesForGrid(rows);
  if (rowGuides.isEmpty() ||
      rowGuides.at(0).orientation != Qt::Horizontal) {
    error = QStringLiteral("A horizontal grid did not lay horizontal guides");
    return false;
  }

  // Asking for the impossible must produce nothing rather than a tangle:
  // gutters wider than the space they divide, or no columns at all.
  GuideGrid tooTight = grid;
  tooTight.gutter = 500;
  if (!guidesForGrid(tooTight).isEmpty()) {
    error = QStringLiteral("Gutters wider than the span produced a grid");
    return false;
  }
  GuideGrid none = grid;
  none.columns = 0;
  if (!guidesForGrid(none).isEmpty()) {
    error = QStringLiteral("A grid with no columns produced guides");
    return false;
  }
  GuideGrid swallowed = grid;
  swallowed.margin = 2000;
  if (!guidesForGrid(swallowed).isEmpty()) {
    error = QStringLiteral("Margins larger than the span produced a grid");
    return false;
  }

  // A second grid replaces the first on its own axis, but leaves the other
  // axis alone: two grids stacked would be an unreadable thicket.
  CommandContext context;
  context.monitorArea = QRect(0, 0, 2560, 1440);
  Session existing;
  existing.guides = {Guide{700, Qt::Horizontal}};
  const CommandOutcome first = applySessionCommand(
      existing, QJsonObject{{QStringLiteral("command"), QStringLiteral("grid")},
                            {QStringLiteral("columns"), 4}},
      context);
  const CommandOutcome second = applySessionCommand(
      first.session,
      QJsonObject{{QStringLiteral("command"), QStringLiteral("grid")},
                  {QStringLiteral("columns"), 6}},
      context);
  int verticals = 0;
  int horizontals = 0;
  for (const Guide &guide : second.session.guides) {
    if (guide.orientation == Qt::Vertical)
      ++verticals;
    else
      ++horizontals;
  }
  if (verticals != 12) {
    error = QStringLiteral("A second grid left %1 vertical guides, expected "
                           "just its own 12")
                .arg(verticals);
    return false;
  }
  if (horizontals != 1) {
    error = QStringLiteral("A vertical grid disturbed the horizontal guides");
    return false;
  }
  return true;
}

bool runToolOptionsSmoke(QString &error) {
  // A locked frame keeps its shape however a corner is dragged.
  const QRect wide(100, 100, 320, 180);   // 16:9
  const qreal aspect = 16.0 / 9.0;
  for (const FrameHandle handle :
       {FrameHandle::TopLeft, FrameHandle::TopRight, FrameHandle::BottomLeft,
        FrameHandle::BottomRight}) {
    const QRect dragged = dragFrame(wide, handle, QPoint(160, 10), aspect);
    const qreal got = static_cast<qreal>(dragged.width()) / dragged.height();
    if (std::abs(got - aspect) > 0.05) {
      error = QStringLiteral("A locked frame came out %1x%2 (%3), expected 16:9")
                  .arg(dragged.width())
                  .arg(dragged.height())
                  .arg(got);
      return false;
    }
  }
  // Without a lock the drag is free, or the option would mean nothing.
  const QRect free = dragFrame(wide, FrameHandle::BottomRight, QPoint(160, 10));
  if (std::abs(static_cast<qreal>(free.width()) / free.height() - aspect) < 0.05) {
    error = QStringLiteral("An unlocked frame held its aspect anyway");
    return false;
  }

  // A confined guide draws on its own monitor and nowhere else; an unconfined
  // one draws everywhere, which is the default.
  const Guide confined{300, Qt::Vertical, QStringLiteral("DP-1")};
  const Guide roaming{300, Qt::Vertical, {}};
  if (!guideOnMonitor(confined, QStringLiteral("DP-1")) ||
      guideOnMonitor(confined, QStringLiteral("DP-2"))) {
    error = QStringLiteral("A confined guide is on the wrong monitors");
    return false;
  }
  if (!guideOnMonitor(roaming, QStringLiteral("DP-1")) ||
      !guideOnMonitor(roaming, QStringLiteral("DP-2"))) {
    error = QStringLiteral("An unconfined guide did not span the layout");
    return false;
  }

  Session confinedSession;
  confinedSession.guides = {Guide{300, Qt::Vertical, QStringLiteral("OTHER")}};
  QImage image(kLeftMonitor.size(), QImage::Format_RGB32);
  image.fill(Qt::black);
  {
    QPainter painter(&image);
    paintSession(painter, confinedSession, kLeftMonitor, -1,
                 QStringLiteral("THIS"));
  }
  if (columnDrawn(image, 300)) {
    error = QStringLiteral("A guide confined to another monitor was drawn here");
    return false;
  }

  // Loupe magnification cycles through every step and returns.
  const QVector<int> zooms = loupeZoomSteps();
  if (zooms.size() < 3) {
    error = QStringLiteral("Only %1 magnifications offered").arg(zooms.size());
    return false;
  }
  int zoom = zooms.first();
  QVector<int> seen;
  for (int i = 0; i < zooms.size(); ++i) {
    zoom = nextLoupeZoom(zoom);
    seen.append(zoom);
  }
  if (zoom != zooms.first()) {
    error = QStringLiteral("Cycling magnification ended at %1, not back at %2")
                .arg(zoom)
                .arg(zooms.first());
    return false;
  }
  for (const int step : zooms) {
    if (!seen.contains(step)) {
      error = QStringLiteral("Cycling skipped magnification %1").arg(step);
      return false;
    }
  }
  // An unknown magnification must land somewhere sensible rather than stick.
  if (!zooms.contains(nextLoupeZoom(999))) {
    error = QStringLiteral("An unknown magnification did not recover");
    return false;
  }

  // A turned ruler paints somewhere a square one would not.
  Session straight;
  straight.rulers = {Ruler{QPoint(200, 200), 400, Qt::Horizontal, 0.0}};
  Session turned = straight;
  turned.rulers[0].angle = 45.0;
  const auto render = [](const Session &session) {
    QImage out(kLeftMonitor.size(), QImage::Format_RGB32);
    out.fill(Qt::black);
    QPainter painter(&out);
    paintSession(painter, session, kLeftMonitor);
    painter.end();
    return out;
  };
  if (render(straight) == render(turned)) {
    error = QStringLiteral("Turning a ruler changed nothing on screen");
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

  // A frame with no size lands centred on the pointer.
  const CommandOutcome framed = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("frame")},
                  {QStringLiteral("grid"), QStringLiteral("thirds")}},
      context);
  if (!framed.reply.value(QStringLiteral("ok")).toBool() ||
      framed.session.frames.size() != 1) {
    error = QStringLiteral("Adding a frame failed");
    return false;
  }
  if (framed.session.frames.at(0).grid != FrameGrid::Thirds) {
    error = QStringLiteral("The requested grid was not applied");
    return false;
  }
  // QRect counts inclusive pixels, so an even-sided rect has no exact middle
  // and center() lands a pixel short. Within one pixel is centred.
  const QPoint offset =
      framed.session.frames.at(0).rect.center() - context.cursor;
  if (std::abs(offset.x()) > 1 || std::abs(offset.y()) > 1) {
    error = QStringLiteral("A new frame sits %1,%2 from the pointer")
                .arg(offset.x())
                .arg(offset.y());
    return false;
  }

  // A named grid that means nothing is refused rather than quietly ignored.
  const CommandOutcome badGrid = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("frame")},
                  {QStringLiteral("grid"), QStringLiteral("plaid")}},
      context);
  if (badGrid.reply.value(QStringLiteral("ok")).toBool()) {
    error = QStringLiteral("An unknown grid name was accepted");
    return false;
  }

  // An explicit but empty rect is refused; it would draw nothing.
  const CommandOutcome flat = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("frame")},
                  {QStringLiteral("x"), 0}, {QStringLiteral("y"), 0},
                  {QStringLiteral("width"), 0}, {QStringLiteral("height"), 10}},
      context);
  if (flat.reply.value(QStringLiteral("ok")).toBool()) {
    error = QStringLiteral("A zero-width frame was accepted");
    return false;
  }

  // A ruler takes the pointer when given no position, and refuses a length
  // that would draw nothing.
  const CommandOutcome ruled = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("ruler")},
                  {QStringLiteral("orientation"), QStringLiteral("horizontal")}},
      context);
  if (!ruled.reply.value(QStringLiteral("ok")).toBool() ||
      ruled.session.rulers.size() != 1 ||
      ruled.session.rulers.at(0).at != context.cursor) {
    error = QStringLiteral("A ruler was not placed at the pointer");
    return false;
  }
  const CommandOutcome flatRuler = applySessionCommand(
      Session{},
      QJsonObject{{QStringLiteral("command"), QStringLiteral("ruler")},
                  {QStringLiteral("orientation"), QStringLiteral("horizontal")},
                  {QStringLiteral("x"), 0}, {QStringLiteral("y"), 0},
                  {QStringLiteral("length"), 0}},
      context);
  if (flatRuler.reply.value(QStringLiteral("ok")).toBool()) {
    error = QStringLiteral("A zero-length ruler was accepted");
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
