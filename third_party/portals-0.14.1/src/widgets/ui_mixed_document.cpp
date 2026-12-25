// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "mixed_document_view_state.hpp"
#include <portals/background.hpp>
#include <portals/ui.hpp>
#include <portals/ui_mixed_document.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace portals::detail {
namespace {
constexpr std::size_t VIEW_BYTES = 16 * 1024;
constexpr std::size_t JOB_BYTES = 4096;

ManagedError mixedError(Node<MixedDocumentView> node, SourceError error) {
  const auto cause = error == SourceError::NO_MEMORY      ? TreeError::NO_MEMORY
                     : error == SourceError::CLOSED       ? TreeError::CLOSED
                     : error == SourceError::WRONG_THREAD ? TreeError::WRONG_THREAD
                     : error == SourceError::WOULD_BLOCK  ? TreeError::WOULD_BLOCK
                                                          : TreeError::INVALID_ARGUMENT;
  ManagedError result{ManagedPhase::PREPARE, node.id(), cause, {}, {}};

  result.source = error;
  result.operation = "Mixed document preparation";

  return result;
}

bool sameGeometry(const RasterPaintGeometry &left, const RasterPaintGeometry &right) noexcept {
  return left.units_per_cell.width == right.units_per_cell.width &&
         left.units_per_cell.height == right.units_per_cell.height && left.revision == right.revision &&
         left.provenance == right.provenance && left.resource_domain == right.resource_domain;
}

bool bump(MixedViewState &state) noexcept {
  if (state.serial == std::numeric_limits<std::uint64_t>::max()) {
    state.status.error = SourceError::IDENTITY_EXHAUSTED;

    return false;
  }

  ++state.serial;

  return true;
}

bool bumpNavigation(MixedViewState &state) noexcept {
  if (!bump(state)) {
    return false;
  }

  state.navigationSerial = state.serial;

  return true;
}

std::int64_t queuedRows(const MixedViewState &state, std::int64_t rows) noexcept {
  const auto cap = state.config.maxPendingRows;
  const auto delta = std::clamp(rows, -cap, cap);

  return delta > 0 ? std::min(state.rows, cap - delta) + delta : std::max(state.rows, -cap - delta) + delta;
}

bool currentColumnsAtEnd(const MixedViewState &state) noexcept {
  if (!state.frame || !state.source || !state.status.finalEnd || state.status.error || state.home || state.tail ||
      state.reveal || state.frameNavigationSerial != state.navigationSerial ||
      state.frame->intent.presentation.columnCount != 2 ||
      state.frame->intent.request.resource != state.source->resource() ||
      state.frame->intent.request.revision.dataRevision != state.status.revision ||
      state.frame->intent.width != state.width) {
    return false;
  }

  const auto layout = mixedViewLayout(state.size, state.config);

  return state.frame->intent.viewport == layout.flow && state.frame->intent.presentation == layout.presentation;
}

bool moveRows(MixedViewState &state, std::int64_t rows) noexcept {
  auto next = queuedRows(state, rows);

  // Zero movement is an explicit retry and must always wake preparation. The
  // retained frame's EOF cannot constrain a new absolute or reflow target.
  if (rows > 0 && currentColumnsAtEnd(state)) {
    next = std::min<std::int64_t>(0, next);

    if (next == state.rows) {
      return true;
    }
  }

  if (!bump(state)) {
    return false;
  }

  state.rows = next;

  return true;
}

std::size_t visibleLinks(const MixedViewState &state) noexcept {
  MixedLinkGroups groups;

  if (state.frame && state.source && state.frame->intent.request.resource == state.source->resource() &&
      state.frame->intent.request.revision.dataRevision == state.status.revision) {
    for (const auto &row : state.frame->rows) {
      if (const auto *text = std::get_if<MixedProjectionTextRow>(&row)) {
        for (const auto &run : text->runs) {
          (void)groups.visit(run.link);
        }
      } else {
        groups.separate();
      }
    }
  }

  return groups.count;
}

std::optional<MixedAnchor> selectedLink(const MixedViewState &state) noexcept {
  if (!state.selectedLink) {
    return {};
  }

  MixedLinkGroups groups;

  if (state.frame && state.source && state.frame->intent.request.resource == state.source->resource() &&
      state.frame->intent.request.revision.dataRevision == state.status.revision) {
    for (const auto &row : state.frame->rows) {
      if (const auto *text = std::get_if<MixedProjectionTextRow>(&row)) {
        for (const auto &run : text->runs) {
          if (const auto index = groups.visit(run.link); index && *index == *state.selectedLink) {
            return run.link;
          }
        }
      } else {
        groups.separate();
      }
    }
  }

  return {};
}

bool selectLink(MixedViewState &state, bool previous) noexcept {
  const auto count = visibleLinks(state);

  if (!count) {
    return false;
  }

  if (!state.selectedLink || *state.selectedLink >= count) {
    state.selectedLink = previous ? count - 1 : 0;
  } else {
    state.selectedLink =
      previous ? (*state.selectedLink ? *state.selectedLink - 1 : count - 1) : (*state.selectedLink + 1) % count;
  }

  state.paintPending = true;

  return true;
}

EventReply mixedInput(MixedViewState &state, const RoutedEvent &event) {
  if (const auto *mouse = std::get_if<MouseInputEvent>(&event)) {
    if (mouse->action != MouseAction::SCROLL || !std::isfinite(mouse->wheelDelta) || mouse->wheelDelta <= 0 ||
        (mouse->button != MouseButton::WHEEL_UP && mouse->button != MouseButton::WHEEL_DOWN)) {
      return EventReply::IGNORED;
    }

    const auto requested = std::ceil(mouse->wheelDelta);
    const auto units = requested >= static_cast<double>(state.config.maxPendingRows)
                         ? state.config.maxPendingRows
                         : static_cast<std::int64_t>(requested);

    (void)moveRows(state, mouse->button == MouseButton::WHEEL_UP ? -units : units);

    return EventReply::HANDLED;
  }

  std::optional<KeyEvent> semanticKey;

  if (const auto *action = std::get_if<ActionEvent>(&event)) {
    InputKey key;

    switch (action->action) {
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
    case Action::ACTIVATE:
      key = InputKey::ENTER;
      break;
    default:
      return EventReply::IGNORED;
    }

    semanticKey = KeyEvent{key, 0, action->modifiers, action->keyAction};
  }

  const auto *key = semanticKey ? &*semanticKey : std::get_if<KeyEvent>(&event);

  if (!key || key->action == KeyAction::RELEASE || key->modifiers.alt || key->modifiers.control ||
      key->modifiers.super) {
    return EventReply::IGNORED;
  }

  const auto layout = mixedViewLayout(state.size, state.config);
  const auto page =
    layout.presentation.columnCount == 2 ? std::max(1, layout.flow.height) : std::max(1, state.size.height - 1);

  switch (key->key) {
  case InputKey::UP:
    (void)moveRows(state, -1);
    break;
  case InputKey::DOWN:
    (void)moveRows(state, 1);
    break;
  case InputKey::PAGE_UP:
    (void)moveRows(state, -page);
    break;
  case InputKey::PAGE_DOWN:
    (void)moveRows(state, page);
    break;
  case InputKey::HOME:
  case InputKey::END:
    if (bumpNavigation(state)) {
      state.home = key->key == InputKey::HOME;
      state.tail = !state.home;
      state.rows = 0;
      state.reveal.reset();
    }
    break;
  case InputKey::F6:
    if (!selectLink(state, key->modifiers.shift)) {
      return EventReply::IGNORED;
    }
    break;
  case InputKey::ENTER:
    if (const auto target = selectedLink(state); target && bumpNavigation(state)) {
      state.reveal = target;
      state.rows = 0;
      state.home = false;
      state.tail = false;
    } else {
      return EventReply::IGNORED;
    }
    break;
  default:
    return EventReply::IGNORED;
  }

  return EventReply::HANDLED;
}

struct MixedCompletion {
  SourceCredit credit;
  std::uint64_t generation{};
  std::shared_ptr<MixedProjectionWork> work;
  MixedProjectionStep step;
  std::optional<SourceError> error;
};

class MixedJob final : public BackgroundJob {
public:
  MixedJob(std::shared_ptr<MixedProjectionWork> work, std::uint64_t generation, SourceCredit credit,
           Publisher<UiDeliveryEnvelope> publisher, std::uint8_t workerQuanta)
      : result_(std::make_shared<MixedCompletion>()), publisher_(std::move(publisher)), workerQuanta_(workerQuanta) {
    result_->credit = std::move(credit);
    result_->work = std::move(work);
    result_->generation = generation;
  }

