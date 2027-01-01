// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_document_storage.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <new>
#include <optional>
#include <utility>

namespace portals::detail {
namespace {
using LineRecord = std::array<std::byte, CodeLineIndex::RECORD_BYTES>;
inline constexpr std::size_t LINE_START_BYTES = sizeof(std::uint64_t);
inline constexpr std::size_t STATE_OFFSET = LINE_START_BYTES;
inline constexpr std::size_t LEVEL_OFFSET = STATE_OFFSET + sizeof(std::uint32_t);

template <class T> T readUnsigned(std::span<const std::byte> bytes) noexcept {
  T value{};

  for (std::size_t index = 0; index < sizeof(T); ++index) {
    value |= static_cast<T>(std::to_integer<std::uint8_t>(bytes[index])) << (index * 8);
  }

  return value;
}

template <class T> void writeUnsigned(std::span<std::byte> bytes, T value) noexcept {
  for (std::size_t index = 0; index < sizeof(T); ++index) {
    bytes[index] = static_cast<std::byte>((value >> (index * 8)) & 0xff);
  }
}

std::expected<LineRecord, SourceError> readRecord(CodeScratchStore &store, std::uint64_t line) {
  // The committed count also proves multiplication and end-position safety.
  const auto available = store.read(0, {});

  if (!available) {
    return std::unexpected(available.error());
  }

  if (line >= store.size() / CodeLineIndex::RECORD_BYTES) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  LineRecord record{};
  const auto read = store.read(line * CodeLineIndex::RECORD_BYTES, record);

  if (!read) {
    return std::unexpected(read.error());
  }

  return record;
}

std::expected<std::int32_t, SourceError> readField(CodeScratchStore &store, std::uint64_t line,
                                                   std::size_t fieldOffset) {
  auto record = readRecord(store, line);

  if (!record) {
    return std::unexpected(record.error());
  }

  return std::bit_cast<std::int32_t>(readUnsigned<std::uint32_t>(std::span(*record).subspan(fieldOffset)));
}

std::expected<void, SourceError> writeField(CodeScratchStore &store, std::uint64_t line, std::size_t fieldOffset,
                                            std::int32_t value) {
  auto record = readRecord(store, line);

  if (!record) {
    return std::unexpected(record.error());
  }

  writeUnsigned(std::span(*record).subspan(fieldOffset), std::bit_cast<std::uint32_t>(value));

  return store.write(line * CodeLineIndex::RECORD_BYTES, *record);
}
} // namespace

CodeLineIndex::CodeLineIndex(std::shared_ptr<CodeScratchBudget> diskBudget, CodeScratchStore store) noexcept
    : diskBudget_(std::move(diskBudget)), store_(std::move(store)) {
}

std::expected<CodeLineIndex, SourceError> CodeLineIndex::create(std::shared_ptr<SourceBudget> budget,
                                                                std::shared_ptr<CodeScratchBudget> diskBudget,
                                                                CodeScratchOptions options) {
  auto store = CodeScratchStore::create(std::move(budget), diskBudget, options);

  if (!store) {
    return std::unexpected(store.error());
  }

  return CodeLineIndex(std::move(diskBudget), std::move(*store));
}

std::expected<void, SourceError> CodeLineIndex::appendStart(std::uint64_t offset) {
  const auto available = store_.read(0, {});

  if (!available) {
    return std::unexpected(available.error());
  }

  const auto count = lineCount();

  if (count == 0) {
    if (offset != 0) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }
  } else {
    const auto previous = lineStart(count - 1);

    if (!previous) {
      return std::unexpected(previous.error());
    }

    if (offset <= *previous) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }
  }

  const auto extent = store_.size();

  if (extent > std::numeric_limits<std::uint64_t>::max() - RECORD_BYTES || extent > diskBudget_->maxBytes() ||
      RECORD_BYTES > diskBudget_->maxBytes() - extent) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  LineRecord record{};

  writeUnsigned(std::span(record), offset);
  writeUnsigned(std::span(record).subspan(LEVEL_OFFSET), std::bit_cast<std::uint32_t>(DEFAULT_LEVEL));

  return store_.write(extent, record);
}

std::uint64_t CodeLineIndex::lineCount() const noexcept {
  return store_.size() / RECORD_BYTES;
}

