// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "windowed_line_edit_state.hpp"

#include <algorithm>
#include <cstring>
#include <utf8proc.h>

namespace portals::detail {
namespace {
constexpr auto MAX_OFFSET = std::numeric_limits<std::uint64_t>::max();
constexpr std::size_t ALLOCATION_ALLOWANCE = 4096;
constexpr std::size_t CONTEXT_BYTES_PER_CELL = 8;

WindowedLineEditError textFailure(TextErrorKind kind, std::uint64_t offset) noexcept {
  return windowedDocumentError({TextDocumentError::INVALID_ARGUMENT, {}, kind, offset});
}

std::size_t utf8ScalarLength(unsigned char lead) noexcept {
  if (lead <= 0x7f) {
    return 1;
  }

  if (lead >= 0xc2 && lead <= 0xdf) {
    return 2;
  }

  if (lead >= 0xe0 && lead <= 0xef) {
    return 3;
  }

  return lead >= 0xf0 && lead <= 0xf4 ? 4 : 0;
}

std::expected<std::size_t, WindowedLineEditError> countClusters(std::string_view bytes, bool singleLine) {
  std::size_t offset{};
  std::size_t clusters{};
  utf8proc_int32_t previous{};
  utf8proc_int32_t state{};
  bool hasPrevious{};

  while (offset < bytes.size()) {
    utf8proc_int32_t cp{};
    const auto length = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t *>(bytes.data() + offset),
                                         static_cast<utf8proc_ssize_t>(bytes.size() - offset), &cp);

    if (length <= 0) {
      return std::unexpected(textFailure(TextErrorKind::INVALID_UTF8, offset));
    }

    if (singleLine && (cp == '\r' || cp == '\n' || cp == 0x85 || cp == 0x2028 || cp == 0x2029)) {
      return std::unexpected(windowedDocumentError({TextDocumentError::INVALID_ARGUMENT, {}, {}, offset}));
    }

    if (!hasPrevious || utf8proc_grapheme_break_stateful(previous, cp, &state)) {
      ++clusters;
    }

    previous = cp;
    hasPrevious = true;
    offset += static_cast<std::size_t>(length);
  }

  return clusters;
}

bool writeCommand(WindowedLineEditCommand kind) noexcept {
  return kind == WindowedLineEditCommand::INSERT || kind == WindowedLineEditCommand::ERASE_BACKWARD ||
         kind == WindowedLineEditCommand::ERASE_FORWARD || kind == WindowedLineEditCommand::CUT ||
         kind == WindowedLineEditCommand::UNDO || kind == WindowedLineEditCommand::REDO;
}

bool historyCommand(WindowedLineEditCommand kind) noexcept {
  return kind == WindowedLineEditCommand::UNDO || kind == WindowedLineEditCommand::REDO;
}
} // namespace

WindowedLineEditError windowedSourceError(SourceError code) noexcept {
  WindowedLineEditError error;

  error.source = code;

  return error;
}

WindowedLineEditError windowedDocumentError(EditableDocumentError failure) noexcept {
  WindowedLineEditError error;

  error.document = failure;

  return error;
}

std::expected<std::size_t, SourceError> windowedEditorFrameBytes(std::size_t rawBytes, std::size_t clusters) noexcept {
  // libstdc++ doubles vector capacity; MSVC grows it by 1.5. During
  // growth old and new storage coexist, requiring up to three requested payloads.
  constexpr std::size_t VECTOR_CAPACITY_FACTOR = 3;
  constexpr auto MAX = std::numeric_limits<std::size_t>::max();

  if (rawBytes > (MAX - ALLOCATION_ALLOWANCE) / 2) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  const auto base = ALLOCATION_ALLOWANCE + 2 * rawBytes;

  if (clusters > (MAX - base) / (VECTOR_CAPACITY_FACTOR * sizeof(Grapheme))) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  return base + VECTOR_CAPACITY_FACTOR * clusters * sizeof(Grapheme);
}

