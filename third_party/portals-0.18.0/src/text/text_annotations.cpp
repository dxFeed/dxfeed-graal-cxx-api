// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/text_annotations.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <limits>
#include <new>
#include <thread>
#include <utility>
#include <vector>

namespace portals {
namespace {

// Fresh char strings on the supported MSVC profile round capacity with a 15-byte
// mask and need a terminator. Debug containers also allocate a two-pointer proxy.
// libstdc++ fresh copies allocate payload plus a terminator without that proxy.
// Each possible allocation gets its own alignment allowance inside the fixed arena.
constexpr std::size_t STRING_ROUNDING_BYTES = 16;
constexpr std::size_t CONTAINER_PROXY_BYTES = 2 * sizeof(void *);
constexpr std::size_t ALLOCATION_ALIGNMENT_BYTES = alignof(std::max_align_t) - 1;
constexpr std::size_t STRING_STORAGE_EXTRA_BYTES =
  STRING_ROUNDING_BYTES + CONTAINER_PROXY_BYTES + 2 * ALLOCATION_ALIGNMENT_BYTES;
constexpr std::size_t RESULT_CONTAINER_EXTRA_BYTES = 2 * (CONTAINER_PROXY_BYTES + 2 * ALLOCATION_ALIGNMENT_BYTES);
constexpr std::size_t WORK_METADATA_BYTES = 4096;
constexpr std::size_t SLOT_METADATA_BYTES = 4096;

bool addSize(std::size_t &total, std::size_t amount) noexcept {
  if (amount > std::numeric_limits<std::size_t>::max() - total) {
    return false;
  }

  total += amount;

  return true;
}

bool addArraySize(std::size_t &total, std::size_t count, std::size_t element) noexcept {
  if (count > std::numeric_limits<std::size_t>::max() / element) {
    return false;
  }

  return addSize(total, count * element);
}

bool validUtf8(std::string_view text) noexcept {
  for (std::size_t i = 0; i < text.size();) {
    const auto first = static_cast<unsigned char>(text[i]);

    if (first < 0x80) {
      ++i;

      continue;
    }

    std::size_t length{};
    char32_t scalar{};
    char32_t minimum{};

    if (first >= 0xc2 && first <= 0xdf) {
      length = 2;
      scalar = first & 0x1f;
      minimum = 0x80;
    } else if (first >= 0xe0 && first <= 0xef) {
      length = 3;
      scalar = first & 0x0f;
      minimum = 0x800;
    } else if (first >= 0xf0 && first <= 0xf4) {
      length = 4;
      scalar = first & 0x07;
      minimum = 0x10000;
    } else {
      return false;
    }

    if (length > text.size() - i) {
      return false;
    }

    for (std::size_t j = 1; j < length; ++j) {
      const auto next = static_cast<unsigned char>(text[i + j]);

      if ((next & 0xc0) != 0x80) {
        return false;
      }

      scalar = (scalar << 6) | (next & 0x3f);
    }

    if (scalar < minimum || scalar > 0x10ffff || (scalar >= 0xd800 && scalar <= 0xdfff)) {
      return false;
    }

    i += length;
  }

  return true;
}

bool validStamp(SourceStamp stamp) noexcept {
  return stamp.instance != 0 && stamp.epoch != 0;
}

auto keyStrings(const TextAnnotationKey &key) noexcept {
  return std::array<std::string_view, 7>{key.representation, key.decoding,       key.language, key.options,
                                         key.backend,        key.backendVersion, key.region};
}

bool validKey(const TextAnnotationKey &key, std::size_t textSize) noexcept {
  if (!validStamp(key.resource.identity) || !key.resource.lineage || !validStamp(key.session) || !key.revision ||
      key.sourceLength != textSize || key.sourceOffset > std::numeric_limits<std::uint64_t>::max() - key.sourceLength) {
    return false;
  }

  const auto strings = keyStrings(key);

  for (std::size_t i = 0; i < strings.size(); ++i) {
    if ((strings[i].empty() && i != 3) || strings[i].find('\0') != std::string_view::npos || !validUtf8(strings[i])) {
      return false;
    }
  }

  return true;
}

bool validLimits(const TextAnnotationLimits &limits) noexcept {
  return limits.maxSnapshotBytes && limits.maxKeyBytes && limits.maxRoles &&
         limits.maxRoles <= std::numeric_limits<std::uint32_t>::max() && limits.maxRoleBytes && limits.maxRuns &&
         limits.maxResultBytes > SourceArena::METADATA_BYTES && limits.maxWorkBytes;
}

TextAnnotationKey cloneKey(const TextAnnotationKey &key, std::pmr::memory_resource *memory) {
  return {key.resource,
          key.session,
          key.revision,
          std::pmr::string(key.representation, memory),
          std::pmr::string(key.decoding, memory),
          std::pmr::string(key.language, memory),
          std::pmr::string(key.options, memory),
          std::pmr::string(key.backend, memory),
          std::pmr::string(key.backendVersion, memory),
          std::pmr::string(key.region, memory),
          key.sourceOffset,
          key.sourceLength};
}

bool validRoleName(std::string_view key) noexcept {
  bool hasNamespace{};
  bool segment{};

  for (const unsigned char ch : key) {
    if (ch == '.') {
      if (!segment) {
        return false;
      }

      hasNamespace = true;
      segment = false;
    } else if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' ||
               ch == '_') {
      segment = true;
    } else {
      return false;
    }
  }