std::size_t CodeLineIndex::workspaceBytes() const noexcept {
  return store_.workspaceBytes();
}

std::expected<std::uint64_t, SourceError> CodeLineIndex::lineForPosition(std::uint64_t position) {
  const auto available = store_.read(0, {});

  if (!available) {
    return std::unexpected(available.error());
  }

  auto first = std::uint64_t{0};
  auto last = lineCount();

  if (last == 0) {
    return std::unexpected(SourceError::ROW_NOT_FOUND);
  }

  while (first < last) {
    const auto middle = first + (last - first) / 2;
    const auto start = lineStart(middle);

    if (!start) {
      return std::unexpected(start.error());
    }

    if (*start <= position) {
      first = middle + 1;
    } else {
      last = middle;
    }
  }

  return first - 1;
}

std::expected<std::uint64_t, SourceError> CodeLineIndex::lineStart(std::uint64_t line) {
  auto record = readRecord(store_, line);

  if (!record) {
    return std::unexpected(record.error());
  }

  return readUnsigned<std::uint64_t>(*record);
}

std::expected<std::int32_t, SourceError> CodeLineIndex::state(std::uint64_t line) {
  return readField(store_, line, STATE_OFFSET);
}

std::expected<void, SourceError> CodeLineIndex::setState(std::uint64_t line, std::int32_t value) {
  return writeField(store_, line, STATE_OFFSET, value);
}

std::expected<std::int32_t, SourceError> CodeLineIndex::level(std::uint64_t line) {
  return readField(store_, line, LEVEL_OFFSET);
}

std::expected<void, SourceError> CodeLineIndex::setLevel(std::uint64_t line, std::int32_t value) {
  return writeField(store_, line, LEVEL_OFFSET, value);
}

std::expected<void, SourceError> CodeLineIndex::flush() {
  return store_.flush();
}

namespace {
constexpr std::uint64_t NO_STYLE_PAYLOAD = std::numeric_limits<std::uint64_t>::max();
constexpr std::size_t DESCRIPTOR_TRANSFER_BYTES = 1024;

enum class StylePageKind : std::uint8_t {
  ZERO,
  UNIFORM,
  DENSE
};

struct StylePageDescriptor {
  std::uint64_t payload{NO_STYLE_PAYLOAD};
  std::uint16_t valid{};
  StylePageKind kind{StylePageKind::ZERO};
  std::uint8_t style{};
};

using StyleDescriptorBytes = std::array<std::byte, CodeStyleStore::DESCRIPTOR_BYTES>;

StyleDescriptorBytes descriptorBytes(StylePageDescriptor descriptor) noexcept {
  StyleDescriptorBytes bytes{};
  writeUnsigned(std::span(bytes), descriptor.payload);
  writeUnsigned(std::span(bytes).subspan(8), descriptor.valid);
  bytes[10] = static_cast<std::byte>(descriptor.kind);
  bytes[11] = static_cast<std::byte>(descriptor.style);

  return bytes;
}
} // namespace

struct CodeStyleStoreImpl {
  // Credits remain alive until both scratch handles and the fixed cache retire.
  SourceCredit credit;
  std::shared_ptr<CodeScratchBudget> disk;
  CodeScratchStore descriptors;
  CodeScratchStore payloads;
  std::array<std::byte, CodeStyleStore::TRANSFER_BYTES> cache{};
  std::uint64_t extent{};
  std::uint64_t cachedPage{};
  StylePageDescriptor cachedDescriptor;
  std::optional<SourceError> fatal;
  bool loaded{};
  bool dirty{};

  CodeStyleStoreImpl(SourceCredit reservation, std::shared_ptr<CodeScratchBudget> quota, CodeScratchStore index,
                     CodeScratchStore data) noexcept
      : credit(std::move(reservation)), disk(std::move(quota)), descriptors(std::move(index)),
        payloads(std::move(data)) {
  }

  SourceError failed(SourceError error) noexcept {
    if (!fatal && (error == SourceError::IO_ERROR || error == SourceError::INVALID_REPLY)) {
      fatal = error;
    }

    return fatal.value_or(error);
  }

