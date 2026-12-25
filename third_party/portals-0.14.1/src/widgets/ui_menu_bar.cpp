// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "action_state.hpp"
#include "dialog_state.hpp"
#include "managed_error_helpers.hpp"
#include "menu_bar_state.hpp"
#include <portals/ui_menu_bar.hpp>
#include <portals/ui_mount.hpp>

#include <algorithm>
#include <limits>

namespace portals::ui::detail {
namespace {
ManagedError failure(Node<Widget> node, TreeError cause, ManagedPhase phase = ManagedPhase::INPUT) {
  return {phase, node.id(), cause, {}, {}};
}

struct Operating {
  explicit Operating(const std::shared_ptr<MenuBarRecord> &record) : record(record) {
    record->operating = true;
  }

  ~Operating() {
    record->operating = false;
  }

  std::shared_ptr<MenuBarRecord> record;
};

char32_t folded(char32_t value) {
  return value >= U'A' && value <= U'Z' ? value + (U'a' - U'A') : value;
}
} // namespace

std::expected<void, TreeError> validateMenuBarEntries(std::span<const PopupEntry> groups, const MenuBarOptions &options,
                                                      WidthPolicy width) {
  if (!options.maxGroups || !options.maxHeaderBytes || options.headerPadding < 0 || options.headerGap < 0 ||
      options.maxGroups > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
      options.overflowText.empty()) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  if (groups.size() > options.maxGroups) {
    return std::unexpected(TreeError::NODE_LIMIT);
  }

  std::size_t bytes = options.overflowText.size();

  if (bytes > options.maxHeaderBytes || options.overflowText.find_first_of("\r\n\t") != std::string::npos) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }
  auto overflow = GraphemeText::from(options.overflowText, width);

  if (!overflow || overflow->measure() <= 0) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  for (const auto &group : groups) {
    if (!group.submenu || group.caption.find_first_of("\r\n\t") != std::string::npos) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }

    if (group.caption.size() > options.maxHeaderBytes - bytes) {
      return std::unexpected(TreeError::NODE_LIMIT);
    }

    bytes += group.caption.size();

    if (group.caption.empty() && options.headerPadding == 0) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }
  }

  return validatePopupEntries(groups, options.popup, width);
}

std::expected<std::shared_ptr<MenuBarRecord>, ManagedError> MenuBarAccess::record(ManagedScene &scene,
                                                                                  Node<Widget> node) {
  std::shared_ptr<MenuBarRecord> result;
  auto read = scene.app_.tree().read(node, [&](const Widget &widget) {
    if (const auto *bar = dynamic_cast<const MenuBar *>(&widget)) {
      result = bar->state_->record;
    }
  });

  return read && result ? std::expected<std::shared_ptr<MenuBarRecord>, ManagedError>(std::move(result))
                        : std::unexpected(failure(node, read ? TreeError::INVALID_ARGUMENT : read.error()));
}

std::expected<bool, ManagedError> MenuBarAccess::opened(const std::shared_ptr<MenuBarRecord> &record) {
  return record->lifetime.expired()
           ? std::expected<bool, ManagedError>(std::unexpected(failure(record->bar, TreeError::CLOSED)))
           : record->scene->dialogOpened(record->layer);
}

std::expected<void, ManagedError> MenuBarAccess::activate(const std::shared_ptr<MenuBarRecord> &record) {
  if (record->lifetime.expired()) {
    return std::unexpected(failure(record->bar, TreeError::CLOSED));
  }

  auto &scene = *record->scene;

  const auto modal = scene.app_.router().modalRoot();

  if (record->operating || (modal != Node<Widget>{} && modal != record->layer)) {
    return std::unexpected(failure(record->bar, TreeError::WOULD_BLOCK));
  }

  auto eligible = scene.app_.tree().inputEligible(record->bar);

  if (!eligible || !*eligible) {
    return std::unexpected(failure(record->bar, eligible ? TreeError::INVALID_ARGUMENT : eligible.error()));
  }

  if (record->armed) {
    auto focused = scene.app_.router().focused();

    if (record->lifetime.expired() || scene.closed_) {
      return std::unexpected(failure(record->bar, TreeError::CLOSED));
    }

    if (!focused) {
      return std::unexpected(failure(record->bar, focused.error()));
    }
    auto live = MenuBarAccess::record(scene, record->bar);

    if (!live || *live != record) {
      return std::unexpected(failure(record->bar, TreeError::STALE_NODE));
    }
    const auto currentModal = scene.app_.router().modalRoot();
    auto stillEligible = scene.app_.tree().inputEligible(record->bar);

    if (!stillEligible || !*stillEligible) {
      return std::unexpected(failure(record->bar, stillEligible ? TreeError::INVALID_ARGUMENT : stillEligible.error()));
    }

    if (currentModal != Node<Widget>{} && currentModal != record->layer) {
      return std::unexpected(failure(record->bar, TreeError::WOULD_BLOCK));
    }

    if (currentModal != Node<Widget>{} || *focused == record->bar) {
      return {};
    }
    std::erase_if(scene.app_.router().state_->focusReturns, [&](const auto &saved) {
      return saved->root == record->bar;
    });
    record->armed = false;
  }

  std::optional<std::size_t> first;
  auto read = scene.app_.tree().read(record->bar, [&](const MenuBar &bar) {
    first = bar.state_->next(true, true);
  });

  if (!read || !first) {
    return read ? std::expected<void, ManagedError>{} : std::unexpected(failure(record->bar, read.error()));
  }

  Operating guard(record);

  if (record->session == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(failure(record->bar, TreeError::IDENTITY_EXHAUSTED));
  }
  // A fresh session starts from the first eligible physical header. The
  // already-active branch above preserves its current selection and return focus.
  auto selected = scene.app_.tree().edit(record->bar, [&](MenuBar &bar) {
    bar.state_->selected = first;
    bar.state_->mnemonicGroup.reset();
  });

  if (!selected) {
    return std::unexpected(failure(record->bar, selected.error()));
  }

  auto painted = scene.app_.tree().invalidate(record->bar, Invalidation::PAINT);

  if (!painted) {
    return std::unexpected(failure(record->bar, painted.error()));
  }

  ++record->session;
  record->pending.reset();
  record->armed = true;
  auto entered = scene.enterFocusScope(record->bar);

  if (!record->lifetime.expired()) {
    record->armed = std::ranges::any_of(scene.app_.router().state_->focusReturns, [&](const auto &saved) {
      return saved->root == record->bar;
    });
  }

  return entered;
}

