// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_scratch_store.hpp"

#if defined(PORTALS_CODE_SCRATCH_STORE_TESTING)
#  include "code_scratch_store_test_access.hpp"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <new>
#include <utility>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <fcntl.h>
#  include <io.h>
#  include <windows.h>
#else
#  include <sys/types.h>
#endif

namespace portals::detail {
struct CodeScratchImpl {
  std::FILE *file{};
  std::unique_ptr<std::byte[]> page;
  std::size_t pageBytes{};
  std::uint64_t size{};
  std::uint64_t pageBase{};
  std::size_t pageEnd{};
  bool pageCached{};
  bool pageDirty{};
  bool poisoned{};
  SourceError poisonError{SourceError::IO_ERROR};
#if defined(PORTALS_CODE_SCRATCH_STORE_TESTING)
  CodeScratchTestHooks *testHooks{};
#endif

  ~CodeScratchImpl() {
    if (file) {
      (void)std::fclose(file);
      file = nullptr;
    }
  }
};

static_assert(sizeof(CodeScratchImpl) < CodeScratchStore::FIXED_CREDIT_BYTES / 2);
static_assert(sizeof(CodeScratchStore) + sizeof(CodeScratchImpl) < CodeScratchStore::FIXED_CREDIT_BYTES);

namespace {
std::uint64_t maxFileOffset() noexcept {
#if defined(_WIN32)
  return static_cast<std::uint64_t>(std::numeric_limits<__int64>::max());
#else
  return static_cast<std::uint64_t>(std::numeric_limits<off_t>::max());
#endif
}

bool seekFile(std::FILE *file, std::uint64_t offset) noexcept {
  if (!file || offset > maxFileOffset()) {
    return false;
  }
#if defined(_WIN32)
  return ::_fseeki64(file, static_cast<__int64>(offset), SEEK_SET) == 0;
#else
  return ::fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
}

#if defined(_WIN32)
constexpr unsigned WINDOWS_CREATE_ATTEMPTS = 16;
constexpr std::size_t WINDOWS_MAX_PATH_CHARS = MAX_PATH;
std::atomic<std::uint64_t> scratchNameCounter{1};

bool appendWideLiteral(std::array<wchar_t, WINDOWS_MAX_PATH_CHARS> &path, std::size_t &length,
                       const wchar_t *literal) noexcept {
  while (*literal != L'\0') {
    if (length + 1 >= path.size()) {
      return false;
    }
    path[length++] = *literal++;
  }
  return true;
}

bool appendWideUnsigned(std::array<wchar_t, WINDOWS_MAX_PATH_CHARS> &path, std::size_t &length,
                        std::uint64_t value) noexcept {
  wchar_t digits[24]{};
  std::size_t count{};
  do {
    digits[count++] = static_cast<wchar_t>(L'0' + value % 10);
    value /= 10;
  } while (value != 0);
  if (count >= path.size() - length) {
    return false;
  }
  while (count != 0) {
    path[length++] = digits[--count];
  }
  return true;
}
#endif

std::expected<std::FILE *, SourceError> openScratchFile() noexcept {
#if defined(__EMSCRIPTEN__)
  // The default browser /tmp uses MEMFS: spilling there would retain the full
  // source-sized artifact in RAM instead of providing bounded resident storage.
  return std::unexpected(SourceError::UNSUPPORTED);
#elif defined(_WIN32)
  std::array<wchar_t, WINDOWS_MAX_PATH_CHARS> tempDirectory{};
  const DWORD tempLength = ::GetTempPathW(static_cast<DWORD>(tempDirectory.size()), tempDirectory.data());
  if (tempLength == 0) {
    return std::unexpected(SourceError::IO_ERROR);
  }
  if (static_cast<std::size_t>(tempLength) >= tempDirectory.size()) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }
  std::size_t baseLength = static_cast<std::size_t>(tempLength);
  if (tempDirectory[baseLength - 1] != L'\\' && tempDirectory[baseLength - 1] != L'/') {
    if (baseLength + 1 >= tempDirectory.size()) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }
    tempDirectory[baseLength++] = L'\\';
    tempDirectory[baseLength] = L'\0';
  }
  const std::uint64_t processId = static_cast<std::uint64_t>(::GetCurrentProcessId());
  const std::uint64_t tick = static_cast<std::uint64_t>(::GetTickCount64());
  for (unsigned attempt = 0; attempt < WINDOWS_CREATE_ATTEMPTS; ++attempt) {
    std::array<wchar_t, WINDOWS_MAX_PATH_CHARS> candidate{};
    std::copy_n(tempDirectory.begin(), baseLength, candidate.begin());
    std::size_t length = baseLength;
    const std::uint64_t counter = scratchNameCounter.fetch_add(1, std::memory_order_relaxed);
    if (!appendWideLiteral(candidate, length, L"prtls-scratch-") || !appendWideUnsigned(candidate, length, processId) ||
        !appendWideLiteral(candidate, length, L"-") || !appendWideUnsigned(candidate, length, tick) ||
        !appendWideLiteral(candidate, length, L"-") || !appendWideUnsigned(candidate, length, counter) ||
        !appendWideLiteral(candidate, length, L".tmp")) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }
    candidate[length] = L'\0';
    const HANDLE handle = ::CreateFileW(candidate.data(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
      const DWORD lastError = ::GetLastError();
      if (lastError == ERROR_FILE_EXISTS || lastError == ERROR_ALREADY_EXISTS) {
        continue;
      }
      return std::unexpected(SourceError::IO_ERROR);
    }
    const int descriptor = ::_open_osfhandle(reinterpret_cast<std::intptr_t>(handle), _O_RDWR | _O_BINARY);
    if (descriptor == -1) {
      (void)::CloseHandle(handle);
      return std::unexpected(SourceError::IO_ERROR);
    }
    std::FILE *file = ::_fdopen(descriptor, "w+b");
    if (!file) {
      (void)::_close(descriptor);
      return std::unexpected(SourceError::IO_ERROR);
    }
    if (std::setvbuf(file, nullptr, _IONBF, 0) != 0) {
      (void)std::fclose(file);
      return std::unexpected(SourceError::IO_ERROR);
    }
    return file;
  }
  return std::unexpected(SourceError::IO_ERROR);
#else
  std::FILE *file = std::tmpfile();
  if (!file) {
    return std::unexpected(SourceError::IO_ERROR);
  }
  if (std::setvbuf(file, nullptr, _IONBF, 0) != 0) {
    (void)std::fclose(file);
    return std::unexpected(SourceError::IO_ERROR);
  }
  return file;
#endif
}

