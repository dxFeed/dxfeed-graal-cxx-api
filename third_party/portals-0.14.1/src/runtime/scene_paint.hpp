// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/scene_frame.hpp>
#include <portals/widget_types.hpp>

#include <limits>
#include <optional>
#include <type_traits>

namespace portals::detail {
// The runtime owns this sink only while WidgetTree::frame is active. Every cell
// submission is frozen immediately; no widget-owned text reaches preparation.
class SurfaceScenePaint final : public PaintContext, public RasterPaintContext {
public:
  SurfaceScenePaint(NodeGeometry node, CellRect decorationClip, SceneFrame &frame, std::optional<SceneError> &error)
      : node_(node), decorationClip_(decorationClip), frame_(frame), error_(error) {
  }

  RasterPaintContext *rasterPaint() noexcept override {
    return this;
  }

  RasterPaintGeometry geometry() const noexcept override {
    return frame_.geometry();
  }

  std::expected<void, TreeError> submit(std::span<const RenderCommand> commands) override {
    for (const auto &command : commands) {
      auto result = std::visit(
        [&](const auto &value) -> std::expected<void, TreeError> {
          auto clip = value.clip.translated(node_.surface.origin());

          if (!clip) {
            return std::unexpected(TreeError::INVALID_GEOMETRY);
          }

          auto translatedCommand = command;

          if constexpr (std::same_as<std::decay_t<decltype(value)>, TextCommand>) {
            auto origin = translated(value.origin, node_.surface.origin());

            if (!origin) {
              return std::unexpected(TreeError::INVALID_GEOMETRY);
            }

            auto &run = std::get<TextCommand>(translatedCommand);

            run.origin = *origin;
            run.clip = clip->intersection(node_.clip);
          } else {
            auto area = value.area.translated(node_.surface.origin());

            if (!area) {
              return std::unexpected(TreeError::INVALID_GEOMETRY);
            }

            if constexpr (std::same_as<std::remove_cvref_t<decltype(value)>, FillCommand>) {
              auto &fill = std::get<FillCommand>(translatedCommand);

              fill.area = *area;
              fill.clip = clip->intersection(node_.clip);
            } else {
              const auto occluder = value.occluder.translated(node_.surface.origin());

              if (!occluder) {
                return std::unexpected(TreeError::INVALID_GEOMETRY);
              }

              auto &shadow = std::get<std::remove_cvref_t<decltype(value)>>(translatedCommand);

              shadow.area = *area;
              shadow.clip = clip->intersection(decorationClip_);
              shadow.occluder = *occluder;
            }
          }

          auto captured = frame_.submit(std::span<const RenderCommand>(&translatedCommand, 1));

          if (!captured) {
            error_ = captured.error();

            return std::unexpected(TreeError::INVALID_ARGUMENT);
          }

          return {};
        },
        command);

      if (!result) {
        return result;
      }
    }

    return {};
  }

  std::expected<void, RasterError> submit(RasterCommand command) override {
    const auto id = command.image.id();
    const auto metrics = geometry();
    const auto offset = node_.surface.origin();
    const auto dx = std::int64_t(offset.x) * metrics.units_per_cell.width;
    const auto dy = std::int64_t(offset.y) * metrics.units_per_cell.height;
    const auto translatedRect = [&](CanvasPixelRect rect) -> std::optional<CanvasPixelRect> {
      const auto x = std::int64_t(rect.x) + dx;
      const auto y = std::int64_t(rect.y) + dy;

      if (x < std::numeric_limits<std::int32_t>::min() || x > std::numeric_limits<std::int32_t>::max() ||
          y < std::numeric_limits<std::int32_t>::min() || y > std::numeric_limits<std::int32_t>::max()) {
        return {};
      }

      rect.x = static_cast<std::int32_t>(x);
      rect.y = static_cast<std::int32_t>(y);

      return rect;
    };
    const auto destination = translatedRect(command.destination);
    const auto clip = translatedRect(command.clip);
    const auto cells = command.cell_clip.translated(offset);

    if (!destination || !clip || !cells) {
      return std::unexpected(RasterError{RasterErrorKind::INVALID_GEOMETRY, RasterErrorPhase::COMPOSE, id});
    }

    command.destination = *destination;
    command.clip = *clip;
    command.cell_clip = cells->intersection(node_.clip);

    // SceneFrame intersects the pixel clip with this translated ancestor cell clip.
    auto captured = frame_.submit(std::move(command));

    if (!captured) {
      error_ = captured.error();

      return std::unexpected(captured.error().kind == SceneErrorKind::RASTER_ERROR
                               ? captured.error().raster_error
                               : RasterError{RasterErrorKind::PREPARATION_FAILED, RasterErrorPhase::COMPOSE, id});
    }

    return {};
  }

private:
  NodeGeometry node_;
  CellRect decorationClip_;
  SceneFrame &frame_;
  std::optional<SceneError> &error_;
};
} // namespace portals::detail