bool validWindowedEditorOptions(const WindowedLineEditOptions &options) noexcept {
  const auto max = static_cast<std::size_t>(PTRDIFF_MAX);

  return options.maxWindowBytes > 0 && options.maxWindowBytes <= max && options.maxPendingCommands > 0 &&
         options.maxPendingCommands <= max / sizeof(std::shared_ptr<WindowedEditorCommand>) &&
         options.maxPendingBytes > 0 && options.maxPendingBytes <= max && options.maxClipboardBytes > 0 &&
         options.maxClipboardBytes <= max && options.maxRememberedModels > 0 && options.maxRememberedModels <= max &&
         options.proof.maxStepBytes > 0 && options.proof.maxClusterBytes > 0;
}

void WindowedEditorWorker::start(std::shared_ptr<WindowedEditorCommand> input, std::int32_t viewport) {
  command = std::move(input);
  viewportWidth = std::max(1, viewport);
  prepared = {};
  resolution.reset();
  refreshObservation.reset();
  restoreVersion.reset();
  after = {};
  commandStep = 0;
  raw.reset();
  rawCredit = {};
  rawSize = 0;
  clipboardBytes.reset();
  clipboardCredit = {};
  clipboardSize = 0;
  clipboardDone = 0;
  clipboardScalar = {};
  clipboardScalarSize = 0;
  clipboardScalarLength = 0;
  clipboardScalarOrigin = 0;
  clipboardReady = false;
  clipboardFailure.reset();
  clipboardAcknowledgement.store(0, std::memory_order_relaxed);
  retries = 0;
  terminal = false;
  phase = Phase::START;
  result = {command->sequence, command->kind, WindowedLineEditOutcome::APPLIED, {}, {}};
}

void WindowedEditorWorker::fail(WindowedLineEditError error) noexcept {
  result.error = error;
  result.receipt = command ? command->receipt : std::nullopt;
  result.outcome = result.receipt ? WindowedLineEditOutcome::APPLIED : WindowedLineEditOutcome::REFUSED;

  if (!result.receipt && error.source == SourceError::CANCELLED) {
    result.outcome = WindowedLineEditOutcome::CANCELLED;
  }

  prepared = {};
  resolution.reset();
  refreshObservation.reset();
  restoreVersion.reset();
  after = {};
  commandStep = 0;
  raw.reset();
  rawCredit = {};
  clipboardReady = false;
  clipboardScalar = {};
  clipboardScalarSize = 0;
  clipboardScalarLength = 0;
  clipboardScalarOrigin = 0;
  terminal = true;
  chainFailed = true;
  phase = Phase::FINISHED;
}

std::optional<std::uint64_t> WindowedEditorWorker::resolve(std::uint64_t offset, PositionAffinity affinity,
                                                           std::stop_token stop,
                                                           std::optional<EditableDocumentVersion> originVersion) {
  const auto targetVersion = refreshObservation ? refreshObservation->version : observation.version;

  if (!resolution) {
    if (resolveSequence == MAX_OFFSET) {
      fail(windowedSourceError(SourceError::IDENTITY_EXHAUSTED));

      return {};
    }

    const auto origin = originVersion.value_or(restoreVersion.value_or(observation.version));
    auto bookmark = ModelBookmark::create(origin.resource, {PositionKind::TEXT, {}, offset, origin.revision, affinity});

    if (!bookmark) {
      fail(windowedSourceError(bookmark.error()));

      return {};
    }

    resolution.emplace(PositionRequest{session, targetVersion.revision, ++resolveSequence, std::move(*bookmark)});
  }

  auto reply = model->resolve(*resolution, stop);

  if (!reply) {
    fail(windowedSourceError(reply.error()));

    return {};
  }

  if (resolution->revision != targetVersion.revision || !positionReplyMatches(*resolution, *reply)) {
    fail(windowedSourceError(SourceError::INVALID_REPLY));

    return {};
  }

  if (reply->state == PositionResolution::PENDING) {
    return {};
  }

  if (reply->state != PositionResolution::EXACT && reply->state != PositionResolution::NEAREST) {
    fail(windowedSourceError(reply->state == PositionResolution::UNSUPPORTED ? SourceError::UNSUPPORTED
                                                                             : SourceError::INVALID_CURSOR));

    return {};
  }

  if (reply->position.revision != targetVersion.revision) {
    fail(windowedSourceError(SourceError::INVALID_REPLY));

    return {};
  }

  const auto target = reply->position.offset;

  resolvedState = reply->state;
  resolution.reset();

  return target;
}

