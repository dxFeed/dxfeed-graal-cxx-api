// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0

#include <portals/text_history.hpp>

#include "text_history_journal.hpp"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace portals {
namespace {
struct SpliceProof {
  std::vector<TextHistorySplice> steps = std::vector<TextHistorySplice>(0);
};

struct Entry {
  TextHistorySnapshot before;
  TextHistorySnapshot after;
  TextHistoryKind kind{};
  std::size_t retained{};
  std::unique_ptr<SpliceProof> proof;
};

struct ContentStates {
  std::vector<std::pair<std::uint64_t, std::uint64_t>> entries =
    std::vector<std::pair<std::uint64_t, std::uint64_t>>(0);
  std::uint64_t current{1};
};

struct OwnerToken {
  // Reuse the existing owner allocation. Preparation clones optional metadata;
  // only a fresh commit swaps it into this owner, without changing Entry layout.
  std::unique_ptr<ContentStates> content;
};

struct HistoryData {
  std::vector<std::shared_ptr<const Entry>> entries = std::vector<std::shared_ptr<const Entry>>(0);
  std::size_t cursor{};
  std::size_t retained{};
  bool groupOpen{};
};

std::expected<GraphemeText, TextHistoryError> validate(const TextHistorySnapshot &snapshot, WidthPolicy policy,
                                                       TextLimits limits) {
  auto text = GraphemeText::from(snapshot.bytes, policy, limits);

  if (!text) {
    return std::unexpected(TextHistoryError::INVALID_TEXT);
  }

  if (!text->nextCursor(snapshot.cursor) || !text->nextCursor(snapshot.anchor)) {
    return std::unexpected(TextHistoryError::NOT_BOUNDARY);
  }

  return std::move(*text);
}

bool sameSnapshot(const TextHistorySnapshot &left, const TextHistorySnapshot &right) noexcept {
  return left.bytes == right.bytes && left.cursor == right.cursor && left.anchor == right.anchor &&
         left.viewIdentity == right.viewIdentity;
}

std::expected<std::shared_ptr<const Entry>, TextHistoryError>
makeEntry(const TextHistorySnapshot &before, const TextHistorySnapshot &after, TextHistoryKind kind, std::size_t budget,
          bool trackStates, std::optional<TextHistorySplice> splice, const Entry *previous) {
  // MSVC Debug's basic_string move constructor is noexcept despite allocating
  // its iterator proxy. Construct counted empty strings, then copy-assign, so
  // a failed proxy allocation can propagate to the staging error handler.
  auto entry = std::make_shared<Entry>();

  entry->before = before;
  entry->after = after;
  entry->kind = kind;
  entry->retained = sizeof(Entry) + (trackStates ? sizeof(std::pair<std::uint64_t, std::uint64_t>) : 0);

  const auto beforeCapacity = entry->before.bytes.capacity();
  const auto afterCapacity = entry->after.bytes.capacity();

  if (entry->retained > budget || beforeCapacity > budget - entry->retained) {
    return std::unexpected(TextHistoryError::WOULD_BLOCK);
  }

  entry->retained += beforeCapacity;

  if (afterCapacity > budget - entry->retained) {
    return std::unexpected(TextHistoryError::WOULD_BLOCK);
  }

  entry->retained += afterCapacity;

  if (splice) {
    const auto previousCount = previous && previous->proof ? previous->proof->steps.size() : 0;
    const auto available = budget - entry->retained;

    if (available < sizeof(SpliceProof)) {
      return std::unexpected(TextHistoryError::WOULD_BLOCK);
    }

    const auto remaining = available - sizeof(SpliceProof);

    if (previousCount >= remaining / sizeof(TextHistorySplice)) {
      return std::unexpected(TextHistoryError::WOULD_BLOCK);
    }

    entry->proof = std::make_unique<SpliceProof>();
    entry->proof->steps.reserve(previousCount + 1);

    if (previous && previous->proof) {
      entry->proof->steps.assign(previous->proof->steps.begin(), previous->proof->steps.end());
    }

    entry->proof->steps.push_back(*splice);

    if (entry->proof->steps.capacity() > remaining / sizeof(TextHistorySplice)) {
      return std::unexpected(TextHistoryError::WOULD_BLOCK);
    }

    entry->retained += sizeof(SpliceProof) + entry->proof->steps.capacity() * sizeof(TextHistorySplice);
  }

  return entry;
}

bool validSplice(const TextHistorySnapshot &before, const TextHistorySnapshot &after, const GraphemeText &beforeText,
                 TextHistorySplice splice) noexcept {
  if (splice.offset > before.bytes.size() || splice.erased > before.bytes.size() - splice.offset ||
      splice.offset > after.bytes.size() || splice.inserted > after.bytes.size() - splice.offset) {
    return false;
  }

  const auto prefix = std::string_view(before.bytes).substr(0, splice.offset);
  const auto suffix = std::string_view(before.bytes).substr(splice.offset + splice.erased);

  return beforeText.nextCursor(splice.offset).has_value() &&
         beforeText.nextCursor(splice.offset + splice.erased).has_value() &&
         prefix == std::string_view(after.bytes).substr(0, splice.offset) &&
         suffix == std::string_view(after.bytes).substr(splice.offset + splice.inserted);
}

} // namespace

