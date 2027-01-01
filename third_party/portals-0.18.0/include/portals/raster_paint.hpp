// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <optional>
#include <portals/geometry.hpp>
#include <portals/raster.hpp>
#include <portals/style.hpp>

#include <cstdint>
#include <expected>

namespace portals {
/** @brief Half-open rectangle in original image pixels, before scaling or clipping.
 * Values own their coordinates. Canvas validates nonnegative extents and source bounds.
 */
struct ImagePixelRect {
  std::int32_t x{};      ///< Inclusive horizontal source coordinate.
  std::int32_t y{};      ///< Inclusive vertical source coordinate.
  std::int32_t width{};  ///< Number of source pixels across.
  std::int32_t height{}; ///< Number of source pixels down.

  /** @brief Compare the stored coordinates and extents.
   * @param other Owning rectangle to compare.
   * @return Whether all corresponding fields are equal.
   */
  bool operator==(const ImagePixelRect &other) const noexcept = default;
};

/** @brief Half-open widget-local rectangle in terminal graphics units.
 * Distinct from source pixels and terminal cells. Signed origins are supported;
 * Canvas rejects negative extents and exclusive ends outside int32_t.
 */
struct CanvasPixelRect {
  std::int32_t x{};      ///< Inclusive local horizontal graphics coordinate.
  std::int32_t y{};      ///< Inclusive local vertical graphics coordinate.
  std::int32_t width{};  ///< Nonnegative horizontal graphics extent.
  std::int32_t height{}; ///< Nonnegative vertical graphics extent.

  /** @brief Compare the stored coordinates and extents.
   * @param other Owning rectangle to compare.
   * @return Whether all corresponding fields are equal.
   */
  bool operator==(const CanvasPixelRect &other) const noexcept = default;
};

/** @brief Explicit graphic-unit extent, with no implicit cell/image conversion. */
struct CanvasPixelSize {
  std::int32_t width{};  ///< Horizontal terminal graphics units.
  std::int32_t height{}; ///< Vertical terminal graphics units.
};

/** @brief How the host obtained graphic-unit geometry; never guessed font metrics. */
enum class RasterGeometryProvenance {
  NEGOTIATED,       ///< Confirmed by the terminal capability owner.
  EXPLICIT_OVERRIDE ///< Explicit application configuration.
};

/** @brief Owning geometry snapshot for a synchronous local raster paint sink. */
struct RasterPaintGeometry {
  CanvasPixelSize units_per_cell{};      ///< Positive graphics units per column and row.
  std::uint64_t revision{};              ///< Nonzero revision, changed when geometry changes.
  RasterGeometryProvenance provenance{}; ///< Negotiated or explicitly supplied metrics.
  std::uint64_t resource_domain{};       ///< Nonzero RasterContext domain accepted by the sink.
};

/** @brief Owning image operation; no pixel, text, tree or PaintContext borrow survives.
 * destination/source preserve the original scaling map. clip is the visible intersection
 * in local graphics units; cell_clip also preserves the caller's cell-space boundary.
 * A future surface collector applies checked widget translation and ancestor clipping
 * and records interleaving with cell commands before leaving the enclosing frame.
 * This command does not contain arbitrary terminal bytes or promise presentation.
 */
struct RasterCommand {
  RasterImage image;               ///< Immutable storage lease, copied without pixel duplication.
  ImagePixelRect source;           ///< Selection in the original image.
  CanvasPixelRect destination;     ///< Complete local placement before clipping.
  CanvasPixelRect clip;            ///< Visible local destination intersection.
  CellRect cell_clip;              ///< Original local Canvas cell clip.
  RasterPaintGeometry geometry;    ///< Owning metric/domain revision used for clipping.
  std::int32_t z{};                ///< Ascending paint order; equal values retain emission order.
  std::uint64_t presentation_id{}; ///< Opaque host binding identity; zero for ordinary Canvas operations.
  /** @brief Exact source RGB omitted before quantization; requires conservative cleanup.
   * The full clip still occludes lower rasters. Keyed pixels expose terminal cells,
   * not graphics beneath this operation; this is knockout transparency, not alpha composition.
   */
  std::optional<RgbColor> transparent_color{};
};

/** @brief Optional synchronous raster extension to PaintContext, with no terminal I/O.
 * The caller borrows this sink only through the enclosing widget frame. A retained
 * command must be owned by value: retaining a reference to submit's parameter is invalid.
 * No frame, context, brush, or widget borrow can enter an asynchronous job.
 * Ordinary cell-only sinks need not derive from or implement this extension.
 */
class RasterPaintContext {
public:
  /** @brief Destroy the caller-owned sink; no implicit terminal flush. */
  virtual ~RasterPaintContext() = default;

  /** @brief Read already captured metrics without negotiation or I/O.
   * @return Owning geometry/domain snapshot; zero metrics/revisions are unavailable.
   */
  [[nodiscard]] virtual RasterPaintGeometry geometry() const noexcept = 0;

  /** @brief Consume an owning local image operation synchronously.
   * @param command Owning image/geometry values; move or copy before retaining them.
   * @return Success or an owning error. On error the frame owner discards the frame.
   * @note No encoding/I/O or unbounded work. Canvas translates thrown allocation or
   * extension exceptions into checked errors; callbacks cannot retain UI borrows.
   */
  virtual std::expected<void, RasterError> submit(RasterCommand command) = 0;
};
} // namespace portals