void WindowedEditorWorker::finishCommand() noexcept {
  result.receipt = command->receipt;
  result.outcome =
    command->kind == WindowedLineEditCommand::COPY ? WindowedLineEditOutcome::COPIED : WindowedLineEditOutcome::APPLIED;
  phase = Phase::PROJECT_START;
}

void WindowedEditorWorker::beginEdit(std::stop_token stop) {
  auto kind = command->kind == WindowedLineEditCommand::INSERT           ? command->historyKind
              : command->kind == WindowedLineEditCommand::ERASE_BACKWARD ? TextHistoryKind::BACKSPACE
              : command->kind == WindowedLineEditCommand::ERASE_FORWARD  ? TextHistoryKind::FORWARD_DELETE
                                                                         : TextHistoryKind::CUT;
  const std::array changes{EditableTextReplacement{editFirst, editLast, command->text()}};
  auto started =
    model->beginEditWithSelection(observation.version, changes, selection, after, kind, options.proof, stop);

  if (!started) {
    fail(windowedDocumentError(started.error()));

    return;
  }

  prepared = std::move(*started);
  phase = Phase::PREPARE;
}

void WindowedEditorWorker::startCommand(std::stop_token stop) {
  const auto kind = command->kind;

  auto current = model->observe(stop);

  if (!current) {
    fail(windowedDocumentError({TextDocumentError::INVALID_ARGUMENT, current.error(), {}, 0}));

    return;
  }

  if (current->sourceFailure) {
    fail(windowedDocumentError({TextDocumentError::INVALID_ARGUMENT, current->sourceFailure, {}, 0}));

    return;
  }

  if (!initialized) {
    selection = current->selection;
    observation = *current;
    initialized = true;
  } else if (current->version != observation.version) {
    if (kind != WindowedLineEditCommand::REFRESH) {
      fail(windowedDocumentError({TextDocumentError::STALE, {}, {}, 0}));

      return;
    }

    // Keep the published endpoints and their version coherent until both
    // remaps succeed. Only resolver requests use this staged target.
    restoreVersion = observation.version;
    refreshObservation = *current;
  } else {
    observation = *current;
  }

  if (chainFailed && kind != WindowedLineEditCommand::REFRESH) {
    fail(windowedDocumentError({TextDocumentError::STALE, {}, {}, 0}));

    return;
  }

  if (kind == WindowedLineEditCommand::REFRESH && !restoreVersion) {
    chainFailed = false;
    finishCommand();

    return;
  }

  if (options.readOnly && writeCommand(kind)) {
    fail(windowedSourceError(SourceError::WOULD_BLOCK));

    return;
  }

  editFirst = std::min(selection.cursor, selection.anchor);
  editLast = std::max(selection.cursor, selection.anchor);
  after = {editFirst, editFirst};
  phase = Phase::COMMAND;
}

bool WindowedEditorWorker::tryRestartPreparation(std::stop_token stop) {
  if (historyCommand(command->kind) || retries >= options.maxPreparationRetries) {
    return false;
  }

  auto current = model->observe(stop);

  if (!current || current->sourceFailure || current->version != observation.version) {
    return false;
  }

  ++retries;
  prepared = {};
  beginEdit(stop);

  return true;
}

void WindowedEditorWorker::advancePreparedEdit(std::stop_token stop) {
  auto advanced = model->advanceEdit(prepared, stop);

  if (!advanced && advanced.error().code == TextDocumentError::STALE && !command->receipt &&
      tryRestartPreparation(stop)) {
    return;
  }

  if (!advanced) {
    fail(windowedDocumentError(advanced.error()));

    return;
  }

  if (advanced->state != EditableDocumentPreparationState::READY) {
    return;
  }

  auto accepted = model->commitEdit(std::move(prepared), stop);

  if (!accepted) {
    if (accepted.error().code == TextDocumentError::STALE && tryRestartPreparation(stop)) {
      return;
    }

    fail(windowedDocumentError(accepted.error()));

    return;
  }

  // This scalar durable slot is written before observation, projection,
  // allocation, delivery, or another cancellation check can fail.
  command->receipt = *accepted;
  observation.version = accepted->version;
  observation.contentState = accepted->contentState;
  selection = accepted->selection;
  observation.selection = selection;
  finishCommand();

  return;
}