  std::expected<void, SourceError> ready(std::stop_token stop = {}) {
    if (fatal) {
      return std::unexpected(*fatal);
    }

    if (stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    return {};
  }

  std::expected<void, SourceError> physicalMinimum(std::uint64_t indexExtent, std::uint64_t newPayload = 0) {
    const auto maximum = disk->maxBytes();

    if (indexExtent > maximum || payloads.size() > maximum - indexExtent ||
        newPayload > maximum - indexExtent - payloads.size()) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }

    return {};
  }

  std::expected<std::uint64_t, SourceError> indexExtentFor(std::uint64_t logicalExtent) {
    if (logicalExtent == 0) {
      return std::uint64_t{0};
    }

    const auto pages = (logicalExtent - 1) / CodeStyleStore::TRANSFER_BYTES + 1;

    if (pages > std::numeric_limits<std::uint64_t>::max() / CodeStyleStore::DESCRIPTOR_BYTES) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }

    return pages * CodeStyleStore::DESCRIPTOR_BYTES;
  }

  std::expected<void, SourceError> validate(std::uint64_t offset, std::uint64_t length) {
    const auto available = ready();

    if (!available) {
      return available;
    }

    if (length > std::numeric_limits<std::uint64_t>::max() - offset) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }

    if (length == 0) {
      return {};
    }

    if (offset + length > CodeStyleStore::MAX_EXTENT_BYTES) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }

    const auto required = indexExtentFor(std::max(extent, offset + length));

    if (!required) {
      return std::unexpected(required.error());
    }

    return physicalMinimum(std::max(descriptors.size(), *required));
  }

  std::expected<void, SourceError> ensureIndex(std::uint64_t logicalExtent, std::stop_token stop) {
    const auto required = indexExtentFor(logicalExtent);

    if (!required) {
      return std::unexpected(required.error());
    }

    const auto minimum = physicalMinimum(std::max(descriptors.size(), *required));

    if (!minimum) {
      return minimum;
    }

    std::array<std::byte, DESCRIPTOR_TRANSFER_BYTES> zeros{};

    while (descriptors.size() < *required) {
      const auto available = ready(stop);

      if (!available) {
        return available;
      }

      const auto count =
        static_cast<std::size_t>(std::min<std::uint64_t>(*required - descriptors.size(), zeros.size()));
      const auto written = descriptors.write(descriptors.size(), std::span(zeros).first(count));

      if (!written) {
        return std::unexpected(failed(written.error()));
      }
    }

    return {};
  }

  std::expected<StylePageDescriptor, SourceError> descriptor(std::uint64_t page) {
    StyleDescriptorBytes bytes{};
    const auto read = descriptors.read(page * CodeStyleStore::DESCRIPTOR_BYTES, bytes);

    if (!read) {
      return std::unexpected(failed(read.error()));
    }

    const auto kind = std::to_integer<std::uint8_t>(bytes[10]);
    const auto valid = static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[8]) |
                                                  (std::to_integer<std::uint8_t>(bytes[9]) << 8));
    const auto padding = readUnsigned<std::uint32_t>(std::span(bytes).subspan(12));

    if (kind > static_cast<unsigned>(StylePageKind::DENSE) || valid > cache.size() || padding != 0) {
      return std::unexpected(failed(SourceError::INVALID_REPLY));
    }

    if (kind == static_cast<unsigned>(StylePageKind::ZERO)) {
      if (std::ranges::any_of(bytes, [](std::byte byte) {
            return byte != std::byte{0};
          })) {
        return std::unexpected(failed(SourceError::INVALID_REPLY));
      }

      return StylePageDescriptor{};
    }

    StylePageDescriptor value{readUnsigned<std::uint64_t>(bytes), valid, static_cast<StylePageKind>(kind),
                              std::to_integer<std::uint8_t>(bytes[11])};

    if (value.payload != NO_STYLE_PAYLOAD && (value.payload % cache.size() != 0 || value.payload > payloads.size() ||
                                              cache.size() > payloads.size() - value.payload)) {
      return std::unexpected(failed(SourceError::INVALID_REPLY));
    }

    if (value.kind == StylePageKind::DENSE && value.payload == NO_STYLE_PAYLOAD) {
      return std::unexpected(failed(SourceError::INVALID_REPLY));
    }

    return value;
  }

  std::expected<void, SourceError> flushPage() {
    const auto available = ready();

    if (!available || !dirty) {
      return available;
    }

    const auto count = cachedDescriptor.valid;
    const auto style = count == 0 ? std::byte{0} : cache[0];
    const bool uniform = std::all_of(cache.begin(), cache.begin() + count, [style](std::byte value) {
      return value == style;
    });
    auto descriptorValue = cachedDescriptor;

    descriptorValue.kind = uniform ? StylePageKind::UNIFORM : StylePageKind::DENSE;
    descriptorValue.style = uniform ? std::to_integer<std::uint8_t>(style) : 0;

    if (!uniform) {
      const bool allocate = descriptorValue.payload == NO_STYLE_PAYLOAD;
      const auto minimum = physicalMinimum(descriptors.size(), allocate ? cache.size() : 0);

      if (!minimum) {
        return minimum;
      }

      if (allocate) {
        descriptorValue.payload = payloads.size();
      }

      const auto written = payloads.write(descriptorValue.payload, cache);

      if (!written) {
        return std::unexpected(failed(written.error()));
      }
    }

    const auto written =
      descriptors.write(cachedPage * CodeStyleStore::DESCRIPTOR_BYTES, descriptorBytes(descriptorValue));

    if (!written) {
      return std::unexpected(failed(written.error()));
    }

    cachedDescriptor = descriptorValue;
    dirty = false;

    return {};
  }

  std::expected<void, SourceError> load(std::uint64_t page) {
    if (loaded && cachedPage == page) {
      return ready();
    }

    const auto flushed = flushPage();

    if (!flushed) {
      return flushed;
    }

    const auto value = descriptor(page);

    if (!value) {
      return std::unexpected(value.error());
    }

    cache.fill(std::byte{0});

    if (value->kind == StylePageKind::UNIFORM) {
      std::fill_n(cache.begin(), value->valid, static_cast<std::byte>(value->style));
    } else if (value->kind == StylePageKind::DENSE) {
      const auto read = payloads.read(value->payload, cache);

      if (!read) {
        return std::unexpected(failed(read.error()));
      }

      std::fill(cache.begin() + value->valid, cache.end(), std::byte{0});
    }

    cachedPage = page;
    cachedDescriptor = *value;
    loaded = true;

    return {};
  }

  std::expected<void, SourceError> prepare(std::uint64_t offset, std::uint64_t length, std::stop_token stop) {
    const auto valid = validate(offset, length);

    if (!valid) {
      return valid;
    }

    const auto available = ready(stop);

    if (!available || length == 0) {
      return available;
    }

    const auto indexed = ensureIndex(offset + length, stop);

    if (!indexed) {
      return indexed;
    }

    // Missing descriptor records represent explicit zero gaps. The current
    // partially written cache already contains zero in its unwritten suffix.
    extent = std::max(extent, offset);

    return {};
  }

  template <class Writer>
  std::expected<void, SourceError> writePages(std::uint64_t offset, std::uint64_t length, Writer &&writer,
                                              std::stop_token stop) {
    const auto prepared = prepare(offset, length, stop);

    if (!prepared) {
      return prepared;
    }

    while (length != 0) {
      const auto available = ready(stop);

      if (!available) {
        return available;
      }

      const auto page = offset / cache.size();
      const auto inPage = static_cast<std::size_t>(offset % cache.size());
      const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(length, cache.size() - inPage));
      const auto loadedPage = load(page);

      if (!loadedPage) {
        return loadedPage;
      }

      writer(std::span(cache).subspan(inPage, count), count);
      cachedDescriptor.valid =
        static_cast<std::uint16_t>(std::max<std::size_t>(cachedDescriptor.valid, inPage + count));
      dirty = true;
      offset += count;
      length -= count;
      extent = std::max(extent, offset);
    }

    return {};
  }
};

