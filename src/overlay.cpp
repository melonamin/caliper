/** @fileoverview The frozen-frame measuring overlay. */
#include "overlay.hpp"

#include "theme.hpp"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QtConcurrent/QtConcurrentRun>

namespace {
constexpr const char *kIdleHint = "Esc  quit";
}

CaliperOverlay::CaliperOverlay(CaptureData capture, QWidget *parent)
    : QWidget(parent), capture_(std::move(capture)),
      status_(QString::fromLatin1(kIdleHint)) {
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
  setAttribute(Qt::WA_OpaquePaintEvent, true);
  setCursor(Qt::CrossCursor);

  connect(&captureWatcher_, &QFutureWatcher<CaptureJob>::finished, this, [this] {
    const CaptureJob job = captureWatcher_.result();
    busy_ = false;
    if (job.ok) {
      capture_ = job.capture;
      setStatus(QString::fromLatin1(kIdleHint));
    } else {
      setStatus(job.error);
    }
    update();
    emit captureReady(job.ok, job.error);
  });
}

CaliperOverlay::~CaliperOverlay() {
  if (captureWatcher_.isRunning())
    captureWatcher_.waitForFinished();
}

void CaliperOverlay::startCapture() {
  if (captureStarted_)
    return;
  captureStarted_ = true;
  busy_ = true;
  setStatus(QStringLiteral("Capturing…"));

  const MonitorInfo monitor = capture_.monitor;
  captureWatcher_.setFuture(QtConcurrent::run([monitor] {
    CaptureJob job;
    job.ok = captureMonitorPixels(monitor, job.capture, job.error);
    return job;
  }));
}

void CaliperOverlay::setStatus(QString status) {
  if (status_ == status)
    return;
  status_ = std::move(status);
  update();
}

void CaliperOverlay::keyPressEvent(QKeyEvent *event) {
  if (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Q) {
    event->accept();
    QCoreApplication::quit();
    return;
  }
  QWidget::keyPressEvent(event);
}

void CaliperOverlay::mouseMoveEvent(QMouseEvent *event) {
  cursor_ = event->position();
  update();
  QWidget::mouseMoveEvent(event);
}

void CaliperOverlay::paintEvent(QPaintEvent *) {
  QPainter painter(this);
  paintFrozenFrame(painter);
  if (busy_)
    paintWaiting(painter);
  paintHint(painter);
}

void CaliperOverlay::paintFrozenFrame(QPainter &painter) {
  if (capture_.preview.isNull()) {
    painter.fillRect(rect(), QColor(0x0d, 0x0e, 0x12));
    return;
  }
  painter.drawImage(rect(), capture_.preview);
  painter.fillRect(rect(), theme::scrim());
}

void CaliperOverlay::paintWaiting(QPainter &painter) {
  theme::paintLabel(painter, QStringLiteral("Capturing…"),
                    QRectF(rect()).center(), theme::Anchor::Centered,
                    QRectF(rect()));
}

void CaliperOverlay::paintHint(QPainter &painter) {
  if (status_.isEmpty())
    return;
  const QRectF bounds(rect());
  theme::paintLabel(painter, status_,
                    QPointF(bounds.center().x(), bounds.bottom() - 28.0),
                    theme::Anchor::Centered, bounds);
}

QImage CaliperOverlay::renderCurrentOutput() {
  QImage output(size(), QImage::Format_RGB32);
  output.fill(Qt::black);
  QPainter painter(&output);
  paintFrozenFrame(painter);
  if (busy_)
    paintWaiting(painter);
  paintHint(painter);
  painter.end();
  return output;
}