bool readFileAt(std::FILE *file, std::uint64_t offset, std::byte *destination, std::size_t count) noexcept {
  if (count == 0) {
    return true;
  }
  if (!seekFile(file, offset)) {
    return false;
  }
  std::size_t done{};
  while (done < count) {
    const auto read = std::fread(destination + done, 1, count - done, file);
    if (read == 0) {
      return false;
    }
    done += read;
  }
  return true;
}

bool writeFileAt(std::FILE *file, std::uint64_t offset, const std::byte *source, std::size_t count) noexcept {
  if (count == 0) {
    return true;
  }
  if (!seekFile(file, offset)) {
    return false;
  }
  std::size_t done{};
  while (done < count) {
    const auto written = std::fwrite(source + done, 1, count - done, file);
    if (written == 0) {
      return false;
    }
    done += written;
  }
  return true;
}

SourceError poisonStore(CodeScratchImpl &impl, SourceError error) noexcept {
  if (!impl.poisoned) {
    impl.poisoned = true;
    impl.poisonError = error;
  }
  return impl.poisonError;
}

bool flushDirtyPage(CodeScratchImpl &impl) noexcept {
  if (!impl.pageDirty) {
    return true;
  }
  if (impl.pageEnd != 0) {
#if defined(PORTALS_CODE_SCRATCH_STORE_TESTING)
    if (impl.testHooks && impl.testHooks->failAfterSuccessfulFlushes != 0 &&
        impl.testHooks->successfulFlushes >= impl.testHooks->failAfterSuccessfulFlushes) {
      ++impl.testHooks->injectedFailures;
      return false;
    }
#endif
    if (!writeFileAt(impl.file, impl.pageBase, impl.page.get(), impl.pageEnd)) {
      return false;
    }
    if (std::fflush(impl.file) != 0) {
      return false;
    }
#if defined(PORTALS_CODE_SCRATCH_STORE_TESTING)
    if (impl.testHooks) {
      ++impl.testHooks->successfulFlushes;
    }
#endif
  }
  impl.pageDirty = false;
  return true;
}

bool loadPage(CodeScratchImpl &impl, std::uint64_t base) noexcept {
  if (impl.pageCached && impl.pageBase == base) {
    return true;
  }
  if (impl.pageCached && impl.pageDirty) {
    if (!flushDirtyPage(impl)) {
      return false;
    }
  }
  impl.pageCached = false;
  std::size_t existing{};
  if (base < impl.size) {
    const auto available = impl.size - base;
    existing = static_cast<std::size_t>(std::min<std::uint64_t>(impl.pageBytes, available));
  }
  if (existing != 0 && !readFileAt(impl.file, base, impl.page.get(), existing)) {
    return false;
  }
  if (existing < impl.pageBytes) {
    std::memset(impl.page.get() + existing, 0, impl.pageBytes - existing);
  }
  impl.pageBase = base;
  impl.pageEnd = existing;
  impl.pageCached = true;
  impl.pageDirty = false;
  return true;
}

