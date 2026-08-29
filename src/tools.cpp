/** @fileoverview Session drawing and command handling, window-free. */
#include "tools.hpp"

#include "theme.hpp"

#include <QJsonArray>
#include <QPainter>

#include <cmath>

int guideNear(const Session &session, const QPoint &layoutPoint, int radius) {
  int best = -1;
  int bestDistance = radius + 1;
  for (int i = 0; i < session.guides.size(); ++i) {
    const Guide &guide = session.guides.at(i);
    const int distance =
        guide.orientation == Qt::Vertical
            ? std::abs(layoutPoint.x() - guide.position)
            : std::abs(layoutPoint.y() - guide.position);
    if (distance < bestDistance) {
      bestDistance = distance;
      best = i;
    }
  }
  return best;
}


QVector<qreal> gridFractions(FrameGrid grid) {
  switch (grid) {
  case FrameGrid::Thirds:
    return {1.0 / 3.0, 2.0 / 3.0};
  case FrameGrid::GoldenRatio:
    // The golden section and its mirror, so the frame reads the same either
    // way up.
    return {0.381966, 0.618034};
  case FrameGrid::None:
    break;
  }
  return {};
}

FrameHit frameHitTest(const Session &session, const QPoint &layoutPoint,
                      int handleRadius) {
  // Later frames are drawn on top, so they are tested first.
  for (int i = static_cast<int>(session.frames.size()) - 1; i >= 0; --i) {
    const QRect &rect = session.frames.at(i).rect;
    const QVector<QPair<QPoint, FrameHandle>> corners = {
        {rect.topLeft(), FrameHandle::TopLeft},
        {rect.topRight(), FrameHandle::TopRight},
        {rect.bottomLeft(), FrameHandle::BottomLeft},
        {rect.bottomRight(), FrameHandle::BottomRight}};
    for (const auto &[corner, handle] : corners) {
      if ((layoutPoint - corner).manhattanLength() <= handleRadius * 2)
        return {i, handle};
    }
    if (rect.contains(layoutPoint))
      return {i, FrameHandle::Body};
  }
  return {};
}

QRect dragFrame(const QRect &frame, FrameHandle handle, const QPoint &delta,
                qreal aspect) {
  // Small enough to be fiddly, large enough to still have grabbable corners.
  constexpr int kMinimumSide = 16;
  QRect moved = frame;
  switch (handle) {
  case FrameHandle::Body:
    moved.translate(delta);
    return moved;
  case FrameHandle::TopLeft:
    moved.setTopLeft(frame.topLeft() + delta);
    break;
  case FrameHandle::TopRight:
    moved.setTopRight(frame.topRight() + delta);
    break;
  case FrameHandle::BottomLeft:
    moved.setBottomLeft(frame.bottomLeft() + delta);
    break;
  case FrameHandle::BottomRight:
    moved.setBottomRight(frame.bottomRight() + delta);
    break;
  case FrameHandle::None:
    return frame;
  }
  // A drag past the opposite edge would otherwise invert the rect, which then
  // fails every contains() test and can never be grabbed again.
  moved = moved.normalized();

  if (aspect > 0.0) {
    // The width the drag asked for is kept and the height follows, since the
    // pointer moves further horizontally on most screens. The corner being
    // dragged stays put; its opposite is what moves.
    const int height = qMax(1, qRound(moved.width() / aspect));
    const bool anchorTop = handle == FrameHandle::BottomLeft ||
                           handle == FrameHandle::BottomRight;
    if (anchorTop)
      moved.setHeight(height);
    else
      moved.setTop(moved.bottom() - height + 1);
  }
  if (moved.width() < kMinimumSide)
    moved.setWidth(kMinimumSide);
  if (moved.height() < kMinimumSide)
    moved.setHeight(kMinimumSide);
  return moved;
}

