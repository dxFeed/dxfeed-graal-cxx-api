// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "menu_bar_state.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace portals {
MenuBar::MenuBar(GraphemeText empty, std::span<const PopupEntry> groups, MenuBarOptions options, ControlStyle style,
                 SizePolicy policy)
    : Control(std::move(empty), "", "", style, policy), state_(std::make_unique<State>(options, text().policy())) {
  state_->headers.reserve(groups.size());

  for (const auto &group : groups) {
    state_->headers.push_back(
      {GraphemeText::from(group.caption, text().policy()).value(), group.mnemonic, group.visible, false});
  }
}

MenuBar::~MenuBar() = default;

std::optional<std::size_t> MenuBar::selectedIndex() const noexcept {
  return state_->selected && *state_->selected < state_->tokens.size() ? state_->tokens[*state_->selected].group
                                                                       : std::nullopt;
}

std::size_t MenuBar::overflowedGroupCount() const noexcept {
  return state_->overflowGroups.size();
}

std::optional<std::size_t> MenuBar::State::next(bool forward, bool endpoint) const {
  if (tokens.empty()) {
    return {};
  }

  auto index = !endpoint && selected ? *selected : forward ? tokens.size() - 1 : 0;

  for (std::size_t visited = 0; visited < tokens.size(); ++visited) {
    index = forward ? (index + 1) % tokens.size() : index ? index - 1 : tokens.size() - 1;

    if (tokens[index].eligible) {
      return index;
    }
  }

  return {};
}

std::expected<CellSize, TreeError> MenuBar::measure(CellSize) {
  std::int64_t width{};

  for (const auto &header : state_->headers) {
    if (header.visible) {
      width += header.text.measure() + std::int64_t(state_->options.headerPadding) * 2 +
               (width ? state_->options.headerGap : 0);

      if (width > std::numeric_limits<std::int32_t>::max()) {
        return std::unexpected(TreeError::INVALID_GEOMETRY);
      }
    }
  }

  if (width > std::numeric_limits<std::int32_t>::max()) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  return CellSize{static_cast<std::int32_t>(width), 1};
}

std::expected<void, TreeError> MenuBar::arrange(CellRect local) {
  const auto bounds = CellRect::from({}, local.size());

  if (!bounds) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  try {
    std::vector<State::Token> tokens(0);
    std::vector<std::size_t> visible(0), overflow(0);
    const auto previousGroup = selectedIndex();
    const auto previousOverflow = state_->selected && !previousGroup;
    const auto width = bounds->size().width;

    for (std::size_t index = 0; index < state_->headers.size(); ++index) {
      if (state_->headers[index].visible) {
        visible.push_back(index);
      }
    }

    std::int64_t total{};

    for (auto index : visible) {
      total += state_->headers[index].text.measure() + std::int64_t(state_->options.headerPadding) * 2 +
               (total ? state_->options.headerGap : 0);

      if (total > std::numeric_limits<std::int32_t>::max()) {
        return std::unexpected(TreeError::INVALID_GEOMETRY);
      }
    }

    const bool overflowing = total > width;
    const auto overflowWidth =
      std::min<std::int64_t>(width, state_->overflow.measure() + std::int64_t(state_->options.headerPadding) * 2);
    std::int64_t x{};

    for (auto index : visible) {
      const auto size = state_->headers[index].text.measure() + std::int64_t(state_->options.headerPadding) * 2;
      const auto gap = tokens.empty() ? 0 : state_->options.headerGap;
      const auto remaining = overflowing ? overflowWidth + state_->options.headerGap : 0;

      if (!overflow.empty() || x + gap + size + remaining > width || bounds->empty()) {
        overflow.push_back(index);

        continue;
      }

      x += gap;
      const auto rectangle = CellRect::from({static_cast<std::int32_t>(x), 0}, {static_cast<std::int32_t>(size), 1});
      tokens.push_back({index, *rectangle, state_->headers[index].eligible});
      x += size;
    }

    if (!overflow.empty() && width > 0 && bounds->size().height > 0) {
      const auto rectangle = CellRect::from({static_cast<std::int32_t>(width - overflowWidth), 0},
                                            {static_cast<std::int32_t>(overflowWidth), 1});
      const bool eligible = std::ranges::any_of(overflow, [&](auto index) {
        return state_->headers[index].eligible;
      });
      tokens.push_back({{}, *rectangle, eligible});
    }

    state_->bounds = *bounds;
    state_->tokens.swap(tokens);
    state_->overflowGroups.swap(overflow);
    state_->selected.reset();

    for (std::size_t index = 0; index < state_->tokens.size(); ++index) {
      if (state_->tokens[index].eligible &&
          ((previousGroup && state_->tokens[index].group == previousGroup) ||
           (!state_->tokens[index].group &&
            (previousOverflow || (previousGroup && std::ranges::contains(state_->overflowGroups, *previousGroup)))))) {
        state_->selected = index;

        break;
      }
    }

    if (!state_->selected) {
      state_->selected = state_->next(true, true);
    }

    return {};
  } catch (const std::bad_alloc &) {
    return std::unexpected(TreeError::NO_MEMORY);
  }
}

std::expected<void, TreeError> MenuBar::paint(PaintContext &context) {
  if (state_->bounds.empty()) {
    return {};
  }

  std::optional<ComputedStyle> manual;

  if (!computedStyle()) {
    manual.emplace(styleDefaults());
  }

  const auto style = computedStyle() ? detail::ComputedStyleView(*computedStyle()) : detail::ComputedStyleView(*manual);
  const auto base = enabled() ? style.normal : style.disabled;
  const RenderCommand fill = FillCommand{state_->bounds, state_->bounds, base};
  auto submitted = context.submit(std::span(&fill, 1));

  if (!submitted) {
    return submitted;
  }

  for (std::size_t index = 0; index < state_->tokens.size(); ++index) {
    const auto &token = state_->tokens[index];
    const bool selected = state_->selected == index && (focused() || (state_->record && state_->record->armed));
    const auto appearance = !enabled() || !token.eligible ? style.disabled : selected ? style.focused : style.normal;
    const auto &caption = token.group                                               ? state_->headers[*token.group].text
                          : state_->overflow.measure() <= token.bounds.size().width ? state_->overflow
                                                                                    : state_->fallback;
    const auto padding =
      caption.measure() + std::int64_t(state_->options.headerPadding) * 2 <= token.bounds.size().width
        ? state_->options.headerPadding
        : 0;
    const std::array<RenderCommand, 2> commands{
      FillCommand{token.bounds, state_->bounds, appearance},
      TextCommand{{token.bounds.origin().x + padding, 0}, caption, token.bounds, appearance}};
    submitted = context.submit(commands);

    if (!submitted) {
      return submitted;
    }
  }

  return {};
}
} // namespace portals
