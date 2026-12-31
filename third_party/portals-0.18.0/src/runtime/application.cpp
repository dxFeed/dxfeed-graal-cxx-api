// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "../widgets/scroll_controls_state.hpp"
#include "../widgets/scroll_preparation_state.hpp"
#include "canvas_view_state.hpp"
#include "scene_paint.hpp"
#include <portals/application.hpp>
#include <portals/background.hpp>

#include <algorithm>
#include <atomic>
#include <thread>
#ifdef _WIN32
#  define NOMINMAX
#  include <windows.h>
#endif

namespace portals {
namespace {
struct Failure {
  ApplicationCause cause;
  std::optional<BackgroundError> background{};
};

template <class T, class E> T require(std::expected<T, E> value) {
  if (!value) {
    if constexpr (std::same_as<E, BackgroundError>) {
      throw Failure{ApplicationFailure::BACKGROUND_FAILED, value.error()};
    } else {
      throw Failure{value.error(), {}};
    }
  }

  if constexpr (!std::is_void_v<T>) {
    return std::move(*value);
  }
}

void captureFailure(ApplicationPhase phase, std::optional<ApplicationError> &error) {
  if (error) {
    return;
  }

  try {
    throw;
  } catch (const Failure &failure) {
    error.emplace(ApplicationError{phase, failure.cause, {}, failure.background});
  } catch (const std::bad_alloc &) {
    error.emplace(ApplicationError{phase, ApplicationFailure::NO_MEMORY, {}});
  } catch (...) {
    error.emplace(ApplicationError{phase, ApplicationFailure::CALLBACK_FAILED, {}});
  }
}

TerminalDeadline deadlineAt(SchedulerTime time) {
  return TerminalDeadline(std::chrono::milliseconds(time));
}

class SurfacePaint final : public PaintContext {
public:
  SurfacePaint(NodeGeometry geometry, CellRect decorationClip, std::vector<RenderCommand> &commands, std::size_t limit)
      : geometry_(geometry), decorationClip_(decorationClip), commands_(commands), limit_(limit) {
  }

  std::expected<void, TreeError> submit(std::span<const RenderCommand> commands) override {
    if (commands.size() > limit_ - commands_.size()) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }

    for (const auto &command : commands) {
      auto result = std::visit(
        [&](const auto &value) -> std::expected<void, TreeError> {
          auto clip = value.clip.translated(geometry_.surface.origin());

          if (!clip) {
            return std::unexpected(TreeError::INVALID_GEOMETRY);
          }

          if constexpr (std::same_as<std::decay_t<decltype(value)>, TextCommand>) {
            auto origin = translated(value.origin, geometry_.surface.origin());

            if (!origin) {
              return std::unexpected(TreeError::INVALID_GEOMETRY);
            }

            auto translatedText = value;

            translatedText.origin = *origin;
            translatedText.clip = clip->intersection(geometry_.clip);
            commands_.emplace_back(translatedText);
          } else {
            auto area = value.area.translated(geometry_.surface.origin());

            if (!area) {
              return std::unexpected(TreeError::INVALID_GEOMETRY);
            }

            if constexpr (std::same_as<std::decay_t<decltype(value)>, FillCommand>) {
              commands_.emplace_back(FillCommand{*area, clip->intersection(geometry_.clip), value.style, value.z});
            } else {
              const auto occluder = value.occluder.translated(geometry_.surface.origin());

              if (!occluder) {
                return std::unexpected(TreeError::INVALID_GEOMETRY);
              }

              auto shadow = value;

              shadow.area = *area;
              shadow.clip = clip->intersection(decorationClip_);
              shadow.occluder = *occluder;
              commands_.emplace_back(shadow);
            }
          }

          return {};
        },
        command);

      if (!result) {
        return result;
      }
    }

    return {};
  }

private:
  NodeGeometry geometry_;
  CellRect decorationClip_;
  std::vector<RenderCommand> &commands_;
  std::size_t limit_;
};

void paintTree(WidgetTree &tree, Node<Widget> node, std::vector<RenderCommand> &commands, std::size_t limit) {
  auto snapshot = require(tree.inspect(node));

  if (!snapshot.visible || !snapshot.geometry.valid) {
    return;
  }

  SurfacePaint sink(snapshot.geometry, snapshot.decorationClip.value_or(snapshot.geometry.clip), commands, limit);

  require(tree.paint(node, sink));

  for (auto child : snapshot.children) {
    paintTree(tree, child, commands, limit);
  }
}

void paintSceneTree(WidgetTree &tree, Node<Widget> node, SceneFrame &frame) {
  const auto snapshot = require(tree.inspect(node));

  if (!snapshot.visible || !snapshot.geometry.valid) {
    return;
  }

  std::optional<SceneError> error;
  detail::SurfaceScenePaint sink(snapshot.geometry, snapshot.decorationClip.value_or(snapshot.geometry.clip), frame,
                                 error);
  auto painted = tree.paint(node, sink);

  if (error) {
    throw Failure{*error};
  }

  require(std::move(painted));

  for (auto child : snapshot.children) {
    paintSceneTree(tree, child, frame);
  }
}

DiagnosticInput inputCategory(const InputEvent &event) {
  return std::visit(
    [](const auto &value) {
      using T = std::decay_t<decltype(value)>;

      if constexpr (std::same_as<T, KeyEvent>) {
        return DiagnosticInput::KEY;
      } else if constexpr (std::same_as<T, TextInputEvent>) {
        return DiagnosticInput::TEXT;
      } else if constexpr (std::same_as<T, PasteInputEvent>) {
        return DiagnosticInput::PASTE;
      } else if constexpr (std::same_as<T, MouseInputEvent>) {
        return DiagnosticInput::MOUSE;
      }

      else {
        return DiagnosticInput::OTHER;
      }
    },
    event);
}
} // namespace

LayoutSnapshot::LayoutSnapshot(std::uint64_t session, std::shared_ptr<const std::vector<Record>> records)
    : session_(session), records_(std::move(records)) {
}

LayoutSnapshot::LayoutSnapshot(std::uint64_t session, std::shared_ptr<const std::vector<Record>> records,
                               std::shared_ptr<const std::vector<GeometryRecord>> geometry, std::uint64_t revision,
                               std::uint64_t inputGeneration)
    : session_(session), records_(std::move(records)), geometry_(std::move(geometry)), geometryRevision_(revision),
      inputGeneration_(inputGeneration) {
}

std::expected<LayoutSnapshot, TreeError> LayoutSnapshot::capture(WidgetTree &tree, Node<Widget> node) {
  try {
    auto ancestor = node;
    bool ancestorsVisible = true;

    // A subtree capture must also respect hidden ancestors outside that subtree.
    while (ancestor != Node<Widget>{}) {
      auto state = tree.inspect(ancestor);

      if (!state) {
        return std::unexpected(state.error());
      }

      ancestorsVisible = ancestorsVisible && state->visible;
      ancestor = state->parent;
    }

    // Sharing immutable storage keeps snapshot moves allocation-free, including
    // MSVC Debug where moving a vector may allocate an iterator proxy in noexcept.
    auto records = std::make_shared<std::vector<Record>>(0);
    auto collect = [&](auto &self, Node<Widget> current, bool parentVisible) -> std::expected<void, TreeError> {
      auto state = tree.inspect(current);

      if (!state) {
        return std::unexpected(state.error());
      }

      const bool visible = parentVisible && state->visible;

      if (visible && !state->geometry.valid) {
        return std::unexpected(TreeError::INVALID_GEOMETRY);
      }

      records->push_back({current.id(), visible ? state->geometry.local.size() : CellSize{}});

      // Hidden descendants still need identity records so all views can prepare
      // against this snapshot after an earlier view invalidates the live tree.
      for (const auto child : state->children) {
        auto result = self(self, child, visible);

        if (!result) {
          return result;
        }
      }

      return {};
    };
    auto captured = collect(collect, node, ancestorsVisible);

    if (!captured) {
      return std::unexpected(captured.error());
    }

    std::ranges::sort(*records, {}, [](const Record &record) {
      return record.id.slot;
    });

    return LayoutSnapshot(node.id().session, std::move(records));
  } catch (const std::bad_alloc &) {
    return std::unexpected(TreeError::NO_MEMORY);
  }
}

std::expected<CellSize, TreeError> LayoutSnapshot::viewport(Node<Widget> node) const noexcept {
  const auto id = node.id();

  if (!id.session || !records_) {
    return std::unexpected(TreeError::STALE_NODE);
  }

  if (id.session != session_) {
    return std::unexpected(TreeError::WRONG_SESSION);
  }

  const auto found = std::ranges::lower_bound(*records_, id.slot, {}, [](const Record &record) {
    return record.id.slot;
  });

  if (found == records_->end() || found->id != id) {
    return std::unexpected(TreeError::STALE_NODE);
  }

  return found->size;
}

