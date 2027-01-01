// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "image_viewport_state.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <portals/background.hpp>
#include <portals/ui.hpp>
#include <portals/ui_image_viewport.hpp>
#include <utility>

namespace portals::detail {
namespace {
constexpr std::size_t VIEW_BYTES = 16 * 1024;
constexpr std::size_t JOB_BYTES = 4096;
constexpr std::int64_t MAX_PAN = std::numeric_limits<std::int32_t>::max();

ManagedError viewportError(Node<ImageViewport> node, SourceError error) {
  const auto cause = error == SourceError::NO_MEMORY      ? TreeError::NO_MEMORY
                     : error == SourceError::WRONG_THREAD ? TreeError::WRONG_THREAD
                     : error == SourceError::CLOSED       ? TreeError::CLOSED
                     : error == SourceError::WOULD_BLOCK  ? TreeError::WOULD_BLOCK
                                                          : TreeError::INVALID_ARGUMENT;
  ManagedError result{ManagedPhase::PREPARE, node.id(), cause, {}, {}};
  result.source = error;
  result.operation = "Image viewport preparation";
  return result;
}

bool sameGeometry(const RasterPaintGeometry &a, const RasterPaintGeometry &b) noexcept {
  return a.units_per_cell.width == b.units_per_cell.width && a.units_per_cell.height == b.units_per_cell.height &&
         a.revision == b.revision && a.provenance == b.provenance && a.resource_domain == b.resource_domain;
}

bool bump(ImageViewportState &state) noexcept {
  if (state.serial == std::numeric_limits<std::uint64_t>::max()) {
    state.status.error = SourceError::IDENTITY_EXHAUSTED;
    return false;
  }
  ++state.serial;
  state.status.preparing = true;
  state.status.error.reset();
  return true;
}

bool currentFrame(const ImageViewportState &state) noexcept {
  return state.frame && state.source && state.frame->request.resource == state.source->resource() &&
         state.frame->request.revision == state.status.requestedRevision;
}

std::optional<ImageViewportPlacement> effectivePlacement(const ImageViewportState &state) {
  if (!currentFrame(state)) {
    return {};
  }

  auto request = state.frame->request;

  request.settings = state.status.requested;
  request.anchor = state.anchor;
  if (state.basisViewport.width > 0 && state.basisViewport.height > 0) {
    request.viewport = state.basisViewport;
    request.geometry = state.basisGeometry;
  }

  const auto placement = imageViewportPlacement(state.frame->metadata.originalExtent, request, state.source->options());

  return placement ? std::optional(*placement) : std::nullopt;
}

void preserveCenter(ImageViewportState &state) {
  if (const auto placement = effectivePlacement(state)) {
    state.anchor = placement->anchor;
  }
}

bool setMode(ImageViewportState &state, ImageViewportMode mode) {
  if (mode != ImageViewportMode::FIT_PAGE && mode != ImageViewportMode::FIT_WIDTH &&
      mode != ImageViewportMode::ACTUAL_SIZE)
    return false;
  if (!bump(state))
    return false;
  preserveCenter(state);
  state.status.requested.mode = mode;
  return true;
}

bool setZoom(ImageViewportState &state, std::uint32_t zoom) {
  if (!state.source || !zoom || !bump(state))
    return false;
  const auto options = state.source->options();
  preserveCenter(state);
  state.status.requested.zoomPercent = std::clamp(zoom, options.minZoomPercent, options.maxZoomPercent);
  return true;
}

bool setPan(ImageViewportState &state, ImageViewportPan pan) {
  if (!bump(state))
    return false;
  state.anchor.reset();
  state.status.requested.pan = pan;
  return true;
}

bool panBy(ImageViewportState &state, ImageViewportPan delta) {
  auto pan = state.status.requested.pan;
  std::int64_t maxX = MAX_PAN, maxY = MAX_PAN;
  if (const auto placement = effectivePlacement(state)) {
    pan = placement->pan;
    maxX = placement->scaledExtent.width - placement->crop.width;
    maxY = placement->scaledExtent.height - placement->crop.height;
  }
  pan.x = std::clamp(pan.x, std::int64_t{}, maxX);
  pan.y = std::clamp(pan.y, std::int64_t{}, maxY);
  pan.x = std::clamp(pan.x + std::clamp(delta.x, -MAX_PAN, MAX_PAN), std::int64_t{}, maxX);
  pan.y = std::clamp(pan.y + std::clamp(delta.y, -MAX_PAN, MAX_PAN), std::int64_t{}, maxY);
  return setPan(state, pan);
}

struct ImageCompletion {
  SourceCredit credit;
  std::uint64_t generation{};
  std::shared_ptr<const ImageViewportFrame> frame;
  std::optional<SourceError> error;
};

class ImageJob final : public BackgroundJob {
public:
  ImageJob(std::shared_ptr<ImageViewportSource> source, ImageViewportRequest request, SourceCredit credit,
           Publisher<UiDeliveryEnvelope> publisher)
      : source_(std::move(source)), request_(request), result_(std::make_shared<ImageCompletion>()),
        publisher_(std::move(publisher)) {
    result_->credit = std::move(credit);
    result_->generation = request.generation;
  }

