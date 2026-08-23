/** @fileoverview Session drawing and command handling, window-free. */
#include "tools.hpp"

#include "theme.hpp"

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

void paintSession(QPainter &painter, const Session &session,
                  const QRect &monitorGeometry, int highlightedGuide) {
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, false);

  for (int i = 0; i < session.guides.size(); ++i) {
    const Guide &guide = session.guides.at(i);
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

    const Guide guide{position, orientation};
    if (!outcome.session.guides.contains(guide)) {
      outcome.session.guides.append(guide);
      outcome.sessionChanged = true;
    }
    outcome.reply = {{QStringLiteral("ok"), true},
                     {QStringLiteral("guides"), outcome.session.guides.size()},
                     {QStringLiteral("position"), position}};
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
