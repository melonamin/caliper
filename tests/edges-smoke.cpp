/** @fileoverview Edge detection checks over frames with known geometry. */
#include "edges-smoke.hpp"

#include "edges.hpp"
#include "synthetic.hpp"

#include <QLinearGradient>
#include <QPainter>
#include <QStringList>

namespace {

const QColor kPageWhite = QColor(0xff, 0xff, 0xff);
const QColor kCardBlue = QColor(0x20, 0x70, 0xd0);

/** The nominal card every check measures against, in device pixels. */
const QRect kCard(100, 80, 120, 60);

QString describe(const QRect &rect) {
  return QStringLiteral("%1,%2 %3x%4")
      .arg(rect.x())
      .arg(rect.y())
      .arg(rect.width())
      .arg(rect.height());
}

bool expectRect(const QRect &actual, const QRect &expected, int slack,
                const QString &what, QString &error) {
  const bool ok = std::abs(actual.left() - expected.left()) <= slack &&
                  std::abs(actual.top() - expected.top()) <= slack &&
                  std::abs(actual.width() - expected.width()) <= slack * 2 &&
                  std::abs(actual.height() - expected.height()) <= slack * 2;
  if (!ok) {
    error = QStringLiteral("%1: got %2, expected %3 (slack %4px)")
                .arg(what, describe(actual), describe(expected))
                .arg(slack);
  }
  return ok;
}

QImage crispFrame() {
  return makeSyntheticCapture(QSize(400, 300), 1.0, kPageWhite,
                              {SyntheticShape{kCard, kCardBlue, QColor(), 0, 0}})
      .source;
}

/** A card whose fill drifts across its width, as a real gradient button does. */
QImage gradientFrame() {
  QImage frame(400, 300, QImage::Format_RGB32);
  frame.fill(kPageWhite);
  QPainter painter(&frame);
  QLinearGradient gradient(kCard.left(), 0, kCard.right(), 0);
  gradient.setColorAt(0.0, QColor(0x20, 0x70, 0xd0));
  gradient.setColorAt(1.0, QColor(0x60, 0xb0, 0xf0));
  painter.fillRect(kCard, gradient);
  painter.end();
  return frame;
}

} // namespace

bool runEdgePrimitivesSmoke(QString &error) {
  if (channelDelta(qRgb(0, 0, 0), qRgb(0, 0, 0)) != 0) {
    error = QStringLiteral("Identical pixels reported a non-zero delta");
    return false;
  }
  if (channelDelta(qRgb(0, 0, 0), qRgb(255, 255, 255)) != 255) {
    error = QStringLiteral("Black against white did not report 255");
    return false;
  }
  // The largest single-channel difference decides, so a pure blue shift reads
  // as strongly as a full greyscale one.
  if (channelDelta(qRgb(10, 10, 10), qRgb(10, 10, 200)) != 190) {
    error = QStringLiteral("Single-channel delta was not the maximum channel");
    return false;
  }

  if (toleranceThreshold(0) >= toleranceThreshold(100)) {
    error = QStringLiteral("Raising tolerance did not raise the threshold");
    return false;
  }
  if (toleranceThreshold(-50) != toleranceThreshold(0) ||
      toleranceThreshold(500) != toleranceThreshold(100)) {
    error = QStringLiteral("Out-of-range tolerance was not clamped");
    return false;
  }
  return true;
}

bool runSnapRectSmoke(QString &error) {
  const QImage frame = crispFrame();

  // Hovering anywhere inside a flat element must report that element exactly.
  const QVector<QPoint> seeds = {kCard.center(),
                                 kCard.topLeft() + QPoint(2, 2),
                                 kCard.bottomRight() - QPoint(2, 2)};
  for (const QPoint &seed : seeds) {
    const SnapResult snapped = snapRect(frame, seed, kDefaultTolerance);
    if (!snapped.valid) {
      error = QStringLiteral("No result for seed %1,%2")
                  .arg(seed.x())
                  .arg(seed.y());
      return false;
    }
    if (!snapped.enclosed()) {
      error = QStringLiteral("Seed %1,%2 did not report a closed element")
                  .arg(seed.x())
                  .arg(seed.y());
      return false;
    }
    if (!expectRect(snapped.rect, kCard, 0,
                    QStringLiteral("Seed %1,%2")
                        .arg(seed.x())
                        .arg(seed.y()),
                    error))
      return false;
  }

  // Hovering the page instead reports the surrounding surface, and must say
  // it never met an edge, so the overlay can decline to draw a measurement.
  const SnapResult page = snapRect(frame, QPoint(20, 20), kDefaultTolerance);
  if (page.enclosed()) {
    error = QStringLiteral("Empty background was reported as a closed element");
    return false;
  }
  if (page.leftFound || page.topFound) {
    error = QStringLiteral("Background scan claimed an edge at the frame border");
    return false;
  }
  return true;
}

