// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "text_area_state.hpp"
#include <portals/ui.hpp>
#include <portals/ui_text_area.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace portals::detail {
namespace {
TreeError documentCause(TextDocumentError failure) noexcept {
  switch (failure) {
  case TextDocumentError::NO_MEMORY:
    return TreeError::NO_MEMORY;
  case TextDocumentError::WOULD_BLOCK:
    return TreeError::WOULD_BLOCK;
  case TextDocumentError::EXHAUSTED:
    return TreeError::IDENTITY_EXHAUSTED;
  case TextDocumentError::STALE:
    return TreeError::STALE_NODE;
  default:
    return TreeError::INVALID_ARGUMENT;
  }
}

ManagedError areaError(Node<TextArea> node, TreeError cause) {
  return ui::detail::error(node, cause);
}

ManagedError areaError(Node<TextArea> node, TextDocumentError cause) {
  auto failure = areaError(node, documentCause(cause));
  failure.textDocument = cause;

  return failure;
}

class AreaAdmission {
public:
  explicit AreaAdmission(std::shared_ptr<TextAreaState> state) : state_(std::move(state)) {
    state_->admitting = true;
  }

  ~AreaAdmission() {
    state_->admitting = false;
  }

private:
  std::shared_ptr<TextAreaState> state_;
};

class TextAreaActivity final : public ui::detail::SceneActivity, public std::enable_shared_from_this<TextAreaActivity> {
public:
  TextAreaActivity(ManagedScene &scene, Node<TextArea> node, std::weak_ptr<TextAreaState> state,
                   ui::TextAreaConfig config)
      : scene_(scene), app_(ui::detail::SceneAccess::application(scene)), node_(node),
        lifetime_(ui::detail::Access::lifetime(scene)), state_(std::move(state)), config_(std::move(config)) {
  }

  bool active() const noexcept override {
    if (closed_ || lifetime_.expired() || state_.expired()) {
      return false;
    }

    return app_.tree()
      .read(node_,
            [](const TextArea &) {
            })
      .has_value();
  }

  void cancel() noexcept override {
    closed_ = true;
    binding_.disconnect();
  }

  std::expected<void, ManagedError> connect() {
    auto bound = app_.router().bind(
      node_,
      [weak = weak_from_this()](TextArea &, const RoutedEvent &event) {
        auto self = weak.lock();

        return self && self->active() ? self->route(event) : EventReply::IGNORED;
      },
      [weak = weak_from_this()](TextArea &, bool focused) -> std::expected<void, TreeError> {
        if (auto self = weak.lock(); self && self->active()) {
          if (auto state = self->state_.lock()) {
            state->focused = focused;
            state->document->stopGrouping();
            (void)self->app_.tree().invalidate(self->node_, Invalidation::PAINT);
          }
        }

        return {};
      });

    if (!bound) {
      return std::unexpected(areaError(node_, bound.error()));
    }

    binding_ = std::move(*bound);
    auto layout = scene_.onLayout(node_, [weak = weak_from_this()](const NodeGeometry &geometry) {
      if (auto self = weak.lock()) {
        self->geometry_ = geometry;
      }
    });

    if (!layout) {
      return layout;
    }

    TextAreaResult initial;
    auto checked = app_.tree().edit(node_, [&](TextArea &widget) {
      initial = widget.sync(false, true);
    });

    if (!checked) {
      return std::unexpected(areaError(node_, checked.error()));
    }

    if (initial.documentError) {
      return std::unexpected(areaError(node_, *initial.documentError));
    }

    if (initial.presentationError) {
      return std::unexpected(areaError(node_, *initial.presentationError));
    }

    return {};
  }

  void layoutPrepared(const LayoutSnapshot &snapshot) noexcept override {
    const auto geometry = snapshot.geometry(node_);

    if (geometry) {
      visible_ = geometry->visible;
      geometry_ = geometry->geometry;
    }

    service();
  }