  void run(std::stop_token stop) noexcept override {
    try {
      auto frame = source_->prepare(request_, stop);
      if (frame)
        result_->frame = std::move(*frame);
      else
        result_->error = frame.error();
    } catch (const std::bad_alloc &) {
      result_->error = SourceError::NO_MEMORY;
    } catch (...) {
      result_->error = SourceError::CALLBACK_FAILED;
    }
  }

  std::expected<void, AsyncError> publish() override {
    if (stopToken().stop_requested())
      return std::unexpected(AsyncError::CANCELLED);
    const auto posted = postUiDelivery(publisher_, result_, false);
    if (!posted)
      return std::unexpected(posted.error() == SchedulerError::WOULD_BLOCK ? AsyncError::WOULD_BLOCK
                             : posted.error() == SchedulerError::NO_MEMORY ? AsyncError::NO_MEMORY
                                                                           : AsyncError::CLOSED);
    return {};
  }

private:
  std::shared_ptr<ImageViewportSource> source_;
  ImageViewportRequest request_;
  std::shared_ptr<ImageCompletion> result_;
  Publisher<UiDeliveryEnvelope> publisher_;
};

class ImageActivity final : public ui::detail::SceneActivity, public std::enable_shared_from_this<ImageActivity> {
public:
  ImageActivity(ManagedScene &scene, Node<ImageViewport> node, std::weak_ptr<ImageViewportState> state)
      : scene_(scene), app_(ui::detail::SceneAccess::application(scene)), node_(node),
        lifetime_(ui::detail::Access::lifetime(scene)), state_(std::move(state)) {
  }

  ~ImageActivity() override {
    cancel();
  }

  bool active() const noexcept override {
    return !closed_ && !lifetime_.expired() && !state_.expired();
  }

  bool requiresPreparedLayout() const noexcept override {
    return true;
  }

  bool requiresPointerMotion() const noexcept override {
    const auto state = state_.lock();
    return state && state->config.drag;
  }

  std::expected<void, ManagedError> connect() {
    auto connection = app_.tree().connect<UiDeliveryEnvelope>(
      node_, [weak = weak_from_this()](ImageViewport &, std::shared_ptr<const UiDeliveryEnvelope> envelope) {
        if (auto owner = weak.lock(); owner && owner->active()) {
          auto result = std::static_pointer_cast<const ImageCompletion>(envelope->payload);
          if (result && result->generation == owner->generation_) {
            owner->completion_ = std::move(result);
            (void)owner->app_.tree().invalidate(owner->node_, Invalidation::LAYOUT);
          }
        }
        envelope->complete({});
      });
    if (!connection)
      return std::unexpected(viewportError(node_, SourceError::CONTEXT_ERROR));
    auto binding = app_.router().bind(
      node_,
      [weak = weak_from_this()](ImageViewport &view, const RoutedEvent &event) {
        const auto owner = weak.lock();
        return owner ? owner->handleInput(ImageViewportAccess::state(view), event) : EventReply::IGNORED;
      },
      [](ImageViewport &view, bool focused) -> std::expected<void, TreeError> {
        ImageViewportAccess::state(view).focused = focused;
        return {};
      });
    if (!binding)
      return std::unexpected(viewportError(node_, SourceError::CONTEXT_ERROR));
    connection_ = std::move(*connection);
    binding_ = std::move(*binding);
    return {};
  }