struct TextHistory::State {
  std::unique_ptr<HistoryData> data = std::make_unique<HistoryData>();
  std::shared_ptr<OwnerToken> owner = std::make_shared<OwnerToken>();
  std::uint64_t generation{};
};

struct PreparedTextHistory::State {
  State(std::unique_ptr<HistoryData> nextData, std::shared_ptr<const OwnerToken> ownerToken,
        std::uint64_t preparedGeneration, bool preparedGroupOpen, GraphemeText &&target,
        const TextHistorySnapshot &snapshot, bool changes)
      : next(std::move(nextData)), owner(std::move(ownerToken)), generation(preparedGeneration),
        groupOpen(preparedGroupOpen), text(std::move(target)), cursor(snapshot.cursor), anchor(snapshot.anchor),
        changed(changes), viewIdentity(snapshot.viewIdentity) {
  }

  std::unique_ptr<HistoryData> next;
  std::shared_ptr<const OwnerToken> owner;
  std::uint64_t generation{};
  bool groupOpen{};
  GraphemeText text;
  std::size_t cursor{};
  std::size_t anchor{};
  bool changed{};
  bool textTaken{};
  std::uint64_t viewIdentity{};
  std::shared_ptr<const Entry> historyEntry;
  bool inverse{};
  std::uint64_t contentState{};
  std::unique_ptr<ContentStates> content;
};

