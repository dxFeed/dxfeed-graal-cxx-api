// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include "code_scratch_store.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <span>
#include <stop_token>

namespace portals::detail {

/** @brief Worker-only line starts and mutable lexer metadata in a paged scratch file.
 * One 16-byte record contains an unsigned 64-bit canonical byte start, signed
 * 32-bit lexer state and signed 32-bit fold level. Records are encoded explicitly;
 * no native struct padding or whole-document RAM array is persisted or retained.
 *
 * The owner creates, uses, moves and destroys the index on a worker. There is no
 * synchronization, scheduling, source ownership or publication. The containing
 * source session supplies its own immutable revision and canonical extent.
 * Line endings and a possible empty final line are decided by that session.
 */
class CodeLineIndex {
public:
  static constexpr std::size_t RECORD_BYTES = 16;      ///< Fixed on-disk bytes per line.
  static constexpr std::int32_t DEFAULT_LEVEL = 0x400; ///< Initial Scintilla-compatible fold base.

  /** @param budget Shared RAM credit root.
   * @param diskBudget Shared aggregate scratch extent quota.
   * @param options Single scratch cache configuration.
   * @return Empty index or the original scratch creation/admission error.
   */
  static std::expected<CodeLineIndex, SourceError> create(std::shared_ptr<SourceBudget> budget,
                                                          std::shared_ptr<CodeScratchBudget> diskBudget,
                                                          CodeScratchOptions options = {});

  ~CodeLineIndex() = default;                         ///< Release only owned scratch storage on the worker.
  CodeLineIndex(CodeLineIndex &&) noexcept = default; ///< Transfer storage without allocation.
  /** @return This index after retiring old storage and transferring ownership. */
  CodeLineIndex &operator=(CodeLineIndex &&) noexcept = default;
  CodeLineIndex(const CodeLineIndex &) = delete;

  /** @param offset Canonical byte start; the first must be zero and later starts strictly increase.
   * @return Success, INVALID_ARGUMENT for unordered starts, PAGE_TOO_LARGE for
   * impossible record growth, CLOSED after move, or the original scratch error.
   * A rejected validation does not change any record.
   */
  std::expected<void, SourceError> appendStart(std::uint64_t offset);
  /** @return Number of committed records; zero for an empty or moved-from index. */
  std::uint64_t lineCount() const noexcept;
  /** @return This index's credited resident scratch workspace, including
   * allowances, or zero after move. No I/O; take this snapshot under exclusive
   * worker ownership, independently of other users of the shared budget root.
   */
  std::size_t workspaceBytes() const noexcept;
  /** @param position Canonical byte position, including logical positions above 4 GiB.
   * @return Greatest line whose start is <= position, ROW_NOT_FOUND if empty,
   * CLOSED after move, or the original scratch read error. The caller validates EOF.
   */
  std::expected<std::uint64_t, SourceError> lineForPosition(std::uint64_t position);
  /** @param line Zero-based committed line number.
   * @return Its canonical start, INVALID_ARGUMENT if absent, or original scratch error.
   */
  std::expected<std::uint64_t, SourceError> lineStart(std::uint64_t line);
  /** @param line Zero-based committed line number.
   * @return Current state, initially zero, or INVALID_ARGUMENT/original scratch error.
   */
  std::expected<std::int32_t, SourceError> state(std::uint64_t line);
  /** @param line Zero-based committed line number. @param value New lexer state.
   * @return Success or INVALID_ARGUMENT/original scratch error; other record fields are preserved.
   */
  std::expected<void, SourceError> setState(std::uint64_t line, std::int32_t value);
  /** @param line Zero-based committed line number.
   * @return Current fold level, initially DEFAULT_LEVEL, or INVALID_ARGUMENT/original scratch error.
   */
  std::expected<std::int32_t, SourceError> level(std::uint64_t line);
  /** @param line Zero-based committed line number. @param value New fold level.
   * @return Success or INVALID_ARGUMENT/original scratch error; other record fields are preserved.
   */
  std::expected<void, SourceError> setLevel(std::uint64_t line, std::int32_t value);
  /** @return Success after flushing staged records, CLOSED after move, or original sticky I/O error. */
  std::expected<void, SourceError> flush();

private:
  CodeLineIndex(std::shared_ptr<CodeScratchBudget> diskBudget, CodeScratchStore store) noexcept;
  std::shared_ptr<CodeScratchBudget> diskBudget_;
  CodeScratchStore store_;
};

struct CodeStyleStoreImpl;

/** @brief Worker-only compressed canonical byte styles with zero for unwritten positions.
 * One dirty 8192-byte logical page stays in RAM. A uniform page persists only
 * a 16-byte descriptor; a nonuniform page uses one reusable 8192-byte payload
 * block. A later uniform restyle retains that block for reuse without repeated
 * payload growth. Sequential partial-page writes are coalesced before deciding
 * whether a dense block is needed. No source-sized RAM allocation is retained.
 * Gaps persist as explicitly initialized zero descriptors in bounded chunks;
 * no sparse-file or uninitialized-byte assumption is used. Backward restyling
 * and zero-filled unwritten last-page tails are supported.
 *
 * A compound write/set is staged, not transactional: cancellation, aggregate
 * quota contention or I/O failure can leave an initialized partial prefix.
 * Arithmetic errors and impossible physical descriptor minima are rejected
 * before mutation. size() is logical; disk quota counts index/payload bytes.
 * The containing exact-result job must discard staged output on any failure.
 * CodeScratchStore retains the first fatal I/O cause. No callback, scheduler,
 * source/revision, UI destruction or concurrent-access guarantee is introduced.
 */
class CodeStyleStore {
public:
  static constexpr std::size_t TRANSFER_BYTES = 8 * 1024; ///< Fixed logical page and dirty style cache bytes.
  static constexpr std::size_t DESCRIPTOR_BYTES = 16;     ///< Physical index bytes per logical style page.
  static constexpr std::uint64_t MAX_EXTENT_BYTES =
    std::numeric_limits<std::int64_t>::max(); ///< Signed 64-bit canonical/scratch position ceiling.