  void cancel() noexcept override {
    if (closed_)
      return;
    closed_ = true;
    if (latest_)
      latest_->cancel();
    capture_.disconnect();
    (void)connection_.subscription.disconnect();
    (void)binding_.disconnect();
    completion_.reset();
  }

  void service() noexcept override {
    if (!active()) {
      cancel();
      return;
    }
    try {
      auto state = state_.lock();
      if (latest_) {
        const auto serviced = latest_->service();
        if (!serviced) {
          fail(*state, SourceError::CONTEXT_ERROR);
          return;
        }
      }
      if (observedSerial_ != state->serial || completion_) {
        observedSerial_ = state->serial;
        (void)app_.tree().invalidate(node_, Invalidation::LAYOUT);
      }
    } catch (const std::bad_alloc &) {
      if (auto state = state_.lock())
        fail(*state, SourceError::NO_MEMORY);
    } catch (...) {
      if (auto state = state_.lock())
        fail(*state, SourceError::CALLBACK_FAILED);
    }
  }

  void layoutPrepared(const LayoutSnapshot &snapshot) noexcept override {
    if (!active()) {
      cancel();
      return;
    }
    try {
      auto state = state_.lock();
      const auto layout = snapshot.geometry(node_);
      const bool shown = layout && layout->visible && layout->geometry.valid && !layout->geometry.clip.empty();
      const auto size = shown ? layout->geometry.local.size() : CellSize{};
      const CellSize viewport{std::max(0, size.width - 1), size.height};
      const auto geometry = app_.rasterGeometry().value_or(RasterPaintGeometry{});
      if (!shown || viewport.width <= 0 || viewport.height <= 0) {
        suspend(*state);
        return;
      }
      if (visible_ && serial_ == state->serial && viewport_ == viewport && sameGeometry(geometry_, geometry)) {
        applyCompletion(*state);
        return;
      }
      const bool resizedOnly = visible_ && serial_ == state->serial;
      visible_ = true;
      if (latest_)
        latest_->cancel();
      completion_.reset();
      if (generation_ == std::numeric_limits<std::uint64_t>::max()) {
        fail(*state, SourceError::IDENTITY_EXHAUSTED);
        return;
      }
      ++generation_;
      if (resizedOnly) {
        preserveCenter(*state);
      }

      viewport_ = viewport;
      geometry_ = geometry;
      serial_ = state->serial;
      state->basisViewport = viewport;
      state->basisGeometry = geometry;
      ImageViewportRequest request{state->source->resource(),
                                   state->status.requestedRevision,
                                   generation_,
                                   viewport,
                                   geometry,
                                   state->status.requested,
                                   state->anchor};
      auto credit = state->source->budget()->reserve({JOB_BYTES, 0, 0, 0});
      if (!credit) {
        fail(*state, credit.error());
        return;
      }
      auto *executor = app_.background();
      if (!executor) {
        fail(*state, SourceError::CONTEXT_ERROR);
        return;
      }
      if (!latest_)
        latest_ = std::make_unique<BackgroundLatest>(*executor);
      auto job = std::make_unique<ImageJob>(state->source, request, std::move(*credit), connection_.publisher);
      state->status.preparing = true;
      state->status.error.reset();
      const auto started = latest_->replace(std::move(job));
      if (!started)
        fail(*state,
             started.error() == BackgroundError::NO_MEMORY ? SourceError::NO_MEMORY : SourceError::CONTEXT_ERROR);
    } catch (const std::bad_alloc &) {
      if (auto state = state_.lock())
        fail(*state, SourceError::NO_MEMORY);
    } catch (...) {
      if (auto state = state_.lock())
        fail(*state, SourceError::CALLBACK_FAILED);
    }
  }

private:
  void suspend(ImageViewportState &state) {
    if (visible_) {
      if (latest_)
        latest_->cancel();
      completion_.reset();
      if (generation_ != std::numeric_limits<std::uint64_t>::max())
        ++generation_;
    }
    visible_ = false;
    state.dragging = false;
    state.status.preparing = false;
    capture_.disconnect();
  }