  void service() noexcept override {
    auto state = state_.lock();

    if (!active() || !state || state->admitting || !visible_) {
      return;
    }

    try {
      const auto eligible = app_.tree().inputEligible(node_);
      const auto focused = app_.router().focused();

      if (!active()) {
        return;
      }

      TextAreaResult result;
      auto checked = app_.tree().edit(node_, [&](TextArea &widget) {
        result = widget.sync(focused && *focused == node_, eligible && *eligible);
      });

      if (checked && result.changed) {
        (void)app_.tree().invalidate(node_, Invalidation::PAINT);
      }

      if (!checked && checked.error() != TreeError::WOULD_BLOCK) {
        (void)scene_.reportError(areaError(node_, checked.error()));
      }
    } catch (...) {
      // Service cannot leak exceptions through the existing activity boundary.
    }
  }

  std::expected<TextAreaResult, ManagedError> command(TextAreaCommand command, std::string_view input,
                                                      std::optional<TextSelection> selected = {}, bool extend = false,
                                                      std::int64_t amount = 0) {
    auto state = state_.lock();

    if (!active() || !state) {
      return std::unexpected(areaError(node_, TreeError::CLOSED));
    }

    if (state->admitting) {
      return std::unexpected(areaError(node_, TreeError::WOULD_BLOCK));
    }

    auto keepAlive = shared_from_this();
    AreaAdmission admission(state);
    auto eligible = requireEligibility(*state);

    if (!eligible) {
      TextAreaResult refused;
      refused.presentationError = eligible.error();

      return finish(refused, state);
    }

    auto result = perform([&](TextArea &widget) {
      return widget.command(command, input, extend, selected, amount);
    });

    return finish(std::move(result), state);
  }

  std::expected<TextAreaResult, ManagedError> readOnly(bool value) {
    auto state = state_.lock();

    if (!active() || !state) {
      return std::unexpected(areaError(node_, TreeError::CLOSED));
    }

    if (state->admitting) {
      return std::unexpected(areaError(node_, TreeError::WOULD_BLOCK));
    }

    auto keepAlive = shared_from_this();
    AreaAdmission admission(state);

    return finish(perform([&](TextArea &widget) {
                    return widget.setReadOnly(value);
                  }),
                  state);
  }

private:
  std::expected<void, TreeError> requireEligibility(TextAreaState &state) {
    const auto eligible = app_.tree().inputEligible(node_);

    if (!eligible) {
      return std::unexpected(eligible.error());
    }

    // Eligibility is live admission state, not the last preparation snapshot.
    state.enabled = *eligible;

    if (!*eligible) {
      return std::unexpected(TreeError::WOULD_BLOCK);
    }

    return {};
  }

  template <class Function> std::expected<TextAreaResult, ManagedError> perform(Function function) {
    TextAreaResult result;
    auto checked = app_.tree().edit(node_, [&](TextArea &widget) {
      result = function(widget);
    });

    if (!checked) {
      return std::unexpected(areaError(node_, checked.error()));
    }

    if (result.changed) {
      auto invalidated = app_.tree().invalidate(node_, Invalidation::PAINT);

      if (!invalidated) {
        result.presentationError = invalidated.error();
      }
    }

    return result;
  }

  std::expected<TextAreaResult, ManagedError> finish(std::expected<TextAreaResult, ManagedError> result,
                                                     const std::shared_ptr<TextAreaState> &state) {
    if (!result || !active() || !config_.result) {
      return result;
    }

    // The executing activity owns its callable independently of widget removal.
    try {
      const auto observed = config_.result(*result);

      if (!observed) {
        result->presentationError = observed.error();
      }
    } catch (const std::bad_alloc &) {
      result->presentationError = TreeError::NO_MEMORY;
    } catch (...) {
      result->presentationError = TreeError::CALLBACK_FAILED;
    }

    state->last = *result;

    if (active() && result->presentationError) {
      (void)scene_.reportError(areaError(node_, *result->presentationError));
    }

    return result;
  }

  void report(const std::expected<TextAreaResult, ManagedError> &result) {
    if (!result && active()) {
      (void)scene_.reportError(result.error());
    }
  }

