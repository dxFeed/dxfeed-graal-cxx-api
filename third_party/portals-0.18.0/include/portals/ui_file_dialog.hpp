// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/file_dialog.hpp>
#include <portals/ui_dialogs.hpp>

namespace portals {
/** @brief Final user decision; recoverable errors remain visible in the open chooser. */
struct FileDialogResult {
  ~FileDialogResult() = default;             ///< Keep native path transfers inside fallible callback boundaries.
  std::optional<std::filesystem::path> path; ///< Owning selected native path; empty for user cancellation.
};
} // namespace portals

namespace portals::ui {
namespace detail {
struct FileDialogBinding;
struct FileDialogAccess;
struct FileDialogCheckpointData;
} // namespace detail

/** @brief Owning immutable chooser context retained independently of the original scene.
 * Retains native directory/query/page keys, bounded navigation history, selection/viewport, editor drafts and
 * focus intent, including an accepted request still being prepared. No UI handles, callbacks, filesystem iterators
 * or worker tickets are retained. Copies and destruction are safe on any thread; capture/resume remain UI-only.
 * A checkpoint does not freeze the filesystem: resume requests fresh worker metadata and revalidates native paths.
 */
class FileDialogCheckpoint {
public:
  /** @brief Create an empty checkpoint; resume rejects it with INVALID_ARGUMENT. */
  FileDialogCheckpoint() = default;

private:
  friend class FileDialog;
  friend struct detail::FileDialogAccess;
  std::shared_ptr<const detail::FileDialogCheckpointData> data_; ///< Owning values only; never keeps a scene alive.
};

/** @brief Copyable UI-affine weak observation of one mounted reusable chooser.
 * The scene owns the worker tickets and callbacks. Removing the layer cancels without a result callback.
 * A failed mount leaves commands unavailable. Copies do not keep the scene, view or worker job alive.
 */
class FileDialog {
public:
  FileDialog(); ///< Allocate an empty observing slot; construction may throw std::bad_alloc.
  /** @brief Open/restart the mounted modal chooser; no filesystem work executes on UI.
   * @param startDirectory Optional runtime native candidate, copied before submission; empty uses configured initial
   * path.
   * @return Success, CLOSED before/after mount, WRONG_THREAD, or exact admission/allocation failure.
   * A rejected first request leaves an open chooser with a recoverable status and permits retry/cancel.
   */
  std::expected<void, TreeError> open(const std::filesystem::path &startDirectory = {}) const;
  /** @brief Copy the currently open chooser's context without filesystem I/O or cancelling its accepted request.
   * @return Owning checkpoint, WRONG_THREAD, CLOSED for an unavailable observation, INVALID_ARGUMENT for a mounted
   * closed chooser, NO_MEMORY, or the exact checked editor/state read failure. Refusal leaves the chooser unchanged.
   * Applied query/native identity and unsubmitted Path/Find/Name drafts are retained independently; displayed text
   * never replaces its associated original native path. Capture before retiring the scene when preserving a resize.
   */
  std::expected<FileDialogCheckpoint, TreeError> checkpoint() const;
  /** @brief Restore a checkpoint into a mounted closed chooser after valid host layout, without UI filesystem I/O.
   * @param checkpoint Owning immutable context borrowed only during staging; the caller may retain/reuse it.
   * @return Success, WRONG_THREAD, CLOSED, INVALID_ARGUMENT for an empty checkpoint, an already open chooser or
   * incompatible mode/suffix/resource policy, NO_MEMORY, or exact worker admission/editor/managed failure.
   * Initial/Home paths may differ; other configured policy must match. Worker admission precedes opening, so an
   * admission refusal leaves the chooser closed and the checkpoint reusable. Late focus notification failure may
   * follow a committed open; opened() reports the actual disposition. Fresh generations reject old row activation.
   */
  std::expected<void, TreeError> resume(const FileDialogCheckpoint &checkpoint) const;
  /** @brief Dismiss, cancel worker work and emit one empty result on UI.
   * @return Success (including already closed), WRONG_THREAD, CLOSED, or managed dismissal failure.
   */
  std::expected<void, TreeError> cancel() const;
  /** @return True while the mounted chooser is open; false for an unavailable observation. UI-only. */
  bool opened() const;

private:
  friend struct detail::FileDialogAccess;
  std::shared_ptr<detail::FileDialogBinding> binding_;
};

/** @brief Cold common chooser using the existing Dialog, focus manager and host background executor.
 * @param reference Empty weak observation; at most one live layer may use the same slot.
 * @param options Owning native paths and positive metadata resource bounds.
 * @param onResult Owning UI callback after selection/cancellation and dismissal; teardown never calls it.
 * @param dialogOptions Existing modal geometry; mode must remain MODAL and Escape cancellation is enabled.
 * @return Initially inactive Dialog recipe for overlayHost; mount and hidden views perform no filesystem I/O.
 * Places remain visible beside a wide listing; narrow layouts expose the same destinations in the toolbar.
 * Back restores recent navigation; Up/Home/Drives change folders. Path (Ctrl+L) navigates, Find filters the complete
 * folder, and Name/Folder validates an explicit candidate on the worker. Row Enter/double-click navigates or opens;
 * Open/Select folder uses the candidate without replacing a newer draft when the row selection changes.
 * One-page listings hide page actions; bounded multi-page listings retain native selection and navigation history.
 * Tab/Shift+Tab and Escape use the existing modal focus manager.
 * Directory symlinks are followed by metadata checks. There is no recursive scan, file read/write, or shell call.
 * Pages are sorted directories first and rescan metadata on workers; cancellation is cooperative between syscalls.
 * A changing filesystem is not a transactional snapshot across pages. Explicit resource/path failures remain visible.
 */
Description<Dialog> fileDialog(FileDialog reference, FileDialogOptions options,
                               std::function<void(FileDialogResult)> onResult,
                               DialogOptions dialogOptions = {.maximumPanelSize = {116, 36}});

/** @brief Two recipes sharing one chooser, mounted by the caller in the same root overlay host. */
struct PathPicker {
  Description<Row> field;    ///< One-line form field; put this in the ordinary form body.
  Description<Dialog> layer; ///< Matching chooser layer; put this in the top-level overlayHost.
};

/** @brief Compose a form draft and Browse button with its own chooser and callback route.
 * @param initial Native initial draft; printable representation is edited independently of actual selected paths.
 * @param options Chooser policy; empty initialDirectory starts from initial's parent (computed lexically).
 * @param onSelected UI callback after worker-validated selection; cancellation preserves the current form draft.
 * @return Owning field/layer bundle; mount field in the form and layer in its top-level overlayHost.
 * The first slice validates typed drafts by opening the same chooser on Enter or Browse; it does not
 * publish unchecked draft edits. Only worker-validated selections call onSelected.
 */
PathPicker pathPicker(std::filesystem::path initial, FileDialogOptions options,
                      std::function<void(std::filesystem::path)> onSelected);
} // namespace portals::ui
