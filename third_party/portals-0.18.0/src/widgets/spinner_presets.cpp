// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "spinner_activity_data.hpp"
#include <portals/spinner_presets.hpp>

#include <algorithm>
#include <new>

namespace portals {
std::expected<SpinnerOptions, TreeError> activitySpinnerOptions(std::string_view name, bool ascii) try {
  const auto found = std::ranges::find(detail::ACTIVITY_SEQUENCES, name, &detail::ActivitySequence::name);

  if (found == detail::ACTIVITY_SEQUENCES.end()) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  SpinnerOptions result;

  result.interval = found->interval;

  if (ascii) {
    result.preset = SpinnerPreset::LINE;
  } else {
    result.frames = found->frames;
    result.frameHolds.assign(found->holds.begin(), found->holds.end());
  }

  return result;
} catch (const std::bad_alloc &) {
  return std::unexpected(TreeError::NO_MEMORY);
}
} // namespace portals
