// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <limits>
#include <portals/text_history.hpp>

namespace portals::detail {
// Payload policies supply validation, equality and entry storage. Branching,
// grouping, eviction and cursor movement below are shared by both owners.
inline bool historyRetaining(TextHistoryOptions options) noexcept {
  return options.enabled && options.maxOperations && options.maxBytes;
}

inline bool historyExhausted(std::uint64_t generation, bool newToken) noexcept {
  return generation == std::numeric_limits<std::uint64_t>::max() ||
         (newToken && generation == std::numeric_limits<std::uint64_t>::max() - 1);
}

inline bool historyPreparationMatches(bool sameOwner, std::uint64_t expected, std::uint64_t current, bool expectedGroup,
                                      bool currentGroup) noexcept {
  return sameOwner && expected == current && expectedGroup == currentGroup;
}

template <class Data> void stopHistoryGrouping(Data &data, std::uint64_t &generation) noexcept {
  data.groupOpen = false;

  if (generation != std::numeric_limits<std::uint64_t>::max()) {
    ++generation;
  }
}

template <class Data, class Content> void discardHistoryRedo(Data &data, Content *content) noexcept {
  while (data.entries.size() > data.cursor) {
    data.retained -= data.entries.back()->retained;
    data.entries.pop_back();

    if (content) {
      content->entries.pop_back();
    }
  }
}

template <class Data, class Content> void evictHistoryOldest(Data &data, Content *content) noexcept {
  data.retained -= data.entries.front()->retained;
  data.entries.erase(data.entries.begin());

  if (content) {
    content->entries.erase(content->entries.begin());
  }

  --data.cursor;
}

template <class Snapshot>
bool historyGroupable(TextHistoryKind kind, const Snapshot &before, const Snapshot &after,
                      TextHistoryOptions options) noexcept {
  if (before.cursor != before.anchor || after.cursor != after.anchor) {
    return false;
  }

  return (kind == TextHistoryKind::TYPING && options.groupTyping) ||
         ((kind == TextHistoryKind::BACKSPACE || kind == TextHistoryKind::FORWARD_DELETE) && options.groupDeletion);
}

template <class Data, class Content, class Snapshot, class EqualContent, class EqualSnapshot, class MakeEntry>
std::expected<void, TextHistoryError>
stageHistoryEdit(const Data &current, Data &next, const Content *previousContent, Content *content,
                 TextHistoryOptions options, const Snapshot &before, const Snapshot &after, TextHistoryKind kind,
                 std::uint64_t nextToken, EqualContent equalContent, EqualSnapshot equalSnapshot, MakeEntry makeEntry) {
  if (!current.entries.empty()) {
    const auto &expected =
      current.cursor == 0 ? current.entries.front()->before : current.entries[current.cursor - 1]->after;

    if (!equalContent(expected, before)) {
      return std::unexpected(TextHistoryError::STALE);
    }
  }

  next = current;

  if (content) {
    *content = *previousContent;
    content->current = nextToken;
  }

  discardHistoryRedo(next, content);

  const bool canGroup = historyGroupable(kind, before, after, options);
  const bool merge = canGroup && current.groupOpen && next.cursor && next.entries.back()->kind == kind &&
                     equalSnapshot(next.entries.back()->after, before);
  auto entry = makeEntry(merge ? next.entries.back()->before : before, after, kind, merge);
  bool merged = merge;
  auto beforeState = content ? (merge ? content->entries.back().first : previousContent->current) : 0;

  if (!entry && merge && entry.error() == TextHistoryError::WOULD_BLOCK) {
    entry = makeEntry(before, after, kind, false);
    merged = false;
    beforeState = content ? previousContent->current : 0;
  }

  if (!entry) {
    return std::unexpected(entry.error());
  }

  if (merged) {
    next.retained -= next.entries.back()->retained;
    next.entries.pop_back();

    if (content) {
      content->entries.pop_back();
    }

    --next.cursor;
  }

  while (!next.entries.empty() &&
         (next.entries.size() >= options.maxOperations || next.retained > options.maxBytes - (*entry)->retained)) {
    evictHistoryOldest(next, content);
  }

  next.entries.push_back(std::move(*entry));

  if (content) {
    content->entries.emplace_back(beforeState, content->current);
  }

  next.retained += next.entries.back()->retained;
  ++next.cursor;
  next.groupOpen = canGroup;

  return {};
}

template <class Data, class Content>
void stageHistoryTraversal(const Data &current, Data &next, const Content *previous, Content *content, bool undo) {
  next = current;
  next.cursor = undo ? current.cursor - 1 : current.cursor + 1;
  next.groupOpen = false;

  if (content) {
    *content = *previous;
    content->current = undo ? content->entries[current.cursor - 1].first : content->entries[current.cursor].second;
  }
}
} // namespace portals::detail
