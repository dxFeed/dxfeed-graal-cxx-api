// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "text_area_layout.hpp"

#include <algorithm>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

namespace portals::detail {
namespace {

bool lineSeparator(std::string_view bytes) noexcept {
  return bytes == "\n" || bytes == "\r" || bytes == "\r\n" || bytes == "\xe2\x80\xa8" || bytes == "\xe2\x80\xa9";
}

bool validAffinity(PositionAffinity affinity) noexcept {
  return affinity == PositionAffinity::BACKWARD || affinity == PositionAffinity::FORWARD;
}

struct ProjectionBuilder {
  explicit ProjectionBuilder(TextAreaProjectionLimits projectionLimits) : limits(projectionLimits) {
  }

  TextAreaProjectionLimits limits;
  std::string bytes = std::string(0, '\0');
  std::vector<TextAreaProjectedSpan> spans = std::vector<TextAreaProjectedSpan>(0);
  std::size_t graphemes{};
  std::size_t cells{};

  std::expected<void, TextAreaLayoutError> append(std::string_view source, TextAreaProjectedSpan span, bool spaces,
                                                  std::size_t count) {
    const auto byteCount = spaces ? count : source.size();

    if (byteCount > limits.maxBytes - bytes.size() || span.cells > limits.maxCells - cells) {
      return std::unexpected(TextAreaLayoutError::LIMIT_EXCEEDED);
    }

    span.firstGrapheme = graphemes;
    span.graphemeCount = spaces ? count : 1;

    if (spaces) {
      bytes.append(count, ' ');
    } else {
      bytes.append(source);
    }

    graphemes += span.graphemeCount;
    cells += span.cells;
    spans.push_back(span);

    return {};
  }
};

} // namespace

TextAreaRowProjection::TextAreaRowProjection(GraphemeText &&textValue, std::vector<TextAreaProjectedSpan> &&spanValues)
    : spans(0), text(std::move(textValue)) {
  spans.swap(spanValues);
}

TextAreaRowProjection::TextAreaRowProjection(TextAreaRowProjection &&other)
    : TextAreaRowProjection(std::move(other.text), std::move(other.spans)) {
}

TextAreaRowProjection &TextAreaRowProjection::operator=(const TextAreaRowProjection &other) {
  if (this != &other) {
    auto prepared = TextAreaRowProjection(other);

    *this = std::move(prepared);
  }

  return *this;
}

TextAreaRowProjection &TextAreaRowProjection::operator=(TextAreaRowProjection &&other) noexcept {
  if (this != &other) {
    text = std::move(other.text);
    spans.swap(other.spans);
    other.spans.clear();
  }

  return *this;
}

TextAreaLayout::TextAreaLayout(std::shared_ptr<const GraphemeText> source) : source_(std::move(source)) {
}

TextAreaLayout::TextAreaLayout(TextAreaLayout &&other) {
  // Count-constructed vectors above may throw before any source is changed.
  source_ = std::move(other.source_);
  lines_.swap(other.lines_);
  cells_.swap(other.cells_);
}

TextAreaLayout &TextAreaLayout::operator=(const TextAreaLayout &other) {
  if (this != &other) {
    auto prepared = TextAreaLayout(other);

    *this = std::move(prepared);
  }

  return *this;
}

TextAreaLayout &TextAreaLayout::operator=(TextAreaLayout &&other) noexcept {
  if (this != &other) {
    source_ = std::move(other.source_);
    lines_.swap(other.lines_);
    cells_.swap(other.cells_);
    other.lines_.clear();
    other.cells_.clear();
  }

  return *this;
}

std::expected<TextAreaLayout, TextAreaLayoutError> TextAreaLayout::create(std::shared_ptr<const GraphemeText> source,
                                                                          TextAreaLayoutOptions options) {
  const auto maxCoordinate = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());

  if (!source || !options.tabWidth || options.tabWidth > maxCoordinate || !options.maxLines ||
      options.maxLineCells > maxCoordinate) {
    return std::unexpected(TextAreaLayoutError::INVALID_ARGUMENT);
  }

