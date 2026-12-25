// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/detail/budgeted_array.hpp>
#include <portals/scene_writer.hpp>
#include <portals/source_budget.hpp>

#include "../render/diff_internal.hpp"
#include "output_progress.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <limits>
#include <mutex>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace portals {
namespace {
constexpr std::string_view BEGIN_SYNCHRONIZED_UPDATE = "\x1b[?2026h";
constexpr std::string_view END_SYNCHRONIZED_UPDATE = "\x1b[?2026l";
} // namespace

namespace detail {
struct RasterPreparationDomainState {
  // The root quota is released after all domain fields and downstream allocations.
  SourceCredit credit;
  RasterPreparationLimits limits;
  std::mutex mutex;
  std::size_t encoded{};
  std::size_t scratch{};
  std::size_t allocations{};
  std::size_t metadata{sizeof(RasterPreparationDomainState)};
};

struct RasterPreparationState {
  std::shared_ptr<RasterPreparationDomainState> domain;
  std::stop_token stop;
  std::atomic<std::size_t> work{};
  std::size_t metadata{};

  ~RasterPreparationState() {
    if (domain) {
      const std::lock_guard lock(domain->mutex);

      domain->metadata -= metadata;
    }
  }
};

struct RasterPreparationStorage {
  std::shared_ptr<RasterPreparationState> budget;
  std::unique_ptr<std::uint8_t[]> bytes;
  std::size_t size{};
  bool encoded{};
  bool charged{};

  ~RasterPreparationStorage() {
    bytes.reset();

    if (charged) {
      const auto &domain = budget->domain;
      const std::lock_guard lock(domain->mutex);
      auto &used = encoded ? domain->encoded : domain->scratch;

      used -= size;
      --domain->allocations;
      domain->metadata -= sizeof(RasterPreparationStorage);
    }
  }
};

struct PreparedSceneOutputState {
  explicit PreparedSceneOutputState(PreparedScene &&value) noexcept : scene(std::move(value)) {
  }

  // Providers outlive every preparation/payload/resource lease they produced.
  std::shared_ptr<RasterRenderer> renderer;
  std::shared_ptr<RasterPreparationState> preparation;
  PreparedScene scene;
  BudgetedArray<RasterPayload> payloads;
  RasterWriterProfile profile;
};

struct SceneFrameWriterState {
  SceneFrameWriterState(FrameOutput &value, SceneFrameWriterOptions configuration,
                        std::shared_ptr<Diagnostics> recorder)
      : output(value), options(configuration), diagnostics(std::move(recorder)) {
  }

  const CellBuffer *committedCells() const noexcept {
    return committed_scene ? &committed_scene->scene().cells() : committed_cells ? &*committed_cells : nullptr;
  }

  void trace(DiagnosticEvent event, DiagnosticReason reason) noexcept {
    if (diagnostics && diagnostics->enabled()) {
      diagnostics->record({.context = diagnostic, .event = event, .reason = reason});
    }
  }

  void poison() noexcept {
    poisoned = true;
    committed_scene.reset();
    committed_cells.reset();
    pending_scene.reset();
    pending_cells.reset();
    bytes.clear();
    remaining = 0;
    trace(DiagnosticEvent::OUTPUT, DiagnosticReason::OUTPUT_FAILED);
  }

  bool pending() const noexcept {
    return pending_scene.has_value() || pending_cells.has_value();
  }

  FrameOutput &output;
  SceneFrameWriterOptions options;
  std::shared_ptr<Diagnostics> diagnostics;
  DiagnosticContext diagnostic{};
  std::optional<PreparedSceneOutput> committed_scene;
  std::optional<CellBuffer> committed_cells;
  std::optional<PreparedSceneOutput> pending_scene;
  std::optional<CellBuffer> pending_cells;
  std::string bytes;
  std::size_t remaining{};
  bool submitted{};
  bool poisoned{};
};
} // namespace detail

namespace {
constexpr std::size_t STOP_WORK_CHUNK = 4096;

SceneWriterError error(SceneWriterErrorKind kind, RasterResourceId id = {}) noexcept {
  return {kind, id};
}

bool validProfile(RasterWriterProfile profile) noexcept {
  return profile.identity != 0 && profile.capability_revision != 0 && profile.cell_write_erases_graphics &&
         profile.transparent_subcell_padding && profile.screen_clear_erases_graphics;
}

bool sameGeometry(RasterPaintGeometry left, RasterPaintGeometry right) noexcept {
  return left.units_per_cell.width == right.units_per_cell.width &&
         left.units_per_cell.height == right.units_per_cell.height && left.revision == right.revision &&
         left.provenance == right.provenance && left.resource_domain == right.resource_domain;
}

bool sameRasterLayout(const RasterCommand &left, const RasterCommand &right) noexcept {
  return left.source == right.source && left.destination == right.destination && left.clip == right.clip &&
         left.cell_clip == right.cell_clip && sameGeometry(left.geometry, right.geometry) &&
         left.transparent_color == right.transparent_color;
}

class TransactionWork {
public:
  explicit TransactionWork(std::size_t limit) noexcept : remaining_(limit) {
  }