std::expected<LayoutSnapshot, TreeError> LayoutSnapshot::capture(WidgetTree &tree, Node<Widget> node,
                                                                 LayoutSnapshotProfile profile) {
  if (profile == LayoutSnapshotProfile::DIMENSIONS) {
    return capture(tree, node);
  }
  if (profile != LayoutSnapshotProfile::GEOMETRY) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }
  auto revision = tree.geometryRevision();
  if (!revision) {
    return std::unexpected(revision.error());
  }
  const auto inputGeneration = tree.inputGeneration();
  try {
    bool ancestorsVisible = true;
    for (auto ancestor = node; ancestor != Node<Widget>{};) {
      auto value = tree.inspect(ancestor);
      if (!value) {
        return std::unexpected(value.error());
      }
      ancestorsVisible &= value->visible;
      ancestor = value->parent;
    }
    auto records = std::make_shared<std::vector<Record>>(0);
    auto geometry = std::make_shared<std::vector<GeometryRecord>>(0);
    auto collect = [&](auto &self, Node<Widget> current, bool parentVisible) -> std::expected<void, TreeError> {
      auto value = tree.inspect(current);
      if (!value) {
        return std::unexpected(value.error());
      }
      const bool visible = parentVisible && value->visible;
      if (visible && !value->geometry.valid) {
        return std::unexpected(TreeError::INVALID_GEOMETRY);
      }
      LayoutGeometrySnapshot captured{value->parent, value->geometry, {}, visible, {}};
      captured.geometryEpoch = value->geometryEpoch;
      captured.parentLayoutEdge = value->parentLayoutEdge;
      if (captured.parentLayoutEdge &&
          (!visible || !captured.geometryEpoch || captured.parentLayoutEdge->parent != value->parent.id() ||
           captured.parentLayoutEdge->child != current.id() ||
           captured.parentLayoutEdge->geometryEpoch != *captured.geometryEpoch)) {
        return std::unexpected(TreeError::INVALID_GEOMETRY);
      }
      std::expected<void, TreeError> status;
      auto read = tree.read(current, [&](const Widget &widget) {
        if (visible) {
          auto clip = CellRect::from({}, value->geometry.local.size());
          if (!clip) {
            status = std::unexpected(TreeError::INVALID_GEOMETRY);
            return;
          }
          const auto bounds = *clip;
          if (const auto *layout = dynamic_cast<const Layout *>(&widget)) {
            auto local = layout->childClip(value->geometry.local.size());
            if (!local) {
              status = std::unexpected(local.error());
              return;
            }
            clip = *local;
          }
          if (!bounds.contains(*clip)) {
            status = std::unexpected(TreeError::INVALID_GEOMETRY);
            return;
          }
          auto surface = clip->translated(value->geometry.surface.origin());
          if (!surface) {
            status = std::unexpected(TreeError::INVALID_GEOMETRY);
            return;
          }
          captured.descendantClip = *surface;
        } else {
          captured.geometry.valid = false;
        }
        if (const auto *state = detail::ScrollWidgetAccess::state(widget); state && state->isArea) {
          auto observation = detail::ScrollWidgetAccess::snapshot(widget, current.id(), captured.geometry, visible);
          if (!observation) {
            status = std::unexpected(observation.error());
            return;
          }
          captured.scrollArea = *observation;
        }
      });
      if (!read || !status) {
        return read ? status : read;
      }
      records->push_back({current.id(), visible ? value->geometry.local.size() : CellSize{}});
      geometry->push_back({current.id(), captured});
      for (const auto child : value->children) {
        auto copied = self(self, child, visible);
        if (!copied) {
          return copied;
        }
      }
      return {};
    };
    auto copied = collect(collect, node, ancestorsVisible);
    if (!copied) {
      return std::unexpected(copied.error());
    }
    std::ranges::sort(*records, {}, [](const Record &record) {
      return record.id.slot;
    });
    std::ranges::sort(*geometry, {}, [](const GeometryRecord &record) {
      return record.id.slot;
    });
    auto currentRevision = tree.geometryRevision();
    if (!currentRevision) {
      return std::unexpected(currentRevision.error());
    }
    if (*currentRevision != *revision) {
      return std::unexpected(TreeError::WOULD_BLOCK);
    }
    return LayoutSnapshot(node.id().session, std::move(records), std::move(geometry), *revision, inputGeneration);
  } catch (const std::bad_alloc &) {
    return std::unexpected(TreeError::NO_MEMORY);
  }
}

std::expected<LayoutGeometrySnapshot, TreeError> LayoutSnapshot::geometry(Node<Widget> node) const noexcept {
  const auto id = node.id();
  if (!id.session || !records_) {
    return std::unexpected(TreeError::STALE_NODE);
  }
  if (id.session != session_) {
    return std::unexpected(TreeError::WRONG_SESSION);
  }
  if (!geometry_) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }
  const auto found = std::ranges::lower_bound(*geometry_, id.slot, {}, [](const GeometryRecord &record) {
    return record.id.slot;
  });
  return found == geometry_->end() || found->id != id
           ? std::expected<LayoutGeometrySnapshot, TreeError>(std::unexpected(TreeError::STALE_NODE))
           : std::expected<LayoutGeometrySnapshot, TreeError>(found->value);
}

std::expected<std::uint64_t, TreeError> LayoutSnapshot::geometryRevision() const noexcept {
  if (!records_) {
    return std::unexpected(TreeError::STALE_NODE);
  }
  return geometry_ ? std::expected<std::uint64_t, TreeError>(geometryRevision_)
                   : std::unexpected(TreeError::INVALID_ARGUMENT);
}

std::expected<detail::ScrollSnapshotAdmission, TreeError> LayoutSnapshot::admitScrollSnapshot(WidgetTree &tree) const {
  if (!geometry_) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }
  auto root = tree.root();
  if (!root) {
    return std::unexpected(root.error());
  }
  if (root->id().session != session_) {
    return std::unexpected(TreeError::WRONG_SESSION);
  }
  auto allowed = tree.withScope(*root, [](const UiScope &) {
  });
  if (!allowed) {
    return std::unexpected(allowed.error());
  }
  const auto current = tree.inputGeneration();
  if (!current || !inputGeneration_) {
    return std::unexpected(TreeError::IDENTITY_EXHAUSTED);
  }
  return current == inputGeneration_ ? detail::ScrollSnapshotAdmission::CURRENT
                                     : detail::ScrollSnapshotAdmission::STALE;
}

namespace {
struct StreamCapture {
  std::weak_ptr<detail::CanvasViewState> view;
  std::uint64_t identity{}, sequence{};
};

// An immutable reservation owner may outlive Application on a cancelling worker.
// It owns no UI state; the admitted byte bound is checked before buffer growth.
struct StreamHostQuota {
  std::size_t bytes{};
};
} // namespace

struct Application::State {
  struct Run;
  ApplicationOptions options;
  SchedulerClock clock;
  std::thread::id owner = std::this_thread::get_id();
  std::unique_ptr<Scheduler> scheduler;
  std::unique_ptr<WidgetTree> tree;
  std::unique_ptr<EventRouter> router;
  Node<Widget> root;
  std::stop_source stop;
  bool ran{}, operating{}, complete{}, pointerRouting{};
  ApplicationStats stats;
  ApplicationPhase phase{ApplicationPhase::OPEN};
  std::optional<ApplicationError> error;
  ApplicationScene *scene{};
  ApplicationTerminal *legacy{};
  ApplicationReadyTerminal *ready{};
  std::unique_ptr<Run> run;
  UiScope backgroundScope;
  SchedulerConnection<int> backgroundWake;
  std::unique_ptr<BackgroundPool> ownedBackground;
  UiScope streamScope;
  SchedulerConnection<int> streamWake;
  std::shared_ptr<const StreamHostQuota> streamQuota;
  std::vector<std::weak_ptr<detail::CanvasViewState>> streams;
  std::vector<StreamCapture> preparingStreams, pendingStreams;
  std::uint64_t streamIdentity{};
  bool streamMode{};

  struct Cancel {
    Application *app;

    void operator()() const noexcept {
      app->requestStop();
    }
  };

  std::unique_ptr<std::stop_callback<Cancel>> cancellation;
  std::stop_token readyStop;

  ~State();

  State(ApplicationOptions policy, SchedulerClock time);

  void observe(ApplicationPhase measuredPhase, std::chrono::nanoseconds elapsed) {
    if (!options.observer.callback) {
      return;
    }

    try {
      options.observer.callback(options.observer.context, measuredPhase, elapsed);
    } catch (...) {
      throw Failure{ApplicationFailure::OBSERVER_FAILED};
    }
  }

  template <class Callback> void measure(ApplicationPhase measuredPhase, Callback &&callback) {
    if (!options.observer.callback) {
      callback();

      return;
    }

    const auto begin = std::chrono::steady_clock::now();

    callback();

    observe(measuredPhase, std::chrono::steady_clock::now() - begin);
  }
};

struct Application::State::Run {
  struct PointerNotice {
    std::uint64_t generation{};
  };

  using Control = std::variant<InputEvent, CellSize, PointerNotice>;
  Application &app;
  State &state;
  ApplicationScene &scene;

  // The writer sees only one stable output adapter. Legacy deadline I/O is used
  // exclusively by the synchronous host, while step installs only ready operations.
  struct Output final : FrameOutput {
    State &state;
    Application &app;
    std::optional<TerminalDeadline> progressDeadline;

    Output(State &owner, Application &application) : state(owner), app(application) {
    }

    std::expected<void, TerminalError> submit(std::string bytes) override {
      return state.ready ? state.ready->submit(std::move(bytes)) : state.legacy->submit(std::move(bytes));
    }