QVector<PaletteRow> paletteRows() {
  return {{QStringLiteral("V  H"), QStringLiteral("guide, vertical or horizontal")},
          {QStringLiteral("F"), QStringLiteral("frame at the pointer")},
          {QStringLiteral("G"), QStringLiteral("cycle the grid on a frame")},
          {QStringLiteral("R"), QStringLiteral("ruler from the pointer")},
          {QStringLiteral("S"), QStringLiteral("screen size…")},
          {QStringLiteral("drag"), QStringLiteral("move or resize")},
          {QStringLiteral("Del"), QStringLiteral("remove what is under the pointer")},
          {QStringLiteral("C"), QStringLiteral("clear everything")},
          {QStringLiteral("Esc"), QStringLiteral("done — the tools stay up")}};
}

QVector<PanelButton> panelButtons() {
  return {{QStringLiteral("Vertical guide"), QStringLiteral("guide"),
           QStringLiteral("vertical"), {}},
          {QStringLiteral("Horizontal guide"), QStringLiteral("guide"),
           QStringLiteral("horizontal"), {}},
          {QStringLiteral("Frame"), QStringLiteral("frame"), {}, {}},
          {QStringLiteral("Ruler"), QStringLiteral("ruler"),
           QStringLiteral("horizontal"), {}},
          {QStringLiteral("Column grid…"), QStringLiteral("grids-menu"), {}, {}},
          {QStringLiteral("Screen size…"), QStringLiteral("screens-menu"), {}, {}},
          {QStringLiteral("Move things"), QStringLiteral("edit"), {}, {}},
          {QStringLiteral("Clear all"), QStringLiteral("clear"), {}, {}},
          {QStringLiteral("Close"), QStringLiteral("quit"), {}, {}}};
}

QVector<PanelButton> gridPanelButtons() {
  QVector<PanelButton> buttons;
  // The counts layouts are actually built on. A free number belongs on the
  // command line, not on eight more buttons.
  for (const int columns : {4, 6, 8, 12, 16}) {
    buttons.append({QStringLiteral("%1 columns").arg(columns),
                    QStringLiteral("grid"), QString::number(columns), {}});
  }
  buttons.append({QStringLiteral("Back"), QStringLiteral("tools-menu"), {}, {}});
  return buttons;
}

QVector<PanelButton> screenPanelButtons() {
  QVector<PanelButton> buttons;
  for (const ScreenTemplate &candidate : screenTemplates()) {
    buttons.append({QStringLiteral("%1  %2×%3")
                        .arg(candidate.name)
                        .arg(candidate.size.width())
                        .arg(candidate.size.height()),
                    QStringLiteral("screen"), candidate.name, {}});
  }
  buttons.append({QStringLiteral("Back"), QStringLiteral("tools-menu"), {}, {}});
  return buttons;
}

QSizeF layoutPanel(QVector<PanelButton> &buttons, qreal width) {
  constexpr qreal kRowHeight = 25.0;
  constexpr qreal kPadding = 6.0;
  qreal y = kPanelTitleHeight + kPadding;
  for (PanelButton &button : buttons) {
    button.rect = QRectF(kPadding, y, width - kPadding * 2, kRowHeight);
    y += kRowHeight + 2.0;
  }
  return {width, y + kPadding - 2.0};
}

QPoint cascadeOffset(int existingCount) {
  // Steps of 24px, wrapping after eight so a long session does not walk items
  // off the screen entirely.
  constexpr int kStep = 24;
  constexpr int kWrap = 8;
  const int step = qMax(0, existingCount) % kWrap;
  return {step * kStep, step * kStep};
}

int panelButtonAt(const QVector<PanelButton> &buttons, const QPointF &local) {
  for (int i = 0; i < buttons.size(); ++i) {
    if (buttons.at(i).rect.contains(local))
      return i;
  }
  return -1;
}

bool guideOnMonitor(const Guide &guide, const QString &monitor) {
  // An unconfined guide belongs everywhere, which is the default and what
  // makes a guide useful across a multi-head layout.
  return guide.monitor.isEmpty() || guide.monitor == monitor;
}

