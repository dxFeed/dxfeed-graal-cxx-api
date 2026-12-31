// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/data_presentation.hpp>

#include <portals/application.hpp>
#include <portals/collection.hpp>
#include <portals/detail/managed_origin.hpp>
#include <portals/detail/setup_failure.hpp>
#include <portals/dialog.hpp>
#include <portals/editor_command.hpp>
#include <portals/key_binding.hpp>
#include <portals/line_edit.hpp>
#include <portals/log_navigation.hpp>
#include <portals/log_view.hpp>
#include <portals/managed_diagnostics.hpp>
#include <portals/managed_model.hpp>
#include <portals/managed_navigation.hpp>
#include <portals/masked_input.hpp>
#include <portals/password.hpp>
#include <portals/primitives.hpp>
#include <portals/radio_group.hpp>
#include <portals/scroll_controls.hpp>
#include <portals/slider.hpp>
#include <portals/spin_box.hpp>
#include <portals/spinner.hpp>
#include <portals/status_bar.hpp>
#include <portals/style.hpp>
#include <portals/style_source.hpp>
#include <portals/text_transform.hpp>
#include <portals/toast.hpp>
#include <portals/tooltip.hpp>
#include <portals/virtual_preparation.hpp>

#include <array>
#include <ranges>

namespace portals {

class ManagedScene;
class Grid;
enum class MessageChoice;

/** @brief Exact scene access failure or owning table preparation/provider failure. */
using VisibleModelError = std::variant<ManagedError, VisibleModelReadError>;

namespace ui {
class LogSource;
}

namespace ui::detail {
struct Access;
struct RefAccess;
struct MenuBarAccess;
struct MenuBarRecord;
struct SceneAccess;
struct ClickAccess;
struct EditorEventAccess;
struct ChangeAccess;
struct NamedAccess;
struct LayoutAccess;
struct MessageAccess;
struct KeyHelpAccess;
struct ThemeSelectionAccess;
struct ThemeSelectorAccess;
struct ActionAccess;
struct ActionStore;
struct ActionRegistry;
struct AsyncAccess;
struct MountContext;

/// @cond INTERNAL
inline constexpr char PREPARED_CAPTION_TYPE{};

// A linked construction scope classifies cold declarations by where they are
// created, rather than by whichever row happens to resolve them first.
struct RowDeclarationOriginScope {
  explicit RowDeclarationOriginScope(std::shared_ptr<portals::detail::ManagedOrigin> value = {})
      : origin(std::move(value)), previous(current) {
    current = this;
  }

  ~RowDeclarationOriginScope() {
    current = previous;
  }

  RowDeclarationOriginScope(const RowDeclarationOriginScope &) = delete;
  std::shared_ptr<portals::detail::ManagedOrigin> origin;
  RowDeclarationOriginScope *previous{};
  static inline thread_local RowDeclarationOriginScope *current{};
};

struct PreparedCaptionSource {
  virtual ~PreparedCaptionSource() = default;
  virtual std::expected<std::shared_ptr<const PropertyChange<std::string>>, TreeError> snapshot() = 0;
};

struct ValueCaptionBinding {
  using Bind = std::function<std::expected<void, ManagedError>(ManagedScene &, std::shared_ptr<void>, MountContext &,
                                                               const void *)>;
  const void *type{};
  std::shared_ptr<void> source;
  std::shared_ptr<const Bind> bind;
  std::shared_ptr<void> graph;
  std::shared_ptr<ValueCaptionBinding> retiredNext;
};

/// @endcond

/// @cond INTERNAL
struct RowAccess;

struct SceneActivity {
  virtual ~SceneActivity() = default;
  virtual bool active() const noexcept = 0;
  virtual void service() noexcept = 0;

  virtual void prepared() noexcept {
  }

  virtual std::expected<bool, TreeError> input(const InputEvent &) {
    return false;
  }

  virtual std::expected<void, ManagedError> commitPopup() {
    return {};
  }

  virtual std::expected<void, ManagedError> dismissPopup() {
    return {};
  }

  virtual void retire() noexcept {
  }

  virtual bool tryRetire() noexcept {
    retire();
    return true;
  }

  virtual void wakePopup() noexcept {
  }

  virtual void cancel() noexcept = 0;

  // An activity can need layout snapshots without mounting a model-backed row host.
  virtual bool requiresPreparedLayout() const noexcept {
    return false;
  }

  // Capture-driven activities opt into the existing native pointer-motion profile.
  virtual bool requiresPointerMotion() const noexcept {
    return false;
  }

  virtual void layoutPrepared(const LayoutSnapshot &) noexcept {
  }

  virtual void layoutCompleted() noexcept {
  }
};
/// @endcond
class SetupFailureTicket;
} // namespace ui::detail

namespace ui {
class ActionRef;
class TextSource;
class ThemeChoice;
class ThemeSelectionRef;
struct ThemeSelectionOptions;
struct ThemeSelectionSnapshot;
} // namespace ui

namespace ui::detail {
std::expected<void, ManagedError> attachAction(ManagedScene &, const ActionRef &);
std::expected<void, ManagedError> attachActionButton(ManagedScene &, Node<Button>, const ActionRef &);
} // namespace ui::detail

namespace style::ct::detail {
struct Access;
} // namespace style::ct::detail

namespace detail {
struct ModelViewCheckpoint;
struct ModelViewRestoreState;
struct ModelRestoreChannels;
struct PreparedModelViewChange;
class ModelViewHistory;
struct ManagedScrollState;
struct ScrollIntentRecord;
struct ManagedScrollTestAccess;
struct DialogHostRecord;
struct DialogRecord;
struct PassiveDialogGeometry;
struct MessageRecord;
struct MessageRequest;
struct NotificationRecord;
struct ToastCandidate;
struct ToastTimerMarker;
struct ToastPayload;
struct KeyHelpRecord;
struct ThemeSelectionRecord;
struct ThemeSelectorRecord;
struct ManagedSliderRecord;
struct ManagedSpinBoxRecord;
enum class ThemeSelectorCommand;
enum class ThemeSelectionCommand;
template <class T> inline constexpr bool IS_MANAGED_TREE_RESULT = false;
template <class Value> inline constexpr bool IS_MANAGED_TREE_RESULT<std::expected<Value, TreeError>> = true;

/** @brief Exact checked TreeError result, including owning success values.
 * @tparam T Exact callback result type; unrelated error types are not adapted.
 */
template <class T>
concept ManagedTreeResult = IS_MANAGED_TREE_RESULT<T>;

/** @brief Accepted compact callback results; command receipts retain exact reporting provenance.
 * @tparam T Exact callback result type.
 */
template <class T>
concept ManagedActionResult = std::same_as<T, void> || ManagedTreeResult<T> || std::same_as<T, EditorCommandResult> ||
                              std::same_as<T, std::expected<void, ManagedError>>;

/** @brief Ignore a successful payload and destroy it before leaving the entered callback scope.
 * @tparam Callback Callable returning void or an exact checked TreeError result.
 * @tparam Args Borrowed invocation argument types.
 * @param callback Entered user action; exceptions retain the caller's existing handling.
 * @param args Arguments forwarded for this synchronous invocation only.
 * @return Success or the unchanged TreeError; a false bool payload is still success.
 */
template <class Callback, class... Args>
  requires(std::same_as<std::invoke_result_t<Callback &, Args...>, void> ||
           ManagedTreeResult<std::invoke_result_t<Callback &, Args...>>)
std::expected<void, TreeError> invokeIgnoringValue(Callback &callback, Args &&...args) {
  if constexpr (std::same_as<std::invoke_result_t<Callback &, Args...>, void>) {
    std::invoke(callback, std::forward<Args>(args)...);
  } else {
    auto result = std::invoke(callback, std::forward<Args>(args)...);

    if (!result) {
      return std::unexpected(result.error());
    }
  }

  return {};
}

/** @brief A compact action optionally receives owning event parameters.
 * @tparam Callback Copyable callable owned by a managed registration.
 * @tparam Event Event type borrowed for an admitted call only.
 */
template <class Callback, class Event>
concept ManagedAction = requires(Callback &action, const Event &event) {
  { action(event) } -> ManagedActionResult;
} || requires(Callback &action) {
  { action() } -> ManagedActionResult;
};

/** @brief Recognize a checkbox value invocation with a supported result.
 * @tparam Callback Copyable action; generic bodies must accept both bool and CheckState.
 * @tparam T Actual checkbox model value, never converted by the adapter.
 */
template <class Callback, class T>
concept ChangeValueAction = requires(Callback &action, const T &value) {
  { action(value) } -> ManagedActionResult;
};

/** @brief Admitted value callbacks take precedence over exact owning commit receipts.
 * @tparam Callback Copyable value or receipt action.
 * @tparam T Actual checkbox model value.
 */
template <class Callback, class T>
concept ChangeAction = ChangeValueAction<Callback, T> || (!ChangeValueAction<Callback, T> &&
                                                          requires(Callback &action, const PropertyUpdate<T> &receipt) {
                                                            { action(receipt) } -> ManagedActionResult;
                                                          });

/** @brief Recognize only the supported checked transform result.
 * @tparam T Exact normalized transform result type.
 */
template <class T> inline constexpr bool IS_DERIVED_EXPECTED = false;
template <class T> inline constexpr bool IS_DERIVED_EXPECTED<std::expected<T, TreeError>> = true;
/** @brief Keep unrelated expected error types out of the owning-value overload.
 * @tparam T Exact normalized transform result type.
 */
template <class T> inline constexpr bool IS_UNSUPPORTED_DERIVED_EXPECTED = false;
template <class T, class E>
inline constexpr bool IS_UNSUPPORTED_DERIVED_EXPECTED<std::expected<T, E>> = !std::same_as<E, TreeError>;

/** @brief Unwrap the supported checked transform result without constructing an output.
 * @tparam T Normalized owning result or expected with TreeError.
 */
template <class T> struct DerivedValue {
  /// @brief Owning output type.
  using Type = T;
};

/** @brief Successful owning payload of a checked computation.
 * @tparam T Owning output type, without requiring a default constructor.
 */
template <class T> struct DerivedValue<std::expected<T, TreeError>> {
  /// @brief Owning successful payload type.
  using Type = T;
};
/** @brief Identify common borrowed outputs that cannot own their callback input.
 * @tparam T Normalized computed value type.
 */
template <class T> inline constexpr bool IS_BORROWED_DERIVED_VALUE = false;
template <class Char, class Traits>
inline constexpr bool IS_BORROWED_DERIVED_VALUE<std::basic_string_view<Char, Traits>> = true;
template <class T, std::size_t Extent> inline constexpr bool IS_BORROWED_DERIVED_VALUE<std::span<T, Extent>> = true;
template <class T> inline constexpr bool IS_BORROWED_DERIVED_VALUE<std::reference_wrapper<T>> = true;

/** @brief Owning payload type of one pure managed computation.
 * @tparam Callback Callable invoked with const In&.
 * @tparam In Declared owning input type.
 */
template <class Callback, class In>
using DerivedOutput = typename DerivedValue<std::remove_cvref_t<std::invoke_result_t<Callback &, const In &>>>::Type;

/** @brief Reject known borrowed outputs; arbitrary user values still satisfy Property's owning contract.
 * @tparam Callback Owning synchronous computation taking the declared input by const reference.
 * @tparam In Equality-comparable source value retained for one call.
 */
template <class Callback, class In>
concept ManagedDerivation =
  std::copy_constructible<std::decay_t<Callback>> && std::invocable<Callback &, const In &> &&
  std::equality_comparable<DerivedOutput<Callback, In>> &&
  std::constructible_from<DerivedOutput<Callback, In>, DerivedOutput<Callback, In> &&> &&
  (!std::is_reference_v<std::invoke_result_t<Callback &, const In &>>) &&
  (!IS_UNSUPPORTED_DERIVED_EXPECTED<std::remove_cvref_t<std::invoke_result_t<Callback &, const In &>>>) &&
  (!std::is_pointer_v<DerivedOutput<Callback, In>>) && (!IS_BORROWED_DERIVED_VALUE<DerivedOutput<Callback, In>>) &&
  (!std::ranges::view<DerivedOutput<Callback, In>>);
} // namespace detail

/** @brief Owning, copyable custom input adapter; arguments are borrowed for one invocation.
 * @tparam T Concrete Widget subtype, including final types.
 */
template <class T>
using ManagedEventHandler = std::function<std::expected<EventReply, TreeError>(T &, const RoutedEvent &)>;

/** @brief Owning, copyable custom presentation adapter at the dirty-frame boundary.
 * @tparam T Concrete Widget subtype, borrowed only during the invocation.
 */
template <class T> using ManagedPrepareHandler = std::function<std::expected<void, TreeError>(T &, Node<Widget>)>;

/** @brief Finite managed bookkeeping budgets, independent of the existing tree/queue limits. */
struct ManagedOptions {
  std::size_t maxNodes{4096}; ///< Maximum retained entries, including removals pending next preparation.
  std::size_t maxStates{
    256}; ///< Maximum scene-owned properties; retired row scopes and private text adapters release their slots.
  std::size_t maxModels{64};               ///< Maximum scene-owned models; retired row scopes release their slots.
  ManagedDiagnosticOptions diagnostics{};  ///< Positive limits for error history and owning causal traces.
  std::size_t maxKeyHandlers{64};          ///< Positive maximum owning onKey registrations; onInput resets the count.
  std::size_t maxClickHandlers{256};       ///< Positive maximum retained pipe click callbacks across the scene.
  std::size_t maxClickHandlersPerNode{64}; ///< Positive maximum pipe click callbacks for one button.
  SchedulerTime keySequenceTimeout{1000};  ///< Positive inactivity timeout between sequence strokes, in milliseconds.
  std::size_t maxLayoutHandlers{256}; ///< Positive maximum scene-owned geometry observers; scheduler limits apply too.
  std::size_t maxLayoutPublicationRetries{
    3};                                ///< Positive queue-full attempt cap before one typed rejection and cancellation.
  std::size_t maxObservers{256};       ///< Positive scene-owned state observer limit.
  std::size_t maxObserversPerNode{64}; ///< Positive state observer limit per receiving node.
  std::size_t maxObserverRecoveryPasses{16};  ///< Positive dirty-prepare convergence bound.
  std::size_t maxMessageRequests{32};         ///< Positive cap including reservations and retired undelivered requests.
  std::size_t maxKeyLabelBytes{512};          ///< Positive input and resolved label byte cap.
  std::size_t maxKeyDescriptionBytes{2048};   ///< Positive input and resolved description byte cap.
  std::size_t maxKeyProjectionBytes{1048576}; ///< Positive aggregate logical projection payload budget.
  KeyCapabilities keyCapabilities{};          ///< Explicit native phase knowledge; UNKNOWN remains routable.
  std::size_t maxEditingHandlers{256};        ///< Positive maximum retained callbacks across both editor event kinds.
  std::size_t maxEditingHandlersPerNode{64};  ///< Positive combined callback maximum for one editor.
  std::size_t maxChangeHandlers{256};         ///< Positive maximum retained checkbox change callbacks.
  std::size_t maxChangeHandlersPerNode{64};   ///< Positive maximum change callbacks for one checkbox.
};

/** @brief Weak UI handle to a scene-owned Property, never an owning alias.
 * Copies and destruction of the handle are thread independent. Operations check the
 * captured UI identity before locking the property. Immutable snapshots follow Property's
 * transfer requirements. The Application must outlive the scene, but not this weak handle.
 * @tparam T Equality-comparable, transitively owning value satisfying Property<T>'s contract.
 */
template <std::equality_comparable T> class ManagedState {
public:
  /** @brief Construct an empty handle; operations return CLOSED. */
  ManagedState() = default;

  /** @param value Candidate copied by Property after validation.
   * @return Original commit/delivery receipt, WRONG_THREAD, CLOSED, or Property's error.
   */
  std::expected<PropertyUpdate<T>, TreeError> set(const T &value) const {
    ui::detail::SetupFailurePause setup(facade_);
    ui::detail::CurrentSceneScope mask;
    auto model = lock();
    ui::detail::CurrentSceneScope current(facade_);

    return model ? (*model)->set(value) : std::unexpected(model.error());
  }

  /** @param value Candidate moved by Property after validation.
   * @return Original commit/delivery receipt, WRONG_THREAD, CLOSED, or Property's error.
   */
  std::expected<PropertyUpdate<T>, TreeError> set(T &&value) const {
    ui::detail::SetupFailurePause setup(facade_);
    ui::detail::CurrentSceneScope mask;
    auto model = lock();
    ui::detail::CurrentSceneScope current(facade_);

    return model ? (*model)->set(std::move(value)) : std::unexpected(model.error());
  }

  /** @return Owning immutable snapshot, WRONG_THREAD, or CLOSED after owner destruction.
   * A stopped scene retains its properties until destruction, allowing a final snapshot.
   */
  std::expected<std::shared_ptr<const PropertyChange<T>>, TreeError> snapshot() const {
    auto model = lock();

    return model ? (*model)->snapshot() : std::unexpected(model.error());
  }

private:
  friend class ManagedScene;
  friend class NumericState;
  friend struct ui::detail::Access;
  friend struct ui::detail::RowAccess;
  friend struct detail::ManagedNavigationRecord;

  std::expected<std::shared_ptr<Property<T>>, TreeError> lock() const {
    if (owner_ != std::thread::id{} && owner_ != std::this_thread::get_id()) {
      return std::unexpected(TreeError::WRONG_THREAD);
    }

    if (lifetime_.expired()) {
      return std::unexpected(TreeError::CLOSED);
    }

    if (origin_) {
      auto live = origin_->check();

      if (!live) {
        return std::unexpected(live.error());
      }
    }

    auto model = model_.lock();

    if (!model) {
      return std::unexpected(TreeError::CLOSED);
    }

    return model;
  }

  std::weak_ptr<Property<T>> model_;
  std::weak_ptr<ui::detail::SceneAnchor> facade_;
  std::weak_ptr<const void> lifetime_;
  std::thread::id owner_{};
  NodeId scene_{};
  std::shared_ptr<detail::ManagedOrigin> origin_;
  // Scheduling provenance never participates in source lifetime checks.
  std::weak_ptr<detail::ManagedOrigin> recoveryOrigin_;
};

/** @brief Weak checked numeric source over the existing scene-owned Property runtime.
 * Copies own no scene/widget. All reads and writes are UI-affine; saved snapshots are independent.
 */
class NumericState {
public:
  /** @brief Create an empty handle whose operations return CLOSED. */
  NumericState() = default;