  return hasNamespace && segment;
}

bool validRole(std::optional<SemanticRole> role) noexcept {
  return !role || (*role >= SemanticRole::NORMAL && *role <= SemanticRole::MARKUP);
}

bool validAccuracy(DocumentSyntaxAccuracy accuracy) noexcept {
  return accuracy == DocumentSyntaxAccuracy::NONE || accuracy == DocumentSyntaxAccuracy::PREVIEW ||
         accuracy == DocumentSyntaxAccuracy::EXACT;
}

} // namespace

bool TextAnnotationKey::operator==(const TextAnnotationKey &other) const noexcept {
  return resource == other.resource && session == other.session && revision == other.revision &&
         representation == other.representation && decoding == other.decoding && language == other.language &&
         options == other.options && backend == other.backend && backendVersion == other.backendVersion &&
         region == other.region && sourceOffset == other.sourceOffset && sourceLength == other.sourceLength;
}

struct TextAnnotationSnapshot::Impl {
  std::shared_ptr<SourceBudget> budget;
  std::shared_ptr<SourceArena> arena;
  TextAnnotationKey key;
  std::pmr::string text;
  TextAnnotationLimits limits;

  Impl(std::shared_ptr<SourceBudget> root, std::shared_ptr<SourceArena> storage, const TextAnnotationKey &identity,
       std::string_view bytes, TextAnnotationLimits policy)
      : budget(std::move(root)), arena(std::move(storage)), key(cloneKey(identity, arena.get())),
        text(bytes, arena.get()), limits(policy) {
  }
};

