// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <memory>
#include <type_traits>

namespace portals::detail {
/// @cond INTERNAL
// allocator::allocate starts the typed array lifetime without initializing every
// element. The matching deleter uses the same allocator/count; delete[] is invalid
// for this storage. A partially constructed prefix is tracked explicitly so a
// rejected initialization releases nontrivial image leases as well as storage.
template <class T> struct BudgetedArrayDelete {
  std::size_t count{};
  std::size_t constructed{};

  void operator()(T *pointer) const noexcept {
    if constexpr (!std::is_trivially_destructible_v<T>) {
      std::destroy_n(pointer, constructed);
    }

    std::allocator<T>{}.deallocate(pointer, count);
  }
};

template <class T> using BudgetedArray = std::unique_ptr<T[], BudgetedArrayDelete<T>>;

// Callers reserve allocation bytes before entry. The callback may throw to abort
// preparation; ownership of an initialized prefix is still released correctly.
template <class T>
BudgetedArray<T> makeBudgetedArray(std::size_t count, void (*spend)(void *, std::size_t), void *budget) {
  if (!count) {
    return {};
  }

  if (spend) {
    spend(budget, 1);
  }

  BudgetedArray<T> result(std::allocator<T>{}.allocate(count), BudgetedArrayDelete<T>{count});
  constexpr std::size_t MAX_CHUNK_BYTES = 4096;
  static_assert(sizeof(T) <= MAX_CHUNK_BYTES);
  constexpr std::size_t CHUNK_ELEMENTS = MAX_CHUNK_BYTES / sizeof(T);

  for (std::size_t offset = 0; offset < count;) {
    const auto length = std::min(CHUNK_ELEMENTS, count - offset);

    if (spend) {
      spend(budget, length * sizeof(T));
    }

    std::uninitialized_value_construct_n(result.get() + offset, length);
    result.get_deleter().constructed += length;
    offset += length;
  }

  return result;
}

template <class T> BudgetedArray<T> makeUninitializedArray(std::size_t count) {
  static_assert(std::is_trivially_default_constructible_v<T>);
  static_assert(std::is_trivially_destructible_v<T>);

  if (!count) {
    return {};
  }

  BudgetedArray<T> result(std::allocator<T>{}.allocate(count), BudgetedArrayDelete<T>{count});

  std::uninitialized_default_construct_n(result.get(), count);

  return result;
}

/// @endcond
} // namespace portals::detail
