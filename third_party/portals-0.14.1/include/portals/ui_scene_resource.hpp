// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/ui_controls.hpp>
#include <portals/ui_dialogs.hpp>
#include <portals/ui_find_bar.hpp>
#include <portals/ui_form_field.hpp>
#include <portals/ui_layout.hpp>
#include <portals/ui_masked_input.hpp>
#include <portals/ui_menu.hpp>
#include <portals/ui_menu_bar.hpp>
#include <portals/ui_modifiers.hpp>
#include <portals/ui_password_controls.hpp>
#include <portals/ui_primitives.hpp>
#include <portals/ui_scene_pipeline.hpp>
#include <portals/ui_slider.hpp>
#include <portals/ui_spin_box.hpp>
#include <portals/ui_text_area.hpp>
#include <portals/ui_virtual.hpp>

#include <filesystem>

namespace portals::ui {
struct SceneResourceOptions;

/** @brief Explicit grammar selection; registered node names never select a format implicitly. */
enum class SceneResourceFormat {
  LEGACY,       ///< Existing single-root resource document.
  CONFIGURATION ///< Explicit definitions/defaults/scene blocks and nested typed settings.
};

/** @brief Finite parser budgets, checked before calling any registered factory. */
struct SceneResourceLimits {
  std::size_t maxSourceBytes{1024 * 1024}; ///< Positive maximum UTF-8 source bytes.
  std::size_t maxNodes{4096};              ///< Positive maximum node declarations.
  std::size_t maxDepth{64};                ///< Positive maximum node depth, at most 64; root depth is one.
  std::size_t maxStringBytes{64 * 1024};   ///< Positive maximum decoded bytes in one string or resource key.
  std::size_t maxProperties{16};           ///< Positive maximum named/positional properties per node.
};

/** @brief Owning primitive inputs to a registered typed recipe factory; no evaluated expressions. */
struct SceneResourceArguments {
  /** @brief Keep transfers fallible: checked MSVC string moves may allocate a debug proxy. */
  ~SceneResourceArguments() = default;

  std::string text = std::string(0, '\0'); ///< Resolved owning UTF-8 text; empty when omitted.
  std::string id = std::string(0, '\0');   ///< Optional owning case-sensitive node id.
  std::optional<std::int32_t> width;       ///< Nonnegative fixed cell width, applied after the factory recipe.
  std::optional<std::int32_t> height;      ///< Nonnegative fixed cell height, applied after the factory recipe.
  std::optional<std::uint32_t> flex;       ///< Positive common flex weight; excludes other per-axis mode requests.
  std::int32_t gap{};                      ///< Nonnegative layout gap; resource syntax admits this only on VBox/HBox.
  bool checked{};                     ///< Initial checkbox state; resource syntax admits this on CheckBox and Switch.
  ControlSettings settings{};         ///< Validated effective sparse settings; no IDs, models or handlers.
  std::optional<bool> visible;        ///< Local visibility applied after the factory's recipe modifiers.
  std::optional<bool> enabled;        ///< Local enabled state applied after the factory's recipe modifiers.
  std::optional<std::string> classes; ///< Owning literal class list; absent preserves factory classes, empty clears.
  std::optional<std::int32_t> weight; ///< Node-local positive Spacer weight; absent means one.
  std::optional<std::int32_t> cells;  ///< Node-local nonnegative Spacing cells; absent means zero.
  std::optional<std::string> tooltip; ///< Owning UTF-8 hint; absent preserves a factory attachment, empty clears it.
};

namespace detail {
struct ResourceAccess;

/** @brief Allocation-free sticky fluent-registration outcome; not user-configurable. */
class ResourceRegistrationState {
  friend struct portals::ui::SceneResourceOptions;
  friend struct ResourceAccess;

