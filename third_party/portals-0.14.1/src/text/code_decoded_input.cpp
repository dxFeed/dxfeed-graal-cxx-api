// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_decoded_input.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <utility>

namespace portals::detail {
namespace {
constexpr std::size_t MAPPING_BYTES = 16;

struct Mapping {
  std::uint64_t canonical{};
  std::uint64_t source{};
};

std::array<std::byte, MAPPING_BYTES> encodeMapping(Mapping value) noexcept {
  std::array<std::byte, MAPPING_BYTES> bytes{};

  for (std::size_t index = 0; index < 8; ++index) {
    bytes[index] = static_cast<std::byte>((value.canonical >> (index * 8)) & 0xff);
    bytes[index + 8] = static_cast<std::byte>((value.source >> (index * 8)) & 0xff);
  }

  return bytes;
}

Mapping decodeMapping(const std::array<std::byte, MAPPING_BYTES> &bytes) noexcept {
  Mapping result;

  for (std::size_t index = 0; index < 8; ++index) {
    result.canonical |= std::uint64_t{std::to_integer<std::uint8_t>(bytes[index])} << (index * 8);
    result.source |= std::uint64_t{std::to_integer<std::uint8_t>(bytes[index + 8])} << (index * 8);
  }

  return result;
}

std::uint8_t utf8(char32_t scalar, std::array<std::byte, 4> &bytes) noexcept {
  const auto value = static_cast<std::uint32_t>(scalar);

  if (value <= 0x7f) {
    bytes[0] = static_cast<std::byte>(value);

    return 1;
  }

  const std::uint8_t length = value <= 0x7ff ? 2 : value <= 0xffff ? 3 : 4;
  const auto prefix = length == 2 ? 0xc0 : length == 3 ? 0xe0 : 0xf0;

  bytes[0] = static_cast<std::byte>(prefix | (value >> (6 * (length - 1))));

  for (std::uint8_t index = 1; index < length; ++index) {
    bytes[index] = static_cast<std::byte>(0x80 | ((value >> (6 * (length - index - 1))) & 0x3f));
  }

  return length;
}

bool validEncoding(DocumentEncoding value) noexcept {
  switch (value) {
  case DocumentEncoding::UNRESOLVED:
  case DocumentEncoding::UTF8:
  case DocumentEncoding::UTF16LE:
  case DocumentEncoding::UTF16BE:
  case DocumentEncoding::UTF32LE:
  case DocumentEncoding::UTF32BE:
  case DocumentEncoding::WINDOWS1251:
  case DocumentEncoding::WINDOWS1252:
    return true;
  }

  return false;
}

std::optional<SourceError> decodeError(DocumentDecodeStatus status) noexcept {
  switch (status) {
  case DocumentDecodeStatus::MALFORMED:
    return SourceError::INVALID_REPLY;
  case DocumentDecodeStatus::ENCODING_UNRESOLVED:
  case DocumentDecodeStatus::UNSUPPORTED_POLICY:
    return SourceError::UNSUPPORTED;
  case DocumentDecodeStatus::INVALID_OFFSET:
    return SourceError::INVALID_ARGUMENT;
  default:
    return {};
  }
}
} // namespace

struct CodeDecodedInputImpl {
  // The credit retires last, after buffers, stores and their file handles.
  SourceCredit credit;
  CodeByteInput &raw;
  const std::uint64_t rawExtent;
  DocumentDecoderOptions options;
  CodeScratchStore mappings;
  std::optional<CodeLineIndex> lines;
  std::array<std::byte, CodeDecodedInput::RAW_PAGE_BYTES> rawBytes{};
  std::array<DecodedScalar, CodeDecodedInput::SCALAR_CAPACITY> scalars{};
  std::optional<DocumentDecoderCheckpoint> origin;
  std::optional<CodeInputFailure> failure;
  std::uint64_t canonicalExtent{};
  DocumentEncoding selected{DocumentEncoding::UNRESOLVED};
  std::uint8_t bom{};
  bool mismatch{};

  CodeDecodedInputImpl(SourceCredit reservation, CodeByteInput &source, DocumentDecoderOptions policy,
                       CodeScratchStore mapStore, CodeLineIndex lineStore) noexcept
      : credit(std::move(reservation)), raw(source), rawExtent(source.size()), options(policy),
        mappings(std::move(mapStore)), lines(std::move(lineStore)) {
  }