  if (source->graphemes().size() > options.maxGraphemes) {
    return std::unexpected(TextAreaLayoutError::LIMIT_EXCEEDED);
  }

  try {
    TextAreaLayout layout(std::move(source));
    TextAreaLine line;

    for (const auto &grapheme : layout.source_->graphemes()) {
      const auto bytes = layout.source_->bytes().substr(grapheme.byte_begin, grapheme.byte_end - grapheme.byte_begin);

      if (lineSeparator(bytes)) {
        line.end = grapheme.byte_begin;
        line.breakEnd = grapheme.byte_end;
        line.graphemeCount = layout.cells_.size() - line.firstGrapheme;
        layout.lines_.push_back(line);

        // Every separator starts another real row, including a terminal one.
        if (layout.lines_.size() == options.maxLines) {
          return std::unexpected(TextAreaLayoutError::LIMIT_EXCEEDED);
        }

        line = {};
        line.begin = grapheme.byte_end;
        line.firstGrapheme = layout.cells_.size();

        continue;
      }

      const bool tab = bytes == "\t";
      const auto width = tab ? options.tabWidth - line.cells % options.tabWidth : grapheme.cells;

      if (width > options.maxLineCells - line.cells) {
        return std::unexpected(TextAreaLayoutError::LIMIT_EXCEEDED);
      }

      const auto sourceGrapheme = static_cast<std::size_t>(&grapheme - layout.source_->graphemes().data());

      // Source bounds and display disposition already belong to the immutable
      // snapshot. Retain only the additional multiline coordinates here.
      layout.cells_.push_back({sourceGrapheme, line.cells, width});
      line.cells += width;
    }

    line.end = layout.source_->bytes().size();
    line.breakEnd = line.end;
    line.graphemeCount = layout.cells_.size() - line.firstGrapheme;
    layout.lines_.push_back(line);

    return layout;
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextAreaLayoutError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextAreaLayoutError::NO_MEMORY);
  }
}

const GraphemeText &TextAreaLayout::text() const noexcept {
  return *source_;
}

std::span<const TextAreaLine> TextAreaLayout::rows() const noexcept {
  return lines_;
}

std::size_t TextAreaLayout::rowCount() const noexcept {
  return lines_.size();
}

std::span<const TextAreaLayout::Cell> TextAreaLayout::cellsFor(const TextAreaLine &line) const noexcept {
  return std::span(cells_).subspan(line.firstGrapheme, line.graphemeCount);
}

std::expected<TextAreaLocation, TextAreaLayoutError> TextAreaLayout::locate(std::size_t byteOffset) const noexcept {
  if (!source_->nextCursor(byteOffset)) {
    return std::unexpected(TextAreaLayoutError::NOT_BOUNDARY);
  }

  const auto next = std::ranges::upper_bound(lines_, byteOffset, {}, &TextAreaLine::begin);
  const auto row = static_cast<std::size_t>(std::distance(lines_.begin(), next) - 1);
  const auto &line = lines_[row];

  if (byteOffset >= line.end) {
    return TextAreaLocation{row, line.cells};
  }

  const auto cells = cellsFor(line);
  const auto found = std::ranges::lower_bound(cells, byteOffset, {}, [this](const Cell &cell) {
    return source_->graphemes()[cell.sourceGrapheme].byte_begin;
  });

  return TextAreaLocation{row, found->column};
}

std::expected<std::size_t, TextAreaLayoutError> TextAreaLayout::lineStart(std::size_t byteOffset) const noexcept {
  const auto location = locate(byteOffset);

  if (!location) {
    return std::unexpected(location.error());
  }

  return lines_[location->row].begin;
}

std::expected<std::size_t, TextAreaLayoutError> TextAreaLayout::lineEnd(std::size_t byteOffset) const noexcept {
  const auto location = locate(byteOffset);

  if (!location) {
    return std::unexpected(location.error());
  }

  return lines_[location->row].end;
}

