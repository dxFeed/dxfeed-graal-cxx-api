// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include "editable_document_storage.hpp"

namespace portals::detail {
struct EditableTransactionWork {
  enum class Kind {
    EDIT,
    UNDO,
    REDO
  };
  enum class Phase {
    BEFORE_SELECTION,
    BASE,
    COMPARE_OLD,
    COMPARE_NEW,
    FINAL,
    SELECTION,
    STAGE,
    READY,
    FAILED
  };

  // This heap/PImpl allowance covers the counted constructor and object itself.
  // Every variable-capacity container below uses a separately precredited arena.
  SourceCredit credit;
  SourceCredit work;
  std::shared_ptr<SourceArena> arena;
  std::pmr::vector<EditableOwnedReplacement> changes;
  std::pmr::vector<TextSplice> edges;
  std::pmr::vector<std::byte> window;
  EditableDocumentVersion base;
  EditableTextProofOptions options;
  EditableHistorySnapshot before;
  EditableHistorySnapshot after;
  std::shared_ptr<const EditableInsertedBytes> inserted;
  std::shared_ptr<EditableJournal> capturedJournal;
  std::shared_ptr<EditableMapping> capturedMapping;
  std::shared_ptr<EditableJournal> nextJournal;
  std::shared_ptr<EditableMapping> nextMapping;
  std::optional<EditableTextScanner> scanner;
  std::optional<EditableDocumentError> error;
  Kind kind{Kind::EDIT};
  Phase phase{Phase::BASE};
  TextHistoryKind category{TextHistoryKind::PROGRAMMATIC};
  std::uint64_t generation{};
  std::uint64_t preparationGeneration{};
  bool groupOpen{};
  bool changed{};
  std::size_t capacity{};
  std::size_t index{};
  std::size_t selectionEndpoint{};
  std::uint64_t examined{};
  std::uint64_t compareCursor{};
  std::uint64_t compareEnd{};
  std::size_t buffered{};
  std::size_t compared{};
  std::size_t retainedBytes{};

  EditableTransactionWork(SourceCredit metadata, SourceCredit active, std::shared_ptr<SourceArena> storage,
                          std::size_t count, std::size_t step)
      : credit(std::move(metadata)), work(std::move(active)), arena(std::move(storage)), changes(0, arena.get()),
        edges(0, arena.get()), window(2 * step, arena.get()), capacity(step) {
    changes.reserve(count);
    edges.reserve(count);
  }

