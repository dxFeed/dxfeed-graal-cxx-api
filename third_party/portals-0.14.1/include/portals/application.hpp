// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/action.hpp>
#include <portals/background_options.hpp>
#include <portals/canvas_view.hpp>
#include <portals/diff.hpp>
#include <portals/layout.hpp>
#include <portals/layout_snapshot.hpp>
#include <portals/render.hpp>
#include <portals/scene_writer.hpp>

namespace portals {

/** @brief Application runner phase, also used to identify a failure boundary. */
enum class ApplicationPhase {
  CREATE,         ///< Validate options and construct the application and its core services.
  OPEN,           ///< Enter a run and initialize its transport and runner state.
  INPUT,          ///< Read, decode and enqueue terminal input or resize events.
  DISPATCH,       ///< Deliver queued work through the existing scheduler.
  PREPARE,        ///< Synchronize scene state and, when enabled, prepare views after preliminary layout.
  RENDER,         ///< Lay out and paint the final frame, then consume commands into an owning cell buffer.
  SUBMIT,         ///< Give the owning frame to FrameWriter for diff encoding; no transport write occurs here.
  FLUSH,          ///< Advance encoded output through ready operations or the native deadline driver.
  STOP,           ///< Request cancellation, stop the scheduler and invoke the scene's stop hook.
  CLOSE,          ///< Close the transport and attempt restoration of terminal state.
  CONTROL_LATENCY ///< Observer-only logical queue delay for the runner's input/resize channel, not a work phase.
};

/** @brief Failures introduced by the runner itself. */
enum class ApplicationFailure {
  INVALID_OPTIONS,     ///< Runner options are invalid, or a native run was requested with an injected clock.
  ALREADY_RUN,         ///< This application has already entered its single permitted run.
  NO_MEMORY,           ///< Allocation failed at a runner exception boundary.
  CALLBACK_FAILED,     ///< A non-allocation exception escaped into a runner callback boundary.
  OBSERVER_FAILED,     ///< The optional measurement observer threw an exception.
  NOT_STARTED,         ///< A step was requested before an accepted start.
  REENTRANT_OPERATION, ///< A lifecycle operation was requested from an active operation or callback.
  BACKGROUND_FAILED    ///< Background startup/admission failed; ApplicationError::background retains the cause.
};

/** @brief Original component error; no formatted text or borrowed exception is retained. */
using ApplicationCause = std::variant<ApplicationFailure, TerminalError, SchedulerError, TreeError, InputError,
                                      RenderError, FrameError, SceneError, SceneWriterError>;

/** @brief Failure after orderly shutdown, including a separate restoration failure. */
struct ApplicationError {
  ApplicationPhase phase{};                    ///< Operation which first failed.
  ApplicationCause cause{};                    ///< Original failure, or explicit callback/allocation classification.
  std::optional<TerminalError> restoration;    ///< Close failure retained even when an earlier operation failed.
  std::optional<BackgroundError> background{}; ///< Typed executor cause when failure is BACKGROUND_FAILED.
};

/** @brief Optional synchronous measurement sink; disabled by default.
 * The borrowed observer must outlive run or active session cleanup. It must not perform I/O, mutate/reenter the
 * application, or retain borrowed state. It may collect bounded samples. Exceptions fail run explicitly.
 */
struct ApplicationObserver {
  /** @brief Receive one completed phase duration; called outside tree frames.
   * @param context Borrowed observer state.
   * @param phase Completed measured operation.
   * @param elapsed Wall duration measured with steady_clock, independent of an injected logical clock.
   * CONTROL_LATENCY instead reports the logical queue delay of this runner's input/resize channel only.
   */
  using Callback = void (*)(void *context, ApplicationPhase phase, std::chrono::nanoseconds elapsed);
  Callback callback{}; ///< Null disables measurements and their clock reads.
  void *context{};     ///< Borrowed synchronous callback state.
};

/** @brief Screen ownership for the native application transport. */
enum class NativeScreenMode {
  MAIN_SCREEN,     ///< Paint the caller's screen directly; its contents and cursor are not restored.
  ALTERNATE_SCREEN ///< Own an alternate screen and return to the caller's main screen on close.
};

/** @brief Opt-in mixed scene configuration, frozen before opening a session.
 * The host supplies qualified graphics metrics and renderer; the runtime never guesses
 * font dimensions. Static scenes prepare synchronously; attached stream views enable bounded
 * background composition and encoding through the session's existing BackgroundExecutor.
 */
struct ApplicationRasterOptions {
  std::shared_ptr<RasterRenderer> renderer; ///< Owning immutable provider registration, retained through output.
  SceneFrameWriterOptions writer{};         ///< Explicit profile, geometry, byte limits and host output capacity.
  SceneLimits scene{};                      ///< Paint snapshot and opaque composition limits.
  std::size_t max_stream_views{64};         ///< Maximum simultaneously registered stream views; positive.
  std::size_t max_stream_metadata_bytes{64 * 1024}; ///< App registry, captures and active-job bookkeeping cap.
  /** @brief Opt into nonblocking output progress for attached streams when the terminal supports it.
   * One output batch and one preparation remain bounded. The first supported progress call fixes
   * that batch's outputSlice deadline; unsupported terminals retain legacy flush behavior.
   * Native protocol transitions may temporarily fall back to deadline I/O with the same batch deadline.
   * Input reads retain inputSlice; this option does not interrupt a host read or qualify video FPS.
   * Windows queues console input while the output worker is active, then translates it using
   * validated geometry. Token cancellation is still serviced at each input deadline.
   */
  bool nonblocking_output{};
};

/** @brief Finite runner and component policies; one owner services all I/O. */
struct ApplicationOptions {
  SchedulerOptions scheduler{}; ///< Bounded existing scheduler queues and optional diagnostics.
  TerminalOptions terminal{};   ///< Native terminal batch and wait limits.
  NativeScreenMode nativeScreen{
    NativeScreenMode::ALTERNATE_SCREEN};       ///< Preserve the caller's main screen in native run.
  bool nativeMouseReporting{true};             ///< Manage POSIX mouse reporting in the native run overload.
  InputOptions input{};                        ///< POSIX streaming decoder limits.
  FrameWriterLimits writer{};                  ///< Output encoding and owned-frame limits.
  RenderLimits render{};                       ///< Paint command and full-frame limits.
  WidthPolicy widthPolicy{};                   ///< Shared text/canvas/frame width policy.
  std::uint32_t framesPerSecond{30};           ///< Positive cap, at most 1000; no catch-up frames.
  std::size_t inputBudget{64};                 ///< Positive maximum decoder/native event pulls per iteration.
  std::chrono::milliseconds inputSlice{10};    ///< Positive future read deadline; never read(now).
  std::chrono::milliseconds outputSlice{2000}; ///< Positive flush budget; Windows timeout can be uncertain.
  ApplicationObserver observer{};              ///< Optional borrowed measurement callback.
  std::size_t maxPreparationPasses{3};         ///< Positive layout/view preparation budget for opt-in scenes per frame.
  BackgroundExecutor *backgroundExecutor{};    ///< Optional borrowed host executor; must outlive session cleanup.
  BackgroundOptions background{}; ///< Default synchronous-session worker limits; used only by opt-in scenes.
  NativePointerOptions
    nativePointer{}; ///< Advanced AUTO/OFF and declared host-ordering contract; defaults to cell fallback.
  std::optional<ApplicationRasterOptions> raster{}; ///< Explicit mixed mode; empty preserves the cell-only path.
};

/** @brief Owning cumulative totals from a run or session, without samples or terminal data. */
struct ApplicationStats {
  std::uint64_t iterations{}; ///< Bounded service cycles executed.
  std::uint64_t frames{};     ///< Accepted frame submissions, including semantically unchanged frames.
  std::uint64_t flushes{};    ///< Calls which serviced pending output.
  std::uint64_t bytes{};      ///< Bytes confirmed by output flushes.
  std::uint64_t inputs{};     ///< Events delivered through the runner CONTROL channel.
};

/** @brief Custom/replay terminal borrowed for exactly one run; no competing I/O is allowed.
 * The owner retains its storage and must outlive run. Application always calls close after run starts,
 * including exceptions and stop. Values returned by read own their bytes/events and respect the configured
 * terminal batch limits. An injected clock must advance consistently with this terminal's deadlines.
 */
class ApplicationTerminal : public FrameOutput {
public:
  /** @brief Optionally advance output without waiting for I/O completion, a timer or another callback.
   * @param deadline Absolute deadline for the whole pending batch, not a polling timeout.
   * @param stop Cooperative cancellation; issued Windows output can become uncertain on stop/expiry.
   * @return Exact confirmed bytes and retained suffix; PENDING means not ready, not timeout.
   * nullopt declares unsupported progress and must perform no output I/O; the runner then uses flush.
   * The default returns nullopt. A supporting adapter retains immutable in-flight storage until
   * completion or its close/join boundary. Successful progress does not acknowledge physical display.
   * The runner can report OUTPUT_TIMEOUT when this budget expires; that error does not imply
   * that no native operation was issued. The adapter must still close/join its pending operation.
   */
  virtual std::optional<TerminalWrite> progressOutput(TerminalDeadline deadline, std::stop_token stop);
  /** @return Host motion/release guarantees for this session; default is no pointer capture.
   * This declaration enables no terminal modes. The host must explicitly cancel lost sequences;
   * an unsignalled OS focus loss cannot be detected by the runner. UI-thread only.
   */
  virtual PointerCaptureCapabilities pointerCaptureCapabilities() const noexcept;
  /** @param deadline Future absolute deadline in the application's clock.
   * @param stop Cooperative cancellation request.
   * @return One bounded owning input batch, timeout, stop, EOF, or original error.
   */
  virtual TerminalRead read(TerminalDeadline deadline, std::stop_token stop) = 0;
  /** @brief Handle an ordered terminal report without performing I/O; default ignores it.
   * @param report Owning report at its exact position in the byte stream.
   * @return Success or a typed transition failure; read/flush advances requested work.
   */
  virtual std::expected<void, TerminalError> protocol(const InputProtocolEvent &report);
  /** @brief Request bounded fallback when pixel dimensions cease to be usable; default is a no-op.
   * @param usable Whether the current stream dimensions match the native viewport and contain pixels.
   * @return Success or a typed transition failure; this hook never waits for I/O.
   */
  virtual std::expected<void, TerminalError> pointerMetrics(bool usable);
  /** @brief Request unbuttoned motion without waiting; false asks the existing loop to retry.
   * Native adapters serialize a tracking-only request, preserving the coordinate encoding and capture.
   * Default true is a host-managed no-op, not a hardware-capability declaration.
   * @return Accepted request, pending retry, or the original transport error.
   */
  virtual std::expected<bool, TerminalError> enableHoverMotion();
  /** @return Whether the adapter needs ordered terminal-report decoding; default is false. */
  virtual bool terminalReports() const noexcept;