  void applyCompletion(ImageViewportState &state) {
    if (!completion_)
      return;
    auto completed = std::exchange(completion_, {});
    if (completed->generation != generation_ || serial_ != state.serial || !visible_)
      return;
    if (completed->error) {
      fail(state, *completed->error);
      return;
    }
    const auto &frame = completed->frame;
    if (!frame || frame->request.resource != state.source->resource() ||
        frame->request.revision != state.status.requestedRevision || frame->request.generation != generation_ ||
        frame->request.viewport != viewport_ || !sameGeometry(frame->request.geometry, geometry_)) {
      fail(state, SourceError::REVISION_CHANGED);
      return;
    }
    state.frame = frame;
    state.status.committedResource = frame->request.resource;
    state.status.committedRevision = frame->request.revision;
    state.status.committed = frame->placement;
    state.status.preparing = false;
    state.status.error.reset();
    state.retention = ImageViewportFrameRetention::DISCARD;
    // Preserve the effective origin independently of the raw requested pan.
    state.anchor = frame->placement.anchor;
    state.basisViewport = frame->request.viewport;
    state.basisGeometry = frame->request.geometry;
    (void)app_.tree().invalidate(node_, Invalidation::PAINT);
  }

  void fail(ImageViewportState &state, SourceError error) noexcept {
    state.status.preparing = false;
    state.status.error = error;
    if (latest_)
      latest_->cancel();
    completion_.reset();
    (void)app_.tree().invalidate(node_, Invalidation::PAINT);
    if (error != SourceError::CANCELLED && error != SourceError::CLOSED) {
      (void)scene_.reportError(viewportError(node_, error));
    }
  }

