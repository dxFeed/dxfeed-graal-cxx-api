// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

namespace portals {
struct SceneResourceError;

/** @brief Immutable plain-text tooltip timing and terminal-cell bounds. */
struct TooltipOptions {
  std::chrono::milliseconds delay{500}; ///< Nonnegative delay shared by hover and keyboard focus.
  std::int32_t maximumWidth{40};        ///< Positive panel width, including its frame.
};

namespace detail {
struct TooltipStore;

/** @brief Owning cold recipe attachment, retained until managed mounting completes. */
struct TooltipSpec {
  std::string text = std::string(0, '\0');          ///< Owning complete UTF-8 source; validated during mount.
  std::shared_ptr<const SceneResourceError> source; ///< Optional owning loaded-property diagnostic.
  TooltipOptions options;                           ///< Immutable attachment settings.
};
} // namespace detail
} // namespace portals
