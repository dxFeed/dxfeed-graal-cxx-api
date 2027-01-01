// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_allocation_budget.hpp"

#include <algorithm>
#include <cassert>
#include <utility>

namespace portals::detail {
namespace {
thread_local std::shared_ptr<CodeAllocationBudget> lexicalBudget;

std::size_t effectiveAlignment(std::size_t alignment) noexcept {
  return std::max(alignment, alignof(std::max_align_t));
}

std::expected<std::size_t, SourceError> blockCharge(std::size_t bytes, std::size_t alignment) noexcept {
  constexpr auto MAX = std::numeric_limits<std::size_t>::max();
  if (alignment == 0 || (alignment & (alignment - 1)) != 0)
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  alignment = effectiveAlignment(alignment);
  if (alignment > MAX - CodeAllocationBudget::BLOCK_ALLOWANCE ||
      bytes > MAX - alignment - CodeAllocationBudget::BLOCK_ALLOWANCE)
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  return bytes + alignment + CodeAllocationBudget::BLOCK_ALLOWANCE;
}
} // namespace

CodeAllocationBudget::CodeAllocationBudget(SourceCredit credit, std::size_t capacity) noexcept
    : credit_(std::move(credit)), capacity_(capacity) {
}

std::expected<std::shared_ptr<CodeAllocationBudget>, SourceError>
CodeAllocationBudget::create(std::shared_ptr<SourceBudget> root, std::size_t capacity) {
  if (!root || capacity == 0)
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  if (capacity > std::numeric_limits<std::size_t>::max() - METADATA_BYTES)
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  const auto charge = capacity + METADATA_BYTES;
  const auto rootCapacity = root->options().maxBytes;
  if (rootCapacity < SourceBudget::ROOT_METADATA_BYTES || charge > rootCapacity - SourceBudget::ROOT_METADATA_BYTES)
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  auto credit = root->reserve({charge, 0, 0, 0});
  if (!credit)
    return std::unexpected(credit.error());
  try {
    return std::shared_ptr<CodeAllocationBudget>(new CodeAllocationBudget(std::move(*credit), capacity));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::expected<void *, SourceError> CodeAllocationBudget::allocate(std::size_t bytes, std::size_t alignment) noexcept {
  if (const auto failed = failure())
    return std::unexpected(*failed);
  const auto charge = blockCharge(bytes, alignment);
  if (!charge) {
    fail(charge.error());
    return std::unexpected(*failure());
  }
  if (bytes == 0)
    return nullptr;
  auto used = used_.load(std::memory_order_relaxed);
  for (;;) {
    if (*charge > capacity_ || used > capacity_ - *charge) {
      fail(SourceError::PAGE_TOO_LARGE);
      return std::unexpected(*failure());
    }
    if (used_.compare_exchange_weak(used, used + *charge, std::memory_order_acq_rel, std::memory_order_relaxed))
      break;
  }
  auto peak = peak_.load(std::memory_order_relaxed);
  while (peak < used + *charge && !peak_.compare_exchange_weak(peak, used + *charge, std::memory_order_relaxed)) {
  }
  try {
    return ::operator new(bytes, std::align_val_t(effectiveAlignment(alignment)));
  } catch (const std::bad_alloc &) {
    used_.fetch_sub(*charge, std::memory_order_acq_rel);
    fail(SourceError::NO_MEMORY);
    return std::unexpected(*failure());
  }
}

void CodeAllocationBudget::deallocate(void *storage, std::size_t bytes, std::size_t alignment) noexcept {
  if (!storage)
    return;
  const auto charge = blockCharge(bytes, alignment);
  assert(charge && used_.load(std::memory_order_relaxed) >= *charge);
  ::operator delete(storage, std::align_val_t(effectiveAlignment(alignment)));
  used_.fetch_sub(*charge, std::memory_order_acq_rel);
}

std::size_t CodeAllocationBudget::capacity() const noexcept {
  return capacity_;
}

std::size_t CodeAllocationBudget::usedBytes() const noexcept {
  return used_.load(std::memory_order_acquire);
}

std::size_t CodeAllocationBudget::peakBytes() const noexcept {
  return peak_.load(std::memory_order_relaxed);
}

std::optional<SourceError> CodeAllocationBudget::failure() const noexcept {
  const auto value = failure_.load(std::memory_order_acquire);
  return value == 0 ? std::nullopt : std::optional(static_cast<SourceError>(value - 1));
}

void CodeAllocationBudget::fail(SourceError error) noexcept {
  unsigned empty = 0;
  failure_.compare_exchange_strong(empty, static_cast<unsigned>(error) + 1, std::memory_order_acq_rel);
}

std::shared_ptr<CodeAllocationBudget> currentCodeAllocationBudget() noexcept {
  return lexicalBudget;
}

CodeAllocationScope::CodeAllocationScope(std::shared_ptr<CodeAllocationBudget> budget) noexcept
    : previous_(std::exchange(lexicalBudget, std::move(budget))) {
}

CodeAllocationScope::~CodeAllocationScope() {
  lexicalBudget = std::move(previous_);
}
} // namespace portals::detail
