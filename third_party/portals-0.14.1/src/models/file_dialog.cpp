// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/file_dialog.hpp>

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <thread>
#include <utf8proc.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace portals {
namespace {
bool validOptions(const FileDialogOptions &options, bool paged) noexcept {
  if (options.initialDirectory.native().size() > options.maxPathUnits ||
      options.homeDirectory.native().size() > options.maxPathUnits || !options.maxEntries ||
      (!paged && !options.maxVisitedEntries) || !options.maxPathUnits ||
      options.maxRetainedBytes < sizeof(FileDialogListing) || options.suffixes.size() > 32 ||
      (!paged && options.maxEntries > options.maxVisitedEntries) ||
      (options.mode != FileDialogMode::OPEN_FILE && options.mode != FileDialogMode::SELECT_DIRECTORY)) {
    return false;
  }

  for (const auto &suffix : options.suffixes) {
    if (suffix.empty() || suffix.size() > 64 || suffix.front() != '.' ||
        std::ranges::any_of(suffix, [](unsigned char ch) {
          return ch < 0x21 || ch >= 0x7f || ch == '/' || ch == '\\';
        })) {
      return false;
    }
  }

  return true;
}
} // namespace

bool validFileDialogOptions(const FileDialogOptions &options) noexcept {
  return validOptions(options, false);
}

namespace {
FileDialogStatus ioStatus(const std::error_code &error) {
  return error == std::errc::permission_denied ? FileDialogStatus::PERMISSION_DENIED : FileDialogStatus::UNAVAILABLE;
}

char lowerAscii(char ch) {
  return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch;
}

bool matches(const std::filesystem::path &path, const FileDialogOptions &options) {
  const auto name = path.filename().u8string();

  return options.suffixes.empty() || std::ranges::any_of(options.suffixes, [&](const std::string &suffix) {
           return name.size() >= suffix.size() &&
                  std::equal(suffix.begin(), suffix.end(), name.end() - static_cast<std::ptrdiff_t>(suffix.size()),
                             [](char left, char8_t right) {
                               return lowerAscii(left) == lowerAscii(static_cast<char>(right));
                             });
         });
}

std::size_t pathBytes(const std::filesystem::path &path) {
  return path.native().size() * sizeof(std::filesystem::path::value_type);
}

bool entryBefore(const FileDialogEntry &left, const FileDialogEntry &right) {
  return left.directory != right.directory ? left.directory : left.path.native() < right.path.native();
}

std::size_t entryBytes(const FileDialogEntry &entry) {
  return sizeof(entry) + pathBytes(entry.path) + entry.label.size();
}

std::expected<std::string, AsyncError> foldedFilename(std::string_view text) {
  if (text.empty()) {
    return std::string{};
  }

  if (text.size() > static_cast<std::size_t>(std::numeric_limits<utf8proc_ssize_t>::max())) {
    return std::unexpected(AsyncError::INVALID_ARGUMENT);
  }

  utf8proc_uint8_t *raw{};
  const auto count =
    utf8proc_map(reinterpret_cast<const utf8proc_uint8_t *>(text.data()), static_cast<utf8proc_ssize_t>(text.size()),
                 &raw, static_cast<utf8proc_option_t>(UTF8PROC_STABLE | UTF8PROC_CASEFOLD | UTF8PROC_COMPOSE));
  const std::unique_ptr<utf8proc_uint8_t, decltype(&std::free)> owner(raw, &std::free);

  if (count < 0) {
    return std::unexpected(count == UTF8PROC_ERROR_NOMEM ? AsyncError::NO_MEMORY : AsyncError::INVALID_ARGUMENT);
  }

  return std::string(reinterpret_cast<const char *>(raw), static_cast<std::size_t>(count));
}

TreeError schedulerError(SchedulerError error) {
  switch (error) {
  case SchedulerError::WRONG_THREAD:
    return TreeError::WRONG_THREAD;
  case SchedulerError::NO_MEMORY:
    return TreeError::NO_MEMORY;
  case SchedulerError::CLOSED:
    return TreeError::CLOSED;
  case SchedulerError::IDENTITY_EXHAUSTED:
    return TreeError::IDENTITY_EXHAUSTED;
  case SchedulerError::WOULD_BLOCK:
    return TreeError::WOULD_BLOCK;
  default:
    return TreeError::INVALID_ARGUMENT;
  }
}

TreeError backgroundError(BackgroundError error) {
  switch (error) {
  case BackgroundError::NO_MEMORY:
    return TreeError::NO_MEMORY;
  case BackgroundError::WOULD_BLOCK:
    return TreeError::WOULD_BLOCK;
  case BackgroundError::CLOSED:
    return TreeError::CLOSED;
  case BackgroundError::WRONG_THREAD:
    return TreeError::WRONG_THREAD;
  default:
    return TreeError::CALLBACK_FAILED;
  }
}

// The job owns no UI callback, node, controller or borrowed filesystem storage.
class MetadataJob final : public BackgroundJob {
public:
  MetadataJob(std::shared_ptr<const FileDialogOptions> options, std::filesystem::path path, std::uint64_t generation,
              bool select, bool allFiles, Publisher<FileDialogListing> publisher, bool locations = false,
              const FileDialogPageRequest *page = nullptr)
      : options_(std::move(options)), path_(path), generation_(generation), select_(select), allFiles_(allFiles),
        locations_(locations), page_(page ? std::optional(*page) : std::nullopt), publisher_(std::move(publisher)),
        emergency_(std::make_shared<FileDialogListing>()) {
    emergency_->generation = generation;
    emergency_->status = FileDialogStatus::NO_MEMORY;
    emergency_->locations = locations;
    emergency_->paged = page != nullptr;
  }

