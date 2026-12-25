// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "windowed_line_edit_state.hpp"
#include <portals/ui.hpp>

#include <algorithm>
#include <cstring>
#include <utf8proc.h>
#include <utility>

namespace portals::detail {
namespace {
constexpr std::size_t JOB_METADATA_BYTES = 4096;

class AdmissionScope {
public:
  explicit AdmissionScope(bool &active) noexcept : active_(active) {
    active_ = true;
  }

  ~AdmissionScope() {
    active_ = false;
  }

private:
  bool &active_;
};

TreeError treeCause(SourceError error) noexcept {
  switch (error) {
  case SourceError::NO_MEMORY:
    return TreeError::NO_MEMORY;
  case SourceError::WRONG_THREAD:
    return TreeError::WRONG_THREAD;
  case SourceError::CLOSED:
    return TreeError::CLOSED;
  case SourceError::WOULD_BLOCK:
    return TreeError::WOULD_BLOCK;
  default:
    return TreeError::INVALID_ARGUMENT;
  }
}

ManagedError editorFailure(Node<WindowedLineEdit> node, TreeError error) {
  return ui::detail::error(node, error);
}

ManagedError editorSourceFailure(Node<Widget> node, SourceError source) {
  auto failure = ui::detail::error(node, treeCause(source));

  failure.source = source;

  return failure;
}

class WindowedEditorJob final : public BackgroundJob {
public:
  WindowedEditorJob(SourceCredit credit, std::shared_ptr<WindowedEditorWorker> worker, Publisher<int> wake)
      : credit_(std::move(credit)), worker_(std::move(worker)), wake_(std::move(wake)) {
  }

  void run(std::stop_token stop) noexcept override {
    worker_->turn(stop);
  }

