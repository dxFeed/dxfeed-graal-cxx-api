// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <algorithm>
#include <array>
#include <portals/chart.hpp>
#include <stdexcept>

namespace portals::detail {
namespace {
constexpr std::int64_t BODY_ROWS = 2;
constexpr std::int64_t DOT_COLUMNS = 2;
constexpr std::int64_t DOT_ROWS = 4;

struct PlotPixel {
  std::string_view glyph;
  CellStyle style;
  std::uint8_t dots{};
  bool body{};
};

struct PlotLayer {
  CellSize size;
  std::vector<PlotPixel> pixels;

  explicit PlotLayer(CellSize viewport, std::size_t area) : size(viewport), pixels(area) {
  }

  PlotPixel &at(std::int64_t x, std::int64_t y) {
    return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.width) + static_cast<std::size_t>(x)];
  }

  const PlotPixel &at(std::int64_t x, std::int64_t y) const {
    return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.width) + static_cast<std::size_t>(x)];
  }
};

std::expected<std::size_t, TreeError> preparationArea(CellSize size, const ChartOptions &options,
                                                      std::size_t traceCount) {
  if (size.width < 0 || size.height < 0) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  if (!validChartOptions(options) || options.max_prepared_cells == 0 ||
      (options.resolution != ChartResolution::CELL && options.resolution != ChartResolution::SUBCELL)) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  if (size.width == 0 || size.height == 0) {
    return 0;
  }

  const auto width = static_cast<std::size_t>(size.width);
  const auto height = static_cast<std::size_t>(size.height);

  if (width > options.max_prepared_cells / height) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  const auto area = width * height;

  if (traceCount >= options.max_prepared_cells / area) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  return area;
}

std::size_t visibleCount(CellSize size, const ChartOptions &options) {
  const auto stride = chartStride(options);

  return static_cast<std::size_t>((std::int64_t{size.width} + stride - 1) / stride);
}

ChartRange plotScale(std::span<const std::optional<Ohlc>> samples, const ChartOptions &options,
                     std::span<const ChartTraceValues> traces, std::size_t count) {
  if (options.y_range) {
    return *options.y_range;
  }

  std::optional<ChartRange> scale;
  auto include = [&](double value) {
    if (!scale) {
      scale = ChartRange{value, value};
    } else {
      scale->minimum = std::min(scale->minimum, value);
      scale->maximum = std::max(scale->maximum, value);
    }
  };

  for (const auto &sample : samples.first(std::min(count, samples.size()))) {
    if (!sample || !validOhlc(*sample)) {
      continue;
    }

    if (options.mode == ChartMode::BARS) {
      include(0);
      include(sample->close);
    } else if (options.mode == ChartMode::LINE) {
      include(sample->close);
    } else {
      include(sample->low);
      include(sample->high);
    }
  }

  for (const auto &trace : traces) {
    for (const auto &value : std::span(trace.values).first(std::min(count, trace.values.size()))) {
      if (value && std::isfinite(*value)) {
        include(*value);
      }
    }
  }

  return scale.value_or(ChartRange{});
}

double scaleFraction(double value, ChartRange scale) {
  const auto extent = scale.maximum - scale.minimum;

  if (std::isfinite(extent)) {
    return (value - scale.minimum) / extent;
  }

  return (value / 2 - scale.minimum / 2) / (scale.maximum / 2 - scale.minimum / 2);
}

std::int64_t subrow(double value, ChartRange scale, std::int64_t rows) {
  if (scale.minimum == scale.maximum) {
    return (rows - 1) / 2;
  }

  const auto position = scaleFraction(std::clamp(value, scale.minimum, scale.maximum), scale);

  return std::llround((1 - position) * static_cast<double>(rows - 1));
}

class CellCollector final : public PaintContext {
public:
  explicit CellCollector(PlotLayer &layer) : layer_(layer) {
  }

  std::expected<void, TreeError> submit(std::span<const RenderCommand> commands) override {
    for (const auto &command : commands) {
      // paintChart emits one initial clear and one-cell Canvas text commands.
      // The caller supplies the clear during paint, using the current resolved style.
      if (const auto *text = std::get_if<TextCommand>(&command)) {
        if (text->origin.x >= 0 && text->origin.x < layer_.size.width && text->origin.y >= 0 &&
            text->origin.y < layer_.size.height) {
          layer_.at(text->origin.x, text->origin.y) = {text->text.bytes(), text->style};
        }
      }
    }

    return {};
  }

private:
  PlotLayer &layer_;
};

