// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "line_edit_source.hpp"
#include "managed_error_helpers.hpp"
#include "menu_bar_state.hpp"
#include <portals/detail/line_edit_text.hpp>
#include <portals/detail/setup_failure.hpp>
#include <portals/message_box.hpp>
#include <portals/popup_menu.hpp>
#include <portals/ui_controls.hpp>
#include <portals/ui_ref.hpp>

namespace portals::ui {
struct TextProperty::MutationObservation {
  TextProperty &property;
  MutationObservation *previous;
  bool alive{true};

  explicit MutationObservation(TextProperty &source) : property(source), previous(source.mutation_) {
    source.mutation_ = this;
  }

  ~MutationObservation() {
    if (alive) {
      property.mutation_ = previous;
    }
  }

  void save(const TextProperty &operation) const {
    if (alive) {
      property.result_ = operation.result_;
    }
  }
};

namespace detail {
std::expected<NodeGeometry, ManagedError> geometry(const std::shared_ptr<RefTarget> &target) {
  auto owner = eventScene(target);
  if (!owner) {
    return std::unexpected(owner.error());
  }
  return (*owner)->geometry(target->node);
}

std::expected<ManagedScene *, ManagedError> eventScene(const std::shared_ptr<RefTarget> &target) {
  if (target && target->owner != std::this_thread::get_id()) {
    return std::unexpected(ManagedError{ManagedPhase::BIND, {}, TreeError::WRONG_THREAD, {}, {}});
  }

  if (target && target->failure) {
    return std::unexpected(*target->failure);
  }

  if (!target || !target->scene || target->lifetime.expired()) {
    return std::unexpected(
      ManagedError{ManagedPhase::BIND, target ? target->node.id() : NodeId{}, TreeError::CLOSED, {}, {}});
  }

  return target->scene;
}

std::expected<RadioGroupValue, ManagedError> radioValue(const std::shared_ptr<RefTarget> &target,
                                                        std::shared_ptr<const Node<RadioGroup>> node) {
  auto scene = eventScene(target);
  return scene ? (*scene)->radioValue(node ? *node : Node<RadioGroup>{}) : std::unexpected(scene.error());
}

namespace {
ManagedError failure(Node<Widget> node, TreeError cause) {
  return {ManagedPhase::TEXT, node.id(), cause, {}, {}};
}

ManagedError textFailure(Node<Widget> node, TextValueError cause) {
  auto result = failure(node, TreeError::INVALID_ARGUMENT);

  if (const auto *text = std::get_if<TextError>(&cause)) {
    result.text = *text;
    const auto kind = text->kind;

    if (kind == TextErrorKind::INPUT_LIMIT || kind == TextErrorKind::CLUSTER_LIMIT ||
        kind == TextErrorKind::GRAPHEME_LIMIT || kind == TextErrorKind::CELL_LIMIT) {
      result.cause = TreeError::NODE_LIMIT;
    }
  } else {
    result.resource = std::get<TextResourceError>(cause);
  }

  return result;
}
} // namespace

/** @brief Checked bridge to existing scene ownership and standard retained setters. */
struct RefAccess {
  static EditorCommandResult activateMenuBar(const std::shared_ptr<RefTarget> &target, std::source_location origin) {
    auto owner = eventScene(target);
    auto collector =
      target && target->owner == std::this_thread::get_id() ? target->lifetime : std::weak_ptr<const void>{};
    std::expected<void, ManagedError> result;

    try {
      if (!owner) {
        result = std::unexpected(owner.error());
      } else {
        auto current = MenuBarAccess::record(**owner, target->node);
        result = current ? MenuBarAccess::activate(*current) : std::unexpected(current.error());
      }
    } catch (const std::bad_alloc &) {
      result = std::unexpected(ManagedError{ManagedPhase::INPUT, {}, TreeError::NO_MEMORY, {}, {}});
    }

    if (!result) {
      report(result.error(), target, "MenuBar.activate", {}, "MenuBar", origin);
    }

    return EditorCommandResult(result ? std::expected<void, TreeError>{} : std::unexpected(bridge(result.error())),
                               std::move(collector), !result && ManagedScene::focusReported(result.error()));
  }

  static WidgetTree &tree(ManagedScene &scene) {
    return scene.app_.tree();
  }

  static EditorCommandResult activate(const std::shared_ptr<RefTarget> &target, std::source_location origin) {
    auto scene = eventScene(target);
    std::optional<ManagedError> failure;
    auto collector =
      target && target->owner == std::this_thread::get_id() ? target->lifetime : std::weak_ptr<const void>{};
    if (!scene) {
      failure = scene.error();
    } else {
      auto result = (*scene)->app_.router().invoke(target->node, {portals::Action::ACTIVATE});
      if (!result) {
        failure = ManagedError{ManagedPhase::INPUT, target->node.id(), result.error(), {}, {}};
      }
    }

    if (!failure) {
      return EditorCommandResult({}, {}, false);
    }

    report(*failure, target, "button.activate", {}, "Button", origin);
    return EditorCommandResult(std::unexpected(bridge(*failure)), std::move(collector),
                               ManagedScene::focusReported(*failure));
  }

  static std::expected<Publisher<portals::detail::UiDeliveryEnvelope>, ManagedError>
  connectDelivery(ManagedScene &scene, const std::shared_ptr<RefTarget> &target, DeliveryCallback callback,
                  std::source_location origin) {
    const auto node = target->node;
    auto allowed = scene.boundary(ManagedPhase::BIND, node);
    if (!allowed) {
      return std::unexpected(allowed.error());
    }

    auto entry = scene.find(node);
    if (!entry) {
      return std::unexpected(ManagedError{ManagedPhase::BIND, node.id(), TreeError::STALE_NODE, {}, {}});
    }

    // Throwing callbacks are disconnected by Scheduler. Keep their node-owned token storage
    // bounded as registrations are replaced, without putting UI liveness into worker endpoints.
    std::erase_if(entry->deliveries, [](const auto &registration) {
      return registration.liveness.expired();
    });
    auto liveness = std::make_shared<const std::byte>();

    std::expected<SchedulerConnection<portals::detail::UiDeliveryEnvelope>, SchedulerError> connected =
      std::unexpected(SchedulerError::CLOSED);
    auto scoped = scene.app_.tree().withScope(node, [&](const UiScope &scope) {
      connected = scene.app_.scheduler().connect<portals::detail::UiDeliveryEnvelope>(
        scope,
        currentSceneCallback(
          scene.facadeContext(),
          [target, callback = std::move(callback), origin, liveness](auto envelope) mutable {
            (void)liveness;
            auto owner = eventScene(target);
            if (!owner) {
              envelope->complete(std::unexpected(TreeError::CLOSED));
              return;
            }

            auto allowed = (*owner)->actionBoundary();
            if (!allowed) {
              envelope->complete(allowed);
              reportEventError(target, ManagedError{ManagedPhase::INPUT, target->node.id(), allowed.error(), {}, {}},
                               origin);
              return;
            }

            ManagedScene::ActionAdmission admission(**owner);
            try {
              auto result = callback(envelope->payload);
              envelope->complete(result);
              if (!result) {
                reportEventError(target, ManagedError{ManagedPhase::INPUT, target->node.id(), result.error(), {}, {}},
                                 origin);
              }
            } catch (...) {
              envelope->complete(std::unexpected(TreeError::CALLBACK_FAILED));
              reportEventError(target,
                               ManagedError{ManagedPhase::INPUT, target->node.id(), TreeError::CALLBACK_FAILED, {}, {}},
                               origin);
              throw;
            }
          }),
        SchedulerLane::CONTROL, SchedulerOverflow::REJECT);
    });
    if (!scoped) {
      return std::unexpected(ManagedError{ManagedPhase::BIND, node.id(), scoped.error(), {}, {}});
    }
    if (!connected) {
      auto cause = TreeError::CLOSED;
      switch (connected.error()) {
      case SchedulerError::NO_MEMORY:
        cause = TreeError::NO_MEMORY;
        break;
      case SchedulerError::WOULD_BLOCK:
        cause = TreeError::WOULD_BLOCK;
        break;
      case SchedulerError::WRONG_THREAD:
        cause = TreeError::WRONG_THREAD;
        break;
      case SchedulerError::IDENTITY_EXHAUSTED:
        cause = TreeError::IDENTITY_EXHAUSTED;
        break;
      case SchedulerError::INVALID_ARGUMENT:
        cause = TreeError::INVALID_ARGUMENT;
        break;
      default:
        break;
      }
      return std::unexpected(ManagedError{ManagedPhase::BIND, node.id(), cause, {}, {}});
    }

    entry->deliveries.push_back({std::move(connected->subscription), liveness});
    return std::move(connected->publisher);
  }

