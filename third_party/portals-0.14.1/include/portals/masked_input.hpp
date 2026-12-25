// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/input_mask.hpp>
#include <portals/line_edit.hpp>

namespace portals {
/** @brief Typed identity for the existing LineEdit with an owning mask policy in its binding.
 * No editor/draft/model/history fields are added. Placeholder text is presentation, not slot storage.
 */
class MaskedInput : public LineEdit {
public:
  using LineEdit::LineEdit;
};

/** @brief Original technical cause and optional owning mask cause; never a fabricated Property receipt. */
struct MaskedInputFailure {
  TreeError cause;                   ///< Original tree/technical bridge.
  std::optional<MaskFailure> mask{}; ///< Exact mask/source cause and positions, if applicable.

  /** @param error Original technical cause. @param failure Optional owning mask detail. */
  MaskedInputFailure(TreeError error, std::optional<MaskFailure> failure = {}) : cause(error), mask(failure) {
  }
};

/** @param tree Borrowed tree required to outlive binding and Property.
 * @param router Borrowed router for this tree.
 * @param node Live typed editor without another event binding.
 * @param model Shared committed string source; empty means explicit unset, otherwise complete formatted text.
 * @param mask Immutable owning required-slot policy.
 * @param result Required owning callback; existing event/lifetime/receipt rules are preserved.
 * @param clipboard Optional shared clipboard service.
 * @param validate Optional semantic publication rule, evaluated only after a complete mask match.
 * @param events Existing text-delta/completion observations.
 * @return The one existing LineEdit binding or complete typed admission/source failure.
 */
std::expected<LineEditBinding, MaskedInputFailure>
bindMaskedInput(WidgetTree &tree, EventRouter &router, Node<MaskedInput> node,
                std::shared_ptr<Property<std::string>> model, InputMask mask,
                std::function<void(LineEditResult)> result, std::shared_ptr<Clipboard> clipboard = {},
                std::function<bool(std::string_view)> validate = {}, LineEditEvents events = {});

/** @param binding Existing masked editor binding; user callbacks are not invoked by synchronization.
 * @param focused Current router focus.
 * @return Exact source/mask/technical failure. Legacy LineEditBinding::sync maps only the tree cause.
 */
std::expected<void, MaskedInputFailure> syncMaskedInput(LineEditBinding &binding, Node<Widget> focused);
} // namespace portals
