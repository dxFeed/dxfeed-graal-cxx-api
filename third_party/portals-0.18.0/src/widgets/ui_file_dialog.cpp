// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/ui_file_dialog.hpp>

#include <portals/ui.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <thread>

namespace portals::ui::detail {
struct FileDialogState;

struct FileDialogBinding {
  std::weak_ptr<FileDialogState> state;
  std::thread::id owner{std::this_thread::get_id()};
};

struct FileDialogAccess {
  static const std::shared_ptr<FileDialogBinding> &binding(const FileDialog &reference) {
    return reference.binding_;
  }
};

namespace {
constexpr int PLACES_COLUMNS = 14;
constexpr int PLACES_MIN_COLUMNS = 70;
constexpr int LIST_COLUMNS = 76;
constexpr int MAX_LIST_ROWS = 18;
constexpr int TYPE_COLUMNS = 8;
// Seven control rows and two dialog frame rows; spacing belongs between sections.
constexpr int CHROME_ROWS = 9;
// One quiet row between each adjacent functional section.
constexpr int SECTION_GAP_ROWS = 2;
// Keep a useful list viewport before admitting optional section spacing.
constexpr int MIN_GROUPED_LIST_ROWS = 4;
// Unthemed consumers retain the SDK Modern palette. Installed theme selectors
// override these local defaults without a chooser-specific application sheet.
constexpr RgbColor DEFAULT_INK{220, 225, 232};
constexpr RgbColor DEFAULT_LIST{24, 28, 36};
constexpr RgbColor DEFAULT_FIELD{40, 44, 52};
constexpr RgbColor DEFAULT_ACCENT{75, 180, 220};
constexpr RgbColor DEFAULT_MUTED{125, 130, 140};
constexpr ControlStyle PANEL_STYLE{.normal = {DEFAULT_INK, DEFAULT_LIST},
                                   .focused = {DEFAULT_INK, DEFAULT_LIST, true, false, true},
                                   .disabled = {DEFAULT_MUTED, DEFAULT_LIST}};
constexpr ControlStyle LIST_STYLE{.normal = {DEFAULT_INK, DEFAULT_LIST},
                                  .focused = {DEFAULT_INK, DEFAULT_LIST, true},
                                  .disabled = {DEFAULT_MUTED, DEFAULT_LIST}};
constexpr ControlStyle FIELD_STYLE{.normal = {DEFAULT_INK, DEFAULT_FIELD},
                                   .focused = {DEFAULT_INK, DEFAULT_FIELD, true},
                                   .disabled = {DEFAULT_MUTED, DEFAULT_FIELD}};
constexpr ControlStyle PRIMARY_STYLE{.normal = {DEFAULT_LIST, DEFAULT_ACCENT, true},
                                     .focused = {DEFAULT_LIST, DEFAULT_ACCENT, true, false, true},
                                     .disabled = {DEFAULT_MUTED, DEFAULT_LIST}};
// Adaptive visibility changes follow control synchronization. Informational
// captions keep the same fallback while their cached eligibility catches up.
constexpr ControlStyle HEADER_STYLE{.normal = {DEFAULT_INK, DEFAULT_LIST, true},
                                    .focused = {DEFAULT_INK, DEFAULT_LIST, true},
                                    .disabled = {DEFAULT_INK, DEFAULT_LIST, true}};

TreeError treeCause(const ManagedError &error) {
  const auto *cause = std::get_if<TreeError>(&error.cause);

  return cause ? *cause : TreeError::CALLBACK_FAILED;
}

std::filesystem::path typedPath(std::string_view text) {
  return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t *>(text.data()), text.size()));
}

/** @brief Resolve a native restore key before applying a bounded row cursor fallback.
 * @param listing Owning current metadata borrowed only during lookup.
 * @param fallback Previous cursor for unchanged metadata, or zero for a fresh listing.
 * @param restored Optional native history/checkpoint key; labels never identify rows.
 * @return Matching entry index, bounded fallback, or zero for an empty listing.
 */
std::size_t selectionIndex(const FileDialogListing &listing, std::size_t fallback,
                           const std::filesystem::path *restored = nullptr) {
  if (restored && !restored->empty()) {
    const auto found = std::ranges::find(listing.entries, *restored, &FileDialogEntry::path);

    if (found != listing.entries.end())
      return static_cast<std::size_t>(found - listing.entries.begin());
  }

  return std::min(fallback, listing.entries.empty() ? 0 : listing.entries.size() - 1);
}

const char *statusText(FileDialogStatus status) {
  switch (status) {
  case FileDialogStatus::READY:
    return "";
  case FileDialogStatus::TRUNCATED:
    return "Entry exceeds a path or memory limit; retry or cancel";
  case FileDialogStatus::PERMISSION_DENIED:
    return "Permission denied: choose another path or retry";
  case FileDialogStatus::INVALID_PATH:
    return "Invalid path or path limit exceeded";
  case FileDialogStatus::NO_MEMORY:
    return "Not enough memory: retry or cancel";
  case FileDialogStatus::BUSY:
    return "Worker busy: retry or cancel";
  case FileDialogStatus::UNAVAILABLE:
    return "Path unavailable or object type does not match";
  case FileDialogStatus::SELECTED:
    return "Selected";
  }

  return "Path unavailable";
}

/** @brief Describe the active suffix policy on its single control.
 * @param allFiles Whether the current policy includes every regular file type.
 * @return Stable button caption; filesystem admission and filtering remain unchanged.
 */
const char *fileTypesCaption(bool allFiles) {
  return allFiles ? "File types: All" : "File types: Supported";
}
} // namespace

class FileDialogRows;

/** @brief Semantic focus retained without a widget identity or an old scene owner. */
enum class FileDialogFocusRole {
  PATH,      ///< Native path editor.
  FILTER,    ///< Current-folder filename editor.
  NAME,      ///< Explicit file/folder candidate editor.
  ROWS,      ///< Selected native listing row.
  BACK,      ///< Previous visited location.
  UP,        ///< Native parent location.
  LOCATIONS, ///< Filesystem drive/root list.
  HOME,      ///< Configured Home destination.
  FIRST,     ///< First listing page.
  PREVIOUS,  ///< Retained preceding page.
  NEXT,      ///< Following listing page.
  TYPES,     ///< Supported/all-files policy toggle.
  ACCEPT,    ///< Open or Select action.
  CURRENT,   ///< Select the current directory.
  CANCEL,    ///< Dismiss without selecting.
  CLEAR      ///< Clear the filename filter.
};

struct FileDialogState : std::enable_shared_from_this<FileDialogState> {
  FileDialogOptions options;
  std::function<void(FileDialogResult)> callback;
  Ref<Dialog> dialog;
  Ref<LineEdit> pathbar;
  Ref<LineEdit> filterbar; ///< Observes the explicitly submitted current-folder filter.
  /// Explicit candidate, separate from the current location and filename filter.
  Ref<LineEdit> namebar;
  /// Arranged dialog content used for adaptive Places geometry.
  Node<Column> body;
  /// Wide painted Places panel; the hidden panel owns no filesystem state.
  Ref<Overlay> places;
  /// Narrow Places equivalents and conditional pagination row.
  Ref<Row> compactPlaces, pager;
  /// Narrow equivalents of the owning scene's Places buttons.
  Ref<Button> compactHomeButton, compactLocationsButton;
  /// Optional wide type column; hidden beside the collapsed Places panel.
  Ref<Label> typeHeading;
  /// The Name/Type heading belongs to the wide list; compact rows need no duplicate Name caption.
  Ref<Overlay> fileHeading;
  /// Optional empty rows separate functional sections without consuming a cramped list viewport.
  Ref<Label> navigationGap, footerGap;
  /// Last arranged section spacing; changes request one normal preparation repeat.
  bool sectionGapsVisible{};
  /// Last arranged Places presentation; semantic focus maps to its visible control.
  bool widePlaces{};
  /// Avoid repeated layout invalidation when the current query has a single page.
  bool pagerVisible{};
  /// Last published bounded list basis; one retained entry requests one row.
  int listHeight{1};
  Ref<Label> status;
  Node<Label> positionLabel; ///< Single-line position updated after the rows borrow in layout preparation.
  Ref<Button> currentFolder;
  Ref<Button> backButton, firstButton, previousButton, nextButton;
  /// Weak controls used only to translate semantic focus roles in the current scene.
  Ref<Button> upButton, locationsButton, homeButton, typesButton, acceptButton, cancelButton, clearButton;

  /** @brief Owning return point; native paths and page cursors never depend on display labels. */
  struct NavigationPoint {
    std::filesystem::path directory; ///< Current absolute directory; empty for filesystem locations.
    FileDialogPageRequest query;     ///< Exact page/filter identity used for the retained selection.
    std::vector<std::optional<FileDialogPageCursor>> previous; ///< Bounded reverse-page window.
    std::filesystem::path selected;                            ///< Original native row to restore after returning.
    std::size_t firstVisible{}; ///< Zero-based arranged top row; restoration still keeps the selected row visible.
    std::size_t pageNumber{1};  ///< One-based page counter; First always restarts the complete listing.
    bool locations{};           ///< Virtual drive/root view instead of a native directory.
  };

  /** @brief History policy, committed only after worker admission. */
  enum class Navigation {
    NEW_PATH, ///< Remember the current folder before navigation.
    REPLACE,  ///< Retain folder history for filter/page changes.
    BACK      ///< Consume one retained folder return point.
  };

  static constexpr std::size_t MAX_NAVIGATION_HISTORY = 16; ///< Maximum owned folder return points.
  static constexpr std::size_t MAX_PAGE_HISTORY = 32;       ///< Reverse-page window; First remains available beyond it.
  std::unique_ptr<NavigationPoint> location{
    std::make_unique<NavigationPoint>()}; ///< No-throw accepted-state publication.
  std::vector<NavigationPoint> history;   ///< Bounded folder history; no UI nodes or filesystem iterators.
  std::filesystem::path restoreSelection; ///< Native row requested by a return transition.
  Node<Widget> rows;
  Application *app{};
  std::weak_ptr<const void> lifetime;
  std::unique_ptr<FileDialogBrowser> browser;
  std::shared_ptr<SceneActivity> rowPreparation;  ///< Owns the geometry-driven adapter; its state observation is weak.
  std::optional<ActionBinding> navigationBinding; ///< Nonfocusable bubbling handler confined to the dialog body.
  std::shared_ptr<const FileDialogListing> snapshot;
  std::shared_ptr<const FileDialogListing> selectedSnapshot;
  std::uint64_t selectedToken{};
  std::filesystem::path directory;
  std::filesystem::path displayedNative;
  std::string displayedPath;
  std::string listingPathbarText;
  std::string listingFilterbarText; ///< Filter draft at admission; newer typing retains its editor focus.
  /// Authority paired with the last published candidate caption.
  std::filesystem::path displayedNameNative;
  /// Candidate presentation, never parsed when its native sidecar is current.
  std::string displayedName;
  bool active{};
  bool allFiles{};
  bool completing{};
  bool busy{};
  bool focusRowsAfterRequest{}; ///< Deferred list focus after an explicit navigation action.
  Node<Widget> navigationFocus; ///< Observed focus at admission; newer user focus is never replaced.
  std::unique_ptr<const std::filesystem::path>
    pendingSelection;                      ///< Accepted type-check intent, without old row tokens.
  std::optional<TreeError> requestRefusal; ///< Exact internal request refusal for closed-only resume.
  bool keepRestoredPathDraft{};            ///< A checkpoint's unsubmitted Path draft survives its first fresh listing.
  std::optional<FileDialogFocusRole> restoredFocus; ///< Pending semantic focus, including before first completion.
  Node<Widget> restoredFocusOrigin;                 ///< New-scene observer only; never retained in a checkpoint.
  std::string restoredPathBaseline, restoredFilterBaseline; ///< Newer typing cancels pending focus restoration.
  std::string restoredNameBaseline; ///< Name draft retained independently through a pending checkpoint restore.
  /// Draft comparison staged outside managed preparation; consumed only after adaptive layout stabilizes.
  bool restoredFocusReady{};

