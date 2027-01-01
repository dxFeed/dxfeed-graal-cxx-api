// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/cell_buffer.hpp>
#include <portals/glyph_profile.hpp>

#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace portals {
/** @brief Built-in cell masks; CUSTOM owns caller-supplied rows. */
enum class ShadowTexturePattern {
  NONE,         ///< Keep the ordinary untextured shadow.
  LIGHT,        ///< Continuous light-shade tile.
  MEDIUM,       ///< Medium-shade mask.
  DENSE,        ///< Fully selected dense-shade tile.
  DOTS,         ///< Fine dotted grain without transparent gaps.
  CHECKERBOARD, ///< Alternating selected cells.
  SLASH,        ///< Forward diagonal glyph.
  BACKSLASH,    ///< Backward diagonal glyph.
  CUSTOM        ///< Caller-supplied owning rows.
};
/** @brief Observable texture validation or preparation failure. */
enum class ShadowTextureError {
  EMPTY,              ///< Empty source or row.
  NON_RECTANGULAR,    ///< Rows contain different numbers of logical cells.
  INVALID_TEXT,       ///< Invalid UTF-8 or width policy.
  INVALID_GLYPH,      ///< A cluster is unsupported or not one cell.
  INVALID_ASCII,      ///< Fallback contains bytes outside printable ASCII.
  MASK_MISMATCH,      ///< Fallback changes dimensions or transparent positions.
  LIMIT,              ///< Resource or representation limit exceeded.
  ALLOCATION_FAILURE, ///< Storage allocation failed.
  INVALID_SELECTION   ///< Unknown glyph profile or fallback enumeration.
};

/** @brief Immutable owning tile, measured for one complete width policy.
 * Readers may share a const handle across threads. Spaces are transparent holes.
 * Row separators are owned but never exposed as drawable cells.
 */
class PreparedShadowTexture {
public:
  PreparedShadowTexture(const PreparedShadowTexture &) = delete;
  PreparedShadowTexture &operator=(const PreparedShadowTexture &) = delete;
  PreparedShadowTexture(PreparedShadowTexture &&) = delete;
  PreparedShadowTexture &operator=(PreparedShadowTexture &&) = delete;
  /** @return Width and height in logical one-cell pattern positions. */
  [[nodiscard]] CellSize size() const noexcept;
  /** @return Complete policy captured during preparation. */
  [[nodiscard]] WidthPolicy policy() const noexcept;
  /** @return Owned UTF-8 bytes, including row separators, for resource accounting. */
  [[nodiscard]] std::size_t byteSize() const noexcept;
  /** @return Immutable owning text; borrowed until the last handle is destroyed. */
  [[nodiscard]] const GraphemeText &text() const noexcept;
  /** @param x Zero-based column. @param y Zero-based row.
   * @return Text grapheme index, or nullopt for a transparent/outside position. */
  [[nodiscard]] std::optional<std::size_t> graphemeIndex(std::size_t x, std::size_t y) const noexcept;
  /** @param other Independently prepared tile. @return Content and policy equality, without allocation. */
  bool operator==(const PreparedShadowTexture &other) const noexcept;

private:
  friend class ShadowTexture;
  PreparedShadowTexture(GraphemeText &text, CellSize size, std::vector<std::optional<std::size_t>> &cells);
  GraphemeText text_;
  CellSize size_;
  std::vector<std::optional<std::size_t>> cells_;
};

/** @brief Copyable owning texture source; built-ins require no allocation.
 * Construction/preparation is synchronous, performs no I/O and retains no input
 * views. Factories translate allocation/length failures into typed errors.
 * Copies share immutable custom rows. Empty selects an ordinary untextured shadow.
 */
class ShadowTexture {
public:
  /** @brief Construct an empty texture without allocating. */
  ShadowTexture() noexcept = default;
  /** @param other Immutable source whose handle is shared without allocating. */
  ShadowTexture(const ShadowTexture &other) noexcept = default;
  /** @param other Immutable source to share. @return This source after replacement. */
  ShadowTexture &operator=(const ShadowTexture &other) noexcept = default;
  /** @param other Source to transfer; a distinct source becomes empty. */
  ShadowTexture(ShadowTexture &&other) noexcept;
  /** @param other Source to transfer; self-move is unchanged. @return This source. */
  ShadowTexture &operator=(ShadowTexture &&other) noexcept;
  /** @return Continuous light-shade tile with portable ASCII fallback. */
  [[nodiscard]] static ShadowTexture light() noexcept;
  /** @return Medium shade mask with portable ASCII fallback. */
  [[nodiscard]] static ShadowTexture medium() noexcept;
  /** @return Dense shade tile with portable ASCII fallback. */
  [[nodiscard]] static ShadowTexture dense() noexcept;
  /** @return Fine dotted grain without transparent gaps, with portable ASCII fallback. */
  [[nodiscard]] static ShadowTexture dots() noexcept;
  /** @return Alternating selected and transparent cells. */
  [[nodiscard]] static ShadowTexture checkerboard() noexcept;
  /** @return Forward-slash tile with ASCII fallback. */
  [[nodiscard]] static ShadowTexture slash() noexcept;
  /** @return Backslash tile with ASCII fallback. */
  [[nodiscard]] static ShadowTexture backslash() noexcept;
  /** @brief Copy rectangular one-cell UTF-8 rows and validate both maps.
   * @param unicode Nonempty rows; spaces are holes, all other clusters must be printable and one cell under narrow
   * policy.
   * @param ascii Optional printable ASCII rows with identical dimensions and hole mask; omitted maps use '#'.
   * @param limits Caps for combined source bytes and logical cell count; row separators count as bytes.
   * @return Owning immutable source or typed failure; no input borrow survives the call. */
  [[nodiscard]] static std::expected<ShadowTexture, ShadowTextureError>
  fromRows(std::span<const std::string_view> unicode, std::span<const std::string_view> ascii = {},
           TextLimits limits = {});
  /** @brief Compile once before paint; no font detection is performed.
   * @param policy Complete target width policy.
   * @param selection ASCII selects fallback directly; other valid profiles try Unicode then ASCII on width rejection.
   * @param limits Caps for selected prepared text, including row separators and metadata.
   * @return Immutable owning tile, or typed failure (EMPTY for an empty source). */
  [[nodiscard]] std::expected<std::shared_ptr<const PreparedShadowTexture>, ShadowTextureError>
  prepare(WidthPolicy policy = {}, GlyphSelection selection = {}, TextLimits limits = {}) const;
  /** @return Whether this source leaves the existing shadow untextured. */
  [[nodiscard]] bool empty() const noexcept;
  /** @return Built-in identity, CUSTOM for owned rows. */
  [[nodiscard]] ShadowTexturePattern builtin() const noexcept;
  /** @return Custom Unicode rows, or empty for a built-in; borrow lasts with this source's storage. */
  [[nodiscard]] std::span<const std::string> unicodeRows() const noexcept;
  /** @return Custom ASCII rows, or empty for a built-in; borrow lasts with this source's storage. */
  [[nodiscard]] std::span<const std::string> asciiRows() const noexcept;
  /** @param other Source to compare. @return Content equality, independent of shared storage identity. */
  bool operator==(const ShadowTexture &other) const noexcept;

private:
  struct Rows;
  explicit ShadowTexture(ShadowTexturePattern pattern) noexcept;
  ShadowTexturePattern pattern_{ShadowTexturePattern::NONE};
  std::shared_ptr<const Rows> rows_;
};
} // namespace portals
