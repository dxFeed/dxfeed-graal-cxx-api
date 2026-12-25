// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/canvas_view.hpp>

namespace portals::detail {
// UI-only binding. Workers receive only copied scene values and a separate completion mailbox.
struct CanvasViewState {
  std::shared_ptr<const void> metadataPin;
  FrameConsumer consumer;
  CanvasViewOptions options;
  Node<Widget> node;
  RasterImage image;
  std::uint64_t sequence{}, identity{};
  bool retired{}, notified{}, needs_visibility{};

  void retire() noexcept {
    if (!retired) {
      retired = true;
      options.onFinished = {};
      FrameStreamAccess::detach(consumer);
      image = {};
    }
  }
};
} // namespace portals::detail
