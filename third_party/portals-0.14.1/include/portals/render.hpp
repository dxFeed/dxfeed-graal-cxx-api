// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <portals/cell_buffer.hpp>
#include <portals/shadow.hpp>
#include <portals/textured_shadow.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <variant>

namespace portals {

/**
 * @brief One horizontal text run; controls display placeholders, never line breaks.
 *
 * text is borrowed until renderFullFrame returns. Other fields own their values.
 * Keep the referenced text alive and unchanged while rendering. Commands have no
 * thread affinity; sharing them requires synchronization with text mutation.
 */
struct TextCommand {
  /** @brief First grapheme origin in surface cells; negative coordinates are valid. */
  CellPoint origin;
  /** @brief Validated text borrowed synchronously; no pointer is retained in the result. */
  const GraphemeText &text;
  /** @brief Half-open surface-cell clip; new graphemes must fit completely inside it. */
  CellRect clip;
  /** @brief Owning paint style for every visible grapheme. */
  CellStyle style{};
  /** @brief Ascending paint order; equal values preserve command input order. */
  std::int32_t z{};
  /** @brief First selected grapheme; origin places this grapheme, not the complete text. */
  std::size_t firstGrapheme{};
  /** @brief Selected count; SIZE_MAX selects the remaining suffix. Invalid ranges reject the frame. */
  std::size_t graphemeCount{std::numeric_limits<std::size_t>::max()};
};

/** @brief Fill an owning half-open area with styled one-cell ASCII spaces. */
struct FillCommand {
  /** @brief Area in surface cells, intersected with clip and frame bounds. */
  CellRect area;
  /** @brief Half-open surface-cell clip. */
  CellRect clip;
  /** @brief Owning paint style for every filled cell. */
  CellStyle style{};
  /** @brief Ascending paint order; equal values preserve command input order. */
  std::int32_t z{};
};

/** @brief Owning rectangle effect outside a caster; never retains text or callbacks.
 * The renderer preserves whole graphemes and skips those crossing clip or occluder.
 * OVERLAY cannot infer terminal-default RGB colors and leaves absent colors unchanged.
 */
struct ShadowCommand {
  CellRect area;                        ///< Shifted caster, intersected with clip and surface.
  CellRect clip;                        ///< Ancestor content clip, independent of the caster body.
  CellRect occluder;                    ///< Original caster; its complete area is excluded.
  RgbColor color{};                     ///< Overlay tint or solid background.
  std::uint8_t opacity{50};             ///< Inclusive 0..100; validated even offscreen.
  ShadowMode mode{ShadowMode::OVERLAY}; ///< NONE is a no-op.
  std::int32_t z{};                     ///< Ascending stable paint order, shared with ordinary commands.
};

/** @brief Policy-prepared patterned shadow with independently clipped owning geometry.
 * Holes preserve underlying cells. OVERLAY tints existing whole graphemes;
 * SOLID writes one-cell texture glyphs in the shadow color, preserving background.
 * The tile phase is anchored to area.origin(), before clipping.
 */
struct TexturedShadowCommand {
  CellRect area;                                       ///< Full shifted caster; never rebase this origin when clipping.
  CellRect clip;                                       ///< Ancestor clip.
  CellRect occluder;                                   ///< Excluded caster.
  std::shared_ptr<const PreparedTexturedShadow> paint; ///< Immutable owning appearance and tile.
};

/** @brief Owning shadow geometry, or a synchronous text/fill command. */
using RenderCommand = std::variant<TextCommand, FillCommand, ShadowCommand, TexturedShadowCommand>;

/** @brief Owning full-frame resource caps; over-limit scenes fail without truncation. */
struct RenderLimits {
  /** @brief Caps of the fresh owning result and its intern tables. */
  CellBufferLimits buffer{};
  /** @brief Maximum commands, including empty or offscreen commands. */
  std::size_t max_commands{65536};
  /** @brief Maximum summed original text bytes; repeated text runs count separately. */
  std::size_t max_text_bytes{4 * 1024 * 1024};
  /** @brief Maximum visited text graphemes plus clipped fill cells and shadow footprint budget.
   * Shadows charge twice their clipped non-occluded cells to include whole-grapheme edges. */
  std::size_t max_work{4 * 1024 * 1024};
};

/** @brief Observable full-frame failure; no partial buffer is returned. */
enum class RenderErrorKind {
  /** @brief The command count exceeds its cap. */
  COMMAND_LIMIT,
  /** @brief Summed original text bytes exceed their cap. */
  TEXT_BYTE_LIMIT,
  /** @brief Visited graphemes plus clipped fill cells exceed their cap. */
  WORK_LIMIT,
  /** @brief A text run's complete captured width policy differs from the frame policy. */
  POLICY_MISMATCH,
  /** @brief Buffer creation or placement failed; RenderError::buffer_error describes it. */
  BUFFER_ERROR,
  /** @brief Temporary renderer storage could not be allocated or represented. */
  ALLOCATION_FAILURE,
  /** @brief A selected text range exceeds its borrowed grapheme sequence. */
  INVALID_TEXT_RANGE,
  /** @brief An unrecognized shadow mode or opacity outside 0..100. */
  INVALID_SHADOW
};

/** @brief Owning renderer error, independent of the scene lifetime. */
struct RenderError {
  /** @brief Failure category. */
  RenderErrorKind kind{};
  /** @brief Underlying error, meaningful only when kind is buffer_error. */
  CellBufferError buffer_error{};
  /** @brief Compare both owning error fields.
   * @param other Value whose corresponding fields are compared.
   * @return True when every compared field is equal; false otherwise.
   */
  bool operator==(const RenderError &other) const noexcept = default;
};

/**
 * @brief Render a deterministic fresh frame, independent of diff/damage/output code.
 * @param size Owning cell extents; negative components normalize to zero.
 * @param commands Scene borrowed only during this synchronous call, with its text.
 * @param policy Complete owning width policy; every text run must match, even offscreen.
 * @param limits Owning scene/work/buffer caps; rejection never truncates a scene.
 * @return An independent buffer owning all display bytes/styles, or explicit failure.
 *
 * Any thread may call with stable input; there is no I/O, global state, callback or
 * terminal affinity. Concurrent calls on unchanged input are safe. The call never
 * mutates or invalidates inputs and retains no borrow. Buffer view invalidation follows
 * CellBuffer. Allocation failures become errors. The caller owns frame scheduling
 * and layout/paint invalidation, including width-policy changes.
 *
 * Text advances by whole measured graphemes using wide arithmetic. New glyphs are
 * placed only when their complete footprint fits clip and surface. Touching an old
 * wide continuation clears its lead as well, possibly outside the new clip, to
 * preserve complete clusters. Fill has the same atomic old-cluster cleanup rule.
 */
[[nodiscard]] std::expected<CellBuffer, RenderError> renderFullFrame(CellSize size,
                                                                     std::span<const RenderCommand> commands,
                                                                     WidthPolicy policy = {}, RenderLimits limits = {});

} // namespace portals
