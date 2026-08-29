/** @fileoverview The persistent, click-through tool surface. */
#include "persistent.hpp"

#include "capture.hpp"
#include "theme.hpp"
#include "tools.hpp"

#include <LayerShellQt/Window>

#include <QGuiApplication>
#include <QFontMetricsF>
#include <QMargins>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace {
/** How close a click has to be to grab a guide, in layout pixels. */
constexpr int kGuideGrabRadius = 6;

/**
 * A Wayland surface accepts input everywhere unless it is given an input
 * region, and Qt reads an *empty* mask as "no mask at all". A single pixel
 * placed outside the surface is therefore the way to say "accept nothing":
 * the region exists, so it is sent, and none of it overlaps the window.
 */
QRegion clickThroughMask() { return {-1, -1, 1, 1}; }

void applyLayerSurface(QWidget *widget, QScreen *screen, const QString &scope,
                       bool acceptsInput) {
  widget->winId();
  QWindow *window = widget->windowHandle();
  if (!window)
    return;
  if (LayerShellQt::Window *layer = LayerShellQt::Window::get(window)) {
    layer->setScope(scope);
    layer->setScreen(screen);
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    LayerShellQt::Window::Anchors anchors;
    anchors.setFlag(LayerShellQt::Window::AnchorTop);
    anchors.setFlag(LayerShellQt::Window::AnchorBottom);
    anchors.setFlag(LayerShellQt::Window::AnchorLeft);
    anchors.setFlag(LayerShellQt::Window::AnchorRight);
    layer->setAnchors(anchors);
    layer->setExclusiveZone(-1);
    layer->setKeyboardInteractivity(
        acceptsInput ? LayerShellQt::Window::KeyboardInteractivityExclusive
                     : LayerShellQt::Window::KeyboardInteractivityNone);
    layer->setActivateOnShow(acceptsInput);
  }
  if (!acceptsInput)
    window->setMask(clickThroughMask());
}

} // namespace

PersistentSurface::PersistentSurface(QScreen *screen, QWidget *parent)
    : QWidget(parent) {
  monitorGeometry_ = screen ? screen->geometry() : QRect();
  monitorName_ = screen ? screen->name() : QString();
  setAttribute(Qt::WA_TranslucentBackground, true);
  setAttribute(Qt::WA_TransparentForMouseEvents, true);
  setScreen(screen);
  setGeometry(monitorGeometry_);
  applyLayerSurface(this, screen, QStringLiteral("caliper-tools"), false);
}

void PersistentSurface::setSession(const Session &session) {
  session_ = session;
  update();
}

void PersistentSurface::setHighlightedGuide(int index) {
  if (highlightedGuide_ == index)
    return;
  highlightedGuide_ = index;
  update();
}

void PersistentSurface::paintEvent(QPaintEvent *) {
  QPainter painter(this);
  paintSession(painter, session_, monitorGeometry_, highlightedGuide_,
               monitorName_);
}

namespace {

/**
 * The surface editing runs on. Separate from the click-through one because a
 * layer surface that has already been mapped without an input region does not
 * reliably start accepting one.
 */
class EditSurface final : public QWidget {
public:
  EditSurface(QScreen *screen, PersistentOverlay *owner, bool primary)
      : owner_(owner), primary_(primary) {
    monitorGeometry_ = screen ? screen->geometry() : QRect();
    monitorName_ = screen ? screen->name() : QString();
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
    setScreen(screen);
    setGeometry(monitorGeometry_);
    applyLayerSurface(this, screen, QStringLiteral("caliper-edit"), true);
  }