std::expected<void, TreeError> cellPrimary(PlotLayer &layer, ChartOptions options,
                                           std::span<const std::optional<Ohlc>> samples, const ChartGlyphs &glyphs,
                                           std::size_t count, std::span<const CellStyle> primaryStyles) {
  std::vector<std::optional<Ohlc>> valid(samples.begin(), samples.begin() + std::min(count, samples.size()));

  for (auto &sample : valid) {
    if (sample && !validOhlc(*sample)) {
      sample.reset();
    }
  }

  CellCollector sink(layer);

  return paintChart(sink, layer.size, options, valid, glyphs,
                    primaryStyles.first(primaryStyles.empty() ? 0 : valid.size()));
}

void halfColumn(PlotLayer &layer, std::int64_t x, std::int64_t first, std::int64_t last, CellStyle style, bool body) {
  if (x < 0 || x >= layer.size.width) {
    return;
  }

  for (auto y = first / BODY_ROWS; y <= last / BODY_ROWS; ++y) {
    const bool upper = first <= y * BODY_ROWS && last >= y * BODY_ROWS;
    const bool lower = first <= y * BODY_ROWS + 1 && last >= y * BODY_ROWS + 1;
    const auto glyph = body ? (upper && lower ? "█" : upper ? "▀" : "▄") : (upper && lower ? "│" : upper ? "╵" : "╷");

    layer.at(x, y) = {glyph, style, 0, body};
  }
}

void finePrimary(PlotLayer &layer, const ChartOptions &options, std::span<const std::optional<Ohlc>> samples,
                 ChartRange scale, std::size_t count, std::span<const CellStyle> primaryStyles) {
  const auto width = chartColumnWidth(options);
  const auto stride = chartStride(options);
  const auto rows = std::int64_t{layer.size.height} * BODY_ROWS;

  for (std::size_t index = 0; index < std::min(count, samples.size()); ++index) {
    if (!samples[index] || !validOhlc(*samples[index])) {
      continue;
    }

    const auto &sample = *samples[index];
    const auto left = static_cast<std::int64_t>(index) * stride;
    const auto right = std::min(left + width, std::int64_t{layer.size.width});
    const auto style = !primaryStyles.empty() ? primaryStyles[index]
                       : options.mode == ChartMode::BARS
                         ? (sample.close >= 0 ? options.rising : options.falling)
                         : (sample.close >= sample.open ? options.rising : options.falling);
    const auto first = options.mode == ChartMode::BARS ? 0 : sample.open;
    const auto last = sample.close;

    if (options.mode == ChartMode::CANDLES && sample.high >= scale.minimum && sample.low <= scale.maximum) {
      halfColumn(layer, left + (width - 1) / 2, subrow(sample.high, scale, rows), subrow(sample.low, scale, rows),
                 style, false);
    }

    if (std::max(first, last) < scale.minimum || std::min(first, last) > scale.maximum) {
      continue;
    }

    const auto top = subrow(std::max(first, last), scale, rows);
    const auto bottom = subrow(std::min(first, last), scale, rows);

    for (auto x = left; x < right; ++x) {
      halfColumn(layer, x, top, bottom, style, true);
    }
  }
}

struct DotPoint {
  std::int64_t x;
  std::int64_t y;
};

void addDot(PlotLayer &layer, DotPoint point, CellStyle style, const PlotLayer *primary) {
  if (point.x < 0 || point.x >= std::int64_t{layer.size.width} * DOT_COLUMNS || point.y < 0 ||
      point.y >= std::int64_t{layer.size.height} * DOT_ROWS) {
    return;
  }

  const auto x = point.x / DOT_COLUMNS;
  const auto y = point.y / DOT_ROWS;

  // One terminal foreground cannot preserve independently colored subcell lines.
  if (primary && (primary->at(x, y).body || primary->at(x, y).dots != 0)) {
    return;
  }

  constexpr std::uint8_t DOT_BITS[DOT_ROWS][DOT_COLUMNS]{{1, 8}, {2, 16}, {4, 32}, {64, 128}};

  auto &pixel = layer.at(x, y);

  pixel.dots |= DOT_BITS[point.y % DOT_ROWS][point.x % DOT_COLUMNS];
  pixel.style = style;
}

