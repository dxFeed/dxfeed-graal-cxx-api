// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0

#include "shadow_paint.hpp"
#include <portals/scene_frame.hpp>

#include <algorithm>
#include <limits>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace portals {
namespace detail {
struct FrozenText {
  CellPoint origin;
  CellRect clip;
  CellStyle style;
  std::int32_t z{};
  std::unique_ptr<char[]> bytes;
  std::unique_ptr<Grapheme[]> graphemes;
  std::size_t byte_count{};
  std::size_t count{};
};

struct SceneOperation {
  std::variant<FrozenText, FillCommand, ShadowCommand, TexturedShadowCommand, RasterCommand> command;
  std::unique_ptr<SceneOperation> next;
  std::size_t sequence{};
};

// An iterative chain keeps exact node charges without recursive destruction or
// vector growth capacities hidden from the snapshot's admission ledger.
struct OperationChain {
  std::unique_ptr<SceneOperation> head;
  SceneOperation *tail{};

  ~OperationChain() {
    while (head) {
      auto next = std::move(head->next);

      head = std::move(next);
    }
  }

  void append(std::unique_ptr<SceneOperation> node) noexcept {
    auto *last = node.get();

    if (tail) {
      tail->next = std::move(node);
    } else {
      head = std::move(node);
    }

    tail = last;
  }

  void append(OperationChain &other) noexcept {
    if (!other.head) {
      return;
    }

    if (tail) {
      tail->next = std::move(other.head);
    } else {
      head = std::move(other.head);
    }

    tail = std::exchange(other.tail, nullptr);
  }
};

struct SceneFrameState {
  CellSize size;
  WidthPolicy policy;
  RasterPaintGeometry geometry;
  SceneStamp stamp;
  SceneLimits limits;
  std::uint64_t publication{};
  OperationChain operations;
  std::size_t count{};
  std::size_t metadata{sizeof(SceneFrameState)};
  std::size_t text_bytes{};
  std::size_t paint_work{};
  std::size_t snapshot_work{};
};

struct PreparedSceneState {
  CellBuffer cells;
  BudgetedArray<RasterCommand> rasters;
  std::size_t count{};
  RasterPaintGeometry geometry;
  SceneStamp stamp;
  std::uint64_t publication{};

  explicit PreparedSceneState(CellBuffer buffer) noexcept : cells(std::move(buffer)) {
  }
};

struct SceneCellAccess {
  static std::expected<CellBuffer, CellBufferError> from(CellSize size, WidthPolicy policy, CellBufferLimits limits,
                                                         void (*spend)(void *, std::size_t), void *budget) {
    return CellBuffer::fromWithBudget(size, policy, limits, spend, budget);
  }

  static std::expected<void, CellBufferError> put(CellBuffer &buffer, CellPoint point, std::string_view bytes,
                                                  std::uint8_t columns, CellStyle style,
                                                  void (*spend)(void *, std::size_t), void *budget) {
    return buffer.putDisplay(point, bytes, columns, style, spend, budget);
  }
};
} // namespace detail

namespace {
struct SceneFailure {
  SceneError error;
};

[[noreturn]] void fail(SceneErrorKind kind) {
  throw SceneFailure{{kind}};
}

void consume(std::size_t amount, std::size_t cap, std::size_t &used, SceneErrorKind kind) {
  if (amount > cap - used) {
    fail(kind);
  }

  used += amount;
}

void consumeProduct(std::size_t count, std::size_t size, std::size_t cap, std::size_t &used, SceneErrorKind kind) {
  if (size && count > (cap - used) / size) {
    fail(kind);
  }

  used += count * size;
}

class WorkBudget {
public:
  explicit WorkBudget(std::size_t cap, std::stop_token stop) noexcept : cap_(cap), stop_(stop) {
  }

  void spend(std::size_t amount = 1) {
    if (stop_.stop_requested()) {
      fail(SceneErrorKind::CANCELLED);
    }

    consume(amount, cap_, used_, SceneErrorKind::WORK_LIMIT);
  }