  void run(std::stop_token stop) noexcept override {
    const auto result = locations_ ? readFileDialogLocations(*options_, generation_, stop)
                        : page_    ? readFileDialogPage(*options_, path_, generation_, *page_, stop)
                                   : readFileDialog(*options_, path_, generation_, select_, allFiles_, stop);

    if (result) {
      result_ = *result;
    } else if (result.error() != AsyncError::CANCELLED) {
      emergency_->status =
        result.error() == AsyncError::NO_MEMORY ? FileDialogStatus::NO_MEMORY : FileDialogStatus::UNAVAILABLE;
      result_ = emergency_;
    }
  }

  std::expected<void, AsyncError> publish() override {
    if (stopToken().stop_requested() || !result_) {
      return std::unexpected(AsyncError::CANCELLED);
    }

    const auto sent = publisher_.publish(result_);

    if (!sent) {
      return std::unexpected(sent.error() == SchedulerError::WOULD_BLOCK ? AsyncError::WOULD_BLOCK
                                                                         : AsyncError::CLOSED);
    }

    return {};
  }

private:
  std::shared_ptr<const FileDialogOptions> options_;
  std::filesystem::path path_;
  std::uint64_t generation_;
  bool select_;
  bool allFiles_;
  bool locations_;
  std::optional<FileDialogPageRequest> page_;
  Publisher<FileDialogListing> publisher_;
  std::shared_ptr<FileDialogListing> emergency_;
  std::shared_ptr<const FileDialogListing> result_;
};
} // namespace

std::string fileDialogDisplayPath(const std::filesystem::path &path) {
  std::u8string encoded;

  try {
    encoded = path.u8string();
  } catch (const std::filesystem::filesystem_error &) {
    return "[unrepresentable name]";
  }

  std::string result;

  result.reserve(encoded.size());

  // Validate scalars explicitly: even POSIX byte names must not inject terminal controls or invalid UTF-8.
  for (std::size_t index = 0; index < encoded.size();) {
    const auto first = static_cast<unsigned char>(encoded[index]);
    std::size_t length = first < 0x80                     ? 1
                         : first >= 0xc2 && first <= 0xdf ? 2
                         : first >= 0xe0 && first <= 0xef ? 3
                         : first >= 0xf0 && first <= 0xf4 ? 4
                                                          : 0;
    char32_t scalar = length == 1 ? first : first & (length == 2 ? 0x1fU : length == 3 ? 0x0fU : 0x07U);
    bool valid = length && length <= encoded.size() - index;

    for (std::size_t continuation = 1; valid && continuation < length; ++continuation) {
      const auto byte = static_cast<unsigned char>(encoded[index + continuation]);

      valid = (byte & 0xc0U) == 0x80U;
      scalar = (scalar << 6U) | (byte & 0x3fU);
    }

    valid = valid && (length < 2 || scalar >= 0x80) && (length < 3 || scalar >= 0x800) &&
            (length < 4 || scalar >= 0x10000) && scalar <= 0x10ffff && !(scalar >= 0xd800 && scalar <= 0xdfff);

    if (!valid) {
      result += '?';
      ++index;
      continue;
    }

    if (scalar < 0x20 || (scalar >= 0x7f && scalar <= 0x9f) || scalar == 0x2028 || scalar == 0x2029 ||
        (scalar >= 0x202a && scalar <= 0x202e) || (scalar >= 0x2066 && scalar <= 0x2069)) {
      result += '?';
    } else {
      result.append(reinterpret_cast<const char *>(encoded.data() + index), length);
    }

    index += length;
  }

  return result;
}