  void spend(std::size_t amount) {
    if (amount > remaining_) {
      throw error(SceneWriterErrorKind::WORK_LIMIT);
    }

    remaining_ -= amount;
  }

  std::size_t &remaining() noexcept {
    return remaining_;
  }

private:
  std::size_t remaining_;
};

bool equalCellRow(const CellBuffer &left, const CellBuffer &right, std::int32_t y, TransactionWork &work) {
  for (std::int32_t x = 0; x < right.size().width; ++x) {
    const auto a = *left.at({x, y});
    const auto b = *right.at({x, y});

    work.spend(a.glyph.size());
    work.spend(b.glyph.size());

    if (a.glyph != b.glyph || a.style != b.style || a.cell.columns != b.cell.columns ||
        (a.cell.kind == CellKind::CONTINUATION) != (b.cell.kind == CellKind::CONTINUATION)) {
      return false;
    }
  }

  return true;
}

void markRasterRows(std::span<std::uint8_t> rows, const RasterCommand &raster) noexcept {
  const auto cell_height = raster.geometry.units_per_cell.height;
  const auto begin = raster.clip.y / cell_height;
  const auto last = (static_cast<std::int64_t>(raster.clip.y) + raster.clip.height - 1) / cell_height;

  for (auto y = std::max<std::int64_t>(begin, 0); y <= last && y < static_cast<std::int64_t>(rows.size()); ++y) {
    rows[static_cast<std::size_t>(y)] = 1;
  }
}

bool touchesRows(std::span<const std::uint8_t> rows, const RasterCommand &raster) noexcept {
  const auto height = raster.geometry.units_per_cell.height;
  const auto begin = raster.clip.y / height;
  const auto last = (static_cast<std::int64_t>(raster.clip.y) + raster.clip.height - 1) / height;

  for (auto y = std::max<std::int64_t>(begin, 0); y <= last && y < static_cast<std::int64_t>(rows.size()); ++y) {
    if (rows[static_cast<std::size_t>(y)] != 0) {
      return true;
    }
  }

  return false;
}

std::span<const RasterCommand> rasters(const std::optional<PreparedSceneOutput> &scene) noexcept {
  return scene ? scene->scene().rasters() : std::span<const RasterCommand>{};
}

class TransactionBytes {
public:
  TransactionBytes(std::size_t cap, TransactionWork &work, std::size_t initial, std::span<char> output = {}) noexcept
      : cap_(cap), work_(work), size_(initial), output_(output) {
  }

  void append(std::string_view value) {
    if (value.size() > cap_ - size_) {
      throw error(SceneWriterErrorKind::OUTPUT_LIMIT);
    }

    work_.spend(value.size());

    if (!output_.empty()) {
      std::ranges::copy(value, output_.begin() + static_cast<std::ptrdiff_t>(size_));
    }

    size_ += value.size();
  }

  void number(std::uint64_t value) {
    char bytes[std::numeric_limits<std::uint64_t>::digits10 + 1];
    const auto result = std::to_chars(std::begin(bytes), std::end(bytes), value);

    append({bytes, static_cast<std::size_t>(result.ptr - bytes)});
  }