  void run(std::stop_token stop) noexcept override {
    try {
      for (unsigned quantum = 0; quantum < workerQuanta_; ++quantum) {
        auto step = result_->work->advance(stop);

        if (!step) {
          result_->error = step.error();

          return;
        }

        result_->step = std::move(*step);

        if (result_->step.state != MixedProjectionState::MORE) {
          return;
        }
      }
    } catch (const std::bad_alloc &) {
      result_->error = SourceError::NO_MEMORY;
    } catch (...) {
      result_->error = SourceError::CALLBACK_FAILED;
    }
  }

  std::expected<void, AsyncError> publish() override {
    if (stopToken().stop_requested()) {
      return std::unexpected(AsyncError::CANCELLED);
    }

    const auto posted = postUiDelivery(publisher_, result_, false);

    if (!posted) {
      return std::unexpected(posted.error() == SchedulerError::WOULD_BLOCK ? AsyncError::WOULD_BLOCK
                             : posted.error() == SchedulerError::NO_MEMORY ? AsyncError::NO_MEMORY
                                                                           : AsyncError::CLOSED);
    }

    return {};
  }

private:
  std::shared_ptr<MixedCompletion> result_;
  Publisher<UiDeliveryEnvelope> publisher_;
  std::uint8_t workerQuanta_;
};

class MixedActivity final : public ui::detail::SceneActivity, public std::enable_shared_from_this<MixedActivity> {
public:
  MixedActivity(ManagedScene &scene, Node<MixedDocumentView> node, std::weak_ptr<MixedViewState> state)
      : scene_(scene), app_(ui::detail::SceneAccess::application(scene)), node_(node),
        lifetime_(ui::detail::Access::lifetime(scene)), state_(std::move(state)) {
  }

