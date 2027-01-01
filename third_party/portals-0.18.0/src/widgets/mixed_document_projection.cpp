// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "mixed_document_projection.hpp"
#include "../text/word_hyphenation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <thread>
#include <utf8proc.h>

namespace portals::detail {
namespace {
struct ProjectionFailure {
  SourceError error;
};

struct QuantumComplete {};

[[noreturn]] void fail(SourceError error) {
  throw ProjectionFailure{error};
}

constexpr std::size_t METADATA_ALLOWANCE = 64 * 1024;

std::size_t addSize(std::size_t first, std::size_t second) {
  if (second > std::numeric_limits<std::size_t>::max() - first) {
    fail(SourceError::PAGE_TOO_LARGE);
  }

  return first + second;
}

std::size_t multiplySize(std::size_t first, std::size_t second) {
  if (second && first > std::numeric_limits<std::size_t>::max() / second) {
    fail(SourceError::PAGE_TOO_LARGE);
  }

  return first * second;
}

std::size_t continuityWork(std::size_t fragments) {
  if (fragments < 2) {
    return 0;
  }

  auto first = fragments;
  auto second = fragments - 1;

  if (first % 2 == 0) {
    first /= 2;
  } else {
    second /= 2;
  }

  return multiplySize(first, second);
}

bool continuityFits(std::size_t fragments, std::size_t limit) noexcept {
  if (fragments < 2) {
    return true;
  }

  auto first = fragments;
  auto second = fragments - 1;

  if (first % 2 == 0) {
    first /= 2;
  } else {
    second /= 2;
  }

  return first <= limit / second;
}

std::uint64_t addPosition(std::uint64_t first, std::uint64_t second) {
  if (second > std::numeric_limits<std::uint64_t>::max() - first) {
    fail(SourceError::POSITION_EXHAUSTED);
  }

  return first + second;
}

struct Attributes {
  CellStyle style;
  std::optional<MixedAnchor> link;
  bool operator==(const Attributes &) const = default;
};

struct ParagraphUnit {
  GraphemeText text;
  std::uint64_t begin;
  std::uint64_t end;
  Attributes attributes;
  bool space;
};

// Prepaid fixed-capacity ring: consuming a row never moves or rescans the
// retained word lookahead. Empty slots own no GraphemeText allocations.
class ParagraphUnits {
public:
  void reserve(std::size_t capacity) {
    slots_.resize(capacity);
  }

  std::size_t size() const noexcept {
    return size_;
  }

  bool empty() const noexcept {
    return size_ == 0;
  }

  ParagraphUnit &operator[](std::size_t index) noexcept {
    return *slots_[(head_ + index) % slots_.size()];
  }

  const ParagraphUnit &operator[](std::size_t index) const noexcept {
    return *slots_[(head_ + index) % slots_.size()];
  }

  const ParagraphUnit &front() const noexcept {
    return (*this)[0];
  }

  const ParagraphUnit &back() const noexcept {
    return (*this)[size_ - 1];
  }

  void pushBack(ParagraphUnit unit) {
    if (size_ == slots_.size()) {
      fail(SourceError::PAGE_TOO_LARGE);
    }

    slots_[(head_ + size_) % slots_.size()].emplace(std::move(unit));
    ++size_;
  }

  void dropFront(std::size_t count) noexcept {
    for (std::size_t index = 0; index < count; ++index) {
      slots_[(head_ + index) % slots_.size()].reset();
    }

    head_ = (head_ + count) % slots_.size();
    size_ -= count;
  }

  void clear() noexcept {
    if (size_) {
      dropFront(size_);
    }

    head_ = 0;
  }

private:
  std::vector<std::optional<ParagraphUnit>> slots_;
  std::size_t head_{};
  std::size_t size_{};
};

std::size_t rowBytes(const MixedProjectionRow &row) {
  if (const auto *text = std::get_if<MixedProjectionTextRow>(&row)) {
    auto bytes = text->text.bytes().size();
    std::array<const GraphemeText *, MixedTableRow::MAX_VISIBLE_CELLS + 2> owners{};
    std::size_t ownerCount{};

    for (const auto &run : text->runs) {
      if (!run.isolatedText || std::find(owners.begin(), owners.begin() + ownerCount, run.isolatedText.get()) !=
                                 owners.begin() + ownerCount) {
        continue;
      }

      if (ownerCount == owners.size()) {
        fail(SourceError::INVALID_REPLY);
      }

      owners[ownerCount++] = run.isolatedText.get();
      bytes = addSize(bytes, run.isolatedText->bytes().size());
    }

    return bytes;
  }

  return 0;
}

MixedAnchor rowAnchor(const MixedProjectionRow &row, ModelResource resource, std::uint64_t revision) {
  return std::visit(
    [&](const auto &value) -> MixedAnchor {
      using Row = std::remove_cvref_t<decltype(value)>;

      if constexpr (std::same_as<Row, MixedProjectionTextRow>) {
        return {resource, revision, MixedTextPosition{value.block, value.begin}};
      } else {
        const auto fraction = static_cast<std::uint32_t>(
          (value.rowWithinImage * MixedImagePosition::IMAGE_END + value.totalRows - 1) / value.totalRows);

        return {resource, revision, MixedImagePosition{value.block, fraction}};
      }
    },
    row);
}

bool validPresentation(const MixedProjectionIntent &intent) noexcept {
  const auto &presentation = intent.presentation;
  const auto count = presentation.columnCount;
  const auto gap = presentation.columnGapCells;
  const auto physical = presentation.viewport;

  if ((count != 1 && count != 2) || gap < 0) {
    return false;
  }

  if (physical.width == 0 && physical.height == 0) {
    return count == 1 && gap == 0;
  }

  if (physical.width <= 0 || physical.height <= 0 ||
      static_cast<std::int64_t>(physical.height) * count != intent.viewport.height) {
    return false;
  }

  if (count == 1) {
    return gap == 0 && physical.width == intent.viewport.width;
  }

  return physical.width > gap && (physical.width - gap) / 2 == intent.viewport.width;
}

MixedAnchor blockAnchor(const MixedFragment &fragment, ModelResource resource, std::uint64_t revision) {
  return std::visit(
    [&](const auto &value) -> MixedAnchor {
      if constexpr (std::same_as<std::remove_cvref_t<decltype(value)>, MixedTextFragment>) {
        return {resource, revision, MixedTextPosition{value.block, 0}};
      } else {
        return {resource, revision, MixedImagePosition{value.block, 0}};
      }
    },
    fragment);
}
} // namespace

MixedReadLimits mixedProjectionReadLimits(const MixedProjectionConfig &config) noexcept {
  constexpr std::size_t SOURCE_WORK_DIVISOR = 16;
  const auto share = config.workBytes / SOURCE_WORK_DIVISOR;
  auto first = std::size_t{1};
  auto last = std::max<std::size_t>(1, share / sizeof(MixedFragment));

  while (first < last) {
    const auto middle = first + (last - first + 1) / 2;

    if (continuityFits(middle, share)) {
      first = middle;
    } else {
      last = middle - 1;
    }
  }

  return {std::max<std::size_t>(1, share), first, std::max<std::size_t>(1, share / sizeof(MixedTextSpan))};
}

struct MixedProjectionWork::State {
  SourceCredit credit;
  bool cellMode{};
  bool cellDone{};
  std::uint64_t cellBegin{};
  std::uint64_t cellEnd{};
  RowId expectedCellBlock;
  std::optional<MixedTableRow> tableRow;
  std::vector<std::unique_ptr<State>> tableCells;
  std::vector<std::optional<MixedProjectionTextRow>> cellRows;
  std::vector<std::int32_t> cellWidths;
  std::size_t tableCell{};
  bool tableHadRows{};
  bool tableDivider{};
  bool tableHint{};
  std::uint64_t tableFirstContentRow{};
  std::uint64_t tableLastContentRow{};
  CellStyle tableStyle;
  CellStyle paragraphStyle;
  std::shared_ptr<MixedDocumentSource> source;
  MixedProjectionConfig config;
  std::shared_ptr<MixedProjectionFrame> frame;
  MixedReadRequest read;
  MixedReadRequest scanRequest;
  std::thread::id creator;
  std::optional<SourceError> error;
  bool ready{};
  bool locating{};
  bool replay{};
  bool clamped{};
  bool global{};
  bool scoped{};
  bool bootstrapTail{};
  bool chooseTail{};
  bool tailMode{};
  bool measuring{};
  bool exactSeek{};
  std::optional<MixedAnchor> seed;
  std::optional<MixedBlockContext> seedContext;
  std::optional<MixedAnchor> expectedLast;
  std::optional<MixedAnchor> nextBoundary;
  std::optional<MixedAnchor> currentBlockStart;
  std::uint64_t currentBlockRow{};
  std::uint64_t neededRows{};
  std::uint8_t originPhase{};
  std::optional<MixedAnchor> predecessorCheckpoint;
  std::uint64_t predecessorPower{1};
  std::uint64_t predecessorDistance{};
  std::optional<MixedAnchor> seek;
  std::uint64_t targetRow{};
  std::optional<std::uint64_t> relativeBaseRow;
  std::optional<std::uint64_t> knownEndRow;
  std::uint64_t row{};
  std::size_t remaining{};
  std::size_t payload{};
  MixedReadLimits readLimits;
  std::size_t readWork{};

  MixedDocumentSlice page;
  std::size_t fragment{};
  std::size_t byte{};
  std::size_t span{};
  bool fragmentStarted{};
  bool pageRead{};
  SourceCursor cycleCheckpoint;
  std::uint64_t cyclePower{1};
  std::uint64_t cycleDistance{};
  bool haveCycleCheckpoint{};

  std::optional<RowId> block;
  std::uint64_t nextByte{};
  bool blockHadRows{};
  bool pendingCR{};
  bool crValidated{};
  std::uint64_t crOffset{};
  Attributes crAttributes;
  std::array<char, 4> scalarBytes{};
  std::size_t scalarSize{};
  std::size_t scalarExpected{};
  std::uint64_t scalarOffset{};
  Attributes scalarAttributes;
  bool scalarBoundary{};
  bool decoded{};
  char32_t scalar{};
  bool boundaryKnown{};
  bool scalarBreak{};
  std::int32_t followingGraphemeState{};

  std::string cluster;
  std::uint64_t clusterBegin{};
  std::uint64_t clusterEnd{};
  std::size_t clusterScalars{};
  Attributes clusterAttributes;
  std::optional<GraphemeText> measured;
  bool havePrevious{};
  std::int32_t previous{};
  std::int32_t graphemeState{};