  void setSession(const Session &session) {
    session_ = session;
    update();
  }

protected:
  void paintEvent(QPaintEvent *) override {
    QPainter painter(this);
    // A faint wash says the mode is on; without it an edit surface that
    // swallows every click looks identical to the click-through one.
    painter.fillRect(rect(), QColor(0, 0, 0, 28));
    paintSession(painter, session_, monitorGeometry_, hovered_,
                 monitorName_);

    if (!primary_)
      return;
    // The same keys the panel offers, spelled out, so edit mode is not a
    // guessing game either.
    const QVector<PaletteRow> rows = paletteRows();
    const QFontMetricsF metrics(theme::hintFont());
    const qreal rowHeight = metrics.height() + 4.0;
    qreal widest = 0;
    for (const PaletteRow &row : rows)
      widest = std::max(widest, metrics.horizontalAdvance(row.action));

    const QRectF card(28, 60, widest + 96,
                      static_cast<qreal>(rows.size()) * rowHeight + 20);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(theme::accent(), 1.0));
    painter.setBrush(theme::labelBackground());
    painter.drawRoundedRect(card, 6.0, 6.0);
    painter.setFont(theme::hintFont());
    qreal y = card.top() + 10.0;
    for (const PaletteRow &row : rows) {
      painter.setPen(theme::accent());
      painter.drawText(QRectF(card.left() + 12, y, 56, rowHeight),
                       Qt::AlignVCenter | Qt::AlignLeft, row.key);
      painter.setPen(theme::labelText());
      painter.drawText(QRectF(card.left() + 76, y, card.width() - 88, rowHeight),
                       Qt::AlignVCenter | Qt::AlignLeft, row.action);
      y += rowHeight;
    }
  }

  void mouseMoveEvent(QMouseEvent *event) override {
    const QPoint layoutPoint = event->position().toPoint() + monitorGeometry_.topLeft();
    if (frameDrag_.index >= 0 && frameDrag_.index < session_.frames.size()) {
      const Frame &dragged = session_.frames.at(frameDrag_.index);
      session_.frames[frameDrag_.index].rect =
          dragFrame(dragged.rect, frameDrag_.handle,
                    layoutPoint - lastDragPoint_, dragged.aspect);
      lastDragPoint_ = layoutPoint;
      owner_->setSession(session_);
      update();
      return;
    }
    if (dragging_ >= 0 && dragging_ < session_.guides.size()) {
      Guide &guide = session_.guides[dragging_];
      guide.position = guide.orientation == Qt::Vertical ? layoutPoint.x()
                                                         : layoutPoint.y();
      owner_->setSession(session_);
      update();
      return;
    }
    cursorLayout_ = layoutPoint;
    hovered_ = guideNear(session_, layoutPoint, kGuideGrabRadius);
    hoveredFrame_ = frameHitTest(session_, layoutPoint, kGuideGrabRadius).index;
    update();
  }

  void mousePressEvent(QMouseEvent *event) override {
    event->accept();
    const QPoint layoutPoint = event->position().toPoint() + monitorGeometry_.topLeft();
    lastDragPoint_ = layoutPoint;
    // A guide sitting exactly on a frame edge would otherwise be unreachable,
    // so guides are tested first: they are the thinner target.
    dragging_ = guideNear(session_, layoutPoint, kGuideGrabRadius);
    frameDrag_ = dragging_ >= 0
                     ? FrameHit{}
                     : frameHitTest(session_, layoutPoint, kGuideGrabRadius);
  }

  void mouseReleaseEvent(QMouseEvent *event) override {
    event->accept();
    dragging_ = -1;
    frameDrag_ = {};
  }