std::expected<void, ManagedError> MenuBarAccess::open(const std::shared_ptr<MenuBarRecord> &record,
                                                      std::optional<std::size_t> group) {
  if (record->lifetime.expired()) {
    return std::unexpected(failure(record->bar, TreeError::CLOSED));
  }

  auto &scene = *record->scene;
  auto &tree = scene.app_.tree();
  record->pending.reset();
  const auto modal = scene.app_.router().modalRoot();

  if (record->operating || (modal != Node<Widget>{} && modal != record->layer)) {
    return std::unexpected(failure(record->bar, TreeError::WOULD_BLOCK));
  }

  if (modal == record->layer && group) {
    std::optional<std::size_t> currentGroup;
    auto current = tree.read(record->popup, [&](const PopupMenu &popup) {
      currentGroup = logicalGroup(popup);
    });

    if (!current) {
      return std::unexpected(failure(record->bar, current.error()));
    }

    if (currentGroup == group) {
      return {};
    }
  }

  std::optional<std::size_t> selected;
  std::vector<std::size_t> overflow(0);
  const auto selectHeader = [&]() -> std::expected<void, ManagedError> {
    selected.reset();
    overflow.clear();

    std::expected<void, TreeError> valid;
    auto read = tree.read(record->bar, [&](const MenuBar &bar) {
      const auto &state = *bar.state_;

      if (state.bounds.empty()) {
        valid = std::unexpected(TreeError::INVALID_GEOMETRY);

        return;
      }

      if (group &&
          (*group >= state.headers.size() || !state.headers[*group].visible || !state.headers[*group].eligible)) {
        valid = std::unexpected(TreeError::INVALID_ARGUMENT);

        return;
      }

      for (std::size_t index = 0; index < state.tokens.size(); ++index) {
        if ((group && state.tokens[index].group == group) ||
            (!state.tokens[index].group && (!group || std::ranges::contains(state.overflowGroups, *group)))) {
          selected = index;

          break;
        }
      }

      try {
        overflow = state.overflowGroups;
      } catch (const std::bad_alloc &) {
        valid = std::unexpected(TreeError::NO_MEMORY);
      }
    });

    if (!read || !valid || !selected) {
      return std::unexpected(failure(record->bar, !read    ? read.error()
                                                  : !valid ? valid.error()
                                                           : TreeError::INVALID_ARGUMENT));
    }

    return {};
  };

  auto available = selectHeader();

  if (!available) {
    return available;
  }

  {
    auto active = activate(record);

    if (!active || record->lifetime.expired() || scene.closed_) {
      return active ? std::expected<void, ManagedError>(std::unexpected(failure(record->bar, TreeError::CLOSED)))
                    : active;
    }
  }

  // Focus notifications can remove the owner or replace its physical header layout.
  // Admission before activation does not qualify indices or overflow after that callback.
  auto live = MenuBarAccess::record(scene, record->bar);

  if (!live) {
    return std::unexpected(live.error());
  }

  if (*live != record) {
    return std::unexpected(failure(record->bar, TreeError::STALE_NODE));
  }

  auto eligible = tree.inputEligible(record->bar);

  if (!eligible || !*eligible) {
    return std::unexpected(failure(record->bar, eligible ? TreeError::INVALID_ARGUMENT : eligible.error()));
  }

  available = selectHeader();

  if (!available) {
    return available;
  }

  const auto currentModal = scene.app_.router().modalRoot();

  if (currentModal != Node<Widget>{} && currentModal != record->layer) {
    return std::unexpected(failure(record->bar, TreeError::WOULD_BLOCK));
  }

  Operating guard(record);

  std::optional<std::size_t> root = group;

  if (group && std::ranges::contains(overflow, *group)) {
    root.reset();
  }

  std::expected<void, TreeError> projected;
  auto edited = tree.edit(record->popup, [&](PopupMenu &popup) {
    projected = project(popup, root, overflow, false, nullptr, root ? std::nullopt : group);
  });

  if (!edited || !projected) {
    return std::unexpected(failure(record->bar, edited ? projected.error() : edited.error()));
  }

  edited = tree.edit(record->bar, [&](MenuBar &bar) {
    bar.state_->selected = selected;
    bar.state_->mnemonicGroup = group;
  });

  if (!edited) {
    return std::unexpected(failure(record->bar, edited.error()));
  }

  auto invalidated = tree.invalidate(record->bar, Invalidation::PAINT);

  if (!invalidated) {
    return std::unexpected(failure(record->bar, invalidated.error()));
  }

  auto isOpen = scene.dialogOpened(record->layer);

  if (!isOpen) {
    return std::unexpected(isOpen.error());
  }

  if (*isOpen) {
    auto popupLayout = tree.invalidate(record->popup, Invalidation::LAYOUT);

    return popupLayout ? std::expected<void, ManagedError>{}
                       : std::unexpected(failure(record->bar, popupLayout.error()));
  }

  auto anchored = scene.dialogAnchor(record->layer, record->bar, DialogPlacement::BELOW_START);

  return anchored ? scene.openDialog(record->layer) : anchored;
}