  std::string line;
  std::vector<MixedProjectionRun> runs;
  std::int32_t column{};
  std::size_t graphemes{};
  std::uint64_t lineBegin{};
  std::uint64_t lineEnd{};
  bool touched{};
  MixedParagraphFormat format;
  MixedParagraphStructure structure;
  bool hasStructure{};
  bool firstLine{true};
  bool softContinuation{};
  std::int32_t quoteColumns{};
  std::int32_t contentColumns{};
  std::int32_t wrapGutter{};
  std::int32_t leftInset{};
  std::int32_t rightInset{};
  std::int32_t firstInset{};
  std::uint32_t beforeRows{};
  std::uint32_t afterRows{};
  bool contentFinished{};
  ParagraphUnits units;
  std::size_t unitBytes{};
  std::int32_t unitCells{};
  std::size_t rowFit{};
  std::size_t rowFitBytes{};
  std::int32_t rowFitCells{};
  std::optional<std::size_t> rowLastSpace;
  std::vector<MixedProjectionMap> maps;
  bool wrapSpaces{};
  // A whitespace-delimited token is retained only while it consists of bounded,
  // source-identical letters. Invalid/overlong tokens stay suppressed until the
  // next separator: a hard-wrapped suffix must not become a new dictionary word.
  std::array<char, WordHyphenation::MAX_WORD_BYTES> wordBytes{};
  std::size_t wordByteCount{};
  std::size_t wordLetters{};
  std::uint64_t wordBegin{};
  bool wordSuppressed{};
  std::optional<WordHyphenationWork> wordWork;
  std::optional<WordHyphenation> wordBreaks;
  std::uint32_t tabColumn{};
  std::uint32_t tabRemaining{};
  bool tabActive{};

  std::optional<MixedProjectionImageRow> image;

  void spend(std::size_t amount) {
    if (amount > config.workBytes) {
      fail(SourceError::PAGE_TOO_LARGE);
    }

    if (amount > remaining) {
      throw QuantumComplete{};
    }

    remaining -= amount;
  }

  bool recording() const noexcept {
    return !locating && !measuring && (tailMode || row >= targetRow);
  }

  void prepareRowOrigin() {
    if (!recording()) {
      return;
    }

    if (!originPhase) {
      spend(sizeof(MixedProjectionOrigin));
      originPhase = 1;
    }

    if (originPhase == 1) {
      // Prepay the second tail erase separately so a formerly full-quantum row remains admissible.
      spend(tailMode ? frame->rowOrigins.size() : 0);
      originPhase = 2;
    }
  }

  void observePredecessor(const MixedAnchor &anchor) {
    if (!predecessorCheckpoint) {
      predecessorCheckpoint = anchor;

      return;
    }

    if (*predecessorCheckpoint == anchor) {
      fail(SourceError::CURSOR_CYCLE);
    }

    if (++predecessorDistance == predecessorPower) {
      predecessorCheckpoint = anchor;
      predecessorDistance = 0;

      if (predecessorPower > std::numeric_limits<std::uint64_t>::max() / 2) {
        fail(SourceError::POSITION_EXHAUSTED);
      }

      predecessorPower *= 2;
    }
  }

  void restart(std::optional<MixedAnchor> start) {
    seed = start;
    seedContext.reset();
    scanRequest = frame->intent.request;
    scanRequest.reveal = start;
    replay = true;
  }

  void fallback() {
    if (!source->hasGlobalOrigin()) {
      fail(SourceError::UNSUPPORTED);
    }

    scoped = bootstrapTail = chooseTail = measuring = false;
    global = true;
    expectedLast.reset();
    nextBoundary.reset();
    tailMode = frame->intent.tail;
    exactSeek = frame->intent.origin.has_value() && !tailMode;
    if (!seek) {
      seek = frame->intent.request.reveal ? frame->intent.request.reveal : frame->intent.anchor;
    }

    locating = !tailMode && (exactSeek || seek.has_value());
    targetRow = frame->intent.absoluteTopRow.value_or(0);
    clamped = false;
    relativeBaseRow.reset();
    knownEndRow.reset();
    restart({});
  }

  void prepend() {
    if (!seedContext) {
      fallback();

      return;
    }

    if (!seedContext->previousBlockStart) {
      // The provider proves that no earlier block exists: clamp at this local origin.
      measuring = locating = false;
      targetRow = 0;
      restart(seed);

      return;
    }

    const auto predecessor = *seedContext->previousBlockStart;

    observePredecessor(predecessor);
    nextBoundary = seed;
    measuring = true;
    locating = false;
    restart(predecessor);
  }

  bool enterBlock(const MixedAnchor &start) {
    if (measuring && nextBoundary && currentBlockStart) {
      if (start != *nextBoundary) {
        fail(SourceError::INVALID_REPLY);
      }

      // Each newly prepended block is measured only once. The known suffix is replayed only at the end.
      if (row >= neededRows) {
        targetRow = row - neededRows;
        measuring = false;
        nextBoundary.reset();
        restart(seed);
      } else {
        neededRows -= row;
        prepend();
      }

      return false;
    }

    currentBlockStart = start;
    currentBlockRow = row;

    if (locating && exactSeek && start == frame->intent.origin->blockStart) {
      locate(addPosition(row, frame->intent.origin->rowWithinBlock));

      return false;
    }

    return true;
  }

  void locate(std::uint64_t at) {
    const auto delta = frame->intent.rowDelta;

    if (delta >= 0) {
      relativeBaseRow = at;
      targetRow = addPosition(at, static_cast<std::uint64_t>(delta));
    } else {
      const auto before = static_cast<std::uint64_t>(-(delta + 1)) + 1;

      if (!global && before > at) {
        neededRows = before - at;
        prepend();

        return;
      }

      targetRow = before > at ? 0 : at - before;
    }

    locating = false;
    replay = true;
  }

  void resetScan() {
    tableRow.reset();
    tableCells.clear();
    cellRows.clear();
    cellWidths.clear();
    spend(addSize(addSize(frame->rows.size(), units.size()), 1));
    page = {};
    read = scanRequest;
    read.limits = readLimits;
    fragment = byte = span = 0;
    fragmentStarted = pageRead = false;
    haveCycleCheckpoint = false;
    cyclePower = 1;
    cycleDistance = 0;
    row = 0;
    currentBlockStart.reset();
    currentBlockRow = 0;
    block.reset();
    nextByte = 0;
    blockHadRows = pendingCR = crValidated = false;
    scalarSize = scalarExpected = 0;
    decoded = boundaryKnown = false;
    cluster.clear();
    clusterScalars = 0;
    measured.reset();
    havePrevious = false;
    previous = graphemeState = 0;
    line.clear();
    runs.clear();
    column = 0;
    graphemes = 0;
    touched = false;
    units.clear();
    unitBytes = 0;
    unitCells = 0;
    maps.clear();
    beforeRows = afterRows = tabColumn = tabRemaining = 0;
    tabActive = false;
    firstLine = true;
    softContinuation = false;
    contentFinished = wrapSpaces = false;
    resetWord();
    resetParagraphRowMeasure();
    image.reset();
    frame->rows.clear();
    frame->rowOrigins.clear();
    originPhase = 0;
    payload = 0;
    replay = false;
  }

  void finish(bool final) {
    frame->finalEnd = final;

    if (!frame->rows.empty()) {
      frame->firstAnchor =
        rowAnchor(frame->rows.front(), frame->intent.request.resource, frame->intent.request.revision.dataRevision);
    }

    if (global) {
      frame->globalTopRow = tailMode ? row - frame->rows.size() : targetRow;
    }

    ready = true;
    if (!cellMode) {
      page = {};
    }
  }

  void append(MixedProjectionRow value) {
    const auto height = static_cast<std::size_t>(frame->intent.viewport.height);

    if (tailMode && frame->rows.size() == height) {
      if (global && frame->intent.presentation.columnCount == 2) {
        // A proven document origin lets End retain the last aligned spread,
        // including a partial final spread, instead of backfilling older rows.
        frame->rows.clear();
        frame->rowOrigins.clear();
        payload = 0;
      } else {
        payload -= rowBytes(frame->rows.front());
        frame->rows.erase(frame->rows.begin());
        frame->rowOrigins.erase(frame->rowOrigins.begin());
      }
    }

    const auto bytes = rowBytes(value);

    if (bytes > config.maxFrameBytes - payload) {
      fail(SourceError::PAGE_TOO_LARGE);
    }

    payload += bytes;
    frame->rowOrigins.push_back({*currentBlockStart, row - currentBlockRow});
    frame->rows.push_back(std::move(value));
    originPhase = 0;
  }

  void advanceRow() {
    row = addPosition(row, 1);

    if (!tailMode && !locating && !measuring &&
        frame->rows.size() == static_cast<std::size_t>(frame->intent.viewport.height)) {
      finish(knownEndRow && row == *knownEndRow);
    }
  }

  bool formatted() const noexcept {
    return format.wrap != MixedParagraphWrap::GRAPHEME;
  }

  bool hyphenating() const noexcept {
    return format.wrap == MixedParagraphWrap::WORD && format.hyphenation != TextHyphenationLanguage::NONE;
  }

  void resetWord() noexcept {
    wordByteCount = wordLetters = 0;
    wordSuppressed = false;
    wordWork.reset();
    wordBreaks.reset();
  }

  void resetParagraphRowMeasure() noexcept {
    rowFit = rowFitBytes = 0;
    rowFitCells = 0;
    rowLastSpace.reset();
  }

  void prepareWordBreaks() {
    if (!hyphenating() || wordSuppressed || !wordLetters || unitCells <= paragraphWidth() || wordBreaks) {
      return;
    }

    if (!wordWork) {
      spend(addSize(addSize(wordByteCount, wordLetters), 1));
      wordWork.emplace(std::string_view(wordBytes.data(), wordByteCount), format.hyphenation);
    }

    while (!wordWork->complete()) {
      spend(WordHyphenationWork::STEP_WORK);
      wordWork->advance();
    }

    spend(wordLetters);
    wordBreaks = wordWork->result();
  }

  std::int32_t paragraphLeft() const noexcept {
    return firstLine ? firstInset : leftInset;
  }

  std::int32_t paragraphWidth() const noexcept {
    return frame->intent.viewport.width - paragraphLeft() - rightInset;
  }

