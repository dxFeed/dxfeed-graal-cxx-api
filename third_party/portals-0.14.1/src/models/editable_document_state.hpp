// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include "editable_document_storage.hpp"
#include <iterator>
#include <mutex>

namespace portals::detail {
inline bool sameTextIntent(const ModelPosition &left, const ModelPosition &right) noexcept {
  return left.kind == right.kind && left.row == right.row && left.offset == right.offset &&
         left.revision == right.revision && left.affinity == right.affinity;
}

inline DocumentError editProofFailure(DocumentError error, SourceBudgetUsage retained, SourceBudgetUsage active) {
  if (!error.budgetPeak) {
    return error;
  }

  const auto add = [](std::size_t a, std::size_t b) {
    return b > std::numeric_limits<std::size_t>::max() - a ? std::numeric_limits<std::size_t>::max() : a + b;
  };

  error.budgetPeak->bytes = add(error.budgetPeak->bytes, retained.bytes);
  error.budgetPeak->work = add(error.budgetPeak->work, active.work);

  return error;
}
} // namespace portals::detail

namespace portals {
struct EditableDocument::State {
  static constexpr std::uint64_t INITIAL_REVISION = 1;
  static constexpr auto MAX_OFFSET = std::numeric_limits<std::uint64_t>::max();

  struct PositionSlot {
    SourceStamp session;
    std::uint64_t sequence{};
    ModelPosition origin;
    std::uint64_t mappedOffset{};
    std::optional<detail::EditableTextScanner> scanner;
  };

  static_assert(std::is_nothrow_move_constructible_v<PositionSlot> && std::is_nothrow_move_assignable_v<PositionSlot>);

  // Credit is destroyed last, after all implementation-owned storage and baseline handles.
  SourceCredit credit;
  std::shared_ptr<SourceBudget> budget;
  std::shared_ptr<ByteDocumentProvider> baseline;
  EditableDocumentOptions options;
  ByteDocumentCapabilities capabilities;
  ModelResource resource;
  std::mutex gate;
  std::optional<ByteDocumentMetadata> captured;
  std::optional<std::uint64_t> baselineExtent;
  // Highest sealed physical byte end, independent of EOF and Unicode checkpoints.
  std::uint64_t baselineAddressableEnd{};
  std::optional<std::uint64_t> byteExtent;
  std::uint64_t revision{1};
  std::uint64_t contentState{1};
  std::uint64_t generation{};
  std::uint64_t preparationGeneration{};
  EditableDocumentSelection selection;
  std::shared_ptr<const detail::EditablePieceRoot> root;
  std::shared_ptr<detail::EditableJournal> journal;
  std::shared_ptr<detail::EditableMapping> mapping;
  TextSaveTicket savepoint;
  std::uint64_t nextSave{};
  std::atomic<std::size_t> pinned{};
  std::optional<DocumentError> conflict;
  std::optional<detail::EditableTextCheckpoint> checkpoint;
  std::mutex resolverGate;
  std::vector<PositionSlot> positions;

  State(SourceCredit reservation, std::shared_ptr<SourceBudget> root, std::shared_ptr<ByteDocumentProvider> provider,
        EditableDocumentOptions bounds, ModelResource identity)
      : credit(std::move(reservation)), budget(std::move(root)), baseline(std::move(provider)), options(bounds),
        capabilities{baseline->capabilities().seekable, false, false}, resource(identity),
        positions(bounds.maxPositionProofs) {
    options.history.trackContentStates = true;
    pinned.store(credit.usage().bytes, std::memory_order_relaxed);
  }