std::expected<std::size_t, TextAreaLayoutError> TextAreaLayout::hitTest(std::size_t row, std::size_t column,
                                                                        PositionAffinity affinity) const noexcept {
  if (row >= lines_.size() || !validAffinity(affinity)) {
    return std::unexpected(TextAreaLayoutError::INVALID_ARGUMENT);
  }

  const auto &line = lines_[row];

  if (column >= line.cells) {
    return line.end;
  }

  const auto cells = cellsFor(line);
  const auto next = std::ranges::upper_bound(cells, column, {}, &Cell::column);
  const auto &cell = *std::prev(next);
  const auto &grapheme = source_->graphemes()[cell.sourceGrapheme];

  if (column == cell.column || affinity == PositionAffinity::BACKWARD) {
    return grapheme.byte_begin;
  }

  return grapheme.byte_end;
}

std::expected<std::size_t, TextAreaLayoutError> TextAreaLayout::moveVertical(std::size_t byteOffset,
                                                                             std::ptrdiff_t rows,
                                                                             std::size_t preferredColumn,
                                                                             PositionAffinity affinity) const noexcept {
  const auto location = locate(byteOffset);

  if (!location) {
    return std::unexpected(location.error());
  }

  auto row = location->row;

  if (rows < 0) {
    const auto distance = static_cast<std::size_t>(-(rows + 1)) + 1;

    row -= std::min(row, distance);
  } else {
    const auto available = lines_.size() - 1 - row;

    row += std::min(available, static_cast<std::size_t>(rows));
  }

  return hitTest(row, preferredColumn, affinity);
}

std::expected<TextAreaRowProjection, TextAreaLayoutError>
TextAreaLayout::projectRow(std::size_t row, std::size_t firstColumn, std::size_t width,
                           TextAreaProjectionLimits limits) const {
  if (row >= lines_.size()) {
    return std::unexpected(TextAreaLayoutError::INVALID_ARGUMENT);
  }

  if (width > limits.maxCells) {
    return std::unexpected(TextAreaLayoutError::LIMIT_EXCEEDED);
  }

  try {
    ProjectionBuilder result(limits);
    const auto &line = lines_[row];
    const auto visible = std::min(width, line.cells - std::min(firstColumn, line.cells));
    const auto lastColumn = firstColumn + visible;
    const auto cells = cellsFor(line);
    auto first = std::ranges::upper_bound(cells, firstColumn, {}, &Cell::column);

    if (first != cells.begin()) {
      --first;
    }

    for (auto cell = first; cell != cells.end() && cell->column < lastColumn; ++cell) {
      const auto cellEnd = cell->column + cell->cells;

      if (cellEnd <= firstColumn) {
        continue;
      }

      const auto left = std::max(firstColumn, cell->column);
      const auto right = std::min(lastColumn, cellEnd);
      const auto count = right - left;
      const bool clipped = left != cell->column || right != cellEnd;
      const auto &grapheme = source_->graphemes()[cell->sourceGrapheme];
      const auto sourceBytes = source_->bytes().substr(grapheme.byte_begin, grapheme.byte_end - grapheme.byte_begin);
      const bool spaces = sourceBytes == "\t" || clipped;
      const auto displayed = grapheme.display == TextDisplay::PRINTABLE ? sourceBytes : std::string_view("?");
      const auto appended = result.append(
        displayed, {grapheme.byte_begin, grapheme.byte_end, left - firstColumn, 0, 0, count}, spaces, count);

      if (!appended) {
        return std::unexpected(appended.error());
      }
    }

    TextLimits textLimits;

    textLimits.max_input_bytes = limits.maxBytes;
    textLimits.max_cluster_bytes = limits.maxBytes;
    textLimits.max_cells = limits.maxCells;
    textLimits.max_graphemes = limits.maxCells;

    auto projected = GraphemeText::from(result.bytes, source_->policy(), textLimits);

    if (!projected) {
      return std::unexpected(TextAreaLayoutError::LIMIT_EXCEEDED);
    }

    return TextAreaRowProjection{std::move(*projected), std::move(result.spans)};
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextAreaLayoutError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextAreaLayoutError::NO_MEMORY);
  }
}

} // namespace portals::detail