std::expected<std::shared_ptr<const FileDialogListing>, AsyncError>
readFileDialog(const FileDialogOptions &options, const std::filesystem::path &path, std::uint64_t generation,
               bool select, bool allFiles, std::stop_token stop) {
  if (!validFileDialogOptions(options) || !generation) {
    return std::unexpected(AsyncError::INVALID_ARGUMENT);
  }

  try {
    auto result = std::make_shared<FileDialogListing>();

    result->generation = generation;

    if (stop.stop_requested()) {
      return std::unexpected(AsyncError::CANCELLED);
    }

    if (path.empty() || path.native().size() > options.maxPathUnits ||
        path.native().find(std::filesystem::path::value_type{}) != std::filesystem::path::string_type::npos) {
      result->status = FileDialogStatus::INVALID_PATH;
      return result;
    }

    std::error_code error;
    auto resolved = std::filesystem::absolute(path, error);

    if (error) {
      result->status = ioStatus(error);
      return result;
    }

    if (resolved.native().size() > options.maxPathUnits ||
        pathBytes(resolved) > options.maxRetainedBytes - sizeof(*result)) {
      result->status = FileDialogStatus::INVALID_PATH;
      return result;
    }

    const auto status = std::filesystem::status(resolved, error);

    if (stop.stop_requested()) {
      return std::unexpected(AsyncError::CANCELLED);
    }

    if (error) {
      result->status = ioStatus(error);
      return result;
    }

    const bool directory = std::filesystem::is_directory(status);
    const bool regular = std::filesystem::is_regular_file(status);
    const bool accepted = options.mode == FileDialogMode::OPEN_FILE ? regular : directory;

    if ((select && accepted) || (!select && regular && options.mode == FileDialogMode::OPEN_FILE)) {
      result->directory = resolved;
      result->status = FileDialogStatus::SELECTED;
      return result;
    }

    if (select || !directory) {
      result->status = FileDialogStatus::UNAVAILABLE;
      return result;
    }

    result->directory = resolved;
    std::size_t retainedBytes = sizeof(*result) + pathBytes(result->directory);
    std::filesystem::directory_iterator iterator(result->directory, error);
    const std::filesystem::directory_iterator end;

    if (error) {
      result->status = ioStatus(error);
      return result;
    }

    while (iterator != end) {
      if (stop.stop_requested()) {
        return std::unexpected(AsyncError::CANCELLED);
      }

      if (result->visitedEntries == options.maxVisitedEntries || result->entries.size() == options.maxEntries) {
        result->status = FileDialogStatus::TRUNCATED;
        break;
      }

      ++result->visitedEntries;
      const auto entryStatus = iterator->status(error);

      if (error) {
        // Metadata failures are observable; do not silently claim a complete listing.
        result->status = ioStatus(error);
        break;
      }

      const bool entryDirectory = std::filesystem::is_directory(entryStatus);
      const auto &entryPath = iterator->path();

      if (entryDirectory ||
          (options.mode == FileDialogMode::OPEN_FILE && std::filesystem::is_regular_file(entryStatus) &&
           (allFiles || matches(entryPath, options)))) {
        if (entryPath.native().size() > options.maxPathUnits) {
          result->status = FileDialogStatus::TRUNCATED;
          break;
        }

        auto label = fileDialogDisplayPath(entryPath.filename());
        const auto bytes = sizeof(FileDialogEntry) + pathBytes(entryPath) + label.size();

        if (bytes > options.maxRetainedBytes - retainedBytes) {
          result->status = FileDialogStatus::TRUNCATED;
          break;
        }

        result->entries.push_back({result->visitedEntries, entryPath, std::move(label), entryDirectory});
        retainedBytes += bytes;
      }

      iterator.increment(error);

      if (error) {
        result->status = ioStatus(error);
        break;
      }
    }

    std::ranges::sort(result->entries, [](const auto &left, const auto &right) {
      if (left.directory != right.directory) {
        return left.directory;
      }

      return left.path.native() < right.path.native();
    });

    if (stop.stop_requested()) {
      return std::unexpected(AsyncError::CANCELLED);
    }

    return result;
  } catch (const std::bad_alloc &) {
    return std::unexpected(AsyncError::NO_MEMORY);
  } catch (const std::filesystem::filesystem_error &) {
    return std::unexpected(AsyncError::CALLBACK_FAILED);
  } catch (const std::length_error &) {
    return std::unexpected(AsyncError::INVALID_ARGUMENT);
  }
}