  void clipboard(bool paste, bool cut) {
    auto state = state_.lock();

    if (!active() || !state || state->admitting) {
      return;
    }

    auto keepAlive = shared_from_this();
    AreaAdmission admission(state);
    TextAreaResult result;
    auto eligible = requireEligibility(*state);

    if (!eligible) {
      result.presentationError = eligible.error();
      (void)finish(result, state);

      return;
    }

    std::optional<TextAreaClipboardSnapshot> snapshot;
    auto captured = app_.tree().read(node_, [&](const TextArea &widget) {
      const auto status = widget.status();

      if (!status.enabled || ((paste || cut) && status.readOnly)) {
        result.presentationError = TreeError::WOULD_BLOCK;

        return;
      }

      auto value = widget.clipboardSnapshot();

      if (value) {
        snapshot.emplace(std::move(*value));
      } else {
        result.documentError = value.error();
      }
    });

    if (!captured) {
      report(std::unexpected(areaError(node_, captured.error())));

      return;
    }

    if (!snapshot) {
      (void)finish(result, state);

      return;
    }

    const auto service = config_.clipboard;
    std::optional<std::string> input;

    try {
      if (!service) {
        result.presentationError = TreeError::INVALID_ARGUMENT;
      } else if (paste) {
        auto bytes = service->read(state->options.maxClipboardBytes);

        if (!bytes) {
          result.presentationError = bytes.error();
        } else if (bytes->size() > state->options.maxClipboardBytes) {
          result.presentationError = TreeError::WOULD_BLOCK;
        } else {
          // Count construction keeps checked-library proxy allocation throwable.
          input.emplace(0, '\0');
          input->assign(*bytes);
        }
      } else {
        const auto written = service->write(snapshot->bytes);

        if (!written) {
          result.presentationError = written.error();
        }
      }
    } catch (const std::bad_alloc &) {
      result.presentationError = TreeError::NO_MEMORY;
    } catch (...) {
      result.presentationError = TreeError::CALLBACK_FAILED;
    }

    if (!active()) {
      return;
    }

    bool matches = false;
    auto checked = app_.tree().read(node_, [&](const TextArea &widget) {
      matches = widget.matchesClipboardSnapshot(*snapshot);
    });

    if (!checked) {
      report(std::unexpected(areaError(node_, checked.error())));

      return;
    }

    if (!matches) {
      result.documentError = TextDocumentError::STALE;
    }

    // Clipboard code may disable/hide this node without changing source keys.
    eligible = requireEligibility(*state);

    if (!eligible && !result.presentationError) {
      result.presentationError = eligible.error();
    }

    if (result.hasValue() && (paste || cut)) {
      auto applied = perform([&](TextArea &widget) {
        return widget.command(paste ? TextAreaCommand::PASTE : TextAreaCommand::CUT,
                              input ? std::string_view(*input) : std::string_view{});
      });
      report(finish(std::move(applied), state));
    } else {
      state->last = result;
      report(finish(result, state));
    }
  }

