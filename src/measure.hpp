/** @fileoverview Declares measurement units and their presentation. */
#pragma once

#include "capture.hpp"

#include <QRect>
#include <QRectF>
#include <QString>

#include <cstdint>

/**
 * What a reported number counts. Device pixels are the frame's own pixels and
 * the default, because that is what "how many pixels wide is this" means. On a
 * scaled display, points are what the application itself laid the element out
 * in, which is the number a designer hands to a developer.
 */
enum class Unit : std::uint8_t { DevicePixels, LogicalPoints };

/** The suffix shown beside a number in each unit. */
[[nodiscard]] QString unitSuffix(Unit unit);

/** Converts a device-pixel rect into the reported unit. */
[[nodiscard]] QRectF reportedRect(const QRect &deviceRect,
                                  const CaptureData &capture, Unit unit);

/**
 * Formats one length, dropping the decimal when the value is whole. Halving a
 * device pixel count for a 2x display can land on a half point, and rounding
 * that away would report two different elements as the same size.
 */
[[nodiscard]] QString formatLength(qreal value, Unit unit);

/** Formats a rect as `W × H` with its unit. */
[[nodiscard]] QString formatSize(const QRect &deviceRect,
                                 const CaptureData &capture, Unit unit);
