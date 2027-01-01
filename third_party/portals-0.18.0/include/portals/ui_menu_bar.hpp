// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/menu_bar.hpp>
#include <portals/ui_menu.hpp>

namespace portals::ui {
namespace detail {
/// @cond INTERNAL
Description<MenuBar> menuBarRecipe(std::span<const PopupEntry>, MenuBarOptions, ControlStyle, SizePolicy);
std::expected<void, TreeError> validateMenuBarEntries(std::span<const PopupEntry>, const MenuBarOptions &, WidthPolicy);
/// @endcond
} // namespace detail

/** @param groups Finite structural submenu entries, copied now without retaining caller storage.
 * @param options Positive finite budgets and header behavior. @param style Manual header appearance.
 * @param policy Ordinary retained sizing. @return Owning recipe; companion mount precedes Ref publication.
 * No activation key is installed. Bind Ref::activate explicitly with the existing onKey API.
 */
inline Description<MenuBar> menuBar(std::span<const PopupEntry> groups, MenuBarOptions options = {},
                                    ControlStyle style = {}, SizePolicy policy = DEFAULT_MENU_BAR_POLICY) {
  return detail::menuBarRecipe(groups, options, style, policy);
}

/** @copydoc menuBar(std::span<const PopupEntry>, MenuBarOptions, ControlStyle, SizePolicy) */
inline Description<MenuBar> menuBar(std::initializer_list<PopupEntry> groups, MenuBarOptions options = {},
                                    ControlStyle style = {}, SizePolicy policy = DEFAULT_MENU_BAR_POLICY) {
  return menuBar(std::span(groups.begin(), groups.size()), options, style, policy);
}

/** @param reference Observing slot published only after companion mount succeeds.
 * @param groups Finite structural entries copied now. @param options Finite budgets and behavior.
 * @param style Manual appearance. @param policy Ordinary retained sizing.
 * @return The same owning recipe with unified typed Ref publication.
 */
inline Description<MenuBar> menuBar(Ref<MenuBar> reference, std::span<const PopupEntry> groups,
                                    MenuBarOptions options = {}, ControlStyle style = {},
                                    SizePolicy policy = DEFAULT_MENU_BAR_POLICY) {
  return menuBar(groups, options, style, policy).reference(std::move(reference));
}

/** @copydoc menuBar(Ref<MenuBar>, std::span<const PopupEntry>, MenuBarOptions, ControlStyle, SizePolicy) */
inline Description<MenuBar> menuBar(Ref<MenuBar> reference, std::initializer_list<PopupEntry> groups,
                                    MenuBarOptions options = {}, ControlStyle style = {},
                                    SizePolicy policy = DEFAULT_MENU_BAR_POLICY) {
  return menuBar(std::move(reference), std::span(groups.begin(), groups.size()), options, style, policy);
}
} // namespace portals::ui