  /** @brief Copy value-only continuation state from an open chooser.
   * @return Immutable independent values or the exact checked read/allocation refusal.
   */
  std::expected<std::shared_ptr<const FileDialogCheckpointData>, TreeError> checkpoint() const;
  /** @brief Reissue a closed chooser's checkpoint before opening its modal.
   * @param checkpoint Immutable values; copied before worker admission.
   * @return Exact policy, allocation, worker or managed failure; no UI filesystem calls.
   */
  std::expected<void, TreeError> resume(const FileDialogCheckpointData &checkpoint);

  /** @brief Map one transient new-scene focus role to its mounted observer.
   * @param role Semantic control identity, independent of geometry or captions.
   * @return Current widget observer; never copied into checkpoint data.
   */
  Node<Widget> focusNode(FileDialogFocusRole role) const {
    switch (role) {
    case FileDialogFocusRole::PATH:
      return pathbar.node();
    case FileDialogFocusRole::FILTER:
      return filterbar.node();
    case FileDialogFocusRole::NAME:
      return namebar.node();
    case FileDialogFocusRole::ROWS:
      return rows;
    case FileDialogFocusRole::BACK:
      return backButton.node();
    case FileDialogFocusRole::UP:
      return upButton.node();
    case FileDialogFocusRole::LOCATIONS:
      return widePlaces ? locationsButton.node() : compactLocationsButton.node();
    case FileDialogFocusRole::HOME:
      return widePlaces ? homeButton.node() : compactHomeButton.node();
    case FileDialogFocusRole::FIRST:
      return firstButton.node();
    case FileDialogFocusRole::PREVIOUS:
      return previousButton.node();
    case FileDialogFocusRole::NEXT:
      return nextButton.node();
    case FileDialogFocusRole::TYPES:
      return typesButton.node();
    case FileDialogFocusRole::ACCEPT:
      return acceptButton.node();
    case FileDialogFocusRole::CURRENT:
      return currentFolder.node();
    case FileDialogFocusRole::CANCEL:
      return cancelButton.node();
    case FileDialogFocusRole::CLEAR:
      return clearButton.node();
    }

    return pathbar.node();
  }

  /** @brief Convert a currently focused observer to a value-only semantic role.
   * @param focused New-scene observer borrowed only during comparison.
   * @return Matching role; unknown temporary focus falls back to Path.
   */
  FileDialogFocusRole focusRole(Node<Widget> focused) const {
    if (focused == homeButton.node() || focused == compactHomeButton.node())
      return FileDialogFocusRole::HOME;

    if (focused == locationsButton.node() || focused == compactLocationsButton.node())
      return FileDialogFocusRole::LOCATIONS;

    for (const auto role :
         {FileDialogFocusRole::PATH, FileDialogFocusRole::FILTER, FileDialogFocusRole::ROWS, FileDialogFocusRole::NAME,
          FileDialogFocusRole::BACK, FileDialogFocusRole::UP, FileDialogFocusRole::LOCATIONS, FileDialogFocusRole::HOME,
          FileDialogFocusRole::FIRST, FileDialogFocusRole::PREVIOUS, FileDialogFocusRole::NEXT,
          FileDialogFocusRole::TYPES, FileDialogFocusRole::ACCEPT, FileDialogFocusRole::CURRENT,
          FileDialogFocusRole::CANCEL, FileDialogFocusRole::CLEAR}) {
      if (focused == focusNode(role)) {
        return role;
      }
    }

    return FileDialogFocusRole::PATH;
  }

  bool live() const {
    return app && !lifetime.expired();
  }

  /** @brief Whether the current query needs explicit page navigation.
   * @return True for a continuation or a page reached through an earlier cursor.
   */
  bool multiplePages() const {
    return snapshot && snapshot->paged && (snapshot->hasMore || location->query.after || location->pageNumber > 1);
  }

  /** @brief Stage an explicit candidate using its native sidecar or a current-folder-relative spelling.
   * @param submitted Exact Enter receipt, or absent to inspect the idle Name editor.
   * @return Checked editor/admission failure; filesystem validation remains on the worker.
   */
  std::expected<void, TreeError> acceptName(std::optional<std::string_view> submitted = std::nullopt) try {
    if (busy)
      return {};

    std::string owned;

    if (!submitted) {
      auto text = namebar.text().get();

      if (!text)
        return std::unexpected(treeCause(text.error()));

      owned.swap(*text);
      submitted = owned;
    }

    if (submitted->empty())
      return acceptSelection();

    auto candidate = *submitted == displayedName ? displayedNameNative : typedPath(*submitted);

    if (candidate.is_relative()) {
      if (directory.empty()) {
        message("Choose a location or enter an absolute name");

        return {};
      }

      candidate = directory / candidate;
    }

    return request(candidate, options.mode == FileDialogMode::SELECT_DIRECTORY);
  } catch (const std::bad_alloc &) {

    return std::unexpected(TreeError::NO_MEMORY);
  } catch (const std::filesystem::filesystem_error &) {
    message(statusText(FileDialogStatus::INVALID_PATH));

    return {};
  }

  /** @brief Publish the selected native candidate without replacing a newer editor draft.
   * @param entry Current retained selection; absent clears an untouched candidate after navigation.
   * @return Exact checked caption/allocation failure, leaving the previous native mapping intact.
   */
  std::expected<void, TreeError> publishName(const FileDialogEntry *entry) try {
    const auto current = namebar.text().get();

    if (!current)
      return std::unexpected(treeCause(current.error()));

    if (*current != displayedName)
      return {};

    const bool candidate = entry && (!entry->directory || options.mode == FileDialogMode::SELECT_DIRECTORY);
    auto native = candidate ? entry->path
                  : !entry && options.mode == FileDialogMode::SELECT_DIRECTORY && snapshot && !snapshot->locations
                    ? snapshot->directory
                    : std::filesystem::path{};
    auto display =
      native.empty() ? std::string{} : fileDialogDisplayPath(native.filename().empty() ? native : native.filename());

    if (display == displayedName && native == displayedNameNative)
      return {};

    // Stage the checkpoint baseline before publication. Our generated caption
    // must not look like a newer user draft if another resize interrupts restore.
    std::optional<std::string> restoredBaseline;

    if (restoredFocus && restoredFocusReady)
      restoredBaseline.emplace(display);

    const auto changed = namebar.text(ProgrammaticChange::RESET_BASELINE).set(display).result();

    if (!changed)
      return std::unexpected(treeCause(changed.error()));

    displayedNameNative.swap(native);
    displayedName.swap(display);

    if (restoredBaseline)
      restoredNameBaseline.swap(*restoredBaseline);

    return {};
  } catch (const std::bad_alloc &) {

    return std::unexpected(TreeError::NO_MEMORY);
  }

  void message(const char *text) {
    // Status failures must not convert a recoverable filesystem error into a selected result.
    try {
      (void)status.text().set(text).result();
    } catch (const std::bad_alloc &) {
    }
  }

  void dirty() {
    if (live()) {
      const bool currentDirectoryAvailable =
        active && !busy && snapshot && !snapshot->locations && !snapshot->directory.empty() &&
        (snapshot->status == FileDialogStatus::READY || snapshot->status == FileDialogStatus::TRUNCATED);

      (void)app->tree().setEnabled(currentFolder.node(), currentDirectoryAvailable);
      const auto navigationEnabled = [&](Node<Widget> node, bool available) {
        // Disabling the admitting button would trigger automatic focus repair
        // before the worker returns. Its handler still refuses input while busy.
        return active && (busy ? navigationFocus == node : available);
      };

      (void)app->tree().setEnabled(backButton.node(), navigationEnabled(backButton.node(), !history.empty()));
      (void)app->tree().setEnabled(
        firstButton.node(),
        navigationEnabled(firstButton.node(), snapshot && snapshot->paged && location->query.after.has_value()));
      (void)app->tree().setEnabled(
        previousButton.node(),
        navigationEnabled(previousButton.node(), snapshot && snapshot->paged && !location->previous.empty()));
      (void)app->tree().setEnabled(
        nextButton.node(), navigationEnabled(nextButton.node(), snapshot && snapshot->paged && snapshot->hasMore &&
                                                                  snapshot->nextCursor.has_value()));
      (void)app->tree().invalidate(rows, Invalidation::PAINT);
    }
  }

  std::expected<void, TreeError> ensureBrowser() {
    if (browser) {
      return {};
    }

    auto *executor = app->background();

    if (!executor) {
      message("Background service unavailable");
      return std::unexpected(TreeError::CLOSED);
    }

    const auto weak = weak_from_this();
    auto created = FileDialogBrowser::create(
      app->scheduler(), *executor, options, [weak](std::shared_ptr<const FileDialogListing> value) {
        if (const auto state = weak.lock(); state && state->live() && state->active) {
          try {
            state->receive(std::move(value));
          } catch (const std::bad_alloc &) {
            state->busy = false;
            state->message(statusText(FileDialogStatus::NO_MEMORY));
          }
        }
      });

    if (!created) {
      return std::unexpected(created.error());
    }

    browser = std::move(*created);
    return {};
  }