bool ensurePage(CodeScratchImpl &impl, std::uint64_t position) noexcept {
  const auto base = (position / impl.pageBytes) * impl.pageBytes;
  return loadPage(impl, base);
}
} // namespace

CodeScratchExtent::CodeScratchExtent(std::shared_ptr<CodeScratchBudget> root, std::uint64_t bytes) noexcept
    : root_(std::move(root)), bytes_(bytes) {
}

CodeScratchExtent::~CodeScratchExtent() {
  if (root_ && bytes_ != 0) {
    root_->release(bytes_);
  }
}

CodeScratchExtent::CodeScratchExtent(CodeScratchExtent &&other) noexcept
    : root_(std::move(other.root_)), bytes_(other.bytes_) {
  other.bytes_ = 0;
}

CodeScratchExtent &CodeScratchExtent::operator=(CodeScratchExtent &&other) noexcept {
  if (this != &other) {
    if (root_ && bytes_ != 0) {
      root_->release(bytes_);
    }
    root_ = std::move(other.root_);
    bytes_ = other.bytes_;
    other.bytes_ = 0;
  }
  return *this;
}

std::uint64_t CodeScratchExtent::bytes() const noexcept {
  return bytes_;
}

void CodeScratchExtent::absorb(CodeScratchExtent &&other) noexcept {
  if (other.bytes_ == 0) {
    return;
  }
  // Store callers only merge an extent from the same budget root.
  if (!root_) {
    root_ = std::move(other.root_);
    bytes_ = other.bytes_;
  } else {
    bytes_ += other.bytes_;
  }
  other.bytes_ = 0;
  other.root_.reset();
}

CodeScratchBudget::CodeScratchBudget(std::uint64_t maxBytes) noexcept : maxBytes_(maxBytes) {
}

std::expected<std::shared_ptr<CodeScratchBudget>, SourceError> CodeScratchBudget::create(std::uint64_t maxBytes) {
  try {
    auto budget = std::shared_ptr<CodeScratchBudget>(new CodeScratchBudget(maxBytes));
    budget->self_ = budget;
    return budget;
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::expected<CodeScratchExtent, SourceError> CodeScratchBudget::reserve(std::uint64_t bytes) noexcept {
  if (bytes == 0) {
    return CodeScratchExtent{};
  }
  if (bytes > maxBytes_) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }
  auto root = self_.lock();
  if (!root) {
    return std::unexpected(SourceError::CLOSED);
  }
  std::uint64_t used = usedBytes_.load(std::memory_order_relaxed);
  for (;;) {
    if (used > maxBytes_ || bytes > maxBytes_ - used) {
      return std::unexpected(SourceError::WOULD_BLOCK);
    }
    if (usedBytes_.compare_exchange_weak(used, used + bytes, std::memory_order_acq_rel, std::memory_order_relaxed)) {
      return CodeScratchExtent(std::move(root), bytes);
    }
  }
}

std::uint64_t CodeScratchBudget::maxBytes() const noexcept {
  return maxBytes_;
}

std::uint64_t CodeScratchBudget::usedBytes() const noexcept {
  return usedBytes_.load(std::memory_order_acquire);
}

void CodeScratchBudget::release(std::uint64_t bytes) noexcept {
  if (bytes != 0) {
    usedBytes_.fetch_sub(bytes, std::memory_order_acq_rel);
  }
}

CodeScratchStore::CodeScratchStore(SourceCredit credit, std::shared_ptr<CodeScratchBudget> diskBudget,
                                   std::unique_ptr<CodeScratchImpl> impl) noexcept
    : credit_(std::move(credit)), diskBudget_(std::move(diskBudget)), diskExtent_(), impl_(std::move(impl)) {
}

CodeScratchStore::~CodeScratchStore() = default;

CodeScratchStore::CodeScratchStore(CodeScratchStore &&other) noexcept
    : credit_(std::move(other.credit_)), diskBudget_(std::move(other.diskBudget_)),
      diskExtent_(std::move(other.diskExtent_)), impl_(std::move(other.impl_)) {
}

CodeScratchStore &CodeScratchStore::operator=(CodeScratchStore &&other) noexcept {
  if (this != &other) {
    impl_.reset();
    diskExtent_ = CodeScratchExtent{};
    diskBudget_.reset();
    credit_ = SourceCredit{};
    credit_ = std::move(other.credit_);
    diskBudget_ = std::move(other.diskBudget_);
    diskExtent_ = std::move(other.diskExtent_);
    impl_ = std::move(other.impl_);
  }
  return *this;
}

std::expected<CodeScratchStore, SourceError> CodeScratchStore::create(std::shared_ptr<SourceBudget> budget,
                                                                      std::shared_ptr<CodeScratchBudget> diskBudget,
                                                                      CodeScratchOptions options) {
  if (!budget || !diskBudget) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }
  if (options.pageBytes == 0 || options.pageBytes > CodeScratchOptions::MAX_PAGE_BYTES) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }
  try {
    const SourceBudgetUsage usage{CodeScratchStore::FIXED_CREDIT_BYTES + options.pageBytes,
                                  CodeScratchStore::CACHE_CREDIT_PAGES, 0, 0};
    auto credit = budget->reserve(usage);
    if (!credit) {
      return std::unexpected(credit.error());
    }
    auto impl = std::make_unique<CodeScratchImpl>();
    impl->pageBytes = options.pageBytes;
    impl->page = std::make_unique<std::byte[]>(options.pageBytes);
    auto file = openScratchFile();
    if (!file) {
      return std::unexpected(file.error());
    }
    impl->file = *file;
    return CodeScratchStore(std::move(*credit), std::move(diskBudget), std::move(impl));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::uint64_t CodeScratchStore::size() const noexcept {
  return impl_ ? impl_->size : 0;
}

std::size_t CodeScratchStore::workspaceBytes() const noexcept {
  return credit_.usage().bytes;
}

std::expected<void, SourceError> CodeScratchStore::read(std::uint64_t offset, std::span<std::byte> destination) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }
  if (impl_->poisoned) {
    return std::unexpected(impl_->poisonError);
  }
  if (offset > impl_->size || destination.size() > impl_->size - offset) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }
  std::uint64_t position = offset;
  std::size_t destinationOffset{};
  std::size_t remaining = destination.size();
  while (remaining != 0) {
    const auto base = (position / impl_->pageBytes) * impl_->pageBytes;
    const auto inPage = static_cast<std::size_t>(position - base);
    const auto chunk = std::min<std::size_t>(remaining, impl_->pageBytes - inPage);
    if (!ensurePage(*impl_, position)) {
      return std::unexpected(poisonStore(*impl_, SourceError::IO_ERROR));
    }
    std::memcpy(destination.data() + destinationOffset, impl_->page.get() + inPage, chunk);
    position += static_cast<std::uint64_t>(chunk);
    destinationOffset += chunk;
    remaining -= chunk;
  }
  return {};
}

