/** @fileoverview Magnifier and colour readout checks. */
#include "loupe-smoke.hpp"

#include "loupe.hpp"
#include "synthetic.hpp"

#include <QVector>
#include <cmath>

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

bool runColorVisionSmoke(QString &error) {
  const QColor red(0xd0, 0x20, 0x20);
  const QColor green(0x20, 0xd0, 0x20);
  const QColor blue(0x20, 0x20, 0xd0);

  // Normal vision changes nothing at all.
  for (const QColor &colour : {red, green, blue}) {
    if (simulateColorVision(colour, ColorVision::Normal) != colour) {
      error = QStringLiteral("Normal vision altered %1").arg(colour.name());
      return false;
    }
  }

  const auto separation = [](const QColor &a, const QColor &b) {
    return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) +
           std::abs(a.blue() - b.blue());
  };

  // Red-blind and green-blind vision collapses the red-green axis: both
  // colours land with their red and green channels equal, on the yellow-blue
  // axis that is left. They still differ in lightness, which is exactly how
  // such a viewer tells them apart, so a plain distance test would be
  // measuring the wrong thing.
  for (const ColorVision vision :
       {ColorVision::Protanopia, ColorVision::Deuteranopia}) {
    for (const QColor &colour : {red, green}) {
      const QColor seen = simulateColorVision(colour, vision);
      if (std::abs(seen.red() - seen.green()) > 8) {
        error = QStringLiteral("%1 left %2 with red %3 and green %4; the "
                               "red-green axis should be gone")
                    .arg(colorVisionName(vision), colour.name())
                    .arg(seen.red())
                    .arg(seen.green());
        return false;
      }
    }
  }

  // The hue difference between them must go, even though lightness remains.
  const int normalHueGap =
      std::abs(red.hue() - green.hue());
  for (const ColorVision vision :
       {ColorVision::Protanopia, ColorVision::Deuteranopia}) {
    const QColor seenRed = simulateColorVision(red, vision);
    const QColor seenGreen = simulateColorVision(green, vision);
    const int hueGap = std::abs(seenRed.hue() - seenGreen.hue());
    if (hueGap > normalHueGap / 4) {
      error = QStringLiteral("%1 left red and green %2 degrees apart in hue, "
                             "against %3 normally")
                  .arg(colorVisionName(vision))
                  .arg(hueGap)
                  .arg(normalHueGap);
      return false;
    }
  }

  // Blue stays distinct from red for those two, or the simulation would be
  // flattening everything rather than the one axis.
  const int blueGap = separation(simulateColorVision(red, ColorVision::Deuteranopia),
                                 simulateColorVision(blue, ColorVision::Deuteranopia));
  if (blueGap < 100) {
    error = QStringLiteral("Deuteranopia also collapsed red against blue: %1")
                .arg(blueGap);
    return false;
  }

  // Tritanopia confuses blue with green rather than red with green, so it
  // must bring that pair closer while leaving red and green apart.
  const int tritanBlueGreen =
      separation(simulateColorVision(blue, ColorVision::Tritanopia),
                 simulateColorVision(green, ColorVision::Tritanopia));
  if (tritanBlueGreen >= separation(blue, green)) {
    error = QStringLiteral("Tritanopia did not bring blue and green together: "
                           "%1 against %2 normally")
                .arg(tritanBlueGreen)
                .arg(separation(blue, green));
    return false;
  }
  const QColor tritanRed = simulateColorVision(red, ColorVision::Tritanopia);
  const QColor tritanGreen = simulateColorVision(green, ColorVision::Tritanopia);
  if (separation(tritanRed, tritanGreen) < 150) {
    error = QStringLiteral("Tritanopia also collapsed red against green: %1")
                .arg(separation(tritanRed, tritanGreen));
    return false;
  }

  // Grey has no hue to lose, so every simulation must leave it about where it
  // was; a shifted grey would mean the matrices are not energy preserving.
  const QColor grey(0x80, 0x80, 0x80);
  for (const ColorVision vision :
       {ColorVision::Protanopia, ColorVision::Deuteranopia,
        ColorVision::Tritanopia}) {
    const QColor shifted = simulateColorVision(grey, vision);
    if (separation(shifted, grey) > 24) {
      error = QStringLiteral("%1 moved neutral grey to %2")
                  .arg(colorVisionName(vision), shifted.name());
      return false;
    }
  }

  // Cycling visits every mode and comes back round.
  ColorVision vision = ColorVision::Normal;
  QVector<ColorVision> seen;
  for (int i = 0; i < 4; ++i) {
    vision = nextColorVision(vision);
    seen.append(vision);
  }
  if (seen.size() != 4 || seen.last() != ColorVision::Normal ||
      !seen.contains(ColorVision::Protanopia) ||
      !seen.contains(ColorVision::Deuteranopia) ||
      !seen.contains(ColorVision::Tritanopia)) {
    error = QStringLiteral("Cycling did not visit every mode and return");
    return false;
  }

  if (!simulateColorVision(QColor(), ColorVision::Protanopia).isValid() ==
      false) {
    error = QStringLiteral("An invalid colour was given a value");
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