  std::expected<void, TreeError> request(const std::filesystem::path &path, bool select = false,
                                         std::optional<std::string_view> submittedDraft = std::nullopt,
                                         bool locations = false, std::optional<NavigationPoint> target = std::nullopt,
                                         Navigation navigation = Navigation::NEW_PATH, bool focusListing = false,
                                         bool replaceFilterDraft = true,
                                         std::optional<std::string_view> filterDraftAtAdmission = std::nullopt) {
    requestRefusal.reset();

    try {
      std::string expectedText;

      if (submittedDraft) {
        expectedText = *submittedDraft;
      } else {
        auto currentText = pathbar.text().get();

        if (!currentText) {
          return std::unexpected(treeCause(currentText.error()));
        }

        expectedText.swap(*currentText);
      }

      auto ready = ensureBrowser();

      if (!ready) {
        requestRefusal = ready.error();
        return ready;
      }

      auto nextLocation = std::make_unique<NavigationPoint>(target.value_or(NavigationPoint{}));
      auto nextHistory = history;

      if (!select) {
        if (!target) {
          nextLocation->directory = path;
          nextLocation->locations = locations;
          nextLocation->query.allFiles = allFiles;
        }

        if (navigation == Navigation::BACK) {
          if (!nextHistory.empty()) {
            nextHistory.pop_back();
          }
        } else if (navigation == Navigation::NEW_PATH && snapshot && !busy &&
                   (snapshot->status == FileDialogStatus::READY || snapshot->status == FileDialogStatus::TRUNCATED) &&
                   (snapshot->locations != locations || snapshot->directory != path)) {
          auto previous = *location;

          previous.directory = snapshot->directory;
          previous.locations = snapshot->locations;

          if (selectedSnapshot == snapshot && selectedToken) {
            const auto selected = std::ranges::find(snapshot->entries, selectedToken, &FileDialogEntry::token);

            if (selected != snapshot->entries.end()) {
              previous.selected = selected->path;
            }
          }

          if (nextHistory.size() == MAX_NAVIGATION_HISTORY) {
            nextHistory.erase(nextHistory.begin());
          }

          nextHistory.push_back(std::move(previous));
        }
      }

      std::string expectedFilterText;

      if (filterDraftAtAdmission) {
        expectedFilterText = *filterDraftAtAdmission;
      } else if (locations || select) {
        auto currentFilter = filterbar.text().get();

        if (!currentFilter) {
          return std::unexpected(treeCause(currentFilter.error()));
        }

        expectedFilterText.swap(*currentFilter);
      } else {
        expectedFilterText = nextLocation->query.filter;
      }

      auto nextRestoreSelection = nextLocation->selected;
      auto nextPendingSelection = select ? std::make_unique<const std::filesystem::path>(path) : nullptr;
      const auto nextNavigationFocus = app->router().focused().value_or(Node<Widget>{});
      const auto accepted = locations ? browser->requestLocations()
                            : select  ? browser->request(path, true, allFiles)
                                      : browser->requestPage(path, nextLocation->query);

      if (!accepted) {
        requestRefusal = accepted.error();
        message(accepted.error() == TreeError::NO_MEMORY     ? statusText(FileDialogStatus::NO_MEMORY)
                : accepted.error() == TreeError::WOULD_BLOCK ? statusText(FileDialogStatus::BUSY)
                                                             : statusText(FileDialogStatus::INVALID_PATH));
        return {};
      }

      if (!select) {
        // Every owning copy is staged before admission. Publication below only
        // exchanges pointer/vector/path/string storage and scalar intent.
        history.swap(nextHistory);
        location.swap(nextLocation);
        restoreSelection.swap(nextRestoreSelection);
        allFiles = location->query.allFiles;
      }

      pendingSelection.swap(nextPendingSelection);
      restoredFocus.reset();
      restoredFocusReady = false;
      keepRestoredPathDraft = false;
      listingPathbarText.swap(expectedText);
      listingFilterbarText.swap(expectedFilterText);
      focusRowsAfterRequest = !select && focusListing;
      navigationFocus = nextNavigationFocus;
      busy = true;
      selectedSnapshot.reset();
      selectedToken = 0;

      if (!select && !locations && replaceFilterDraft) {
        (void)filterbar.text(ProgrammaticChange::RESET_BASELINE).set(location->query.filter).result();
      }

      message(locations ? "Reading filesystem locations..." : "Reading directory metadata...");
      dirty();
      return {};
    } catch (const std::bad_alloc &) {
      requestRefusal = TreeError::NO_MEMORY;
      message(statusText(FileDialogStatus::NO_MEMORY));
      return {};
    } catch (const std::filesystem::filesystem_error &) {
      requestRefusal = TreeError::INVALID_ARGUMENT;
      message(statusText(FileDialogStatus::INVALID_PATH));
      return {};
    }
  }

  std::expected<void, TreeError> requestLocations() {
    return request({}, false, std::nullopt, true, std::nullopt, Navigation::NEW_PATH, true);
  }

  std::expected<void, TreeError> parent() try {
    if ((snapshot && snapshot->locations) || directory.empty()) {
      return {};
    }

    const auto parentDirectory = directory.parent_path();

    if (parentDirectory == directory) {
      return requestLocations();
    }

    const auto previous = std::ranges::find_if(history.rbegin(), history.rend(), [&](const NavigationPoint &point) {
      return !point.locations && point.directory == parentDirectory;
    });
    auto target = previous == history.rend() ? NavigationPoint{} : *previous;

    target.directory = parentDirectory;
    target.selected = directory;

    if (previous == history.rend()) {
      target.query.allFiles = allFiles;
    }

    return request(parentDirectory, false, std::nullopt, false, std::move(target), Navigation::NEW_PATH, true);
  } catch (const std::bad_alloc &) {

    message(statusText(FileDialogStatus::NO_MEMORY));
    return {};
  }

  /** @brief Restore the preceding accepted location without reconstructing a native identity from text.
   * @return Checked admission result; refusal preserves the current history and pending request.
   */
  std::expected<void, TreeError> back() try {
    if (busy || history.empty()) {
      return {};
    }

    auto target = history.back();
    const auto path = target.directory;
    const bool locations = target.locations;

    return request(path, false, std::nullopt, locations, std::move(target), Navigation::BACK, true);
  } catch (const std::bad_alloc &) {

    message(statusText(FileDialogStatus::NO_MEMORY));
    return {};
  }

  /** @brief Submit the visible filter against the entire current directory on the worker.
   * @param submittedDraft Input receipt borrowed only during this call; absent reads the idle filter editor.
   * @return Checked admission result; locations remain a small unfiltered virtual list.
   */
  std::expected<void, TreeError> filter(std::optional<std::string_view> submittedDraft = std::nullopt) try {
    if (busy || !snapshot || snapshot->locations || directory.empty()) {
      return {};
    }

    NavigationPoint target;

    target.directory = directory;
    target.query.allFiles = allFiles;

    if (submittedDraft) {
      // LineEdit still owns its delivery guard. Consume the owning receipt
      // rather than reentering that editor for a snapshot or mutation.
      target.query.filter = *submittedDraft;
    } else {
      auto text = filterbar.text().get();

      if (!text) {
        return std::unexpected(treeCause(text.error()));
      }

      target.query.filter = std::move(*text);
    }

    return request(directory, false, std::nullopt, false, std::move(target), Navigation::REPLACE, true, false);
  } catch (const std::bad_alloc &) {

    message(statusText(FileDialogStatus::NO_MEMORY));
    return {};
  }

  /** @brief Toggle suffix policy independently of the applied query and visible Find draft.
   * @return First-page admission result; refusal preserves the previous applied policy.
   */
  std::expected<void, TreeError> toggleTypes() try {
    if (busy || !snapshot || (directory.empty() && !snapshot->locations)) {
      return {};
    }

    auto draft = filterbar.text().get();

    if (!draft) {
      return std::unexpected(treeCause(draft.error()));
    }

    NavigationPoint target;

    target.directory = directory;
    target.locations = snapshot->locations;
    target.query.filter = location->query.filter;
    target.query.allFiles = !allFiles;
    const bool locations = target.locations;

    // Rebuild page one with the applied query, while retaining a possibly newer
    // unsubmitted editor value as the focus guard's separate admission baseline.
    return request(directory, false, std::nullopt, locations, std::move(target), Navigation::REPLACE, true, false,
                   *draft);
  } catch (const std::bad_alloc &) {

    message(statusText(FileDialogStatus::NO_MEMORY));
    return {};
  }

  /** @brief Move through bounded listing pages; First can restart after the reverse window is exhausted.
   * @param direction Zero restarts, positive advances, negative returns to a retained previous page.
   * @return Checked admission result; no path metadata executes on UI.
   */
  std::expected<void, TreeError> page(int direction) try {
    if (busy || !snapshot || !snapshot->paged || snapshot->locations) {
      return {};
    }

    auto target = *location;

    target.selected.clear();

    if (direction > 0) {
      if (!snapshot->hasMore || !snapshot->nextCursor) {
        return {};
      }

      if (target.previous.size() == MAX_PAGE_HISTORY) {
        target.previous.erase(target.previous.begin());
      }

      target.previous.push_back(target.query.after);
      target.query.after = snapshot->nextCursor;
      ++target.pageNumber;
    } else if (direction < 0) {
      if (target.previous.empty()) {
        return {};
      }

      target.query.after = target.previous.back();
      target.previous.pop_back();
      --target.pageNumber;
    } else {
      target.query.after.reset();
      target.previous.clear();
      target.pageNumber = 1;
    }

    return request(directory, false, std::nullopt, false, std::move(target), Navigation::REPLACE, true);
  } catch (const std::bad_alloc &) {

    message(statusText(FileDialogStatus::NO_MEMORY));
    return {};
  }

  void receive(std::shared_ptr<const FileDialogListing> value) {
    busy = false;

    if (value->status == FileDialogStatus::SELECTED) {
      // Own the result before dismissal: callbacks may remove the opener, scene or chooser.
      FileDialogResult result{value->directory};

      struct CompletionGuard {
        bool &flag;

        ~CompletionGuard() {
          flag = false;
        }
      };

      completing = true;
      CompletionGuard guard{completing};
      auto dismissed = dialog.dismiss().result();

      completing = false;

      if (!live()) {
        return;
      }

      const auto stillOpen = dialog.opened();

      if (stillOpen && *stillOpen) {
        // Precommit refusal retains the real modal and its usable completion route.
        active = true;
        message(!dismissed && treeCause(dismissed.error()) == TreeError::NO_MEMORY
                  ? statusText(FileDialogStatus::NO_MEMORY)
                  : "Cannot close chooser: retry or cancel");
        return;
      }

      active = false;

      if (browser) {
        (void)browser->cancel();
      }

      if (stillOpen && !*stillOpen) {
        // Observer errors may follow a committed dismissal; never reopen or replay that transaction.
        callback(std::move(result));
      }

      return;
    }

    pendingSelection.reset();
    snapshot = std::move(value);
    selectedSnapshot.reset();
    selectedToken = 0;

    bool untouchedDraft = true;

    if (snapshot->locations || !snapshot->directory.empty()) {
      if (!snapshot->locations) {
        directory = snapshot->directory;
      }

      try {
        auto currentText = pathbar.text().get();

        untouchedDraft = currentText && *currentText == listingPathbarText;

        if (untouchedDraft && !keepRestoredPathDraft) {
          auto native = snapshot->locations ? std::filesystem::path{} : directory;
          auto display = fileDialogDisplayPath(native);
          auto updated = pathbar.text(ProgrammaticChange::RESET_BASELINE).set(display).result();

          if (updated) {
            displayedNative.swap(native);
            displayedPath.swap(display);
          }
        }
      } catch (const std::bad_alloc &) {
        message(statusText(FileDialogStatus::NO_MEMORY));
      }
    }

    const auto policyCaption = options.mode == FileDialogMode::OPEN_FILE && !options.suffixes.empty()
                                 ? typesButton.text().set(fileTypesCaption(allFiles)).result()
                                 : std::expected<void, ManagedError>{};

    message(!policyCaption
              ? statusText(treeCause(policyCaption.error()) == TreeError::NO_MEMORY ? FileDialogStatus::NO_MEMORY
                                                                                    : FileDialogStatus::UNAVAILABLE)
            : snapshot->status == FileDialogStatus::READY ? (snapshot->entries.empty() ? "No matching items" : "")
                                                          : statusText(snapshot->status));
    if (focusRowsAfterRequest && untouchedDraft &&
        (snapshot->status == FileDialogStatus::READY || snapshot->status == FileDialogStatus::TRUNCATED) &&
        app->router().focused().value_or(Node<Widget>{}) == navigationFocus) {
      const auto currentFilter = filterbar.text().get();

      if (currentFilter && *currentFilter == listingFilterbarText) {
        (void)app->router().setFocus(rows);
      }
    }

    focusRowsAfterRequest = false;
    keepRestoredPathDraft = false;
    dirty();

    // Adaptive controls may still be hidden until the next arranged frame.
    // The layout preparation adapter consumes the saved semantic focus there.
  }

