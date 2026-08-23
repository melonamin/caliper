/** @fileoverview Edge detection checks over frames with known geometry. */
#include "edges-smoke.hpp"

#include "edges.hpp"
#include "synthetic.hpp"

#include <QLinearGradient>
#include <QPainter>
#include <QStringList>
#include <QVector>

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

  // Each step must actually be a step, or two of the four would behave alike
  // and the cycle would appear to skip one.
  const QVector<Tolerance> steps = {Tolerance::Off, Tolerance::Low,
                                    Tolerance::Medium, Tolerance::High};
  for (int i = 1; i < steps.size(); ++i) {
    if (toleranceThreshold(steps.at(i)) <= toleranceThreshold(steps.at(i - 1))) {
      error = QStringLiteral("%1 is not looser than %2")
                  .arg(toleranceName(steps.at(i)),
                       toleranceName(steps.at(i - 1)));
      return false;
    }
  }

  // Cycling visits every step and comes back round.
  Tolerance cycling = Tolerance::Off;
  QVector<Tolerance> seen;
  for (int i = 0; i < 4; ++i) {
    cycling = nextTolerance(cycling);
    seen.append(cycling);
  }
  if (seen.size() != 4 || seen.last() != Tolerance::Off) {
    error = QStringLiteral("Cycling tolerance did not return to the start");
    return false;
  }
  for (const Tolerance step : steps) {
    if (!seen.contains(step)) {
      error = QStringLiteral("Cycling skipped %1").arg(toleranceName(step));
      return false;
    }
    // Names round-trip, since they are what the command line speaks.
    bool ok = false;
    if (toleranceFromName(toleranceName(step), &ok) != step || !ok) {
      error = QStringLiteral("%1 did not survive a name round trip")
                  .arg(toleranceName(step));
      return false;
    }
  }
  bool parsed = true;
  if (toleranceFromName(QStringLiteral("wibble"), &parsed) != kDefaultTolerance ||
      parsed) {
    error = QStringLiteral("An unknown tolerance name was not refused");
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
  const SnapResult tight = snapRect(gradient, kCard.center(), Tolerance::Off);
  const SnapResult loose = snapRect(gradient, kCard.center(), Tolerance::High);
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

namespace {

// Three cards on a page, with gaps chosen so every asserted number is a round
// one: A sits 60px left of B, and 40px below C.
const QRect kCardA(60, 80, 80, 60);   // x 60..139, y 80..139
const QRect kCardB(200, 80, 80, 60);  // x 200..279
const QRect kCardC(60, 20, 80, 20);   // y 20..39

QImage neighboursFrame() {
  return makeSyntheticCapture(
             QSize(400, 300), 1.0, kPageWhite,
             {SyntheticShape{kCardA, kCardBlue, QColor(), 0, 0},
              SyntheticShape{kCardB, kCardBlue, QColor(), 0, 0},
              SyntheticShape{kCardC, kCardBlue, QColor(), 0, 0}})
      .source;
}

} // namespace

bool runMeasureGapsSmoke(QString &error) {
  const QImage frame = neighboursFrame();
  const GapResult gaps = measureGaps(frame, kCardA, kDefaultTolerance);
  if (!gaps.valid) {
    error = QStringLiteral("Gaps around card A were not measured");
    return false;
  }

  // A's right edge is at 139 and B starts at 200, so the clear space is 60.
  if (!gaps.rightFound || gaps.right != 60) {
    error = QStringLiteral("Right gap is %1 (found %2), expected 60 found")
                .arg(gaps.right)
                .arg(gaps.rightFound);
    return false;
  }
  // C ends at 39 and A starts at 80, so 40 of clear space above.
  if (!gaps.topFound || gaps.top != 40) {
    error = QStringLiteral("Top gap is %1 (found %2), expected 40 found")
                .arg(gaps.top)
                .arg(gaps.topFound);
    return false;
  }
  // Nothing lies left of or below A, so those runs reach the frame and must
  // be reported as not found rather than as a measurement.
  if (gaps.leftFound || gaps.bottomFound) {
    error = QStringLiteral("Open sides claimed an edge: left found %1, "
                           "bottom found %2")
                .arg(gaps.leftFound)
                .arg(gaps.bottomFound);
    return false;
  }

  // Measuring from B must give the same 60 back, from the other direction.
  const GapResult fromB = measureGaps(frame, kCardB, kDefaultTolerance);
  if (!fromB.leftFound || fromB.left != 60) {
    error = QStringLiteral("Gap measured from B is %1 (found %2), expected 60")
                .arg(fromB.left)
                .arg(fromB.leftFound);
    return false;
  }

  if (measureGaps(QImage(), kCardA, kDefaultTolerance).valid) {
    error = QStringLiteral("A null frame produced gaps");
    return false;
  }
  if (measureGaps(frame, QRect(), kDefaultTolerance).valid) {
    error = QStringLiteral("An empty element produced gaps");
    return false;
  }
  return true;
}

bool runSnapEndpointSmoke(QString &error) {
  const QImage frame = neighboursFrame();
  const int row = kCardA.center().y();

  // Five pixels short of B's left edge, with room to reach it.
  const QPoint snapped =
      snapEndpoint(frame, QPoint(195, row), Qt::Horizontal, 12, kDefaultTolerance);
  if (snapped != QPoint(200, row)) {
    error = QStringLiteral("Endpoint snapped to %1,%2, expected 200,%3")
                .arg(snapped.x())
                .arg(snapped.y())
                .arg(row);
    return false;
  }

  // Five pixels *inside* B, where the nearest edge lies backward and the next
  // one forward is out of reach. Searching forward only would leave the point
  // where it was, so this is what proves the search runs both ways.
  const QPoint backward =
      snapEndpoint(frame, QPoint(205, row), Qt::Horizontal, 12, kDefaultTolerance);
  if (backward != QPoint(200, row)) {
    error = QStringLiteral("Endpoint inside B snapped to %1,%2, expected "
                           "200,%3 — the nearest edge is behind it")
                .arg(backward.x())
                .arg(backward.y())
                .arg(row);
    return false;
  }

  // Mid-gap with a short reach has nothing to snap to and must stay put,
  // rather than being dragged to a far edge the user did not aim at.
  const QPoint stranded =
      snapEndpoint(frame, QPoint(170, row), Qt::Horizontal, 5, kDefaultTolerance);
  if (stranded != QPoint(170, row)) {
    error = QStringLiteral("Endpoint with no edge nearby moved to %1,%2")
                .arg(stranded.x())
                .arg(stranded.y());
    return false;
  }

  // The vertical axis must snap rows, not columns.
  const QPoint vertical = snapEndpoint(frame, QPoint(kCardA.center().x(), 76),
                                       Qt::Vertical, 12, kDefaultTolerance);
  if (vertical != QPoint(kCardA.center().x(), 80)) {
    error = QStringLiteral("Vertical endpoint snapped to %1,%2, expected %3,80")
                .arg(vertical.x())
                .arg(vertical.y())
                .arg(kCardA.center().x());
    return false;
  }

  // Snapping must never move a point along the axis it is not working on.
  if (vertical.x() != kCardA.center().x() || snapped.y() != row) {
    error = QStringLiteral("Snapping moved the point off its axis");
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
      scanToEdge(frame, QPoint(0, 0), QPoint(-1, 0), toleranceThreshold(Tolerance::Low));
  if (offEdge.found) {
    error = QStringLiteral("Scanning off the frame reported an edge");
    return false;
  }
  return true;
}
