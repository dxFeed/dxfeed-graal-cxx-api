// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include "code_lexical_document.hpp"
#include <portals/document_encoding.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>

namespace portals::detail {

/** @brief One scalar's distinct canonical UTF-8 and original encoded byte intervals.
 * EOF uses both captured extents with zero lengths. An anchor inside an omitted
 * BOM projects to the first scalar (or EOF when there is no scalar). The caller
 * retains its original requested anchor independently of this projection.
 */
struct CodeInputPosition {
  std::uint64_t canonicalOffset{}; ///< Inclusive canonical UTF-8 scalar start.
  std::uint64_t sourceOffset{};    ///< Inclusive original encoded scalar start.
  std::uint8_t canonicalLength{};  ///< UTF-8 scalar length, or zero at EOF.
  std::uint8_t sourceLength{};     ///< Original scalar/subpart length, or zero at EOF.
};

/** @brief Typed input failure with the unchanged decoder diagnostic when decoding failed. */
struct CodeInputFailure {
  SourceError code{SourceError::INVALID_ARGUMENT}; ///< Source, admission or decoding category.
  std::optional<DocumentDecodeResult> decoding;    ///< Exact rejected raw offset/length and decoder status.
};

/** @brief Bounded raw-range scalar projection progress; no text bytes are retained. */
struct CodeInputPositions {
  std::size_t produced{};           ///< Initialized prefix of caller positions.
  std::uint64_t nextSourceOffset{}; ///< First unprojected raw byte, or requested end on completion.
  bool complete{};                  ///< Entire requested raw range was covered, including an omitted BOM.
};

struct CodeDecodedInputImpl;

/** @brief Worker-local virtual UTF-8 view with bounded RAM and paged coarse byte mapping.
 * create() performs one contiguous raw decoding/index pass. Only 16-byte coarse
 * mapping records and line metadata reach scratch; converted text is never
 * persisted or retained in proportion to source size. Reads restore a real
 * decoder boundary and decode only a bounded prefix plus the requested window.
 *
 * The caller owns the borrowed immutable raw input for this object's complete
 * lifetime and seals its transaction before publishing exact results. This
 * component supplies neither revision validation nor UI/scheduling/thread
 * synchronization. It must be used and destroyed on a worker. Any failed
 * mutable staged operation poisons this instance with its first typed cause.
 */
class CodeDecodedInput final : public CodeCanonicalInput {
public:
  static constexpr std::size_t RAW_PAGE_BYTES = 8 * 1024;         ///< Maximum raw input read and retained raw window.
  static constexpr std::size_t SCALAR_CAPACITY = 256;             ///< Fixed decoded scalar workspace.
  static constexpr std::uint64_t MAPPING_STRIDE_BYTES = 8 * 1024; ///< Minimum canonical spacing between checkpoints.

  /** @param raw Borrowed immutable original bytes with a fixed exact extent.
   * @param budget Shared RAM ledger, precharged before workspace allocation.
   * @param disk Shared aggregate scratch extent quota.
   * @param options Existing decoder encoding, malformed/NUL and work policies.
   * @param stop Cooperative cancellation of the one full indexing pass.
   * @return Fully indexed virtual input or exact failure. MALFORMED maps to
   * INVALID_REPLY with diagnostic; unresolved/unsupported policies map to UNSUPPORTED.
   * No success here qualifies the external source revision or publishes exact roles.
   */
  static std::expected<CodeDecodedInput, CodeInputFailure>
  create(CodeByteInput &raw, std::shared_ptr<SourceBudget> budget, std::shared_ptr<CodeScratchBudget> disk,
         DocumentDecoderOptions options, std::stop_token stop = {});

  ~CodeDecodedInput() override;
  CodeDecodedInput(CodeDecodedInput &&) noexcept;
  CodeDecodedInput(const CodeDecodedInput &) = delete;
  CodeDecodedInput &operator=(const CodeDecodedInput &) = delete;

