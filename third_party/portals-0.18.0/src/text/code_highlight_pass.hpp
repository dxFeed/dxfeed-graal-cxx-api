// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include "code_scratch_store.hpp"
#include <expected>
#include <memory>
#include <optional>
#include <portals/code_language.hpp>
#include <portals/code_syntax.hpp>
#include <portals/document_encoding.hpp>
#include <portals/document_source.hpp>
#include <portals/worker_storage.hpp>
#include <span>
#include <stop_token>
#include <string_view>
#include <utility>

namespace portals::detail {
/** @brief Worker lexical policy, independent of a viewport or navigation generation. */
struct CodeHighlightPassOptions {
  const CodeLanguageProfile *language{}; ///< Static entry returned by findCodeLanguage; foreign pointers are rejected.
  DocumentDecoderOptions decoder{.hint = DocumentEncoding::UTF8}; ///< Canonical conversion and validation policy.
  std::size_t lexerBytes{4 * 1024 * 1024}; ///< Maximum simultaneous requested vendor heap, not process RSS.
  std::size_t projectionBytes{64 * 1024};  ///< Maximum original bytes in one finite projection request.
};

using CodeRoleRun = CodeSyntaxRun;
using CodeRoleProjection = CodeSyntaxProjection;
using CodeHighlightFailure = CodeSyntaxFailure;
struct CodeHighlightPassImpl;

/** @brief Source-qualified worker-owned lexical artifact for one immutable source/profile/codec.
 * Creation performs one contiguous decoder/index pass and one full Lex call. Only
 * paged mapping, line metadata and compressed styles reach scratch; source text
 * remains in its provider. No artifact is returned until Lex, scratch flush and
 * the original read batch's seal all succeed. This implementation is the generic
 * Lexilla path; native resumable profiles are selected by the enclosing service.
 *
 * Store this value in BackgroundWorkerStorage. UI owners retain only a lease and
 * finite prepared role windows, never this payload or its file handles. Retirement
 * runs on a worker or final post-UI host teardown. Projection uses a fresh sealed
 * batch and a nonblocking exclusive cache borrow; cancellation retires only that
 * projection, not the completed source artifact.
 */
class CodeHighlightPass final : public WorkerStorageValue {
public:
  /** @param source Strong existing source with seekable read sessions and known extent.
   * @param disk Shared aggregate scratch quota; source-sized allocations are forbidden in RAM.
   * @param options Static profile and bounded workspace/projection policy.
   * @param stop Source-job cancellation, independent of viewport replacement.
   * @return Fully sealed artifact or typed source/admission/lexical failure.
   */
  static std::expected<std::unique_ptr<CodeHighlightPass>, CodeHighlightFailure>
  create(std::shared_ptr<ByteDocumentSource> source, std::shared_ptr<CodeScratchBudget> disk,
         CodeHighlightPassOptions options, std::stop_token stop = {});
  ~CodeHighlightPass() override;
  CodeHighlightPass(const CodeHighlightPass &) = delete;
  /** @return Captured source metadata, available without I/O. */
  const DocumentMetadata &metadata() const noexcept;
  /** @return Static selected profile, available without I/O. */
  const CodeLanguageProfile &language() const noexcept;
  /** @return Selected decoder encoding after the complete successful pass. */
  DocumentEncoding encoding() const noexcept;
  /** @return Retained owned workspace capacity including accounting allowances.
   * Excludes independently admitted shared source/provider ownership and transient
   * projections. Call on an exclusively borrowed worker artifact between operations.
   */
  std::size_t workspaceBytes() const noexcept;

  /** @param begin Inclusive original byte position.
   * @param end Exclusive original byte position, within the captured source extent.
   * @param output Finite caller-owned run storage, borrowed for this call only.
   * @param stop Projection cancellation; a later independent projection can reuse the artifact.
   * @return Sealed finite roles/progress, WOULD_BLOCK for concurrent borrow, or typed failure.
   * An empty range returns no runs without I/O or revision revalidation.
   * Any failure invalidates the entire supplied output prefix. The caller publishes
   * only a successful result and must compare its source/profile/codec identity.
   */
  std::expected<CodeRoleProjection, CodeHighlightFailure>
  project(std::uint64_t begin, std::uint64_t end, std::span<CodeRoleRun> output, std::stop_token stop = {});

private:
  explicit CodeHighlightPass(std::unique_ptr<CodeHighlightPassImpl> impl) noexcept;
  std::unique_ptr<CodeHighlightPassImpl> impl_;
};
} // namespace portals::detail