std::expected<std::shared_ptr<const FileDialogListing>, AsyncError>
readFileDialogPage(const FileDialogOptions &options, const std::filesystem::path &path, std::uint64_t generation,
                   const FileDialogPageRequest &page, std::stop_token stop) {
  if (!validOptions(options, true) || !generation ||
      page.filter.size() > options.maxRetainedBytes - sizeof(FileDialogListing)) {
    return std::unexpected(AsyncError::INVALID_ARGUMENT);
  }

  try {
    auto result = std::make_shared<FileDialogListing>();

    result->generation = generation;
    result->paged = true;
    result->filter = page.filter;
    result->allFiles = page.allFiles;

    if (stop.stop_requested()) {
      return std::unexpected(AsyncError::CANCELLED);
    }

    const auto query = foldedFilename(page.filter);

    if (!query) {
      return std::unexpected(query.error());
    }

    if (query->size() > options.maxRetainedBytes || path.empty() || path.native().size() > options.maxPathUnits ||
        path.native().find(std::filesystem::path::value_type{}) != std::filesystem::path::string_type::npos) {
      result->status = FileDialogStatus::INVALID_PATH;

      return result;
    }

    std::error_code error;
    auto resolved = std::filesystem::absolute(path, error);

    if (error) {
      result->status = ioStatus(error);

      return result;
    }

    const auto availableBytes = options.maxRetainedBytes - sizeof(*result) - result->filter.size();

    if (resolved.native().size() > options.maxPathUnits || pathBytes(resolved) > availableBytes) {
      result->status = FileDialogStatus::INVALID_PATH;

      return result;
    }

    if (page.after && (page.after->directory_ != resolved || page.after->path_.empty() ||
                       page.after->filter_ != page.filter || page.after->allFiles_ != page.allFiles)) {
      return std::unexpected(AsyncError::INVALID_ARGUMENT);
    }

    const auto status = std::filesystem::status(resolved, error);

    if (stop.stop_requested()) {
      return std::unexpected(AsyncError::CANCELLED);
    }

    if (error) {
      result->status = ioStatus(error);

      return result;
    }

    if (std::filesystem::is_regular_file(status) && options.mode == FileDialogMode::OPEN_FILE) {
      result->directory = resolved;
      result->status = FileDialogStatus::SELECTED;

      return result;
    }

    if (!std::filesystem::is_directory(status)) {
      result->status = FileDialogStatus::UNAVAILABLE;

      return result;
    }

    result->directory = resolved;
    const auto baseBytes = sizeof(*result) + pathBytes(result->directory) + result->filter.size();
    auto retainedBytes = baseBytes;
    std::optional<FileDialogEntry> firstExcluded;
    const auto exclude = [&](const FileDialogEntry &entry) {
      if (!firstExcluded || entryBefore(entry, *firstExcluded)) {
        // Only the ordering key is needed; do not retain discarded display text.
        firstExcluded = FileDialogEntry{0, entry.path, {}, entry.directory};
      }
    };
    std::filesystem::directory_iterator iterator(result->directory, error);
    const std::filesystem::directory_iterator end;

    if (error) {
      result->status = ioStatus(error);

      return result;
    }

    while (iterator != end) {
      if (stop.stop_requested()) {
        return std::unexpected(AsyncError::CANCELLED);
      }

      if (result->visitedEntries != std::numeric_limits<std::size_t>::max()) {
        ++result->visitedEntries;
      }

      const auto entryStatus = iterator->status(error);

      if (error) {
        result->status = ioStatus(error);
        break;
      }

      const bool directory = std::filesystem::is_directory(entryStatus);
      const auto &entryPath = iterator->path();
      const bool accepted =
        directory || (options.mode == FileDialogMode::OPEN_FILE && std::filesystem::is_regular_file(entryStatus) &&
                      (page.allFiles || matches(entryPath, options)));
      const bool after =
        !page.after ||
        (directory != page.after->entryDirectory_ ? !directory : entryPath.native() > page.after->path_.native());

      if (accepted && after) {
        FileDialogEntry candidate{0, entryPath, {}, directory};

        if (!firstExcluded || entryBefore(candidate, *firstExcluded)) {
          candidate.label = fileDialogDisplayPath(entryPath.filename());
          bool match = query->empty();

          if (!match) {
            const auto folded = foldedFilename(candidate.label);

            if (!folded) {
              return std::unexpected(folded.error());
            }

            match = folded->find(*query) != std::string::npos;
          }

          if (match) {
            const auto bytes = entryBytes(candidate);

            if (entryPath.native().size() > options.maxPathUnits || bytes > options.maxRetainedBytes - baseBytes) {
              exclude(candidate);
            } else {
              retainedBytes += bytes;
              result->entries.push_back(std::move(candidate));
              std::push_heap(result->entries.begin(), result->entries.end(), entryBefore);

              // Keep a sorted prefix, not a byte-size knapsack: the smallest
              // excluded key also blocks later smaller allocations from skipping it.
              while (result->entries.size() > options.maxEntries || retainedBytes > options.maxRetainedBytes) {
                std::pop_heap(result->entries.begin(), result->entries.end(), entryBefore);
                exclude(result->entries.back());
                retainedBytes -= entryBytes(result->entries.back());
                result->entries.pop_back();
              }
            }
          }
        }
      }

      iterator.increment(error);

      if (error) {
        result->status = ioStatus(error);
        break;
      }
    }

    std::ranges::sort(result->entries, entryBefore);

    while (firstExcluded && !result->entries.empty() && !entryBefore(result->entries.back(), *firstExcluded)) {
      retainedBytes -= entryBytes(result->entries.back());
      result->entries.pop_back();
    }

    result->hasMore = firstExcluded.has_value();

    if (result->hasMore && result->status == FileDialogStatus::READY) {
      // The continuation duplicates native keys/query bytes in the immutable
      // result. Admit that payload as part of this page, not as an uncharged cache.
      while (!result->entries.empty()) {
        const auto cursorBytes =
          pathBytes(result->directory) + pathBytes(result->entries.back().path) + page.filter.size();

        if (cursorBytes <= options.maxRetainedBytes - retainedBytes) {
          FileDialogPageCursor cursor;

          cursor.directory_ = result->directory;
          cursor.path_ = result->entries.back().path;
          cursor.filter_ = page.filter;
          cursor.entryDirectory_ = result->entries.back().directory;
          cursor.allFiles_ = page.allFiles;
          result->nextCursor = std::move(cursor);
          break;
        }

        retainedBytes -= entryBytes(result->entries.back());
        result->entries.pop_back();
      }

      if (result->entries.empty()) {
        result->status = FileDialogStatus::TRUNCATED;
      }
    }

    std::uint64_t token{};

    for (auto &entry : result->entries) {
      entry.token = ++token;
    }

    if (stop.stop_requested()) {
      return std::unexpected(AsyncError::CANCELLED);
    }

    return result;
  } catch (const std::bad_alloc &) {
    return std::unexpected(AsyncError::NO_MEMORY);
  } catch (const std::filesystem::filesystem_error &) {
    return std::unexpected(AsyncError::CALLBACK_FAILED);
  } catch (const std::length_error &) {
    return std::unexpected(AsyncError::INVALID_ARGUMENT);
  }
}