    TerminalWrite flush(TerminalDeadline deadline, std::stop_token stop) override {
      if (state.ready) {
        return state.ready->flushReady(stop);
      }

      if (state.streamMode && state.options.raster->nonblocking_output) {
        const auto batchDeadline = progressDeadline.value_or(deadline);

        if (auto progress = state.legacy->progressOutput(batchDeadline, stop)) {
          progressDeadline = batchDeadline;

          return observeProgress(*progress, batchDeadline);
        }

        // A protocol transition may temporarily suspend supported frame progress.
        // Keep its original deadline, but do not change never-supported legacy hosts.
        if (progressDeadline) {
          return observeProgress(state.legacy->flush(batchDeadline, stop), batchDeadline);
        }
      }

      return state.legacy->flush(deadline, stop);
    }

    TerminalWrite observeProgress(TerminalWrite result, TerminalDeadline deadline) {
      if (!result.error && result.pending != 0 &&
          (result.status == TerminalStatus::PENDING || result.status == TerminalStatus::DEADLINE) &&
          deadlineAt(app.now()) >= deadline) {
        result.status = TerminalStatus::FAILED;
        result.error = TerminalError{TerminalErrorKind::OUTPUT_TIMEOUT};
      }

      if (result.pending == 0) {
        progressDeadline.reset();
      }

      return result;
    }
  } output;

  ApplicationStats &stats;
  ApplicationPhase &phase;
  std::optional<ApplicationError> &error;
  CellSize viewport;
  CellSize observedViewport;
  InputPointerContext pointerContext;
  std::optional<InputSizeReport> wireMetrics, futureMetrics;
  InputCoordinateMode wireMode{InputCoordinateMode::CELL};
  InputDecoder decoder;
  UiScope scope;
  SchedulerConnection<Control> channel;
  std::optional<FrameWriter> writer;
  std::optional<SceneFrameWriter> sceneWriter;

  using Capture = StreamCapture;

  // This mailbox contains owning worker-safe values only. A cancelled ticket may
  // suppress publish(), so run exit (or destruction before run) releases admission.
  struct Preparation {
    std::optional<PreparedSceneOutput> output;
    std::optional<ApplicationCause> error;
    std::atomic<bool> exited{};
    Publisher<int> wake;
  };

  struct PrepareJob final : BackgroundJob {
    SceneFrame frame;
    std::shared_ptr<RasterRenderer> renderer;
    RasterPreparationDomain domain;
    std::shared_ptr<Preparation> result;
    std::shared_ptr<const StreamHostQuota> quota;

    PrepareJob(SceneFrame input, const ApplicationRasterOptions &options, std::shared_ptr<Preparation> mailbox,
               std::shared_ptr<const StreamHostQuota> reservation)
        : frame(std::move(input)), renderer(options.renderer), domain(options.writer.preparation),
          result(std::move(mailbox)), quota(std::move(reservation)) {
    }

    ~PrepareJob() override {
      if (result) {
        result->exited.store(true, std::memory_order_release);
        result->wake.wake();
      }
    }

    void run(std::stop_token stop) noexcept override {
      auto mailbox = std::move(result);

      struct Exit {
        Preparation &result;

        ~Exit() {
          result.exited.store(true, std::memory_order_release);
          result.wake.wake();
        }
      } exit{*mailbox};

      // A host may retain the completed job. Move all image-bearing input/result
      // ownership into this run extent so such retention does not pin old batches.
      auto input = std::move(frame);
      auto provider = std::move(renderer);

      try {
        auto composed = prepareSceneFrame(input, stop);

        if (!composed) {
          mailbox->error = composed.error();
        } else {
          auto prepared = prepareSceneOutput(std::move(*composed), provider, domain, stop);

          if (prepared) {
            mailbox->output.emplace(std::move(*prepared));
          } else {
            mailbox->error = prepared.error();
          }
        }
      } catch (const std::bad_alloc &) {
        mailbox->error = ApplicationFailure::NO_MEMORY;
      } catch (...) {
        mailbox->error = ApplicationFailure::CALLBACK_FAILED;
      }

      // The final guard acknowledges exit independently of publication and executor ownership.
    }

    std::expected<void, AsyncError> publish() override {
      return {};
    }
  };

  std::shared_ptr<Preparation> preparation;
  std::unique_ptr<BackgroundJob> unadmitted;
  BackgroundTicket preparationTicket;
  std::vector<Capture> &preparingCaptures, &pendingCaptures;
  std::uint64_t capacityEpoch{};
  bool preparationStale{}, streamDirty{};
  std::uint64_t rasterRevision{};
  std::optional<TerminalRead> batch;
  std::shared_ptr<const Control> pending;
  DiagnosticContext pendingContext;
  std::size_t byteOffset{}, eventOffset{};
  SchedulerTime arrival{}, nextFrame{};
  bool ending{}, finished{}, drain{}, hoverMotionEnabled{};
  const std::uint32_t frameInterval;

  ~Run() {
    preparationTicket.cancel();

    for (auto &weak : state.streams) {
      if (auto view = weak.lock()) {
        view->retire();
      }
    }
  }

  static InputOptions inputOptions(const State &owner) {
    auto options = owner.options.input;

    if (owner.legacy && owner.legacy->terminalReports()) {
      options.terminal_reports = true;
    }

    return options;
  }

  bool matchesViewport(const InputSizeReport &metrics) const noexcept {
    return observedViewport.width > 0 && observedViewport.height > 0 &&
           metrics.columns == static_cast<std::uint32_t>(observedViewport.width) &&
           metrics.rows == static_cast<std::uint32_t>(observedViewport.height) && metrics.text_width_px != 0 &&
           metrics.text_height_px != 0;
  }

  bool refreshPointerContext(bool resized = false) {
    const InputSizeReport *metrics = wireMetrics && matchesViewport(*wireMetrics) ? &*wireMetrics : nullptr;

    if (!metrics && resized && futureMetrics && matchesViewport(*futureMetrics)) {
      metrics = &*futureMetrics;
    }

    InputPointerContext next;

    next.mode = wireMode;
    next.generation = pointerContext.generation;

    if (metrics && wireMode == InputCoordinateMode::PIXEL) {
      next.columns = metrics->columns;
      next.rows = metrics->rows;
      next.text_width_px = metrics->text_width_px;
      next.text_height_px = metrics->text_height_px;
    }

    // Native setup may already have enabled pixels while this retained prefix
    // still belongs to the old cell stream. Only the published pixel context can
    // request a runtime downgrade; historical startup metrics cannot do so early.
    if (wireMode == InputCoordinateMode::PIXEL) {
      require(state.ready ? state.ready->pointerMetrics(metrics != nullptr)
                          : state.legacy->pointerMetrics(metrics != nullptr));
    }

    if (next == pointerContext) {
      return false;
    }

    if (next.generation == std::numeric_limits<std::uint64_t>::max()) {
      throw Failure{TerminalError{TerminalErrorKind::INPUT_PROTOCOL}};
    }

    ++next.generation;
    pointerContext = next;
    decoder.setPointerContext(next);

    return true;
  }

  Run(Application &application, State &owner)
      : app(application), state(owner), scene(*owner.scene), output(owner, application), stats(owner.stats),
        phase(owner.phase), error(owner.error),
        viewport(require(owner.ready ? owner.ready->size() : owner.legacy->size())), observedViewport(viewport),
        decoder(require(InputDecoder::create(inputOptions(state)))), scope(require(app.scheduler().makeScope())),
        preparingCaptures(owner.preparingStreams), pendingCaptures(owner.pendingStreams),
        frameInterval((1000u + state.options.framesPerSecond - 1) / state.options.framesPerSecond) {
    if (state.options.raster) {
      sceneWriter.emplace(output, state.options.raster->writer, state.options.scheduler.diagnostics);
    } else {
      writer.emplace(output, state.options.writer, state.options.scheduler.diagnostics);
    }

    require(app.tree().invalidate(app.root(), Invalidation::LAYOUT));
    channel = require(app.scheduler().connect<Control>(
      scope,
      [this](auto control) {
        try {
          if (state.options.observer.callback) {
            state.observe(ApplicationPhase::CONTROL_LATENCY,
                          std::chrono::milliseconds(app.scheduler().metrics().control.last_latency));
          }

          if (const auto *size = std::get_if<CellSize>(control.get())) {
            require(app.router().cancelPointerCapture());
            viewport = *size;
            require(app.tree().invalidate(app.root(), Invalidation::LAYOUT));

            return;
          }

          if (std::holds_alternative<PointerNotice>(*control)) {
            require(app.router().cancelPointerCapture());

            return;
          }

          const auto &event = std::get<InputEvent>(*control);

          ++stats.inputs;

          if (const auto *issue = std::get_if<InputIssue>(&event); issue && issue->invalidates_pointer_metrics) {
            require(app.router().cancelPointerCapture());
          }

          if (state.pointerRouting) {
            if (const auto *key = std::get_if<KeyEvent>(&event);
                key && key->key == InputKey::ESCAPE && key->action != KeyAction::RELEASE) {
              require(app.router().cancelPointerCapture());
            }

            if (const auto *mouse = std::get_if<MouseInputEvent>(&event);
                mouse && (mouse->action == MouseAction::MOVE ||
                          (mouse->action == MouseAction::RELEASE && mouse->button == MouseButton::LEFT))) {
              const auto captured = require(app.router().pointerCapture());

              if (captured != Node<Widget>{}) {
                // A global interceptor must not swallow a captured continuation or release.
                require(app.router().dispatch(event));

                return;
              }
            }
          }

          if (!require(scene.input(app, event))) {
            require(app.router().dispatch(event));
          }
        } catch (...) {
          phase = ApplicationPhase::INPUT;
          captureFailure(phase, error);
          app.requestStop();
        }
      },
      SchedulerLane::CONTROL));
  }