  void startParagraph(const MixedParagraphFormat &value, const MixedParagraphStructure *sourceStructure = nullptr) {
    format = value;
    hasStructure = sourceStructure != nullptr;
    structure = sourceStructure ? *sourceStructure : MixedParagraphStructure{};
    firstLine = true;
    softContinuation = false;
    contentFinished = wrapSpaces = false;
    resetWord();
    resetParagraphRowMeasure();
    units.clear();
    unitBytes = 0;
    unitCells = 0;
    tabColumn = tabRemaining = 0;
    tabActive = false;

    const auto columns = frame->intent.viewport.width;
    const auto cells = [columns](double fraction) {
      return static_cast<std::int32_t>(std::llround(std::clamp(fraction, -1.0, 1.0) * columns));
    };

    leftInset = std::max(0, cells(format.leftInset));
    rightInset = std::max(0, cells(format.rightInset));

    const auto available = columns - std::min(2, columns);
    const auto total = static_cast<std::int64_t>(leftInset) + rightInset;

    if (total > available) {
      leftInset = static_cast<std::int32_t>(static_cast<std::int64_t>(leftInset) * available / total);
      rightInset = available - leftInset;
    }

    firstInset = static_cast<std::int32_t>(std::clamp<std::int64_t>(
      static_cast<std::int64_t>(leftInset) + cells(format.firstLineIndent), 0, available - rightInset));

    const auto spacing = [&](double requested) {
      return static_cast<std::uint32_t>(
        std::llround(std::clamp(requested, 0.0, static_cast<double>(source->maxParagraphSpacingRows()))));
    };

    // Fixed-cell decorations are geometry, not authored bytes. Clamp them before
    // computing the content area so even deeply nested narrow documents progress.
    const auto room = available - rightInset - std::max(leftInset, firstInset);

    quoteColumns = static_cast<std::int32_t>(std::min<std::uint64_t>(structure.quoteDepth, room / 2)) * 2;
    contentColumns = static_cast<std::int32_t>(std::min<std::uint64_t>(structure.contentIndent, room - quoteColumns));
    wrapGutter = structure.markSoftWrap && format.wrap == MixedParagraphWrap::PREFORMATTED &&
                     room - quoteColumns - contentColumns >= 2
                   ? 2
                   : 0;
    leftInset += quoteColumns + contentColumns + wrapGutter;
    firstInset += quoteColumns + contentColumns + wrapGutter;

    beforeRows = spacing(format.spaceBefore);
    afterRows = spacing(format.spaceAfter);
  }

  void appendQuoteGutter(std::string &bytes, std::vector<MixedProjectionRun> &paint, std::size_t &count,
                         CellStyle style) {
    const auto baseLeft = paragraphLeft() - quoteColumns - contentColumns - wrapGutter;

    for (std::uint32_t level = 0; level < structure.quoteDepth; ++level) {
      const auto position = static_cast<std::uint64_t>(level) * 2 + structure.quoteIndents[level];

      if (position + 2 > static_cast<std::uint64_t>(quoteColumns + contentColumns)) {
        continue;
      }

      auto symbol = GraphemeText::from("\xe2\x94\x82 ", frame->intent.width);

      if (!symbol || symbol->measure() != 2) {
        symbol = GraphemeText::from("| ", frame->intent.width);
      }

      if (!symbol || symbol->bytes().size() > config.maxFrameBytes - bytes.size()) {
        fail(SourceError::PAGE_TOO_LARGE);
      }

      bytes.append(symbol->bytes());
      paint.push_back({baseLeft + static_cast<std::int32_t>(position), count, symbol->graphemes().size(), style});
      count += symbol->graphemes().size();
    }
  }

  void spacingRow(std::uint64_t offset) {
    prepareRowOrigin();
    spend(addSize(addSize(1, structure.quoteDepth * 8), tailMode ? frame->rows.size() : 0));

    if (recording()) {
      std::string bytes;
      std::vector<MixedProjectionRun> paint;
      std::size_t count{};

      appendQuoteGutter(bytes, paint, count, paragraphStyle);

      auto empty = GraphemeText::from(bytes, frame->intent.width);

      if (!empty) {
        fail(SourceError::INVALID_REPLY);
      }

      append(MixedProjectionTextRow{*block, offset, offset, std::move(*empty), std::move(paint), {}});
    }

    advanceRow();
  }

  std::size_t paragraphRowWork(std::size_t bytes, std::size_t count) const {
    auto cost = addSize(1, addSize(multiplySize(bytes, 2), multiplySize(count, hyphenating() ? 6 : 4)));

    if (hyphenating()) {
      constexpr std::size_t BOUNDARY_LOOKUP_WORK = 8; // Binary search within at most 64 original boundaries.

      cost = addSize(cost, BOUNDARY_LOOKUP_WORK);
    }

    cost = addSize(cost, multiplySize(static_cast<std::size_t>(paragraphWidth()), 2));
    cost =
      addSize(cost, addSize(structure.quoteDepth,
                            multiplySize(static_cast<std::size_t>(quoteColumns + contentColumns + wrapGutter), 8)));

    if (tailMode && recording()) {
      cost = addSize(cost, frame->rows.size());
    }

    return cost;
  }

  void emitParagraphRow(std::uint64_t end, bool final, bool wordBoundary = false, bool includeEnd = false) {
    prepareWordBreaks();
    prepareRowOrigin();

    // Prefix measurement is resumable and never scans retained overflow units.
    // The atomic transform below pays only for the displayed/consumed prefix.
    while (rowFit < units.size() && units[rowFit].text.measure() <= paragraphWidth() - rowFitCells) {
      spend(1);

      if (units[rowFit].space) {
        rowLastSpace = rowFit;
      }

      rowFitCells += units[rowFit].text.measure();
      rowFitBytes += units[rowFit].text.bytes().size();
      ++rowFit;
    }

    spend(paragraphRowWork(rowFitBytes, rowFit));

    const auto fit = rowFit;
    const auto lastSpace = rowLastSpace.value_or(units.size());

    if (!fit && !units.empty()) {
      fail(SourceError::INVALID_REPLY);
    }

    auto take = fit;
    auto drop = fit;
    bool discretionary{};

    if (format.wrap == MixedParagraphWrap::WORD) {
      const bool overflow = fit < units.size() || !final;
      const bool nextWord = fit == units.size() || !units[fit].space;

      if (overflow && wordBreaks) {
        std::int32_t width{};
        std::size_t boundary{};
        bool boundaryStarted{};

        for (std::size_t index = 0; index < fit; ++index) {
          width += units[index].text.measure();

          if (units[index].end < wordBegin) {
            continue;
          }

          const auto offset = units[index].end - wordBegin;

          if (!boundaryStarted) {
            const auto breaks = wordBreaks->boundaries();
            const auto found = std::lower_bound(breaks.begin(), breaks.end(), offset);

            boundary = static_cast<std::size_t>(found - breaks.begin());
            boundaryStarted = true;
          } else {
            while (boundary < wordBreaks->count && wordBreaks->byteOffsets[boundary] < offset) {
              ++boundary;
            }
          }

          if (width < paragraphWidth() && boundary < wordBreaks->count && wordBreaks->byteOffsets[boundary] == offset) {
            take = drop = index + 1;
            discretionary = true;
          }
        }
      }

      if (!discretionary && overflow && !wordBoundary && nextWord && lastSpace != units.size()) {
        take = lastSpace;
        drop = lastSpace + 1;
      }

      while (take && units[take - 1].space) {
        --take;
      }

      while (drop < units.size() && units[drop].space) {
        ++drop;
      }
    }

    const auto sourceEnd = drop < units.size() ? units[drop].begin : end;
    const bool last = final && drop == units.size();

    if (locating && !exactSeek) {
      if (const auto *mark = std::get_if<MixedTextPosition>(&seek->position);
          mark && mark->block == *block && mark->byteOffset >= lineBegin &&
          (mark->byteOffset < sourceEnd || (includeEnd && last && mark->byteOffset == sourceEnd))) {
        locate(row);
        return;
      }
    }

    if (recording()) {
      line.clear();
      runs.clear();
      maps.clear();

      std::int32_t width{};
      std::size_t gaps{};

      for (std::size_t index = 0; index != take; ++index) {
        width += units[index].text.measure();

        if (index && index + 1 < take && units[index].space && !units[index - 1].space) {
          ++gaps;
        }
      }

      if (discretionary) {
        ++width;
      }

      auto extra = paragraphWidth() - width;
      auto x = paragraphLeft();

      if (format.alignment == MixedParagraphAlignment::CENTER) {
        x += extra / 2;
      } else if (format.alignment == MixedParagraphAlignment::RIGHT) {
        x += extra;
      }

      if (last || format.wrap != MixedParagraphWrap::WORD || format.alignment != MixedParagraphAlignment::JUSTIFY) {
        gaps = 0;
      }

      std::size_t clusterIndex{};
      const auto decoration = [&](std::string_view bytes, std::int32_t at, std::int32_t cells) {
        auto measuredDecoration = GraphemeText::from(bytes, frame->intent.width);

        // Ambiguous-width policies can make Unicode gutter symbols wider than
        // their fixed cells. Use readable ASCII without moving source content.
        if (measuredDecoration && measuredDecoration->measure() != cells) {
          bytes = bytes.starts_with("\xe2\x94\x82") ? "| " : "> ";
          measuredDecoration = GraphemeText::from(bytes, frame->intent.width);
        }

        if (!measuredDecoration || measuredDecoration->measure() != cells ||
            measuredDecoration->measure() > paragraphLeft() - at || bytes.size() > config.maxFrameBytes - line.size()) {
          fail(SourceError::PAGE_TOO_LARGE);
        }

        const auto count = measuredDecoration->graphemes().size();
        const auto style = units.empty() ? CellStyle{} : units.front().attributes.style;

        line.append(bytes);
        runs.push_back({at, clusterIndex, count, style, {}});
        clusterIndex += count;
      };
      const auto baseLeft = paragraphLeft() - quoteColumns - contentColumns - wrapGutter;

      for (std::uint32_t level = 0; level < structure.quoteDepth; ++level) {
        const auto position = static_cast<std::uint64_t>(level) * 2 + structure.quoteIndents[level];

        if (position + 2 <= static_cast<std::uint64_t>(quoteColumns + contentColumns)) {
          decoration("\xe2\x94\x82 ", baseLeft + static_cast<std::int32_t>(position), 2);
        }
      }

      if (firstLine && structure.markerBytes &&
          static_cast<std::uint64_t>(structure.firstLineMarkerOffset) + structure.markerBytes <=
            static_cast<std::uint64_t>(quoteColumns + contentColumns)) {
        decoration(std::string_view(structure.firstLineMarker.data(), structure.markerBytes),
                   baseLeft + static_cast<std::int32_t>(structure.firstLineMarkerOffset), structure.markerBytes);
      }

      if (softContinuation && wrapGutter) {
        decoration("\xe2\x86\xaa ", paragraphLeft() - wrapGutter, 2);
      }

      const auto prefixBytes = line.size();
      const auto prefixClusters = clusterIndex;
      const auto prefixRuns = runs.size();
      bool firstContent = true;
      const auto appendPart = [&](std::string_view bytes, std::size_t count, std::int32_t cells,
                                  const ParagraphUnit &unit, bool virtualGlyph = false) {
        if (bytes.size() > config.maxFrameBytes - line.size()) {
          fail(SourceError::PAGE_TOO_LARGE);
        }

        const auto begin = line.size();

        line.append(bytes);
        maps.push_back({begin, line.size(), virtualGlyph ? unit.end : unit.begin, unit.end});

        if (!firstContent && !runs.empty() && runs.back().style == unit.attributes.style &&
            runs.back().link == unit.attributes.link) {
          runs.back().count += count;
        } else {
          runs.push_back({x, clusterIndex, count, unit.attributes.style, unit.attributes.link});
        }

        firstContent = false;
        clusterIndex += count;
        x += cells;
      };

      for (std::size_t index = 0; index != take; ++index) {
        const auto &unit = units[index];

        appendPart(unit.text.bytes(), unit.text.graphemes().size(), unit.text.measure(), unit);

        if (gaps && index && index + 1 < take && unit.space && !units[index - 1].space) {
          const auto added = extra / static_cast<std::int32_t>(gaps);

          extra -= added;
          --gaps;

          if (added) {
            // Bounded by the actual viewport width; this scratch is part of the precharged row envelope.
            const std::string spaces(static_cast<std::size_t>(added), ' ');

            appendPart(spaces, static_cast<std::size_t>(added), added, unit);
          }
        }
      }

      if (discretionary) {
        const auto &lastUnit = units[take - 1];

        // The virtual glyph maps to an existing grapheme boundary and consumes no source bytes.
        appendPart("-", 1, 1, lastUnit, true);
      }

      if (prefixBytes) {
        auto prefixText = GraphemeText::from(std::string_view(line).substr(0, prefixBytes), frame->intent.width);
        auto contentText = GraphemeText::from(std::string_view(line).substr(prefixBytes), frame->intent.width);

        if (!prefixText || !contentText) {
          fail(SourceError::INVALID_REPLY);
        }

        auto prefixOwner = std::make_shared<const GraphemeText>(std::move(*prefixText));
        auto contentOwner = std::make_shared<const GraphemeText>(std::move(*contentText));

        for (std::size_t index = 0; index < runs.size(); ++index) {
          runs[index].isolatedText = index < prefixRuns ? prefixOwner : contentOwner;

          if (index >= prefixRuns) {
            runs[index].first -= prefixClusters;
          }
        }
      }

      auto text = GraphemeText::from(line, frame->intent.width,
                                     {config.maxFrameBytes, config.maxClusterBytes,
                                      static_cast<std::size_t>(frame->intent.viewport.width),
                                      static_cast<std::size_t>(frame->intent.viewport.width)});

      if (!text) {
        fail(SourceError::INVALID_REPLY);
      }

      append(MixedProjectionTextRow{*block, lineBegin, sourceEnd, std::move(*text), runs, maps, format.rowBackground});
      line.clear();
      runs.clear();
      maps.clear();
    }

    for (std::size_t index = 0; index < drop; ++index) {
      unitBytes -= units[index].text.bytes().size();
      unitCells -= units[index].text.measure();
    }

    units.dropFront(drop);
    resetParagraphRowMeasure();

    lineBegin = sourceEnd;
    lineEnd = units.empty() ? sourceEnd : units.back().end;
    firstLine = false;
    softContinuation = !final;
    touched = !units.empty();
    blockHadRows = true;

    if (final && units.empty()) {
      resetWord();
    }

    advanceRow();
  }

