// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/shadow_texture.hpp>

#include <initializer_list>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace portals {
struct ShadowTexture::Rows {
  std::vector<std::string> unicode = std::vector<std::string>(0);
  std::vector<std::string> ascii = std::vector<std::string>(0);
};

namespace {
ShadowTextureError textError(TextError error) noexcept {
  switch (error.kind) {
  case TextErrorKind::INPUT_LIMIT:
  case TextErrorKind::CLUSTER_LIMIT:
  case TextErrorKind::GRAPHEME_LIMIT:
  case TextErrorKind::CELL_LIMIT:
    return ShadowTextureError::LIMIT;
  default:
    return ShadowTextureError::INVALID_TEXT;
  }
}

struct TileData {
  TileData(GraphemeText &input, CellSize dimensions, std::vector<std::optional<std::size_t>> &indices)
      : text(std::move(input)), size(dimensions) {
    cells.swap(indices);
  }

  TileData(TileData &&other) : TileData(other.text, other.size, other.cells) {
  }

  TileData &operator=(TileData &&other) noexcept {
    if (this != &other) {
      text = std::move(other.text);
      size = other.size;
      cells.swap(other.cells);
    }

    return *this;
  }

  GraphemeText text;
  CellSize size;
  std::vector<std::optional<std::size_t>> cells = std::vector<std::optional<std::size_t>>(0);
};

/** @brief Check row bytes, including separators, before copying input.
 * @tparam Row Borrowed or owning string with size().
 * @param rows Immutable rows borrowed for this call.
 * @param limit Maximum combined bytes, including separators.
 * @return Exact byte count or a resource-limit failure. */
template <class Row>
std::expected<std::size_t, ShadowTextureError> rowByteSize(std::span<const Row> rows, std::size_t limit) {
  std::size_t bytes = rows.empty() ? 0 : rows.size() - 1;

  for (const auto &row : rows) {
    if (bytes > limit || row.size() > limit - bytes) {
      return std::unexpected(ShadowTextureError::LIMIT);
    }

    bytes += row.size();
  }

  return bytes;
}

std::expected<GraphemeText, ShadowTextureError> parseRow(std::string_view row, WidthPolicy policy, TextLimits limits,
                                                         bool ascii) {
  if (ascii) {
    for (const unsigned char byte : row) {
      if (byte < 0x20 || byte > 0x7e) {
        return std::unexpected(ShadowTextureError::INVALID_ASCII);
      }
    }
  }

  auto text = GraphemeText::from(row, policy, limits);

  if (!text) {
    return std::unexpected(textError(text.error()));
  }

  return std::move(*text);
}

struct RowIndices {
  std::size_t width{};
  std::size_t graphemeBase{};
  std::vector<std::optional<std::size_t>> cells = std::vector<std::optional<std::size_t>>(0);

