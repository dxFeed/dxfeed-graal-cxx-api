// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_syntax_fragment.hpp"

#include "code_lexer.hpp"
#include "code_lexical_document.hpp"
#include "code_markdown_fences.hpp"
#include "code_scratch_store.hpp"
#include "code_vendor_budget.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <new>
#include <portals/document_highlight.hpp>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace portals::detail {
namespace {
constexpr std::size_t FRAGMENT_WORKSPACE_ALLOWANCE_BYTES = 4096;
constexpr std::size_t NATIVE_RUNS = 256;
constexpr std::size_t NATIVE_WORKSPACE_BYTES =
  FRAGMENT_WORKSPACE_ALLOWANCE_BYTES + sizeof(DocumentHighlighter) + sizeof(std::array<TokenRun, NATIVE_RUNS>);
constexpr std::array<std::string_view, 9> NATIVE_ROLE_KEYS{"syntax.normal",   "syntax.keyword", "syntax.number",
                                                           "syntax.string",   "syntax.comment", "syntax.identifier",
                                                           "syntax.operator", "syntax.heading", "syntax.markup"};

CodeSyntaxFailure failure(SourceError code) {
  return CodeSyntaxFailure{DocumentError{code, {}, {}}};
}

bool validScalarValue(char32_t value) noexcept {
  const auto code = static_cast<std::uint32_t>(value);
  return code <= 0x10ffffU && !(code >= 0xd800U && code <= 0xdfffU);
}

std::uint8_t utf8Length(char32_t value) noexcept {
  const auto code = static_cast<std::uint32_t>(value);
  if (code <= 0x7fU)
    return 1;
  if (code <= 0x7ffU)
    return 2;
  if (code <= 0xffffU)
    return 3;
  return 4;
}

void appendUtf8(char32_t value, std::vector<char, CodeAllocator<char>> &out) {
  const auto code = static_cast<std::uint32_t>(value);
  if (code <= 0x7fU) {
    out.push_back(static_cast<char>(code));
    return;
  }
  if (code <= 0x7ffU) {
    out.push_back(static_cast<char>(0xc0U | (code >> 6)));
    out.push_back(static_cast<char>(0x80U | (code & 0x3fU)));
    return;
  }
  if (code <= 0xffffU) {
    out.push_back(static_cast<char>(0xe0U | (code >> 12)));
    out.push_back(static_cast<char>(0x80U | ((code >> 6) & 0x3fU)));
    out.push_back(static_cast<char>(0x80U | (code & 0x3fU)));
    return;
  }
  out.push_back(static_cast<char>(0xf0U | (code >> 18)));
  out.push_back(static_cast<char>(0x80U | ((code >> 12) & 0x3fU)));
  out.push_back(static_cast<char>(0x80U | ((code >> 6) & 0x3fU)));
  out.push_back(static_cast<char>(0x80U | (code & 0x3fU)));
}

class FragmentCanonicalInput final : public CodeCanonicalInput {
public:
  FragmentCanonicalInput(std::span<const char> bytes, std::uint64_t extent) noexcept : bytes_(bytes), extent_(extent) {
  }

  std::uint64_t size() const noexcept override {
    return extent_;
  }

  std::expected<void, SourceError> read(std::uint64_t offset, std::span<std::byte> destination,
                                        std::stop_token stop) override {
    if (stop.stop_requested())
      return std::unexpected(SourceError::CANCELLED);
    if (offset > extent_ || static_cast<std::uint64_t>(destination.size()) > extent_ - offset)
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    if (!destination.empty())
      std::memcpy(destination.data(), bytes_.data() + static_cast<std::size_t>(offset), destination.size());
    if (stop.stop_requested())
      return std::unexpected(SourceError::CANCELLED);
    return {};
  }

private:
  std::span<const char> bytes_;
  std::uint64_t extent_;
};

class OutputPrefixGuard {
public:
  OutputPrefixGuard(std::span<CodeSyntaxRun> output, std::size_t &produced) noexcept
      : output_(output), produced_(&produced) {
  }