  std::size_t size() const noexcept {
    return size_;
  }

private:
  std::size_t cap_;
  TransactionWork &work_;
  std::size_t size_;
  std::span<char> output_;
};

SceneWriterError diffFailure(detail::SceneDiffError failure) noexcept {
  const auto kind = failure == detail::SceneDiffError::WORK_LIMIT     ? SceneWriterErrorKind::WORK_LIMIT
                    : failure == detail::SceneDiffError::OUTPUT_LIMIT ? SceneWriterErrorKind::OUTPUT_LIMIT
                                                                      : SceneWriterErrorKind::ALLOCATION_FAILURE;

  return error(kind);
}

void appendGraphics(TransactionBytes &out, TransactionWork &work, std::span<const std::uint8_t> rows,
                    const detail::PreparedSceneOutputState *next, bool repaint_rasters) {
  if (!next) {
    return;
  }

  const auto new_rasters = next->scene.rasters();
  bool graphics_started = false;

  for (std::size_t i = 0; i < new_rasters.size(); ++i) {
    work.spend(rows.size());

    if (!repaint_rasters && !touchesRows(rows, new_rasters[i])) {
      continue;
    }

    const auto &raster = new_rasters[i];

    if (!graphics_started) {
      out.append("\x1b[0m\x1b[?6l\x1b[r\x1b[4l\x1b[?7l");
      graphics_started = true;
    }

    out.append("\x1b[");
    out.number(next->profile.screen_origin
                 ? 1
                 : static_cast<std::uint64_t>(raster.clip.y / raster.geometry.units_per_cell.height) + 1);
    out.append(";");
    out.number(next->profile.screen_origin
                 ? 1
                 : static_cast<std::uint64_t>(raster.clip.x / raster.geometry.units_per_cell.width) + 1);
    out.append("H");

    const auto payload = next->payloads[i].bytes();

    out.append({reinterpret_cast<const char *>(payload.data()), payload.size()});
  }

  if (graphics_started) {
    out.append("\x1b[0m\x1b[1;1H\x1b[?7h");
  }
}

// Damage is conservative at complete row granularity. This restores whole glyphs
// and every neighboring raster touched by a cell erase, including another Canvas.
// Protocol preparation remains baseline-independent: only this late step uses the
// actual committed generation, after any preceding immutable suffix has finished.
std::expected<std::string, SceneWriterError> transaction(detail::SceneFrameWriterState &state, const CellBuffer &cells,
                                                         const detail::PreparedSceneOutputState *next) {
  try {
    TransactionWork work(state.options.max_transaction_work);
    const auto *previous = state.committedCells();
    const auto old_rasters = rasters(state.committed_scene);
    const auto new_rasters = next ? next->scene.rasters() : std::span<const RasterCommand>{};
    const bool full = !previous || previous->size() != cells.size() || previous->policy() != cells.policy();
    const auto height = static_cast<std::size_t>(cells.size().height);

    work.spend(height);

    std::vector<std::uint8_t> rows(height, full ? 1 : 0);

    if (!full) {
      for (std::int32_t y = 0; y < cells.size().height; ++y) {
        const auto width = static_cast<std::size_t>(cells.size().width);

        work.spend(width);
        rows[static_cast<std::size_t>(y)] = equalCellRow(*previous, cells, y, work) ? 0 : 1;
      }
    }

    bool same_layout = old_rasters.size() == new_rasters.size();
    bool same_rasters = same_layout;

    for (std::size_t i = 0; same_layout && i < old_rasters.size(); ++i) {
      work.spend(1);
      same_layout = sameRasterLayout(old_rasters[i], new_rasters[i]);
      same_rasters = same_rasters && same_layout && old_rasters[i].image.id() == new_rasters[i].image.id();
    }

    const bool opaque_updates = !full && next && next->profile.opaque_raster_updates && same_layout;
    const bool repaint_rasters = opaque_updates && !same_rasters;

    if (!same_rasters && !opaque_updates) {
      for (const auto &raster : old_rasters) {
        work.spend(rows.size());
        markRasterRows(rows, raster);
      }

      for (const auto &raster : new_rasters) {
        work.spend(rows.size());
        markRasterRows(rows, raster);
      }
    }

    const auto cap = state.options.limits.max_output_bytes;
    const auto measured =
      detail::measureSceneDiff(previous, cells, rows, cap, state.options.limits.colorMode, &work.remaining());

    if (!measured) {
      return std::unexpected(diffFailure(measured.error()));
    }

    TransactionBytes measure(cap, work, *measured);

    appendGraphics(measure, work, rows, next, repaint_rasters);

    if (measure.size() == 0) {
      return std::string("");
    }

    // The complete envelope belongs to the same immutable output transaction.
    // It is admitted and charged before any bytes can reach the transport.
    const auto prefix_size = state.options.synchronized_updates ? BEGIN_SYNCHRONIZED_UPDATE.size() : 0;

    if (state.options.synchronized_updates) {
      measure.append(BEGIN_SYNCHRONIZED_UPDATE);
      measure.append(END_SYNCHRONIZED_UPDATE);
    }

    // Measure the complete cell+graphics transaction before allocating it. There
    // is no cell-prefix string or incremental append growth. Initialization and
    // both encoder passes/copies have distinct work reservations before action.
    work.spend(measure.size());

    std::string output(measure.size(), '\0');

    // std::string may provide more capacity than requested. Reject before writer
    // admission rather than retaining a batch outside its configured byte cap.
    // This bounds retained storage, not transient allocator overhead/rounding.
    if (output.capacity() > cap) {
      return std::unexpected(error(SceneWriterErrorKind::OUTPUT_LIMIT));
    }

    TransactionBytes prefix(cap, work, 0, std::span<char>(output.data(), output.size()));

    if (state.options.synchronized_updates) {
      prefix.append(BEGIN_SYNCHRONIZED_UPDATE);
    }

    const auto written = detail::encodeSceneDiffTo(std::span<char>(output.data() + prefix_size, *measured), previous,
                                                   cells, rows, state.options.limits.colorMode, &work.remaining());

    if (!written) {
      return std::unexpected(diffFailure(written.error()));
    }

    if (*written != *measured) {
      return std::unexpected(error(SceneWriterErrorKind::PREPARATION_FAILED));
    }

    TransactionBytes emitted(cap, work, prefix_size + *written, std::span<char>(output.data(), output.size()));

    appendGraphics(emitted, work, rows, next, repaint_rasters);

    if (state.options.synchronized_updates) {
      emitted.append(END_SYNCHRONIZED_UPDATE);
    }

    if (emitted.size() != measure.size()) {
      return std::unexpected(error(SceneWriterErrorKind::PREPARATION_FAILED));
    }

    return output;
  } catch (SceneWriterError failure) {
    return std::unexpected(failure);
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(SceneWriterErrorKind::ALLOCATION_FAILURE));
  } catch (const std::length_error &) {
    return std::unexpected(error(SceneWriterErrorKind::ALLOCATION_FAILURE));
  }
}

