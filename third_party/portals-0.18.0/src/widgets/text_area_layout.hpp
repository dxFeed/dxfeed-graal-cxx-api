// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/model_position.hpp>
#include <portals/text.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <span>
#include <vector>

namespace portals::detail {

enum class TextAreaLayoutError {
  INVALID_ARGUMENT,
  NOT_BOUNDARY,
  LIMIT_EXCEEDED,
  NO_MEMORY
};

/** Immutable index bounds, independent of the model's admitted text/history bounds. */
struct TextAreaLayoutOptions {
  std::size_t tabWidth{4};
  std::size_t maxLines{65536};
  std::size_t maxGraphemes{1024 * 1024};
  std::size_t maxLineCells{static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())};
};

/** Source offsets exclude the separator; breakEnd includes its original UTF-8 bytes. */
struct TextAreaLine {
  std::size_t begin{};
  std::size_t end{};
  std::size_t breakEnd{};
  std::size_t firstGrapheme{};
  std::size_t graphemeCount{};
  std::size_t cells{};
};

struct TextAreaLocation {
  std::size_t row{};
  std::size_t column{};

  bool operator==(const TextAreaLocation &) const = default;
};

/** Projection admission, not a process memory cap. */
struct TextAreaProjectionLimits {
  std::size_t maxBytes{64 * 1024};
  std::size_t maxCells{16384};
};

/** One source EGC projected to one or more safe presentation EGCs. */
struct TextAreaProjectedSpan {
  std::size_t sourceBegin{};
  std::size_t sourceEnd{};
  std::size_t column{}; ///< Local column after horizontal clipping.
  std::size_t firstGrapheme{};
  std::size_t graphemeCount{};
  std::size_t cells{};
};

/** Owns all text and mappings used by a frame; no live-document borrow survives. */
struct TextAreaRowProjection {
  TextAreaRowProjection(GraphemeText &&text, std::vector<TextAreaProjectedSpan> &&spans);
  TextAreaRowProjection(const TextAreaRowProjection &) = default;
  TextAreaRowProjection(TextAreaRowProjection &&other);
  TextAreaRowProjection &operator=(const TextAreaRowProjection &other);
  TextAreaRowProjection &operator=(TextAreaRowProjection &&other) noexcept;

  // Allocate Debug vector bookkeeping before moving the validated text.
  std::vector<TextAreaProjectedSpan> spans;
  GraphemeText text;
};

/**
 * Immutable finite multiline index. Construction and projection are preparation,
 * never paint work. The snapshot is owning and must remain immutable. Each source
 * EGC has one indexed row/column; CRLF and other separators remain source-only.
 * No provider, widget, callback, terminal command or mutable model is retained.
 */
class TextAreaLayout {
public:
  TextAreaLayout(const TextAreaLayout &) = default;
  TextAreaLayout(TextAreaLayout &&other);
  TextAreaLayout &operator=(const TextAreaLayout &other);
  TextAreaLayout &operator=(TextAreaLayout &&other) noexcept;

  /** Source is already validated/segmented. A failed build never changes it. */
  static std::expected<TextAreaLayout, TextAreaLayoutError> create(std::shared_ptr<const GraphemeText> source,
                                                                   TextAreaLayoutOptions options = {});

  /** Borrow immutable source only while this layout survives. */
  const GraphemeText &text() const noexcept;
  std::span<const TextAreaLine> rows() const noexcept;
  std::size_t rowCount() const noexcept;

  /** Locate a source EGC boundary, including the document end. */
  std::expected<TextAreaLocation, TextAreaLayoutError> locate(std::size_t byteOffset) const noexcept;
  std::expected<std::size_t, TextAreaLayoutError> lineStart(std::size_t byteOffset) const noexcept;
  std::expected<std::size_t, TextAreaLayoutError> lineEnd(std::size_t byteOffset) const noexcept;

  /** Interior tab/wide hits snap to the explicitly selected EGC edge. */
  std::expected<std::size_t, TextAreaLayoutError>
  hitTest(std::size_t row, std::size_t column, PositionAffinity affinity = PositionAffinity::BACKWARD) const noexcept;

  /** Clamp rows to the document, while the caller retains its preferred column. */
  std::expected<std::size_t, TextAreaLayoutError>
  moveVertical(std::size_t byteOffset, std::ptrdiff_t rows, std::size_t preferredColumn,
               PositionAffinity affinity = PositionAffinity::BACKWARD) const noexcept;

  /**
   * Prepare one safe visible row. Tabs expand to spaces; unsupported source EGCs
   * become '?'. A clipped half of a wide glyph becomes spaces, never half a glyph.
   * A complete oversized projection is rejected, never silently truncated.
   */
  std::expected<TextAreaRowProjection, TextAreaLayoutError>
  projectRow(std::size_t row, std::size_t firstColumn, std::size_t width, TextAreaProjectionLimits limits = {}) const;

private:
  struct Cell {
    std::size_t sourceGrapheme{};
    std::size_t column{};
    std::size_t cells{};
  };

  explicit TextAreaLayout(std::shared_ptr<const GraphemeText> source);
  std::span<const Cell> cellsFor(const TextAreaLine &line) const noexcept;

  std::shared_ptr<const GraphemeText> source_;
  // Count construction keeps MSVC Debug bookkeeping allocation throwable.
  std::vector<TextAreaLine> lines_ = std::vector<TextAreaLine>(0);
  std::vector<Cell> cells_ = std::vector<Cell>(0);
};

} // namespace portals::detail