  void dismissed() {
    const bool notify = active && !completing;

    active = false;
    busy = false;
    focusRowsAfterRequest = false;
    restoredFocus.reset();
    restoredFocusReady = false;
    keepRestoredPathDraft = false;
    pendingSelection.reset();
    snapshot.reset();
    selectedSnapshot.reset();
    selectedToken = 0;

    if (browser) {
      (void)browser->cancel();
    }

    if (notify && live()) {
      callback({});
    }
  }

  std::expected<void, TreeError> open(const std::filesystem::path &start) {
    auto shown = dialog.open().result();

    if (!shown) {
      const auto actual = dialog.opened();

      if (!actual || !*actual) {
        return std::unexpected(treeCause(shown.error()));
      }

      // Focus notification can fail after opening committed. Keep the controller consistent with the modal.
      active = true;
      message("Chooser opened with a focus notification error");
    }

    active = true;
    history.clear();
    restoreSelection.clear();
    snapshot.reset();
    selectedSnapshot.reset();
    selectedToken = 0;

    auto clearedName = namebar.text(ProgrammaticChange::RESET_BASELINE).set("").result();

    if (!clearedName)
      return std::unexpected(treeCause(clearedName.error()));

    displayedName.clear();
    displayedNameNative.clear();

    if (browser) {
      (void)browser->cancel();
    }

    const auto &candidate = start.empty() ? (directory.empty() ? options.initialDirectory : directory) : start;

    auto accepted = request(candidate);

    if (accepted && live() && active)
      (void)app->router().setFocus(rows);

    return accepted;
  }

  std::expected<void, TreeError> cancel() {
    auto dismissedResult = dialog.dismiss().result();

    return dismissedResult ? std::expected<void, TreeError>{} : std::unexpected(treeCause(dismissedResult.error()));
  }

  std::expected<void, TreeError> typed(bool select = false) {
    auto text = pathbar.text().get();

    if (!text) {
      return std::unexpected(treeCause(text.error()));
    }

    return requestDraft(*text, select);
  }

  std::expected<void, TreeError> requestDraft(std::string_view text, bool select = false) {
    try {
      return request(text == displayedPath ? displayedNative : typedPath(text), select, text);
    } catch (const std::filesystem::filesystem_error &) {
      message(statusText(FileDialogStatus::INVALID_PATH));
      return {};
    }
  }

  std::expected<void, TreeError> activate(const std::shared_ptr<const FileDialogListing> &prepared,
                                          std::uint64_t token) {
    if (busy || !browser) {
      return {};
    }

    auto currentText = pathbar.text().get();

    if (!currentText) {
      return std::unexpected(treeCause(currentText.error()));
    }

    if (prepared == snapshot && prepared == browser->listing()) {
      const auto selected = std::ranges::find(prepared->entries, token, &FileDialogEntry::token);

      if (selected != prepared->entries.end()) {
        return selected->directory
                 ? request(selected->path, false, std::nullopt, false, std::nullopt, Navigation::NEW_PATH, true)
                 : request(selected->path, true);
      }
    }

    auto accepted = browser->activate(prepared, token, allFiles);

    if (!accepted) {
      message(accepted.error() == TreeError::NO_MEMORY ? statusText(FileDialogStatus::NO_MEMORY)
                                                       : "Listing changed: choose a visible entry again");
      return {};
    }

    listingPathbarText.swap(*currentText);
    busy = true;
    selectedSnapshot.reset();
    selectedToken = 0;
    message("Checking selected path...");
    dirty();
    return {};
  }

  std::expected<void, TreeError> acceptCurrentDirectory() {
    if (!active || busy || options.mode != FileDialogMode::SELECT_DIRECTORY || !browser || !snapshot ||
        snapshot != browser->listing() || snapshot->locations || snapshot->directory.empty() ||
        (snapshot->status != FileDialogStatus::READY && snapshot->status != FileDialogStatus::TRUNCATED)) {
      return {};
    }

    return request(snapshot->directory, true);
  }

  /** @brief Validate the explicit Name candidate or activate the retained row.
   * @return Checked editor/admission failure; filesystem type validation remains on the worker.
   */
  std::expected<void, TreeError> accept() {
    if (busy)
      return {};

    auto name = namebar.text().get();

    if (!name)
      return std::unexpected(treeCause(name.error()));

    // Several inputs may share one scheduler dispatch before service/prepared.
    // An untouched generated Name follows the current row, not its older caption.
    const bool currentRow =
      snapshot && selectedSnapshot == snapshot && browser && browser->listing() == snapshot &&
      std::ranges::find(snapshot->entries, selectedToken, &FileDialogEntry::token) != snapshot->entries.end();

    return name->empty() || (*name == displayedName && currentRow) ? acceptSelection() : acceptName(*name);
  }

  /** @brief Activate the retained row when no explicit Name candidate is present.
   * @return Checked native selection/navigation admission, without label-derived identity.
   */
  std::expected<void, TreeError> acceptSelection() {
    if (busy) {
      return {};
    }

    if (selectedSnapshot && selectedToken && browser && browser->listing() == selectedSnapshot) {
      const auto found = std::ranges::find(selectedSnapshot->entries, selectedToken, &FileDialogEntry::token);

      if (found != selectedSnapshot->entries.end()) {
        if (found->directory && options.mode == FileDialogMode::OPEN_FILE) {
          return activate(selectedSnapshot, selectedToken);
        }

        return request(found->path, true);
      }
    }

    if (options.mode == FileDialogMode::SELECT_DIRECTORY) {
      message("Choose a folder or use Current folder");
      return {};
    }

    return typed();
  }
};

/** @brief Immutable continuation values; deliberately excludes UI identities and worker ownership. */
struct FileDialogCheckpointData {
  FileDialogOptions policy;                  ///< Resource/suffix/mode compatibility; initial and Home paths may change.
  FileDialogState::NavigationPoint location; ///< Applied directory, query, page, viewport and native selection.
  std::vector<FileDialogState::NavigationPoint> history; ///< Bounded independent navigation values.
  std::filesystem::path directory;       ///< Last resolved directory while a newer request may still be pending.
  std::filesystem::path displayedNative; ///< Authority paired with the last programmatically displayed Path text.
  std::string displayedPath; ///< Presentation paired with displayedNative, never parsed as filesystem authority.
  std::string pathDraft, filterDraft; ///< Exact editor drafts, independent of the applied query.
  /// Authority paired with the last programmatically published Name.
  std::filesystem::path displayedNameNative;
  /// Independent candidate mapping and latest unsubmitted text.
  std::string displayedName, nameDraft;
  std::optional<std::filesystem::path>
    pendingSelection;                                   ///< Accepted existing-object check to replay on a fresh worker.
  FileDialogFocusRole focus{FileDialogFocusRole::PATH}; ///< Semantic focus, including pending navigation intent.
};

std::expected<std::shared_ptr<const FileDialogCheckpointData>, TreeError> FileDialogState::checkpoint() const try {
  const auto opened = dialog.opened();

  if (!opened) {
    return std::unexpected(treeCause(opened.error()));
  }

  if (!active || !*opened) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  auto pathDraft = pathbar.text().get();
  auto filterDraft = filterbar.text().get();
  auto nameDraft = namebar.text().get();
  const auto focused = app->router().focused();

  if (!pathDraft || !filterDraft || !nameDraft || !focused) {
    return std::unexpected(!pathDraft     ? treeCause(pathDraft.error())
                           : !filterDraft ? treeCause(filterDraft.error())
                           : !nameDraft   ? treeCause(nameDraft.error())
                                          : focused.error());
  }

  if (!live() || !active) {
    return std::unexpected(TreeError::CLOSED);
  }

  auto data = std::make_shared<FileDialogCheckpointData>();

  data->policy = options;
  data->location = *location;

  if (!busy && snapshot &&
      (snapshot->status == FileDialogStatus::READY || snapshot->status == FileDialogStatus::TRUNCATED)) {
    // Completed metadata owns the resolved native directory. A relative input
    // spelling must not be reinterpreted under a later process working directory.
    data->location.directory = snapshot->directory;
    data->location.locations = snapshot->locations;
  }

  data->history = history;
  data->directory = directory;
  data->displayedNative = displayedNative;
  data->displayedPath = displayedPath;
  data->pathDraft.swap(*pathDraft);
  data->filterDraft.swap(*filterDraft);
  data->nameDraft.swap(*nameDraft);
  data->displayedNameNative = displayedNameNative;
  data->displayedName = displayedName;
  data->focus = focusRole(*focused);

  if (!busy && snapshot && selectedSnapshot == snapshot && selectedToken) {
    const auto selected = std::ranges::find(snapshot->entries, selectedToken, &FileDialogEntry::token);

    if (selected != snapshot->entries.end()) {
      data->location.selected = selected->path;
    }
  }

  if (pendingSelection) {
    data->pendingSelection = *pendingSelection;
  }

  if (restoredFocus && *focused == restoredFocusOrigin && data->pathDraft == restoredPathBaseline &&
      data->filterDraft == restoredFilterBaseline && data->nameDraft == restoredNameBaseline) {
    data->focus = *restoredFocus;
  } else if (busy && focusRowsAfterRequest && *focused == navigationFocus && data->pathDraft == listingPathbarText &&
             data->filterDraft == listingFilterbarText) {
    data->focus = FileDialogFocusRole::ROWS;
  }

  return std::shared_ptr<const FileDialogCheckpointData>(std::move(data));
} catch (const std::bad_alloc &) {

  return std::unexpected(TreeError::NO_MEMORY);
}

