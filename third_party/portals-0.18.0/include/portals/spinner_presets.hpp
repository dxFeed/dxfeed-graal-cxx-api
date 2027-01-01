// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/spinner.hpp>

namespace portals {
/** @brief Canonical activity names; these are an additional family, not replacements for SpinnerPreset. */
inline constexpr std::array<std::string_view, 34> ACTIVITY_SPINNER_NAMES{
  "thinking",        "searching",     "reading",        "writing",
  "installing",      "compiling",     "runningTests",   "retrying",
  "thinkingDeeper",  "waitingForYou", "deploying",      "planning",
  "randomSelection", "streaming",     "spinningUp",     "undoing",
  "handingOff",      "compacting",    "reviewing",      "connecting",
  "findingTheBug",   "rateLimited",   "delegating",     "callingTools",
  "askingToRun",     "clicking",      "remembering",    "fixingConflicts",
  "sleeping",        "spending",      "goingInCircles", "doubleChecking",
  "listening",       "done"};

/** @brief Prepare an owning named activity sequence, including exact repeated-frame holds.
 * @param name One case-sensitive canonical activity name from ACTIVITY_SPINNER_NAMES.
 * @param ascii True selects the portable rotating ASCII cycle while retaining the activity interval.
 * @return Owning bounded SpinnerOptions, INVALID_ARGUMENT for an unknown name, or NO_MEMORY.
 * Defaults for label, direction, motion policy and budgets remain unchanged. No timer or I/O starts here.
 * Custom Unicode frames use the receiving Spinner width policy; there is no installed-font detection.
 */
std::expected<SpinnerOptions, TreeError> activitySpinnerOptions(std::string_view name, bool ascii = false);
} // namespace portals