  void readInput() {
    if (!batch && !pending && !drain && !ending) {
      arrival = app.now();

      auto deadline = deadlineAt(arrival) + state.options.inputSlice;

      if (const auto decodeDeadline = decoder.deadline()) {
        if (*decodeDeadline <= arrival) {
          drain = true;

          return;
        }

        deadline = std::min(deadline, deadlineAt(*decodeDeadline));
      }

      // Only the synchronous host reaches the legacy branch. The public step
      // accepts no deadline transport and therefore cannot accidentally read(now).
      batch.emplace(state.ready ? state.ready->poll(state.stop.get_token())
                                : state.legacy->read(deadline, state.stop.get_token()));
      arrival = app.now();
      byteOffset = eventOffset = 0;

      if (batch->error) {
        throw Failure{*batch->error};
      }

      if (batch->status == TerminalStatus::STOPPED) {
        app.requestStop();

        return;
      }

      if (batch->status == TerminalStatus::FAILED) {
        throw Failure{TerminalError{TerminalErrorKind::SYSTEM}};
      }

      ending = batch->status == TerminalStatus::END_OF_INPUT;
    }
  }

  void admitProtocol(const InputProtocolEvent &report, std::optional<Control> &control) {
    require(state.ready ? state.ready->protocol(report) : state.legacy->protocol(report));

    if (const auto *metrics = std::get_if<InputSizeReport>(&report)) {
      wireMetrics = *metrics;

      if (!matchesViewport(*metrics)) {
        futureMetrics = *metrics;
      }

      if (refreshPointerContext()) {
        control.emplace(PointerNotice{pointerContext.generation});
      }
    }
  }

  void admitInput() {
    // Keep exactly one native batch/raw suffix and one rejected CONTROL owner. A full
    // queue never consumes the retained event; dispatch below releases queue capacity.

    for (std::size_t work = 0; work < state.options.inputBudget; ++work) {
      if (pending) {
        DiagnosticScope diagnostic(app.tree().diagnostics(), pendingContext);

        auto published = channel.publisher.publish(pending);

        if (!published && published.error() == SchedulerError::WOULD_BLOCK) {
          break;
        }

        require(std::move(published));
        pending.reset();
      }

      std::optional<Control> control;

      if (batch && batch->resized) {
        const auto size = *batch->resized;

        batch->resized.reset();

        if (size != observedViewport) {
          observedViewport = size;
          refreshPointerContext(true);
          control.emplace(size);
        }
      } else if (batch && batch->coordinate_mode) {
        wireMode = *batch->coordinate_mode;
        batch->coordinate_mode.reset();

        if (refreshPointerContext()) {
          control.emplace(PointerNotice{pointerContext.generation});
        }
      } else if (batch && eventOffset < batch->events.size()) {
        control.emplace(batch->events[eventOffset++]);
      } else if (batch && batch->protocol) {
        const auto report = std::exchange(batch->protocol, {});

        admitProtocol(*report, control);
      } else {
        if (finished) {
          break;
        }

        const auto bytes = batch ? std::string_view(batch->bytes).substr(byteOffset) : std::string_view{};
        const auto stamp = bytes.empty() ? app.now() : arrival;
        auto step = require(ending && bytes.empty() ? decoder.finish(stamp) : decoder.next(bytes, stamp));

        byteOffset += step.consumed;
        drain = step.status == InputStatus::WORK_LIMIT || step.event.has_value() || step.protocol.has_value();
        finished = step.status == InputStatus::FINISHED;

        if (step.status == InputStatus::FAILED) {
          throw Failure{InputError::FAILED};
        }

        if (step.protocol) {
          admitProtocol(*step.protocol, control);
        }

        if (step.event) {
          if (const auto *issue = std::get_if<InputIssue>(&*step.event); issue && issue->invalidates_pointer_metrics) {
            wireMetrics.reset();
            futureMetrics.reset();
            refreshPointerContext();
          }

          const auto *mouse = std::get_if<MouseInputEvent>(&*step.event);

          if (!mouse || !mouse->precision || mouse->precision->generation == pointerContext.generation) {
            control.emplace(std::move(*step.event));
          }
        }

        if (batch && byteOffset == batch->bytes.size() && eventOffset == batch->events.size()) {
          batch.reset();
        }

        if (!control && !drain) {
          break;
        }
      }

      if (control) {
        pendingContext = {};

        if (auto *diagnostics = app.tree().diagnostics()) {
          const auto *event = std::get_if<InputEvent>(&*control);
          pendingContext = diagnostics->beginInput(event ? inputCategory(*event) : DiagnosticInput::OTHER);
        }

        pending = std::make_shared<const Control>(std::move(*control));
      }
    }
  }

  bool dispatch() {
    phase = ApplicationPhase::DISPATCH;
    const auto dispatched = require(app.scheduler().dispatch());

    if (dispatched.callback_failures) {
      throw Failure{SchedulerError::CALLBACK_FAILED};
    }

    if (!dispatched.stopped && !state.stop.stop_requested()) {
      // Late declarative subtrees opt into the same session-owned service, never a row-owned worker.
      app.prepareBackground(scene, state.ready != nullptr);
      if (auto *executor = app.background()) {
        executor->service();
      }

      require(scene.afterDispatch(app));
      app.prepareBackground(scene, state.ready != nullptr);

      if (!state.stop.stop_requested() && !hoverMotionEnabled && scene.requiresHoverMotion()) {
        hoverMotionEnabled =
          require(state.ready ? state.ready->enableHoverMotion() : state.legacy->enableHoverMotion());
      }

      serviceStreams();
    }

    return !dispatched.stopped && !state.stop.stop_requested();
  }

  std::optional<bool> viewVisible(const detail::CanvasViewState &view) {
    auto node = view.node;
    bool arranged = true;

    while (node != Node<Widget>{}) {
      const auto snapshot = app.tree().inspect(node);

      if (!snapshot || !snapshot->visible) {
        return false;
      }

      if (snapshot->geometry.valid &&
          (snapshot->geometry.clip.size().width == 0 || snapshot->geometry.clip.size().height == 0)) {
        return false;
      }

      arranged = arranged && snapshot->geometry.valid;
      node = snapshot->parent;
    }

    // Unknown geometry may admit the first layout, but cannot prove a visible drain.
    return arranged ? std::optional{true} : std::nullopt;
  }

  void serviceStreams(bool admitPublications = true) {
    // The registry has fixed slots. A terminal callback may remove or create views
    // without invalidating this iteration; the local owner pins only this binding.
    for (std::size_t index = 0; index < state.streams.size(); ++index) {
      auto view = state.streams[index].lock();

      if (!view || view->retired) {
        continue;
      }

      auto snapshot = view->consumer.snapshot();

      if (!snapshot.outcome) {
        if (snapshot.source == FrameSourceCause::SOURCE_FAILED ||
            snapshot.source == FrameSourceCause::SOURCE_ABANDONED) {
          (void)detail::FrameStreamAccess::completePresentation(view->consumer, FramePresentationStatus::FAILED);
        } else if (snapshot.source == FrameSourceCause::CANCELLED) {
          (void)detail::FrameStreamAccess::completePresentation(view->consumer, FramePresentationStatus::CANCELLED);
        } else if (snapshot.source == FrameSourceCause::EOF_REACHED) {
          const auto visible = viewVisible(*view);

          if (visible && !*visible) {
            (void)detail::FrameStreamAccess::completePresentation(view->consumer,
                                                                  FramePresentationStatus::SKIPPED_NOT_VISIBLE);
          } else if (visible &&
                     (snapshot.last_sequence == 0 || snapshot.committed_sequence == snapshot.last_sequence)) {
            (void)detail::FrameStreamAccess::completePresentation(view->consumer, FramePresentationStatus::DRAINED);
          }
        }
      }

      snapshot = view->consumer.snapshot();

      if (snapshot.outcome && !view->notified) {
        view->notified = true;

        auto callback = std::move(view->options.onFinished);

        if (callback && !view->retired) {
          callback(*snapshot.outcome);
        }
      }

      // Publication does not mutate the tree while a valid batch is preparing.
      // This separates source cadence from structural invalidation and avoids starvation.
      if (admitPublications && !view->retired && !preparation && !view->needs_visibility &&
          viewVisible(*view).value_or(true) && snapshot.last_sequence > view->sequence) {
        if (auto latest = detail::FrameStreamAccess::takeLatest(view->consumer)) {
          view->image = std::move(latest->image);
          view->sequence = latest->sequence;
          streamDirty = true;
        }
      }
    }
  }

  CellBuffer buildFrame() {
    // Commands borrow widget text. Consume them into owning cells before releasing
    // the tree frame; keep original component errors across its callback boundary.
    std::optional<CellBuffer> frame;
    std::optional<Failure> failure;

    auto framed = app.tree().frame([&] {
      try {
        const auto rect = require(CellRect::from({}, viewport).transform_error([](auto) {
          return TreeError::INVALID_GEOMETRY;
        }));
        std::vector<RenderCommand> commands(std::initializer_list<RenderCommand>{});

        require(layoutTree(app.tree(), app.root(), rect, rect));
        paintTree(app.tree(), app.root(), commands, state.options.render.max_commands);
        frame.emplace(require(renderFullFrame(viewport, commands, state.options.widthPolicy, state.options.render)));
      } catch (const Failure &value) {
        failure.emplace(value);
      }
    });

    if (failure) {
      throw *failure;
    }

    require(std::move(framed));

    return std::move(*frame);
  }

