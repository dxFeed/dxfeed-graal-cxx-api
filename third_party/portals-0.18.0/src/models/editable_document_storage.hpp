// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include "../text_history_journal.hpp"
#include "editable_document_text.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <memory_resource>
#include <vector>

namespace portals::detail {
inline constexpr std::size_t EDIT_STORAGE_ALLOWANCE = 4096;
inline constexpr auto EDIT_MAX_OFFSET = std::numeric_limits<std::uint64_t>::max();

inline DocumentError editSourceError(SourceError code) noexcept {
  return {code, {}, {}};
}

inline EditableDocumentError editError(TextDocumentError code) noexcept {
  EditableDocumentError error;

  error.code = code;

  return error;
}

inline EditableDocumentError editError(DocumentError source) noexcept {
  EditableDocumentError error;

  error.source = source;

  return error;
}

inline EditableDocumentError editError(SourceError code) noexcept {
  return editError(editSourceError(code));
}

inline EditableDocumentError editError(const EditableTextProofError &proof) noexcept {
  if (!proof.textKind) {
    return editError(proof.source);
  }

  auto error = editError(*proof.textKind == TextErrorKind::NOT_BOUNDARY ? TextDocumentError::NOT_BOUNDARY
                                                                        : TextDocumentError::INVALID_TEXT);

  error.textKind = proof.textKind;
  error.byteOffset = proof.byteOffset;

  return error;
}

inline std::expected<std::size_t, DocumentError> storageSize(std::size_t count, std::size_t element,
                                                             std::size_t extra = EDIT_STORAGE_ALLOWANCE) {
  if (count > (std::numeric_limits<std::size_t>::max() - extra) / element) {
    return std::unexpected(editSourceError(SourceError::POSITION_EXHAUSTED));
  }

  return extra + count * element;
}

inline std::expected<std::shared_ptr<SourceArena>, DocumentError> editArena(const std::shared_ptr<SourceBudget> &budget,
                                                                            std::size_t payload) {
  if (payload > std::numeric_limits<std::size_t>::max() - SourceArena::METADATA_BYTES) {
    return std::unexpected(editSourceError(SourceError::POSITION_EXHAUSTED));
  }

  const SourceBudgetUsage demand{SourceArena::METADATA_BYTES + payload, 0, 0, 0};
  auto credit = budget->reserve(demand);

  if (!credit) {
    auto error = editSourceError(credit.error());

    error.budgetDemand = demand;
    error.budgetPeak = demand;

    return std::unexpected(error);
  }

  auto arena = SourceArena::create(std::move(*credit));

  if (!arena) {
    return std::unexpected(editSourceError(arena.error()));
  }

  return std::move(*arena);
}

inline std::size_t arenaBytes(const std::shared_ptr<SourceArena> &arena) noexcept {
  return arena ? arena->capacity() + SourceArena::METADATA_BYTES : 0;
}

// The allocator itself owns the fixed arena through allocate_shared's final
// control-block destruction; no PMR container can outlive its backing resource.
template <class T> struct EditAllocator {
  using value_type = T;
  std::shared_ptr<SourceArena> arena;

  explicit EditAllocator(std::shared_ptr<SourceArena> storage) noexcept : arena(std::move(storage)) {
  }

  template <class U> EditAllocator(const EditAllocator<U> &other) noexcept : arena(other.arena) {
  }

  T *allocate(std::size_t count) {
    if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
      throw std::bad_alloc();
    }

    return static_cast<T *>(arena->allocate(count * sizeof(T), alignof(T)));
  }

  void deallocate(T *pointer, std::size_t count) noexcept {
    arena->deallocate(pointer, count * sizeof(T), alignof(T));
  }

  template <class U> bool operator==(const EditAllocator<U> &other) const noexcept {
    return arena == other.arena;
  }
};

template <class T, class... Args>
std::shared_ptr<T> editShared(const std::shared_ptr<SourceArena> &arena, Args &&...args) {
  return std::allocate_shared<T>(EditAllocator<T>(arena), std::forward<Args>(args)...);
}

struct EditableInsertedBytes {
  std::shared_ptr<SourceArena> arena;
  std::pmr::vector<std::byte> bytes;

  EditableInsertedBytes(std::shared_ptr<SourceArena> storage, std::size_t count)
      : arena(std::move(storage)), bytes(count, arena.get()) {
  }
};

struct EditablePiece {
  std::shared_ptr<const EditableInsertedBytes> inserted;
  std::uint64_t offset{};
  std::uint64_t length{};
  bool open{};
};

struct EditablePieceRoot {
  std::shared_ptr<SourceArena> arena;
  std::pmr::vector<EditablePiece> pieces;

  EditablePieceRoot(std::shared_ptr<SourceArena> storage, std::size_t capacity)
      : arena(std::move(storage)), pieces(0, arena.get()) {
    pieces.reserve(capacity);
  }
};

struct EditableOwnedReplacement {
  std::uint64_t first{};
  std::uint64_t last{};
  std::size_t insertedOffset{};
  std::size_t insertedBytes{};
  std::uint64_t finalFirst{};
  std::uint64_t finalLast{};
};

inline std::optional<std::uint64_t> pieceExtent(const EditablePieceRoot *root,
                                                std::optional<std::uint64_t> baseline) noexcept {
  if (!root) {
    return baseline;
  }

  std::uint64_t size{};

  for (const auto &piece : root->pieces) {
    if (piece.open) {
      return baseline && *baseline >= piece.offset && *baseline - piece.offset <= EDIT_MAX_OFFSET - size
               ? std::optional<std::uint64_t>(size + *baseline - piece.offset)
               : std::nullopt;
    }

    size += piece.length;
  }

  return size;
}