void WindowedEditorWorker::acceptClipboard(std::stop_token stop) {
  const auto kind = command->kind;

  const auto acknowledgement = clipboardAcknowledgement.load(std::memory_order_acquire);

  if (!acknowledgement) {
    return;
  }

  clipboardReady = false;

  if (acknowledgement < 0) {
    WindowedLineEditError error;

    error.tree = clipboardFailure.value_or(TreeError::INVALID_ARGUMENT);
    fail(error);

    return;
  }

  if (kind == WindowedLineEditCommand::COPY) {
    finishCommand();
  } else {
    beginEdit(stop);
  }

  return;
}

void WindowedEditorWorker::readClipboard(std::stop_token stop) {
  const auto remaining = clipboardSize - clipboardDone;
  const auto amount = std::min(remaining, options.proof.maxStepBytes);
  auto destination = std::as_writable_bytes(std::span(clipboardBytes.get() + clipboardDone, amount));
  auto read = model->read({observation.version.revision, editFirst + clipboardDone}, destination, stop);

  if (!read) {
    fail(windowedDocumentError({TextDocumentError::INVALID_ARGUMENT, read.error(), {}, editFirst + clipboardDone}));

    return;
  }

  if (!read->bytesRead || read->bytesRead > amount) {
    fail(windowedSourceError(SourceError::NO_PROGRESS));

    return;
  }

  // Clipboard services require UTF-8 even when endpoint proofs and the
  // visible window intentionally leave a selected interior unexamined.
  for (std::size_t index = 0; index < read->bytesRead; ++index) {
    if (stop.stop_requested()) {
      fail(windowedSourceError(SourceError::CANCELLED));

      return;
    }

    const auto byte = static_cast<unsigned char>(clipboardBytes[clipboardDone + index]);

    if (!clipboardScalarSize) {
      clipboardScalarOrigin = editFirst + clipboardDone + index;
      clipboardScalarLength = utf8ScalarLength(byte);
    }

    if (!clipboardScalarLength || (clipboardScalarSize && (byte < 0x80 || byte > 0xbf))) {
      fail(textFailure(TextErrorKind::INVALID_UTF8, clipboardScalarOrigin));

      return;
    }

    clipboardScalar[clipboardScalarSize++] = byte;

    if (clipboardScalarSize == clipboardScalarLength) {
      utf8proc_int32_t scalar{};
      const auto length =
        utf8proc_iterate(clipboardScalar.data(), static_cast<utf8proc_ssize_t>(clipboardScalarSize), &scalar);

      if (length < 0) {
        fail(textFailure(TextErrorKind::INVALID_UTF8, clipboardScalarOrigin));

        return;
      }

      clipboardScalarSize = 0;
    }
  }

  clipboardDone += read->bytesRead;

  if (clipboardDone == clipboardSize) {
    if (clipboardScalarSize) {
      fail(textFailure(TextErrorKind::INVALID_UTF8, clipboardScalarOrigin));

      return;
    }

    clipboardReady = true;
    phase = Phase::CLIPBOARD_WAIT;
  }

  return;
}