  SceneFrame captureSceneFrame() {
    const auto &rasterOptions = *state.options.raster;

    if (rasterRevision == std::numeric_limits<std::uint64_t>::max()) {
      throw Failure{SceneError{SceneErrorKind::INVALID_ARGUMENT}};
    }

    ++rasterRevision;

    const SceneStamp stamp{1, rasterRevision, rasterRevision, rasterOptions.writer.profile.capability_revision,
                           rasterOptions.writer.profile.identity};
    auto frame = require(
      SceneFrame::from(viewport, state.options.widthPolicy, rasterOptions.writer.geometry, stamp, rasterOptions.scene));
    std::optional<Failure> failure;
    auto framed = app.tree().frame([&] {
      try {
        const auto rect = require(CellRect::from({}, viewport).transform_error([](auto) {
          return TreeError::INVALID_GEOMETRY;
        }));

        require(layoutTree(app.tree(), app.root(), rect, rect));
        paintSceneTree(app.tree(), app.root(), frame);
      } catch (const Failure &value) {
        failure.emplace(value);
      }
    });

    if (failure) {
      throw *failure;
    }

    require(std::move(framed));

    return frame;
  }

  PreparedSceneOutput buildSceneFrame() {
    auto frame = captureSceneFrame();
    const auto &rasterOptions = *state.options.raster;

    // This is the owning boundary: preparation sees no live widget text/context.
    auto prepared = require(prepareSceneFrame(frame, state.stop.get_token()));

    return require(prepareSceneOutput(std::move(prepared), rasterOptions.renderer, rasterOptions.writer.preparation,
                                      state.stop.get_token()));
  }

  bool writerPending() const noexcept {
    return sceneWriter ? sceneWriter->pending() : writer->pending();
  }

  TerminalWrite flushWriter(TerminalDeadline deadline, std::stop_token stop) {
    return sceneWriter ? sceneWriter->flush(deadline, stop) : writer->flush(deadline, stop);
  }

  LayoutSnapshot captureLayout() {
    std::optional<LayoutSnapshot> snapshot;
    std::optional<Failure> failure;
    auto framed = app.tree().frame([&] {
      try {
        const auto rect = require(CellRect::from({}, viewport).transform_error([](auto) {
          return TreeError::INVALID_GEOMETRY;
        }));

        require(layoutTree(app.tree(), app.root(), rect, rect));
        snapshot.emplace(require(scene.usesGeometrySnapshot()
                                   ? LayoutSnapshot::capture(app.tree(), app.root(), LayoutSnapshotProfile::GEOMETRY)
                                   : LayoutSnapshot::capture(app.tree(), app.root())));
      } catch (const Failure &value) {
        failure.emplace(value);
      }
    });

    if (failure) {
      throw *failure;
    }

    require(std::move(framed));

    return std::move(*snapshot);
  }

  Invalidation consumePreparationRequest(DiagnosticContext &frameContext) {
    const auto dirty = require(app.tree().consumeFrameRequest());
    const auto requestedContext = app.tree().diagnosticFrame();

    // Layout's in-frame PAINT has no new causal token. Keep the last real request
    // so an otherwise unchanged preparation still links input to submitted output.
    if (requestedContext.frameId) {
      frameContext = requestedContext;
    }

    return dirty;
  }

  void prepareViews(DiagnosticContext &frameContext) {
    for (std::size_t pass = 0; pass < state.options.maxPreparationPasses; ++pass) {
      const auto snapshot = captureLayout();

      // Arrangement requests PAINT. Only fresh LAYOUT work from view preparation
      // repeats the pass; all hooks share the pin established by prepare once.
      consumePreparationRequest(frameContext);
      require(scene.prepareViews(app, snapshot));

      if (consumePreparationRequest(frameContext) != Invalidation::LAYOUT) {
        return;
      }
    }

    throw Failure{TreeError::WOULD_BLOCK};
  }

  void renderReady() {
    if (state.streamMode) {
      try {
        renderStreamReady();
      } catch (const Failure &failure) {
        failStreams(phase == ApplicationPhase::SUBMIT ? RasterErrorPhase::SUBMIT : RasterErrorPhase::PREPARE,
                    &failure.cause);

        throw;
      } catch (const std::bad_alloc &) {
        const ApplicationCause cause{ApplicationFailure::NO_MEMORY};

        failStreams(phase == ApplicationPhase::SUBMIT ? RasterErrorPhase::SUBMIT : RasterErrorPhase::PREPARE, &cause);
        throw;
      } catch (...) {
        failStreams(phase == ApplicationPhase::SUBMIT ? RasterErrorPhase::SUBMIT : RasterErrorPhase::PREPARE);
        throw;
      }

      return;
    }

    if (writerPending() || app.now() < nextFrame) {
      return;
    }

    const auto dirty = require(app.tree().consumeFrameRequest());

    if (dirty == Invalidation::NONE) {
      return;
    }

    auto frameContext = app.tree().diagnosticFrame();
    DiagnosticScope preparing(app.tree().diagnostics(), frameContext);

    phase = ApplicationPhase::PREPARE;
    state.measure(phase, [&] {
      require(scene.prepare(app, viewport));
      consumePreparationRequest(frameContext);

      if (scene.usesPreparedLayout()) {
        prepareViews(frameContext);
      }
    });

    std::optional<CellBuffer> frame;
    std::optional<PreparedSceneOutput> mixed;

    phase = ApplicationPhase::RENDER;
    try {
      state.measure(phase, [&] {
        if (sceneWriter) {
          mixed.emplace(buildSceneFrame());
        } else {
          frame.emplace(buildFrame());
        }
      });
    } catch (const Failure &failure) {
      const auto *sceneError = std::get_if<SceneError>(&failure.cause);
      const auto *writerError = std::get_if<SceneWriterError>(&failure.cause);
      const bool cancelled = (sceneError && sceneError->kind == SceneErrorKind::CANCELLED) ||
                             (writerError && writerError->kind == SceneWriterErrorKind::CANCELLED);

      if (state.stop.stop_requested() && cancelled) {
        return;
      }

      throw;
    }

    // arrange requests paint inside layout, but this frame has already painted it.
    // Consume that work without losing the actual submission's causal token.
    require(app.tree().consumeFrameRequest());

    require(scene.completedLayout(app));

    phase = ApplicationPhase::SUBMIT;
    state.measure(phase, [&] {
      if (sceneWriter) {
        const auto stamp = mixed->scene().stamp();

        require(sceneWriter->submit(std::move(*mixed), stamp, frameContext));
      } else {
        require(writer->submit(std::move(*frame), frameContext));
      }
    });
    ++stats.frames;
    nextFrame = app.now() + frameInterval;
  }

  void failStreams(RasterErrorPhase failurePhase, const ApplicationCause *cause = nullptr) {
    for (std::size_t index = 0; index < state.streams.size(); ++index) {
      if (auto view = state.streams[index].lock(); view && !view->retired) {
        RasterError presentationError{RasterErrorKind::PREPARATION_FAILED, failurePhase, view->image.id()};

        if (cause) {
          if (const auto *composition = std::get_if<SceneError>(cause)) {
            presentationError.phase = RasterErrorPhase::COMPOSE;

            switch (composition->kind) {
            case SceneErrorKind::RASTER_ERROR:
              presentationError = composition->raster_error;

              break;
            case SceneErrorKind::COMMAND_LIMIT:
            case SceneErrorKind::TEXT_BYTE_LIMIT:
            case SceneErrorKind::METADATA_LIMIT:
            case SceneErrorKind::TILE_LIMIT:
              presentationError.kind = RasterErrorKind::RESOURCE_LIMIT;

              break;
            case SceneErrorKind::WORK_LIMIT:
              presentationError.kind = RasterErrorKind::WORK_LIMIT;

              break;
            case SceneErrorKind::ALLOCATION_FAILURE:
              presentationError.kind = RasterErrorKind::ALLOCATION_FAILURE;

              break;
            case SceneErrorKind::CANCELLED:
              presentationError.kind = RasterErrorKind::CANCELLED;

              break;
            default:
              break;
            }
          } else if (const auto *failure = std::get_if<ApplicationFailure>(cause);
                     failure && *failure == ApplicationFailure::NO_MEMORY) {
            presentationError.kind = RasterErrorKind::ALLOCATION_FAILURE;
          } else if (const auto *encoding = std::get_if<SceneWriterError>(cause)) {
            presentationError.id = encoding->id;

            switch (encoding->kind) {
            case SceneWriterErrorKind::RESOURCE_LIMIT:
            case SceneWriterErrorKind::OUTPUT_LIMIT:
            case SceneWriterErrorKind::FRAME_LIMIT:
              presentationError.kind = RasterErrorKind::RESOURCE_LIMIT;

              break;
            case SceneWriterErrorKind::WORK_LIMIT:
              presentationError.kind = RasterErrorKind::WORK_LIMIT;

              break;
            case SceneWriterErrorKind::ALLOCATION_FAILURE:
              presentationError.kind = RasterErrorKind::ALLOCATION_FAILURE;

              break;
            case SceneWriterErrorKind::CANCELLED:
              presentationError.kind = RasterErrorKind::CANCELLED;

              break;
            default:
              break;
            }
          }
        }

        (void)detail::FrameStreamAccess::completePresentation(view->consumer, FramePresentationStatus::FAILED,
                                                              presentationError);
      }
    }

    // Persist every affected result before a reentrant observer can retire its
    // siblings. Secondary observer exceptions cannot replace this primary failure.
    for (std::size_t index = 0; index < state.streams.size(); ++index) {
      if (auto view = state.streams[index].lock(); view && !view->retired) {
        const auto snapshot = view->consumer.snapshot();

        if (snapshot.outcome && !view->notified) {
          view->notified = true;

          auto callback = std::move(view->options.onFinished);

          if (callback) {
            try {
              callback(*snapshot.outcome);
            } catch (...) {
              // Continue the remaining error notifications and preserve the original cause.
            }
          }
        }
      }
    }
  }

