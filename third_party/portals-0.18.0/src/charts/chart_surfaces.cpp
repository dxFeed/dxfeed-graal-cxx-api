// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/chart_surfaces.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <numbers>
#include <string_view>
#include <system_error>

namespace portals::detail {
struct ChartSurfaceData {
  CellSize viewport;
  ChartPlot plot;
};

struct ChartSurfaceAccess {
  template <class Builder>
  static std::expected<void, TreeError> prepare(WidgetTree &tree, Node<ChartSurface> node, Builder builder) {
    std::expected<void, TreeError> result = std::unexpected(TreeError::WOULD_BLOCK);
    const auto edited = tree.edit(node, [&](ChartSurface &surface) {
      if (surface.preparing_) {
        return;
      }

      struct Guard {
        bool &active;
        explicit Guard(bool &value) : active(value) {
          active = true;
        }
        ~Guard() {
          active = false;
        }
      } guard(surface.preparing_);

      try {
        auto staged = builder(surface.options_);

        if (!staged) {
          result = std::unexpected(staged.error());
          return;
        }

        surface.prepared_.swap(*staged);
        result = {};
      } catch (const std::bad_alloc &) {
        result = std::unexpected(TreeError::NO_MEMORY);
      } catch (const std::length_error &) {
        result = std::unexpected(TreeError::INVALID_ARGUMENT);
      }
    });

    if (!edited) {
      return edited;
    }

    return result ? tree.invalidate(node, Invalidation::PAINT) : result;
  }
};
} // namespace portals::detail

