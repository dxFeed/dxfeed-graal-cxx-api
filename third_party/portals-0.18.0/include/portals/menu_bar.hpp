// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/popup_menu.hpp>

namespace portals::ui::detail {
struct MenuBarAccess;
struct MenuBarRecord;
} // namespace portals::ui::detail

namespace portals {
/** @brief Flexible single-row menu header policy. */
inline constexpr SizePolicy DEFAULT_MENU_BAR_POLICY{.width = {.mode = SizeMode::FLEX},
                                                    .height = {.preferred = 1, .mode = SizeMode::CONTENT}};

/** @brief Finite construction and presentation options for one action-backed menu bar. */
struct MenuBarOptions {
  std::size_t maxGroups{32};                   ///< Positive number of structural top-level entries.
  std::size_t maxHeaderBytes{8192};            ///< Positive aggregate caption and overflow UTF-8 byte budget.
  std::int32_t headerPadding{1};               ///< Nonnegative cells on each side of a complete header.
  std::int32_t headerGap{};                    ///< Nonnegative transparent cells between headers.
  std::string overflowText = std::string(">"); ///< Owned overflow caption; tiny widths use a one-cell ASCII fallback.
  bool switchOnHover{true};                    ///< Switch an open bar's headers on reported unbuttoned motion.
  PopupMenuOptions popup{};                    ///< Aggregate tree bounds and existing popup frame/plane options.

  /** @brief Keep owning option copies fallible under debug-library allocation failure. */
  ~MenuBarOptions() = default;
};

/** @brief One retained header row with a single private PopupMenu companion.
 * Construct with ui::menuBar. Shared actions own callbacks; the bar owns only header
 * presentation and a UI-affine activation. Structure is immutable after mount.
 */
class MenuBar final : public Control {
public:
  /** @param empty Empty text carrying the complete scene width policy.
   * @param groups Validated structural entries; captions are copied during construction.
   * @param options Checked finite header and popup options.
   * @param style Manual appearance beneath theme rules.
   * @param policy Ordinary single-row layout constraints.
   */
  MenuBar(GraphemeText empty, std::span<const PopupEntry> groups, MenuBarOptions options = {}, ControlStyle style = {},
          SizePolicy policy = DEFAULT_MENU_BAR_POLICY);
  ~MenuBar() override;

  /** @param available Offered cell extent. @return Natural header width and one row. */
  std::expected<CellSize, TreeError> measure(CellSize available) override;
  /** @param local Allocated cells. @return Checked complete-header/overflow placement. */
  std::expected<void, TreeError> arrange(CellRect local) override;
  /** @param context Borrowed synchronous sink. @return Prepared header commands or unchanged sink failure. */
  std::expected<void, TreeError> paint(PaintContext &context) override;
  /** @return Original selected group ordinal; empty when overflow itself or no header is selected. */
  std::optional<std::size_t> selectedIndex() const noexcept;
  /** @return Number of visible groups represented by the overflow token. */
  std::size_t overflowedGroupCount() const noexcept;

private:
  friend struct ui::detail::MenuBarAccess;
  struct State;
  std::unique_ptr<State> state_;
};
} // namespace portals