  /** @return Current nonnegative viewport, or an original terminal error. */
  virtual std::expected<CellSize, TerminalError> size() const = 0;
  /** @brief Restore owned native screen/modes and close; custom transports define their policy. Idempotent, never
   * throws.
   * @return Success or original restoration/cleanup error. No hard native close deadline is promised.
   */
  virtual std::expected<void, TerminalError> close() noexcept = 0;
};

/** @brief One owning snapshot returned by a bounded session step. */
struct ApplicationStep {
  bool finished{};        ///< True after orderly stop and cleanup; subsequent steps preserve this result.
  ApplicationStats stats; ///< Cumulative progress, independent of the borrowed transport and scene.
};

/** @brief Exclusive ready-only transport borrowed by an application session.
 * Every operation must return without waiting for I/O, a timer or another callback.
 * Operations perform bounded work; poll returns one owning batch respecting TerminalOptions limits.
 * DEADLINE with no error means no input/progress is currently available. Errors remain explicit.
 * submit transfers a complete encoded batch into bounded owned storage, without acknowledging output.
 * flushReady reports exact newly accepted bytes and the retained suffix, using FrameOutput accounting.
 * Acceptance into a bounded host queue may count as progress; physical display is not promised.
 * close must also be nonblocking, idempotent and noexcept. The transport must outlive cleanup,
 * including Application destruction when a session is still active. Calls run on the UI owner thread.
 */
class ApplicationReadyTerminal {
public:
  virtual ~ApplicationReadyTerminal() = default; ///< Destroy after session cleanup.
  /** @return Host motion/release guarantees; default is no pointer capture.
   * The host must cancel lost sequences explicitly. No I/O or allocation is performed by the default.
   */
  virtual PointerCaptureCapabilities pointerCaptureCapabilities() const noexcept;
  /** @param stop Cooperative cancellation signal; never wait for cancellation.
   * @return One ready owning input batch, no input, EOF, stop, or an explicit error.
   */
  virtual TerminalRead poll(std::stop_token stop) = 0;
  /** @param report Ordered owning protocol report.
   * @return Success or a host transition error; default ignores the report without I/O.
   */
  virtual std::expected<void, TerminalError> protocol(const InputProtocolEvent &report);
  /** @param usable Whether current pixel dimensions are valid for the viewport.
   * @return Success or a host transition error; default requests no work and performs no I/O.
   */
  virtual std::expected<void, TerminalError> pointerMetrics(bool usable);
  /** @brief Request unbuttoned motion without waiting; false asks the existing loop to retry.
   * Native adapters serialize a tracking-only request, preserving the coordinate encoding and capture.
   * Default true is a host-managed no-op, not a hardware-capability declaration.
   * @return Accepted request, pending retry, or the original transport error.
   */
  virtual std::expected<bool, TerminalError> enableHoverMotion();

