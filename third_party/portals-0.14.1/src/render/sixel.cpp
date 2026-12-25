// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "work_lease.hpp"
#include <portals/sixel.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <string_view>
#include <utility>

namespace portals {

namespace {
constexpr std::uint32_t COLOR_COUNT = 256;
// Windows Terminal clamps numeric SIXEL parameters, including repeats and extents.
constexpr std::int32_t MAX_SIXEL_PARAMETER = 65535;
constexpr std::uint32_t BAND_HEIGHT = SIXEL_BAND_HEIGHT;
constexpr std::uint32_t NO_NODE = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t NODE_BYTES = 2 * sizeof(std::uint32_t) + sizeof(std::uint8_t);
constexpr std::size_t MAX_WORK_CHUNK = 4096;
// Three channel differences, squared distance and candidate selection per anchor.
constexpr std::size_t EXACT_COLOR_WORK = SIXEL_COLOR_WORK_PER_ANCHOR;
constexpr std::size_t REPEAT_TOKEN_CAPACITY = 2 + std::numeric_limits<std::uint32_t>::digits10 + 1;
constexpr std::size_t PALETTE_ENTRY_CAPACITY = 32;
constexpr std::size_t MAX_STAGING_CHUNKS = 64;
constexpr std::size_t MAX_STAGING_CHUNK_BYTES = 1024 * 1024;
// A column visits at most six RGB texels and six sparse nodes. The small fixed
// grouping arrays are included conservatively, independently of actual colors.
constexpr std::size_t COLUMN_WORK =
  BAND_HEIGHT * (4 + NODE_BYTES + sizeof(std::uint32_t)) + BAND_HEIGHT * BAND_HEIGHT * 2 + BAND_HEIGHT * 2;

[[noreturn]] void fail(SceneWriterErrorKind kind) {
  throw SceneWriterError{kind};
}

class Work {
public:
  Work(RasterPreparation &preparation, std::stop_token stop, std::size_t reservation) noexcept
      : lease_(preparation, reservation), stop_(stop) {
  }

  void spend(std::size_t count) {
    do {
      if (stop_.stop_requested()) {
        fail(SceneWriterErrorKind::CANCELLED);
      }

      const auto chunk = std::min(count, MAX_WORK_CHUNK);
      const auto result = lease_.spend(chunk);

      if (!result) {
        throw result.error();
      }

      count -= chunk;
    } while (count != 0);
  }