QVector<Guide> guidesForGrid(const GuideGrid &grid) {
  if (grid.columns <= 0 || grid.length <= 0)
    return {};

  const int usable = grid.length - grid.margin * 2;
  if (usable <= 0)
    return {};
  // n columns have n-1 gutters between them; the leftover divides evenly.
  const int gutters = (grid.columns - 1) * grid.gutter;
  if (gutters >= usable)
    return {};
  const qreal columnWidth =
      static_cast<qreal>(usable - gutters) / grid.columns;

  QVector<Guide> guides;
  const qreal origin = grid.start + grid.margin;
  for (int column = 0; column < grid.columns; ++column) {
    const qreal leading = origin + column * (columnWidth + grid.gutter);
    const qreal trailing = leading + columnWidth;
    guides.append(Guide{qRound(leading), grid.orientation});
    guides.append(Guide{qRound(trailing), grid.orientation});
  }
  return guides;
}

QVector<ScreenTemplate> screenTemplates() {
  // Logical points, which is the space a responsive layout is written in. A
  // phone's physical pixel count would be two or three times these and would
  // outline something no CSS ever sees.
  return {{QStringLiteral("iphone-se"), {375, 667}},
          {QStringLiteral("iphone"), {393, 852}},
          {QStringLiteral("iphone-max"), {430, 932}},
          {QStringLiteral("android"), {412, 915}},
          {QStringLiteral("ipad-mini"), {744, 1133}},
          {QStringLiteral("ipad"), {820, 1180}},
          {QStringLiteral("ipad-pro"), {1024, 1366}},
          {QStringLiteral("laptop"), {1280, 800}},
          {QStringLiteral("laptop-large"), {1440, 900}},
          {QStringLiteral("desktop"), {1920, 1080}},
          {QStringLiteral("desktop-wide"), {2560, 1440}},
          {QStringLiteral("tv"), {3840, 2160}}};
}

ScreenTemplate screenTemplateFor(const QString &name) {
  for (const ScreenTemplate &candidate : screenTemplates()) {
    if (candidate.name.compare(name, Qt::CaseInsensitive) == 0)
      return candidate;
  }
  return {};
}

QRect mockupRect(const MockupOverlay &mockup, const QSize &imageSize) {
  if (imageSize.isEmpty())
    return {};
  const qreal scale = mockup.scale > 0.0 ? mockup.scale : 1.0;
  return {mockup.at,
          QSize(qMax(1, qRound(imageSize.width() * scale)),
                qMax(1, qRound(imageSize.height() * scale)))};
}

int rulerTickHeight(int offset, int barThickness) {
  if (offset % 100 == 0)
    return barThickness;
  if (offset % 50 == 0)
    return barThickness * 2 / 3;
  if (offset % 10 == 0)
    return barThickness / 3;
  return 0;
}

bool rulerTickLabelled(int offset) { return offset % 100 == 0; }