  /** @return Owning immutable value/range/revision or the original typed access failure. */
  std::expected<std::shared_ptr<const PropertyChange<NumericValue>>, ManagedError> snapshot() const;

  /** @param candidate Finite in-range value, never rounded to the user step grid.
   * @return Exact Property receipt or typed numeric/access failure without a commit.
   */
  std::expected<PropertyUpdate<NumericValue>, ManagedError> set(double candidate) const;

  /** @param initial Explicit new finite value in the complete new range; never clamped.
   * @param range Ordered finite bounds and positive representable user increment.
   * @return Exact atomic value/range receipt or typed failure leaving the whole source unchanged.
   */
  std::expected<PropertyUpdate<NumericValue>, ManagedError> configure(double initial, NumericRange range) const;

private:
  friend class ManagedScene;

  explicit NumericState(ManagedState<NumericValue> state) : state_(std::move(state)) {
  }

  ManagedState<NumericValue> state_;
};

/** @brief Read-only weak scene-owned derived value; no writable alias or subscription escapes.
 * @tparam T Equality-comparable, transitively owning immutable Property value.
 * Ordinary derived snapshots remain readable after close until scene destruction, matching ManagedState.
 * liveText sources additionally validate their original UI identity: removal is STALE_NODE and close is CLOSED.
 */
template <std::equality_comparable T> class ManagedSource {
public:
  /** @brief Construct an empty source whose operations return CLOSED. */
  ManagedSource() = default;

  /** @return Independent immutable value/revision owner, WRONG_THREAD, or CLOSED after owner destruction.
   * A liveText source also returns STALE_NODE after origin removal and CLOSED after scene close.
   */
  std::expected<std::shared_ptr<const PropertyChange<T>>, TreeError> snapshot() const {
    return state_.snapshot();
  }

private:
  friend class ManagedScene;
  friend class ManagedNavigation;
  friend struct ui::detail::Access;

  explicit ManagedSource(ManagedState<T> state) : state_(std::move(state)) {
  }

  ManagedState<T> state_;
};

/// @cond INTERNAL
namespace detail {
template <class Source> struct CollectionSource;

template <class T>
  requires std::copy_constructible<T> && std::equality_comparable<T>
struct CollectionSource<ManagedSource<RowCollection<T>>> {
  using Row = T;
};

template <class Source>
concept ManagedCollectionSource = requires { typename CollectionSource<std::remove_cvref_t<Source>>::Row; };
} // namespace detail

/// @endcond

/** @brief Additive lifecycle owner over one existing Application subtree.
 * UI affine and nonmovable. Application/tree/router/scheduler must outlive this owner.
 * Destroy outside callbacks and tree frames; self/ancestor node removal in callbacks is
 * supported. Standard controls retain their existing binding and LineEdit semantics.
 * Use run() to preserve detailed managed failures alongside runner and restoration errors.
 * No raw owning Property or individual binding token escapes this owner.
 */
class ManagedScene final : public ApplicationScene {
public:
  /** @param app Borrowed existing runtime, used exclusively by this scene during run.
   * @param options Positive limits on managed entries and state ownership.
   * @return Owner of a newly mounted plain subtree, or typed allocation/mount error.
   */
  static std::expected<std::unique_ptr<ManagedScene>, ManagedError> create(Application &app,
                                                                           ManagedOptions options = {});

  /** @brief Retire bindings and the owned subtree on UI; wrong-thread/frame destruction terminates. */
  ~ManagedScene();
  ManagedScene(const ManagedScene &) = delete;
  ManagedScene &operator=(const ManagedScene &) = delete;

  /** @return Observing subtree root; put a Row/Column/custom layout below it. */
  Node<Widget> root() const noexcept {
    return root_;
  }

  /** @return Immutable text width policy shared with the borrowed Application. */
  WidthPolicy widthPolicy() const noexcept {
    return app_.widthPolicy();
  }

  /** @brief Attach a readonly node-scoped source to a published caption, draft or accepted editor value.
   * @param source Weak text identity belonging to this scene; unpublished references return CLOSED.
   * @param options Positive Property observer capacity; sharing requires identical admitted options.
   * @param origin Registration site retained on capture failures.
   * @return Immediately readable owning source, or exact typed availability/text/allocation error.
   * Origin removal quietly retires existing direct edges; explicit later access returns STALE_NODE.
   */
  std::expected<ManagedSource<GraphemeText>, ManagedError>
  liveText(const ui::TextSource &source, PropertyOptions options = {},
           std::source_location origin = std::source_location::current());

  /// @brief Retire one managed subtree and immediately reclaim its managed entry budget.
  /// @param node Managed node other than root(); an already retired managed identity is accepted.
  /// @return Success or typed boundary/removal error. State owners remain scene-owned.
  /// Managed mutations reentering this remove call return WOULD_BLOCK.
  /// An outer tree borrow can defer unmount beyond this call; those hooks follow the existing
  /// tree contract and may remove other nodes. External callback effects are not rolled back.
  /// Existing style metadata is pruned on the next style transaction, before budget admission.
  std::expected<void, ManagedError> remove(Node<Widget> node);

  /** @brief Checked mount with automatic standard presentation and style registration.
   * Failure retires only the attempted child; earlier children remain owned. Destroying
   * the scene on a failed form construction cleans the entire partial form.
   * @tparam T Public Widget subtype constructible from Args; final classes are supported.
   * @tparam Args Perfect-forwarded constructor argument types.
   * @param parent Root or node created by this scene; low-level external children are not adopted.
   * @param args Constructor arguments, borrowed only during construction.
   * @return Typed observer or mount/setup error; no child escapes a failed operation.
   */
  template <class T, class... Args>
    requires std::derived_from<T, Widget>
  std::expected<Node<T>, ManagedError> emplace(Node<Widget> parent, Args &&...args) {
    return emplaceConfigured<T>(parent, {}, std::forward<Args>(args)...);
  }

  /** @param parent Live managed parent. @param initial Complete UTF-8 batch, copied before return.
   * @param config Positive bounded storage and navigation settings.
   * @param style Manual appearances. @param policy Existing layout constraints.
   * @param frame Optional owning native frame customization.
   * @return Initialized native log or exact typed failure; partial initial admission rolls back the child.
   */
  std::expected<Node<LogView>, ManagedError> logView(Node<Widget> parent, std::string_view initial = {},
                                                     LogViewConfig config = {}, ControlStyle style = {},
                                                     SizePolicy policy = DEFAULT_LOG_VIEW_POLICY,
                                                     std::optional<FrameOptions> frame = {});
  /** @param node Live log. @param bytes Complete borrowed batch.
   * @return Atomic receipt or exact typed error; never automatically reports a checked failure.
   */
  std::expected<LogAppendReceipt, ManagedError> appendLogBatch(Node<LogView> node, std::string_view bytes);
  /** @param node Live managed log, including rolling mode. @param source Owning deferred binding.
   * @return Atomic model admission; checked failures preserve the previous binding and never auto-report.
   */
  std::expected<void, ManagedError> setLogModel(Node<LogView> node, ui::LogSource source);
  /** @param node Live log. @return Resume-following result without automatic reporting. */
  std::expected<void, ManagedError> followLogTail(Node<LogView> node);
  /** @param node Live log. @return Clear result preserving ID history, without automatic reporting. */
  std::expected<void, ManagedError> clearLog(Node<LogView> node);
  /** @param node Live log. @return Owning counters or exact admission failure, without reporting. */
  std::expected<LogStatus, ManagedError> logStatus(Node<LogView> node);

  /** @param parent Live managed parent.
   * @param controller Owning shared values; empty creates standalone values.
   * @param axis Projected axis.
   * @param options Owning input and paint settings.
   * @param style Manual appearance defaults.
   * @param geometryWriter True for standalone metrics ownership, false for an area projection.
   * @return Mounted automatically initialized/bound bar or checked mount/lease error.
   */
  std::expected<Node<ScrollBar>, ManagedError> scrollBar(Node<Widget> parent,
                                                         std::shared_ptr<ScrollController> controller = {},
                                                         ScrollAxis axis = ScrollAxis::VERTICAL,
                                                         ScrollBarOptions options = {}, ControlStyle style = {},
                                                         bool geometryWriter = true);

  /** @param node Live managed area or bar.
   * @param axis Requested axis.
   * @param offset Exact integral and fractional position; programmatic commands allow readOnly.
   * @return Checked command result; logical movement suppresses older intersecting reveal requests.
   */
  std::expected<void, ManagedError> setScrollOffset(Node<Widget> node, ScrollAxis axis, ScrollOffset offset);
  /** @param node Live managed standalone metrics writer.
   * @param metrics Exact extent and viewport.
   * @return Checked writer/configuration error or success; metric clamping is not a new scroll intent.
   */
  std::expected<void, ManagedError> setScrollMetrics(Node<ScrollBar> node, ScrollAxisMetrics metrics);
  /** @param node Live managed descendant to reveal once.
   * @param root Optional managed ancestor limiting the request; empty uses this scene root.
   * @return Checked identity/admission/allocation error, or a queued one-shot request.
   * New explicit requests replace pending requests. Consumption requires successful final rendering.
   */
  std::expected<void, ManagedError> ensureVisible(Node<Widget> node, Node<Widget> root = {});

  /** @brief Create UI-owned state with guaranteed dirty-frame recovery of missed notifications.
   * @tparam T Equality-comparable, owning value satisfying Property<T>'s contract.
   * @param initial Initial value moved into revision zero, except string copied inside the checked boundary;
   * argument construction precedes this call.
   * @param kind PAINT or LAYOUT; NONE is rejected because it cannot guarantee recovery.
   * @param options Positive existing Property observer capacity.
   * @return Weak typed state handle, or validation/allocation/construction error.
   */
  template <std::equality_comparable T>
  std::expected<ManagedState<T>, ManagedError> state(T initial, Invalidation kind = Invalidation::PAINT,
                                                     PropertyOptions options = {}) {
    if constexpr (std::same_as<T, std::string>) {
      // MSVC Debug string moves may allocate a proxy in noexcept; copy inside Property's checked boundary.
      return stateFrom<T>(std::as_const(initial), kind, options);
    } else {
      return stateFrom<T>(std::move(initial), kind, options);
    }
  }

  /** @param initial Explicit finite value, retained without user-step snapping.
   * @param range Ordered finite bounds and positive representable user increment.
   * @return Weak numeric source using this scene's existing Property storage, or an exact typed failure.
   */
  std::expected<NumericState, ManagedError> numericState(double initial = 0, NumericRange range = {});