std::expected<void, SourceError> CodeScratchStore::write(std::uint64_t offset, std::span<const std::byte> source) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }
  if (impl_->poisoned) {
    return std::unexpected(impl_->poisonError);
  }
  if (offset > impl_->size) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }
  if (source.size() > std::numeric_limits<std::uint64_t>::max() - offset) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }
  const auto end = offset + static_cast<std::uint64_t>(source.size());
  if (end != 0 && end - 1 > maxFileOffset()) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }
  if (!diskBudget_) {
    return std::unexpected(SourceError::CLOSED);
  }
  const auto newSize = std::max(impl_->size, end);
  if (newSize > diskBudget_->maxBytes()) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }
  const auto extension = newSize - impl_->size;
  if (extension != 0) {
    auto extra = diskBudget_->reserve(extension);
    if (!extra) {
      return std::unexpected(extra.error());
    }
    diskExtent_.absorb(std::move(*extra));
  }
  if (source.empty()) {
    return {};
  }
  std::uint64_t position = offset;
  std::size_t sourceOffset{};
  std::size_t remaining = source.size();
  while (remaining != 0) {
    const auto base = (position / impl_->pageBytes) * impl_->pageBytes;
    const auto inPage = static_cast<std::size_t>(position - base);
    const auto chunk = std::min<std::size_t>(remaining, impl_->pageBytes - inPage);
    if (!ensurePage(*impl_, position)) {
      return std::unexpected(poisonStore(*impl_, SourceError::IO_ERROR));
    }
    std::memcpy(impl_->page.get() + inPage, source.data() + sourceOffset, chunk);
    const auto writtenEnd = inPage + chunk;
    if (writtenEnd > impl_->pageEnd) {
      impl_->pageEnd = writtenEnd;
    }
    impl_->pageDirty = true;
    position += static_cast<std::uint64_t>(chunk);
    sourceOffset += chunk;
    remaining -= chunk;
  }
  impl_->size = newSize;
  return {};
}

std::expected<void, SourceError> CodeScratchStore::flush() {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }
  if (impl_->poisoned) {
    return std::unexpected(impl_->poisonError);
  }
  if (!flushDirtyPage(*impl_)) {
    return std::unexpected(poisonStore(*impl_, SourceError::IO_ERROR));
  }
  return {};
}

#if defined(PORTALS_CODE_SCRATCH_STORE_TESTING)
void CodeScratchTestAccess::attach(CodeScratchStore &store, CodeScratchTestHooks &hooks) noexcept {
  if (store.impl_) {
    store.impl_->testHooks = &hooks;
  }
}
#endif

} // namespace portals::detail