  EventReply handleInput(ImageViewportState &state, const RoutedEvent &event) {
    const auto units = geometry_.units_per_cell;
    const auto dx = static_cast<std::int64_t>(std::max(1, units.width)) * state.config.panStepCells;
    const auto dy = static_cast<std::int64_t>(std::max(1, units.height)) * state.config.panStepCells;
    if (const auto *mouse = std::get_if<MouseInputEvent>(&event)) {
      if (mouse->action == MouseAction::SCROLL) {
        if (!std::isfinite(mouse->wheelDelta) || mouse->wheelDelta <= 0)
          return EventReply::IGNORED;
        const auto magnitude = static_cast<std::int64_t>(std::min<double>(MAX_PAN, std::ceil(mouse->wheelDelta)));
        const auto stepX = std::min(MAX_PAN, dx) * std::min<std::int64_t>(magnitude, MAX_PAN / std::min(MAX_PAN, dx));
        const auto stepY = std::min(MAX_PAN, dy) * std::min<std::int64_t>(magnitude, MAX_PAN / std::min(MAX_PAN, dy));
        ImageViewportPan delta;
        switch (mouse->button) {
        case MouseButton::WHEEL_UP:
          delta.y = -stepY;
          break;
        case MouseButton::WHEEL_DOWN:
          delta.y = stepY;
          break;
        case MouseButton::WHEEL_LEFT:
          delta.x = -stepX;
          break;
        case MouseButton::WHEEL_RIGHT:
          delta.x = stepX;
          break;
        default:
          return EventReply::IGNORED;
        }
        (void)panBy(state, delta);
        return EventReply::HANDLED;
      }
      if (state.config.drag && mouse->action == MouseAction::PRESS && mouse->button == MouseButton::LEFT) {
        auto capture = app_.router().capturePointer(node_);
        if (!capture)
          return EventReply::IGNORED;
        capture_ = std::move(*capture);
        state.dragging = true;
        state.dragOrigin = {mouse->column, mouse->row};
        state.dragPan = currentFrame(state) ? state.frame->placement.pan : state.status.requested.pan;
        state.dragPan.x = std::clamp(state.dragPan.x, std::int64_t{}, MAX_PAN);
        state.dragPan.y = std::clamp(state.dragPan.y, std::int64_t{}, MAX_PAN);
        return EventReply::HANDLED;
      }
      if (state.dragging && mouse->action == MouseAction::MOVE) {
        if (!capture_.connected() || mouse->button != MouseButton::LEFT) {
          state.dragging = false;
          capture_.disconnect();
          return EventReply::IGNORED;
        }
        const auto x = (static_cast<std::int64_t>(state.dragOrigin.x) - mouse->column) * std::max(1, units.width);
        const auto y = (static_cast<std::int64_t>(state.dragOrigin.y) - mouse->row) * std::max(1, units.height);
        (void)setPan(state, {state.dragPan.x + x, state.dragPan.y + y});
        return EventReply::HANDLED;
      }
      if (state.dragging && mouse->action == MouseAction::RELEASE) {
        state.dragging = false;
        capture_.disconnect();
        return EventReply::HANDLED;
      }
      return EventReply::IGNORED;
    }
    std::optional<KeyEvent> semantic;
    if (const auto *action = std::get_if<ActionEvent>(&event)) {
      InputKey key;
      switch (action->action) {
      case Action::MOVE_LEFT:
        key = InputKey::LEFT;
        break;
      case Action::MOVE_RIGHT:
        key = InputKey::RIGHT;
        break;
      case Action::MOVE_UP:
        key = InputKey::UP;
        break;
      case Action::MOVE_DOWN:
        key = InputKey::DOWN;
        break;
      case Action::MOVE_HOME:
        key = InputKey::HOME;
        break;
      case Action::MOVE_END:
        key = InputKey::END;
        break;
      default:
        return EventReply::IGNORED;
      }
      semantic = KeyEvent{key, 0, action->modifiers, action->keyAction};
    }
    const auto *key = semantic ? &*semantic : std::get_if<KeyEvent>(&event);
    if (!key || key->action == KeyAction::RELEASE || key->modifiers.alt || key->modifiers.super)
      return EventReply::IGNORED;
    if (key->modifiers.control && (key->key == InputKey::UP || key->key == InputKey::DOWN)) {
      const auto old = state.status.requested.zoomPercent, step = state.config.zoomStepPercent;
      const auto next = key->key == InputKey::UP
                          ? static_cast<std::uint32_t>(std::min<std::uint64_t>(
                              std::numeric_limits<std::uint32_t>::max(), static_cast<std::uint64_t>(old) + step))
                        : old > step ? old - step
                                     : 1;
      (void)setZoom(state, next);
      return EventReply::HANDLED;
    }
    if (key->modifiers.control)
      return EventReply::IGNORED;
    switch (key->key) {
    case InputKey::LEFT:
      (void)panBy(state, {-dx, 0});
      break;
    case InputKey::RIGHT:
      (void)panBy(state, {dx, 0});
      break;
    case InputKey::UP:
      (void)panBy(state, {0, -dy});
      break;
    case InputKey::DOWN:
      (void)panBy(state, {0, dy});
      break;
    case InputKey::PAGE_UP:
      (void)panBy(state, {0, -std::min<std::int64_t>(MAX_PAN, static_cast<std::int64_t>(viewport_.height) *
                                                                std::max(1, units.height))});
      break;
    case InputKey::PAGE_DOWN:
      (void)panBy(state, {0, std::min<std::int64_t>(MAX_PAN, static_cast<std::int64_t>(viewport_.height) *
                                                               std::max(1, units.height))});
      break;
    case InputKey::HOME:
      (void)setPan(state, {});
      break;
    case InputKey::END:
      (void)setPan(state, {MAX_PAN, MAX_PAN});
      break;
    default:
      return EventReply::IGNORED;
    }
    return EventReply::HANDLED;
  }

