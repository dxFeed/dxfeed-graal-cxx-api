// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/cell_buffer.hpp>

namespace portals {
/** @brief Shadow appearance, independent of the caster's frame and input geometry. */
enum class ShadowMode {
  NONE,    ///< Disable a lower-priority shadow.
  OVERLAY, ///< Tint existing colors without replacing text or attributes.
  SOLID    ///< Replace covered whole graphemes with spaces on the selected color.
};

/** @brief Owning shadow defaults; cell offsets never change measure, layout or hit testing. */
struct ShadowStyle {
  ShadowMode mode{ShadowMode::OVERLAY}; ///< Overlay by default; NONE explicitly disables the effect.
  CellPoint offset{2, 1};               ///< Signed displacement in terminal cells.
  RgbColor color{};                     ///< Tint, or the background for SOLID.
  std::uint8_t opacity{50};             ///< OVERLAY percentage, inclusive 0..100.

  /** @param other Owning appearance to compare. @return Whether every field agrees. */
  bool operator==(const ShadowStyle &other) const noexcept = default;
};
} // namespace portals