  void renderStreamReady() {
    const auto dirty = require(app.tree().consumeFrameRequest());

    if (dirty != Invalidation::NONE) {
      streamDirty = true;

      for (auto &weak : state.streams) {
        if (auto view = weak.lock()) {
          view->needs_visibility = false;
        }
      }

      if (preparation) {
        preparationStale = true;
        preparationTicket.cancel();
        unadmitted.reset();
      }
    }

    if (preparation && unadmitted && !preparationStale && app.background()->capacityEpoch() != capacityEpoch) {
      admitPreparation();
    }

    if (preparation && preparation->exited.load(std::memory_order_acquire)) {
      if (preparationStale) {
        preparation.reset();
        preparingCaptures.clear();
      } else if (preparation->error) {
        failStreams(RasterErrorPhase::PREPARE, &*preparation->error);

        throw Failure{*preparation->error};
      } else if (preparation->output && !writerPending()) {
        auto &prepared = *preparation->output;
        const auto rasters = prepared.scene().rasters();

        pendingCaptures.clear();

        for (const auto &capture : preparingCaptures) {
          const bool visible = std::ranges::any_of(rasters, [&](const auto &raster) {
            return raster.presentation_id == capture.identity;
          });

          if (visible) {
            pendingCaptures.push_back(capture);
          } else if (auto view = capture.view.lock();
                     view && !view->retired && view->consumer.snapshot().source == FrameSourceCause::EOF_REACHED) {
            (void)detail::FrameStreamAccess::completePresentation(view->consumer,
                                                                  FramePresentationStatus::SKIPPED_NOT_VISIBLE);
          }

          if (auto view = capture.view.lock()) {
            view->needs_visibility = !visible;
          }
        }

        const auto stamp = prepared.scene().stamp();

        phase = ApplicationPhase::SUBMIT;
        require(sceneWriter->submit(std::move(prepared), stamp));
        ++stats.frames;
        preparation.reset();
        preparingCaptures.clear();
        nextFrame = app.now() + frameInterval;

        // Semantically unchanged writer submissions can commit without a transport suffix.
        if (!writerPending()) {
          acknowledgeStreams();
        }
      }
    }

    if (preparation || !streamDirty || app.now() < nextFrame) {
      if (!preparation && dirty == Invalidation::NONE) {
        for (auto &weak : state.streams) {
          if (auto view = weak.lock(); view && !view->retired && view->needs_visibility &&
                                       view->consumer.snapshot().source == FrameSourceCause::EOF_REACHED) {
            (void)detail::FrameStreamAccess::completePresentation(view->consumer,
                                                                  FramePresentationStatus::SKIPPED_NOT_VISIBLE);
          }
        }
      }

      return;
    }

    serviceStreams();

    phase = ApplicationPhase::PREPARE;
    require(scene.prepare(app, viewport));

    auto context = app.tree().diagnosticFrame();

    consumePreparationRequest(context);

    if (scene.usesPreparedLayout()) {
      prepareViews(context);
    }

    auto frame = captureSceneFrame();

    require(app.tree().consumeFrameRequest());
    require(scene.completedLayout(app));
    // Resolve EOF against the arranged clip without changing image/sequence pins
    // after capture. Publications must wait for the next scene snapshot.
    serviceStreams(false);

    if (state.stop.stop_requested()) {
      return;
    }

    preparingCaptures.clear();

    for (auto &weak : state.streams) {
      if (auto view = weak.lock(); view && !view->retired && view->image.valid()) {
        preparingCaptures.push_back({view, view->identity, view->sequence});
      }
    }

    preparation = std::make_shared<Preparation>();
    preparation->wake = state.streamWake.publisher;
    preparationStale = false;
    streamDirty = false;
    unadmitted = std::make_unique<PrepareJob>(std::move(frame), *state.options.raster, preparation, state.streamQuota);
    admitPreparation();
  }

  void admitPreparation() {
    capacityEpoch = app.background()->capacityEpoch();

    auto admitted = app.background()->submit(unadmitted);

    if (admitted) {
      preparationTicket = std::move(*admitted);
    } else if (admitted.error() != BackgroundError::WOULD_BLOCK) {
      failStreams(RasterErrorPhase::ADMIT);

      throw Failure{ApplicationFailure::BACKGROUND_FAILED, admitted.error()};
    }
  }

  void acknowledgeStreams() {
    for (const auto &capture : pendingCaptures) {
      if (auto view = capture.view.lock(); view && !view->retired) {
        (void)detail::FrameStreamAccess::markCommitted(view->consumer, capture.sequence);
      }
    }

    pendingCaptures.clear();
  }

  void flushOutput() {
    if (writerPending()) {
      phase = ApplicationPhase::FLUSH;
      state.measure(phase, [&] {
        const auto written = [&] {
          try {
            return flushWriter(deadlineAt(app.now()) + state.options.outputSlice, state.stop.get_token());
          } catch (...) {
            failStreams(RasterErrorPhase::FLUSH);
            throw;
          }
        }();

        ++stats.flushes;
        stats.bytes += written.completed;

        if (written.error) {
          failStreams(RasterErrorPhase::FLUSH);
          throw Failure{*written.error};
        }

        if (written.status == TerminalStatus::STOPPED) {
          app.requestStop();
        }

        if (written.status == TerminalStatus::FAILED) {
          failStreams(RasterErrorPhase::FLUSH);
          throw Failure{TerminalError{TerminalErrorKind::SYSTEM}};
        }

        if (!writerPending()) {
          acknowledgeStreams();

          // Stream preparation already observes the deadline set at submission.
          // Completing its output must not charge the same interval a second time.
          if (!state.streamMode) {
            nextFrame = app.now() + frameInterval;
          }
        }
      });
    }
  }

  bool process() {
    if (state.stop.stop_requested()) {
      return false;
    }

    admitInput();

    if (!dispatch()) {
      return false;
    }

    renderReady();

    return true;
  }

  bool finishedWork() const {
    if (state.streamMode && !state.stop.stop_requested()) {
      if (preparation || streamDirty) {
        return false;
      }

      for (const auto &weak : state.streams) {
        if (auto view = weak.lock();
            view && !view->retired && (!view->consumer.snapshot().outcome || !view->notified)) {
          return false;
        }
      }
    }

    return state.stop.stop_requested() ||
           (finished && !pending && !batch && app.scheduler().metrics().control.pending == 0 &&
            !scene.hasPendingLayout() && !writerPending());
  }

  void waitAfterTransportEnd() {
    if (!state.streamMode || !finished) {
      return;
    }

    const bool outputPending = writerPending();

    if ((outputPending && !output.progressDeadline) ||
        (!outputPending && preparation && preparation->exited.load(std::memory_order_acquire))) {
      return;
    }

    auto timeout = state.options.inputSlice;
    const auto now = app.now();

    if (outputPending && output.progressDeadline) {
      const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(*output.progressDeadline - deadlineAt(now));

      timeout = std::min(timeout, std::max(remaining, std::chrono::milliseconds::zero()));
    }

    if (streamDirty && !preparation && nextFrame > now) {
      timeout =
        std::min(timeout, std::chrono::milliseconds(static_cast<std::chrono::milliseconds::rep>(nextFrame - now)));
    }

    // Only the synchronous host waits. Source close and worker exit signal this
    // existing scheduler condition even with saturated DATA/CONTROL queues.
    require(app.scheduler().waitFor(timeout));
  }
};

std::expected<void, TreeError> ApplicationScene::prepare(Application &, CellSize) {
  return {};
}

bool ApplicationScene::usesPreparedLayout() const noexcept {
  return false;
}

bool ApplicationScene::usesGeometrySnapshot() const noexcept {
  return false;
}

bool ApplicationScene::requiresHoverMotion() const noexcept {
  return false;
}

bool ApplicationScene::requiresPointerMotion() const noexcept {
  return false;
}

std::expected<void, TerminalError> ApplicationTerminal::protocol(const InputProtocolEvent &) {
  return {};
}

std::expected<bool, TerminalError> ApplicationTerminal::enableHoverMotion() {
  return true;
}

std::expected<bool, TerminalError> ApplicationReadyTerminal::enableHoverMotion() {
  return true;
}

std::optional<TerminalWrite> ApplicationTerminal::progressOutput(TerminalDeadline, std::stop_token) {
  return std::nullopt;
}