  /** @return Captured canonical UTF-8 extent, excluding an omitted BOM; zero after move. */
  std::uint64_t size() const noexcept override;
  /** @return Own credited resident workspace, including mapping scratch and any
   * not-yet-transferred line index, or zero after move. Excludes the borrowed raw
   * input. No I/O; take this snapshot on the worker at an exclusive artifact boundary.
   */
  std::size_t workspaceBytes() const noexcept;
  /** @return Captured original encoded extent; zero after move. */
  std::uint64_t rawSize() const noexcept;
  /** @return Resolved encoding, or UNRESOLVED after move. */
  DocumentEncoding encoding() const noexcept;
  /** @return Original omitted BOM length; zero after move. */
  std::uint8_t bomLength() const noexcept;
  /** @return Whether explicit encoding conflicted with the original BOM. */
  bool bomMismatch() const noexcept;
  /** @return First operation failure, including decoder diagnostic; absent for a valid instance. */
  std::optional<CodeInputFailure> failure() const noexcept;
  /** @return True only when a retained CANCELLED/WOULD_BLOCK projection failure
   * was cleared. The caller must exclusively own this completed artifact at a
   * new independent projection boundary and have discarded the previous partial
   * output. Never call within a failed compound operation. No I/O, index mutation,
   * opaque checkpoint reset or fatal-cause recovery is performed; false for moved
   * instances, no failure, or any other failure category.
   */
  bool resetTransientFailure() noexcept;

  /** @param offset Canonical UTF-8 start, possibly inside a multibyte scalar.
   * @param destination Exact finite caller-owned output within size().
   * @param stop Cooperative cancellation, also checked after raw provider callbacks.
   * @return Exact requested bytes, original failure, CLOSED after move, or
   * INVALID_ARGUMENT for an out-of-range request. A failed operation may initialize
   * an output prefix; the containing job discards all output on failure.
   */
  std::expected<void, SourceError> read(std::uint64_t offset, std::span<std::byte> destination,
                                        std::stop_token stop) override;
  /** @param offset Canonical byte anchor in inclusive [0,size()].
   * @param stop Cooperative cancellation.
   * @return Containing scalar/EOF mapping or typed failure; the requested anchor is not mutated.
   */
  std::expected<CodeInputPosition, SourceError> locateCanonical(std::uint64_t offset, std::stop_token stop = {});
  /** @param offset Original encoded byte anchor in inclusive [0,rawSize()].
   * @param stop Cooperative cancellation.
   * @return Containing scalar/EOF mapping, including BOM projection, or typed failure.
   */
  std::expected<CodeInputPosition, SourceError> locateSource(std::uint64_t offset, std::stop_token stop = {});
  /** @param sourceBegin Inclusive original byte anchor.
   * @param sourceEnd Exclusive original end; begin <= end <= rawSize().
   * @param output Finite scalar-position storage; must be nonempty for a nonempty range.
   * @param stop Cooperative cancellation.
   * @return One bounded projection batch, using one coarse lookup and decoder
   * scan. Scalars overlapping the range are emitted whole, possibly beginning
   * before sourceBegin; the caller clips them. Omitted BOM bytes produce no
   * records, EOF records are not emitted. Resume at nextSourceOffset after
   * consuming the accepted prefix. Failure preserves the first typed cause.
   */
  std::expected<CodeInputPositions, SourceError> projectPositions(std::uint64_t sourceBegin, std::uint64_t sourceEnd,
                                                                  std::span<CodeInputPosition> output,
                                                                  std::stop_token stop = {});
  /** @return Move-only same-pass line index exactly once, CLOSED after transfer/move,
   * or the first retained failure. No second decode/index scan is performed.
   */
  std::expected<CodeLineIndex, SourceError> takeLineIndex();

private:
  explicit CodeDecodedInput(std::unique_ptr<CodeDecodedInputImpl> impl) noexcept;
  std::unique_ptr<CodeDecodedInputImpl> impl_;
};

} // namespace portals::detail