std::expected<std::shared_ptr<const FileDialogListing>, AsyncError>
readFileDialogLocations(const FileDialogOptions &options, std::uint64_t generation, std::stop_token stop) {
  if (!validFileDialogOptions(options) || !generation) {
    return std::unexpected(AsyncError::INVALID_ARGUMENT);
  }

  try {
    auto result = std::make_shared<FileDialogListing>();

    result->generation = generation;
    result->locations = true;

    if (stop.stop_requested()) {
      return std::unexpected(AsyncError::CANCELLED);
    }

#ifdef _WIN32
    // Reading the bitmask avoids slow or unavailable media/network readiness and volume-label probes.
    const auto drives = GetLogicalDrives();
    constexpr unsigned LOCATION_COUNT = 26;

    if (!drives) {
      result->status = FileDialogStatus::UNAVAILABLE;
      return result;
    }
#else
    constexpr unsigned LOCATION_COUNT = 1;
#endif
    std::size_t retainedBytes = sizeof(*result);

    for (unsigned index = 0; index < LOCATION_COUNT; ++index) {
      if (stop.stop_requested()) {
        return std::unexpected(AsyncError::CANCELLED);
      }

#ifdef _WIN32
      if (!(drives & (DWORD{1} << index))) {
        continue;
      }

      const std::filesystem::path path(std::wstring{static_cast<wchar_t>(L'A' + index), L':', L'\\'});
#else
      const std::filesystem::path path("/");
#endif
      if (result->visitedEntries == options.maxVisitedEntries || result->entries.size() == options.maxEntries) {
        result->status = FileDialogStatus::TRUNCATED;
        break;
      }

      ++result->visitedEntries;
      auto label = fileDialogDisplayPath(path);
      const auto bytes = sizeof(FileDialogEntry) + pathBytes(path) + label.size();

      if (path.native().size() > options.maxPathUnits || bytes > options.maxRetainedBytes - retainedBytes) {
        result->status = FileDialogStatus::TRUNCATED;
        break;
      }

      result->entries.push_back({index + 1, path, std::move(label), true});
      retainedBytes += bytes;
    }

    if (stop.stop_requested()) {
      return std::unexpected(AsyncError::CANCELLED);
    }

    return result;
  } catch (const std::bad_alloc &) {
    return std::unexpected(AsyncError::NO_MEMORY);
  } catch (const std::filesystem::filesystem_error &) {
    return std::unexpected(AsyncError::CALLBACK_FAILED);
  } catch (const std::length_error &) {
    return std::unexpected(AsyncError::INVALID_ARGUMENT);
  }
}