  std::optional<std::pair<SceneResourceErrorCode, TreeError>> failure_;
};

/** @brief Exact typed recipe factory result accepted by a resource registry.
 * @tparam T Concrete public Widget subtype.
 * @tparam Factory Copyable owning callable accepting SceneResourceArguments by value.
 */
template <class T, class Factory>
concept ResourceFactory =
  std::derived_from<T, Widget> && std::copy_constructible<Factory> &&
  requires(Factory &factory, SceneResourceArguments arguments) {
    requires std::same_as<std::invoke_result_t<Factory &, SceneResourceArguments>, Description<T>> ||
               std::same_as<std::invoke_result_t<Factory &, SceneResourceArguments>,
                            std::expected<Description<T>, ManagedError>>;
    std::invoke(factory, std::move(arguments));
  };
} // namespace detail

/** @brief Explicit owning allowlist; builtins include
 * VBox/HBox/Label/LineEdit/FormField/Password/Button/CheckBox/ThreeState. Construction and copying may allocate.
 * Captured services remain explicit borrows and must outlive prepare; registry callbacks are released with the consumed
 * scene recipe.
 */
class SceneResourceRegistry {
public:
  /** @brief Bind a named loaded popup to an owning code-defined action tree.
   * @param name Unique resource type name. @param reference Unified observing popup slot.
   * @param entries Owning finite entries copied now; resources never deserialize ActionRefs.
   * @param options Code-owned finite budgets and plane caps.
   * @return Registration result; loaded common sizing/classes/visible/enabled remain scalar data.
   */
  std::expected<void, SceneResourceErrorCode> popupMenu(std::string_view name, Ref<PopupMenu> reference,
                                                        std::initializer_list<PopupEntry> entries,
                                                        PopupMenuOptions options = {}) {
    std::vector<PopupEntry> owning(entries);
    auto declarations =
      std::make_shared<Description<PopupMenu>>(detail::popupMenuRecipe(owning, options, {}, DEFAULT_MENU_POLICY));

    return add<PopupMenu>(
      name,
      [reference, owning = std::move(owning), options,
       declarations](SceneResourceArguments arguments) -> std::expected<Description<PopupMenu>, ManagedError> {
        // Keep cold action stores alive even when the binding factory's local ActionSet has returned.
        (void)declarations;
        auto effective = options;
        auto frame = detail::controlFrameOptions(arguments.settings, effective.frame, {});

        if (!frame) {
          return std::unexpected(frame.error());
        }

        if (*frame) {
          effective.frame = **frame;
        }

        return detail::popupMenuRecipe(owning, effective, {}, DEFAULT_MENU_POLICY).reference(reference);
      });
  }

  /** @brief Bind a code-owned horizontal menu graph to a loaded body control.
   * @param name Unique case-sensitive resource type name copied now.
   * @param reference Unified observing bar slot, published only after companion finalization.
   * @param groups Finite structural groups copied now; caller span storage is not retained.
   * @param options Code-owned immutable bounds and behavior; copying may allocate.
   * @return Registration result; group/header/graph bounds are checked before deep copying.
   * Invalid graph/options reject registration; action attachment errors retain their checked
   * recipe cause at prepare. Capture construction/allocation may throw.
   * Resources set ordinary presentation only, never commands, callbacks or group structure.
   */
  std::expected<void, SceneResourceErrorCode> menuBar(std::string_view name, Ref<MenuBar> reference,
                                                      std::span<const PopupEntry> groups,
                                                      const MenuBarOptions &options = {}) {
    if (options.maxGroups == 0 || options.maxHeaderBytes == 0) {
      return std::unexpected(SceneResourceErrorCode::INVALID_LIMIT);
    }
    if (groups.size() > options.maxGroups) {
      return std::unexpected(SceneResourceErrorCode::NODE_LIMIT);
    }

    const auto valid = detail::validateMenuBarEntries(groups, options, {});

    if (!valid) {
      switch (valid.error()) {
      case TreeError::NO_MEMORY:
        return std::unexpected(SceneResourceErrorCode::NO_MEMORY);
      case TreeError::NODE_LIMIT:
        return std::unexpected(SceneResourceErrorCode::NODE_LIMIT);
      case TreeError::DEPTH_LIMIT:
        return std::unexpected(SceneResourceErrorCode::DEPTH_LIMIT);
      default:
        return std::unexpected(SceneResourceErrorCode::INVALID_VALUE);
      }
    }

    auto declarations = std::make_shared<Description<MenuBar>>(ui::menuBar(groups, options));
    std::vector<PopupEntry> owning(groups.begin(), groups.end());

    return add<MenuBar>(
      name,
      [reference, owning = std::move(owning), options, declarations](SceneResourceArguments) -> Description<MenuBar> {
        // Retain cold action declarations even when registration's local ActionSet has returned.
        (void)declarations;
        return ui::menuBar(reference, std::span<const PopupEntry>(owning), options);
      });
  }

  /** @copydoc menuBar(std::string_view, Ref<MenuBar>, std::span<const PopupEntry>, const MenuBarOptions &) */
  std::expected<void, SceneResourceErrorCode> menuBar(std::string_view name, Ref<MenuBar> reference,
                                                      std::initializer_list<PopupEntry> groups,
                                                      const MenuBarOptions &options = {}) {
    return menuBar(name, std::move(reference), std::span(groups.begin(), groups.size()), options);
  }

  /** @brief Register the safe builtin recipe adapters without mounting anything. */
  SceneResourceRegistry();

  /** @brief Release owning adapters; copying remains fallible instead of a noexcept debug-vector move. */
  ~SceneResourceRegistry() = default;

