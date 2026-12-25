// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/background.hpp>
#include <portals/scheduler.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace portals {

/** @brief Existing filesystem object accepted by the chooser; no writes are performed. */
enum class FileDialogMode {
  OPEN_FILE,       ///< Accept one existing regular file.
  SELECT_DIRECTORY ///< Accept one existing directory.
};

/** @brief A metadata request's observable outcome. */
enum class FileDialogStatus {
  READY,             ///< Complete readable listing/page, possibly empty; a page can have a continuation.
  SELECTED,          ///< Worker checked the requested existing object type.
  TRUNCATED,         ///< A finite entry, byte, or visit bound stopped enumeration.
  UNAVAILABLE,       ///< Missing object, unsupported type, or other filesystem failure.
  PERMISSION_DENIED, ///< Filesystem denied access; keep the chooser open.
  INVALID_PATH,      ///< Empty, over-budget, or unrepresentable path.
  NO_MEMORY,         ///< Allocation failed; keep the chooser open.
  BUSY               ///< Existing executor rejected work; retry explicitly.
};

/** @brief Owning immutable settings; metadata syscalls have no hard wall-time guarantee. */
struct FileDialogOptions {
  ~FileDialogOptions() = default; ///< Keep owning transfers fallible on checked standard-library builds.
  FileDialogMode mode{FileDialogMode::OPEN_FILE}; ///< Required selected object type.
  std::filesystem::path initialDirectory;         ///< Initial native path; resolved on the worker, never during mount.
  std::filesystem::path homeDirectory;  ///< Explicit Home destination; empty disables Home, without environment I/O.
  std::vector<std::string> suffixes;    ///< ASCII case-insensitive suffixes (e.g. ".pdf"); empty accepts all files.
  std::size_t maxEntries{2048};         ///< Positive maximum retained entries per listing/page, including directories.
  std::size_t maxVisitedEntries{16384}; ///< Legacy listing visit cap; readFileDialogPage scans the complete directory.
  std::size_t maxPathUnits{32768};      ///< Positive native character count per full path.
  std::size_t maxRetainedBytes{2 * 1024 * 1024}; ///< Positive logical snapshot payload cap, including entry objects.
};

/** @brief Validate budgets, filter syntax and owned configured path lengths without filesystem I/O.
 * @param options Settings to inspect without retaining them.
 * @return True for an admissible mode and positive finite limits; no allocation or exceptions.
 */
bool validFileDialogOptions(const FileDialogOptions &options) noexcept;

/** @brief Exact identity within one immutable listing; labels never serve as filesystem identities. */
struct FileDialogEntry {
  ~FileDialogEntry() = default; ///< Suppress implicit noexcept string/path moves in checked builds.
  std::uint64_t token{};        ///< Nonzero token, unique within this generation, retained across sorting.
  std::filesystem::path path;   ///< Owning native absolute path; never reconstructed from displayed text.
  std::string label;            ///< Sanitized UTF-8 presentation only.
  bool directory{};             ///< Directory navigation target; type is checked before selection/navigation.
};

struct FileDialogListing;
struct FileDialogPageRequest;

/** @brief Owning opaque continuation key, valid only with the same directory, filter and options.
 * Copies retain native identity without retaining an iterator, worker, controller or earlier listing.
 * Directory mutation between pages may add/remove rows; pagination does not claim a filesystem snapshot.
 */
class FileDialogPageCursor {
public:
  /** @brief Create an invalid cursor; obtain usable continuations from FileDialogListing::nextCursor. */
  FileDialogPageCursor() = default;
  ~FileDialogPageCursor() = default; ///< Preserve fallible owning copies in checked standard-library builds.

private:
  std::filesystem::path directory_; ///< Exact resolved request directory, without lexical rewriting.
  std::filesystem::path path_;      ///< Last admitted native ordering key.
  std::string filter_;              ///< Original filename query associated with the continuation.
  bool entryDirectory_{};           ///< Directories sort before files, independently of labels.
  bool allFiles_{};                 ///< Suffix policy associated with the continuation.
  friend std::expected<std::shared_ptr<const FileDialogListing>, AsyncError>
  readFileDialogPage(const FileDialogOptions &, const std::filesystem::path &, std::uint64_t,
                     const FileDialogPageRequest &, std::stop_token);
};