namespace portals {
namespace {
using Staged = std::expected<std::unique_ptr<detail::ChartSurfaceData>, TreeError>;
constexpr std::int32_t MAX_VALUE_COLUMN_CELLS = 12;
constexpr int VALUE_SIGNIFICANT_DIGITS = 3;
// A signed three-significant-digit double and decimal exponent fit without heap storage.
constexpr std::size_t MAX_NUMBER_TEXT_BYTES = 32;
constexpr std::size_t MAX_PERCENT_TEXT_BYTES = 4; // Includes every character in "100%"; no terminator is needed.

std::expected<void, TreeError> validSurface(const ChartSurfaceOptions &options, CellSize viewport) {
  if (viewport.width < 0 || viewport.height < 0 || options.maxPreparedCells == 0 || options.maxLabelBytes == 0 ||
      options.maxLabelCells < 0 || !std::isfinite(options.ringThickness) || options.ringThickness <= 0 ||
      options.ringThickness > 1 || options.glyphSet < ChartGlyphSet::ASCII ||
      options.glyphSet > ChartGlyphSet::BLOCKS) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  if (options.range && (!std::isfinite(options.range->minimum) || !std::isfinite(options.range->maximum) ||
                        options.range->minimum > options.range->maximum)) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  if (static_cast<std::uint64_t>(viewport.width) * viewport.height > options.maxPreparedCells) {
    return std::unexpected(TreeError::WOULD_BLOCK);
  }

  return {};
}

Staged newSurface(const ChartSurfaceOptions &options, CellSize viewport) {
  const auto valid = validSurface(options, viewport);

  if (!valid) {
    return std::unexpected(valid.error());
  }

  auto glyphs = detail::chartGlyphs(options.widthPolicy, options.glyphSet);

  if (!glyphs) {
    return std::unexpected(glyphs.error());
  }

  auto result = std::make_unique<detail::ChartSurfaceData>();

  result->viewport = viewport;
  result->plot.glyphs.push_back(std::move(glyphs->body));
  result->plot.cells.reserve(static_cast<std::size_t>(viewport.width) * viewport.height);

  return result;
}

void includeValue(ChartRange &range, double value) noexcept {
  range.minimum = std::min(range.minimum, value);
  range.maximum = std::max(range.maximum, value);
}

double fractionInRange(double value, ChartRange range) noexcept {
  if (range.minimum == range.maximum) {
    return .5;
  }

  value = std::clamp(value, range.minimum, range.maximum);

  const auto span = range.maximum - range.minimum;

  // Opposite extreme finite bounds may have an infinite difference; halving first preserves their scale.
  return std::isfinite(span) ? (value - range.minimum) / span
                             : (value / 2 - range.minimum / 2) / (range.maximum / 2 - range.minimum / 2);
}

RgbColor heatColor(double fraction, const ChartSurfaceOptions &options) noexcept {
  const auto channel = [fraction](std::uint8_t low, std::uint8_t high) {
    return static_cast<std::uint8_t>(std::lround(low + (static_cast<double>(high) - low) * fraction));
  };

  return {channel(options.heatLow.red, options.heatHigh.red), channel(options.heatLow.green, options.heatHigh.green),
          channel(options.heatLow.blue, options.heatHigh.blue)};
}

std::expected<std::size_t, TreeError> labelGlyph(detail::ChartPlot &plot, std::string_view source, std::int32_t cells,
                                                 WidthPolicy policy, std::size_t &remaining) {
  if (source.size() > remaining) {
    return std::unexpected(TreeError::WOULD_BLOCK);
  }

  remaining -= source.size();

  if (std::ranges::any_of(source, [](unsigned char byte) {
        return byte < 0x20 || byte == 0x7f;
      })) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  TextLimits limits;

  limits.max_input_bytes = source.size();

  auto text = GraphemeText::from(source, policy, limits);

  if (!text) {
    const auto cause = text.error().kind;

    return std::unexpected(cause == TextErrorKind::INVALID_UTF8 || cause == TextErrorKind::INVALID_POLICY
                             ? TreeError::INVALID_ARGUMENT
                             : TreeError::WOULD_BLOCK);
  }

  const auto prefix = text->clipPrefix(cells);
  auto clipped = GraphemeText::from(text->bytes().substr(0, prefix.byte_end), policy, limits);

  if (!clipped) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  const auto index = plot.glyphs.size();

  plot.glyphs.push_back(std::move(*clipped));

  return index;
}

Staged heatMap(const ChartSurfaceOptions &options, HeatMapView source, CellSize viewport, std::size_t firstRow,
               std::size_t firstColumn) {
  const auto stride = source.stride == 0 ? source.columns : source.stride;

  if (stride < source.columns ||
      (source.rows != 0 && source.columns != 0 &&
       (source.columns > source.values.size() || source.rows - 1 > (source.values.size() - source.columns) / stride))) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  auto next = newSurface(options, viewport);

  if (!next || viewport.width == 0 || viewport.height == 0) {
    return next;
  }

  firstRow = std::min(firstRow, source.rows);
  firstColumn = std::min(firstColumn, source.columns);

  const auto rows = std::min(source.rows - firstRow, static_cast<std::size_t>(viewport.height));
  const auto columns = std::min(source.columns - firstColumn, static_cast<std::size_t>(viewport.width));
  ChartRange range{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};

  if (options.range) {
    range = *options.range;
  } else {
    for (std::size_t y = 0; y < rows; ++y) {
      for (std::size_t x = 0; x < columns; ++x) {
        const auto value = source.values[(firstRow + y) * stride + firstColumn + x];

        if (std::isfinite(value)) {
          includeValue(range, value);
        }
      }
    }
  }

  for (std::size_t y = 0; y < rows; ++y) {
    for (std::size_t x = 0; x < columns; ++x) {
      const auto value = source.values[(firstRow + y) * stride + firstColumn + x];

      if (std::isfinite(value)) {
        const auto color = heatColor(fractionInRange(value, range), options);

        (*next)->plot.cells.push_back(
          {{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)}, 0, CellStyle{color}});
      }
    }
  }

