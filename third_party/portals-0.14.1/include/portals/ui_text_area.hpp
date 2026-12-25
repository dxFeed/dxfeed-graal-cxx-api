// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/text_area.hpp>
#include <portals/ui_description.hpp>

namespace portals::ui {
/** @brief Default finite multiline history allowance, in logical retained bytes; not an RSS cap. */
inline constexpr std::size_t DEFAULT_TEXT_AREA_HISTORY_BYTES = 32 * 1024 * 1024;

/** @brief Owning cold editor customization; an explicit shared document keeps its own storage/history policy. */
struct TextAreaConfig {
  TextAreaOptions options{}; ///< View-local presentation, newline and clipboard bounds.
  FiniteTextDocumentOptions document = [] {
    FiniteTextDocumentOptions documentOptions;
    documentOptions.history.maxBytes = DEFAULT_TEXT_AREA_HISTORY_BYTES;

    return documentOptions;
  }(); ///< Admission policy for a document created by this recipe.
  SizePolicy policy{DEFAULT_TEXT_AREA_POLICY}; ///< Existing sizing constraints.
  std::shared_ptr<Clipboard> clipboard{}; ///< Optional UI-owned plain-text service; absent operations fail explicitly.
  std::function<std::expected<void, TreeError>(const TextAreaResult &)>
    result; ///< Optional UI observation after accepted state; may remove the editor.
};

/** @param config Owning customization; initial text may come from ControlContext.
 * @return Cold independent finite editor. Enter edits source directly; no Property draft/commit bridge is installed.
 */
Description<TextArea> textArea(TextAreaConfig config = {});
/** @param initial Owning expression resolved at mount. @param config Owning customization.
 * @return Independent finite editor; explicit initial text overrides context defaults.
 */
Description<TextArea> textArea(TextValue initial, TextAreaConfig config = {});
/** @param initial Borrowed literal copied into the cold recipe. @param config Owning customization.
 * @return Independent finite editor.
 */
Description<TextArea> textArea(std::string_view initial, TextAreaConfig config = {});
/** @param document Shared finite model; its existing history and limits remain authoritative.
 * @param config View-local options and services; conflicting context text/history/limits are rejected.
 * @return Cold view with independent caret, selection and viewport.
 */
Description<TextArea> textArea(std::shared_ptr<portals::FiniteTextDocument> document, TextAreaConfig config = {});
/** @param reference Weak mounted observation. @param config Owning customization.
 * @return Context-initialized independent editor publishing the Ref only after successful mount.
 */
Description<TextArea> textArea(Ref<TextArea> reference, TextAreaConfig config = {});
/** @param reference Weak mounted observation. @param initial Copied literal. @param config Owning customization.
 * @return Independent editor with explicit initial text.
 */
Description<TextArea> textArea(Ref<TextArea> reference, std::string_view initial, TextAreaConfig config = {});
/** @param reference Weak mounted observation. @param initial Owning expression. @param config Owning customization.
 * @return Independent editor with explicit initial text.
 */
Description<TextArea> textArea(Ref<TextArea> reference, TextValue initial, TextAreaConfig config = {});
/** @param reference Weak mounted observation. @param document Shared finite model. @param config View settings.
 * @return Independently navigable view of the shared document.
 */
Description<TextArea> textArea(Ref<TextArea> reference, std::shared_ptr<portals::FiniteTextDocument> document,
                               TextAreaConfig config = {});
} // namespace portals::ui