void WindowedEditorWorker::executeCommand(std::stop_token stop) {
  const auto kind = command->kind;

  if (kind == WindowedLineEditCommand::REFRESH) {
    if (!commandStep) {
      auto cursor = resolve(selection.cursor, PositionAffinity::FORWARD, stop);

      if (!cursor) {
        return;
      }

      after.cursor = *cursor;
      ++commandStep;
    }

    auto anchor = resolve(selection.anchor, PositionAffinity::FORWARD, stop);

    if (!anchor) {
      return;
    }

    // Both endpoints now belong to the same staged target. No fallible work
    // separates publishing this pair from completing the refresh command.
    observation = *refreshObservation;
    selection = {after.cursor, *anchor};
    observation.selection = selection;
    refreshObservation.reset();
    restoreVersion.reset();
    chainFailed = false;
    finishCommand();

    return;
  }

  if (kind == WindowedLineEditCommand::INSERT) {
    auto valid = countClusters(command->text(), true);

    if (!valid) {
      fail(valid.error());

      return;
    }

    if (command->size > MAX_OFFSET - editFirst) {
      fail(windowedSourceError(SourceError::POSITION_EXHAUSTED));

      return;
    }

    after = {editFirst + command->size, editFirst + command->size};
    beginEdit(stop);

    return;
  }

  if (historyCommand(kind)) {
    auto started = kind == WindowedLineEditCommand::UNDO ? model->beginUndo(observation.version, options.proof, stop)
                                                         : model->beginRedo(observation.version, options.proof, stop);

    if (!started) {
      if (started.error().code == TextDocumentError::EMPTY) {
        finishCommand();
      } else {
        fail(windowedDocumentError(started.error()));
      }

      return;
    }

    prepared = std::move(*started);
    phase = Phase::PREPARE;

    return;
  }

  if (kind == WindowedLineEditCommand::COPY || kind == WindowedLineEditCommand::CUT) {
    const auto amount = editLast - editFirst;

    if (amount > options.maxClipboardBytes) {
      fail(windowedSourceError(SourceError::PAGE_TOO_LARGE));

      return;
    }

    auto reservation = model->budget()->reserve({static_cast<std::size_t>(amount) + ALLOCATION_ALLOWANCE, 0, 0, 0});

    if (!reservation) {
      fail(windowedSourceError(reservation.error()));

      return;
    }

    clipboardCredit = std::move(*reservation);
    clipboardSize = static_cast<std::size_t>(amount);
    clipboardBytes = std::make_unique<char[]>(std::max<std::size_t>(1, clipboardSize));
    phase = clipboardSize ? Phase::CLIPBOARD_READ : Phase::CLIPBOARD_WAIT;
    clipboardReady = !clipboardSize;

    return;
  }

  if (kind == WindowedLineEditCommand::ERASE_BACKWARD || kind == WindowedLineEditCommand::ERASE_FORWARD) {
    if (editFirst == editLast) {
      const bool backward = kind == WindowedLineEditCommand::ERASE_BACKWARD;

      if ((backward && !editFirst) || (!backward && observation.byteExtent == editLast)) {
        finishCommand();

        return;
      }

      if (!backward && editLast == MAX_OFFSET) {
        fail(windowedSourceError(SourceError::POSITION_EXHAUSTED));

        return;
      }

      auto target = resolve(backward ? editFirst - 1 : editLast + 1,
                            backward ? PositionAffinity::BACKWARD : PositionAffinity::FORWARD, stop);

      if (!target) {
        return;
      }

      if (backward) {
        editFirst = *target;
      } else {
        editLast = *target;
      }

      after = {editFirst, editFirst};
    }

    beginEdit(stop);

    return;
  }

  if (kind == WindowedLineEditCommand::SELECT) {
    if (command->version != observation.version) {
      fail(windowedDocumentError({TextDocumentError::STALE, {}, {}, 0}));

      return;
    }

    if (!commandStep) {
      auto target = resolve(command->selection.cursor, PositionAffinity::FORWARD, stop);

      if (!target) {
        return;
      }

      if (*target != command->selection.cursor) {
        fail(textFailure(TextErrorKind::NOT_BOUNDARY, command->selection.cursor));

        return;
      }

      ++commandStep;
    }

    auto target = resolve(command->selection.anchor, PositionAffinity::FORWARD, stop);

    if (!target) {
      return;
    }

    if (*target != command->selection.anchor) {
      fail(textFailure(TextErrorKind::NOT_BOUNDARY, command->selection.anchor));

      return;
    }

    selection = command->selection;
  } else {
    std::uint64_t target = selection.cursor;

    if (kind == WindowedLineEditCommand::HOME) {
      target = 0;
    } else if (kind == WindowedLineEditCommand::END || kind == WindowedLineEditCommand::SELECT_ALL) {
      if (!observation.byteExtent) {
        auto extent = model->discoverExtent(stop);

        if (!extent || !extent->byteExtent) {
          fail(extent ? windowedSourceError(SourceError::UNSUPPORTED)
                      : windowedDocumentError({TextDocumentError::INVALID_ARGUMENT, extent.error(), {}, 0}));

          return;
        }

        observation.byteExtent = extent->byteExtent;
      }

      auto edge = resolve(*observation.byteExtent, PositionAffinity::BACKWARD, stop);

      if (!edge) {
        return;
      }

      target = *edge;
    } else if (!command->extend && selection.cursor != selection.anchor) {
      target = kind == WindowedLineEditCommand::LEFT ? editFirst : editLast;
    } else {
      const bool backward = kind == WindowedLineEditCommand::LEFT;

      if ((!backward && observation.byteExtent != selection.cursor) || (backward && selection.cursor)) {
        if (!backward && selection.cursor == MAX_OFFSET) {
          fail(windowedSourceError(SourceError::POSITION_EXHAUSTED));

          return;
        }

        auto edge = resolve(backward ? selection.cursor - 1 : selection.cursor + 1,
                            backward ? PositionAffinity::BACKWARD : PositionAffinity::FORWARD, stop);

        if (!edge) {
          return;
        }

        target = *edge;
      }
    }

    selection.cursor = target;

    if (kind == WindowedLineEditCommand::SELECT_ALL) {
      selection.anchor = 0;
    } else if (!command->extend) {
      selection.anchor = target;
    }
  }

  model->stopGrouping();
  finishCommand();
}

