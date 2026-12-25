// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "dialog_state.hpp"
#include "managed_error_helpers.hpp"
#include "menu_bar_state.hpp"
#include "message_box_state.hpp"
#include <portals/ui_description.hpp>

#include <algorithm>
#include <limits>

namespace portals::detail {
struct TooltipRecord {
  Node<Widget> anchor;
  Node<Dialog> layer;
  TooltipOptions options;
  Subscription timer;
  std::uint64_t revision{};
  bool hovered{};
  bool interested{};
  bool due{};
  std::optional<PassiveDialogGeometry> opening;
};

struct TooltipStore {
  std::vector<std::shared_ptr<TooltipRecord>> records = std::vector<std::shared_ptr<TooltipRecord>>(0);
  std::optional<CellPoint> pointer;
  std::vector<std::shared_ptr<TooltipRecord>> openings = std::vector<std::shared_ptr<TooltipRecord>>(0);
  bool preparing{};
};
} // namespace portals::detail

namespace portals {
bool ManagedScene::requiresHoverMotion() const noexcept {
  return static_cast<bool>(tooltips_) || ui::detail::MenuBarAccess::hover(*this);
}

std::expected<void, TreeError> ManagedScene::removeTooltips(Node<Widget> root) {
  auto store = tooltips_;

  if (!store) {
    return {};
  }

  for (const auto &record : store->records) {
    if (app_.router().within(root, record->anchor) && !app_.router().within(root, record->layer)) {
      auto removed = app_.tree().remove(record->layer);

      if (!removed && !retired(removed.error())) {
        return removed;
      }
    }
  }

  std::erase_if(store->records, [&](const auto &record) {
    return app_.router().within(root, record->anchor);
  });

  if (store->records.empty()) {
    tooltips_.reset();
  }

  return {};
}

std::expected<void, ManagedError> ManagedScene::tooltip(Node<Widget> node, std::string_view text,
                                                        TooltipOptions options) {
  auto allowed = boundary(ManagedPhase::BIND, node);

  if (!allowed) {
    return allowed;
  }

  if (!find(node) || options.delay.count() < 0 || options.maximumWidth <= 0) {
    return std::unexpected(error(ManagedPhase::BIND, node, TreeError::INVALID_ARGUMENT));
  }

  if (text.empty()) {
    return {};
  }

  if (!dialogs_ || dialogs_->retired || !app_.router().within(dialogs_->root, node)) {
    return std::unexpected(error(ManagedPhase::BIND, node, TreeError::INVALID_ARGUMENT));
  }

  if (tooltips_ && std::ranges::any_of(tooltips_->records, [node](const auto &record) {
        return record->anchor == node;
      })) {
    return std::unexpected(error(ManagedPhase::BIND, node, TreeError::INVALID_ARGUMENT));
  }

  Node<Dialog> layer;

  const auto failed = [&](ManagedError failure) -> std::expected<void, ManagedError> {
    if (layer != Node<Dialog>{}) {
      auto cleanup = remove(layer);

      if (!cleanup) {
        failure.cleanup = bridge(cleanup.error());
      }
    }

    return std::unexpected(std::move(failure));
  };

  try {
    auto source = GraphemeText::from(text, widthPolicy());

    if (!source) {
      auto failure = error(ManagedPhase::BIND, node, TreeError::INVALID_ARGUMENT);

      failure.text = source.error();

      return std::unexpected(std::move(failure));
    }

    auto store = tooltips_ ? tooltips_ : std::make_shared<detail::TooltipStore>();
    auto record = std::make_shared<detail::TooltipRecord>();

    store->records.reserve(store->records.size() + 1);
    store->openings.reserve(store->records.size() + 1);
    record->anchor = node;
    record->options = options;

    DialogOptions geometry;

    geometry.mode = DialogMode::NON_MODAL;
    geometry.placement = DialogPlacement::BELOW_START;
    geometry.maximumPanelSize = {options.maximumWidth, std::numeric_limits<std::int32_t>::max()};
    geometry.anchorGap = 0;
    geometry.viewportMargin = 0;
    geometry.closeOnEscape = false;
    geometry.frame.glyphs = PrimitiveGlyphs::ASCII;

    auto root = emplace<Dialog>(dialogs_->root, geometry);

    if (!root) {
      return std::unexpected(root.error());
    }

    layer = *root;

    auto panel = makeDialogPanel(layer, geometry.frame);

    if (!panel) {
      return failed(panel.error());
    }

    auto paragraph = emplace<detail::MessageParagraph>(*panel, std::move(*source), TextLimits{}.max_graphemes);

    if (!paragraph) {
      return failed(paragraph.error());
    }

    auto styled = style(*panel, StyleTarget{.type = "Tooltip", .classes = {"tooltip"}});

    if (!styled) {
      return failed(styled.error());
    }

    styled = style(*paragraph, StyleTarget{.type = "Tooltip", .classes = {"tooltip-text"}});

    if (!styled) {
      return failed(styled.error());
    }

    auto registered = dialog(layer, *panel, *paragraph);

    if (!registered) {
      return failed(registered.error());
    }

    auto dialogRecord = findDialog(layer);

    dialogRecord->passive = true;

    auto anchored = dialogAnchor(layer, node, DialogPlacement::BELOW_START);

    if (!anchored) {
      return failed(anchored.error());
    }

    record->layer = layer;
    store->records.push_back(std::move(record));
    tooltips_ = std::move(store);

    return {};
  } catch (const std::bad_alloc &) {
    return failed(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
  }
}

std::expected<void, TreeError> ManagedScene::tooltipInput(const InputEvent &event) {
  if (tooltips_) {
    if (const auto *mouse = std::get_if<MouseInputEvent>(&event)) {
      tooltips_->pointer = CellPoint{mouse->column, mouse->row};
    }
  }

  return prepareTooltips();
}

std::expected<void, TreeError> ManagedScene::prepareTooltips() {
  auto store = tooltips_;

  if (!store || closed_) {
    return {};
  }

  if (store->preparing) {
    return std::unexpected(TreeError::WOULD_BLOCK);
  }

  struct Preparing {
    std::shared_ptr<detail::TooltipStore> store;

    ~Preparing() {
      for (const auto &record : store->openings) {
        record->opening.reset();
      }

      store->openings.clear();
      store->preparing = false;
    }
  } preparing{store};

  store->preparing = true;
  const auto life = std::weak_ptr<const void>(lifetime_);
  auto focus = app_.router().focused();

  if (life.expired()) {
    return std::unexpected(TreeError::CLOSED);
  }

  if (!focus) {
    return std::unexpected(focus.error());
  }

  const auto focusGeneration = app_.router().focusGeneration();
  const auto pointer = store->pointer;

  for (std::size_t index = 0; index < store->records.size();) {
    auto record = store->records[index];
    auto eligible = app_.tree().inputEligible(record->anchor);
    auto layer = findDialog(record->layer);

    if ((!eligible && retired(eligible.error())) || !layer || layer->retired) {
      record->timer = {};

      if (layer && !layer->retired) {
        auto removed = remove(record->layer);

        if (!removed) {
          return std::unexpected(bridge(removed.error()));
        }

        if (life.expired() || closed_) {
          return {};
        }
      }

      store->records.erase(store->records.begin() + static_cast<std::ptrdiff_t>(index));
      continue;
    }

    if (!eligible) {
      return std::unexpected(eligible.error());
    }

    auto revision = app_.tree().inputRevision(record->anchor);

    if (!revision) {
      return std::unexpected(revision.error());
    }

    bool hovered{};

    if (store->pointer && *eligible) {
      auto geometry = app_.tree().observeGeometry(record->anchor);

      if (!geometry) {
        return std::unexpected(geometry.error());
      }

      hovered = geometry->visible && geometry->geometry.surface.contains(*store->pointer) &&
                geometry->geometry.clip.contains(*store->pointer);

      if (hovered && geometry->geometry.valid) {
        auto hit = app_.router().hitTest(*store->pointer);

        if (!hit) {
          return std::unexpected(hit.error());
        }

        hovered = app_.router().within(record->anchor, *hit);
      } else if (!geometry->geometry.valid) {
        // Preserve established hover through a pending layout, using the last bounded rectangle.
        hovered = hovered && record->hovered;
      }
    }

    record->hovered = hovered;

    const bool interested = *eligible && (hovered || app_.router().within(record->anchor, *focus)) &&
                            app_.router().dialogEligible(record->anchor);
    const bool revoked = record->interested && record->revision != *revision;

    if ((!interested || revoked) && record->interested) {
      record->timer = {};
      record->due = false;
      record->interested = false;

      if (layer->open) {
        auto hidden = dismissDialog(record->layer);

        if (!hidden) {
          return std::unexpected(bridge(hidden.error()));
        }

        if (life.expired() || closed_) {
          return {};
        }
      }
    }

    if (interested && !record->interested) {
      const auto now = app_.now();
      const auto delay = static_cast<SchedulerTime>(record->options.delay.count());

      if (delay > std::numeric_limits<SchedulerTime>::max() - now) {
        return std::unexpected(TreeError::INVALID_ARGUMENT);
      }

      auto timer = app_.tree().at(record->anchor, now + delay, [weak = std::weak_ptr(record)](Widget &) {
        if (auto live = weak.lock()) {
          live->due = true;
        }
      });

      if (!timer) {
        return std::unexpected(timer.error());
      }

      record->timer = std::move(*timer);
      record->revision = *revision;
      record->interested = true;
    }

    ++index;
  }

  if (store->records.empty()) {
    tooltips_.reset();
    return {};
  }

  if (app_.router().focusGeneration() != focusGeneration || store->pointer != pointer) {
    // Focus/hover changes resume against fresh interest during the already requested frame or next service.
    return {};
  }

  try {
    // Binding reserved the candidate owners; due-time preparation adds no allocation.
    if (store->openings.capacity() < store->records.size()) {
      return std::unexpected(TreeError::NO_MEMORY);
    }

    if (life.expired() || closed_ || tooltips_ != store) {
      return {};
    }

    auto host = dialogs_;

    if (!host || host->retired) {
      return {};
    }

    auto revision = app_.tree().geometryRevision();
    auto hostGeometry = app_.tree().observeGeometry(host->root);

    if (!revision || !hostGeometry) {
      return std::unexpected(revision ? hostGeometry.error() : revision.error());
    }

    if (!hostGeometry->geometry.valid) {
      return {};
    }

    const auto inputGeneration = app_.tree().inputGeneration();

    if (!inputGeneration || !focusGeneration) {
      return std::unexpected(TreeError::IDENTITY_EXHAUSTED);
    }

    for (const auto &record : store->records) {
      auto layer = findDialog(record->layer);

      if (!record->interested || !record->due || !layer || layer->open) {
        continue;
      }

      auto anchor = app_.tree().observeGeometry(record->anchor);
      auto anchorRevision = app_.tree().inputRevision(record->anchor);

      if (!anchor || !anchorRevision) {
        return std::unexpected(anchor ? anchorRevision.error() : anchor.error());
      }

      // Clipped or pending anchors stay due without a new timer or redraw request.
      if (!anchor->visible || !anchor->geometry.valid ||
          anchor->geometry.surface.intersection(anchor->geometry.clip).empty()) {
        continue;
      }

      record->opening = detail::PassiveDialogGeometry{.host = host->root,
                                                      .layer = record->layer,
                                                      .anchor = record->anchor,
                                                      .placement = layer->options.placement,
                                                      .store = store.get(),
                                                      .hostGeometry = hostGeometry->geometry,
                                                      .anchorGeometry = anchor->geometry,
                                                      .anchorVisible = anchor->visible,
                                                      .pointer = pointer,
                                                      .anchorInputRevision = *anchorRevision,
                                                      .geometryRevision = *revision,
                                                      .inputGeneration = inputGeneration,
                                                      .focusGeneration = focusGeneration};
      store->openings.push_back(record);
    }

    auto currentRevision = app_.tree().geometryRevision();

    if (!currentRevision || *currentRevision != *revision) {
      return std::unexpected(currentRevision ? TreeError::WOULD_BLOCK : currentRevision.error());
    }

    auto expectedRevision = *revision;
    auto expectedInput = inputGeneration;

    for (std::size_t index = 0; index < store->openings.size(); ++index) {
      // Copy both owners and values before an admission can invoke callbacks or reallocate binding storage.
      auto record = store->openings[index];
      auto geometry = *record->opening;

      geometry.geometryRevision = expectedRevision;
      geometry.inputGeneration = expectedInput;

      auto allowed = boundary(ManagedPhase::INPUT, record->layer);

      if (!allowed) {
        return std::unexpected(bridge(allowed.error()));
      }

      auto shown = dialogCommand(record->layer, true, DialogDismissReason::PROGRAMMATIC, &geometry);

      if (!shown) {
        return std::unexpected(bridge(shown.error()));
      }

      if (life.expired() || closed_) {
        return {};
      }

      // Only the protected publication advances these witnesses, never returned user callbacks.
      expectedRevision = geometry.geometryRevision;
      expectedInput = geometry.inputGeneration;
    }
  } catch (const std::bad_alloc &) {
    return std::unexpected(TreeError::NO_MEMORY);
  }

  return {};
}

bool ManagedScene::tooltipGeometryCurrent(const detail::PassiveDialogGeometry &geometry) const noexcept {
  if (!tooltips_ || tooltips_.get() != geometry.store || tooltips_->pointer != geometry.pointer ||
      app_.router().focusGeneration() != geometry.focusGeneration ||
      app_.tree().inputGeneration() != geometry.inputGeneration) {
    return false;
  }

  return std::ranges::any_of(tooltips_->records, [&](const auto &record) {
    return record->anchor == geometry.anchor && record->layer == geometry.layer && record->interested && record->due &&
           record->revision == geometry.anchorInputRevision;
  });
}
} // namespace portals

namespace portals::ui::detail {
std::expected<void, ManagedError> Access::attachTooltip(ManagedScene &scene, Node<Widget> node,
                                                        const portals::detail::TooltipSpec &spec,
                                                        MountContext &context) {
  auto layer = std::make_shared<Node<Dialog>>();
  auto life = std::weak_ptr<const void>(scene.lifetime_);

  // Stage rollback storage before attaching a sibling outside the ordinary recipe subtree.
  context.rollback.push_back([&scene, life, layer] {
    if (life.expired() || *layer == Node<Dialog>{}) {
      return;
    }

    (void)scene.remove(*layer);

    if (auto store = scene.tooltips_) {
      std::erase_if(store->records, [&](const auto &record) {
        return record->layer == *layer;
      });

      if (store->records.empty()) {
        scene.tooltips_.reset();
      }
    }
  });

  auto result = scene.tooltip(node, spec.text, spec.options);

  if (result && !spec.text.empty()) {
    *layer = scene.tooltips_->records.back()->layer;
  }

  if (!result && !result.error().sceneResource) {
    result.error().sceneResource = spec.source;
  }

  return result;
}
} // namespace portals::ui::detail
