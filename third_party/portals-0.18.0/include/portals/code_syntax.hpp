// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/code_language.hpp>
#include <portals/document_encoding.hpp>
#include <portals/document_highlight_types.hpp>
#include <portals/document_source.hpp>
#include <portals/worker_storage.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string_view>
#include <utility>

namespace portals {

/** @brief Explicit lexical policy for one source artifact, independent of its viewport. */
struct CodeSyntaxOptions {
  const CodeLanguageProfile *language{};                          ///< Static profile returned by findCodeLanguage.
  DocumentDecoderOptions decoder{.hint = DocumentEncoding::UTF8}; ///< Codec, malformed-input and NUL policy.
  std::size_t lexerBytes{4 * 1024 * 1024}; ///< Requested vendor heap capacity, including allowances; not RSS.
  std::size_t projectionBytes{64 * 1024};  ///< Maximum original bytes in one projection request.
  std::uint64_t scratchBytes{4ULL * 1024 * 1024 * 1024}; ///< Aggregate physical scratch quota for this artifact.
  DocumentHighlighterOptions sql{}; ///< PLAIN auto-selects SQL/MySQL; an explicit SQL dialect overrides it.
};

/** @brief Theme-independent role over original encoded source bytes. */
struct CodeSyntaxRun {
  std::uint64_t sourceOffset{}; ///< Inclusive original byte start, distinct from canonical UTF-8 positions.
  std::uint64_t sourceLength{}; ///< Nonempty original byte count.
  std::string_view role;        ///< Static syntax.* role key, valid independently of the document's lifetime.
};

/** @brief Finite projection progress; output can resume at the next original byte. */
struct CodeSyntaxProjection {
  std::size_t produced{};           ///< Initialized qualified prefix of caller run storage.
  std::uint64_t nextSourceOffset{}; ///< First unprojected requested byte, or requested end.
  bool complete{};                  ///< Every requested byte was covered, including an omitted encoding BOM.
};

/** @brief Typed source/admission failure with an optional unchanged decoder diagnostic. */
struct CodeSyntaxFailure {
  DocumentError source; ///< Original source/native/budget failure; no generic error replaces its cause.
  std::optional<DocumentDecodeResult>
    decoding; ///< Exact rejected raw offset, length and decoder status, when applicable.

  /** @param error Original source category and optional native/admission details. */
  CodeSyntaxFailure(DocumentError error) : source(std::move(error)) {
  }