  static void callback(void *self, std::size_t amount) {
    static_cast<WorkBudget *>(self)->spend(amount);
  }

private:
  std::size_t cap_;
  std::size_t used_{};
  std::stop_token stop_;
};

bool validGeometry(RasterPaintGeometry geometry) noexcept {
  return geometry.units_per_cell.width > 0 && geometry.units_per_cell.height > 0 && geometry.revision &&
         geometry.resource_domain &&
         (geometry.provenance == RasterGeometryProvenance::NEGOTIATED ||
          geometry.provenance == RasterGeometryProvenance::EXPLICIT_OVERRIDE);
}

bool sameGeometry(RasterPaintGeometry left, RasterPaintGeometry right) noexcept {
  return left.units_per_cell.width == right.units_per_cell.width &&
         left.units_per_cell.height == right.units_per_cell.height && left.revision == right.revision &&
         left.provenance == right.provenance && left.resource_domain == right.resource_domain;
}

template <class Rect> bool validRect(Rect rect) noexcept {
  return rect.width >= 0 && rect.height >= 0 &&
         static_cast<std::int64_t>(rect.x) + rect.width <= std::numeric_limits<std::int32_t>::max() &&
         static_cast<std::int64_t>(rect.y) + rect.height <= std::numeric_limits<std::int32_t>::max();
}

bool empty(CanvasPixelRect rect) noexcept {
  return !rect.width || !rect.height;
}

CanvasPixelRect intersect(CanvasPixelRect left, CanvasPixelRect right) noexcept {
  const auto x = std::max(left.x, right.x);
  const auto y = std::max(left.y, right.y);
  const auto end_x =
    std::min(static_cast<std::int64_t>(left.x) + left.width, static_cast<std::int64_t>(right.x) + right.width);
  const auto end_y =
    std::min(static_cast<std::int64_t>(left.y) + left.height, static_cast<std::int64_t>(right.y) + right.height);

  return {x, y, static_cast<std::int32_t>(std::max<std::int64_t>(0, end_x - x)),
          static_cast<std::int32_t>(std::max<std::int64_t>(0, end_y - y))};
}

CanvasPixelRect pixelBox(CellRect cells, RasterPaintGeometry geometry) noexcept {
  const auto units = geometry.units_per_cell;

  return {cells.origin().x * units.width, cells.origin().y * units.height, cells.size().width * units.width,
          cells.size().height * units.height};
}

CellRect surface(CellSize size) noexcept {
  return *CellRect::from({0, 0}, size);
}

std::int32_t zOrder(const detail::SceneOperation &operation) noexcept {
  return std::visit(
    [](const auto &command) {
      if constexpr (std::same_as<std::remove_cvref_t<decltype(command)>, TexturedShadowCommand>) {
        return command.paint->z;
      } else {
        return command.z;
      }
    },
    operation.command);
}

// Heap sorting uses no hidden allocation. Every comparison and pointer move is
// budgeted, and sequence breaks z ties without changing original emission order.
void sortOperations(const detail::SceneOperation **order, std::size_t count, WorkBudget &budget) {
  const auto less = [&budget](const auto *left, const auto *right) {
    budget.spend();

    return zOrder(*left) < zOrder(*right) || (zOrder(*left) == zOrder(*right) && left->sequence < right->sequence);
  };
  const auto swap = [&budget, order](std::size_t left, std::size_t right) {
    budget.spend(3 * sizeof(const detail::SceneOperation *));
    std::swap(order[left], order[right]);
  };
  const auto sift = [order, &less, &swap](std::size_t root, std::size_t end) {
    while (end > 1 && root <= (end - 2) / 2) {
      auto child = root * 2 + 1;

      if (child + 1 < end && less(order[child], order[child + 1])) {
        ++child;
      }

      if (!less(order[root], order[child])) {
        break;
      }

      swap(root, child);
      root = child;
    }
  };

  for (auto index = count / 2; index > 0; --index) {
    sift(index - 1, count);
  }

  for (auto end = count; end > 1; --end) {
    swap(0, end - 1);
    sift(0, end - 1);
  }
}

std::expected<void, SceneError> validateRaster(const RasterCommand &command,
                                               const detail::SceneFrameState &state) noexcept {
  const auto id = command.image.id();
  const auto extent = command.image.extent();
  const auto rasterError = [id](RasterErrorKind kind) {
    return std::unexpected(SceneError{SceneErrorKind::RASTER_ERROR, {}, {kind, RasterErrorPhase::COMPOSE, id}});
  };

  if (!command.image.valid()) {
    return rasterError(RasterErrorKind::INVALID_ARGUMENT);
  }

  if (!sameGeometry(command.geometry, state.geometry) || id.domain != state.geometry.resource_domain) {
    return std::unexpected(SceneError{SceneErrorKind::GEOMETRY_MISMATCH});
  }

  if (!validRect(command.source) || !validRect(command.destination) || !validRect(command.clip) ||
      command.source.x < 0 || command.source.y < 0 ||
      static_cast<std::int64_t>(command.source.x) + command.source.width > extent.width ||
      static_cast<std::int64_t>(command.source.y) + command.source.height > extent.height) {
    return rasterError(RasterErrorKind::INVALID_GEOMETRY);
  }

  return {};
}

void checkedPut(CellBuffer &cells, CellPoint point, std::string_view bytes, std::uint8_t columns, CellStyle style,
                WorkBudget &budget) {
  const auto result = detail::SceneCellAccess::put(cells, point, bytes, columns, style, WorkBudget::callback, &budget);

  if (!result) {
    throw SceneFailure{{SceneErrorKind::RENDER_ERROR, {RenderErrorKind::BUFFER_ERROR, result.error()}}};
  }
}

class VisibleTiles {
public:
  VisibleTiles(std::size_t capacity, bool needed, std::size_t &metadata, std::size_t cap, WorkBudget &budget) {
    if (!needed) {
      return;
    }

    consumeProduct(capacity, sizeof(RasterCommand), cap, metadata, SceneErrorKind::METADATA_LIMIT);
    consumeProduct(capacity, sizeof(RasterCommand), cap, metadata, SceneErrorKind::METADATA_LIMIT);
    capacity_ = capacity;

    if (capacity_) {
      tiles_ = detail::makeBudgetedArray<RasterCommand>(capacity_, WorkBudget::callback, &budget);
      scratch_ = detail::makeBudgetedArray<RasterCommand>(capacity_, WorkBudget::callback, &budget);
    }
  }

