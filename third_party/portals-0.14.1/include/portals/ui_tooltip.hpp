// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/ui_description.hpp>

namespace portals::ui {
// The public contract is documented on the declaration of Description::tooltip.
template <class T> Description<T> &&Description<T>::tooltip(std::string_view text, TooltipOptions options) && {
  if (state_) {
    auto spec = std::make_shared<portals::detail::TooltipSpec>();

    spec->text.assign(text);
    spec->options = options;

    state_->tooltip = std::move(spec);
    auto &layout = layoutMetadata();

    layout.needsTooltipHost = !text.empty() || std::ranges::any_of(layout.children, [](const auto &child) {
      return child && child->needsTooltipHost;
    });
  }

  return std::move(*this);
}
} // namespace portals::ui
