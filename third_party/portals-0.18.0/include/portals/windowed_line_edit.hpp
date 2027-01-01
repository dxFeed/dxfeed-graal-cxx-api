// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/editable_document.hpp>
#include <portals/line_edit.hpp>

namespace portals {
class ManagedScene;
struct ManagedError;

namespace detail {
struct WindowedLineEditState;
struct WindowedLineEditAccess;
} // namespace detail

/** @brief Semantic command in one source-backed editor's serial input sequence. */
enum class WindowedLineEditCommand {
  INSERT,         ///< Replace the current selection with owning admitted input.
  ERASE_BACKWARD, ///< Delete the selection or previous complete grapheme.
  ERASE_FORWARD,  ///< Delete the selection or following complete grapheme.
  LEFT,           ///< Move one grapheme backward, optionally extending selection.
  RIGHT,          ///< Move one grapheme forward, optionally extending selection.
  HOME,           ///< Move to byte zero, optionally extending selection.
  END,            ///< Discover and prove the true end before moving there.
  SELECT_ALL,     ///< Select the proven extent without retaining all its bytes.
  SELECT,         ///< Adopt an explicit version-qualified selection.
  UNDO,           ///< Traverse the existing model journal once.
  REDO,           ///< Traverse the existing model journal once.
  COPY,           ///< Extract a bounded selection before the UI clipboard handshake.
  CUT,            ///< Delete only after the UI clipboard accepts the complete selection.
  REFRESH         ///< Observe the model without changing its bytes or history.
};

/** @brief Terminal result of one command, distinct from its admission. */
enum class WindowedLineEditOutcome {
  APPLIED,  ///< The command completed; an optional receipt records its accepted model mutation.
  COPIED,   ///< The UI clipboard accepted the complete selection.
  REFUSED,  ///< No mutation by this command was accepted; inspect the exact failure.
  CANCELLED ///< This uncommitted command was cancelled; accepted receipts are never rewritten.
};

/** @brief Owning failure branches; unused branches remain absent. */
struct WindowedLineEditError {
  std::optional<EditableDocumentError> document; ///< Exact model, source or Unicode failure.
  std::optional<SourceError> source;             ///< Window, queue or lifecycle admission failure.
  std::optional<TreeError> tree;                 ///< UI clipboard, callback or context failure.
  std::optional<BackgroundError> background;     ///< Existing executor admission failure.
};

/** @brief Owning scalar command outcome; it never retains model pages or UI objects. */
struct WindowedLineEditResult {
  std::uint64_t sequence{}; ///< Positive per-binding input sequence; zero denotes initial preparation.
  WindowedLineEditCommand command{WindowedLineEditCommand::REFRESH}; ///< Original semantic intent.
  WindowedLineEditOutcome outcome{WindowedLineEditOutcome::APPLIED}; ///< Terminal outcome.
  std::optional<EditableDocumentReceipt> receipt; ///< Accepted publication, preserved even if later display fails.
  std::optional<WindowedLineEditError> error;     ///< Exact refusal or post-acceptance presentation failure.
};

/** @brief Bounded retained work; no field limits document or logical line length. */
struct WindowedLineEditOptions {
  std::size_t maxWindowBytes{64 * 1024};      ///< Maximum raw source bytes in one retained display window.
  std::size_t maxPendingCommands{64};         ///< Positive count bound, including the active command.
  std::size_t maxPendingBytes{64 * 1024};     ///< Aggregate admitted owning input bytes.
  std::size_t maxClipboardBytes{1024 * 1024}; ///< Complete clipboard payload admission cap; selection is unlimited.
  std::size_t maxRememberedModels{8};         ///< Positive bounded cache of model-qualified reading positions.
  std::size_t maxPreparationRetries{2};       ///< Additional EDIT preparations after unchanged-byte STALE only.
  EditableTextProofOptions
    proof{};            ///< Model edit proof bounds; resolver navigation uses EditableDocumentOptions::maxReadBytes.
  ControlStyle style{}; ///< Normal, focused and disabled appearances beneath themes.
  CellStyle selection{{}, {}, true, true};     ///< Selected complete grapheme appearance.
  CellStyle cursor{{}, {}, true, false, true}; ///< Software caret appearance.
  bool readOnly{};                             ///< Disable new writes while retaining navigation and copying.
};

/** @brief UI snapshot; observing it never calls the source or takes the model gate. */
struct WindowedLineEditStatus {
  EditableDocumentVersion version;              ///< Last accepted or observed exact local model version.
  EditableDocumentSelection selection;          ///< This view's own uint64 UTF-8 byte endpoints.
  std::optional<std::uint64_t> byteExtent;      ///< Proven model extent, absent while unknown.
  std::uint64_t visibleFirst{};                 ///< First proven source edge in the displayed window.
  std::uint64_t visibleLast{};                  ///< Exclusive proven source edge in the displayed window.
  std::size_t pendingCommands{};                ///< Admitted commands not yet consumed by UI.
  std::size_t pendingBytes{};                   ///< Their retained owning input bytes.
  bool preparing{true};                         ///< A bounded worker operation or projection remains pending.
  bool canUndo{};                               ///< Last observed model journal availability.
  bool canRedo{};                               ///< Last observed model journal availability.
  bool dirty{};                                 ///< Last observed content differs from its logical savepoint.
  std::optional<WindowedLineEditResult> result; ///< Last terminal outcome, including an accepted receipt.
};

/** @brief Retained single-line editor for a worker-owned EditableDocument.
 * Construct with ui::windowedLineEdit. Unlike finite LineEdit, this widget never exposes a whole-string buffer.
 * Paint consumes only immutable owning windows. Model I/O, exact navigation and edits run on scene workers.
 */
class WindowedLineEdit : public SizedWidget {
public:
  /** @param options Retained window, command and clipboard bounds plus appearances.
   * @param width Immutable terminal width policy. @param policy Existing layout constraints.
   * @throws std::bad_alloc If cold state construction fails before mounting.
   */
  explicit WindowedLineEdit(WindowedLineEditOptions options = {}, WidthPolicy width = {},
                            SizePolicy policy = DEFAULT_EDITOR_POLICY);
  ~WindowedLineEdit() override; ///< Release UI owners without joining worker code.
  /** @param available Offered extent. @return Bounded intrinsic width and height one. */
  std::expected<CellSize, TreeError> measure(CellSize available) override;
  /** @param local Allocated parent-relative bounds. @return Success or invalid geometry. */
  std::expected<void, TreeError> arrange(CellRect local) override;
  /** @param context Borrowed synchronous renderer. @return Existing geometry or sink failure.
   * Text is owned through the enclosing tree frame; no source or scheduler work occurs here.
   */
  std::expected<void, TreeError> paint(PaintContext &context) override;
  /** @return Manual control, selection and cursor appearances beneath theme declarations. */
  ComputedStyle styleDefaults() const override;
  /** @return Read-only selection state for style matching, without model access. */
  bool styleReadOnly() const noexcept override;

private:
  friend struct detail::WindowedLineEditAccess;
  std::shared_ptr<detail::WindowedLineEditState> editor_;
};

/** @param scene UI owner outside frames. @param node Live managed source-backed editor.
 * @param model Owning cold logical document, retaining its existing budget and history.
 * @return Idle-only atomic replacement admission; WOULD_BLOCK preserves pending input and the old model.
 */
std::expected<void, ManagedError> setWindowedLineEditModel(ManagedScene &scene, Node<WindowedLineEdit> node,
                                                           std::shared_ptr<EditableDocument> model);
/** @param tree UI owner outside frames. @param node Live managed source-backed editor.
 * @return Owning scalar status or exact tree/affinity failure; no I/O or model gate.
 */
std::expected<WindowedLineEditStatus, TreeError> windowedLineEditStatus(WidgetTree &tree, Node<WindowedLineEdit> node);
/** @param scene UI owner. @param node Live editor. @param version Exact version observed by the caller.
 * @param selection Exact requested model endpoints, proved asynchronously before adoption.
 * @return FIFO admission; refuses a stale absolute selection while earlier input remains pending.
 */
std::expected<void, ManagedError> selectWindowedLineEdit(ManagedScene &scene, Node<WindowedLineEdit> node,
                                                         EditableDocumentVersion version,
                                                         EditableDocumentSelection selection);
/** @param scene UI owner outside frames. @param node Live editor.
 * @return Explicit read-refresh FIFO admission, without source I/O on UI.
 * Maps this view's old reading positions through the model resolver. It never rebases,
 * retries or supersedes an earlier write. No automatic data observer or polling is installed.
 */
std::expected<void, ManagedError> refreshWindowedLineEdit(ManagedScene &scene, Node<WindowedLineEdit> node);
/** @param scene UI owner. @param node Live editor. @param undo True for Undo, false for Redo.
 * @return Serial history-command admission; a later STALE is terminal and never recaptures another journal entry.
 */
std::expected<void, ManagedError> traverseWindowedLineEdit(ManagedScene &scene, Node<WindowedLineEdit> node, bool undo);
} // namespace portals
