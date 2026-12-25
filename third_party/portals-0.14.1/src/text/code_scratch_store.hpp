// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/source_budget.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>

namespace portals::detail {

/** @brief Worker-only configurable single-page cache options. */
struct CodeScratchOptions {
  static constexpr std::size_t DEFAULT_PAGE_BYTES = 8 * 1024; ///< Default one-page cache capacity.
  static constexpr std::size_t MAX_PAGE_BYTES = 1024 * 1024;  ///< Validation cap for a single page.
  std::size_t pageBytes{DEFAULT_PAGE_BYTES};                  ///< One allocated cache page, in bytes.
};

class CodeScratchBudget;
class CodeScratchStore;

/** @brief Move-only reservation of logical scratch disk extent.
 * The reservation returns its bytes to the shared CodeScratchBudget on destruction.
 * The budget root is retained by the extent so its counters outlive every reservation.
 */
class CodeScratchExtent {
public:
  CodeScratchExtent() = default;
  ~CodeScratchExtent();
  CodeScratchExtent(CodeScratchExtent &&other) noexcept;
  CodeScratchExtent &operator=(CodeScratchExtent &&other) noexcept;
  CodeScratchExtent(const CodeScratchExtent &) = delete;
  CodeScratchExtent &operator=(const CodeScratchExtent &) = delete;
  /** @return Reserved logical disk bytes; zero for an empty or moved-from extent. */
  std::uint64_t bytes() const noexcept;

private:
  friend class CodeScratchBudget;
  friend class CodeScratchStore;
  CodeScratchExtent(std::shared_ptr<CodeScratchBudget> root, std::uint64_t bytes) noexcept;
  void absorb(CodeScratchExtent &&other) noexcept;
  std::shared_ptr<CodeScratchBudget> root_;
  std::uint64_t bytes_{};
};

/** @brief Shared atomic quota for aggregate logical disk extents of all stores.
 * The root is thread-safe and owns no global registry. Stores and extents hold
 * shared ownership so counters remain alive until the last holder retires.
 */
class CodeScratchBudget {
public:
  /** @param maxBytes Nonnegative aggregate logical disk extent quota.
   * @return Shared root, or NO_MEMORY.
   */
  static std::expected<std::shared_ptr<CodeScratchBudget>, SourceError> create(std::uint64_t maxBytes);
  /** @param bytes Logical extent bytes to reserve before an extension.
   * @return Owning extent, PAGE_TOO_LARGE if bytes exceed the total quota,
   * WOULD_BLOCK if aggregate currently available quota is insufficient, or
   * CLOSED if the root no longer has an owner; bytes==0 returns an empty extent.
   */
  std::expected<CodeScratchExtent, SourceError> reserve(std::uint64_t bytes) noexcept;
  /** @return Configured aggregate logical disk quota. */
  std::uint64_t maxBytes() const noexcept;
  /** @return Reserved logical disk bytes currently retained by live extents. */
  std::uint64_t usedBytes() const noexcept;

private:
  friend class CodeScratchExtent;
  explicit CodeScratchBudget(std::uint64_t maxBytes) noexcept;
  void release(std::uint64_t bytes) noexcept;
  std::uint64_t maxBytes_{};
  std::atomic<std::uint64_t> usedBytes_{0};
  std::weak_ptr<CodeScratchBudget> self_;
};

struct CodeScratchImpl;

/** @brief Worker-only blocking scratch byte store with one bounded dirty page cache.
 * POSIX owns an anonymous std::tmpfile. Windows builds a bounded candidate under
 * GetTempPathW (fixed MAX_PATH buffer including terminator; oversized path or
 * candidate is PAGE_TOO_LARGE, with bounded collision retries), creates a new file
 * with CREATE_NEW and FILE_FLAG_DELETE_ON_CLOSE, and transfers the HANDLE through
 * _open_osfhandle/_fdopen. The store never constructs a user-selected path, never
 * overwrites/deletes a pre-existing path, sets _IONBF immediately, and
 * closes/deletes its own file on destruction/error. Reads and writes are
 * non-throwing expected APIs. There are no UI callbacks, source ownership,
 * threads, scheduling, cancellation tokens or BufferPointer-like views.
 *
 * Contract:
 * - create validates non-null roots and 0 < options.pageBytes <= MAX_PAGE_BYTES;
 *   SourceBudget credits (FIXED_CREDIT_BYTES + pageBytes bytes, one page) are
 *   acquired before Impl, cache or file allocation and released last after the
 *   backing file/cache are closed.
 * - size() is the committed visible extent. Writes require offset <= size(); gaps
 *   and reads beyond committed size return INVALID_ARGUMENT. A store's newSize
 *   above diskBudget.maxBytes() is PAGE_TOO_LARGE before reservation; aggregate
 *   unavailability for a valid extension is WOULD_BLOCK. Physical extents are
 *   reserved from CodeScratchBudget before an extending write mutates cache or
 *   file; an admitted extension remains reserved until store retirement even if
 *   the write later poisons the store. size() never advances on failure.
 * - The cache holds one pageBytes-aligned window. A dirty page writes back
 *   before switching to another page or on flush(); writes may span pages and
 *   overwrite existing bytes, including backwards restyles. Any I/O failure
 *   poisons the store: the first fatal error is retained and every later
 *   read/write/flush returns that error. Partial overwrite is not rolled back.
 * - Operations on a moved-from store return CLOSED. size() returns zero.
 */
class CodeScratchStore {
public:
  /** Conservative fixed FILE/Impl/accounting allowance charged once per store. */
  static constexpr std::size_t FIXED_CREDIT_BYTES = 4096;
  static constexpr std::size_t CACHE_CREDIT_PAGES = 1;

