// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "editable_document_state.hpp"
#include "editable_document_transaction_work.hpp"
#include "text_save_state.hpp"

#include <stdexcept>

namespace portals {
struct PreparedDocumentEdit::State {
  std::unique_ptr<detail::EditableTransactionWork> work;

  explicit State(std::unique_ptr<detail::EditableTransactionWork> owner) noexcept : work(std::move(owner)) {
  }
};

namespace {
using namespace detail;
using Work = EditableTransactionWork;

struct CapturedEdit {
  EditableDocumentVersion base;
  EditableHistorySnapshot before;
  EditableHistorySnapshot after;
  std::shared_ptr<EditableJournal> journal;
  std::shared_ptr<EditableMapping> mapping;
  std::optional<std::uint64_t> baselineExtent;
  std::uint64_t generation{};
  std::uint64_t preparationGeneration{};
  bool groupOpen{};
};

template <class Model>
std::expected<CapturedEdit, EditableDocumentError> captureEdit(Model &model, EditableDocumentVersion version,
                                                               Work::Kind kind, std::stop_token stop) {
  CapturedEdit captured;
  std::lock_guard lock(model.gate);

  if (stop.stop_requested()) {
    return std::unexpected(editError(SourceError::CANCELLED));
  }

  if (version.resource != model.resource || version.revision != model.revision) {
    return std::unexpected(editError(TextDocumentError::STALE));
  }

  if (historyExhausted(model.preparationGeneration, false) ||
      historyExhausted(model.generation, kind == Work::Kind::EDIT)) {
    return std::unexpected(editError(TextDocumentError::EXHAUSTED));
  }

  if (!model.capabilities.seekable) {
    return std::unexpected(editError(SourceError::UNSUPPORTED));
  }

  auto observed = model.inspect(stop);

  if (!observed) {
    return std::unexpected(editError(observed.error()));
  }

  captured.base = version;
  captured.before = {model.root, model.selection.cursor, model.selection.anchor, model.contentState, model.byteExtent};
  captured.after = captured.before;
  captured.journal = model.journal;
  captured.mapping = model.mapping;
  captured.baselineExtent = model.baselineExtent;
  captured.generation = model.generation;
  captured.preparationGeneration = model.preparationGeneration;
  captured.groupOpen = model.journal && model.journal->data.groupOpen;

  if (kind != Work::Kind::EDIT) {
    const bool undo = kind == Work::Kind::UNDO;

    if (!model.journal ||
        (undo ? !model.journal->data.cursor : model.journal->data.cursor == model.journal->data.entries.size())) {
      return std::unexpected(editError(TextDocumentError::EMPTY));
    }

    const auto &data = model.journal->data;

    captured.after = undo ? data.entries[data.cursor - 1]->before : data.entries[data.cursor]->after;
  }

  return captured;
}

template <class Model> std::expected<void, EditableDocumentError> qualifyEdit(Model &model, const Work &owner) {
  const bool same = owner.base.resource == model.resource && owner.base.revision == model.revision &&
                    owner.preparationGeneration == model.preparationGeneration;

  if (!historyPreparationMatches(same, owner.generation, model.generation, owner.groupOpen,
                                 model.journal && model.journal->data.groupOpen)) {
    return std::unexpected(editError(TextDocumentError::STALE));
  }

  return {};
}

EditableDocumentError extendBudgetFailure(EditableDocumentError error, const Work &owner) {
  if (error.source && error.source->budgetPeak) {
    *error.source = editProofFailure(*error.source, owner.transientUsage(), owner.transientUsage());
  }

  return error;
}

template <class Model>
std::expected<std::unique_ptr<Work>, EditableDocumentError>
beginWork(Model &model, EditableDocumentVersion version, std::span<const EditableTextReplacement> inputs,
          EditableDocumentSelection selection, Work::Kind kind, TextHistoryKind category,
          EditableTextProofOptions options, std::stop_token stop,
          std::optional<EditableDocumentSelection> beforeSelection = {}) {
  if (stop.stop_requested()) {
    return std::unexpected(editError(SourceError::CANCELLED));
  }

  if (!options.maxStepBytes || !options.maxClusterBytes || !validEditKind(category)) {
    return std::unexpected(editError(TextDocumentError::INVALID_ARGUMENT));
  }

  auto captured = captureEdit(model, version, kind, stop);

  if (!captured) {
    return std::unexpected(captured.error());
  }

  const auto capacity = std::min(options.maxStepBytes, model.options.maxReadBytes);

  if (capacity > (std::numeric_limits<std::size_t>::max() - EDIT_STORAGE_ALLOWANCE) / 2) {
    return std::unexpected(editError(TextDocumentError::INVALID_ARGUMENT));
  }

  auto size = storageSize(inputs.size(), sizeof(EditableOwnedReplacement) + sizeof(TextSplice),
                          EDIT_STORAGE_ALLOWANCE + 2 * capacity);

  if (!size) {
    return std::unexpected(editError(size.error()));
  }

  const SourceBudgetUsage demand{EDIT_STORAGE_ALLOWANCE, 0, 1, 0};
  auto credit = model.budget->reserve(demand);

  if (!credit) {
    auto error = editSourceError(credit.error());

    error.budgetDemand = demand;
    error.budgetPeak = demand;

    return std::unexpected(editError(error));
  }

  auto active = credit->split({0, 0, 1, 0});

  if (!active) {
    return std::unexpected(editError(active.error()));
  }

  auto arena = editArena(model.budget, *size);

  if (!arena) {
    auto error = editProofFailure(arena.error(), credit->usage(), active->usage());

    return std::unexpected(editError(error));
  }

  static_assert(sizeof(Work) + sizeof(PreparedDocumentEdit) < EDIT_STORAGE_ALLOWANCE / 2);

  auto owner = std::make_unique<Work>(std::move(*credit), std::move(*active), *arena, inputs.size(), capacity);

  owner->base = captured->base;
  owner->before = captured->before;
  owner->after = captured->after;
  owner->capturedJournal = captured->journal;
  owner->capturedMapping = captured->mapping;
  owner->generation = captured->generation;
  owner->preparationGeneration = captured->preparationGeneration;
  owner->groupOpen = captured->groupOpen;
  owner->options = options;
  owner->kind = kind;
  owner->category = category;

  if (beforeSelection) {
    // This selection belongs to the caller's view, not to the last foreign
    // selection-only publication. Prove it in the captured root before staging history.
    owner->before.cursor = beforeSelection->cursor;
    owner->before.anchor = beforeSelection->anchor;
    owner->phase = Work::Phase::BEFORE_SELECTION;
  }

  if (kind == Work::Kind::EDIT) {
    owner->after.cursor = selection.cursor;
    owner->after.anchor = selection.anchor;

    auto copied = copyEditInputs(*owner, inputs, model.budget);

    if (!copied) {
      return std::unexpected(extendBudgetFailure(copied.error(), *owner));
    }

    auto built = buildEditedRoot(*owner, model.budget, captured->baselineExtent);

    if (!built) {
      return std::unexpected(extendBudgetFailure(built.error(), *owner));
    }
  } else {
    owner->changed = true;
    owner->phase = Work::Phase::SELECTION;
  }

  if (stop.stop_requested()) {
    return std::unexpected(editError(SourceError::CANCELLED));
  }

  return owner;
}

template <class Model>
std::expected<EditableDocumentPreparationProgress, EditableDocumentError> advanceComparison(Model &model, Work &owner,
                                                                                            std::stop_token stop) {
  EditableDocumentPreparationProgress result;

  if (owner.phase == Work::Phase::COMPARE_OLD) {
    while (owner.compareCursor < owner.compareEnd) {
      const auto left = locatePiece(owner.before.root.get(), owner.compareCursor, model.baselineExtent);
      const auto right = locatePiece(owner.after.root.get(), owner.compareCursor, model.baselineExtent);
      if (!left || !right) {
        return std::unexpected(editError(!left ? left.error() : right.error()));
      }

      const auto available = std::min({left->length, right->length, owner.compareEnd - owner.compareCursor});

      if (!available) {
        return std::unexpected(editError(SourceError::INVALID_REPLY));
      }

      if (left->inserted == right->inserted && left->offset == right->offset) {
        owner.compareCursor += available;

        continue;
      }

      const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(available, owner.capacity));
      auto read =
        model.readRoot(owner.before.root.get(), owner.compareCursor, std::span(owner.window).first(count), stop);

      if (!read) {
        return std::unexpected(extendBudgetFailure(editError(read.error()), owner));
      }

      if (!read->bytesRead) {
        return std::unexpected(editError(SourceError::INVALID_REPLY));
      }

      owner.buffered = read->bytesRead;
      owner.compared = 0;
      owner.phase = Work::Phase::COMPARE_NEW;
      result.bytesRead = read->bytesRead;

      return result;
    }

    owner.changed = false;
    owner.phase = Work::Phase::FINAL;

    return result;
  }