std::expected<void, TreeError> FileDialogState::resume(const FileDialogCheckpointData &checkpoint) try {
  const auto opened = dialog.opened();

  if (!opened) {
    return std::unexpected(treeCause(opened.error()));
  }

  const auto &policy = checkpoint.policy;

  if (active || *opened || policy.mode != options.mode || policy.suffixes != options.suffixes ||
      policy.maxEntries != options.maxEntries || policy.maxVisitedEntries != options.maxVisitedEntries ||
      policy.maxPathUnits != options.maxPathUnits || policy.maxRetainedBytes != options.maxRetainedBytes) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  // Stage every owning value before admitting a new worker generation. A
  // checkpoint may outlive its old scene and may be reused by its caller.
  auto staged = std::make_unique<FileDialogCheckpointData>(checkpoint);
  auto restoredHistory = staged->history;
  auto restoredLocation = std::make_unique<NavigationPoint>(staged->location);
  auto pathBaseline = staged->pathDraft;
  auto filterBaseline = staged->filterDraft;
  auto nameBaseline = staged->nameDraft;
  const auto target = staged->pendingSelection ? *staged->pendingSelection : staged->location.directory;
  const bool select = staged->pendingSelection.has_value();
  const bool locations = !select && staged->location.locations;
  const bool preserveDraft = staged->pathDraft != staged->displayedPath;
  const auto role = staged->focus;
  auto restoredPath = pathbar.text(ProgrammaticChange::RESET_BASELINE).set(staged->pathDraft).result();

  if (!restoredPath) {
    return std::unexpected(treeCause(restoredPath.error()));
  }

  auto restoredFilter = filterbar.text(ProgrammaticChange::RESET_BASELINE).set(staged->filterDraft).result();

  if (!restoredFilter) {
    return std::unexpected(treeCause(restoredFilter.error()));
  }

  auto restoredName = namebar.text(ProgrammaticChange::RESET_BASELINE).set(staged->nameDraft).result();

  if (!restoredName)
    return std::unexpected(treeCause(restoredName.error()));

  // The target chooser is closed. Hidden owned values may be replaced, but no
  // modal, callback or visible selection is published on admission refusal.
  history.swap(restoredHistory);
  directory.swap(staged->directory);
  displayedNative.swap(staged->displayedNative);
  displayedPath.swap(staged->displayedPath);
  displayedNameNative.swap(staged->displayedNameNative);
  displayedName.swap(staged->displayedName);
  snapshot.reset();
  selectedSnapshot.reset();
  selectedToken = 0;
  allFiles = staged->location.query.allFiles;

  auto requested = request(target, select, staged->pathDraft, locations, std::move(staged->location),
                           Navigation::REPLACE, false, false);

  if (!requested || requestRefusal) {
    return std::unexpected(!requested ? requested.error() : *requestRefusal);
  }

  if (select) {
    // Selection admission preserves the browse location in the ordinary
    // request path; import it only after that request has actually committed.
    location.swap(restoredLocation);
  }

  keepRestoredPathDraft = preserveDraft;
  restoredFocus = role;
  restoredFocusReady = false;
  restoredPathBaseline.swap(pathBaseline);
  restoredFilterBaseline.swap(filterBaseline);
  restoredNameBaseline.swap(nameBaseline);
  active = true;
  auto shown = dialog.open().result();

  if (!shown) {
    const auto actual = dialog.opened();

    if (!actual || !*actual) {
      active = false;
      busy = false;
      restoredFocus.reset();
      restoredFocusReady = false;
      if (browser) {
        (void)browser->cancel();
      }

      return std::unexpected(treeCause(shown.error()));
    }

    // A focus notification can fail after opening committed, as for open().
    message("Chooser restored with a focus notification error");
  }

  if (!live()) {
    return std::unexpected(TreeError::CLOSED);
  }

  if (!active || !dialog.opened().value_or(false)) {
    return {};
  }

  dirty();

  if (auto focused = app->router().setFocus(focusNode(role)); !focused) {
    (void)app->router().setFocus(cancelButton.node());
  }

  if (!live()) {
    return std::unexpected(TreeError::CLOSED);
  }

  restoredFocusOrigin = app->router().focused().value_or(Node<Widget>{});

  return {};
} catch (const std::bad_alloc &) {

  return std::unexpected(TreeError::NO_MEMORY);
}

class FileDialogRows final : public SizedWidget {
public:
  FileDialogRows(std::shared_ptr<FileDialogState> state, WidthPolicy policy)
      : SizedWidget({.width = {.minimum = 1, .preferred = LIST_COLUMNS, .mode = SizeMode::FLEX},
                     .height = {.minimum = 1, .preferred = 1, .maximum = MAX_LIST_ROWS}}),
        state_(std::move(state)), policy_(policy) {
  }

  void unmount() override {
    state_->active = false;

    if (state_->browser) {
      (void)state_->browser->cancel();
      state_->browser.reset();
    }
  }

  std::expected<CellSize, TreeError> measure(CellSize available) override {
    const auto count = state_->snapshot ? state_->snapshot->entries.size() : 0;
    const auto height = static_cast<int>(std::min<std::size_t>(MAX_LIST_ROWS, std::max<std::size_t>(1, count)));

    return CellSize{std::max(1, std::min(LIST_COLUMNS, available.width)),
                    std::max(1, std::min(height, available.height))};
  }

  std::expected<void, TreeError> arrange(CellRect local) override {
    auto bounds = CellRect::from({}, local.size());

    if (!bounds) {
      return std::unexpected(TreeError::INVALID_GEOMETRY);
    }

    bounds_ = *bounds;
    return {};
  }

  std::expected<std::string, TreeError> prepare(bool focused, CellSize viewport) {
    try {
      const auto candidate = state_->snapshot;
      const bool changed = prepared_ != candidate;
      const auto count = candidate ? candidate->entries.size() : 0;
      auto cursor = candidate
                      ? selectionIndex(*candidate, changed ? 0 : cursor_, changed ? &state_->restoreSelection : nullptr)
                      : 0;
      auto first = changed ? state_->location->firstVisible : first_;
      const auto height = static_cast<std::size_t>(std::max(1, viewport.height));

      if (cursor < first) {
        first = cursor;
      }

      if (cursor >= first + height) {
        first = cursor - height + 1;
      }

      std::vector<PreparedRow> rows;

      rows.reserve(std::min(height, count));

      for (std::size_t index = first; index < count && rows.size() < height; ++index) {
        const auto &entry = candidate->entries[index];
        auto caption = GraphemeText::from((entry.directory ? "+ " : "  ") + entry.label, policy_);

        if (!caption) {
          caption = GraphemeText::from("[name exceeds display limits]", policy_);
        }

        if (!caption) {
          return std::unexpected(TreeError::INVALID_ARGUMENT);
        }

        const auto width = std::max(0, viewport.width);
        const auto nameWidth = std::max(0, width - (state_->widePlaces ? TYPE_COLUMNS + 1 : 0));

        if (caption->measure() > nameWidth) {
          auto ellipsis = GraphemeText::from("…", policy_);

          if (!ellipsis || ellipsis->measure() != 1) {
            ellipsis = GraphemeText::from(".", policy_);
          }

          if (!ellipsis) {
            return std::unexpected(TreeError::INVALID_ARGUMENT);
          }

          const auto prefix = caption->clipPrefix(std::max(0, nameWidth - ellipsis->measure()));
          std::string clipped(caption->bytes().substr(0, prefix.byte_end));

          if (nameWidth >= ellipsis->measure()) {
            clipped.append(ellipsis->bytes());
          }

          caption = GraphemeText::from(clipped, policy_);

          if (!caption) {
            return std::unexpected(TreeError::INVALID_ARGUMENT);
          }
        }

        if (state_->widePlaces) {
          auto type = entry.directory ? std::string("Folder") : fileDialogDisplayPath(entry.path.extension());

          if (type.empty())
            type = "File";

          const auto kind = GraphemeText::from(type, policy_);

          if (!kind)
            return std::unexpected(TreeError::INVALID_ARGUMENT);

          std::string text(caption->bytes());

          text.append(static_cast<std::size_t>(std::max(0, nameWidth - caption->measure()) + 1), ' ');
          text.append(kind->bytes().substr(0, kind->clipPrefix(TYPE_COLUMNS).byte_end));
          caption = GraphemeText::from(text, policy_);

          if (!caption)
            return std::unexpected(TreeError::INVALID_ARGUMENT);
        }

        rows.push_back({entry.token, index, *caption});
      }

      // Commit one coherent presentation. Allocation failure preserves the old snapshot/token mapping.
      visible_.swap(rows);
      prepared_ = candidate;
      cursor_ = cursor;
      first_ = first;
      focused_ = focused;

      if (changed) {
        lastClickToken_ = 0;
        if (candidate && !state_->busy) {
          state_->restoreSelection.clear();
        }
      }

      auto position =
        state_->multiplePages()
          ? std::format("Page {} | {}-{} / {}{}", state_->location->pageNumber, count ? first_ + 1 : 0,
                        std::min(first_ + height, count), count, candidate && candidate->hasMore ? "+" : "")
        : count <= height ? std::format("{} item{}", count, count == 1 ? "" : "s")
                          : std::format("Rows {}-{} of {}", first_ + 1, std::min(first_ + height, count), count);

      if (!state_->busy) {
        state_->location->firstVisible = first_;
      }

      if (count && !state_->busy) {
        state_->selectedSnapshot = prepared_;
        state_->selectedToken = prepared_->entries[cursor_].token;
      }

      return std::expected<std::string, TreeError>(std::in_place, std::move(position));
    } catch (const std::bad_alloc &) {
      state_->selectedSnapshot.reset();
      state_->selectedToken = 0;
      return std::unexpected(TreeError::NO_MEMORY);
    }
  }

  ComputedStyle styleDefaults() const override {
    ComputedStyle result;

    result.normal = LIST_STYLE.normal;
    result.focused = LIST_STYLE.focused;
    result.selected = PRIMARY_STYLE.normal;

    return result;
  }

  std::expected<void, TreeError> paint(PaintContext &context) override {
    const auto computed = computedStyle();
    const auto normal = computed ? computed->normal : CellStyle{};
    auto selected = computed ? computed->selected : CellStyle{.bold = true, .underline = true};

    selected.underline = selected.underline || focused_;

    const std::array<RenderCommand, 1> fill{FillCommand{bounds_, bounds_, normal}};
    auto result = context.submit(fill);

    if (!result) {
      return result;
    }

    for (std::size_t row = 0; row < visible_.size(); ++row) {
      const auto &entry = visible_[row];
      const auto style = entry.index == cursor_ ? selected : normal;
      const auto rowBounds = CellRect::from({0, static_cast<std::int32_t>(row)}, {bounds_.size().width, 1});

      if (!rowBounds) {
        return std::unexpected(TreeError::INVALID_GEOMETRY);
      }

      const std::array<RenderCommand, 1> rowFill{FillCommand{*rowBounds, bounds_, style}};

      result = context.submit(rowFill);

      if (!result) {
        return result;
      }

      const std::array<RenderCommand, 1> text{
        TextCommand{{0, static_cast<std::int32_t>(row)}, entry.text, bounds_, style}};

      result = context.submit(text);

      if (!result) {
        return result;
      }
    }

    return {};
  }