  std::expected<void, AsyncError> publish() override {
    // The durable receipt is not a queued scheduler payload. Wake can neither
    // allocate nor turn a post-commit cancellation into a lost receipt/replay.
    wake_.wake();

    return {};
  }

private:
  SourceCredit credit_;
  std::shared_ptr<WindowedEditorWorker> worker_;
  Publisher<int> wake_;
};

bool isWrite(WindowedLineEditCommand kind) noexcept {
  return kind == WindowedLineEditCommand::INSERT || kind == WindowedLineEditCommand::ERASE_BACKWARD ||
         kind == WindowedLineEditCommand::ERASE_FORWARD || kind == WindowedLineEditCommand::CUT ||
         kind == WindowedLineEditCommand::UNDO || kind == WindowedLineEditCommand::REDO;
}
} // namespace

class WindowedEditorActivity final : public ui::detail::SceneActivity,
                                     public std::enable_shared_from_this<WindowedEditorActivity> {
public:
  struct ReadingPlace {
    std::weak_ptr<EditableDocument> model;
    EditableDocumentVersion version;
    EditableDocumentSelection selection;
    EditableDocumentVersion viewportVersion;
    std::uint64_t visibleFirst{};
    std::int32_t residual{};
    std::int32_t width{};
    WidthPolicy policy;
  };

  WindowedEditorActivity(ManagedScene &scene, Node<WindowedLineEdit> node, std::weak_ptr<WindowedLineEditState> state,
                         SourceCredit credit, ui::WindowedLineEditConfig config)
      : credit_(std::move(credit)), scene_(scene), app_(ui::detail::SceneAccess::application(scene)), node_(node),
        lifetime_(ui::detail::Access::lifetime(scene)), state_(std::move(state)), config_(std::move(config)),
        queue_(config_.options.maxPendingCommands), places_(config_.options.maxRememberedModels) {
  }

  ~WindowedEditorActivity() override {
    cancel();
  }

  bool active() const noexcept override {
    if (closed_ || lifetime_.expired() || state_.expired()) {
      return false;
    }

    // A synchronous callback may remove the node while service still retains
    // its state. Logical tree liveness, not weak expiry, closes further work.
    return app_.tree()
      .read(node_,
            [](const WindowedLineEdit &) {
            })
      .has_value();
  }

  void cancel() noexcept override {
    if (closed_) {
      return;
    }

    closed_ = true;

    if (worker_) {
      worker_->closed.store(true, std::memory_order_release);
    }

    ticket_.cancel();
    capacity_.disarm();
    capacity_ = {};
    pendingJob_.reset();
    binding_.disconnect();
    (void)wake_.subscription.disconnect();
    queue_.clear();
  }

  std::expected<void, ManagedError> connect(std::shared_ptr<EditableDocument> model) {
    auto wake = app_.tree().connect<int>(node_, [](Widget &, std::shared_ptr<const int>) {
    });

    if (!wake) {
      return std::unexpected(editorFailure(node_, wake.error()));
    }

    wake_ = std::move(*wake);
    auto bound = app_.router().bind(
      node_,
      [weak = weak_from_this()](WindowedLineEdit &, const RoutedEvent &event) {
        auto self = weak.lock();

        return self && self->active() ? self->inputEvent(event) : EventReply::IGNORED;
      },
      [weak = weak_from_this()](WindowedLineEdit &, bool focused) -> std::expected<void, TreeError> {
        if (auto self = weak.lock(); self && self->active()) {
          if (auto state = self->state_.lock()) {
            state->focused = focused;
            (void)self->app_.tree().invalidate(self->node_, Invalidation::PAINT);
          }
        }

        return {};
      });

    if (!bound) {
      return std::unexpected(editorFailure(node_, bound.error()));
    }

    binding_ = std::move(*bound);
    auto layout = scene_.onLayout(node_, [weak = weak_from_this()](const NodeGeometry &geometry) {
      if (auto self = weak.lock(); self && self->active()) {
        if (self->geometry_.surface.size() != geometry.surface.size()) {
          self->needsRefresh_ = true;
        }

        self->geometry_ = geometry;
        self->service();
      }
    });

    if (!layout) {
      return layout;
    }

    return setModel(std::move(model));
  }

  std::expected<void, ManagedError> setModel(std::shared_ptr<EditableDocument> model) {
    if (!active()) {
      return std::unexpected(editorFailure(node_, TreeError::CLOSED));
    }

    auto state = state_.lock();

    if (!state || !model) {
      return std::unexpected(editorFailure(node_, TreeError::INVALID_ARGUMENT));
    }

    if (count_ || busy_ || pendingJob_ || admitting_) {
      return std::unexpected(editorFailure(node_, TreeError::WOULD_BLOCK));
    }

    if (worker_ && worker_->model == model) {
      return {};
    }

    auto self = shared_from_this();
    AdmissionScope admission(admitting_);

    try {
      if (model->budget()->options().maxWork < 2) {
        return std::unexpected(editorSourceFailure(node_, SourceError::PAGE_TOO_LARGE));
      }

      auto capacity = model->budget()->observeCapacity(wake_.publisher);

      if (!capacity) {
        return std::unexpected(editorSourceFailure(node_, capacity.error()));
      }

      auto credit = model->budget()->reserve({WINDOWED_EDITOR_METADATA_BYTES, 0, 0, 1});

      if (!credit) {
        return std::unexpected(editorFailure(node_, treeCause(credit.error())));
      }

      auto delivery = ModelResource::create();

      if (!delivery) {
        return std::unexpected(editorFailure(node_, treeCause(delivery.error())));
      }

      auto next = std::make_shared<WindowedEditorWorker>(std::move(*credit), model, config_.options, state->width,
                                                         delivery->identity);
      const auto remembered = std::ranges::find_if(places_, [&](const auto &place) {
        return place.model.lock() == model;
      });

      if (remembered != places_.end()) {
        next->initialized = true;
        next->observation.version = remembered->version;
        next->selection = remembered->selection;
        next->preferredFirst = remembered->visibleFirst;
        next->viewportVersion = remembered->viewportVersion;
        next->preferredResidual =
          remembered->width == geometry_.surface.size().width && remembered->policy == state->width
            ? remembered->residual
            : 0;
      }

      // Prepare every fallible owner before publishing the replacement. The
      // synthetic refresh command is owned before the old binding is retired.
      auto refresh = makeCommand(next->model, WindowedLineEditCommand::REFRESH, {}, false, {}, {});

      if (!refresh) {
        return std::unexpected(editorFailure(node_, treeCause(refresh.error())));
      }

      if (!active()) {
        return std::unexpected(editorFailure(node_, TreeError::CLOSED));
      }

      if (worker_ && state->status.version.revision) {
        auto place = std::ranges::find_if(places_, [&](const auto &entry) {
          return entry.model.lock() == worker_->model;
        });

        if (place == places_.end()) {
          place = places_.begin() + static_cast<std::ptrdiff_t>(placeCursor_);
          placeCursor_ = (placeCursor_ + 1) % places_.size();
        }

        std::uint64_t visibleFirst = state->status.selection.cursor;
        std::int32_t residual{};
        auto viewportVersion = state->status.version;

        if (state->frame && state->frame->text) {
          viewportVersion = state->frame->version;
          visibleFirst = state->frame->last;
          std::int32_t column{};

          for (const auto &cluster : state->frame->text->graphemes()) {
            if (column + cluster.cells > state->scroll) {
              visibleFirst = state->frame->first + cluster.byte_begin;
              residual = std::clamp(state->scroll - column, 0, std::max(0, cluster.cells - 1));

              break;
            }

            column += cluster.cells;
          }
        }

        *place = {worker_->model,
                  state->status.version,
                  state->status.selection,
                  viewportVersion,
                  visibleFirst,
                  residual,
                  geometry_.surface.size().width,
                  state->width};
      }

      if (worker_) {
        worker_->closed.store(true, std::memory_order_release);
      }

      auto retired = std::exchange(worker_, std::move(next));
      auto retiredCapacity = std::exchange(capacity_, std::move(*capacity));
      capacityBlocked_ = false;
      executorEpoch_.reset();
      state->frame.reset();
      state->status = {};
      state->scroll = 0;
      head_ = 0;
      count_ = 1;
      bytes_ = 0;
      queue_[0] = std::move(*refresh);
      needsRefresh_ = false;
      updatePending(*state);
      (void)app_.tree().invalidate(node_, Invalidation::PAINT);

      return {};
    } catch (const std::bad_alloc &) {
      return std::unexpected(editorFailure(node_, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(editorFailure(node_, TreeError::CALLBACK_FAILED));
    }
  }

  std::expected<void, TreeError> admit(WindowedLineEditCommand kind, std::string_view input = {}, bool extend = false,
                                       EditableDocumentVersion version = {}, EditableDocumentSelection selection = {},
                                       TextHistoryKind historyKind = TextHistoryKind::TYPING) {
    if (!active() || !worker_) {
      return std::unexpected(TreeError::CLOSED);
    }

    if (admitting_) {
      return std::unexpected(TreeError::WOULD_BLOCK);
    }

    auto self = shared_from_this();
    AdmissionScope admission(admitting_);
    auto eligible = app_.tree().inputEligible(node_);

    if (!eligible || !*eligible || (config_.options.readOnly && isWrite(kind))) {
      return std::unexpected(eligible ? TreeError::WOULD_BLOCK : eligible.error());
    }

    if ((kind == WindowedLineEditCommand::SELECT && count_) || count_ == queue_.size() ||
        input.size() > config_.options.maxPendingBytes - bytes_) {
      return std::unexpected(TreeError::WOULD_BLOCK);
    }

    try {
      auto command = makeCommand(worker_->model, kind, input, extend, version, selection, historyKind);

      if (!command) {
        return std::unexpected(treeCause(command.error()));
      }

      queue_[(head_ + count_) % queue_.size()] = std::move(*command);
      ++count_;
      bytes_ += input.size();

      if (auto state = state_.lock()) {
        updatePending(*state);
      }

      return {};
    } catch (const std::bad_alloc &) {
      return std::unexpected(TreeError::NO_MEMORY);
    } catch (...) {
      return std::unexpected(TreeError::CALLBACK_FAILED);
    }
  }

  void service() noexcept override {
    if (!active()) {
      cancel();

      return;
    }

    try {
      auto state = state_.lock();

      if (!state || !worker_) {
        return;
      }

      const auto eligible = app_.tree().inputEligible(node_);

      state->enabled = eligible && *eligible;

      if (feedback_) {
        const auto feedback = std::exchange(feedback_, {});

        deliver(*feedback);

        if (!active()) {
          return;
        }
      }

      if (busy_ && worker_->ready.load(std::memory_order_acquire)) {
        busy_ = false;
        // Clear the handoff before any user callback can throw, remove this
        // node or bind another model. A later job must never observe old readiness.
        worker_->ready.store(false, std::memory_order_release);
        ticket_ = {};
        state->status.version = worker_->observation.version;
        state->status.selection = worker_->selection;
        state->status.byteExtent = worker_->observation.byteExtent;
        state->status.canUndo = worker_->observation.canUndo;
        state->status.canRedo = worker_->observation.canRedo;
        state->status.dirty = worker_->observation.dirty;

        if (worker_->frame) {
          const bool replaced = state->frame != worker_->frame;

          state->frame = worker_->frame;
          state->status.visibleFirst = worker_->frame->first;
          state->status.visibleLast = worker_->frame->last;

          if (replaced) {
            state->scroll = worker_->frame->initialScroll;
            (void)app_.tree().invalidate(node_, Invalidation::PAINT);
          }
        }

        if (worker_->clipboardReady) {
          clipboard(*state);

          if (!active()) {
            return;
          }
        }

        if (worker_->terminal) {
          const auto result = worker_->result;
          const auto consumed = std::move(queue_[head_]);

          bytes_ -= consumed->size;
          head_ = (head_ + 1) % queue_.size();
          --count_;

          if (!count_) {
            // Failure poisons admitted dependants, not a new causal chain.
            // A later START still checks the exact source and byte version.
            worker_->chainFailed = false;
          }

          state->status.result = result;
          state->status.preparing = count_ != 0;
          updatePending(*state);
          worker_->command.reset();
          deliver(result);

          if (!active()) {
            return;
          }
        }
      }

      if (!count_ && needsRefresh_) {
        needsRefresh_ = false;
        (void)admit(WindowedLineEditCommand::REFRESH);
      }

      if (busy_ || !count_ || !geometry_.valid || geometry_.clip.empty()) {
        return;
      }

      if (!pendingJob_) {
        if (!worker_->command) {
          worker_->start(queue_[head_], std::max(1, geometry_.surface.size().width));
        }

        if (worker_->phase == WindowedEditorWorker::Phase::CLIPBOARD_WAIT &&
            !worker_->clipboardAcknowledgement.load(std::memory_order_acquire)) {
          return;
        }

        if (capacityBlocked_ && !capacity_.takeReady()) {
          return;
        }

        capacityBlocked_ = false;
        const SourceBudgetUsage demand{JOB_METADATA_BYTES, 0, 1, 0};
        auto credit = capacity_.reserve(demand, demand);

        if (!credit) {
          if (credit.error() == SourceError::WOULD_BLOCK) {
            auto armed = capacity_.arm(demand);

            if (armed) {
              capacityBlocked_ = true;
            } else {
              failCurrent(windowedSourceError(armed.error()));
            }
          } else {
            failCurrent(windowedSourceError(credit.error()));
          }

          return;
        }

        pendingJob_ = std::make_unique<WindowedEditorJob>(std::move(*credit), worker_, wake_.publisher);
      }

      auto *executor = app_.background();

      if (!executor) {
        WindowedLineEditError failure;

        failure.background = BackgroundError::UNAVAILABLE;
        failCurrent(failure);

        return;
      }

      const auto epoch = executor->capacityEpoch();

      if (executorEpoch_ && *executorEpoch_ == epoch) {
        return;
      }

      executorEpoch_.reset();
      auto admitted = executor->submit(pendingJob_);

      if (!admitted) {
        if (admitted.error() == BackgroundError::WOULD_BLOCK) {
          // Sampled before submit: a release racing with refusal cannot be lost.
          executorEpoch_ = epoch;
        } else {
          WindowedLineEditError failure;

          failure.background = admitted.error();
          failCurrent(failure);
        }

        return;
      }

      ticket_ = std::move(*admitted);
      busy_ = true;
    } catch (const std::bad_alloc &) {
      failCurrent(windowedSourceError(SourceError::NO_MEMORY));
    } catch (...) {
      failCurrent(windowedSourceError(SourceError::CALLBACK_FAILED));
    }
  }

private:
  void failCurrent(WindowedLineEditError error) noexcept {
    if (!active() || busy_ || !worker_ || !worker_->command) {
      return;
    }

    pendingJob_.reset();
    capacity_.disarm();
    capacityBlocked_ = false;
    executorEpoch_.reset();
    worker_->fail(error);
    worker_->ready.store(true, std::memory_order_release);
    busy_ = true;
    wake_.publisher.wake();
  }

  std::expected<std::shared_ptr<WindowedEditorCommand>, SourceError>
  makeCommand(const std::shared_ptr<EditableDocument> &model, WindowedLineEditCommand kind, std::string_view input,
              bool extend, EditableDocumentVersion version, EditableDocumentSelection selection,
              TextHistoryKind historyKind = TextHistoryKind::TYPING) {
    if (sequence_ == std::numeric_limits<std::uint64_t>::max() || input.size() > config_.options.maxPendingBytes) {
      return std::unexpected(SourceError::POSITION_EXHAUSTED);
    }

    auto credit = model->budget()->reserve({JOB_METADATA_BYTES + input.size(), 0, 0, 0});

    if (!credit) {
      return std::unexpected(credit.error());
    }

    auto command = std::make_shared<WindowedEditorCommand>();

    command->credit = std::move(*credit);
    command->bytes = std::make_unique<char[]>(std::max<std::size_t>(1, input.size()));

    if (!input.empty()) {
      std::memcpy(command->bytes.get(), input.data(), input.size());
    }

    command->size = input.size();
    command->sequence = ++sequence_;
    command->kind = kind;
    command->extend = extend;
    command->historyKind = historyKind;
    command->version = version;
    command->selection = selection;

    return command;
  }

  void updatePending(WindowedLineEditState &state) noexcept {
    state.status.pendingCommands = count_;
    state.status.pendingBytes = bytes_;
    state.status.preparing = count_ != 0;
  }

  void observerFailure(const WindowedLineEditResult &original, TreeError error,
                       const std::shared_ptr<WindowedEditorWorker> &origin) noexcept {
    if (!active()) {
      return;
    }

    if (auto state = state_.lock(); state && worker_ == origin) {
      auto failed = original;

      if (!failed.error) {
        failed.error.emplace();
      }

      failed.error->tree = error;
      state->status.result = failed;
    }

    (void)scene_.reportError(editorFailure(node_, error));
  }

  void deliver(const WindowedLineEditResult &result) noexcept {
    const auto origin = worker_;

    try {
      auto callback = config_.result;

      if (!callback) {
        return;
      }

      const auto invoked = callback(result);

      if (active() && !invoked) {
        observerFailure(result, invoked.error(), origin);
      }
    } catch (const std::bad_alloc &) {
      observerFailure(result, TreeError::NO_MEMORY, origin);
    } catch (...) {
      observerFailure(result, TreeError::CALLBACK_FAILED, origin);
    }
  }

  void recordFailure(WindowedLineEditCommand command, TreeError error) noexcept {
    try {
      auto state = state_.lock();

      if (!state || !active()) {
        return;
      }

      WindowedLineEditError failure;

      failure.tree = error;
      const WindowedLineEditResult result{0, command, WindowedLineEditOutcome::REFUSED, {}, failure};

      state->status.result = result;
      feedback_ = result;
      (void)app_.tree().invalidate(node_, Invalidation::PAINT);
    } catch (...) {
    }
  }

  void clipboard(WindowedLineEditState &) {
    const auto owner = worker_;

    // Consume this UI-side effect before any callback or continuation can fail.
    owner->clipboardReady = false;

    const auto clipboard = config_.clipboard;
    std::expected<void, TreeError> copied = std::unexpected(TreeError::INVALID_ARGUMENT);

    try {
      if (clipboard) {
        copied = clipboard->write({owner->clipboardBytes.get(), owner->clipboardSize});
      }
    } catch (const std::bad_alloc &) {
      copied = std::unexpected(TreeError::NO_MEMORY);
    } catch (...) {
      copied = std::unexpected(TreeError::CALLBACK_FAILED);
    }

    if (!active() || worker_ != owner) {
      owner->closed.store(true, std::memory_order_release);

      return;
    }

    owner->clipboardFailure = copied ? std::nullopt : std::optional{copied.error()};
    owner->clipboardAcknowledgement.store(copied ? 1 : -1, std::memory_order_release);
  }

  void paste() {
    const auto clipboard = config_.clipboard;

    if (!clipboard) {
      recordFailure(WindowedLineEditCommand::INSERT, TreeError::INVALID_ARGUMENT);

      return;
    }

    const auto owner = worker_;
    auto reservation =
      owner->model->budget()->reserve({config_.options.maxClipboardBytes + JOB_METADATA_BYTES, 0, 0, 0});

    if (!reservation) {
      recordFailure(WindowedLineEditCommand::INSERT, treeCause(reservation.error()));

      return;
    }

    auto bytes = clipboard->read(config_.options.maxClipboardBytes);

    if (!active()) {
      return;
    }

    if (worker_ != owner) {
      recordFailure(WindowedLineEditCommand::INSERT, TreeError::WOULD_BLOCK);

      return;
    }

    if (!bytes || bytes->size() > config_.options.maxClipboardBytes) {
      recordFailure(WindowedLineEditCommand::INSERT, bytes ? TreeError::INVALID_ARGUMENT : bytes.error());

      return;
    }

    const auto admitted = admit(WindowedLineEditCommand::INSERT, *bytes, false, {}, {}, TextHistoryKind::PASTE);

    if (!admitted) {
      recordFailure(WindowedLineEditCommand::INSERT, admitted.error());
    }
  }

  EventReply inputEvent(const RoutedEvent &event) {
    std::optional<WindowedLineEditCommand> command;

    try {
      bool extend{};
      TextHistoryKind historyKind{TextHistoryKind::TYPING};
      std::string_view bytes;
      std::array<char, 4> scalar{};

      if (const auto *action = std::get_if<ActionEvent>(&event)) {
        extend = action->modifiers.shift;

        switch (action->action) {
        case Action::MOVE_LEFT:
          command = WindowedLineEditCommand::LEFT;
          break;
        case Action::MOVE_RIGHT:
          command = WindowedLineEditCommand::RIGHT;
          break;
        case Action::MOVE_HOME:
          command = WindowedLineEditCommand::HOME;
          break;
        case Action::MOVE_END:
          command = WindowedLineEditCommand::END;
          break;
        case Action::ERASE_BACKWARD:
          command = WindowedLineEditCommand::ERASE_BACKWARD;
          break;
        case Action::ERASE_FORWARD:
          command = WindowedLineEditCommand::ERASE_FORWARD;
          break;
        case Action::CANCEL:
          command = WindowedLineEditCommand::REFRESH;
          break;
        default:
          return EventReply::IGNORED;
        }
      } else if (const auto *key = std::get_if<KeyEvent>(&event)) {
        if (key->action == KeyAction::RELEASE || key->key != InputKey::CHARACTER || !key->modifiers.control ||
            key->modifiers.alt || key->modifiers.super) {
          return EventReply::IGNORED;
        }

        const auto letter = key->scalar >= U'A' && key->scalar <= U'Z' ? key->scalar + U'a' - U'A' : key->scalar;

        switch (letter) {
        case U'a':
          command = WindowedLineEditCommand::SELECT_ALL;
          break;
        case U'c':
          command = WindowedLineEditCommand::COPY;
          break;
        case U'x':
          command = WindowedLineEditCommand::CUT;
          break;
        case U'v':
          command = WindowedLineEditCommand::INSERT;
          paste();
          return EventReply::HANDLED;
        case U'z':
          command = key->modifiers.shift ? WindowedLineEditCommand::REDO : WindowedLineEditCommand::UNDO;
          break;
        case U'y':
          command = WindowedLineEditCommand::REDO;
          break;
        default:
          return EventReply::IGNORED;
        }
      } else if (const auto *text = std::get_if<TextInputEvent>(&event)) {
        if (text->modifiers.control || text->modifiers.alt || text->modifiers.super) {
          return EventReply::IGNORED;
        }

        command = WindowedLineEditCommand::INSERT;

        const auto size = utf8proc_encode_char(static_cast<utf8proc_int32_t>(text->scalar),
                                               reinterpret_cast<utf8proc_uint8_t *>(scalar.data()));

        if (size <= 0) {
          recordFailure(*command, TreeError::INVALID_ARGUMENT);

          return EventReply::HANDLED;
        }

        bytes = {scalar.data(), static_cast<std::size_t>(size)};
      } else if (const auto *paste = std::get_if<PasteInputEvent>(&event)) {
        bytes = paste->bytes;
        command = WindowedLineEditCommand::INSERT;
        historyKind = TextHistoryKind::PASTE;
      } else if (const auto *mouse = std::get_if<MouseInputEvent>(&event)) {
        if (mouse->button != MouseButton::LEFT || mouse->action != MouseAction::PRESS) {
          return EventReply::IGNORED;
        }

        command = WindowedLineEditCommand::SELECT;

        auto state = state_.lock();

        if (!state || !state->frame || !state->frame->text || !geometry_.valid) {
          recordFailure(*command, TreeError::WOULD_BLOCK);

          return EventReply::HANDLED;
        }

        const auto cell = static_cast<std::int64_t>(mouse->column) - geometry_.surface.origin().x + state->scroll;
        std::int64_t column{};
        auto offset = state->frame->last;

        for (const auto &cluster : state->frame->text->graphemes()) {
          if (cell < column + cluster.cells) {
            offset = state->frame->first + cluster.byte_begin;

            break;
          }

          column += cluster.cells;
        }

        const auto selected =
          EditableDocumentSelection{offset, mouse->modifiers.shift ? state->status.selection.anchor : offset};
        const auto admitted = admit(WindowedLineEditCommand::SELECT, {}, false, state->frame->version, selected);

        if (!admitted) {
          recordFailure(*command, admitted.error());
        }

        return EventReply::HANDLED;
      }

      if (!command) {
        return EventReply::IGNORED;
      }

      const auto admitted = admit(*command, bytes, extend, {}, {}, historyKind);

      if (!admitted) {
        recordFailure(*command, admitted.error());
      }

      return EventReply::HANDLED;
    } catch (const std::bad_alloc &) {
      recordFailure(command.value_or(WindowedLineEditCommand::REFRESH), TreeError::NO_MEMORY);
    } catch (...) {
      recordFailure(command.value_or(WindowedLineEditCommand::REFRESH), TreeError::CALLBACK_FAILED);
    }

    return EventReply::HANDLED;
  }

  SourceCredit credit_;
  ManagedScene &scene_;
  Application &app_;
  Node<WindowedLineEdit> node_;
  std::weak_ptr<const void> lifetime_;
  std::weak_ptr<WindowedLineEditState> state_;
  ui::WindowedLineEditConfig config_;
  std::vector<std::shared_ptr<WindowedEditorCommand>> queue_;
  std::vector<ReadingPlace> places_;
  std::shared_ptr<WindowedEditorWorker> worker_;
  SourceCapacityObserver capacity_;
  SchedulerConnection<int> wake_;
  ActionBinding binding_;
  BackgroundTicket ticket_;
  std::unique_ptr<BackgroundJob> pendingJob_;
  NodeGeometry geometry_;
  std::size_t head_{};
  std::size_t count_{};
  std::size_t bytes_{};
  std::size_t placeCursor_{};
  std::uint64_t sequence_{};
  bool busy_{};
  bool closed_{};
  bool needsRefresh_{};
  bool admitting_{};
  bool capacityBlocked_{};
  std::optional<std::uint64_t> executorEpoch_;
  std::optional<WindowedLineEditResult> feedback_;
};

std::expected<std::shared_ptr<WindowedEditorActivity>, ManagedError> windowedActivity(ManagedScene &scene,
                                                                                      Node<WindowedLineEdit> node) {
  std::shared_ptr<WindowedEditorActivity> activity;
  auto read = ui::detail::SceneAccess::application(scene).tree().edit(node, [&](WindowedLineEdit &widget) {
    activity = WindowedLineEditAccess::shared(widget)->activity.lock();
  });

  if (!read || !activity) {
    return std::unexpected(editorFailure(node, read ? TreeError::CLOSED : read.error()));
  }

  return activity;
}
} // namespace portals::detail

namespace portals::ui {
Description<WindowedLineEdit> windowedLineEdit(std::shared_ptr<EditableDocument> model, WindowedLineEditConfig config) {
  auto recipe = detail::Access::cold<WindowedLineEdit>(
    [model = std::move(model),
     config = std::move(config)](ManagedScene &scene, Node<Widget> parent,
                                 detail::MountContext &) -> std::expected<Node<WindowedLineEdit>, ManagedError> {
      if (!model || !portals::detail::validWindowedEditorOptions(config.options)) {
        return std::unexpected(detail::error(parent, TreeError::INVALID_ARGUMENT));
      }

      auto allowed = detail::SceneAccess::requireBackground(scene);

      if (!allowed) {
        return std::unexpected(allowed.error());
      }

      constexpr auto MAX = std::numeric_limits<std::size_t>::max();
      const auto queueBytes =
        config.options.maxPendingCommands * sizeof(std::shared_ptr<portals::detail::WindowedEditorCommand>);
      const auto available = MAX - portals::detail::WINDOWED_EDITOR_METADATA_BYTES - queueBytes;

      if (config.options.maxRememberedModels >
          available / sizeof(portals::detail::WindowedEditorActivity::ReadingPlace)) {
        return std::unexpected(detail::error(parent, TreeError::INVALID_ARGUMENT));
      }

      const auto metadata =
        portals::detail::WINDOWED_EDITOR_METADATA_BYTES + queueBytes +
        config.options.maxRememberedModels * sizeof(portals::detail::WindowedEditorActivity::ReadingPlace);
      auto reserved = model->budget()->reserve({metadata, 0, 0, 1});

      if (!reserved) {
        return std::unexpected(detail::error(parent, portals::detail::treeCause(reserved.error())));
      }

      auto node = scene.emplace<WindowedLineEdit>(parent, config.options, scene.widthPolicy(), config.policy);

      if (!node) {
        return node;
      }

      auto &tree = detail::SceneAccess::application(scene).tree();
      std::shared_ptr<portals::detail::WindowedLineEditState> state;
      auto read = tree.edit(*node, [&](WindowedLineEdit &widget) {
        state = portals::detail::WindowedLineEditAccess::shared(widget);
      });

      if (!read) {
        (void)scene.remove(*node);

        return std::unexpected(detail::error(parent, read.error()));
      }

      auto activity =
        std::make_shared<portals::detail::WindowedEditorActivity>(scene, *node, state, std::move(*reserved), config);
      auto connected = activity->connect(model);

      if (!connected) {
        const auto failure = connected.error();

        activity->cancel();
        (void)scene.remove(*node);

        return std::unexpected(failure);
      }

      state->activity = activity;
      auto admitted = detail::SceneAccess::admitActivity(scene, activity);

      if (!admitted) {
        const auto failure = admitted.error();

        activity->cancel();
        (void)scene.remove(*node);

        return std::unexpected(failure);
      }

      // The widget owns the activity; the scene's active-cycle registry is weak.
      state->activityOwner = activity;

      return node;
    });

  return detail::Access::intrinsicStyle(detail::Access::configuredControl(std::move(recipe), "WindowedLineEdit"),
                                        StyleTarget{.type = "WindowedLineEdit", .control = true});
}

Description<WindowedLineEdit> windowedLineEdit(Ref<WindowedLineEdit> reference, std::shared_ptr<EditableDocument> model,
                                               WindowedLineEditConfig config) {
  return std::move(windowedLineEdit(std::move(model), std::move(config))).reference(std::move(reference));
}
} // namespace portals::ui

namespace portals {
std::expected<void, ManagedError> setWindowedLineEditModel(ManagedScene &scene, Node<WindowedLineEdit> node,
                                                           std::shared_ptr<EditableDocument> model) {
  auto activity = detail::windowedActivity(scene, node);

  return activity ? (*activity)->setModel(std::move(model)) : std::unexpected(activity.error());
}

std::expected<void, ManagedError> selectWindowedLineEdit(ManagedScene &scene, Node<WindowedLineEdit> node,
                                                         EditableDocumentVersion version,
                                                         EditableDocumentSelection selection) {
  auto activity = detail::windowedActivity(scene, node);

  if (!activity) {
    return std::unexpected(activity.error());
  }

  auto admitted = (*activity)->admit(WindowedLineEditCommand::SELECT, {}, false, version, selection);

  return admitted ? std::expected<void, ManagedError>{}
                  : std::unexpected(detail::editorFailure(node, admitted.error()));
}

std::expected<void, ManagedError> refreshWindowedLineEdit(ManagedScene &scene, Node<WindowedLineEdit> node) {
  auto activity = detail::windowedActivity(scene, node);

  if (!activity) {
    return std::unexpected(activity.error());
  }

  auto admitted = (*activity)->admit(WindowedLineEditCommand::REFRESH);

  return admitted ? std::expected<void, ManagedError>{}
                  : std::unexpected(detail::editorFailure(node, admitted.error()));
}

std::expected<void, ManagedError> traverseWindowedLineEdit(ManagedScene &scene, Node<WindowedLineEdit> node,
                                                           bool undo) {
  auto activity = detail::windowedActivity(scene, node);

  if (!activity) {
    return std::unexpected(activity.error());
  }

  auto admitted = (*activity)->admit(undo ? WindowedLineEditCommand::UNDO : WindowedLineEditCommand::REDO);

  return admitted ? std::expected<void, ManagedError>{}
                  : std::unexpected(detail::editorFailure(node, admitted.error()));
}
} // namespace portals

namespace portals::ui::detail {
std::expected<void, ManagedError> windowedEditorModel(const std::shared_ptr<RefTarget> &target,
                                                      Node<WindowedLineEdit> node,
                                                      std::shared_ptr<EditableDocument> model,
                                                      std::source_location origin) {
  auto scene = eventScene(target);

  if (!scene) {
    return std::unexpected(scene.error());
  }

  auto result = setWindowedLineEditModel(**scene, node, std::move(model));

  if (!result) {
    result.error().registrationOrigin = origin;
  }

  return result;
}

std::expected<WindowedLineEditStatus, ManagedError> windowedEditorStatus(const std::shared_ptr<RefTarget> &target,
                                                                         Node<WindowedLineEdit> node) {
  auto scene = eventScene(target);

  if (!scene) {
    return std::unexpected(scene.error());
  }

  auto result = windowedLineEditStatus(SceneAccess::application(**scene).tree(), node);

  return result ? std::expected<WindowedLineEditStatus, ManagedError>{*result}
                : std::unexpected(error(node, result.error()));
}

std::expected<void, ManagedError> windowedEditorSelect(const std::shared_ptr<RefTarget> &target,
                                                       Node<WindowedLineEdit> node, EditableDocumentVersion version,
                                                       EditableDocumentSelection selection,
                                                       std::source_location origin) {
  auto scene = eventScene(target);

  if (!scene) {
    return std::unexpected(scene.error());
  }

  auto result = selectWindowedLineEdit(**scene, node, version, selection);

  if (!result) {
    result.error().registrationOrigin = origin;
  }

  return result;
}

std::expected<void, ManagedError> windowedEditorRefresh(const std::shared_ptr<RefTarget> &target,
                                                        Node<WindowedLineEdit> node, std::source_location origin) {
  auto scene = eventScene(target);

  if (!scene) {
    return std::unexpected(scene.error());
  }

  auto result = refreshWindowedLineEdit(**scene, node);

  if (!result) {
    result.error().registrationOrigin = origin;
  }

  return result;
}

std::expected<void, ManagedError> windowedEditorHistory(const std::shared_ptr<RefTarget> &target,
                                                        Node<WindowedLineEdit> node, bool undo,
                                                        std::source_location origin) {
  auto scene = eventScene(target);

  if (!scene) {
    return std::unexpected(scene.error());
  }

  auto result = traverseWindowedLineEdit(**scene, node, undo);

  if (!result) {
    result.error().registrationOrigin = origin;
  }

  return result;
}
} // namespace portals::ui::detail