  void release() noexcept {
    lease_.release();
  }

private:
  detail::RasterWorkLease lease_;
  std::stop_token stop_;
};

struct Geometry {
  std::uint32_t width;
  std::uint32_t height;
  std::uint32_t left;
  std::uint32_t top;
  std::size_t node_capacity;
};

bool positiveRect(CanvasPixelRect value) noexcept {
  const auto right = static_cast<std::int64_t>(value.x) + value.width;
  const auto bottom = static_cast<std::int64_t>(value.y) + value.height;

  return value.width > 0 && value.height > 0 && right <= std::numeric_limits<std::int32_t>::max() &&
         bottom <= std::numeric_limits<std::int32_t>::max();
}

Geometry validate(const RasterCommand &command, const SixelRendererOptions &options) {
  const auto extent = command.image.extent();
  const auto source_right = static_cast<std::int64_t>(command.source.x) + command.source.width;
  const auto source_bottom = static_cast<std::int64_t>(command.source.y) + command.source.height;
  const auto &geometry = command.geometry;

  if (!command.image.valid() || command.image.id().domain != geometry.resource_domain || command.source.x < 0 ||
      command.source.y < 0 || command.source.width <= 0 || command.source.height <= 0 || source_right > extent.width ||
      source_bottom > extent.height || geometry.units_per_cell.width <= 0 || geometry.units_per_cell.height <= 0 ||
      geometry.revision == 0 || geometry.resource_domain == 0 ||
      (geometry.provenance != RasterGeometryProvenance::NEGOTIATED &&
       geometry.provenance != RasterGeometryProvenance::EXPLICIT_OVERRIDE) ||
      !positiveRect(command.destination) || !positiveRect(command.clip) || command.clip.x < 0 || command.clip.y < 0) {
    fail(SceneWriterErrorKind::INVALID_ARGUMENT);
  }

  const auto clip_right = static_cast<std::int64_t>(command.clip.x) + command.clip.width;
  const auto clip_bottom = static_cast<std::int64_t>(command.clip.y) + command.clip.height;
  const auto destination_right = static_cast<std::int64_t>(command.destination.x) + command.destination.width;
  const auto destination_bottom = static_cast<std::int64_t>(command.destination.y) + command.destination.height;
  const auto cell_origin = command.cell_clip.origin();
  const auto cell_size = command.cell_clip.size();

  if (command.clip.x < command.destination.x || command.clip.y < command.destination.y ||
      clip_right > destination_right || clip_bottom > destination_bottom || cell_origin.x < 0 || cell_origin.y < 0 ||
      cell_size.width <= 0 || cell_size.height <= 0 ||
      command.clip.x < static_cast<std::int64_t>(cell_origin.x) * geometry.units_per_cell.width ||
      command.clip.y < static_cast<std::int64_t>(cell_origin.y) * geometry.units_per_cell.height ||
      clip_right > static_cast<std::int64_t>(command.cell_clip.right()) * geometry.units_per_cell.width ||
      clip_bottom > static_cast<std::int64_t>(command.cell_clip.bottom()) * geometry.units_per_cell.height) {
    fail(SceneWriterErrorKind::INVALID_ARGUMENT);
  }

  const auto left = command.clip.x;
  const auto top = command.clip.y;
  const auto width = static_cast<std::int64_t>(left) + command.clip.width;
  const auto height = static_cast<std::int64_t>(top) + command.clip.height;
  const auto nodes = static_cast<std::uint64_t>(command.clip.width) *
                     std::min<std::uint32_t>(BAND_HEIGHT, static_cast<std::uint32_t>(command.clip.height));

  if (width > options.max_encoded_extent.width || height > options.max_encoded_extent.height || nodes >= NO_NODE ||
      nodes > std::numeric_limits<std::size_t>::max() / NODE_BYTES) {
    fail(SceneWriterErrorKind::RESOURCE_LIMIT);
  }

  return {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), static_cast<std::uint32_t>(left),
          static_cast<std::uint32_t>(top), static_cast<std::size_t>(nodes)};
}

// Staging owns only budgeted scratch leases. The fixed table never grows or
// escapes a provider call; its initialization work is admitted before construction.
class Staging {
public:
  using Chunks = std::array<std::optional<RasterPreparationBuffer>, MAX_STAGING_CHUNKS>;
  static_assert(sizeof(Chunks) <= MAX_WORK_CHUNK);

  Staging(Work &work, RasterPreparation &preparation, std::size_t chunkBytes, std::stop_token stop) noexcept
      : work_(work), preparation_(preparation), chunk_bytes_(chunkBytes), stop_(stop) {
  }

  Staging(const Staging &) = delete;
  Staging &operator=(const Staging &) = delete;
  Staging(Staging &&) = delete;
  Staging &operator=(Staging &&) = delete;

  void append(std::string_view value) {
    while (!value.empty()) {
      if (count_ == 0 || used_ == chunk_bytes_) {
        if (count_ == chunks_.size()) {
          fail(SceneWriterErrorKind::RESOURCE_LIMIT);
        }

        // Allocation initialization has its own work admission and stop probes.
        work_.release();

        auto chunk = preparation_.allocateScratch(chunk_bytes_, stop_);

        if (!chunk) {
          throw chunk.error();
        }

        chunks_[count_++].emplace(std::move(*chunk));
        used_ = 0;
      }

      const auto copied = std::min(value.size(), chunk_bytes_ - used_);

      std::memcpy(chunks_[count_ - 1]->bytes().data() + used_, value.data(), copied);
      used_ += copied;
      value.remove_prefix(copied);
    }
  }

  std::expected<RasterPayload, SceneWriterError> seal(std::size_t size) {
    if (count_ == 0 || size != (count_ - 1) * chunk_bytes_ + used_) {
      fail(SceneWriterErrorKind::PREPARATION_FAILED);
    }

    work_.release();

    auto encoded = preparation_.allocateEncoded(size, stop_);

    if (!encoded) {
      throw encoded.error();
    }

    const auto destination = encoded->bytes();
    std::size_t offset{};

    for (std::size_t index = 0; index < count_; ++index) {
      const auto source = chunks_[index]->bytes();
      const auto available = index + 1 == count_ ? used_ : chunk_bytes_;

      for (std::size_t copied = 0; copied < available;) {
        const auto step = std::min(available - copied, MAX_WORK_CHUNK);

        work_.spend(step);
        std::memcpy(destination.data() + offset + copied, source.data() + copied, step);
        copied += step;
      }

      offset += available;
      chunks_[index].reset();
    }

    work_.spend(0);
    work_.release();

    return std::move(*encoded).seal();
  }

private:
  Work &work_;
  RasterPreparation &preparation_;
  const std::size_t chunk_bytes_;
  std::stop_token stop_;
  Chunks chunks_{};
  std::size_t count_{};
  std::size_t used_{};
};

struct ExactStorage {
  std::span<std::uint8_t> bytes;