  void keyPressEvent(QKeyEvent *event) override {
    // A held key repeats, and every repeat would add another item. One press
    // is one thing.
    if (event->isAutoRepeat()) {
      event->accept();
      return;
    }
    if (event->key() == Qt::Key_Escape) {
      event->accept();
      owner_->handleCommand(
          QJsonObject{{QStringLiteral("command"), QStringLiteral("edit")},
                      {QStringLiteral("enabled"), false}});
      return;
    }
    if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
      event->accept();
      if (hovered_ >= 0 && hovered_ < session_.guides.size()) {
        session_.guides.remove(hovered_);
        hovered_ = -1;
      } else if (hoveredFrame_ >= 0 && hoveredFrame_ < session_.frames.size()) {
        session_.frames.remove(hoveredFrame_);
        hoveredFrame_ = -1;
      } else {
        return;
      }
      owner_->setSession(session_);
      update();
      return;
    }
    // Adding from the keyboard puts things where the pointer is, which is the
    // whole advantage of edit mode over the panel.
    const auto addAt = [this](const QJsonObject &command) {
      owner_->handleCommand(command);
      session_ = owner_->session();
      update();
    };
    if (event->key() == Qt::Key_V || event->key() == Qt::Key_H) {
      event->accept();
      addAt({{QStringLiteral("command"), QStringLiteral("guide")},
             {QStringLiteral("orientation"),
              event->key() == Qt::Key_V ? QStringLiteral("vertical")
                                        : QStringLiteral("horizontal")},
             {QStringLiteral("position"),
              event->key() == Qt::Key_V ? cursorLayout_.x() : cursorLayout_.y()}});
      return;
    }
    if (event->key() == Qt::Key_F) {
      event->accept();
      addAt({{QStringLiteral("command"), QStringLiteral("frame")},
             {QStringLiteral("x"), cursorLayout_.x() - 240},
             {QStringLiteral("y"), cursorLayout_.y() - 160},
             {QStringLiteral("width"), 480},
             {QStringLiteral("height"), 320}});
      return;
    }
    if (event->key() == Qt::Key_R) {
      event->accept();
      addAt({{QStringLiteral("command"), QStringLiteral("ruler")},
             {QStringLiteral("orientation"), QStringLiteral("horizontal")},
             {QStringLiteral("x"), cursorLayout_.x()},
             {QStringLiteral("y"), cursorLayout_.y()}});
      return;
    }
    if (event->key() == Qt::Key_C) {
      event->accept();
      addAt({{QStringLiteral("command"), QStringLiteral("clear")}});
      return;
    }
    if (event->key() == Qt::Key_G) {
      event->accept();
      if (hoveredFrame_ >= 0 && hoveredFrame_ < session_.frames.size()) {
        Frame &frame = session_.frames[hoveredFrame_];
        frame.grid = frame.grid == FrameGrid::None      ? FrameGrid::Thirds
                     : frame.grid == FrameGrid::Thirds  ? FrameGrid::GoldenRatio
                                                        : FrameGrid::None;
        owner_->setSession(session_);
        update();
      }
      return;
    }
    QWidget::keyPressEvent(event);
  }

private:
  PersistentOverlay *owner_ = nullptr;
  bool primary_ = false;
  Session session_;
  QRect monitorGeometry_;
  QString monitorName_;
  QPoint cursorLayout_;
  int hovered_ = -1;
  int dragging_ = -1;
  int hoveredFrame_ = -1;
  FrameHit frameDrag_;
  QPoint lastDragPoint_;
};

} // namespace

namespace {

/**
 * The floating control panel. Unlike the tool surface it accepts input, but it
 * is small, so everything around it stays click-through. This is the only part
 * of the tools that is discoverable without reading the manual.
 */
class ControlPanel final : public QWidget {
public:
  ControlPanel(QScreen *screen, PersistentOverlay *owner)
      : owner_(owner), screen_(screen) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMouseTracking(true);
    rebuild();

    winId();
    if (QWindow *window = windowHandle()) {
      if (LayerShellQt::Window *layer = LayerShellQt::Window::get(window)) {
        layer->setScope(QStringLiteral("caliper-panel"));
        layer->setScreen(screen);
        layer->setLayer(LayerShellQt::Window::LayerOverlay);
        LayerShellQt::Window::Anchors anchors;
        anchors.setFlag(LayerShellQt::Window::AnchorTop);
        anchors.setFlag(LayerShellQt::Window::AnchorLeft);
        layer->setAnchors(anchors);
        layer->setExclusiveZone(0);
        // On demand, so the panel can be clicked without taking the keyboard
        // away from whatever the user is actually working in.
        layer->setKeyboardInteractivity(
            LayerShellQt::Window::KeyboardInteractivityOnDemand);
        layer->setMargins(margins_);
      }
    }
  }

  void rebuild() {
    switch (owner_->panelMenu()) {
    case PersistentOverlay::PanelMenu::Screens:
      buttons_ = screenPanelButtons();
      break;
    case PersistentOverlay::PanelMenu::Grids:
      buttons_ = gridPanelButtons();
      break;
    case PersistentOverlay::PanelMenu::Tools:
      buttons_ = panelButtons();
      break;
    }
    const QSizeF size = layoutPanel(buttons_);
    setFixedSize(size.toSize());
    update();
  }

  void setMargins(const QMargins &margins) {
    margins_ = margins;
    if (QWindow *window = windowHandle()) {
      if (LayerShellQt::Window *layer = LayerShellQt::Window::get(window))
        layer->setMargins(margins_);
    }
  }