std::expected<void, ManagedError> MenuBarAccess::dismiss(const std::shared_ptr<MenuBarRecord> &record) {
  if (record->lifetime.expired()) {
    return std::unexpected(failure(record->bar, TreeError::CLOSED));
  }

  if (record->operating) {
    return std::unexpected(failure(record->bar, TreeError::WOULD_BLOCK));
  }

  Operating guard(record);
  record->pending.reset();
  auto &scene = *record->scene;
  auto closed = scene.dismissDialog(record->layer);

  if (!closed || record->lifetime.expired() || scene.closed_) {
    return closed;
  }

  if (!record->armed) {
    return {};
  }

  auto recovered = scene.app_.router().focused();

  if (record->lifetime.expired() || scene.closed_) {
    return recovered ? std::expected<void, ManagedError>{} : std::unexpected(failure(record->bar, recovered.error()));
  }
  const auto ownsReturn = [&] {
    return std::ranges::any_of(scene.app_.router().state_->focusReturns, [&](const auto &saved) {
      return saved->root == record->bar;
    });
  };
  record->armed = ownsReturn();

  if (!recovered) {
    return std::unexpected(failure(record->bar, recovered.error()));
  }

  if (!record->armed) {
    return {};
  }
  auto left = scene.leaveFocusScope(record->bar);

  if (!record->lifetime.expired()) {
    record->armed = ownsReturn();
  }

  return left;
}

std::expected<void, ManagedError> MenuBarAccess::localOpen(const std::shared_ptr<MenuBarRecord> &record,
                                                           std::optional<std::size_t> group) {
  if (record->lifetime.expired()) {
    return std::unexpected(failure(record->bar, TreeError::CLOSED));
  }
  auto &tree = record->scene->app_.tree();
  auto geometry = tree.observeGeometry(record->bar);

  if (!geometry) {
    return std::unexpected(failure(record->bar, geometry.error()));
  }

  if (geometry->geometry.valid) {
    return open(record, group);
  }
  auto revision = tree.inputRevision(record->bar);

  if (!revision) {
    return std::unexpected(failure(record->bar, revision.error()));
  }
  // Only transient missing layout defers local input. Public open and all other
  // admission failures retain their checked errors; this slot owns no callback or queue.
  record->pending = MenuBarRecord::Pending{record->session, *revision, group};

  return {};
}