  std::expected<EventReply, TreeError> event(const RoutedEvent &event) {
    if (const auto *key = std::get_if<KeyEvent>(&event);
        key && (key->key == InputKey::PAGE_UP || key->key == InputKey::PAGE_DOWN)) {
      const auto count = prepared_ ? prepared_->entries.size() : 0;
      const auto page = static_cast<std::size_t>(std::max(1, bounds_.size().height));

      if (count) {
        cursor_ = key->key == InputKey::PAGE_UP ? cursor_ - std::min(cursor_, page)
                                                : cursor_ + std::min(page, count - 1 - cursor_);
      }

      if (count && !state_->busy) {
        state_->selectedSnapshot = prepared_;
        state_->selectedToken = prepared_->entries[cursor_].token;
      }

      lastClickToken_ = 0;
      state_->dirty();

      return EventReply::HANDLED;
    }

    if (const auto *action = std::get_if<ActionEvent>(&event)) {
      if (action->modifiers.alt) {
        return EventReply::IGNORED;
      }

      if (action->action == portals::Action::ACTIVATE) {
        if (prepared_ && cursor_ < prepared_->entries.size()) {
          (void)state_->activate(prepared_, prepared_->entries[cursor_].token);
        }

        return EventReply::HANDLED;
      }

      if (action->action == portals::Action::MOVE_UP || action->action == portals::Action::MOVE_DOWN ||
          action->action == portals::Action::MOVE_HOME || action->action == portals::Action::MOVE_END) {
        const auto count = prepared_ ? prepared_->entries.size() : 0;

        if (count) {
          if (action->action == portals::Action::MOVE_HOME) {
            cursor_ = 0;
          } else if (action->action == portals::Action::MOVE_END) {
            cursor_ = count - 1;
          } else if (action->action == portals::Action::MOVE_UP) {
            cursor_ -= cursor_ > 0 ? 1 : 0;
          } else {
            cursor_ = std::min(cursor_ + 1, count - 1);
          }
        }

        if (count && !state_->busy) {
          state_->selectedSnapshot = prepared_;
          state_->selectedToken = prepared_->entries[cursor_].token;
        }

        lastClickToken_ = 0;
        state_->dirty();
        return EventReply::HANDLED;
      }
    }

    if (const auto *mouse = std::get_if<MouseInputEvent>(&event)) {
      if (mouse->action == MouseAction::SCROLL) {
        return this->event(
          ActionEvent{mouse->button == MouseButton::WHEEL_UP ? portals::Action::MOVE_UP : portals::Action::MOVE_DOWN});
      }

      if (mouse->button == MouseButton::LEFT && mouse->action == MouseAction::PRESS) {
        const auto geometry = state_->app->tree().inspect(state_->rows);

        if (!geometry || !geometry->geometry.valid) {
          return EventReply::HANDLED;
        }

        const auto localRow = mouse->row - geometry->geometry.surface.origin().y;

        if (localRow >= 0 && static_cast<std::size_t>(localRow) < visible_.size()) {
          const auto &row = visible_[static_cast<std::size_t>(localRow)];
          const auto now = state_->app->now();
          constexpr SchedulerTime DOUBLE_CLICK_MS = 400;
          const bool doubleClick =
            row.token == lastClickToken_ && now >= lastClickTime_ && now - lastClickTime_ <= DOUBLE_CLICK_MS;

          cursor_ = row.index;
          lastClickToken_ = row.token;
          lastClickTime_ = now;
          state_->selectedSnapshot = prepared_;
          state_->selectedToken = row.token;

          if (doubleClick) {
            lastClickToken_ = 0;
            (void)state_->activate(prepared_, row.token);
          }

          state_->dirty();
        }

        return EventReply::HANDLED;
      }
    }

    return EventReply::IGNORED;
  }

private:
  struct PreparedRow {
    ~PreparedRow() = default;
    std::uint64_t token;
    std::size_t index;
    GraphemeText text;
  };

  std::shared_ptr<FileDialogState> state_;
  WidthPolicy policy_;
  std::shared_ptr<const FileDialogListing> prepared_;
  std::vector<PreparedRow> visible_;
  CellRect bounds_;
  std::size_t cursor_{};
  std::size_t first_{};
  std::uint64_t lastClickToken_{};
  SchedulerTime lastClickTime_{};
  bool focused_{};
};

// onPrepare runs before the first layout and cannot supply a new dialog's row
// viewport. This adapter shares the completed preliminary layout with the other
// managed views; no extra input, timer or dirty-frame retry is needed.
class FileDialogRowsPreparation final : public SceneActivity {
public:
  FileDialogRowsPreparation(ManagedScene &scene, Node<FileDialogRows> rows, std::weak_ptr<FileDialogState> state)
      : app_(&SceneAccess::application(scene)), rows_(rows), state_(std::move(state)),
        lifetime_(Access::lifetime(scene)), policy_(scene.widthPolicy()) {
  }

  bool active() const noexcept override {
    return !closed_ && !lifetime_.expired() && !state_.expired();
  }

  void service() noexcept override {
    prepareOwnedPresentation();
  }

  /** @brief Synchronize owning editor values before layout preparation enters its guarded phase. */
  void prepared() noexcept override {
    prepareOwnedPresentation();
  }

  void cancel() noexcept override {
    closed_ = true;
  }

  bool requiresPreparedLayout() const noexcept override {
    return true;
  }

  void layoutPrepared(const LayoutSnapshot &layout) noexcept override {
    const auto state = state_.lock();

    if (!active() || !state || !state->live() || !state->active) {
      return;
    }

    try {
      const auto body = layout.geometry(state->body);

      if (!body) {
        fail(*state, body.error());
        return;
      }

      const bool wide = body->geometry.surface.size().width >= PLACES_MIN_COLUMNS;
      const auto count = state->snapshot ? state->snapshot->entries.size() : 0;
      const auto height = static_cast<int>(std::min<std::size_t>(MAX_LIST_ROWS, std::max<std::size_t>(1, count)));
      const bool paging = state->multiplePages();
      const auto surface = layout.viewport(state->dialog.node());

      if (!surface) {
        fail(*state, surface.error());

        return;
      }

      std::expected<CellSize, TreeError> panel = std::unexpected(TreeError::INVALID_GEOMETRY);
      const auto inspected = app_->tree().read(state->dialog.node(), [&](const Dialog &dialog) {
        panel = dialog.childAvailable(*surface);
      });

      if (!inspected || !panel) {
        fail(*state, !inspected ? inspected.error() : panel.error());

        return;
      }

      const auto browserHeight = std::max(std::min(height, MIN_GROUPED_LIST_ROWS) + (wide ? 1 : 0), wide ? 3 : 1);
      const bool selectionOptions =
        state->options.mode == FileDialogMode::SELECT_DIRECTORY || !state->options.suffixes.empty();
      const int controlRows = CHROME_ROWS + (selectionOptions ? 1 : 0) + (paging ? 1 : 0);
      const bool sectionGaps = panel->height >= controlRows + browserHeight + SECTION_GAP_ROWS;
      bool changed{};

      if (sectionGaps != state->sectionGapsVisible) {
        const auto navigation = app_->tree().setVisible(state->navigationGap.node(), sectionGaps);
        const auto footer = app_->tree().setVisible(state->footerGap.node(), sectionGaps);

        if (!navigation || !footer) {
          fail(*state, !navigation ? navigation.error() : footer.error());

          return;
        }

        state->sectionGapsVisible = sectionGaps;
        changed = true;
      }

      if (wide != state->widePlaces) {
        const auto focused = app_->router().focused().value_or(Node<Widget>{});
        const auto role = state->focusRole(focused);
        const bool placeFocus = focused == state->homeButton.node() || focused == state->compactHomeButton.node() ||
                                focused == state->locationsButton.node() ||
                                focused == state->compactLocationsButton.node();
        auto shown = app_->tree().setVisible(state->places.node(), wide);
        auto compact = app_->tree().setVisible(state->compactPlaces.node(), !wide);
        auto type = app_->tree().setVisible(state->typeHeading.node(), wide);
        auto heading = app_->tree().setVisible(state->fileHeading.node(), wide);

        if (!shown || !compact || !type || !heading) {
          fail(*state, !shown ? shown.error() : !compact ? compact.error() : !type ? type.error() : heading.error());
          return;
        }

        state->widePlaces = wide;

        if (placeFocus) {
          const bool pendingOrigin = state->restoredFocus && focused == state->restoredFocusOrigin;

          (void)app_->router().setFocus(state->focusNode(role));

          if (state->live() && state->active && pendingOrigin)
            state->restoredFocusOrigin = app_->router().focused().value_or(Node<Widget>{});
        }

        if (!state->live() || !state->active)
          return;

        changed = true;
      }

      if (height != state->listHeight) {
        auto sized = setSizePolicy(app_->tree(), rows_,
                                   {.width = {.minimum = 1, .preferred = LIST_COLUMNS, .mode = SizeMode::FLEX},
                                    .height = {.minimum = 1, .preferred = height, .maximum = MAX_LIST_ROWS}});

        if (!sized) {
          fail(*state, sized.error());
          return;
        }

        state->listHeight = height;
        changed = true;
      }

      if (paging != state->pagerVisible) {
        const auto focused = app_->router().focused().value_or(Node<Widget>{});
        const bool pagerFocus = app_->tree().contains(state->pager.node(), focused).value_or(false);
        auto shown = app_->tree().setVisible(state->pager.node(), paging);

        if (!shown) {
          fail(*state, shown.error());
          return;
        }

        state->pagerVisible = paging;

        if (!paging && pagerFocus) {
          const bool pendingOrigin = state->restoredFocus && focused == state->restoredFocusOrigin;

          (void)app_->router().setFocus(rows_);

          if (state->live() && state->active && pendingOrigin)
            state->restoredFocusOrigin = app_->router().focused().value_or(Node<Widget>{});
        }

        if (!state->live() || !state->active)
          return;

        changed = true;
      }

      if (changed || !state->live() || !state->active)
        return;

      const auto viewport = layout.viewport(rows_);

      if (!viewport) {
        fail(*state, viewport.error());
        return;
      }

      // Hidden content has no viewport yet. Preserve its native selection and
      // scroll position until the opening layout offers actual row cells.
      if (viewport->width <= 0 || viewport->height <= 0) {
        return;
      }

      if (!state->busy && state->snapshot && state->restoredFocus &&
          (state->snapshot->status == FileDialogStatus::READY ||
           state->snapshot->status == FileDialogStatus::TRUNCATED)) {
        const auto role = *state->restoredFocus;
        const bool ready = state->restoredFocusReady;

        state->restoredFocus.reset();
        state->restoredFocusReady = false;

        if (ready && app_->router().focused().value_or(Node<Widget>{}) == state->restoredFocusOrigin) {
          const auto restored = app_->router().setFocus(state->focusNode(role));

          if (!state->live() || !state->active)
            return;

          if (!restored)
            (void)app_->router().setFocus(state->cancelButton.node());
        }

        if (!state->live() || !state->active)
          return;
      }

      const auto focused = app_->router().focused();

      if (!state->live() || !state->active) {
        return;
      }

      if (!focused) {
        fail(*state, focused.error());
        return;
      }

      std::expected<std::string, TreeError> position = std::unexpected(TreeError::WOULD_BLOCK);
      auto edited = app_->tree().edit(rows_, [&](FileDialogRows &rows) {
        position = rows.prepare(*focused == rows_, *viewport);
      });

      if (!edited || !position) {
        fail(*state, !edited ? edited.error() : position.error());
        return;
      }

      auto text = GraphemeText::from(*position, policy_);

      if (!text) {
        fail(*state, TreeError::INVALID_ARGUMENT);
        return;
      }

      // The rows borrow has ended. A changed fixed-height caption requests one
      // normal layout repeat; equal text is a no-op, so the pass converges.
      auto published = setControlText(app_->tree(), state->positionLabel, std::move(*text));

      if (!published) {
        fail(*state, published.error());
      }
    } catch (const std::bad_alloc &) {
      fail(*state, TreeError::NO_MEMORY);
    } catch (...) {
      fail(*state, TreeError::CALLBACK_FAILED);
    }
  }

private:
  void prepareOwnedPresentation() noexcept {
    const auto state = state_.lock();

    if (!active() || !state || !state->live() || !state->active || state->busy || !state->browser)
      return;

    // Both service and prepared run outside ManagedScene's preparation guard.
    // Pin the exact current worker generation before borrowing any entry path.
    const auto snapshot = state->snapshot;

    if (!snapshot || snapshot != state->browser->listing() ||
        (snapshot->status != FileDialogStatus::READY && snapshot->status != FileDialogStatus::TRUNCATED))
      return;

    try {
      if (state->restoredFocus) {
        const auto path = state->pathbar.text().get();
        const auto filter = state->filterbar.text().get();
        const auto name = state->namebar.text().get();
        const auto focused = app_->router().focused();

        if (!state->live() || !state->active)
          return;

        if (!path || !filter || !name || !focused) {
          state->restoredFocusReady = false;
          fail(*state, !path     ? treeCause(path.error())
                       : !filter ? treeCause(filter.error())
                       : !name   ? treeCause(name.error())
                                 : focused.error());

          return;
        }

        state->restoredFocusReady = *path == state->restoredPathBaseline && *filter == state->restoredFilterBaseline &&
                                    *name == state->restoredNameBaseline && *focused == state->restoredFocusOrigin;
      }

      if (!state->live() || !state->active || state->busy || state->snapshot != snapshot ||
          state->browser->listing() != snapshot)
        return;

      std::size_t fallback{};

      if (state->selectedSnapshot == snapshot) {
        const auto selected = std::ranges::find(snapshot->entries, state->selectedToken, &FileDialogEntry::token);

        if (selected != snapshot->entries.end())
          fallback = static_cast<std::size_t>(selected - snapshot->entries.begin());
      }

      const auto cursor =
        selectionIndex(*snapshot, fallback, state->selectedSnapshot == snapshot ? nullptr : &state->restoreSelection);
      const auto selected = snapshot->entries.empty() ? nullptr : &snapshot->entries[cursor];
      const auto named = state->publishName(selected);

      if (!named)
        fail(*state, named.error());
    } catch (const std::bad_alloc &) {
      fail(*state, TreeError::NO_MEMORY);
    } catch (...) {
      fail(*state, TreeError::CALLBACK_FAILED);
    }
  }

