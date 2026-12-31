// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/editable_document.hpp>

#include "editable_document_state.hpp"
#include "text_save_state.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace portals {
namespace {
constexpr std::size_t ROOT_METADATA_BYTES = 4096;
constexpr std::size_t PROOF_METADATA_BYTES = 4096;
constexpr auto MAX_OFFSET = std::numeric_limits<std::uint64_t>::max();

DocumentError failure(SourceError code) {
  return {code, {}, std::nullopt};
}

} // namespace

EditableDocument::EditableDocument(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {
}

EditableDocument::~EditableDocument() = default;

std::expected<std::shared_ptr<EditableDocument>, DocumentError>
EditableDocument::create(std::shared_ptr<ByteDocumentProvider> baseline, std::shared_ptr<SourceBudget> budget,
                         EditableDocumentOptions options) {
  static_assert(sizeof(State) + sizeof(EditableDocument) < ROOT_METADATA_BYTES / 2);

  if (!baseline || !budget || !options.maxReadBytes || !options.maxPositionProofs || !options.anchors.maxChanges ||
      !detail::TextMappingCore::storageBytes(options.anchors) ||
      options.maxPositionProofs >
        (std::numeric_limits<std::size_t>::max() - ROOT_METADATA_BYTES) / sizeof(State::PositionSlot)) {
    return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
  }

  const SourceBudgetUsage demand{ROOT_METADATA_BYTES + options.maxPositionProofs * sizeof(State::PositionSlot), 0, 0,
                                 0};
  auto credit = budget->reserve(demand);

  if (!credit) {
    auto error = failure(credit.error());

    error.budgetDemand = demand;
    error.budgetPeak = demand;

    return std::unexpected(error);
  }

  auto resource = ModelResource::create();

  if (!resource) {
    return std::unexpected(failure(resource.error()));
  }

  try {
    auto state = std::make_unique<State>(std::move(*credit), budget, std::move(baseline), options, *resource);

    return std::shared_ptr<EditableDocument>(new EditableDocument(std::move(state)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(failure(SourceError::NO_MEMORY));
  } catch (const std::length_error &) {
    return std::unexpected(failure(SourceError::NO_MEMORY));
  }
}

std::shared_ptr<SourceBudget> EditableDocument::budget() const noexcept {
  return state_->budget;
}

std::expected<EditableDocumentObservation, DocumentError> EditableDocument::observe(std::stop_token stop) {
  if (stop.stop_requested()) {
    return std::unexpected(failure(SourceError::CANCELLED));
  }

  std::lock_guard lock(state_->gate);
  auto observed = state_->inspect(stop);

  if (!observed && observed.error().code == SourceError::CANCELLED) {
    return std::unexpected(observed.error());
  }

  EditableDocumentObservation result;

  result.version = {state_->resource, state_->revision};
  result.contentState = state_->contentState;
  result.selection = state_->selection;
  result.canUndo = state_->journal && state_->journal->data.cursor;
  result.canRedo = state_->journal && state_->journal->data.cursor < state_->journal->data.entries.size();
  result.dirty =
    state_->conflict.has_value() || state_->contentState != detail::TextSaveAccess::content(state_->savepoint);
  result.byteExtent = state_->byteExtent;

  if (!observed) {
    result.sourceFailure = observed.error();
  }

  return result;
}

ByteDocumentCapabilities EditableDocument::capabilities() const noexcept {
  return state_->capabilities;
}

std::size_t EditableDocument::pinnedBudgetBytes(const SourceBudget &root) const noexcept {
  const auto baseline = state_->baseline->pinnedBudgetBytes(root);
  const auto owned = state_->budget.get() == &root ? state_->pinned.load(std::memory_order_relaxed) : 0;

  if (baseline > std::numeric_limits<std::size_t>::max() - owned) {
    return std::numeric_limits<std::size_t>::max();
  }

  return baseline + owned;
}

bool EditableDocument::tryReleaseOptionalStorage() noexcept {
  // Resolver continuations are precredited scalar state. All transient windows/credits
  // are destroyed on their worker call, so this UI hook has no model owner to retire.
  return state_->baseline->tryReleaseOptionalStorage();
}

std::expected<ByteDocumentMetadata, DocumentError> EditableDocument::metadata(std::stop_token stop) {
  if (stop.stop_requested()) {
    return std::unexpected(failure(SourceError::CANCELLED));
  }

  std::lock_guard lock(state_->gate);

  return state_->inspect(stop);
}

std::expected<ByteDocumentMetadata, DocumentError> EditableDocument::discoverExtent(std::stop_token stop) {
  if (stop.stop_requested()) {
    return std::unexpected(failure(SourceError::CANCELLED));
  }

  std::lock_guard lock(state_->gate);

  return state_->inspect(stop, true);
}

std::expected<ByteReadResult, DocumentError>
EditableDocument::read(const ByteReadCommand &command, std::span<std::byte> destination, std::stop_token stop) {
  if (!command.dataRevision || destination.empty()) {
    return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
  }

  const auto bounded = destination.first(std::min(destination.size(), state_->options.maxReadBytes));

  if (bounded.size() > MAX_OFFSET - command.offset) {
    return std::unexpected(failure(SourceError::POSITION_EXHAUSTED));
  }

  if (stop.stop_requested()) {
    return std::unexpected(failure(SourceError::CANCELLED));
  }

  std::lock_guard lock(state_->gate);

  if (command.dataRevision != state_->revision) {
    return std::unexpected(failure(SourceError::REVISION_CHANGED));
  }

  return state_->readRoot(state_->root.get(), command.offset, bounded, stop);
}

std::expected<EditableTextProof, EditableTextProofError>
EditableDocument::beginTextProof(EditableDocumentVersion version, std::uint64_t first, std::uint64_t last,
                                 EditableTextProofOptions options, std::stop_token stop) const {
  const auto refuse = [](SourceError code) {
    return std::unexpected(EditableTextProofError{failure(code), {}, 0});
  };

  if (stop.stop_requested()) {
    return refuse(SourceError::CANCELLED);
  }

  if (first > last || !options.maxStepBytes || !options.maxClusterBytes) {
    return refuse(SourceError::INVALID_ARGUMENT);
  }

  std::lock_guard lock(state_->gate);

  if (version.resource != state_->resource) {
    return refuse(SourceError::STALE_SOURCE);
  }

  if (version.revision != state_->revision) {
    return refuse(SourceError::REVISION_CHANGED);
  }

  if (!state_->capabilities.seekable) {
    // A cold wrapper does not own replay pins for a consumed forward-only stream.
    return refuse(SourceError::UNSUPPORTED);
  }

  auto observed = state_->inspect(stop);

  if (!observed) {
    return std::unexpected(EditableTextProofError{observed.error(), {}, 0});
  }

  if (state_->byteExtent && last > *state_->byteExtent) {
    return refuse(SourceError::INVALID_ARGUMENT);
  }

  const auto capacity = std::min(options.maxStepBytes, state_->options.maxReadBytes);

  if (capacity > std::numeric_limits<std::size_t>::max() - PROOF_METADATA_BYTES) {
    return refuse(SourceError::INVALID_ARGUMENT);
  }

  const SourceBudgetUsage demand{PROOF_METADATA_BYTES + capacity, 0, 1, 0};
  auto credit = state_->budget->reserve(demand);

  if (!credit) {
    auto error = failure(credit.error());

    error.budgetDemand = demand;
    error.budgetPeak = demand;

    return std::unexpected(EditableTextProofError{error, {}, 0});
  }

  auto work = credit->split({0, 0, 1, 0});

  if (!work) {
    return refuse(work.error());
  }

  try {
    static_assert(sizeof(EditableTextProof::State) < PROOF_METADATA_BYTES / 2);

    auto proof =
      std::make_unique<EditableTextProof::State>(std::move(*credit), std::move(*work), version, first, last, options,
                                                 capacity, state_->checkpoint ? &*state_->checkpoint : nullptr);

    return EditableTextProof(std::move(proof));
  } catch (const std::bad_alloc &) {
    return refuse(SourceError::NO_MEMORY);
  }
}

std::expected<EditableTextProofProgress, EditableTextProofError>
EditableDocument::advanceTextProof(EditableTextProof &proof, std::stop_token stop) const {
  if (stop.stop_requested()) {
    return std::unexpected(EditableTextProofError{failure(SourceError::CANCELLED), {}, 0});
  }

  if (!proof.state_) {
    return std::unexpected(EditableTextProofError{failure(SourceError::INVALID_ARGUMENT), {}, 0});
  }

  SourceCredit retiredWork;
  std::lock_guard lock(state_->gate);
  auto &owner = *proof.state_;
  auto result = state_->advanceScanner(owner.scanner, {owner.window.get(), owner.capacity}, owner.credit.usage(),
                                       owner.work.usage(), stop, state_->root.get());

  if (result && result->state == EditableTextProofState::READY) {
    retiredWork = std::move(owner.work);
  }

  return result;
}

std::expected<PositionReply, SourceError> EditableDocument::resolve(const PositionRequest &request,
                                                                    std::stop_token stop) const {
  if (stop.stop_requested()) {
    std::unique_lock resolverLock(state_->resolverGate, std::try_to_lock);

    if (resolverLock.owns_lock()) {
      state_->retirePositionIntent(request);
    }

    return std::unexpected(SourceError::CANCELLED);
  }

  auto position = request.bookmark.position();
  const auto origin = position;
  PositionReply reply{request.bookmark.resource(), request.session, request.revision, request.sequence};
  std::lock_guard resolverLock(state_->resolverGate);

  if (stop.stop_requested()) {
    state_->retirePositionIntent(request);

    return std::unexpected(SourceError::CANCELLED);
  }

  auto selected = std::ranges::find(state_->positions, request.session, &State::PositionSlot::session);

  if (!request.session.instance || !request.session.epoch || !request.sequence || !request.revision) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (request.bookmark.resource() != state_->resource) {
    reply.state = PositionResolution::INCOMPATIBLE;

    return reply;
  }

  if (position.kind != PositionKind::TEXT) {
    reply.state = PositionResolution::UNSUPPORTED;

    return reply;
  }

  SourceCredit workspace;
  std::unique_ptr<std::byte[]> window;
  std::size_t capacity{};
  std::lock_guard ioLock(state_->gate);

  if (request.revision != state_->revision) {
    reply.state = PositionResolution::UNAVAILABLE;

    return reply;
  }

  if (position.affinity != PositionAffinity::FORWARD && position.affinity != PositionAffinity::BACKWARD) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (!state_->capabilities.seekable) {
    return std::unexpected(SourceError::UNSUPPORTED);
  }

  bool mappedNearest{};

  if (position.revision != state_->revision) {
    if (!state_->mapping) {
      reply.state = PositionResolution::UNAVAILABLE;

      return reply;
    }

    auto mapped = state_->mapping->core.map(request.bookmark, stop);

    if (!mapped) {
      return std::unexpected(mapped.error());
    }

    if (mapped->state != PositionResolution::EXACT && mapped->state != PositionResolution::NEAREST) {
      reply.state = mapped->state;

      return reply;
    }

    position = mapped->position;
    mappedNearest = mapped->state == PositionResolution::NEAREST;
  }

  bool restart = selected == state_->positions.end();

  if (!restart) {
    if (request.sequence < selected->sequence) {
      reply.state = PositionResolution::UNAVAILABLE;

      return reply;
    }

    const bool different = !detail::sameTextIntent(selected->origin, origin) ||
                           selected->mappedOffset != position.offset ||
                           (selected->scanner && selected->scanner->version.revision != request.revision);

    if (different && request.sequence == selected->sequence) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }

    restart = restart || different || !selected->scanner;
  } else {
    selected = std::ranges::find_if(state_->positions, [](const State::PositionSlot &candidate) {
      return !candidate.scanner;
    });

    if (selected == state_->positions.end()) {
      selected = std::ranges::find_if(state_->positions, [](const State::PositionSlot &candidate) {
        return candidate.scanner->phase == detail::EditableTextScanner::Phase::READY ||
               candidate.scanner->phase == detail::EditableTextScanner::Phase::FAILED;
      });
    }

    if (selected == state_->positions.end()) {
      // The protocol has no lifetime callback. LRU replacement discards cached progress
      // only; abandoned views cannot hold admission forever.
      selected = std::prev(state_->positions.end());
    }
  }

  if (restart || selected->scanner->phase != detail::EditableTextScanner::Phase::READY) {
    capacity = state_->options.maxReadBytes;

    if (capacity > std::numeric_limits<std::size_t>::max() - PROOF_METADATA_BYTES) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }

    auto credit = state_->budget->reserve({PROOF_METADATA_BYTES + capacity, 0, 1, 0});

    if (!credit) {
      return std::unexpected(credit.error());
    }

    workspace = std::move(*credit);

    try {
      window.reset(new std::byte[capacity]);
    } catch (const std::bad_alloc &) {
      return std::unexpected(SourceError::NO_MEMORY);
    }
  }

  // MRU order contains inline scalar state, never credits, windows, read sessions or stop tokens.
  std::rotate(state_->positions.begin(), selected, std::next(selected));

  auto &slot = state_->positions.front();
  if (restart) {
    slot.scanner.emplace(EditableDocumentVersion{state_->resource, state_->revision}, position.offset, position.offset,
                         EditableTextProofOptions{state_->options.maxReadBytes, TextLimits{}.max_cluster_bytes},
                         state_->checkpoint ? &*state_->checkpoint : nullptr);
    slot.scanner->navigation = true;
  }

  slot.session = request.session;
  slot.sequence = request.sequence;
  slot.origin = origin;
  slot.mappedOffset = position.offset;

  auto progress = state_->advanceScanner(*slot.scanner, {window.get(), capacity}, workspace.usage(), workspace.usage(),
                                         stop, state_->root.get());

  if (!progress) {
    const auto error = progress.error().textKind ? SourceError::INVALID_REPLY : progress.error().source.code;

    if (error != SourceError::WOULD_BLOCK) {
      slot = State::PositionSlot{};
    }

    return std::unexpected(error);
  }

  if (progress->state == EditableTextProofState::READY) {
    const auto &scanner = *slot.scanner;

    reply.position = position;
    reply.position.revision = state_->revision;
    reply.state = scanner.nearest || mappedNearest ? PositionResolution::NEAREST : PositionResolution::EXACT;

    if (scanner.nearest) {
      reply.position.offset =
        position.affinity == PositionAffinity::FORWARD ? scanner.nearestRight : scanner.nearestLeft;
    }
  }

  // The I/O gate, window and transient credit are released on this worker before return.
  return reply;
}
} // namespace portals