std::expected<void, TerminalError> ApplicationTerminal::pointerMetrics(bool) {
  return {};
}

bool ApplicationTerminal::terminalReports() const noexcept {
  return false;
}

std::expected<void, TerminalError> ApplicationReadyTerminal::protocol(const InputProtocolEvent &) {
  return {};
}

std::expected<void, TerminalError> ApplicationReadyTerminal::pointerMetrics(bool) {
  return {};
}

PointerCaptureCapabilities ApplicationTerminal::pointerCaptureCapabilities() const noexcept {
  return {};
}

PointerCaptureCapabilities ApplicationReadyTerminal::pointerCaptureCapabilities() const noexcept {
  return {};
}

std::expected<void, TreeError> ApplicationScene::prepareViews(Application &, const LayoutSnapshot &) {
  return {};
}

std::expected<void, TreeError> ApplicationScene::completedLayout(Application &) {
  return {};
}

std::expected<void, TreeError> ApplicationScene::afterDispatch(Application &) {
  return {};
}

bool ApplicationScene::requiresBackgroundExecutor() const noexcept {
  return false;
}

bool ApplicationScene::hasPendingLayout() const noexcept {
  return false;
}

std::expected<bool, TreeError> ApplicationScene::input(Application &, const InputEvent &) {
  return false;
}

void ApplicationScene::stop(Application &) {
}

Application::Application(std::unique_ptr<State> state) : state_(std::move(state)) {
}

Application::State::State(ApplicationOptions policy, SchedulerClock time)
    : options(std::move(policy)), clock(time), streams(0), preparingStreams(0), pendingStreams(0) {
  // Count constructors let Debug iterator-proxy allocation reach create()'s checked OOM boundary.
}

Application::State::~State() = default;

BackgroundExecutor *Application::background() noexcept {
  return state_->options.backgroundExecutor ? state_->options.backgroundExecutor : state_->ownedBackground.get();
}

std::expected<Node<CanvasView>, CanvasViewError> Application::canvasView(Node<Widget> parent, FrameConsumer &&consumer,
                                                                         CanvasViewOptions options) {
  if (state_->owner != std::this_thread::get_id()) {
    return std::unexpected(TreeError::WRONG_THREAD);
  }

  if (!state_->options.raster || state_->complete || (state_->ready && !background())) {
    return std::unexpected(RasterError{RasterErrorKind::UNSUPPORTED, RasterErrorPhase::ADMIT});
  }

  // This owning signal never retains Application, a widget, a callback or a UI scope.
  struct Wake final : detail::FrameStreamWake {
    Publisher<int> publisher;

    explicit Wake(Publisher<int> endpoint) : publisher(std::move(endpoint)) {
    }

    bool reservePublication() noexcept override {
      return true;
    }

    void notify() noexcept override {
      publisher.wake();
    }

    std::size_t metadataBytes() const noexcept override {
      return sizeof(Wake) + sizeof(detail::CanvasViewState) + sizeof(CanvasView);
    }
  };

  try {
    constexpr auto VIEW_BYTES = sizeof(Wake) + sizeof(detail::CanvasViewState) + sizeof(CanvasView);
    auto reservation = detail::FrameStreamAccess::reserveAttachment(
      consumer, state_->options.raster->writer.geometry.resource_domain, VIEW_BYTES);

    if (!reservation) {
      return std::unexpected(reservation.error());
    }

    if (state_->streams.empty()) {
      constexpr auto FIXED_BYTES =
        sizeof(StreamHostQuota) + sizeof(State::Run::Preparation) + sizeof(State::Run::PrepareJob);
      constexpr auto PER_VIEW_BYTES = sizeof(std::weak_ptr<detail::CanvasViewState>) + 2 * sizeof(StreamCapture);
      const auto &policy = *state_->options.raster;

      if (policy.max_stream_metadata_bytes < FIXED_BYTES ||
          policy.max_stream_views > (policy.max_stream_metadata_bytes - FIXED_BYTES) / PER_VIEW_BYTES) {
        return std::unexpected(RasterError{RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT});
      }

      auto quota = std::make_shared<const StreamHostQuota>(
        StreamHostQuota{FIXED_BYTES + policy.max_stream_views * PER_VIEW_BYTES});
      std::vector<std::weak_ptr<detail::CanvasViewState>> registry(policy.max_stream_views);
      std::vector<StreamCapture> preparing, pending;

      preparing.reserve(policy.max_stream_views);
      pending.reserve(policy.max_stream_views);

      auto scope = require(scheduler().makeScope());
      auto connection = require(scheduler().connect<int>(scope, [](auto) {
      }));

      state_->streamQuota = std::move(quota);
      state_->streams = std::move(registry);
      state_->preparingStreams = std::move(preparing);
      state_->pendingStreams = std::move(pending);
      state_->streamScope = std::move(scope);
      state_->streamWake = std::move(connection);
    }

    auto slot = std::ranges::find_if(state_->streams, [](const auto &weak) {
      auto view = weak.lock();

      return !view || view->retired;
    });

    if (slot == state_->streams.end()) {
      return std::unexpected(RasterError{RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT});
    }

    if (state_->streamIdentity == UINT64_MAX) {
      return std::unexpected(RasterError{RasterErrorKind::IDENTITY_EXHAUSTED, RasterErrorPhase::ADMIT});
    }

    auto view = std::make_shared<detail::CanvasViewState>();
    auto wake = std::make_shared<Wake>(state_->streamWake.publisher);

    view->metadataPin = reservation->metadataPin();
    view->options = std::move(options);
    view->identity = ++state_->streamIdentity;

    auto node = tree().emplace<CanvasView>(parent, view);

    if (!node) {
      return std::unexpected(node.error());
    }

    view->node = *node;

    auto attached = detail::FrameStreamAccess::attach(consumer, std::move(*reservation), std::move(wake));

    if (!attached) {
      (void)tree().remove(*node);

      return std::unexpected(attached.error());
    }

    view->consumer = std::move(consumer);
    *slot = view;
    state_->streamMode = true;

    return *node;
  } catch (const Failure &failure) {
    if (const auto *schedulerError = std::get_if<SchedulerError>(&failure.cause)) {
      return std::unexpected(*schedulerError);
    }

    return std::unexpected(TreeError::CALLBACK_FAILED);
  } catch (const std::bad_alloc &) {
    return std::unexpected(RasterError{RasterErrorKind::ALLOCATION_FAILURE, RasterErrorPhase::ADMIT});
  }
}

void Application::prepareBackground(const ApplicationScene &scene, bool hosted) {
  if ((!scene.requiresBackgroundExecutor() && !state_->streamMode) || background()) {
    return;
  }

  if (hosted) {
    throw Failure{ApplicationFailure::BACKGROUND_FAILED, BackgroundError::UNAVAILABLE};
  }

  state_->backgroundScope = require(scheduler().makeScope());
  state_->backgroundWake = require(scheduler().connect<int>(state_->backgroundScope, [](auto) {
  }));
  state_->ownedBackground =
    require(BackgroundPool::create(state_->options.background, state_->backgroundWake.publisher));
}

void Application::finishBackground() noexcept {
  if (state_->ownedBackground) {
    // This is the synchronous run's final boundary, after finishSession has
    // attempted terminal restoration. No UI acknowledgement is needed to join.
    state_->ownedBackground->join();
    state_->ownedBackground.reset();
  }

  state_->backgroundWake = {};
  state_->backgroundScope = {};
}

Application::~Application() {
  if (state_->scene && !state_->complete) {
    state_->operating = true;
    finishSession();
  }
}

Scheduler &Application::scheduler() noexcept {
  return *state_->scheduler;
}

WidgetTree &Application::tree() noexcept {
  return *state_->tree;
}

EventRouter &Application::router() noexcept {
  return *state_->router;
}

Node<Widget> Application::root() const noexcept {
  return state_->root;
}

WidthPolicy Application::widthPolicy() const noexcept {
  return state_->options.widthPolicy;
}

std::optional<RasterPaintGeometry> Application::rasterGeometry() const noexcept {
  return state_->options.raster ? std::optional(state_->options.raster->writer.geometry) : std::nullopt;
}