  [[nodiscard]] QMargins margins() const { return margins_; }

protected:
  void paintEvent(QPaintEvent *) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF body(0, 0, width(), height());
    painter.setPen(QPen(theme::accent(), 1.0));
    painter.setBrush(theme::labelBackground());
    painter.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), 6.0, 6.0);

    painter.setPen(theme::labelText());
    const QFont title = theme::labelFont();
    painter.setFont(title);
    painter.drawText(QRectF(0, 0, width(), kPanelTitleHeight),
                     Qt::AlignCenter,
                     owner_->panelMenu() == PersistentOverlay::PanelMenu::Screens
                         ? QStringLiteral("Screen size")
                     : owner_->panelMenu() == PersistentOverlay::PanelMenu::Grids
                         ? QStringLiteral("Column grid")
                         : QStringLiteral("Caliper"));

    painter.setFont(theme::hintFont());
    for (int i = 0; i < buttons_.size(); ++i) {
      const PanelButton &button = buttons_.at(i);
      const bool active = i == hovered_;
      painter.setPen(Qt::NoPen);
      painter.setBrush(active ? theme::accentSoft() : QColor(Qt::transparent));
      painter.drawRoundedRect(button.rect, 4.0, 4.0);
      painter.setPen(active ? theme::accent() : theme::labelText());
      painter.drawText(button.rect.adjusted(8, 0, -8, 0),
                       Qt::AlignVCenter | Qt::AlignLeft, button.label);
    }
  }

  void mouseMoveEvent(QMouseEvent *event) override {
    if (dragging_) {
      // Layer-shell surfaces are placed by margin, not by moving a window.
      const QPoint delta = event->globalPosition().toPoint() - dragOrigin_;
      setMargins(QMargins(std::max(0, dragStartMargins_.left() + delta.x()),
                          std::max(0, dragStartMargins_.top() + delta.y()), 0, 0));
      return;
    }
    const int was = hovered_;
    hovered_ = panelButtonAt(buttons_, event->position());
    if (was != hovered_)
      update();
  }

  void leaveEvent(QEvent *) override {
    hovered_ = -1;
    update();
  }

  void mousePressEvent(QMouseEvent *event) override {
    event->accept();
    if (event->position().y() < kPanelTitleHeight) {
      dragging_ = true;
      dragOrigin_ = event->globalPosition().toPoint();
      dragStartMargins_ = margins_;
      return;
    }
    pressed_ = panelButtonAt(buttons_, event->position());
  }

  void mouseReleaseEvent(QMouseEvent *event) override {
    event->accept();
    dragging_ = false;
    const int released = panelButtonAt(buttons_, event->position());
    if (pressed_ >= 0 && released == pressed_)
      owner_->activatePanelButton(buttons_.at(pressed_));
    pressed_ = -1;
  }

private:
  PersistentOverlay *owner_ = nullptr;
  QScreen *screen_ = nullptr;
  QVector<PanelButton> buttons_;
  QMargins margins_{24, 48, 0, 0};
  int hovered_ = -1;
  int pressed_ = -1;
  bool dragging_ = false;
  QPoint dragOrigin_;
  QMargins dragStartMargins_;
};

} // namespace

PersistentOverlay::PersistentOverlay(QObject *parent) : QObject(parent) {}

bool PersistentOverlay::start(QString &error) {
  if (!loadSession(session_, error))
    return false;
  if (!control_.start(
          [this](const QJsonObject &command) { return handleCommand(command); },
          error))
    return false;
  rebuildSurfaces();

  // The panel is the tools' UI; without it nothing on screen says they exist.
  QScreen *panelScreen = QGuiApplication::primaryScreen();
  panel_ = new ControlPanel(panelScreen, this);
  panel_->show();
  return true;
}

void PersistentOverlay::setPanelMenu(PanelMenu menu) {
  if (panelMenu_ == menu)
    return;
  panelMenu_ = menu;
  if (panel_)
    static_cast<ControlPanel *>(panel_)->rebuild();
}