std::expected<void, SceneWriterError> admit(detail::SceneFrameWriterState &state, const CellBuffer &cells) noexcept {
  if (state.poisoned) {
    return std::unexpected(error(SceneWriterErrorKind::POISONED));
  }

  if (state.pending()) {
    return std::unexpected(error(SceneWriterErrorKind::PENDING));
  }

  if (const auto valid = validateSceneWriterOptions(state.options); !valid) {
    return valid;
  }

  if (cells.memory().total_bytes > state.options.limits.max_frame_storage_bytes) {
    return std::unexpected(error(SceneWriterErrorKind::FRAME_LIMIT));
  }

  return {};
}
} // namespace

RasterPreparationDomain::RasterPreparationDomain(std::shared_ptr<detail::RasterPreparationDomainState> state) noexcept
    : state_(std::move(state)) {
}

std::expected<RasterPreparationDomain, SceneWriterError>
RasterPreparationDomain::create(RasterPreparationLimits limits) {
  if (limits.max_metadata_bytes < sizeof(detail::RasterPreparationDomainState)) {
    return std::unexpected(error(SceneWriterErrorKind::RESOURCE_LIMIT));
  }

  try {
    SourceCredit credit;

    if (limits.budget) {
      constexpr auto MAX = std::numeric_limits<std::size_t>::max();

      if (limits.max_encoded_bytes > MAX - limits.max_scratch_bytes ||
          limits.max_metadata_bytes > MAX - limits.max_encoded_bytes - limits.max_scratch_bytes) {
        return std::unexpected(error(SceneWriterErrorKind::RESOURCE_LIMIT));
      }

      const auto bytes = limits.max_encoded_bytes + limits.max_scratch_bytes + limits.max_metadata_bytes;
      auto reserved = limits.budget->reserve({bytes, 0, 0, 0});

      if (!reserved) {
        return std::unexpected(error(reserved.error() == SourceError::NO_MEMORY
                                       ? SceneWriterErrorKind::ALLOCATION_FAILURE
                                       : SceneWriterErrorKind::RESOURCE_LIMIT));
      }

      credit = std::move(*reserved);
    }

    auto state = std::make_shared<detail::RasterPreparationDomainState>();

    state->credit = std::move(credit);
    state->limits = std::move(limits);

    return RasterPreparationDomain(std::move(state));
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(SceneWriterErrorKind::ALLOCATION_FAILURE));
  }
}

bool RasterPreparationDomain::valid() const noexcept {
  return static_cast<bool>(state_);
}

RasterPreparationLimits RasterPreparationDomain::limits() const noexcept {
  return state_ ? state_->limits : RasterPreparationLimits{0, 0, 0, 0, 0};
}

RasterPreparationUsage RasterPreparationDomain::usage() const noexcept {
  if (!state_) {
    return {};
  }

  const std::lock_guard lock(state_->mutex);

  return {state_->encoded, state_->scratch, state_->metadata, state_->allocations};
}