  EventReply route(const RoutedEvent &event) {
    auto state = state_.lock();

    if (!state || state->admitting) {
      return EventReply::IGNORED;
    }

    if (const auto *text = std::get_if<TextInputEvent>(&event)) {
      if (text->modifiers.control || text->modifiers.alt) {
        return EventReply::IGNORED;
      }

      std::array<char, 4> bytes{};
      const auto scalar = text->scalar;
      std::size_t size = 0;

      if (scalar <= 0x7f) {
        bytes[size++] = static_cast<char>(scalar);
      } else if (scalar <= 0x7ff) {
        bytes[size++] = static_cast<char>(0xc0 | (scalar >> 6));
        bytes[size++] = static_cast<char>(0x80 | (scalar & 0x3f));
      } else if (scalar <= 0xffff && !(scalar >= 0xd800 && scalar <= 0xdfff)) {
        bytes[size++] = static_cast<char>(0xe0 | (scalar >> 12));
        bytes[size++] = static_cast<char>(0x80 | ((scalar >> 6) & 0x3f));
        bytes[size++] = static_cast<char>(0x80 | (scalar & 0x3f));
      } else if (scalar <= 0x10ffff) {
        bytes[size++] = static_cast<char>(0xf0 | (scalar >> 18));
        bytes[size++] = static_cast<char>(0x80 | ((scalar >> 12) & 0x3f));
        bytes[size++] = static_cast<char>(0x80 | ((scalar >> 6) & 0x3f));
        bytes[size++] = static_cast<char>(0x80 | (scalar & 0x3f));
      } else {
        return EventReply::IGNORED;
      }

      report(command(TextAreaCommand::TYPE, {bytes.data(), size}));

      return EventReply::HANDLED;
    }

    if (const auto *paste = std::get_if<PasteInputEvent>(&event)) {
      report(command(TextAreaCommand::PASTE, paste->bytes));

      return EventReply::HANDLED;
    }

    if (const auto *key = std::get_if<KeyEvent>(&event)) {
      return routeKey(*key);
    }

    if (const auto *action = std::get_if<ActionEvent>(&event)) {
      return routeAction(*action);
    }

    if (const auto *mouse = std::get_if<MouseInputEvent>(&event)) {
      return routeMouse(*mouse);
    }

    return EventReply::IGNORED;
  }

  EventReply routeKey(const KeyEvent &key) {
    if (key.action == KeyAction::RELEASE || key.modifiers.alt) {
      return EventReply::IGNORED;
    }

    if (key.key == InputKey::CHARACTER && key.modifiers.control) {
      const auto scalar = key.scalar >= U'A' && key.scalar <= U'Z' ? key.scalar + (U'a' - U'A') : key.scalar;

      switch (scalar) {
      case U'a':
        report(command(TextAreaCommand::SELECT_ALL, {}));
        break;
      case U'z':
        report(command(key.modifiers.shift ? TextAreaCommand::REDO : TextAreaCommand::UNDO, {}));
        break;
      case U'y':
        report(command(TextAreaCommand::REDO, {}));
        break;
      case U'c':
        clipboard(false, false);
        break;
      case U'x':
        clipboard(false, true);
        break;
      case U'v':
        clipboard(true, false);
        break;
      default:
        return EventReply::IGNORED;
      }

      return EventReply::HANDLED;
    }

    if (key.key == InputKey::TAB && key.modifiers.control && !key.modifiers.shift) {
      report(command(TextAreaCommand::TAB, {}));

      return EventReply::HANDLED;
    }

    if (key.key == InputKey::PAGE_UP || key.key == InputKey::PAGE_DOWN) {
      report(command(key.key == InputKey::PAGE_UP ? TextAreaCommand::PAGE_UP : TextAreaCommand::PAGE_DOWN, {}, {},
                     key.modifiers.shift));

      return EventReply::HANDLED;
    }

    return EventReply::IGNORED;
  }

  EventReply routeAction(const ActionEvent &action) {
    if (action.keyAction == KeyAction::RELEASE || action.modifiers.alt) {
      return EventReply::IGNORED;
    }

    std::optional<TextAreaCommand> intent;

    switch (action.action) {
    case Action::ACTIVATE:
      intent = TextAreaCommand::NEWLINE;
      break;
    case Action::MOVE_LEFT:
      intent = TextAreaCommand::LEFT;
      break;
    case Action::MOVE_RIGHT:
      intent = TextAreaCommand::RIGHT;
      break;
    case Action::MOVE_UP:
      intent = TextAreaCommand::UP;
      break;
    case Action::MOVE_DOWN:
      intent = TextAreaCommand::DOWN;
      break;
    case Action::MOVE_HOME:
      intent = action.modifiers.control ? TextAreaCommand::DOCUMENT_HOME : TextAreaCommand::HOME;
      break;
    case Action::MOVE_END:
      intent = action.modifiers.control ? TextAreaCommand::DOCUMENT_END : TextAreaCommand::END;
      break;
    case Action::ERASE_BACKWARD:
      intent = TextAreaCommand::ERASE_BACKWARD;
      break;
    case Action::ERASE_FORWARD:
      intent = TextAreaCommand::ERASE_FORWARD;
      break;
    default:
      return EventReply::IGNORED;
    }

    report(command(*intent, {}, {}, action.modifiers.shift));

    return EventReply::HANDLED;
  }