  void subtract(CanvasPixelRect above, WorkBudget &budget) {
    std::size_t next_count{};

    for (std::size_t index = 0; index < count_; ++index) {
      budget.spend();

      const auto &tile = tiles_[index];
      const auto overlap = intersect(tile.clip, above);

      if (empty(overlap)) {
        append(scratch_.get(), next_count, tile, budget);

        continue;
      }

      const auto right = tile.clip.x + tile.clip.width;
      const auto bottom = tile.clip.y + tile.clip.height;
      const auto overlap_right = overlap.x + overlap.width;
      const auto overlap_bottom = overlap.y + overlap.height;
      const CanvasPixelRect remaining[]{{tile.clip.x, tile.clip.y, tile.clip.width, overlap.y - tile.clip.y},
                                        {tile.clip.x, overlap_bottom, tile.clip.width, bottom - overlap_bottom},
                                        {tile.clip.x, overlap.y, overlap.x - tile.clip.x, overlap.height},
                                        {overlap_right, overlap.y, right - overlap_right, overlap.height}};

      for (const auto clip : remaining) {
        budget.spend();

        if (!empty(clip)) {
          budget.spend(sizeof(RasterCommand));

          auto fragment = tile;

          fragment.clip = clip;
          append(scratch_.get(), next_count, std::move(fragment), budget);
        }
      }
    }

    // Release all obsolete image aliases rather than retaining dead scratch pins.
    for (std::size_t index = 0; index < count_; ++index) {
      budget.spend(sizeof(RasterCommand));
      tiles_[index] = {};
    }

    std::swap(tiles_, scratch_);
    count_ = next_count;
  }

  void add(const RasterCommand &command, WorkBudget &budget) {
    append(tiles_.get(), count_, command, budget);
  }

  detail::BudgetedArray<RasterCommand> take() noexcept {
    return std::move(tiles_);
  }

  std::size_t count() const noexcept {
    return count_;
  }

private:
  void append(RasterCommand *target, std::size_t &count, const RasterCommand &command, WorkBudget &budget) {
    if (count == capacity_) {
      fail(SceneErrorKind::TILE_LIMIT);
    }

    budget.spend(sizeof(RasterCommand));
    target[count++] = command;
  }