  static std::expected<void, TreeError> gaugeValue(ManagedScene &scene, Node<Gauge> node, double value, bool relative) {
    auto &tree = scene.app_.tree();

    return relative ? adjustGaugeValue(tree, node, value) : setGaugeValue(tree, node, value);
  }

  static std::expected<double, ManagedError> numericValue(ManagedScene &scene, Node<Slider> node) {
    return scene.sliderValue(node);
  }

  static std::expected<PropertyUpdate<NumericValue>, ManagedError> numericValue(ManagedScene &scene, Node<Slider> node,
                                                                                double value) {
    return scene.setSliderValue(node, value);
  }

  static std::expected<double, ManagedError> spinBoxValue(ManagedScene &scene, Node<SpinBox> node) {
    return scene.spinBoxValue(node);
  }

  static std::expected<SpinBoxResult, ManagedError> spinBoxValue(ManagedScene &scene, Node<SpinBox> node,
                                                                 double value) {
    return scene.setSpinBoxValue(node, value);
  }

  static std::expected<Node<LineEdit>, ManagedError> spinBoxEditor(ManagedScene &scene, Node<SpinBox> node) {
    return scene.spinBoxEditor(node);
  }

  static std::expected<void, TreeError> display(ManagedScene &scene, Node<Widget> target, DataPresentation value) {
    auto found = std::ranges::find_if(scene.dataStates_, [&](const auto &record) {
      return record->node == target;
    });
    if (found == scene.dataStates_.end()) {
      return std::unexpected(TreeError::STALE_NODE);
    }
    return setDataStateView(scene.app_.tree(), (*found)->node, value);
  }

  static std::expected<void, TreeError> spinnerActive(ManagedScene &scene, Node<Spinner> node, bool active) {
    return setSpinnerActive(scene.app_.tree(), node, active);
  }

  static std::expected<void, ManagedError> spinnerLabel(ManagedScene &scene, Node<Spinner> node, const TextValue &value,
                                                        const TextResolver &resolver) try {
    auto &tree = scene.app_.tree();
    const auto width = scene.widthPolicy();
    std::optional<SpinnerOptions> options;
    std::expected<void, TreeError> copied;
    auto checked = tree.edit(node, [&](Spinner &spinner) {
      try {
        options.emplace(spinner.options());
      } catch (const std::bad_alloc &) {
        copied = std::unexpected(TreeError::NO_MEMORY);
      }
    });
    if (!checked || !copied) {
      return std::unexpected(failure(node, checked ? copied.error() : checked.error()));
    }
    auto label = resolver ? value.resolve(width, resolver) : value.resolve(width);
    if (!label) {
      return std::unexpected(textFailure(node, label.error()));
    }
    options->label = TextValue(label->bytes());
    auto applied = setSpinner(tree, node, *options);
    return applied ? std::expected<void, ManagedError>{} : std::unexpected(failure(node, applied.error()));
  } catch (const std::bad_alloc &) {
    return std::unexpected(failure(node, TreeError::NO_MEMORY));
  } catch (...) {
    return std::unexpected(failure(node, TreeError::CALLBACK_FAILED));
  }

  static DialogCommandResult dialogResult(std::expected<void, ManagedError> result) {
    return DialogCommandResult(std::move(result));
  }

  static bool eventReported(const ManagedScene &scene, const ManagedError &error) noexcept {
    return scene.shortReported(error);
  }

  static bool focusReported(const ManagedError &error) noexcept {
    return ManagedScene::focusReported(error);
  }

  static void reportDialog(ManagedError &failure, const std::shared_ptr<RefTarget> &target, const char *operation,
                           std::source_location origin) noexcept {
    // Closed/foreign owners never report through another entered facade's collector.
    if (!target || target->owner != std::this_thread::get_id() || target->lifetime.expired()) {
      return;
    }

    auto &scene = *target->scene;
    if (scene.closed_ || !scene.app_.tree().root()) {
      return;
    }

    scene.reportShortError(failure, operation, {}, "Dialog", origin, scene.actionAdmitted_);
  }

  static void report(ManagedError &failure, const std::shared_ptr<RefTarget> &target, const char *operation,
                     std::string_view key, std::string_view expectedType, std::source_location origin) noexcept {
    failure.operation = operation;
    failure.operationOrigin = origin;

    if (target && target->owner == std::this_thread::get_id() && !target->lifetime.expired()) {
      target->scene->reportShortError(failure, operation, key, expectedType, origin);
    } else {
      const auto ticket = SetupFailureScope::latch(failure);
    }
  }

  struct Snapshot {
    std::string bytes = std::string(0, '\0');
    WidthPolicy policy;
    TextLimits limits;
    bool draft{};
    std::uint64_t revision{};

    Snapshot() = default;

    // MSVC Debug string moves can allocate a proxy inside noexcept. Prepare storage, then swap.
    Snapshot(Snapshot &&other)
        : policy(other.policy), limits(other.limits), draft(other.draft), revision(other.revision) {
      bytes.swap(other.bytes);
    }
  };

  static std::expected<ManagedScene *, ManagedError> scene(const std::shared_ptr<RefTarget> &target) {
    // Never inspect the mutable slot or scene from a foreign thread.
    if (target && target->owner != std::this_thread::get_id()) {
      return std::unexpected(failure({}, TreeError::WRONG_THREAD));
    }

    if (target && target->failure) {
      return std::unexpected(*target->failure);
    }

    if (!target || target->lifetime.expired()) {
      return std::unexpected(failure(target ? target->node : Node<Widget>{}, TreeError::CLOSED));
    }

    auto *owner = target->scene;
    auto allowed = owner->boundary(ManagedPhase::TEXT, target->node);

    if (!allowed) {
      return std::unexpected(allowed.error());
    }

    if (target->caption == Node<Control>{} && target->draft == Node<LineEdit>{}) {
      return std::unexpected(failure(target->node, TreeError::INVALID_ARGUMENT));
    }

    if (*owner->textMutating_) {
      return std::unexpected(failure(target->node, TreeError::WOULD_BLOCK));
    }

    return owner;
  }

  static std::expected<Snapshot, ManagedError> snapshot(ManagedScene &scene, const RefTarget &target) {
    Snapshot value;
    std::expected<void, TreeError> copied;
    const auto copy = [&](const auto &widget) {
      if constexpr (std::derived_from<std::remove_cvref_t<decltype(widget)>, Control>) {
        if (dynamic_cast<const Slider *>(&widget)) {
          copied = std::unexpected(TreeError::INVALID_ARGUMENT);

          return;
        }
      }

      try {
        value.bytes = widget.text().bytes();
        value.policy = widget.text().policy();

        if constexpr (std::same_as<std::remove_cvref_t<decltype(widget)>, LineEdit>) {
          value.limits = widget.options_.limits;
          value.draft = true;
        }
      } catch (const std::bad_alloc &) {
        copied = std::unexpected(TreeError::NO_MEMORY);
      } catch (const std::length_error &) {
        copied = std::unexpected(TreeError::NODE_LIMIT);
      }
    };
    auto read = target.draft != Node<LineEdit>{} ? scene.app_.tree().read(target.draft, copy)
                                                 : scene.app_.tree().read(target.caption, copy);

    if (!read || !copied) {
      return std::unexpected(failure(target.node, !read ? read.error() : copied.error()));
    }

    if (value.draft) {
      auto entry = scene.find(target.draft != Node<LineEdit>{} ? Node<Widget>(target.draft) : target.node);
      auto *binding = entry ? entry->editorBinding() : nullptr;
      auto revision = binding ? binding->draftRevision() : std::unexpected(TreeError::INVALID_ARGUMENT);

      if (!revision) {
        return std::unexpected(failure(target.node, revision.error()));
      }

      value.revision = *revision;
    }

    return value;
  }