  /** @brief Register an explicitly typed custom recipe; existing names cannot be replaced.
   * @tparam T Public Widget subtype returned by the factory, including final types.
   * @tparam Factory Copyable owning callable accepting owning SceneResourceArguments, returning
   * Description<T> or exactly expected<Description<T>, ManagedError>.
   * @param name ASCII identifier copied now; case-sensitive and unique, including builtin names.
   * @param factory Invoked once per node at prepare, after complete syntax/schema/id validation.
   * External side effects are not rolled back; exceptions use the existing checked mount boundary.
   * In CONFIGURATION, exact VirtualList/VirtualTable/Chart registrations accept their applicable scalar settings;
   * these are staged after the factory, like common size properties. Models and formatters remain code captures.
   * @param children Whether this custom type accepts child resource nodes; defaults to a leaf.
   * @return Success, UNKNOWN_TYPE for an invalid name, or DUPLICATE_TYPE for a registered name.
   * Allocation/capture construction before and during registration may throw.
   */
  template <class T, class Factory>
    requires detail::ResourceFactory<T, Factory>
  std::expected<void, SceneResourceErrorCode> add(std::string_view name, Factory factory, bool children = false) {
    return insert(makeEntry<T>(name, std::move(factory), children));
  }

  /** @brief Explicitly bind the existing native MessageBox/Notifications/ThemeSelector/ThemeSelectorCatalog semantic
   * schema to a real code-owned factory.
   * @tparam T Public Widget result type. @tparam Factory Existing owning resource callable.
   * @tparam Schema Exactly the metadata span returned by controlPropertySchema; deduction preserves old bool calls.
   * @param name Unique owning registration name. @param factory Actual code-owned native composite recipe producer.
   * @param schema Complete canonical MessageBox, Notifications, ThemeSelector or ThemeSelectorCatalog descriptors, read
   * only during this call and never retained.
   * @return Checked registration, or INVALID_VALUE for empty/foreign/modified metadata.
   * A returned ordinary/wrong native recipe is rejected during prepare. Message dialogs accept one owning custom-body
   * child; other semantic nodes remain leaves.
   */
  template <class T, class Factory, class Schema>
    requires detail::ResourceFactory<T, Factory> &&
             std::same_as<std::remove_cvref_t<Schema>, std::span<const ControlPropertyDescriptor>>
  std::expected<void, SceneResourceErrorCode> add(std::string_view name, Factory factory, Schema &&schema) {
    const auto semantic = semanticSchema(schema);

    if (!semantic) {
      return std::unexpected(SceneResourceErrorCode::INVALID_VALUE);
    }

    auto entry = makeEntry<T>(name, std::move(factory), false, *semantic);

    entry.text = false;
    entry.sized = *semantic == detail::ControlFactoryKind::NOTIFICATION_BINDING;
    entry.factoryKind = *semantic;
    entry.semanticPropertyCount = schema.size();

    if (*semantic == detail::ControlFactoryKind::MESSAGE_BINDING) {
      const auto choice = std::ranges::find(schema, "message.defaultChoice.value", &ControlPropertyDescriptor::path);

      entry.messageChoiceCount = choice->enumNames.size();
    }

    return insert(std::move(entry));
  }

private:
  friend struct detail::ResourceAccess;

  static std::optional<detail::ControlFactoryKind>
  semanticSchema(std::span<const ControlPropertyDescriptor> schema) noexcept;

  struct Entry {
    ~Entry() = default;

    std::string name = std::string(0, '\0');
    bool children{};
    bool sized{};
    bool text{true};
    bool gap{};
    bool checked{};
    bool protectedEditor{};
    bool declaredHelp{};
    bool unknownHelp{};
    bool declaredDialog{};
    bool declaredHost{};
    bool declaredChoice{};
    bool declaredSwitch{};
    bool declaredRadio{};
    bool unknownDialog{};
    std::string_view virtualView{};
    std::optional<std::size_t> semanticPropertyCount{};
    std::size_t messageChoiceCount{};
    detail::ControlFactoryKind factoryKind{detail::ControlFactoryKind::USER};
    std::function<std::expected<Description<Widget>, ManagedError>(SceneResourceArguments)> create;
  };

