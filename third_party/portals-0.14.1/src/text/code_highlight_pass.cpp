// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_highlight_pass.hpp"
#include "code_decoded_input.hpp"
#include "code_lexer.hpp"
#include "code_markdown_fences.hpp"
#include "code_source_input.hpp"
#include "code_vendor_budget.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <mutex>
#include <new>
#include <utility>

namespace portals::detail {
namespace {
constexpr std::size_t ARTIFACT_ALLOWANCE_BYTES = 4096;
constexpr std::size_t PROJECTION_SCALARS = 256;
constexpr std::size_t UTF8_SCALAR_BYTES = 4;

DocumentError failure(SourceError code) {
  return {code, {}, {}};
}

} // namespace

struct CodeHighlightPassImpl {
  SourceCredit credit;
  std::shared_ptr<ByteDocumentSource> source;
  DocumentMetadata metadata;
  CodeHighlightPassOptions options;
  std::unique_ptr<CodeSourceInput> input;
  std::optional<CodeDecodedInput> decoded;
  std::optional<CodeStyleStore> styles;
  std::array<std::string_view, 256> roles{};
  std::mutex projection;

  CodeHighlightPassImpl(SourceCredit reservation, std::shared_ptr<ByteDocumentSource> owner, DocumentMetadata captured,
                        CodeHighlightPassOptions policy) noexcept
      : credit(std::move(reservation)), source(std::move(owner)), metadata(captured), options(policy) {
  }