inline std::expected<EditablePiece, SourceError> locatePiece(const EditablePieceRoot *root, std::uint64_t offset,
                                                             std::optional<std::uint64_t> baseline) noexcept {
  if (!root) {
    if (baseline && offset > *baseline) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }

    return EditablePiece{{}, offset, baseline ? *baseline - offset : EDIT_MAX_OFFSET - offset, !baseline};
  }

  for (const auto &piece : root->pieces) {
    if (piece.open || offset < piece.length) {
      if (offset > EDIT_MAX_OFFSET - piece.offset) {
        return std::unexpected(SourceError::POSITION_EXHAUSTED);
      }

      auto found = piece;

      found.offset += offset;

      if (piece.open && baseline && found.offset > *baseline) {
        return std::unexpected(SourceError::INVALID_ARGUMENT);
      }

      found.length =
        piece.open ? (baseline ? *baseline - found.offset : EDIT_MAX_OFFSET - found.offset) : piece.length - offset;

      return found;
    }

    offset -= piece.length;
  }

  return EditablePiece{};
}

// A source byte frontier is addressability evidence, never an EOF/Unicode proof.
// Projecting the same physical frontier through different immutable roots also
// works for grouped Undo/Redo after individual mapping edges have expired.
inline std::expected<std::uint64_t, SourceError> pieceAddressableEnd(const EditablePieceRoot *root,
                                                                     std::uint64_t baselineEnd) noexcept {
  if (!root) {
    return baselineEnd;
  }

  std::uint64_t end{};

  for (const auto &piece : root->pieces) {
    if (piece.open) {
      if (baselineEnd < piece.offset) {
        return std::unexpected(SourceError::INVALID_ARGUMENT);
      }

      const auto tail = baselineEnd - piece.offset;

      if (tail > EDIT_MAX_OFFSET - end) {
        return std::unexpected(SourceError::POSITION_EXHAUSTED);
      }

      return end + tail;
    }

    if (piece.length > EDIT_MAX_OFFSET - end) {
      return std::unexpected(SourceError::POSITION_EXHAUSTED);
    }

    end += piece.length;
  }

  return end;
}

inline void appendPiece(EditablePieceRoot &root, EditablePiece piece) {
  if (!piece.length && !piece.open) {
    return;
  }

  if (!root.pieces.empty()) {
    auto &previous = root.pieces.back();

    if (!previous.open && previous.inserted == piece.inserted && previous.offset <= EDIT_MAX_OFFSET - previous.length &&
        previous.offset + previous.length == piece.offset && piece.length <= EDIT_MAX_OFFSET - previous.length) {
      previous.length += piece.length;
      previous.open = piece.open;

      return;
    }
  }

  root.pieces.push_back(std::move(piece));
}

inline std::expected<void, SourceError> appendPieceRange(EditablePieceRoot &destination,
                                                         const EditablePieceRoot *source, std::uint64_t first,
                                                         std::optional<std::uint64_t> last,
                                                         std::optional<std::uint64_t> baseline) {
  while (!last || first < *last) {
    auto located = locatePiece(source, first, baseline);

    if (!located) {
      return std::unexpected(located.error());
    }

    auto piece = std::move(*located);

    if (piece.open && !last) {
      piece.length = 0;
      appendPiece(destination, std::move(piece));

      return {};
    }

    const auto count = last ? std::min(piece.length, *last - first) : piece.length;

    if (!count) {
      return {};
    }

    piece.length = count;
    piece.open = false;
    appendPiece(destination, std::move(piece));
    first += count;
  }

  return {};
}

struct EditableHistorySnapshot {
  std::shared_ptr<const EditablePieceRoot> root;
  std::uint64_t cursor{};
  std::uint64_t anchor{};
  std::uint64_t contentState{1};
  std::optional<std::uint64_t> extent;
};

struct EditableHistoryEntry {
  std::shared_ptr<SourceArena> arena;
  EditableHistorySnapshot before;
  EditableHistorySnapshot after;
  TextHistoryKind kind{};
  std::size_t retained{};
};

struct EditableHistoryData {
  std::pmr::vector<std::shared_ptr<const EditableHistoryEntry>> entries;
  std::size_t cursor{};
  std::size_t retained{};
  bool groupOpen{};

  explicit EditableHistoryData(std::pmr::memory_resource *storage) : entries(0, storage) {
  }
};

struct EditableHistoryContent {
  std::pmr::vector<std::pair<std::uint64_t, std::uint64_t>> entries;
  std::uint64_t current{1};

  explicit EditableHistoryContent(std::pmr::memory_resource *storage) : entries(0, storage) {
  }
};

struct EditableJournal {
  std::shared_ptr<SourceArena> arena;
  EditableHistoryData data;
  EditableHistoryContent content;

  EditableJournal(std::shared_ptr<SourceArena> storage, std::size_t capacity)
      : arena(std::move(storage)), data(arena.get()), content(arena.get()) {
    data.entries.reserve(capacity);
    content.entries.reserve(capacity);
  }
};

struct EditableMapping {
  std::shared_ptr<SourceArena> arena;
  TextMappingCore core;

  EditableMapping(std::shared_ptr<SourceArena> storage, const TextMappingCore &previous)
      : arena(std::move(storage)), core(previous, arena.get()) {
  }

  EditableMapping(std::shared_ptr<SourceArena> storage, ModelResource resource, TextMappingDomain domain,
                  TextAnchorOptions options, std::uint64_t revision, std::uint64_t content)
      : arena(std::move(storage)), core(resource, domain, options, revision, content, arena.get()) {
  }
};
} // namespace portals::detail
