// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_native_syntax.hpp"
#include "code_document_storage.hpp"
#include "code_source_input.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>
#include <new>
#include <optional>
#include <string_view>
#include <utility>

namespace portals::detail {
namespace {
constexpr std::size_t RAW_BYTES = 8 * 1024;
constexpr std::size_t SCALARS = 256;
constexpr std::size_t RUNS = 256;
constexpr std::size_t ALLOWANCE_BYTES = 4096;
constexpr std::array<std::string_view, 9> ROLE_KEYS{"syntax.normal",   "syntax.keyword", "syntax.number",
                                                    "syntax.string",   "syntax.comment", "syntax.identifier",
                                                    "syntax.operator", "syntax.heading", "syntax.markup"};

DocumentError nativeError(SourceError code) {
  return {code, {}, {}};
}

bool validEncoding(DocumentEncoding encoding) noexcept {
  switch (encoding) {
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

std::optional<SourceError> decoderError(DocumentDecodeStatus status) noexcept {
  switch (status) {
  case DocumentDecodeStatus::MALFORMED:
    return SourceError::INVALID_REPLY;
  case DocumentDecodeStatus::ENCODING_UNRESOLVED:
  case DocumentDecodeStatus::UNSUPPORTED_POLICY:
    return SourceError::UNSUPPORTED;
  case DocumentDecodeStatus::INVALID_OFFSET:
    return SourceError::INVALID_REPLY;
  default:
    return {};
  }
}

std::optional<SourceError> highlighterError(DocumentHighlightStatus status) noexcept {
  switch (status) {
  case DocumentHighlightStatus::UNSUPPORTED_PROFILE:
    return SourceError::UNSUPPORTED;
  case DocumentHighlightStatus::RESOURCE_LIMIT:
    return SourceError::PAGE_TOO_LARGE;
  case DocumentHighlightStatus::INVALID_CONFIGURATION:
  case DocumentHighlightStatus::INVALID_INPUT:
    return SourceError::INVALID_REPLY;
  default:
    return {};
  }
}

struct NativeBuildWorkspace {
  SourceCredit credit;
  std::unique_ptr<CodeSourceInput> input;
  std::array<std::byte, RAW_BYTES> raw{};
  std::array<DecodedScalar, SCALARS> scalars{};
  std::array<TokenRun, RUNS> runs{};
  DocumentDecoder decoder;
  std::optional<DocumentHighlighter> highlighter;

  NativeBuildWorkspace(SourceCredit reservation, std::unique_ptr<CodeSourceInput> source,
                       DocumentDecoderOptions options) noexcept
      : credit(std::move(reservation)), input(std::move(source)), decoder(options) {
  }

  CodeSyntaxFailure sourceFailure(SourceError code) const {
    const auto captured = input->failure();
    return captured && captured->code == code ? CodeSyntaxFailure{*captured} : CodeSyntaxFailure{nativeError(code)};
  }
};

std::expected<void, CodeSyntaxFailure> persistRuns(NativeBuildWorkspace &work, CodeStyleStore &styles,
                                                   std::size_t count, std::uint64_t extent, std::stop_token stop) {
  for (std::size_t index = 0; index < count; ++index) {
    if (stop.stop_requested()) {
      return std::unexpected(nativeError(SourceError::CANCELLED));
    }
    const auto &run = work.runs[index];
    const auto role = static_cast<std::size_t>(run.role);
    if (role >= ROLE_KEYS.size() || run.byteLength == 0 || run.byteOffset > extent ||
        run.byteLength > extent - run.byteOffset) {
      return std::unexpected(nativeError(SourceError::INVALID_REPLY));
    }
    const auto written = styles.set(run.byteOffset, run.byteLength, static_cast<std::uint8_t>(role), stop);
    if (!written) {
      return std::unexpected(nativeError(written.error()));
    }
  }
  return {};
}

std::expected<bool, CodeSyntaxFailure> drainHighlighter(NativeBuildWorkspace &work, CodeStyleStore &styles,
                                                        std::size_t count, bool final, std::uint64_t extent,
                                                        const DocumentHighlighterOptions &options,
                                                        std::stop_token stop) {
  if (!work.highlighter) {
    if (count != 0) {
      work.highlighter.emplace(options, work.scalars[0].byteOffset);
    } else if (final) {
      work.highlighter.emplace(options, extent);
    } else {
      return false;
    }
  }
  std::size_t consumed = 0;
  for (;;) {
    if (stop.stop_requested()) {
      return std::unexpected(nativeError(SourceError::CANCELLED));
    }
    const auto scanned =
      work.highlighter->feed(std::span(work.scalars).first(count).subspan(consumed), work.runs, final);
    if (const auto error = highlighterError(scanned.status)) {
      return std::unexpected(nativeError(*error));
    }
    if (scanned.inputConsumed > count - consumed || scanned.outputProduced > work.runs.size()) {
      return std::unexpected(nativeError(SourceError::INVALID_REPLY));
    }
    consumed += scanned.inputConsumed;
    const auto persisted = persistRuns(work, styles, scanned.outputProduced, extent, stop);
    if (!persisted) {
      return std::unexpected(persisted.error());
    }
    if (scanned.status == DocumentHighlightStatus::DONE) {
      if (!final || consumed != count) {
        return std::unexpected(nativeError(SourceError::INVALID_REPLY));
      }
      return true;
    }
    if (scanned.status == DocumentHighlightStatus::NEED_INPUT) {
      if (final || consumed != count) {
        return std::unexpected(nativeError(SourceError::INVALID_REPLY));
      }
      return false;
    }
    if (scanned.inputConsumed == 0 && scanned.outputProduced == 0) {
      return std::unexpected(nativeError(SourceError::NO_PROGRESS));
    }
    // OUTPUT_FULL and WORK_LIMIT both resume the unconsumed suffix, keeping EOF.
  }
}

std::expected<void, CodeSyntaxFailure> buildStyles(NativeBuildWorkspace &work, CodeStyleStore &styles,
                                                   std::uint64_t extent, const DocumentHighlighterOptions &options,
                                                   std::stop_token stop) {
  std::uint64_t offset = 0;
  std::size_t count = 0;
  std::size_t cursor = 0;
  for (;;) {
    if (stop.stop_requested()) {
      return std::unexpected(nativeError(SourceError::CANCELLED));
    }
    if (cursor == count && offset < extent) {
      count = static_cast<std::size_t>(std::min<std::uint64_t>(work.raw.size(), extent - offset));
      cursor = 0;
      const auto read = work.input->read(offset, std::span(work.raw).first(count), stop);
      if (!read) {
        return std::unexpected(work.sourceFailure(read.error()));
      }
      if (stop.stop_requested()) {
        return std::unexpected(nativeError(SourceError::CANCELLED));
      }
    }
    const auto input = std::span<const std::byte>(work.raw).first(count).subspan(cursor);
    const auto decoded = work.decoder.feed(input, offset, offset + input.size() == extent, work.scalars);
    if (const auto error = decoderError(decoded.status)) {
      return std::unexpected(CodeSyntaxFailure{nativeError(*error), decoded});
    }
    if (decoded.inputConsumed > input.size() || decoded.outputProduced > work.scalars.size()) {
      return std::unexpected(nativeError(SourceError::INVALID_REPLY));
    }
    offset += decoded.inputConsumed;
    cursor += decoded.inputConsumed;
    const bool final = decoded.status == DocumentDecodeStatus::DONE;
    const auto highlighted = drainHighlighter(work, styles, decoded.outputProduced, final, extent, options, stop);
    if (!highlighted) {
      return std::unexpected(highlighted.error());
    }
    if (*highlighted) {
      if (!final || offset != extent) {
        return std::unexpected(nativeError(SourceError::INVALID_REPLY));
      }
      // Only a genuinely unwritten suffix is initialized; prior tokens are never
      // overwritten. This also handles empty/BOM-only streams after their EOF.
      if (styles.size() < extent) {
        const auto filled =
          styles.set(styles.size(), extent - styles.size(), static_cast<std::uint8_t>(SemanticRole::NORMAL), stop);
        if (!filled) {
          return std::unexpected(nativeError(filled.error()));
        }
      }
      return {};
    }
    if (final || (decoded.inputConsumed == 0 && decoded.outputProduced == 0)) {
      return std::unexpected(nativeError(SourceError::NO_PROGRESS));
    }
  }
}
} // namespace

struct CodeNativeSyntaxImpl {
  SourceCredit credit;
  std::shared_ptr<ByteDocumentSource> source;
  DocumentMetadata captured;
  CodeStyleStore styles;
  std::size_t projectionBytes;
  DocumentEncoding encoding{DocumentEncoding::UNRESOLVED};
  std::uint8_t bom{};
  mutable std::mutex projection;

  CodeNativeSyntaxImpl(SourceCredit reservation, std::shared_ptr<ByteDocumentSource> owner, DocumentMetadata metadata,
                       CodeStyleStore storage, std::size_t limit) noexcept
      : credit(std::move(reservation)), source(std::move(owner)), captured(metadata), styles(std::move(storage)),
        projectionBytes(limit) {
  }
};

CodeNativeSyntax::CodeNativeSyntax(std::unique_ptr<CodeNativeSyntaxImpl> impl) noexcept : impl_(std::move(impl)) {
}

CodeNativeSyntax::~CodeNativeSyntax() = default;

std::expected<std::unique_ptr<CodeNativeSyntax>, CodeSyntaxFailure>
CodeNativeSyntax::create(std::shared_ptr<ByteDocumentSource> source, std::shared_ptr<CodeScratchBudget> disk,
                         CodeNativeSyntaxOptions options, std::stop_token stop) {
  if (!source || !disk || options.projectionBytes == 0 || !validEncoding(options.decoder.explicitEncoding) ||
      !validEncoding(options.decoder.hint) ||
      (options.decoder.policy != DocumentDecodePolicy::REPLACE &&
       options.decoder.policy != DocumentDecodePolicy::STRICT_MODE &&
       options.decoder.policy != DocumentDecodePolicy::ESCAPE)) {
    return std::unexpected(nativeError(SourceError::INVALID_ARGUMENT));
  }
  if (options.highlighter.language != DocumentLanguage::POSTGRESQL_LEXICAL &&
      options.highlighter.language != DocumentLanguage::MYSQL_LEXICAL) {
    return std::unexpected(nativeError(SourceError::UNSUPPORTED));
  }
  if (stop.stop_requested()) {
    return std::unexpected(nativeError(SourceError::CANCELLED));
  }
  auto credit =
    source->budget()->reserve({sizeof(CodeNativeSyntaxImpl) + sizeof(CodeNativeSyntax) + ALLOWANCE_BYTES, 0, 0, 0});
  if (!credit) {
    return std::unexpected(nativeError(credit.error()));
  }
  auto temporary = source->budget()->reserve({sizeof(NativeBuildWorkspace) + ALLOWANCE_BYTES, 1, 0, 0});
  if (!temporary) {
    return std::unexpected(nativeError(temporary.error()));
  }
  auto batch = DocumentReadBatch::create(source, stop);
  if (!batch) {
    return std::unexpected(batch.error());
  }
  if (!batch->metadata().byteExtent) {
    return std::unexpected(nativeError(SourceError::UNSUPPORTED));
  }
  if (*batch->metadata().byteExtent > CodeStyleStore::MAX_EXTENT_BYTES) {
    return std::unexpected(nativeError(SourceError::PAGE_TOO_LARGE));
  }
  try {
    auto input = CodeSourceInput::create(source, batch->metadata());
    if (!input) {
      return std::unexpected(input.error());
    }
    auto styles = CodeStyleStore::create(source->budget(), std::move(disk));
    if (!styles) {
      return std::unexpected(nativeError(styles.error()));
    }
    auto impl = std::make_unique<CodeNativeSyntaxImpl>(std::move(*credit), source, batch->metadata(),
                                                       std::move(*styles), options.projectionBytes);
    {
      auto work = std::make_unique<NativeBuildWorkspace>(std::move(*temporary), std::move(*input), options.decoder);
      {
        auto binding = work->input->bind(*batch);
        if (!binding) {
          return std::unexpected(binding.error());
        }
        const auto built = buildStyles(*work, impl->styles, *impl->captured.byteExtent, options.highlighter, stop);
        if (!built) {
          return std::unexpected(built.error());
        }
        impl->encoding = work->decoder.encoding();
        impl->bom = work->decoder.bomLength();
        const auto flushed = impl->styles.flush();
        if (!flushed) {
          return std::unexpected(nativeError(flushed.error()));
        }
      }
    }
    // Binding/input/build buffers have retired; only the outer transaction seals.
    const auto sealed = batch->seal(stop);
    if (!sealed) {
      return std::unexpected(sealed.error());
    }
    return std::unique_ptr<CodeNativeSyntax>(new CodeNativeSyntax(std::move(impl)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(nativeError(SourceError::NO_MEMORY));
  } catch (...) {
    return std::unexpected(nativeError(SourceError::CALLBACK_FAILED));
  }
}

const DocumentMetadata &CodeNativeSyntax::metadata() const noexcept {
  return impl_->captured;
}

DocumentEncoding CodeNativeSyntax::encoding() const noexcept {
  return impl_->encoding;
}

std::size_t CodeNativeSyntax::workspaceBytes() const noexcept {
  return impl_->credit.usage().bytes + impl_->styles.workspaceBytes();
}

std::expected<CodeSyntaxProjection, CodeSyntaxFailure> CodeNativeSyntax::project(std::uint64_t begin, std::uint64_t end,
                                                                                 std::span<CodeSyntaxRun> output,
                                                                                 std::stop_token stop) const {
  if (begin > end || end > *impl_->captured.byteExtent || end - begin > impl_->projectionBytes ||
      (begin != end && output.empty())) {
    return std::unexpected(nativeError(SourceError::INVALID_ARGUMENT));
  }
  if (stop.stop_requested()) {
    return std::unexpected(nativeError(SourceError::CANCELLED));
  }
  if (begin == end) {
    return CodeSyntaxProjection{0, end, true};
  }
  std::unique_lock lock(impl_->projection, std::try_to_lock);
  if (!lock.owns_lock()) {
    return std::unexpected(nativeError(SourceError::WOULD_BLOCK));
  }
  auto temporary = impl_->source->budget()->reserve({RAW_BYTES + ALLOWANCE_BYTES, 0, 0, 0});
  if (!temporary) {
    return std::unexpected(nativeError(temporary.error()));
  }
  auto batch = DocumentReadBatch::create(impl_->source, stop);
  if (!batch) {
    return std::unexpected(batch.error());
  }
  if (batch->metadata().revision != impl_->captured.revision ||
      batch->metadata().byteExtent != impl_->captured.byteExtent) {
    return std::unexpected(nativeError(SourceError::REVISION_CHANGED));
  }
  CodeSyntaxProjection result{0, std::min(end, std::max<std::uint64_t>(begin, impl_->bom)), false};
  std::array<std::byte, RAW_BYTES> styles{};
  bool full = false;
  while (result.nextSourceOffset < end && !full) {
    if (stop.stop_requested()) {
      return std::unexpected(nativeError(SourceError::CANCELLED));
    }
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(styles.size(), end - result.nextSourceOffset));
    const auto read = impl_->styles.read(result.nextSourceOffset, std::span(styles).first(count), stop);
    if (!read) {
      return std::unexpected(nativeError(read.error()));
    }
    for (std::size_t index = 0; index < count; ++index) {
      if (stop.stop_requested()) {
        return std::unexpected(nativeError(SourceError::CANCELLED));
      }
      const auto style = std::to_integer<std::uint8_t>(styles[index]);
      if (style >= ROLE_KEYS.size()) {
        return std::unexpected(nativeError(SourceError::INVALID_REPLY));
      }
      const auto role = ROLE_KEYS[style];
      if (result.produced && output[result.produced - 1].role == role &&
          output[result.produced - 1].sourceOffset + output[result.produced - 1].sourceLength ==
            result.nextSourceOffset) {
        ++output[result.produced - 1].sourceLength;
      } else {
        if (result.produced == output.size()) {
          full = true;
          break;
        }
        output[result.produced++] = {result.nextSourceOffset, 1, role};
      }
      ++result.nextSourceOffset;
    }
  }
  const auto sealed = batch->seal(stop);
  if (!sealed) {
    return std::unexpected(sealed.error());
  }
  result.complete = result.nextSourceOffset == end;
  return result;
}

} // namespace portals::detail
