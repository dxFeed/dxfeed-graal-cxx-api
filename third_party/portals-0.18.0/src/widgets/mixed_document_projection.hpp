// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/mixed_document.hpp>
#include <portals/raster_paint.hpp>
#include <portals/text.hpp>

#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace portals::detail {
struct MixedProjectionConfig {
  std::size_t maxFrameCells{16384};
  std::size_t maxFrameBytes{64 * 1024};
  std::size_t maxClusterBytes{4096};
  std::size_t workBytes{64 * 1024};
  std::int32_t imageMaxWidth{};
  bool imageUpscale{true};
  bool imageCentered{};
};

// Bound source copies and worst-case quadratic distinct-block validation before one synchronous load.
// Scanner work is charged separately; fixed source-page allocation remains a separate capacity bound.
MixedReadLimits mixedProjectionReadLimits(const MixedProjectionConfig &config) noexcept;

// Exact rendered row under the enclosing intent's source/revision/layout key; never a logical reveal.
struct MixedProjectionOrigin {
  MixedAnchor blockStart;
  std::uint64_t rowWithinBlock{};
  bool operator==(const MixedProjectionOrigin &) const = default;
};

// Physical column mapping captured with the immutable logical flow frame.
// A zero viewport is the legacy one-column projection-only form used by scanner clients.
struct MixedProjectionPresentation {
  CellSize viewport;
  std::uint8_t columnCount{1};
  std::int32_t columnGapCells{};
  bool operator==(const MixedProjectionPresentation &) const = default;
};

struct MixedProjectionIntent {
  MixedReadRequest request;
  CellSize viewport;
  WidthPolicy width;
  RasterPaintGeometry geometry;
  std::optional<MixedAnchor> anchor;
  std::int64_t rowDelta{};
  std::optional<std::uint64_t> absoluteTopRow;
  bool tail{};
  std::optional<MixedProjectionOrigin> origin;
  MixedProjectionPresentation presentation;
};

struct MixedProjectionRun {
  std::int32_t column{};
  std::size_t first{};
  std::size_t count{};
  CellStyle style;
  std::optional<MixedAnchor> link;
  std::shared_ptr<const GraphemeText> isolatedText;
};

struct MixedProjectionMap {
  std::size_t renderedBegin{};
  std::size_t renderedEnd{};
  std::uint64_t sourceBegin{}; // Original byte mark; virtual hyphens use an empty interval.
  std::uint64_t sourceEnd{};   // An empty interval must not contribute bytes to source selection/copy.
};

struct MixedProjectionTextRow {
  RowId block;
  std::uint64_t begin{};
  std::uint64_t end{};
  GraphemeText text;
  std::vector<MixedProjectionRun> runs;
  std::vector<MixedProjectionMap> sourceRuns;
  std::optional<RgbColor> rowBackground;
  std::optional<MixedTableWindow> table;
};

struct MixedProjectionImageRow {
  RowId block;
  RasterImage image;
  std::optional<RgbColor> transparent_color{};
  CanvasPixelSize destination;
  std::uint64_t rowWithinImage{};
  std::uint64_t totalRows{};
  std::int32_t horizontalOffset{};
};

using MixedProjectionRow = std::variant<MixedProjectionTextRow, MixedProjectionImageRow>;

struct MixedProjectionFrame {
  // Storage and every image alias retire before this final reservation.
  SourceCredit credit;
  MixedProjectionIntent intent;
  MixedProjectionConfig config;
  std::vector<MixedProjectionRow> rows;
  std::vector<MixedProjectionOrigin> rowOrigins;
  std::optional<MixedAnchor> firstAnchor;
  std::optional<std::uint64_t> globalTopRow;
  bool finalEnd{};
};

enum class MixedProjectionState {
  MORE,
  READY
};

struct MixedProjectionStep {
  MixedProjectionState state{MixedProjectionState::MORE};
  std::shared_ptr<const MixedProjectionFrame> frame;
};

// One unpublished worker-owned scanner. Distinct jobs must never advance the same work concurrently.
// create is cold and performs no provider I/O. advance is worker-only and bounded per quantum.
// A READY frame is immutable and independently owned; no source page/provider borrow escapes into it.
class MixedProjectionWork {
public:
  static std::expected<std::shared_ptr<MixedProjectionWork>, SourceError>
  create(std::shared_ptr<MixedDocumentSource> source, MixedProjectionIntent intent, MixedProjectionConfig config = {});

  ~MixedProjectionWork();
  MixedProjectionWork(const MixedProjectionWork &) = delete;
  MixedProjectionWork &operator=(const MixedProjectionWork &) = delete;

  std::expected<MixedProjectionStep, SourceError> advance(std::stop_token stop = {});

private:
  struct State;
  explicit MixedProjectionWork(std::unique_ptr<State> state) noexcept;
  std::unique_ptr<State> state_;
};
} // namespace portals::detail