  static std::expected<void, ManagedError> apply(ManagedScene &scene, const RefTarget &target, GraphemeText text,
                                                 std::uint64_t revision, std::optional<ProgrammaticChange> change) {
    auto allowed = scene.boundary(ManagedPhase::TEXT, target.node);

    if (!allowed) {
      return allowed;
    }

    std::expected<void, TreeError> updated;

    if (target.draft != Node<LineEdit>{}) {
      auto entry = scene.find(target.draft != Node<LineEdit>{} ? Node<Widget>(target.draft) : target.node);
      auto *binding = entry ? entry->editorBinding() : nullptr;

      if (!binding) {
        return std::unexpected(failure(target.node, TreeError::INVALID_ARGUMENT));
      }

      auto edited = portals::detail::LineEditSourceAccess::setDraft(*binding, std::move(text), revision, change);
      if (!edited) {
        auto result = failure(target.node, edited.error().cause);
        result.mask = edited.error().mask;
        return std::unexpected(result);
      }
    } else {
      updated = setControlText(scene.app_.tree(), target.caption, std::move(text));
    }

    return updated ? std::expected<void, ManagedError>{} : std::unexpected(failure(target.node, updated.error()));
  }

  static std::expected<GraphemeText, ManagedError> committedSnapshot(ManagedScene &scene, const RefTarget &target) {
    auto entry = scene.find(target.draft != Node<LineEdit>{} ? Node<Widget>(target.draft) : target.node);

    if (!entry || !entry->editorBinding()) {
      return std::unexpected(failure(target.node, TreeError::INVALID_ARGUMENT));
    }

    auto model = portals::detail::LineEditSourceAccess::snapshot(*entry->editorBinding());

    if (!model) {
      auto result = failure(target.node, model.error().cause);
      result.mask = model.error().mask;
      return std::unexpected(result);
    }

    WidthPolicy policy;
    TextLimits limits;
    auto read = scene.app_.tree().read(target.draft, [&](const LineEdit &editor) {
      policy = editor.text().policy();
      limits = editor.options_.limits;
    });

    if (!read) {
      return std::unexpected(failure(target.node, read.error()));
    }

    auto text = GraphemeText::from((*model)->value, policy, limits);

    if (!text) {
      return std::unexpected(textFailure(target.node, text.error()));
    }

    if (portals::detail::hasLineSeparator((*model)->value)) {
      return std::unexpected(failure(target.node, TreeError::INVALID_ARGUMENT));
    }

    return std::move(*text);
  }

  // Preparation already owns the UI turn. Compare borrowed bytes before allocating or segmenting.
  static std::expected<std::optional<GraphemeText>, ManagedError>
  capture(ManagedScene &scene, const RefTarget &target, bool committed, const GraphemeText *previous) {
    std::shared_ptr<const PropertyChange<std::string>> model;
    if (committed) {
      auto entry = scene.find(target.draft != Node<LineEdit>{} ? Node<Widget>(target.draft) : target.node);
      if (!entry || !entry->editorBinding()) {
        return std::unexpected(failure(target.node, TreeError::INVALID_ARGUMENT));
      }
      auto value = portals::detail::LineEditSourceAccess::snapshot(*entry->editorBinding());

      if (!value) {
        auto result = failure(target.node, value.error().cause);
        result.mask = value.error().mask;
        return std::unexpected(result);
      }
      model = *value;
    } else if (target.draft != Node<LineEdit>{}) {
      auto entry = scene.find(target.draft != Node<LineEdit>{} ? Node<Widget>(target.draft) : target.node);
      auto *binding = entry ? entry->editorBinding() : nullptr;
      auto revision = binding ? binding->draftRevision() : std::unexpected(TreeError::INVALID_ARGUMENT);
      if (!revision) {
        return std::unexpected(failure(target.node, revision.error()));
      }
    }

    std::expected<std::optional<GraphemeText>, ManagedError> result;
    const auto copy = [&](const auto &widget) {
      if constexpr (std::derived_from<std::remove_cvref_t<decltype(widget)>, Control>) {
        if (dynamic_cast<const Slider *>(&widget)) {
          result = std::unexpected(failure(target.node, TreeError::INVALID_ARGUMENT));

          return;
        }
      }

      try {
        const auto bytes = model ? std::string_view(model->value) : widget.text().bytes();
        const auto policy = widget.text().policy();
        if (previous && previous->bytes() == bytes && previous->policy() == policy) {
          return;
        }
        TextLimits limits;
        if constexpr (std::same_as<std::remove_cvref_t<decltype(widget)>, LineEdit>) {
          limits = widget.options_.limits;
        }
        auto text = GraphemeText::from(bytes, policy, limits);
        if (!text) {
          result = std::unexpected(textFailure(target.node, text.error()));
        } else if (model && portals::detail::hasLineSeparator(bytes)) {
          result = std::unexpected(failure(target.node, TreeError::INVALID_ARGUMENT));
        } else {
          result->emplace(std::move(*text));
        }
      } catch (const std::bad_alloc &) {
        result = std::unexpected(failure(target.node, TreeError::NO_MEMORY));
      } catch (const std::length_error &) {
        result = std::unexpected(failure(target.node, TreeError::NODE_LIMIT));
      }
    };
    auto read = target.draft != Node<LineEdit>{} ? scene.app_.tree().read(target.draft, copy)
                                                 : scene.app_.tree().read(target.caption, copy);
    return read ? std::move(result) : std::unexpected(failure(target.node, read.error()));
  }

  static EditorCommandResult command(std::shared_ptr<RefTarget> target, bool redo, bool stop,
                                     std::source_location origin, bool clear) {
    auto owner = scene(target);
    std::weak_ptr<const void> collector;
    std::expected<void, TreeError> result;

    bool reported = false;

    if (!owner) {
      result = std::unexpected(std::get<TreeError>(owner.error().cause));
    } else {
      collector = target->lifetime;

      auto entry = (*owner)->find(target->node);
      auto *binding = entry ? entry->editorBinding() : nullptr;

      if (!binding) {
        result = std::unexpected(TreeError::INVALID_ARGUMENT);
      } else if (stop) {
        result = binding->stopGrouping();
      } else {
        auto receipt = clear ? binding->clearCommand(origin) : binding->historyCommand(redo, origin);

        result = receipt.first;
        reported = receipt.second;
      }
    }

    // Publication/result callbacks may have destroyed the scene. Check the token before any scene access.

    if (!result && !reported && target && target->owner == std::this_thread::get_id() && !target->lifetime.expired()) {
      collector = target->lifetime;

      const auto commandFailure = failure(target->node, result.error());

      try {
        const ManagedDiagnosticContext context{std::string(clear  ? "lineEdit.clear"
                                                           : stop ? "lineEdit.stopGrouping"
                                                           : redo ? "lineEdit.redo"
                                                                  : "lineEdit.undo"),
                                               std::string(0, '\0'), std::string(0, '\0'), std::string("LineEdit"),
                                               origin};
        reported = target->scene->reportError(commandFailure, std::span(&context, 1), origin).has_value();
      } catch (const std::bad_alloc &) {
        reported = target->scene->reportError(commandFailure, {}, origin).has_value();
      }
    }

    return EditorCommandResult(result, std::move(collector), reported);
  }

