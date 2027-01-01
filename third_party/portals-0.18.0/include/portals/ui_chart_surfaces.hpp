// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/chart_surfaces.hpp>
#include <portals/ui_construction.hpp>

#include <concepts>
#include <type_traits>
#include <utility>

namespace portals::ui {
/** @brief Construct a themed native value-chart surface; preparation remains explicit.
 * @param options Owning numeric, brush and bounded preparation settings.
 * @param policy Owning ordinary viewport constraints, beneath explicit recipe sizing.
 * @return Cold single-use recipe with ChartSurface style identity; no timer or source is retained.
 * Recipe construction may allocate; ordinary checked mount translates emplacement failures.
 */
inline Description<ChartSurface> chartSurface(ChartSurfaceOptions options = {},
                                              SizePolicy policy = DEFAULT_VIEWPORT_POLICY) {
  return custom<ChartSurface>(options, policy).style({.type = "ChartSurface"});
}

/** @brief Observe a themed chart without owning the mounted widget.
 * @tparam Reference Exactly Ref<ChartSurface>; deduction keeps empty-brace options unambiguous.
 * @param reference Empty weak observation published only after complete mount.
 * @param options Owning numeric, brush and resource settings.
 * @param policy Owning ordinary viewport constraints.
 * @return Single-use recipe with the same theme and preparation contracts as chartSurface(options, policy).
 */
template <class Reference>
  requires std::same_as<std::remove_cvref_t<Reference>, Ref<ChartSurface>>
inline Description<ChartSurface> chartSurface(Reference &&reference, ChartSurfaceOptions options = {},
                                              SizePolicy policy = DEFAULT_VIEWPORT_POLICY) {
  return chartSurface(options, policy).reference(std::forward<Reference>(reference));
}
} // namespace portals::ui