std::expected<bool, TreeError> MenuBarAccess::preparePending(ManagedScene &scene) try {
  if (scene.menuBars_.empty()) {
    return false;
  }
  const auto lifetime = std::weak_ptr(scene.lifetime_);
  const auto records = scene.menuBars_;

  for (const auto &weak : records) {
    auto current = weak.lock();

    if (!current || !current->pending) {
      continue;
    }
    const auto request = std::exchange(current->pending, std::nullopt);
    const auto before = scene.app_.tree().geometryRevision();

    if (!before) {
      return std::unexpected(before.error());
    }
    auto focused = scene.app_.router().focused();

    if (lifetime.expired() || scene.closed_) {
      return true;
    }

    if (!focused) {
      return std::unexpected(focused.error());
    }
    const auto after = scene.app_.tree().geometryRevision();

    if (!after) {
      return std::unexpected(after.error());
    }
    const bool recapture = *before != *after;
    auto live = record(scene, current->bar);

    if (!live || *live != current || !current->armed || current->session != request->session) {
      if (recapture) {
        return true;
      }

      continue;
    }
    auto &tree = scene.app_.tree();
    const auto modal = scene.app_.router().modalRoot();
    const auto eligible = tree.inputEligible(current->bar);
    const auto revision = tree.inputRevision(current->bar);
    const auto dialog = scene.findDialog(current->layer);

    if (modal != Node<Widget>{} || *focused != current->bar || !eligible || !*eligible || !revision ||
        *revision != request->ownerRevision || !dialog || dialog->menuBar != current->bar ||
        dialog->popupMenu != current->popup || dialog->open) {
      if (recapture) {
        return true;
      }

      continue;
    }
    const auto geometry = tree.observeGeometry(current->bar);

    if (!geometry) {
      continue;
    }

    if (!geometry->geometry.valid) {
      current->pending = request;

      return true;
    }
    bool available{};
    auto read = tree.read(current->bar, [&](const MenuBar &bar) {
      const auto &state = *bar.state_;

      if (state.bounds.empty()) {
        return;
      }

      if (request->group) {
        available = *request->group < state.headers.size() && state.headers[*request->group].visible &&
                    state.headers[*request->group].eligible;
      } else {
        available = std::ranges::any_of(state.tokens, [](const auto &token) {
          return !token.group && token.eligible;
        });
      }
    });

    if (!read || !available) {
      continue;
    }
    auto opened = open(current, request->group);

    if (lifetime.expired() || scene.closed_) {
      return true;
    }

    if (!opened) {
      return std::unexpected(portals::bridge(opened.error()));
    }

    return true;
  }

  return false;
} catch (const std::bad_alloc &) {
  return std::unexpected(TreeError::NO_MEMORY);
}

std::expected<void, ManagedError> MenuBarAccess::switchHeader(const std::shared_ptr<MenuBarRecord> &record,
                                                              int direction) {
  std::optional<std::size_t> next, group;
  auto &tree = record->scene->app_.tree();
  auto read = tree.read(record->bar, [&](const MenuBar &bar) {
    next = bar.state_->next(direction > 0);

    if (next) {
      group = bar.state_->tokens[*next].group;
    }
  });

  return read && next ? open(record, group)
         : read       ? std::expected<void, ManagedError>{}
                      : std::unexpected(failure(record->bar, read.error()));
}

std::expected<void, ManagedError> MenuBarAccess::finishPopup(ManagedScene &scene, Node<Dialog> layer, int direction) {
  auto dialog = scene.findDialog(layer);

  if (!dialog || dialog->menuBar == Node<MenuBar>{}) {
    return {};
  }

  auto current = record(scene, dialog->menuBar);

  return !current    ? std::expected<void, ManagedError>(std::unexpected(current.error()))
         : direction ? switchHeader(*current, direction)
                     : dismiss(*current);
}

std::expected<NodeGeometry, TreeError> MenuBarAccess::anchor(ManagedScene &scene, Node<MenuBar> node) {
  auto observed = scene.app_.tree().observeGeometry(node);

  if (!observed) {
    return std::unexpected(observed.error());
  }

  std::optional<CellRect> local;
  auto read = scene.app_.tree().read(node, [&](const MenuBar &bar) {
    if (bar.state_->selected && *bar.state_->selected < bar.state_->tokens.size()) {
      local = bar.state_->tokens[*bar.state_->selected].bounds;
    }
  });

  if (!read || !local || local->empty()) {
    return std::unexpected(read ? TreeError::INVALID_GEOMETRY : read.error());
  }

  const auto base = observed->geometry.surface.origin();
  const auto x = std::int64_t(base.x) + local->origin().x;
  const auto y = std::int64_t(base.y) + local->origin().y;

  if (x < std::numeric_limits<std::int32_t>::min() || x > std::numeric_limits<std::int32_t>::max() ||
      y < std::numeric_limits<std::int32_t>::min() || y > std::numeric_limits<std::int32_t>::max()) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }
  auto rectangle = CellRect::from({static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)}, local->size());

  if (!rectangle) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  observed->geometry.surface = *rectangle;

  return observed->geometry;
}

