// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/diff.hpp>

#include <cstdint>
#include <span>

namespace portals::detail {
enum class SceneDiffError {
  OUTPUT_LIMIT,
  ALLOCATION_FAILURE,
  WORK_LIMIT
};
std::expected<std::size_t, SceneDiffError> measureSceneDiff(const CellBuffer *previous, const CellBuffer &next,
                                                            std::span<const std::uint8_t> damaged_rows,
                                                            std::size_t max_bytes, ColorMode color_mode,
                                                            std::size_t *work_remaining);
std::expected<std::size_t, SceneDiffError> encodeSceneDiffTo(std::span<char> output, const CellBuffer *previous,
                                                             const CellBuffer &next,
                                                             std::span<const std::uint8_t> damaged_rows,
                                                             ColorMode color_mode, std::size_t *work_remaining);
// The mixed writer widens image damage to complete cell rows. This private path
// emits real cell restoration even when the cell values themselves are unchanged.
std::expected<std::string, SceneDiffError> encodeSceneDiff(const CellBuffer *previous, const CellBuffer &next,
                                                           std::span<const std::uint8_t> damaged_rows,
                                                           std::size_t max_bytes, ColorMode color_mode,
                                                           std::size_t *work_remaining = nullptr);
} // namespace portals::detail