struct FileDialogBrowser::State {
  struct Completion {
    std::uint64_t generation{};
    std::shared_ptr<const FileDialogListing> listing;
    Callback callback;
    bool active{};
  };

  BackgroundExecutor &executor;
  std::shared_ptr<const FileDialogOptions> options;
  std::shared_ptr<Completion> completion;
  UiScope scope;
  Subscription subscription;
  Publisher<FileDialogListing> publisher;
  BackgroundTicket ticket;
  std::thread::id owner{std::this_thread::get_id()};

  explicit State(BackgroundExecutor &value) : executor(value) {
  }

  std::expected<std::uint64_t, TreeError> request(const std::filesystem::path &path, bool select, bool allFiles,
                                                  bool locations, const FileDialogPageRequest *page = nullptr);
};

FileDialogBrowser::FileDialogBrowser(std::unique_ptr<State> state) : state_(std::move(state)) {
}

std::expected<std::unique_ptr<FileDialogBrowser>, TreeError> FileDialogBrowser::create(Scheduler &scheduler,
                                                                                       BackgroundExecutor &executor,
                                                                                       FileDialogOptions options,
                                                                                       Callback callback) {
  if (!validFileDialogOptions(options) || !callback) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  try {
    auto state = std::make_unique<State>(executor);
    auto scope = scheduler.makeScope();

    if (!scope) {
      return std::unexpected(schedulerError(scope.error()));
    }

    state->scope = std::move(*scope);
    state->options = std::make_shared<const FileDialogOptions>(std::move(options));
    state->completion = std::make_shared<State::Completion>();
    state->completion->callback = std::move(callback);

    auto connection = scheduler.connect<FileDialogListing>(
      state->scope,
      [weak = std::weak_ptr(state->completion)](std::shared_ptr<const FileDialogListing> value) {
        const auto current = weak.lock();

        if (!current || !current->active || value->generation != current->generation) {
          return;
        }

        current->listing = value;
        current->callback(std::move(value));
      },
      SchedulerLane::DATA, SchedulerOverflow::REJECT);

    if (!connection) {
      return std::unexpected(schedulerError(connection.error()));
    }

    state->publisher = std::move(connection->publisher);
    state->subscription = std::move(connection->subscription);

    return std::unique_ptr<FileDialogBrowser>(new FileDialogBrowser(std::move(state)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(TreeError::NO_MEMORY);
  }
}

FileDialogBrowser::~FileDialogBrowser() {
  if (state_->owner != std::this_thread::get_id()) {
    std::terminate();
  }

  state_->completion->active = false;
  state_->ticket.cancel();
}

std::expected<std::uint64_t, TreeError> FileDialogBrowser::request(const std::filesystem::path &path, bool select,
                                                                   bool allFiles) {
  return state_->request(path, select, allFiles, false);
}

std::expected<std::uint64_t, TreeError> FileDialogBrowser::requestLocations() {
  return state_->request({}, false, false, true);
}

std::expected<std::uint64_t, TreeError> FileDialogBrowser::requestPage(const std::filesystem::path &path,
                                                                       const FileDialogPageRequest &page) {
  return state_->request(path, false, page.allFiles, false, &page);
}

std::expected<std::uint64_t, TreeError> FileDialogBrowser::State::request(const std::filesystem::path &path,
                                                                          bool select, bool allFiles, bool locations,
                                                                          const FileDialogPageRequest *page) {
  if (owner != std::this_thread::get_id()) {
    return std::unexpected(TreeError::WRONG_THREAD);
  }

  if (completion->generation == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(TreeError::IDENTITY_EXHAUSTED);
  }

  if ((!locations && (path.empty() || path.native().size() > options->maxPathUnits)) ||
      (page && page->filter.size() > options->maxRetainedBytes - sizeof(FileDialogListing))) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  try {
    const auto generation = completion->generation + 1;
    std::unique_ptr<BackgroundJob> job =
      std::make_unique<MetadataJob>(options, path, generation, select, allFiles, publisher, locations, page);
    auto admitted = executor.submit(job);

    if (!admitted) {
      return std::unexpected(backgroundError(admitted.error()));
    }

    ticket = std::move(*admitted);
    completion->generation = generation;
    completion->active = true;
    completion->listing.reset();

    return generation;
  } catch (const std::bad_alloc &) {
    return std::unexpected(TreeError::NO_MEMORY);
  }
}

std::expected<std::uint64_t, TreeError>
FileDialogBrowser::activate(const std::shared_ptr<const FileDialogListing> &listing, std::uint64_t token,
                            bool allFiles) {
  if (state_->owner != std::this_thread::get_id()) {
    return std::unexpected(TreeError::WRONG_THREAD);
  }

  if (!listing || !state_->completion->active || listing != state_->completion->listing ||
      listing->generation != state_->completion->generation) {
    return std::unexpected(TreeError::STALE_NODE);
  }

  const auto found = std::ranges::find(listing->entries, token, &FileDialogEntry::token);

  if (found == listing->entries.end()) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  if (listing->paged && found->directory) {
    try {
      FileDialogPageRequest page;

      page.filter = listing->filter;
      page.allFiles = allFiles;

      return requestPage(found->path, page);
    } catch (const std::bad_alloc &) {
      return std::unexpected(TreeError::NO_MEMORY);
    }
  }

  return request(found->path, !found->directory, allFiles);
}

std::expected<void, TreeError> FileDialogBrowser::cancel() {
  if (state_->owner != std::this_thread::get_id()) {
    return std::unexpected(TreeError::WRONG_THREAD);
  }

  state_->completion->active = false;
  state_->completion->listing.reset();
  state_->ticket.cancel();

  return {};
}

std::shared_ptr<const FileDialogListing> FileDialogBrowser::listing() const {
  return state_->owner == std::this_thread::get_id() ? state_->completion->listing : nullptr;
}
} // namespace portals