std::expected<void, TreeError> MenuBarAccess::prepareBar(ManagedScene &scene, Node<MenuBar> node) {
  auto current = record(scene, node);

  if (!current) {
    return std::unexpected(portals::bridge(current.error()));
  }

  auto ready = ActionAccess::preparePopup(scene, (*current)->popup);

  if (!ready) {
    return std::unexpected(portals::bridge(ready.error()));
  }

  std::vector<MenuBarGroup> metadata(0);
  std::optional<std::size_t> logical;
  auto &tree = scene.app_.tree();
  std::expected<void, TreeError> prepared;
  auto read = tree.edit((*current)->popup, [&](PopupMenu &popup) {
    prepared = groups(popup, metadata);

    if (prepared) {
      logical = logicalGroup(popup);
    }
  });

  if (!read || !prepared) {
    return read ? prepared : read;
  }

  std::optional<std::size_t> root;
  std::vector<std::size_t> overflow(0);
  bool changed{};
  bool hasSelection{};
  read = tree.edit(node, [&](MenuBar &bar) {
    auto &state = *bar.state_;

    for (std::size_t index = 0; index < state.headers.size() && index < metadata.size(); ++index) {
      changed = changed || state.headers[index].visible != metadata[index].visible ||
                state.headers[index].eligible != metadata[index].eligible;
      state.headers[index].visible = metadata[index].visible;
      state.headers[index].eligible = metadata[index].eligible;
    }

    if (changed) {
      prepared = bar.arrange(state.bounds);
    }

    if (logical) {
      for (std::size_t index = 0; index < state.tokens.size(); ++index) {
        if (state.tokens[index].group == logical && state.tokens[index].eligible) {
          state.selected = index;

          break;
        }
      }
    }

    if (state.selected) {
      root = state.tokens[*state.selected].group;
      hasSelection = true;
    }
    try {
      overflow = state.overflowGroups;
    } catch (const std::bad_alloc &) {
      prepared = std::unexpected(TreeError::NO_MEMORY);
    }
  });

  if (!read || !prepared) {
    return read ? prepared : read;
  }

  if (changed) {
    auto invalidated = tree.invalidate(node, Invalidation::LAYOUT);

    if (!invalidated) {
      return invalidated;
    }
  }

  const auto dialog = scene.findDialog((*current)->layer);

  if (!hasSelection && (*current)->armed) {
    if (!scene.preparing_) {
      auto closed = dismiss(*current);

      return closed ? std::expected<void, TreeError>{} : std::unexpected(portals::bridge(closed.error()));
    }
    // Layout can remove the last physical header. Revoke pixels now; focus callbacks wait
    // for the next unguarded prepare, where existing focus-return recovery completes closure.
    if (dialog && dialog->open) {
      dialog->open = false;
      dialog->keepDisabledPicture = false;

      return tree.setVisible(dialog->root, false);
    }
  }

  if (dialog && dialog->open) {
    bool projectedChanged{};
    read = tree.edit((*current)->popup, [&](PopupMenu &popup) {
      // project is a no-op for unchanged source roots and preserves the logical child path otherwise.
      prepared = project(popup, root, overflow, true, &projectedChanged);
    });

    if (!read || !prepared) {
      return read ? prepared : read;
    }

    if (projectedChanged) {
      return tree.invalidate((*current)->popup, Invalidation::LAYOUT);
    }
  }

  return {};
}

std::expected<void, TreeError> MenuBarAccess::prepare(ManagedScene &scene) try {
  if (scene.menuBars_.empty()) {
    return {};
  }
  const auto lifetime = std::weak_ptr(scene.lifetime_);
  const auto records = scene.menuBars_;
  (void)scene.app_.router().modalRoot();

  for (const auto &weak : records) {
    auto current = weak.lock();

    if (!current) {
      continue;
    }
    auto eligible = scene.app_.tree().inputEligible(current->bar);

    if (!eligible && (eligible.error() == TreeError::STALE_NODE || eligible.error() == TreeError::CLOSED)) {
      continue;
    }

    if (!eligible) {
      return std::unexpected(eligible.error());
    }

    if (!*eligible) {
      current->pending.reset();

      if (current->armed) {
        current->armed = false;

        if (!scene.preparing_) {
          auto focused = scene.app_.router().focused();

          if (lifetime.expired()) {
            return {};
          }

          if (!focused) {
            return std::unexpected(focused.error());
          }
        }
      }

      continue;
    }
    auto ready = prepareBar(scene, current->bar);

    if (!ready) {
      return ready;
    }

    if (lifetime.expired()) {
      return {};
    }
  }

  std::erase_if(scene.menuBars_, [](const auto &weak) {
    return weak.expired();
  });

  return {};
} catch (const std::bad_alloc &) {
  return std::unexpected(TreeError::NO_MEMORY);
}

bool MenuBarAccess::hover(const ManagedScene &scene) noexcept {
  return std::ranges::any_of(scene.menuBars_, [](const auto &weak) {
    auto record = weak.lock();

    return record && record->hover;
  });
}

