// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/shadow.hpp>
#include <portals/shadow_texture.hpp>

#include <memory>
#include <utility>

namespace portals {
/** @brief Immutable appearance and prepared owning tile shared by paint commands.
 * Construction copies the source handle and shares an immutable prepared tile.
 * No borrowed client or PSS storage survives preparation. A null tile is invalid
 * and is rejected by renderer preflight, including for offscreen commands.
 */
struct PreparedTexturedShadow {
  const ShadowStyle appearance;                            ///< Complete appearance, including caster displacement.
  const ShadowTexture source;                              ///< Owning logical source retained for style flattening.
  const std::shared_ptr<const PreparedShadowTexture> tile; ///< Owning policy-specific tile.
  const GlyphSelection selection;                          ///< Logical profile/fallback captured during preparation.
  const std::int32_t z;                                    ///< Stable ascending paint order.

  /** @param appearance Complete owning effect.
   * @param source Logical immutable texture.
   * @param tile Prepared tile owned by the resulting command.
   * @param z Stable ascending paint order.
   * @param selection Logical profile/fallback used to prepare the tile.
   */
  PreparedTexturedShadow(ShadowStyle appearance, ShadowTexture source,
                         std::shared_ptr<const PreparedShadowTexture> tile, std::int32_t z = 0,
                         GlyphSelection selection = {})
      : appearance(appearance), source(std::move(source)), tile(std::move(tile)), selection(selection), z(z) {
  }

  /** @param other Immutable payload to compare. @return Semantic equality, independent of allocation identity. */
  bool operator==(const PreparedTexturedShadow &other) const noexcept {
    return appearance == other.appearance && source == other.source && selection == other.selection && z == other.z &&
           (tile == other.tile || (tile && other.tile && *tile == *other.tile));
  }
};
} // namespace portals