  detail::BudgetedArray<RasterCommand> tiles_;
  detail::BudgetedArray<RasterCommand> scratch_;
  std::size_t capacity_{};
  std::size_t count_{};
};

void paintText(const detail::FrozenText &text, CellBuffer &cells, VisibleTiles &tiles, RasterPaintGeometry geometry,
               WorkBudget &budget) {
  const auto clip = text.clip.intersection(surface(cells.size()));

  if (clip.empty() || text.origin.y < clip.origin().y || text.origin.y >= clip.bottom()) {
    return;
  }

  std::int64_t x = text.origin.x;

  for (std::size_t index = 0; index < text.count; ++index) {
    budget.spend();

    if (x >= clip.right()) {
      break;
    }

    const auto &grapheme = text.graphemes[index];
    const auto end = x + grapheme.cells;

    if (x >= clip.origin().x && end <= clip.right()) {
      const auto point = CellPoint{static_cast<std::int32_t>(x), text.origin.y};
      const auto footprint = *CellRect::from(point, {grapheme.cells, 1});
      const auto bytes =
        grapheme.display == TextDisplay::UNSUPPORTED
          ? std::string_view("?")
          : std::string_view(text.bytes.get() + grapheme.byte_begin, grapheme.byte_end - grapheme.byte_begin);

      tiles.subtract(pixelBox(footprint, geometry), budget);
      checkedPut(cells, point, bytes, grapheme.cells, text.style, budget);
    }

    x = end;
  }
}

void paintFill(const FillCommand &fill, CellBuffer &cells, VisibleTiles &tiles, RasterPaintGeometry geometry,
               WorkBudget &budget) {
  const auto area = fill.area.intersection(fill.clip).intersection(surface(cells.size()));

  if (area.empty()) {
    return;
  }

  tiles.subtract(pixelBox(area, geometry), budget);

  for (auto y = area.origin().y; y < area.bottom(); ++y) {
    for (auto x = area.origin().x; x < area.right(); ++x) {
      budget.spend();
      checkedPut(cells, {x, y}, " ", 1, fill.style, budget);
    }
  }
}

// Only this adapter knows about raster subtraction or preparation work. The
// cell renderer and scene share the same clipping, texture and grapheme rules.
struct SceneShadowAccess {
  VisibleTiles &tiles;
  RasterPaintGeometry geometry;
  WorkBudget &budget;

  void step() {
    budget.spend();
  }

  void opaque(CellRect footprint) {
    tiles.subtract(pixelBox(footprint, geometry), budget);
  }

  std::expected<void, CellBufferError> blank(CellBuffer &cells, CellPoint point, CellStyle style) {
    checkedPut(cells, point, " ", 1, style, budget);
    return {};
  }

  std::expected<void, CellBufferError> restyle(CellBuffer &cells, CellPoint point, CellStyle style) {
    const auto original = *cells.at(point);

    if (original.style != style) {
      // Reusing the existing display glyph preserves its complete footprint;
      // the private put path budgets intern scans and large glyph comparisons.
      checkedPut(cells, point, original.glyph, original.cell.columns, style, budget);
    }

    return {};
  }