  void append(std::string_view value, std::size_t offset) {
    if (!bytes.empty()) {
      if (value.size() > bytes.size() - offset) {
        fail(SceneWriterErrorKind::PREPARATION_FAILED);
      }

      std::memcpy(bytes.data() + offset, value.data(), value.size());
    }
  }
};

struct StagedStorage {
  Staging &staging;

  void append(std::string_view value, std::size_t) {
    staging.append(value);
  }
};

// Both storage policies share the protocol formatter and reserve emitted work.
template <class Storage> class Bytes {
public:
  Bytes(Work &work, Storage storage) noexcept : work_(work), storage_(storage) {
  }

  void append(std::string_view value) {
    work_.spend(value.size());

    if (value.size() > std::numeric_limits<std::size_t>::max() - count_) {
      fail(SceneWriterErrorKind::OUTPUT_LIMIT);
    }

    storage_.append(value, count_);
    count_ += value.size();
  }

  void character(char value) {
    append({&value, 1});
  }

  void number(std::uint32_t value) {
    std::array<char, 12> buffer;
    const auto converted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);

    append({buffer.data(), static_cast<std::size_t>(converted.ptr - buffer.data())});
  }

  void run(char value, std::uint32_t count) {
    if (count == 0) {
      return;
    }

    std::array<char, REPEAT_TOKEN_CAPACITY> buffer;

    if (count >= 4) {
      buffer[0] = '!';
      const auto converted = std::to_chars(buffer.data() + 1, buffer.data() + buffer.size() - 1, count);

      *converted.ptr = value;
      append({buffer.data(), static_cast<std::size_t>(converted.ptr + 1 - buffer.data())});
    } else {
      std::fill_n(buffer.data(), count, value);
      append({buffer.data(), count});
    }
  }

  std::size_t size() const noexcept {
    return count_;
  }

private:
  Work &work_;
  Storage storage_;
  std::size_t count_{};
};

// Byte storage avoids alignment/lifetime assumptions about the allocator's
// uint8_t buffer. Only the initialized active prefix is accessed on each band.
class Nodes {
public:
  explicit Nodes(std::span<std::uint8_t> storage) noexcept : storage_(storage) {
  }

  void put(std::uint32_t index, std::uint32_t x, std::uint8_t mask) noexcept {
    auto *record = storage_.data() + static_cast<std::size_t>(index) * NODE_BYTES;

    std::memcpy(record, &x, sizeof(x));
    std::memcpy(record + sizeof(x), &NO_NODE, sizeof(NO_NODE));
    record[NODE_BYTES - 1] = mask;
  }

  void link(std::uint32_t previous, std::uint32_t next) noexcept {
    std::memcpy(storage_.data() + static_cast<std::size_t>(previous) * NODE_BYTES + sizeof(std::uint32_t), &next,
                sizeof(next));
  }

  struct Value {
    std::uint32_t x;
    std::uint32_t next;
    std::uint8_t mask;
  };

  Value get(std::uint32_t index) const noexcept {
    const auto *record = storage_.data() + static_cast<std::size_t>(index) * NODE_BYTES;
    Value result;

    std::memcpy(&result.x, record, sizeof(result.x));
    std::memcpy(&result.next, record + sizeof(result.x), sizeof(result.next));
    result.mask = record[NODE_BYTES - 1];

    return result;
  }

private:
  std::span<std::uint8_t> storage_;
};