  EventReply routeMouse(const MouseInputEvent &mouse) {
    if (mouse.action == MouseAction::SCROLL) {
      if (!std::isfinite(mouse.wheelDelta) || mouse.wheelDelta <= 0) {
        return EventReply::IGNORED;
      }

      const bool horizontal = mouse.button == MouseButton::WHEEL_LEFT || mouse.button == MouseButton::WHEEL_RIGHT;
      const bool backwards = mouse.button == MouseButton::WHEEL_UP || mouse.button == MouseButton::WHEEL_LEFT;
      auto &fraction = horizontal ? horizontalWheel_ : verticalWheel_;
      fraction += (backwards ? -1 : 1) * std::min(mouse.wheelDelta, static_cast<double>(INT32_MAX));
      const auto amount = static_cast<std::int64_t>(std::trunc(fraction));
      fraction -= static_cast<double>(amount);

      if (amount) {
        report(
          command(horizontal ? TextAreaCommand::HORIZONTAL_SCROLL : TextAreaCommand::SCROLL, {}, {}, false, amount));
      }

      return EventReply::HANDLED;
    }

    if (mouse.action != MouseAction::PRESS || mouse.button != MouseButton::LEFT || !geometry_.valid) {
      return EventReply::IGNORED;
    }

    auto state = state_.lock();

    if (!state || state->admitting) {
      return EventReply::IGNORED;
    }

    auto keepAlive = shared_from_this();
    AreaAdmission admission(state);
    const CellPoint local{mouse.column - geometry_.surface.origin().x, mouse.row - geometry_.surface.origin().y};
    report(finish(perform([&](TextArea &widget) {
                    return widget.click(local, mouse.modifiers.shift);
                  }),
                  state));

    return EventReply::HANDLED;
  }

  ManagedScene &scene_;
  Application &app_;
  Node<TextArea> node_;
  std::weak_ptr<const void> lifetime_;
  std::weak_ptr<TextAreaState> state_;
  ui::TextAreaConfig config_;
  ActionBinding binding_;
  NodeGeometry geometry_;
  double verticalWheel_{};
  double horizontalWheel_{};
  bool visible_{true};
  bool closed_{};
};

std::expected<std::shared_ptr<TextAreaActivity>, ManagedError> activity(ManagedScene &scene, Node<TextArea> node) {
  std::shared_ptr<TextAreaActivity> result;
  auto checked = ui::detail::SceneAccess::application(scene).tree().read(node, [&](const TextArea &widget) {
    result = std::dynamic_pointer_cast<TextAreaActivity>(TextAreaAccess::shared(widget)->activity.lock());
  });

  if (!checked || !result || !result->active()) {
    return std::unexpected(areaError(node, checked ? TreeError::CLOSED : checked.error()));
  }

  return result;
}
} // namespace
} // namespace portals::detail