  void emitLine(std::uint64_t end) {
    if (formatted()) {
      emitParagraphRow(end, true);
      return;
    }

    const bool keep = recording();
    prepareRowOrigin();
    auto cost = std::size_t{1};

    if (keep) {
      cost = addSize(cost, addSize(multiplySize(line.size(), 2), runs.size()));

      if (paragraphLeft() || (format.alignment != MixedParagraphAlignment::LEFT && paragraphWidth() != column)) {
        cost = addSize(cost, runs.size());
      }

      if (tailMode) {
        cost = addSize(cost, frame->rows.size());
      }
    }

    spend(cost);

    if (keep) {
      auto text = GraphemeText::from(line, frame->intent.width,
                                     {config.maxFrameBytes, config.maxClusterBytes,
                                      static_cast<std::size_t>(frame->intent.viewport.width),
                                      static_cast<std::size_t>(frame->intent.viewport.width)});

      if (!text) {
        fail(SourceError::INVALID_REPLY);
      }

      // Copy into separately precharged immutable storage. Scanner capacities are reused.
      auto shifted = runs;
      auto offset = paragraphLeft();
      const auto extra = paragraphWidth() - column;

      if (format.alignment == MixedParagraphAlignment::CENTER) {
        offset += extra / 2;
      } else if (format.alignment == MixedParagraphAlignment::RIGHT) {
        offset += extra;
      }

      if (offset) {
        for (auto &run : shifted) {
          run.column += offset;
        }
      }

      append(
        MixedProjectionTextRow{*block, lineBegin, end, std::move(*text), std::move(shifted), {}, format.rowBackground});
    }

    line.clear();
    runs.clear();
    column = 0;
    graphemes = 0;
    touched = false;
    lineBegin = lineEnd = end;
    blockHadRows = true;
    firstLine = false;
    advanceRow();
  }

  void clearCluster() {
    cluster.clear();
    clusterScalars = 0;
    measured.reset();
  }

  void flushParagraphCluster() {
    if (locating && !exactSeek) {
      if (const auto *mark = std::get_if<MixedTextPosition>(&seek->position);
          mark && mark->block == *block && mark->byteOffset > clusterBegin && mark->byteOffset < clusterEnd) {
        fail(SourceError::INVALID_CURSOR);
      }
    }

    const bool space = measured->bytes() == " ";
    const auto cells = measured->measure();
    const bool boundedWord = hyphenating() && !space && !wordSuppressed &&
                             wordLetters < WordHyphenation::MAX_WORD_LETTERS &&
                             WordHyphenationWork::acceptsLetter(cluster, format.hyphenation);

    if (hyphenating() && !space && !boundedWord && !wordSuppressed) {
      spend(1);
      wordSuppressed = true;
    }

    // Finish the overflow token before deciding its discretionary boundary. The
    // delimiter stays in cluster across yields and full frames; no source page
    // borrow or unbounded lookahead is retained.
    if (hyphenating() && unitCells > paragraphWidth() && (space || wordSuppressed)) {
      emitParagraphRow(clusterBegin, false);

      if (ready || replay || unitCells > paragraphWidth()) {
        return;
      }
    }

    if (format.wrap == MixedParagraphWrap::WORD) {
      if (wrapSpaces && !space) {
        emitParagraphRow(clusterBegin, false, true);

        if (replay) {
          return;
        }

        // A completed row consumes this boundary before yielding a full frame.
        // Otherwise a resumed one-row table decoder emits empty rows forever.
        wrapSpaces = false;

        if (ready) {
          return;
        }
      }

      if (space && (wrapSpaces || units.empty())) {
        spend(1);
        resetWord();
        lineEnd = clusterEnd;
        touched = true;
        clearCluster();
        return;
      }
    }

    if (cells > paragraphWidth() - unitCells && !boundedWord) {
      if (space && format.wrap == MixedParagraphWrap::WORD) {
        spend(1);
        resetWord();
        wrapSpaces = true;
        lineEnd = clusterEnd;
        clearCluster();
        return;
      }

      emitParagraphRow(clusterBegin, false);

      if (ready || replay || cells > paragraphWidth() - unitCells) {
        return;
      }
    }

    const auto extraBytes = hyphenating() ? WordHyphenation::MAX_WORD_BYTES : 0;
    const auto extraUnits = hyphenating() ? WordHyphenation::MAX_WORD_LETTERS : 0;

    if (measured->bytes().size() > addSize(config.maxFrameBytes, extraBytes) - unitBytes ||
        units.size() == addSize(static_cast<std::size_t>(frame->intent.viewport.width), extraUnits)) {
      fail(SourceError::PAGE_TOO_LARGE);
    }

    spend(addSize(measured->bytes().size(), boundedWord ? cluster.size() + 1 : 1));

    if (space) {
      resetWord();
    } else if (boundedWord) {
      if (!wordLetters) {
        wordBegin = clusterBegin;
      }

      std::memcpy(wordBytes.data() + wordByteCount, cluster.data(), cluster.size());
      wordByteCount += cluster.size();
      ++wordLetters;
    }

    unitBytes += measured->bytes().size();
    unitCells += cells;
    units.pushBack({std::move(*measured), clusterBegin, clusterEnd, clusterAttributes, space});
    lineEnd = clusterEnd;
    touched = true;

    if (format.wrap == MixedParagraphWrap::PREFORMATTED) {
      tabColumn = static_cast<std::uint32_t>((static_cast<std::uint64_t>(tabColumn) + cells) % format.tabColumns);
    }

    clearCluster();
  }

  void flushCluster() {
    if (cluster.empty()) {
      return;
    }

    if (!measured) {
      spend(addSize(multiplySize(cluster.size(), 2), clusterScalars));

      auto text =
        GraphemeText::from(cluster, frame->intent.width,
                           {multiplySize(config.maxClusterBytes, 6), multiplySize(config.maxClusterBytes, 6),
                            multiplySize(config.maxClusterBytes, 6), multiplySize(config.maxClusterBytes, 12)});

      if (!text) {
        fail(SourceError::INVALID_REPLY);
      }

      if ((text->graphemes().size() == 1 && text->graphemes().front().display == TextDisplay::UNSUPPORTED) ||
          text->measure() > paragraphWidth()) {
        text = GraphemeText::from("?", frame->intent.width);
      }

      measured = std::move(*text);
    }

    if (formatted()) {
      flushParagraphCluster();
      return;
    }

    const auto cells = measured->measure();

    if (column && cells > paragraphWidth() - column) {
      emitLine(clusterBegin);

      if (ready) {
        return;
      }
    }

    if (locating && !exactSeek) {
      if (const auto *mark = std::get_if<MixedTextPosition>(&seek->position);
          mark && mark->block == *block && mark->byteOffset >= clusterBegin && mark->byteOffset < clusterEnd) {
        if (mark->byteOffset != clusterBegin) {
          fail(SourceError::INVALID_CURSOR);
        }

        locate(row);
        return;
      }
    }

    spend(addSize(measured->bytes().size(), 1));

    if (!touched) {
      lineBegin = clusterBegin;
    }

    if (recording()) {
      if (measured->bytes().size() > config.maxFrameBytes - line.size()) {
        fail(SourceError::PAGE_TOO_LARGE);
      }

      line.append(measured->bytes());

      const auto count = measured->graphemes().size();

      if (!runs.empty() && runs.back().style == clusterAttributes.style && runs.back().link == clusterAttributes.link) {
        runs.back().count += count;
      } else {
        runs.push_back({column, graphemes, count, clusterAttributes.style, clusterAttributes.link});
      }

      graphemes += count;
    }

    column += cells;
    lineEnd = clusterEnd;
    touched = true;
    clearCluster();
  }

  void consumeTab() {
    flushCluster();

    if (ready || replay || !cluster.empty()) {
      return;
    }

    if (!tabActive) {
      spend(1);
      tabRemaining = format.tabColumns - tabColumn;
      tabActive = true;
    }

    if (unitCells == paragraphWidth()) {
      emitParagraphRow(scalarOffset + scalarSize, false, true);

      if (ready || replay) {
        return;
      }
    }

    spend(3);

    auto space = GraphemeText::from(" ", frame->intent.width);

    if (unitBytes == config.maxFrameBytes || units.size() == static_cast<std::size_t>(frame->intent.viewport.width)) {
      fail(SourceError::PAGE_TOO_LARGE);
    }

    if (units.empty()) {
      lineBegin = std::min(lineBegin, scalarOffset);
    }

    units.pushBack({std::move(*space), scalarOffset, scalarOffset + scalarSize, scalarAttributes, true});
    ++unitBytes;
    ++unitCells;
    lineEnd = scalarOffset + scalarSize;
    touched = true;
    tabColumn = (tabColumn + 1) % format.tabColumns;

    if (!--tabRemaining) {
      tabActive = false;
      decoded = boundaryKnown = false;
      scalarSize = scalarExpected = 0;
      havePrevious = false;
      graphemeState = 0;
    }
  }

