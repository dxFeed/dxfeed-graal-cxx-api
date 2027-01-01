// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "image_viewport_state.hpp"
#include <algorithm>
#include <limits>
#include <portals/canvas.hpp>
#include <stdexcept>

namespace portals {
ImageViewport::ImageViewport(WidthPolicy width, ImageViewportConfig config, ControlStyle style)
    : state_(std::make_shared<detail::ImageViewportState>()) {
  if (config.panStepCells <= 0 || !config.zoomStepPercent) {
    throw std::invalid_argument("Invalid image viewport input settings");
  }
  state_->config = config;
  state_->style = style;
  state_->focusMark = GraphemeText::from(">", width).value();
  state_->errorCaption = GraphemeText::from("Unable to prepare image.", width).value();
}

ImageViewport::~ImageViewport() = default;

std::expected<CellSize, TreeError> ImageViewport::measure(CellSize available) {
  return CellSize{std::max(0, available.width), std::max(0, available.height)};
}

std::expected<void, TreeError> ImageViewport::arrange(CellRect local) {
  state_->size = local.size();
  return {};
}

ComputedStyle ImageViewport::styleDefaults() const {
  ComputedStyle result;
  result.normal = state_->style.normal;
  result.focused = state_->style.focused;
  result.disabled = state_->style.disabled;
  return result;
}

std::expected<void, TreeError> ImageViewport::paint(PaintContext &context) {
  const auto &state = *state_;
  const auto area = CellRect::from({}, state.size);
  if (!area || area->empty())
    return {};
  const auto style = computedStyle() ? computedStyle()->normal : state.style.normal;
  const RenderCommand fill = FillCommand{*area, *area, style};
  auto result = context.submit(std::span(&fill, 1));
  if (!result)
    return result;
  if (state.focused && state.focusMark) {
    const auto focused = computedStyle() ? computedStyle()->focused : state.style.focused;
    const RenderCommand marker = TextCommand{{0, 0}, *state.focusMark, *area, focused};
    result = context.submit(std::span(&marker, 1));
    if (!result)
      return result;
  }
  const bool sameSource = state.frame && state.source && state.frame->request.resource == state.source->resource();
  const bool preservedSource = state.frame && state.source &&
                               state.retention == ImageViewportFrameRetention::PRESERVE &&
                               state.frame->request.geometry.resource_domain == state.source->resourceDomain() &&
                               state.frame->request.viewport == CellSize{state.size.width - 1, state.size.height};

  // A preserved frame keeps its committed identity; the requested source and
  // its status are never relabelled as successfully prepared old pixels.
  if (!state.frame || !state.source || state.size.width <= 1 || (!sameSource && !preservedSource)) {
    if (state.status.error && state.errorCaption && state.size.width > 1) {
      const RenderCommand message = TextCommand{{1, 0}, *state.errorCaption, *area, style};
      return context.submit(std::span(&message, 1));
    }
    return {};
  }
  auto *raster = context.rasterPaint();
  if (!raster)
    return {};
  const auto geometry = raster->geometry();
  const auto &expected = state.frame->request.geometry;
  if (geometry.revision != expected.revision || geometry.resource_domain != expected.resource_domain ||
      geometry.units_per_cell.width != expected.units_per_cell.width ||
      geometry.units_per_cell.height != expected.units_per_cell.height || geometry.provenance != expected.provenance)
    return {};
  const auto &placement = state.frame->placement;
  const auto width = static_cast<std::int64_t>(state.size.width - 1) * geometry.units_per_cell.width;
  const auto height = static_cast<std::int64_t>(state.size.height) * geometry.units_per_cell.height;
  const auto x = geometry.units_per_cell.width + std::max<std::int64_t>(0, (width - placement.crop.width) / 2);
  const auto y = std::max<std::int64_t>(0, (height - placement.crop.height) / 2);
  if (x > std::numeric_limits<std::int32_t>::max() || y > std::numeric_limits<std::int32_t>::max()) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }
  const auto clip = CellRect::from({1, 0}, {state.size.width - 1, state.size.height});
  Canvas canvas(context, *clip);
  const auto submitted = canvas.image(state.frame->tile, {static_cast<std::int32_t>(x), static_cast<std::int32_t>(y),
                                                          placement.crop.width, placement.crop.height});
  if (!submitted)
    return std::unexpected(submitted.error().kind == RasterErrorKind::ALLOCATION_FAILURE ? TreeError::NO_MEMORY
                                                                                         : TreeError::INVALID_GEOMETRY);
  return {};
}

std::expected<ImageViewportStatus, TreeError> imageViewportStatus(WidgetTree &tree, Node<ImageViewport> node) {
  ImageViewportStatus result;
  const auto read = tree.read(node, [&](const ImageViewport &view) {
    result = detail::ImageViewportAccess::state(view).status;
  });
  if (!read)
    return std::unexpected(read.error());
  return result;
}
} // namespace portals