  std::expected<void, CellBufferError> put(CellBuffer &cells, CellPoint point, const GraphemeText &text,
                                           std::size_t index, CellStyle style) {
    const auto &grapheme = text.graphemes()[index];
    const auto bytes = grapheme.display == TextDisplay::UNSUPPORTED
                         ? std::string_view("?")
                         : text.bytes().substr(grapheme.byte_begin, grapheme.byte_end - grapheme.byte_begin);

    checkedPut(cells, point, bytes, grapheme.cells, style, budget);
    return {};
  }
};

template <class Shadow>
void paintShadow(const Shadow &command, CellBuffer &cells, VisibleTiles &tiles, RasterPaintGeometry geometry,
                 WorkBudget &budget) {
  SceneShadowAccess access{tiles, geometry, budget};
  const auto painted = detail::cell_shadow::paintShadow(cells, command, surface(cells.size()), access);

  if (!painted) {
    throw SceneFailure{{SceneErrorKind::RENDER_ERROR, {RenderErrorKind::BUFFER_ERROR, painted.error()}}};
  }
}

void clearTouchedGlyph(CellBuffer &cells, CellPoint point, WorkBudget &budget) {
  const auto cell = *cells.at(point);
  const auto first = cell.cell.kind == CellKind::CONTINUATION ? point.x - 1 : point.x;
  const auto count = cell.cell.kind == CellKind::CONTINUATION || cell.cell.columns == 2 ? 2 : 1;
  CellStyle backgrounds[2];

  for (int index = 0; index < count; ++index) {
    budget.spend();
    backgrounds[index].background = cells.at({first + index, point.y})->style.background;
  }

  for (int index = 0; index < count; ++index) {
    checkedPut(cells, {first + index, point.y}, " ", 1, backgrounds[index], budget);
  }
}

void paintRaster(RasterCommand raster, CellBuffer &cells, VisibleTiles &tiles, RasterPaintGeometry geometry,
                 WorkBudget &budget) {
  const auto cell_clip = raster.cell_clip.intersection(surface(cells.size()));

  if (cell_clip.empty() || !raster.source.width || !raster.source.height || empty(raster.destination)) {
    return;
  }

  raster.clip = intersect(intersect(raster.clip, raster.destination), pixelBox(cell_clip, geometry));

  if (empty(raster.clip)) {
    return;
  }

  tiles.subtract(raster.clip, budget);

  const auto units = geometry.units_per_cell;
  const auto first_x = raster.clip.x / units.width;
  const auto first_y = raster.clip.y / units.height;
  const auto last_x = (static_cast<std::int64_t>(raster.clip.x) + raster.clip.width + units.width - 1) / units.width;
  const auto last_y = (static_cast<std::int64_t>(raster.clip.y) + raster.clip.height + units.height - 1) / units.height;

  for (auto y = first_y; y < last_y; ++y) {
    for (auto x = first_x; x < last_x; ++x) {
      budget.spend();
      clearTouchedGlyph(cells, {x, y}, budget);
    }
  }

  tiles.add(std::move(raster), budget);
}

void requireShadow(std::expected<void, RenderError> result) {
  if (result) {
    return;
  }

  switch (result.error().kind) {
  case RenderErrorKind::TEXT_BYTE_LIMIT:
    fail(SceneErrorKind::TEXT_BYTE_LIMIT);
  case RenderErrorKind::WORK_LIMIT:
    fail(SceneErrorKind::WORK_LIMIT);
  case RenderErrorKind::POLICY_MISMATCH:
    fail(SceneErrorKind::POLICY_MISMATCH);
  default:
    throw SceneFailure{{SceneErrorKind::RENDER_ERROR, result.error()}};
  }
}

void chargeTextureRetention(const PreparedTexturedShadow &paint, const SceneLimits &limits, std::size_t &metadata,
                            std::size_t &snapshotWork) {
  const auto &tile = *paint.tile;
  const auto charge = [&](std::size_t count, std::size_t bytes) {
    consumeProduct(count, bytes, limits.max_metadata_bytes, metadata, SceneErrorKind::METADATA_LIMIT);
    consumeProduct(count, bytes, limits.max_geometry_work, snapshotWork, SceneErrorKind::WORK_LIMIT);
  };

  // Charge the logical immutable payload retained by each command, not a deep
  // copy or an allocator-capacity measurement. Repeated handles pay repeatedly.
  charge(1, sizeof(PreparedTexturedShadow) + sizeof(PreparedShadowTexture));
  charge(1, tile.byteSize());
  charge(tile.text().graphemes().size(), sizeof(Grapheme));
  std::size_t tileCells{};

  consumeProduct(static_cast<std::size_t>(tile.size().width), static_cast<std::size_t>(tile.size().height),
                 std::numeric_limits<std::size_t>::max(), tileCells, SceneErrorKind::METADATA_LIMIT);
  charge(tileCells, sizeof(std::optional<std::size_t>));

  for (const auto rows : {paint.source.unicodeRows(), paint.source.asciiRows()}) {
    charge(1, sizeof(std::vector<std::string>));

    for (const auto &row : rows) {
      charge(1, sizeof(std::string));
      charge(1, row.size());
    }
  }
}
} // namespace

SceneFrame::SceneFrame(std::unique_ptr<detail::SceneFrameState> state) noexcept : state_(std::move(state)) {
}

SceneFrame::~SceneFrame() = default;
SceneFrame::SceneFrame(SceneFrame &&other) noexcept = default;
SceneFrame &SceneFrame::operator=(SceneFrame &&other) noexcept = default;

