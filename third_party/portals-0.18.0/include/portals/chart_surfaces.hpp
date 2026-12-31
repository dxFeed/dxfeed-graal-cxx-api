// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/chart.hpp>

namespace portals {
/** @brief Synchronous immutable flat matrix view; no source storage is retained by preparation. */
struct HeatMapView {
  std::span<const double> values; ///< Borrowed row-major source, unchanged for the complete preparation call.
  std::size_t rows{};             ///< Logical row count; zero selects an empty map.
  std::size_t columns{};          ///< Logical column count; zero selects an empty map.
  std::size_t stride{};           ///< Row stride in values; zero means columns, otherwise at least columns.
};

/** @brief Synchronous immutable horizontal-bar input; labels are copied only for visible rows. */
struct ChartBar {
  std::string_view label; ///< Borrowed UTF-8 name; preparation clips only at complete grapheme boundaries.
  double value{};         ///< Finite signed value; nonfinite values leave a gap.
};

/** @brief Finite presentation policy shared by explicitly prepared value charts. */
struct ChartSurfaceOptions {
  WidthPolicy widthPolicy{};                    ///< Complete policy; must match the receiving tree and renderer.
  ChartGlyphSet glyphSet{ChartGlyphSet::ASCII}; ///< Shared chart body brush; Unicode falls back for incompatible width.
  std::optional<ChartRange>
    range;              ///< Fixed finite scale, or automatic finite visible-only scale; equal bounds center values.
  CellStyle background; ///< Manual normal style beneath the current theme.
  CellStyle positive{RgbColor{80, 180, 240}}; ///< Positive bars and completed ring arc.
  CellStyle negative{RgbColor{230, 90, 90}};  ///< Negative bars.
  CellStyle guide{RgbColor{110, 120, 140}};   ///< Zero baseline and incomplete ring arc.
  RgbColor heatLow{30, 60, 90};               ///< Heat-map color at the lower end of its scale.
  RgbColor heatHigh{80, 210, 220};            ///< Heat-map color at the upper end of its scale.
  std::size_t maxPreparedCells{262144};       ///< Positive complete viewport-area cap, checked before staging.
  std::size_t maxLabelBytes{4096}; ///< Positive total visible-label and number source-byte budget per preparation.
  std::int32_t maxLabelCells{16};  ///< Nonnegative preferred label-column width, further reduced in narrow viewports.
  double ringThickness{.3};        ///< Finite fraction of outer radius in (0,1].
};

namespace detail {
struct ChartSurfaceData;
struct ChartSurfaceAccess;
} // namespace detail

/** @brief UI-owned prepared heat map, horizontal bars or scalar ring using the existing ChartPlot painter.
 * No source spans, callbacks or models are retained. The caller prepares again after a resize or data change.
 * Preparation is UI-affine through the free checked functions; paint has no owning allocation or source access.
 */
class ChartSurface : public SizedWidget {
public:
  /** @brief Construct a static chart surface; no timer, task or I/O is started.
   * @param options Owning finite presentation settings, validated during preparation.
   * @param policy Owning ordinary viewport constraints.
   */
  explicit ChartSurface(ChartSurfaceOptions options = {}, SizePolicy policy = DEFAULT_VIEWPORT_POLICY);
  /** @brief Release only widget-owned prepared presentation storage. */
  ~ChartSurface() override;
  ChartSurface(const ChartSurface &) = delete;
  ChartSurface &operator=(const ChartSurface &) = delete;
  /** @brief Normalize offered extent without reading source data.
   * @param available Offered terminal-cell extent.
   * @return Nonnegative normalized extent.
   */
  std::expected<CellSize, TreeError> measure(CellSize available) override;
  /** @brief Record the allocated size; no automatic source read occurs.
   * @param local Parent-local allocation; only its extent is retained.
   * @return Success; paint rejects a stale prepared size until preparation succeeds.
   */
  std::expected<void, TreeError> arrange(CellRect local) override;
  /** @brief Borrow prepared glyphs until the enclosing tree frame ends.
   * @param context Borrowed synchronous rendering sink.
   * @return WOULD_BLOCK before preparation, INVALID_GEOMETRY after resize, or the unchanged sink result.
   */
  std::expected<void, TreeError> paint(PaintContext &context) override;
  /** @brief Supply owning manual defaults beneath theme declarations.
   * @return Normal plot appearance; series colors remain independent.
   */
  ComputedStyle styleDefaults() const override;
  /** @brief Inspect presentation geometry without source access.
   * @return Prepared extent, or no value before the first successful preparation.
   */
  std::optional<CellSize> preparedSize() const noexcept;

private:
  friend struct detail::ChartSurfaceAccess;
  ChartSurfaceOptions options_;
  std::unique_ptr<detail::ChartSurfaceData> prepared_;
  CellSize arranged_{};
  bool preparing_{};
};

/** @brief Stage at most one source value per viewport cell and publish atomically.
 * @param tree Borrowed UI owner, between frames or in its ordinary preparation callback.
 * @param node Live chart surface belonging to tree.
 * @param source Borrowed immutable flat matrix; bounds/stride are validated without scanning hidden cells.
 * @param viewport Final nonnegative local extent; zero extents prepare an empty presentation.
 * @param firstRow First source row, clamped to rows.
 * @param firstColumn First source column, clamped to columns.
 * @return Success, boundary error, INVALID_ARGUMENT for invalid settings/storage, WOULD_BLOCK above budget
 * or for reentrant preparation, or NO_MEMORY. Failure preserves the previous prepared presentation.
 * Nonfinite values are gaps. Automatic scale observes only the visible finite cells.
 */
std::expected<void, TreeError> prepareHeatMap(WidgetTree &tree, Node<ChartSurface> node, HeatMapView source,
                                              CellSize viewport, std::size_t firstRow = 0, std::size_t firstColumn = 0);

/** @brief Stage at most one labeled signed bar per viewport row and publish atomically.
 * @param tree Borrowed receiving UI owner.
 * @param node Live receiving surface.
 * @param source Borrowed immutable names/values; hidden rows are not read and no source view is retained.
 * @param viewport Final nonnegative local extent.
 * @param first First source row, clamped to source size.
 * @return Success or the same checked errors as prepareHeatMap. Label/number bytes share maxLabelBytes;
 * oversized visible labels return WOULD_BLOCK before copying. Labels clip at complete graphemes.
 * Automatic scale includes zero and visible finite values; fixed scales clip the baseline and endpoints.
 */
std::expected<void, TreeError> prepareHorizontalBars(WidgetTree &tree, Node<ChartSurface> node,
                                                     std::span<const ChartBar> source, CellSize viewport,
                                                     std::size_t first = 0);

/** @brief Stage a clockwise scalar progress ring, starting at its top, without a timer.
 * @param tree Borrowed receiving UI owner.
 * @param node Live receiving surface.
 * @param fraction Finite normalized completion in [0,1]; not a category pie chart.
 * @param viewport Final nonnegative local extent; tiny extents use a horizontal completion strip.
 * @return Success or the same checked errors as prepareHeatMap. Failed staging preserves the old presentation.
 * The ring fits a conventional 1:2 cell aspect; the caller controls the offered extent.
 * The center percentage rounds downward; only exact completion shows 100 percent.
 */
std::expected<void, TreeError> prepareProgressRing(WidgetTree &tree, Node<ChartSurface> node, double fraction,
                                                   CellSize viewport);
} // namespace portals
