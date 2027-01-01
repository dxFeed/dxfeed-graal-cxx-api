// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

namespace portals {
/** @brief Partial-cell progress appearances; SOLID preserves whole-cell legacy filling. */
enum class ProgressFill {
  SOLID,   ///< Legacy full-cell fill and blank remainder.
  EIGHTHS, ///< Vertical eighth-block leading edge.
  ARROW,   ///< ASCII arrow leading edge.
  PIES,    ///< Circle quadrants.
  SHADE,   ///< Increasing shading.
  TILES,   ///< Empty and filled tiles.
  BUBBLES, ///< ASCII increasing bubble sizes.
  BRAILLE, ///< Increasing braille dots.
  LINES,   ///< Increasing line weight.
  STARS,   ///< Empty and filled stars.
  RISE,    ///< Horizontal eighth-block leading edge.
  DOTS,    ///< Increasing dot sizes.
  STICKS   ///< ASCII rising stick.
};

/** @brief Select one finite ramp glyph without allocating or changing authoritative progress.
 * @param fraction Finite normalized completion in [0,1].
 * @param width Positive number of cells in the complete bar, before clipping.
 * @param steps Positive number of transitions from empty glyph zero to full glyph steps.
 * @param cell Zero-based cell within the complete bar.
 * @return Ramp index in [0,steps], or no value for invalid input. Partial fill rounds downward.
 * Multiplication occurs in double, avoiding integer overflow for int32 extents and uint32 steps.
 */
inline std::optional<std::uint32_t> progressFillIndex(double fraction, std::int32_t width, std::uint32_t steps,
                                                      std::int32_t cell) noexcept {
  if (!std::isfinite(fraction) || fraction < 0 || fraction > 1 || width <= 0 || steps == 0 || cell < 0 ||
      cell >= width) {
    return std::nullopt;
  }

  const auto local = (fraction * static_cast<double>(width) - static_cast<double>(cell)) * steps;

  if (local <= 0) {
    return 0;
  }

  if (local >= steps) {
    return steps;
  }

  return static_cast<std::uint32_t>(std::floor(local));
}
} // namespace portals