PreparedTextHistory::PreparedTextHistory(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {
}

PreparedTextHistory::PreparedTextHistory(PreparedTextHistory &&other) noexcept = default;
PreparedTextHistory &PreparedTextHistory::operator=(PreparedTextHistory &&other) noexcept = default;
PreparedTextHistory::~PreparedTextHistory() = default;

bool PreparedTextHistory::changed() const noexcept {
  return state_ && state_->changed;
}

std::size_t PreparedTextHistory::cursor() const noexcept {
  return state_ ? state_->cursor : 0;
}

std::size_t PreparedTextHistory::anchor() const noexcept {
  return state_ ? state_->anchor : 0;
}

std::uint64_t PreparedTextHistory::contentState() const noexcept {
  return state_ ? state_->contentState : 0;
}

std::uint64_t PreparedTextHistory::viewIdentity() const noexcept {
  return state_ ? state_->viewIdentity : 0;
}

std::span<const TextHistorySplice> PreparedTextHistory::splices() const noexcept {
  return state_ && state_->historyEntry && state_->historyEntry->proof
           ? std::span<const TextHistorySplice>(state_->historyEntry->proof->steps)
           : std::span<const TextHistorySplice>{};
}

bool PreparedTextHistory::inverseSplices() const noexcept {
  return state_ && state_->inverse;
}

const GraphemeText *PreparedTextHistory::text() const noexcept {
  return state_ && !state_->textTaken ? &state_->text : nullptr;
}

void PreparedTextHistory::takeText(GraphemeText &destination) noexcept {
  if (state_ && !state_->textTaken) {
    destination = std::move(state_->text);
    state_->textTaken = true;
  }
}

TextHistory::TextHistory(TextHistoryOptions options, WidthPolicy policy, TextLimits limits)
    : state_(std::make_unique<State>()), options_(options), policy_(policy), limits_(limits) {
  if (options.trackContentStates) {
    state_->owner->content = std::make_unique<ContentStates>();
  }
}

TextHistory::~TextHistory() = default;

std::uint64_t TextHistory::contentState() const noexcept {
  return state_->owner->content ? state_->owner->content->current : 0;
}

std::expected<PreparedTextHistory, TextHistoryError> TextHistory::prepareEdit(const TextHistorySnapshot &before,
                                                                              const TextHistorySnapshot &after,
                                                                              TextHistoryKind kind) const {
  return prepareEdit(before, after, kind, {});
}

std::expected<PreparedTextHistory, TextHistoryError>
TextHistory::prepareEdit(const TextHistorySnapshot &before, const TextHistorySnapshot &after, TextHistoryKind kind,
                         std::optional<TextHistorySplice> splice) const {
  try {
    auto beforeText = validate(before, policy_, limits_);

    if (!beforeText) {
      return std::unexpected(beforeText.error());
    }

    auto afterText = validate(after, policy_, limits_);

    if (!afterText) {
      return std::unexpected(afterText.error());
    }

    if (before.viewIdentity != after.viewIdentity || (splice && !validSplice(before, after, *beforeText, *splice))) {
      return std::unexpected(TextHistoryError::INVALID_TEXT);
    }

    const auto &current = *state_->data;
    auto grouping = options_;

    if (current.cursor && splice.has_value() != static_cast<bool>(current.entries[current.cursor - 1]->proof)) {
      grouping.groupTyping = false;
      grouping.groupDeletion = false;
    }

    const bool retaining = detail::historyRetaining(options_);
    const bool changed = !retaining || before.bytes != after.bytes;

    if (changed && detail::historyExhausted(state_->generation, options_.trackContentStates)) {
      return std::unexpected(TextHistoryError::EXHAUSTED);
    }

    std::unique_ptr<HistoryData> next;
    std::unique_ptr<ContentStates> content;

    if (changed) {
      next = std::make_unique<HistoryData>();
      if (state_->owner->content) {
        content = std::make_unique<ContentStates>();
        content->current = before.bytes == after.bytes ? state_->owner->content->current : state_->generation + 2;
      }
    }

    if (retaining && changed) {
      auto staged = detail::stageHistoryEdit(
        current, *next, state_->owner->content.get(), content.get(), grouping, before, after, kind,
        state_->generation + 2,
        [](const auto &left, const auto &right) {
          return left.bytes == right.bytes;
        },
        sameSnapshot,
        [&](const auto &first, const auto &last, TextHistoryKind category, bool merged) {
          const auto *previous = merged ? current.entries[current.cursor - 1].get() : nullptr;

          return makeEntry(first, last, category, options_.maxBytes, content != nullptr, splice, previous);
        });

      if (!staged) {
        return std::unexpected(staged.error());
      }
    }

    auto prepared = std::make_unique<PreparedTextHistory::State>(
      std::move(next), state_->owner, state_->generation, current.groupOpen, std::move(*afterText), after, changed);

    if (retaining && changed) {
      prepared->historyEntry = prepared->next->entries.back();
    }

    prepared->contentState = content ? content->current : contentState();
    prepared->content = std::move(content);

    return PreparedTextHistory(std::move(prepared));
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextHistoryError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextHistoryError::NO_MEMORY);
  }
}