  ManagedScene &scene_;
  Application &app_;
  Node<ImageViewport> node_;
  std::weak_ptr<const void> lifetime_;
  std::weak_ptr<ImageViewportState> state_;
  SchedulerConnection<UiDeliveryEnvelope> connection_;
  ActionBinding binding_;
  PointerCapture capture_;
  std::unique_ptr<BackgroundLatest> latest_;
  std::shared_ptr<const ImageCompletion> completion_;
  CellSize viewport_;
  RasterPaintGeometry geometry_;
  std::uint64_t generation_{};
  std::uint64_t serial_{};
  std::uint64_t observedSerial_{};
  bool visible_{};
  bool closed_{};
};
} // namespace
} // namespace portals::detail

namespace portals::ui {
Description<ImageViewport> imageViewport(std::shared_ptr<ImageViewportSource> source, std::uint64_t revision,
                                         ImageViewportConfig config, ControlStyle style) {
  return detail::Access::cold<ImageViewport>(
    [source = std::move(source), revision, config,
     style](ManagedScene &scene, Node<Widget> parent,
            detail::MountContext &) -> std::expected<Node<ImageViewport>, ManagedError> {
      if (!source || !revision)
        return std::unexpected(portals::detail::viewportError({}, SourceError::INVALID_ARGUMENT));
      auto credit = source->budget()->reserve({portals::detail::VIEW_BYTES, 0, 0, 1});
      if (!credit)
        return std::unexpected(portals::detail::viewportError({}, credit.error()));
      auto background = detail::SceneAccess::requireBackground(scene);
      if (!background)
        return std::unexpected(background.error());
      auto node = scene.emplace<ImageViewport>(parent, scene.widthPolicy(), config, style);
      if (!node)
        return node;
      auto &tree = detail::SceneAccess::application(scene).tree();
      std::shared_ptr<portals::detail::ImageViewportState> state;
      const auto edited = tree.edit(*node, [&](ImageViewport &view) {
        state = portals::detail::ImageViewportAccess::shared(view);
        state->credit = std::move(*credit);
        state->source = source;
        state->status.requestedResource = source->resource();
        state->status.requestedRevision = revision;
        state->status.requested = config.initial;
        const auto options = source->options();
        state->status.requested.zoomPercent =
          std::clamp(config.initial.zoomPercent, options.minZoomPercent, options.maxZoomPercent);
      });
      if (!edited) {
        (void)scene.remove(*node);
        return std::unexpected(portals::detail::viewportError(*node, SourceError::CONTEXT_ERROR));
      }
      try {
        auto activity = std::make_shared<portals::detail::ImageActivity>(scene, *node, state);
        auto connected = activity->connect();
        if (connected)
          connected = detail::SceneAccess::admitActivity(scene, activity);
        if (!connected) {
          activity->cancel();
          (void)scene.remove(*node);
          return std::unexpected(connected.error());
        }
        state->activity = std::move(activity);
        return node;
      } catch (...) {
        (void)scene.remove(*node);
        throw;
      }
    });
}

Description<ImageViewport> imageViewport(Ref<ImageViewport> reference, std::shared_ptr<ImageViewportSource> source,
                                         std::uint64_t revision, ImageViewportConfig config, ControlStyle style) {
  return std::move(imageViewport(std::move(source), revision, config, style)).reference(std::move(reference));
}
} // namespace portals::ui