  SourceError fail(SourceError code, std::optional<DocumentDecodeResult> decoding = {}) noexcept {
    if (!failure) {
      failure = CodeInputFailure{code, decoding};
    }

    return failure->code;
  }

  std::expected<void, SourceError> check(std::stop_token stop) {
    if (failure) {
      return std::unexpected(failure->code);
    }

    if (stop.stop_requested()) {
      return std::unexpected(fail(SourceError::CANCELLED));
    }

    return {};
  }

  std::expected<void, SourceError> readRaw(std::uint64_t offset, std::span<std::byte> destination,
                                           std::stop_token stop) {
    const auto ready = check(stop);

    if (!ready) {
      return ready;
    }

    std::expected<void, SourceError> read;

    try {
      read = raw.read(offset, destination, stop);
    } catch (const std::bad_alloc &) {
      return std::unexpected(fail(SourceError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(fail(SourceError::CALLBACK_FAILED));
    }

    if (!read) {
      return std::unexpected(fail(read.error()));
    }

    return check(stop);
  }

  std::expected<Mapping, SourceError> mapping(std::uint64_t index) {
    std::array<std::byte, MAPPING_BYTES> bytes{};
    const auto read = mappings.read(index * MAPPING_BYTES, bytes);

    if (!read) {
      return std::unexpected(fail(read.error()));
    }

    return decodeMapping(bytes);
  }

  std::expected<Mapping, SourceError> findMapping(std::uint64_t offset, bool source, std::stop_token stop) {
    const auto ready = check(stop);

    if (!ready) {
      return std::unexpected(ready.error());
    }

    std::uint64_t first = 0;
    auto last = mappings.size() / MAPPING_BYTES;

    while (first < last) {
      const auto middle = first + (last - first) / 2;
      const auto value = mapping(middle);

      if (!value) {
        return std::unexpected(value.error());
      }

      if ((source ? value->source : value->canonical) <= offset) {
        first = middle + 1;
      } else {
        last = middle;
      }
    }

    return mapping(first == 0 ? 0 : first - 1);
  }

  std::expected<DocumentDecoder, SourceError> restart(Mapping start, std::stop_token stop) {
    if (start.source == 0) {
      return DocumentDecoder(options);
    }

    if (!origin) {
      return std::unexpected(fail(SourceError::INVALID_REPLY));
    }

    std::array<std::byte, DocumentDecoder::LOCAL_WINDOW_BYTES> local{};
    const auto begin = start.source > 4 ? start.source - 4 : 0;
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(local.size(), rawExtent - begin));
    const auto read = readRaw(begin, std::span(local).first(count), stop);

    if (!read) {
      return std::unexpected(read.error());
    }

    const auto proof = DocumentDecoder::localCheckpoint(*origin, std::span(local).first(count), begin, start.source,
                                                        begin + count == rawExtent);

    if (proof.status != DocumentDecoderLocalStatus::READY || proof.restartByteOffset != start.source ||
        !proof.checkpoint) {
      return std::unexpected(fail(SourceError::INVALID_REPLY));
    }

    return DocumentDecoder::restore(*proof.checkpoint);
  }

  template <class Visitor>
  std::expected<void, SourceError> scan(Mapping start, bool building, Visitor &&visit, std::stop_token stop) {
    auto restored = restart(start, stop);

    if (!restored) {
      return std::unexpected(restored.error());
    }

    auto decoder = std::move(*restored);
    auto rawPosition = start.source;
    auto canonical = start.canonical;
    std::size_t bufferSize = 0;
    std::size_t bufferCursor = 0;

    for (;;) {
      const auto ready = check(stop);

      if (!ready) {
        return ready;
      }

      if (bufferCursor == bufferSize && rawPosition < rawExtent) {
        bufferSize = static_cast<std::size_t>(std::min<std::uint64_t>(rawBytes.size(), rawExtent - rawPosition));
        bufferCursor = 0;

        const auto read = readRaw(rawPosition, std::span(rawBytes).first(bufferSize), stop);

        if (!read) {
          return read;
        }
      }

      auto input = std::span<const std::byte>(rawBytes).subspan(bufferCursor, bufferSize - bufferCursor);
      const bool probing = building && !origin && !input.empty();

      if (probing) {
        input = input.first(1);
      }

      const bool final = !probing && rawPosition + input.size() == rawExtent;
      const auto progress = decoder.feed(input, rawPosition, final, scalars);

      if (const auto error = decodeError(progress.status)) {
        return std::unexpected(fail(*error, progress));
      }

      rawPosition += progress.inputConsumed;
      bufferCursor += progress.inputConsumed;

      if (building && !origin) {
        origin = decoder.checkpoint();
      }

      for (std::size_t index = 0; index < progress.outputProduced; ++index) {
        std::array<std::byte, 4> encoded{};
        const auto &scalar = scalars[index];
        const auto length = utf8(scalar.scalar, encoded);

        if (canonical > static_cast<std::uint64_t>(std::numeric_limits<Sci_Position>::max()) - length) {
          return std::unexpected(fail(SourceError::POSITION_EXHAUSTED));
        }

        const CodeInputPosition position{canonical, scalar.byteOffset, length, scalar.byteLength};
        const auto accepted = visit(position, std::span<const std::byte>(encoded).first(length), scalar.scalar);

        if (!accepted) {
          return std::unexpected(fail(accepted.error()));
        }

        if (!*accepted) {
          return {};
        }

        canonical += length;
      }

      if (progress.status == DocumentDecodeStatus::DONE) {
        if (building) {
          canonicalExtent = canonical;
          selected = decoder.encoding();
          bom = decoder.bomLength();
          mismatch = decoder.bomMismatch();
        }

        return {};
      }

      if (progress.inputConsumed == 0 && progress.outputProduced == 0) {
        return std::unexpected(fail(SourceError::NO_PROGRESS));
      }
    }
  }

  std::expected<void, SourceError> build(std::stop_token stop) {
    auto written = mappings.write(0, encodeMapping({0, 0}));

    if (!written) {
      return std::unexpected(fail(written.error()));
    }

    written = lines->appendStart(0);

    if (!written) {
      return std::unexpected(fail(written.error()));
    }

    std::uint64_t lastMapping = 0;
    bool afterCR = false;
    const auto indexed = scan(
      {0, 0}, true,
      [&](CodeInputPosition position, std::span<const std::byte>, char32_t scalar) -> std::expected<bool, SourceError> {
        if (position.canonicalOffset - lastMapping >= CodeDecodedInput::MAPPING_STRIDE_BYTES) {
          const auto appended =
            mappings.write(mappings.size(), encodeMapping({position.canonicalOffset, position.sourceOffset}));

          if (!appended) {
            return std::unexpected(appended.error());
          }

          lastMapping = position.canonicalOffset;
        }

        if (afterCR && scalar != U'\n') {
          const auto appended = lines->appendStart(position.canonicalOffset);

          if (!appended) {
            return std::unexpected(appended.error());
          }
        }

        if (scalar == U'\n') {
          const auto appended = lines->appendStart(position.canonicalOffset + 1);

          if (!appended) {
            return std::unexpected(appended.error());
          }
        }

        afterCR = scalar == U'\r';

        return true;
      },
      stop);

    if (!indexed) {
      return indexed;
    }

    if (afterCR) {
      const auto appended = lines->appendStart(canonicalExtent);

      if (!appended) {
        return std::unexpected(fail(appended.error()));
      }
    }

    written = mappings.flush();

    if (written) {
      written = lines->flush();
    }

    if (!written) {
      return std::unexpected(fail(written.error()));
    }

    return check(stop);
  }

  CodeInputPosition eof() const noexcept {
    return {canonicalExtent, rawExtent, 0, 0};
  }
};

CodeDecodedInput::CodeDecodedInput(std::unique_ptr<CodeDecodedInputImpl> impl) noexcept : impl_(std::move(impl)) {
}

CodeDecodedInput::~CodeDecodedInput() = default;
CodeDecodedInput::CodeDecodedInput(CodeDecodedInput &&) noexcept = default;

std::expected<CodeDecodedInput, CodeInputFailure> CodeDecodedInput::create(CodeByteInput &raw,
                                                                           std::shared_ptr<SourceBudget> budget,
                                                                           std::shared_ptr<CodeScratchBudget> disk,
                                                                           DocumentDecoderOptions options,
                                                                           std::stop_token stop) {
  if (!budget || !disk || !validEncoding(options.explicitEncoding) || !validEncoding(options.hint) ||
      (options.policy != DocumentDecodePolicy::REPLACE && options.policy != DocumentDecodePolicy::STRICT_MODE &&
       options.policy != DocumentDecodePolicy::ESCAPE)) {
    return std::unexpected(CodeInputFailure{SourceError::INVALID_ARGUMENT, {}});
  }

  if (stop.stop_requested()) {
    return std::unexpected(CodeInputFailure{SourceError::CANCELLED, {}});
  }

  auto credit = budget->reserve({sizeof(CodeDecodedInputImpl) + 4096, 1, 0, 0});

  if (!credit) {
    return std::unexpected(CodeInputFailure{credit.error(), {}});
  }

  auto mappings = CodeScratchStore::create(budget, disk);

  if (!mappings) {
    return std::unexpected(CodeInputFailure{mappings.error(), {}});
  }

  auto lines = CodeLineIndex::create(budget, disk);

  if (!lines) {
    return std::unexpected(CodeInputFailure{lines.error(), {}});
  }

  try {
    auto impl =
      std::make_unique<CodeDecodedInputImpl>(std::move(*credit), raw, options, std::move(*mappings), std::move(*lines));
    const auto built = impl->build(stop);

    if (!built) {
      return std::unexpected(*impl->failure);
    }

    return CodeDecodedInput(std::move(impl));
  } catch (const std::bad_alloc &) {
    return std::unexpected(CodeInputFailure{SourceError::NO_MEMORY, {}});
  }
}

std::uint64_t CodeDecodedInput::size() const noexcept {
  return impl_ ? impl_->canonicalExtent : 0;
}

std::size_t CodeDecodedInput::workspaceBytes() const noexcept {
  return impl_ ? impl_->credit.usage().bytes + impl_->mappings.workspaceBytes() +
                   (impl_->lines ? impl_->lines->workspaceBytes() : 0)
               : 0;
}

std::uint64_t CodeDecodedInput::rawSize() const noexcept {
  return impl_ ? impl_->rawExtent : 0;
}

DocumentEncoding CodeDecodedInput::encoding() const noexcept {
  return impl_ ? impl_->selected : DocumentEncoding::UNRESOLVED;
}

std::uint8_t CodeDecodedInput::bomLength() const noexcept {
  return impl_ ? impl_->bom : 0;
}

bool CodeDecodedInput::bomMismatch() const noexcept {
  return impl_ && impl_->mismatch;
}

std::optional<CodeInputFailure> CodeDecodedInput::failure() const noexcept {
  return impl_ ? impl_->failure : std::optional<CodeInputFailure>{CodeInputFailure{SourceError::CLOSED, {}}};
}

bool CodeDecodedInput::resetTransientFailure() noexcept {
  if (!impl_ || !impl_->failure ||
      (impl_->failure->code != SourceError::CANCELLED && impl_->failure->code != SourceError::WOULD_BLOCK)) {
    return false;
  }

  impl_->failure.reset();

  return true;
}

std::expected<void, SourceError> CodeDecodedInput::read(std::uint64_t offset, std::span<std::byte> destination,
                                                        std::stop_token stop) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  const auto ready = impl_->check(stop);