std::expected<PreparedTextHistory, TextHistoryError> TextHistory::prepareTraversal(bool undo) const {
  const auto &current = *state_->data;

  if (undo ? !canUndo() : !canRedo()) {
    return std::unexpected(TextHistoryError::EMPTY);
  }

  if (state_->generation == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(TextHistoryError::EXHAUSTED);
  }

  try {
    const auto &snapshot = undo ? current.entries[current.cursor - 1]->before : current.entries[current.cursor]->after;
    auto text = validate(snapshot, policy_, limits_);

    if (!text) {
      return std::unexpected(text.error());
    }

    auto next = std::make_unique<HistoryData>();
    std::unique_ptr<ContentStates> content;

    if (state_->owner->content) {
      content = std::make_unique<ContentStates>();
    }

    detail::stageHistoryTraversal(current, *next, state_->owner->content.get(), content.get(), undo);

    auto prepared = std::make_unique<PreparedTextHistory::State>(std::move(next), state_->owner, state_->generation,
                                                                 current.groupOpen, std::move(*text), snapshot, true);

    prepared->historyEntry = undo ? current.entries[current.cursor - 1] : current.entries[current.cursor];
    prepared->inverse = undo;
    prepared->contentState = content ? content->current : 0;
    prepared->content = std::move(content);

    return PreparedTextHistory(std::move(prepared));
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextHistoryError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextHistoryError::NO_MEMORY);
  }
}

std::expected<PreparedTextHistory, TextHistoryError> TextHistory::prepareUndo() const {
  return prepareTraversal(true);
}

std::expected<PreparedTextHistory, TextHistoryError> TextHistory::prepareRedo() const {
  return prepareTraversal(false);
}

std::expected<PreparedTextHistory, TextHistoryError>
TextHistory::prepareResetBaseline(const TextHistorySnapshot &baseline) const {
  if (state_->generation == std::numeric_limits<std::uint64_t>::max() ||
      (options_.trackContentStates && state_->generation == std::numeric_limits<std::uint64_t>::max() - 1)) {
    return std::unexpected(TextHistoryError::EXHAUSTED);
  }

  try {
    auto text = validate(baseline, policy_, limits_);

    if (!text) {
      return std::unexpected(text.error());
    }

    auto next = std::make_unique<HistoryData>();

    std::unique_ptr<ContentStates> content;

    if (state_->owner->content) {
      content = std::make_unique<ContentStates>();
      content->current = state_->generation + 2;
    }

    auto prepared = std::make_unique<PreparedTextHistory::State>(
      std::move(next), state_->owner, state_->generation, state_->data->groupOpen, std::move(*text), baseline, true);

    prepared->contentState = content ? content->current : 0;
    prepared->content = std::move(content);

    return PreparedTextHistory(std::move(prepared));
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextHistoryError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextHistoryError::NO_MEMORY);
  }
}

std::expected<void, TextHistoryError> TextHistory::checkPrepared(const PreparedTextHistory &prepared) const noexcept {
  if (!prepared.state_ ||
      !detail::historyPreparationMatches(prepared.state_->owner == state_->owner, prepared.state_->generation,
                                         state_->generation, prepared.state_->groupOpen, state_->data->groupOpen)) {
    return std::unexpected(TextHistoryError::STALE);
  }

  return {};
}

std::expected<void, TextHistoryError> TextHistory::commit(PreparedTextHistory &&prepared) noexcept {
  const auto checked = checkPrepared(prepared);

  if (!checked) {
    return checked;
  }

  if (prepared.state_->changed) {
    state_->data.swap(prepared.state_->next);
    state_->owner->content.swap(prepared.state_->content);
    ++state_->generation;
  }

  prepared.state_.reset();

  return {};
}

void TextHistory::stopGrouping() noexcept {
  detail::stopHistoryGrouping(*state_->data, state_->generation);
}

bool TextHistory::canUndo() const noexcept {
  return state_->data->cursor != 0;
}

bool TextHistory::canRedo() const noexcept {
  return state_->data->cursor < state_->data->entries.size();
}

std::size_t TextHistory::operationCount() const noexcept {
  return state_->data->entries.size();
}

std::size_t TextHistory::retainedBytes() const noexcept {
  return state_->data->retained;
}

} // namespace portals

namespace portals {
std::size_t PreparedTextHistory::retainedBytes() const noexcept {
  return state_ && state_->next ? state_->next->retained : 0;
}
} // namespace portals