  // Shared cold adapter construction; public add<T> retains its exact factory and common-property semantics.
  template <class T, class Factory>
    requires detail::ResourceFactory<T, std::remove_cvref_t<Factory>>
  static Entry makeEntry(std::string_view name, Factory &&factory, bool children = false,
                         detail::ControlFactoryKind semantic = detail::ControlFactoryKind::USER) {
    Entry entry;

    entry.name = name;
    entry.children = children;
    entry.sized = std::derived_from<T, SizedWidget>;
    entry.protectedEditor = std::same_as<T, Password>;
    entry.declaredSwitch = std::same_as<T, Switch>;
    if constexpr (std::same_as<T, Switch>) {
      entry.checked = true;
    }
    entry.declaredHelp = std::derived_from<T, HelpView>;
    entry.unknownHelp = std::same_as<T, Widget>;
    entry.declaredDialog = std::derived_from<T, Dialog>;
    entry.declaredHost = std::derived_from<T, OverlayHost>;
    entry.declaredChoice = std::derived_from<T, ComboBox>;
    entry.declaredRadio = std::same_as<T, RadioGroup>;
    if constexpr (std::same_as<T, RadioGroup> || std::same_as<T, MenuBar>) {
      entry.text = false;
    }
    entry.unknownDialog = std::same_as<T, Widget>;

    if constexpr (std::derived_from<T, Slider>) {
      entry.text = false;
      entry.virtualView = "Slider"; // Reuse the cold native-schema identity slot, without new registry payload.
    } else if constexpr (std::same_as<T, SpinBox>) {
      entry.virtualView = "SpinBox";
    } else if constexpr (std::same_as<T, MaskedInput>) {
      entry.virtualView = "MaskedInput";
    }

    if constexpr (detail::IsVirtualList<T>::value || detail::IsVirtualTable<T>::value || detail::IsChart<T>::value) {
      entry.virtualView = detail::Access::controlType<T>();
    }

    entry.create = [factory = std::forward<Factory>(factory), semantic](
                     SceneResourceArguments arguments) mutable -> std::expected<Description<Widget>, ManagedError> {
      // Common properties remain existing typed recipe operations before erasure.
      const auto sizing = detail::controlSizing(arguments.settings);

      if constexpr (!std::derived_from<T, SizedWidget>) {
        if (semantic != detail::ControlFactoryKind::NOTIFICATION_BINDING && (sizing.width || sizing.height)) {
          return std::unexpected(detail::frameContextError(ControlContextErrorCode::UNSUPPORTED_PROPERTY, "sizing"));
        }
      }
      const auto switchState = arguments.settings.state;
      const auto switchCycle = arguments.settings.cycle;
      const auto switchReadOnly = arguments.settings.readOnly;
      const auto switchOrigin = arguments.settings.origin;
      std::vector<ControlPropertyOrigin> switchOrigins(0);

      if constexpr (std::same_as<T, Switch>) {
        for (const auto path : {"state", "cycle", "readOnly"}) {
          const bool present = path == std::string_view("state")   ? switchState.has_value()
                               : path == std::string_view("cycle") ? switchCycle.has_value()
                                                                   : switchReadOnly.has_value();

          if (!present) {
            continue;
          }

          const auto found = std::ranges::find(arguments.settings.origins, path, &ControlPropertyOrigin::path);
          switchOrigins.push_back(
            {std::string(path), found == arguments.settings.origins.end() ? switchOrigin : found->source});
        }
      }
      const auto visible = arguments.visible;
      const auto enabled = arguments.enabled;
      const auto classes = arguments.classes;
      const auto tooltip = arguments.tooltip;
      const auto materialized = detail::controlSettingsPresenceSet(arguments.settings);
      std::optional<ControlSettings> bindingSettings;

      if constexpr (std::same_as<T, MaskedInput>) {
        bindingSettings.emplace();
        auto &patch = *bindingSettings;
        const auto &source = arguments.settings;
        patch.mask = source.mask;
        patch.text = source.text;
        patch.editMode = source.editMode;
        patch.readOnly = source.readOnly;
        patch.programmaticChange = source.programmaticChange;
        patch.displayMode = source.displayMode;
        patch.placeholder = source.placeholder;
        patch.history = source.history;
        patch.limits = source.limits;
        patch.origin = source.origin;
        patch.origins = source.origins;
      }

      if constexpr (std::derived_from<T, Slider> || std::same_as<T, SpinBox>) {
        bindingSettings.emplace();
        auto &patch = *bindingSettings;
        const auto &source = arguments.settings;

        patch.value = source.value;
        patch.minimum = source.minimum;
        patch.maximum = source.maximum;
        patch.step = source.step;
        patch.pageSteps = source.pageSteps;
        patch.readOnly = source.readOnly;
        patch.preferredWidth = source.preferredWidth;
        patch.maxPaintCells = source.maxPaintCells;
        patch.sliderSkin = source.sliderSkin;
        if constexpr (std::derived_from<T, Slider>) {
          patch.sliderTrack = source.sliderTrack;
          patch.sliderFill = source.sliderFill;
          patch.sliderThumb = source.sliderThumb;
        }
        if constexpr (std::same_as<T, SpinBox>) {
          patch.text = source.text;
          patch.editMode = source.editMode;
          patch.programmaticChange = source.programmaticChange;
          patch.displayMode = source.displayMode;
          patch.placeholder = source.placeholder;
          patch.history = source.history;
          patch.limits = source.limits;
          patch.origins = source.origins;
        }
        patch.origin = source.origin;
        const std::pair<std::string_view, bool> fields[]{{"value", patch.value.has_value()},
                                                         {"minimum", patch.minimum.has_value()},
                                                         {"maximum", patch.maximum.has_value()},
                                                         {"step", patch.step.has_value()},
                                                         {"pageSteps", patch.pageSteps.has_value()},
                                                         {"readOnly", patch.readOnly.has_value()},
                                                         {"preferredWidth", patch.preferredWidth.has_value()},
                                                         {"maxPaintCells", patch.maxPaintCells.has_value()},
                                                         {"skin", patch.sliderSkin.has_value()},
                                                         {"glyphs.track", patch.sliderTrack.has_value()},
                                                         {"glyphs.fill", patch.sliderFill.has_value()},
                                                         {"glyphs.thumb", patch.sliderThumb.has_value()}};

        for (const auto &[path, present] : fields) {
          if (present) {
            ControlPropertyOrigin origin;
            const auto found = std::ranges::find(source.origins, path, &ControlPropertyOrigin::path);

            origin.path = path;
            origin.source = found == source.origins.end() ? source.origin : found->source;
            auto existing = std::ranges::find(patch.origins, path, &ControlPropertyOrigin::path);
            if (existing == patch.origins.end()) {
              patch.origins.push_back(std::move(origin));
            } else {
              existing->source = origin.source;
            }
          }
        }
      }
      std::optional<ControlSettings> frameSettings;

      if (detail::hasFrameSettings(arguments.settings.frame) && !std::same_as<T, PopupMenu>) {
        if constexpr (!std::derived_from<T, SizedWidget>) {
          return std::unexpected(detail::frameContextError(ControlContextErrorCode::UNSUPPORTED_PROPERTY, "frame"));
        } else {
          frameSettings.emplace();
          frameSettings->frame = arguments.settings.frame;
          frameSettings->origin = arguments.settings.origin;
          frameSettings->origins = arguments.settings.origins;
        }
      }
      [[maybe_unused]] const auto rowHeight = arguments.settings.rowHeight;
      [[maybe_unused]] const auto overscanRows = arguments.settings.overscanRows;
      [[maybe_unused]] const auto maxColumns = arguments.settings.maxColumns;
      [[maybe_unused]] const auto maxPreparedCells = arguments.settings.maxPreparedCells;
      [[maybe_unused]] const auto maxPreparedTextBytes = arguments.settings.maxPreparedTextBytes;
      [[maybe_unused]] const auto mode = arguments.settings.mode;
      [[maybe_unused]] const auto chartGlyphSet = arguments.settings.chartGlyphSet;
      [[maybe_unused]] const auto candleGap = arguments.settings.candleGap;
      [[maybe_unused]] const auto yRange = arguments.settings.yRange;
      std::optional<ControlSettings> semanticSettings;

      if (semantic != detail::ControlFactoryKind::USER) {
        semanticSettings.emplace(arguments.settings);
      }

      const auto radioReadOnly = arguments.settings.readOnly;
      const auto radioInitial = arguments.settings.radioInitial;
      const auto radioSelectionMode = arguments.settings.radioSelectionMode;
      auto id = arguments.id;
      auto recipe = std::expected<Description<T>, ManagedError>(std::invoke(factory, std::move(arguments)));

      if (!recipe) {
        return std::unexpected(recipe.error());
      }

      if constexpr (std::derived_from<T, Slider> || std::same_as<T, SpinBox> || std::same_as<T, MaskedInput>) {
        detail::Access::boundControlSettings(*recipe, std::move(*bindingSettings));
      }

      if constexpr (std::same_as<T, Switch>) {
        detail::Access::switchSettings(*recipe, ControlSettings{.state = switchState,
                                                                .cycle = switchCycle,
                                                                .readOnly = switchReadOnly,
                                                                .origin = switchOrigin,
                                                                .origins = std::move(switchOrigins)});
      }

      if constexpr (std::same_as<T, RadioGroup>) {
        (void)std::move(*recipe).settings(ControlSettings{
          .readOnly = radioReadOnly, .radioInitial = radioInitial, .radioSelectionMode = radioSelectionMode});
      }
      if (semanticSettings) {
        auto staged = detail::Access::messageSource(*recipe, *semanticSettings, materialized, semantic);

        if (!staged) {
          return std::unexpected(staged.error());
        }
      }

      if (frameSettings) {
        detail::Access::frameSettings(*recipe, *frameSettings);
      }

      detail::Access::preparedControlPresence(*recipe, materialized);

      // Only exact data families consume these literals; old text metadata remains factory-owned.
      if constexpr (detail::IsVirtualList<T>::value || detail::IsVirtualTable<T>::value) {
        if (rowHeight) {
          (void)std::move(*recipe).rowHeight(*rowHeight);
        }

        if (overscanRows) {
          (void)std::move(*recipe).overscanRows(*overscanRows);
        }
      }

      if constexpr (detail::IsVirtualTable<T>::value) {
        if (maxColumns) {
          (void)std::move(*recipe).maxColumns(*maxColumns);
        }

        if (maxPreparedCells) {
          (void)std::move(*recipe).maxPreparedCells(*maxPreparedCells);
        }

        if (maxPreparedTextBytes) {
          (void)std::move(*recipe).maxPreparedTextBytes(*maxPreparedTextBytes);
        }
      }

      if constexpr (detail::IsChart<T>::value) {
        detail::Access::chartSettings(
          *recipe, {.mode = mode, .chartGlyphSet = chartGlyphSet, .candleGap = candleGap, .yRange = yRange});
      }

      if (tooltip) {
        (void)std::move(*recipe).tooltip(*tooltip);
      }

      if (visible) {
        (void)std::move(*recipe).visible(*visible);
      }

      if (enabled) {
        (void)std::move(*recipe).enabled(*enabled);
      }

      if (classes) {
        (void)std::move(*recipe).classes(*classes);
      }

      if (!id.empty()) {
        (void)std::move(*recipe).id(id);
      }

      if constexpr (std::derived_from<T, SizedWidget>) {
        // Native semantic Notifications applies these precharged leaves through its actual resolved Overlay once.
        if (semantic != detail::ControlFactoryKind::NOTIFICATION_BINDING) {
          detail::Access::sizingSettings(*recipe, sizing);
        }
      }

      return detail::Access::erase(std::move(*recipe));
    };

    return entry;
  }