TextAnnotationSnapshot::TextAnnotationSnapshot(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {
}

TextAnnotationSnapshot::~TextAnnotationSnapshot() = default;

std::expected<std::shared_ptr<const TextAnnotationSnapshot>, SourceError>
TextAnnotationSnapshot::create(const TextAnnotationKey &key, std::string_view text,
                               std::shared_ptr<SourceBudget> budget, TextAnnotationLimits limits) {
  if (!budget || !validLimits(limits)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  std::size_t keyBytes{};

  for (const auto value : keyStrings(key)) {
    if (!addSize(keyBytes, value.size())) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }
  }

  if (text.size() > limits.maxSnapshotBytes || keyBytes > limits.maxKeyBytes) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  if (!validKey(key, text.size()) || !validUtf8(text)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  const auto stringCount = keyStrings(key).size() + 1; // Seven key fields and one immutable source string.
  std::size_t capacity = SourceArena::METADATA_BYTES;

  if (!addArraySize(capacity, stringCount, STRING_STORAGE_EXTRA_BYTES) || !addSize(capacity, keyBytes) ||
      !addSize(capacity, text.size())) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  auto credit = budget->reserve({capacity, 0, 0, 0});

  if (!credit) {
    return std::unexpected(credit.error());
  }

  auto arena = SourceArena::create(std::move(*credit));

  if (!arena) {
    return std::unexpected(arena.error());
  }

  try {
    auto impl = std::make_unique<Impl>(std::move(budget), std::move(*arena), key, text, limits);

    return std::shared_ptr<const TextAnnotationSnapshot>(new TextAnnotationSnapshot(std::move(impl)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

const TextAnnotationKey &TextAnnotationSnapshot::key() const noexcept {
  return impl_->key;
}

std::string_view TextAnnotationSnapshot::text() const noexcept {
  return impl_->text;
}

const TextAnnotationLimits &TextAnnotationSnapshot::limits() const noexcept {
  return impl_->limits;
}

std::shared_ptr<SourceBudget> TextAnnotationSnapshot::capacityRoot() const noexcept {
  return impl_->budget;
}

bool TextAnnotationSnapshot::scalarBoundary(std::uint64_t offset) const noexcept {
  return offset <= impl_->text.size() &&
         (offset == impl_->text.size() ||
          (static_cast<unsigned char>(impl_->text[static_cast<std::size_t>(offset)]) & 0xc0) != 0x80);
}

struct TextAnnotations::Impl {
  std::shared_ptr<const TextAnnotationSnapshot> snapshot;
  std::shared_ptr<SourceArena> arena;
  std::pmr::vector<TextAnnotationRole> roles;
  std::pmr::vector<TextAnnotationRun> runs;
  TextAnnotationCoverage coverage;
  char *roleStorage{};
  std::size_t roleBytes{};

  Impl(std::shared_ptr<const TextAnnotationSnapshot> source, std::shared_ptr<SourceArena> storage)
      : snapshot(std::move(source)), arena(std::move(storage)), roles(arena.get()), runs(arena.get()) {
  }
};

TextAnnotations::TextAnnotations(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {
}

TextAnnotations::~TextAnnotations() = default;

const std::shared_ptr<const TextAnnotationSnapshot> &TextAnnotations::snapshot() const noexcept {
  return impl_->snapshot;
}

std::span<const TextAnnotationRole> TextAnnotations::roles() const noexcept {
  return impl_->roles;
}

std::span<const TextAnnotationRun> TextAnnotations::runs() const noexcept {
  return impl_->runs;
}

TextAnnotationCoverage TextAnnotations::coverage() const noexcept {
  return impl_->coverage;
}

struct TextAnnotationBuilder::Impl {
  std::unique_ptr<TextAnnotations::Impl> result;
};

TextAnnotationBuilder::TextAnnotationBuilder(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {
}

TextAnnotationBuilder::~TextAnnotationBuilder() = default;
TextAnnotationBuilder::TextAnnotationBuilder(TextAnnotationBuilder &&) noexcept = default;
TextAnnotationBuilder &TextAnnotationBuilder::operator=(TextAnnotationBuilder &&) noexcept = default;

std::expected<std::size_t, SourceError>
TextAnnotationBuilder::storageBytes(std::size_t maxRoles, std::size_t maxRoleBytes, std::size_t maxRuns) noexcept {
  std::size_t capacity = SourceArena::METADATA_BYTES + RESULT_CONTAINER_EXTRA_BYTES;

  if (!addArraySize(capacity, maxRoles, sizeof(TextAnnotationRole)) ||
      !addArraySize(capacity, maxRuns, sizeof(TextAnnotationRun)) || !addSize(capacity, maxRoleBytes)) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  return capacity;
}

std::expected<TextAnnotationBuilder, SourceError>
TextAnnotationBuilder::create(std::shared_ptr<const TextAnnotationSnapshot> snapshot) {
  if (!snapshot) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  const auto &limits = snapshot->limits();
  const auto capacity = storageBytes(limits.maxRoles, limits.maxRoleBytes, limits.maxRuns);

  if (!capacity || *capacity > limits.maxResultBytes) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  auto credit = snapshot->impl_->budget->reserve({*capacity, 0, 0, 0});

  if (!credit) {
    return std::unexpected(credit.error());
  }

  auto arena = SourceArena::create(std::move(*credit));

  if (!arena) {
    return std::unexpected(arena.error());
  }

  try {
    auto impl = std::make_unique<Impl>();

    impl->result = std::make_unique<TextAnnotations::Impl>(std::move(snapshot), std::move(*arena));
    impl->result->roles.reserve(limits.maxRoles);
    impl->result->runs.reserve(limits.maxRuns);
    impl->result->roleStorage = static_cast<char *>(impl->result->arena->allocate(limits.maxRoleBytes, alignof(char)));

    return TextAnnotationBuilder(std::move(impl));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::expected<std::uint32_t, SourceError> TextAnnotationBuilder::internRole(std::string_view key,
                                                                            std::optional<SemanticRole> fallback) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (!validRoleName(key) || !validRole(fallback)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  auto &result = *impl_->result;
  const auto &limits = result.snapshot->limits();

  for (std::size_t i = 0; i < result.roles.size(); ++i) {
    if (result.roles[i].key == key) {
      if (result.roles[i].fallback != fallback) {
        return std::unexpected(SourceError::INVALID_ARGUMENT);
      }

      return static_cast<std::uint32_t>(i);
    }
  }

  if (result.roles.size() >= limits.maxRoles || key.size() > limits.maxRoleBytes - result.roleBytes) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  char *const destination = result.roleStorage + result.roleBytes;

  std::memcpy(destination, key.data(), key.size());
  result.roles.push_back({std::string_view(destination, key.size()), fallback});
  result.roleBytes += key.size();

  return static_cast<std::uint32_t>(result.roles.size() - 1);
}

std::expected<void, SourceError> TextAnnotationBuilder::append(TextAnnotationRun run) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  auto &result = *impl_->result;
  const auto length = result.snapshot->text().size();

  if (!run.byteLength || run.role >= result.roles.size() || run.byteOffset > length ||
      run.byteLength > length - run.byteOffset || !result.snapshot->scalarBoundary(run.byteOffset) ||
      !result.snapshot->scalarBoundary(run.byteOffset + run.byteLength)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (!result.runs.empty()) {
    auto &previous = result.runs.back();
    const auto previousEnd = previous.byteOffset + previous.byteLength;

    if (run.byteOffset < previousEnd) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }

    if (run.byteOffset == previousEnd && run.role == previous.role) {
      previous.byteLength += run.byteLength;

      return {};
    }
  }

  if (result.runs.size() >= result.snapshot->limits().maxRuns) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  result.runs.push_back(run);

  return {};
}

std::expected<std::shared_ptr<const TextAnnotations>, SourceError>
TextAnnotationBuilder::finish(TextAnnotationCoverage coverage) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  const auto &result = *impl_->result;
  const auto length = result.snapshot->text().size();

  if (!validAccuracy(coverage.accuracy) ||
      (coverage.accuracy == DocumentSyntaxAccuracy::EXACT && !coverage.completed) ||
      (!coverage.byteLength && length != 0) || coverage.byteOffset > length ||
      coverage.byteLength > length - coverage.byteOffset || !result.snapshot->scalarBoundary(coverage.byteOffset) ||
      !result.snapshot->scalarBoundary(coverage.byteOffset + coverage.byteLength)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (!result.runs.empty() &&
      (result.runs.front().byteOffset < coverage.byteOffset ||
       result.runs.back().byteOffset + result.runs.back().byteLength > coverage.byteOffset + coverage.byteLength)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  try {
    auto owner = std::shared_ptr<TextAnnotations>(new TextAnnotations(nullptr));

    impl_->result->coverage = coverage;
    owner->impl_ = std::move(impl_->result);
    impl_.reset();

    return std::shared_ptr<const TextAnnotations>(std::move(owner));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

const std::shared_ptr<const TextAnnotationSnapshot> &TextAnnotationTicket::snapshot() const noexcept {
  return snapshot_;
}

struct TextAnnotationWork::Control {
  SourceCredit credit;
  std::atomic<bool> cancelled{};
};

TextAnnotationWork::TextAnnotationWork(TextAnnotationTicket ticket, std::shared_ptr<Control> control) noexcept
    : ticket_(std::move(ticket)), control_(std::move(control)) {
}

TextAnnotationWork::~TextAnnotationWork() {
  release();
}

TextAnnotationWork::TextAnnotationWork(TextAnnotationWork &&) noexcept = default;

TextAnnotationWork &TextAnnotationWork::operator=(TextAnnotationWork &&other) noexcept {
  if (this != &other) {
    release();
    ticket_ = std::move(other.ticket_);
    control_ = std::move(other.control_);
  }

  return *this;
}

void TextAnnotationWork::release() noexcept {
  control_.reset();
}

const TextAnnotationTicket &TextAnnotationWork::ticket() const noexcept {
  return ticket_;
}

bool TextAnnotationWork::stopRequested() const noexcept {
  return !control_ || control_->cancelled.load(std::memory_order_relaxed);
}

struct TextAnnotationSlot::Impl {
  SourceCredit credit;
  std::shared_ptr<SourceBudget> budget;
  std::thread::id owner{std::this_thread::get_id()};
  SourceStamp identity;
  std::uint64_t generation{};
  bool retired{};
  TextAnnotationTicket pending;
  std::shared_ptr<const TextAnnotationSnapshot> desired;
  std::shared_ptr<const TextAnnotations> current;
  std::weak_ptr<TextAnnotationWork::Control> active;

  void cancelActive() noexcept {
    if (const auto control = active.lock()) {
      control->cancelled.store(true, std::memory_order_relaxed);
    }
  }

  void close() noexcept {
    retired = true;
    cancelActive();
    pending = {};
    desired.reset();
    current.reset();
  }

  std::expected<void, SourceError> checkOwner() const noexcept {
    if (owner != std::this_thread::get_id()) {
      return std::unexpected(SourceError::WRONG_THREAD);
    }

    if (retired) {
      return std::unexpected(SourceError::CLOSED);
    }

    return {};
  }

  std::expected<void, SourceError> nextGeneration() noexcept {
    if (generation == std::numeric_limits<std::uint64_t>::max()) {
      close();

      return std::unexpected(SourceError::IDENTITY_EXHAUSTED);
    }

    ++generation;
    cancelActive();

    return {};
  }
};

TextAnnotationSlot::TextAnnotationSlot(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {
}

TextAnnotationSlot::~TextAnnotationSlot() {
  if (impl_) {
    impl_->close();
  }
}

TextAnnotationSlot::TextAnnotationSlot(TextAnnotationSlot &&) noexcept = default;

TextAnnotationSlot &TextAnnotationSlot::operator=(TextAnnotationSlot &&other) noexcept {
  if (this != &other) {
    if (impl_) {
      impl_->close();
    }

    impl_ = std::move(other.impl_);
  }

  return *this;
}

std::expected<TextAnnotationSlot, SourceError> TextAnnotationSlot::create(std::shared_ptr<SourceBudget> budget) {
  if (!budget) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  auto credit = budget->reserve({SLOT_METADATA_BYTES, 0, 0, 1});

  if (!credit) {
    return std::unexpected(credit.error());
  }

  const auto identity = ModelResource::create();

  if (!identity) {
    return std::unexpected(identity.error());
  }

  try {
    auto impl = std::make_unique<Impl>();

    impl->credit = std::move(*credit);
    impl->budget = std::move(budget);
    impl->identity = identity->identity;

    return TextAnnotationSlot(std::move(impl));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::expected<TextAnnotationTicket, SourceError>
TextAnnotationSlot::request(std::shared_ptr<const TextAnnotationSnapshot> snapshot) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (const auto checked = impl_->checkOwner(); !checked) {
    return std::unexpected(checked.error());
  }

  if (const auto next = impl_->nextGeneration(); !next) {
    return std::unexpected(next.error());
  }

  impl_->pending = {};

  if (!snapshot) {
    impl_->desired.reset();
    impl_->current.reset();

    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (impl_->current && !(impl_->current->snapshot()->key() == snapshot->key())) {
    impl_->current.reset();
  }

  impl_->desired = std::move(snapshot);
  impl_->pending.slot_ = impl_->identity;
  impl_->pending.generation_ = impl_->generation;
  impl_->pending.snapshot_ = impl_->desired;

  return impl_->pending;
}

std::expected<TextAnnotationWork, SourceError> TextAnnotationSlot::takePending() {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (const auto checked = impl_->checkOwner(); !checked) {
    return std::unexpected(checked.error());
  }

  if (!impl_->active.expired()) {
    return std::unexpected(SourceError::WOULD_BLOCK);
  }

  if (!impl_->pending.snapshot_) {
    return std::unexpected(SourceError::ROW_NOT_FOUND);
  }

  auto credit = impl_->budget->reserve({WORK_METADATA_BYTES, 0, 1, 0});

  if (!credit) {
    return std::unexpected(credit.error());
  }

  try {
    auto control = std::make_shared<TextAnnotationWork::Control>();

    control->credit = std::move(*credit);
    impl_->active = control;

    TextAnnotationWork work(std::move(impl_->pending), std::move(control));

    impl_->pending = {};

    return work;
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::expected<void, SourceError> TextAnnotationSlot::invalidate() {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (const auto checked = impl_->checkOwner(); !checked) {
    return std::unexpected(checked.error());
  }

  if (const auto next = impl_->nextGeneration(); !next) {
    return std::unexpected(next.error());
  }

  impl_->pending = {};
  impl_->desired.reset();
  impl_->current.reset();

  return {};
}

std::expected<void, SourceError> TextAnnotationSlot::retire() {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (impl_->owner != std::this_thread::get_id()) {
    return std::unexpected(SourceError::WRONG_THREAD);
  }

  impl_->close();

  return {};
}

std::expected<void, SourceError> TextAnnotationSlot::publish(const TextAnnotationTicket &ticket,
                                                             const TextAnnotationKey &liveKey,
                                                             std::shared_ptr<const TextAnnotations> result) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (const auto checked = impl_->checkOwner(); !checked) {
    return std::unexpected(checked.error());
  }

  if (!result || !ticket.snapshot_) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (ticket.slot_ != impl_->identity || ticket.generation_ != impl_->generation || !impl_->desired ||
      !(ticket.snapshot_->key() == impl_->desired->key()) || !(liveKey == impl_->desired->key()) ||
      !(result->snapshot()->key() == liveKey)) {
    return std::unexpected(SourceError::REVISION_CHANGED);
  }

  impl_->current = std::move(result);
  impl_->pending = {};

  return {};
}

std::expected<std::shared_ptr<const TextAnnotations>, SourceError>
TextAnnotationSlot::current(const TextAnnotationKey &liveKey) const {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (const auto checked = impl_->checkOwner(); !checked) {
    return std::unexpected(checked.error());
  }

  if (impl_->current && !(impl_->current->snapshot()->key() == liveKey)) {
    return std::shared_ptr<const TextAnnotations>{};
  }

  return impl_->current;
}

} // namespace portals