  return next;
}

Staged horizontalBars(const ChartSurfaceOptions &options, std::span<const ChartBar> source, CellSize viewport,
                      std::size_t first) {
  auto next = newSurface(options, viewport);

  if (!next || viewport.width == 0 || viewport.height == 0) {
    return next;
  }

  first = std::min(first, source.size());

  const auto count = std::min(source.size() - first, static_cast<std::size_t>(viewport.height));
  const auto labelCells = std::min(options.maxLabelCells, viewport.width / 3);
  const auto numberCells = std::min(MAX_VALUE_COLUMN_CELLS, viewport.width / 4);
  const auto separators = (labelCells != 0 ? 1 : 0) + (numberCells != 0 ? 1 : 0);
  const auto plotWidth = std::max(0, viewport.width - labelCells - numberCells - separators);
  const auto plotStart = labelCells + (labelCells != 0 ? 1 : 0);
  auto remaining = options.maxLabelBytes;
  ChartRange range{};

  if (options.range) {
    range = *options.range;
  } else {
    for (std::size_t i = 0; i < count; ++i) {
      if (std::isfinite(source[first + i].value)) {
        includeValue(range, source[first + i].value);
      }
    }
  }

  for (std::size_t i = 0; i < count; ++i) {
    const auto &bar = source[first + i];
    const auto y = static_cast<std::int32_t>(i);
    auto &plot = (*next)->plot;

    if (labelCells != 0) {
      auto glyph = labelGlyph(plot, bar.label, labelCells, options.widthPolicy, remaining);

      if (!glyph) {
        return std::unexpected(glyph.error());
      }

      plot.cells.push_back({{0, y}, *glyph, {}});
    }

    if (numberCells != 0) {
      std::array<char, MAX_NUMBER_TEXT_BYTES> numberStorage{};
      std::string_view number = "n/a";

      if (std::isfinite(bar.value)) {
        const auto formatted = std::to_chars(numberStorage.data(), numberStorage.data() + numberStorage.size(),
                                             bar.value, std::chars_format::general, VALUE_SIGNIFICANT_DIGITS);

        if (formatted.ec != std::errc{}) {
          return std::unexpected(TreeError::INVALID_ARGUMENT);
        }

        number = {numberStorage.data(), static_cast<std::size_t>(formatted.ptr - numberStorage.data())};
      }

      auto glyph = labelGlyph(plot, number, numberCells, options.widthPolicy, remaining);

      if (!glyph) {
        return std::unexpected(glyph.error());
      }

      plot.cells.push_back({{viewport.width - numberCells, y}, *glyph, {}});
    }

    if (plotWidth == 0 || !std::isfinite(bar.value)) {
      continue;
    }

    const auto zero = static_cast<std::int32_t>(std::lround(fractionInRange(0, range) * (plotWidth - 1)));
    const auto end = static_cast<std::int32_t>(std::lround(fractionInRange(bar.value, range) * (plotWidth - 1)));

    for (auto x = std::min(zero, end); x <= std::max(zero, end); ++x) {
      const auto style = x == zero ? options.guide : bar.value < 0 ? options.negative : options.positive;

      plot.cells.push_back({{plotStart + x, y}, 0, style});
    }
  }

  return next;
}

Staged progressRing(const ChartSurfaceOptions &options, double fraction, CellSize viewport) {
  if (!std::isfinite(fraction) || fraction < 0 || fraction > 1) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  auto next = newSurface(options, viewport);

  if (!next || viewport.width == 0 || viewport.height == 0) {
    return next;
  }

  auto &plot = (*next)->plot;
  auto remaining = options.maxLabelBytes;
  std::int32_t labelWidth{}, labelX{}, labelY{};
  std::size_t labelIndex{};

  if (viewport.width >= 3 && viewport.height >= 3) {
    std::array<char, MAX_PERCENT_TEXT_BYTES> labelStorage{};
    const auto percent = static_cast<int>(std::floor(fraction * 100));
    const auto formatted = std::to_chars(labelStorage.data(), labelStorage.data() + labelStorage.size() - 1, percent);

    if (formatted.ec != std::errc{}) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }

    *formatted.ptr = '%';

    const std::string_view label{labelStorage.data(),
                                 static_cast<std::size_t>(formatted.ptr - labelStorage.data()) + 1};
    auto glyph = labelGlyph(plot, label, viewport.width, options.widthPolicy, remaining);

    if (!glyph) {
      return std::unexpected(glyph.error());
    }

    labelIndex = *glyph;
    labelWidth = plot.glyphs[labelIndex].measure();
    labelX = (viewport.width - labelWidth) / 2;
    labelY = viewport.height / 2;
  }

