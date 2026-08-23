/** @fileoverview Unit-conversion and formatting checks. */
#include "measure-smoke.hpp"

#include "measure.hpp"
#include "synthetic.hpp"

namespace {

bool expectText(const QString &actual, const QString &expected,
                const QString &what, QString &error) {
  if (actual == expected)
    return true;
  error = QStringLiteral("%1: got \"%2\", expected \"%3\"")
              .arg(what, actual, expected);
  return false;
}

} // namespace

bool runMeasureFormatSmoke(QString &error) {
  const CaptureData retina =
      makeSyntheticCapture(QSize(400, 300), 2.0, Qt::white);

  // A 240x120 block of frame pixels is 240x120 px, and 120x60 pt on a 2x
  // display. Reporting the same number for both would be the whole bug this
  // unit distinction exists to prevent.
  const QRect block(200, 160, 240, 120);
  if (!expectText(formatSize(block, retina, Unit::DevicePixels),
                  QStringLiteral("240 × 120 px"),
                  QStringLiteral("Device pixels"), error))
    return false;
  if (!expectText(formatSize(block, retina, Unit::LogicalPoints),
                  QStringLiteral("120 × 60 pt"),
                  QStringLiteral("Logical points"), error))
    return false;

  // An odd device width lands on a half point, which must survive rather than
  // round two different elements into the same reported size.
  const QRect odd(200, 160, 241, 120);
  if (!expectText(formatSize(odd, retina, Unit::LogicalPoints),
                  QStringLiteral("120.5 × 60 pt"),
                  QStringLiteral("Half-point width"), error))
    return false;
  if (!expectText(formatLength(120.5, Unit::LogicalPoints),
                  QStringLiteral("120.5 pt"),
                  QStringLiteral("Half-point length"), error))
    return false;
  if (!expectText(formatLength(64.0, Unit::DevicePixels),
                  QStringLiteral("64 px"), QStringLiteral("Whole length"),
                  error))
    return false;

  // On an unscaled display the two units must agree, or the toggle would
  // appear to change the measurement.
  const CaptureData plain =
      makeSyntheticCapture(QSize(400, 300), 1.0, Qt::white);
  if (!expectText(formatSize(block, plain, Unit::LogicalPoints),
                  QStringLiteral("240 × 120 pt"),
                  QStringLiteral("Unscaled points"), error))
    return false;

  // Axis lengths and diagonals must halve on a 2x display just as sizes do.
  if (qRound(reportedWidth(240, retina, Unit::LogicalPoints)) != 120) {
    error = QStringLiteral("reportedWidth(240) gave %1, expected 120")
                .arg(reportedWidth(240, retina, Unit::LogicalPoints));
    return false;
  }
  if (qRound(reportedWidth(240, retina, Unit::DevicePixels)) != 240) {
    error = QStringLiteral("Device pixels must pass through unchanged");
    return false;
  }
  // A 3-4-5 triangle keeps the expected diagonal exact.
  const qreal diagonal = reportedDistance(QPointF(0, 0), QPointF(600, 800),
                                          retina, Unit::DevicePixels);
  if (qRound(diagonal) != 1000) {
    error = QStringLiteral("Diagonal gave %1, expected 1000").arg(diagonal);
    return false;
  }
  const qreal halved = reportedDistance(QPointF(0, 0), QPointF(600, 800),
                                        retina, Unit::LogicalPoints);
  if (qRound(halved) != 500) {
    error = QStringLiteral("Diagonal in points gave %1, expected 500")
                .arg(halved);
    return false;
  }

  // The reported rect must cover the inclusive pixel run, not just its
  // corners, or every measurement is a pixel short.
  const QRectF reported = reportedRect(block, retina, Unit::LogicalPoints);
  if (qRound(reported.width()) != 120 || qRound(reported.height()) != 60) {
    error = QStringLiteral("reportedRect gave %1x%2, expected 120x60")
                .arg(reported.width())
                .arg(reported.height());
    return false;
  }
  return true;
}