std::expected<bool, TreeError> MenuBarAccess::input(ManagedScene &scene, const InputEvent &event) try {
  if (scene.menuBars_.empty()) {
    return false;
  }
  const auto records = scene.menuBars_;
  const auto lifetime = std::weak_ptr(scene.lifetime_);

  for (const auto &weak : records) {
    auto current = weak.lock();

    if (!current) {
      continue;
    }
    auto &router = scene.app_.router();
    auto modal = router.modalRoot();

    if (modal != Node<Widget>{} && modal != current->layer) {
      current->pending.reset();

      continue;
    }
    auto eligible = scene.app_.tree().inputEligible(current->bar);

    if (!eligible || !*eligible) {
      continue;
    }
    auto isOpen = scene.dialogOpened(current->layer);

    if (!isOpen) {
      return std::unexpected(portals::bridge(isOpen.error()));
    }
    auto focused = router.focused();
    // Recovery can notify arbitrary focus callbacks, including scene destruction or
    // removal/replacement of the bar. No pre-callback observation qualifies a later borrow.
    if (lifetime.expired() || scene.closed_) {
      return true;
    }

    if (!focused) {
      return std::unexpected(focused.error());
    }
    auto live = record(scene, current->bar);

    if (!live || *live != current) {
      continue;
    }
    modal = router.modalRoot();

    if (modal != Node<Widget>{} && modal != current->layer) {
      current->pending.reset();

      continue;
    }
    eligible = scene.app_.tree().inputEligible(current->bar);
    const auto dialog = scene.findDialog(current->layer);

    if (!eligible || !*eligible || !dialog || dialog->menuBar != current->bar || dialog->popupMenu != current->popup) {
      current->pending.reset();

      continue;
    }
    isOpen = dialog->open;

    if (current->armed && !*isOpen && *focused != current->bar) {
      current->armed = false;
      current->pending.reset();
      // An application-owned focus change ends this activation without moving focus back.
      std::erase_if(router.state_->focusReturns, [&](const auto &saved) {
        return saved->root == current->bar;
      });
    }

    std::optional<std::size_t> selected, group;
    bool handle{}, close{}, navigation{}, endpoint{};
    int direction{};
    auto geometry = scene.app_.tree().observeGeometry(current->bar);

    if (!geometry) {
      continue;
    }

    if (*isOpen && std::holds_alternative<MouseInputEvent>(event)) {
      const auto &mouse = std::get<MouseInputEvent>(event);
      const auto popupGeometry = scene.app_.tree().observeGeometry(current->popup);

      if (!popupGeometry || !popupGeometry->geometry.valid) {
        continue;
      }
      const CellPoint point{mouse.column, mouse.row};

      if (popupGeometry->geometry.clip.contains(point) && popupGeometry->geometry.surface.contains(point)) {
        const auto origin = popupGeometry->geometry.surface.origin();
        bool covered{};
        auto read = scene.app_.tree().read(current->popup, [&](const PopupMenu &popup) {
          covered = opaqueHit(popup, {point.x - origin.x, point.y - origin.y});
        });

        if (!read) {
          continue;
        }

        if (covered) {
          continue;
        }
      }
    }
    auto edited = scene.app_.tree().edit(current->bar, [&](MenuBar &bar) {
      auto &state = *bar.state_;

      if (const auto *mouse = std::get_if<MouseInputEvent>(&event)) {
        const bool press = mouse->button == MouseButton::LEFT && mouse->action == MouseAction::PRESS;
        const bool move =
          *isOpen && current->hover && mouse->button == MouseButton::NO_BUTTON && mouse->action == MouseAction::MOVE;
        const CellPoint absolute{mouse->column, mouse->row};

        if ((!press && !move) || !geometry->visible || !geometry->geometry.valid ||
            !geometry->geometry.clip.contains(absolute)) {
          return;
        }
        const CellPoint local{mouse->column - geometry->geometry.surface.origin().x,
                              mouse->row - geometry->geometry.surface.origin().y};

        for (std::size_t index = 0; index < state.tokens.size(); ++index) {
          if (state.tokens[index].eligible && state.tokens[index].bounds.contains(local)) {
            if (move && state.selected == index) {
              return;
            }
            selected = index;
            group = state.tokens[index].group;
            close = press && *isOpen && state.selected == index;
            handle = true;

            break;
          }
        }

        return;
      }

      if (!current->armed || *isOpen) {
        return;
      }
      KeyEvent decoded;
      const auto *key = std::get_if<KeyEvent>(&event);

      if (const auto *text = std::get_if<TextInputEvent>(&event)) {
        decoded = {InputKey::CHARACTER, text->scalar, text->modifiers, KeyAction::PRESS};
        key = &decoded;
      }

      if (!key || key->action == KeyAction::RELEASE || key->modifiers.control || key->modifiers.alt ||
          key->modifiers.super) {
        return;
      }
      switch (key->key) {
      case InputKey::LEFT:
        direction = -1;
        navigation = true;

        break;
      case InputKey::RIGHT:
        direction = 1;
        navigation = true;

        break;
      case InputKey::HOME:
        direction = 1;
        navigation = endpoint = true;

        break;
      case InputKey::END:
        direction = -1;
        navigation = endpoint = true;

        break;
      case InputKey::ESCAPE:
        close = key->action == KeyAction::PRESS;
        handle = true;

        break;
      case InputKey::TAB:
        close = handle = true;

        break;
      case InputKey::DOWN:
      case InputKey::ENTER:
        if (key->action == KeyAction::PRESS && state.selected) {
          selected = state.selected;
          group = state.tokens[*selected].group;
          handle = true;
        }

        break;
      case InputKey::CHARACTER:
        if (key->action != KeyAction::PRESS) {
          break;
        }

        if (key->scalar == U' ' && state.selected) {
          selected = state.selected;
          group = state.tokens[*selected].group;
          handle = true;

          break;
        }
        {
          std::size_t matches{};
          std::optional<std::size_t> firstMatch, nextMatch;
          const auto previous = state.mnemonicGroup ? state.mnemonicGroup : bar.selectedIndex();

          for (std::size_t index = 0; index < state.headers.size(); ++index) {
            const auto &header = state.headers[index];

            if (header.visible && header.eligible && header.mnemonic &&
                folded(*header.mnemonic) == folded(key->scalar)) {
              ++matches;

              if (!firstMatch) {
                firstMatch = index;
              }

              if ((!previous || index > *previous) && !nextMatch) {
                nextMatch = index;
              }
            }
          }

          if (matches) {
            group = nextMatch ? nextMatch : firstMatch;
            state.mnemonicGroup = group;

            for (std::size_t index = 0; index < state.tokens.size(); ++index) {
              if (state.tokens[index].group == group ||
                  (!state.tokens[index].group && std::ranges::contains(state.overflowGroups, *group))) {
                state.selected = index;

                break;
              }
            }

            if (matches == 1) {
              selected = state.selected;
            }
            handle = true;
          }
        }

        break;
      default:
        break;
      }

      if (navigation) {
        state.selected = state.next(direction > 0, endpoint);
        state.mnemonicGroup.reset();
        handle = true;
      }
    });

    if (!edited) {
      return std::unexpected(edited.error());
    }

    if (!handle) {
      continue;
    }
    std::expected<void, ManagedError> result;

    if (close) {
      result = dismiss(current);
    } else if (selected) {
      result = localOpen(current, group);
    } else {
      auto invalidated = scene.app_.tree().invalidate(current->bar, Invalidation::PAINT);

      if (!invalidated) {
        return std::unexpected(invalidated.error());
      }
    }

    if (lifetime.expired()) {
      return true;
    }

    if (!result) {
      return std::unexpected(portals::bridge(result.error()));
    }

    if (const auto *key = std::get_if<KeyEvent>(&event); key && key->key == InputKey::TAB && close) {
      auto traversed = router.traverse(key->modifiers.shift);

      if (!traversed) {
        return std::unexpected(traversed.error());
      }
    }

    return true;
  }

  return false;
} catch (const std::bad_alloc &) {
  return std::unexpected(TreeError::NO_MEMORY);
}