// Palette construction is fixed-size factory work, independent of image content.
// Each renderer retains the same register definitions across concurrent preparations.
class Palette {
public:
  explicit Palette(const SixelRendererOptions &options) noexcept
      : anchors_(options.exact_colors), count_(options.exact_color_count) {
    for (std::uint32_t index = 0; index < COLOR_COUNT; ++index) {
      percentages_[index] = {static_cast<std::uint8_t>(((index >> 5) & 7) * 100 / 7),
                             static_cast<std::uint8_t>(((index >> 2) & 7) * 100 / 7),
                             static_cast<std::uint8_t>((index & 3) * 100 / 3)};
      fallback_[index] = static_cast<std::uint8_t>(index);
    }

    const auto first = COLOR_COUNT - count_;

    for (std::size_t index = 0; index < count_; ++index) {
      const auto color = anchors_[index];

      percentages_[first + index] = {percent(color.red), percent(color.green), percent(color.blue)};
    }

    for (std::size_t index = 0; index < COLOR_COUNT; ++index) {
      const auto color = percentages_[index];

      decoded_[index] = {channel(color.red), channel(color.green), channel(color.blue)};
    }

    // RGB332 bins whose registers were reserved must never address a changed
    // register accidentally. Choose a stable remaining RGB332 fallback once.
    for (auto index = first; index < COLOR_COUNT; ++index) {
      const RgbColor original{channel(static_cast<std::uint8_t>(((index >> 5) & 7) * 100 / 7)),
                              channel(static_cast<std::uint8_t>(((index >> 2) & 7) * 100 / 7)),
                              channel(static_cast<std::uint8_t>((index & 3) * 100 / 3))};
      auto nearest = distance(original, decoded_[0]);

      fallback_[index] = 0;

      for (std::size_t candidate = 1; candidate < first; ++candidate) {
        const auto candidateDistance = distance(original, decoded_[candidate]);

        if (candidateDistance < nearest) {
          nearest = candidateDistance;
          fallback_[index] = static_cast<std::uint8_t>(candidate);
        }
      }
    }
  }

  RgbColor percentages(std::uint32_t index) const noexcept {
    return percentages_[index];
  }

  std::size_t columnWork() const noexcept {
    return COLUMN_WORK + BAND_HEIGHT * count_ * EXACT_COLOR_WORK;
  }

  std::uint8_t sample(RgbColor pixel) const noexcept {
    const auto base = static_cast<std::uint8_t>((pixel.red & 0xe0) | ((pixel.green & 0xe0) >> 3) | (pixel.blue >> 6));

    if (!count_) {
      return base;
    }

    auto selected = fallback_[base];
    auto nearest = distance(pixel, decoded_[selected]);
    const auto first = COLOR_COUNT - count_;

    for (std::size_t index = 0; index < count_; ++index) {
      const auto candidateDistance = distance(pixel, anchors_[index]);

      // Exact source RGB always selects its owned anchor, even if protocol
      // rounding makes another register numerically closer to the final color.
      if (!candidateDistance) {
        return static_cast<std::uint8_t>(first + index);
      }

      if (candidateDistance < nearest) {
        nearest = candidateDistance;
        selected = static_cast<std::uint8_t>(first + index);
      }
    }

    return selected;
  }

private:
  static std::uint8_t percent(std::uint8_t value) noexcept {
    return static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) * 100 + 127) / 255);
  }

  static std::uint8_t channel(std::uint8_t value) noexcept {
    return static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) * 255 + 50) / 100);
  }

  static std::uint32_t distance(RgbColor first, RgbColor second) noexcept {
    const auto red = static_cast<int>(first.red) - second.red;
    const auto green = static_cast<int>(first.green) - second.green;
    const auto blue = static_cast<int>(first.blue) - second.blue;

    return static_cast<std::uint32_t>(red * red + green * green + blue * blue);
  }

  std::array<RgbColor, COLOR_COUNT> percentages_{};
  std::array<RgbColor, COLOR_COUNT> decoded_{};
  std::array<std::uint8_t, COLOR_COUNT> fallback_{};
  const std::array<RgbColor, 16> anchors_;
  const std::size_t count_;
};