void PersistentOverlay::activatePanelButton(const PanelButton &button) {
  if (button.command == QStringLiteral("screens-menu")) {
    setPanelMenu(PanelMenu::Screens);
    return;
  }
  if (button.command == QStringLiteral("grids-menu")) {
    setPanelMenu(PanelMenu::Grids);
    return;
  }
  if (button.command == QStringLiteral("tools-menu")) {
    setPanelMenu(PanelMenu::Tools);
    return;
  }

  QJsonObject command{{QStringLiteral("command"), button.command}};
  if (button.command == QStringLiteral("guide") ||
      button.command == QStringLiteral("ruler"))
    command[QStringLiteral("orientation")] = button.argument;
  if (button.command == QStringLiteral("screen"))
    command[QStringLiteral("name")] = button.argument;
  if (button.command == QStringLiteral("grid"))
    command[QStringLiteral("columns")] = button.argument.toInt();

  // The pointer is on the panel when a button is clicked, so anything placed
  // "at the pointer" would land underneath it. Panel-added items go to the
  // middle of the screen instead, where they can be seen and then dragged.
  if (button.command != QStringLiteral("clear") &&
      button.command != QStringLiteral("quit") &&
      button.command != QStringLiteral("edit") &&
      button.command != QStringLiteral("grid")) {
    const QScreen *screen = QGuiApplication::primaryScreen();
    const QRect geometry = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
    // Cascade, so clicking a button twice gives two things you can tell apart
    // rather than one hidden exactly beneath the other.
    const int existing = static_cast<int>(
        button.command == QStringLiteral("frame")    ? session_.frames.size()
        : button.command == QStringLiteral("ruler")  ? session_.rulers.size()
        : button.command == QStringLiteral("screen") ? session_.screens.size()
                                                     : session_.guides.size());
    const QPoint centre = geometry.center() + cascadeOffset(existing);
    if (button.command == QStringLiteral("guide")) {
      command[QStringLiteral("position")] =
          button.argument == QStringLiteral("vertical") ? centre.x() : centre.y();
    } else if (button.command == QStringLiteral("frame")) {
      command[QStringLiteral("x")] = centre.x() - 240;
      command[QStringLiteral("y")] = centre.y() - 160;
      command[QStringLiteral("width")] = 480;
      command[QStringLiteral("height")] = 320;
    } else {
      command[QStringLiteral("x")] = centre.x() - 300;
      command[QStringLiteral("y")] = centre.y();
    }
  }

  static_cast<void>(handleCommand(command));
  if (button.command == QStringLiteral("screen") ||
      button.command == QStringLiteral("grid"))
    setPanelMenu(PanelMenu::Tools);
}

void PersistentOverlay::rebuildSurfaces() {
  qDeleteAll(surfaces_);
  surfaces_.clear();
  for (QScreen *screen : QGuiApplication::screens()) {
    auto *surface = new PersistentSurface(screen);
    surface->setSession(session_);
    surface->show();
    surfaces_.append(surface);
  }
}

void PersistentOverlay::refresh() {
  for (PersistentSurface *surface : surfaces_)
    surface->setSession(session_);
  for (QWidget *surface : editSurfaces_)
    static_cast<EditSurface *>(surface)->setSession(session_);
}

void PersistentOverlay::setSession(const Session &session) {
  session_ = session;
  refresh();
  QString error;
  static_cast<void>(persist(error));
}

bool PersistentOverlay::persist(QString &error) {
  return saveSession(session_, error);
}

void PersistentOverlay::setEditing(bool editing) {
  if (editing == editing_)
    return;
  editing_ = editing;
  if (!editing) {
    qDeleteAll(editSurfaces_);
    editSurfaces_.clear();
    return;
  }
  for (QScreen *screen : QGuiApplication::screens()) {
    auto *surface =
        new EditSurface(screen, this, screen == QGuiApplication::primaryScreen());
    surface->setSession(session_);
    surface->show();
    surface->setFocus(Qt::ActiveWindowFocusReason);
    editSurfaces_.append(surface);
  }
}

QJsonObject PersistentOverlay::handleCommand(const QJsonObject &command) {
  CommandContext context;
  context.editing = editing_;
  if (const QScreen *screen = QGuiApplication::primaryScreen())
    context.monitorArea = screen->geometry();
  QString cursorError;
  context.cursorKnown = probeCursorPosition(context.cursor, cursorError);

  const CommandOutcome outcome =
      applySessionCommand(session_, command, context);
  if (outcome.sessionChanged) {
    setSession(outcome.session);
  } else if (outcome.reloaded) {
    // Already on disk; adopt it without writing it straight back.
    session_ = outcome.session;
    refresh();
  }
  if (outcome.editingRequested) {
    setEditing(outcome.editingValue);
    if (panel_)
      static_cast<ControlPanel *>(panel_)->rebuild();
  }
  if (outcome.quitRequested)
    QMetaObject::invokeMethod(qApp, &QCoreApplication::quit,
                              Qt::QueuedConnection);
  return outcome.reply;
}