  auto buffer = std::span(owner.window);
  const auto count = owner.buffered - owner.compared;
  auto read = model.readRoot(owner.after.root.get(), owner.compareCursor + owner.compared,
                             buffer.subspan(owner.capacity, count), stop);

  if (!read) {
    return std::unexpected(extendBudgetFailure(editError(read.error()), owner));
  }

  if (!read->bytesRead) {
    return std::unexpected(editError(SourceError::INVALID_REPLY));
  }

  result.bytesRead = read->bytesRead;
  result.bytesProcessed = read->bytesRead;

  if (read->bytesRead > EDIT_MAX_OFFSET - owner.examined) {
    return std::unexpected(editError(TextDocumentError::EXHAUSTED));
  }

  owner.examined += read->bytesRead;

  if (std::memcmp(buffer.data() + owner.compared, buffer.data() + owner.capacity, read->bytesRead)) {
    owner.changed = true;
    owner.phase = Work::Phase::FINAL;
  } else {
    owner.compared += read->bytesRead;

    if (owner.compared == owner.buffered) {
      owner.compareCursor += owner.buffered;
      owner.phase = Work::Phase::COMPARE_OLD;
    }
  }

  return result;
}

template <class Model>
std::expected<EditableDocumentPreparationProgress, EditableDocumentError> advanceProof(Model &model, Work &owner,
                                                                                       std::stop_token stop) {
  EditableDocumentPreparationProgress result;
  const bool beforeSelection = owner.phase == Work::Phase::BEFORE_SELECTION;
  const bool base = beforeSelection || owner.phase == Work::Phase::BASE;
  const bool selection = beforeSelection || owner.phase == Work::Phase::SELECTION;

  if (!selection && owner.index == owner.changes.size()) {
    owner.index = 0;
    owner.scanner.reset();
    owner.phase = base ? (owner.changed ? Work::Phase::FINAL : Work::Phase::COMPARE_OLD) : Work::Phase::SELECTION;

    return result;
  }

  if (!owner.scanner) {
    const auto &selected = beforeSelection ? owner.before : owner.after;
    const auto endpoint = owner.selectionEndpoint ? selected.anchor : selected.cursor;
    const auto first = selection ? endpoint
                       : base    ? owner.changes[owner.index].first
                                 : owner.changes[owner.index].finalFirst;
    const auto last = selection ? endpoint
                      : base    ? owner.changes[owner.index].last
                                : owner.changes[owner.index].finalLast;
    const auto *checkpoint = base && model.checkpoint ? &*model.checkpoint : nullptr;

    owner.scanner.emplace(owner.base, first, last, owner.options, checkpoint);
    // Final joins may intentionally merge existing clusters. Navigation mode
    // validates complete scalars/clusters without requiring splice edges to remain breaks.
    owner.scanner->navigation = !base && !selection;
  }

  const auto before = owner.scanner->examined;
  auto progress =
    model.advanceScanner(*owner.scanner, std::span(owner.window).first(owner.capacity), owner.transientUsage(),
                         owner.transientUsage(), stop, base ? owner.before.root.get() : owner.after.root.get());

  if (!progress) {
    return std::unexpected(editError(progress.error()));
  }

  if (progress->examinedBytes - before > EDIT_MAX_OFFSET - owner.examined) {
    return std::unexpected(editError(TextDocumentError::EXHAUSTED));
  }

  owner.examined += progress->examinedBytes - before;
  result.bytesRead = progress->bytesRead;
  result.bytesProcessed = progress->bytesProcessed;

  if (progress->state == EditableTextProofState::READY) {
    owner.scanner.reset();

    const auto &selected = beforeSelection ? owner.before : owner.after;

    if (selection && !owner.selectionEndpoint && selected.cursor != selected.anchor) {
      // A selection is two endpoints, not permission to scan its entire interval.
      // Each endpoint gets an independent exact local reset on the same captured root.
      owner.selectionEndpoint = 1;
    } else if (beforeSelection) {
      owner.selectionEndpoint = 0;
      owner.phase = Work::Phase::BASE;
    } else if (selection) {
      owner.before.extent = pieceExtent(owner.before.root.get(), model.baselineExtent);
      owner.after.extent = pieceExtent(owner.after.root.get(), model.baselineExtent);
      owner.phase = owner.changed ? Work::Phase::STAGE : Work::Phase::READY;

      if (!owner.changed) {
        owner.after.contentState = owner.before.contentState;
      }
    } else {
      ++owner.index;
    }
  }

  return result;
}

std::size_t savedArenaBytes(const TextSaveTicket &ticket) noexcept {
  const auto *state = TextSaveAccess::state(ticket);

  return state ? arenaBytes(state->arena) : 0;
}
} // namespace

