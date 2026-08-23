/** @fileoverview Magnifier and colour readout checks. */
#include "loupe-smoke.hpp"

#include "loupe.hpp"
#include "synthetic.hpp"

namespace {
const QColor kPage = QColor(0xff, 0xff, 0xff);
const QColor kCard = QColor(0x20, 0x70, 0xd0);
const QRect kCardRect(100, 80, 120, 60);

QImage cardFrame() {
  return makeSyntheticCapture(QSize(400, 300), 1.0, kPage,
                              {SyntheticShape{kCardRect, kCard, QColor(), 0, 0}})
      .source;
}
} // namespace

bool runColorSampleSmoke(QString &error) {
  const QImage frame = cardFrame();

  const QColor inside = sampleColor(frame, kCardRect.center());
  if (inside != kCard) {
    error = QStringLiteral("Sampled %1 inside the card, expected %2")
                .arg(inside.name(), kCard.name());
    return false;
  }
  const QColor outside = sampleColor(frame, QPoint(10, 10));
  if (outside != kPage) {
    error = QStringLiteral("Sampled %1 on the page, expected %2")
                .arg(outside.name(), kPage.name());
    return false;
  }

  if (formatHex(kCard) != QStringLiteral("#2070d0")) {
    error = QStringLiteral("Hex read \"%1\", expected \"#2070d0\"")
                .arg(formatHex(kCard));
    return false;
  }
  if (formatRgb(kCard) != QStringLiteral("rgb(32, 112, 208)")) {
    error = QStringLiteral("RGB read \"%1\", expected \"rgb(32, 112, 208)\"")
                .arg(formatRgb(kCard));
    return false;
  }

  // A point off the frame has no colour, and must say so rather than return
  // black, which is a colour a screen can legitimately show.
  if (sampleColor(frame, QPoint(-1, 10)).isValid() ||
      sampleColor(frame, QPoint(10, 9999)).isValid() ||
      sampleColor(QImage(), QPoint(0, 0)).isValid()) {
    error = QStringLiteral("An off-frame sample returned a colour");
    return false;
  }
  if (!formatHex(QColor()).isEmpty() || !formatRgb(QColor()).isEmpty()) {
    error = QStringLiteral("An invalid colour was formatted anyway");
    return false;
  }
  return true;
}

bool runLoupeRegionSmoke(QString &error) {
  const QImage frame = cardFrame();

  // An even request must still produce a true middle cell.
  const QImage region = sampleRegion(frame, kCardRect.center(), 8);
  if (region.width() % 2 == 0 || region.width() != region.height()) {
    error = QStringLiteral("Region is %1x%2; it must be square and odd")
                .arg(region.width())
                .arg(region.height());
    return false;
  }
  const int middle = region.width() / 2;
  if (region.pixelColor(middle, middle) != kCard) {
    error = QStringLiteral("Middle cell is %1, expected the sampled %2")
                .arg(region.pixelColor(middle, middle).name(), kCard.name());
    return false;
  }

  // Straddling the card's left edge must show both surfaces, unshifted.
  const QImage straddle =
      sampleRegion(frame, QPoint(kCardRect.left(), kCardRect.center().y()), 9);
  const int mid = straddle.width() / 2;
  if (straddle.pixelColor(mid, mid) != kCard ||
      straddle.pixelColor(mid - 1, mid) != kPage) {
    error = QStringLiteral("Edge straddle gave %1 at the middle and %2 beside "
                           "it, expected card then page")
                .arg(straddle.pixelColor(mid, mid).name(),
                     straddle.pixelColor(mid - 1, mid).name());
    return false;
  }

  // Past the frame edge the loupe must pad rather than wrap or clamp, or it
  // would show pixels from the far side of the screen as neighbours.
  const QImage corner = sampleRegion(frame, QPoint(0, 0), 5);
  const int cornerMid = corner.width() / 2;
  if (corner.pixelColor(cornerMid, cornerMid) != kPage) {
    error = QStringLiteral("Corner sample lost its centre pixel");
    return false;
  }
  if (corner.pixelColor(0, 0) == kPage) {
    error = QStringLiteral("Off-frame padding was filled with frame content");
    return false;
  }

  if (!sampleRegion(frame, QPoint(0, 0), 0).isNull()) {
    error = QStringLiteral("A zero-cell region produced an image");
    return false;
  }
  return true;
}

bool runLoupePlacementSmoke(QString &error) {
  const QRectF bounds(0, 0, 400, 300);
  const qreal size = 100.0;

  // Away from any edge the loupe sits down-right, clear of the cursor.
  const QRectF middle = loupePlacement(QPointF(150, 150), bounds, size);
  if (middle.left() <= 150 || middle.top() <= 150) {
    error = QStringLiteral("Loupe at 150,150 landed at %1,%2; it should sit "
                           "below and right of the cursor")
                .arg(middle.left())
                .arg(middle.top());
    return false;
  }

  // Near the bottom-right it must flip rather than hang off the screen.
  const QRectF corner = loupePlacement(QPointF(395, 295), bounds, size);
  if (!bounds.contains(corner)) {
    error = QStringLiteral("Loupe at the corner escaped the screen: %1,%2 %3x%4")
                .arg(corner.left())
                .arg(corner.top())
                .arg(corner.width())
                .arg(corner.height());
    return false;
  }

  // Every corner must stay inside, including where neither side has room.
  const QVector<QPointF> corners = {{0, 0}, {399, 0}, {0, 299}, {399, 299},
                                    {200, 0}, {0, 150}};
  for (const QPointF &at : corners) {
    const QRectF placed = loupePlacement(at, bounds, size);
    if (!bounds.contains(placed)) {
      error = QStringLiteral("Loupe escaped the screen for cursor %1,%2")
                  .arg(at.x())
                  .arg(at.y());
      return false;
    }
  }
  return true;
}
