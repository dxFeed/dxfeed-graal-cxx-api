// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/source_budget.hpp>

#include <atomic>
#include <cstddef>
#include <expected>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <type_traits>

namespace portals::detail {
/** @brief Precharged aggregate heap workspace for one lexical job.
 * Capacity counts requested live storage plus a per-block accounting allowance,
 * not process RSS. Reservations precede every allocation. The first allocation
 * failure poisons the workspace; existing storage can always be released.
 * One worker serializes allocation; retired storage can be deallocated on another thread.
 * Every raw allocation must be freed while its budget is retained. Containers
 * retain the budget through CodeAllocator, including during deferred retirement.
 */
class CodeAllocationBudget {
public:
  static constexpr std::size_t METADATA_BYTES = 4096; ///< Budget/control-block allowance.
  static constexpr std::size_t BLOCK_ALLOWANCE = 64;  ///< Conservative heap bookkeeping allowance per live block.
  /** @param root Shared source RAM ledger, retained by the credit.
   * @param capacity Maximum simultaneous block charges, excluding METADATA_BYTES; positive.
   * @return Precharged owner or INVALID_ARGUMENT/PAGE_TOO_LARGE/WOULD_BLOCK/NO_MEMORY.
   */
  static std::expected<std::shared_ptr<CodeAllocationBudget>, SourceError> create(std::shared_ptr<SourceBudget> root,
                                                                                  std::size_t capacity);
  ~CodeAllocationBudget() = default;
  CodeAllocationBudget(const CodeAllocationBudget &) = delete;
  CodeAllocationBudget &operator=(const CodeAllocationBudget &) = delete;
  /** @param bytes Requested payload, zero is an empty successful allocation.
   * @param alignment Power-of-two alignment, normalized to at least max_align_t.
   * @return Owned raw storage or the first retained failure. Caller retains this budget.
   * Invalid alignment, arithmetic overflow and exhausted capacity fail before allocation.
   */
  std::expected<void *, SourceError> allocate(std::size_t bytes, std::size_t alignment) noexcept;
  /** @param storage Exact allocation returned by allocate, or nullptr.
   * @param bytes Original payload size. @param alignment Original alignment.
   * @brief Release backing before returning its charge. Matching size/alignment is required.
   */
  void deallocate(void *storage, std::size_t bytes, std::size_t alignment) noexcept;
  /** @return Configured simultaneous block charge limit. */
  std::size_t capacity() const noexcept;
  /** @return Current block charges; does not include METADATA_BYTES. */
  std::size_t usedBytes() const noexcept;
  /** @return Highest observed simultaneous block charges. */
  std::size_t peakBytes() const noexcept;
  /** @return First failure, if any; deallocation never clears it. */
  std::optional<SourceError> failure() const noexcept;
  /** @param error First failure to retain, even when vendor code catches an exception. */
  void fail(SourceError error) noexcept;

private:
  CodeAllocationBudget(SourceCredit credit, std::size_t capacity) noexcept;
  SourceCredit credit_;
  std::size_t capacity_{};
  std::atomic<std::size_t> used_{};
  std::atomic<std::size_t> peak_{};
  std::atomic<unsigned> failure_{};
};

/** @return Current thread's lexical budget, or empty outside a lexical scope. */
std::shared_ptr<CodeAllocationBudget> currentCodeAllocationBudget() noexcept;

/** @brief Restores a nested thread-local allocation scope without global allocator changes.
 * Only private instrumented vendor containers observe this scope. It does not
 * replace operator new, change a global PMR default, or affect application code.
 * Construct and destroy the scope on the same worker, in strict stack order.
 */
class CodeAllocationScope {
public:
  /** @param budget Retained lexical owner for allocations created within this scope. */
  explicit CodeAllocationScope(std::shared_ptr<CodeAllocationBudget> budget) noexcept;
  ~CodeAllocationScope();
  CodeAllocationScope(const CodeAllocationScope &) = delete;
  CodeAllocationScope &operator=(const CodeAllocationScope &) = delete;

private:
  std::shared_ptr<CodeAllocationBudget> previous_;
};

/** @brief Standard allocator retaining its original lexical workspace across rebind/copies/moves.
 * An empty scope fails closed on allocation. There is no unbudgeted heap fallback.
 * Source data and vendor objects must not cross lexical jobs through container APIs.
 * Moving copies the budget owner: moved-from containers can still own Debug
 * iterator proxies and must retain their original deallocation route.
 * Assignment changes this allocator's owner only. Outstanding raw allocations
 * from a replaced workspace require another matching owner until deallocation.
 */
template <class T> class CodeAllocator {
public:
  using value_type = T;
  using propagate_on_container_copy_assignment = std::true_type;
  using propagate_on_container_move_assignment = std::true_type;
  using propagate_on_container_swap = std::true_type;
  using is_always_equal = std::false_type;

  CodeAllocator() noexcept : budget_(currentCodeAllocationBudget()) {
  }

  /** @param other Allocator whose original lexical workspace is retained. */
  CodeAllocator(const CodeAllocator &other) noexcept = default;

  /** @param other Allocator whose original lexical workspace replaces this owner.
   * @return This allocator with a copy of the replacement workspace owner.
   */
  CodeAllocator &operator=(const CodeAllocator &other) noexcept = default;

  /** @param other Same-type allocator; both objects retain its lexical workspace.
   * The source remains usable for residual container proxies and future allocations.
   */
  CodeAllocator(CodeAllocator &&other) noexcept : budget_(other.budget_) {
  }

  /** @param other Same-type allocator; its owner is copied, including on self-move.
   * @return This allocator; the source keeps its original deallocation route.
   */
  CodeAllocator &operator=(CodeAllocator &&other) noexcept {
    budget_ = other.budget_;

    return *this;
  }

  template <class U> CodeAllocator(const CodeAllocator<U> &other) noexcept : budget_(other.budget_) {
  }

  [[nodiscard]] T *allocate(std::size_t count) {
    if (!budget_)
      throw std::bad_alloc{};
    if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
      budget_->fail(SourceError::PAGE_TOO_LARGE);
      throw std::bad_array_new_length{};
    }
    auto storage = budget_->allocate(count * sizeof(T), alignof(T));
    if (!storage)
      throw std::bad_alloc{};
    return static_cast<T *>(*storage);
  }

  void deallocate(T *storage, std::size_t count) noexcept {
    if (budget_)
      budget_->deallocate(storage, count * sizeof(T), alignof(T));
  }

  template <class U> bool operator==(const CodeAllocator<U> &other) const noexcept {
    return budget_.get() == other.budget_.get();
  }

private:
  template <class U> friend class CodeAllocator;
  std::shared_ptr<CodeAllocationBudget> budget_;
};
} // namespace portals::detail