  ~MixedActivity() override {
    cancel();
  }

  bool active() const noexcept override {
    return !closed_ && !lifetime_.expired() && !state_.expired();
  }

  bool requiresPreparedLayout() const noexcept override {
    return true;
  }

  std::expected<void, ManagedError> connect() {
    auto connection = app_.tree().connect<UiDeliveryEnvelope>(
      node_, [weak = weak_from_this()](MixedDocumentView &, std::shared_ptr<const UiDeliveryEnvelope> envelope) {
        if (auto owner = weak.lock(); owner && owner->active()) {
          const auto completion = std::static_pointer_cast<const MixedCompletion>(envelope->payload);

          if (completion && completion->generation == owner->generation_) {
            owner->completion_ = completion;
          }
        }

        envelope->complete({});
      });

    if (!connection) {
      return std::unexpected(mixedError(node_, SourceError::CONTEXT_ERROR));
    }

    auto binding = app_.router().bind(
      node_,
      [](MixedDocumentView &view, const RoutedEvent &event) {
        return mixedInput(MixedViewAccess::state(view), event);
      },
      [](MixedDocumentView &view, bool focused) -> std::expected<void, TreeError> {
        MixedViewAccess::state(view).focused = focused;

        return {};
      });

    if (!binding) {
      return std::unexpected(mixedError(node_, SourceError::CONTEXT_ERROR));
    }

    connection_ = std::move(*connection);
    binding_ = std::move(*binding);

    return {};
  }

  void cancel() noexcept override {
    closed_ = true;

    if (latest_) {
      latest_->cancel();
    }

    (void)connection_.subscription.disconnect();
    (void)binding_.disconnect();
    completion_.reset();
    work_.reset();
  }

