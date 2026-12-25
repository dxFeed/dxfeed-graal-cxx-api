// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include "code_scratch_store.hpp"
#include <portals/code_syntax.hpp>
#include <portals/document_highlight.hpp>

#include <cstddef>
#include <expected>
#include <memory>
#include <span>
#include <stop_token>

namespace portals::detail {

/** @brief Existing bounded native SQL policy and finite raw-byte projection limit. */
struct CodeNativeSyntaxOptions {
  DocumentHighlighterOptions highlighter{.language = DocumentLanguage::POSTGRESQL_LEXICAL}; ///< SQL or MySQL only.
  DocumentDecoderOptions decoder{.hint = DocumentEncoding::UTF8}; ///< Existing codec/malformed/NUL policy.
  std::size_t projectionBytes{64 * 1024};                         ///< Maximum original bytes in one projection.
};

struct CodeNativeSyntaxImpl;

/** @brief Worker native SQL artifact with compressed styles in original byte coordinates.
 * Creation performs one contiguous source decode/highlight pass with the existing
 * DocumentDecoder and DocumentHighlighter. No canonical UTF-8 copy/index, raw
 * text scratch copy, independent SQL lexer, source-sized RAM or build stop token
 * is retained. The artifact exists only after output flush and source sealing.
 *
 * Create/use/retire this heavy payload on workers or final post-UI host teardown.
 * A UI owner may retain only the enclosing WorkerStorageLease and finite role
 * windows. Provider/source ownership is accounted independently. No thread,
 * scheduler, native file policy or new source protocol is created here.
 */
class CodeNativeSyntax final : public WorkerStorageValue {
public:
  /** @param source Strong known-extent seekable source with read sessions.
   * @param disk Existing aggregate physical scratch quota for all artifact stores.
   * @param options Existing native SQL/highlighter and decoder policy.
   * @param stop Source-job cancellation, never retained by the completed artifact.
   * @return Fully flushed/sealed artifact or original typed source/decoder/resource
   * failure. Only POSTGRESQL_LEXICAL and MYSQL_LEXICAL are supported.
   */
  static std::expected<std::unique_ptr<CodeNativeSyntax>, CodeSyntaxFailure>
  create(std::shared_ptr<ByteDocumentSource> source, std::shared_ptr<CodeScratchBudget> disk,
         CodeNativeSyntaxOptions options, std::stop_token stop = {});
  ~CodeNativeSyntax() override;
  CodeNativeSyntax(const CodeNativeSyntax &) = delete;
  CodeNativeSyntax &operator=(const CodeNativeSyntax &) = delete;

  /** @return Borrowed captured qualified metadata; owner must remain alive; no I/O. */
  const DocumentMetadata &metadata() const noexcept;
  /** @return Resolved encoding after the complete successful decode pass; no I/O. */
  DocumentEncoding encoding() const noexcept;
  /** @return Own credited resident workspace and allowances, excluding shared
   * source/provider ownership, disk extents and transient projections. Take an
   * allocation-free, no-I/O snapshot at an exclusive worker boundary.
   */
  std::size_t workspaceBytes() const noexcept;
  /** @param begin Inclusive original byte anchor.
   * @param end Exclusive original byte end, within the captured source extent.
   * @param output Finite caller-owned role run storage, borrowed for this call.
   * @param stop Independent projection cancellation.
   * @return Sealed finite progress or typed failure; a full output can resume at
   * nextSourceOffset. Valid empty work performs no I/O/revision revalidation.
   * Nonempty work uses a fresh metadata batch and seal, but never rereads raw
   * text or decodes again. Omitted BOM bytes produce no run. Concurrent work
   * returns WOULD_BLOCK. Any failure invalidates the entire supplied output,
   * including a prefix written before a seal failed; future requests may retry.
   */
  std::expected<CodeSyntaxProjection, CodeSyntaxFailure>
  project(std::uint64_t begin, std::uint64_t end, std::span<CodeSyntaxRun> output, std::stop_token stop = {}) const;

private:
  explicit CodeNativeSyntax(std::unique_ptr<CodeNativeSyntaxImpl> impl) noexcept;
  std::unique_ptr<CodeNativeSyntaxImpl> impl_;
};

} // namespace portals::detail