std::shared_ptr<SourceBudget> RasterPreparationDomain::budget() const noexcept {
  return state_ ? state_->limits.budget : nullptr;
}

RasterPreparationBuffer::RasterPreparationBuffer(std::unique_ptr<detail::RasterPreparationStorage> storage) noexcept
    : storage_(std::move(storage)) {
}

RasterPreparationBuffer::~RasterPreparationBuffer() = default;
RasterPreparationBuffer::RasterPreparationBuffer(RasterPreparationBuffer &&other) noexcept = default;
RasterPreparationBuffer &RasterPreparationBuffer::operator=(RasterPreparationBuffer &&other) noexcept = default;

std::span<std::uint8_t> RasterPreparationBuffer::bytes() noexcept {
  return storage_ ? std::span<std::uint8_t>{storage_->bytes.get(), storage_->size} : std::span<std::uint8_t>{};
}

std::expected<RasterPayload, SceneWriterError> RasterPreparationBuffer::seal() && {
  if (!storage_ || !storage_->encoded) {
    return std::unexpected(error(SceneWriterErrorKind::INVALID_ARGUMENT));
  }

  try {
    std::shared_ptr<const detail::RasterPreparationStorage> shared(std::move(storage_));

    return RasterPayload(std::move(shared));
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(SceneWriterErrorKind::ALLOCATION_FAILURE));
  }
}

RasterPayload::RasterPayload(std::shared_ptr<const detail::RasterPreparationStorage> storage) noexcept
    : storage_(std::move(storage)) {
}

std::span<const std::uint8_t> RasterPayload::bytes() const noexcept {
  return storage_ ? std::span<const std::uint8_t>{storage_->bytes.get(), storage_->size}
                  : std::span<const std::uint8_t>{};
}

bool RasterPayload::valid() const noexcept {
  return static_cast<bool>(storage_);
}

RasterPreparation::RasterPreparation(RasterPreparationLimits limits, std::stop_token stop)
    : RasterPreparation(
        [&] {
          auto domain = RasterPreparationDomain::create(limits);

          if (!domain) {
            throw domain.error();
          }

          return std::move(*domain);
        }(),
        stop) {
}

RasterPreparation::RasterPreparation(RasterPreparationDomain domain, std::stop_token stop)
    : state_([&] {
        if (!domain.valid()) {
          throw error(SceneWriterErrorKind::INVALID_ARGUMENT);
        }

        {
          const std::lock_guard lock(domain.state_->mutex);

          if (sizeof(detail::RasterPreparationState) >
              domain.state_->limits.max_metadata_bytes - domain.state_->metadata) {
            throw error(SceneWriterErrorKind::RESOURCE_LIMIT);
          }

          domain.state_->metadata += sizeof(detail::RasterPreparationState);
        }

        try {
          auto state = std::make_shared<detail::RasterPreparationState>();

          state->domain = domain.state_;
          state->metadata = sizeof(detail::RasterPreparationState);
          state->stop = stop;

          return state;
        } catch (...) {
          const std::lock_guard lock(domain.state_->mutex);

          domain.state_->metadata -= sizeof(detail::RasterPreparationState);
          throw;
        }
      }()) {
}

std::expected<void, SceneWriterError> RasterPreparation::spend(std::size_t units) noexcept {
  if (state_->stop.stop_requested()) {
    return std::unexpected(error(SceneWriterErrorKind::CANCELLED));
  }

  auto used = state_->work.load(std::memory_order_relaxed);
  const auto limit = state_->domain->limits.max_work;

  // Work admission publishes no image/storage state. The checked CAS preserves
  // the exact shared cap without a mutex on every encoder node and token.
  while (true) {
    if (units > limit - used) {
      return std::unexpected(error(SceneWriterErrorKind::WORK_LIMIT));
    }

    if (units == 0 || state_->work.compare_exchange_weak(used, used + units, std::memory_order_relaxed)) {
      break;
    }

    if (state_->stop.stop_requested()) {
      return std::unexpected(error(SceneWriterErrorKind::CANCELLED));
    }
  }

  return {};
}

void RasterPreparation::refundWork(std::size_t units) noexcept {
  if (units != 0) {
    state_->work.fetch_sub(units, std::memory_order_relaxed);
  }
}