bool runSnapToleranceSmoke(QString &error) {
  // Antialiased edges may land a pixel soft, but not more.
  const QImage soft =
      makeSyntheticCapture(QSize(400, 300), 1.0, kPageWhite,
                           {SyntheticShape{kCard, kCardBlue, QColor(), 0, 3}})
          .source;
  const SnapResult feathered = snapRect(soft, kCard.center(), kDefaultTolerance);
  if (!expectRect(feathered.rect, kCard, 3,
                  QStringLiteral("Feathered card"), error))
    return false;

  // A gradient fill is where tolerance earns its keep: at zero the scan stops
  // inside the element, and raising it walks the drift to the real edge.
  const QImage gradient = gradientFrame();
  const SnapResult tight = snapRect(gradient, kCard.center(), 0);
  const SnapResult loose = snapRect(gradient, kCard.center(), 70);
  if (tight.rect.width() >= kCard.width()) {
    error = QStringLiteral("Zero tolerance should stop inside a gradient fill, "
                           "but reported %1")
                .arg(describe(tight.rect));
    return false;
  }
  if (!expectRect(loose.rect, kCard, 2,
                  QStringLiteral("Gradient card at tolerance 70"), error))
    return false;
  if (loose.rect.width() <= tight.rect.width()) {
    error = QStringLiteral("Raising tolerance did not widen the gradient "
                           "result: %1 then %2")
                .arg(describe(tight.rect), describe(loose.rect));
    return false;
  }
  return true;
}

bool runSnapToBoundsSmoke(QString &error) {
  const QImage frame = crispFrame();

  // A box drawn generously around the card must land on the card.
  const SnapResult generous =
      snapToBounds(frame, kCard.adjusted(-40, -30, 40, 30), kDefaultTolerance);
  if (!generous.valid) {
    error = QStringLiteral("A generous box around the card produced no result");
    return false;
  }
  if (!expectRect(generous.rect, kCard, 0, QStringLiteral("Generous box"),
                  error))
    return false;

  // The same must hold when the drawn box is wildly out of proportion, which
  // is what a quick drag actually looks like.
  const SnapResult lopsided =
      snapToBounds(frame, QRect(20, 10, 340, 260), kDefaultTolerance);
  if (!expectRect(lopsided.rect, kCard, 0, QStringLiteral("Lopsided box"),
                  error))
    return false;

  // A box over blank page has nothing to snap to and must say so rather than
  // inventing a rectangle from noise.
  const SnapResult empty =
      snapToBounds(frame, QRect(10, 200, 60, 60), kDefaultTolerance);
  if (empty.leftFound || empty.rightFound || empty.topFound ||
      empty.bottomFound) {
    error = QStringLiteral("A box over blank page claimed to find an edge");
    return false;
  }
  return true;
}

bool runEdgeGuardSmoke(QString &error) {
  const QImage empty;
  if (snapRect(empty, QPoint(0, 0), kDefaultTolerance).valid) {
    error = QStringLiteral("A null frame produced a result");
    return false;
  }
  if (snapToBounds(empty, QRect(0, 0, 10, 10), kDefaultTolerance).valid) {
    error = QStringLiteral("A null frame produced bounds");
    return false;
  }

  const QImage frame = crispFrame();
  if (snapRect(frame, QPoint(-5, 10), kDefaultTolerance).valid) {
    error = QStringLiteral("A seed outside the frame produced a result");
    return false;
  }
  if (snapRect(frame, QPoint(9999, 9999), kDefaultTolerance).valid) {
    error = QStringLiteral("A seed past the frame produced a result");
    return false;
  }
  if (snapToBounds(frame, QRect(), kDefaultTolerance).valid) {
    error = QStringLiteral("An empty box produced a result");
    return false;
  }
  // A one-pixel box has no interior to score and must be refused.
  if (snapToBounds(frame, QRect(100, 80, 1, 1), kDefaultTolerance).valid) {
    error = QStringLiteral("A one-pixel box produced a result");
    return false;
  }

  // Scanning from the frame's own border must terminate, not walk off.
  const EdgeHit offEdge =
      scanToEdge(frame, QPoint(0, 0), QPoint(-1, 0), toleranceThreshold(20));
  if (offEdge.found) {
    error = QStringLiteral("Scanning off the frame reported an edge");
    return false;
  }
  return true;
}