  // A terminal cell is conventionally twice as tall as it is wide; fit the ring inside the offered extent.
  const auto ringWidth = std::min<std::int64_t>(viewport.width, std::int64_t{viewport.height} * 2);
  const auto ringHeight = std::min<std::int64_t>(viewport.height, (std::int64_t{viewport.width} + 1) / 2);

  for (std::int32_t y = 0; y < viewport.height; ++y) {
    for (std::int32_t x = 0; x < viewport.width; ++x) {
      bool active{};

      if (viewport.width < 3 || viewport.height < 3) {
        active = static_cast<double>(x) < fraction * viewport.width;
      } else {
        if (y == labelY && x >= labelX && x < labelX + labelWidth) {
          continue;
        }

        const auto dx = (2.0 * x + 1 - viewport.width) / static_cast<double>(ringWidth);
        const auto dy = (2.0 * y + 1 - viewport.height) / static_cast<double>(ringHeight);
        const auto radius = std::hypot(dx, dy);

        if (radius > 1 || radius < 1 - options.ringThickness) {
          continue;
        }

        auto angle = std::atan2(dx, -dy) / (2 * std::numbers::pi);

        if (angle < 0) {
          angle += 1;
        }

        active = fraction == 1 || (fraction > 0 && angle < fraction);
      }

      plot.cells.push_back({{x, y}, 0, active ? options.positive : options.guide});
    }
  }

  if (labelWidth != 0) {
    plot.cells.push_back({{labelX, labelY}, labelIndex, {}});
  }

  return next;
}
} // namespace

ChartSurface::ChartSurface(ChartSurfaceOptions options, SizePolicy policy) : SizedWidget(policy), options_(options) {
}

ChartSurface::~ChartSurface() = default;

std::expected<CellSize, TreeError> ChartSurface::measure(CellSize available) {
  return available.normalized();
}

std::expected<void, TreeError> ChartSurface::arrange(CellRect local) {
  arranged_ = local.size();

  return {};
}

std::expected<void, TreeError> ChartSurface::paint(PaintContext &context) {
  if (!prepared_) {
    return std::unexpected(TreeError::WOULD_BLOCK);
  }

  if (arranged_ != prepared_->viewport) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  const auto background = computedStyle() ? computedStyle()->normal : options_.background;

  return detail::paintChartPlot(context, arranged_, background, prepared_->plot, true);
}

ComputedStyle ChartSurface::styleDefaults() const {
  ComputedStyle style;

  style.normal = options_.background;

  return style;
}

std::optional<CellSize> ChartSurface::preparedSize() const noexcept {
  return prepared_ ? std::optional{prepared_->viewport} : std::nullopt;
}

std::expected<void, TreeError> prepareHeatMap(WidgetTree &tree, Node<ChartSurface> node, HeatMapView source,
                                              CellSize viewport, std::size_t firstRow, std::size_t firstColumn) {
  return detail::ChartSurfaceAccess::prepare(tree, node, [&](const ChartSurfaceOptions &options) {
    return heatMap(options, source, viewport, firstRow, firstColumn);
  });
}

std::expected<void, TreeError> prepareHorizontalBars(WidgetTree &tree, Node<ChartSurface> node,
                                                     std::span<const ChartBar> source, CellSize viewport,
                                                     std::size_t first) {
  return detail::ChartSurfaceAccess::prepare(tree, node, [&](const ChartSurfaceOptions &options) {
    return horizontalBars(options, source, viewport, first);
  });
}

std::expected<void, TreeError> prepareProgressRing(WidgetTree &tree, Node<ChartSurface> node, double fraction,
                                                   CellSize viewport) {
  return detail::ChartSurfaceAccess::prepare(tree, node, [&](const ChartSurfaceOptions &options) {
    return progressRing(options, fraction, viewport);
  });
}
} // namespace portals