  std::expected<void, SceneResourceErrorCode> insert(Entry entry);
  std::vector<Entry> entries_ = std::vector<Entry>(0);
};

/** @brief Explicit resource-loader configuration; no process-global registry or locale.
 * Configure without concurrent access, then transfer/copy into a scene on its UI thread.
 * Factories own their captures; referenced services must outlive synchronous prepare.
 * Copies retain the first fluent registration failure; checked registry.add failures are independent.
 */
struct SceneResourceOptions {
  SceneResourceRegistry registry{};                 ///< Owning copied/moved typed allowlist and factory captures.
  TextResolver resolver{};                          ///< Existing owning synchronous i18n adapter, used only at prepare.
  SceneResourceLimits limits{};                     ///< Finite parser bounds, independent of managed/tree limits.
  detail::ResourceRegistrationState registration{}; ///< Internal sticky failure; not a configuration/reset API.
  SceneResourceFormat format{
    SceneResourceFormat::LEGACY};           ///< Explicit grammar; ordinary resources retain their syntax.
  std::optional<ControlContext> controls{}; ///< Local immutable snapshot; absent inherits the containing scene context.

  /** @brief Bind a horizontal menu and retain the first checked registration failure.
   * @param name Unique owning registry name. @param reference Unified observing bar slot.
   * @param groups Code-owned structural graph copied within the checked boundary.
   * @param options Immutable finite configuration borrowed only during this call.
   * @return This configuration. Registration/capture allocation uses NO_MEMORY; other
   * exceptions use FACTORY/CALLBACK_FAILED. Caller argument evaluation may still throw.
   * A sticky failure prevents subsequent factories, file reads and terminal entry.
   */
  SceneResourceOptions &menuBar(std::string_view name, Ref<MenuBar> reference, std::span<const PopupEntry> groups,
                                const MenuBarOptions &options = {}) & noexcept {
    if (registration.failure_) {
      return *this;
    }
    try {
      const auto added = registry.menuBar(name, std::move(reference), groups, options);
      if (!added) {
        auto cause = TreeError::INVALID_ARGUMENT;

        switch (added.error()) {
        case SceneResourceErrorCode::NO_MEMORY:
          cause = TreeError::NO_MEMORY;
          break;
        case SceneResourceErrorCode::NODE_LIMIT:
          cause = TreeError::NODE_LIMIT;
          break;
        case SceneResourceErrorCode::DEPTH_LIMIT:
          cause = TreeError::DEPTH_LIMIT;
          break;
        default:
          break;
        }

        registration.failure_ = std::pair{added.error(), cause};
      }
    } catch (const std::bad_alloc &) {
      registration.failure_ = std::pair{SceneResourceErrorCode::NO_MEMORY, TreeError::NO_MEMORY};
    } catch (...) {
      registration.failure_ = std::pair{SceneResourceErrorCode::FACTORY, TreeError::CALLBACK_FAILED};
    }
    return *this;
  }

