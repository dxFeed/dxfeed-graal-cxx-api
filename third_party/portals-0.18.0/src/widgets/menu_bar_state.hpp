// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/menu_bar.hpp>

namespace portals::ui::detail {
struct MenuBarGroup {
  bool visible{};
  bool eligible{};
};

struct MenuBarRecord {
  struct Pending {
    std::uint64_t session{};
    std::uint64_t ownerRevision{};
    std::optional<std::size_t> group;
  };

  ManagedScene *scene{};
  std::weak_ptr<const void> lifetime;
  Node<MenuBar> bar;
  Node<PopupMenu> popup;
  Node<Dialog> layer;
  std::optional<Pending> pending;
  std::uint64_t session{};
  bool armed{};
  bool operating{};
  bool hover{};
};

struct MenuBarAccess {
  static std::expected<void, TreeError> prepare(ManagedScene &);
  static std::expected<bool, TreeError> input(ManagedScene &, const InputEvent &);
  static std::expected<bool, TreeError> preparePending(ManagedScene &);
  static std::expected<void, ManagedError> localOpen(const std::shared_ptr<MenuBarRecord> &,
                                                     std::optional<std::size_t>);
  static EventReply routed(const std::shared_ptr<MenuBarRecord> &, const RoutedEvent &);
  static bool hover(const ManagedScene &) noexcept;
  static std::expected<void, ManagedError> activate(const std::shared_ptr<MenuBarRecord> &);
  static std::expected<void, ManagedError> open(const std::shared_ptr<MenuBarRecord> &, std::optional<std::size_t>);
  static std::expected<void, ManagedError> dismiss(const std::shared_ptr<MenuBarRecord> &);
  static std::expected<void, ManagedError> switchHeader(const std::shared_ptr<MenuBarRecord> &, int);
  static std::expected<void, ManagedError> finishPopup(ManagedScene &, Node<Dialog>, int);
  static std::expected<std::shared_ptr<MenuBarRecord>, ManagedError> record(ManagedScene &, Node<Widget>);
  static std::expected<bool, ManagedError> opened(const std::shared_ptr<MenuBarRecord> &);
  static std::expected<NodeGeometry, TreeError> anchor(ManagedScene &, Node<MenuBar>);
  static std::expected<void, TreeError> groups(const PopupMenu &, std::vector<MenuBarGroup> &);
  static std::optional<std::size_t> logicalGroup(const PopupMenu &) noexcept;
  static bool opaqueHit(const PopupMenu &, CellPoint) noexcept;
  static std::expected<void, TreeError> project(PopupMenu &, std::optional<std::size_t>, std::span<const std::size_t>,
                                                bool, bool * = nullptr, std::optional<std::size_t> = {});
  static std::expected<void, TreeError> prepareBar(ManagedScene &, Node<MenuBar>);
  static std::expected<void, ManagedError> mount(ManagedScene &, Node<MenuBar>, Node<PopupMenu>);
};
} // namespace portals::ui::detail

namespace portals {
struct MenuBar::State {
  struct Header {
    Header() : text(GraphemeText::from("", {}).value()) {
    }

    Header(GraphemeText caption, std::optional<char32_t> key, bool shown, bool available)
        : text(std::move(caption)), mnemonic(key), visible(shown), eligible(available) {
    }

    GraphemeText text;
    std::optional<char32_t> mnemonic;
    bool visible{};
    bool eligible{};
  };

  struct Token {
    std::optional<std::size_t> group;
    CellRect bounds;
    bool eligible{};
  };

  State(MenuBarOptions limits, WidthPolicy width)
      : options(limits), overflow(GraphemeText::from(limits.overflowText, width).value()),
        fallback(GraphemeText::from(">", width).value()) {
  }

  MenuBarOptions options;
  std::vector<Header> headers = std::vector<Header>(0);
  std::vector<Token> tokens = std::vector<Token>(0);
  std::vector<std::size_t> overflowGroups = std::vector<std::size_t>(0);
  GraphemeText overflow;
  GraphemeText fallback;
  std::shared_ptr<ui::detail::MenuBarRecord> record;
  CellRect bounds;
  std::optional<std::size_t> selected;
  std::optional<std::size_t> mnemonicGroup;

  std::optional<std::size_t> next(bool forward, bool endpoint = false) const;
};
} // namespace portals