std::expected<SceneFrame, SceneError> SceneFrame::from(CellSize size, WidthPolicy policy, RasterPaintGeometry geometry,
                                                       SceneStamp stamp, SceneLimits limits) {
  size = size.normalized();

  if (!validGeometry(geometry) ||
      static_cast<std::int64_t>(size.width) * geometry.units_per_cell.width >
        std::numeric_limits<std::int32_t>::max() ||
      static_cast<std::int64_t>(size.height) * geometry.units_per_cell.height >
        std::numeric_limits<std::int32_t>::max() ||
      (policy.ambiguous != AmbiguousWidth::NARROW && policy.ambiguous != AmbiguousWidth::WIDE) ||
      (policy.emoji != EmojiWidth::ONE && policy.emoji != EmojiWidth::TWO)) {
    return std::unexpected(SceneError{SceneErrorKind::INVALID_ARGUMENT});
  }

  if (sizeof(detail::SceneFrameState) > limits.max_metadata_bytes) {
    return std::unexpected(SceneError{SceneErrorKind::METADATA_LIMIT});
  }

  try {
    auto state = std::make_unique<detail::SceneFrameState>();

    state->size = size;
    state->policy = policy;
    state->geometry = geometry;
    state->stamp = stamp;
    state->limits = limits;

    return SceneFrame(std::move(state));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SceneError{SceneErrorKind::ALLOCATION_FAILURE});
  }
}

std::expected<void, SceneError> SceneFrame::submit(std::span<const RenderCommand> commands) {
  if (!state_) {
    return std::unexpected(SceneError{SceneErrorKind::INVALID_ARGUMENT});
  }

  auto count = state_->count;
  auto metadata = state_->metadata;
  auto text_bytes = state_->text_bytes;
  auto paint_work = state_->paint_work;
  auto snapshot_work = state_->snapshot_work;

  try {
    consume(commands.size(), state_->limits.render.max_commands, count, SceneErrorKind::COMMAND_LIMIT);

    detail::OperationChain addition;

    for (const auto &command : commands) {
      consume(sizeof(detail::SceneOperation), state_->limits.max_geometry_work, snapshot_work,
              SceneErrorKind::WORK_LIMIT);
      consume(sizeof(detail::SceneOperation), state_->limits.max_metadata_bytes, metadata,
              SceneErrorKind::METADATA_LIMIT);

      auto node = std::make_unique<detail::SceneOperation>();

      node->sequence = state_->count + (&command - commands.data());

      if (const auto *text = std::get_if<TextCommand>(&command)) {
        if (text->text.policy() != state_->policy) {
          fail(SceneErrorKind::POLICY_MISMATCH);
        }

        const auto available = text->text.graphemes();

        if (text->firstGrapheme > available.size()) {
          throw SceneFailure{{SceneErrorKind::RENDER_ERROR, {RenderErrorKind::INVALID_TEXT_RANGE}}};
        }

        const auto remaining = available.size() - text->firstGrapheme;
        const auto selected_count =
          text->graphemeCount == std::numeric_limits<std::size_t>::max() ? remaining : text->graphemeCount;

        if (selected_count > remaining) {
          throw SceneFailure{{SceneErrorKind::RENDER_ERROR, {RenderErrorKind::INVALID_TEXT_RANGE}}};
        }

        const auto selected = available.subspan(text->firstGrapheme, selected_count);
        const auto first_byte = selected.empty() ? 0 : selected.front().byte_begin;
        const auto bytes = selected.empty() ? 0 : selected.back().byte_end - first_byte;

        consume(bytes, state_->limits.render.max_text_bytes, text_bytes, SceneErrorKind::TEXT_BYTE_LIMIT);
        consume(selected_count, state_->limits.render.max_work, paint_work, SceneErrorKind::WORK_LIMIT);
        consumeProduct(bytes, 2, state_->limits.max_geometry_work, snapshot_work, SceneErrorKind::WORK_LIMIT);
        consumeProduct(selected_count, 2 * sizeof(Grapheme), state_->limits.max_geometry_work, snapshot_work,
                       SceneErrorKind::WORK_LIMIT);
        consume(bytes, state_->limits.max_metadata_bytes, metadata, SceneErrorKind::METADATA_LIMIT);
        consumeProduct(selected_count, sizeof(Grapheme), state_->limits.max_metadata_bytes, metadata,
                       SceneErrorKind::METADATA_LIMIT);

        detail::FrozenText frozen;

        frozen.origin = text->origin;
        frozen.clip = text->clip;
        frozen.style = text->style;
        frozen.z = text->z;
        frozen.byte_count = bytes;
        frozen.count = selected_count;

        if (bytes) {
          frozen.bytes = std::make_unique<char[]>(bytes);
          std::ranges::copy(text->text.bytes().substr(first_byte, bytes), frozen.bytes.get());
        }

        if (selected_count) {
          frozen.graphemes = std::make_unique<Grapheme[]>(selected_count);

          for (std::size_t index = 0; index < selected_count; ++index) {
            frozen.graphemes[index] = selected[index];
            frozen.graphemes[index].byte_begin -= first_byte;
            frozen.graphemes[index].byte_end -= first_byte;
          }
        }

        node->command = std::move(frozen);
      } else if (const auto *shadow = std::get_if<ShadowCommand>(&command)) {
        requireShadow(
          detail::cell_shadow::checkShadow(*shadow, surface(state_->size), state_->limits.render, paint_work));
        node->command = *shadow;
      } else if (const auto *textured = std::get_if<TexturedShadowCommand>(&command)) {
        requireShadow(detail::cell_shadow::checkTexturedShadow(*textured, surface(state_->size), state_->policy,
                                                               state_->limits.render, text_bytes, paint_work));
        chargeTextureRetention(*textured->paint, state_->limits, metadata, snapshot_work);
        node->command = *textured;
      } else {
        const auto &fill = std::get<FillCommand>(command);
        const auto area = fill.area.intersection(fill.clip).intersection(surface(state_->size));

        consumeProduct(area.size().width, area.size().height, state_->limits.render.max_work, paint_work,
                       SceneErrorKind::WORK_LIMIT);
        node->command = fill;
      }

      addition.append(std::move(node));
    }

    state_->operations.append(addition);
    state_->count = count;
    state_->metadata = metadata;
    state_->text_bytes = text_bytes;
    state_->paint_work = paint_work;
    state_->snapshot_work = snapshot_work;

    return {};
  } catch (const SceneFailure &failure) {
    return std::unexpected(failure.error);
  } catch (const std::bad_alloc &) {
    return std::unexpected(SceneError{SceneErrorKind::ALLOCATION_FAILURE});
  }
}