  /** @brief Own a one-way presentation observer until its receiver or scene retires.
   * Initial delivery reads the latest value at dirty preparation after complete declarative mount.
   * Later queued revisions may coalesce. Callbacks borrow an immutable value only for their invocation;
   * captures must not destroy this scene. Equal updates do not deliver again. Registration never invokes user code.
   * @tparam W Managed receiving widget type.
   * @tparam T Owning equality-comparable state value.
   * @tparam Callback Copyable callable taking const T&, returning void or expected<void, TreeError>.
   * @param receiver Live managed identity, or this scene's root.
   * @param model State created by this scene.
   * @param callback Owned presentation action; node removal during invocation is allowed.
   * @return Success or BIND validation, capacity, allocation or callback-construction error.
   */
  template <class W, std::equality_comparable T, class Callback>
    requires std::copy_constructible<std::decay_t<Callback>> &&
             (std::same_as<std::invoke_result_t<Callback &, const T &>, void> ||
              std::same_as<std::invoke_result_t<Callback &, const T &>, std::expected<void, TreeError>>)
  std::expected<void, ManagedError> observe(Node<W> receiver, ManagedState<T> model, Callback &&callback) {
    ui::detail::SetupFailureScope mask({}, nullptr, nullptr);
    auto admitted = observerAdmission(receiver);
    if (!admitted) {
      return admitted;
    }

    auto property = model.lock();
    if (!property || model.scene_ != root_.id()) {
      return std::unexpected(
        error(ManagedPhase::BIND, receiver, property ? TreeError::INVALID_ARGUMENT : property.error()));
    }

    try {
      if constexpr (std::is_pointer_v<std::decay_t<Callback>> || requires { callback.operator bool(); }) {
        if (!static_cast<bool>(callback)) {
          return std::unexpected(error(ManagedPhase::BIND, receiver, TreeError::INVALID_ARGUMENT));
        }
      }

      auto record = std::make_shared<ObserverRecord>();
      record->inputOrigin = model.origin_;
      record->recoveryOrigin = model.origin_ ? model.origin_ : model.recoveryOrigin_;
      record->scene = this;
      record->node = receiver;
      prepareObserverRecord(record, *property, std::forward<Callback>(callback));

      // User capture construction/destruction may have changed either identity or the budget.
      admitted = observerAdmission(receiver);
      property = model.lock();
      if (!admitted) {
        return admitted;
      }
      if (!property || model.scene_ != root_.id()) {
        return std::unexpected(
          error(ManagedPhase::BIND, receiver, property ? TreeError::INVALID_ARGUMENT : property.error()));
      }
      observers_.reserve(observers_.size() + 1);
      auto token = connectObserverRecord(receiver, *property, record);
      if (!token) {
        return std::unexpected(error(ManagedPhase::BIND, receiver, token.error()));
      }

      auto dirty = app_.tree().invalidate(root_, Invalidation::PAINT);
      if (!dirty) {
        return std::unexpected(error(ManagedPhase::BIND, receiver, dirty.error()));
      }
      record->subscription = std::move(*token);
      observers_.push_back(std::move(record));
      return {};
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, receiver, TreeError::NO_MEMORY));
    } catch (const std::length_error &) {
      return std::unexpected(error(ManagedPhase::BIND, receiver, TreeError::NODE_LIMIT));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, receiver, TreeError::CALLBACK_FAILED));
    }
  }

  /** @tparam T Owning equality-comparable state value.
   * @tparam Callback Copyable callback with the receiving observe overload's result contract.
   * @param model State created by this scene.
   * @param callback Presentation action retained until scene retirement.
   * @return The receiving overload's typed registration result, scoped to root().
   */
  template <std::equality_comparable T, class Callback>
    requires std::copy_constructible<std::decay_t<Callback>> &&
             (std::same_as<std::invoke_result_t<Callback &, const T &>, void> ||
              std::same_as<std::invoke_result_t<Callback &, const T &>, std::expected<void, TreeError>>)
  std::expected<void, ManagedError> observe(ManagedState<T> model, Callback &&callback) {
    return observe(root_, model, std::forward<Callback>(callback));
  }

  /** @tparam W Receiving managed widget type.
   * @tparam T Owning derived value.
   * @tparam Callback Copyable presentation callback with the writable source overload's result contract.
   * @param receiver Live node that scopes the observation.
   * @param source Read-only source owned by this scene.
   * @param callback Owned callback, first invoked after complete mount.
   * @return Existing typed observation admission result; no writable handle escapes.
   */
  template <class W, std::equality_comparable T, class Callback>
    requires std::copy_constructible<std::decay_t<Callback>> &&
             (std::same_as<std::invoke_result_t<Callback &, const T &>, void> ||
              std::same_as<std::invoke_result_t<Callback &, const T &>, std::expected<void, TreeError>>)
  std::expected<void, ManagedError> observe(Node<W> receiver, ManagedSource<T> source, Callback &&callback) {
    return observe(receiver, source.state_, std::forward<Callback>(callback));
  }

  /** @tparam T Owning derived value.
   * @tparam Callback Copyable presentation callback with the receiving overload's result contract.
   * @param source Read-only source owned by this scene.
   * @param callback Action scoped to the scene root.
   * @return The receiving overload's checked observation admission result.
   */
  template <std::equality_comparable T, class Callback>
    requires std::copy_constructible<std::decay_t<Callback>> &&
             (std::same_as<std::invoke_result_t<Callback &, const T &>, void> ||
              std::same_as<std::invoke_result_t<Callback &, const T &>, std::expected<void, TreeError>>)
  std::expected<void, ManagedError> observe(ManagedSource<T> source, Callback &&callback) {
    return observe(root_, source.state_, std::forward<Callback>(callback));
  }

  /** @brief Create an owning read-only computation using the existing observer runtime.
   * @tparam In Owning equality-comparable input value.
   * @tparam Transform Copyable pure function returning an owning Out or expected<Out, TreeError>.
   * @param input Existing source owned by this scene; its immutable value is borrowed during computation.
   * @param transform Owned synchronous computation; must not mutate UI or depend on Ref publication.
   * @param kind PAINT or LAYOUT invalidation for changed output; NONE is rejected.
   * @param options Positive existing output Property observer capacity.
   * @param origin Derivation registration retained in failure diagnostics.
   * @return Immediately readable source, or checked initial error with no retained output/attachment.
   * Runtime failures preserve the last good output and follow the existing managed stop policy.
   */
  template <std::equality_comparable In, class Transform>
    requires detail::ManagedDerivation<Transform, In>
  std::expected<ManagedSource<detail::DerivedOutput<Transform, In>>, ManagedError>
  derive(ManagedState<In> input, Transform &&transform, Invalidation kind = Invalidation::PAINT,
         PropertyOptions options = {}, std::source_location origin = std::source_location::current());

  /** @tparam In Owning equality-comparable input value.
   * @tparam Transform Copyable pure owning computation with the writable input overload's contract.
   * @param input Previously created read-only source; fresh outputs make declared dependency cycles unexpressible.
   * @param transform Owned synchronous computation.
   * @param kind Output invalidation, PAINT or LAYOUT.
   * @param options Positive output Property observer capacity.
   * @param origin Derivation registration retained in diagnostics.
   * @return Immediately readable source or unchanged typed creation failure.
   */
  template <std::equality_comparable In, class Transform>
    requires detail::ManagedDerivation<Transform, In>
  std::expected<ManagedSource<detail::DerivedOutput<Transform, In>>, ManagedError>
  derive(ManagedSource<In> input, Transform &&transform, Invalidation kind = Invalidation::PAINT,
         PropertyOptions options = {}, std::source_location origin = std::source_location::current()) {
    return derive(input.state_, std::forward<Transform>(transform), kind, options, origin);
  }

  /** @param node Managed button without a prior event binding.
   * @param action Typed business callback, run after standard activation admission; may remove its node.
   * @return Success with scene-owned token or typed registration error.
   */
  std::expected<void, ManagedError> onClick(Node<Button> node, std::function<std::expected<void, TreeError>()> action);

  /** @tparam Callback Owning void, expected<Value, TreeError> or EditorCommandResult action, optionally taking
   * ClickEvent.
   * @param node Live managed button without another action binding.
   * @param action Owning checked editor command callback; return Ref.undo/redo directly to preserve provenance.
   * @return Scoped registration success or typed binding failure. Parameterized callbacks admit modifiers;
   * no-argument callbacks retain legacy unmodified admission. An already reported exact returned failure
   * is not recorded again in the same live collector; independent failures and throws are still reported.
   * Successful expected payloads are ignored within the entered callback scope.
   */
  template <class Callback>
    requires detail::ManagedAction<Callback, ClickEvent>
  std::expected<void, ManagedError> onClick(Node<Button> node, Callback action) {
    if constexpr (std::same_as<Callback, ui::ActionRef>) {
      return ui::detail::attachActionButton(*this, node, action);
    }

    try {
      return onButtonClick(node, actionAdapter<ClickEvent>(std::move(action)),
                           std::invocable<Callback &, const ClickEvent &>);
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @tparam Callback Owning compact action, optionally borrowing the admitted KeyEvent.
   * @param chord Exact key/scalar/modifiers; PRESS and REPEAT are admitted, RELEASE is ignored.
   * @param action Void, expected<Value, TreeError> or EditorCommandResult callback; success payloads are ignored.
   * @return Registration result with typed allocation/affinity errors; empty callbacks are rejected.
   * Composes owning registrations in the single existing onInput slot. Newest matching chord wins;
   * nonmatches delegate to the previous interceptor, then standard routing. Matching success consumes
   * input; errors follow existing input failure handling. Direct onInput replaces the whole chain.
   * Command errors already reported to this scene are not reported twice.
   */
  template <class Callback>
    requires detail::ManagedAction<Callback, KeyEvent>
  std::expected<void, ManagedError> onKey(KeyEvent chord, Callback action) {
    auto allowed = keyBoundary();

    if (!allowed) {
      return allowed;
    }

    if (keyHandlers_ >= options_.maxKeyHandlers) {
      return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::NODE_LIMIT));
    }

    try {
      auto reusable = prepareReusableAction(action);
      if (!reusable) {
        return reusable;
      }

      auto adapter = actionAdapter<KeyEvent>(std::move(action));

      if (!adapter) {
        return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::INVALID_ARGUMENT));
      }

      return registerLegacyKey(chord, std::move(adapter));
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::CALLBACK_FAILED));
    }
  }

  /** @tparam Callback Exact compact managed action, optionally borrowing the admitted key.
   * @param selection Owning normalized alternatives and native phases.
   * @param info Owning annotated metadata, resolved before publication.
   * @param action Action owned only by the canonical registration.
   * @param origin Registration site used only when the error has no more precise provenance.
   * @return Atomic registration and weak handle, or the exact typed failure. */
  template <class Callback>
    requires detail::ManagedAction<Callback, KeyEvent>
  std::expected<KeyBinding, ManagedError> onKey(const KeySelection &selection, KeyInfo info, Callback action,
                                                std::source_location origin = std::source_location::current()) {
    auto allowed = keyBoundary();
    if (!allowed) {
      return std::unexpected(allowed.error());
    }
    auto observed = observeKeyScopes();
    if (!observed) {
      return std::unexpected(observed.error());
    }
    KeyTransaction transaction(*this);
    try {
      const auto &shortcut = detail::KeySelectionAccess::shortcut(selection);
      if (!shortcut || !*shortcut) {
        const auto cause = shortcut ? ShortcutError{ShortcutErrorKind::INVALID_CHORD, 0} : shortcut.error();
        auto failure =
          error(ManagedPhase::BIND, root_,
                cause.cause == ShortcutErrorKind::NO_MEMORY ? TreeError::NO_MEMORY : TreeError::INVALID_ARGUMENT);
        failure.shortcut = cause;
        failure.registrationOrigin = origin;
        return std::unexpected(failure);
      }
      auto validated = keyPreflight(info);
      if (!validated) {
        return std::unexpected(validated.error());
      }
      transaction.owner = info.owner;
      auto reusable = prepareReusableAction(action);
      if (!reusable) {
        return std::unexpected(reusable.error());
      }

      return registerAnnotatedKey(selection, std::move(info), actionAdapter<KeyEvent>(std::move(action), origin),
                                  origin, transaction);
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::CALLBACK_FAILED));
    }
  }

  /** @return Independent owning DTO after existing focus recovery; may deliver existing focus callbacks.
   * No action/resolver is invoked while constructing rows; never returns a stale projection. */
  std::expected<KeyBindingsSnapshot, ManagedError> keyBindings();
  /** @param capabilities Explicit native phase knowledge. @return Checked admission change; equal values are a no-op.
   */
  std::expected<void, ManagedError> setKeyCapabilities(KeyCapabilities capabilities);

  /** @tparam Value Owning Shortcut value, borrowed until copied/moved inside the checked boundary.
   * @tparam Callback Owning compact action, optionally receiving the admitted semantic KeyEvent.
   * @param shortcut Normalized alternatives, validated before owning transfer and publication.
   * @param action Checked callback invoked once, preserving the existing command-error receipt.
   * @param behavior PRESS-only default; REPEAT is explicit.
   * @param options Positive finite alternative budgets.
   * @param origin Registration site retained for errors from this admitted action, including throws.
   * @return Atomic registration or typed failure; newest matching registration wins in the existing input slot.
   * Modified text produces a CHARACTER PRESS value with the original scalar and semantic modifiers.
   * Callback storage stays pinned through dispatch, replacement and scene cleanup.
   * Each sequence stroke uses this admission policy. A prefix consumes without invoking;
   * completion resets pending state before calling the action with the final stroke.
   * Timeout and mismatch never invoke a suppressed terminal command or replay old events.
   */
  template <class Value, class Callback>
    requires std::same_as<std::remove_cvref_t<Value>, Shortcut> && detail::ManagedAction<Callback, KeyEvent>
  std::expected<void, ManagedError> onKey(Value &&shortcut, Callback action, ShortcutBehavior behavior = {},
                                          ShortcutOptions options = {},
                                          std::source_location origin = std::source_location::current()) {
    return onShortcutActions(std::forward<Value>(shortcut), action,
                             behavior.repeat ? detail::ShortcutActions::PRESS_REPEAT : detail::ShortcutActions::PRESS,
                             options, origin);
  }

  /** @tparam Callback Owning compact action, optionally receiving const KeyEvent&.
   * @param selection Immutable
   * owning alternatives or a deferred helper error.
   * @param action Checked callback invoked once for an admitted
   * native phase.
   * @param origin Registration site preserved for configuration and action failures.
   * @return
   * Atomic registration or typed failure, preserving previous handlers and pending input on failure.
   * The explicit phase set applies to every sequence stroke; no backend phases are synthesized.
   */
  template <class Callback>
    requires detail::ManagedAction<Callback, KeyEvent>
  std::expected<void, ManagedError> onKey(const KeySelection &selection, Callback action,
                                          std::source_location origin = std::source_location::current()) {
    auto allowed = keyBoundary();

    if (!allowed) {
      return allowed;
    }

    const auto &shortcut = detail::KeySelectionAccess::shortcut(selection);

    if (!shortcut || !*shortcut) {
      const auto cause = shortcut ? ShortcutError{ShortcutErrorKind::INVALID_CHORD, 0} : shortcut.error();
      auto failure =
        error(ManagedPhase::BIND, root_,
              cause.cause == ShortcutErrorKind::NO_MEMORY ? TreeError::NO_MEMORY : TreeError::INVALID_ARGUMENT);

      failure.shortcut = cause;
      failure.registrationOrigin = origin;

      return std::unexpected(std::move(failure));
    }

    return onShortcutActions(**shortcut, action, detail::KeySelectionAccess::actions(selection),
                             detail::KeySelectionAccess::options(selection), origin);
  }

  /** @param node Managed bool-bound checkbox or subtype.
   * @return Authoritative bool model value or checked owner/node/model-type failure; no reporting.
   */
  std::expected<bool, ManagedError> checkedValue(Node<CheckBox> node);
  /** @param node Managed bool-bound checkbox or subtype. @param value Replacement bool.
   * @return Exact programmatic bool receipt, without user onChange or automatic reporting.
   */
  std::expected<PropertyUpdate<bool>, ManagedError> setChecked(Node<CheckBox> node, bool value);

  /** @param node Managed checkbox without a prior event binding.
   * @param model State created by this scene; shared internally on UI only.
   * @param changed Optional callback after the standard toggle, receiving its exact commit receipt.
   * @return Success or typed registration error. Returning an error cannot undo a committed toggle.
   */
  std::expected<void, ManagedError> bind(Node<CheckBox> node, ManagedState<bool> model,
                                         std::function<std::expected<void, TreeError>(CheckBoxResult)> changed = {});

  /** @param captions Owning literal/resource expressions, resolved with this scene's width policy.
   * @param resolver Optional synchronous localization adapter. @param limits Existing resident collection cap.
   * @return Scene-owned coherent radio state, initially selecting the first eligible caption.
   */
  std::expected<ManagedState<RadioGroupValue>, ManagedError>
  radioState(std::span<const TextValue> captions, KeyTextResolver resolver = {}, CollectionLimits limits = {});
  /** @param options Cold owning captions with eligibility. @param resolver Synchronous localization adapter.
   * @param limits Existing collection cap. @return Coherent state with private source-local generated IDs.
   */
  std::expected<ManagedState<RadioGroupValue>, ManagedError>
  radioState(std::span<const RadioOption> options, KeyTextResolver resolver = {}, CollectionLimits limits = {});
  /** @param captions Ordinary string initializer copied into scene-owned immutable rows.
   * @return State with automatically generated identities, or the original checked text/allocation failure.
   */
  std::expected<ManagedState<RadioGroupValue>, ManagedError>
  radioState(std::initializer_list<std::string_view> captions);
  /** @param node Managed group without a prior binding. @param model Authoritative state from this scene.
   * @param changed Optional exact user-operation receipt callback. @return Checked binding admission.
   */
  std::expected<void, ManagedError> bind(Node<RadioGroup> node, ManagedState<RadioGroupValue> model,
                                         std::function<std::expected<void, TreeError>(RadioGroupResult)> changed = {});
  /** @param node Bound managed group. @return Current authoritative immutable value or original admission error. */
  std::expected<RadioGroupValue, ManagedError> radioValue(Node<RadioGroup> node);
  /** @param node Bound managed group. @param id Existing full ID or no selection.
   * @return Exact programmatic receipt, without user onChange delivery.
   */
  std::expected<PropertyUpdate<RadioGroupValue>, ManagedError> selectRadio(Node<RadioGroup> node,
                                                                           std::optional<RowId> id);

  /** @tparam Callback Copyable value/receipt action. @tparam T RadioGroup or a public derived control.
   * @param node Bound group.
   * @param callback FIFO post-commit user notification. @param origin Registration provenance.
   * @return Checked bounded admission. External writes, failures and no-ops do not notify.
   */
  template <class Callback, class T>
    requires(std::derived_from<T, RadioGroup> && std::copy_constructible<Callback> &&
             detail::ChangeAction<Callback, RadioGroupValue>)
  std::expected<void, ManagedError> onChange(Node<T> node, Callback callback,
                                             std::source_location origin = std::source_location::current()) {
    auto allowed = boundary(ManagedPhase::BIND, node);
    if (!allowed) {
      return allowed;
    }

    const auto lifetime = std::weak_ptr<const void>(lifetime_);
    try {
      auto entry = find(node);
      if (!entry || !entry->changes || !entry->changes->radio) {
        return std::unexpected(error(ManagedPhase::BIND, node, TreeError::INVALID_ARGUMENT));
      }

      auto action = changeAdapter<RadioGroupValue>(std::move(callback), origin);
      if (lifetime.expired()) {
        return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CLOSED));
      }

      return registerChange(node, ChangeRecord{std::move(action), origin});
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @param node Managed checkbox without a prior event binding.
   * @param model State created by this scene; shared internally on UI only.
   * @param changed Optional callback after the standard toggle, receiving its exact commit receipt.
   * @param options Typed activation cycle; invalid values return INVALID_ARGUMENT.
   * @return Success or typed registration error. Returning an error cannot undo a committed toggle.
   */
  std::expected<void, ManagedError> bind(Node<CheckBox> node, ManagedState<CheckState> model,
                                         std::function<std::expected<void, TreeError>(CheckStateResult)> changed = {},
                                         CheckBoxOptions options = {});

  /** @tparam Callback Copyable action taking the actual bool/CheckState value or const PropertyUpdate<T>&.
   * @tparam T CheckBox view type, admitted before callback constraints are instantiated.
   * @param node Live checkbox with its existing managed binding.
   * @param callback FIFO notification of successful changed activation receipts, never a veto.
   * @param origin Registration site used by checked callback diagnostics.
   * @return Checked admission; a callback incompatible with the actual model returns INVALID_ARGUMENT.
   * Generic value bodies must compile for both bool and CheckState; use a concrete parameter for one model.
   * External writes, failed commits and no-op receipts do not notify. Rejected notifications still commit.
   */
  template <class Callback, class T>
    requires(std::derived_from<T, CheckBox> && std::copy_constructible<Callback> &&
             (detail::ChangeAction<Callback, bool> || detail::ChangeAction<Callback, CheckState>))
  std::expected<void, ManagedError> onChange(Node<T> node, Callback callback,
                                             std::source_location origin = std::source_location::current()) {
    auto boolean = changeModel(node);

    if (!boolean) {
      return std::unexpected(boolean.error());
    }

    const auto lifetime = std::weak_ptr<const void>(lifetime_);

    try {
      if (*boolean) {
        if constexpr (detail::ChangeAction<Callback, bool>) {
          auto action = changeAdapter<bool>(std::move(callback), origin);

          if (lifetime.expired()) {
            return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CLOSED));
          }

          return registerChange(node, ChangeRecord{std::move(action), origin});
        }
      } else {
        if constexpr (detail::ChangeAction<Callback, CheckState>) {
          auto action = changeAdapter<CheckState>(std::move(callback), origin);

          if (lifetime.expired()) {
            return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CLOSED));
          }

          return registerChange(node, ChangeRecord{std::move(action), origin});
        }
      }

      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::INVALID_ARGUMENT));
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @param node Managed slider without a prior event binding.
   * @param model Numeric source created by this scene; the existing Property remains authoritative.
   * @param changed Optional legacy exact receipt callback, before compact user-change handlers.
   * @return Checked admission or typed failure; a completed numeric commit is never rolled back.
   */
  std::expected<void, ManagedError> bind(Node<Slider> node, NumericState model,
                                         std::function<std::expected<void, TreeError>(SliderResult)> changed = {});

  /** @param node Empty numeric row. @param model Scene-owned authoritative numeric source.
   * @param options Existing editor policy; no independent editing state is introduced.
   * @param pageSteps Positive increments per page action. @return Checked mount/binding result.
   */
  std::expected<void, ManagedError> bind(Node<SpinBox> node, NumericState model, LineEditOptions options = {},
                                         std::uint64_t pageSteps = 10);

  /** @tparam Callback Owning action taking double or the exact numeric Property receipt.
   * @tparam T Slider view type, checked before instantiating callback constraints.
   * @param node Live bound numeric slider. @param callback FIFO changed-user-commit observation.
   * @param origin Registration site retained for diagnostics.
   * @return Checked registration; model synchronization and equal commits do not invoke the callback.
   */
  template <class Callback, class T>
    requires((std::derived_from<T, Slider> || std::same_as<T, SpinBox>) &&
             std::copy_constructible<std::decay_t<Callback>> &&
             (detail::ChangeValueAction<std::decay_t<Callback>, double> ||
              requires(std::decay_t<Callback> &action, const PropertyUpdate<NumericValue> &receipt) {
                { action(receipt) } -> detail::ManagedActionResult;
              }))
  std::expected<void, ManagedError> onChange(Node<T> node, const Callback &callback,
                                             std::source_location origin = std::source_location::current()) {
    const auto lifetime = std::weak_ptr<const void>(lifetime_);

    try {
      auto action = [&] {
        if constexpr (detail::ChangeValueAction<std::decay_t<Callback>, double>) {
          using OwnedCallback = std::decay_t<Callback>;
          OwnedCallback owned(callback);

          if (lifetime.expired()) {
            return std::function<EditorCommandResult(const PropertyUpdate<NumericValue> &)>{};
          }

          if constexpr (std::is_pointer_v<OwnedCallback> || requires { owned.operator bool(); }) {
            const bool present = static_cast<bool>(owned);

            if (lifetime.expired() || !present) {
              return std::function<EditorCommandResult(const PropertyUpdate<NumericValue> &)>{};
            }
          }

          auto converted = [callback =
                              std::move(owned)](const PropertyUpdate<NumericValue> &receipt) mutable -> decltype(auto) {
            return callback(receipt.snapshot->value.value());
          };

          if (lifetime.expired()) {
            return std::function<EditorCommandResult(const PropertyUpdate<NumericValue> &)>{};
          }

          return actionAdapter<PropertyUpdate<NumericValue>>(std::move(converted), origin);
        } else {
          return actionAdapter<PropertyUpdate<NumericValue>>(callback, origin);
        }
      }();

      if (lifetime.expired()) {
        return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CLOSED));
      }

      return registerNumericChange(node, std::move(action), origin);
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @tparam Callback Owning action taking the local operation event or no arguments.
   * @tparam T Slider view type, checked before callback constraints.
   * @param node Bound slider. @param callback Completion/interruption observation; teardown can suppress delivery.
   * @param origin Registration site retained for diagnostics.
   * @return Checked registration or typed affinity, identity, capacity or allocation failure.
   */
  template <class Callback, class T>
    requires(std::derived_from<T, Slider> && std::copy_constructible<std::decay_t<Callback>> &&
             detail::ManagedAction<std::decay_t<Callback>, SliderOperationEvent>)
  std::expected<void, ManagedError> onEditingFinished(Node<T> node, const Callback &callback,
                                                      std::source_location origin = std::source_location::current()) {
    const auto lifetime = std::weak_ptr<const void>(lifetime_);

    try {
      auto action = actionAdapter<SliderOperationEvent>(callback, origin);

      if (lifetime.expired()) {
        return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CLOSED));
      }

      return registerNumericFinished(node, std::move(action), origin);
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @param node Managed editor without a prior event binding.
   * @param model State created by this scene.
   * @param result Optional callback after standard editing/commit/conflict handling; cannot undo a commit.
   * @param clipboard Existing clipboard adapter retained by the binding, or null.
   * @param validate Existing commit validator; false rejects Enter without changing the model.
   * @return Success or typed registration error; draft, revision conflict, Escape and blur rules are unchanged.
   */
  std::expected<void, ManagedError> bind(Node<LineEdit> node, ManagedState<std::string> model,
                                         std::function<std::expected<void, TreeError>(LineEditResult)> result = {},
                                         std::shared_ptr<Clipboard> clipboard = {},
                                         std::function<bool(std::string_view)> validate = {});

  /** @param node Typed masked editor without a prior event binding.
   * @param model Existing committed string source; empty is an explicit unset baseline.
   * @param mask Owning compiled required-slot policy.
   * @param result Optional legacy operation observation. @param clipboard Optional shared service.
   * @param validate Optional semantic rule evaluated after the mask shape gate.
   * @return Existing binding admission or complete typed mask/source/technical error.
   */
  std::expected<void, ManagedError> bind(Node<MaskedInput> node, ManagedState<std::string> model, InputMask mask,
                                         std::function<std::expected<void, TreeError>(LineEditResult)> result = {},
                                         std::shared_ptr<Clipboard> clipboard = {},
                                         std::function<bool(std::string_view)> validate = {});

  /** @param node Managed protected editor without an existing action binding.
   * @param model Protected state created by this scene; no plaintext snapshots are retained.
   * @param result Optional owning result handler after native editing semantics.
   * @param clipboard Optional service used only by an explicitly enabled paste policy.
   * @param validate Scoped plaintext predicate; false retains the protected draft.
   * @return Checked registration or complete typed protected failure.
   */
  std::expected<void, ManagedError> bind(Node<Password> node, ManagedState<PasswordValue> model,
                                         std::function<std::expected<void, TreeError>(PasswordResult)> result = {},
                                         std::shared_ptr<Clipboard> clipboard = {},
                                         std::function<bool(SecretView)> validate = {});

  /** @param node Live protected editor.
   * @return Owning protected draft identity or checked scene/tree error; no plaintext is borrowed.
   */
  std::expected<PasswordValue, ManagedError> passwordValue(Node<Password> node) const;
  /** @param node Live protected editor with a native binding.
   * @param value Protected candidate subject to the editor's ordinary publication/validation mode.
   * @return Checked operation, retaining collector provenance if its callback already reported a failure.
   */
  std::expected<void, ManagedError> setPasswordValue(Node<Password> node, PasswordValue value);

  /** @tparam Callback Owning managed action accepting TextEditedEvent or no arguments.
   * @param node Editor whose existing binding supplies accepted user text changes.
   * @param callback FIFO action; retained by the scene, including during self-removal.
   * @param origin Registration site retained for diagnostics.
   * @return Checked registration or affinity, identity, finite budget or allocation error.
   */
  template <class Callback, class T>
    requires(std::derived_from<T, LineEdit> && std::copy_constructible<std::decay_t<Callback>> &&
             detail::ManagedAction<std::decay_t<Callback>, TextEditedEvent>)
  std::expected<void, ManagedError> onTextEdited(Node<T> node, const Callback &callback,
                                                 std::source_location origin = std::source_location::current()) {
    const auto lifetime = std::weak_ptr<const void>(lifetime_);
    try {
      auto action = actionAdapter<TextEditedEvent>(callback, origin);
      if (lifetime.expired()) {
        return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CLOSED));
      }
      return registerEditing(node, EditorEventRecord{std::move(action), origin});
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @tparam Callback Owning managed action accepting EditingFinishedEvent or no arguments.
   * @tparam T LineEdit view type, admitted before callback constraints are instantiated.
   * @param node Editor whose existing binding supplies Enter and focus-loss boundaries.
   * @param callback FIFO action; return checked failures through the existing diagnostics.
   * @param origin Registration site retained for diagnostics.
   * @return Checked registration or affinity, identity, finite budget or allocation error.
   */
  template <class Callback, class T>
    requires(std::derived_from<T, LineEdit> && std::copy_constructible<std::decay_t<Callback>> &&
             detail::ManagedAction<std::decay_t<Callback>, EditingFinishedEvent>)
  std::expected<void, ManagedError> onEditingFinished(Node<T> node, const Callback &callback,
                                                      std::source_location origin = std::source_location::current()) {
    const auto lifetime = std::weak_ptr<const void>(lifetime_);
    try {
      auto action = actionAdapter<EditingFinishedEvent>(callback, origin);
      if (lifetime.expired()) {
        return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CLOSED));
      }
      return registerEditing(node, EditorEventRecord{std::move(action), origin});
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @brief Observe accepted text as a one-way caption, independently of the control's action.
   * @param node Live managed control without an existing caption binding.
   * @param model Text state created by this scene; ownership stays with the scene.
   * @return Success after initial synchronization, or typed validation/allocation error without attachment.
   * Duplicate attachment returns INVALID_ARGUMENT. Changed revisions synchronize before dirty frames;
   * failed synchronization preserves the caption and retries at the next dirty or explicit preparation.
   * A manual caption change remains visible until the next changed model revision. No reverse write occurs.
   */
  std::expected<void, ManagedError> bindText(Node<Control> node, ManagedState<std::string> model);

  /** @param node Live managed caption receiver.
   * @param source Read-only owning string source from this scene.
   * @return Existing caption binding result; updates are synchronized at dirty preparation.
   */
  std::expected<void, ManagedError> bindText(Node<Control> node, ManagedSource<std::string> source) {
    return bindText(node, source.state_);
  }

  /** @brief Declare a nested focus scope; this scene owns its disconnect token.
   * @param node Live managed scope root, possibly also an ordinary bound control.
   * @return Success or the existing typed router/binding error; no token escapes.
   */
  std::expected<void, ManagedError> focusScope(Node<Widget> node);

  /** @brief Bind the scene's sole retained host to its exact ordinary body.
   * @param host Managed host with body as its first child.
   * @param body Live ordinary body subtree, retained across activations.
   * @return Checked registration errors; failure publishes no host.
   */
  std::expected<void, ManagedError> overlayHost(Node<OverlayHost> host, Node<Widget> body);
  /** @brief Attach an owning passive tooltip to a live control in the existing overlay host.
   * @param node Anchor whose effective focus/hover and lifetime control the tooltip.
   * @param text Complete plain UTF-8 source, copied before return; empty is a checked no-op.
   * @param options Nonnegative delay and positive maximum width in cells.
   * @return Typed bind/tree/text/allocation error; existing attachments are unchanged on failure.
   * Duplicate nonempty attachment is INVALID_ARGUMENT. Low-level callers register their host first.
   */
  std::expected<void, ManagedError> tooltip(Node<Widget> node, std::string_view text, TooltipOptions options = {});
  /** @brief Register an initially hidden layer under the declared host.
   * @param node Exact full-host dialog root.
   * @param panel Its sole opaque panel child.
   * @param body Application content inside the panel.
   * @return Checked identity, budget, allocation or binding error.
   */
  std::expected<void, ManagedError> dialog(Node<Dialog> node, Node<Widget> panel, Node<Widget> body);
  /** @brief Open a ready registered layer; an already open layer is unchanged.
   * @param node Exact dialog root; anchored initial admission requires arranged body geometry.
   * @return Checked error; focus callback failures preserve the published activation.
   */
  std::expected<void, ManagedError> openDialog(Node<Widget> node);
  /** @brief Dismiss a layer; a closed layer is unchanged and callbacks never replay.
   * @param node Exact dialog root; only the top modal can be dismissed.
   * @return Checked admission or first postpublication callback error.
   */
  std::expected<void, ManagedError> dismissDialog(Node<Widget> node);
  /** @param node Exact registered dialog root.
   * @return Effective activation, or exact affinity/lifetime/identity error without reporting.
   */
  std::expected<bool, ManagedError> dialogOpened(Node<Widget> node);
  /** @brief Set the body-only anchor before the first activation.
   * @param node Registered dialog root.
   * @param anchor Ordinary body descendant of the same host.
   * @param placement BELOW_START or ABOVE_START; CENTER ignores the anchor.
   * @return Checked identity/domain error; failure preserves the prior anchor.
   */
  std::expected<void, ManagedError> dialogAnchor(Node<Widget> node, Node<Widget> anchor, DialogPlacement placement);

  /** @tparam Callback Copyable callback taking DialogDismissReason, returning void or expected<void,TreeError>.
   * @param node Registered layer receiving this owning callback.
   * @param callback Admitted once after dismissal publication; self-removal is supported.
   * @return Checked registration failure; teardown never invokes the callback.
   */
  template <class Callback>
    requires std::copy_constructible<Callback> &&
             (std::same_as<std::invoke_result_t<Callback &, DialogDismissReason>, void> ||
              std::same_as<std::invoke_result_t<Callback &, DialogDismissReason>, std::expected<void, TreeError>>)
  std::expected<void, ManagedError> onDismiss(Node<Dialog> node, Callback callback) {
    try {
      return setDialogDismiss(
        node, ui::detail::currentSceneCallback(
                facadeContext(),
                [this, lifetime = std::weak_ptr<const void>(lifetime_),
                 callback = std::move(callback)](DialogDismissReason reason) mutable -> std::expected<void, TreeError> {
                  if (lifetime.expired()) {
                    return std::unexpected(TreeError::CLOSED);
                  }
                  auto admitted = actionBoundary();
                  if (!admitted) {
                    return admitted;
                  }
                  ActionAdmission admission(*this);
                  if constexpr (std::same_as<std::invoke_result_t<Callback &, DialogDismissReason>, void>) {
                    callback(reason);
                    return {};
                  } else {
                    return callback(reason);
                  }
                }));
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @brief Set a live managed node as its nearest scope's default.
   * @param node Default descendant; hidden/disabled defaults are skipped on entry.
   * @return Success, INVALID_ARGUMENT without an enclosing scope, or typed validation error.
   */
  std::expected<void, ManagedError> focusDefault(Node<Widget> node);
  /** @brief Enter a scope or focus an ordinary registered control through the same blur path.
   * @param node Live managed target; scope selection uses last/default/preorder fallback.
   * @return Success or typed validation/callback error. Published focus is not rolled back.
   */
  std::expected<void, ManagedError> focus(Node<Widget> node);
  /** @brief Enter a declared scope while saving exact previous focus in the existing router.
   * This focus-only operation does not restrict input or global Tab traversal.
   * @param node Live eligible managed scope root, absent from the return stack.
   * @return Success or typed validation/allocation/callback error. Published entry errors retain
   * the return record; leaveFocusScope can still restore focus after such an error.
   */
  std::expected<void, ManagedError> enterFocusScope(Node<Widget> node);
  /** @brief Leave the top focus-return scope; callback errors retain the published return.
   * @param node Live managed root matching the top stack record.
   * @return Success, INVALID_ARGUMENT for another root, or typed boundary/router error.
   * Removed roots recover lazily through the router rather than through a stale managed reference.
   */
  std::expected<void, ManagedError> leaveFocusScope(Node<Widget> node);

  /** @brief Own one custom event callback, without subclassing or an additional router.
   * @tparam T Custom Widget type; callable signature is checked through std::function.
   * @param node Managed node without another binding; standard bound controls reject replacement.
   * @param callback Typed handler borrowing T and event for this invocation only. Errors stop run.
   * @return Success or typed registration error. An admitted handler survives self-removal.
   */
  template <class T>
  std::expected<void, ManagedError> onEvent(Node<T> node, std::type_identity_t<ManagedEventHandler<T>> callback) {
    ui::detail::SetupFailureScope mask({}, nullptr, nullptr);
    ManagedEventHandler<T> incoming;

    incoming.swap(callback);
    auto entry = bindingEntry(node);

    if (!entry) {
      return std::unexpected(entry.error());
    }

    if (!incoming) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::INVALID_ARGUMENT));
    }

    try {
      auto bound = app_.router().bind(
        node, [this, node, callback = ui::detail::currentSceneCallback(facadeContext(), std::move(incoming))](
                T &widget, const RoutedEvent &event) {
          try {
            auto result = callback(widget, event);

            if (result) {
              return *result;
            }

            remember(error(ManagedPhase::INPUT, node, result.error()));
          } catch (...) {
            remember(error(ManagedPhase::INPUT, node, TreeError::CALLBACK_FAILED));
          }

          return EventReply::HANDLED;
        });

      if (!bound) {
        return std::unexpected(error(ManagedPhase::BIND, node, bound.error()));
      }

      (*entry)->binding.template emplace<ActionBinding>(std::move(*bound));

      return {};
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @brief Register custom presentation work at the existing dirty-frame boundary.
   * @tparam T Concrete custom Widget type, including final types.
   * @param node Managed target, borrowed through tree.edit while the callback runs.
   * @param callback Called with widget and recovered focus. Read latest state, change only unequal
   * presentation values, and invalidate PAINT/LAYOUT if needed. Do not retain widget references.
   * @return Success or typed registration error; no idle polling is introduced.
   */
  template <class T>
  std::expected<void, ManagedError> onPrepare(Node<T> node, std::type_identity_t<ManagedPrepareHandler<T>> callback) {
    ui::detail::SetupFailureScope mask({}, nullptr, nullptr);
    ManagedPrepareHandler<T> incoming;

    incoming.swap(callback);
    auto allowed = boundary(ManagedPhase::BIND, node);

    if (!allowed) {
      return allowed;
    }

    auto entry = find(node);

    if (!entry || !incoming) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::INVALID_ARGUMENT));
    }

    try {
      entry->customSync =
        [this, node,
         callback = ui::detail::currentSceneCallback(facadeContext(), std::move(incoming))](Node<Widget> focused) {
          std::expected<void, TreeError> result;
          auto edited = app_.tree().edit(node, [&](T &widget) {
            result = callback(widget, focused);
          });

          return edited ? result : edited;
        };

      return {};
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    }
  }

  /** @param node Managed node whose style metadata will be staged.
   * @param target Owning custom identity; standard controls already have type Control.
   * @return Success staging the metadata for the next dirty frame, or validation error.
   */
  std::expected<void, ManagedError> style(Node<Widget> node, StyleTarget target);

  /** @param node Live scene-owned node whose style identity is changed.
   * @param value Case-sensitive id copied during this call; existing type/classes are preserved.
   * @return Atomic metadata update or typed style/liveness/allocation error.
   */
  std::expected<void, ManagedError> id(Node<Widget> node, std::string_view value);

  /** @param node Live scene-owned node whose style classes are changed.
   * @param values Owning ordered class names; duplicates are preserved and empty clears classes.
   * @return Atomic STYLE metadata update or typed boundary/liveness/allocation error.
   * Existing type, id, control identity and base types are preserved; no new subscription is retained.
   * Argument construction or transfer may throw before entry, as with style().
   */
  std::expected<void, ManagedError> classes(Node<Widget> node, std::vector<std::string> values);

  /** @param sheet Owning stylesheet installed with the existing atomic style engine.
   * @return Success or original StyleError. Layered mode updates reserved THEME with pending metadata
   * atomically and revokes its prior controller; legacy mode flushes registrations before whole replacement.
   */
  std::expected<void, ManagedError> theme(StyleSheet sheet);

  /** @brief Opt into owning style tiers; failure preserves pending registrations and legacy controllers.
   * @param options Aggregate owning layer limits, fixed after successful opt-in.
   * @return Success or the original STYLE boundary, budget or staging error.
   */
  std::expected<void, ManagedError> enableStyleLayers(StyleLayerOptions options = {});

  /**
   * @brief Atomically install owning declarations and provenance in an APPLICATION or USER layer.
   *
   * Legacy mode becomes layered in the same commit, retaining the old sheet in THEME.
   * Failure preserves mode, authority, pending registrations, computed values, and provenance.
   * Equal declarations with changed metadata alone do not call defaults, advance revision, or request redraw.
   *
   * @param tier APPLICATION or USER priority; base tiers are rejected.
   * @param name Nonempty tier identity; replacement preserves its handle and installation order.
   * @param document Borrowed mutable document, validated and deep-copied into immutable ownership before publication.
   * @param options Omitted limits adopt established budgets, or defaults at first enable; incompatible values reject.
   * @return Weak identity or typed STYLE/PSS boundary, validation, budget, identity, or allocation failure.
   *
   * Metadata has a separate MAX_PSS_DOCUMENT_BYTES logical budget per document.
   * Checked maxLayers times that limit bounds resident logical metadata; records also incur the layer payload charge.
   * Document copies and candidate sheets may coexist while staging. These limits do not cap RSS.
   * Coordinates are checked structurally; original bytes are unavailable for proving their exact positions.
   * Non-allocation errors retain a best-effort owning source label. NO_MEMORY never allocates a fallback label.
   * A facade may attach its already-owned immutable identity without allocating or changing the original cause.
   */
  std::expected<StyleLayerHandle, ManagedError> styleDocument(StyleTier tier, std::string_view name,
                                                              const PssDocument &document,
                                                              std::optional<StyleLayerOptions> options = std::nullopt);

  /**
   * @brief Copy every actual layer row in installation order on the UI thread.
   *
   * @return Owning names and shared immutable documents, or typed boundary/allocation failure.
   *
   * Unknown sources have null metadata. Legacy mode returns an empty snapshot.
   * Retained documents may outlive cleanup; observing handles never keep the scene alive.
   * Allocator reentry cannot mutate or retire the scene while the snapshot is copied.
   */
  std::expected<std::vector<StyleLayerSource>, ManagedError> styleSources() const;

  /**
   * @brief Validate an observing layer identity without resolving styles or invoking callbacks.
   *
   * @param handle UI-affine weak identity issued by this scene.
   * @return Success or typed STYLE boundary, wrong-thread, foreign, removed, or stale identity failure.
   */
  std::expected<void, ManagedError> validateStyleLayer(StyleLayerHandle handle) const;

  /** @param tier APPLICATION or USER priority.
   * @param name Nonempty tier-unique name, copied after budget admission.
   * @param sheet Borrowed declarations, normalized into engine ownership on success.
   * @return Weak observer or atomic STYLE failure.
   */
  std::expected<StyleLayerHandle, ManagedError> addLayer(StyleTier tier, std::string_view name,
                                                         const StyleSheet &sheet);
  /** @param handle Live non-base layer observer.
   * @param sheet Borrowed replacement preserving identity and installation order.
   * @return Effective invalidation or atomic STYLE failure.
   */
  std::expected<Invalidation, ManagedError> replaceLayer(StyleLayerHandle handle, const StyleSheet &sheet);
  /** @param handle Live layer observer; base removal clears declarations but retains the slot.
   * @return Effective invalidation or atomic STYLE failure.
   */
  std::expected<Invalidation, ManagedError> removeLayer(StyleLayerHandle handle);
  /** @param updates Borrowed unique existing-handle updates, committed together with pending metadata.
   * @return Effective invalidation or atomic STYLE failure; empty input without pending metadata is a no-op.
   */
  std::expected<Invalidation, ManagedError> updateLayers(std::span<const StyleLayerUpdate> updates);
  /** @param tier DEFAULTS or THEME slot.
   * @return Weak observer or STYLE boundary/argument error.
   */
  std::expected<StyleLayerHandle, ManagedError> baseLayer(StyleTier tier) const;
  /** @param sheet Borrowed DEFAULTS declarations below THEME and application/user overrides.
   * @return Effective invalidation or atomic STYLE failure.
   */
  std::expected<Invalidation, ManagedError> styleDefaults(const StyleSheet &sheet);

  /** @param callback Scene-level interceptor before routing; true suppresses routing, false continues.
   * Mutable captures persist between events. Empty clears the interceptor; replacement retains an active call.
   * @return Success or boundary/allocation error. Callback errors retain their complete ManagedError.
   */
  std::expected<void, ManagedError>
  onInput(std::function<std::expected<bool, ManagedError>(const InputEvent &)> callback);

  /** @brief Record an explicit error without changing runtime stop/recovery policy.
   * @param failure Original typed error; argument construction precedes this call.
   * @param contexts Borrowed breadcrumbs copied under the configured count and byte budgets.
   * @param origin Report call site; supply the earlier origin for deferred operations.
   * @return Success, WRONG_THREAD before any state access, or CLOSED. Overflow/context OOM
   * retain the original cause through bounded history/counters and the observer fallback.
   * Nested reports are collected but do not recursively invoke onError. No frame is requested.
   * Checked setup operations remain explicit expected results and are not automatically recorded.
   */
  std::expected<void, TreeError> reportError(ManagedError failure,
                                             std::span<const ManagedDiagnosticContext> contexts = {},
                                             std::source_location origin = std::source_location::current()) noexcept;

  /** @brief Retain or clear the UI error observer; empty clears it.
   * @param callback Borrowing observer called after recording, including history overflow.
   * It must not retain the diagnostic reference. Exceptions only increment diagnostic counters.
   * @return Success or typed registration error; WOULD_BLOCK while an observer is active.
   * Notifications precede terminal restoration; no output or continuation policy is imposed.
   */
  std::expected<void, ManagedError> onError(ManagedErrorHandler callback);

  /** @brief Copy the bounded error history on UI, including after close.
   * @return Owning snapshot, WRONG_THREAD, or NO_MEMORY with the history unchanged.
   * Inspection is allowed during onError; its current observerFailed flag is not final yet.
   */
  std::expected<ManagedDiagnosticBatch, TreeError> diagnostics() const;

  /** @brief Clear history and counters while preserving capacity and runtime first failure.
   * @return Success, WRONG_THREAD, or WOULD_BLOCK during onError; allowed after close.
   */
  std::expected<void, TreeError> clearErrors() noexcept;

  /** @brief Copy then clear history and counters; allocation failure leaves them unchanged.
   * @return Owning batch, WRONG_THREAD, WOULD_BLOCK during onError, or NO_MEMORY.
   * Allowed after close. Does not reset a runtime first failure or change stop policy.
   */
  std::expected<ManagedDiagnosticBatch, TreeError> drainErrors();

  /** @brief Create a scene-owned model and a weak typed UI handle.
   * @tparam T Immutable domain row satisfying Model<T>'s provider contract.
   * @param initial Non-null immutable initial snapshot, retained by the model.
   * @param options Positive existing model range, consumer and work limits.
   * @param prepared Model-owned preparation callback used by views without an explicit override.
   * @return Handle or original allocation/validation error in STATE phase.
   */
  template <class T>
  std::expected<ManagedModel<T>, ManagedError> model(std::shared_ptr<const ModelSnapshot<T>> initial,
                                                     ModelOptions options = {}, ManagedViewHandler<T> prepared = {});

  /** @brief Bind owning immutable rows to a fresh sink-only model using the existing UI transaction.
   * @tparam Source Exact ManagedSource<RowCollection<T>>, with copyable equality-comparable immutable T.
   * @param source Read-only collection owned by this scene; explicit IDs survive updates and reordering.
   * @param options Positive whole-collection and existing Model budgets.
   * @return Immediately initialized model or the original typed admission/allocation failure.
   * Changed source and model application are separate commits; failure preserves the last good model.
   * Its publisher returns WOULD_BLOCK. New bound lists clear missing selection using the complete ID index.
   */
  template <class Source>
    requires detail::ManagedCollectionSource<Source>
  std::expected<ManagedModel<typename detail::CollectionSource<std::remove_cvref_t<Source>>::Row>, ManagedError>
  model(Source &&source, CollectionModelOptions options = {});

  /** @param resource Explicit logical provider domain; independent of the mounted views.
   * @param session Current provider delivery session.
   * @param options Positive bounded metadata limits.
   * @return Scene-owned generic context or typed admission/allocation failure.
   */
  std::expected<ManagedNavigation, ManagedError> navigation(ModelResource resource, SourceStamp session,
                                                            NavigationOptions options = {});
  /** @param options Positive metadata bounds; no source-count limit or LRU eviction.
   * @return Independent scene-owned log checkpoint session or typed admission failure.
   * No Property slots, provider work, file access or mounted view are required.
   */
  std::expected<LogNavigation, ManagedError> logNavigation(LogCheckpointOptions options = {});

  /** @tparam T Immutable finite model row type.
   * @param model Original source model in this scene; projections bind explicitly later.
   * @param options Positive bounded metadata limits.
   * @return Independent context sharing the model's logical identity, or typed failure.
   */
  template <class T>
  std::expected<ManagedNavigation, ManagedError> navigation(ManagedModel<T> model, NavigationOptions options = {});

  /** @tparam T Immutable finite model row type.
   * @param model Original source model in this scene.
   * @param resource Explicit provider domain for reopen/integration.
   * @param session Existing provider delivery session.
   * @param options Positive bounded metadata limits.
   * @return Independent finite context or typed failure.
   */
  template <class T>
  std::expected<ManagedNavigation, ManagedError> navigation(ManagedModel<T> model, ModelResource resource,
                                                            SourceStamp session, NavigationOptions options = {});

  /** @tparam T Immutable row type shared with the bound list.
   * @param node Existing managed list in this scene.
   * @param navigation Scope-owned navigation context.
   * @param options Explicit projection and independent current/reading synchronization policy.
   * @return Checked binding admission; removing the view detaches only this adapter.
   */
  template <class T>
  std::expected<void, ManagedError> bindNavigation(Node<VirtualList<T>> node, ManagedNavigation navigation,
                                                   NavigationBindingOptions options = {});

  /** @tparam T Immutable row type shared with the bound table.
   * @param node Existing managed table in this scene.
   * @param navigation Scope-owned navigation context.
   * @param options Explicit projection and independent current/reading synchronization policy.
   * @return Checked binding admission; keyboard focus remains local to the table.
   */
  template <class T>
  std::expected<void, ManagedError> bindNavigation(Node<VirtualTable<T>> node, ManagedNavigation navigation,
                                                   NavigationBindingOptions options = {});

  /** @brief Mount a table with owned range, input binding, style and automatic preparation.
   * @tparam T Immutable model row accepted by the owning column delegates.
   * @param parent Managed parent; failure removes only the attempted child.
   * @param model Model belonging to this scene; no owner or pin escapes.
   * @param columns Column descriptions copied by the table.
   * @param options Existing table configuration, validated by preparation.
   * @param policy Existing layout policy for the table.
   * @param prepared Optional view override after preparation; empty uses the model's preparation callback.
   * Pending work without either callback is rejected with INVALID_ARGUMENT.
   * @return Observing node or typed error; standard input semantics are preserved.
   */
  template <class T>
  std::expected<Node<VirtualTable<T>>, ManagedError>
  virtualTable(Node<Widget> parent, ManagedModel<T> model,
               std::type_identity_t<std::span<const TableColumn<T>>> columns, VirtualTableOptions options = {},
               SizePolicy policy = DEFAULT_VIEWPORT_POLICY, std::type_identity_t<ManagedViewHandler<T>> prepared = {});

  /** @brief Mount a list with owned range, input binding, style and automatic preparation.
   * @tparam T Immutable row accepted by the owning text delegate.
   * @param parent Managed parent; failure removes only the attempted child.
   * @param model Model belonging to this scene.
   * @param delegate Owning row formatter, invoked only for visible rows.
   * @param options Existing list configuration, validated by preparation.
   * @param policy Existing layout policy for the list.
   * @param prepared Optional view override after preparation; empty uses model-owned preparation.
   * Pending work without either callback is rejected with INVALID_ARGUMENT.
   * @return Observing node or typed mount/bind error.
   */
  template <class T>
  std::expected<Node<VirtualList<T>>, ManagedError>
  virtualList(Node<Widget> parent, ManagedModel<T> model, std::type_identity_t<ManagedListFormatter<T>> delegate,
              VirtualListOptions options = {}, SizePolicy policy = DEFAULT_VIEWPORT_POLICY,
              std::type_identity_t<ManagedViewHandler<T>> prepared = {});

  /** @brief Atomically replace a managed list's model without replacing its node or presentation.
   * @tparam T Existing immutable row type shared by both models.
   * @param node Live list created by this scene's virtualList factory.
   * @param model Live replacement owned by this scene; admission performs no provider I/O.
   * @param prepared Omitted keeps a same-model override; a new model uses its own preparation callback.
   * An explicitly empty handler clears the override. @param options Remember/reset and bounded metadata policy.
   * @return Success or the original admission error with the old binding intact. Different models remember
   * independent current, selection and reading metadata; returning resolves stable IDs without a full scan.
   * The same model preserves its consumer and state; an explicit handler affects future preparations. UI only;
   * preparation, styling and diagnostic callbacks reject reentry with WOULD_BLOCK. Argument construction may throw.
   */
  template <class T>
  std::expected<void, ManagedError>
  setModel(Node<VirtualList<T>> node, ManagedModel<T> model,
           std::type_identity_t<std::optional<ManagedViewHandler<T>>> prepared = std::nullopt,
           ModelRebindOptions options = {});

  /** @brief Atomically replace a managed table's model, preserving columns, options and node identity.
   * @tparam T Existing immutable row type shared by both models.
   * @param node Live table created by this scene's virtualTable factory.
   * @param model Live replacement owned by this scene.
   * @param prepared Optional override with the same keep/replace/clear policy as the list overload.
   * @param options Remember/reset and bounded metadata policy.
   * @return Same admission, restoration, same-model and UI/reentry guarantees as the list overload.
   */
  template <class T>
  std::expected<void, ManagedError>
  setModel(Node<VirtualTable<T>> node, ManagedModel<T> model,
           std::type_identity_t<std::optional<ManagedViewHandler<T>>> prepared = std::nullopt,
           ModelRebindOptions options = {});

  /** @tparam T Immutable row type of the existing managed view.
   * @param node Live list in this scene.
   * @return No value before a restore attempt, or its current/reading/selection aggregate outcome.
   * The first unresolved channel determines a terminal/pending outcome; successful channels
   * aggregate to NEAREST if any required a proven neighbor, otherwise EXACT or known EMPTY.
   */
  template <class T>
  std::expected<std::optional<PositionResolution>, ManagedError> restoreStatus(Node<VirtualList<T>> node) const;
  /** @tparam T Immutable row type of the existing managed view.
   * @param node Live table. @return Same checked metadata-only outcome as the list overload.
   */
  template <class T>
  std::expected<std::optional<PositionResolution>, ManagedError> restoreStatus(Node<VirtualTable<T>> node) const;

  /** @brief Mount a chart with owned range, style and automatic preparation.
   * @tparam T Immutable row projected into an optional OHLC value.
   * @param parent Managed parent; failure removes only the attempted child.
   * @param model Model belonging to this scene.
   * @param accessor Owning OHLC projection; nullopt introduces a gap.
   * @param options Existing chart mode, width and glyph configuration.
   * @param first Optional source of the first row; empty means zero. Runs in registration order.
   * @param prepared Optional view override after preparation; empty uses model-owned preparation.
   * Pending work without either callback is rejected with INVALID_ARGUMENT.
   * @param policy Owning viewport constraints; explicit policies remain authoritative.
   * @param traces Optional owning additional ready-value projectors from this model.
   * @param color Optional primary-style projector, invoked only during preparation.
   * @return Observing node or typed mount/bind error; chart adds no input binding.
   */
  template <class T>
  std::expected<Node<Chart<T>>, ManagedError>
  chart(Node<Widget> parent, ManagedModel<T> model, std::type_identity_t<ManagedChartAccessor<T>> accessor,
        ChartOptions options = {}, ManagedChartOrigin first = {},
        std::type_identity_t<ManagedViewHandler<T>> prepared = {}, SizePolicy policy = DEFAULT_VIEWPORT_POLICY,
        std::vector<ChartTrace<T>> traces = std::vector<ChartTrace<T>>(0),
        std::function<CellStyle(const T &)> color = {});

  /// @return True while a managed virtual view requires layout-driven preparation.
  /** @param parent Checked receiving parent in this scene.
   * @param options Owning finite indicator configuration, validated before publication.
   * @param style Manual active/dim defaults beneath existing theme rules.
   * @param policy Existing size constraints.
   * @param resolver Optional synchronous label localization adapter, never retained after mounting.
   * @return Live indicator with node-scoped animation, or original typed setup/ownership failure.
   */
  std::expected<Node<Spinner>, ManagedError> spinner(Node<Widget> parent, SpinnerOptions options = {},
                                                     ControlStyle style = {},
                                                     SizePolicy policy = DEFAULT_CONTENT_POLICY,
                                                     SpinnerLabelResolver resolver = {});

  bool usesPreparedLayout() const noexcept override;
  /** @return True while mounted scroll areas or active prepared-layout activities need copied geometry. */
  bool usesGeometrySnapshot() const noexcept override;
  /** @return True while any mounted scroll registration requires the session input profile,
   * including hidden, disabled or read-only controls; ordinary scenes return false without a walk.
   */
  bool requiresPointerMotion() const noexcept override;
  /** @return True when a registered tooltip requests optional unbuttoned motion from the native adapter. */
  bool requiresHoverMotion() const noexcept override;

  /** @brief Read an owning final arranged value without performing layout or reporting errors.
   * @param node Full identity of a managed widget in this scene.
   * @return Final geometry, or typed affinity/liveness/reentry/INVALID_GEOMETRY failure.
   * Invalidation or any rearrangement revokes it until the next successful final frame.
   */
  std::expected<NodeGeometry, ManagedError> geometry(Node<Widget> node) const;

  /** @brief Read ready physical rows after successful final layout publication.
   * @tparam T Immutable domain row type retained by the resulting pin.
   * @param node Original managed table identity; removal never retargets another node.
   * @return Owning stable ready range, or exact access/preparation/provider failure; never reports errors.
   * @note UI-affine, outside preparation and tree frames. Hidden tables successfully yield no rows.
   */
  template <class T>
  std::expected<VisibleModelSnapshot<T>, VisibleModelError> visibleModelSnapshot(Node<VirtualTable<T>> node) const;

  /** @tparam Callback Owning compact action accepting const NodeGeometry& or no arguments.
   * @param node Live managed widget whose local, surface and clip bounds are observed.
   * @param callback Void, checked TreeError or EditorCommandResult callback owned by this scene.
   * @param origin Registration site retained in diagnostics.
   * @return Success or typed admission/budget/allocation failure, without partial registration.
   * Initial valid and changed values arrive on a subsequent UI scheduler dispatch outside frames.
   * Hidden/removal/close cancel pending values. Copy the callback argument to retain its owning value.
   */
  template <class Callback>
    requires detail::ManagedAction<Callback, NodeGeometry>
  std::expected<void, ManagedError> onLayout(Node<Widget> node, Callback callback,
                                             std::source_location origin = std::source_location::current()) {
    auto allowed = boundary(ManagedPhase::BIND, node);
    if (!allowed) {
      return allowed;
    }
    try {
      return registerLayout(node, actionAdapter<NodeGeometry>(std::move(callback), origin), origin);
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, node, TreeError::CALLBACK_FAILED));
    }
  }

  /** @param app Same borrowed application used at creation.
   * @return Success after final observation publication or original typed failure.
   */
  std::expected<void, TreeError> completedLayout(Application &app) override;
  /** @param app Same borrowed application used at creation.
   * @return Success after bounded pending-publication recovery or original typed failure.
   */
  std::expected<void, TreeError> afterDispatch(Application &app) override;
  /** @return Whether this scene owns undelivered layout work; unrelated DATA does not extend EOF. */
  bool hasPendingLayout() const noexcept override;

  /** @brief Prepare registered views from the pins captured by prepare(), in registration order.
   * @param app Same application used at creation.
   * @param snapshot Owning layout for this pass; hidden views retain cancellation semantics.
   * @return Original TreeError; run() also preserves the managed phase and failing node.
   */
  std::expected<void, TreeError> prepareViews(Application &app, const LayoutSnapshot &snapshot) override;

  /** @return True when a fluent asynchronous binding requires the existing background service. */
  bool requiresBackgroundExecutor() const noexcept override {
    return asyncEnabled_;
  }

  /** @param stop Optional cooperative cancellation.
   * @return Runner statistics or complete managed, runner/restoration and cleanup error.
   */
  std::expected<ApplicationStats, ManagedError> run(std::stop_token stop = {});

  /** @param terminal Borrowed existing replay/custom transport, required to outlive run.
   * @param stop Optional cooperative cancellation.
   * @return Runner statistics or complete managed, runner/restoration and cleanup error.
   */
  std::expected<ApplicationStats, ManagedError> run(ApplicationTerminal &terminal, std::stop_token stop = {});

  /** @param delegate Borrowed decorator for this scene's existing Application; it must forward the managed
   * lifecycle/input/preparation hooks and capability queries. Both owners must survive this synchronous call.
   * @param terminal Borrowed existing transport, required to outlive run.
   * @param stop Optional cooperative cancellation.
   * @return Runner statistics or complete managed, runner/restoration and cleanup error.
   * Uses the same runtime/input/writer and owner, reentry and active-session guards as run(terminal, stop).
   * A decorator must use this entry point to retain managed callback failures that stop the runtime.
   */
  std::expected<ApplicationStats, ManagedError> run(ApplicationScene &delegate, ApplicationTerminal &terminal,
                                                    std::stop_token stop = {});

  /** @param terminal Ready-only transport borrowed until terminal step or destruction.
   * @param stop Cooperative cancellation sampled by each ready operation.
   * @return Success or complete managed start failure. UI-only and single-use.
   */
  std::expected<void, ManagedError> start(ApplicationReadyTerminal &terminal, std::stop_token stop = {});

  /** @return One bounded ready step or terminal managed failure; terminal results are retained.
   * UI-only; reentry is rejected without changing the active session.
   */
  std::expected<ApplicationStep, ManagedError> step();

  /** @brief Idempotently retire callbacks and subtree; properties survive until scene destruction.
   * A facade-installed shutdown action runs once before root/model retirement. Its failure does not skip
   * subtree cleanup; an independent tree cleanup failure is retained in the shutdown error's cleanup field.
   * @return Success, WRONG_THREAD, WOULD_BLOCK during an active session, managed preparation/frame or close reentry,
   * an exact facade shutdown failure, or tree cleanup error.
   */
  std::expected<void, ManagedError> close();

  /** @param app The same borrowed Application used at creation.
   * @param size Current viewport; custom layout remains the existing tree layout's responsibility.
   * @return Compatibility bridge error; run() retains complete managed details.
   */
  std::expected<void, TreeError> prepare(Application &app, CellSize size) override;

  /** @param app The same borrowed Application used at creation.
   * @param event Owning input borrowed for this call only.
   * @return Whether interception consumed the event, or compatibility bridge error.
   */
  std::expected<bool, TreeError> input(Application &app, const InputEvent &event) override;

  /** @param app The same runtime, already stopped by Application; cleanup failure is retained by run(). */
  void stop(Application &app) override;