void paintSession(QPainter &painter, const Session &session,
                  const QRect &monitorGeometry, int highlightedGuide,
                  const QString &monitorName) {
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);

  if (session.mockup.visible && !session.mockup.path.isEmpty()) {
    const QImage image(session.mockup.path);
    if (!image.isNull()) {
      const QRect target =
          mockupRect(session.mockup, image.size())
              .translated(-monitorGeometry.topLeft());
      if (target.intersects(QRect(QPoint(0, 0), monitorGeometry.size()))) {
        // Underneath every other mark: guides and frames are for checking the
        // mockup against, so they have to stay visible on top of it.
        painter.setOpacity(session.mockup.opacity);
        painter.drawImage(target, image);
        painter.setOpacity(1.0);
      }
    }
  }

  for (const ScreenOutline &screen : session.screens) {
    const QRect local =
        QRect(screen.at, screen.size).translated(-monitorGeometry.topLeft());
    if (!local.intersects(QRect(QPoint(0, 0), monitorGeometry.size())))
      continue;
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(theme::accent(), 2.0));
    painter.drawRect(local.adjusted(0, 0, -1, -1));
    theme::paintLabel(painter,
                      QStringLiteral("%1  %2 × %3")
                          .arg(screen.name)
                          .arg(screen.size.width())
                          .arg(screen.size.height()),
                      QPointF(local.center().x(), local.top()),
                      theme::Anchor::Below,
                      QRectF(QPointF(), QSizeF(monitorGeometry.size())));
  }

  constexpr int kRulerThickness = 26;
  for (const Ruler &ruler : session.rulers) {
    const QPoint origin = ruler.at - monitorGeometry.topLeft();
    const QRect bar =
        ruler.orientation == Qt::Horizontal
            ? QRect(origin.x(), origin.y(), ruler.length, kRulerThickness)
            : QRect(origin.x(), origin.y(), kRulerThickness, ruler.length);
    if (!bar.intersects(QRect(QPoint(0, 0), monitorGeometry.size())))
      continue;

    painter.save();
    if (ruler.angle != 0.0) {
      // Turned about its own origin, so the end held in place is the one the
      // ruler was laid from.
      painter.translate(bar.topLeft());
      painter.rotate(ruler.angle);
      painter.translate(-bar.topLeft());
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme::labelBackground());
    painter.drawRect(bar);
    painter.setPen(QPen(theme::labelMuted(), 1.0));

    for (int offset = 0; offset <= ruler.length; ++offset) {
      const int tick = rulerTickHeight(offset, kRulerThickness);
      if (tick <= 0)
        continue;
      if (ruler.orientation == Qt::Horizontal) {
        const int x = bar.left() + offset;
        painter.drawLine(x, bar.top(), x, bar.top() + tick);
      } else {
        const int y = bar.top() + offset;
        painter.drawLine(bar.left(), y, bar.left() + tick, y);
      }
      if (!rulerTickLabelled(offset) || offset == 0)
        continue;
      const QPointF at =
          ruler.orientation == Qt::Horizontal
              ? QPointF(bar.left() + offset, bar.bottom() - 7.0)
              : QPointF(bar.right() - 7.0, bar.top() + offset);
      theme::paintLabel(painter, QString::number(offset), at,
                        theme::Anchor::Centered,
                        QRectF(QPointF(), QSizeF(monitorGeometry.size())));
    }
    painter.restore();
  }

  for (int i = 0; i < session.frames.size(); ++i) {
    const Frame &frame = session.frames.at(i);
    const QRect local = frame.rect.translated(-monitorGeometry.topLeft());
    if (!local.intersects(QRect(QPoint(0, 0), monitorGeometry.size())))
      continue;

    painter.setPen(QPen(theme::accent(), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(local.adjusted(0, 0, -1, -1));

    const QVector<qreal> fractions = gridFractions(frame.grid);
    if (!fractions.isEmpty()) {
      QColor gridColor = theme::accent();
      gridColor.setAlphaF(0.45f);
      painter.setPen(QPen(gridColor, 1.0, Qt::DashLine));
      for (const qreal fraction : fractions) {
        const int x = local.left() + qRound(local.width() * fraction);
        const int y = local.top() + qRound(local.height() * fraction);
        painter.drawLine(x, local.top(), x, local.bottom());
        painter.drawLine(local.left(), y, local.right(), y);
      }
    }

    const QString caption =
        frame.label.isEmpty()
            ? QStringLiteral("%1 × %2").arg(frame.rect.width()).arg(frame.rect.height())
            : QStringLiteral("%1  %2 × %3")
                  .arg(frame.label)
                  .arg(frame.rect.width())
                  .arg(frame.rect.height());
    theme::paintLabel(painter, caption,
                      QPointF(local.center().x(), local.top()),
                      theme::Anchor::Above,
                      QRectF(QPointF(), QSizeF(monitorGeometry.size())));
  }

  for (int i = 0; i < session.guides.size(); ++i) {
    const Guide &guide = session.guides.at(i);
    if (!guideOnMonitor(guide, monitorName))
      continue;
    const bool highlighted = i == highlightedGuide;
    painter.setPen(QPen(highlighted ? theme::accent() : theme::labelMuted(),
                        highlighted ? 2.0 : 1.0,
                        highlighted ? Qt::SolidLine : Qt::DashLine));

    if (guide.orientation == Qt::Vertical) {
      const int x = guide.position - monitorGeometry.left();
      // Guides span the whole layout, so most of them miss any one monitor.
      if (x < 0 || x > monitorGeometry.width())
        continue;
      painter.drawLine(x, 0, x, monitorGeometry.height());
    } else {
      const int y = guide.position - monitorGeometry.top();
      if (y < 0 || y > monitorGeometry.height())
        continue;
      painter.drawLine(0, y, monitorGeometry.width(), y);
    }
  }
  painter.restore();
}

CommandOutcome applySessionCommand(const Session &session,
                                   const QJsonObject &command,
                                   const CommandContext &context) {
  CommandOutcome outcome;
  outcome.session = session;

  const QString name = command.value(QStringLiteral("command")).toString();
  const auto fail = [&outcome](const QString &reason) {
    outcome.reply = {{QStringLiteral("ok"), false},
                     {QStringLiteral("error"), reason}};
    return outcome;
  };

  if (name == QStringLiteral("guide")) {
    const QString orientationName =
        command.value(QStringLiteral("orientation")).toString();
    if (orientationName != QStringLiteral("vertical") &&
        orientationName != QStringLiteral("horizontal"))
      return fail(QStringLiteral("orientation must be vertical or horizontal"));
    const Qt::Orientation orientation =
        orientationName == QStringLiteral("vertical") ? Qt::Vertical
                                                      : Qt::Horizontal;

    int position = 0;
    if (command.contains(QStringLiteral("position"))) {
      position = command.value(QStringLiteral("position")).toInt();
    } else if (context.cursorKnown) {
      // No position means "where the pointer is", which is what a keybind
      // sends.
      position = orientation == Qt::Vertical ? context.cursor.x()
                                             : context.cursor.y();
    } else {
      return fail(QStringLiteral("could not find the pointer"));
    }

    const Guide guide{position, orientation,
                      command.value(QStringLiteral("monitor")).toString()};
    if (!outcome.session.guides.contains(guide)) {
      outcome.session.guides.append(guide);
      outcome.sessionChanged = true;
    }
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("guides"), outcome.session.guides.size()},
                     {QStringLiteral("position"), position}};
    return outcome;
  }

  if (name == QStringLiteral("frame")) {
    Frame frame;
    if (command.contains(QStringLiteral("width"))) {
      frame.rect = QRect(command.value(QStringLiteral("x")).toInt(),
                         command.value(QStringLiteral("y")).toInt(),
                         command.value(QStringLiteral("width")).toInt(),
                         command.value(QStringLiteral("height")).toInt());
      if (frame.rect.width() <= 0 || frame.rect.height() <= 0)
        return fail(QStringLiteral("a frame needs a positive width and height"));
    } else if (context.cursorKnown) {
      // A new frame is centred on the pointer, so it appears where the eye
      // already is rather than at a corner of the layout.
      constexpr QSize kDefaultSize(480, 320);
      frame.rect = QRect(context.cursor - QPoint(kDefaultSize.width() / 2,
                                                 kDefaultSize.height() / 2),
                         kDefaultSize);
    } else {
      return fail(QStringLiteral("could not find the pointer"));
    }

    const QString gridName = command.value(QStringLiteral("grid")).toString();
    if (!gridName.isEmpty()) {
      if (gridName == QStringLiteral("thirds"))
        frame.grid = FrameGrid::Thirds;
      else if (gridName == QStringLiteral("golden"))
        frame.grid = FrameGrid::GoldenRatio;
      else if (gridName != QStringLiteral("none"))
        return fail(QStringLiteral("grid must be thirds, golden or none"));
    }
    frame.label = command.value(QStringLiteral("label")).toString();
    const qreal aspect = command.value(QStringLiteral("aspect")).toDouble(0.0);
    frame.aspect = aspect > 0.0 ? aspect : 0.0;

    outcome.session.frames.append(frame);
    outcome.sessionChanged = true;
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("frames"), outcome.session.frames.size()},
                     {QStringLiteral("x"), frame.rect.x()},
                     {QStringLiteral("y"), frame.rect.y()},
                     {QStringLiteral("width"), frame.rect.width()},
                     {QStringLiteral("height"), frame.rect.height()}};
    return outcome;
  }

  if (name == QStringLiteral("ruler")) {
    const QString orientationName =
        command.value(QStringLiteral("orientation")).toString();
    if (orientationName != QStringLiteral("vertical") &&
        orientationName != QStringLiteral("horizontal"))
      return fail(QStringLiteral("orientation must be vertical or horizontal"));
    if (!context.cursorKnown && !command.contains(QStringLiteral("x")))
      return fail(QStringLiteral("could not find the pointer"));

    Ruler ruler;
    ruler.orientation = orientationName == QStringLiteral("vertical")
                            ? Qt::Vertical
                            : Qt::Horizontal;
    ruler.at = command.contains(QStringLiteral("x"))
                   ? QPoint(command.value(QStringLiteral("x")).toInt(),
                            command.value(QStringLiteral("y")).toInt())
                   : context.cursor;
    const int length = command.value(QStringLiteral("length")).toInt(600);
    if (length <= 0)
      return fail(QStringLiteral("a ruler needs a positive length"));
    ruler.length = length;
    ruler.angle = command.value(QStringLiteral("angle")).toDouble(0.0);

    outcome.session.rulers.append(ruler);
    outcome.sessionChanged = true;
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("rulers"), outcome.session.rulers.size()},
                     {QStringLiteral("length"), ruler.length}};
    return outcome;
  }

  if (name == QStringLiteral("overlay")) {
    MockupOverlay mockup = outcome.session.mockup;
    const QString action = command.value(QStringLiteral("action")).toString();

    if (action == QStringLiteral("show")) {
      const QString path = command.value(QStringLiteral("path")).toString();
      if (path.isEmpty())
        return fail(QStringLiteral("overlay needs an image path"));
      mockup.path = path;
      mockup.visible = true;
      if (command.contains(QStringLiteral("x")))
        mockup.at = QPoint(command.value(QStringLiteral("x")).toInt(),
                           command.value(QStringLiteral("y")).toInt());
      else if (context.cursorKnown)
        mockup.at = context.cursor;
    } else if (action == QStringLiteral("hide")) {
      mockup.visible = false;
    } else if (action == QStringLiteral("opacity")) {
      if (!command.value(QStringLiteral("value")).isDouble())
        return fail(QStringLiteral("opacity needs a value between 0 and 1"));
      mockup.opacity =
          qBound(0.0, command.value(QStringLiteral("value")).toDouble(), 1.0);
    } else if (action == QStringLiteral("scale")) {
      const qreal value = command.value(QStringLiteral("value")).toDouble();
      // A scale of zero or less collapses the image and cannot be undone by
      // eye, since there would be nothing left to grab.
      if (value <= 0.0)
        return fail(QStringLiteral("scale must be greater than zero"));
      mockup.scale = value;
    } else if (action == QStringLiteral("nudge")) {
      mockup.at += QPoint(command.value(QStringLiteral("dx")).toInt(),
                          command.value(QStringLiteral("dy")).toInt());
    } else {
      return fail(QStringLiteral("overlay action must be show, hide, opacity, "
                                 "scale or nudge"));
    }

    if (mockup.path.isEmpty())
      mockup.visible = false;
    if (mockup != outcome.session.mockup) {
      outcome.session.mockup = mockup;
      outcome.sessionChanged = true;
    }
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("visible"), mockup.visible},
                     {QStringLiteral("opacity"), mockup.opacity},
                     {QStringLiteral("scale"), mockup.scale},
                     {QStringLiteral("x"), mockup.at.x()},
                     {QStringLiteral("y"), mockup.at.y()}};
    return outcome;
  }

  if (name == QStringLiteral("screen")) {
    const QString requested = command.value(QStringLiteral("name")).toString();
    if (requested == QStringLiteral("list") || requested.isEmpty()) {
      QJsonArray names;
      for (const ScreenTemplate &candidate : screenTemplates()) {
        names.append(QJsonObject{{QStringLiteral("name"), candidate.name},
                                 {QStringLiteral("width"), candidate.size.width()},
                                 {QStringLiteral("height"), candidate.size.height()}});
      }
      outcome.reply = {{QStringLiteral("ok"), true},
                       {QStringLiteral("templates"), names}};
      return outcome;
    }

    const ScreenTemplate found = screenTemplateFor(requested);
    if (found.name.isEmpty())
      return fail(QStringLiteral("unknown screen: %1").arg(requested));
    if (!context.cursorKnown && !command.contains(QStringLiteral("x")))
      return fail(QStringLiteral("could not find the pointer"));

    // Centred on the pointer, so the outline appears around what is being
    // checked rather than off in a corner.
    const QPoint at = command.contains(QStringLiteral("x"))
                          ? QPoint(command.value(QStringLiteral("x")).toInt(),
                                   command.value(QStringLiteral("y")).toInt())
                          : context.cursor - QPoint(found.size.width() / 2,
                                                    found.size.height() / 2);
    outcome.session.screens.append(
        ScreenOutline{found.name, found.size, at});
    outcome.sessionChanged = true;
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("screens"), outcome.session.screens.size()},
                     {QStringLiteral("name"), found.name},
                     {QStringLiteral("width"), found.size.width()},
                     {QStringLiteral("height"), found.size.height()}};
    return outcome;
  }

  if (name == QStringLiteral("reload")) {
    // The measuring overlay writes guides straight to the session file; this
    // is how it tells a running instance to show them without a restart.
    Session reloaded;
    QString loadError;
    if (!loadSession(reloaded, loadError))
      return fail(loadError);
    outcome.session = reloaded;
    outcome.sessionChanged = false;
    outcome.reloaded = true;
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("guides"), reloaded.guides.size()}};
    return outcome;
  }

  if (name == QStringLiteral("grid")) {
    GuideGrid grid;
    grid.columns = command.value(QStringLiteral("columns")).toInt(12);
    grid.gutter = command.value(QStringLiteral("gutter")).toInt(24);
    grid.margin = command.value(QStringLiteral("margin")).toInt(0);
    grid.orientation =
        command.value(QStringLiteral("orientation")).toString() ==
                QStringLiteral("horizontal")
            ? Qt::Horizontal
            : Qt::Vertical;
    // Unstated, a grid divides the display it is laid on.
    const bool horizontal = grid.orientation == Qt::Horizontal;
    const int screenStart =
        horizontal ? context.monitorArea.top() : context.monitorArea.left();
    const int screenLength =
        horizontal ? context.monitorArea.height() : context.monitorArea.width();
    grid.start = command.value(QStringLiteral("start")).toInt(screenStart);
    grid.length = command.value(QStringLiteral("length")).toInt(screenLength);
    if (grid.columns <= 0)
      return fail(QStringLiteral("a grid needs at least one column"));
    if (grid.length <= 0)
      return fail(QStringLiteral("a grid needs the span it divides"));

    const QVector<Guide> laid = guidesForGrid(grid);
    if (laid.isEmpty())
      return fail(QStringLiteral("those columns and gutters do not fit"));

    // A grid replaces the guides on its own axis: laying a second one over the
    // first would leave a thicket nobody can read.
    QVector<Guide> kept;
    for (const Guide &guide : outcome.session.guides) {
      if (guide.orientation != grid.orientation)
        kept.append(guide);
    }
    kept.append(laid);
    outcome.session.guides = kept;
    outcome.sessionChanged = true;
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("guides"), outcome.session.guides.size()},
                     {QStringLiteral("columns"), grid.columns}};
    return outcome;
  }

  if (name == QStringLiteral("clear")) {
    if (!outcome.session.isEmpty()) {
      outcome.session.clear();
      outcome.sessionChanged = true;
    }
    outcome.reply = {{QStringLiteral("ok"), true}};
    return outcome;
  }

  if (name == QStringLiteral("edit")) {
    outcome.editingRequested = true;
    outcome.editingValue = command.contains(QStringLiteral("enabled"))
                               ? command.value(QStringLiteral("enabled")).toBool()
                               : !context.editing;
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("editing"), outcome.editingValue}};
    return outcome;
  }

  if (name == QStringLiteral("status")) {
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("guides"), session.guides.size()},
                     {QStringLiteral("frames"), session.frames.size()},
                     {QStringLiteral("rulers"), session.rulers.size()},
                     {QStringLiteral("screens"), session.screens.size()},
                     {QStringLiteral("editing"), context.editing},
                     {QStringLiteral("empty"), session.isEmpty()}};
    return outcome;
  }

  if (name == QStringLiteral("quit")) {
    outcome.quitRequested = true;
    outcome.reply = {{QStringLiteral("ok"), true}};
    return outcome;
  }

  return fail(QStringLiteral("unknown command: %1").arg(name));
}
