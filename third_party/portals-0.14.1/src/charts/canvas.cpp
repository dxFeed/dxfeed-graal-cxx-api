// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <new>
#include <portals/canvas.hpp>

namespace portals {
namespace {
template <class Rect> bool validRasterRect(const Rect &rect) noexcept {
  if (rect.width < 0 || rect.height < 0) {
    return false;
  }

  const auto right = static_cast<std::int64_t>(rect.x) + rect.width;
  const auto bottom = static_cast<std::int64_t>(rect.y) + rect.height;

  return right <= std::numeric_limits<std::int32_t>::max() && bottom <= std::numeric_limits<std::int32_t>::max();
}

bool hasRasterMetrics(const RasterPaintGeometry &geometry) noexcept {
  return geometry.units_per_cell.width > 0 && geometry.units_per_cell.height > 0 && geometry.revision != 0 &&
         geometry.resource_domain != 0 &&
         (geometry.provenance == RasterGeometryProvenance::NEGOTIATED ||
          geometry.provenance == RasterGeometryProvenance::EXPLICIT_OVERRIDE);
}

CanvasPixelRect rasterIntersection(CanvasPixelRect destination, CellRect clip, CanvasPixelSize units) noexcept {
  // Cell bounds can exceed int32 graphics coordinates. Intersect in int64 before
  // narrowing: every nonempty result is contained in the validated destination.
  const auto left = std::max<std::int64_t>(destination.x, static_cast<std::int64_t>(clip.origin().x) * units.width);
  const auto top = std::max<std::int64_t>(destination.y, static_cast<std::int64_t>(clip.origin().y) * units.height);
  const auto right = std::min<std::int64_t>(static_cast<std::int64_t>(destination.x) + destination.width,
                                            static_cast<std::int64_t>(clip.right()) * units.width);
  const auto bottom = std::min<std::int64_t>(static_cast<std::int64_t>(destination.y) + destination.height,
                                             static_cast<std::int64_t>(clip.bottom()) * units.height);

  if (left >= right || top >= bottom) {
    return {};
  }

  return {static_cast<std::int32_t>(left), static_cast<std::int32_t>(top), static_cast<std::int32_t>(right - left),
          static_cast<std::int32_t>(bottom - top)};
}
} // namespace

Canvas::Canvas(PaintContext &context, CellRect clip, const GraphemeText *brush) noexcept
    : context_(context), clip_(clip), brush_(brush) {
}

std::expected<void, TreeError> Canvas::point(CellPoint position, CellStyle style) {
  if (brush_ && (brush_->graphemes().size() != 1 || brush_->graphemes()[0].cells != 1)) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  if (!clip_.contains(position)) {
    return {};
  }

  if (brush_) {
    const std::array<RenderCommand, 1> commands{TextCommand{position, *brush_, clip_, style}};

    return context_.submit(commands);
  }

  const auto area = CellRect::from(position, {1, 1});

  if (!area) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  const std::array<RenderCommand, 1> commands{FillCommand{*area, clip_, style}};

  return context_.submit(commands);
}

std::expected<void, TreeError> Canvas::line(CellPoint first, CellPoint last, CellStyle style) {
  const auto dx = static_cast<std::int64_t>(last.x) - first.x;
  const auto dy = static_cast<std::int64_t>(last.y) - first.y;

  const auto steps = std::max(std::abs(dx), std::abs(dy));

  if (steps == 0) {
    return point(first, style);
  }

  if (clip_.size().width == 0 || clip_.size().height == 0) {
    return {};
  }

  // Restrict iteration before rasterizing: clipping an already rasterized billion-cell
  // segment would violate viewport-bounded work. The major coordinate advances exactly one.
  const bool horizontal = std::abs(dx) >= std::abs(dy);

  const auto start = horizontal ? first.x : first.y;
  const auto direction = (horizontal ? dx : dy) > 0 ? 1 : -1;

  const auto low = horizontal ? clip_.origin().x : clip_.origin().y;
  const auto high = (horizontal ? clip_.right() : clip_.bottom()) - 1;

  const auto lower = (static_cast<std::int64_t>(low) - start) * direction;
  const auto upper = (static_cast<std::int64_t>(high) - start) * direction;

  const auto begin = std::max<std::int64_t>(0, std::min(lower, upper));
  const auto end = std::min(steps, std::max(lower, upper));

  for (auto i = begin; i <= end; ++i) {
    const auto ratio = static_cast<double>(i) / static_cast<double>(steps);
    const CellPoint position{static_cast<std::int32_t>(std::llround(first.x + dx * ratio)),
                             static_cast<std::int32_t>(std::llround(first.y + dy * ratio))};

    auto result = point(position, style);

    if (!result) {
      return result;
    }
  }

  return {};
}

std::expected<void, RasterError> Canvas::image(const RasterImage &image, CanvasPixelRect destination,
                                               ImagePixelRect source, std::int32_t z,
                                               std::optional<RgbColor> transparentColor) {
  const auto extent = image.extent();
  const auto resourceId = image.id();
  const auto fail = [resourceId](RasterErrorKind kind) {
    return std::unexpected(RasterError{kind, RasterErrorPhase::COMPOSE, resourceId});
  };

  if (!image.valid()) {
    return fail(RasterErrorKind::INVALID_ARGUMENT);
  }

  if (!validRasterRect(source) || !validRasterRect(destination) || source.x < 0 || source.y < 0 ||
      static_cast<std::int64_t>(source.x) + source.width > extent.width ||
      static_cast<std::int64_t>(source.y) + source.height > extent.height) {
    return fail(RasterErrorKind::INVALID_GEOMETRY);
  }

  if (source.width == 0 || source.height == 0 || destination.width == 0 || destination.height == 0 || clip_.empty()) {
    return {};
  }

  auto *sink = context_.rasterPaint();

  if (!sink) {
    return fail(RasterErrorKind::UNSUPPORTED);
  }

  const auto geometry = sink->geometry();

  if (!hasRasterMetrics(geometry)) {
    return fail(RasterErrorKind::GEOMETRY_UNAVAILABLE);
  }

  if (geometry.resource_domain != image.id().domain) {
    return fail(RasterErrorKind::INVALID_ARGUMENT);
  }

  const auto visible = rasterIntersection(destination, clip_, geometry.units_per_cell);

  if (visible.width == 0 || visible.height == 0) {
    return {};
  }

  try {
    return sink->submit(RasterCommand{image, source, destination, visible, clip_, geometry, z, 0, transparentColor});
  } catch (const std::bad_alloc &) {
    return fail(RasterErrorKind::ALLOCATION_FAILURE);
  } catch (...) {
    return fail(RasterErrorKind::PREPARATION_FAILED);
  }
}

std::expected<void, RasterError> Canvas::image(const RasterImage &image, CanvasPixelRect destination) {
  const auto extent = image.extent();

  return this->image(image, destination, {0, 0, extent.width, extent.height});
}
} // namespace portals