  void service() noexcept override {
    if (!active()) {
      cancel();

      return;
    }

    try {
      auto state = state_.lock();

      if (latest_ && (!admissionRetained_ || compatibleContinuation(*state))) {
        const auto serviced = latest_->service();

        if (!serviced) {
          fail(*state,
               serviced.error() == BackgroundError::NO_MEMORY ? SourceError::NO_MEMORY : SourceError::CONTEXT_ERROR);

          return;
        }

        admissionRetained_ = *serviced == BackgroundAdmission::RETAINED;
      }

      if (completion_) {
        if (!completion_->error && completion_->step.state == MixedProjectionState::MORE &&
            completion_->generation == generation_ && compatibleContinuation(*state)) {
          work_ = completion_->work;
          completion_.reset();
          dispatch(*state);

          return;
        }

        (void)app_.tree().invalidate(node_, Invalidation::LAYOUT);
      }

      if (observedSerial_ != state->serial) {
        observedSerial_ = state->serial;
        (void)app_.tree().invalidate(node_, Invalidation::LAYOUT);
      }

      if (std::exchange(state->paintPending, false)) {
        (void)app_.tree().invalidate(node_, Invalidation::PAINT);
      }
    } catch (const std::bad_alloc &) {
      if (auto state = state_.lock()) {
        fail(*state, SourceError::NO_MEMORY);
      }
    } catch (...) {
      if (auto state = state_.lock()) {
        fail(*state, SourceError::CALLBACK_FAILED);
      }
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

      if (!shown) {
        suspend(*state);

        return;
      }

      const auto size = layout->geometry.local.size();
      const auto targetLayout = mixedViewLayout(size, state->config);
      const auto viewport = targetLayout.flow;
      const auto presentation = targetLayout.presentation;
      const auto geometry = app_.rasterGeometry().value_or(RasterPaintGeometry{});

      if (viewport.width <= 0 || viewport.height <= 0) {
        suspend(*state);

        return;
      }

      const bool sameTarget = visible_ && !retry_ && serial_ == state->navigationSerial && viewport == viewport_ &&
                              presentation == presentation_ && sameGeometry(geometry, geometry_);
      if (sameTarget && retainsBatch(*state) && (!state->status.error || inputSerial_ == state->serial)) {
        applyCompletion(state);

        if (work_ || state->status.error || !state->rows) {
          return;
        }
      }

      inFlightRows_ = 0;

      visible_ = true;
      retry_ = false;
      viewport_ = viewport;
      presentation_ = presentation;
      geometry_ = geometry;
      serial_ = state->navigationSerial;
      inputSerial_ = state->serial;

      if (latest_) {
        latest_->cancel();
      }
      completion_.reset();
      work_.reset();

      if (generation_ == std::numeric_limits<std::uint64_t>::max()) {
        fail(*state, SourceError::IDENTITY_EXHAUSTED);

        return;
      }

      ++generation_;

      const auto quantum = state->config.workBytes;
      const MixedReadLimits limits{.maxTextBytes = std::max<std::size_t>(1, quantum / 16),
                                   .maxFragments = std::max<std::size_t>(1, quantum / (16 * sizeof(MixedFragment))),
                                   .maxSpans = std::max<std::size_t>(1, quantum / (16 * sizeof(MixedTextSpan)))};
      auto reveal = state->reveal;

      if (!reveal && !state->home && !state->tail && state->frame && state->source->remapsAnchors() &&
          state->frame->intent.request.resource == state->source->resource() &&
          state->frame->intent.request.revision.dataRevision != state->status.revision) {
        reveal = state->frame->firstAnchor;
      }

      auto request = state->source->begin(state->status.revision, {}, reveal, limits);

      if (!request) {
        fail(*state, request.error());

        return;
      }

      // A forward batch cannot jump over an entire unobserved final spread.
      // Its remaining intent stays queued until this exact frame commits.
      const auto requestedRows =
        presentation.columnCount == 2 ? std::min<std::int64_t>(state->rows, viewport.height) : state->rows;
      MixedProjectionIntent intent{.request = *request,
                                   .viewport = viewport,
                                   .width = state->width,
                                   .geometry = geometry,
                                   .rowDelta = requestedRows,
                                   .tail = state->tail,
                                   .presentation = presentation};

      if (state->reveal) {
        intent.anchor = state->reveal;
      } else if (!state->home && !state->tail && state->frame &&
                 state->frame->intent.request.resource == state->source->resource() &&
                 (state->frame->intent.request.revision.dataRevision == state->status.revision ||
                  state->source->remapsAnchors())) {
        intent.anchor = state->frame->firstAnchor;

        if (!reveal && !state->frame->rowOrigins.empty() &&
            state->frame->intent.request.revision.dataRevision == state->status.revision &&
            state->frame->intent.viewport == viewport && state->frame->intent.width == state->width &&
            state->frame->config.imageMaxWidth == state->config.imageMaxWidth &&
            state->frame->config.imageUpscale == state->config.imageUpscale &&
            state->frame->config.imageCentered == state->config.imageCentered &&
            sameGeometry(state->frame->intent.geometry, geometry)) {
          intent.origin = state->frame->rowOrigins.front();
        } else if (requestedRows && state->frame->globalTopRow &&
                   state->frame->intent.request.revision.dataRevision == state->status.revision &&
                   state->frame->intent.viewport == viewport && sameGeometry(state->frame->intent.geometry, geometry)) {
          const auto top = *state->frame->globalTopRow;
          const auto delta = requestedRows;
          const auto magnitude =
            delta < 0 ? static_cast<std::uint64_t>(-(delta + 1)) + 1 : static_cast<std::uint64_t>(delta);

          if (delta < 0) {
            intent.absoluteTopRow = top > magnitude ? top - magnitude : 0;
          } else if (top <= std::numeric_limits<std::uint64_t>::max() - magnitude) {
            intent.absoluteTopRow = top + magnitude;
          }

          if (intent.absoluteTopRow) {
            intent.anchor.reset();
            intent.rowDelta = 0;
          }
        }
      } else {
        intent.absoluteTopRow = state->home ? std::optional<std::uint64_t>(0) : std::nullopt;
        intent.rowDelta = 0;
      }

      const auto admittedRows = intent.tail || state->home || intent.request.reveal ||
                                    (!intent.anchor && !intent.absoluteTopRow && !intent.request.reveal)
                                  ? std::int64_t{}
                                  : requestedRows;

      if (!admittedRows) {
        intent.rowDelta = 0;
      }

      auto prepared = MixedProjectionWork::create(state->source, intent,
                                                  {state->config.maxFrameCells, state->config.maxFrameBytes,
                                                   state->config.maxClusterBytes, state->config.workBytes,
                                                   state->config.imageMaxWidth, state->config.imageUpscale,
                                                   state->config.imageCentered});

      if (!prepared) {
        fail(*state, prepared.error());

        return;
      }

      work_ = std::move(*prepared);
      resource_ = intent.request.resource;
      revision_ = intent.request.revision.dataRevision;
      width_ = intent.width;
      inFlightRows_ = admittedRows;
      state->status.preparing = true;
      state->status.error.reset();
      dispatch(*state);
    } catch (const std::bad_alloc &) {
      if (auto state = state_.lock()) {
        fail(*state, SourceError::NO_MEMORY);
      }
    } catch (...) {
      if (auto state = state_.lock()) {
        fail(*state, SourceError::CALLBACK_FAILED);
      }
    }
  }

private:
  void suspend(MixedViewState &state) noexcept {
    if (visible_ || work_ || completion_ || state.status.preparing) {
      if (latest_) {
        latest_->cancel();
      }

      work_.reset();
      completion_.reset();
      inFlightRows_ = 0;
      state.status.preparing = false;

      if (generation_ != std::numeric_limits<std::uint64_t>::max()) {
        ++generation_;
      }
    }

    visible_ = false;
    retry_ = true;
  }

