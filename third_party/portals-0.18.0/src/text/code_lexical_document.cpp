// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_lexical_document.hpp"
#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

namespace portals::detail {
namespace {
constexpr int UTF8_CODE_PAGE = 65001;
constexpr int TAB_COLUMNS = 4;

bool continuation(unsigned char value) noexcept {
  return (value & 0xc0) == 0x80;
}
} // namespace

CodeLexicalDocument::CodeLexicalDocument(SourceCredit credit, CodeCanonicalInput &input, CodeLineIndex lines,
                                         CodeStyleStore styles, std::stop_token stop) noexcept
    : credit_(std::move(credit)), input_(input), extent_(input.size()), lines_(std::move(lines)),
      styles_(std::move(styles)), stop_(stop) {
}

std::expected<CodeLexicalDocument, SourceError> CodeLexicalDocument::create(CodeCanonicalInput &input,
                                                                            std::shared_ptr<SourceBudget> budget,
                                                                            std::shared_ptr<CodeScratchBudget> disk,
                                                                            std::stop_token stop) {
  if (!budget || !disk)
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  if (input.size() > static_cast<std::uint64_t>(std::numeric_limits<Sci_Position>::max()))
    return std::unexpected(SourceError::POSITION_EXHAUSTED);
  if (stop.stop_requested())
    return std::unexpected(SourceError::CANCELLED);
  // Includes bounded stack transfer storage used by the style store's fill loops.
  auto credit = budget->reserve({sizeof(CodeLexicalDocument) + CodeStyleStore::TRANSFER_BYTES + 4096, 1, 0, 0});
  if (!credit)
    return std::unexpected(credit.error());
  auto lines = CodeLineIndex::create(budget, disk);
  if (!lines)
    return std::unexpected(lines.error());
  auto styles = CodeStyleStore::create(budget, disk);
  if (!styles)
    return std::unexpected(styles.error());
  CodeLexicalDocument result(std::move(*credit), input, std::move(*lines), std::move(*styles), stop);
  const auto indexed = result.index();
  if (!indexed)
    return std::unexpected(indexed.error());
  return result;
}

std::expected<CodeLexicalDocument, SourceError>
CodeLexicalDocument::createIndexed(CodeCanonicalInput &input, CodeLineIndex &&indexedLines,
                                   std::shared_ptr<SourceBudget> budget, std::shared_ptr<CodeScratchBudget> disk,
                                   std::stop_token stop) {
  if (!budget || !disk || indexedLines.lineCount() == 0)
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  if (input.size() > static_cast<std::uint64_t>(std::numeric_limits<Sci_Position>::max()))
    return std::unexpected(SourceError::POSITION_EXHAUSTED);
  if (stop.stop_requested())
    return std::unexpected(SourceError::CANCELLED);
  const auto first = indexedLines.lineStart(0);
  if (!first)
    return std::unexpected(first.error());
  const auto last = indexedLines.lineStart(indexedLines.lineCount() - 1);
  if (!last)
    return std::unexpected(last.error());
  if (*first != 0 || *last > input.size())
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  auto credit = budget->reserve({sizeof(CodeLexicalDocument) + CodeStyleStore::TRANSFER_BYTES + 4096, 1, 0, 0});
  if (!credit)
    return std::unexpected(credit.error());
  auto styles = CodeStyleStore::create(budget, disk);
  if (!styles)
    return std::unexpected(styles.error());
  return CodeLexicalDocument(std::move(*credit), input, std::move(indexedLines), std::move(*styles), stop);
}

std::expected<void, SourceError> CodeLexicalDocument::index() {
  auto added = lines_.appendStart(0);
  if (!added)
    return added;
  try {
    bool afterCR = false;
    for (std::uint64_t position = 0; position != extent_; ++position) {
      const auto current = byteAt(position);
      if (afterCR && current != '\n') {
        added = lines_.appendStart(position);
        if (!added)
          return added;
      }
      if (current == '\n') {
        added = lines_.appendStart(position + 1);
        if (!added)
          return added;
      }
      afterCR = current == '\r';
    }
    if (afterCR)
      return lines_.appendStart(extent_);
    return {};
  } catch (const CodeLexicalAbort &) {
    return std::unexpected(*failure_);
  }
}

void CodeLexicalDocument::fail(SourceError failure) const noexcept {
  if (!failure_)
    failure_ = failure;
}

[[noreturn]] void CodeLexicalDocument::abort(SourceError failure) const {
  fail(failure);
  throw CodeLexicalAbort{};
}

void CodeLexicalDocument::check() const {
  if (failure_)
    throw CodeLexicalAbort{};
  if (stop_.stop_requested())
    abort(SourceError::CANCELLED);
}

unsigned char CodeLexicalDocument::byteAt(std::uint64_t position) const {
  check();
  if (position >= extent_)
    return 0;
  if (pageSize_ == 0 || position < pageStart_ || position - pageStart_ >= pageSize_) {
    pageStart_ = position / INPUT_PAGE_BYTES * INPUT_PAGE_BYTES;
    const auto size = static_cast<std::size_t>(std::min<std::uint64_t>(INPUT_PAGE_BYTES, extent_ - pageStart_));
    pageSize_ = 0;
    const auto read = input_.read(pageStart_, std::span(page_).first(size), stop_);
    if (!read)
      abort(read.error());
    check();
    pageSize_ = size;
  }
  return std::to_integer<unsigned char>(page_[static_cast<std::size_t>(position - pageStart_)]);
}

std::size_t CodeLexicalDocument::characterWidth(std::uint64_t position) const {
  if (position >= extent_)
    return 1;
  const auto first = byteAt(position);
  const std::size_t width = first >= 0xc2 && first <= 0xdf   ? 2
                            : first >= 0xe0 && first <= 0xef ? 3
                            : first >= 0xf0 && first <= 0xf4 ? 4
                                                             : 1;
  if (width > extent_ - position)
    return 1;
  for (std::size_t index = 1; index < width; ++index)
    if (!continuation(byteAt(position + index)))
      return 1;
  return width;
}

std::expected<void, SourceError> CodeLexicalDocument::readStyles(std::uint64_t offset,
                                                                 std::span<std::byte> destination) {
  if (failure_)
    return std::unexpected(*failure_);
  if (offset > extent_ || destination.size() > extent_ - offset)
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  const auto result = styles_.read(offset, destination, stop_);
  if (!result)
    fail(result.error());
  return result;
}

std::expected<void, SourceError> CodeLexicalDocument::flush() {
  if (failure_)
    return std::unexpected(*failure_);
  if (stop_.stop_requested()) {
    fail(SourceError::CANCELLED);
    return std::unexpected(*failure_);
  }
  auto result = lines_.flush();
  if (result)
    result = styles_.flush();
  if (!result)
    fail(result.error());
  flushed_ = static_cast<bool>(result);
  return result;
}

std::expected<CodeStyleStore, SourceError> CodeLexicalDocument::takeStyles() {
  if (failure_)
    return std::unexpected(*failure_);
  if (stop_.stop_requested())
    return std::unexpected(SourceError::CANCELLED);
  if (!flushed_ || error_ != 0)
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  flushed_ = false;
  return std::move(styles_);
}

int SCI_METHOD CodeLexicalDocument::Version() const {
  return Scintilla::dvRelease4;
}

void SCI_METHOD CodeLexicalDocument::SetErrorStatus(int status) {
  if (error_ == 0)
    error_ = status;
}

Sci_Position SCI_METHOD CodeLexicalDocument::Length() const {
  return static_cast<Sci_Position>(extent_);
}

void SCI_METHOD CodeLexicalDocument::GetCharRange(char *buffer, Sci_Position position, Sci_Position length) const {
  check();
  if (!buffer || length <= 0)
    return;
  const auto count = static_cast<std::size_t>(length);
  std::memset(buffer, 0, count);
  // Avoid negating the minimum signed position or adding beyond the captured extent.
  const auto prefix = position < 0 ? static_cast<std::uint64_t>(-(position + 1)) + 1 : 0;
  if (prefix >= count)
    return;
  const auto begin = position < 0 ? std::uint64_t{0} : static_cast<std::uint64_t>(position);
  if (begin >= extent_)
    return;
  const auto available = static_cast<std::size_t>(std::min<std::uint64_t>(count - prefix, extent_ - begin));
  std::size_t copied = 0;
  while (copied != available) {
    const auto offset = begin + copied;
    (void)byteAt(offset);
    const auto inPage = static_cast<std::size_t>(offset - pageStart_);
    const auto chunk = std::min(available - copied, pageSize_ - inPage);
    std::memcpy(buffer + static_cast<std::size_t>(prefix) + copied, page_.data() + inPage, chunk);
    copied += chunk;
  }
}

char SCI_METHOD CodeLexicalDocument::StyleAt(Sci_Position position) const {
  check();
  if (position < 0 || position >= Length())
    return 0;
  const auto style = styles_.styleAt(static_cast<std::uint64_t>(position));
  if (!style)
    abort(style.error());
  return static_cast<char>(*style);
}

Sci_Position SCI_METHOD CodeLexicalDocument::LineFromPosition(Sci_Position position) const {
  check();
  if (position <= 0)
    return 0;
  const auto line = lines_.lineForPosition(static_cast<std::uint64_t>(std::min(position, Length())));
  if (!line)
    abort(line.error());
  return static_cast<Sci_Position>(*line);
}

Sci_Position SCI_METHOD CodeLexicalDocument::LineStart(Sci_Position line) const {
  check();
  if (line < 0)
    return 0;
  if (static_cast<std::uint64_t>(line) >= lines_.lineCount())
    return Length();
  const auto start = lines_.lineStart(static_cast<std::uint64_t>(line));
  if (!start)
    abort(start.error());
  return static_cast<Sci_Position>(*start);
}

int SCI_METHOD CodeLexicalDocument::GetLevel(Sci_Position line) const {
  check();
  if (line < 0 || static_cast<std::uint64_t>(line) >= lines_.lineCount())
    return CodeLineIndex::DEFAULT_LEVEL;
  const auto level = lines_.level(static_cast<std::uint64_t>(line));
  if (!level)
    abort(level.error());
  return *level;
}

int SCI_METHOD CodeLexicalDocument::SetLevel(Sci_Position line, int level) {
  const auto old = GetLevel(line);
  if (line >= 0 && static_cast<std::uint64_t>(line) < lines_.lineCount()) {
    const auto result = lines_.setLevel(static_cast<std::uint64_t>(line), level);
    if (!result)
      abort(result.error());
  }
  return old;
}

int SCI_METHOD CodeLexicalDocument::GetLineState(Sci_Position line) const {
  check();
  if (line < 0 || static_cast<std::uint64_t>(line) >= lines_.lineCount())
    return 0;
  const auto state = lines_.state(static_cast<std::uint64_t>(line));
  if (!state)
    abort(state.error());
  return *state;
}

int SCI_METHOD CodeLexicalDocument::SetLineState(Sci_Position line, int state) {
  const auto old = GetLineState(line);
  if (line >= 0 && static_cast<std::uint64_t>(line) < lines_.lineCount()) {
    const auto result = lines_.setState(static_cast<std::uint64_t>(line), state);
    if (!result)
      abort(result.error());
  }
  return old;
}

void SCI_METHOD CodeLexicalDocument::StartStyling(Sci_Position position) {
  if (position < 0 || position > Length()) {
    fail(SourceError::INVALID_ARGUMENT);
    return;
  }
  styled_ = static_cast<std::uint64_t>(position);
}

bool CodeLexicalDocument::validStyleRange(Sci_Position length) const noexcept {
  return length >= 0 && styled_ <= extent_ && static_cast<std::uint64_t>(length) <= extent_ - styled_;
}

bool SCI_METHOD CodeLexicalDocument::SetStyleFor(Sci_Position length, char style) {
  if (failure_)
    return false;
  if (!validStyleRange(length)) {
    fail(SourceError::INVALID_ARGUMENT);
    return false;
  }
  flushed_ = false;
  const auto result = styles_.set(styled_, static_cast<std::uint64_t>(length), static_cast<std::uint8_t>(style), stop_);
  if (!result) {
    fail(result.error());
    return false;
  }
  styled_ += static_cast<std::uint64_t>(length);
  return true;
}

bool SCI_METHOD CodeLexicalDocument::SetStyles(Sci_Position length, const char *styles) {
  if (failure_)
    return false;
  if (!validStyleRange(length) || (!styles && length != 0)) {
    fail(SourceError::INVALID_ARGUMENT);
    return false;
  }
  flushed_ = false;
  const auto result = styles_.write(styled_, std::as_bytes(std::span(styles, static_cast<std::size_t>(length))), stop_);
  if (!result) {
    fail(result.error());
    return false;
  }
  styled_ += static_cast<std::uint64_t>(length);
  return true;
}

void SCI_METHOD CodeLexicalDocument::DecorationSetCurrentIndicator(int) {
}

void SCI_METHOD CodeLexicalDocument::DecorationFillRange(Sci_Position, int, Sci_Position) {
}

void SCI_METHOD CodeLexicalDocument::ChangeLexerState(Sci_Position, Sci_Position) {
}

int SCI_METHOD CodeLexicalDocument::CodePage() const {
  return UTF8_CODE_PAGE;
}

bool SCI_METHOD CodeLexicalDocument::IsDBCSLeadByte(char) const {
  return false;
}

const char *SCI_METHOD CodeLexicalDocument::BufferPointer() {
  abort(SourceError::UNSUPPORTED);
}

int SCI_METHOD CodeLexicalDocument::GetLineIndentation(Sci_Position line) {
  int columns = 0;
  const auto end = LineEnd(line);
  for (auto position = LineStart(line); position < end; ++position) {
    const auto current = byteAt(static_cast<std::uint64_t>(position));
    const auto increment = current == ' ' ? 1 : current == '\t' ? TAB_COLUMNS - columns % TAB_COLUMNS : 0;
    if (!increment)
      break;
    if (columns > std::numeric_limits<int>::max() - increment)
      abort(SourceError::POSITION_EXHAUSTED);
    columns += increment;
  }
  return columns;
}

Sci_Position SCI_METHOD CodeLexicalDocument::LineEnd(Sci_Position line) const {
  if (line < 0)
    return 0;
  const auto start = LineStart(line);
  auto end = line == std::numeric_limits<Sci_Position>::max() ? Length() : LineStart(line + 1);
  if (end > start && byteAt(static_cast<std::uint64_t>(end - 1)) == '\n')
    --end;
  if (end > start && byteAt(static_cast<std::uint64_t>(end - 1)) == '\r')
    --end;
  return end;
}

Sci_Position SCI_METHOD CodeLexicalDocument::GetRelativePosition(Sci_Position position, Sci_Position offset) const {
  if (position < 0 || position > Length())
    return -1;
  while (offset < 0) {
    if (position == 0)
      return -1;
    --position;
    while (position > 0 && continuation(byteAt(static_cast<std::uint64_t>(position))))
      --position;
    ++offset;
  }
  while (offset > 0) {
    if (position >= Length())
      return -1;
    position += static_cast<Sci_Position>(characterWidth(static_cast<std::uint64_t>(position)));
    --offset;
  }
  return position;
}

int SCI_METHOD CodeLexicalDocument::GetCharacterAndWidth(Sci_Position position, Sci_Position *width) const {
  if (position < 0 || position >= Length()) {
    if (width)
      *width = 1;
    return 0;
  }
  const auto count = characterWidth(static_cast<std::uint64_t>(position));
  const auto first = byteAt(static_cast<std::uint64_t>(position));
  int value = count == 1 ? first : first & (0x7f >> count);
  for (std::size_t index = 1; index < count; ++index)
    value = (value << 6) | (byteAt(static_cast<std::uint64_t>(position) + index) & 0x3f);
  if (width)
    *width = static_cast<Sci_Position>(count);
  return value;
}
} // namespace portals::detail