  /** @copydoc menuBar(std::string_view, Ref<MenuBar>, std::span<const PopupEntry>, const MenuBarOptions &) & */
  SceneResourceOptions &menuBar(std::string_view name, Ref<MenuBar> reference, std::initializer_list<PopupEntry> groups,
                                const MenuBarOptions &options = {}) & noexcept {
    return menuBar(name, std::move(reference), std::span(groups.begin(), groups.size()), options);
  }

  /** @brief Bind a horizontal menu on a temporary configuration without copying the registry.
   * @param name Unique owning registry name. @param reference Observing bar slot.
   * @param groups Code-owned structural graph copied now. @param options Borrowed immutable settings.
   * @return This rvalue with the same sticky checked-error contract as the lvalue overload.
   */
  SceneResourceOptions &&menuBar(std::string_view name, Ref<MenuBar> reference, std::span<const PopupEntry> groups,
                                 const MenuBarOptions &options = {}) && noexcept {
    menuBar(name, std::move(reference), groups, options);
    return std::move(*this);
  }

  /** @copydoc menuBar(std::string_view, Ref<MenuBar>, std::span<const PopupEntry>, const MenuBarOptions &) && */
  SceneResourceOptions &&menuBar(std::string_view name, Ref<MenuBar> reference,
                                 std::initializer_list<PopupEntry> groups,
                                 const MenuBarOptions &options = {}) && noexcept {
    menuBar(name, std::move(reference), std::span(groups.begin(), groups.size()), options);
    return std::move(*this);
  }