  void fail(FileDialogState &state, TreeError error) noexcept {
    if (!state.live()) {
      return;
    }

    try {
      auto text = GraphemeText::from(error == TreeError::NO_MEMORY ? statusText(FileDialogStatus::NO_MEMORY)
                                                                   : "Cannot prepare directory view; retry or cancel",
                                     policy_);

      if (text) {
        (void)setControlText(app_->tree(), state.status.node(), std::move(*text));
      }
    } catch (...) {
      // A refused error caption must not escape the scene activity boundary.
    }
  }

  Application *app_;
  Node<FileDialogRows> rows_;
  std::weak_ptr<FileDialogState> state_;
  std::weak_ptr<const void> lifetime_;
  WidthPolicy policy_;
  bool closed_{};
};
} // namespace portals::ui::detail

namespace portals::ui {
FileDialog::FileDialog() : binding_(std::make_shared<detail::FileDialogBinding>()) {
}

std::expected<void, TreeError> FileDialog::open(const std::filesystem::path &startDirectory) const {
  if (!binding_) {
    return std::unexpected(TreeError::CLOSED);
  }

  if (binding_->owner != std::this_thread::get_id()) {
    return std::unexpected(TreeError::WRONG_THREAD);
  }

  const auto state = binding_->state.lock();

  return state && state->live() ? state->open(startDirectory) : std::unexpected(TreeError::CLOSED);
}

std::expected<FileDialogCheckpoint, TreeError> FileDialog::checkpoint() const {
  if (!binding_) {
    return std::unexpected(TreeError::CLOSED);
  }

  if (binding_->owner != std::this_thread::get_id()) {
    return std::unexpected(TreeError::WRONG_THREAD);
  }

  const auto state = binding_->state.lock();

  if (!state || !state->live()) {
    return std::unexpected(TreeError::CLOSED);
  }

  auto captured = state->checkpoint();

  if (!captured) {
    return std::unexpected(captured.error());
  }

  FileDialogCheckpoint value;

  value.data_ = std::move(*captured);

  return value;
}

std::expected<void, TreeError> FileDialog::resume(const FileDialogCheckpoint &checkpoint) const {
  if (!binding_) {
    return std::unexpected(TreeError::CLOSED);
  }

  if (binding_->owner != std::this_thread::get_id()) {
    return std::unexpected(TreeError::WRONG_THREAD);
  }

  const auto state = binding_->state.lock();

  if (!state || !state->live()) {
    return std::unexpected(TreeError::CLOSED);
  }

  return checkpoint.data_ ? state->resume(*checkpoint.data_) : std::unexpected(TreeError::INVALID_ARGUMENT);
}

std::expected<void, TreeError> FileDialog::cancel() const {
  if (!binding_) {
    return std::unexpected(TreeError::CLOSED);
  }

  if (binding_->owner != std::this_thread::get_id()) {
    return std::unexpected(TreeError::WRONG_THREAD);
  }

  const auto state = binding_->state.lock();

  return state && state->live() ? state->cancel() : std::unexpected(TreeError::CLOSED);
}

bool FileDialog::opened() const {
  if (!binding_ || binding_->owner != std::this_thread::get_id()) {
    return false;
  }

  const auto state = binding_->state.lock();

  return state && state->live() && state->active;
}

Description<Dialog> fileDialog(FileDialog reference, FileDialogOptions options,
                               std::function<void(FileDialogResult)> onResult, DialogOptions dialogOptions) {
  auto state = std::make_shared<detail::FileDialogState>();

  state->options = std::move(options);
  state->callback = std::move(onResult);

  const auto weak = std::weak_ptr(state);
  LineEditConfig editor;

  editor.options.style = detail::FIELD_STYLE;
  editor.options.cursor = {.foreground = detail::DEFAULT_LIST, .background = detail::DEFAULT_INK};
  editor.options.editMode = EditMode::EXPLICIT;
  editor.options.limits.max_input_bytes = state->options.maxPathUnits * 4;
  editor.options.limits.max_graphemes = state->options.maxPathUnits;
  editor.options.limits.max_cells = state->options.maxPathUnits * 2;
  editor.result = [weak](LineEditResult result) -> std::expected<void, TreeError> {
    if (result.status == LineEditStatus::CANCELLED && result.trigger == LineEditTrigger::INPUT) {
      if (const auto current = weak.lock()) {
        return current->cancel();
      }
    }

    if (result.status == LineEditStatus::COMMITTED && result.trigger == LineEditTrigger::INPUT && result.commit) {
      if (const auto current = weak.lock()) {
        return current->requestDraft(result.commit->snapshot->value);
      }
    }

    return {};
  };

  auto listing = detail::Access::cold<detail::FileDialogRows>(
    [state](ManagedScene &scene, Node<Widget> parent,
            detail::MountContext &) -> std::expected<Node<detail::FileDialogRows>, ManagedError> {
      auto node = scene.emplace<detail::FileDialogRows>(parent, state, scene.widthPolicy());

      if (!node) {
        return node;
      }

      state->rows = *node;
      auto preparation = std::make_shared<detail::FileDialogRowsPreparation>(scene, *node, state);
      auto admitted = detail::SceneAccess::admitActivity(scene, preparation);

      if (!admitted) {
        return std::unexpected(admitted.error());
      }

      state->rowPreparation = std::move(preparation);

      return node;
    });

  auto rows = detail::Access::intrinsicStyle(std::move(listing), StyleTarget{.type = "FileDialogList", .control = true})
                .style({.type = "FileDialogList", .classes = {"file-dialog-list"}})
                .onEvent([](detail::FileDialogRows &view, const RoutedEvent &event) {
                  return view.event(event);
                });
  const auto control = [](auto description) {
    return std::move(description)
      .style({.type = "Button", .classes = {"file-dialog-control"}})
      .chrome(ButtonChrome::BRACKETS)
      .fitWidth();
  };
  // Reserve single-line chrome before the flexible list yields space. Otherwise
  // the linear layout shrinks the trailing pager and actions to zero first.
  const auto controlRow = [](auto &&...children) {
    return row(LinearOptions{.gap = 1}, std::forward<decltype(children)>(children)...)
      .style({.type = "Row", .classes = {"file-dialog-control"}})
      .height(1);
  };
  const auto caption = [](auto description) {
    return std::move(description).style({.type = "Label", .classes = {"file-dialog-footer"}}).height(1);
  };
  const auto styledButton = [](Ref<Button> reference, std::string_view text, auto callback,
                               ControlStyle style = detail::PANEL_STYLE) {
    return button(reference, text, std::move(callback), style);
  };
  LineEditConfig filterEditor;

  filterEditor.options.style = detail::FIELD_STYLE;
  filterEditor.options.cursor = editor.options.cursor;
  filterEditor.options.editMode = EditMode::EXPLICIT;
  filterEditor.options.limits.max_input_bytes = 1024;
  filterEditor.options.limits.max_graphemes = 256;
  filterEditor.options.limits.max_cells = 512;
  filterEditor.result = [weak](LineEditResult result) -> std::expected<void, TreeError> {
    if (result.status == LineEditStatus::CANCELLED && result.trigger == LineEditTrigger::INPUT) {
      if (const auto current = weak.lock()) {
        return current->cancel();
      }
    }

    if (result.status == LineEditStatus::COMMITTED && result.trigger == LineEditTrigger::INPUT && result.commit) {
      if (const auto current = weak.lock()) {
        return current->filter(result.commit->snapshot->value);
      }
    }

    return {};
  };

  LineEditConfig nameEditor;

  nameEditor.options.style = detail::FIELD_STYLE;
  nameEditor.options.cursor = editor.options.cursor;
  nameEditor.options.editMode = EditMode::EXPLICIT;
  nameEditor.options.limits = editor.options.limits;
  nameEditor.result = [weak](LineEditResult result) -> std::expected<void, TreeError> {
    if (result.status == LineEditStatus::CANCELLED && result.trigger == LineEditTrigger::INPUT) {
      if (const auto current = weak.lock()) {
        return current->cancel();
      }
    }

    if (result.status == LineEditStatus::COMMITTED && result.trigger == LineEditTrigger::INPUT && result.commit) {
      if (const auto current = weak.lock())
        return current->acceptName(result.commit->snapshot->value);
    }

    return {};
  };
  const auto goHome = [weak] {
    if (const auto current = weak.lock()) {
      return current->request(current->options.homeDirectory, false, std::nullopt, false, std::nullopt,
                              detail::FileDialogState::Navigation::NEW_PATH, true);
    }

    return std::expected<void, TreeError>{};
  };
  const auto goLocations = [weak] {
    if (const auto current = weak.lock())
      return current->requestLocations();

    return std::expected<void, TreeError>{};
  };
#ifdef _WIN32
  constexpr std::string_view LOCATIONS_CAPTION = "Drives";
#else
  constexpr std::string_view LOCATIONS_CAPTION = "Root";
#endif
  auto places =
    overlay(
      label("", detail::PANEL_STYLE).style({.type = "Label", .classes = {"file-dialog-surface"}}).flex(),
      column({.gap = 0},
             caption(label("Places", detail::HEADER_STYLE)).style({.type = "Label", .classes = {"file-dialog-header"}}),
             control(styledButton(state->homeButton, "Home", goHome))
               .flexX(1)
               .enabled(!state->options.homeDirectory.empty()),
             control(styledButton(state->locationsButton, LOCATIONS_CAPTION, goLocations)).flexX(1)))
      .reference(state->places)
      .width(detail::PLACES_COLUMNS)
      .minHeight(3)
      .flexY(1)
      .visible(false);
  auto fileHeading =
    overlay(label("", detail::HEADER_STYLE).style({.type = "Label", .classes = {"file-dialog-header"}}).flex(),
            controlRow(caption(label("Name", detail::HEADER_STYLE))
                         .style({.type = "Label", .classes = {"file-dialog-header"}})
                         .flexX(1),
                       caption(label(state->typeHeading, "Type", detail::HEADER_STYLE))
                         .style({.type = "Label", .classes = {"file-dialog-header"}})
                         .width(detail::TYPE_COLUMNS)
                         .visible(false)))
      .reference(state->fileHeading)
      .height(1)
      .visible(false);
  auto fileArea = overlay(
    OverlayOptions{}, SizePolicy{.width = {.minimum = 1, .preferred = detail::LIST_COLUMNS, .mode = SizeMode::FLEX}},
    label("", detail::LIST_STYLE).style({.type = "Label", .classes = {"file-dialog-list-surface"}}).flex(),
    column(std::move(fileHeading), std::move(rows)));
  auto body =
    column({.gap = 0, .padding = {.left = 1, .right = 1}},
           controlRow(caption(label("Path", detail::PANEL_STYLE)).width(6),
                      lineEdit(state->pathbar, "", std::move(editor))
                        .style({.type = "LineEdit", .classes = {"file-dialog-input"}})
                        .flexX(1)),
           controlRow(control(styledButton(state->backButton, "Back",
                                           [weak] {
                                             if (const auto current = weak.lock())
                                               return current->back();

                                             return std::expected<void, TreeError>{};
                                           }))
                        .enabled(false),
                      control(styledButton(state->upButton, "Up",
                                           [weak] {
                                             if (const auto current = weak.lock())
                                               return current->parent();

                                             return std::expected<void, TreeError>{};
                                           })),
                      row(LinearOptions{.gap = 1, .padding = {.left = 1}},
                          control(styledButton(state->compactHomeButton, "Home", goHome))
                            .enabled(!state->options.homeDirectory.empty()),
                          control(styledButton(state->compactLocationsButton, LOCATIONS_CAPTION, goLocations)))
                        .reference(state->compactPlaces)
                        .fitWidth()
                        .height(1)),
           caption(label(state->navigationGap, "", detail::PANEL_STYLE)).visible(false),
           controlRow(caption(label("Find", detail::PANEL_STYLE)).width(6),
                      lineEdit(state->filterbar, "", std::move(filterEditor))
                        .style({.type = "LineEdit", .classes = {"file-dialog-input"}})
                        .flexX(1),
                      control(styledButton(
                        state->clearButton, "Clear",
                        [weak] {
                          if (const auto current = weak.lock()) {
                            auto cleared = current->filterbar.text(ProgrammaticChange::RESET_BASELINE).set("").result();

                            return cleared ? current->filter() : std::unexpected(detail::treeCause(cleared.error()));
                          }

                          return std::expected<void, TreeError>{};
                        }))),
           row(LinearOptions{.gap = 1}, std::move(places), std::move(fileArea)).minHeight(1),
           caption(label("0 items", detail::PANEL_STYLE)
                     .setup([state](ManagedScene &, Node<Label> node) -> std::expected<void, ManagedError> {
                       state->positionLabel = node;

                       return {};
                     })),
           controlRow(caption(label("", detail::PANEL_STYLE)).flexX(1),
                      control(styledButton(state->firstButton, "First",
                                           [weak] {
                                             if (const auto current = weak.lock())
                                               return current->page(0);

                                             return std::expected<void, TreeError>{};
                                           }))
                        .enabled(false),
                      control(styledButton(state->previousButton, "Previous",
                                           [weak] {
                                             if (const auto current = weak.lock())
                                               return current->page(-1);

                                             return std::expected<void, TreeError>{};
                                           }))
                        .enabled(false),
                      control(styledButton(state->nextButton, "Next",
                                           [weak] {
                                             if (const auto current = weak.lock())
                                               return current->page(1);

                                             return std::expected<void, TreeError>{};
                                           }))
                        .enabled(false))
             .reference(state->pager)
             .visible(false),
           caption(label(state->footerGap, "", detail::PANEL_STYLE)).visible(false),
           controlRow(
             caption(label(state->options.mode == FileDialogMode::OPEN_FILE ? "Name" : "Folder", detail::PANEL_STYLE))
               .width(6),
             lineEdit(state->namebar, "", std::move(nameEditor))
               .style({.type = "LineEdit", .classes = {"file-dialog-input"}})
               .flexX(1)),
           controlRow(control(styledButton(state->typesButton, detail::fileTypesCaption(state->allFiles),
                                           [weak] {
                                             if (const auto current = weak.lock())
                                               return current->toggleTypes();

                                             return std::expected<void, TreeError>{};
                                           }))
                        .visible(state->options.mode == FileDialogMode::OPEN_FILE && !state->options.suffixes.empty()),
                      control(styledButton(state->currentFolder, "Current folder",
                                           [weak] {
                                             if (const auto current = weak.lock())
                                               return current->acceptCurrentDirectory();

                                             return std::expected<void, TreeError>{};
                                           }))
                        .visible(state->options.mode == FileDialogMode::SELECT_DIRECTORY)
                        .enabled(false))
             .visible(state->options.mode == FileDialogMode::SELECT_DIRECTORY || !state->options.suffixes.empty()),
           controlRow(
             caption(label("", detail::PANEL_STYLE)).flexX(1),
             control(styledButton(state->cancelButton, "Cancel",
                                  [reference] {
                                    return reference.cancel();
                                  }))
               .minWidth(6),
             control(styledButton(
                       state->acceptButton, state->options.mode == FileDialogMode::OPEN_FILE ? "Open" : "Select folder",
                       [weak] {
                         if (const auto current = weak.lock())
                           return current->accept();

                         return std::expected<void, TreeError>{};
                       },
                       detail::PRIMARY_STYLE))
               .style({.type = "Button", .classes = {"file-dialog-control", "file-dialog-primary"}})
               .minWidth(8)),
           caption(label(state->status, "", detail::PANEL_STYLE)))
      .style({.type = "Column", .classes = {"file-dialog-body"}})
      .setup([state, weak](ManagedScene &scene, Node<Column> node) -> std::expected<void, ManagedError> {
        state->body = node;

        auto &app = detail::SceneAccess::application(scene);
        auto binding = app.router().bind(
          node,
          [weak](Column &, const RoutedEvent &event) {
            const auto current = weak.lock();

            if (const auto *key = std::get_if<KeyEvent>(&event);
                current && current->active && key && key->action != KeyAction::RELEASE &&
                key->key == InputKey::CHARACTER && (key->scalar == U'l' || key->scalar == U'L') &&
                key->modifiers.control && !key->modifiers.alt && !key->modifiers.super) {
              (void)current->pathbar.focus();

              return EventReply::HANDLED;
            }

            const InputModifiers *modifiers{};
            KeyAction phase{KeyAction::PRESS};
            bool upward{};

            if (const auto *action = std::get_if<ActionEvent>(&event);
                action &&
                (action->action == portals::Action::MOVE_UP || action->action == portals::Action::MOVE_LEFT)) {
              modifiers = &action->modifiers;
              phase = action->keyAction;
              upward = action->action == portals::Action::MOVE_UP;
            } else if (const auto *key = std::get_if<KeyEvent>(&event);
                       key && (key->key == InputKey::UP || key->key == InputKey::LEFT)) {
              modifiers = &key->modifiers;
              phase = key->action;
              upward = key->key == InputKey::UP;
            }

            if (!current || !current->active || !modifiers || phase == KeyAction::RELEASE || !modifiers->alt ||
                modifiers->control || modifiers->super || modifiers->shift) {
              return EventReply::IGNORED;
            }

            // Canonical scene shortcuts deliberately stop at every modal.
            // Bubble within the chooser, without creating a container focus stop.
            auto navigated = upward ? current->parent() : current->back();

            if (!navigated) {
              current->message(navigated.error() == TreeError::NO_MEMORY
                                 ? detail::statusText(FileDialogStatus::NO_MEMORY)
                                 : "Navigation unavailable: retry or cancel");
            }

            return EventReply::HANDLED;
          },
          false);

        if (!binding) {
          return std::unexpected(detail::error(node, binding.error()));
        }

        state->navigationBinding.emplace(std::move(*binding));

        return {};
      });

  dialogOptions.closeOnEscape = true;

  return dialog(
           state->dialog, state->options.mode == FileDialogMode::OPEN_FILE ? "Open file" : "Select directory",
           overlay(label("", detail::PANEL_STYLE).style({.type = "Label", .classes = {"file-dialog-surface"}}).flex(),
                   std::move(body)),
           dialogOptions)
    .onDismiss([weak](DialogDismissReason) {
      if (const auto current = weak.lock()) {
        current->dismissed();
      }
    })
    .setup(
      [state, reference, dialogOptions](ManagedScene &scene, Node<Dialog> node) -> std::expected<void, ManagedError> {
        const auto &binding = detail::FileDialogAccess::binding(reference);

        if (!validFileDialogOptions(state->options) || !binding || binding->owner != std::this_thread::get_id() ||
            !binding->state.expired() || !state->callback || dialogOptions.mode != DialogMode::MODAL ||
            state->options.initialDirectory.empty() ||
            state->options.maxPathUnits > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) / 4) {
          return std::unexpected(detail::error(node, TreeError::INVALID_ARGUMENT));
        }

        auto background = detail::SceneAccess::requireBackground(scene);

        if (!background) {
          return background;
        }

        state->app = &detail::SceneAccess::application(scene);
        state->lifetime = detail::Access::lifetime(scene);
        binding->state = state;

        return {};
      });
}