std::expected<void, SceneError> SceneFrame::submit(RasterCommand command) {
  if (!state_) {
    return std::unexpected(SceneError{SceneErrorKind::INVALID_ARGUMENT});
  }

  const auto valid = validateRaster(command, *state_);

  if (!valid) {
    return valid;
  }

  auto count = state_->count;
  auto metadata = state_->metadata;
  auto snapshot_work = state_->snapshot_work;

  try {
    consume(1, state_->limits.render.max_commands, count, SceneErrorKind::COMMAND_LIMIT);
    consume(sizeof(detail::SceneOperation), state_->limits.max_metadata_bytes, metadata,
            SceneErrorKind::METADATA_LIMIT);
    consume(sizeof(detail::SceneOperation), state_->limits.max_geometry_work, snapshot_work,
            SceneErrorKind::WORK_LIMIT);

    auto node = std::make_unique<detail::SceneOperation>();

    node->command = std::move(command);
    node->sequence = state_->count;
    state_->operations.append(std::move(node));
    state_->count = count;
    state_->metadata = metadata;
    state_->snapshot_work = snapshot_work;

    return {};
  } catch (const SceneFailure &failure) {
    return std::unexpected(failure.error);
  } catch (const std::bad_alloc &) {
    return std::unexpected(SceneError{SceneErrorKind::ALLOCATION_FAILURE});
  }
}

bool SceneFrame::valid() const noexcept {
  return bool(state_);
}

CellSize SceneFrame::size() const noexcept {
  return state_ ? state_->size : CellSize{};
}

WidthPolicy SceneFrame::policy() const noexcept {
  return state_ ? state_->policy : WidthPolicy{};
}

RasterPaintGeometry SceneFrame::geometry() const noexcept {
  return state_ ? state_->geometry : RasterPaintGeometry{};
}

SceneStamp SceneFrame::stamp() const noexcept {
  return state_ ? state_->stamp : SceneStamp{};
}

std::uint64_t SceneFrame::publication() const noexcept {
  return state_ ? state_->publication : 0;
}

void SceneFrame::setPublication(std::uint64_t publication) noexcept {
  if (state_) {
    state_->publication = publication;
  }
}

PreparedScene::PreparedScene(std::unique_ptr<detail::PreparedSceneState> state) noexcept : state_(std::move(state)) {
}

PreparedScene::~PreparedScene() = default;
PreparedScene::PreparedScene(PreparedScene &&other) noexcept = default;
PreparedScene &PreparedScene::operator=(PreparedScene &&other) noexcept = default;