  if (!ready) {
    return ready;
  }

  if (offset > size() || destination.size() > size() - offset) {
    return std::unexpected(impl_->fail(SourceError::INVALID_ARGUMENT));
  }

  if (destination.empty()) {
    return {};
  }

  const auto start = impl_->findMapping(offset, false, stop);

  if (!start) {
    return std::unexpected(start.error());
  }

  const auto result = impl_->scan(
    *start, false,
    [&](CodeInputPosition position, std::span<const std::byte> bytes, char32_t) -> std::expected<bool, SourceError> {
      if (offset >= position.canonicalOffset + bytes.size()) {
        return true;
      }

      const auto prefix = static_cast<std::size_t>(offset - position.canonicalOffset);
      const auto count = std::min(destination.size(), bytes.size() - prefix);

      std::copy_n(bytes.begin() + prefix, count, destination.begin());
      offset += count;
      destination = destination.subspan(count);

      return !destination.empty();
    },
    stop);

  if (!result) {
    return result;
  }

  if (!destination.empty()) {
    return std::unexpected(impl_->fail(SourceError::INVALID_REPLY));
  }

  return {};
}

std::expected<CodeInputPosition, SourceError> CodeDecodedInput::locateCanonical(std::uint64_t offset,
                                                                                std::stop_token stop) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  const auto ready = impl_->check(stop);

