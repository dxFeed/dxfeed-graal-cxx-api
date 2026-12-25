// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/canvas_view.hpp>
#include <portals/ui_description.hpp>

namespace portals::ui {
/** @brief Own a cold, single-use stream binding without creating a widget or starting work.
 * @param consumer Consumer transferred into the recipe; abandoning the recipe retires it.
 * @param options Aspect-preserving fitting and an optional UI-only terminal observer. Callback
 * captures must outlive their mounted use; rollback and retirement discard the observer without invoking it.
 * @return Consuming CanvasView recipe; mount uses the existing application's bounded stream service.
 * Rejected mounts retain typed component failures in ManagedError and retire the consumed recipe.
 * Recipe construction/capture allocation may throw; no application or UI context is borrowed here.
 */
Description<CanvasView> canvasView(FrameConsumer consumer, CanvasViewOptions options = {});

/** @brief Own a cold stream binding with deferred reference publication.
 * @param reference Weak observing slot published only after the complete subtree mounts successfully.
 * @param consumer Single consumer transferred into the recipe, retired if the recipe is discarded.
 * @param options Fitting and UI terminal observer; the same lifetime rules as the ordinary overload apply.
 * @return Consuming recipe supporting ordinary ID, sizing, setup and layout modifiers.
 */
Description<CanvasView> canvasView(Ref<CanvasView> reference, FrameConsumer consumer, CanvasViewOptions options = {});
} // namespace portals::ui