  ~CodeScratchStore();
  CodeScratchStore(CodeScratchStore &&other) noexcept;
  CodeScratchStore &operator=(CodeScratchStore &&other) noexcept;
  CodeScratchStore(const CodeScratchStore &) = delete;
  CodeScratchStore &operator=(const CodeScratchStore &) = delete;

  /** @param budget Root RAM/work ledger; non-null.
   * @param diskBudget Shared logical disk extent quota; non-null.
   * @param options Cache page configuration.
   * @return Owning move-only store, INVALID_ARGUMENT for invalid roots/options,
   * the root budget admission error, PAGE_TOO_LARGE for an oversized Windows
   * temporary path/candidate, NO_MEMORY, or IO_ERROR from temporary-file setup.
   */
  static std::expected<CodeScratchStore, SourceError> create(std::shared_ptr<SourceBudget> budget,
                                                             std::shared_ptr<CodeScratchBudget> diskBudget,
                                                             CodeScratchOptions options = {});
  /** @return Committed visible byte extent; zero for a moved-from store. */
  std::uint64_t size() const noexcept;
  /** @return This store's credited resident workspace capacity, including its
   * allowance and cache, or zero after move. Take this allocation-free, no-I/O
   * snapshot on its worker while exclusively owning the mutable store.
   */
  std::size_t workspaceBytes() const noexcept;
  /** @param offset Committed byte offset; offset+destination.size() must fit size().
   * @param destination Caller-owned output filled without exposing uninitialized bytes.
   * @return Success, CLOSED for moved-from, original fatal error if poisoned,
   * or INVALID_ARGUMENT for out-of-range/extending reads.
   */
  std::expected<void, SourceError> read(std::uint64_t offset, std::span<std::byte> destination);
  /** @param offset Must be <= size(); append or overwrite only.
   * @param source Caller-owned input; no aliasing with internal storage is exposed.
   * @return Success, CLOSED for moved-from, original fatal error if poisoned,
   * INVALID_ARGUMENT for gaps/overflow, PAGE_TOO_LARGE beyond quota or stream
   * range, or WOULD_BLOCK when aggregate disk quota is currently unavailable.
   */
  std::expected<void, SourceError> write(std::uint64_t offset, std::span<const std::byte> source);
  /** @brief Write back the dirty cached page and check the file flush result.
   * @return Success, CLOSED for moved-from, original fatal error if poisoned,
   * or IO_ERROR (poisoning the store) when write-back fails.
   */
  std::expected<void, SourceError> flush();

private:
#if defined(PORTALS_CODE_SCRATCH_STORE_TESTING)
  friend class CodeScratchTestAccess;
#endif
  CodeScratchStore(SourceCredit credit, std::shared_ptr<CodeScratchBudget> diskBudget,
                   std::unique_ptr<CodeScratchImpl> impl) noexcept;
  SourceCredit credit_;
  std::shared_ptr<CodeScratchBudget> diskBudget_;
  CodeScratchExtent diskExtent_;
  std::unique_ptr<CodeScratchImpl> impl_;
};

} // namespace portals::detail
