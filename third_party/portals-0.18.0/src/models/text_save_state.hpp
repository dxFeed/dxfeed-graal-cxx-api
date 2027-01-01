// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <memory_resource>
#include <portals/source_budget.hpp>
#include <portals/text_document.hpp>
#include <string>

namespace portals {
struct TextSaveTicket::State {
  std::shared_ptr<SourceArena> arena;
  ModelResource resource;
  std::uint64_t sequence{};
  std::uint64_t revision{};
  std::uint64_t contentState{};
  std::pmr::string target;

  explicit State(std::shared_ptr<SourceArena> storage = {})
      : arena(std::move(storage)), target(0, '\0', arena ? arena.get() : std::pmr::new_delete_resource()) {
  }
};

namespace detail {
// This bridge exposes only immutable metadata to the two document owners.
// Finite storage keeps its existing default allocator and needs no SourceBudget.
struct TextSaveAccess {
  using State = TextSaveTicket::State;

  static TextSaveTicket ticket(std::shared_ptr<const State> state) noexcept {
    TextSaveTicket result;

    result.state_ = std::move(state);

    return result;
  }

  static const State *state(const TextSaveTicket &ticket) noexcept {
    return ticket.state_.get();
  }

  static std::uint64_t content(const TextSaveTicket &ticket) noexcept {
    return ticket.state_ ? ticket.state_->contentState : 1;
  }
};
} // namespace detail
} // namespace portals