private:
  template <std::equality_comparable T, class Value>
  std::expected<ManagedState<T>, ManagedError> stateFrom(Value &&initial, Invalidation kind, PropertyOptions options) {
    auto allowed = boundary(ManagedPhase::STATE, root_);

    if (!allowed) {
      return std::unexpected(allowed.error());
    }

    if (kind != Invalidation::PAINT && kind != Invalidation::LAYOUT) {
      return std::unexpected(error(ManagedPhase::STATE, root_, TreeError::INVALID_ARGUMENT));
    }

    if (!liveText_.empty() || !originProperties_.empty()) {
      pruneLiveText();
    }
    if (properties_.size() >= options_.maxStates) {
      return std::unexpected(error(ManagedPhase::STATE, root_, TreeError::NODE_LIMIT));
    }

    auto created = Property<T>::create(app_.tree(), rowOrigin_ ? rowOrigin_->node : root_, std::forward<Value>(initial),
                                       kind, options);

    if (!created) {
      return std::unexpected(error(ManagedPhase::STATE, root_, created.error()));
    }

    try {
      std::shared_ptr<Property<T>> model(std::move(*created));
      ManagedState<T> handle;

      handle.model_ = model;
      handle.facade_ = facade_;
      handle.lifetime_ = lifetime_;
      handle.owner_ = owner_;
      handle.scene_ = root_.id();
      handle.origin_ = rowOrigin_;
      ownRowProperty(model);
      properties_.push_back(std::move(model));

      return handle;
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::STATE, root_, TreeError::NO_MEMORY));
    }
  }

  struct OriginProperty {
    std::shared_ptr<detail::ManagedOrigin> origin;
    std::weak_ptr<void> property;
    Node<Widget> receiver;
  };

  void ownRowProperty(const std::shared_ptr<void> &property) {
    if (rowOrigin_) {
      originProperties_.push_back({rowOrigin_, property, rowOrigin_->node});
    }
  }

  struct LiveTextRecord {
    std::shared_ptr<detail::ManagedOrigin> origin;
    int kind{};
    PropertyOptions options;
    bool publicUse{};
    std::shared_ptr<Property<GraphemeText>> property;
    std::function<std::expected<std::optional<GraphemeText>, ManagedError>(const GraphemeText *)> capture;
    std::function<std::expected<std::optional<GraphemeText>, ManagedError>()> validateModel;
    const char *operation{};
    std::source_location registered;
  };

  std::expected<ManagedSource<GraphemeText>, ManagedError> attachLiveText(const ui::TextSource &source,
                                                                          PropertyOptions options,
                                                                          std::source_location registered,
                                                                          bool publicUse);
  std::expected<bool, TreeError> captureLiveText();
  void pruneLiveText() noexcept;

  struct ObserverRecord {
    ManagedScene *scene{};
    Node<Widget> node;
    std::shared_ptr<detail::ManagedOrigin> inputOrigin;
    std::weak_ptr<detail::ManagedOrigin> recoveryOrigin;
    Subscription subscription;
    std::function<std::expected<std::uint64_t, TreeError>()> revision;
    std::function<std::expected<std::uint64_t, TreeError>(const std::shared_ptr<ObserverRecord> &)> deliver;
    std::shared_ptr<std::optional<TextError>> textFailure;
    std::optional<std::uint64_t> successful;
    std::optional<ManagedError> shortFailure;
    const void *shortAttempt{};
    bool promotesFailure{};
    bool runtime{true};
    const char *operation{};
    std::source_location origin{};
    bool initialPending{true};
    bool failed{};
    bool running{};
    bool retired{};

    static void collectShortFailure(void *owner, ui::detail::SetupFailureEvent event, ManagedError *failure,
                                    const void *attempt) noexcept {
      auto &record = *static_cast<ObserverRecord *>(owner);
      if (event == ui::detail::SetupFailureEvent::LATCH && !record.shortFailure && failure) {
        record.shortFailure = *failure;
        record.shortAttempt = attempt;
        auto &scene = *record.scene;
        if (record.runtime && !scene.failure_ && scene.shortReported(*failure)) {
          // LATCH precedes recordError without intervening user code. Reserve that exact diagnostic receipt;
          // clearErrors already revokes it if user code explicitly clears history after the short operation.
          scene.failure_ = *failure;
          scene.failureDiagnostic_ =
            scene.errorCount_ < scene.errors_.size() ? std::optional<std::size_t>(scene.errorCount_) : std::nullopt;
          record.promotesFailure = true;
        }
      }
      if (event == ui::detail::SetupFailureEvent::NOTIFY && attempt == record.shortAttempt && record.promotesFailure) {
        record.scene->failureNotified_ = true;
      }
      if (event == ui::detail::SetupFailureEvent::END_ATTEMPT && attempt == record.shortAttempt) {
        record.shortAttempt = nullptr;
      }
    }
  };

  std::expected<void, ManagedError> observerAdmission(Node<Widget> node);
  template <class T, class Callback>
  void prepareObserverRecord(const std::shared_ptr<ObserverRecord> &record, const std::shared_ptr<Property<T>> &source,
                             Callback &&callback);
  template <class W, class T>
  std::expected<Subscription, TreeError> connectObserverRecord(Node<W> receiver,
                                                               const std::shared_ptr<Property<T>> &source,
                                                               const std::shared_ptr<ObserverRecord> &record);
  std::expected<void, TreeError> invokeObserver(const std::shared_ptr<ObserverRecord> &record, ManagedPhase phase);
  std::expected<void, TreeError> recoverObservers(std::size_t maxPasses = 0, bool *invoked = nullptr,
                                                  bool *pending = nullptr, bool deferFailedLive = false);
  std::expected<bool, TreeError> observerLive(const std::shared_ptr<ObserverRecord> &record);
  void pruneObservers() noexcept;

  bool observerMountPending() const noexcept {
    return coldMountPending_ || (mountDepth_ && (!observers_.empty() || !dataStates_.empty())) ||
           dataStateMountPending();
  }

  template <class Value, class Callback>
  std::expected<void, ManagedError> onShortcutActions(Value &&shortcut, Callback &action,
                                                      detail::ShortcutActions actions, ShortcutOptions options,
                                                      std::source_location origin) {
    auto allowed = keyBoundary();

    if (!allowed) {
      return allowed;
    }

    const auto valid = validateShortcut(shortcut, options);

    if (!valid) {
      auto failure = error(ManagedPhase::BIND, root_, TreeError::INVALID_ARGUMENT);

      failure.shortcut = valid.error();

      return std::unexpected(std::move(failure));
    }

    if (keyHandlers_ >= options_.maxKeyHandlers) {
      return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::NODE_LIMIT));
    }

    try {
      auto reusable = prepareReusableAction(action);
      if (!reusable) {
        return reusable;
      }

      // Avoid both caller-side transfers and noexcept debug-vector moves before the checked boundary.
      Shortcut owned(std::forward<Value>(shortcut));
      auto adapter = actionAdapter<KeyEvent>(std::move(action), origin);

      if (!adapter) {
        return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::INVALID_ARGUMENT));
      }

      return registerShortcut(std::move(owned), std::move(adapter), actions, origin);
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::NO_MEMORY));
    } catch (...) {
      return std::unexpected(error(ManagedPhase::BIND, root_, TreeError::CALLBACK_FAILED));
    }
  }

  struct KeyRecord;
  struct KeySnapshot;

  struct KeyTransaction {
    bool &active;
    std::shared_ptr<KeySnapshot> previous;
    std::shared_ptr<std::function<std::expected<bool, ManagedError>(const InputEvent &)>> input;
    std::uint64_t revision, focus, tree;
    Node<Widget> owner;

    explicit KeyTransaction(ManagedScene &scene)
        : active(scene.keyStaging_), previous(scene.keys_), input(scene.input_), revision(scene.keyRevision_),
          focus(scene.app_.router().focusGeneration()), tree(scene.app_.tree().inputGeneration()) {
      active = true;
    }

    ~KeyTransaction() {
      active = false;
    }

    void release() noexcept {
      active = false;
    }
  };
  enum class KeyChange {
    ENABLED,
    VISIBLE,
    TEXT,
    REBIND,
    UNBIND,
    REMOVE
  };
  struct KeyPending;

  std::expected<void, ManagedError> registerLegacyKey(KeyEvent chord,
                                                      std::function<EditorCommandResult(const KeyEvent &)> action);
  std::expected<void, ManagedError> registerShortcut(Shortcut &&shortcut,
                                                     std::function<EditorCommandResult(const KeyEvent &)> action,
                                                     detail::ShortcutActions actions, std::source_location origin);
  std::expected<void, ManagedError> publishKey(std::shared_ptr<KeyRecord> record);
  std::expected<bool, ManagedError> dispatchKeys(const std::shared_ptr<KeySnapshot> &snapshot, const InputEvent &event);
  std::expected<bool, ManagedError> invokeKey(const std::shared_ptr<KeyRecord> &record, const KeyEvent &event);
  std::expected<bool, ManagedError> waitForKey(const std::shared_ptr<KeySnapshot> &snapshot,
                                               const std::shared_ptr<KeyRecord> &winner, std::size_t depth);
  static void resetKeys(KeyPending &pending) noexcept;
  std::expected<KeyBinding, ManagedError>
  registerAnnotatedKey(const KeySelection &selection, KeyInfo info,
                       std::function<EditorCommandResult(const KeyEvent &)> action, std::source_location origin,
                       KeyTransaction &transaction);
  std::expected<void, ManagedError> keyBoundary() const;
  std::expected<void, ManagedError> keyPreflight(KeyInfo &info);
  std::expected<void, ManagedError> changeKey(KeyBindingId id, KeyChange change, bool value = false,
                                              const KeySelection *selection = nullptr, const KeyInfo *text = nullptr);
  std::expected<void, ManagedError> observeKeyScopes();
  std::expected<std::shared_ptr<const KeyBindingsSnapshot>, ManagedError> readKeyProjection(bool recover);
  std::expected<void, TreeError> prepareKeyHelp(const std::shared_ptr<detail::KeyHelpRecord> &record,
                                                const LayoutSnapshot &snapshot);
  std::expected<void, ManagedError>
  checkKeyProjectionBudget(const detail::KeyHelpRecord *replacement,
                           const std::shared_ptr<const KeyBindingsSnapshot> &projection, std::size_t projectionBytes,
                           std::size_t textBytes);
  std::expected<void, ManagedError> changeHelp(Node<Widget> node, bool opening);
  std::uint64_t helpActivation(Node<Widget> node) const noexcept;
  std::weak_ptr<detail::ActionCancellation> helpScope(Node<Widget> node) const noexcept;
  std::expected<GraphemeText, ManagedError> keyText(const TextValue &value, const KeyTextResolver &resolver,
                                                    std::size_t limit, bool label);
  KeyEligibility keyEligibility(const KeyRecord &record, Node<Widget> focus) const;
  std::expected<void, ManagedError> publishKeyCandidate(std::shared_ptr<KeySnapshot> snapshot, bool preserve,
                                                        KeyTransaction &transaction, KeyBinding *result = nullptr,
                                                        const std::shared_ptr<detail::KeyBindingSlot> &slot = {});
  friend class KeyBinding;

  friend struct style::ct::detail::Access;
  friend struct ui::detail::Access;
  friend struct ui::detail::RowAccess;
  friend struct ui::detail::RefAccess;
  friend struct ui::detail::SceneAccess;
  friend struct ui::detail::ClickAccess;
  friend struct ui::detail::EditorEventAccess;
  friend struct ui::detail::ChangeAccess;
  friend struct ui::detail::NamedAccess;
  friend struct ui::detail::LayoutAccess;
  friend struct ui::detail::MessageAccess;
  friend struct ui::detail::NotificationAccess;
  friend class ui::NotificationCenter;
  friend struct ui::detail::KeyHelpAccess;
  friend struct ui::detail::ThemeSelectionAccess;
  friend struct ui::detail::ThemeSelectorAccess;
  friend struct ui::detail::ActionAccess;
  friend struct ui::detail::MenuBarAccess;
  friend struct ui::detail::AsyncAccess;
  friend struct detail::ManagedScrollTestAccess;
  friend class ManagedNavigation;

  struct Entry;
  std::shared_ptr<detail::MessageRecord> findMessage(Node<Widget> node) const;
  std::expected<void, TreeError> chooseMessage(const std::shared_ptr<detail::MessageRecord> &record,
                                               MessageChoice choice);
  bool messageOwner(Node<Widget> owner) const;
  bool messageWithin(Node<Widget> root, Node<Widget> node) const;
  std::expected<Node<Widget>, TreeError> messageParent(Node<Widget> node) const;
  std::expected<void, TreeError> prepareMessages();
  void retireMessages() noexcept;
  void completeMessage(const std::shared_ptr<detail::MessageRecord> &record,
                       const std::expected<void, ManagedError> &result, bool opening, bool committed);
  void deliverMessage(const std::shared_ptr<detail::MessageRequest> &request);
  std::shared_ptr<detail::DialogRecord> findDialog(Node<Widget> node) const;
  std::expected<std::shared_ptr<detail::NotificationRecord>, ManagedError>
  makeNotifications(Node<Widget> wrapper, Node<Widget> body, const NotificationOptions &options,
                    std::vector<Node<Widget>> &created);
  std::expected<void, ManagedError> finalizeNotifications(const std::shared_ptr<detail::NotificationRecord> &record);
  std::expected<ToastPostReceipt, ManagedError> postToast(const std::shared_ptr<detail::NotificationRecord> &record,
                                                          const ui::ToastMessage &message);
  std::expected<void, ManagedError> toastCommand(const std::shared_ptr<detail::NotificationRecord> &record,
                                                 detail::ToastCommand command, std::optional<ToastId> id, bool flag);
  std::expected<std::shared_ptr<const NotificationSnapshot>, ManagedError>
  notificationSnapshot(const std::shared_ptr<detail::NotificationRecord> &record) const;
  std::expected<void, ManagedError> stageNotifications(const std::shared_ptr<detail::NotificationRecord> &record,
                                                       detail::ToastCandidate &candidate, ManagedPhase phase,
                                                       bool firstPresentation = false);
  std::expected<void, ManagedError> commitNotifications(const std::shared_ptr<detail::NotificationRecord> &record,
                                                        detail::ToastCandidate &candidate, ManagedPhase phase);
  std::expected<void, ManagedError> activateToast(const std::shared_ptr<detail::NotificationRecord> &record,
                                                  ToastId id);
  std::expected<void, TreeError> prepareNotifications(bool firstPresentation = false);
  bool notificationEligible(const std::shared_ptr<detail::NotificationRecord> &record, bool geometry) const;
  void notificationTimer(const std::weak_ptr<detail::NotificationRecord> &record,
                         const std::shared_ptr<detail::ToastTimerMarker> &marker);
  void retireNotifications() noexcept;
  std::array<CellStyle, 5> notificationStyles(const std::shared_ptr<detail::NotificationRecord> &record,
                                              const detail::ToastPayload &payload, NodeId node,
                                              bool alert) const noexcept;
  Invalidation invalidateNotificationStyles() noexcept;
  std::expected<void, TreeError> changeDialog(Node<Widget> node, bool open, DialogDismissReason reason,
                                              detail::PassiveDialogGeometry *geometry = nullptr);
  std::expected<void, ManagedError> dialogCommand(Node<Widget> node, bool opening, DialogDismissReason reason,
                                                  detail::PassiveDialogGeometry *geometry = nullptr);
  bool tooltipGeometryCurrent(const detail::PassiveDialogGeometry &geometry) const noexcept;
  std::expected<void, TreeError> prepareDialogs();
  std::expected<void, TreeError> prepareTooltips();
  std::expected<void, TreeError> removeTooltips(Node<Widget> root);
  std::expected<void, TreeError> tooltipInput(const InputEvent &event);
  bool modalDialogInput();
  void retireDialogs() noexcept;
  std::expected<Node<Widget>, ManagedError> makeDialogPanel(Node<Dialog> node, BorderOptions options);
  std::expected<Node<Widget>, ManagedError> makeDialogPanel(Node<Dialog> node, FrameOptions options,
                                                            DialogCloseOptions close);
  std::expected<Node<Column>, ManagedError> makeDialogContent(Node<Widget> parent, LinearOptions options);
  std::expected<void, ManagedError> installDialogClose(const std::shared_ptr<detail::DialogRecord> &record);
  std::expected<void, ManagedError>
  setDialogDismiss(Node<Dialog> node, std::function<std::expected<void, TreeError>(DialogDismissReason)> callback);

  struct LayoutValue {
    NodeGeometry geometry;
    std::uint64_t revision{};
  };

  struct LayoutRecord {
    Node<Widget> node;
    std::function<EditorCommandResult(const NodeGeometry &)> action;
    std::source_location origin;
    SchedulerConnection<LayoutValue> connection;
    std::shared_ptr<const LayoutValue> pending;
    std::optional<NodeGeometry> delivered;
    std::uint64_t visibilityRevision{};
    bool queued{};
    std::size_t rejected{};
    bool retired{};
  };

  std::expected<void, ManagedError> registerLayout(Node<Widget> node,
                                                   std::function<EditorCommandResult(const NodeGeometry &)> action,
                                                   std::source_location origin);
  void retireLayouts(Entry &entry) noexcept;
  void deliverLayout(const std::shared_ptr<LayoutRecord> &record, std::shared_ptr<const LayoutValue> value);
  std::expected<void, TreeError> publishLayout(const std::shared_ptr<LayoutRecord> &record);

  struct ClickRecord {
    std::function<EditorCommandResult(ui::ClickParams &)> action;
    std::source_location origin;
  };

  struct ClickChain {
    // MSVC Debug's noexcept default constructor allocates a proxy; the count constructor is checked.
    std::vector<std::shared_ptr<ClickRecord>> records = std::vector<std::shared_ptr<ClickRecord>>(0);
    bool retired{};
  };

  struct EditorEventRecord {
    std::variant<std::function<EditorCommandResult(const TextEditedEvent &)>,
                 std::function<EditorCommandResult(const EditingFinishedEvent &)>>
      action;
    std::source_location origin;
  };

  struct EditorEventChain {
    std::vector<std::shared_ptr<EditorEventRecord>> records = std::vector<std::shared_ptr<EditorEventRecord>>(0);
    bool retired{};
  };

  struct ChangeRecord {
    std::variant<std::function<EditorCommandResult(const PropertyUpdate<bool> &)>,
                 std::function<EditorCommandResult(const PropertyUpdate<CheckState> &)>,
                 std::function<EditorCommandResult(const PropertyUpdate<RadioGroupValue> &)>>
      action;
    std::source_location origin;
  };

  struct ChangeChain {
    std::vector<std::shared_ptr<ChangeRecord>> records = std::vector<std::shared_ptr<ChangeRecord>>(0);
    bool boolean{};
    bool radio{};
    bool retired{};
  };

  std::expected<bool, ManagedError> changeModel(Node<CheckBox> node);
  std::expected<std::shared_ptr<detail::ManagedSliderRecord>, ManagedError> sliderRecord(Node<Slider>, ManagedPhase);
  std::expected<std::shared_ptr<detail::ManagedSpinBoxRecord>, ManagedError> spinBoxRecord(Node<SpinBox>, ManagedPhase);
  std::expected<double, ManagedError> spinBoxValue(Node<SpinBox>);
  std::expected<SpinBoxResult, ManagedError> setSpinBoxValue(Node<SpinBox>, double);
  std::expected<Node<LineEdit>, ManagedError> spinBoxEditor(Node<SpinBox>);
  std::expected<void, ManagedError>
    registerNumericChange(Node<SpinBox>, std::function<EditorCommandResult(const PropertyUpdate<NumericValue> &)>,
                          std::source_location);
  std::expected<double, ManagedError> sliderValue(Node<Slider> node);
  std::expected<PropertyUpdate<NumericValue>, ManagedError> setSliderValue(Node<Slider> node, double value);
  std::expected<void, ManagedError>
    registerNumericChange(Node<Slider>, std::function<EditorCommandResult(const PropertyUpdate<NumericValue> &)>,
                          std::source_location);
  std::expected<void, ManagedError>
    registerNumericFinished(Node<Slider>, std::function<EditorCommandResult(const SliderOperationEvent &)>,
                            std::source_location);
  void retireNumeric(Entry &entry) noexcept;
  template <class Event>
  void dispatchNumeric(Node<Slider>, const std::shared_ptr<detail::ManagedSliderRecord> &,
                       const std::weak_ptr<const void> &, const Event &, std::size_t count);
  std::expected<void, ManagedError> registerChange(Node<Widget> node, ChangeRecord record);
  void retireChanges(Entry &entry) noexcept;
  template <class T>
  std::function<void(std::expected<PropertyUpdate<T>, TreeError>)>
  checkboxCallback(Node<Widget> node, std::shared_ptr<ChangeChain> chain,
                   std::function<std::expected<void, TreeError>(std::expected<PropertyUpdate<T>, TreeError>)> changed);
  template <class T>
  void dispatchChange(Node<Widget> node, const std::shared_ptr<ChangeChain> &chain,
                      const std::weak_ptr<const void> &lifetime, const PropertyUpdate<T> &receipt, std::size_t count);

  std::expected<void, ManagedError> registerEditing(Node<LineEdit> node, EditorEventRecord record);
  std::expected<void, ManagedError> bindEditor(Node<LineEdit>, ManagedState<std::string>,
                                               std::function<std::expected<void, TreeError>(LineEditResult)>,
                                               std::shared_ptr<Clipboard>, std::function<bool(std::string_view)>,
                                               std::optional<InputMask>);
  void retireEditing(Entry &entry) noexcept;
  template <class Event>
  void dispatchEditing(Node<LineEdit> node, const std::shared_ptr<EditorEventChain> &chain,
                       const std::weak_ptr<const void> &lifetime, const Event &event);

  bool spinnerEligible(Node<Spinner> node) const;
  std::expected<void, TreeError> prepareSpinners();
  void stopSpinners() noexcept;
  std::expected<void, TreeError> armSpinner(const std::shared_ptr<detail::SpinnerState> &record);
  void tickSpinner(const std::shared_ptr<detail::SpinnerState> &record, std::uint64_t generation);
  std::vector<std::weak_ptr<detail::SpinnerState>> spinners_ = std::vector<std::weak_ptr<detail::SpinnerState>>(0);

  struct CaptionBinding {
    std::variant<Node<Control>, Node<Border>> node;
    ManagedState<std::string> model;
    std::optional<std::uint64_t> revision;
    std::shared_ptr<ui::detail::ValueCaptionBinding> source;
  };

  std::expected<Node<DataStateView>, ManagedError> beginDataState(Node<Widget> parent, DataPresentation initial,
                                                                  DataStateConfig config, bool automatic = false);
  template <class Source>
  std::expected<Node<DataStateView>, ManagedError> beginBoundDataState(Node<Widget> parent, Source source,
                                                                       DataStateConfig config);
  template <class Content>
  std::expected<void, ManagedError> finishDataState(Node<Widget> root, Node<Content> body, bool automatic);
  std::expected<void, TreeError> applyDataState(const std::shared_ptr<detail::DataStateRecord> &record,
                                                DataPresentation value);
  std::expected<void, TreeError> prepareDataStates(const LayoutSnapshot &layout);
  std::expected<void, TreeError> animateDataState(const std::shared_ptr<detail::DataStateRecord> &record);
  std::expected<bool, TreeError> reserveDataTimer(const std::shared_ptr<detail::DataStateRecord> &record,
                                                  DataPhase phase, Subscription &reserved);
  void tickDataState(const std::shared_ptr<detail::DataStateRecord> &record, std::uint64_t generation);
  void pruneDataStates() noexcept;
  bool dataStateMountPending() const noexcept;
  std::expected<Node<Widget>, TreeError> repairDataFocus();
  std::vector<std::shared_ptr<detail::DataStateRecord>> dataStates_ =
    std::vector<std::shared_ptr<detail::DataStateRecord>>(0);
  std::shared_ptr<detail::DataStateOwner> dataStateOwner_;

  struct PasswordFeedback {
    bool active{};
    std::optional<ManagedError> reported;
  };

  struct DeliveryRegistration {
    Subscription subscription;
    std::weak_ptr<const void> liveness;
  };

  struct Entry {
    Node<Widget> companion; ///< Attempt-owned external popup, retired with this logical owner.
    Node<Widget> node;
    std::shared_ptr<StyleTarget> target;
    std::variant<std::monostate, ActionBinding, CheckBoxBinding, CheckStateBinding, RadioGroupBinding, LineEditBinding,
                 PasswordBinding, SliderBinding, SpinBoxBinding, std::shared_ptr<LineEditBinding>>
      binding;

    LineEditBinding *editorBinding() {
      if (auto *direct = std::get_if<LineEditBinding>(&binding)) {
        return direct;
      }
      auto *shared = std::get_if<std::shared_ptr<LineEditBinding>>(&binding);
      return shared ? shared->get() : nullptr;
    }

    std::shared_ptr<PasswordFeedback> passwordFeedback;
    std::unique_ptr<CaptionBinding> caption;
    std::unique_ptr<ManagedState<std::string>> textModel;
    ActionBinding focusScope;
    std::function<std::expected<void, TreeError>(Node<Widget>)> sync;
    std::function<std::expected<void, TreeError>(Node<Widget>)> customSync;
    std::function<std::expected<void, TreeError>(const LayoutSnapshot &)> viewPrepare;
    std::shared_ptr<detail::KeyHelpRecord> keyHelp;
    std::weak_ptr<detail::ManagedModelSource> viewSource;
    bool stylePending{};
    bool removed{};
    std::shared_ptr<ClickChain> clicks;
    std::shared_ptr<EditorEventChain> editing;
    std::shared_ptr<ChangeChain> changes;
    std::vector<DeliveryRegistration> deliveries = std::vector<DeliveryRegistration>(0);
    std::shared_ptr<detail::ScrollIntentRecord> scrollIntent;
    std::shared_ptr<detail::ManagedScrollState> scrollOwner;
    std::shared_ptr<ScrollController> scrollController;
    Node<Widget> scrollArea;
    bool regionalLayoutOwner{};
  };

  template <class T, class... Args>
    requires std::derived_from<T, Widget>
  std::expected<Node<T>, ManagedError> emplaceConfigured(Node<Widget> parent, std::optional<bool> scrollWriter,
                                                         Args &&...args);
  std::expected<void, TreeError> attachScroll(const std::shared_ptr<Entry> &entry, Node<ScrollArea> node, bool writer);
  std::expected<void, TreeError> attachScroll(const std::shared_ptr<Entry> &entry, Node<ScrollBar> node, bool writer);
  std::expected<void, TreeError> attachScroll(const std::shared_ptr<Entry> &entry, Node<Widget> node, bool writer);
  std::expected<void, TreeError> attachScrollValues(const std::shared_ptr<Entry> &entry);
  void publishScroll(const std::shared_ptr<Entry> &entry) noexcept;
  void pruneScroll() noexcept;
  std::expected<void, TreeError> sampleScrollFocus();
  std::expected<void, TreeError> queueScrollReveal(Node<Widget> node, Node<Widget> root, bool explicitRequest);
  bool scrollIntentIntersects(const Entry &entry, std::span<const Node<Widget>> chain) const noexcept;
  std::expected<bool, TreeError> prepareRegionalInput(const LayoutSnapshot &snapshot);
  std::expected<void, TreeError> syncRegionalPresentation(Node<Widget> focused);
  std::expected<bool, TreeError> prepareLogViews(const LayoutSnapshot &snapshot);
  std::expected<void, TreeError> prepareScrollFrame(const LayoutSnapshot &snapshot);
  void completeScrollFrame() noexcept;

  std::expected<void, ManagedError> syncCaption(Node<Widget> node, CaptionBinding &binding, ManagedPhase phase);

  template <class T>
  std::expected<std::shared_ptr<detail::ManagedModelSourceOf<T>>, ManagedError> modelSource(ManagedModel<T> model,
                                                                                            Node<Widget> parent);

  template <class T, class Collection, class MakeRows>
  std::expected<ManagedModel<T>, ManagedError> collectionModel(ManagedState<Collection> input,
                                                               CollectionModelOptions options, MakeRows makeRows);

  template <class T>
  std::expected<void, ManagedError> applyOwnedSnapshot(ManagedModel<T> model,
                                                       std::shared_ptr<const ModelSnapshot<T>> snapshot) {
    auto source = modelSource(model, root_);
    if (!source) {
      return std::unexpected(source.error());
    }
    auto applied = Model<T>::applySnapshot(*(*source)->model->state_, std::move(snapshot));
    return applied ? std::expected<void, ManagedError>{}
                   : std::unexpected(error(ManagedPhase::STATE, root_, applied.error()));
  }

  /// @cond INTERNAL
  template <class T, class W> struct ViewPreparation;
  template <class T, class W> struct PreparedViewModelChange;
  /// @endcond

  template <class T>
  std::expected<ManagedNavigation, ManagedError> makeModelNavigation(ManagedModel<T> model, ModelResource resource,
                                                                     SourceStamp session, NavigationOptions options,
                                                                     bool explicitDomain);

  template <class T, class W>
  std::expected<Node<W>, ManagedError> attachView(Node<W> node, std::shared_ptr<detail::ManagedModelSourceOf<T>> source,
                                                  ManagedViewHandler<T> handler, ManagedChartOrigin first = {});

  template <class T, class W>
  std::expected<void, ManagedError> replaceViewModel(Node<W> node, ManagedModel<T> model,
                                                     std::optional<ManagedViewHandler<T>> prepared,
                                                     ModelRebindOptions options = {});

  template <class T, class W>
  std::expected<detail::ModelViewCheckpoint, TreeError>
  captureViewCheckpoint(Node<W> node, const std::shared_ptr<detail::ManagedModelSourceOf<T>> &source,
                        BookmarkOptions options);

  template <class T>
  std::expected<detail::ModelViewCheckpoint, TreeError> resolveViewCheckpoint(
    detail::ModelViewCheckpoint value, const std::shared_ptr<detail::ManagedModelSourceOf<T>> &source,
    const std::shared_ptr<detail::ModelViewHistory> &history, BookmarkOptions options, PositionResolution &resolution,
    PositionChangeMap changes = {}, const detail::ModelRestoreChannels *channels = nullptr);

  template <class T>
  std::expected<void, TreeError> retryCanonicalRestore(const std::shared_ptr<detail::ManagedNavigationRecord> &record,
                                                       const std::shared_ptr<detail::ManagedModelSourceOf<T>> &source);

  template <class T>
  std::expected<void, TreeError>
  captureSelectedPositions(detail::ModelViewCheckpoint &value,
                           const std::shared_ptr<detail::ManagedModelSourceOf<T>> &source,
                           const std::shared_ptr<detail::ModelViewHistory> &history, BookmarkOptions options);

  template <class T, class W>
  std::expected<std::unique_ptr<detail::PreparedModelViewChange>, ManagedError>
  prepareViewModelChange(Node<W> node, const std::shared_ptr<detail::ManagedModelSourceOf<T>> &source,
                         std::optional<ManagedViewHandler<T>> prepared, ModelRebindOptions options,
                         std::shared_ptr<detail::ModelViewHistory> history,
                         const detail::ModelViewCheckpoint *sharedPosition = nullptr,
                         const NavigationBindingOptions *sharing = nullptr);

  template <class T>
  std::expected<void, ManagedError>
  replaceNavigationModel(const std::shared_ptr<detail::ManagedNavigationRecord> &record, ManagedModel<T> model,
                         ModelRebindOptions options, Node<Widget> overrideNode = {},
                         std::optional<ManagedViewHandler<T>> prepared = std::nullopt);

  explicit ManagedScene(Application &app, ManagedOptions options);

  std::weak_ptr<ui::detail::SceneAnchor> facadeContext() const noexcept {
    if (owner_ != std::this_thread::get_id() || closed_) {
      return {};
    }

    return facade_;
  }

  std::expected<void, ManagedError>
  setInput(std::function<std::expected<bool, ManagedError>(const InputEvent &)> callback, std::size_t keyHandlers,
           std::shared_ptr<KeySnapshot> keys = {});

  std::expected<void, ManagedError>
  onButtonClick(Node<Button> node, std::function<EditorCommandResult(const ClickEvent &)> action, bool allowModified);

  std::expected<void, ManagedError> composeButtonClick(Node<Button> node,
                                                       std::function<EditorCommandResult(ui::ClickParams &)> action,
                                                       std::source_location origin);
  void retireClicks(Entry &entry) noexcept;
  void dispatchClicks(Node<Button> node, const std::shared_ptr<ClickChain> &chain,
                      const std::weak_ptr<const void> &lifetime, const ClickEvent &event);

  struct ActionAdmission {
    ManagedScene &scene;
    std::weak_ptr<const void> lifetime;
    bool previous;

    explicit ActionAdmission(ManagedScene &owner) noexcept
        : scene(owner), lifetime(owner.lifetime_), previous(owner.actionAdmitted_) {
      scene.actionAdmitted_ = true;
    }

    ~ActionAdmission() {
      if (!lifetime.expired()) {
        scene.actionAdmitted_ = previous;
      }
    }
  };

  std::expected<void, TreeError> actionBoundary() const noexcept {
    if (owner_ != std::this_thread::get_id()) {
      return std::unexpected(TreeError::WRONG_THREAD);
    }
    if (closed_) {
      return std::unexpected(TreeError::CLOSED);
    }
    auto root = app_.tree().root();

    return root ? std::expected<void, TreeError>{} : std::unexpected(root.error());
  }

  template <class Callback> std::expected<void, ManagedError> prepareReusableAction(const Callback &action) {
    if constexpr (std::same_as<Callback, ui::ActionRef>) {
      return ui::detail::attachAction(*this, action);
    }

    return {};
  }

  template <class Callback>
  std::function<EditorCommandResult(ui::ClickParams &)>
  clickAdapter(Callback action, std::source_location origin = std::source_location::current()) {
    ui::detail::SetupFailureScope mask({}, nullptr, nullptr);
    if constexpr (std::is_pointer_v<Callback> || requires { action.operator bool(); }) {
      if (!static_cast<bool>(action)) {
        return {};
      }
    }

    if constexpr (requires(Callback &callback, ui::ClickParams &params) {
                    { callback(params) } -> std::same_as<std::expected<void, ManagedError>>;
                  } || (!std::invocable<Callback &, ui::ClickParams &> && requires(Callback &callback) {
                    { callback() } -> std::same_as<std::expected<void, ManagedError>>;
                  })) {
      return clickAdapter([this, lifetime = std::weak_ptr<const void>(lifetime_), action = std::move(action),
                           origin]([[maybe_unused]] ui::ClickParams &params) mutable -> EditorCommandResult {
        auto result = [&] {
          if constexpr (std::invocable<Callback &, ui::ClickParams &>) {
            return action(params);
          } else {
            return action();
          }
        }();
        if (lifetime.expired()) {
          return EditorCommandResult(std::unexpected(TreeError::CLOSED), {}, false);
        }
        if (!result && !result.error().registrationOrigin) {
          result.error().registrationOrigin = origin;
        }
        return admitActionResult(std::move(result));
      });
    } else {
      return ui::detail::currentSceneCallback(
        facadeContext(),
        [this, lifetime = std::weak_ptr<const void>(lifetime_),
         action = std::move(action)]([[maybe_unused]] ui::ClickParams &params) mutable -> EditorCommandResult {
          if (lifetime.expired()) {
            return EditorCommandResult(std::unexpected(TreeError::CLOSED), {}, false);
          }
          auto admitted = actionBoundary();
          if (!admitted) {
            return EditorCommandResult(std::move(admitted), {}, false);
          }
          ActionAdmission admission(*this);
          const auto invoke = [&]() -> decltype(auto) {
            if constexpr (std::invocable<Callback &, ui::ClickParams &>) {
              return action(params);
            } else {
              return action();
            }
          };

          if constexpr (std::same_as<decltype(invoke()), EditorCommandResult>) {
            return invoke();

          } else {
            return EditorCommandResult(detail::invokeIgnoringValue(invoke), {}, false);
          }
        });
    }
  }

  static bool commandReported(const EditorCommandResult &command, const std::weak_ptr<const void> &lifetime) {
    return command.reported_ && !lifetime.expired() && !command.collector_.expired() &&
           !lifetime.owner_before(command.collector_) && !command.collector_.owner_before(lifetime);
  }

  template <class T, class Callback>
  std::function<EditorCommandResult(const PropertyUpdate<T> &)> changeAdapter(Callback action,
                                                                              std::source_location origin) {
    if constexpr (std::is_pointer_v<Callback> || requires { action.operator bool(); }) {
      if (!static_cast<bool>(action)) {
        return {};
      }
    }

    if constexpr (detail::ChangeValueAction<Callback, T>) {
      return actionAdapter<PropertyUpdate<T>>(
        [action = std::move(action)](const PropertyUpdate<T> &receipt) mutable -> decltype(auto) {
          return action(receipt.snapshot->value);
        },
        origin);
    } else {
      return actionAdapter<PropertyUpdate<T>>(std::move(action), origin);
    }
  }

  template <class Event, class Callback>
  std::function<EditorCommandResult(const Event &)>
  actionAdapter(Callback &&action, std::source_location origin = std::source_location::current()) {
    ui::detail::SetupFailureScope mask({}, nullptr, nullptr);
    const auto lifetime = std::weak_ptr<const void>(lifetime_);
    const auto context = facadeContext();
    using OwnedAction = std::decay_t<Callback>;
    OwnedAction owned(std::forward<Callback>(action));

    if (lifetime.expired()) {
      return {};
    }

    if constexpr (std::is_pointer_v<OwnedAction> || requires { owned.operator bool(); }) {
      const bool present = static_cast<bool>(owned);

      if (lifetime.expired() || !present) {
        return {};
      }
    }

    if constexpr (requires(OwnedAction &callback, const Event &event) {
                    { callback(event) } -> std::same_as<std::expected<void, ManagedError>>;
                  } || (!std::invocable<OwnedAction &, const Event &> && requires(OwnedAction &callback) {
                    { callback() } -> std::same_as<std::expected<void, ManagedError>>;
                  })) {
      auto converted = [this, lifetime, action = std::move(owned),
                        origin]([[maybe_unused]] const Event &event) mutable -> EditorCommandResult {
        auto result = [&] {
          if constexpr (std::invocable<OwnedAction &, const Event &>) {
            return action(event);
          } else {
            return action();
          }
        }();
        if (lifetime.expired()) {
          return EditorCommandResult(std::unexpected(TreeError::CLOSED), {}, false);
        }
        if (!result && !result.error().registrationOrigin) {
          result.error().registrationOrigin = origin;
        }
        return admitActionResult(std::move(result));
      };

      if (lifetime.expired()) {
        return {};
      }

      return actionAdapter<Event>(std::move(converted), origin);
    } else {
      return ui::detail::currentSceneCallback(
        context,
        [this, lifetime,
         action = std::move(owned)]([[maybe_unused]] const Event &event) mutable -> EditorCommandResult {
          if (lifetime.expired()) {
            return EditorCommandResult(std::unexpected(TreeError::CLOSED), {}, false);
          }
          auto admitted = actionBoundary();
          if (!admitted) {
            return EditorCommandResult(std::move(admitted), {}, false);
          }
          ActionAdmission admission(*this);
          const auto invoke = [&]() -> decltype(auto) {
            if constexpr (std::invocable<OwnedAction &, const Event &>) {
              return action(event);
            } else {
              return action();
            }
          };

          if constexpr (std::same_as<decltype(invoke()), EditorCommandResult>) {
            return invoke();

          } else {
            return EditorCommandResult(detail::invokeIgnoringValue(invoke), {}, false);
          }
        });
    }
  }

  EditorCommandResult admitActionResult(std::expected<void, ManagedError> result);
  static ManagedError error(ManagedPhase phase, Node<Widget> node, TreeError cause);
  std::expected<void, ManagedError> boundary(ManagedPhase phase, Node<Widget> node) const;
  std::shared_ptr<Entry> find(Node<Widget> node) const;
  std::expected<std::shared_ptr<Entry>, ManagedError> bindingEntry(Node<Widget> node);
  std::unexpected<ManagedError> rollback(Node<Widget> node, TreeError cause);
  std::expected<void, ManagedError> flushStyles();
  std::expected<void, ManagedError> pendingStyles(std::optional<std::vector<StyleRegistration>> &destination);
  void publishStyleMetadata() noexcept;
  std::expected<Invalidation, ManagedError>
  mutateStyles(StyleEngine::Mutation mutation, StyleLayerOptions options, StyleTier tier, std::string_view name,
               const StyleSheet *sheet, std::span<const StyleLayerUpdate> updates, StyleLayerHandle *added = nullptr,
               const detail::StyleThemeLease *lease = nullptr, const PssDocument *document = nullptr,
               std::optional<StyleLayerOptions> admissionOptions = std::nullopt,
               const StyleEngine::PreviewCapture *previewCapture = nullptr);
  std::expected<void, ManagedError> installThemeSelection(const ui::ThemeSelectionRef &reference,
                                                          const std::vector<ui::ThemeChoice> &choices,
                                                          const ui::ThemeSelectionOptions &options);
  std::expected<void, ManagedError> changeThemeSelection(const std::shared_ptr<detail::ThemeSelectionRecord> &record,
                                                         detail::ThemeSelectionCommand command, std::string_view id,
                                                         std::source_location origin,
                                                         std::optional<std::string_view> expectedId = std::nullopt);
  std::expected<void, ManagedError> attachThemeSelector(const std::optional<ManagedError> *setupFailure = nullptr);
  std::expected<void, ManagedError> prepareThemeSelector();
  std::expected<bool, ManagedError> preparePendingThemeSelectorOpen();
  std::expected<void, ManagedError> cancelPendingThemeSelectorOpen(Node<Widget> node);
  void retireThemeSelector() noexcept;
  std::expected<void, ManagedError> changeThemeSelector(const std::shared_ptr<detail::ThemeSelectorRecord> &record,
                                                        detail::ThemeSelectorCommand command, std::size_t index,
                                                        std::source_location origin);
  std::expected<std::shared_ptr<const ui::ThemeSelectionSnapshot>, ManagedError>
  readThemeSelection(const std::shared_ptr<detail::ThemeSelectionRecord> &record) const;
  std::expected<void, ManagedError> checkThemeLease(detail::StyleThemeLease lease) const;
  detail::StyleThemeLease captureThemeLease() const noexcept;
  std::expected<detail::StyleThemeLease, ManagedError> attachTheme(const StyleSheet &sheet,
                                                                   detail::StyleThemeLease lease);
  std::expected<void, ManagedError> applyLegacyTheme(const StyleSheet &sheet, detail::StyleThemeLease lease);
  std::expected<void, ManagedError> applyTheme(const StyleSheet &sheet, detail::StyleThemeLease lease);
  std::optional<std::size_t> recordError(ManagedError failure, std::span<const ManagedDiagnosticContext> contexts,
                                         std::source_location origin, bool *observerInvoked = nullptr,
                                         bool runFailure = false,
                                         const ui::detail::SetupFailureTicket *shortTicket = nullptr,
                                         bool contextUnavailable = false, bool dialogPrimary = false) noexcept;
  bool notifyError(ManagedDiagnostic &diagnostic, bool runFailure,
                   const ui::detail::SetupFailureTicket *shortTicket = nullptr) noexcept;
  void reportShortError(ManagedError &failure, const char *operation, std::string_view name,
                        std::string_view expectedType, std::source_location origin,
                        bool admittedRuntime = false) noexcept;

  bool shortReported(const ManagedError &failure) const noexcept {
    const auto &collector = failure.reportReceipt.collector_;

    return !collector.expired() && !lifetime_.owner_before(collector) && !collector.owner_before(lifetime_);
  }

  static bool focusReported(const ManagedError &failure) noexcept {
    const auto &collector = failure.reportReceipt.collector_;
    const std::weak_ptr<const void> empty;

    // Focus propagation preserves a delivered receipt even after its source scene is destroyed.
    return collector.owner_before(empty) || empty.owner_before(collector);
  }

  void remember(ManagedError failure, std::source_location origin = std::source_location::current(),
                std::span<const ManagedDiagnosticContext> contexts = {});
  std::expected<ApplicationStats, ManagedError> finish(std::expected<ApplicationStats, ApplicationError> result);
  void retainCloseFailure();
  std::expected<ApplicationStep, ManagedError> finishStep(std::expected<ApplicationStep, ApplicationError> result);

  Application &app_;
  std::thread::id owner_;
  ManagedOptions options_;
  std::shared_ptr<const void> lifetime_;
  std::expected<void, ManagedError> admitActivity(std::shared_ptr<ui::detail::SceneActivity> activity);
  std::expected<void, TreeError> visitActivities(bool prepared, const LayoutSnapshot *layout = nullptr,
                                                 bool completed = false);
  bool choiceWithin(Node<Widget> root, Node<Widget> node) const;
  std::weak_ptr<ui::detail::SceneActivity> choiceIntent_;
  std::uint64_t activityRevision_{};

  std::vector<std::weak_ptr<ui::detail::SceneActivity>> asyncActivities_;
  bool servicingActivities_{};
  bool asyncEnabled_{};
  std::weak_ptr<ui::detail::SceneAnchor> facade_;
  Node<Widget> root_;
  StyleEngine styles_;
  std::shared_ptr<detail::ThemeSelectionRecord> themeSelection_;
  std::shared_ptr<detail::ThemeSelectorRecord> themeSelector_;
  std::shared_ptr<ui::detail::ActionRegistry> actionSets_;
  std::vector<std::weak_ptr<ui::detail::MenuBarRecord>> menuBars_ =
    std::vector<std::weak_ptr<ui::detail::MenuBarRecord>>(0);
  std::expected<void, TreeError> prepareActionMenus();
  bool installingThemeSelection_{};
  std::vector<std::shared_ptr<Entry>> entries_;
  std::shared_ptr<detail::ManagedScrollState> scroll_;
  std::weak_ptr<const void> rowLayoutLease_;
  std::shared_ptr<detail::ManagedOrigin> rowOrigin_;
  std::vector<std::shared_ptr<void>> properties_;
  std::vector<std::shared_ptr<ObserverRecord>> observers_ = std::vector<std::shared_ptr<ObserverRecord>>(0);
  std::vector<OriginProperty> originProperties_ = std::vector<OriginProperty>(0);
  std::size_t coldMountPending_{};
  std::vector<std::shared_ptr<LiveTextRecord>> liveText_ = std::vector<std::shared_ptr<LiveTextRecord>>(0);
  std::vector<std::shared_ptr<detail::ManagedModelSource>> models_;
  std::unique_ptr<detail::ManagedNavigationRegistry> navigation_;
  std::expected<void, TreeError> synchronizeNavigation();
  std::expected<void, TreeError> navigationBefore(Node<Widget> node);
  std::expected<void, TreeError> navigationAfter(Node<Widget> node);
  void retireNavigation() noexcept;
  void pruneNavigation();
  template <class T, class W>
  std::expected<void, ManagedError> bindNavigationView(Node<W> node, ManagedNavigation navigation,
                                                       NavigationBindingOptions options);
  std::shared_ptr<std::function<std::expected<bool, ManagedError>(const InputEvent &)>> input_;
  std::shared_ptr<KeySnapshot> keys_;
  std::shared_ptr<const KeyBindingsSnapshot> keyProjection_;
  std::uint64_t keyRevision_{1};
  std::uint64_t keySerial_{};
  std::uint64_t keyScopeGeneration_{1};
  bool keyStaging_{};
  std::array<std::uint64_t, 4> failedKeyProjection_{};
  std::size_t keyProjectionBytes_{};
  std::size_t keyHandlers_{};
  std::size_t clickHandlers_{};
  std::size_t editingHandlers_{};
  std::size_t changeHandlers_{};
  std::vector<std::shared_ptr<LayoutRecord>> layouts_ = std::vector<std::shared_ptr<LayoutRecord>>(0);
  std::shared_ptr<detail::DialogHostRecord> dialogs_;
  std::shared_ptr<detail::TooltipStore> tooltips_;
  std::vector<std::shared_ptr<detail::MessageRecord>> messages_ =
    std::vector<std::shared_ptr<detail::MessageRecord>>(0);
  std::vector<std::shared_ptr<detail::MessageRequest>> messageRequests_ =
    std::vector<std::shared_ptr<detail::MessageRequest>>(0);
  bool collectingMessages_{};
  std::shared_ptr<detail::NotificationRecord> notifications_;
  bool dialogOperation_{};
  bool collectingDialogs_{};
  std::uint64_t layoutRevision_{};
  std::shared_ptr<ManagedErrorHandler> errorObserver_;
  std::vector<ManagedDiagnostic> errors_;
  ManagedDiagnostic overflowDiagnostic_;
  std::size_t errorCount_{};
  std::size_t droppedErrors_{};
  std::size_t contextFailures_{};
  std::size_t observerFailures_{};
  std::size_t suppressedNotifications_{};
  std::optional<std::size_t> failureDiagnostic_;
  std::optional<ManagedError> failure_;
  std::optional<ManagedError> closeFailure_;
  bool closeFailureRetained_{};
  std::optional<TreeError> cleanup_;
  struct FocusReport;
  bool stylesDirty_{};
  mutable bool styling_{};
  bool preparing_{};
  bool recoveringObservers_{};
  bool pruningObservers_{};
  std::size_t observerCallbacks_{};
  std::size_t mountDepth_{};
  bool reporting_{};
  bool actionAdmitted_{};
  bool dialogPrimaryRecorded_{};
  bool failureNotified_{};
  bool runFailureNotified_{};
  bool notifyingRunFailure_{};
  void *closeContext_{};
  std::expected<void, ManagedError> (*beforeClose_)(void *){};
  std::optional<std::expected<ApplicationStep, ManagedError>> sessionResult_;
  bool sessionActive_{}, sessionOperating_{}, stoppingSession_{};
  bool closing_{};
  bool closed_{};
  std::shared_ptr<bool> textMutating_ = std::make_shared<bool>(false);
};
} // namespace portals

#include <portals/detail/managed_derive.hpp>
#include <portals/detail/managed_navigation.hpp>

// Plain history types must be complete before the dependent view templates.
#include <portals/detail/model_view_history.hpp>

// These integration headers depend on the navigation and history records above.
#include <portals/detail/managed_navigation_views.hpp>
#include <portals/detail/managed_scroll.hpp>
#include <portals/detail/managed_views.hpp>

#include <portals/detail/managed_collections.hpp>

#include <portals/detail/managed_data_presentation.hpp>