  /** @param error Original source failure. @param diagnostic Precise decoder rejection, if any. */
  CodeSyntaxFailure(DocumentError error, std::optional<DocumentDecodeResult> diagnostic)
      : source(std::move(error)), decoding(diagnostic) {
  }
};

/** @brief Finite local preview policy for one bounded decoded scalar fragment.
 * The fragment is never a source snapshot, never seals a source revision and
 * never qualifies exact whole-document syntax. A fresh full Lex starts at local
 * fragment byte zero, so lexical context before the fragment (including an open
 * string or nested comment) and EOF comment/string context are preview-local
 * only. Byte offsets are the caller's original encoded coordinates and may start
 * at an arbitrary cold-seek offset; an omitted source BOM is not an input scalar.
 */
struct CodeSyntaxPreviewOptions {
  const CodeLanguageProfile *language{};    ///< Static profile returned by findCodeLanguage.
  std::size_t maxCanonicalBytes{64 * 1024}; ///< Maximum canonical UTF-8 bytes before allocation or I/O.
  std::size_t lexerBytes{1024 * 1024};      ///< Shared requested heap capacity for buffers and vendor allocations.
  std::uint64_t scratchBytes{2ULL * 1024 * 1024}; ///< Aggregate physical scratch quota for this finite call.
  std::optional<std::uint64_t> projectionBegin;   ///< First output raw byte; keep all original input on retry.
};

/** @brief Produce a finite role preview for caller-provided decoded scalars.
 *
 * Call on a worker: the bounded implementation may use private scratch files.
 * Nonempty scratch-backed calls return UNSUPPORTED on Emscripten; its default
 * memory filesystem cannot provide the required bounded resident storage.
 * PREVIEW ONLY: no source snapshot, revision seal or EXACT whole-document claim
 * is made. The caller borrows its original scalar records; this function never
 * mutates them. Generic profiles allocate a bounded canonical UTF-8 window plus
 * a bounded canonical start vector under CodeAllocationBudget, then use
 * CodeLexicalDocument with bounded scratch line/style stores and one fresh full
 * Lex(0, fragmentCanonicalEOF) under CodeVendorSinglePassScope. Their roles use
 * shared configuration and runtime style metadata mapped by codeStyleRole.
 * SQL profiles reuse the bounded native tokenizer with the matching dialect;
 * they need neither a canonical text copy nor scratch files for local previews.
 * Styles are read at each scalar's canonical first byte and coalesced over
 * contiguous original encoded intervals; no source-sized style array is built.
 *
 * Validation rejects foreign profiles, null budget, zero caps, invalid Unicode
 * scalar values (surrogates/out of range), byte lengths outside 1..4, raw
 * offset/length overflow, noncontiguous scalar raw intervals, and canonical
 * UTF-8 lengths exceeding maxCanonicalBytes before reserving or allocating.
 * Empty input succeeds with zero runs and no I/O; nonempty input with empty
 * output is invalid. Output is a finite prefix: it may stop before an unaccepted
 * scalar when output fills, returning that scalar's raw byte offset in
 * nextSourceOffset for resume. Retry with the entire original input and set
 * projectionBegin to that cursor; dropping an input prefix would create a new
 * local lexical context and can change later roles. On any failure the supplied output prefix is
 * discarded and credits/scratch extents are returned before return. Fragment
 * lexical context (including a comment opened inside the fragment through EOF)
 * is local preview context, not proof of full-document context.
 *
 * @param input Caller-owned finite decoded scalars in contiguous original byte intervals.
 * @param budget Shared SourceBudget root; fragment allowance, CodeAllocationBudget and stores precharge here.
 * @param options Static profile, canonical cap, lexer heap and scratch quota.
 * @param output Caller-owned finite run storage, borrowed for this call only.
 * @param stop Cooperative cancellation checked around reads and scalar loops.
 * @return Finite preview progress or a typed source/budget/admission failure.
 */
std::expected<CodeSyntaxProjection, CodeSyntaxFailure>
previewCodeSyntax(std::span<const DecodedScalar> input, std::shared_ptr<SourceBudget> budget,
                  CodeSyntaxPreviewOptions options, std::span<CodeSyntaxRun> output, std::stop_token stop = {});

/** @brief Worker-owned source-qualified syntax artifact with bounded resident workspace.
 * Creation delegates full-source qualification to the selected shared backend.
 * The generic backend completes its decoding/index and full lexical passes
 * without retaining a whole-source text copy. An artifact is returned only
 * after backend output, scratch flush and source revision sealing succeed.
 * The selected codec/profile and configured memory or scratch capacity may
 * reject an input with a typed failure; catalogue membership alone does not
 * promise a particular backend or grammar accuracy. Emscripten scratch-backed
 * artifacts return UNSUPPORTED instead of spilling source-sized state into MEMFS.
 *
 * Create, use and retire this heavy owner on workers. Store it as a
 * WorkerStorageValue in the host's BackgroundWorkerStorage; UI owners retain
 * only a WorkerStorageLease and finite prepared run windows. Destruction may
 * retire scratch file handles and belongs to a worker or final post-UI host
 * teardown. The factory starts no thread and creates no scheduler or UI task.
 */
class CodeSyntaxDocument final : public WorkerStorageValue {
public:
  /** @param source Strong existing source with known extent, seeking and read sessions.
   * @param options Static language and configurable bounded lexical/projection/scratch policy.
   * @param stop Source-job cancellation, independent of later viewport requests.
   * @return Fully sealed worker artifact or an original typed failure. Call on
   * a worker; no artifact or partial exact result escapes a failed creation.
   */
  static std::expected<std::unique_ptr<CodeSyntaxDocument>, CodeSyntaxFailure>
  create(std::shared_ptr<ByteDocumentSource> source, CodeSyntaxOptions options, std::stop_token stop = {});

  ~CodeSyntaxDocument() override; ///< Retire private scratch/cache storage on its owning worker.
  CodeSyntaxDocument(const CodeSyntaxDocument &) = delete;
  CodeSyntaxDocument &operator=(const CodeSyntaxDocument &) = delete;

  /** @return Borrowed captured metadata, valid while this worker owner lives; no I/O. */
  const DocumentMetadata &metadata() const noexcept;
  /** @return Selected process-lifetime static profile; no I/O. */
  const CodeLanguageProfile &language() const noexcept;
  /** @return Resolved encoding after the successful complete decoding pass; no I/O. */
  DocumentEncoding encoding() const noexcept;
  /** @return Own retained credited resident workspace capacity, including
   * wrapper/engine allowances and caches. Excludes independently accounted
   * shared source/provider ownership, disk extents and transient projections.
   * Take this allocation-free, no-I/O snapshot under exclusive worker ownership
   * between operations, for example before WorkerStorageBuild::commit().
   */
  std::size_t workspaceBytes() const noexcept;

  /** @param begin Inclusive original encoded byte position.
   * @param end Exclusive original byte position within the captured source extent.
   * @param output Finite caller-owned run storage, borrowed only during this call.
   * @param stop Independent projection cancellation; a fresh request can reuse the artifact.
   * @return Qualified progress after a fresh source batch seals, WOULD_BLOCK
   * for an overlapping exclusive projection, or an original typed failure.
   * A valid empty range returns zero runs without I/O or revision revalidation;
   * it does not certify a new source revision. Nonempty work is bounded by
   * projectionBytes and can resume when output fills. Omitted BOM bytes produce
   * no role run. On any failure discard the entire supplied output prefix,
   * which may have changed before a final seal failed. Publish only successful
   * results still matching the caller's source/profile/codec identity.
   */
  std::expected<CodeSyntaxProjection, CodeSyntaxFailure>
  project(std::uint64_t begin, std::uint64_t end, std::span<CodeSyntaxRun> output, std::stop_token stop = {}) const;

private:
  struct Impl;
  explicit CodeSyntaxDocument(std::unique_ptr<Impl> impl) noexcept;
  std::unique_ptr<Impl> impl_;
};

} // namespace portals