  bool retainsBatch(const MixedViewState &state) const noexcept {
    return inFlightRows_ > 0 ? state.rows >= inFlightRows_ : inFlightRows_ < 0 ? state.rows <= inFlightRows_ : true;
  }

  bool compatibleContinuation(const MixedViewState &state) const {
    if (!visible_ || retry_ || serial_ != state.navigationSerial || !retainsBatch(state) || state.status.error ||
        !state.source || state.source->resource() != resource_ || state.status.revision != revision_ ||
        state.width != width_ || !sameGeometry(app_.rasterGeometry().value_or(RasterPaintGeometry{}), geometry_)) {
      return false;
    }

    // Reuse only the last final geometry: invalidation, hiding and rearrangement revoke this observation.
    const auto layout = scene_.geometry(node_);

    if (!layout || layout->clip.empty()) {
      return false;
    }

    const auto size = layout->local.size();

    const auto targetLayout = mixedViewLayout(size, state.config);

    return targetLayout.flow == viewport_ && targetLayout.presentation == presentation_;
  }

  void applyCompletion(const std::shared_ptr<MixedViewState> &state) {
    if (completion_) {
      auto completed = std::exchange(completion_, {});

      if (completed->generation == generation_ && serial_ == state->navigationSerial && visible_) {
        if (completed->error) {
          fail(*state, *completed->error);
        } else if (completed->step.state == MixedProjectionState::MORE) {
          work_ = completed->work;
          dispatch(*state);
        } else if (completed->step.frame) {
          const auto &frame = *completed->step.frame;

          if (frame.intent.request.resource == state->source->resource() &&
              frame.intent.request.revision.dataRevision == state->status.revision &&
              frame.intent.viewport == viewport_ && frame.intent.presentation == presentation_ &&
              frame.intent.width == state->width && sameGeometry(frame.intent.geometry, geometry_)) {
            state->frame = completed->step.frame;
            state->frameNavigationSerial = serial_;
            state->status.anchor = frame.firstAnchor;
            state->status.firstRow = frame.globalTopRow;
            state->status.finalEnd = frame.finalEnd;
            state->status.effectiveColumnCount = frame.intent.presentation.columnCount;
            state->status.rowsPerColumn = frame.intent.presentation.viewport.height;
            state->status.visibleRowCapacity = frame.intent.viewport.height;
            state->status.error.reset();
            // layoutPrepared accepts this batch only while it remains part of
            // the bounded outstanding target. A reversal supersedes it instead.
            state->rows -= inFlightRows_;

            if (frame.intent.presentation.columnCount == 2 && frame.finalEnd && state->rows > 0) {
              state->rows = 0;
            }

            state->status.preparing = state->rows != 0;
            inFlightRows_ = 0;
            state->home = false;
            state->tail = false;
            state->reveal.reset();
            state->selectedLink.reset();
            work_.reset();
            (void)app_.tree().invalidate(node_, Invalidation::PAINT);
          } else {
            fail(*state, SourceError::REVISION_CHANGED);
          }
        } else {
          fail(*state, SourceError::INVALID_REPLY);
        }
      }
    }
  }

