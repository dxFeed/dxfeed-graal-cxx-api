// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/background.hpp>
#include <portals/ui_windowed_line_edit.hpp>

#include <array>
#include <atomic>
#include <limits>

namespace portals::detail {
inline constexpr std::size_t WINDOWED_EDITOR_METADATA_BYTES = 16 * 1024;

struct WindowedEditorFrame {
  SourceCredit credit;
  std::optional<GraphemeText> text;
  EditableDocumentVersion version;
  EditableDocumentSelection selection;
  std::uint64_t first{};
  std::uint64_t last{};
  std::int32_t initialScroll{};
};

struct WindowedEditorCommand {
  SourceCredit credit;
  std::unique_ptr<char[]> bytes;
  std::size_t size{};
  std::uint64_t sequence{};
  WindowedLineEditCommand kind{WindowedLineEditCommand::REFRESH};
  bool extend{};
  TextHistoryKind historyKind{TextHistoryKind::TYPING};
  EditableDocumentVersion version;
  EditableDocumentSelection selection;
  std::optional<EditableDocumentReceipt> receipt;

  std::string_view text() const noexcept {
    return {bytes.get(), size};
  }
};

struct WindowedEditorWorker {
  enum class Phase {
    START,
    COMMAND,
    PREPARE,
    CLIPBOARD_READ,
    CLIPBOARD_WAIT,
    PROJECT_START,
    PROJECT_LEFT,
    PROJECT_READ,
    PROJECT_RIGHT,
    PROJECT_TEXT,
    FINISHED
  };

  // UI and worker transfer exclusive mutable access through ready. No UI object
  // or callback is retained here; accepted receipts live in the owning command.
  SourceCredit credit;
  std::shared_ptr<EditableDocument> model;
  WindowedLineEditOptions options;
  WidthPolicy width;
  SourceStamp session;
  EditableDocumentObservation observation;
  std::optional<EditableDocumentObservation> refreshObservation;
  EditableDocumentSelection selection;
  std::shared_ptr<WindowedEditorCommand> command;
  PreparedDocumentEdit prepared;
  std::optional<PositionRequest> resolution;
  std::optional<EditableDocumentVersion> restoreVersion;
  std::optional<EditableDocumentVersion> viewportVersion;
  std::optional<std::uint64_t> preferredFirst;
  std::int32_t preferredResidual{};
  PositionResolution resolvedState{PositionResolution::PENDING};
  SourceCredit rawCredit;
  std::unique_ptr<std::byte[]> raw;
  std::size_t rawSize{};
  std::size_t rawGoal{};
  std::uint64_t rawFirst{};
  std::uint64_t rawLast{};
  std::uint64_t resolveSequence{};
  std::uint64_t editFirst{};
  std::uint64_t editLast{};
  EditableDocumentSelection after;
  std::size_t retries{};
  std::size_t commandStep{};
  Phase phase{Phase::START};
  bool initialized{};
  bool terminal{};
  bool chainFailed{};
  bool clipboardReady{};
  SourceCredit clipboardCredit;
  std::unique_ptr<char[]> clipboardBytes;
  std::size_t clipboardSize{};
  std::size_t clipboardDone{};
  std::array<unsigned char, 4> clipboardScalar{};
  std::size_t clipboardScalarSize{};
  std::size_t clipboardScalarLength{};
  std::uint64_t clipboardScalarOrigin{};
  std::optional<TreeError> clipboardFailure;
  std::atomic<int> clipboardAcknowledgement{}; // 0 pending, 1 accepted, -1 refused.
  std::shared_ptr<const WindowedEditorFrame> frame;
  WindowedLineEditResult result;
  std::atomic<bool> ready{};
  std::atomic<bool> closed{};
  std::int32_t viewportWidth{1};

  WindowedEditorWorker(SourceCredit retained, std::shared_ptr<EditableDocument> document,
                       WindowedLineEditOptions bounds, WidthPolicy policy, SourceStamp delivery)
      : credit(std::move(retained)), model(std::move(document)), options(bounds), width(policy), session(delivery) {
  }

  void turn(std::stop_token stop) noexcept;
  void fail(WindowedLineEditError error) noexcept;
  void start(std::shared_ptr<WindowedEditorCommand> input, std::int32_t viewport);
  std::optional<std::uint64_t> resolve(std::uint64_t offset, PositionAffinity affinity, std::stop_token stop,
                                       std::optional<EditableDocumentVersion> origin = {});
  void beginEdit(std::stop_token stop);
  void startCommand(std::stop_token stop);
  bool tryRestartPreparation(std::stop_token stop);
  void advancePreparedEdit(std::stop_token stop);
  void readClipboard(std::stop_token stop);
  void acceptClipboard(std::stop_token stop);
  void executeCommand(std::stop_token stop);
  void advanceCommand(std::stop_token stop);
  void advanceProjection(std::stop_token stop);
  void finishCommand() noexcept;
};

class WindowedEditorActivity;

struct WindowedLineEditState {
  WindowedLineEditOptions options;
  WidthPolicy width;
  CellRect bounds;
  bool focused{};
  bool enabled{true};
  std::int32_t scroll{};
  WindowedLineEditStatus status;
  std::shared_ptr<const WindowedEditorFrame> frame;
  std::weak_ptr<WindowedEditorActivity> activity;
  std::shared_ptr<WindowedEditorActivity> activityOwner;
};

struct WindowedLineEditAccess {
  static std::shared_ptr<WindowedLineEditState> shared(const WindowedLineEdit &widget) noexcept {
    return widget.editor_;
  }

  static std::shared_ptr<WindowedLineEditState> shared(WindowedLineEdit &widget) noexcept {
    return widget.editor_;
  }
};

std::expected<std::size_t, SourceError> windowedEditorFrameBytes(std::size_t rawBytes, std::size_t clusters) noexcept;
bool validWindowedEditorOptions(const WindowedLineEditOptions &options) noexcept;
WindowedLineEditError windowedSourceError(SourceError code) noexcept;
WindowedLineEditError windowedDocumentError(EditableDocumentError error) noexcept;
} // namespace portals::detail