void WindowedEditorWorker::advanceCommand(std::stop_token stop) {
  if (phase == Phase::START) {
    startCommand(stop);
  }

  if (phase == Phase::PREPARE) {
    advancePreparedEdit(stop);

    return;
  }

  if (phase == Phase::CLIPBOARD_WAIT) {
    acceptClipboard(stop);

    return;
  }

  if (phase == Phase::CLIPBOARD_READ) {
    readClipboard(stop);

    return;
  }

  if (phase == Phase::COMMAND) {
    executeCommand(stop);
  }
}

void WindowedEditorWorker::advanceProjection(std::stop_token stop) {
  if (phase == Phase::PROJECT_START) {
    auto current = model->observe(stop);

    if (!current || current->sourceFailure) {
      fail(current ? windowedDocumentError({TextDocumentError::INVALID_ARGUMENT, current->sourceFailure, {}, 0})
                   : windowedDocumentError({TextDocumentError::INVALID_ARGUMENT, current.error(), {}, 0}));

      return;
    }

    if (current->version != observation.version) {
      fail(windowedDocumentError({TextDocumentError::STALE, {}, {}, 0}));

      return;
    }

    observation = *current;

    if (!preferredFirst) {
      // A caret-derived offset is already in this version. Only a remembered
      // viewport carries an older origin across projection attempts.
      viewportVersion.reset();
    }

    rawGoal = std::min(options.maxWindowBytes,
                       std::max<std::size_t>(16, static_cast<std::size_t>(viewportWidth) * CONTEXT_BYTES_PER_CELL * 2));
    rawFirst = preferredFirst.value_or(selection.cursor > rawGoal / 2 ? selection.cursor - rawGoal / 2 : 0);
    phase = Phase::PROJECT_LEFT;
  }

  if (phase == Phase::PROJECT_LEFT) {
    auto first = resolve(rawFirst, PositionAffinity::BACKWARD, stop, viewportVersion);

    if (!first) {
      return;
    }

    rawFirst = *first;
    viewportVersion = observation.version;

    if (preferredFirst) {
      preferredFirst = rawFirst;
    }

    if (resolvedState == PositionResolution::NEAREST) {
      preferredResidual = 0;
    }

    rawGoal = static_cast<std::size_t>(std::min<std::uint64_t>(rawGoal, MAX_OFFSET - rawFirst));

    if (observation.byteExtent) {
      rawGoal = static_cast<std::size_t>(std::min<std::uint64_t>(rawGoal, *observation.byteExtent - rawFirst));
    }

    auto reserved = model->budget()->reserve({rawGoal + ALLOCATION_ALLOWANCE, 0, 0, 0});

    if (!reserved) {
      fail(windowedSourceError(reserved.error()));

      return;
    }

    rawCredit = std::move(*reserved);
    raw = std::make_unique<std::byte[]>(std::max<std::size_t>(1, rawGoal));
    rawSize = 0;
    phase = rawGoal ? Phase::PROJECT_READ : Phase::PROJECT_RIGHT;

    return;
  }

  if (phase == Phase::PROJECT_READ) {
    const auto amount = std::min(rawGoal - rawSize, options.proof.maxStepBytes);
    auto read =
      model->read({observation.version.revision, rawFirst + rawSize}, std::span(raw.get() + rawSize, amount), stop);

    if (!read) {
      fail(windowedDocumentError({TextDocumentError::INVALID_ARGUMENT, read.error(), {}, rawFirst + rawSize}));

      return;
    }

    if (read->bytesRead > amount || (!read->bytesRead && !read->finalEnd)) {
      fail(windowedSourceError(SourceError::NO_PROGRESS));

      return;
    }

    rawSize += read->bytesRead;

    if (read->finalEnd) {
      observation.byteExtent = rawFirst + rawSize;
    }

    if (read->finalEnd || rawSize == rawGoal) {
      phase = Phase::PROJECT_RIGHT;
    }

    return;
  }

  if (phase == Phase::PROJECT_RIGHT) {
    auto last = resolve(rawFirst + rawSize, PositionAffinity::BACKWARD, stop);

    if (!last) {
      return;
    }

    rawLast = *last;

    if ((selection.cursor > rawLast || (rawSize && rawLast == rawFirst)) && rawGoal < options.maxWindowBytes) {
      rawGoal =
        std::min(options.maxWindowBytes, rawGoal > options.maxWindowBytes / 2 ? options.maxWindowBytes : 2 * rawGoal);
      raw.reset();
      rawCredit = {};
      phase = Phase::PROJECT_LEFT;

      return;
    }

    if (preferredFirst && (selection.cursor < rawFirst || selection.cursor > rawLast)) {
      // A large intervening insertion can separate the mapped viewport from its
      // caret. Preserve the caret rather than requiring both in one bounded window.
      preferredFirst.reset();
      viewportVersion.reset();
      preferredResidual = 0;
      raw.reset();
      rawCredit = {};
      phase = Phase::PROJECT_START;

      return;
    }

    if (rawLast < rawFirst || rawLast > rawFirst + rawSize || selection.cursor < rawFirst ||
        selection.cursor > rawLast || (rawSize && rawLast == rawFirst)) {
      fail(windowedSourceError(SourceError::PAGE_TOO_LARGE));

      return;
    }

    rawSize = static_cast<std::size_t>(rawLast - rawFirst);
    phase = Phase::PROJECT_TEXT;
  }

  if (phase == Phase::PROJECT_TEXT) {
    const std::string_view bytes(reinterpret_cast<const char *>(raw.get()), rawSize);
    auto clusters = countClusters(bytes, false);

    if (!clusters) {
      fail(clusters.error());

      return;
    }

    auto amount = windowedEditorFrameBytes(rawSize, *clusters);

    if (!amount) {
      fail(windowedSourceError(amount.error()));

      return;
    }

    auto reserved = model->budget()->reserve({*amount, 0, 0, 0});

    if (!reserved) {
      fail(windowedSourceError(reserved.error()));

      return;
    }

    auto next = std::make_shared<WindowedEditorFrame>();

    next->credit = std::move(*reserved);
    auto text = GraphemeText::from(
      bytes, width, {rawSize, options.proof.maxClusterBytes, rawSize, static_cast<std::size_t>(INT32_MAX)});

    if (!text) {
      fail(textFailure(text.error().kind, rawFirst + text.error().byte_offset));

      return;
    }

    next->text.emplace(std::move(*text));
    next->version = observation.version;
    next->selection = selection;
    next->first = rawFirst;
    next->last = rawLast;
    next->initialScroll = preferredResidual;
    preferredFirst.reset();
    viewportVersion.reset();
    preferredResidual = 0;
    frame = std::move(next);
    raw.reset();
    rawCredit = {};
    terminal = true;
    phase = Phase::FINISHED;
  }
}

void WindowedEditorWorker::turn(std::stop_token stop) noexcept {
  try {
    if ((stop.stop_requested() || closed.load(std::memory_order_acquire)) && !command->receipt) {
      fail(windowedSourceError(SourceError::CANCELLED));
    } else if (phase == Phase::PROJECT_START || phase == Phase::PROJECT_LEFT || phase == Phase::PROJECT_READ ||
               phase == Phase::PROJECT_RIGHT || phase == Phase::PROJECT_TEXT) {
      advanceProjection(stop);
    } else if (phase != Phase::FINISHED) {
      advanceCommand(stop);
    }
  } catch (const std::bad_alloc &) {
    fail(windowedSourceError(SourceError::NO_MEMORY));
  } catch (...) {
    fail(windowedSourceError(SourceError::CALLBACK_FAILED));
  }

  ready.store(true, std::memory_order_release);
}
} // namespace portals::detail