  void consumeScalar() {
    if (pendingCR) {
      const bool pair = scalar == U'\n';

      if (!crValidated) {
        spend(1);

        if (pair) {
          if (format.spanPolicy == MixedSpanPolicy::STRICT_BOUNDARIES &&
              (scalarBoundary || scalarAttributes != crAttributes)) {
            fail(SourceError::INVALID_REPLY);
          }

          if (locating && !exactSeek) {
            if (const auto *mark = std::get_if<MixedTextPosition>(&seek->position);
                mark && mark->block == *block && mark->byteOffset == scalarOffset) {
              fail(SourceError::INVALID_CURSOR);
            }
          }
        }

        // Keep this phase across a yield: a full-quantum line must not repay validation forever.
        crValidated = true;
      }

      const auto end = pair ? scalarOffset + scalarSize : crOffset + 1;

      // Defer CR publication until the following scalar proves whether CRLF is one grapheme.
      emitLine(end);

      if (formatted() && !units.empty()) {
        return;
      }

      pendingCR = false;
      crValidated = false;

      if (pair) {
        decoded = boundaryKnown = false;
        scalarSize = scalarExpected = 0;
      }

      tabColumn = 0;
      softContinuation = false;

      return;
    }

    if (scalar == U'\r' || scalar == U'\n') {
      flushCluster();

      if (ready || replay || !cluster.empty()) {
        return;
      }

      if (locating && !exactSeek) {
        if (const auto *mark = std::get_if<MixedTextPosition>(&seek->position);
            mark && mark->block == *block && mark->byteOffset >= scalarOffset &&
            mark->byteOffset < scalarOffset + scalarSize) {
          if (mark->byteOffset != scalarOffset) {
            fail(SourceError::INVALID_CURSOR);
          }

          locate(row);
          return;
        }
      }

      if (scalar == U'\r') {
        spend(1);
        pendingCR = true;
        crValidated = false;
        crOffset = scalarOffset;
        crAttributes = scalarAttributes;
      } else {
        emitLine(scalarOffset + scalarSize);

        if (formatted() && !units.empty()) {
          return;
        }

        tabColumn = 0;
        softContinuation = false;
      }

      havePrevious = false;
      graphemeState = 0;
      decoded = boundaryKnown = false;
      scalarSize = scalarExpected = 0;

      return;
    }

    if (scalar == U'\t' && format.wrap == MixedParagraphWrap::PREFORMATTED) {
      consumeTab();
      return;
    }

    if (!boundaryKnown) {
      spend(1);
      followingGraphemeState = graphemeState;
      scalarBreak = havePrevious && utf8proc_grapheme_break_stateful(previous, static_cast<std::int32_t>(scalar),
                                                                     &followingGraphemeState);
      boundaryKnown = true;

      if (format.spanPolicy == MixedSpanPolicy::STRICT_BOUNDARIES && !scalarBreak && !cluster.empty() &&
          (scalarBoundary || scalarAttributes != clusterAttributes)) {
        fail(SourceError::INVALID_REPLY);
      }
    }

    if (scalarBreak && !cluster.empty()) {
      flushCluster();

      if (ready || replay || !cluster.empty()) {
        return;
      }
    }

    std::array<char, 6> escaped{};
    std::string_view bytes(scalarBytes.data(), scalarSize);

    if (scalar < 0x20 || (scalar >= 0x7f && scalar <= 0x9f)) {
      constexpr std::string_view DIGITS = "0123456789ABCDEF";

      escaped = {'\\',
                 'u',
                 '0',
                 '0',
                 DIGITS[(static_cast<unsigned>(scalar) >> 4) & 15],
                 DIGITS[static_cast<unsigned>(scalar) & 15]};
      bytes = std::string_view(escaped.data(), escaped.size());
    }

    if (bytes.size() > multiplySize(config.maxClusterBytes, 6) - cluster.size() ||
        scalarSize > config.maxClusterBytes || clusterScalars >= config.maxClusterBytes) {
      fail(SourceError::ROW_TOO_LARGE);
    }

    // The logical cluster limit counts original bytes, not escaped terminal-safe expansion.
    if (scalarOffset + scalarSize - (cluster.empty() ? scalarOffset : clusterBegin) > config.maxClusterBytes) {
      fail(SourceError::ROW_TOO_LARGE);
    }

    spend(addSize(bytes.size(), 1));

    if (cluster.empty()) {
      clusterBegin = scalarOffset;
      clusterAttributes = scalarAttributes;
    }

    cluster.append(bytes);
    clusterEnd = scalarOffset + scalarSize;
    ++clusterScalars;
    havePrevious = true;
    previous = static_cast<std::int32_t>(scalar);
    graphemeState = followingGraphemeState;
    decoded = boundaryKnown = false;
    scalarSize = scalarExpected = 0;
  }

  Attributes attributes(const MixedTextFragment &text, bool &boundary) {
    while (span < text.spans.size() && text.spans[span].end <= byte) {
      spend(1);
      ++span;
    }

    boundary = false;

    if (span && text.spans[span - 1].end == byte && byte != 0) {
      boundary = true;
    }

    if (span < text.spans.size() && text.spans[span].begin <= byte) {
      const auto &value = text.spans[span];

      boundary = boundary || (value.begin == byte && byte != 0);

      return {value.style, value.link};
    }

    return {text.style, {}};
  }

  void readByte(const MixedTextFragment &text) {
    bool endpoint{};
    const auto selected = attributes(text, endpoint);

    spend(1);

    const auto raw = static_cast<unsigned char>(text.bytes[byte]);

    if (!scalarSize) {
      scalarExpected = raw < 0x80                   ? 1
                       : raw >= 0xc2 && raw <= 0xdf ? 2
                       : raw >= 0xe0 && raw <= 0xef ? 3
                       : raw >= 0xf0 && raw <= 0xf4 ? 4
                                                    : 0;

      if (!scalarExpected) {
        fail(SourceError::INVALID_REPLY);
      }

      scalarOffset = text.offset + byte;
      scalarAttributes = selected;
      scalarBoundary = endpoint;
    } else if (raw < 0x80 || raw > 0xbf || selected != scalarAttributes || endpoint) {
      fail(SourceError::INVALID_REPLY);
    }

    scalarBytes[scalarSize++] = static_cast<char>(raw);
    ++byte;
    ++nextByte;

    if (scalarSize == scalarExpected) {
      utf8proc_int32_t value{};
      const auto count = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t *>(scalarBytes.data()),
                                          static_cast<utf8proc_ssize_t>(scalarSize), &value);

      if (count != static_cast<utf8proc_ssize_t>(scalarSize)) {
        fail(SourceError::INVALID_REPLY);
      }

      scalar = static_cast<char32_t>(value);
      decoded = true;
      boundaryKnown = false;
    }
  }

  void finishBlock() {
    if (contentFinished) {
      if (cellMode) {
        cellDone = true;
        return;
      }

      if (afterRows) {
        spacingRow(nextByte);
        --afterRows;
        return;
      }

      block.reset();
      nextByte = 0;
      blockHadRows = pendingCR = crValidated = false;
      havePrevious = false;
      graphemeState = 0;
      return;
    }

    if (scalarSize) {
      fail(SourceError::INVALID_REPLY);
    }

    if (pendingCR) {
      emitLine(crOffset + 1);

      if (formatted() && !units.empty()) {
        return;
      }

      pendingCR = false;
      crValidated = false;

      if (ready) {
        return;
      }
    }

    flushCluster();

    if (ready || replay) {
      return;
    }

    if (formatted()) {
      if (locating && !exactSeek && format.wrap == MixedParagraphWrap::WORD && units.empty() && !touched &&
          blockHadRows) {
        if (const auto *mark = std::get_if<MixedTextPosition>(&seek->position);
            mark && mark->block == *block && mark->byteOffset == nextByte) {
          locate(row ? row - 1 : 0);
          return;
        }
      }

      if (!units.empty() || !blockHadRows || format.wrap == MixedParagraphWrap::PREFORMATTED || touched) {
        emitParagraphRow(nextByte, true, false, true);

        if (replay || !units.empty()) {
          return;
        }
      }

      contentFinished = true;
      return;
    }

    if (locating && !exactSeek) {
      if (const auto *mark = std::get_if<MixedTextPosition>(&seek->position);
          mark && mark->block == *block && mark->byteOffset == nextByte) {
        locate(!touched && blockHadRows && row ? row - 1 : row);
        return;
      }
    }

    if (touched || !blockHadRows) {
      emitLine(nextByte);

      if (ready) {
        return;
      }
    }

    contentFinished = true;
  }

  void startImage(const MixedImageFragment &value) {
    if (block) {
      fail(SourceError::INVALID_REPLY);
    }

    const MixedAnchor start{frame->intent.request.resource, frame->intent.request.revision.dataRevision,
                            MixedImagePosition{value.block, 0}};

    if (!enterBlock(start)) {
      return;
    }

    const auto metrics = frame->intent.geometry.units_per_cell;
    const auto extent = value.image.extent();

    if (metrics.width <= 0 || metrics.height <= 0 || !frame->intent.geometry.revision ||
        value.image.id().domain != frame->intent.geometry.resource_domain || extent.width <= 0 || extent.height <= 0 ||
        (frame->intent.geometry.provenance != RasterGeometryProvenance::NEGOTIATED &&
         frame->intent.geometry.provenance != RasterGeometryProvenance::EXPLICIT_OVERRIDE)) {
      fail(SourceError::UNSUPPORTED);
    }

    const auto viewportWidth =
      static_cast<std::uint64_t>(frame->intent.viewport.width) * static_cast<std::uint64_t>(metrics.width);

    // Canvas also represents the focus gutter and the content clip in signed graphics coordinates.
    if (viewportWidth + static_cast<std::uint64_t>(metrics.width) >
        static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
      fail(SourceError::PAGE_TOO_LARGE);
    }

    auto width = viewportWidth;

    if (config.imageMaxWidth) {
      width = std::min(width, static_cast<std::uint64_t>(config.imageMaxWidth));
    }

    if (!config.imageUpscale) {
      width = std::min(width, static_cast<std::uint64_t>(extent.width));
    }

    const auto left = config.imageCentered ? (viewportWidth - width) / 2 : 0;

    const auto height =
      (width * static_cast<std::uint64_t>(extent.height) + static_cast<std::uint64_t>(extent.width) - 1) /
      static_cast<std::uint64_t>(extent.width);

    if (!height || height > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
      fail(SourceError::PAGE_TOO_LARGE);
    }

    const auto rows =
      (height + static_cast<std::uint64_t>(metrics.height) - 1) / static_cast<std::uint64_t>(metrics.height);

    image = MixedProjectionImageRow{value.block,
                                    value.image,
                                    value.transparent_color,
                                    {static_cast<std::int32_t>(width), static_cast<std::int32_t>(height)},
                                    0,
                                    rows,
                                    static_cast<std::int32_t>(left)};
  }