PathPicker pathPicker(std::filesystem::path initial, FileDialogOptions options,
                      std::function<void(std::filesystem::path)> onSelected) {
  FileDialog chooser;
  Ref<LineEdit> editor;

  if (options.initialDirectory.empty()) {
    options.initialDirectory = initial.parent_path();
  }

  struct DraftIdentity {
    std::filesystem::path native;
    std::string display;
  };

  auto identity = std::make_shared<DraftIdentity>();

  identity->native = initial;
  identity->display = fileDialogDisplayPath(initial);

  const auto browseValue = [chooser, identity, fileField = options.mode == FileDialogMode::OPEN_FILE](
                             std::string_view value, bool browseParent) -> std::expected<void, TreeError> {
    try {
      auto candidate = value == identity->display ? identity->native : detail::typedPath(value);

      // File fields browse their lexical parent; Enter still submits the literal native draft.
      if (browseParent && fileField) {
        candidate = candidate.parent_path();

        if (candidate.empty()) {
          candidate = ".";
        }
      }

      return chooser.open(candidate);
    } catch (const std::filesystem::filesystem_error &) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }
  };
  const auto browse = [editor, browseValue]() -> std::expected<void, TreeError> {
    auto value = editor.text().get();

    if (!value) {
      return std::unexpected(detail::treeCause(value.error()));
    }

    return browseValue(*value, true);
  };
  LineEditConfig config;

  config.options.editMode = EditMode::EXPLICIT;
  config.result = [browseValue](LineEditResult result) -> std::expected<void, TreeError> {
    return result.status == LineEditStatus::COMMITTED && result.trigger == LineEditTrigger::INPUT && result.commit
             ? browseValue(result.commit->snapshot->value, false)
             : std::expected<void, TreeError>{};
  };
  return {hbox(lineEdit(editor, identity->display, config), button("Browse", browse)),
          fileDialog(chooser, std::move(options),
                     [editor, identity, callback = std::move(onSelected)](FileDialogResult result) {
                       if (result.path) {
                         auto display = fileDialogDisplayPath(*result.path);
                         auto updated = editor.text(ProgrammaticChange::RESET_BASELINE).set(display).result();

                         if (updated && callback) {
                           identity->native = *result.path;
                           identity->display = std::move(display);
                           callback(std::move(*result.path));
                         }
                       }
                     })};
}
} // namespace portals::ui