SchedulerTime Application::now() const noexcept {
  if (state_->clock.read) {
    return state_->clock.read(state_->clock.context);
  }

  return static_cast<SchedulerTime>(
    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

void Application::requestStop() noexcept {
  state_->stop.request_stop();
  state_->scheduler->requestStop();
}

std::expected<std::unique_ptr<Application>, ApplicationError> Application::create(ApplicationOptions options,
                                                                                  SchedulerClock clock) {
  if (!options.framesPerSecond || options.framesPerSecond > 1000 || !options.inputBudget ||
      !options.maxPreparationPasses || options.inputSlice.count() <= 0 || options.outputSlice.count() <= 0 ||
      (options.nativeScreen != NativeScreenMode::MAIN_SCREEN &&
       options.nativeScreen != NativeScreenMode::ALTERNATE_SCREEN)) {
    return std::unexpected(ApplicationError{ApplicationPhase::CREATE, ApplicationFailure::INVALID_OPTIONS, {}});
  }

  try {
    if (options.raster) {
      auto &raster = *options.raster;

      if (!raster.writer.preparation.valid()) {
        raster.writer.preparation = require(RasterPreparationDomain::create());
      }

      require(validateSceneWriterOptions(raster.writer));

      if (!raster.max_stream_views || !raster.max_stream_metadata_bytes || !raster.renderer ||
          raster.renderer->profile() != raster.writer.profile ||
          raster.writer.output_capacity_bytes != options.terminal.max_output_bytes) {
        throw Failure{ApplicationFailure::INVALID_OPTIONS};
      }
    }

    auto state = std::make_unique<State>(std::move(options), clock);

    state->scheduler = require(Scheduler::create(state->options.scheduler, clock));
    state->tree = require(WidgetTree::create(*state->scheduler));
    state->root = require(state->tree->root());
    state->router = require(EventRouter::create(*state->tree));
    require(InputDecoder::create(state->options.input));

    return std::unique_ptr<Application>(new Application(std::move(state)));
  } catch (const Failure &error) {
    return std::unexpected(ApplicationError{ApplicationPhase::CREATE, error.cause, {}});
  } catch (const std::bad_alloc &) {
    return std::unexpected(ApplicationError{ApplicationPhase::CREATE, ApplicationFailure::NO_MEMORY, {}});
  }
}

std::expected<ApplicationStats, ApplicationError> Application::run(ApplicationScene &scene, std::stop_token stop) {
  if (state_->owner != std::this_thread::get_id()) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, TreeError::WRONG_THREAD, {}});
  }

  if (state_->clock.read) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, ApplicationFailure::INVALID_OPTIONS, {}});
  }

  if (state_->ran) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, ApplicationFailure::ALREADY_RUN, {}});
  }

  try {
    prepareBackground(scene, false);
#ifdef _WIN32
    NativeTerminalHandles handles{reinterpret_cast<std::intptr_t>(GetStdHandle(STD_INPUT_HANDLE)),
                                  reinterpret_cast<std::intptr_t>(GetStdHandle(STD_OUTPUT_HANDLE))};
#else
    NativeTerminalHandles handles{0, 1};
#endif
    const auto buttonMotion = scene.requiresPointerMotion();
    auto pointer = state_->options.nativePointer;
    constexpr std::size_t MAX_NATIVE_SIZE_REPORT_BYTES = 49;
    constexpr std::size_t NATIVE_SIZE_PARAMETERS = 5;
    constexpr std::size_t NATIVE_REPORT_DIGITS = 10;
    const auto &input = state_->options.input;

    // AUTO must not enter a wire mode whose bounded reports/barrier this decoder
    // cannot admit. Preserve the user's limits and ordinary cell startup.
    if (!input.sgr_mouse || !input.bracketed_paste || input.max_sequence_bytes < MAX_NATIVE_SIZE_REPORT_BYTES ||
        input.max_parameters < NATIVE_SIZE_PARAMETERS || input.max_digits < NATIVE_REPORT_DIGITS) {
      pointer.policy = NativePointerPolicy::OFF;
    }

    auto opened = openNativeApplicationTerminal(handles, state_->options.terminal, state_->options.outputSlice,
                                                state_->options.nativeMouseReporting, state_->options.nativeScreen,
                                                buttonMotion, pointer, scene.requiresHoverMotion());

    if (!opened) {
      state_->ran = true;
      finishBackground();

      return std::unexpected(ApplicationError{ApplicationPhase::OPEN, opened.error(), {}});
    }

    return run(scene, **opened, stop);
  } catch (...) {
    state_->ran = true;
    captureFailure(ApplicationPhase::OPEN, state_->error);
    finishBackground();

    return std::unexpected(*state_->error);
  }
}

std::expected<void, ApplicationError> Application::start(ApplicationScene &scene, ApplicationReadyTerminal &terminal,
                                                         std::stop_token externalStop) {
  if (state_->owner != std::this_thread::get_id()) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, TreeError::WRONG_THREAD, {}});
  }

  if (state_->operating) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, ApplicationFailure::REENTRANT_OPERATION, {}});
  }

  if (state_->ran) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, ApplicationFailure::ALREADY_RUN, {}});
  }

  state_->ran = state_->operating = true;
  state_->scene = &scene;
  state_->ready = &terminal;

  try {
    prepareBackground(scene, true);
    // The ready host never waits: sampling its retained token avoids destroying
    // a stop_callback that could join a concurrently executing external callback.
    state_->readyStop = externalStop;

    const auto capabilities = terminal.pointerCaptureCapabilities();

    require(router().setPointerCaptureCapabilities(capabilities));
    state_->pointerRouting = capabilities.motion && capabilities.release;

    if (state_->readyStop.stop_requested()) {
      requestStop();
    }

    if (!state_->stop.stop_requested()) {
      state_->run = std::make_unique<State::Run>(*this, *state_);
    } else {
      finishSession();
    }
  } catch (...) {
    captureFailure(state_->phase, state_->error);
    finishSession();
  }

  state_->operating = false;

  if (state_->error) {
    return std::unexpected(*state_->error);
  }

  return {};
}

std::expected<ApplicationStep, ApplicationError> Application::step() {
  if (state_->owner != std::this_thread::get_id()) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, TreeError::WRONG_THREAD, {}});
  }

  if (state_->operating) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, ApplicationFailure::REENTRANT_OPERATION, {}});
  }

  if (!state_->ran || (!state_->ready && !state_->complete)) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, ApplicationFailure::NOT_STARTED, {}});
  }

  state_->operating = true;

  if (state_->readyStop.stop_requested()) {
    requestStop();
  }

  if (!state_->complete && state_->stop.stop_requested()) {
    finishSession();
  }

  if (!state_->complete) {
    try {
      ++state_->stats.iterations;
      state_->phase = ApplicationPhase::INPUT;
      state_->run->readInput();

      if (state_->run->process()) {
        state_->run->flushOutput();
      }

      if (state_->run->finishedWork()) {
        finishSession();
      }
    } catch (...) {
      captureFailure(state_->phase, state_->error);
      finishSession();
    }
  }

  state_->operating = false;

  if (state_->error) {
    return std::unexpected(*state_->error);
  }

  return ApplicationStep{state_->complete, state_->stats};
}

ApplicationStats Application::stats() const noexcept {
  return state_->stats;
}

void Application::finishSession() noexcept {
  if (state_->complete) {
    return;
  }

  if (state_->ownedBackground) {
    state_->ownedBackground->requestStop();
  }

  for (auto &weak : state_->streams) {
    if (auto view = weak.lock()) {
      view->retire();
    }
  }

  // Disconnect callbacks that capture Run before stopping producers or the scene.
  // All progress and errors remain in State after the engine storage is released.
  state_->run.reset();
  state_->complete = true;
  state_->phase = ApplicationPhase::STOP;

  try {
    require(router().cancelPointerCapture(false));
    require(router().setPointerCaptureCapabilities({}));
  } catch (...) {
    captureFailure(state_->phase, state_->error);
  }

  try {
    state_->measure(state_->phase, [&] {
      requestStop();
      require(scheduler().stop());
      state_->scene->stop(*this);
    });
  } catch (...) {
    captureFailure(state_->phase, state_->error);
  }

  state_->phase = ApplicationPhase::CLOSE;
  std::optional<TerminalError> restoration;

  try {
    state_->measure(state_->phase, [&] {
      auto closed = state_->ready ? state_->ready->close() : state_->legacy->close();

      if (!closed) {
        restoration = closed.error();
      }
    });
  } catch (...) {
    captureFailure(state_->phase, state_->error);
  }

  if (restoration) {
    if (!state_->error) {
      state_->error.emplace(ApplicationError{state_->phase, *restoration, {}});
    }

    state_->error->restoration = restoration;
  }

  state_->cancellation.reset();
  state_->readyStop = {};
  state_->scene = nullptr;
  state_->legacy = nullptr;
  state_->ready = nullptr;
}

std::expected<ApplicationStats, ApplicationError>
Application::run(ApplicationScene &scene, ApplicationTerminal &terminal, std::stop_token externalStop) {
  if (state_->owner != std::this_thread::get_id()) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, TreeError::WRONG_THREAD, {}});
  }

  if (state_->ran) {
    return std::unexpected(ApplicationError{ApplicationPhase::OPEN, ApplicationFailure::ALREADY_RUN, {}});
  }

  state_->ran = state_->operating = true;
  state_->scene = &scene;
  state_->legacy = &terminal;

  try {
    prepareBackground(scene, false);
    const auto capabilities = terminal.pointerCaptureCapabilities();

    require(router().setPointerCaptureCapabilities(capabilities));
    state_->pointerRouting = capabilities.motion && capabilities.release;
    state_->cancellation = std::make_unique<std::stop_callback<State::Cancel>>(externalStop, State::Cancel{this});

    if (!state_->stop.stop_requested()) {
      state_->run = std::make_unique<State::Run>(*this, *state_);

      while (!state_->stop.stop_requested()) {
        ++state_->stats.iterations;
        state_->phase = ApplicationPhase::INPUT;
        // Deadline reads and flushes belong to this synchronous host, outside
        // the shared bounded processing engine and the public ready-only step.
        state_->run->readInput();

        if (state_->run->process()) {
          state_->run->flushOutput();
        }

        if (state_->run->finishedWork()) {
          break;
        }

        state_->run->waitAfterTransportEnd();
      }
    }
  } catch (...) {
    captureFailure(state_->phase, state_->error);
  }

  finishSession();
  finishBackground();
  state_->operating = false;

  if (state_->error) {
    return std::unexpected(*state_->error);
  }

  return state_->stats;
}
} // namespace portals