  void imageRow() {
    if (locating && !exactSeek) {
      if (const auto *mark = std::get_if<MixedImagePosition>(&seek->position); mark && mark->block == image->block) {
        spend(1);

        const auto within =
          std::min(image->totalRows - 1, image->totalRows * mark->fraction / MixedImagePosition::IMAGE_END);

        locate(addPosition(row, within));
        return;
      }
    }

    const bool keep = recording();
    prepareRowOrigin();
    auto cost = std::size_t{1};

    if (keep && tailMode) {
      cost = addSize(cost, frame->rows.size());
    }

    spend(cost);

    if (keep) {
      append(*image);
    }

    ++image->rowWithinImage;
    advanceRow();

    if (image->rowWithinImage == image->totalRows) {
      image.reset();
      ++fragment;
      fragmentStarted = false;
    }
  }

  void observeCursor(SourceCursor cursor) {
    if (!haveCycleCheckpoint) {
      cycleCheckpoint = cursor;
      haveCycleCheckpoint = true;
      cyclePower = 1;
      cycleDistance = 0;

      return;
    }

    if (cursor == cycleCheckpoint) {
      fail(SourceError::CURSOR_CYCLE);
    }

    ++cycleDistance;

    if (cycleDistance == cyclePower) {
      cycleCheckpoint = cursor;
      cycleDistance = 0;

      if (cyclePower > std::numeric_limits<std::uint64_t>::max() / 2) {
        fail(SourceError::POSITION_EXHAUSTED);
      }

      cyclePower *= 2;
    }
  }

  void endPage() {
    const auto next = page.continuation();

    if (next.edge == SourceEdge::MORE) {
      spend(1);
      observeCursor(next.next);
      read.start = {};
      read.start.kind = SourceAnchorKind::CURSOR;
      read.start.cursor = next.next;
      read.reveal.reset();
      page = {};
      fragment = byte = span = 0;
      fragmentStarted = false;

      return;
    }

    if (block || scalarSize || !cluster.empty()) {
      if (next.edge == SourceEdge::TEMPORARY_TAIL) {
        fail(SourceError::WOULD_BLOCK);
      }

      fail(SourceError::INVALID_REPLY);
    }

    if (locating) {
      fail(next.edge == SourceEdge::TEMPORARY_TAIL ? SourceError::WOULD_BLOCK : SourceError::ROW_NOT_FOUND);
    }

    if (measuring) {
      fail(next.edge == SourceEdge::TEMPORARY_TAIL ? SourceError::WOULD_BLOCK : SourceError::INVALID_REPLY);
    }

    if (scoped && next.edge == SourceEdge::FINAL_END && expectedLast && currentBlockStart != expectedLast) {
      fail(SourceError::INVALID_REPLY);
    }

    const auto height = static_cast<std::uint64_t>(frame->intent.viewport.height);

    const bool columns = frame->intent.presentation.columnCount == 2;

    if (scoped && next.edge == SourceEdge::FINAL_END && row < height &&
        (tailMode || (!columns && frame->rows.size() < height)) && seedContext && seedContext->previousBlockStart) {
      neededRows = height - row;
      tailMode = true;
      prepend();

      return;
    }

    if (columns && !clamped && !tailMode && next.edge == SourceEdge::FINAL_END && row && frame->rows.empty()) {
      // Filling a previous frame does not itself prove EOF. A following request
      // can land exactly beyond the source; retain that nonempty base, then
      // publish the definitive end observation instead of an empty replacement.
      knownEndRow = row;
      targetRow = relativeBaseRow.value_or(((row - 1) / height) * height);
      clamped = true;
      replay = true;

      return;
    }

    // The one-column viewport retains its existing last-full-window policy.
    if (!columns && !clamped && !tailMode && next.edge == SourceEdge::FINAL_END && row && frame->rows.size() < height &&
        targetRow > (row > height ? row - height : 0)) {
      targetRow = row > height ? row - height : 0;
      clamped = true;
      replay = true;

      return;
    }

    finish(next.edge == SourceEdge::FINAL_END);
  }

  void load(std::stop_token stop) {
    spend(readWork);

    auto loaded = source->load(read, stop);

    if (!loaded) {
      if ((scoped || bootstrapTail) && loaded.error() == SourceError::UNSUPPORTED) {
        fallback();

        return;
      }

      fail(loaded.error());
    }

    page = std::move(*loaded);
    fragment = byte = span = 0;
    fragmentStarted = false;

    if (!pageRead) {
      pageRead = true;

      if (bootstrapTail) {
        bootstrapTail = false;

        if (page.fragments().empty()) {
          if (page.continuation().edge != SourceEdge::FINAL_END) {
            fail(SourceError::NO_PROGRESS);
          }

          finish(true);

          return;
        }

        chooseTail = scoped = true;
        global = false;
        restart(blockAnchor(page.fragments().front(), frame->intent.request.resource,
                            frame->intent.request.revision.dataRevision));

        return;
      }

      if (!scoped && frame->intent.request.reveal && read.reveal && page.blockContext()) {
        const auto resolved = page.revealedAnchor();

        if (!resolved || page.fragments().empty()) {
          fail(SourceError::INVALID_REPLY);
        }

        auto start = *resolved;

        std::visit(
          [](auto &position) {
            if constexpr (std::same_as<std::remove_cvref_t<decltype(position)>, MixedTextPosition>) {
              position.byteOffset = 0;
            } else {
              position.fraction = 0;
            }
          },
          start.position);

        seed = blockAnchor(page.fragments().front(), frame->intent.request.resource,
                           frame->intent.request.revision.dataRevision);

        if (*seed != start) {
          fail(SourceError::INVALID_REPLY);
        }

        // Keep the requested logical mark distinct from the block entry used for finite-EOF backfill.
        seek = *resolved;
        scoped = true;
        observePredecessor(*seed);
      }

      if (scoped) {
        seedContext = page.blockContext();

        if (!seedContext) {
          fallback();

          return;
        }

        if (!seed || page.fragments().empty() ||
            blockAnchor(page.fragments().front(), frame->intent.request.resource,
                        frame->intent.request.revision.dataRevision) != *seed ||
            (expectedLast && seedContext->lastBlockStart != *expectedLast)) {
          fail(SourceError::INVALID_REPLY);
        }

        expectedLast = seedContext->lastBlockStart;

        if (chooseTail) {
          chooseTail = false;
          observePredecessor(*expectedLast);
          restart(expectedLast);

          return;
        }
      }

      if (!exactSeek && !scoped) {
        if (const auto resolved = page.revealedAnchor()) {
          seek = resolved;
        }
      }
    }
  }

  void startTable(const MixedTextFragment &text) {
    spend(addSize(sizeof(MixedTableRow), 1));

    if (block || text.offset || !text.blockEnd || !text.bytes.empty() || !text.spans.empty()) {
      fail(SourceError::INVALID_REPLY);
    }

    block = text.block;
    nextByte = 0;
    blockHadRows = false;
    startParagraph(text.format, text.structure);

    const MixedAnchor origin{frame->intent.request.resource, frame->intent.request.revision.dataRevision,
                             MixedTextPosition{text.block, 0}};

    if (!enterBlock(origin)) {
      block.reset();
      return;
    }

    tableRow = *text.structure->table;
    tableStyle = paragraphStyle = text.style;
    tableCell = 0;
    tableHadRows = tableDivider = tableHint = false;
    tableFirstContentRow = tableLastContentRow = row;
    tableCells.clear();
    cellRows.clear();
    cellWidths.clear();

    const auto pageLimit = source->budget()->options().maxPages;

    if (pageLimit < 2) {
      fail(SourceError::PAGE_TOO_LARGE);
    }

    const auto count =
      std::min<std::size_t>({tableRow->cellCount, pageLimit - 1,
                             static_cast<std::size_t>(std::max<std::int32_t>(1, (paragraphWidth() + 2) / 6))});
    const auto width = paragraphWidth() - static_cast<std::int32_t>(count - 1) * 2;

    tableCells.resize(count);
    cellRows.resize(count);
    const auto minimum = std::min<std::int32_t>(4, width / static_cast<std::int32_t>(count));

    cellWidths.assign(count, minimum);

    auto spare = width - minimum * static_cast<std::int32_t>(count);

    while (spare) {
      bool advanced{};

      for (std::size_t index = 0; index < count && spare; ++index) {
        if (static_cast<std::uint64_t>(cellWidths[index]) < tableRow->cells[index].preferredCells) {
          ++cellWidths[index];
          --spare;
          advanced = true;
        }
      }

      if (!advanced) {
        for (std::size_t index = 0; index < count && spare; ++index) {
          ++cellWidths[index];
          --spare;
        }
      }
    }
  }

  void createCell(std::size_t index) {
    const auto &cell = tableRow->cells[index];

    if (cell.begin == cell.end) {
      return;
    }

    // Each private decoder has its own byte credit but is advanced serially under
    // this scanner's single work permit and quantum. No child frame escapes.
    const auto allowance = addSize(
      sizeof(State) + sizeof(MixedProjectionFrame) + METADATA_ALLOWANCE,
      addSize(multiplySize(config.maxClusterBytes, 32),
              addSize(multiplySize(config.maxFrameBytes, 8),
                      multiplySize(static_cast<std::size_t>(cellWidths[index]) + 1 + WordHyphenation::MAX_WORD_LETTERS,
                                   sizeof(MixedProjectionRun) * 2 + sizeof(MixedProjectionMap) * 2 +
                                     sizeof(std::optional<ParagraphUnit>) * 2 + sizeof(Grapheme) * 2))));
    auto reserved = source->budget()->reserve({allowance, 0, 0, 0});

    if (!reserved) {
      fail(reserved.error());
    }

    auto child = std::make_unique<State>();

    child->credit = std::move(*reserved);
    child->cellMode = true;
    child->cellBegin = cell.begin;
    child->cellEnd = cell.end;
    child->expectedCellBlock = *block;
    child->source = source;
    child->config = config;
    child->frame = std::make_shared<MixedProjectionFrame>();
    child->frame->intent = frame->intent;
    child->frame->intent.viewport = {cellWidths[index], 1};
    child->frame->intent.anchor.reset();
    child->frame->intent.origin.reset();
    child->frame->intent.request.reveal.reset();
    child->frame->config = config;
    child->read = read;
    child->read.start = {};
    child->read.start.kind = SourceAnchorKind::CURSOR;
    child->read.start.cursor = cell.start;
    child->read.reveal.reset();
    child->scanRequest = child->read;
    child->readLimits = readLimits;
    child->readLimits.maxFragments = 1;
    child->readLimits.maxTextBytes =
      std::min<std::size_t>(child->readLimits.maxTextBytes, static_cast<std::size_t>(cell.end - cell.begin));
    child->read.limits = child->readLimits;
    child->readWork = readWork;
    child->pageRead = true;
    child->cluster.reserve(multiplySize(config.maxClusterBytes, 6));
    child->line.reserve(config.maxFrameBytes);
    child->runs.reserve(static_cast<std::size_t>(cellWidths[index]));
    child->maps.reserve(static_cast<std::size_t>(cellWidths[index]) + 1);
    child->units.reserve(static_cast<std::size_t>(cellWidths[index]) + 1 + WordHyphenation::MAX_WORD_LETTERS);
    tableCells[index] = std::move(child);
  }

