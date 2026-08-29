/** @fileoverview Declares the frozen-frame measuring overlay. */
#pragma once

#include "capture.hpp"
#include "edges.hpp"
#include "live.hpp"
#include "loupe.hpp"
#include "measure.hpp"
#include "session.hpp"
#include "settings.hpp"

#include <QPointF>
#include <QRectF>
#include <QVector>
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
   * Seeds the cursor and takes the first look at the screen. Call once, before
   * entering the event loop.
   */
  void start();

  /**
   * Whether the screen has been frozen. Measuring happens over the live screen
   * by default; freezing is for content that will not hold still.
   */
  [[nodiscard]] bool frozen() const { return !capture_.source.isNull(); }
  /** Freezes or thaws, capturing the whole monitor on the way in. */
  void setFrozen(bool frozen);

  [[nodiscard]] const CaptureData &captureData() const { return capture_; }
  /** Cursor position in widget (logical) coordinates. */
  [[nodiscard]] QPointF cursorPosition() const { return cursor_; }
  /** The element currently under the cursor. */
  [[nodiscard]] SnapResult hovered() const { return hovered_; }
  /** The measurement being kept on screen, if any. */
  [[nodiscard]] SnapResult held() const { return held_; }
  /** The clear space around the shown element, when gaps are on. */
  [[nodiscard]] GapResult gaps() const { return gaps_; }
  [[nodiscard]] bool gapsShown() const { return showGaps_; }
  /** Both ends of the ruler in device pixels, empty when there is none. */
  [[nodiscard]] bool rulerValid() const { return rulerValid_; }
  [[nodiscard]] QPoint rulerFrom() const { return rulerFrom_; }
  [[nodiscard]] QPoint rulerTo() const { return rulerTo_; }
  /** The ruler's length as shown, or empty when there is no ruler. */
  [[nodiscard]] QString currentRuler() const;
  /** The frame colour under the cursor. */
  [[nodiscard]] QColor currentColor() const;
  [[nodiscard]] bool loupeShown() const { return showLoupe_; }
  [[nodiscard]] int loupeZoom() const { return loupeZoom_; }
  /** Colours collected with C, newest last. */
  [[nodiscard]] QVector<QColor> swatches() const { return swatches_; }
  [[nodiscard]] bool crosshairShown() const { return showCrosshair_; }
  [[nodiscard]] bool keysShown() const { return showKeys_; }
  [[nodiscard]] ColorVision colorVision() const { return colorVision_; }
  /**
   * Measurements kept on screen by Space. They live in the session alongside
   * guides, so a measuring session can be left and come back to.
   */
  [[nodiscard]] QVector<Measurement> pinned() const {
    return session_.measurements;
  }
  /**
   * Guides are the same objects the persistent tools show, stored in layout
   * coordinates and shared through the session file. A guide dropped while
   * measuring is still there afterwards, and the other way round.
   */
  [[nodiscard]] QVector<Guide> guides() const { return session_.guides; }
  /** True when anything at all has been put on the frame. */
  [[nodiscard]] bool hasMarks() const;
  /** Every measurement on screen, as the text Enter copies. */
  [[nodiscard]] QString summaryText() const;
  /** The frame with its marks, at capture resolution, as Shift+Enter saves. */
  [[nodiscard]] QImage renderAnnotated();
  /** The last thing copied, for reporting and for tests. */
  [[nodiscard]] QString lastCopied() const { return lastCopied_; }
  [[nodiscard]] Tolerance tolerance() const { return tolerance_; }
  void setTolerance(Tolerance tolerance);
  /** Adopts the saved preferences. Call before showing. */
  void applySettings(const Settings &settings);
  [[nodiscard]] Unit unit() const { return unit_; }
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
  void seedCursorFromPointer();
  /**
   * Pixels covering the cursor, and the device coordinate of their top-left.
   * Frozen sessions read the captured frame; live ones read a tile fetched on
   * demand. Everything that measures goes through here so neither path is a
   * special case.
   */
  [[nodiscard]] bool pixelsAround(QPoint deviceCursor, QImage &image,
                                  QPoint &origin);
  /** Pixels covering a whole rect, widening the grab when it exceeds a tile. */
  [[nodiscard]] bool pixelsCovering(const QRect &deviceRect, QImage &image,
                                    QPoint &origin);
  /**
   * Measures at a point, reading more of the screen when the first look was
   * not enough. A live session holds only a tile, and an element larger than
   * that would otherwise be reported as unbounded.
   */
  [[nodiscard]] SnapResult snapAt(QPoint deviceCursor);
  void updateHover();
  void updateGaps();
  /** The axis a ruler is measuring along, from its dominant direction. */
  [[nodiscard]] static Qt::Orientation rulerAxis(QPoint from, QPoint to);
  [[nodiscard]] QPoint devicePointFor(const QPointF &logicalPoint) const;
  /** The measurement to draw: the held one if there is one, else the hover. */
  [[nodiscard]] SnapResult displayed() const;
  /** Widget-space rect covering the given inclusive device-pixel rect. */
  [[nodiscard]] QRectF logicalRectFor(const QRect &deviceRect) const;
  [[nodiscard]] QRect deviceRectFor(const QRectF &logicalRect) const;
  /** Device pixels of this monitor to layout coordinates, and back. */
  [[nodiscard]] QRect toLayoutRect(const QRect &deviceRect) const;
  [[nodiscard]] QRect toDeviceRect(const QRect &layoutRect) const;
  [[nodiscard]] QString hintText() const;

  /** Everything the overlay shows, in one place so the widget and the
   * headless render can never drift apart. */
  void paintEverything(QPainter &painter);
  void paintFrozenFrame(QPainter &painter);
  /** Every mark that belongs in an exported image, in draw order. */
  void paintMarks(QPainter &painter, const QRectF &bounds);
  void paintMeasurement(QPainter &painter, const QRectF &bounds);
  void paintDragRect(QPainter &painter);
  void paintRuler(QPainter &painter, const QRectF &bounds);
  void paintGaps(QPainter &painter, const QRectF &bounds);
  void paintGuides(QPainter &painter, const QRectF &bounds);
  void paintCrosshair(QPainter &painter, const QRectF &bounds);
  void paintPins(QPainter &painter, const QRectF &bounds);
  void paintLoupePanel(QPainter &painter);
  void copyColor(bool asRgb);
  void addGuide(Qt::Orientation orientation);
  /** Writes the session to disk and tells any running tools. */
  void persistSession();
  void pinCurrent();
  /** Moves the held measurement, or every guide under the cursor, by a step. */
  void nudge(QPoint step);
  /** Whether snapping is suspended, for measuring textured content raw. */
  [[nodiscard]] bool snappingSuspended() const { return suspendSnapping_; }
  void clearMarks();
  /** OCRs the measured region and copies what it says. */
  void readText();
  void copySummary();
  void saveAnnotated();
  void paintDimensions(QPainter &painter, const QRectF &box,
                       const QRect &deviceRect, const QRectF &bounds);
  void paintHint(QPainter &painter);
  /** The full key list, shown on demand rather than crowding the screen. */
  void paintKeyCard(QPainter &painter);
  void setStatus(QString status);

  CaptureData capture_;
  QPointF cursor_;
  SnapResult hovered_;
  SnapResult held_;
  bool dragging_ = false;
  /** A drag begun with Shift measures a distance instead of framing a region. */
  bool rulerDragging_ = false;
  QPointF dragOrigin_;
  QPointF dragCurrent_;
  QPoint rulerFrom_;
  QPoint rulerTo_;
  bool rulerValid_ = false;
  bool showGaps_ = false;
  GapResult gaps_;
  bool showLoupe_ = false;
  int loupeZoom_ = kLoupeZoom;
  int exportPadding_ = 48;
  /** Every colour copied this session, so a palette can be gathered. */
  QVector<QColor> swatches_;
  bool showCrosshair_ = false;
  bool showKeys_ = false;
  /** Ctrl measures raw: some content has no edges worth snapping to. */
  bool suspendSnapping_ = false;
  /** A held measurement being dragged to a new place. */
  bool movingHeld_ = false;
  QPoint moveAnchor_;
  ColorVision colorVision_ = ColorVision::Normal;
  Session session_;
  QString lastCopied_;
  Tolerance tolerance_ = kDefaultTolerance;
  Unit unit_ = Unit::DevicePixels;
  bool started_ = false;
  QString status_;
  LiveCapture live_;
};
