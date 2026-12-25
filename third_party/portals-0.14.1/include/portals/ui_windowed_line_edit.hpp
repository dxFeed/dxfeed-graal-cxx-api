// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/ui_description.hpp>
#include <portals/windowed_line_edit.hpp>

namespace portals::ui {
/** @brief Owning source-backed editor customization, without worker plumbing. */
struct WindowedLineEditConfig {
  WindowedLineEditOptions options{};        ///< Independent resource and appearance settings.
  SizePolicy policy{DEFAULT_EDITOR_POLICY}; ///< Existing layout constraints.
  std::shared_ptr<Clipboard> clipboard{}; ///< Prompt UI-affine service; absent copy/cut/paste report a service failure.
  std::function<std::expected<void, TreeError>(const WindowedLineEditResult &)>
    result; ///< Optional terminal UI callback.
};

/** @param model Owning logical document; construction performs no model I/O.
 * @param config Owning customization and callbacks.
 * @return Cold managed recipe; runApp owns background execution and cancellation.
 */
Description<WindowedLineEdit> windowedLineEdit(std::shared_ptr<EditableDocument> model,
                                               WindowedLineEditConfig config = {});
/** @param reference Weak mounted observation. @param model Owning logical document.
 * @param config Owning customization and callbacks.
 * @return Cold recipe publishing the Ref only after complete successful mounting.
 */
Description<WindowedLineEdit> windowedLineEdit(Ref<WindowedLineEdit> reference, std::shared_ptr<EditableDocument> model,
                                               WindowedLineEditConfig config = {});
} // namespace portals::ui
