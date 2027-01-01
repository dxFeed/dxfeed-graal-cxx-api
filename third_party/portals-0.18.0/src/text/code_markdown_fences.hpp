// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include "code_lexer.hpp"
#include "code_lexical_document.hpp"
#include "code_vendor_budget.hpp"
#include <algorithm>
#include <array>

namespace portals::detail {
// Internal worker helper: compose one fenced body at a time into the caller's
// scratch styles. All input and style owners outlive the borrowed subrange.
class MarkdownCodeRange final : public CodeCanonicalInput {
public:
  MarkdownCodeRange(CodeCanonicalInput &input, std::uint64_t begin, std::uint64_t end)
      : input_(input), begin_(begin), size_(end - begin) {
  }

  std::uint64_t size() const noexcept override {
    return size_;
  }

  std::expected<void, SourceError> read(std::uint64_t offset, std::span<std::byte> bytes,
                                        std::stop_token stop) override {
    if (offset > size_ || bytes.size() > size_ - offset)
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    return input_.read(begin_ + offset, bytes, stop);
  }

private:
  CodeCanonicalInput &input_;
  std::uint64_t begin_, size_;
};

inline std::expected<void, SourceError>
composeMarkdownFences(CodeCanonicalInput &input, CodeStyleStore &styles, std::array<std::string_view, 256> &roles,
                      std::shared_ptr<SourceBudget> budget, std::shared_ptr<CodeScratchBudget> disk,
                      std::shared_ptr<CodeAllocationBudget> allocation, std::stop_token stop) {
  // Fixed transfer/prefix/role workspace; no storage depends on lines or fences.
  constexpr std::size_t COMPOSITION_WORKSPACE_BYTES = 20 * 1024;
  // Three 4-KiB transfer/role buffers, bounded style maps/prefix,
  // subrange/lambda state and a 4-KiB implementation allowance.
  auto credit = budget->reserve({COMPOSITION_WORKSPACE_BYTES, 0, 0, 0});
  if (!credit)
    return std::unexpected(credit.error());

  std::array<std::string_view, 256> common{};
  std::array<std::uint8_t, 256> remap{};
  std::size_t count{};
  auto roleId = [&](std::string_view role) -> std::expected<std::uint8_t, SourceError> {
    for (std::size_t i = 0; i < count; ++i)
      if (common[i] == role)
        return static_cast<std::uint8_t>(i);
    if (count == common.size())
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    common[count] = role;
    return static_cast<std::uint8_t>(count++);
  };
  for (std::size_t i = 0; i < roles.size(); ++i) {
    auto id = roleId(roles[i]);
    if (!id)
      return std::unexpected(id.error());
    remap[i] = *id;
  }
  std::array<std::byte, 4096> transfer{};
  for (std::uint64_t offset = 0; offset < input.size();) {
    const auto length = static_cast<std::size_t>(std::min<std::uint64_t>(transfer.size(), input.size() - offset));
    auto bytes = std::span(transfer).first(length);
    auto read = styles.read(offset, bytes, stop);
    if (!read)
      return read;
    for (auto &value : bytes)
      value = std::byte(remap[std::to_integer<std::uint8_t>(value)]);
    auto written = styles.write(offset, bytes, stop);
    if (!written)
      return written;
    offset += length;
  }

  auto body = [&](std::uint64_t begin, std::uint64_t end,
                  const CodeLanguageProfile *profile) -> std::expected<void, SourceError> {
    if (!profile || begin == end)
      return {};
    MarkdownCodeRange range(input, begin, end);
    CodeAllocationScope scope(allocation);
    CodeLexer lexer(createVendorLexer(profile->lexer));
    if (!lexer)
      return std::unexpected(SourceError::UNSUPPORTED);
    configureCodeLexer(*lexer, *profile);
    std::array<std::uint8_t, 256> embedded{};
    for (std::size_t i = 0; i < embedded.size(); ++i) {
      const auto index = static_cast<int>(i);
      const auto *name = lexer->NameOfStyle(index);
      const auto *tags = lexer->TagsOfStyle(index);
      auto id = roleId(codeStyleRole(profile->lexer, index, tags ? tags : "", name ? name : ""));
      if (!id)
        return std::unexpected(id.error());
      embedded[i] = *id;
    }
    if (allocation->failure())
      return std::unexpected(*allocation->failure());
    auto document = CodeLexicalDocument::create(range, budget, disk, stop);
    if (!document)
      return std::unexpected(document.error());
    {
      CodeVendorSinglePassScope singlePass;
      try {
        lexer->Lex(0, document->Length(), 0, &*document);
      } catch (const CodeLexicalAbort &) {
        return std::unexpected(document->failure().value_or(SourceError::CALLBACK_FAILED));
      }
    }
    lexer.reset();
    if (document->failure())
      return std::unexpected(*document->failure());
    if (allocation->failure())
      return std::unexpected(*allocation->failure());
    if (document->errorStatus() != 0)
      return std::unexpected(SourceError::CALLBACK_FAILED);
    auto flushed = document->flush();
    if (!flushed)
      return flushed;
    for (std::uint64_t offset = 0; offset < range.size();) {
      const auto length = static_cast<std::size_t>(std::min<std::uint64_t>(transfer.size(), range.size() - offset));
      auto bytes = std::span(transfer).first(length);
      auto read = document->readStyles(offset, bytes);
      if (!read)
        return read;
      for (auto &value : bytes)
        value = std::byte(embedded[std::to_integer<std::uint8_t>(value)]);
      auto written = styles.write(begin + offset, bytes, stop);
      if (!written)
        return written;
      offset += length;
    }
    return {};
  };

  // Stream physical lines, retaining only enough prefix for a bounded language
  // name. A long closing line is still checked in full for non-whitespace.
  std::array<std::byte, 4096> page{};
  std::uint64_t loaded = input.size(), available{};
  auto byteAt = [&](std::uint64_t offset) -> std::expected<char, SourceError> {
    if (offset < loaded || offset - loaded >= available) {
      loaded = offset;
      available = std::min<std::uint64_t>(page.size(), input.size() - offset);
      auto read = input.read(offset, std::span(page).first(static_cast<std::size_t>(available)), stop);
      if (!read)
        return std::unexpected(read.error());
    }
    return static_cast<char>(std::to_integer<unsigned char>(page[static_cast<std::size_t>(offset - loaded)]));
  };
  char fence{};
  std::uint64_t fenceLength{}, bodyBegin{}, offset{};
  const CodeLanguageProfile *profile{};
  while (offset < input.size()) {
    if (stop.stop_requested())
      return std::unexpected(SourceError::CANCELLED);
    const auto lineBegin = offset;
    unsigned indent{};
    char marker{};
    std::uint64_t run{};
    bool started{}, afterRun{}, onlySpace = true, wordStarted{}, wordEnded{}, invalidInfo{};
    std::array<char, 64> word{};
    std::size_t wordLength{};
    while (offset < input.size()) {
      auto value = byteAt(offset++);
      if (!value)
        return std::unexpected(value.error());
      const auto c = *value;
      if (c == '\n' || c == '\r') {
        if (c == '\r' && offset < input.size()) {
          auto next = byteAt(offset);
          if (!next)
            return std::unexpected(next.error());
          if (*next == '\n')
            ++offset;
        }
        break;
      }
      if (!started && c == ' ' && indent < 3) {
        ++indent;
        continue;
      }
      if (!started) {
        started = true;
        marker = c;
        if (marker != '`' && marker != '~')
          marker = 0;
      }
      if (marker && !afterRun && c == marker) {
        ++run;
        continue;
      }
      afterRun = true;
      const bool space = c == ' ' || c == '\t' || c == '\r';
      onlySpace = onlySpace && space;
      invalidInfo = invalidInfo || (marker == '`' && c == '`');
      if (!wordEnded) {
        if (space) {
          wordEnded = wordStarted;
        } else {
          wordStarted = true;
          if (wordLength == word.size()) {
            wordLength = 0;
            wordEnded = true;
          } else {
            word[wordLength++] = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 'a' - 'A') : c;
          }
        }
      }
    }
    if (fence) {
      if (marker == fence && run >= fenceLength && onlySpace) {
        auto composed = body(bodyBegin, lineBegin, profile);
        if (!composed)
          return composed;
        fence = 0;
      }
    } else if (marker && run >= 3 && !invalidInfo) {
      fence = marker;
      fenceLength = run;
      bodyBegin = offset;
      profile = findCodeLanguage(std::string_view(word.data(), wordLength));
      if (profile && (profile->name == "plain" || profile->name == "markdown"))
        profile = nullptr;
    }
  }
  if (fence) {
    auto composed = body(bodyBegin, input.size(), profile);
    if (!composed)
      return composed;
  }
  roles = common;
  return styles.flush();
}
} // namespace portals::detail