  static std::expected<HistoryAvailability, TreeError> availability(std::shared_ptr<RefTarget> target) {
    auto owner = scene(target);

    if (!owner) {
      return std::unexpected(std::get<TreeError>(owner.error().cause));
    }

    auto entry = (*owner)->find(target->node);
    auto *binding = entry ? entry->editorBinding() : nullptr;

    return binding ? binding->historyAvailability() : std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  static TextProperty mutate(TextProperty &source, const TextValue *expression, std::string_view literal, bool append,
                             std::source_location origin) {
    // Copying a proxy pins the existing shared resolver; no user functor copy runs here.
    // Resolve, publication and diagnostic callbacks can retire the original independently.
    TextProperty::MutationObservation observation(source);
    auto operation = mutateOwned(source, expression, literal, append, origin, observation);

    observation.save(operation);

    return operation;
  }

  static TextProperty mutateOwned(TextProperty property, const TextValue *expression, std::string_view literal,
                                  bool append, std::source_location origin,
                                  const TextProperty::MutationObservation &observation) {
    auto target = property.target_;
    auto resolver = property.resolver_;
    auto owner = scene(target);

    if (!owner) {
      property.result_ = std::unexpected(owner.error());
      observation.save(property);
      property.report(append ? "text.append" : "text.set", {}, origin);

      return property;
    }

    struct MutationGuard {
      std::shared_ptr<bool> busy;

      ~MutationGuard() {
        *busy = false;
      }
    } guard{(*owner)->textMutating_};

    *guard.busy = true;

    try {
      std::string key(0, '\0');
      auto current = snapshot(**owner, *target);

      if (!current) {
        property.result_ = std::unexpected(current.error());
      } else {
        // Own all inputs before user code; neither widget nor expression bytes cross the resolver borrow.
        const auto owned = expression ? *expression : TextValue(literal);

        key = owned.resourceKey();

        TextLimits expressionLimits{current->limits.max_input_bytes, current->limits.max_input_bytes,
                                    current->limits.max_input_bytes, static_cast<std::size_t>(INT32_MAX)};
        auto resolved = resolver ? owned.resolve(current->policy, *resolver, expressionLimits)
                                 : owned.resolve(current->policy, expressionLimits);

        if (!resolved) {
          property.result_ = std::unexpected(textFailure(target->node, resolved.error()));
        } else if (target->lifetime.expired()) {
          property.result_ = std::unexpected(failure(target->node, TreeError::CLOSED));
        } else {
          std::string candidate(append ? std::string_view(current->bytes) : std::string_view{});

          candidate.append(resolved->bytes());

          auto text = GraphemeText::from(candidate, current->policy, current->limits);

          if (!text) {
            property.result_ = std::unexpected(textFailure(target->node, TextValueError{text.error()}));
          } else if (current->draft && portals::detail::hasLineSeparator(candidate)) {
            // These are valid Unicode; the one-line editor contract rejects them without inventing a TextError.
            property.result_ = std::unexpected(failure(target->node, TreeError::INVALID_ARGUMENT));
          } else {
            property.result_ = apply(**owner, *target, std::move(*text), current->revision, property.change_);
          }
        }
      }

      observation.save(property);
      property.report(append ? "text.append" : "text.set", key, origin);

      return property;
    } catch (const std::bad_alloc &) {
      property.result_ = std::unexpected(failure(target->node, TreeError::NO_MEMORY));
    } catch (const std::length_error &) {
      property.result_ = std::unexpected(failure(target->node, TreeError::NODE_LIMIT));
    } catch (...) {
      property.result_ = std::unexpected(failure(target->node, TreeError::CALLBACK_FAILED));
    }

    observation.save(property);
    property.report(append ? "text.append" : "text.set", {}, origin);

    return property;
  }

  static std::pair<std::expected<void, TreeError>, bool> clearFindEditor(ManagedScene &scene, Node<Widget> node,
                                                                         std::source_location origin) {
    auto entry = scene.find(node);
    auto *binding = entry ? entry->editorBinding() : nullptr;
    return binding ? binding->clearCommand(origin)
                   : std::pair<std::expected<void, TreeError>, bool>{std::unexpected(TreeError::STALE_NODE), false};
  }

  static EditorCommandResult clearFind(std::shared_ptr<RefTarget> target, std::source_location origin) {
    auto owner = scene(target);
    auto outcome = owner ? Access::findClear(**owner, target->node, origin)
                         : std::pair<std::expected<void, TreeError>, bool>{
                             std::unexpected(std::get<TreeError>(owner.error().cause)), false};
    if (!outcome.first && !outcome.second && target && target->owner == std::this_thread::get_id() &&
        !target->lifetime.expired()) {
      outcome.second = target->scene->reportError(failure(target->node, outcome.first.error()), {}, origin).has_value();
    }
    return EditorCommandResult(outcome.first, target ? target->lifetime : std::weak_ptr<const void>{}, outcome.second);
  }
};

EditorCommandResult findClear(const std::shared_ptr<RefTarget> &target, std::source_location origin) {
  return RefAccess::clearFind(target, origin);
}

std::pair<std::expected<void, TreeError>, bool> clearFindEditor(ManagedScene &scene, Node<Widget> node,
                                                                std::source_location origin) {
  return RefAccess::clearFindEditor(scene, node, origin);
}

void reportEventError(const std::shared_ptr<RefTarget> &target, const ManagedError &error,
                      std::source_location origin) {
  auto scene = eventScene(target);

  if (scene && !RefAccess::eventReported(**scene, error)) {
    (void)(*scene)->reportError(error, {}, origin);
  }
}

std::expected<Publisher<portals::detail::UiDeliveryEnvelope>, ManagedError>
connectDelivery(const std::shared_ptr<RefTarget> &target, DeliveryCallback callback, std::source_location origin) {
  auto scene = eventScene(target);
  if (!scene) {
    return std::unexpected(scene.error());
  }

  return RefAccess::connectDelivery(**scene, target, std::move(callback), origin);
}

EditorCommandResult activateButton(const std::shared_ptr<RefTarget> &target, std::source_location origin) {
  return RefAccess::activate(target, origin);
}

EditorCommandResult activateMenuBar(const std::shared_ptr<RefTarget> &target, std::source_location origin) {
  return RefAccess::activateMenuBar(target, origin);
}

std::expected<bool, ManagedError> menuBarActivated(const std::shared_ptr<RefTarget> &target, bool dropdown) {
  auto owner = eventScene(target);
  if (!owner) {
    return std::unexpected(owner.error());
  }
  auto current = MenuBarAccess::record(**owner, target->node);
  if (!current) {
    return std::unexpected(current.error());
  }
  if (dropdown) {
    return MenuBarAccess::opened(*current);
  }
  auto eligible = RefAccess::tree(**owner).inputEligible(target->node);
  if (!eligible) {
    return std::unexpected(ManagedError{ManagedPhase::INPUT, target->node.id(), eligible.error(), {}, {}});
  }
  if (!*eligible) {
    return false;
  }
  return (*current)->armed;
}

DialogCommandResult menuBarCommand(const std::shared_ptr<RefTarget> &target, std::optional<std::size_t> index,
                                   bool dismiss, std::source_location origin) {
  auto owner = eventScene(target);
  std::expected<void, ManagedError> result;
  try {
    if (!owner) {
      result = std::unexpected(owner.error());
    } else {
      auto current = MenuBarAccess::record(**owner, target->node);
      result = !current  ? std::expected<void, ManagedError>(std::unexpected(current.error()))
               : dismiss ? MenuBarAccess::dismiss(*current)
                         : MenuBarAccess::open(*current, index);
    }
  } catch (const std::bad_alloc &) {
    result = std::unexpected(ManagedError{ManagedPhase::INPUT, {}, TreeError::NO_MEMORY, {}, {}});
  }

  if (!result && !RefAccess::focusReported(result.error())) {
    RefAccess::reportDialog(result.error(), target, dismiss ? "MenuBar.dismiss" : "MenuBar.open", origin);
  }
  return RefAccess::dialogResult(std::move(result));
}

std::expected<PropertyUpdate<bool>, ManagedError> failedChecked(std::shared_ptr<RefTarget> target, ManagedError failure,
                                                                std::source_location origin) {
  RefAccess::report(failure, target, "switch.checked", {}, "Switch", origin);

  return std::unexpected(std::move(failure));
}

std::expected<bool, ManagedError> checkedValue(std::shared_ptr<RefTarget> target,
                                               std::shared_ptr<const Node<Switch>> node) {
  auto scene = eventScene(target);

  return scene ? (*scene)->checkedValue(node ? Node<CheckBox>{*node} : Node<CheckBox>{})
               : std::unexpected(scene.error());
}

std::expected<PropertyUpdate<bool>, ManagedError> setChecked(std::shared_ptr<RefTarget> target,
                                                             std::shared_ptr<const Node<Switch>> node, bool value,
                                                             std::source_location origin) {
  auto scene = eventScene(target);
  auto result = scene ? (*scene)->setChecked(node ? Node<CheckBox>{*node} : Node<CheckBox>{}, value)
                      : std::expected<PropertyUpdate<bool>, ManagedError>(std::unexpected(scene.error()));

  if (!result) {
    RefAccess::report(result.error(), target, "switch.checked", {}, "Switch", origin);
  }

  return result;
}

std::expected<PropertyUpdate<RadioGroupValue>, ManagedError> radioSelect(const std::shared_ptr<RefTarget> &target,
                                                                         std::shared_ptr<const Node<RadioGroup>> node,
                                                                         std::optional<RowId> id,
                                                                         std::source_location origin) {
  auto scene = eventScene(target);
  auto result = scene ? (*scene)->selectRadio(node ? *node : Node<RadioGroup>{}, id)
                      : std::expected<PropertyUpdate<RadioGroupValue>, ManagedError>(std::unexpected(scene.error()));

  if (!result) {
    RefAccess::report(result.error(), target, "radio.select", {}, "RadioGroup", origin);
  }

  return result;
}

std::expected<void, ManagedError> gaugeValue(std::shared_ptr<RefTarget> target, std::shared_ptr<const Node<Gauge>> node,
                                             double value, bool relative, std::source_location origin) {
  const auto owner = eventScene(target);
  std::expected<void, ManagedError> result;

  if (!owner) {
    result = std::unexpected(owner.error());
  } else {
    const auto applied = RefAccess::gaugeValue(**owner, node ? *node : Node<Gauge>{}, value, relative);

    if (!applied) {
      result = std::unexpected(failure(target->node, applied.error()));
    }
  }

  if (!result) {
    RefAccess::report(result.error(), target, relative ? "gauge.adjust" : "gauge.value", {}, "Gauge", origin);
  }

  return result;
}

std::expected<double, ManagedError> numericValue(const std::shared_ptr<RefTarget> &target,
                                                 const std::shared_ptr<const Node<Slider>> &node) {
  auto owner = eventScene(target);

  return owner ? RefAccess::numericValue(**owner, node ? *node : Node<Slider>{}) : std::unexpected(owner.error());
}

std::expected<PropertyUpdate<NumericValue>, ManagedError> numericValue(const std::shared_ptr<RefTarget> &target,
                                                                       const std::shared_ptr<const Node<Slider>> &node,
                                                                       double value, std::source_location) {
  auto owner = eventScene(target);
  auto result = owner ? RefAccess::numericValue(**owner, node ? *node : Node<Slider>{}, value)
                      : std::expected<PropertyUpdate<NumericValue>, ManagedError>{std::unexpected(owner.error())};

  return result;
}

std::expected<double, ManagedError> spinBoxValue(const std::shared_ptr<RefTarget> &target,
                                                 const std::shared_ptr<const Node<SpinBox>> &node) {
  auto owner = eventScene(target);
  return owner ? RefAccess::spinBoxValue(**owner, node ? *node : Node<SpinBox>{}) : std::unexpected(owner.error());
}

std::expected<SpinBoxResult, ManagedError> spinBoxValue(const std::shared_ptr<RefTarget> &target,
                                                        const std::shared_ptr<const Node<SpinBox>> &node, double value,
                                                        std::source_location) {
  auto owner = eventScene(target);
  return owner ? RefAccess::spinBoxValue(**owner, node ? *node : Node<SpinBox>{}, value)
               : std::unexpected(owner.error());
}

Ref<LineEdit> spinBoxEditor(const std::shared_ptr<RefTarget> &target,
                            const std::shared_ptr<const Node<SpinBox>> &typed) {
  Ref<LineEdit> reference;
  auto owner = eventScene(target);
  auto node = owner ? RefAccess::spinBoxEditor(**owner, typed ? *typed : Node<SpinBox>{})
                    : std::expected<Node<LineEdit>, ManagedError>(std::unexpected(owner.error()));
  auto published = node ? NamedAccess::publish(reference, **owner, *node)
                        : std::expected<void, ManagedError>(std::unexpected(node.error()));
  if (!published) {
    NamedAccess::reject(reference, published.error());
  }
  return reference;
}

std::expected<void, ManagedError> spinnerActive(std::shared_ptr<RefTarget> target,
                                                std::shared_ptr<const Node<Spinner>> node, bool active,
                                                std::source_location origin) {
  auto owner = eventScene(target);
  std::expected<void, ManagedError> result;
  if (!owner) {
    result = std::unexpected(owner.error());
  } else {
    auto applied = RefAccess::spinnerActive(**owner, node ? *node : Node<Spinner>{}, active);
    if (!applied) {
      result = std::unexpected(failure(target->node, applied.error()));
    }
  }
  if (!result) {
    RefAccess::report(result.error(), target, active ? "spinner.start" : "spinner.stop", {}, "Spinner", origin);
  }
  return result;
}

std::expected<void, ManagedError> spinnerLabel(std::shared_ptr<RefTarget> target,
                                               std::shared_ptr<const Node<Spinner>> node, const TextValue &value,
                                               const TextResolver &resolver, std::source_location origin) {
  auto owner = eventScene(target);
  auto result = owner ? RefAccess::spinnerLabel(**owner, node ? *node : Node<Spinner>{}, value, resolver)
                      : std::expected<void, ManagedError>(std::unexpected(owner.error()));
  if (!result) {
    RefAccess::report(result.error(), target, "spinner.label", {}, "Spinner", origin);
  }
  return result;
}

std::expected<void, ManagedError> spinnerLabel(std::shared_ptr<RefTarget> target,
                                               std::shared_ptr<const Node<Spinner>> node, std::string_view value,
                                               std::source_location origin) {
  auto owner = eventScene(target);
  if (!owner) {
    auto result = owner.error();
    RefAccess::report(result, target, "spinner.label", {}, "Spinner", origin);
    return std::unexpected(result);
  }
  try {
    // Construct inside the checked boundary, then reacquire the weak scene after allocation.
    TextValue staged(value);
    return spinnerLabel(target, std::move(node), staged, {}, origin);
  } catch (const std::bad_alloc &) {
    auto result = failure(node ? Node<Widget>(*node) : Node<Widget>{}, TreeError::NO_MEMORY);
    RefAccess::report(result, target, "spinner.label", {}, "Spinner", origin);
    return std::unexpected(result);
  }
}

void reportPasswordError(const std::shared_ptr<RefTarget> &target, ManagedError &failure, std::source_location origin) {
  auto scene = eventScene(target);

  if (scene && RefAccess::eventReported(**scene, failure)) {
    return;
  }

  RefAccess::report(failure, target, "password.value", {}, "Password", origin);
}

std::expected<PasswordValue, ManagedError> passwordValue(std::shared_ptr<RefTarget> target,
                                                         std::source_location origin) {
  auto scene = eventScene(target);
  auto result = scene ? (*scene)->passwordValue(target->secret)
                      : std::expected<PasswordValue, ManagedError>(std::unexpected(scene.error()));

  if (!result) {
    reportPasswordError(target, result.error(), origin);
  }

  return result;
}

std::expected<void, ManagedError> setPasswordValue(std::shared_ptr<RefTarget> target, PasswordValue value,
                                                   std::source_location origin) {
  auto scene = eventScene(target);
  auto result = scene ? (*scene)->setPasswordValue(target->secret, std::move(value))
                      : std::expected<void, ManagedError>(std::unexpected(scene.error()));

  if (!result) {
    reportPasswordError(target, result.error(), origin);
  }

  return result;
}

void reportFocusError(const std::shared_ptr<RefTarget> &target, const ManagedError &error,
                      std::source_location origin) {
  auto scene = eventScene(target);

  if (scene && !RefAccess::focusReported(error)) {
    (void)(*scene)->reportError(error, {}, origin);
  }
}

DialogCommandResult MessageAccess::command(std::shared_ptr<RefTarget> target, std::expected<void, ManagedError> result,
                                           std::source_location origin) {
  if (!result && !RefAccess::focusReported(result.error())) {
    RefAccess::reportDialog(result.error(), target, "MessageBox.command", origin);
  }
  return DialogCommandResult(std::move(result));
}

DialogCommandResult dialogCommand(const std::shared_ptr<RefTarget> &target, bool opening, std::source_location origin) {
  auto owner = eventScene(target);
  if (!owner) {
    return RefAccess::dialogResult(std::unexpected(owner.error()));
  }
  auto result = opening ? (*owner)->openDialog(target->node) : (*owner)->dismissDialog(target->node);
  if (!result && !RefAccess::focusReported(result.error())) {
    RefAccess::reportDialog(result.error(), target, opening ? "Dialog.open" : "Dialog.dismiss", origin);
  }
  return RefAccess::dialogResult(std::move(result));
}

namespace {
std::expected<Node<Dialog>, ManagedError> popupRoot(const std::shared_ptr<RefTarget> &target) {
  auto owner = eventScene(target);

  if (!owner) {
    return std::unexpected(owner.error());
  }

  Node<Dialog> layer;
  auto &tree = RefAccess::tree(**owner);
  auto read = tree.read(target->node, [&](const Widget &widget) {
    if (const auto *popup = dynamic_cast<const PopupMenu *>(&widget)) {
      layer = popup->dialogRoot();
    }
  });

  if (!read || layer == Node<Dialog>{}) {
    return std::unexpected(
      ManagedError{ManagedPhase::INPUT, target->node.id(), read ? TreeError::INVALID_ARGUMENT : read.error(), {}, {}});
  }

  return layer;
}
} // namespace

std::expected<bool, ManagedError> popupOpened(const std::shared_ptr<RefTarget> &target) {
  auto layer = popupRoot(target);

  if (!layer) {
    return std::unexpected(layer.error());
  }

  return target->scene->dialogOpened(*layer);
}

DialogCommandResult popupCommand(const std::shared_ptr<RefTarget> &target, const std::shared_ptr<RefTarget> &anchor,
                                 bool opening, std::source_location origin) {
  auto layer = popupRoot(target);

  if (!layer) {
    return RefAccess::dialogResult(std::unexpected(layer.error()));
  }

  const auto command = [&]() -> std::expected<void, ManagedError> {
    auto &scene = *target->scene;

    if (!opening) {
      return scene.dismissDialog(*layer);
    }

    auto opened = scene.dialogOpened(*layer);

    if (!opened || *opened) {
      return opened ? std::expected<void, ManagedError>{} : std::unexpected(opened.error());
    }

    auto eligible = RefAccess::tree(scene).inspect(target->node);

    if (!eligible || !eligible->visible || !eligible->enabled || !eligible->regionalInputOpen) {
      return std::unexpected(ManagedError{
        ManagedPhase::INPUT, target->node.id(), eligible ? TreeError::INVALID_ARGUMENT : eligible.error(), {}, {}});
    }

    auto anchorOwner = eventScene(anchor);

    if (!anchorOwner) {
      return std::unexpected(anchorOwner.error());
    }

    if (*anchorOwner != &scene) {
      return std::unexpected(ManagedError{ManagedPhase::INPUT, target->node.id(), TreeError::INVALID_ARGUMENT, {}, {}});
    }

    auto anchored = scene.dialogAnchor(*layer, anchor->node, DialogPlacement::BELOW_START);

    if (!anchored) {
      return anchored;
    }

    auto edited = RefAccess::tree(scene).edit(target->node, [](Widget &widget) {
      static_cast<PopupMenu &>(widget).resetSelection();
    });

    if (!edited) {
      return std::unexpected(ManagedError{ManagedPhase::INPUT, target->node.id(), edited.error(), {}, {}});
    }

    return scene.openDialog(*layer);
  };

  auto result = command();

  if (!result && !RefAccess::focusReported(result.error())) {
    RefAccess::reportDialog(result.error(), target, opening ? "PopupMenu.open" : "PopupMenu.dismiss", origin);
  }

  return RefAccess::dialogResult(std::move(result));
}

EditorCommandResult editorCommand(std::shared_ptr<RefTarget> target, bool redo, bool stop, std::source_location origin,
                                  bool clear) {
  return RefAccess::command(std::move(target), redo, stop, origin, clear);
}

std::expected<HistoryAvailability, TreeError> editorAvailability(std::shared_ptr<RefTarget> target) {
  return RefAccess::availability(std::move(target));
}
} // namespace detail

std::expected<GraphemeText, ManagedError> TextSource::snapshot() const {
  auto owner = detail::RefAccess::scene(target_);

  if (!owner) {
    return std::unexpected(owner.error());
  }

  try {
    if (kind_ == Kind::COMMITTED) {
      return detail::RefAccess::committedSnapshot(**owner, *target_);
    }

    auto value = detail::RefAccess::snapshot(**owner, *target_);

    if (!value) {
      return std::unexpected(value.error());
    }

    auto text = GraphemeText::from(value->bytes, value->policy, value->limits);

    if (!text) {
      return std::unexpected(detail::textFailure(target_->node, text.error()));
    }

    return std::move(*text);
  } catch (const std::bad_alloc &) {
    return std::unexpected(detail::failure(target_->node, TreeError::NO_MEMORY));
  } catch (const std::length_error &) {
    return std::unexpected(detail::failure(target_->node, TreeError::NODE_LIMIT));
  }
}

std::expected<double, ManagedError> SpinBoxNumericProperty::get() const {
  return detail::spinBoxValue(target_, node_);
}

std::expected<SpinBoxResult, ManagedError> SpinBoxNumericProperty::result() const {
  return last_ ? *last_
               : std::expected<SpinBoxResult, ManagedError>(
                   std::unexpected(ManagedError{ManagedPhase::TEXT, {}, TreeError::INVALID_ARGUMENT, {}, {}}));
}

SpinBoxNumericProperty SpinBoxNumericProperty::set(double value, std::source_location origin) {
  const auto target = target_;
  const auto node = node_;
  auto receipt = detail::spinBoxValue(target, node, value, origin);
  if (!receipt) {
    detail::RefAccess::report(receipt.error(), target, "spinBox.value", {}, "SpinBox", origin);
  }
  SpinBoxNumericProperty observation(target, node, origin);
  observation.last_.emplace(std::move(receipt));
  return observation;
}

SpinBoxNumericProperty SpinBoxNumericProperty::operator=(double value) {
  return set(value, origin_);
}

SpinBoxNumericProperty SpinBoxNumericProperty::operator=(const SpinBoxNumericProperty &other) {
  const auto target = target_;
  const auto node = node_;
  const auto origin = origin_;
  auto candidate = other.get();
  if (candidate) {
    return set(*candidate, origin);
  }
  detail::RefAccess::report(candidate.error(), target, "spinBox.value", {}, "SpinBox", origin);
  SpinBoxNumericProperty observation(target, node, origin);
  observation.last_.emplace(std::unexpected(candidate.error()));
  return observation;
}

std::expected<double, ManagedError> NumericProperty::get() const {
  return detail::numericValue(target_, node_);
}

std::expected<PropertyUpdate<NumericValue>, ManagedError> NumericProperty::result() const {
  return last_ ? *last_
               : std::expected<PropertyUpdate<NumericValue>, ManagedError>{
                   std::unexpected(ManagedError{ManagedPhase::INPUT, {}, TreeError::INVALID_ARGUMENT, {}, {}})};
}

NumericProperty NumericProperty::set(double value, std::source_location origin) {
  const auto target = target_;
  const auto node = node_;
  auto receipt = detail::numericValue(target, node, value, origin);

  if (!receipt) {
    detail::RefAccess::report(receipt.error(), target, "slider.value", {}, "Slider", origin);
  }

  NumericProperty observation(target, node, origin);

  observation.last_.emplace(std::move(receipt));

  return observation;
}

NumericProperty NumericProperty::operator=(double value) {
  return set(value, origin_);
}

NumericProperty NumericProperty::operator=(const NumericProperty &other) {
  const auto target = target_;
  const auto node = node_;
  const auto origin = origin_;
  const auto candidate = other.get();

  if (!candidate) {
    auto receipt = std::expected<PropertyUpdate<NumericValue>, ManagedError>{std::unexpected(candidate.error())};

    detail::RefAccess::report(receipt.error(), target, "slider.value", {}, "Slider", origin);

    NumericProperty observation(target, node, origin);

    observation.last_.emplace(std::move(receipt));

    return observation;
  }

  return set(*candidate, origin);
}

TextProperty::TextProperty(std::shared_ptr<detail::RefTarget> target, TextResolver resolver,
                           std::string_view expectedType, std::source_location origin,
                           std::optional<ProgrammaticChange> change)
    : target_(std::move(target)), resolver_(resolver ? std::make_shared<TextResolver>(std::move(resolver)) : nullptr),
      expectedType_(expectedType), origin_(origin), change_(change) {
}

TextProperty::TextProperty(const TextProperty &other) noexcept
    : target_(other.target_), resolver_(other.resolver_), expectedType_(other.expectedType_), origin_(other.origin_),
      result_(other.result_), change_(other.change_) {
  static_assert(std::is_nothrow_copy_constructible_v<decltype(result_)>);
}

TextProperty::TextProperty(TextProperty &&other) noexcept
    : target_(std::move(other.target_)), resolver_(std::move(other.resolver_)), expectedType_(other.expectedType_),
      origin_(other.origin_), result_(std::move(other.result_)), change_(other.change_) {
  static_assert(std::is_nothrow_move_constructible_v<decltype(result_)>);
}

TextProperty::~TextProperty() {
  // Stack guards belong to this proxy identity, never to its copied/moved observations.
  for (auto *operation = mutation_; operation; operation = operation->previous) {
    operation->alive = false;
  }
}

std::expected<std::string, ManagedError> TextProperty::get() const {
  auto owner = detail::RefAccess::scene(target_);

  if (!owner) {
    return std::unexpected(owner.error());
  }

  try {
    auto value = detail::RefAccess::snapshot(**owner, *target_);

    if (!value) {
      return std::unexpected(value.error());
    }

    return std::expected<std::string, ManagedError>(std::in_place, std::string_view(value->bytes));
  } catch (const std::bad_alloc &) {
    return std::unexpected(detail::failure(target_->node, TreeError::NO_MEMORY));
  } catch (const std::length_error &) {
    return std::unexpected(detail::failure(target_->node, TreeError::NODE_LIMIT));
  }
}

std::expected<void, ManagedError> TextProperty::result() const {
  return result_;
}

void TextProperty::report(const char *operation, std::string_view key, std::source_location origin) {
  if (result_) {
    return;
  }

  // An observer can attempt another operation through this same proxy. Preserve the outer receipt.
  auto original = result_.error();

  // Operation labels are library literals; no caller-owned view is retained in error metadata.
  detail::RefAccess::report(original, target_, operation, key, expectedType_, origin);

  result_ = std::unexpected(std::move(original));
}

TextProperty TextProperty::mutate(const TextValue &value, bool append, std::source_location origin) {
  return detail::RefAccess::mutate(*this, &value, {}, append, origin);
}

TextProperty TextProperty::mutate(std::string_view value, bool append, std::source_location origin) {
  return detail::RefAccess::mutate(*this, nullptr, value, append, origin);
}

TextProperty TextProperty::set(std::string_view value, std::source_location origin) {
  return mutate(value, false, origin);
}

TextProperty TextProperty::set(const TextValue &value, std::source_location origin) {
  return mutate(value, false, origin);
}

TextProperty TextProperty::append(std::string_view value, std::source_location origin) {
  return mutate(value, true, origin);
}

TextProperty TextProperty::append(const TextValue &value, std::source_location origin) {
  return mutate(value, true, origin);
}

TextProperty TextProperty::operator=(std::string_view value) {
  return set(value, origin_);
}

TextProperty TextProperty::operator=(const TextValue &value) {
  return set(value, origin_);
}

TextProperty TextProperty::operator+=(std::string_view value) {
  return append(value, origin_);
}

TextProperty TextProperty::operator+=(const TextValue &value) {
  return append(value, origin_);
}

TextResult TextProperty::readResult() const {
  auto owner = detail::RefAccess::scene(target_);

  if (!owner) {
    return TextResult(std::unexpected(owner.error()), resolver_, origin_);
  }

  try {
    auto value = detail::RefAccess::snapshot(**owner, *target_);

    if (!value) {
      return TextResult(std::unexpected(value.error()), resolver_, origin_);
    }

    auto text = GraphemeText::from(value->bytes, value->policy);

    if (!text) {
      return TextResult(std::unexpected(detail::textFailure(target_->node, TextValueError{text.error()})), resolver_,
                        origin_);
    }

    return TextResult(std::move(*text), resolver_, origin_);
  } catch (const std::bad_alloc &) {
    return TextResult(std::unexpected(detail::failure(target_->node, TreeError::NO_MEMORY)), resolver_, origin_);
  } catch (const std::length_error &) {
    return TextResult(std::unexpected(detail::failure(target_->node, TreeError::NODE_LIMIT)), resolver_, origin_);
  }
}

TextProperty TextProperty::mutate(const TextResult &value, bool append) {
  if (value.value_) {
    return mutate(value.value_->bytes(), append, origin_);
  }

  MutationObservation observation(*this);
  TextProperty operation(*this);
  auto owner = detail::RefAccess::scene(operation.target_);

  operation.result_ = std::unexpected(owner ? value.value_.error() : owner.error());
  observation.save(operation);
  operation.report(append ? "text.append.concat" : "text.assign.concat", {}, value.origin_);
  observation.save(operation);

  return operation;
}

TextProperty TextProperty::operator=(const TextResult &value) {
  return mutate(value, false);
}

TextProperty TextProperty::operator=(const TextProperty &value) {
  return mutate(value.readResult(), false);
}

TextProperty TextProperty::operator+=(const TextResult &value) {
  return mutate(value, true);
}

TextResult TextProperty::operator+(const TextProperty &value) const {
  return readResult() + value;
}

TextResult TextProperty::operator+(std::string_view value) const {
  return readResult() + value;
}

TextResult TextProperty::operator+(const TextValue &value) const {
  return readResult() + value;
}

TextResult TextProperty::operator+(const TextResult &value) const {
  return readResult() + value;
}

TextResult::TextResult(std::expected<GraphemeText, ManagedError> value, std::shared_ptr<TextResolver> resolver,
                       std::source_location origin)
    : value_(std::move(value)), resolver_(std::move(resolver)), origin_(origin) {
}

std::expected<GraphemeText, ManagedError> TextResult::result() const {
  return value_;
}

TextResult TextResult::join(std::string_view bytes) const {
  if (!value_) {
    return *this;
  }

  try {
    std::string candidate(value_->bytes());

    candidate.append(bytes);

    auto text = GraphemeText::from(candidate, value_->policy());

    if (!text) {
      return TextResult(std::unexpected(detail::textFailure({}, TextValueError{text.error()})), resolver_, origin_);
    }

    return TextResult(std::move(*text), resolver_, origin_);
  } catch (const std::bad_alloc &) {
    return TextResult(std::unexpected(detail::failure({}, TreeError::NO_MEMORY)), resolver_, origin_);
  } catch (const std::length_error &) {
    return TextResult(std::unexpected(detail::failure({}, TreeError::NODE_LIMIT)), resolver_, origin_);
  }
}

TextResult TextResult::operator+(const TextProperty &value) const {
  if (!value_) {
    return *this;
  }

  return *this + value.readResult();
}

TextResult TextResult::operator+(std::string_view value) const {
  return join(value);
}

TextResult TextResult::operator+(const TextValue &value) const {
  if (!value_) {
    return *this;
  }

  auto resolver = resolver_;
  const auto origin = origin_;

  try {
    // The resolver can retire both operands and its last public owner during this call.
    const auto left = *this;
    const auto owned = value;
    const TextLimits limits{TextLimits{}.max_input_bytes, TextLimits{}.max_input_bytes, TextLimits{}.max_input_bytes,
                            static_cast<std::size_t>(INT32_MAX)};
    auto resolved =
      resolver ? owned.resolve(left.value_->policy(), *resolver, limits) : owned.resolve(left.value_->policy(), limits);

    if (!resolved) {
      return TextResult(std::unexpected(detail::textFailure({}, resolved.error())), resolver, origin);
    }

    return left.join(resolved->bytes());
  } catch (const std::bad_alloc &) {
    return TextResult(std::unexpected(detail::failure({}, TreeError::NO_MEMORY)), resolver, origin);
  } catch (const std::length_error &) {
    return TextResult(std::unexpected(detail::failure({}, TreeError::NODE_LIMIT)), resolver, origin);
  }
}

TextResult TextResult::operator+(const TextResult &value) const {
  if (!value_) {
    return *this;
  }

  if (!value.value_) {
    return value;
  }

  return join(value.value_->bytes());
}
} // namespace portals::ui

namespace portals {
std::expected<ManagedSource<GraphemeText>, ManagedError>
ManagedScene::liveText(const ui::TextSource &source, PropertyOptions options, std::source_location registered) {
  return attachLiveText(source, options, registered, true);
}

std::expected<ManagedSource<GraphemeText>, ManagedError> ManagedScene::attachLiveText(const ui::TextSource &source,
                                                                                      PropertyOptions options,
                                                                                      std::source_location registered,
                                                                                      bool publicUse) {
  ui::detail::SetupFailureScope mask({}, nullptr, nullptr);
  const auto fail = [&](TreeError cause) {
    auto failure = error(ManagedPhase::TEXT, root_, cause);
    failure.operation = "liveText.register";
    failure.registrationOrigin = registered;
    return std::unexpected(failure);
  };
  if (owner_ != std::this_thread::get_id()) {
    return fail(TreeError::WRONG_THREAD);
  }
  auto target = source.target_;
  auto owner = ui::detail::RefAccess::scene(target);
  if (!owner) {
    return std::unexpected(owner.error());
  }
  if (*owner != this || !options.max_observers) {
    return fail(TreeError::INVALID_ARGUMENT);
  }
  pruneLiveText();
  const auto kind = static_cast<int>(source.kind_);
  const char *operation = source.kind_ == ui::TextSource::Kind::CAPTION ? "liveText.caption"
                          : source.kind_ == ui::TextSource::Kind::DRAFT ? "liveText.draft"
                                                                        : "liveText.committed";
  const auto handle = [&](const std::shared_ptr<LiveTextRecord> &record) {
    ManagedState<GraphemeText> state;
    state.model_ = record->property;
    state.facade_ = facade_;
    state.lifetime_ = lifetime_;
    state.owner_ = owner_;
    state.scene_ = root_.id();
    state.origin_ = record->origin;
    return ManagedSource<GraphemeText>(std::move(state));
  };
  for (const auto &record : liveText_) {
    if (record->origin->node == target->node && record->kind == kind) {
      if (record->options.max_observers == options.max_observers && publicUse) {
        record->publicUse = true;
      }
      return record->options.max_observers == options.max_observers
               ? std::expected<ManagedSource<GraphemeText>, ManagedError>(handle(record))
               : fail(TreeError::INVALID_ARGUMENT);
    }
  }
  auto admitted = observerAdmission(target->node);
  if (!admitted) {
    return std::unexpected(admitted.error());
  }
  if (properties_.size() >= options_.maxStates) {
    return fail(TreeError::NODE_LIMIT);
  }

  try {
    auto initial =
      ui::detail::RefAccess::capture(*this, *target, source.kind_ == ui::TextSource::Kind::COMMITTED, nullptr);
    if (!initial) {
      auto failure = initial.error();
      failure.operation = operation;
      failure.registrationOrigin = registered;
      return std::unexpected(failure);
    }
    auto created =
      Property<GraphemeText>::create(app_.tree(), root_, std::move(**initial), Invalidation::PAINT, options);
    if (!created) {
      return fail(created.error());
    }
    auto record = std::make_shared<LiveTextRecord>();
    record->origin = std::make_shared<detail::ManagedOrigin>();
    record->origin->tree = &app_.tree();
    record->origin->node = target->node;
    record->origin->lifetime = lifetime_;
    record->kind = kind;
    record->options = options;
    record->publicUse = publicUse;
    record->registered = registered;
    record->operation = operation;
    record->property = std::shared_ptr<Property<GraphemeText>>(std::move(*created));
    record->capture = [this, target,
                       committed = source.kind_ == ui::TextSource::Kind::COMMITTED](const GraphemeText *last) {
      return ui::detail::RefAccess::capture(*this, *target, committed, last);
    };
    if (target->draft != Node<LineEdit>{}) {
      record->validateModel = [this, target] {
        return ui::detail::RefAccess::capture(*this, *target, true, nullptr);
      };
    }
    properties_.reserve(properties_.size() + 1);
    liveText_.reserve(liveText_.size() + 1);
    auto dirty = app_.tree().invalidate(root_, Invalidation::PAINT);
    if (!dirty) {
      return fail(dirty.error());
    }
    auto checked = record->origin->check();
    if (!checked) {
      return fail(checked.error());
    }
    auto result = handle(record);
    properties_.push_back(record->property);
    liveText_.push_back(std::move(record));
    return result;
  } catch (const std::bad_alloc &) {
    return fail(TreeError::NO_MEMORY);
  } catch (...) {
    return fail(TreeError::CALLBACK_FAILED);
  }
}
} // namespace portals

std::expected<void, portals::TreeError> portals::ui::detail::displayDataState(std::shared_ptr<RefTarget> target,
                                                                              DataPresentation value,
                                                                              std::source_location origin) {
  auto scene = eventScene(target);
  auto result = scene ? RefAccess::display(**scene, target->node, value)
                      : std::expected<void, TreeError>(std::unexpected(std::get_if<TreeError>(&scene.error().cause)
                                                                         ? std::get<TreeError>(scene.error().cause)
                                                                         : TreeError::CALLBACK_FAILED));
  if (!result) {
    auto failure =
      scene ? ManagedError{ManagedPhase::PREPARE, target->node.id(), result.error(), {}, {}} : scene.error();
    RefAccess::report(failure, target, "dataState.display", {}, "DataStateView", origin);
  }
  return result;
}