std::expected<RasterPreparationBuffer, SceneWriterError> RasterPreparation::allocate(std::size_t bytes, bool encoded,
                                                                                     std::stop_token stop) {
  if (bytes == 0) {
    return std::unexpected(error(SceneWriterErrorKind::INVALID_ARGUMENT));
  }

  if (state_->stop.stop_requested() || stop.stop_requested()) {
    return std::unexpected(error(SceneWriterErrorKind::CANCELLED));
  }

  // Reserve before any storage/record allocation. Until ownership transfers to
  // Storage, a stack guard rolls back every reservation on allocation failure.
  struct Reservation {
    detail::RasterPreparationDomainState &budget;
    std::size_t bytes;
    bool encoded;
    bool active{};

    ~Reservation() {
      if (active) {
        const std::lock_guard lock(budget.mutex);
        auto &used = encoded ? budget.encoded : budget.scratch;

        used -= bytes;
        --budget.allocations;
        budget.metadata -= sizeof(detail::RasterPreparationStorage);
      }
    }
  } reservation{*state_->domain, bytes, encoded};

  {
    const std::lock_guard lock(state_->domain->mutex);
    const auto cap = encoded ? state_->domain->limits.max_encoded_bytes : state_->domain->limits.max_scratch_bytes;
    auto &used = encoded ? state_->domain->encoded : state_->domain->scratch;

    if (bytes > cap - used || state_->domain->allocations >= state_->domain->limits.max_allocations ||
        sizeof(detail::RasterPreparationStorage) >
          state_->domain->limits.max_metadata_bytes - state_->domain->metadata) {
      return std::unexpected(error(SceneWriterErrorKind::RESOURCE_LIMIT));
    }

    used += bytes;
    ++state_->domain->allocations;
    state_->domain->metadata += sizeof(detail::RasterPreparationStorage);
    reservation.active = true;
  }

  const auto initialize = spend(bytes);

  if (!initialize) {
    return std::unexpected(initialize.error());
  }

  try {
    auto storage = std::make_unique<detail::RasterPreparationStorage>();

    storage->budget = state_;
    storage->size = bytes;
    storage->encoded = encoded;
    storage->charged = true;
    reservation.active = false;
    storage->bytes = std::make_unique_for_overwrite<std::uint8_t[]>(bytes);

    for (std::size_t offset = 0; offset < bytes;) {
      const auto chunk = std::min(STOP_WORK_CHUNK, bytes - offset);

      if (stop.stop_requested()) {
        return std::unexpected(error(SceneWriterErrorKind::CANCELLED));
      }

      const auto active = spend(0);

      if (!active) {
        return std::unexpected(active.error());
      }

      std::fill_n(storage->bytes.get() + offset, chunk, std::uint8_t{});
      offset += chunk;
    }

    if (stop.stop_requested() || state_->stop.stop_requested()) {
      return std::unexpected(error(SceneWriterErrorKind::CANCELLED));
    }

    return RasterPreparationBuffer(std::move(storage));
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(SceneWriterErrorKind::ALLOCATION_FAILURE));
  }
}

std::expected<RasterPreparationBuffer, SceneWriterError> RasterPreparation::allocateEncoded(std::size_t bytes,
                                                                                            std::stop_token stop) {
  return allocate(bytes, true, stop);
}

std::expected<RasterPreparationBuffer, SceneWriterError> RasterPreparation::allocateScratch(std::size_t bytes,
                                                                                            std::stop_token stop) {
  return allocate(bytes, false, stop);
}

PreparedSceneOutput::PreparedSceneOutput(std::unique_ptr<detail::PreparedSceneOutputState> state) noexcept
    : state_(std::move(state)) {
}

PreparedSceneOutput::~PreparedSceneOutput() = default;
PreparedSceneOutput::PreparedSceneOutput(PreparedSceneOutput &&other) noexcept = default;
PreparedSceneOutput &PreparedSceneOutput::operator=(PreparedSceneOutput &&other) noexcept = default;

bool PreparedSceneOutput::valid() const noexcept {
  return static_cast<bool>(state_);
}

const PreparedScene &PreparedSceneOutput::scene() const noexcept {
  return state_->scene;
}

