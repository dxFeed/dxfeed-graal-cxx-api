// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/raster_paint.hpp>
#include <portals/widget_types.hpp>

namespace portals {
/** @brief Synchronous clipped cell drawing inside a retained widget's paint hook.
 * The context and optional brush are borrowed through the enclosing frame. Commands use
 * widget-local coordinates; the frame sink applies surface translation and ancestor clipping.
 * No I/O, pixel allocation, model access or invalidation. Cell commands borrow text; raster commands own their image
 * lease. Discard the frame's commands on error.
 */
class Canvas {
public:
  /** @brief Borrow a sink and optional one-cell glyph for this frame.
   * @param context UI-owned command sink, alive through all drawing calls.
   * @param clip Half-open local cell clip, intersected with every emitted command.
   * @param brush Optional one-cell, one-grapheme brush alive and unchanged through frame rendering;
   * null draws styled spaces, useful with a background color. Invalid brushes fail on drawing.
   */
  Canvas(PaintContext &context, CellRect clip, const GraphemeText *brush = nullptr) noexcept;
  /** @brief Draw a cell if it is inside the clip.
   * @param position Widget-local cell coordinate.
   * @param style Owning cell paint value.
   * @return Success for a clipped-out point, INVALID_ARGUMENT for an invalid brush, or the sink error.
   */
  std::expected<void, TreeError> point(CellPoint position, CellStyle style = {});
  /** @brief Rasterize an inclusive DDA line, rounding ties away from zero, then clip.
   * Only the clip's dominant-axis coordinates are visited, even for INT32_MIN/MAX endpoints.
   * @param first Starting cell coordinate; negative and offscreen values are allowed.
   * @param last Ending cell coordinate, included when visible.
   * @param style Owning paint value shared by all rasterized cells.
   * @return Success, invalid brush, or the first sink error; earlier commands may already be submitted.
   */
  std::expected<void, TreeError> line(CellPoint first, CellPoint last, CellStyle style = {});

  /** @brief Submit an immutable image in explicit local graphics units.
   * @param image Owning RGB resource; its pixel storage is never copied by painting.
   * @param destination Complete local placement; negative origins are allowed.
   * @param source Half-open selection inside the original image, independent of clipping.
   * @param z Ascending paint order; equal values preserve command order.
   * @param transparentColor Optional exact source RGB key; requires a renderer with conservative cleanup.
   * Near-key and antialiased pixels retain their RGB. The full clip occludes lower rasters;
   * keyed pixels expose terminal cells, without alpha composition over underlying graphics.
   * @return Success for visible submission or an empty intersection; checked geometry,
   * unsupported sink, foreign domain, allocation or extension failure otherwise.
   * @note Uses only captured sink metrics. No decoding, encoding, scheduling or I/O.
   * Retained commands own their resource; this Canvas/context is never retained.
   */
  std::expected<void, RasterError> image(const RasterImage &image, CanvasPixelRect destination, ImagePixelRect source,
                                         std::int32_t z = 0, std::optional<RgbColor> transparentColor = {});

  /** @brief Place the complete immutable source image.
   * @param image Owning RGB resource; an empty handle is invalid.
   * @param destination Local placement in explicit graphics units.
   * @return The same checked result as image with the complete source rectangle.
   */
  std::expected<void, RasterError> image(const RasterImage &image, CanvasPixelRect destination);

private:
  PaintContext &context_;
  CellRect clip_;
  const GraphemeText *brush_;
};
} // namespace portals