  void fail(MixedViewState &state, SourceError error) noexcept {
    inFlightRows_ = 0;
    inputSerial_ = state.serial;
    state.status.error = error;
    state.status.preparing = false;

    if (latest_) {
      latest_->cancel();
    }

    work_.reset();

    if (generation_ != std::numeric_limits<std::uint64_t>::max()) {
      ++generation_;
    }

    (void)app_.tree().invalidate(node_, Invalidation::PAINT);

    if (error != SourceError::CANCELLED && error != SourceError::CLOSED) {
      // An observer may retire the view; no access follows this report.
      (void)scene_.reportError(mixedError(node_, error));
    }
  }

  void dispatch(MixedViewState &state) {
    auto *executor = app_.background();

    if (!executor) {
      fail(state, SourceError::CONTEXT_ERROR);

      return;
    }

    if (!latest_) {
      latest_ = std::make_unique<BackgroundLatest>(*executor);
    }

    auto credit = state.source->budget()->reserve({JOB_BYTES, 0, 0, 0});

    if (!credit) {
      fail(state, credit.error());

      return;
    }

    auto job = std::make_unique<MixedJob>(work_, generation_, std::move(*credit), connection_.publisher,
                                          state.config.workerQuanta);
    const auto admitted = latest_->replace(std::move(job));

    if (!admitted) {
      fail(state, admitted.error() == BackgroundError::NO_MEMORY ? SourceError::NO_MEMORY : SourceError::CONTEXT_ERROR);

      return;
    }

    admissionRetained_ = *admitted == BackgroundAdmission::RETAINED;
  }

  ManagedScene &scene_;
  Application &app_;
  Node<MixedDocumentView> node_;
  std::weak_ptr<const void> lifetime_;
  std::weak_ptr<MixedViewState> state_;
  SchedulerConnection<UiDeliveryEnvelope> connection_;
  ActionBinding binding_;
  std::unique_ptr<BackgroundLatest> latest_;
  std::shared_ptr<MixedProjectionWork> work_;
  std::shared_ptr<const MixedCompletion> completion_;
  CellSize viewport_;
  MixedProjectionPresentation presentation_;
  RasterPaintGeometry geometry_;
  ModelResource resource_;
  WidthPolicy width_;
  std::uint64_t revision_{};
  std::uint64_t generation_{};
  std::uint64_t serial_{};
  std::uint64_t inputSerial_{};
  std::uint64_t observedSerial_{};
  std::int64_t inFlightRows_{};
  bool visible_{};
  bool closed_{};
  bool retry_{};
  bool admissionRetained_{};
};
} // namespace
} // namespace portals::detail