std::expected<PreparedSceneOutput, SceneWriterError> prepareSceneOutput(PreparedScene &&scene,
                                                                        std::shared_ptr<RasterRenderer> renderer,
                                                                        RasterPreparationDomain domain,
                                                                        std::stop_token stop) {
  if (!scene.valid() || !renderer || !domain.valid()) {
    return std::unexpected(error(SceneWriterErrorKind::INVALID_ARGUMENT));
  }

  const auto profile = renderer->profile();

  if (!validProfile(profile)) {
    return std::unexpected(error(SceneWriterErrorKind::UNSUPPORTED_PROFILE));
  }

  if (scene.stamp().profile != profile.identity || scene.stamp().capability != profile.capability_revision) {
    return std::unexpected(error(SceneWriterErrorKind::STALE_SCENE));
  }

  try {
    const auto count = scene.rasters().size();
    const auto limits = domain.limits();

    if (count > limits.max_allocations || sizeof(detail::PreparedSceneOutputState) > limits.max_metadata_bytes ||
        count > (limits.max_metadata_bytes - sizeof(detail::PreparedSceneOutputState)) / sizeof(RasterPayload)) {
      return std::unexpected(error(SceneWriterErrorKind::RESOURCE_LIMIT));
    }

    RasterPreparation preparation(domain, stop);
    const auto metadata = sizeof(detail::PreparedSceneOutputState) + count * sizeof(RasterPayload);

    {
      const std::lock_guard lock(domain.state_->mutex);

      if (metadata > domain.state_->limits.max_metadata_bytes - domain.state_->metadata) {
        return std::unexpected(error(SceneWriterErrorKind::RESOURCE_LIMIT));
      }

      domain.state_->metadata += metadata;
      preparation.state_->metadata += metadata;
    }

    const auto metadata_work = preparation.spend(metadata);

    if (!metadata_work) {
      return std::unexpected(metadata_work.error());
    }

    auto payloads = detail::makeBudgetedArray<RasterPayload>(
      count,
      [](void *value, std::size_t) {
        // Metadata initialization has already been reserved. Poll the same batch
        // token during construction without charging those bytes a second time.
        const auto active = static_cast<RasterPreparation *>(value)->spend(0);

        if (!active) {
          throw active.error();
        }
      },
      &preparation);
    std::size_t index{};

    for (const auto &raster : scene.rasters()) {
      if (stop.stop_requested()) {
        return std::unexpected(error(SceneWriterErrorKind::CANCELLED, raster.image.id()));
      }

      auto payload = renderer->prepare(raster, preparation, stop);

      if (!payload) {
        return std::unexpected(payload.error());
      }

      if (!payload->valid() || payload->bytes().empty() || !payload->storage_->encoded ||
          payload->storage_->budget != preparation.state_) {
        return std::unexpected(error(SceneWriterErrorKind::INVALID_ARGUMENT, raster.image.id()));
      }

      const auto emitted = preparation.spend(payload->bytes().size());

      if (!emitted) {
        return std::unexpected(emitted.error());
      }

      payloads[index++] = std::move(*payload);
    }

    if (stop.stop_requested()) {
      return std::unexpected(error(SceneWriterErrorKind::CANCELLED));
    }

    if (renderer->profile() != profile) {
      return std::unexpected(error(SceneWriterErrorKind::STALE_SCENE));
    }

    // Allocate the owning envelope before consuming caller state. Moving the
    // composed scene/vector/shared lease is noexcept after this admission point.
    auto state = std::make_unique<detail::PreparedSceneOutputState>(std::move(scene));

    state->payloads = std::move(payloads);
    state->renderer = std::move(renderer);
    state->preparation = preparation.state_;
    state->profile = profile;

    return PreparedSceneOutput(std::move(state));
  } catch (SceneWriterError failure) {
    return std::unexpected(failure);
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(SceneWriterErrorKind::ALLOCATION_FAILURE));
  } catch (const std::length_error &) {
    return std::unexpected(error(SceneWriterErrorKind::ALLOCATION_FAILURE));
  } catch (...) {
    return std::unexpected(error(SceneWriterErrorKind::PREPARATION_FAILED));
  }
}

std::expected<void, SceneWriterError> validateSceneWriterOptions(const SceneFrameWriterOptions &options) noexcept {
  if (!validProfile(options.profile)) {
    return std::unexpected(error(SceneWriterErrorKind::UNSUPPORTED_PROFILE));
  }

  if (options.geometry.units_per_cell.width <= 0 || options.geometry.units_per_cell.height <= 0 ||
      options.geometry.revision == 0 || options.geometry.resource_domain == 0 || !options.preparation.valid() ||
      (options.geometry.provenance != RasterGeometryProvenance::NEGOTIATED &&
       options.geometry.provenance != RasterGeometryProvenance::EXPLICIT_OVERRIDE) ||
      options.output_capacity_bytes == 0 || options.limits.max_output_bytes == 0 ||
      options.limits.max_output_bytes > options.output_capacity_bytes || options.limits.max_frame_storage_bytes == 0 ||
      options.max_transaction_work == 0) {
    return std::unexpected(error(SceneWriterErrorKind::INVALID_ARGUMENT));
  }

  return {};
}

