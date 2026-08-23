/** @fileoverview Declares the frozen-frame measuring overlay. */
#pragma once

#include "capture.hpp"

#include <QFutureWatcher>
#include <QPointF>
#include <QWidget>

class QKeyEvent;
class QMouseEvent;
class QPainter;
class QPaintEvent;

/**
 * Caliper's single surface. It paints the captured frame at logical size, so
 * the screen appears untouched, and every mark is drawn on top of that still.
 * All measurement arithmetic happens in the capture's device pixels; only
 * painting uses widget coordinates.
 */
class CaliperOverlay final : public QWidget {
  Q_OBJECT
public:
  explicit CaliperOverlay(CaptureData capture, QWidget *parent = nullptr);
  ~CaliperOverlay() override;

signals:
  /** Emitted on the GUI thread once the background frame grab lands. */
  void captureReady(bool ok, const QString &error);

public:
  /**
   * Starts the pixel grab in the background. The overlay is already mapped and
   * interactive while it runs, showing a waiting state. Call once, before
   * entering the event loop.
   */
  void startCapture();

  [[nodiscard]] const CaptureData &captureData() const { return capture_; }
  /** Cursor position in widget (logical) coordinates. */
  [[nodiscard]] QPointF cursorPosition() const { return cursor_; }
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] QString status() const { return status_; }

  /** Renders the overlay exactly as painted, for headless verification. */
  [[nodiscard]] QImage renderCurrentOutput();

protected:
  void keyPressEvent(QKeyEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void paintEvent(QPaintEvent *event) override;

private:
  struct CaptureJob {
    bool ok = false;
    CaptureData capture;
    QString error;
  };

  void paintFrozenFrame(QPainter &painter);
  void paintHint(QPainter &painter);
  void paintWaiting(QPainter &painter);
  void setStatus(QString status);

  CaptureData capture_;
  QPointF cursor_;
  bool busy_ = false;
  bool captureStarted_ = false;
  QString status_;
  QFutureWatcher<CaptureJob> captureWatcher_;
};