  /** @brief Bind a loaded popup and retain the first registration failure for checked prepare/runApp.
   * @param name Unique case-sensitive resource type name copied now.
   * @param reference Observing popup slot, bound when the resource mounts.
   * @param entries Owning code-defined action tree copied now; no ActionRefs are deserialized.
   * @param options Finite popup budgets and caps, borrowed only during this call;
   * the registry copies them inside the checked exception boundary.
   * @return This configuration for chaining. The first failure stops later fluent registrations
   * and rejects prepare before file reads, parsing, resolvers, factories or terminal entry.
   * Internal allocation/capture exceptions become NO_MEMORY/CALLBACK_FAILED; caller argument
   * evaluation and construction/copying of the options or scene may still throw.
   */
  SceneResourceOptions &popupMenu(std::string_view name, Ref<PopupMenu> reference,
                                  std::initializer_list<PopupEntry> entries,
                                  const PopupMenuOptions &options = {}) & noexcept {
    if (registration.failure_) {
      return *this;
    }

    try {
      const auto added = registry.popupMenu(name, reference, entries, options);

      if (!added) {
        registration.failure_ =
          std::pair{added.error(), added.error() == SceneResourceErrorCode::NO_MEMORY ? TreeError::NO_MEMORY
                                                                                      : TreeError::INVALID_ARGUMENT};
      }
    } catch (const std::bad_alloc &) {
      registration.failure_ = std::pair{SceneResourceErrorCode::NO_MEMORY, TreeError::NO_MEMORY};
    } catch (...) {
      registration.failure_ = std::pair{SceneResourceErrorCode::FACTORY, TreeError::CALLBACK_FAILED};
    }

    return *this;
  }

  /** @brief Bind a loaded popup on a temporary without copying existing adapters.
   * @param name Unique owning resource type name. @param reference Observing popup slot.
   * @param entries Code-owned action tree copied now. @param options Popup settings borrowed only now; copied inside
   * the checked boundary.
   * @return This rvalue, with the same sticky checked-error contract as the lvalue overload.
   */
  SceneResourceOptions &&popupMenu(std::string_view name, Ref<PopupMenu> reference,
                                   std::initializer_list<PopupEntry> entries,
                                   const PopupMenuOptions &options = {}) && noexcept {
    popupMenu(name, reference, entries, options);

    return std::move(*this);
  }

  /** @brief Register a typed resource control and retain the first failure for checked prepare/runApp.
   * @tparam T Public Widget subtype returned by the factory, including final types.
   * @tparam Factory Copyable callable accepting owning SceneResourceArguments and returning
   * Description<T> or exactly expected<Description<T>, ManagedError>.
   * @param name Case-sensitive ASCII identifier copied now, unique including builtin names.
   * @param factory Owning adapter copied/moved now and invoked at prepare after validation.
   * Borrowed captures must outlive prepare; no factory is invoked during registration.
   * @param children Whether this type accepts resource child nodes; defaults to a leaf.
   * @return This same configuration for chaining. The first failure stops later fluent registrations
   * and rejects prepare before file reads, parsing, resolvers, factories or terminal entry.
   * Internal allocation/capture exceptions become NO_MEMORY/CALLBACK_FAILED; caller argument
   * evaluation and construction/copying of the options or scene may still throw.
   */
  template <class T, class Factory>
    requires detail::ResourceFactory<T, std::decay_t<Factory>>
  SceneResourceOptions &control(std::string_view name, Factory &&factory, bool children = false) & noexcept {
    if (registration.failure_) {
      return *this;
    }

    try {
      const auto added = registry.add<T>(name, std::forward<Factory>(factory), children);

      if (!added) {
        registration.failure_ = std::pair{added.error(), TreeError::INVALID_ARGUMENT};
      }
    } catch (const std::bad_alloc &) {
      registration.failure_ = std::pair{SceneResourceErrorCode::NO_MEMORY, TreeError::NO_MEMORY};
    } catch (...) {
      registration.failure_ = std::pair{SceneResourceErrorCode::FACTORY, TreeError::CALLBACK_FAILED};
    }

    return *this;
  }