  void tableDecoration(std::string text) {
    prepareRowOrigin();
    spend(addSize(addSize(text.size() * 4, structure.quoteDepth * 8), 1));

    if (recording()) {
      std::string bytes;
      std::vector<MixedProjectionRun> paint;
      std::size_t count{};

      appendQuoteGutter(bytes, paint, count, tableStyle);

      auto content = GraphemeText::from(text, frame->intent.width);

      if (!content || content->measure() > paragraphWidth()) {
        fail(SourceError::INVALID_REPLY);
      }

      paint.push_back({paragraphLeft(), count, content->graphemes().size(), tableStyle});
      bytes.append(text);

      auto measured = GraphemeText::from(bytes, frame->intent.width);

      if (!measured) {
        fail(SourceError::INVALID_REPLY);
      }

      append(MixedProjectionTextRow{*block,
                                    tableRow->sourceBytes,
                                    tableRow->sourceBytes,
                                    std::move(*measured),
                                    std::move(paint),
                                    {},
                                    {},
                                    MixedTableWindow{*block, tableRow->firstColumn, tableRow->totalColumns,
                                                     static_cast<std::uint8_t>(tableCells.size())}});
    }

    advanceRow();
  }

  void stepTable(std::stop_token stop) {
    if (tableCell < tableCells.size()) {
      const auto index = tableCell;
      const auto &description = tableRow->cells[index];

      if (description.begin == description.end) {
        ++tableCell;
        return;
      }

      if (!tableCells[index]) {
        spend(sizeof(State));
        createCell(index);
        return;
      }

      auto &child = *tableCells[index];

      if (child.cellDone) {
        ++tableCell;
        return;
      }

      child.remaining = remaining;
      child.step(stop);
      remaining = child.remaining;

      if (child.ready) {
        if (child.frame->rows.size() != 1 || !std::holds_alternative<MixedProjectionTextRow>(child.frame->rows[0])) {
          fail(SourceError::INVALID_REPLY);
        }

        cellRows[index] = std::move(std::get<MixedProjectionTextRow>(child.frame->rows[0]));
        child.frame->rows.clear();
        child.frame->rowOrigins.clear();
        child.frame->firstAnchor.reset();
        child.payload = 0;
        child.ready = false;
        child.targetRow = child.row;
        ++tableCell;
      }

      return;
    }

    const bool any = std::any_of(cellRows.begin(), cellRows.end(), [](const auto &value) {
      return value.has_value();
    });

    if (any || !tableHadRows) {
      prepareRowOrigin();
      spend(addSize(1, multiplySize(static_cast<std::size_t>(frame->intent.viewport.width), 16)));

      if (!tableHadRows) {
        tableFirstContentRow = row;
      }

      if (locating && !exactSeek) {
        if (const auto *mark = std::get_if<MixedTextPosition>(&seek->position); mark && mark->block == *block) {
          if (mark->byteOffset > tableRow->sourceBytes) {
            fail(SourceError::INVALID_CURSOR);
          }

          // Row origin is meaningful in every visible window. For nonempty rows,
          // the final byte belongs to the final content line, never a divider.
          if (!mark->byteOffset) {
            locate(tableFirstContentRow);
            return;
          }

          if (mark->byteOffset < tableRow->sourceBytes) {
            bool represented{};

            for (std::size_t index = 0; index < cellRows.size(); ++index) {
              const auto &description = tableRow->cells[index];
              const auto after = index + 1 < tableRow->cellCount ? tableRow->cells[index + 1].begin : description.end;

              if (mark->byteOffset < description.begin ||
                  (after > description.end ? mark->byteOffset >= after : mark->byteOffset > after)) {
                continue;
              }

              represented = true;

              if (description.begin == description.end) {
                locate(tableFirstContentRow);
                return;
              }

              const auto &cell = cellRows[index];

              if (cell && ((mark->byteOffset < description.end && mark->byteOffset >= cell->begin &&
                            mark->byteOffset < cell->end) ||
                           (mark->byteOffset >= description.end && cell->end == description.end))) {
                locate(row);
                return;
              }

              break;
            }

            if (!represented) {
              fail(SourceError::UNSUPPORTED);
            }
          }
        }
      }

      if (recording()) {
        std::string bytes;
        std::vector<MixedProjectionRun> composedRuns;
        std::vector<MixedProjectionMap> composedMaps;
        std::int32_t x = paragraphLeft();
        std::size_t clusters{};
        const auto baseLeft = paragraphLeft() - quoteColumns - contentColumns - wrapGutter;
        const auto prefix = [&](std::string_view text, std::int32_t position) {
          auto measuredPrefix = GraphemeText::from(text, frame->intent.width);

          if (!measuredPrefix || measuredPrefix->measure() > paragraphLeft() - position) {
            fail(SourceError::INVALID_REPLY);
          }

          bytes.append(text);
          composedRuns.push_back({position, clusters, measuredPrefix->graphemes().size(), tableStyle, {}});
          clusters += measuredPrefix->graphemes().size();
        };

        appendQuoteGutter(bytes, composedRuns, clusters, tableStyle);

        if (!tableHadRows && structure.markerBytes &&
            static_cast<std::uint64_t>(structure.firstLineMarkerOffset) + structure.markerBytes <=
              static_cast<std::uint64_t>(quoteColumns + contentColumns)) {
          prefix(std::string_view(structure.firstLineMarker.data(), structure.markerBytes),
                 baseLeft + static_cast<std::int32_t>(structure.firstLineMarkerOffset));
        }

        if (!bytes.empty()) {
          auto prefixText = GraphemeText::from(bytes, frame->intent.width);

          if (!prefixText) {
            fail(SourceError::INVALID_REPLY);
          }

          auto prefixOwner = std::make_shared<const GraphemeText>(std::move(*prefixText));

          for (auto &run : composedRuns) {
            run.isolatedText = prefixOwner;
          }
        }

        auto first = tableRow->sourceBytes;
        std::uint64_t last{};

        for (std::size_t index = 0; index < cellRows.size(); ++index) {
          if (cellRows[index]) {
            const auto &cell = *cellRows[index];
            const auto byteOffset = bytes.size();
            const auto spare = cellWidths[index] - cell.text.measure();
            const auto alignment = tableRow->cells[index].alignment;
            const auto inset = alignment == MixedParagraphAlignment::RIGHT    ? spare
                               : alignment == MixedParagraphAlignment::CENTER ? spare / 2
                                                                              : 0;

            if (cell.text.bytes().size() > config.maxFrameBytes - bytes.size()) {
              fail(SourceError::PAGE_TOO_LARGE);
            }

            bytes.append(cell.text.bytes());

            // Cells are separate grapheme contexts. Their independently measured
            // owners preserve leading marks/RI sequences without synthetic controls.
            auto isolated = std::make_shared<const GraphemeText>(cell.text);

            for (auto run : cell.runs) {
              run.column += x + inset;
              run.isolatedText = isolated;
              composedRuns.push_back(std::move(run));
            }

            for (auto map : cell.sourceRuns) {
              map.renderedBegin += byteOffset;
              map.renderedEnd += byteOffset;
              composedMaps.push_back(map);
            }

            clusters += cell.text.graphemes().size();
            first = std::min(first, cell.begin);
            last = std::max(last, cell.end);
          }

          x += cellWidths[index] + 2;
        }

        auto measured = GraphemeText::from(bytes, frame->intent.width);

        if (!measured) {
          fail(SourceError::INVALID_REPLY);
        }

        append(MixedProjectionTextRow{*block, first, std::max(first, last), std::move(*measured),
                                      std::move(composedRuns), std::move(composedMaps), format.rowBackground,
                                      MixedTableWindow{*block, tableRow->firstColumn, tableRow->totalColumns,
                                                       static_cast<std::uint8_t>(tableCells.size())}});
      }

      for (auto &cell : cellRows) {
        cell.reset();
      }

      tableHadRows = true;
      tableLastContentRow = row;
      tableCell = 0;
      advanceRow();
      return;
    }

    if (tableRow->header && !tableDivider) {
      tableDecoration(std::string(static_cast<std::size_t>(paragraphWidth()), '-'));
      tableDivider = true;
      return;
    }

    if (tableRow->header && !tableHint && (tableRow->firstColumn || tableCells.size() < tableRow->totalColumns)) {
      auto hint = "columns " + std::to_string(tableRow->firstColumn + 1) + "-" +
                  std::to_string(tableRow->firstColumn + tableCells.size()) + "/" +
                  std::to_string(tableRow->totalColumns);

      if (hint.size() > static_cast<std::size_t>(paragraphWidth())) {
        hint.resize(static_cast<std::size_t>(paragraphWidth()));
      }

      tableDecoration(std::move(hint));
      tableHint = true;
      return;
    }

    if (locating && !exactSeek) {
      if (const auto *mark = std::get_if<MixedTextPosition>(&seek->position); mark && mark->block == *block) {
        locate(tableRow->sourceBytes ? tableLastContentRow : tableFirstContentRow);
        return;
      }
    }

    if (afterRows) {
      spacingRow(tableRow->sourceBytes);
      --afterRows;
      return;
    }

    tableRow.reset();
    tableCells.clear();
    cellRows.clear();
    cellWidths.clear();
    block.reset();
    ++fragment;
    fragmentStarted = false;
  }