  /** @return Current nonnegative viewport, or its original error, without waiting. */
  virtual std::expected<CellSize, TerminalError> size() const = 0;
  /** @param bytes Complete owning transaction; reject before output if it cannot be retained.
   * @return Success after retaining bytes, or the original transport rejection.
   */
  virtual std::expected<void, TerminalError> submit(std::string bytes) = 0;
  /** @param stop Cooperative cancellation signal.
   * @return Exact progress from bounded ready output work and the remaining owned suffix.
   */
  virtual TerminalWrite flushReady(std::stop_token stop) = 0;
  /** @return Success or original cleanup error; no waiting or exceptions. */
  virtual std::expected<void, TerminalError> close() noexcept = 0;
};

/**
 * @brief Open an exclusive native transport with managed screen and optional mouse reporting.
 *
 * POSIX setup queries coordinate encodings and saves xterm tracking modes before enabling SGR button reports. Windows
 * uses native mouse records and sends no mouse setup bytes.
 *
 * Successful setup preserves non-query input for the first read; failed setup consumes already read input and returns
 * no replay adapter. Replies are matched by mode/status, not authenticated. The adapter requires the steady-clock epoch
 * and exclusive terminal I/O.
 *
 * Close gives retryable output drain and final managed screen/mouse restoration separate fresh I/O budgets, then closes
 * the OS session. Joining uncertain Windows I/O can exceed the drain budget; the restoration budget starts after that
 * join. These budgets do not bound total close duration. Its noexcept destructor performs best effort.
 *
 * XTSAVE overwrites one-level tracking/visibility caches; confirmed DECSC capture overwrites saved cursor state.
 * Nested screen owners, previously saved caches and competing mode changes are unsupported. Setup/cleanup bypass frame
 * byte statistics.
 *
 * @param handles Borrowed native input/output handles, duplicated by TerminalSession.
 * @param options Positive resource limits, including retained non-query startup input bytes.
 * @param modeTimeout Positive I/O budget for startup, shutdown drain and final restoration, applied separately in
 * milliseconds. It does not bound a native worker join or total shutdown duration.
 * @param mouseReporting Enable managed POSIX mouse modes; false skips only mouse setup I/O.
 * @param screen ALTERNATE_SCREEN preserves the caller's main screen/cursor/rendition; MAIN_SCREEN paints it directly.
 * Alternate screen ownership starts on the main screen and is not nestable. POSIX saved cursor-visibility storage
 * and DEC cursor-save state are borrowed exclusively; their previous saved caches are not preserved. Window resize
 * keeps the new geometry; the host reflows/crops primary content and adjusts the saved cursor. Startup/cleanup require
 * compatible VT1049 support. Cleanup cancels and joins any uncertain Windows write before sending its final restoration
 * batch, then restores OS modes even if that output fails. Broken/stalled hosts and abrupt process death can prevent
 * screen restoration.
 * @return Owning adapter, or setup error with cleanup failure in restoration_code. Unsupported/missing queries, input
 * pressure, and incomplete restoration remain explicit errors. On POSIX, known active initial 1016 returns
 * INPUT_PROTOCOL with INITIAL_PIXEL_CONTEXT_UNKNOWN before mouse encoding/tracking changes.
 * @throws std::bad_alloc If allocation fails; acquired native/screen/mouse state receives best-effort cleanup.
 */
[[nodiscard]] std::expected<std::unique_ptr<ApplicationTerminal>, TerminalError>
openNativeApplicationTerminal(NativeTerminalHandles handles, TerminalOptions options = {},
                              std::chrono::milliseconds modeTimeout = std::chrono::milliseconds{2000},
                              bool mouseReporting = true, NativeScreenMode screen = NativeScreenMode::ALTERNATE_SCREEN);

/** @brief Open the native transport with an explicit session button-motion requirement.
 * @param handles Borrowed native handles, duplicated by the session.
 * @param options Positive bounded native resource limits.
 * @param modeTimeout Positive independent setup/cleanup I/O budget in milliseconds.
 * @param mouseReporting False disables mouse protocol setup and pointer capture regardless of buttonMotion.
 * @param screen Managed main or alternate screen policy, as in the original overload.
 * @param buttonMotion Opt into POSIX 1002 and native held-button motion/release capability for this session.
 * Late-mounted controls cannot activate another mode; hosts must explicitly cancel lost sequences.
 * @return Owning adapter or the original typed setup/cleanup error. Capability is published only after setup.
 * On POSIX, known active initial 1016 returns INPUT_PROTOCOL with INITIAL_PIXEL_CONTEXT_UNKNOWN before
 * mouse encoding/tracking changes.
 * @throws std::bad_alloc Allocation failure; acquired native state receives best-effort cleanup.
 */
[[nodiscard]] std::expected<std::unique_ptr<ApplicationTerminal>, TerminalError>
openNativeApplicationTerminal(NativeTerminalHandles handles, TerminalOptions options,
                              std::chrono::milliseconds modeTimeout, bool mouseReporting, NativeScreenMode screen,
                              bool buttonMotion);

/** @brief Open a native session with optional precise pointer negotiation.
 * @param handles Exclusively borrowed native terminal handles.
 * @param options Existing bounded I/O policy.
 * @param modeTimeout Positive setup/restoration budget; optional probes reserve legacy setup time.
 * @param mouseReporting Whether managed mouse reporting is enabled.
 * @param screen Existing managed-screen policy.
 * @param buttonMotion Whether the scene needs button motion and release.
 * @param pointer Advanced AUTO/OFF and explicit FIFO host declaration; unconfirmed hosts use cells.
 * On POSIX, every mouse-enabled startup requires an initial cell context. Known active 1016 returns INPUT_PROTOCOL
 * with INITIAL_PIXEL_CONTEXT_UNKNOWN before encoding/tracking changes, including OFF and hosts without a FIFO
 * declaration. Disabling mouse reporting skips these mode queries and does not classify pre-existing foreign mouse
 * input.
 * @return Owning adapter or a typed setup/cleanup error. Optional unsupported precision falls back successfully.
 * @throws std::bad_alloc Allocation failure; acquired state receives best-effort cleanup.
 */
[[nodiscard]] std::expected<std::unique_ptr<ApplicationTerminal>, TerminalError>
openNativeApplicationTerminal(NativeTerminalHandles handles, TerminalOptions options,
                              std::chrono::milliseconds modeTimeout, bool mouseReporting, NativeScreenMode screen,
                              bool buttonMotion, NativePointerOptions pointer);

/** @brief Open the native adapter with explicit unbuttoned hover tracking.
 * @param handles Exclusively borrowed native input/output handles.
 * @param options Bounded native I/O policy.
 * @param modeTimeout Setup/restoration budget in milliseconds.
 * @param mouseReporting Enable managed mouse input.
 * @param screen Main or alternate screen ownership policy.
 * @param buttonMotion Request held-button motion.
 * @param pointer Precise coordinate negotiation policy.
 * @param hoverMotion Request unbuttoned motion through POSIX tracking mode 1003.
 * @return Same checked acquisition/cleanup result as the legacy overload.
 * Hover uses existing tracking save/restore and does not change mouse-disabled sessions.
 */
[[nodiscard]] std::expected<std::unique_ptr<ApplicationTerminal>, TerminalError>
openNativeApplicationTerminal(NativeTerminalHandles handles, TerminalOptions options,
                              std::chrono::milliseconds modeTimeout, bool mouseReporting, NativeScreenMode screen,
                              bool buttonMotion, NativePointerOptions pointer, bool hoverMotion);

/** @brief One exclusive native owner and independently owned startup raster observations. */
struct NativeRasterTerminal {
  std::unique_ptr<ApplicationTerminal> terminal; ///< Sole input/output and restoration owner.
  TerminalRasterCapabilities capabilities;       ///< Observations captured before application construction.
};

/** @brief Open once and negotiate bounded SIXEL geometry through the existing input owner.
 * Unrelated raw input, native events and paste are retained for subsequent reads. Valid late replies remain
 * protocol data, never keys. DA1 reports support, not physical-host compositing qualification. Incomplete replies
 * return DEADLINE/STOPPED capabilities and do not enable screen-origin graphics. Output failures remain errors.
 * Reported dimensions are graphics units (the Windows Terminal SIXEL grid), not console font metrics.
 * The successful raster snapshot is frozen: observed viewport or later conflicting grid changes fail closed;
 * reopen after resizing/zooming. Unreported host changes cannot be detected. This owner sets reset DECSDM and
 * restores its prior state on close; unsupported/permanently reset mode 80 cannot qualify screen-origin graphics.
 * @param handles Exclusively borrowed terminal handles; duplicated exactly once.
 * @param options Existing bounded I/O/storage policy.
 * @param raster Query timeout and explicit overrides; no terminal type is inferred from environment variables.
 * @param modeTimeout Independent managed screen/mouse setup and restoration budget.
 * @param mouseReporting Whether to enable managed mouse reporting.
 * @param screen Managed main/alternate screen policy.
 * @param buttonMotion Whether held-button motion/release is required.
 * @param pointer Independent existing precise-pointer options.
 * @param stop Cooperative cancellation, checked before acquisition and between bounded query operations.
 * @return Sole native adapter and owning observations, or typed acquisition/output/restoration error.
 * @throws std::bad_alloc If allocation fails; acquired state receives best-effort cleanup.
 */
[[nodiscard]] std::expected<NativeRasterTerminal, TerminalError> openNativeRasterApplicationTerminal(
  NativeTerminalHandles handles, TerminalOptions options = {}, NativeRasterProbeOptions raster = {},
  std::chrono::milliseconds modeTimeout = std::chrono::milliseconds{2000}, bool mouseReporting = true,
  NativeScreenMode screen = NativeScreenMode::ALTERNATE_SCREEN, bool buttonMotion = false,
  NativePointerOptions pointer = NativePointerOptions{NativePointerPolicy::OFF}, std::stop_token stop = {});

class Application;

/** @brief Borrowed scene extension; bindings/models/providers belong to the caller.
 * Construct the Application first, then the scene; destroy the scene before Application. The scene and
 * application must survive every callback and run. No hook may destroy either owner or reenter run.
 * Hooks execute on the creating UI thread; thrown exceptions become explicit failures followed by cleanup.
 */
class ApplicationScene {
public:
  virtual ~ApplicationScene() = default; ///< Destroy bindings/providers before their Application owner.
  /// @brief Synchronize controls and pin each model once for a dirty frame.
  /// Called only when a dirty frame can be submitted, outside tree.frame.
  /// Retained view preparations own pins; custom widgets retain any other borrowed
  /// render data until rendering completes. Opt-in scenes retain the same pins
  /// through every prepareViews pass and final rendering.
  /// @param application Borrowed UI services.
  /// @param size Terminal viewport for this frame; legacy scenes prepare views with
  /// their final sizes here, while opt-in scenes obtain sizes in prepareViews.
  /// @return Success or preparation error; no frame is submitted on failure.
  virtual std::expected<void, TreeError> prepare(Application &application, CellSize size);
  /** @brief Optional global command interception inside the bounded CONTROL callback.
   * @param application Borrowed UI services; requestStop is valid here.
   * @param event Owning queued event borrowed for this callback only.
   * @return True if handled, false to route through EventRouter, or a scene error.
   */
  virtual std::expected<bool, TreeError> input(Application &application, const InputEvent &event);
  /** @brief Stop and join only scene-owned producers; called once before terminal restoration.
   * @param application Still-live UI services; scheduler has already been stopped.
   */
  virtual void stop(Application &application);
  /// @brief Opt into bounded layout-driven view preparation; default is false.
  /// @return True to run preliminary layout and prepareViews before the final frame.
  /// False preserves the original single layout/paint/render path.
  virtual bool usesPreparedLayout() const noexcept;
  /** @return True to capture owning geometry/visibility/child clips for preparation; default false.
   * The existing dimensions-only capture and its cost remain unchanged when false.
   */
  virtual bool usesGeometrySnapshot() const noexcept;
  /** @return True when mounted controls require held-button motion; default false without allocation or tree walks.
   * Sampled once after checked mount, immediately before native open. This requirement does not override
   * ApplicationOptions::nativeMouseReporting=false or dynamically change an already opened transport.
   */
  virtual bool requiresPointerMotion() const noexcept;
  /** @return True for unbuttoned hover motion; sampled before native open and after dispatch, default false.
   * Native mouse reporting remains optional; existing scenes keep their tracking mode.
   */
  virtual bool requiresHoverMotion() const noexcept;
  /** @return True when the scene requires background work; default false.
   * Synchronous run creates a default pool before native open. A ready host must inject its own
   * executor. The requirement is sampled before scene callbacks and does not change mid-session.
   */
  virtual bool requiresBackgroundExecutor() const noexcept;
  /// @brief Prepare views from one owning layout snapshot; default is a no-op.
  /// Called only for opt-in scenes, on UI outside tree.frame, after prepare has
  /// pinned models once. Use those same pins for all views and repeated passes;
  /// do not dispatch the scheduler or replace pins here. Snapshot reads survive
  /// invalidations caused by earlier views. A new LAYOUT request repeats layout
  /// and this hook up to ApplicationOptions::maxPreparationPasses; PAINT does not.
  /// @param application Borrowed UI services, available for checked view mutation.
  /// @param snapshot Immutable owning geometry for this pass, borrowed for the call;
  /// copy it if retention is needed. Hidden subtree viewports are zero.
  /// @return Success or the original view error; failure submits no frame.
  /// Exhausting the pass budget returns WOULD_BLOCK in PREPARE.
  /// Hook exceptions also fail PREPARE.
  virtual std::expected<void, TreeError> prepareViews(Application &application, const LayoutSnapshot &snapshot);
  /** @brief Publish owning observations of the successful final frame, outside tree.frame.
   * @param application Borrowed UI services after final layout, paint and owning render.
   * @return Success or original scene failure; the default does nothing.
   * This is not a terminal flush notification. User callbacks must be deferred through the scheduler.
   */
  virtual std::expected<void, TreeError> completedLayout(Application &application);
  /** @brief Retry deferred publication after existing scheduler work has freed queue capacity.
   * @param application Borrowed UI services, outside dispatch and tree.frame.
   * @return Success or original scene failure; the default does nothing.
   * Publications accepted here are delivered by a subsequent dispatch.
   */
  virtual std::expected<void, TreeError> afterDispatch(Application &application);
  /** @return True only while this scene owns pending final-layout notifications to drain at EOF.
   * The default is false; unrelated scheduler DATA never extends the original EOF policy.
   */
  virtual bool hasPendingLayout() const noexcept;
};

/** @brief One UI owner for scheduler, tree, routing and a single terminal run.
 * All calls/destruction except requestStop require the creating thread. Scene owns typed nodes and
 * bindings; release them before this object. Terminal I/O never runs inside layout/paint. No automatic
 * recovery follows uncertain output. Run is single-use, including failed/closed sessions.
 */
class Application {
public:
  /** @param options Positive finite policies, copied into the owner.
   * @param clock Borrowed monotonic millisecond service; null reader uses steady_clock.
   * @return UI owner or explicit options/component/allocation error. Caller argument allocations are outside
   * this boundary; arbitrary noexcept user constructors cannot be made recoverable.
   */
  static std::expected<std::unique_ptr<Application>, ApplicationError> create(ApplicationOptions options = {},
                                                                              SchedulerClock clock = {});
  /** @brief Finish an active session, then release routing/tree before the scheduler.
   * Destroy on the UI owner thread. An active session's borrowed scene, observer and terminal
   * must remain alive through this call; a completed session retains no borrowed scene callbacks.
   */
  ~Application();
  Application(const Application &) = delete;
  Application &operator=(const Application &) = delete;
  /** @return Borrowed UI scheduler; publishers may retain its closed channel state. */
  Scheduler &scheduler() noexcept;
  /** @return Borrowed UI tree; observing handles do not extend its lifetime. */
  WidgetTree &tree() noexcept;
  /** @return Borrowed UI event router. */
  EventRouter &router() noexcept;
  /** @return Checked root observer valid until the tree closes. */
  Node<Widget> root() const noexcept;
  /** @return Current monotonic logical milliseconds; injected clock must not move backwards. */
  SchedulerTime now() const noexcept;
  /** @return Shared width policy for text created by the scene. */
  WidthPolicy widthPolicy() const noexcept;
  /** @brief Observe configured graphics metrics without negotiation, input or allocation.
   * @return Owning configured snapshot, or null for a cell-only application. UI-only;
   * this value does not independently revalidate the terminal or promise physical presentation.
   */
  std::optional<RasterPaintGeometry> rasterGeometry() const noexcept;
  /** @return Borrowed executor for this session, or null when no background service was requested.
   * UI-only. Never own or join the returned executor in a scene or callback. A borrowed host executor
   * outlives cleanup; a default executor is available only during a synchronous run.
   */
  BackgroundExecutor *background() noexcept;
  /** @brief Attach a stream to a ready aspect-preserving widget on UI.
   * @param parent Live parent receiving the new widget.
   * @param consumer Single consumer, moved only after successful attachment.
   * @param options Fitting and optional UI terminal observer.
   * @return Typed widget or owning rejection preserving consumer ownership.
   */
  std::expected<Node<CanvasView>, CanvasViewError> canvasView(Node<Widget> parent, FrameConsumer &&consumer,
                                                              CanvasViewOptions options = {});
  /** @brief Worker-safe while this owner lives; wakes scheduler and cancels terminal waits. */
  void requestStop() noexcept;
  /** @brief Start the single permitted ready-only session, without waiting or running a frame.
   * @param scene Borrowed scene which must outlive session cleanup, including destructor cleanup.
   * @param terminal Exclusive bounded transport borrowed through cleanup; no ownership transfer.
   * @param stop Caller cancellation signal sampled at start and each step; retained safely until cleanup.
   * @return Success, or the first start failure after cleanup once start was accepted.
   * Wrong-thread, reentrant and repeated starts reject without changing the active session.
   */
  std::expected<void, ApplicationError> start(ApplicationScene &scene, ApplicationReadyTerminal &terminal,
                                              std::stop_token stop = {});
  /** @brief Service one bounded input/dispatch/render/output cycle without waiting.
   * Uses existing input/scheduler/preparation budgets and at most one frame and one flush.
   * User callbacks and ready transport operations must themselves return in bounded time.
   * Transport EOF drains admitted input/output. Attached streams additionally retain the session
   * until source terminal outcomes and their final output complete; each step still never waits.
   * @return Owning cumulative progress and completion, or the retained first failure after cleanup.
   * NOT_STARTED, WRONG_THREAD and REENTRANT_OPERATION reject without stopping a session.
   */
  std::expected<ApplicationStep, ApplicationError> step();
  /** @return Owning cumulative totals; call only on the UI owner thread outside concurrent operations. */
  ApplicationStats stats() const noexcept;
  /** @brief Open standard input/output and restore them before returning.
   * Requires the default steady clock; an injected clock returns INVALID_OPTIONS before opening.
   * Transport EOF finishes decoding, delivers admitted CONTROL and flushes submitted output.
   * Cell-only/static scenes do not wait for future frame deadlines or promise a final repaint.
   * Attached streams additionally drain source terminal outcomes, preparation and final output;
   * an open source keeps the session alive independently of transport input EOF.
   * @param scene Borrowed scene which must outlive this call.
   * @param stop Optional caller cancellation signal.
   * @return Owning totals or detailed first failure and separate restoration error.
   * Opt-in background workers start before native terminal open. After stop, coroutine retirement
   * and terminal close attempt, a final explicit join may wait for cooperative user work.
   */
  std::expected<ApplicationStats, ApplicationError> run(ApplicationScene &scene, std::stop_token stop = {});
  /** @brief Run against a borrowed custom terminal; always close before returning once accepted.
   * Transport EOF follows the native overload's cutoff and attached-stream drain policy.
   * A replay clock must keep advancing while an attached stream has pending work. Static scenes
   * need time before transport EOF when they require a final visible repaint.
   * @param scene Borrowed scene which must outlive this call.
   * @param terminal Exclusive transport borrowed through cleanup; no ownership transfer.
   * @param stop Optional caller cancellation signal.
   * @return Owning totals or detailed first failure and separate restoration error.
   * The caller has already opened this terminal: default background startup occurs before scene
   * callbacks, not before that external open. Final owned join follows the terminal close attempt.
   */
  std::expected<ApplicationStats, ApplicationError> run(ApplicationScene &scene, ApplicationTerminal &terminal,
                                                        std::stop_token stop = {});

private:
  struct State;
  explicit Application(std::unique_ptr<State> state);
  void prepareBackground(const ApplicationScene &scene, bool hosted);
  void finishBackground() noexcept;
  void finishSession() noexcept;
  std::unique_ptr<State> state_;
};
} // namespace portals