  if (!ready) {
    return std::unexpected(ready.error());
  }

  if (offset > size()) {
    return std::unexpected(impl_->fail(SourceError::INVALID_ARGUMENT));
  }

  if (offset == size()) {
    return impl_->eof();
  }

  const auto start = impl_->findMapping(offset, false, stop);

  if (!start) {
    return std::unexpected(start.error());
  }

  std::optional<CodeInputPosition> found;
  const auto scanned = impl_->scan(
    *start, false,
    [&](CodeInputPosition position, std::span<const std::byte>, char32_t) -> std::expected<bool, SourceError> {
      if (offset < position.canonicalOffset + position.canonicalLength) {
        found = position;

        return false;
      }

      return true;
    },
    stop);

  if (!scanned) {
    return std::unexpected(scanned.error());
  }

  if (!found) {
    return std::unexpected(impl_->fail(SourceError::INVALID_REPLY));
  }

  return *found;
}

std::expected<CodeInputPosition, SourceError> CodeDecodedInput::locateSource(std::uint64_t offset,
                                                                             std::stop_token stop) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  const auto ready = impl_->check(stop);

  if (!ready) {
    return std::unexpected(ready.error());
  }

  if (offset > rawSize()) {
    return std::unexpected(impl_->fail(SourceError::INVALID_ARGUMENT));
  }

  if (offset == rawSize() || size() == 0) {
    return impl_->eof();
  }

  const auto start = impl_->findMapping(offset, true, stop);

  if (!start) {
    return std::unexpected(start.error());
  }

  std::optional<CodeInputPosition> found;
  const auto scanned = impl_->scan(
    *start, false,
    [&](CodeInputPosition position, std::span<const std::byte>, char32_t) -> std::expected<bool, SourceError> {
      if (offset < position.sourceOffset + position.sourceLength) {
        found = position;

        return false;
      }

      return true;
    },
    stop);

  if (!scanned) {
    return std::unexpected(scanned.error());
  }

  if (!found) {
    return std::unexpected(impl_->fail(SourceError::INVALID_REPLY));
  }

  return *found;
}