  CodeHighlightFailure inputFailure(SourceError code) const {
    if (input)
      if (const auto native = input->failure(); native && native->code == code)
        return *native;
    const auto diagnostic = decoded ? decoded->failure() : std::optional<CodeInputFailure>{};
    return {failure(code), diagnostic ? diagnostic->decoding : std::optional<DocumentDecodeResult>{}};
  }
};

CodeHighlightPass::CodeHighlightPass(std::unique_ptr<CodeHighlightPassImpl> impl) noexcept : impl_(std::move(impl)) {
}

CodeHighlightPass::~CodeHighlightPass() = default;

const DocumentMetadata &CodeHighlightPass::metadata() const noexcept {
  return impl_->metadata;
}

const CodeLanguageProfile &CodeHighlightPass::language() const noexcept {
  return *impl_->options.language;
}

DocumentEncoding CodeHighlightPass::encoding() const noexcept {
  return impl_->decoded->encoding();
}

std::size_t CodeHighlightPass::workspaceBytes() const noexcept {
  return impl_->credit.usage().bytes + impl_->input->workspaceBytes() + impl_->decoded->workspaceBytes() +
         impl_->styles->workspaceBytes();
}

std::expected<std::unique_ptr<CodeHighlightPass>, CodeHighlightFailure>
CodeHighlightPass::create(std::shared_ptr<ByteDocumentSource> source, std::shared_ptr<CodeScratchBudget> disk,
                          CodeHighlightPassOptions options, std::stop_token stop) {
  if (!source || !disk || !staticCodeProfile(options.language) || options.lexerBytes == 0 ||
      options.projectionBytes == 0)
    return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
  if (stop.stop_requested())
    return std::unexpected(failure(SourceError::CANCELLED));
  auto credit = source->budget()->reserve(
    {sizeof(CodeHighlightPassImpl) + sizeof(CodeHighlightPass) + ARTIFACT_ALLOWANCE_BYTES, 0, 0, 0});
  if (!credit)
    return std::unexpected(failure(credit.error()));
  // Admit the complete vendor workspace before any potentially long source I/O.
  auto admitted = CodeAllocationBudget::create(source->budget(), options.lexerBytes);
  if (!admitted)
    return std::unexpected(failure(admitted.error()));
  auto budget = std::move(*admitted);
  auto batch = DocumentReadBatch::create(source, stop);
  if (!batch)
    return std::unexpected(batch.error());
  if (!batch->metadata().byteExtent)
    return std::unexpected(failure(SourceError::UNSUPPORTED));
  try {
    auto impl = std::make_unique<CodeHighlightPassImpl>(std::move(*credit), source, batch->metadata(), options);
    auto input = CodeSourceInput::create(source, impl->metadata);
    if (!input)
      return std::unexpected(input.error());
    impl->input = std::move(*input);
    std::optional<CodeLexicalDocument> document;
    {
      CodeAllocationScope allocation(budget);
      CodeLexer lexer(createVendorLexer(options.language->lexer));
      if (!lexer)
        return std::unexpected(failure(SourceError::UNSUPPORTED));
      configureCodeLexer(*lexer, *options.language);
      if (budget->failure())
        return std::unexpected(failure(*budget->failure()));
      for (std::size_t style = 0; style != impl->roles.size(); ++style) {
        const auto index = static_cast<int>(style);
        const auto *name = lexer->NameOfStyle(index);
        const auto *tags = lexer->TagsOfStyle(index);
        impl->roles[style] = codeStyleRole(options.language->lexer, index, tags ? tags : "", name ? name : "");
      }
      if (budget->failure())
        return std::unexpected(failure(*budget->failure()));
      // Backend/keyword workspace failures are known before a full source index pass.
      auto binding = impl->input->bind(*batch);
      if (!binding)
        return std::unexpected(binding.error());
      auto decoded = CodeDecodedInput::create(*impl->input, source->budget(), disk, options.decoder, stop);
      if (!decoded)
        return std::unexpected(
          CodeHighlightFailure{impl->inputFailure(decoded.error().code).source, decoded.error().decoding});
      impl->decoded.emplace(std::move(*decoded));
      auto lines = impl->decoded->takeLineIndex();
      if (!lines)
        return std::unexpected(impl->inputFailure(lines.error()));
      auto createdDocument =
        CodeLexicalDocument::createIndexed(*impl->decoded, std::move(*lines), source->budget(), disk, stop);
      if (!createdDocument)
        return std::unexpected(impl->inputFailure(createdDocument.error()));
      document.emplace(std::move(*createdDocument));
      {
        CodeVendorSinglePassScope singlePass;
        try {
          lexer->Lex(0, document->Length(), 0, &*document);
        } catch (const CodeLexicalAbort &) {
          if (document->failure())
            return std::unexpected(impl->inputFailure(*document->failure()));
          return std::unexpected(failure(SourceError::CALLBACK_FAILED));
        }
      }
      lexer.reset();
      if (document->failure())
        return std::unexpected(impl->inputFailure(*document->failure()));
      if (budget->failure())
        return std::unexpected(failure(*budget->failure()));
      if (document->errorStatus() != 0)
        return std::unexpected(failure(SourceError::CALLBACK_FAILED));
      if (budget->usedBytes() != 0)
        return std::unexpected(failure(SourceError::INVALID_REPLY));
      const auto flushed = document->flush();
      if (!flushed)
        return std::unexpected(impl->inputFailure(flushed.error()));
    }
    auto styles = document->takeStyles();
    if (!styles)
      return std::unexpected(impl->inputFailure(styles.error()));
    impl->styles.emplace(std::move(*styles));
    document.reset();
    if (options.language->name == "markdown") {
      auto binding = impl->input->bind(*batch);
      if (!binding)
        return std::unexpected(binding.error());
      auto composed =
        composeMarkdownFences(*impl->decoded, *impl->styles, impl->roles, source->budget(), disk, budget, stop);
      if (!composed)
        return std::unexpected(impl->inputFailure(composed.error()));
    }
    const auto sealed = batch->seal(stop);
    if (!sealed)
      return std::unexpected(sealed.error());
    auto result = std::unique_ptr<CodeHighlightPass>(new CodeHighlightPass(std::move(impl)));
    budget.reset();
    return result;
  } catch (const std::bad_alloc &) {
    return std::unexpected(failure(budget->failure().value_or(SourceError::NO_MEMORY)));
  } catch (...) {
    return std::unexpected(failure(SourceError::CALLBACK_FAILED));
  }
}

std::expected<CodeRoleProjection, CodeHighlightFailure> CodeHighlightPass::project(std::uint64_t begin,
                                                                                   std::uint64_t end,
                                                                                   std::span<CodeRoleRun> output,
                                                                                   std::stop_token stop) {
  if (begin > end || end > *impl_->metadata.byteExtent || end - begin > impl_->options.projectionBytes ||
      (begin != end && output.empty()))
    return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
  if (stop.stop_requested())
    return std::unexpected(failure(SourceError::CANCELLED));
  if (begin == end)
    return CodeRoleProjection{0, end, true};
  std::unique_lock lock(impl_->projection, std::try_to_lock);
  if (!lock.owns_lock())
    return std::unexpected(failure(SourceError::WOULD_BLOCK));
  (void)impl_->decoded->resetTransientFailure();
  if (const auto error = impl_->decoded->failure())
    return std::unexpected(impl_->inputFailure(error->code));
  auto credit = impl_->source->budget()->reserve(
    {PROJECTION_SCALARS * (sizeof(CodeInputPosition) + UTF8_SCALAR_BYTES) + ARTIFACT_ALLOWANCE_BYTES, 0, 0, 0});
  if (!credit)
    return std::unexpected(failure(credit.error()));
  auto batch = DocumentReadBatch::create(impl_->source, stop);
  if (!batch)
    return std::unexpected(batch.error());
  if (batch->metadata().revision != impl_->metadata.revision ||
      batch->metadata().byteExtent != impl_->metadata.byteExtent)
    return std::unexpected(failure(SourceError::REVISION_CHANGED));
  CodeRoleProjection progress{0, begin, false};
  {
    auto binding = impl_->input->bind(*batch);
    if (!binding)
      return std::unexpected(binding.error());
    std::array<CodeInputPosition, PROJECTION_SCALARS> positions{};
    std::array<std::byte, PROJECTION_SCALARS * UTF8_SCALAR_BYTES> styles{};
    bool full = false;
    while (progress.nextSourceOffset < end && !full) {
      const auto projected = impl_->decoded->projectPositions(progress.nextSourceOffset, end, positions, stop);
      if (!projected)
        return std::unexpected(impl_->inputFailure(projected.error()));
      if (projected->produced == 0) {
        if (!projected->complete)
          return std::unexpected(failure(SourceError::NO_PROGRESS));
        progress.nextSourceOffset = end;
        break;
      }
      const auto canonicalBegin = positions.front().canonicalOffset;
      const auto &last = positions[projected->produced - 1];
      const auto styleCount = last.canonicalOffset + last.canonicalLength - canonicalBegin;
      if (styleCount > styles.size())
        return std::unexpected(failure(SourceError::INVALID_REPLY));
      const auto read =
        impl_->styles->read(canonicalBegin, std::span(styles).first(static_cast<std::size_t>(styleCount)), stop);
      if (!read)
        return std::unexpected(impl_->inputFailure(read.error()));
      for (std::size_t index = 0; index != projected->produced; ++index) {
        if (stop.stop_requested())
          return std::unexpected(failure(SourceError::CANCELLED));
        const auto &position = positions[index];
        const auto first = std::max(progress.nextSourceOffset, position.sourceOffset);
        const auto limit = std::min(end, position.sourceOffset + position.sourceLength);
        if (first >= limit)
          continue;
        const auto style =
          std::to_integer<std::uint8_t>(styles[static_cast<std::size_t>(position.canonicalOffset - canonicalBegin)]);
        const auto role = impl_->roles[style];
        if (progress.produced && output[progress.produced - 1].role == role &&
            output[progress.produced - 1].sourceOffset + output[progress.produced - 1].sourceLength == first) {
          output[progress.produced - 1].sourceLength += limit - first;
        } else {
          if (progress.produced == output.size()) {
            full = true;
            break;
          }
          output[progress.produced++] = {first, limit - first, role};
        }
        progress.nextSourceOffset = limit;
      }
      if (!full && projected->complete)
        progress.nextSourceOffset = end;
    }
  }
  const auto sealed = batch->seal(stop);
  if (!sealed)
    return std::unexpected(sealed.error());
  progress.complete = progress.nextSourceOffset == end;
  return progress;
}
} // namespace portals::detail