std::expected<void, ManagedError> MenuBarAccess::mount(ManagedScene &scene, Node<MenuBar> bar, Node<PopupMenu> popup) {
  auto record = std::make_shared<MenuBarRecord>();
  record->scene = &scene;
  record->lifetime = scene.lifetime_;
  record->bar = bar;
  record->popup = popup;
  auto read = scene.app_.tree().read(popup, [&](const PopupMenu &menu) {
    record->layer = menu.dialogRoot();
  });

  if (!read) {
    return std::unexpected(failure(bar, read.error(), ManagedPhase::MOUNT));
  }
  auto scope = scene.focusScope(bar);

  if (!scope) {
    return scope;
  }
  auto bound = scene.app_.router().bind(bar, [record](MenuBar &, const RoutedEvent &event) {
    return routed(record, event);
  });

  if (!bound) {
    return std::unexpected(failure(bar, bound.error(), ManagedPhase::BIND));
  }
  scene.find(bar)->binding = std::move(*bound);
  auto edited = scene.app_.tree().edit(bar, [&](MenuBar &widget) {
    record->hover = widget.state_->options.switchOnHover;
    widget.state_->record = record;
  });

  if (!edited) {
    return std::unexpected(failure(bar, edited.error(), ManagedPhase::MOUNT));
  }
  scene.findDialog(record->layer)->menuBar = bar;
  scene.menuBars_.push_back(record);
  auto companion = Access::choiceCompanion(scene, bar, record->layer);

  if (!companion) {
    return companion;
  }
  auto prepared = prepareBar(scene, bar);

  return prepared ? std::expected<void, ManagedError>{}
                  : std::unexpected(failure(bar, prepared.error(), ManagedPhase::MOUNT));
}