std::expected<CodeInputPositions, SourceError> CodeDecodedInput::projectPositions(std::uint64_t sourceBegin,
                                                                                  std::uint64_t sourceEnd,
                                                                                  std::span<CodeInputPosition> output,
                                                                                  std::stop_token stop) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  const auto ready = impl_->check(stop);

  if (!ready) {
    return std::unexpected(ready.error());
  }

  if (sourceBegin > sourceEnd || sourceEnd > rawSize() || (sourceBegin != sourceEnd && output.empty())) {
    return std::unexpected(impl_->fail(SourceError::INVALID_ARGUMENT));
  }

  if (sourceBegin == sourceEnd || sourceEnd <= bomLength()) {
    return CodeInputPositions{0, sourceEnd, true};
  }

  const auto start = impl_->findMapping(std::max<std::uint64_t>(sourceBegin, bomLength()), true, stop);

  if (!start) {
    return std::unexpected(start.error());
  }

  CodeInputPositions result{0, sourceBegin, false};
  const auto scanned = impl_->scan(
    *start, false,
    [&](CodeInputPosition position, std::span<const std::byte>, char32_t) -> std::expected<bool, SourceError> {
      if (position.sourceOffset > rawSize() || position.sourceLength > rawSize() - position.sourceOffset) {
        return std::unexpected(SourceError::INVALID_REPLY);
      }

      const auto end = position.sourceOffset + position.sourceLength;

      if (end <= sourceBegin) {
        return true;
      }

      if (position.sourceOffset >= sourceEnd) {
        result.nextSourceOffset = sourceEnd;
        result.complete = true;

        return false;
      }

      output[result.produced++] = position;
      result.nextSourceOffset = std::min(sourceEnd, end);
      result.complete = result.nextSourceOffset == sourceEnd;

      return !result.complete && result.produced < output.size();
    },
    stop);

  if (!scanned) {
    return std::unexpected(scanned.error());
  }

  if (!result.complete && result.produced < output.size()) {
    return std::unexpected(impl_->fail(SourceError::NO_PROGRESS));
  }

  return result;
}

std::expected<CodeLineIndex, SourceError> CodeDecodedInput::takeLineIndex() {
  if (!impl_ || !impl_->lines) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (impl_->failure) {
    return std::unexpected(impl_->failure->code);
  }

  auto lines = std::move(*impl_->lines);

  impl_->lines.reset();

  return lines;
}

} // namespace portals::detail
