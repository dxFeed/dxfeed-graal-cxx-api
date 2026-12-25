// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/detail/pss_data.hpp>

#include <string>
#include <vector>

namespace portals::detail {
/** @brief Account logical typed row storage separately from raw declaration provenance.
 * @tparam Charge Callable rejecting a byte increment before addition can overflow.
 * @param texture Owning source, borrowed for this synchronous walk.
 * @param charge Logical document-budget admission callback.
 * @return Whether both row-vector records, all row records and bytes fit the selected budget.
 * Shared allocation control blocks and allocator capacity are not part of logical payload accounting.
 */
template <class Charge> bool chargePssShadowTexture(const ShadowTexture &texture, Charge &&charge) {
  if (texture.builtin() != ShadowTexturePattern::CUSTOM) {
    return true;
  }

  if (!charge(2 * sizeof(std::vector<std::string>))) {
    return false;
  }

  for (const auto rows : {texture.unicodeRows(), texture.asciiRows()}) {
    for (const auto &row : rows) {
      if (!charge(sizeof(std::string)) || !charge(row.size())) {
        return false;
      }
    }
  }

  return true;
}

/** @brief Decode one runtime-only atomic texture; returned data owns every row.
 * @param pattern Validated source identity. @param source Synchronous raw rows, or empty for a preset.
 * @param location Original declaration position. @return Owning source or typed parse/admission failure. */
std::expected<ShadowTexture, PssError> parsePssShadowTexture(std::int32_t pattern, std::string_view source,
                                                             PssLocation location);
} // namespace portals::detail
