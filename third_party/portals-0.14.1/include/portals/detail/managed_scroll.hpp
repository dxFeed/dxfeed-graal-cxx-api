// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

namespace portals {
class KeyHints;
class DocumentView;
class MixedDocumentView;

template <class T, class... Args>
  requires std::derived_from<T, Widget>
std::expected<Node<T>, ManagedError> ManagedScene::emplaceConfigured(Node<Widget> parent,
                                                                     std::optional<bool> scrollWriter, Args &&...args) {
  auto allowed = boundary(ManagedPhase::MOUNT, parent);

  if (!allowed) {
    return std::unexpected(allowed.error());
  }

  if (parent != root_ && !find(parent)) {
    return std::unexpected(error(ManagedPhase::MOUNT, parent, TreeError::INVALID_ARGUMENT));
  }

  if (entries_.size() >= options_.maxNodes) {
    return std::unexpected(error(ManagedPhase::MOUNT, parent, TreeError::NODE_LIMIT));
  }

  auto node = app_.tree().emplaceChecked<T>(parent, std::forward<Args>(args)...);

  if (!node) {
    return std::unexpected(error(ManagedPhase::MOUNT, parent, node.error()));
  }

  if constexpr (std::same_as<T, Spacer> || std::same_as<T, Spacing>) {
    bool validParent{};
    bool validValue{};
    auto parentRead = app_.tree().read(parent, [&](const Widget &widget) {
      validParent = dynamic_cast<const LinearLayout *>(&widget) != nullptr;
    });
    auto valueRead = app_.tree().read(*node, [&](const T &widget) {
      if constexpr (std::same_as<T, Spacer>) {
        validValue = widget.weight() > 0;
      } else {
        validValue = widget.cells() >= 0;
      }
    });

    if (!parentRead || !valueRead || !validParent || !validValue) {
      return rollback(*node, !parentRead  ? parentRead.error()
                             : !valueRead ? valueRead.error()
                                          : TreeError::INVALID_ARGUMENT);
    }
  }

  try {
    auto entry = std::make_shared<Entry>();

    entry->node = *node;

    if constexpr (std::derived_from<T, Control> || std::derived_from<T, LineEdit> || std::same_as<T, Password> ||
                  std::same_as<T, Border> || std::same_as<T, Gauge> || std::same_as<T, Spinner> ||
                  std::same_as<T, ScrollArea> || std::same_as<T, ScrollBar> || std::same_as<T, Grid> ||
                  std::same_as<T, StatusBar> || std::same_as<T, RadioGroup> || std::same_as<T, SpinBox> ||
                  std::derived_from<T, ScrollArea> || std::same_as<T, MixedDocumentView>) {
      const char *type = "Control";

      if constexpr (std::same_as<T, Label>) {
        type = "Label";
      } else if constexpr (std::same_as<T, Button>) {
        type = "Button";
      } else if constexpr (std::same_as<T, Menu>) {
        type = "Menu";
      } else if constexpr (std::same_as<T, CheckBox>) {
        type = "CheckBox";
      } else if constexpr (std::same_as<T, SpinBox>) {
        type = "SpinBox";
      } else if constexpr (std::same_as<T, Slider>) {
        type = "Slider";
      } else if constexpr (std::same_as<T, MaskedInput>) {
        type = "MaskedInput";
      } else if constexpr (std::same_as<T, LineEdit>) {
        type = "LineEdit";
      } else if constexpr (std::same_as<T, Password>) {
        type = "Password";
      } else if constexpr (std::same_as<T, KeyHints>) {
        type = "KeyHints";
      } else if constexpr (std::same_as<T, Border>) {
        type = "Border";
      } else if constexpr (std::same_as<T, Gauge>) {
        type = "Gauge";
      } else if constexpr (std::same_as<T, Spinner>) {
        type = "Spinner";
      } else if constexpr (std::same_as<T, DocumentView>) {
        type = "DocumentView";
      } else if constexpr (std::same_as<T, MixedDocumentView>) {
        type = "MixedDocumentView";
      } else if constexpr (std::same_as<T, LogView>) {
        type = "LogView";
      } else if constexpr (std::derived_from<T, ScrollArea>) {
        type = "ScrollArea";
      } else if constexpr (std::same_as<T, ScrollBar>) {
        type = "ScrollBar";
      } else if constexpr (std::same_as<T, Grid>) {
        type = "Grid";
      } else if constexpr (std::same_as<T, RadioGroup>) {
        type = "RadioGroup";
      } else if constexpr (std::same_as<T, StatusBar>) {
        type = "StatusBar";
      }

      entry->target = std::make_shared<StyleTarget>(StyleTarget{
        .type = type,
        .control = std::same_as<T, RadioGroup> || std::derived_from<T, Control> || std::derived_from<T, LineEdit> ||
                   std::same_as<T, Password> || std::same_as<T, MixedDocumentView>});
      if constexpr (std::same_as<T, MaskedInput>) {
        entry->target->baseTypes.emplace_back("LineEdit");
      }
      entry->stylePending = true;
      stylesDirty_ = true;
    }

    if constexpr (std::derived_from<T, Control>) {
      entry->sync = [this, node = *node](Node<Widget> focused) {
        return syncControl(app_.tree(), node, focused);
      };
    } else if constexpr (std::same_as<T, RadioGroup>) {
      entry->sync = [this, node = *node](Node<Widget> focused) {
        return syncRadioGroup(app_.tree(), node, focused);
      };
    } else if constexpr (std::same_as<T, StatusBar>) {
      entry->sync = [this, node = *node](Node<Widget>) {
        return syncStatusBar(app_.tree(), node);
      };
    } else if constexpr (std::same_as<T, Border>) {
      entry->sync = [this, node = *node](Node<Widget> focused) {
        return syncBorder(app_.tree(), node, focused);
      };
    } else if constexpr (std::same_as<T, Gauge>) {
      entry->sync = [this, node = *node](Node<Widget>) {
        return syncGauge(app_.tree(), node);
      };
    }

    if constexpr (std::derived_from<T, ScrollArea> || std::same_as<T, ScrollBar>) {
      auto configured = [&] {
        if constexpr (std::derived_from<T, ScrollArea>) {
          return attachScroll(entry, Node<ScrollArea>(*node), scrollWriter.value_or(true));
        } else {
          return attachScroll(entry, *node, scrollWriter.value_or(true));
        }
      }();
      if (!configured) {
        return rollback(*node, configured.error());
      }
    } else if constexpr (std::same_as<T, Grid>) {
      auto configured = attachScroll(entry, Node<Widget>(*node), true);
      if (!configured) {
        return rollback(*node, configured.error());
      }
    }

    entries_.push_back(entry);
    publishScroll(entry);

    return *node;
  } catch (const std::bad_alloc &) {
    pruneScroll();
    return rollback(*node, TreeError::NO_MEMORY);
  } catch (...) {
    pruneScroll();
    return rollback(*node, TreeError::CALLBACK_FAILED);
  }
}

} // namespace portals