/** @brief Owning bounded directory-page intent, copied into admitted worker jobs. */
struct FileDialogPageRequest {
  ~FileDialogPageRequest() = default; ///< Keep query/cursor transfers fallible on checked builds.
  std::string
    filter; ///< Unicode case-folded substring query against sanitized filename presentation; empty matches all.
  std::optional<FileDialogPageCursor> after; ///< Absent starts at the first directories-first/native-path row.
  bool allFiles{}; ///< Bypass configured suffix filters; filename filtering still applies to files and directories.
};

/** @brief Transitively immutable worker result; retain its shared owner while accessing rows. */
struct FileDialogListing {
  ~FileDialogListing() = default; ///< Preserve fallible owning copies at checked allocation boundaries.
  std::uint64_t generation{};     ///< Request identity; close/reopen invalidates earlier generations.
  FileDialogStatus status{FileDialogStatus::READY}; ///< Listing, selection, or recoverable failure.
  std::filesystem::path directory;      ///< Resolved browse directory, or selected native path for SELECTED.
  std::vector<FileDialogEntry> entries; ///< Bounded directories-first sorted snapshot, not a live iterator.
  std::size_t visitedEntries{};         ///< Number inspected before completion/truncation.
  bool locations{};                    ///< Virtual drive/root list; directory is empty and cannot be selected itself.
  bool paged{};                        ///< Produced by readFileDialogPage, including recoverable page failures.
  std::string filter;                  ///< Owning filename query for a paged result; empty for legacy listings.
  bool allFiles{};                     ///< Paged request's suffix policy, retained for directory activation.
  bool hasMore{};                      ///< At least one later matching row exists; not a visit-bound approximation.
  std::optional<FileDialogPageCursor>
    nextCursor; ///< Continuation after this page; absent at end or blocked truncation.
};

/** @brief Pure worker-side metadata operation, also usable by host-owned executors and tests.
 * @param options Owning policy borrowed only during this call; positive finite limits are required.
 * @param path Native candidate; relative paths resolve on the calling worker.
 * @param generation Nonzero request identity, copied into the result.
 * @param select True validates the required type; false lists directories or accepts an explicit regular-file path.
 * @param allFiles True bypasses the optional suffix filter; selection itself is never restricted by suffix.
 * @param stop Cooperative cancellation between metadata calls; a syscall itself cannot be interrupted.
 * @return Immutable result; CANCELLED if stopped, INVALID_ARGUMENT for invalid settings, NO_MEMORY on allocation.
 * @note Performs filesystem metadata I/O. Never call on UI. Selection is a type check, not an opened file handle;
 * the eventual consumer must handle replacement/removal and access errors when opening the selected path.
 */
std::expected<std::shared_ptr<const FileDialogListing>, AsyncError>
readFileDialog(const FileDialogOptions &options, const std::filesystem::path &path, std::uint64_t generation,
               bool select = false, bool allFiles = false, std::stop_token stop = {});

/** @brief Rescan a complete directory on the worker and retain one bounded sorted page after an opaque cursor.
 * @param options Positive page-entry, path and logical snapshot payload limits; maxVisitedEntries is not applied.
 * @param path Native candidate; relative paths resolve on the caller. An explicit accepted file remains SELECTED.
 * @param generation Nonzero request identity, copied into the immutable result.
 * @param page Owning query/continuation borrowed only for this call; a changed query requires an absent cursor.
 * @param stop Cooperative cancellation between metadata calls; a syscall itself cannot be interrupted.
 * @return Immutable page with READY/hasMore/nextCursor, or an explicit recoverable filesystem/payload status.
 * CANCELLED, INVALID_ARGUMENT and NO_MEMORY use the typed async error channel. An oversized next row returns
 * TRUNCATED without a continuation instead of silently omitting that name.
 * @note Performs filesystem metadata I/O and scans all visited entries, with no visit or hard wall-time cap.
 * Retained rows and cursor obey maxEntries/maxRetainedBytes; temporary filename normalization is worker-local.
 * Native paths and row tokens remain authoritative; displayed/filter text is never an activation identity.
 */
std::expected<std::shared_ptr<const FileDialogListing>, AsyncError>
readFileDialogPage(const FileDialogOptions &options, const std::filesystem::path &path, std::uint64_t generation,
                   const FileDialogPageRequest &page = {}, std::stop_token stop = {});

