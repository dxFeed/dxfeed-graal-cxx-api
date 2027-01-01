// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/text_annotations.hpp>

#include <cstddef>
#include <expected>
#include <memory>
#include <stop_token>

namespace portals {

/** @brief Explicit lexical profile and bounded per-call input/output policy. */
struct TextAnnotationScanOptions {
  DocumentHighlighterOptions highlighter; ///< Existing finite lexical profile; no AST or language autodetection.
  std::size_t inputBytesPerTurn{4096};    ///< Maximum bytes offered to the strict UTF-8 decoder per advance.
  std::size_t scalarsPerTurn{256};        ///< Fixed-workspace scalar output capacity, 1..256.
  std::size_t runsPerTurn{128};           ///< Fixed-workspace lexical output capacity, 1..128.
};

/** @brief Progress from one bounded decoder/scanner turn; admission and emission are separate. */
struct TextAnnotationScanProgress {
  DocumentHighlightStatus status{DocumentHighlightStatus::NEED_INPUT}; ///< Input/work/output boundary or completed EOF.
  std::size_t inputBytesConsumed{}; ///< Source bytes admitted by the decoder in this turn.
  std::size_t scalarsConsumed{};    ///< Previously decoded scalars admitted by the lexer in this turn.
  std::size_t runsProduced{};       ///< Lexical runs staged in this turn, before optional coalescing.
};

/** @brief Resumable owning adapter of DocumentDecoder and DocumentHighlighter.
 * A scan starts at the proven initial lexical context of the complete finite snapshot.
 * It owns no UI, callback, scheduler or mutable document. Run it within an existing
 * executor job, retain its TextAnnotationWork lease until actual execution ends, and
 * poll that lease's cancellation between advance calls. Cancellation is not preemption.
 */
class TextAnnotationScan {
public:
  /** @param key Source identity to qualify; successful calls replace only decoding/profile/backend fields.
   * @param options Actual decoder/scanner processing configuration.
   * @return Success, INVALID_ARGUMENT or NO_MEMORY; failure preserves the key.
   * Supported representations are raw-utf8 and canonical-lf. Key strings keep their allocators.
   */
  static std::expected<void, SourceError> qualify(TextAnnotationKey &key, TextAnnotationScanOptions options = {});
  /** @param snapshot Immutable complete finite source with qualifications from qualify().
   * @param options Actual configuration, checked against every corresponding key field.
   * @return Owning bounded scan or a typed qualification/admission failure.
   * canonical-lf rejects CR bytes. UTF-8 BOM bytes remain in snapshot coverage with no syntax override.
   */
  static std::expected<TextAnnotationScan, SourceError> create(std::shared_ptr<const TextAnnotationSnapshot> snapshot,
                                                               TextAnnotationScanOptions options = {});
  ~TextAnnotationScan();                              ///< Release unpublished staging and workspace, without callbacks.
  TextAnnotationScan(TextAnnotationScan &&) noexcept; ///< Transfer single-owner work state.
  /** @param other Work to transfer. @return This scan after releasing prior work state. */
  TextAnnotationScan &operator=(TextAnnotationScan &&other) noexcept;
  TextAnnotationScan(const TextAnnotationScan &) = delete;

  /** @param stop Cooperative cancellation observed before a bounded decoder/scanner turn.
   * @return Progress preserving NEED_INPUT, OUTPUT_FULL, WORK_LIMIT and DONE separately,
   * or sticky CANCELLED, UNSUPPORTED, PAGE_TOO_LARGE, NO_MEMORY or INVALID_REPLY failure.
   * Persistent EOF is drained until DONE; no partial result becomes externally visible.
   */
  std::expected<TextAnnotationScanProgress, SourceError> advance(std::stop_token stop = {});
  /** @return Qualified immutable exact result only after DONE, WOULD_BLOCK before completion,
   * CLOSED for a moved-from scan, or its sticky failure. Copies do not retain active-work admission.
   */
  std::expected<std::shared_ptr<const TextAnnotations>, SourceError> result() const;

private:
  struct Impl;
  explicit TextAnnotationScan(std::unique_ptr<Impl> impl) noexcept;
  std::unique_ptr<Impl> impl_;
};

} // namespace portals
