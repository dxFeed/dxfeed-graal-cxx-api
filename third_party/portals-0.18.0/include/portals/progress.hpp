// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>

namespace portals {
/** @brief Maximum path count whose cell indices are exactly representable by double. */
inline constexpr auto MAX_PROGRESS_PATH_CELLS = std::uint64_t{1} << 53;

/** @brief Presentation state shared by determinate and animated progress controls. */
enum class ProgressMode {
  HIDDEN,        ///< Ordinary decoration without progress.
  DETERMINATE,   ///< Fill the completed fraction.
  INDETERMINATE, ///< Move a segment using an externally supplied phase.
  SUCCEEDED,     ///< Fill the complete path.
  FAILED,        ///< Retain the completed fraction after failure.
  CANCELLED      ///< Retain the completed fraction after cancellation.
};

/** @brief Owning, allocation-free presentation; no clock, callbacks or work ownership.
 * All fractions must be finite and in [0,1]; segment must be greater than zero.
 * Terminal states do not animate. Failure and cancellation retain value rather than claiming completion.
 */
struct ProgressState {
  ProgressMode mode{ProgressMode::HIDDEN}; ///< Rendering state; does not execute or cancel the underlying work.
  double value{};                          ///< Completed fraction.
  double phase{};                          ///< Start of the moving segment, as a fraction of the path.
  double segment{0.15};                    ///< Positive fraction occupied by the moving segment.

  /** @brief Validate the complete presentation without mutation or allocation.
   * @return Whether every field and the mode are valid, including currently unused fields.
   */
  bool valid() const noexcept {
    const auto fraction = [](double part) {
      return std::isfinite(part) && part >= 0 && part <= 1;
    };

    return mode >= ProgressMode::HIDDEN && mode <= ProgressMode::CANCELLED && fraction(value) && fraction(phase) &&
           fraction(segment) && segment > 0;
  }

  /** @brief Compare complete presentation snapshots.
   * @param other Presentation to compare.
   * @return True when every state field agrees.
   */
  bool operator==(const ProgressState &other) const = default;
};

/** @brief Calculate a reproducible animation phase without reading a clock.
 * @param elapsed Nonnegative elapsed time supplied by the existing application scheduler.
 * @param period Positive duration of one revolution, in the same units.
 * @return A fraction in [0,1), or no value for negative elapsed time or a nonpositive period.
 * Integer remainder avoids overflow and loss of precision from converting the complete elapsed time.
 */
inline std::optional<double> progressPhase(std::chrono::nanoseconds elapsed, std::chrono::nanoseconds period) noexcept {
  if (elapsed.count() < 0 || period.count() <= 0) {
    return std::nullopt;
  }

  const auto fraction = static_cast<double>(elapsed.count() % period.count()) / static_cast<double>(period.count());

  return fraction < 1 ? fraction : std::nextafter(1., 0.);
}

/** @brief Query one discrete path position; storage and work are constant.
 * @param state Validated presentation; invalid states select no cells.
 * @param index Zero-based path position.
 * @param count Number of unique path cells; zero or a count above 2^53 selects no cells.
 * @return Whether this cell is filled. Values use floor(value*count); animated segments cover
 * at least one cell and wrap around the end of the path. No allocation, I/O or invalidation occurs.
 */
inline bool progressCellActive(const ProgressState &state, std::uint64_t index, std::uint64_t count) noexcept {
  if (!state.valid() || count == 0 || count > MAX_PROGRESS_PATH_CELLS || index >= count ||
      state.mode == ProgressMode::HIDDEN) {
    return false;
  }

  if (state.mode == ProgressMode::SUCCEEDED) {
    return true;
  }

  if (state.mode != ProgressMode::INDETERMINATE) {
    return index < static_cast<std::uint64_t>(state.value * static_cast<double>(count));
  }

  const auto head = state.phase == 1 ? 0 : static_cast<std::uint64_t>(state.phase * static_cast<double>(count));
  const auto length = static_cast<std::uint64_t>(std::ceil(state.segment * static_cast<double>(count)));
  const auto distance = index >= head ? index - head : count - head + index;

  return distance < length;
}
} // namespace portals
