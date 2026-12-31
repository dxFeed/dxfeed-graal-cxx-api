// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include "text_area_layout.hpp"
#include <portals/text_area.hpp>

#include <vector>

namespace portals::ui::detail {
struct SceneActivity;
}

namespace portals::detail {
struct TextAreaFrame {
  TextAreaVersion version;
  TextSelection selection;
  std::shared_ptr<const TextAreaLayout> layout;
  // The range constructor keeps Debug bookkeeping throwable without requiring
  // the owning, non-default-constructible row projection to be default-created.
  std::vector<TextAreaRowProjection> rows =
    std::vector<TextAreaRowProjection>(std::initializer_list<TextAreaRowProjection>{});
  CellRect bounds;
  std::size_t firstLine{};
  std::size_t firstColumn{};
  std::optional<CellRect> caret;
};

struct TextAreaState {
  std::shared_ptr<FiniteTextDocument> document;
  std::shared_ptr<FiniteTextView> view;
  TextAreaOptions options;
  WidthPolicy width;
  CellRect bounds;
  std::shared_ptr<const TextAreaLayout> layout;
  TextAreaVersion layoutVersion;
  std::shared_ptr<const TextAreaFrame> frame;
  std::size_t firstLine{};
  std::size_t firstColumn{};
  std::size_t maxColumn{};
  std::optional<std::size_t> preferredColumn;
  TextAreaResult last;
  std::optional<TreeError> configurationError;
  std::optional<TextDocumentError> attachmentError;
  bool focused{};
  bool enabled{true};
  bool admitting{}; // Managed commands retain this guard across user callbacks.
  std::weak_ptr<ui::detail::SceneActivity> activity;
  std::shared_ptr<ui::detail::SceneActivity> activityOwner;
};

struct TextAreaAccess {
  static const std::shared_ptr<TextAreaState> &shared(const TextArea &widget) noexcept {
    return widget.editor_;
  }
};
} // namespace portals::detail