  ~OutputPrefixGuard() {
    if (!committed_) {
      for (std::size_t index = 0; index != *produced_ && index < output_.size(); ++index)
        output_[index] = CodeSyntaxRun{};
    }
  }

  OutputPrefixGuard(const OutputPrefixGuard &) = delete;
  OutputPrefixGuard &operator=(const OutputPrefixGuard &) = delete;

  void commit() noexcept {
    committed_ = true;
  }

private:
  std::span<CodeSyntaxRun> output_;
  std::size_t *produced_;
  bool committed_{};
};

std::optional<SourceError> nativeStatusError(DocumentHighlightStatus status) noexcept {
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

/** @brief Preview with the bounded native tokenizer used by complete SQL artifacts.
 * @param input Validated borrowed scalars with contiguous original byte intervals.
 * @param budget Shared root charged before constructing fixed scanner workspaces.
 * @param options Static SQL profile and native workspace allowance.
 * @param output Finite caller-owned output, cleared for any failed written prefix.
 * @param begin First requested original byte, possibly inside one scalar.
 * @param rawEnd Validated exclusive end of the original fragment.
 * @param stop Cooperative cancellation between bounded scanner calls and runs.
 * @return Coalesced finite progress, or a typed failure without a qualified prefix.
 */
std::expected<CodeSyntaxProjection, CodeSyntaxFailure>
nativeSqlPreview(std::span<const DecodedScalar> input, const std::shared_ptr<SourceBudget> &budget,
                 const CodeSyntaxFragmentOptions &options, std::span<CodeSyntaxRun> output, std::uint64_t begin,
                 std::uint64_t rawEnd, std::stop_token stop) {
  if (options.lexerBytes < NATIVE_WORKSPACE_BYTES)
    return std::unexpected(failure(SourceError::PAGE_TOO_LARGE));

  const SourceBudgetUsage usage{NATIVE_WORKSPACE_BYTES, 0, 0, 0};
  auto credit = budget->reserve(usage);

  if (!credit) {
    auto error = failure(credit.error());

    error.source.budgetDemand = usage;
    return std::unexpected(error);
  }

  // The credit precedes every fixed workspace owner. No converted text, vendor
  // allocation scope or scratch file is needed for the native streaming path.
  DocumentHighlighterOptions policy;

  policy.language =
    options.language->name == "mysql" ? DocumentLanguage::MYSQL_LEXICAL : DocumentLanguage::POSTGRESQL_LEXICAL;
  DocumentHighlighter highlighter(policy, input.front().byteOffset);
  std::array<TokenRun, NATIVE_RUNS> runs{};
  std::size_t consumed{}, produced{};
  std::uint64_t classifiedEnd = input.front().byteOffset;
  OutputPrefixGuard guard(output, produced);

  for (;;) {
    if (stop.stop_requested())
      return std::unexpected(failure(SourceError::CANCELLED));

    // Every supplied suffix ends at this finite fragment's EOF. Keep that
    // assertion through OUTPUT_FULL/WORK_LIMIT and the final empty drain.
    const auto scanned = highlighter.feed(input.subspan(consumed), runs, true);

    if (const auto error = nativeStatusError(scanned.status))
      return std::unexpected(failure(*error));

    if (scanned.inputConsumed > input.size() - consumed || scanned.outputProduced > runs.size())
      return std::unexpected(failure(SourceError::INVALID_REPLY));

    consumed += scanned.inputConsumed;

    for (const auto &run : std::span(runs).first(scanned.outputProduced)) {
      if (stop.stop_requested())
        return std::unexpected(failure(SourceError::CANCELLED));

      const auto role = static_cast<std::size_t>(run.role);

      if (role >= NATIVE_ROLE_KEYS.size() || run.byteLength == 0 || run.byteOffset != classifiedEnd ||
          run.byteOffset > rawEnd || run.byteLength > rawEnd - run.byteOffset)
        return std::unexpected(failure(SourceError::INVALID_REPLY));

      classifiedEnd = run.byteOffset + run.byteLength;

      if (classifiedEnd <= begin)
        continue;

      const auto first = std::max(begin, run.byteOffset);
      const auto key = NATIVE_ROLE_KEYS[role];

      if (produced && output[produced - 1].role == key &&
          output[produced - 1].sourceOffset + output[produced - 1].sourceLength == first) {
        output[produced - 1].sourceLength = classifiedEnd - output[produced - 1].sourceOffset;
      } else {
        if (produced == output.size()) {
          // A finite accepted prefix may finish before a later unsupported
          // construct. Resume with the SAME original input and local context.
          guard.commit();
          return CodeSyntaxProjection{produced, first, false};
        }

        output[produced++] = {first, classifiedEnd - first, key};
      }
    }

    if (stop.stop_requested())
      return std::unexpected(failure(SourceError::CANCELLED));

    if (scanned.status == DocumentHighlightStatus::DONE) {
      if (consumed != input.size() || classifiedEnd != rawEnd)
        return std::unexpected(failure(SourceError::INVALID_REPLY));

      guard.commit();
      return CodeSyntaxProjection{produced, rawEnd, true};
    }

    if (scanned.status == DocumentHighlightStatus::NEED_INPUT)
      return std::unexpected(failure(SourceError::INVALID_REPLY));

    if (scanned.inputConsumed == 0 && scanned.outputProduced == 0)
      return std::unexpected(failure(SourceError::NO_PROGRESS));
  }
}
} // namespace

std::expected<CodeSyntaxProjection, CodeSyntaxFailure>
previewCodeSyntaxFragment(std::span<const DecodedScalar> input, std::shared_ptr<SourceBudget> budget,
                          CodeSyntaxFragmentOptions options, std::span<CodeSyntaxRun> output, std::stop_token stop) {
  if (!budget || !staticCodeProfile(options.language) || options.maxCanonicalBytes == 0 || options.lexerBytes == 0 ||
      options.scratchBytes == 0 || (!input.empty() && output.empty()))
    return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
  if (stop.stop_requested())
    return std::unexpected(failure(SourceError::CANCELLED));
  if (input.empty())
    return CodeSyntaxProjection{0, 0, true};

  // Validate caller records and the canonical cap before any reservation or I/O.
  const auto canonicalLimit = static_cast<std::uint64_t>(options.maxCanonicalBytes);
  std::uint64_t canonicalBytes{};
  std::uint64_t previousEnd{};
  for (std::size_t index = 0; index != input.size(); ++index) {
    if (stop.stop_requested())
      return std::unexpected(failure(SourceError::CANCELLED));
    const auto &scalar = input[index];
    if (!validScalarValue(scalar.scalar) || scalar.byteLength == 0 || scalar.byteLength > 4)
      return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
    if (scalar.byteOffset > std::numeric_limits<std::uint64_t>::max() - scalar.byteLength)
      return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
    const auto end = scalar.byteOffset + scalar.byteLength;
    if (index != 0 && scalar.byteOffset != previousEnd)
      return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
    previousEnd = end;
    const auto length = static_cast<std::uint64_t>(utf8Length(scalar.scalar));
    if (length > canonicalLimit || canonicalBytes > canonicalLimit - length)
      return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
    canonicalBytes += length;
  }
  const auto rawEnd = previousEnd;
  const auto begin = options.projectionBegin.value_or(input.front().byteOffset);
  if (begin < input.front().byteOffset || begin > rawEnd)
    return std::unexpected(failure(SourceError::INVALID_ARGUMENT));
  if (begin == rawEnd)
    return CodeSyntaxProjection{0, rawEnd, true};

  if (options.language->name == "sql" || options.language->name == "mysql")
    return nativeSqlPreview(input, budget, options, output, begin, rawEnd, stop);

  const SourceBudgetUsage workspaceUsage{FRAGMENT_WORKSPACE_ALLOWANCE_BYTES, 0, 0, 0};
  auto workspaceCredit = budget->reserve(workspaceUsage);
  if (!workspaceCredit) {
    auto error = failure(workspaceCredit.error());
    error.source.budgetDemand = workspaceUsage;
    return std::unexpected(error);
  }
  auto admitted = CodeAllocationBudget::create(budget, options.lexerBytes);
  if (!admitted)
    return std::unexpected(failure(admitted.error()));
  auto allocation = std::move(*admitted);
  auto disk = CodeScratchBudget::create(options.scratchBytes);
  if (!disk)
    return std::unexpected(failure(disk.error()));

  std::size_t produced{};
  OutputPrefixGuard outputGuard(output, produced);
  CodeSyntaxProjection projection{};
  {
    CodeAllocationScope scope(allocation);
    try {
      // MSVC Debug default constructors allocate proxies inside noexcept functions.
      // Size constructors propagate capacity failure to the typed catch below.
      std::vector<char, CodeAllocator<char>> utf8(0);
      std::vector<std::uint64_t, CodeAllocator<std::uint64_t>> canonicalStarts(0);
      utf8.reserve(static_cast<std::size_t>(canonicalBytes));
      canonicalStarts.reserve(input.size());
      std::uint64_t canonicalOffset{};
      for (const auto &scalar : input) {
        if (stop.stop_requested())
          return std::unexpected(failure(SourceError::CANCELLED));
        canonicalStarts.push_back(canonicalOffset);
        appendUtf8(scalar.scalar, utf8);
        canonicalOffset += utf8Length(scalar.scalar);
      }
      if (canonicalOffset != canonicalBytes || utf8.size() != static_cast<std::size_t>(canonicalBytes))
        return std::unexpected(failure(SourceError::INVALID_REPLY));
      FragmentCanonicalInput canonicalInput(std::span<const char>(utf8.data(), utf8.size()), canonicalBytes);

      std::unique_ptr<Scintilla::ILexer5, ReleaseCodeLexer> lexer(createVendorLexer(options.language->lexer));
      if (!lexer)
        return std::unexpected(failure(SourceError::UNSUPPORTED));
      configureCodeLexer(*lexer, *options.language);
      if (allocation->failure()) {
        const auto code = *allocation->failure();
        lexer.reset();
        return std::unexpected(failure(code));
      }
      std::array<std::string_view, 256> roles{};
      for (std::size_t style = 0; style != roles.size(); ++style) {
        if (stop.stop_requested()) {
          lexer.reset();
          return std::unexpected(failure(SourceError::CANCELLED));
        }
        const auto index = static_cast<int>(style);
        const auto *name = lexer->NameOfStyle(index);
        const auto *tags = lexer->TagsOfStyle(index);
        roles[style] = codeStyleRole(options.language->lexer, index, tags ? tags : "", name ? name : "");
      }
      if (allocation->failure()) {
        const auto code = *allocation->failure();
        lexer.reset();
        return std::unexpected(failure(code));
      }

      auto createdDocument = CodeLexicalDocument::create(canonicalInput, budget, *disk, stop);
      if (!createdDocument)
        return std::unexpected(failure(createdDocument.error()));
      CodeLexicalDocument document = std::move(*createdDocument);
      {
        CodeVendorSinglePassScope singlePass;
        try {
          lexer->Lex(0, document.Length(), 0, &document);
        } catch (const CodeLexicalAbort &) {
          lexer.reset();
          if (document.failure())
            return std::unexpected(failure(*document.failure()));
          if (allocation->failure())
            return std::unexpected(failure(*allocation->failure()));
          return std::unexpected(failure(SourceError::CALLBACK_FAILED));
        } catch (const std::bad_alloc &) {
          lexer.reset();
          if (document.failure())
            return std::unexpected(failure(*document.failure()));
          if (allocation->failure())
            return std::unexpected(failure(*allocation->failure()));
          return std::unexpected(failure(SourceError::NO_MEMORY));
        }
      }
      lexer.reset();
      if (document.failure())
        return std::unexpected(failure(*document.failure()));
      if (allocation->failure())
        return std::unexpected(failure(*allocation->failure()));
      if (document.errorStatus() != 0)
        return std::unexpected(failure(SourceError::CALLBACK_FAILED));
      if (stop.stop_requested())
        return std::unexpected(failure(SourceError::CANCELLED));
      const auto flushed = document.flush();
      if (!flushed)
        return std::unexpected(failure(flushed.error()));
      if (stop.stop_requested())
        return std::unexpected(failure(SourceError::CANCELLED));
      if (document.failure())
        return std::unexpected(failure(*document.failure()));

      std::optional<CodeStyleStore> composedStyles;
      if (options.language->name == "markdown") {
        auto taken = document.takeStyles();
        if (!taken)
          return std::unexpected(failure(taken.error()));
        composedStyles.emplace(std::move(*taken));
        auto composed = composeMarkdownFences(canonicalInput, *composedStyles, roles, budget, *disk, allocation, stop);
        if (!composed)
          return std::unexpected(failure(composed.error()));
      }

      bool full = false;
      for (std::size_t index = 0; index != input.size(); ++index) {
        if (stop.stop_requested())
          return std::unexpected(failure(SourceError::CANCELLED));
        const auto &scalar = input[index];
        const auto scalarEnd = scalar.byteOffset + scalar.byteLength;
        if (scalarEnd <= begin)
          continue;
        const auto first = std::max(begin, scalar.byteOffset);
        const auto length = scalarEnd - first;
        std::array<std::byte, 1> styleStorage{};
        const auto read = composedStyles
                            ? composedStyles->read(canonicalStarts[index], std::span<std::byte>(styleStorage), stop)
                            : document.readStyles(canonicalStarts[index], std::span<std::byte>(styleStorage));
        if (stop.stop_requested())
          return std::unexpected(failure(SourceError::CANCELLED));
        if (!read) {
          if (document.failure())
            return std::unexpected(failure(*document.failure()));
          return std::unexpected(failure(read.error()));
        }
        const auto role = roles[std::to_integer<std::uint8_t>(styleStorage[0])];
        if (produced != 0) {
          auto &last = output[produced - 1];
          if (last.role == role && last.sourceOffset + last.sourceLength == first) {
            last.sourceLength += length;
            continue;
          }
          if (produced == output.size()) {
            projection.nextSourceOffset = first;
            full = true;
            break;
          }
        }
        output[produced++] = CodeSyntaxRun{first, length, role};
        if (stop.stop_requested())
          return std::unexpected(failure(SourceError::CANCELLED));
      }
      projection.produced = produced;
      projection.complete = !full;
      if (projection.complete)
        projection.nextSourceOffset = rawEnd;
      if (stop.stop_requested())
        return std::unexpected(failure(SourceError::CANCELLED));
    } catch (const CodeLexicalAbort &) {
      if (allocation->failure())
        return std::unexpected(failure(*allocation->failure()));
      return std::unexpected(failure(SourceError::CALLBACK_FAILED));
    } catch (const std::bad_alloc &) {
      if (allocation->failure())
        return std::unexpected(failure(*allocation->failure()));
      return std::unexpected(failure(SourceError::NO_MEMORY));
    } catch (const std::exception &) {
      return std::unexpected(failure(SourceError::CALLBACK_FAILED));
    } catch (...) {
      return std::unexpected(failure(SourceError::CALLBACK_FAILED));
    }
  }
  if (allocation->failure())
    return std::unexpected(failure(*allocation->failure()));
  if (allocation->usedBytes() != 0)
    return std::unexpected(failure(SourceError::INVALID_REPLY));
  outputGuard.commit();
  return projection;
}
} // namespace portals::detail