namespace portals {
namespace {
template <class Change>
std::expected<void, ManagedError> changeViewport(ManagedScene &scene, Node<ImageViewport> node, Change change) {
  bool changed{};
  auto &tree = ui::detail::SceneAccess::application(scene).tree();
  const auto edited = tree.edit(node, [&](ImageViewport &view) {
    changed = change(detail::ImageViewportAccess::state(view));
  });
  if (!edited || !changed)
    return std::unexpected(
      detail::viewportError(node, edited ? SourceError::INVALID_ARGUMENT : SourceError::CONTEXT_ERROR));
  return {};
}
} // namespace

std::expected<void, ManagedError> setImageViewportSource(ManagedScene &scene, Node<ImageViewport> node,
                                                         std::shared_ptr<ImageViewportSource> source,
                                                         std::uint64_t revision) {
  return setImageViewportSource(scene, node, std::move(source), revision, ImageViewportFrameRetention::DISCARD);
}

std::expected<void, ManagedError> setImageViewportSource(ManagedScene &scene, Node<ImageViewport> node,
                                                         std::shared_ptr<ImageViewportSource> source,
                                                         std::uint64_t revision,
                                                         ImageViewportFrameRetention retention) {
  return changeViewport(scene, node, [source = std::move(source), revision, retention](auto &state) mutable {
    if (!source || !revision || !state.source || source->budget() != state.source->budget() ||
        (retention != ImageViewportFrameRetention::DISCARD && retention != ImageViewportFrameRetention::PRESERVE))
      return false;
    if (!detail::bump(state))
      return false;
    const bool preservePrevious = state.frame && retention == ImageViewportFrameRetention::PRESERVE &&
                                  state.frame->request.geometry.resource_domain == source->resourceDomain() &&
                                  (state.frame->request.resource == state.source->resource() ||
                                   state.retention == ImageViewportFrameRetention::PRESERVE);
    const bool different = source->resource() != state.source->resource();
    state.source = std::move(source);
    state.status.requestedResource = state.source->resource();
    state.status.requestedRevision = revision;
    // DISCARD cuts the authorization chain even though old storage remains owned.
    state.retention = preservePrevious ? ImageViewportFrameRetention::PRESERVE : ImageViewportFrameRetention::DISCARD;
    state.anchor = !different && state.frame && state.frame->request.resource == state.source->resource()
                     ? std::optional(state.frame->placement.anchor)
                     : std::nullopt;
    if (different)
      state.status.requested.pan = {};
    const auto options = state.source->options();
    state.status.requested.zoomPercent =
      std::clamp(state.status.requested.zoomPercent, options.minZoomPercent, options.maxZoomPercent);
    return true;
  });
}

std::expected<void, ManagedError> setImageViewportMode(ManagedScene &scene, Node<ImageViewport> node,
                                                       ImageViewportMode mode) {
  return changeViewport(scene, node, [mode](auto &state) {
    return detail::setMode(state, mode);
  });
}

std::expected<void, ManagedError> setImageViewportZoom(ManagedScene &scene, Node<ImageViewport> node,
                                                       std::uint32_t percent) {
  return changeViewport(scene, node, [percent](auto &state) {
    return detail::setZoom(state, percent);
  });
}

std::expected<void, ManagedError> setImageViewportPan(ManagedScene &scene, Node<ImageViewport> node,
                                                      ImageViewportPan pan) {
  return changeViewport(scene, node, [pan](auto &state) {
    return detail::setPan(state, pan);
  });
}

std::expected<void, ManagedError> panImageViewport(ManagedScene &scene, Node<ImageViewport> node,
                                                   ImageViewportPan delta) {
  return changeViewport(scene, node, [delta](auto &state) {
    return detail::panBy(state, delta);
  });
}

std::expected<void, ManagedError> setImageViewportAnchor(ManagedScene &scene, Node<ImageViewport> node,
                                                         ImageViewportAnchor anchor) {
  return changeViewport(scene, node, [anchor](auto &state) {
    if (!std::isfinite(anchor.x) || !std::isfinite(anchor.y) || anchor.x < 0 || anchor.x > 1 || anchor.y < 0 ||
        anchor.y > 1 || !detail::bump(state))
      return false;
    state.anchor = anchor;
    return true;
  });
}

std::expected<void, ManagedError> retryImageViewport(ManagedScene &scene, Node<ImageViewport> node) {
  return changeViewport(scene, node, [](auto &state) {
    return detail::bump(state);
  });
}
} // namespace portals