namespace portals::ui {
Description<MixedDocumentView> mixedDocument(std::shared_ptr<MixedDocumentSource> source, std::uint64_t revision,
                                             MixedDocumentViewConfig config, ControlStyle style) {
  return detail::Access::cold<MixedDocumentView>(
    [source = std::move(source), revision, config,
     style](ManagedScene &scene, Node<Widget> parent,
            detail::MountContext &) -> std::expected<Node<MixedDocumentView>, ManagedError> {
      if (!source || !revision) {
        return std::unexpected(portals::detail::mixedError({}, SourceError::INVALID_ARGUMENT));
      }

      auto credit = source->budget()->reserve({portals::detail::VIEW_BYTES, 0, 0, 1});

      if (!credit) {
        return std::unexpected(portals::detail::mixedError({}, credit.error()));
      }

      auto background = detail::SceneAccess::requireBackground(scene);

      if (!background) {
        return std::unexpected(background.error());
      }

      auto node = scene.emplace<MixedDocumentView>(parent, scene.widthPolicy(), config, style);

      if (!node) {
        return node;
      }

      auto &tree = detail::SceneAccess::application(scene).tree();
      std::shared_ptr<portals::detail::MixedViewState> state;
      const auto captured = tree.edit(*node, [&](MixedDocumentView &view) {
        state = portals::detail::MixedViewAccess::shared(view);
        state->credit = std::move(*credit);
        state->source = source;
        state->status.revision = revision;
      });

      if (!captured) {
        (void)scene.remove(*node);

        return std::unexpected(portals::detail::mixedError(*node, SourceError::CONTEXT_ERROR));
      }

      try {
        auto activity = std::make_shared<portals::detail::MixedActivity>(scene, *node, state);
        auto connected = activity->connect();

        if (connected) {
          connected = detail::SceneAccess::admitActivity(scene, activity);
        }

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

Description<MixedDocumentView> mixedDocument(Ref<MixedDocumentView> reference,
                                             std::shared_ptr<MixedDocumentSource> source, std::uint64_t revision,
                                             MixedDocumentViewConfig config, ControlStyle style) {
  return std::move(mixedDocument(std::move(source), revision, config, style)).reference(std::move(reference));
}
} // namespace portals::ui

namespace portals {
std::expected<void, ManagedError> setMixedDocumentFocusMarker(ManagedScene &scene, Node<MixedDocumentView> node,
                                                              bool show) {
  auto &tree = ui::detail::SceneAccess::application(scene).tree();
  bool changed{};
  const auto edited = tree.edit(node, [&](MixedDocumentView &view) {
    auto &config = detail::MixedViewAccess::state(view).config;

    changed = config.showFocusMarker != show;
    config.showFocusMarker = show;
  });

  if (!edited) {
    return std::unexpected(ManagedError{ManagedPhase::INPUT, node.id(), edited.error(), {}, {}});
  }

  if (changed) {
    const auto invalidated = tree.invalidate(node, Invalidation::PAINT);

    if (!invalidated) {
      return std::unexpected(ManagedError{ManagedPhase::INPUT, node.id(), invalidated.error(), {}, {}});
    }
  }

  return {};
}

std::expected<bool, ManagedError> selectMixedDocumentLink(ManagedScene &scene, Node<MixedDocumentView> node,
                                                          bool previous) {
  auto &tree = ui::detail::SceneAccess::application(scene).tree();
  bool selected{};
  const auto edited = tree.edit(node, [&](MixedDocumentView &view) {
    selected = detail::selectLink(detail::MixedViewAccess::state(view), previous);
  });

  if (!edited) {
    return std::unexpected(ManagedError{ManagedPhase::INPUT, node.id(), edited.error(), {}, {}});
  }

  if (selected) {
    const auto invalidated = tree.invalidate(node, Invalidation::PAINT);

    if (!invalidated) {
      return std::unexpected(ManagedError{ManagedPhase::INPUT, node.id(), invalidated.error(), {}, {}});
    }
  }

  return selected;
}

std::expected<std::optional<MixedAnchor>, TreeError> selectedMixedDocumentLink(WidgetTree &tree,
                                                                               Node<MixedDocumentView> node) {
  std::optional<MixedAnchor> target;
  const auto read = tree.read(node, [&](const MixedDocumentView &view) {
    target = detail::selectedLink(detail::MixedViewAccess::state(view));
  });

  if (!read) {
    return std::unexpected(read.error());
  }

  return target;
}

std::expected<void, ManagedError> setMixedDocumentModel(ManagedScene &scene, Node<MixedDocumentView> node,
                                                        std::shared_ptr<MixedDocumentSource> source,
                                                        std::uint64_t revision) {
  return setMixedDocumentModel(scene, node, std::move(source), revision, MixedDocumentFrameRetention::PRESERVE);
}

std::expected<void, ManagedError> setMixedDocumentModel(ManagedScene &scene, Node<MixedDocumentView> node,
                                                        std::shared_ptr<MixedDocumentSource> source,
                                                        std::uint64_t revision, MixedDocumentFrameRetention retention) {
  auto &tree = ui::detail::SceneAccess::application(scene).tree();
  SourceError error = SourceError::INVALID_ARGUMENT;
  bool admitted{};
  const auto edited = tree.edit(node, [&](MixedDocumentView &view) {
    auto &state = detail::MixedViewAccess::state(view);

    if (retention != MixedDocumentFrameRetention::PRESERVE && retention != MixedDocumentFrameRetention::DISCARD) {
      return;
    }

    if (!source || !revision || !state.source || source->budget() != state.source->budget()) {
      return;
    }

    if (!detail::bumpNavigation(state)) {
      error = SourceError::IDENTITY_EXHAUSTED;

      return;
    }

    state.source = std::move(source);
    state.status.revision = revision;
    state.status.error.reset();
    state.rows = 0;
    state.home = false;
    state.tail = false;
    state.reveal.reset();

    // Presentation replacement may retire old explicit colors immediately. Other
    // scene/worker owners keep their immutable resources and ordinary reflow retains.
    if (retention == MixedDocumentFrameRetention::DISCARD) {
      state.frame.reset();
      state.frameNavigationSerial = 0;
      state.selectedLink.reset();
      state.status.anchor.reset();
      state.status.firstRow.reset();
      state.status.effectiveColumnCount = 0;
      state.status.rowsPerColumn = 0;
      state.status.visibleRowCapacity = 0;
      state.status.finalEnd = false;
    }

    admitted = true;
  });

  if (!edited || !admitted) {
    return std::unexpected(detail::mixedError(node, edited ? error : SourceError::CONTEXT_ERROR));
  }

  return {};
}

std::expected<void, ManagedError> scrollMixedDocument(ManagedScene &scene, Node<MixedDocumentView> node,
                                                      std::int64_t rows) {
  bool admitted{};
  auto &tree = ui::detail::SceneAccess::application(scene).tree();
  const auto edited = tree.edit(node, [&](MixedDocumentView &view) {
    admitted = detail::moveRows(detail::MixedViewAccess::state(view), rows);
  });

  if (!edited || !admitted) {
    return std::unexpected(
      detail::mixedError(node, edited ? SourceError::IDENTITY_EXHAUSTED : SourceError::CONTEXT_ERROR));
  }

  return {};
}

std::expected<void, ManagedError> setMixedDocumentColumns(ManagedScene &scene, Node<MixedDocumentView> node,
                                                          std::uint8_t count) {
  auto &tree = ui::detail::SceneAccess::application(scene).tree();
  SourceError error = SourceError::INVALID_ARGUMENT;
  bool admitted{};
  const auto edited = tree.edit(node, [&](MixedDocumentView &view) {
    auto &state = detail::MixedViewAccess::state(view);

    if (count != 1 && count != 2) {
      return;
    }

    if (state.config.columnCount == count) {
      admitted = true;

      return;
    }

    if (!detail::bumpNavigation(state)) {
      error = SourceError::IDENTITY_EXHAUSTED;

      return;
    }

    state.config.columnCount = count;
    state.rows = 0;
    admitted = true;
  });

  if (!edited || !admitted) {
    return std::unexpected(detail::mixedError(node, edited ? error : SourceError::CONTEXT_ERROR));
  }

  return {};
}

std::expected<void, ManagedError> revealMixedDocument(ManagedScene &scene, Node<MixedDocumentView> node,
                                                      MixedAnchor anchor) {
  auto &tree = ui::detail::SceneAccess::application(scene).tree();
  SourceError error = SourceError::INVALID_ARGUMENT;
  bool admitted{};
  const auto edited = tree.edit(node, [&](MixedDocumentView &view) {
    auto &state = detail::MixedViewAccess::state(view);

    if (!state.source || anchor.resource != state.source->resource()) {
      error = SourceError::STALE_SOURCE;

      return;
    }

    if (detail::bumpNavigation(state)) {
      state.reveal = anchor;
      state.rows = 0;
      state.home = false;
      state.tail = false;
      admitted = true;
    } else {
      error = SourceError::IDENTITY_EXHAUSTED;
    }
  });

  if (!edited || !admitted) {
    return std::unexpected(detail::mixedError(node, edited ? error : SourceError::CONTEXT_ERROR));
  }

  return {};
}
} // namespace portals