bool PreparedScene::valid() const noexcept {
  return bool(state_);
}

const CellBuffer &PreparedScene::cells() const noexcept {
  return state_->cells;
}

std::span<const RasterCommand> PreparedScene::rasters() const noexcept {
  return state_ ? std::span<const RasterCommand>(state_->rasters.get(), state_->count)
                : std::span<const RasterCommand>{};
}

RasterPaintGeometry PreparedScene::geometry() const noexcept {
  return state_ ? state_->geometry : RasterPaintGeometry{};
}

SceneStamp PreparedScene::stamp() const noexcept {
  return state_ ? state_->stamp : SceneStamp{};
}

std::uint64_t PreparedScene::publication() const noexcept {
  return state_ ? state_->publication : 0;
}

std::expected<PreparedScene, SceneError> prepareSceneFrame(const SceneFrame &frame, std::stop_token stop) {
  if (!frame.state_) {
    return std::unexpected(SceneError{SceneErrorKind::INVALID_ARGUMENT});
  }

  const auto &state = *frame.state_;

  try {
    WorkBudget budget(state.limits.max_geometry_work, stop);

    budget.spend(sizeof(detail::PreparedSceneState));

    std::size_t metadata = sizeof(detail::PreparedSceneState);

    if (metadata > state.limits.max_metadata_bytes) {
      fail(SceneErrorKind::METADATA_LIMIT);
    }

    consumeProduct(state.count, sizeof(const detail::SceneOperation *), state.limits.max_metadata_bytes, metadata,
                   SceneErrorKind::METADATA_LIMIT);

    budget.spend(state.count ? 1 : 0);

    // Pointer default initialization performs no byte writes; each populated
    // entry is charged and checked explicitly below.
    auto order = state.count
                   ? std::unique_ptr<const detail::SceneOperation *[]>(new const detail::SceneOperation *[state.count])
                   : nullptr;
    auto *node = state.operations.head.get();
    bool has_rasters{};

    for (std::size_t index = 0; index < state.count; ++index) {
      budget.spend(sizeof(const detail::SceneOperation *));
      order[index] = node;
      has_rasters = has_rasters || std::holds_alternative<RasterCommand>(node->command);
      node = node->next.get();
    }

    sortOperations(order.get(), state.count, budget);

    auto cells = detail::SceneCellAccess::from(state.size, state.policy, state.limits.render.buffer,
                                               WorkBudget::callback, &budget);

    if (!cells) {
      return std::unexpected(SceneError{SceneErrorKind::RENDER_ERROR, {RenderErrorKind::BUFFER_ERROR, cells.error()}});
    }

    VisibleTiles tiles(state.limits.max_visible_tiles, has_rasters, metadata, state.limits.max_metadata_bytes, budget);

    for (std::size_t index = 0; index < state.count; ++index) {
      budget.spend();

      const auto &command = order[index]->command;

      if (const auto *text = std::get_if<detail::FrozenText>(&command)) {
        paintText(*text, *cells, tiles, state.geometry, budget);
      } else if (const auto *fill = std::get_if<FillCommand>(&command)) {
        paintFill(*fill, *cells, tiles, state.geometry, budget);
      } else if (const auto *shadow = std::get_if<ShadowCommand>(&command)) {
        paintShadow(*shadow, *cells, tiles, state.geometry, budget);
      } else if (const auto *textured = std::get_if<TexturedShadowCommand>(&command)) {
        paintShadow(*textured, *cells, tiles, state.geometry, budget);
      } else {
        budget.spend(sizeof(RasterCommand));
        paintRaster(std::get<RasterCommand>(command), *cells, tiles, state.geometry, budget);
      }
    }

    budget.spend(0);

    auto prepared = std::make_unique<detail::PreparedSceneState>(std::move(*cells));

    prepared->count = tiles.count();
    prepared->rasters = tiles.take();
    prepared->geometry = state.geometry;
    prepared->stamp = state.stamp;
    prepared->publication = state.publication;

    budget.spend(0);

    return PreparedScene(std::move(prepared));
  } catch (const SceneFailure &failure) {
    return std::unexpected(failure.error);
  } catch (const std::bad_alloc &) {
    return std::unexpected(SceneError{SceneErrorKind::ALLOCATION_FAILURE});
  }
}
} // namespace portals