EventReply MenuBarAccess::routed(const std::shared_ptr<MenuBarRecord> &record, const RoutedEvent &event) {
  if (record->lifetime.expired() || record->armed) {
    return EventReply::IGNORED;
  }

  KeyEvent key;

  if (const auto *action = std::get_if<ActionEvent>(&event)) {
    key.modifiers = action->modifiers;
    key.action = action->keyAction;
    switch (action->action) {
    case portals::Action::ACTIVATE:
      key.key = InputKey::ENTER;

      break;
    case portals::Action::MOVE_DOWN:
      key.key = InputKey::DOWN;

      break;
    case portals::Action::MOVE_LEFT:
      key.key = InputKey::LEFT;

      break;
    case portals::Action::MOVE_RIGHT:
      key.key = InputKey::RIGHT;

      break;
    case portals::Action::MOVE_HOME:
      key.key = InputKey::HOME;

      break;
    case portals::Action::MOVE_END:
      key.key = InputKey::END;

      break;
    default:
      return EventReply::IGNORED;
    }
  } else if (const auto *raw = std::get_if<KeyEvent>(&event)) {
    key = *raw;
  } else if (const auto *text = std::get_if<TextInputEvent>(&event)) {
    key = {InputKey::CHARACTER, text->scalar, text->modifiers, KeyAction::PRESS};
  } else {
    return EventReply::IGNORED;
  }

  if (key.action == KeyAction::RELEASE || key.modifiers.control || key.modifiers.alt || key.modifiers.super) {
    return EventReply::IGNORED;
  }
  const bool navigation =
    key.key == InputKey::LEFT || key.key == InputKey::RIGHT || key.key == InputKey::HOME || key.key == InputKey::END;
  bool candidate =
    navigation || ((key.key == InputKey::DOWN || key.key == InputKey::ENTER) && key.action == KeyAction::PRESS);

  if (key.key == InputKey::CHARACTER && key.action == KeyAction::PRESS) {
    candidate = key.scalar == U' ';
    auto read = record->scene->app_.tree().read(record->bar, [&](const MenuBar &bar) {
      candidate =
        candidate || std::ranges::any_of(bar.state_->headers, [&](const auto &header) {
          return header.visible && header.eligible && header.mnemonic && folded(*header.mnemonic) == folded(key.scalar);
        });
    });

    if (!read) {
      return EventReply::IGNORED;
    }
  }

  if (!candidate) {
    return EventReply::IGNORED;
  }

  auto active = activate(record);

  if (record->lifetime.expired()) {
    return EventReply::HANDLED;
  }

  if (!active) {
    record->scene->remember(active.error());

    return EventReply::HANDLED;
  }
  auto result = input(*record->scene, InputEvent(key));

  if (!result && !record->lifetime.expired()) {
    record->scene->remember(failure(record->bar, result.error()));
  }

  return EventReply::HANDLED;
}

Description<MenuBar> menuBarRecipe(std::span<const PopupEntry> groups, MenuBarOptions options, ControlStyle style,
                                   SizePolicy policy) {
  struct Cold {
    std::vector<PopupEntry> entries = std::vector<PopupEntry>(0);
    std::shared_ptr<Description<PopupMenu>> declarations;
    std::optional<TreeError> failure;
  };

  auto cold = std::make_shared<Cold>();
  auto valid = validateMenuBarEntries(groups, options, {});

  if (!valid) {
    cold->failure = valid.error();
  } else {
    cold->entries.assign(groups.begin(), groups.end());
    cold->declarations =
      std::make_shared<Description<PopupMenu>>(popupMenuRecipe(groups, options.popup, {}, DEFAULT_MENU_POLICY));
  }

  auto recipe = Access::cold<MenuBar>([cold, options, style,
                                       policy](ManagedScene &scene, Node<Widget> parent,
                                               MountContext &context) -> std::expected<Node<MenuBar>, ManagedError> {
    if (cold->failure) {
      return std::unexpected(failure(parent, *cold->failure, ManagedPhase::MOUNT));
    }
    auto valid = validateMenuBarEntries(cold->entries, options, scene.widthPolicy());

    if (!valid) {
      return std::unexpected(failure(parent, valid.error(), ManagedPhase::MOUNT));
    }
    auto empty = GraphemeText::from("", scene.widthPolicy());

    if (!empty) {
      return std::unexpected(failure(parent, TreeError::INVALID_ARGUMENT, ManagedPhase::MOUNT));
    }
    auto root = scene.emplace<MenuBar>(parent, std::move(*empty), std::span<const PopupEntry>(cold->entries), options,
                                       style, policy);

    if (!root) {
      return root;
    }

    if (context.root == Node<Widget>{}) {
      context.root = *root;
    }
    context.finalize.push_back([&scene, &context, root = *root, cold, options]() -> std::expected<void, ManagedError> {
      auto host = Access::choiceLayerHost(scene, root);

      if (!host) {
        return std::unexpected(host.error());
      }
      auto companion =
        Access::mount(popupMenuRecipe(cold->entries, options.popup, {}, DEFAULT_MENU_POLICY), scene, *host, context);

      if (!companion) {
        return std::unexpected(companion.error());
      }

      return MenuBarAccess::mount(scene, root, *companion);
    });
    auto styled = scene.style(*root, StyleTarget{.type = "MenuBar", .classes = {"menu-bar"}, .control = true});

    return styled ? root : std::unexpected(styled.error());
  });

  return Access::choiceHost(std::move(recipe), false);
}
} // namespace portals::ui::detail
