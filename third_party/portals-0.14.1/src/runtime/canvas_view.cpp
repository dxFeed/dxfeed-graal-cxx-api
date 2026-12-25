// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "canvas_view_state.hpp"
#include <portals/canvas.hpp>
#include <portals/detail/layout_traversal.hpp>

#include <algorithm>
#include <stdexcept>

namespace portals {
CanvasView::CanvasView(std::shared_ptr<detail::CanvasViewState> state)
    : SizedWidget(DEFAULT_VIEWPORT_POLICY), state_(std::move(state)) {
  if (!state_) {
    throw std::invalid_argument("CanvasView requires an application binding");
  }
}

CanvasView::~CanvasView() {
  state_->retire();
}

FrameStreamSnapshot CanvasView::snapshot() const noexcept {
  return state_->consumer.snapshot();
}

void CanvasView::unmount() {
  state_->retire();
}

std::expected<CellSize, TreeError> CanvasView::measure(CellSize available) {
  auto policy = detail::effectiveSizePolicy(*this);

  if (!policy) {
    return std::unexpected(policy.error());
  }

  const auto extent = [](AxisSize axis, std::int32_t offered) {
    const auto desired = axis.mode == SizeMode::FIXED && axis.preferred >= 0 ? axis.preferred : offered;

    return std::clamp(desired, axis.minimum, axis.maximum);
  };
  const auto normalized = available.normalized();

  return CellSize{extent(policy->width, normalized.width), extent(policy->height, normalized.height)};
}

std::expected<void, TreeError> CanvasView::arrange(CellRect local) {
  size_ = local.size();

  return {};
}

std::expected<void, TreeError> CanvasView::paint(PaintContext &context) {
  if (state_->retired || !state_->image.valid()) {
    return {};
  }

  auto *sink = context.rasterPaint();

  if (!sink) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  struct TaggedSink final : PaintContext, RasterPaintContext {
    PaintContext &cells;
    RasterPaintContext &rasters;
    std::uint64_t identity;

    TaggedSink(PaintContext &cellSink, RasterPaintContext &rasterSink, std::uint64_t id)
        : cells(cellSink), rasters(rasterSink), identity(id) {
    }

    std::expected<void, TreeError> submit(std::span<const RenderCommand> commands) override {
      return cells.submit(commands);
    }

    RasterPaintContext *rasterPaint() noexcept override {
      return this;
    }

    RasterPaintGeometry geometry() const noexcept override {
      return rasters.geometry();
    }

    std::expected<void, RasterError> submit(RasterCommand command) override {
      command.presentation_id = identity;

      return rasters.submit(std::move(command));
    }
  } tagged(context, *sink, state_->identity);

  const auto geometry = sink->geometry();
  const auto extent = state_->image.extent();
  const auto width = static_cast<std::int64_t>(size_.width) * geometry.units_per_cell.width;
  const auto height = static_cast<std::int64_t>(size_.height) * geometry.units_per_cell.height;

  if (width <= 0 || height <= 0 || width > INT32_MAX || height > INT32_MAX) {
    return {};
  }

  const auto fittedScale =
    std::min(static_cast<double>(width) / extent.width, static_cast<double>(height) / extent.height);
  const auto scale = state_->options.allowUpscale ? fittedScale : std::min(fittedScale, 1.0);
  const auto fittedWidth = std::max(1, static_cast<int>(extent.width * scale));
  const auto fittedHeight = std::max(1, static_cast<int>(extent.height * scale));
  const auto clip = CellRect::from({}, size_);

  if (!clip) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  Canvas canvas(tagged, *clip);
  const auto painted =
    canvas.image(state_->image, {state_->options.center ? static_cast<int>((width - fittedWidth) / 2) : 0,
                                 state_->options.center ? static_cast<int>((height - fittedHeight) / 2) : 0,
                                 fittedWidth, fittedHeight});

  if (!painted) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  return {};
}
} // namespace portals