  std::expected<ByteDocumentMetadata, DocumentError> inspect(std::stop_token stop, bool discover = false) {
    if (stop.stop_requested()) {
      return std::unexpected(detail::editSourceError(SourceError::CANCELLED));
    }

    if (conflict) {
      return std::unexpected(*conflict);
    }

    try {
      auto observed = discover ? baseline->discoverExtent(stop) : baseline->metadata(stop);

      if (stop.stop_requested()) {
        return std::unexpected(detail::editSourceError(SourceError::CANCELLED));
      }

      if (!observed) {
        return std::unexpected(observed.error());
      }

      if (!observed->dataRevision) {
        return std::unexpected(detail::editSourceError(SourceError::INVALID_REPLY));
      }

      if (captured && (captured->dataRevision != observed->dataRevision ||
                       (baselineExtent && observed->byteExtent && baselineExtent != observed->byteExtent))) {
        // Metadata is an observed token, not physical snapshot isolation. Never rebase it silently.
        conflict = detail::editSourceError(SourceError::REVISION_CHANGED);

        return std::unexpected(*conflict);
      }

      if (!captured) {
        captured = *observed;
      }

      if (observed->byteExtent) {
        baselineExtent = observed->byteExtent;
        baselineAddressableEnd = std::max(baselineAddressableEnd, *baselineExtent);
      }

      byteExtent = detail::pieceExtent(root.get(), baselineExtent);

      // A late exact baseline size can make an already accepted overlay's total
      // unrepresentable. Only explicit whole-extent discovery refuses that total;
      // token qualification and bounded windows must remain usable for recovery.
      if (discover && baselineExtent && !byteExtent) {
        return std::unexpected(detail::editSourceError(SourceError::POSITION_EXHAUSTED));
      }

      return ByteDocumentMetadata{revision, byteExtent};
    } catch (const std::bad_alloc &) {
      return std::unexpected(detail::editSourceError(SourceError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(detail::editSourceError(SourceError::CALLBACK_FAILED));
    }
  }

  std::expected<ByteReadResult, DocumentError> readBaseline(const ByteReadCommand &command,
                                                            std::span<std::byte> destination, std::stop_token stop) {
    auto observed = inspect(stop);

    if (!observed) {
      return std::unexpected(observed.error());
    }

    if (destination.size() > MAX_OFFSET - command.offset) {
      return std::unexpected(detail::editSourceError(SourceError::POSITION_EXHAUSTED));
    }

    if (baselineExtent && command.offset > *baselineExtent) {
      return std::unexpected(detail::editSourceError(SourceError::INVALID_ARGUMENT));
    }

    try {
      auto result = baseline->read({captured->dataRevision, command.offset}, destination, stop);

      if (stop.stop_requested()) {
        return std::unexpected(detail::editSourceError(SourceError::CANCELLED));
      }

      if (!result) {
        return std::unexpected(result.error());
      }

      if (result->bytesRead > destination.size()) {
        return std::unexpected(detail::editSourceError(SourceError::INVALID_REPLY));
      }

      if (!result->bytesRead && !result->finalEnd) {
        return std::unexpected(detail::editSourceError(SourceError::NO_PROGRESS));
      }

      const auto end = command.offset + result->bytesRead;

      // Validate the captured baseline again before the caller can publish these bytes.
      // A file token still cannot detect overwrites preserving all observed metadata.
      auto sealed = inspect(stop);

      if (!sealed) {
        return std::unexpected(sealed.error());
      }

      if (baselineExtent && (end > *baselineExtent || (result->finalEnd && end != *baselineExtent))) {
        return std::unexpected(detail::editSourceError(SourceError::INVALID_REPLY));
      }

      if (result->finalEnd) {
        baselineExtent = end;
        byteExtent = detail::pieceExtent(root.get(), baselineExtent);
      }

      baselineAddressableEnd = std::max(baselineAddressableEnd, end);

      return *result;
    } catch (const std::bad_alloc &) {
      return std::unexpected(detail::editSourceError(SourceError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(detail::editSourceError(SourceError::CALLBACK_FAILED));
    }
  }

  std::expected<ByteReadResult, DocumentError> readRoot(const detail::EditablePieceRoot *view, std::uint64_t offset,
                                                        std::span<std::byte> destination, std::stop_token stop) {
    if (!view) {
      return readBaseline({revision, offset}, destination, stop);
    }

    auto observed = inspect(stop);

    if (!observed) {
      return std::unexpected(observed.error());
    }

    const auto extent = detail::pieceExtent(view, baselineExtent);

    if (extent && offset > *extent) {
      return std::unexpected(detail::editSourceError(SourceError::INVALID_ARGUMENT));
    }

    if (extent && offset == *extent) {
      return ByteReadResult{0, true};
    }

    auto located = detail::locatePiece(view, offset, baselineExtent);

    if (!located) {
      return std::unexpected(detail::editSourceError(located.error()));
    }

    const auto &piece = *located;
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(piece.length, destination.size()));

    if (!count) {
      return std::unexpected(
        detail::editSourceError(piece.open ? SourceError::POSITION_EXHAUSTED : SourceError::INVALID_REPLY));
    }

    if (!piece.inserted) {
      auto result = readBaseline({captured->dataRevision, piece.offset}, destination.first(count), stop);

      if (!result) {
        return result;
      }

      const auto finalExtent = detail::pieceExtent(view, baselineExtent);

      return ByteReadResult{result->bytesRead,
                            result->finalEnd && finalExtent && offset + result->bytesRead == *finalExtent};
    }

    if (piece.offset > piece.inserted->bytes.size() || count > piece.inserted->bytes.size() - piece.offset) {
      return std::unexpected(detail::editSourceError(SourceError::INVALID_REPLY));
    }

    std::memcpy(destination.data(), piece.inserted->bytes.data() + static_cast<std::size_t>(piece.offset), count);

    auto sealed = inspect(stop);

    if (!sealed) {
      return std::unexpected(sealed.error());
    }

    return ByteReadResult{count, extent && offset + count == *extent};
  }

  std::expected<std::uint64_t, SourceError> addressableEnd(const detail::EditablePieceRoot *view,
                                                           bool requireRepresentable) const noexcept {
    auto projected = detail::pieceAddressableEnd(view, baselineExtent.value_or(baselineAddressableEnd));

    if (!projected && projected.error() == SourceError::POSITION_EXHAUSTED && !requireRepresentable) {
      // This is a scalar addressability cap, never a claimed EOF. Published roots
      // and historical restoration keep their representable prefix available.
      return MAX_OFFSET;
    }

    return projected;
  }

  // Caller owns resolverGate; retirement touches inline scalars only.
  void retirePositionIntent(const PositionRequest &request) noexcept {
    const auto position = request.bookmark.position();
    auto selected = std::ranges::find(positions, request.session, &PositionSlot::session);

    if (request.bookmark.resource() == resource && selected != positions.end() && selected->scanner &&
        selected->scanner->version.revision == request.revision && position.kind == PositionKind::TEXT &&
        selected->sequence == request.sequence && detail::sameTextIntent(selected->origin, position)) {
      *selected = PositionSlot{};
    }
  }

  // Caller owns the existing I/O gate. Both public owning work and inline resolver
  // continuations use this same Unicode engine; no session survives the operation.
  std::expected<EditableTextProofProgress, EditableTextProofError>
  advanceScanner(detail::EditableTextScanner &scanner, std::span<std::byte> window, SourceBudgetUsage retained,
                 SourceBudgetUsage active, std::stop_token stop, const detail::EditablePieceRoot *view) {
    const auto refuse = [](SourceError code) {
      return std::unexpected(EditableTextProofError{detail::editSourceError(code), {}, 0});
    };

    if (stop.stop_requested()) {
      return refuse(SourceError::CANCELLED);
    }

    if (scanner.version.resource != this->resource) {
      return refuse(SourceError::STALE_SOURCE);
    }

    if (scanner.version.revision != revision || scanner.policy != detail::EDITABLE_TEXT_POLICY) {
      return refuse(SourceError::REVISION_CHANGED);
    }

    auto observed = this->inspect(stop);

    if (!observed) {
      return std::unexpected(
        EditableTextProofError{detail::editProofFailure(observed.error(), retained, active), {}, 0});
    }

    auto textExtent = detail::pieceExtent(view, baselineExtent);

    if (scanner.error) {
      return std::unexpected(*scanner.error);
    }

    if (textExtent && scanner.last > *textExtent) {
      scanner.error = EditableTextProofError{detail::editSourceError(SourceError::INVALID_ARGUMENT), {}, scanner.last};
      scanner.phase = detail::EditableTextScanner::Phase::FAILED;

      return std::unexpected(*scanner.error);
    }

    EditableTextProofProgress progress;
    const bool search = scanner.phase == detail::EditableTextScanner::Phase::SEEK_RESET;

    if (scanner.phase == detail::EditableTextScanner::Phase::SCAN && textExtent && scanner.cursor == *textExtent) {
      scanner.finishEnd();
    } else if (scanner.phase != detail::EditableTextScanner::Phase::READY) {
      const auto request = search ? scanner.reverseWindow(window.size())
                                  : std::pair{scanner.cursor, static_cast<std::size_t>(std::min<std::uint64_t>(
                                                                window.size(), MAX_OFFSET - scanner.cursor))};
      const auto [offset, count] = request;

      if (!count) {
        return refuse(SourceError::POSITION_EXHAUSTED);
      }

      auto read = this->readRoot(view, offset, window.first(count), stop);

      if (!read) {
        auto error = detail::editProofFailure(read.error(), retained, active);

        return std::unexpected(EditableTextProofError{error, {}, offset});
      }

      textExtent = detail::pieceExtent(view, baselineExtent);

      // A reverse window can first discover EOF without returning any bytes. Reject the
      // exact requested range immediately; it must not become a zero-work PENDING reply.
      if (textExtent && scanner.last > *textExtent) {
        scanner.error =
          EditableTextProofError{detail::editSourceError(SourceError::INVALID_ARGUMENT), {}, scanner.last};
        scanner.phase = detail::EditableTextScanner::Phase::FAILED;

        return std::unexpected(*scanner.error);
      }

      progress.bytesRead = read->bytesRead;

      const auto bytes = std::span<const std::byte>(window.first(read->bytesRead));

      if (search) {
        progress.bytesProcessed = scanner.seekReset(bytes, offset);
      } else {
        progress.bytesProcessed = scanner.consume(bytes);

        if (read->finalEnd || (textExtent && scanner.cursor == *textExtent)) {
          scanner.finishEnd();
        }
      }
    }

    if (scanner.error) {
      return std::unexpected(*scanner.error);
    }

    if (view == root.get() && scanner.phase != detail::EditableTextScanner::Phase::SEEK_RESET && !scanner.scalarSize &&
        (!this->checkpoint || scanner.cursor > this->checkpoint->cursor)) {
      this->checkpoint = scanner.checkpoint();
    }

    if (scanner.phase == detail::EditableTextScanner::Phase::READY) {
      progress.state = EditableTextProofState::READY;
    }

    progress.examinedBytes = scanner.examined;

    return progress;
  }
};

} // namespace portals