void lineSegment(PlotLayer &layer, DotPoint first, DotPoint last, CellStyle style, const PlotLayer *primary, bool fine,
                 std::string_view cellGlyph) {
  const auto place = [&](DotPoint point) {
    if (fine) {
      addDot(layer, point, style, primary);
    } else if (point.x >= 0 && point.x < layer.size.width && point.y >= 0 && point.y < layer.size.height) {
      layer.at(point.x, point.y) = {cellGlyph, style};
    }
  };
  const auto dx = last.x - first.x;
  const auto dy = last.y - first.y;
  const auto steps = std::max(std::abs(dx), std::abs(dy));

  if (steps == 0) {
    place(first);

    return;
  }

  // Restrict the dominant coordinate before DDA; an offscreen bucket center
  // must not turn a one-column viewport into billions of iterations.
  const bool horizontal = std::abs(dx) >= std::abs(dy);
  const auto start = horizontal ? first.x : first.y;
  const auto direction = (horizontal ? dx : dy) > 0 ? 1 : -1;
  const auto limit = horizontal ? std::int64_t{layer.size.width} * (fine ? DOT_COLUMNS : 1)
                                : std::int64_t{layer.size.height} * (fine ? DOT_ROWS : 1);
  const auto a = -start * direction;
  const auto b = (limit - 1 - start) * direction;
  const auto begin = std::max(std::int64_t{0}, std::min(a, b));
  const auto end = std::min(steps, std::max(a, b));

  for (auto step = begin; step <= end; ++step) {
    const auto t = static_cast<double>(step) / static_cast<double>(steps);

    place({std::llround(first.x + dx * t), std::llround(first.y + dy * t)});
  }
}

template <class Value>
void traceLine(PlotLayer &layer, const ChartOptions &options, ChartRange scale, std::size_t count, Value valueAt,
               CellStyle defaultStyle, const PlotLayer *primary, bool fine, const GraphemeText &cellGlyph,
               std::span<const CellStyle> primaryStyles = {}) {
  std::optional<double> previous;
  const auto stride = chartStride(options);
  const auto center = options.mode == ChartMode::LINE ? 0 : chartColumnWidth(options) - 1;
  const auto rows = std::int64_t{layer.size.height} * (fine ? DOT_ROWS : 1);
  const auto x = [&](std::size_t index) {
    const auto left = static_cast<std::int64_t>(index) * stride;

    return fine ? left * DOT_COLUMNS + center : left + center / 2;
  };

  for (std::size_t index = 0; index < count; ++index) {
    const auto value = valueAt(index);

    if (!value || !std::isfinite(*value)) {
      previous.reset();

      continue;
    }

    const auto lastX = x(index);
    // A segment uses the current/right endpoint's projected style.
    const auto style = primaryStyles.empty() ? defaultStyle : primaryStyles[index];

    if (!previous) {
      if (*value >= scale.minimum && *value <= scale.maximum) {
        const DotPoint point{lastX, subrow(*value, scale, rows)};

        lineSegment(layer, point, point, style, primary, fine, cellGlyph.bytes());
      }
    } else if (std::max(*previous, *value) >= scale.minimum && std::min(*previous, *value) <= scale.maximum) {
      const auto firstValue = std::clamp(*previous, scale.minimum, scale.maximum);
      const auto lastValue = std::clamp(*value, scale.minimum, scale.maximum);
      const auto firstX = x(index - 1);
      const ChartRange segment{std::min(*previous, *value), std::max(*previous, *value)};
      const auto clippedX = [&](double clipped, double original, std::int64_t unchanged) -> std::int64_t {
        if (clipped == original) {
          return unchanged;
        }

        const auto position = scaleFraction(clipped, segment);
        const auto t = *previous < *value ? position : 1 - position;

        return std::llround(firstX + t * (lastX - firstX));
      };
      const DotPoint first{clippedX(firstValue, *previous, firstX), subrow(firstValue, scale, rows)};
      const DotPoint last{clippedX(lastValue, *value, lastX), subrow(lastValue, scale, rows)};

      lineSegment(layer, first, last, style, primary, fine, cellGlyph.bytes());
    }

    previous = *value;
  }
}

std::expected<void, TreeError> appendLayer(ChartPlot &plot, const PlotLayer &layer, WidthPolicy policy) {
  for (std::size_t index = 0; index < layer.pixels.size(); ++index) {
    const auto &pixel = layer.pixels[index];
    std::array<char, 3> encoded{};
    auto bytes = pixel.glyph;

    if (pixel.dots) {
      const auto codepoint = 0x2800u + pixel.dots;

      encoded = {static_cast<char>(0xE0u | (codepoint >> 12)), static_cast<char>(0x80u | ((codepoint >> 6) & 0x3Fu)),
                 static_cast<char>(0x80u | (codepoint & 0x3Fu))};
      bytes = {encoded.data(), encoded.size()};
    }

    if (bytes.empty()) {
      continue;
    }

    auto glyph = std::find_if(plot.glyphs.begin(), plot.glyphs.end(), [&](const auto &text) {
      return text.bytes() == bytes;
    });
    auto glyphIndex = static_cast<std::size_t>(glyph - plot.glyphs.begin());

    if (glyph == plot.glyphs.end()) {
      auto text = GraphemeText::from(bytes, policy);

      if (!text || text->graphemes().size() != 1 || text->measure() != 1) {
        return std::unexpected(TreeError::INVALID_ARGUMENT);
      }

      plot.glyphs.push_back(std::move(*text));
    }

    plot.cells.push_back({{static_cast<std::int32_t>(index % static_cast<std::size_t>(layer.size.width)),
                           static_cast<std::int32_t>(index / static_cast<std::size_t>(layer.size.width))},
                          glyphIndex,
                          pixel.style});
  }

  return {};
}
} // namespace

