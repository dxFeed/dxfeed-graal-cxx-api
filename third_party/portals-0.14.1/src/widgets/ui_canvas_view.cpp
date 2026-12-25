// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/ui_canvas_view.hpp>
#include <portals/ui_scene.hpp>

namespace portals::ui::detail {
std::expected<Node<CanvasView>, ManagedError>
SceneAccess::canvasView(ManagedScene &owner, Node<Widget> parent, FrameConsumer &&consumer, CanvasViewOptions options) {
  auto allowed = owner.boundary(ManagedPhase::MOUNT, parent);

  if (!allowed) {
    return std::unexpected(allowed.error());
  }

  if (parent != owner.root_ && !owner.find(parent)) {
    return std::unexpected(ManagedScene::error(ManagedPhase::MOUNT, parent, TreeError::INVALID_ARGUMENT));
  }

  if (owner.entries_.size() >= owner.options_.maxNodes) {
    return std::unexpected(ManagedScene::error(ManagedPhase::MOUNT, parent, TreeError::NODE_LIMIT));
  }

  try {
    // Reserve managed registration before accepting the move-only consumer. The
    // application factory owns its own attachment admission and node rollback.
    auto entry = std::make_shared<ManagedScene::Entry>();

    entry->target = std::make_shared<StyleTarget>(StyleTarget{.type = "CanvasView"});
    owner.entries_.reserve(owner.entries_.size() + 1);

    auto node = owner.app_.canvasView(parent, std::move(consumer), std::move(options));

    if (!node) {
      return std::unexpected(std::visit(
        [&](const auto &cause) -> ManagedError {
          using Cause = std::remove_cvref_t<decltype(cause)>;

          if constexpr (std::same_as<Cause, TreeError>) {
            return ManagedScene::error(ManagedPhase::MOUNT, parent, cause);
          } else {
            ApplicationError application;

            application.phase = ApplicationPhase::PREPARE;

            if constexpr (std::same_as<Cause, RasterError>) {
              application.cause = SceneError{SceneErrorKind::RASTER_ERROR, {}, cause};
            } else {
              application.cause = cause;
            }

            ManagedError failure{ManagedPhase::MOUNT, parent.id(), application, application, {}};

            failure.operation = "CanvasView stream attachment";

            return failure;
          }
        },
        node.error()));
    }

    entry->node = *node;
    entry->stylePending = true;
    owner.entries_.push_back(std::move(entry));
    owner.stylesDirty_ = true;

    return *node;
  } catch (const std::bad_alloc &) {
    return std::unexpected(ManagedScene::error(ManagedPhase::MOUNT, parent, TreeError::NO_MEMORY));
  }
}
} // namespace portals::ui::detail

namespace portals::ui {
Description<CanvasView> canvasView(FrameConsumer consumer, CanvasViewOptions options) {
  return detail::Access::cold<CanvasView>(
    [consumer = std::move(consumer),
     options = std::move(options)](ManagedScene &scene, Node<Widget> parent,
                                   detail::MountContext &) mutable -> std::expected<Node<CanvasView>, ManagedError> {
      return detail::SceneAccess::canvasView(scene, parent, std::move(consumer), std::move(options));
    });
}

Description<CanvasView> canvasView(Ref<CanvasView> reference, FrameConsumer consumer, CanvasViewOptions options) {
  return std::move(canvasView(std::move(consumer), std::move(options))).reference(std::move(reference));
}
} // namespace portals::ui