/** @brief Worker-side bounded list of Windows logical drives, or the POSIX filesystem root.
 * @param options Positive listing, native path and logical payload limits; suffixes do not filter locations.
 * @param generation Nonzero request identity, copied into the immutable result.
 * @param stop Cooperative cancellation before/after discovery and between retained entries.
 * @return Immutable virtual listing, or CANCELLED, INVALID_ARGUMENT or NO_MEMORY.
 * @note Windows queries only the logical-drive bitmask, without volume names, media or network readiness checks.
 * Location entries are navigation candidates, not validated open handles. Activation uses readFileDialog to
 * check the current type/access; unplugged or unavailable drives remain recoverable errors.
 */
std::expected<std::shared_ptr<const FileDialogListing>, AsyncError>
readFileDialogLocations(const FileDialogOptions &options, std::uint64_t generation, std::stop_token stop = {});

/** @brief Sanitize native path presentation without changing the original path.
 * @param path Owning native path borrowed for this call.
 * @return Printable UTF-8, replacing terminal controls and invalid encodings; allocation may throw.
 */
std::string fileDialogDisplayPath(const std::filesystem::path &path);

/** @brief UI-affine metadata controller borrowing the existing host executor and Scheduler.
 * No thread, event loop, filesystem iterator, or UI object is captured by its jobs. Destroy before Scheduler
 * and executor. Cancellation/destruction never joins. Host services executor publication retries normally.
 * Callback captures are UI-only and must themselves use weak/checked application observers.
 */
class FileDialogBrowser {
public:
  using Callback = std::function<void(std::shared_ptr<const FileDialogListing>)>; ///< UI-only owning result observer.
  /** @param scheduler Existing UI owner, outliving this controller.
   * @param executor Existing host worker owner; service/join at its normal host boundary.
   * @param options Owning positive finite metadata budgets.
   * @param callback UI callback; no callback is invoked before a request is admitted.
   * @return Inactive controller, or typed affinity, argument, capacity, or allocation failure.
   */
  static std::expected<std::unique_ptr<FileDialogBrowser>, TreeError>
  create(Scheduler &scheduler, BackgroundExecutor &executor, FileDialogOptions options, Callback callback);
  ~FileDialogBrowser(); ///< UI-only cancellation/disconnection; never joins or invokes callback.
  FileDialogBrowser(const FileDialogBrowser &) = delete;
  FileDialogBrowser &operator=(const FileDialogBrowser &) = delete;
  /** @param path Owning candidate path copied into worker-safe request storage.
   * @param select Validate the selected type instead of listing a directory.
   * @param allFiles Bypass configured suffix filters.
   * @return New request generation, or typed refusal. Rejection preserves the current accepted request.
   */
  std::expected<std::uint64_t, TreeError> request(const std::filesystem::path &path, bool select = false,
                                                  bool allFiles = false);
  /** @brief Admit one worker-side complete-directory scan retaining only a bounded page.
   * @param path Owning native directory/file candidate copied into worker-safe request storage.
   * @param page Filename query, suffix policy and optional continuation borrowed only until copied before admission.
   * @return New request generation, or typed affinity, argument, capacity, identity or allocation refusal.
   * Rejection preserves the previously admitted request; cancellation and stale activation match request().
   */
  std::expected<std::uint64_t, TreeError> requestPage(const std::filesystem::path &path,
                                                      const FileDialogPageRequest &page = {});
  /** @brief Discover Windows logical drives or the POSIX root on the existing worker.
   * @return New request generation, or typed affinity, admission, identity or allocation refusal.
   * Rejection preserves the current accepted request; cancellation and stale-row checks match request().
   */
  std::expected<std::uint64_t, TreeError> requestLocations();
  /** @param listing Exact retained rendered snapshot, never a current-list index.
   * @param token Exact entry identity from that snapshot.
   * @param allFiles Current filter selection for subsequent directory navigation.
   * @return Admitted request generation, or STALE_NODE/INVALID_ARGUMENT without selecting another row.
   */
  std::expected<std::uint64_t, TreeError> activate(const std::shared_ptr<const FileDialogListing> &listing,
                                                   std::uint64_t token, bool allFiles = false);
  /** @brief UI-only logical cancellation invalidates late publications; no callback or join.
   * @return Success or WRONG_THREAD; cancellation does not allocate or reuse an earlier request identity.
   */
  std::expected<void, TreeError> cancel();
  /** @return Latest accepted immutable listing, or empty before completion; UI-only. */
  std::shared_ptr<const FileDialogListing> listing() const;

private:
  struct State;
  explicit FileDialogBrowser(std::unique_ptr<State> state);
  std::unique_ptr<State> state_;
};

} // namespace portals