namespace portals::ui {
namespace {
bool hasDocumentSettings(const ControlSettings &settings) {
  return settings.text || settings.history.enabled || settings.history.maxOperations || settings.history.maxBytes ||
         settings.history.groupTyping || settings.history.groupDeletion || settings.limits.maxInputBytes ||
         settings.limits.maxClusterBytes || settings.limits.maxGraphemes || settings.limits.maxCells;
}

Description<TextArea> areaRecipe(std::shared_ptr<portals::FiniteTextDocument> external,
                                 std::optional<TextValue> initial, TextAreaConfig config) {
  ControlSettings arguments;

  if (initial) {
    arguments.text = *initial;
  }

  auto recipe =
    detail::Access::cold<TextArea>([external = std::move(external), config = std::move(config)](
                                     ManagedScene &scene, Node<Widget> parent,
                                     detail::MountContext &context) -> std::expected<Node<TextArea>, ManagedError> {
      const ControlSettings empty;
      const auto &settings = context.controlSettings ? *context.controlSettings : empty;
      auto model = external;

      if (model && hasDocumentSettings(settings)) {
        return std::unexpected(detail::frameContextError(ControlContextErrorCode::INVALID_VALUE, "text", parent));
      }

      if (!model) {
        auto options = config.document;
        options.widthPolicy = scene.widthPolicy();
        const auto &history = settings.history;
        const auto &limits = settings.limits;

        if (history.enabled)
          options.history.enabled = *history.enabled;
        if (history.maxOperations)
          options.history.maxOperations = *history.maxOperations;
        if (history.maxBytes)
          options.history.maxBytes = *history.maxBytes;
        if (history.groupTyping)
          options.history.groupTyping = *history.groupTyping;
        if (history.groupDeletion)
          options.history.groupDeletion = *history.groupDeletion;
        if (limits.maxInputBytes)
          options.limits.max_input_bytes = *limits.maxInputBytes;
        if (limits.maxClusterBytes)
          options.limits.max_cluster_bytes = *limits.maxClusterBytes;
        if (limits.maxGraphemes)
          options.limits.max_graphemes = *limits.maxGraphemes;
        if (limits.maxCells)
          options.limits.max_cells = *limits.maxCells;

        auto resolved = settings.text ? settings.text->resolve(scene.widthPolicy(), options.limits)
                                      : TextValue("").resolve(scene.widthPolicy(), options.limits);

        if (!resolved) {
          auto failure = detail::error(parent, TreeError::INVALID_ARGUMENT);

          if (const auto *text = std::get_if<TextError>(&resolved.error())) {
            failure.text = *text;
          } else {
            failure.resource = std::get<TextResourceError>(resolved.error());
          }

          return std::unexpected(failure);
        }

        auto created = portals::FiniteTextDocument::create(resolved->bytes(), options);

        if (!created) {
          auto failure = detail::error(parent, portals::detail::documentCause(created.error()));
          failure.textDocument = created.error();

          return std::unexpected(failure);
        }

        model = std::shared_ptr<portals::FiniteTextDocument>(std::move(*created));
      }

      auto options = config.options;

      if (settings.readOnly) {
        options.readOnly = *settings.readOnly;
      }

      auto node = scene.emplace<TextArea>(parent, model, options, scene.widthPolicy(), config.policy);

      if (!node) {
        return node;
      }

      auto &tree = detail::SceneAccess::application(scene).tree();
      std::shared_ptr<portals::detail::TextAreaState> state;
      auto checked = tree.read(*node, [&](const TextArea &widget) {
        state = portals::detail::TextAreaAccess::shared(widget);
      });

      if (!checked) {
        (void)scene.remove(*node);

        return std::unexpected(detail::error(parent, checked.error()));
      }

      auto activity = std::make_shared<portals::detail::TextAreaActivity>(scene, *node, state, config);
      auto connected = activity->connect();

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

      state->activityOwner = activity;

      return node;
    });

  return detail::Access::controlArguments(
    detail::Access::intrinsicStyle(detail::Access::configuredControl(std::move(recipe), "TextArea"),
                                   StyleTarget{.type = "TextArea", .control = true}),
    std::move(arguments));
}
} // namespace

Description<TextArea> textArea(TextAreaConfig config) {
  return areaRecipe({}, {}, std::move(config));
}

Description<TextArea> textArea(TextValue initial, TextAreaConfig config) {
  return areaRecipe({}, std::move(initial), std::move(config));
}

Description<TextArea> textArea(std::string_view initial, TextAreaConfig config) {
  return textArea(TextValue(initial), std::move(config));
}

Description<TextArea> textArea(std::shared_ptr<portals::FiniteTextDocument> document, TextAreaConfig config) {
  if (!document) {
    return detail::Access::cold<TextArea>(
      [](ManagedScene &, Node<Widget> parent, detail::MountContext &) -> std::expected<Node<TextArea>, ManagedError> {
        return std::unexpected(detail::error(parent, TreeError::INVALID_ARGUMENT));
      });
  }

  return areaRecipe(std::move(document), {}, std::move(config));
}

Description<TextArea> textArea(Ref<TextArea> reference, TextAreaConfig config) {
  return textArea(std::move(config)).reference(std::move(reference));
}

Description<TextArea> textArea(Ref<TextArea> reference, std::string_view initial, TextAreaConfig config) {
  return textArea(initial, std::move(config)).reference(std::move(reference));
}

Description<TextArea> textArea(Ref<TextArea> reference, TextValue initial, TextAreaConfig config) {
  return textArea(std::move(initial), std::move(config)).reference(std::move(reference));
}

Description<TextArea> textArea(Ref<TextArea> reference, std::shared_ptr<portals::FiniteTextDocument> document,
                               TextAreaConfig config) {
  return textArea(std::move(document), std::move(config)).reference(std::move(reference));
}
} // namespace portals::ui

