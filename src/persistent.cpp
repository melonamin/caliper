/** @fileoverview The persistent, click-through tool surface. */
#include "persistent.hpp"

#include "capture.hpp"
#include "theme.hpp"
#include "tools.hpp"

#include <LayerShellQt/Window>

#include <QGuiApplication>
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
  paintSession(painter, session_, monitorGeometry_, highlightedGuide_);
}

namespace {

/**
 * The surface editing runs on. Separate from the click-through one because a
 * layer surface that has already been mapped without an input region does not
 * reliably start accepting one.
 */
class EditSurface final : public QWidget {
public:
  EditSurface(QScreen *screen, PersistentOverlay *owner)
      : owner_(owner) {
    monitorGeometry_ = screen ? screen->geometry() : QRect();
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
    paintSession(painter, session_, monitorGeometry_, hovered_);

    const QRectF bounds(rect());
    theme::paintLabel(
        painter,
        QStringLiteral("Editing — drag to move, G cycles a frame's grid, "
                       "Delete removes, Esc done"),
        QPointF(bounds.center().x(), bounds.top() + 30.0),
        theme::Anchor::Centered, bounds);
  }

  void mouseMoveEvent(QMouseEvent *event) override {
    const QPoint layoutPoint = event->position().toPoint() + monitorGeometry_.topLeft();
    if (frameDrag_.index >= 0 && frameDrag_.index < session_.frames.size()) {
      session_.frames[frameDrag_.index].rect =
          dragFrame(session_.frames.at(frameDrag_.index).rect,
                    frameDrag_.handle, layoutPoint - lastDragPoint_);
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
  Session session_;
  QRect monitorGeometry_;
  int hovered_ = -1;
  int dragging_ = -1;
  int hoveredFrame_ = -1;
  FrameHit frameDrag_;
  QPoint lastDragPoint_;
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
  return true;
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
    auto *surface = new EditSurface(screen, this);
    surface->setSession(session_);
    surface->show();
    surface->setFocus(Qt::ActiveWindowFocusReason);
    editSurfaces_.append(surface);
  }
}

QJsonObject PersistentOverlay::handleCommand(const QJsonObject &command) {
  CommandContext context;
  context.editing = editing_;
  QString cursorError;
  context.cursorKnown = probeCursorPosition(context.cursor, cursorError);

  const CommandOutcome outcome =
      applySessionCommand(session_, command, context);
  if (outcome.sessionChanged)
    setSession(outcome.session);
  if (outcome.editingRequested)
    setEditing(outcome.editingValue);
  if (outcome.quitRequested)
    QMetaObject::invokeMethod(qApp, &QCoreApplication::quit,
                              Qt::QueuedConnection);
  return outcome.reply;
}