  /** @brief Select a finite native composite schema and collect registration failure for prepare/runApp.
   * @tparam T Factory widget result. @tparam Factory Existing owning resource callable.
   * @tparam Schema Exactly the canonical metadata span; no span is retained.
   * @param name Unique owning registry name. @param factory Real native MessageBox or Notifications recipe factory.
   * @param schema Complete canonical native composite vocabulary, checked immediately by content.
   * @return This configuration; the existing first-error and exception boundary is preserved.
   */
  template <class T, class Factory, class Schema>
    requires detail::ResourceFactory<T, std::decay_t<Factory>> &&
             std::same_as<std::remove_cvref_t<Schema>, std::span<const ControlPropertyDescriptor>>
  SceneResourceOptions &control(std::string_view name, Factory &&factory, Schema &&schema) & noexcept {
    if (registration.failure_) {
      return *this;
    }

    try {
      const auto added = registry.add<T>(name, std::forward<Factory>(factory), std::forward<Schema>(schema));

      if (!added) {
        registration.failure_ = std::pair{added.error(), TreeError::INVALID_ARGUMENT};
      }
    } catch (const std::bad_alloc &) {
      registration.failure_ = std::pair{SceneResourceErrorCode::NO_MEMORY, TreeError::NO_MEMORY};
    } catch (...) {
      registration.failure_ = std::pair{SceneResourceErrorCode::FACTORY, TreeError::CALLBACK_FAILED};
    }

    return *this;
  }

  /** @brief Select the finite native composite schema on a temporary without adapter copies.
   * @tparam T Factory widget result. @tparam Factory Existing resource callable. @tparam Schema Canonical span.
   * @param name Unique owning name. @param factory Owning actual native composite recipe producer.
   * @param schema Complete metadata read only now. @return This rvalue, with the same sticky error boundary.
   */
  template <class T, class Factory, class Schema>
    requires detail::ResourceFactory<T, std::decay_t<Factory>> &&
             std::same_as<std::remove_cvref_t<Schema>, std::span<const ControlPropertyDescriptor>>
  SceneResourceOptions &&control(std::string_view name, Factory &&factory, Schema &&schema) && noexcept {
    control<T>(name, std::forward<Factory>(factory), std::forward<Schema>(schema));

    return std::move(*this);
  }

  /** @brief Register on a temporary without copying its existing adapters.
   * @tparam T Public Widget subtype returned by the factory.
   * @tparam Factory Copyable typed recipe factory, as in the lvalue overload.
   * @param name Unique case-sensitive ASCII identifier copied now.
   * @param factory Owning callable transferred into the registry; borrows outlive prepare.
   * @param children Whether resource child nodes are allowed.
   * @return This configuration as an rvalue, with the same sticky checked-error contract.
   */
  template <class T, class Factory>
    requires detail::ResourceFactory<T, std::decay_t<Factory>>
  SceneResourceOptions &&control(std::string_view name, Factory &&factory, bool children = false) && noexcept {
    control<T>(name, std::forward<Factory>(factory), children);

    return std::move(*this);
  }
};

/** @brief Explicit owning file source; ordinary strings always denote source text. */
struct SceneResourceFile {
  std::filesystem::path path; ///< File read once at prepare; relative paths use the then-current working directory.
};

/** @brief Copy resource text into an existing consuming Description recipe.
 * @param source UTF-8 bytes copied now, parsed only when the recipe mounts.
 * @param options Owning typed registry, resolver and finite resource budgets.
 * @return Lazy Description sharing its parent's existing mount transaction and rollback.
 * Use inside a scene factory to capture newly created managed models in custom factories.
 * Allocation during recipe construction may throw; checked mount retains typed resource errors.
 */
Description<Widget> resource(std::string_view source, SceneResourceOptions options = {});

/** @brief Own an explicit file source as an ordinary consuming Description recipe.
 * @param source Owning path read once when the recipe mounts, before terminal open in a lazy Scene.
 * @param options Owning allowlist, resolver and finite parser budgets.
 * @return Lazy recipe sharing the enclosing transaction; file/parser failures create no resource nodes.
 * Construction may throw on allocation. No file watching or additional lifecycle is introduced.
 */
Description<Widget> resource(SceneResourceFile source, SceneResourceOptions options = {});

/** @brief Copy a resource string into the existing lazy scene facade.
 * @param source UTF-8 resource bytes copied now; no source view survives this call.
 * @param resource Owning registry, resolver and parser budgets consumed by the lazy recipe.
 * @param options Existing application/managed/facade policies, unchanged.
 * @param origin Construction site retained in checked diagnostics.
 * @return Lazy UI-affine scene; parse/schema/text/factory failures are ManagedError at prepare,
 * before opening a terminal. Construction/capture allocation may throw. Syntax is documented
 * in the scene-loading guide; this API executes no C++, PSS or arbitrary expressions.
 */
Scene scene(std::string_view source, SceneResourceOptions resource = {}, SceneOptions options = {},
            std::source_location origin = std::source_location::current());

/** @brief Read a bounded UTF-8 resource file at the existing prepare boundary.
 * @param source Owning explicit filesystem source, read once without changing the file.
 * @param resource Owning registry, resolver and finite budgets.
 * @param options Existing scene policies.
 * @param origin Construction site retained in checked diagnostics.
 * @return Lazy facade; open/read/parser failures retain typed resource position and OS error
 * before terminal open. Construction/capture allocation may throw; file bytes never escape as views.
 */
Scene scene(SceneResourceFile source, SceneResourceOptions resource = {}, SceneOptions options = {},
            std::source_location origin = std::source_location::current());
} // namespace portals::ui