PreparedDocumentEdit::PreparedDocumentEdit() noexcept = default;

PreparedDocumentEdit::PreparedDocumentEdit(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {
}

PreparedDocumentEdit::~PreparedDocumentEdit() = default;
PreparedDocumentEdit::PreparedDocumentEdit(PreparedDocumentEdit &&) noexcept = default;
PreparedDocumentEdit &PreparedDocumentEdit::operator=(PreparedDocumentEdit &&) noexcept = default;

EditableDocumentPreparationState PreparedDocumentEdit::state() const noexcept {
  if (!state_) {
    return EditableDocumentPreparationState::EMPTY;
  }

  if (state_->work->phase == Work::Phase::FAILED) {
    return EditableDocumentPreparationState::FAILED;
  }

  return state_->work->phase == Work::Phase::READY ? EditableDocumentPreparationState::READY
                                                   : EditableDocumentPreparationState::PENDING;
}

EditableDocumentVersion PreparedDocumentEdit::baseVersion() const noexcept {
  return state_ ? state_->work->base : EditableDocumentVersion{};
}

std::expected<PreparedDocumentEdit, EditableDocumentError>
EditableDocument::beginEdit(EditableDocumentVersion version, std::span<const EditableTextReplacement> replacements,
                            EditableDocumentSelection selection, TextHistoryKind kind, EditableTextProofOptions options,
                            std::stop_token stop) {
  try {
    auto owner = beginWork(*state_, version, replacements, selection, Work::Kind::EDIT, kind, options, stop);

    if (!owner) {
      return std::unexpected(owner.error());
    }

    return PreparedDocumentEdit(std::make_unique<PreparedDocumentEdit::State>(std::move(*owner)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(editError(SourceError::NO_MEMORY));
  } catch (const std::length_error &) {
    return std::unexpected(editError(SourceError::NO_MEMORY));
  } catch (...) {
    return std::unexpected(editError(SourceError::CALLBACK_FAILED));
  }
}

std::expected<PreparedDocumentEdit, EditableDocumentError> EditableDocument::beginEditWithSelection(
  EditableDocumentVersion version, std::span<const EditableTextReplacement> replacements,
  EditableDocumentSelection beforeSelection, EditableDocumentSelection afterSelection, TextHistoryKind kind,
  EditableTextProofOptions options, std::stop_token stop) {
  try {
    auto owner =
      beginWork(*state_, version, replacements, afterSelection, Work::Kind::EDIT, kind, options, stop, beforeSelection);

    if (!owner) {
      return std::unexpected(owner.error());
    }

    return PreparedDocumentEdit(std::make_unique<PreparedDocumentEdit::State>(std::move(*owner)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(editError(SourceError::NO_MEMORY));
  } catch (const std::length_error &) {
    return std::unexpected(editError(SourceError::NO_MEMORY));
  } catch (...) {
    return std::unexpected(editError(SourceError::CALLBACK_FAILED));
  }
}

std::expected<PreparedDocumentEdit, EditableDocumentError>
EditableDocument::beginUndo(EditableDocumentVersion version, EditableTextProofOptions options, std::stop_token stop) {
  try {
    auto owner = beginWork(*state_, version, {}, {}, Work::Kind::UNDO, TextHistoryKind::PROGRAMMATIC, options, stop);

    if (!owner) {
      return std::unexpected(owner.error());
    }

    return PreparedDocumentEdit(std::make_unique<PreparedDocumentEdit::State>(std::move(*owner)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(editError(SourceError::NO_MEMORY));
  } catch (...) {
    return std::unexpected(editError(SourceError::CALLBACK_FAILED));
  }
}

std::expected<PreparedDocumentEdit, EditableDocumentError>
EditableDocument::beginRedo(EditableDocumentVersion version, EditableTextProofOptions options, std::stop_token stop) {
  try {
    auto owner = beginWork(*state_, version, {}, {}, Work::Kind::REDO, TextHistoryKind::PROGRAMMATIC, options, stop);

    if (!owner) {
      return std::unexpected(owner.error());
    }

    return PreparedDocumentEdit(std::make_unique<PreparedDocumentEdit::State>(std::move(*owner)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(editError(SourceError::NO_MEMORY));
  } catch (...) {
    return std::unexpected(editError(SourceError::CALLBACK_FAILED));
  }
}

std::expected<EditableDocumentPreparationProgress, EditableDocumentError>
EditableDocument::advanceEdit(PreparedDocumentEdit &prepared, std::stop_token stop) {
  if (stop.stop_requested()) {
    return std::unexpected(editError(SourceError::CANCELLED));
  }

  if (!prepared.state_) {
    return std::unexpected(editError(TextDocumentError::INVALID_ARGUMENT));
  }

  auto &owner = *prepared.state_->work;

  try {
    if (owner.phase == Work::Phase::STAGE && !owner.nextJournal) {
      {
        std::lock_guard lock(state_->gate);
        auto qualified = qualifyEdit(*state_, owner);

        if (!qualified) {
          return std::unexpected(qualified.error());
        }
      }

      // Qualify before choosing this receiver's budget. All native/container
      // allocations then happen outside the gate; a second check below covers
      // a publication/grouping race during that allocation without retargeting.
      auto allocated = allocateEditPublication(*state_, owner);

      if (!allocated) {
        owner.error = extendBudgetFailure(allocated.error(), owner);
        owner.phase = Work::Phase::FAILED;

        return std::unexpected(*owner.error);
      }
    }

    std::lock_guard lock(state_->gate);
    auto qualified = qualifyEdit(*state_, owner);

    if (!qualified) {
      return std::unexpected(qualified.error());
    }

    if (owner.error) {
      return std::unexpected(*owner.error);
    }

    auto observed = state_->inspect(stop);

    if (!observed) {
      return std::unexpected(extendBudgetFailure(editError(observed.error()), owner));
    }

    std::expected<EditableDocumentPreparationProgress, EditableDocumentError> result;

    if (owner.phase == Work::Phase::COMPARE_OLD || owner.phase == Work::Phase::COMPARE_NEW) {
      result = advanceComparison(*state_, owner, stop);
    } else if (owner.phase == Work::Phase::STAGE) {
      auto staged = stageEditPublication(*state_, owner);

      if (!staged) {
        result = std::unexpected(staged.error());
      } else {
        owner.phase = Work::Phase::READY;
      }
    } else if (owner.phase != Work::Phase::READY) {
      result = advanceProof(*state_, owner, stop);
    }

    if (!result) {
      owner.error = result.error();
      owner.phase = Work::Phase::FAILED;

      return result;
    }

    result->examinedBytes = owner.examined;
    result->state = owner.phase == Work::Phase::READY ? EditableDocumentPreparationState::READY
                                                      : EditableDocumentPreparationState::PENDING;

    return result;
  } catch (const std::bad_alloc &) {
    owner.error = editError(SourceError::NO_MEMORY);
  } catch (const std::length_error &) {
    owner.error = editError(SourceError::NO_MEMORY);
  } catch (...) {
    owner.error = editError(SourceError::CALLBACK_FAILED);
  }

  owner.phase = Work::Phase::FAILED;

  return std::unexpected(*owner.error);
}

std::expected<EditableDocumentReceipt, EditableDocumentError>
EditableDocument::commitEdit(PreparedDocumentEdit &&prepared, std::stop_token stop) noexcept {
  if (stop.stop_requested()) {
    return std::unexpected(editError(SourceError::CANCELLED));
  }

  if (!prepared.state_ || prepared.state_->work->phase != Work::Phase::READY) {
    return std::unexpected(editError(TextDocumentError::INVALID_ARGUMENT));
  }

  // Declared before the lock: even early returns release retired ownership only
  // after unlocking. No provider/UI callback or fallible work follows acceptance.
  std::unique_ptr<PreparedDocumentEdit::State> retired;

  try {
    std::lock_guard lock(state_->gate);
    auto &owner = *prepared.state_->work;
    auto qualified = qualifyEdit(*state_, owner);

    if (!qualified) {
      return std::unexpected(qualified.error());
    }

    if (state_->preparationGeneration == EDIT_MAX_OFFSET || (owner.changed && state_->revision == EDIT_MAX_OFFSET)) {
      return std::unexpected(editError(TextDocumentError::EXHAUSTED));
    }

    auto observed = state_->inspect(stop);

    if (!observed) {
      return std::unexpected(extendBudgetFailure(editError(observed.error()), owner));
    }

    if (owner.changed) {
      auto addressable = qualifyEditAddressability(*state_, owner);

      if (!addressable) {
        return std::unexpected(addressable.error());
      }
    }

    const auto savedBytes = savedArenaBytes(state_->savepoint);

    if (owner.changed) {
      state_->root.swap(owner.after.root);
      state_->journal.swap(owner.nextJournal);
      state_->mapping.swap(owner.nextMapping);
      state_->contentState = owner.after.contentState;
      state_->byteExtent = pieceExtent(state_->root.get(), state_->baselineExtent);
      state_->checkpoint.reset();
      ++state_->revision;
      ++state_->generation;
      state_->pinned.store(state_->credit.usage().bytes + owner.retainedBytes + savedBytes, std::memory_order_relaxed);
    }

    state_->selection = {owner.after.cursor, owner.after.anchor};
    ++state_->preparationGeneration;

    const EditableDocumentReceipt receipt{
      {state_->resource, state_->revision}, state_->contentState, state_->selection, owner.changed};

    retired = std::move(prepared.state_);

    return receipt;
  } catch (...) {
    return std::unexpected(editError(SourceError::CALLBACK_FAILED));
  }
}

void EditableDocument::stopGrouping() noexcept {
  try {
    std::lock_guard lock(state_->gate);

    if (state_->journal) {
      stopHistoryGrouping(state_->journal->data, state_->generation);
    } else if (state_->generation != EDIT_MAX_OFFSET) {
      ++state_->generation;
    }

    if (state_->preparationGeneration != EDIT_MAX_OFFSET) {
      ++state_->preparationGeneration;
    }
  } catch (...) {
    // A native mutex failure cannot create a partially published document.
  }
}

std::expected<TextSaveTicket, EditableDocumentError> EditableDocument::beginSave(std::string_view target,
                                                                                 std::stop_token stop) {
  if (stop.stop_requested()) {
    return std::unexpected(editError(SourceError::CANCELLED));
  }

  if (target.empty()) {
    return std::unexpected(editError(TextDocumentError::INVALID_ARGUMENT));
  }

  try {
    auto size = storageSize(target.size(), 1);

    if (!size) {
      return std::unexpected(editError(size.error()));
    }

    auto arena = editArena(state_->budget, *size);

    if (!arena) {
      return std::unexpected(editError(arena.error()));
    }

    auto data = editShared<TextSaveAccess::State>(*arena, *arena);

    data->target.assign(target);

    std::lock_guard lock(state_->gate);
    auto observed = state_->inspect(stop);

    if (!observed) {
      return std::unexpected(editError(observed.error()));
    }

    if (state_->nextSave == EDIT_MAX_OFFSET) {
      return std::unexpected(editError(TextDocumentError::EXHAUSTED));
    }

    data->resource = state_->resource;
    data->sequence = ++state_->nextSave;
    data->revision = state_->revision;
    data->contentState = state_->contentState;

    return TextSaveAccess::ticket(std::move(data));
  } catch (const std::bad_alloc &) {
    return std::unexpected(editError(SourceError::NO_MEMORY));
  } catch (const std::length_error &) {
    return std::unexpected(editError(SourceError::NO_MEMORY));
  } catch (...) {
    return std::unexpected(editError(SourceError::CALLBACK_FAILED));
  }
}

std::expected<void, EditableDocumentError> EditableDocument::acknowledgeSave(const TextSaveTicket &ticket) noexcept {
  TextSaveTicket retired;

  try {
    std::lock_guard lock(state_->gate);
    const auto *data = TextSaveAccess::state(ticket);
    const auto *current = TextSaveAccess::state(state_->savepoint);

    if (state_->conflict) {
      return std::unexpected(editError(TextDocumentError::CONFLICT));
    }

    if (!data || data->resource != state_->resource || (current && data->sequence <= current->sequence)) {
      return std::unexpected(editError(TextDocumentError::STALE));
    }

    const auto bytes =
      state_->pinned.load(std::memory_order_relaxed) - savedArenaBytes(state_->savepoint) + savedArenaBytes(ticket);

    retired = std::move(state_->savepoint);
    state_->savepoint = ticket;
    state_->pinned.store(bytes, std::memory_order_relaxed);

    return {};
  } catch (...) {
    return std::unexpected(editError(SourceError::CALLBACK_FAILED));
  }
}

TextSaveTicket EditableDocument::savepoint() const noexcept {
  try {
    std::lock_guard lock(state_->gate);

    return state_->savepoint;
  } catch (...) {
    return {};
  }
}
} // namespace portals