  SourceBudgetUsage transientUsage() const noexcept {
    auto usage = credit.usage();

    usage.work = work.usage().work;
    usage.bytes += arenaBytes(arena);

    if (inserted) {
      usage.bytes += arenaBytes(inserted->arena);
    }

    if (kind == Kind::EDIT && after.root && after.root != before.root) {
      usage.bytes += arenaBytes(after.root->arena);
    }

    if (nextJournal) {
      usage.bytes += arenaBytes(nextJournal->arena);
    }

    if (nextMapping) {
      usage.bytes += arenaBytes(nextMapping->arena);
    }

    return usage;
  }
};

inline bool validEditKind(TextHistoryKind kind) noexcept {
  return kind == TextHistoryKind::TYPING || kind == TextHistoryKind::BACKSPACE ||
         kind == TextHistoryKind::FORWARD_DELETE || kind == TextHistoryKind::PASTE || kind == TextHistoryKind::CUT ||
         kind == TextHistoryKind::REPLACEMENT || kind == TextHistoryKind::PROGRAMMATIC;
}

inline std::expected<void, EditableDocumentError> copyEditInputs(EditableTransactionWork &owner,
                                                                 std::span<const EditableTextReplacement> inputs,
                                                                 const std::shared_ptr<SourceBudget> &budget) {
  std::size_t bytes{};

  for (const auto &input : inputs) {
    if (input.first > input.last || input.text.size() > std::numeric_limits<std::size_t>::max() - bytes) {
      return std::unexpected(editError(TextDocumentError::INVALID_ARGUMENT));
    }

    owner.changes.push_back({input.first, input.last, bytes, input.text.size(), 0, 0});
    bytes += input.text.size();
  }

  std::sort(owner.changes.begin(), owner.changes.end(), [](const auto &left, const auto &right) {
    return left.first < right.first || (left.first == right.first && left.last < right.last);
  });

  std::uint64_t previous{};
  std::optional<std::uint64_t> insertion;
  std::uint64_t erased{};

  for (const auto &change : owner.changes) {
    if (change.first < previous || (change.first == change.last && insertion == change.first) ||
        (owner.before.extent && change.last > *owner.before.extent)) {
      return std::unexpected(editError(TextDocumentError::INVALID_ARGUMENT));
    }

    insertion = change.first == change.last ? std::optional<std::uint64_t>(change.first) : std::nullopt;
    previous = change.last;
    erased += change.last - change.first;
  }

  if (owner.before.extent && bytes > EDIT_MAX_OFFSET - (*owner.before.extent - erased)) {
    return std::unexpected(editError(TextDocumentError::EXHAUSTED));
  }

  owner.changed = bytes != erased;

  if (bytes) {
    auto size = storageSize(bytes, 1);

    if (!size) {
      return std::unexpected(editError(size.error()));
    }

    auto arena = editArena(budget, *size);

    if (!arena) {
      return std::unexpected(editError(arena.error()));
    }

    auto inserted = editShared<EditableInsertedBytes>(*arena, *arena, bytes);
    std::size_t offset{};

    for (const auto &input : inputs) {
      if (!input.text.empty()) {
        std::memcpy(inserted->bytes.data() + offset, input.text.data(), input.text.size());
      }

      offset += input.text.size();
    }

    owner.inserted = std::move(inserted);
  }

  return {};
}

inline std::expected<void, EditableDocumentError> buildEditedRoot(EditableTransactionWork &owner,
                                                                  const std::shared_ptr<SourceBudget> &budget,
                                                                  std::optional<std::uint64_t> baselineExtent) {
  if (owner.changes.empty()) {
    owner.after.root = owner.before.root;

    return {};
  }

  const auto oldCount = owner.before.root ? owner.before.root->pieces.size() : 1;

  if (owner.changes.size() > (std::numeric_limits<std::size_t>::max() - oldCount - 1) / 2) {
    return std::unexpected(editError(TextDocumentError::EXHAUSTED));
  }

  const auto capacity = oldCount + 2 * owner.changes.size() + 1;
  auto size = storageSize(capacity, sizeof(EditablePiece));

  if (!size) {
    return std::unexpected(editError(size.error()));
  }

  auto arena = editArena(budget, *size);

  if (!arena) {
    return std::unexpected(editError(arena.error()));
  }

  auto root = editShared<EditablePieceRoot>(*arena, *arena, capacity);
  std::uint64_t oldOffset{};
  std::uint64_t newOffset{};

  for (auto &change : owner.changes) {
    const auto gap = change.first - oldOffset;

    if (gap > EDIT_MAX_OFFSET - newOffset || change.insertedBytes > EDIT_MAX_OFFSET - newOffset - gap) {
      return std::unexpected(editError(TextDocumentError::EXHAUSTED));
    }

    change.finalFirst = newOffset + gap;
    change.finalLast = change.finalFirst + change.insertedBytes;
    auto prefix = appendPieceRange(*root, owner.before.root.get(), oldOffset, change.first, baselineExtent);

    if (!prefix) {
      return std::unexpected(editError(prefix.error()));
    }
    appendPiece(*root, {owner.inserted, change.insertedOffset, change.insertedBytes, false});
    owner.edges.push_back({change.first, change.last - change.first, change.insertedBytes});
    oldOffset = change.last;
    newOffset = change.finalLast;
  }

  auto suffix = appendPieceRange(*root, owner.before.root.get(), oldOffset, owner.before.extent, baselineExtent);

  if (!suffix) {
    return std::unexpected(editError(suffix.error()));
  }
  owner.after.root = std::move(root);
  owner.after.extent = pieceExtent(owner.after.root.get(), baselineExtent);
  owner.compareCursor = owner.changes.front().first;
  owner.compareEnd = owner.changes.back().last;

  return {};
}

template <class Visit>
void visitEditArenas(const std::shared_ptr<const EditablePieceRoot> &root,
                     const std::shared_ptr<EditableJournal> &journal, const std::shared_ptr<EditableMapping> &mapping,
                     Visit visit) {
  const auto visitRoot = [&](const std::shared_ptr<const EditablePieceRoot> &value) {
    if (!value) {
      return;
    }

    visit(value->arena);

    for (const auto &piece : value->pieces) {
      if (piece.inserted) {
        visit(piece.inserted->arena);
      }
    }
  };

  visitRoot(root);

  if (journal) {
    visit(journal->arena);

    for (const auto &entry : journal->data.entries) {
      visit(entry->arena);
      visitRoot(entry->before.root);
      visitRoot(entry->after.root);
    }
  }

  if (mapping) {
    visit(mapping->arena);
  }
}

inline std::size_t retainedEditBytes(const std::shared_ptr<const EditablePieceRoot> &root,
                                     const std::shared_ptr<EditableJournal> &journal,
                                     const std::shared_ptr<EditableMapping> &mapping) {
  std::size_t total{};
  std::size_t index{};

  // Metadata is bounded by the admitted pieces/groups. Repeated enumeration
  // avoids an uncredited scratch set and counts shared arenas exactly once.
  visitEditArenas(root, journal, mapping, [&](const auto &arena) {
    std::size_t prior{};
    bool repeated{};

    visitEditArenas(root, journal, mapping, [&](const auto &candidate) {
      if (prior++ < index && arena == candidate) {
        repeated = true;
      }
    });

    ++index;

    if (!repeated) {
      total += arenaBytes(arena);
    }
  });

  return total;
}

// Logical retention follows the history payload policy, not the allocator ledger.
// A snapshot counts its piece capacity and each shared inserted buffer once.
// Arena metadata, control blocks and unused arena allowance remain SourceBudget-only.
inline std::size_t logicalEditRootBytes(const std::shared_ptr<const EditablePieceRoot> &root) noexcept {
  if (!root) {
    return 0;
  }

  auto bytes = root->pieces.capacity() * sizeof(EditablePiece);

  for (std::size_t index = 0; index < root->pieces.size(); ++index) {
    const auto &inserted = root->pieces[index].inserted;

    if (!inserted) {
      continue;
    }

    const auto previous = std::find_if(root->pieces.begin(), root->pieces.begin() + static_cast<std::ptrdiff_t>(index),
                                       [&](const EditablePiece &piece) {
                                         return piece.inserted == inserted;
                                       });

    if (previous == root->pieces.begin() + static_cast<std::ptrdiff_t>(index)) {
      bytes += inserted->bytes.capacity();
    }
  }

  return bytes;
}

inline EditableDocumentError historyEditError(TextHistoryError error) noexcept {
  switch (error) {
  case TextHistoryError::WOULD_BLOCK:
    return editError(TextDocumentError::WOULD_BLOCK);
  case TextHistoryError::STALE:
    return editError(TextDocumentError::STALE);
  case TextHistoryError::EMPTY:
    return editError(TextDocumentError::EMPTY);
  case TextHistoryError::EXHAUSTED:
    return editError(TextDocumentError::EXHAUSTED);
  case TextHistoryError::NOT_BOUNDARY:
    return editError(TextDocumentError::NOT_BOUNDARY);
  case TextHistoryError::INVALID_TEXT:
    return editError(TextDocumentError::INVALID_TEXT);
  case TextHistoryError::NO_MEMORY:
    return editError(TextDocumentError::NO_MEMORY);
  }

  return editError(TextDocumentError::INVALID_ARGUMENT);
}

inline bool equalEditContent(const EditableHistorySnapshot &left, const EditableHistorySnapshot &right) noexcept {
  return left.contentState == right.contentState;
}

inline bool equalEditSnapshot(const EditableHistorySnapshot &left, const EditableHistorySnapshot &right) noexcept {
  return equalEditContent(left, right) && left.cursor == right.cursor && left.anchor == right.anchor;
}

template <class Model>
std::expected<void, EditableDocumentError> allocateEditPublication(Model &model, EditableTransactionWork &owner) {
  const auto groups = owner.capturedJournal ? owner.capturedJournal->data.entries.size() : 0;
  auto size = storageSize(
    groups + 1, sizeof(std::shared_ptr<const EditableHistoryEntry>) + sizeof(std::pair<std::uint64_t, std::uint64_t>),
    EDIT_STORAGE_ALLOWANCE + 2 * sizeof(EditableHistoryEntry));

  if (!size) {
    return std::unexpected(editError(size.error()));
  }

  auto arena = editArena(model.budget, *size);

  if (!arena) {
    return std::unexpected(editError(arena.error()));
  }

  owner.nextJournal = editShared<EditableJournal>(*arena, *arena, groups + 1);

  auto mapSize = TextMappingCore::storageBytes(model.options.anchors);

  if (!mapSize) {
    return std::unexpected(editError(mapSize.error()));
  }

  auto mapArena = editArena(model.budget, *mapSize + EDIT_STORAGE_ALLOWANCE);

  if (!mapArena) {
    return std::unexpected(editError(mapArena.error()));
  }

  if (owner.capturedMapping) {
    owner.nextMapping = editShared<EditableMapping>(*mapArena, *mapArena, owner.capturedMapping->core);
  } else {
    const auto last = owner.before.extent.value_or(std::max(
      {owner.before.cursor, owner.before.anchor, owner.changes.empty() ? std::uint64_t{} : owner.changes.back().last}));
    const TextMappingDomain domain{0, last, owner.before.extent};

    owner.nextMapping =
      editShared<EditableMapping>(*mapArena, *mapArena, owner.base.resource, domain, model.options.anchors,
                                  owner.base.revision, owner.before.contentState);
  }

  return {};
}

template <class Model>
std::expected<void, EditableDocumentError> qualifyEditAddressability(Model &model, EditableTransactionWork &owner) {
  // The departing root is already authoritative. A historical target was also
  // accepted earlier; late EOF knowledge must not strand either state. A newly
  // edited target still has to fit the proven uint64 address domain in full.
  const auto before = model.addressableEnd(owner.before.root.get(), false);
  const auto after = model.addressableEnd(owner.after.root.get(), owner.kind == EditableTransactionWork::Kind::EDIT);

  if (!before || !after) {
    return std::unexpected(editError(!before ? before.error() : after.error()));
  }

  const auto beforeExtent = pieceExtent(owner.before.root.get(), model.baselineExtent);
  const auto afterExtent = pieceExtent(owner.after.root.get(), model.baselineExtent);
  auto &mapping = owner.nextMapping->core;
  const auto checkedBefore = mapping.canQualifyContentDomain(owner.before.contentState, *before, beforeExtent);
  const auto checkedAfter = mapping.canQualifyContentDomain(owner.after.contentState, *after, afterExtent);

  if (!checkedBefore || !checkedAfter) {
    return std::unexpected(editError(!checkedBefore ? checkedBefore.error() : checkedAfter.error()));
  }

  // Both projections are checked before changing the private staging. Repeat
  // under the gate at commit to include reads completed after READY. The current
  // published map remains immutable, so its worker-side clone has no data race.
  const auto qualifiedBefore = mapping.qualifyContentDomain(owner.before.contentState, *before, beforeExtent);
  const auto qualifiedAfter = mapping.qualifyContentDomain(owner.after.contentState, *after, afterExtent);

  if (!qualifiedBefore || !qualifiedAfter) {
    return std::unexpected(editError(!qualifiedBefore ? qualifiedBefore.error() : qualifiedAfter.error()));
  }

  return {};
}

template <class Model>
std::expected<void, EditableDocumentError> stageEditPublication(Model &model, EditableTransactionWork &owner) {
  const auto groups = owner.capturedJournal;
  auto &next = *owner.nextJournal;

  if (owner.kind != EditableTransactionWork::Kind::EDIT) {
    stageHistoryTraversal(groups->data, next.data, &groups->content, &next.content,
                          owner.kind == EditableTransactionWork::Kind::UNDO);
    auto domain = owner.nextMapping->core.contentDomain(owner.after.contentState)
                    .value_or(TextMappingDomain{0, std::max(owner.after.cursor, owner.after.anchor), {}});

    if (owner.after.extent) {
      domain = {0, *owner.after.extent, owner.after.extent};
    }

    auto mapped = owner.nextMapping->core.traverse(owner.after.contentState, domain);

    if (!mapped) {
      return std::unexpected(editError(mapped.error()));
    }
  } else {
    owner.after.contentState = owner.generation + 2;
    next.content.current = owner.after.contentState;

    if (historyRetaining(model.options.history)) {
      // A fresh empty journal provides the same policy seam as finite history.
      EditableHistoryData initial(next.arena.get());
      EditableHistoryContent initialContent(next.arena.get());

      initialContent.current = owner.before.contentState;

      const auto &current = groups ? groups->data : initial;
      const auto *content = groups ? &groups->content : &initialContent;
      auto result = stageHistoryEdit(
        current, next.data, content, &next.content, model.options.history, owner.before, owner.after, owner.category,
        owner.after.contentState, equalEditContent, equalEditSnapshot,
        [&](const auto &before, const auto &after,
            TextHistoryKind kind, bool) -> std::expected<std::shared_ptr<const EditableHistoryEntry>, TextHistoryError> {
          auto entry = editShared<EditableHistoryEntry>(next.arena);

          entry->arena = next.arena;
          entry->before = before;
          entry->after = after;
          entry->kind = kind;
          entry->retained = sizeof(EditableHistoryEntry) + sizeof(std::pair<std::uint64_t, std::uint64_t>);

          entry->retained += logicalEditRootBytes(before.root);
          entry->retained += logicalEditRootBytes(after.root);

          if (entry->retained > model.options.history.maxBytes) {
            return std::unexpected(TextHistoryError::WOULD_BLOCK);
          }

          return std::shared_ptr<const EditableHistoryEntry>(std::move(entry));
        });

      if (!result) {
        return std::unexpected(historyEditError(result.error()));
      }
    }

    auto last = std::max(owner.before.cursor, owner.before.anchor);
    std::uint64_t erased{};
    std::uint64_t inserted{};

    for (const auto edge : owner.edges) {
      last = std::max(last, edge.offset + edge.erased);
      erased += edge.erased;
      inserted += edge.inserted;
    }

    const auto selection = std::max(owner.after.cursor, owner.after.anchor);

    if (selection >= inserted && selection - inserted <= EDIT_MAX_OFFSET - erased) {
      last = std::max(last, selection - inserted + erased);
    }

    auto extended = owner.nextMapping->core.extendDomain(owner.before.extent.value_or(last), owner.before.extent);

    if (!extended) {
      return std::unexpected(editError(extended.error()));
    }

    auto mapped = owner.nextMapping->core.edit(owner.edges, owner.after.contentState);

    if (!mapped) {
      return std::unexpected(editError(mapped.error()));
    }
  }

  auto qualified = qualifyEditAddressability(model, owner);

  if (!qualified) {
    return qualified;
  }

  owner.retainedBytes = retainedEditBytes(owner.after.root, owner.nextJournal, owner.nextMapping);

  return {};
}
} // namespace portals::detail
