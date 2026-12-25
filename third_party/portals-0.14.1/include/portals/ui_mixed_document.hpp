// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/mixed_document_view.hpp>
#include <portals/ui_description.hpp>

namespace portals::ui {
/** @brief Own a cold mixed document binding; mount uses the existing scene executor.
 * @param source UI-created source on the same thread as the receiving scene.
 * @param revision Positive exact source revision. @param config Bounded preparation capacities.
 * @param style Manual appearances beneath the theme.
 * @return View recipe; no provider I/O is performed during construction or mount.
 */
Description<MixedDocumentView> mixedDocument(std::shared_ptr<MixedDocumentSource> source, std::uint64_t revision = 1,
                                             MixedDocumentViewConfig config = {}, ControlStyle style = {});
/** @param reference Weak observing slot. @param source Owning cold source. @param revision Exact source revision.
 * @param config Bounded worker/frame capacities. @param style Manual appearances.
 * @return Ref-first view recipe with deferred reference publication.
 */
Description<MixedDocumentView> mixedDocument(Ref<MixedDocumentView> reference,
                                             std::shared_ptr<MixedDocumentSource> source, std::uint64_t revision = 1,
                                             MixedDocumentViewConfig config = {}, ControlStyle style = {});
} // namespace portals::ui
