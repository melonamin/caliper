/** @fileoverview Declares the frozen-frame measuring overlay. */
#pragma once

#include "capture.hpp"
#include "edges.hpp"
#include "measure.hpp"

#include <QFutureWatcher>
#include <QPointF>
#include <QRectF>
#include <QWidget>

class QKeyEvent;
class QMouseEvent;
class QPainter;
class QPaintEvent;
class QWheelEvent;

/**
 * Caliper's single surface. It paints the captured frame at logical size, so
 * the screen appears untouched, and every mark is drawn on top of that still.
 * All measurement arithmetic happens in the capture's device pixels; only
 * painting and input use widget coordinates.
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
  /** The element currently under the cursor. */
  [[nodiscard]] SnapResult hovered() const { return hovered_; }
  /** The measurement being kept on screen, if any. */
  [[nodiscard]] SnapResult held() const { return held_; }
  [[nodiscard]] int tolerance() const { return tolerance_; }
  void setTolerance(int tolerance);
  [[nodiscard]] Unit unit() const { return unit_; }
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] QString status() const { return status_; }
  /** The text of the measurement on show, or empty when there is none. */
  [[nodiscard]] QString currentMeasurement() const;

  /** Renders the overlay exactly as painted, for headless verification. */
  [[nodiscard]] QImage renderCurrentOutput();

protected:
  void keyPressEvent(QKeyEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void paintEvent(QPaintEvent *event) override;
  void wheelEvent(QWheelEvent *event) override;

private:
  struct CaptureJob {
    bool ok = false;
    CaptureData capture;
    QString error;
  };

  void updateHover();
  /** The measurement to draw: the held one if there is one, else the hover. */
  [[nodiscard]] SnapResult displayed() const;
  /** Widget-space rect covering the given inclusive device-pixel rect. */
  [[nodiscard]] QRectF logicalRectFor(const QRect &deviceRect) const;
  [[nodiscard]] QRect deviceRectFor(const QRectF &logicalRect) const;
  [[nodiscard]] QString hintText() const;

  void paintFrozenFrame(QPainter &painter);
  void paintMeasurement(QPainter &painter);
  void paintDragRect(QPainter &painter);
  void paintDimensions(QPainter &painter, const QRectF &box,
                       const QRect &deviceRect);
  void paintHint(QPainter &painter);
  void paintWaiting(QPainter &painter);
  void setStatus(QString status);

  CaptureData capture_;
  QPointF cursor_;
  SnapResult hovered_;
  SnapResult held_;
  bool dragging_ = false;
  QPointF dragOrigin_;
  QPointF dragCurrent_;
  int tolerance_ = kDefaultTolerance;
  Unit unit_ = Unit::DevicePixels;
  bool busy_ = false;
  bool captureStarted_ = false;
  QString status_;
  QFutureWatcher<CaptureJob> captureWatcher_;
};