namespace portals::ui::detail {
std::expected<TextAreaTextSnapshot, ManagedError> textAreaText(const std::shared_ptr<RefTarget> &target,
                                                               Node<TextArea> node) {
  auto scene = eventScene(target);

  if (!scene) {
    return std::unexpected(scene.error());
  }

  try {
    std::expected<TextAreaTextSnapshot, TextDocumentError> value = std::unexpected(TextDocumentError::STALE);
    auto checked = SceneAccess::application(**scene).tree().read(node, [&](const TextArea &widget) {
      value = widget.textSnapshot();
    });

    if (!checked) {
      return std::unexpected(error(node, checked.error()));
    }

    if (!value) {
      return std::unexpected(portals::detail::areaError(node, value.error()));
    }

    return std::move(*value);
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(node, TreeError::NO_MEMORY));
  }
}

std::expected<TextAreaStatus, ManagedError> textAreaStatus(const std::shared_ptr<RefTarget> &target,
                                                           Node<TextArea> node) {
  auto scene = eventScene(target);

  if (!scene) {
    return std::unexpected(scene.error());
  }

  auto &tree = SceneAccess::application(**scene).tree();
  const auto eligible = tree.inputEligible(node);

  if (!eligible) {
    return std::unexpected(error(node, eligible.error()));
  }

  TextAreaStatus status;
  auto checked = tree.read(node, [&](const TextArea &widget) {
    status = widget.status();
    status.enabled = *eligible;
    const auto &state = portals::detail::TextAreaAccess::shared(widget);
    const bool writable = status.live && status.enabled && !status.readOnly;
    status.canUndo = writable && state->document->canUndo();
    status.canRedo = writable && state->document->canRedo();
  });

  return checked ? std::expected<TextAreaStatus, ManagedError>{status} : std::unexpected(error(node, checked.error()));
}

std::expected<TextAreaResult, ManagedError>
textAreaCommand(const std::shared_ptr<RefTarget> &target, Node<TextArea> node, TextAreaCommand command,
                std::string_view input, std::optional<TextSelection> selected, std::source_location origin) {
  auto scene = eventScene(target);

  if (!scene) {
    return std::unexpected(scene.error());
  }

  auto activity = portals::detail::activity(**scene, node);

  if (!activity) {
    return std::unexpected(activity.error());
  }

  auto result = (*activity)->command(command, input, selected);

  if (!result) {
    result.error().registrationOrigin = origin;
  }

  return result;
}

std::expected<TextAreaResult, ManagedError> textAreaReadOnly(const std::shared_ptr<RefTarget> &target,
                                                             Node<TextArea> node, bool value,
                                                             std::source_location origin) {
  auto scene = eventScene(target);

  if (!scene) {
    return std::unexpected(scene.error());
  }

  auto activity = portals::detail::activity(**scene, node);

  if (!activity) {
    return std::unexpected(activity.error());
  }

  auto result = (*activity)->readOnly(value);

  if (!result) {
    result.error().registrationOrigin = origin;
  }

  return result;
}
} // namespace portals::ui::detail