std::expected<ChartPlot, TreeError> prepareChartPlot(CellSize viewport, const ChartOptions &options,
                                                     std::span<const std::optional<Ohlc>> samples,
                                                     const ChartGlyphs &glyphs,
                                                     std::span<const ChartTraceValues> traces,
                                                     std::span<const CellStyle> primaryStyles) {
  const auto area = preparationArea(viewport, options, traces.size());

  if (!area) {
    return std::unexpected(area.error());
  }

  if (!primaryStyles.empty() && primaryStyles.size() != samples.size()) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  try {
    ChartPlot plot;

    if (*area == 0) {
      return plot;
    }

    for (const auto *glyph : {&glyphs.line, &glyphs.wick, &glyphs.body, &glyphs.doji, &glyphs.tick}) {
      if (glyph->policy() != options.width_policy || glyph->graphemes().size() != 1 || glyph->measure() != 1) {
        return std::unexpected(TreeError::INVALID_ARGUMENT);
      }
    }

    const auto count = visibleCount(viewport, options);
    const auto scale = plotScale(samples, options, traces, count);
    const bool fine = options.resolution == ChartResolution::SUBCELL && options.glyph_set != ChartGlyphSet::ASCII &&
                      options.width_policy.ambiguous == AmbiguousWidth::NARROW && !options.brushes;
    const auto capacity = *area * (traces.size() + 1);

    plot.cells.reserve(capacity);

    PlotLayer primary(viewport, *area);

    if (fine && options.mode == ChartMode::LINE) {
      traceLine(
        primary, options, scale, std::min(count, samples.size()),
        [&](std::size_t index) -> std::optional<double> {
          return samples[index] && validOhlc(*samples[index]) ? std::optional{samples[index]->close} : std::nullopt;
        },
        options.line, nullptr, true, glyphs.line, primaryStyles);
    } else if (fine && options.mode != ChartMode::OHLC) {
      finePrimary(primary, options, samples, scale, count, primaryStyles);
    } else {
      auto scaled = options;

      scaled.y_range = scale;

      auto result = cellPrimary(primary, scaled, samples, glyphs, count, primaryStyles);

      if (!result) {
        return std::unexpected(result.error());
      }
    }

    auto result = appendLayer(plot, primary, options.width_policy);

    if (!result) {
      return std::unexpected(result.error());
    }

    if (!traces.empty()) {
      PlotLayer overlay(viewport, *area);

      for (const auto &trace : traces) {
        std::fill(overlay.pixels.begin(), overlay.pixels.end(), PlotPixel{});
        traceLine(
          overlay, options, scale, std::min(count, trace.values.size()),
          [&](std::size_t index) {
            return trace.values[index];
          },
          trace.style, &primary, fine, glyphs.line);
        result = appendLayer(plot, overlay, options.width_policy);

        if (!result) {
          return std::unexpected(result.error());
        }
      }
    }

    return plot;
  } catch (const std::bad_alloc &) {
    return std::unexpected(TreeError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }
}

std::expected<void, TreeError> paintChartPlot(PaintContext &context, CellSize viewport, CellStyle background,
                                              const ChartPlot &plot, bool inheritForeground) {
  const auto bounds = CellRect::from({}, viewport);

  if (!bounds) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  if (viewport.width == 0 || viewport.height == 0) {
    return {};
  }

  const std::array<RenderCommand, 1> clear{FillCommand{*bounds, *bounds, background}};

  auto result = context.submit(clear);

  if (!result) {
    return result;
  }

  for (const auto &cell : plot.cells) {
    if (cell.glyph >= plot.glyphs.size()) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }

    auto style = cell.style;

    if (!style.background) {
      style.background = background.background;
    }

    if (inheritForeground && !style.foreground) {
      style.foreground = background.foreground;
    }

    const std::array<RenderCommand, 1> command{TextCommand{cell.position, plot.glyphs[cell.glyph], *bounds, style}};

    result = context.submit(command);

    if (!result) {
      return result;
    }
  }

  return {};
}
} // namespace portals::detail
