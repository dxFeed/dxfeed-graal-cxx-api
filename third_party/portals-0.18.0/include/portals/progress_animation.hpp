// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/geometry.hpp>
#include <portals/progress.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>

namespace portals {
/** @brief All nonnegative int32 frame perimeters fit below this exact fractional-phase bound. */
inline constexpr auto MAX_PROGRESS_ANIMATION_CELLS = std::uint64_t{1} << 33;

/** @brief Caller-owned cadence policy; it creates no clock, timer or task. */
struct ProgressAnimationOptions {
  std::chrono::milliseconds preferredRevolution{6000}; ///< Desired revolution time before frame-rate limits.
  std::uint32_t minimumFramesPerSecond{30};            ///< Positive lower update-rate bound.
  std::uint32_t maximumFramesPerSecond{60};            ///< Upper bound, at most 1000 and not below the minimum.
};

/** @brief Count unique cells around a rectangular frame, including stationary title gaps.
 * @param size Outer allocation in cells; nonpositive extents select no cells.
 * @return Unique geometric path length; a single row/column visits every cell once.
 */
inline std::uint64_t progressPerimeterCells(CellSize size) noexcept {
  if (size.width <= 0 || size.height <= 0) {
    return 0;
  }

  const auto width = static_cast<std::uint64_t>(size.width);
  const auto height = static_cast<std::uint64_t>(size.height);

  if (width == 1) {
    return height;
  }

  if (height == 1) {
    return width;
  }

  return 2 * width + 2 * height - 4;
}

/** @brief Select a one-cell update interval from path length and explicit rate limits.
 * @param cells Positive path length, at most MAX_PROGRESS_ANIMATION_CELLS.
 * @param options Positive target duration and 1..1000 FPS bounds.
 * @return Millisecond interval, rounded upward to respect the maximum update rate,
 * or no value for an empty/unsupported path or invalid policy. The minimum rate may be
 * rounded downward by the integral millisecond scheduler (30 FPS becomes 34 ms).
 * No allocation, clock access, invalidation or task ownership occurs.
 */
inline std::optional<std::chrono::milliseconds>
progressAnimationInterval(std::uint64_t cells, ProgressAnimationOptions options = {}) noexcept {
  if (cells == 0 || cells > MAX_PROGRESS_ANIMATION_CELLS || options.preferredRevolution.count() <= 0 ||
      options.minimumFramesPerSecond == 0 || options.maximumFramesPerSecond > 1000 ||
      options.minimumFramesPerSecond > options.maximumFramesPerSecond) {
    return std::nullopt;
  }

  const auto ceilingDivide = [](std::uint64_t value, std::uint64_t divisor) {
    return value / divisor + (value % divisor != 0 ? 1 : 0);
  };
  const auto shortest = ceilingDivide(1000, options.maximumFramesPerSecond);
  const auto longest = ceilingDivide(1000, options.minimumFramesPerSecond);
  const auto desired = ceilingDivide(static_cast<std::uint64_t>(options.preferredRevolution.count()), cells);

  return std::chrono::milliseconds(std::clamp(desired, shortest, longest));
}

/** @brief Move the presentation by one cell, without wall-clock catch-up.
 * @param phase Current normalized phase in [0,1]; 1 aliases the path origin.
 * @param cells Current positive geometric path length, at most MAX_PROGRESS_ANIMATION_CELLS.
 * @return Phase selecting the next cell, or no value without mutation for invalid inputs.
 * Reprojecting onto a resized path preserves normalized position before taking one step.
 * The half-cell center avoids floating-point edge rounding; the path bound keeps centers exact.
 * Call once per delivered update, then schedule from the current time. Delays slow motion instead
 * of skipping cells. This helper never changes an authoritative determinate progress value.
 */
inline std::optional<double> advanceProgressPhase(double phase, std::uint64_t cells) noexcept {
  if (!std::isfinite(phase) || phase < 0 || phase > 1 || cells == 0 || cells > MAX_PROGRESS_ANIMATION_CELLS) {
    return std::nullopt;
  }

  const auto current = phase == 1 ? 0 : static_cast<std::uint64_t>(phase * static_cast<double>(cells));
  const auto next = current + 1 == cells ? 0 : current + 1;

  return (static_cast<double>(next) + .5) / static_cast<double>(cells);
}
} // namespace portals
