// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <portals/widget_types.hpp>

namespace portals::detail {
/** @brief Units retained until the accepted layout can resolve a command. */
enum class DocumentRelativeUnit {
  ROWS,
  PAGES
};

/** @brief Owning scalar intent; no source, callback or geometry is retained. */
struct DocumentQueuedCommand {
  DocumentRelativeUnit unit{DocumentRelativeUnit::ROWS}; ///< Literal rows or semantic pages.
  std::int64_t amount{};                                 ///< Nonzero signed count.
};

/** @brief Fixed FIFO whose in-flight head remains present until a qualified commit. */
class DocumentCommandQueue {
public:
  static constexpr std::size_t CAPACITY = 64; ///< Maximum retained ordered segments, including the active head.

  /** @param unit Units of this command. @param amount Signed count; zero is a no-op.
   * @return Atomic admission, INVALID_ARGUMENT on coalescing overflow, or WOULD_BLOCK when full.
   * Adjacent same-kind, same-sign commands coalesce; opposite signs keep their order.
   */
  std::expected<void, TreeError> push(DocumentRelativeUnit unit, std::int64_t amount) noexcept {
    if (!amount) {
      return {};
    }

    if (size_) {
      auto &last = commands_[(first_ + size_ - 1) % CAPACITY];

      if (last.unit == unit && (last.amount < 0) == (amount < 0)) {
        constexpr auto MIN = std::numeric_limits<std::int64_t>::min();
        constexpr auto MAX = std::numeric_limits<std::int64_t>::max();

        if ((amount > 0 && last.amount > MAX - amount) || (amount < 0 && last.amount < MIN - amount)) {
          return std::unexpected(TreeError::INVALID_ARGUMENT);
        }

        last.amount += amount;

        return {};
      }
    }

    if (size_ == CAPACITY) {
      return std::unexpected(TreeError::WOULD_BLOCK);
    }

    commands_[(first_ + size_) % CAPACITY] = {unit, amount};
    ++size_;

    return {};
  }

  /** @return An owning copy of the current head, or nullopt when empty. */
  std::optional<DocumentQueuedCommand> front() const noexcept {
    return size_ ? std::optional(commands_[first_]) : std::nullopt;
  }

  /** @param unit Qualified flight's original unit. @param amount Signed committed units.
   * @return True when the matching head was reduced exactly once; false leaves it unchanged.
   */
  bool consume(DocumentRelativeUnit unit, std::int64_t amount) noexcept {
    if (!size_ || !amount) {
      return false;
    }

    auto &head = commands_[first_];

    if (head.unit != unit || (head.amount < 0) != (amount < 0) ||
        (amount > 0 ? head.amount < amount : head.amount > amount)) {
      return false;
    }

    head.amount -= amount;

    if (!head.amount) {
      discardFront();
    }

    return true;
  }

  /** @brief Retire a proven outward boundary command; no other segment is changed. */
  void discardFront() noexcept {
    if (size_) {
      commands_[first_] = {};
      first_ = (first_ + 1) % CAPACITY;
      --size_;
    }
  }

  /** @brief Supersede all ordered intent without retaining any external owner. */
  void clear() noexcept {
    commands_ = {};
    first_ = size_ = 0;
  }

  /** @return True when no command is retained, including any active head. */
  bool empty() const noexcept {
    return size_ == 0;
  }

  /** @return Number of retained segments, bounded by CAPACITY. */
  std::size_t size() const noexcept {
    return size_;
  }

private:
  std::array<DocumentQueuedCommand, CAPACITY> commands_{};
  std::size_t first_{};
  std::size_t size_{};
};
} // namespace portals::detail
