// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/image_viewport.hpp>

namespace portals::ui::detail {
struct SceneActivity;
}

namespace portals::detail {
struct ImageViewportState {
  SourceCredit credit;
  ImageViewportConfig config;
  ControlStyle style;
  CellSize size;
  bool focused{};
  std::optional<GraphemeText> focusMark;
  std::optional<GraphemeText> errorCaption;
  std::shared_ptr<ImageViewportSource> source;
  std::shared_ptr<const ImageViewportFrame> frame;
  std::shared_ptr<ui::detail::SceneActivity> activity;
  ImageViewportStatus status;
  ImageViewportFrameRetention retention{ImageViewportFrameRetention::DISCARD};
  std::optional<ImageViewportAnchor> anchor;
  CellSize basisViewport;
  RasterPaintGeometry basisGeometry;
  std::uint64_t serial{1};
  bool paintPending{};
  bool dragging{};
  CellPoint dragOrigin;
  ImageViewportPan dragPan;
};

struct ImageViewportAccess {
  static ImageViewportState &state(ImageViewport &view) {
    return *view.state_;
  }

  static const ImageViewportState &state(const ImageViewport &view) {
    return *view.state_;
  }

  static std::shared_ptr<ImageViewportState> shared(ImageViewport &view) {
    return view.state_;
  }
};
} // namespace portals::detail
