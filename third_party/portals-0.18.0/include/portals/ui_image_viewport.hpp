// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/image_viewport.hpp>
#include <portals/ui_description.hpp>

namespace portals::ui {
/** @param source Cold logical page source. @param revision Positive exact content revision.
 * @param config Input and initial presentation settings. @param style Manual appearances.
 * @return Retained view recipe using the existing scene worker runtime; no provider I/O during mount. */
Description<ImageViewport> imageViewport(std::shared_ptr<ImageViewportSource> source, std::uint64_t revision = 1,
                                         ImageViewportConfig config = {}, ControlStyle style = {});
/** @param reference Weak observing slot. @param source Cold source. @param revision Exact revision.
 * @param config Input/initial settings. @param style Manual appearances.
 * @return Ref-first recipe; publication occurs only after complete successful mount. */
Description<ImageViewport> imageViewport(Ref<ImageViewport> reference, std::shared_ptr<ImageViewportSource> source,
                                         std::uint64_t revision = 1, ImageViewportConfig config = {},
                                         ControlStyle style = {});
} // namespace portals::ui