  std::expected<void, ShadowTextureError> append(const GraphemeText &text, TextLimits limits) {
    const auto graphemes = text.graphemes();

    if (graphemes.empty()) {
      return std::unexpected(ShadowTextureError::EMPTY);
    }

    if (width == 0) {
      width = graphemes.size();
    } else if (graphemes.size() != width) {
      return std::unexpected(ShadowTextureError::NON_RECTANGULAR);
    }

    if (cells.size() > limits.max_cells || width > limits.max_cells - cells.size()) {
      return std::unexpected(ShadowTextureError::LIMIT);
    }

    for (std::size_t x = 0; x < graphemes.size(); ++x) {
      const auto &glyph = graphemes[x];

      if (glyph.cells != 1 || glyph.display != TextDisplay::PRINTABLE) {
        return std::unexpected(ShadowTextureError::INVALID_GLYPH);
      }

      const auto value = text.bytes().substr(glyph.byte_begin, glyph.byte_end - glyph.byte_begin);
      cells.push_back(value == " " ? std::nullopt : std::optional{graphemeBase + x});
    }

    graphemeBase += graphemes.size();

    return {};
  }
};

std::expected<TileData, ShadowTextureError> compileRows(std::span<const std::string> rows, WidthPolicy policy,
                                                        TextLimits limits, bool ascii) {
  if (rows.empty()) {
    return std::unexpected(ShadowTextureError::EMPTY);
  }

  const auto bytes = rowByteSize(rows, limits.max_input_bytes);

  if (!bytes) {
    return std::unexpected(bytes.error());
  }

  std::string joined(0, '\0');
  RowIndices indices;
  joined.reserve(*bytes);

  for (std::size_t y = 0; y < rows.size(); ++y) {
    auto text = parseRow(rows[y], policy, limits, ascii);

    if (!text) {
      return std::unexpected(text.error());
    }

    const auto appended = indices.append(*text, limits);

    if (!appended) {
      return std::unexpected(appended.error());
    }

    joined += rows[y];

    if (y + 1 < rows.size()) {
      joined += '\n';
      ++indices.graphemeBase;
    }
  }

  if (indices.width > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
      rows.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
    return std::unexpected(ShadowTextureError::LIMIT);
  }

  // Newlines keep row-boundary segmentation independent, including regional indicators.
  auto text = GraphemeText::from(joined, policy, limits);

  if (!text) {
    return std::unexpected(textError(text.error()));
  }

  return TileData{
    *text, {static_cast<std::int32_t>(indices.width), static_cast<std::int32_t>(rows.size())}, indices.cells};
}

std::expected<void, ShadowTextureError> makeAsciiRows(const TileData &logical, std::size_t rowCount,
                                                      std::size_t byteBudget, std::vector<std::string> &rows) {
  const auto generatedBytes = logical.cells.size() + rowCount - 1;

  if (generatedBytes > byteBudget) {
    return std::unexpected(ShadowTextureError::LIMIT);
  }

  rows.reserve(rowCount);

  for (std::size_t y = 0; y < rowCount; ++y) {
    std::string row(0, '\0');

    for (std::size_t x = 0; x < static_cast<std::size_t>(logical.size.width); ++x) {
      row += logical.cells[y * static_cast<std::size_t>(logical.size.width) + x] ? '#' : ' ';
    }

    rows.emplace_back(row);
  }

  return {};
}

std::expected<void, ShadowTextureError> validateFallback(const TileData &logical, std::span<const std::string> rows,
                                                         TextLimits limits) {
  const auto fallback = compileRows(rows, {}, limits, true);

  if (!fallback) {
    return std::unexpected(fallback.error());
  }

  if (fallback->size != logical.size) {
    return std::unexpected(ShadowTextureError::MASK_MISMATCH);
  }

  for (std::size_t index = 0; index < logical.cells.size(); ++index) {
    if (logical.cells[index].has_value() != fallback->cells[index].has_value()) {
      return std::unexpected(ShadowTextureError::MASK_MISMATCH);
    }
  }

  return {};
}

void fillRows(std::vector<std::string> &output, std::initializer_list<std::string_view> rows) {
  output.reserve(rows.size());

  for (const auto row : rows) {
    output.emplace_back(row);
  }
}

// Fill caller-owned storage: older MSVC may move conditional vector prvalues
// through a noexcept constructor that allocates Debug iterator bookkeeping.
void fillBuiltinRows(std::vector<std::string> &output, ShadowTexturePattern pattern, bool ascii) {
  using Rows = std::initializer_list<std::string_view>;

  switch (pattern) {
  case ShadowTexturePattern::LIGHT:
    fillRows(output, ascii ? Rows{"."} : Rows{"░"});

    return;
  case ShadowTexturePattern::MEDIUM:
    fillRows(output, ascii ? Rows{":"} : Rows{"▒"});

    return;
  case ShadowTexturePattern::DENSE:
    fillRows(output, ascii ? Rows{"#"} : Rows{"▓"});

    return;
  case ShadowTexturePattern::DOTS:
    fillRows(output, ascii ? Rows{":;", ";:"} : Rows{"⢕⡪", "⡪⢕"});

    return;
  case ShadowTexturePattern::CHECKERBOARD:
    fillRows(output, ascii ? Rows{"# ", " #"} : Rows{"▒ ", " ▒"});

    return;
  case ShadowTexturePattern::SLASH:
    fillRows(output, ascii ? Rows{"/"} : Rows{"╱"});

    return;
  case ShadowTexturePattern::BACKSLASH:
    fillRows(output, ascii ? Rows{"\\"} : Rows{"╲"});

    return;
  default:
    return;
  }
}

bool validSelection(GlyphSelection value) noexcept {
  return value.profile >= GlyphProfile::DEFAULT && value.profile <= GlyphProfile::NF_BACKSLASH &&
         value.fallback >= GlyphFallback::UNICODE_GLYPHS && value.fallback <= GlyphFallback::ASCII;
}
} // namespace