SceneFrameWriter::SceneFrameWriter(FrameOutput &output, SceneFrameWriterOptions options,
                                   std::shared_ptr<Diagnostics> diagnostics)
    : state_(std::make_unique<detail::SceneFrameWriterState>(output, options, std::move(diagnostics))) {
}

SceneFrameWriter::~SceneFrameWriter() = default;

std::expected<void, SceneWriterError> SceneFrameWriter::submit(PreparedSceneOutput &&frame, SceneStamp current,
                                                               DiagnosticContext context) {
  if (!frame.valid()) {
    return std::unexpected(error(SceneWriterErrorKind::INVALID_ARGUMENT));
  }

  const auto &scene = frame.scene();
  const auto accepted = admit(*state_, scene.cells());

  if (!accepted) {
    return accepted;
  }

  if (scene.stamp() != current || scene.stamp().profile != state_->options.profile.identity ||
      scene.stamp().capability != state_->options.profile.capability_revision ||
      frame.state_->profile != state_->options.profile ||
      frame.state_->preparation->domain != state_->options.preparation.state_ ||
      !sameGeometry(scene.geometry(), state_->options.geometry)) {
    return std::unexpected(error(SceneWriterErrorKind::STALE_SCENE));
  }

  auto encoded = transaction(*state_, scene.cells(), frame.state_.get());

  if (!encoded) {
    return std::unexpected(encoded.error());
  }

  state_->diagnostic = state_->diagnostics && state_->diagnostics->enabled() ? context : DiagnosticContext{};
  state_->trace(DiagnosticEvent::FRAME_SUBMITTED, DiagnosticReason::NONE);

  if (encoded->empty()) {
    state_->committed_scene.emplace(std::move(frame));
    state_->committed_cells.reset();
    state_->trace(DiagnosticEvent::OUTPUT, DiagnosticReason::DIFF_EMPTY);

    return {};
  }

  state_->bytes = std::move(*encoded);
  state_->remaining = state_->bytes.size();
  state_->pending_scene.emplace(std::move(frame));

  return {};
}

std::expected<void, SceneWriterError> SceneFrameWriter::submit(CellBuffer &&frame, DiagnosticContext context) {
  const auto accepted = admit(*state_, frame);

  if (!accepted) {
    return accepted;
  }

  auto encoded = transaction(*state_, frame, nullptr);

  if (!encoded) {
    return std::unexpected(encoded.error());
  }

  state_->diagnostic = state_->diagnostics && state_->diagnostics->enabled() ? context : DiagnosticContext{};
  state_->trace(DiagnosticEvent::FRAME_SUBMITTED, DiagnosticReason::NONE);

  if (encoded->empty()) {
    state_->committed_cells.emplace(std::move(frame));
    state_->committed_scene.reset();
    state_->trace(DiagnosticEvent::OUTPUT, DiagnosticReason::DIFF_EMPTY);

    return {};
  }

  state_->bytes = std::move(*encoded);
  state_->remaining = state_->bytes.size();
  state_->pending_cells.emplace(std::move(frame));

  return {};
}

TerminalWrite SceneFrameWriter::flush(TerminalDeadline deadline, std::stop_token stop) {
  if (state_->poisoned) {
    return {TerminalStatus::FAILED, 0, 0, TerminalError{TerminalErrorKind::CLOSED}};
  }

  if (!state_->pending()) {
    return {};
  }

  try {
    auto result =
      detail::flushOutputBatch(state_->output, state_->bytes, state_->remaining, state_->submitted, deadline, stop);

    if (result.status == TerminalStatus::FAILED) {
      state_->poison();

      return result;
    }

    if (result.status == TerminalStatus::PROGRESS && state_->remaining == 0) {
      state_->committed_scene = std::move(state_->pending_scene);
      state_->committed_cells = std::move(state_->pending_cells);
      state_->pending_scene.reset();
      state_->pending_cells.reset();
      state_->submitted = false;
      state_->trace(DiagnosticEvent::OUTPUT, DiagnosticReason::OUTPUT_ACCEPTED);
    } else {
      state_->trace(DiagnosticEvent::OUTPUT, DiagnosticReason::OUTPUT_PENDING);
    }

    return result;
  } catch (...) {
    state_->poison();
    throw;
  }
}

const CellBuffer *SceneFrameWriter::committedFrame() const noexcept {
  return state_->committedCells();
}

bool SceneFrameWriter::pending() const noexcept {
  return state_->pending();
}

bool SceneFrameWriter::poisoned() const noexcept {
  return state_->poisoned;
}
} // namespace portals