template <class Storage> class Pass {
public:
  Pass(const RasterCommand &command, Geometry geometry, Nodes nodes, const Palette &palette, Work &work,
       Bytes<Storage> &output) noexcept
      : command_(command), geometry_(geometry), nodes_(nodes), palette_(palette), work_(work), output_(output),
        pixels_(command.image.pixels()), stride_(command.image.stride()),
        unscaled_(command.source.width == command.destination.width &&
                  command.source.height == command.destination.height) {
  }

  void encode() {
    output_.append("\x1bP0;1;0q\"1;1;");
    output_.number(geometry_.width);
    output_.character(';');
    output_.number(geometry_.height);
    palette();

    for (std::uint32_t top = 0; top < geometry_.height;) {
      band(top);

      if (geometry_.height - top <= BAND_HEIGHT) {
        break;
      }

      output_.character('-');
      top += BAND_HEIGHT;
    }

    output_.append("\x1b\\");
  }

private:
  void palette() {
    for (std::uint32_t color = 0; color < COLOR_COUNT; ++color) {
      // One complete entry replaces many tiny ledger reservations. Formatting
      // uses bounded local storage; append reserves before writing the payload.
      std::array<char, PALETTE_ENTRY_CAPACITY> entry;
      auto *end = entry.data();
      const auto number = [&](std::uint32_t value) {
        end = std::to_chars(end, entry.data() + entry.size(), value).ptr;
      };

      *end++ = '#';
      number(color);
      *end++ = ';';
      *end++ = '2';
      *end++ = ';';
      const auto channels = palette_.percentages(color);

      number(channels.red);
      *end++ = ';';
      number(channels.green);
      *end++ = ';';
      number(channels.blue);
      output_.append({entry.data(), static_cast<std::size_t>(end - entry.data())});
    }
  }

  std::optional<std::uint8_t> sample(std::uint32_t x, std::uint32_t y) const noexcept {
    const auto local_x = static_cast<std::int64_t>(command_.clip.x) + x - geometry_.left - command_.destination.x;
    const auto local_y = static_cast<std::int64_t>(command_.clip.y) + y - geometry_.top - command_.destination.y;
    const auto source_x =
      command_.source.x + (unscaled_ ? local_x : local_x * command_.source.width / command_.destination.width);
    const auto source_y =
      command_.source.y + (unscaled_ ? local_y : local_y * command_.source.height / command_.destination.height);
    const auto offset = static_cast<std::size_t>(source_y) * stride_ + static_cast<std::size_t>(source_x) * 3;

    const RgbColor pixel{pixels_[offset], pixels_[offset + 1], pixels_[offset + 2]};

    if (command_.transparent_color == pixel) {
      return std::nullopt;
    }

    return palette_.sample(pixel);
  }

  void build(std::uint32_t top) {
    work_.spend(sizeof(head_) + sizeof(tail_));
    head_.fill(NO_NODE);
    tail_.fill(NO_NODE);

    const auto begin_y = std::max(top, geometry_.top);
    const auto end_y = std::min(top + BAND_HEIGHT, geometry_.height);

    if (begin_y >= end_y) {
      return;
    }

    std::uint32_t count{};

    for (auto x = geometry_.left; x < geometry_.width; ++x) {
      work_.spend(palette_.columnWork());

      std::array<std::uint8_t, BAND_HEIGHT> colors{};
      std::array<std::uint8_t, BAND_HEIGHT> masks{};
      std::uint32_t used{};

      for (auto y = begin_y; y < end_y; ++y) {
        const auto sampled = sample(x, y);

        if (!sampled) {
          continue;
        }

        const auto color = *sampled;
        std::uint32_t index{};

        while (index < used && colors[index] != color) {
          ++index;
        }

        if (index == used) {
          colors[used++] = color;
        }

        masks[index] |= static_cast<std::uint8_t>(1u << (y - top));
      }

      for (std::uint32_t index = 0; index < used; ++index) {
        const auto color = colors[index];
        const auto next = count++;

        nodes_.put(next, x, masks[index]);

        if (tail_[color] == NO_NODE) {
          head_[color] = next;
        } else {
          nodes_.link(tail_[color], next);
        }

        tail_[color] = next;
      }
    }
  }

  void color(std::uint32_t selected) {
    output_.character('#');
    output_.number(selected);

    char previous{};
    std::uint32_t repeated{};
    std::uint32_t x{};

    auto push = [&](char value, std::uint32_t count) {
      if (count == 0) {
        return;
      }

      if (previous != value) {
        output_.run(previous, repeated);
        previous = value;
        repeated = 0;
      }

      repeated += count;
    };

    for (auto index = head_[selected]; index != NO_NODE;) {
      work_.spend(NODE_BYTES);

      const auto node = nodes_.get(index);

      push('?', node.x - x);
      push(static_cast<char>('?' + node.mask), 1);
      x = node.x + 1;
      index = node.next;
    }

    output_.run(previous, repeated);
  }

  void band(std::uint32_t top) {
    build(top);
    work_.spend(sizeof(head_));

    bool first = true;

    for (std::uint32_t selected = 0; selected < COLOR_COUNT; ++selected) {
      if (head_[selected] == NO_NODE) {
        continue;
      }

      if (!first) {
        output_.character('$');
      }

      first = false;
      color(selected);
    }
  }

  const RasterCommand &command_;
  Geometry geometry_;
  Nodes nodes_;
  const Palette &palette_;
  Work &work_;
  Bytes<Storage> &output_;
  // Borrowed only for this synchronous pass; command_ retains the image lease.
  std::span<const std::uint8_t> pixels_;
  std::size_t stride_;
  bool unscaled_;
  std::array<std::uint32_t, COLOR_COUNT> head_;
  std::array<std::uint32_t, COLOR_COUNT> tail_;
};