PreparedShadowTexture::PreparedShadowTexture(GraphemeText &text, CellSize size,
                                             std::vector<std::optional<std::size_t>> &cells)
    : text_(std::move(text)), size_(size), cells_(0) {
  cells_.swap(cells);
}

CellSize PreparedShadowTexture::size() const noexcept {
  return size_;
}

WidthPolicy PreparedShadowTexture::policy() const noexcept {
  return text_.policy();
}

std::size_t PreparedShadowTexture::byteSize() const noexcept {
  return text_.bytes().size();
}

const GraphemeText &PreparedShadowTexture::text() const noexcept {
  return text_;
}

std::optional<std::size_t> PreparedShadowTexture::graphemeIndex(std::size_t x, std::size_t y) const noexcept {
  if (x >= static_cast<std::size_t>(size_.width) || y >= static_cast<std::size_t>(size_.height)) {
    return std::nullopt;
  }

  return cells_[y * static_cast<std::size_t>(size_.width) + x];
}

bool PreparedShadowTexture::operator==(const PreparedShadowTexture &other) const noexcept {
  return size_ == other.size_ && text_ == other.text_ && cells_ == other.cells_;
}

ShadowTexture::ShadowTexture(ShadowTexturePattern pattern) noexcept : pattern_(pattern) {
}

ShadowTexture::ShadowTexture(ShadowTexture &&other) noexcept
    : pattern_(std::exchange(other.pattern_, ShadowTexturePattern::NONE)), rows_(std::move(other.rows_)) {
}

ShadowTexture &ShadowTexture::operator=(ShadowTexture &&other) noexcept {
  if (this != &other) {
    pattern_ = std::exchange(other.pattern_, ShadowTexturePattern::NONE);
    rows_ = std::move(other.rows_);
  }

  return *this;
}

ShadowTexture ShadowTexture::light() noexcept {
  return ShadowTexture{ShadowTexturePattern::LIGHT};
}

ShadowTexture ShadowTexture::medium() noexcept {
  return ShadowTexture{ShadowTexturePattern::MEDIUM};
}

ShadowTexture ShadowTexture::dense() noexcept {
  return ShadowTexture{ShadowTexturePattern::DENSE};
}

ShadowTexture ShadowTexture::dots() noexcept {
  return ShadowTexture{ShadowTexturePattern::DOTS};
}

ShadowTexture ShadowTexture::checkerboard() noexcept {
  return ShadowTexture{ShadowTexturePattern::CHECKERBOARD};
}

ShadowTexture ShadowTexture::slash() noexcept {
  return ShadowTexture{ShadowTexturePattern::SLASH};
}

ShadowTexture ShadowTexture::backslash() noexcept {
  return ShadowTexture{ShadowTexturePattern::BACKSLASH};
}