CodeStyleStore::CodeStyleStore(std::unique_ptr<CodeStyleStoreImpl> impl) noexcept : impl_(std::move(impl)) {
}

CodeStyleStore::~CodeStyleStore() = default;
CodeStyleStore::CodeStyleStore(CodeStyleStore &&) noexcept = default;
CodeStyleStore &CodeStyleStore::operator=(CodeStyleStore &&) noexcept = default;

std::expected<CodeStyleStore, SourceError> CodeStyleStore::create(std::shared_ptr<SourceBudget> budget,
                                                                  std::shared_ptr<CodeScratchBudget> diskBudget,
                                                                  CodeScratchOptions options) {
  if (!budget || !diskBudget || options.pageBytes == 0 || options.pageBytes > CodeScratchOptions::MAX_PAGE_BYTES) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  auto credit = budget->reserve({sizeof(CodeStyleStoreImpl) + 4096, 1, 0, 0});

  if (!credit) {
    return std::unexpected(credit.error());
  }

  auto descriptors = CodeScratchStore::create(budget, diskBudget, options);

  if (!descriptors) {
    return std::unexpected(descriptors.error());
  }

  auto payloads = CodeScratchStore::create(budget, diskBudget, options);

  if (!payloads) {
    return std::unexpected(payloads.error());
  }

  try {
    return CodeStyleStore(std::make_unique<CodeStyleStoreImpl>(std::move(*credit), std::move(diskBudget),
                                                               std::move(*descriptors), std::move(*payloads)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::uint64_t CodeStyleStore::size() const noexcept {
  return impl_ ? impl_->extent : 0;
}

std::size_t CodeStyleStore::workspaceBytes() const noexcept {
  return impl_ ? impl_->credit.usage().bytes + impl_->descriptors.workspaceBytes() + impl_->payloads.workspaceBytes()
               : 0;
}

std::expected<void, SourceError> CodeStyleStore::set(std::uint64_t offset, std::uint64_t length, std::uint8_t style,
                                                     std::stop_token stop) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  return impl_->writePages(
    offset, length,
    [style](std::span<std::byte> destination, std::size_t) {
      std::fill(destination.begin(), destination.end(), static_cast<std::byte>(style));
    },
    stop);
}

std::expected<void, SourceError> CodeStyleStore::write(std::uint64_t offset, std::span<const std::byte> source,
                                                       std::stop_token stop) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  return impl_->writePages(
    offset, source.size(),
    [&source](std::span<std::byte> destination, std::size_t count) {
      std::copy_n(source.begin(), count, destination.begin());
      source = source.subspan(count);
    },
    stop);
}

std::expected<void, SourceError> CodeStyleStore::read(std::uint64_t offset, std::span<std::byte> destination,
                                                      std::stop_token stop) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  const auto available = impl_->ready(stop);

  if (!available) {
    return available;
  }

  if (destination.size() > std::numeric_limits<std::uint64_t>::max() - offset) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  while (!destination.empty()) {
    const auto ready = impl_->ready(stop);

    if (!ready) {
      return ready;
    }

    auto count = std::min(destination.size(), TRANSFER_BYTES);

    if (offset < impl_->extent) {
      const auto inPage = static_cast<std::size_t>(offset % TRANSFER_BYTES);
      count = static_cast<std::size_t>(std::min<std::uint64_t>(count, impl_->extent - offset));
      count = std::min(count, TRANSFER_BYTES - inPage);

      const auto loaded = impl_->load(offset / TRANSFER_BYTES);

      if (!loaded) {
        return loaded;
      }

      std::copy_n(impl_->cache.begin() + inPage, count, destination.begin());
    } else {
      std::fill_n(destination.begin(), count, std::byte{0});
    }

    offset += count;
    destination = destination.subspan(count);
  }

  return {};
}

std::expected<std::uint8_t, SourceError> CodeStyleStore::styleAt(std::uint64_t offset) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  const auto available = impl_->ready();

  if (!available) {
    return std::unexpected(available.error());
  }

  if (offset >= impl_->extent) {
    return std::uint8_t{0};
  }

  std::array<std::byte, 1> byte{};
  const auto read = this->read(offset, byte);

  if (!read) {
    return std::unexpected(read.error());
  }

  return std::to_integer<std::uint8_t>(byte[0]);
}

std::expected<void, SourceError> CodeStyleStore::flush() {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  auto result = impl_->flushPage();

  if (result) {
    result = impl_->payloads.flush();
  }

  if (result) {
    result = impl_->descriptors.flush();
  }

  if (!result) {
    return std::unexpected(impl_->failed(result.error()));
  }

  return {};
}

} // namespace portals::detail