class SixelRenderer final : public RasterRenderer {
public:
  SixelRenderer(RasterWriterProfile profile, SixelRendererOptions options) noexcept
      : profile_(profile), options_(options), palette_(options) {
  }

  RasterWriterProfile profile() const noexcept override {
    return profile_;
  }

  std::expected<RasterPayload, SceneWriterError> prepare(const RasterCommand &command, RasterPreparation &preparation,
                                                         std::stop_token stop) override {
    try {
      Work work(preparation, stop, options_.work_reservation_units);

      work.spend(0);

      if (command.transparent_color && profile_.opaque_raster_updates) {
        return std::unexpected(SceneWriterError{SceneWriterErrorKind::UNSUPPORTED_PROFILE, command.image.id()});
      }

      const auto geometry = validate(command, options_);
      auto scratch = preparation.allocateScratch(geometry.node_capacity * NODE_BYTES, stop);

      if (!scratch) {
        throw scratch.error();
      }

      Nodes nodes(scratch->bytes());

      if (options_.staging_chunk_bytes != 0) {
        work.spend(sizeof(Staging::Chunks));

        Staging staging(work, preparation, options_.staging_chunk_bytes, stop);
        Bytes output(work, StagedStorage{staging});

        Pass(command, geometry, nodes, palette_, work, output).encode();

        return staging.seal(output.size());
      }

      Bytes measurement(work, ExactStorage{});

      Pass(command, geometry, nodes, palette_, work, measurement).encode();
      work.release();

      auto encoded = preparation.allocateEncoded(measurement.size(), stop);

      if (!encoded) {
        throw encoded.error();
      }

      Bytes output(work, ExactStorage{encoded->bytes()});

      Pass(command, geometry, nodes, palette_, work, output).encode();
      work.spend(0);
      work.release();

      if (output.size() != measurement.size()) {
        fail(SceneWriterErrorKind::PREPARATION_FAILED);
      }

      return std::move(*encoded).seal();
    } catch (SceneWriterError error) {
      error.id = command.image.id();

      return std::unexpected(error);
    } catch (const std::bad_alloc &) {
      return std::unexpected(SceneWriterError{SceneWriterErrorKind::ALLOCATION_FAILURE, command.image.id()});
    }
  }

private:
  const RasterWriterProfile profile_;
  const SixelRendererOptions options_;
  const Palette palette_;
};
} // namespace

std::expected<std::shared_ptr<RasterRenderer>, SceneWriterError>
createSixelRenderer(RasterWriterProfile qualifiedProfile, SixelRendererOptions options) {
  if (options.exact_color_count > options.exact_colors.size() ||
      options.staging_chunk_bytes > MAX_STAGING_CHUNK_BYTES || options.work_reservation_units == 0 ||
      options.work_reservation_units > MAX_WORK_CHUNK || options.max_encoded_extent.width <= 0 ||
      options.max_encoded_extent.height <= 0 || options.max_encoded_extent.width > MAX_SIXEL_PARAMETER ||
      options.max_encoded_extent.height > MAX_SIXEL_PARAMETER) {
    return std::unexpected(SceneWriterError{SceneWriterErrorKind::INVALID_ARGUMENT});
  }

  for (std::size_t index = 0; index < options.exact_color_count; ++index) {
    for (std::size_t previous = 0; previous < index; ++previous) {
      if (options.exact_colors[index] == options.exact_colors[previous]) {
        return std::unexpected(SceneWriterError{SceneWriterErrorKind::INVALID_ARGUMENT});
      }
    }
  }

  if (qualifiedProfile.identity == 0 || qualifiedProfile.capability_revision == 0 ||
      !qualifiedProfile.cell_write_erases_graphics || !qualifiedProfile.transparent_subcell_padding ||
      !qualifiedProfile.screen_clear_erases_graphics || !qualifiedProfile.screen_origin) {
    return std::unexpected(SceneWriterError{SceneWriterErrorKind::UNSUPPORTED_PROFILE});
  }

  try {
    return std::make_shared<SixelRenderer>(qualifiedProfile, options);
  } catch (const std::bad_alloc &) {
    return std::unexpected(SceneWriterError{SceneWriterErrorKind::ALLOCATION_FAILURE});
  }
}
} // namespace portals