std::expected<ShadowTexture, ShadowTextureError> ShadowTexture::fromRows(std::span<const std::string_view> unicode,
                                                                         std::span<const std::string_view> ascii,
                                                                         TextLimits limits) {
  try {
    const auto bytes = rowByteSize(unicode, limits.max_input_bytes);

    if (!bytes) {
      return std::unexpected(bytes.error());
    }

    const auto asciiBytes = rowByteSize(ascii, limits.max_input_bytes);

    if (!asciiBytes) {
      return std::unexpected(asciiBytes.error());
    }

    if (*bytes > limits.max_input_bytes || *asciiBytes > limits.max_input_bytes - *bytes) {
      return std::unexpected(ShadowTextureError::LIMIT);
    }

    auto rows = std::make_shared<Rows>();
    rows->unicode.reserve(unicode.size());

    for (const auto row : unicode) {
      rows->unicode.emplace_back(row);
    }

    auto logical = compileRows(rows->unicode, {}, limits, false);

    if (!logical) {
      return std::unexpected(logical.error());
    }

    if (ascii.empty()) {
      auto generated = makeAsciiRows(*logical, unicode.size(), limits.max_input_bytes - *bytes, rows->ascii);

      if (!generated) {
        return std::unexpected(generated.error());
      }

    } else {
      rows->ascii.reserve(ascii.size());

      for (const auto row : ascii) {
        rows->ascii.emplace_back(row);
      }
    }

    const auto fallback = validateFallback(*logical, rows->ascii, limits);

    if (!fallback) {
      return std::unexpected(fallback.error());
    }

    ShadowTexture result{ShadowTexturePattern::CUSTOM};
    result.rows_ = std::move(rows);

    return result;
  } catch (const std::bad_alloc &) {
    return std::unexpected(ShadowTextureError::ALLOCATION_FAILURE);
  } catch (const std::length_error &) {
    return std::unexpected(ShadowTextureError::LIMIT);
  }
}

std::expected<std::shared_ptr<const PreparedShadowTexture>, ShadowTextureError>
ShadowTexture::prepare(WidthPolicy policy, GlyphSelection selection, TextLimits limits) const {
  if (!validSelection(selection)) {
    return std::unexpected(ShadowTextureError::INVALID_SELECTION);
  }

  if (empty()) {
    return std::unexpected(ShadowTextureError::EMPTY);
  }

  try {
    const bool ascii = selection.profile == GlyphProfile::ASCII;
    std::vector<std::string> unicodeBuiltins(0);

    if (!rows_) {
      fillBuiltinRows(unicodeBuiltins, pattern_, ascii);
    }

    const auto selected =
      rows_ ? (ascii ? std::span<const std::string>{rows_->ascii} : std::span<const std::string>{rows_->unicode})
            : std::span<const std::string>{unicodeBuiltins};
    auto tile = compileRows(selected, policy, limits, ascii);

    if (!tile && !ascii && tile.error() == ShadowTextureError::INVALID_GLYPH) {
      std::vector<std::string> asciiBuiltins(0);

      if (!rows_) {
        fillBuiltinRows(asciiBuiltins, pattern_, true);
      }

      const auto fallback =
        rows_ ? std::span<const std::string>{rows_->ascii} : std::span<const std::string>{asciiBuiltins};
      tile = compileRows(fallback, policy, limits, true);
    }

    if (!tile) {
      return std::unexpected(tile.error());
    }

    return std::shared_ptr<const PreparedShadowTexture>{new PreparedShadowTexture(tile->text, tile->size, tile->cells)};
  } catch (const std::bad_alloc &) {
    return std::unexpected(ShadowTextureError::ALLOCATION_FAILURE);
  } catch (const std::length_error &) {
    return std::unexpected(ShadowTextureError::LIMIT);
  }
}

bool ShadowTexture::empty() const noexcept {
  return pattern_ == ShadowTexturePattern::NONE;
}

ShadowTexturePattern ShadowTexture::builtin() const noexcept {
  return pattern_;
}

std::span<const std::string> ShadowTexture::unicodeRows() const noexcept {
  return rows_ ? std::span<const std::string>{rows_->unicode} : std::span<const std::string>{};
}

std::span<const std::string> ShadowTexture::asciiRows() const noexcept {
  return rows_ ? std::span<const std::string>{rows_->ascii} : std::span<const std::string>{};
}

bool ShadowTexture::operator==(const ShadowTexture &other) const noexcept {
  if (pattern_ != other.pattern_) {
    return false;
  }

  return rows_ == other.rows_ ||
         (rows_ && other.rows_ && rows_->unicode == other.rows_->unicode && rows_->ascii == other.rows_->ascii);
}
} // namespace portals