  /** @param budget Shared RAM credit root.
   * @param diskBudget Shared aggregate scratch extent quota.
   * @param options Single scratch cache configuration.
   * @return Empty style store or the original scratch creation/admission error.
   */
  static std::expected<CodeStyleStore, SourceError> create(std::shared_ptr<SourceBudget> budget,
                                                           std::shared_ptr<CodeScratchBudget> diskBudget,
                                                           CodeScratchOptions options = {});

  ~CodeStyleStore();                          ///< Release only owned scratch storage on the worker.
  CodeStyleStore(CodeStyleStore &&) noexcept; ///< Transfer storage without allocation.
  /** @return This store after retiring old storage and transferring ownership. */
  CodeStyleStore &operator=(CodeStyleStore &&) noexcept;
  CodeStyleStore(const CodeStyleStore &) = delete;

  /** @return Logical initialized style extent, independent of physical quota; zero after move. */
  std::uint64_t size() const noexcept;
  /** @return Own credited resident workspace, including the dirty cache and
   * both scratch-store allowances/caches, or zero after move. No I/O; take this
   * snapshot on the worker under exclusive ownership of the mutable store.
   */
  std::size_t workspaceBytes() const noexcept;
  /** @param offset First canonical byte to restyle.
   * @param length Number of bytes receiving style; zero performs no extension.
   * @param style Numeric style value.
   * @param stop Cooperative cancellation, checked between bounded chunks.
   * @return Success, CANCELLED, INVALID_ARGUMENT on offset+length overflow,
   * PAGE_TOO_LARGE for a signed logical overflow or impossible own physical
   * minimum, CLOSED after move, or original scratch error. A dirty page may
   * require additional dense payload admission on page switch or flush().
   */
  std::expected<void, SourceError> set(std::uint64_t offset, std::uint64_t length, std::uint8_t style,
                                       std::stop_token stop = {});
  /** @param offset First canonical byte receiving the supplied styles.
   * @param source Borrowed numeric style bytes, retained only for this call.
   * @param stop Cooperative cancellation, checked between bounded chunks.
   * @return The same failures as set(); empty input does not extend the store.
   */
  std::expected<void, SourceError> write(std::uint64_t offset, std::span<const std::byte> source,
                                         std::stop_token stop = {});
  /** @param offset First canonical byte to project.
   * @param destination Borrowed output; any suffix beyond size() receives zero.
   * @param stop Cooperative cancellation, checked between bounded chunks.
   * @return Success, CANCELLED, INVALID_ARGUMENT on range overflow, CLOSED after
   * move or original sticky scratch error. Failure may leave an initialized output prefix.
   */
  std::expected<void, SourceError> read(std::uint64_t offset, std::span<std::byte> destination,
                                        std::stop_token stop = {});
  /** @param offset Canonical byte position.
   * @return Its numeric style or zero if unwritten, CLOSED after move, or original scratch error.
   */
  std::expected<std::uint8_t, SourceError> styleAt(std::uint64_t offset);
  /** @return Success after flushing staged styles, CLOSED after move, or original sticky I/O error. */
  std::expected<void, SourceError> flush();

private:
  explicit CodeStyleStore(std::unique_ptr<CodeStyleStoreImpl> impl) noexcept;
  std::unique_ptr<CodeStyleStoreImpl> impl_;
};

} // namespace portals::detail