  void step(std::stop_token stop) {
    if (replay) {
      resetScan();
      return;
    }

    if (tableRow) {
      if (beforeRows) {
        spacingRow(0);
        --beforeRows;
        return;
      }

      stepTable(stop);
      return;
    }

    if (cellMode && !decoded && block && nextByte == cellEnd) {
      finishBlock();
      return;
    }

    if (block && beforeRows) {
      spacingRow(0);
      --beforeRows;
      return;
    }

    if (decoded) {
      consumeScalar();

      return;
    }

    if (image) {
      imageRow();

      return;
    }

    if (!page.valid()) {
      load(stop);

      return;
    }

    const auto values = page.fragments();

    if (fragment == values.size()) {
      endPage();

      return;
    }

    if (const auto *value = std::get_if<MixedImageFragment>(&values[fragment])) {
      if (cellMode) {
        fail(SourceError::INVALID_REPLY);
      }

      spend(1);
      startImage(*value);
      fragmentStarted = true;

      return;
    }

    const auto &text = std::get<MixedTextFragment>(values[fragment]);

    if (text.structure && text.structure->table) {
      if (cellMode) {
        fail(SourceError::INVALID_REPLY);
      }

      startTable(text);
      return;
    }

    if (!fragmentStarted) {
      spend(1);

      if (cellMode && (text.block != expectedCellBlock || text.structure)) {
        fail(SourceError::INVALID_REPLY);
      }

      if (!block) {
        if (text.offset != (cellMode ? cellBegin : 0)) {
          fail(SourceError::INVALID_CURSOR);
        }

        block = text.block;
        nextByte = lineBegin = lineEnd = cellMode ? cellBegin : 0;
        blockHadRows = false;
        auto cellFormat = text.format;

        if (cellMode) {
          cellFormat = {};
          cellFormat.wrap = MixedParagraphWrap::WORD;
          cellFormat.spanPolicy = text.format.spanPolicy;
        }

        startParagraph(cellFormat, cellMode ? nullptr : text.structure);
        paragraphStyle = text.style;

        const MixedAnchor start{frame->intent.request.resource, frame->intent.request.revision.dataRevision,
                                MixedTextPosition{text.block, 0}};

        if (!enterBlock(start)) {
          return;
        }
      } else if (*block != text.block || text.offset != nextByte ||
                 (cellMode ? format.spanPolicy != text.format.spanPolicy
                           : (format != text.format || hasStructure != bool(text.structure) ||
                              (hasStructure && structure != *text.structure)))) {
        fail(SourceError::INVALID_REPLY);
      }

      fragmentStarted = true;
      byte = span = 0;

      if (beforeRows) {
        return;
      }
    }

    if (byte != text.bytes.size()) {
      if (cellMode && nextByte >= cellEnd) {
        fail(SourceError::INVALID_REPLY);
      }

      readByte(text);

      return;
    }

    if (text.blockEnd) {
      if (cellMode && nextByte < cellEnd) {
        fail(SourceError::INVALID_REPLY);
      }

      finishBlock();

      if (ready || replay || block) {
        return;
      }
    }

    ++fragment;
    fragmentStarted = false;
  }
};

MixedProjectionWork::MixedProjectionWork(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {
}

MixedProjectionWork::~MixedProjectionWork() = default;

std::expected<std::shared_ptr<MixedProjectionWork>, SourceError>
MixedProjectionWork::create(std::shared_ptr<MixedDocumentSource> source, MixedProjectionIntent intent,
                            MixedProjectionConfig config) {
  try {
    if (!source || intent.viewport.width <= 0 || intent.viewport.height <= 0 || !config.maxFrameCells ||
        !config.maxFrameBytes || !config.maxClusterBytes || !config.workBytes || config.imageMaxWidth < 0 ||
        intent.request.resource != source->resource() || !intent.request.revision.dataRevision ||
        !intent.request.generation || (intent.anchor && intent.absoluteTopRow) ||
        (intent.request.reveal && intent.absoluteTopRow) ||
        (intent.rowDelta && !intent.anchor && !intent.request.reveal && !intent.origin) ||
        (intent.origin && (intent.absoluteTopRow || intent.request.reveal || intent.tail)) ||
        (intent.tail && (intent.anchor || intent.request.reveal || intent.absoluteTopRow || intent.rowDelta)) ||
        (intent.width.ambiguous != AmbiguousWidth::NARROW && intent.width.ambiguous != AmbiguousWidth::WIDE) ||
        (intent.width.emoji != EmojiWidth::ONE && intent.width.emoji != EmojiWidth::TWO)) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }

    if (!validPresentation(intent)) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }

    const auto &presentation = intent.presentation;
    const bool captured = presentation.viewport.width != 0 || presentation.viewport.height != 0;
    const auto cells =
      multiplySize(static_cast<std::size_t>(intent.viewport.width), static_cast<std::size_t>(intent.viewport.height));
    const auto physicalCells = captured ? multiplySize(static_cast<std::size_t>(presentation.viewport.width),
                                                       static_cast<std::size_t>(presentation.viewport.height))
                                        : cells;

    if (cells > config.maxFrameCells || physicalCells > config.maxFrameCells) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }

    // The scanner remains live while one source load owns its independent work credit.
    if (source->budget()->options().maxWork < 2) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }

    if (intent.anchor && !intent.request.reveal &&
        (intent.anchor->resource != source->resource() ||
         intent.anchor->revision != intent.request.revision.dataRevision)) {
      return std::unexpected(SourceError::REVISION_CHANGED);
    }

    if (intent.origin && (intent.origin->blockStart.resource != source->resource() ||
                          intent.origin->blockStart.revision != intent.request.revision.dataRevision)) {
      return std::unexpected(SourceError::REVISION_CHANGED);
    }

    if (!source->hasGlobalOrigin() &&
        (intent.absoluteTopRow || (intent.anchor && !intent.request.reveal && !intent.origin))) {
      return std::unexpected(SourceError::UNSUPPORTED);
    }

    if (intent.request.start.kind != SourceAnchorKind::ENTRY && !intent.request.reveal) {
      return std::unexpected(SourceError::UNSUPPORTED);
    }

    const auto height = static_cast<std::size_t>(intent.viewport.height);
    const auto frameBytes =
      addSize(METADATA_ALLOWANCE,
              addSize(multiplySize(config.maxFrameBytes, 2),
                      addSize(multiplySize(cells, sizeof(Grapheme) * 2 + sizeof(MixedProjectionRun) * 2 +
                                                    sizeof(MixedProjectionMap) * 2 + 16),
                              multiplySize(height, (sizeof(MixedProjectionRow) + sizeof(MixedProjectionOrigin)) * 2))));
    const auto workBytes =
      addSize(std::max(METADATA_ALLOWANCE, sizeof(State)),
              addSize(multiplySize(config.maxClusterBytes, 32),
                      addSize(multiplySize(config.maxFrameBytes, 6),
                              multiplySize(static_cast<std::size_t>(intent.viewport.width) + 1 +
                                             WordHyphenation::MAX_WORD_LETTERS,
                                           sizeof(MixedProjectionRun) * 2 + sizeof(MixedProjectionMap) * 2 +
                                             sizeof(std::optional<ParagraphUnit>) * 2 + sizeof(Grapheme) * 2))));
    auto credit = source->budget()->reserve({addSize(frameBytes, workBytes), 0, 1, 0});

    if (!credit) {
      return std::unexpected(credit.error());
    }

    auto frameCredit = credit->split({frameBytes, 0, 0, 0});

    if (!frameCredit) {
      return std::unexpected(frameCredit.error());
    }

    auto frame = std::make_shared<MixedProjectionFrame>();

    frame->credit = std::move(*frameCredit);
    frame->intent = intent;
    frame->config = config;
    frame->rows.reserve(height);
    frame->rowOrigins.reserve(height);

    auto state = std::make_unique<State>();

    state->credit = std::move(*credit);
    state->source = std::move(source);
    state->config = config;
    state->frame = std::move(frame);
    state->read = intent.request;
    state->scanRequest = intent.request;
    state->readLimits = mixedProjectionReadLimits(config);

    const auto restrict = [](std::size_t requested, std::size_t limit) {
      return requested ? std::min(requested, limit) : limit;
    };

    state->readLimits.maxTextBytes = restrict(intent.request.limits.maxTextBytes, state->readLimits.maxTextBytes);
    state->readLimits.maxFragments = restrict(intent.request.limits.maxFragments, state->readLimits.maxFragments);
    state->readLimits.maxSpans = restrict(intent.request.limits.maxSpans, state->readLimits.maxSpans);
    state->read.limits = state->readLimits;
    state->readWork =
      addSize(1, addSize(state->readLimits.maxTextBytes,
                         addSize(continuityWork(state->readLimits.maxFragments),
                                 addSize(multiplySize(state->readLimits.maxFragments, sizeof(MixedFragment)),
                                         multiplySize(state->readLimits.maxSpans, sizeof(MixedTextSpan))))));

    if (state->readWork > config.workBytes) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }

    state->creator = std::this_thread::get_id();
    state->seek = intent.request.reveal ? intent.request.reveal : intent.anchor;
    state->locating = state->seek.has_value();
    state->global = state->source->hasGlobalOrigin() && !intent.request.reveal;
    state->tailMode = intent.tail;
    // Aligned End needs a proven global row phase. Sources without that proof
    // keep the existing bounded predecessor-context tail path.
    state->bootstrapTail = intent.tail && !(intent.presentation.columnCount == 2 && state->global);

    if (intent.origin) {
      state->scoped = state->exactSeek = state->locating = true;
      state->global = false;
      state->seed = intent.origin->blockStart;
      state->scanRequest.reveal = state->seed;
      state->read.reveal = state->seed;
      state->observePredecessor(*state->seed);
    }
    state->targetRow = intent.absoluteTopRow.value_or(0);
    state->cluster.reserve(multiplySize(config.maxClusterBytes, 6));
    state->line.reserve(config.maxFrameBytes);
    state->runs.reserve(static_cast<std::size_t>(intent.viewport.width));
    state->units.reserve(static_cast<std::size_t>(intent.viewport.width) + 1 + WordHyphenation::MAX_WORD_LETTERS);
    state->maps.reserve(static_cast<std::size_t>(intent.viewport.width) + 1);

    return std::shared_ptr<MixedProjectionWork>(new MixedProjectionWork(std::move(state)));
  } catch (const ProjectionFailure &failure) {
    return std::unexpected(failure.error);
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  } catch (...) {
    return std::unexpected(SourceError::CALLBACK_FAILED);
  }
}

std::expected<MixedProjectionStep, SourceError> MixedProjectionWork::advance(std::stop_token stop) {
  if (std::this_thread::get_id() == state_->creator) {
    return std::unexpected(SourceError::WRONG_THREAD);
  }

  if (state_->error) {
    return std::unexpected(*state_->error);
  }

  if (stop.stop_requested()) {
    state_->error = SourceError::CANCELLED;
    return std::unexpected(SourceError::CANCELLED);
  }

  if (state_->ready) {
    return MixedProjectionStep{MixedProjectionState::READY, state_->frame};
  }

  state_->remaining = state_->config.workBytes;

  try {
    while (!state_->ready) {
      if (stop.stop_requested()) {
        state_->error = SourceError::CANCELLED;
        return std::unexpected(SourceError::CANCELLED);
      }

      state_->step(stop);
    }

    return MixedProjectionStep{MixedProjectionState::READY, state_->frame};
  } catch (const QuantumComplete &) {
    return MixedProjectionStep{};
  } catch (const ProjectionFailure &failure) {
    state_->error = failure.error;
  } catch (const std::bad_alloc &) {
    state_->error = SourceError::NO_MEMORY;
  } catch (...) {
    state_->error = SourceError::CALLBACK_FAILED;
  }

  return std::unexpected(*state_->error);
}
} // namespace portals::detail
