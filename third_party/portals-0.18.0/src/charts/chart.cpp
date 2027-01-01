// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/chart.hpp>

namespace portals {
bool OhlcBucket::add(double price) noexcept {
  if (!std::isfinite(price)) {
    return false;
  }

  if (!value_) {
    value_ = Ohlc{price, price, price, price};
  } else {
    value_->high = std::max(value_->high, price);
    value_->low = std::min(value_->low, price);
    value_->close = price;
  }

  return true;
}

std::optional<Ohlc> OhlcBucket::value() const noexcept {
  return value_;
}

void OhlcBucket::reset() noexcept {
  value_.reset();
}

namespace detail {
std::expected<ChartGlyphs, TreeError> chartGlyphs(WidthPolicy policy, ChartGlyphSet symbols,
                                                  const ChartBrushes *brushes) {
  // Built-in ambiguous-width sets fall back together; custom profiles are validated literally.
  const bool unicode = symbols != ChartGlyphSet::ASCII && policy.ambiguous == AmbiguousWidth::NARROW;
  const bool heavy = symbols == ChartGlyphSet::BLOCKS;
  auto line = GraphemeText::from(brushes ? brushes->line : "*", policy);
  auto wick = GraphemeText::from(brushes ? brushes->wick : unicode ? heavy ? "┃" : "│" : "|", policy);
  auto body = GraphemeText::from(brushes ? brushes->body : unicode ? heavy ? "▓" : "█" : "#", policy);
  auto doji = GraphemeText::from(brushes ? brushes->doji : unicode ? "━" : "#", policy);
  auto tick = GraphemeText::from(brushes ? brushes->tick : unicode ? heavy ? "━" : "─" : "-", policy);

  for (const auto *glyph : {&line, &wick, &body, &doji, &tick}) {
    if (!*glyph || (*glyph)->graphemes().size() != 1 || (*glyph)->measure() != 1) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }
  }

  return ChartGlyphs{std::move(*line), std::move(*wick), std::move(*body), std::move(*doji), std::move(*tick)};
}

std::int64_t chartColumnWidth(const ChartOptions &options) noexcept {
  return options.mode == ChartMode::OHLC ? std::max(std::int64_t{3}, std::int64_t{options.column_width})
                                         : options.column_width;
}

std::int64_t chartStride(const ChartOptions &options) noexcept {
  return options.mode == ChartMode::LINE ? options.column_width : chartColumnWidth(options) + options.candle_gap;
}

bool validOhlc(const Ohlc &v) noexcept {
  return std::isfinite(v.open) && std::isfinite(v.high) && std::isfinite(v.low) && std::isfinite(v.close) &&
         v.low <= v.open && v.low <= v.close && v.high >= v.open && v.high >= v.close;
}

bool validChartOptions(ChartOptions options) noexcept {
  return (options.mode == ChartMode::LINE || options.mode == ChartMode::CANDLES || options.mode == ChartMode::BARS ||
          options.mode == ChartMode::OHLC) &&
         (options.glyph_set == ChartGlyphSet::ASCII || options.glyph_set == ChartGlyphSet::BOX_DRAWING ||
          options.glyph_set == ChartGlyphSet::BLOCKS) &&
         options.candle_gap >= 0 && options.column_width > 0 && options.max_prepared_cells > 0 &&
         (options.resolution == ChartResolution::CELL || options.resolution == ChartResolution::SUBCELL) &&
         (!options.y_range || (std::isfinite(options.y_range->minimum) && std::isfinite(options.y_range->maximum) &&
                               options.y_range->minimum <= options.y_range->maximum));
}

namespace {
ChartRange visibleScale(std::span<const std::optional<Ohlc>> samples, ChartOptions options) {
  if (options.y_range) {
    return *options.y_range;
  }

  std::optional<ChartRange> result;

  for (const auto &sample : samples) {
    if (!sample) {
      continue;
    }

    const auto low = options.mode == ChartMode::BARS   ? std::min(0.0, sample->close)
                     : options.mode == ChartMode::LINE ? sample->close
                                                       : sample->low;

    const auto high = options.mode == ChartMode::BARS   ? std::max(0.0, sample->close)
                      : options.mode == ChartMode::LINE ? sample->close
                                                        : sample->high;

    if (!result) {
      result = ChartRange{low, high};
    } else {
      result->minimum = std::min(result->minimum, low);
      result->maximum = std::max(result->maximum, high);
    }
  }

  return result.value_or(ChartRange{});
}

// In-range inputs make subtraction safe except when the endpoints have opposing
// extreme signs. Halving only that case avoids overflow without erasing subnormals.
double fraction(double value, ChartRange range) {
  const auto extent = range.maximum - range.minimum;

  if (std::isfinite(extent)) {
    return (value - range.minimum) / extent;
  }

  return (value / 2 - range.minimum / 2) / (range.maximum / 2 - range.minimum / 2);
}

std::int32_t row(double value, ChartRange range, std::int32_t height) {
  if (range.minimum == range.maximum) {
    return (height - 1) / 2;
  }

  const auto position = fraction(std::clamp(value, range.minimum, range.maximum), range);

  return static_cast<std::int32_t>(std::llround((1 - position) * (height - 1)));
}

std::expected<void, TreeError> paintSegment(Canvas &canvas, double first, double last, std::int32_t left,
                                            std::int32_t right, ChartRange scale, std::int32_t height,
                                            CellStyle style) {
  if (std::max(first, last) < scale.minimum || std::min(first, last) > scale.maximum) {
    return {};
  }

  const auto first_y = std::clamp(first, scale.minimum, scale.maximum);

  const auto last_y = std::clamp(last, scale.minimum, scale.maximum);
  const ChartRange segment{std::min(first, last), std::max(first, last)};

  auto x = [&](double value, double original, std::int32_t unchanged) {
    if (value == original) {
      return unchanged;
    }

    const auto t = first < last ? fraction(value, segment) : 1 - fraction(value, segment);

    return static_cast<std::int32_t>(std::llround(left + t * (right - left)));
  };
  // Clip in logical space before cell conversion. Both endpoints can be far outside;
  // retaining their crossing avoids inventing gaps or overflowing integer coordinates.

  return canvas.line({x(first_y, first, left), row(first_y, scale, height)},
                     {x(last_y, last, right), row(last_y, scale, height)}, style);
}

std::expected<void, TreeError> paintLine(Canvas &canvas, std::span<const std::optional<Ohlc>> samples, ChartRange scale,
                                         std::int32_t height, std::int64_t stride, CellStyle style,
                                         std::span<const CellStyle> primaryStyles) {
  std::optional<double> previous;

  for (std::size_t index = 0; index < samples.size(); ++index) {
    if (!samples[index]) {
      previous.reset();

      continue;
    }

    const auto value = samples[index]->close;
    const auto pointStyle = primaryStyles.empty() ? style : primaryStyles[index];

    std::expected<void, TreeError> result;

    if (previous) {
      result = paintSegment(canvas, *previous, value, static_cast<std::int32_t>((index - 1) * stride),
                            static_cast<std::int32_t>(index * stride), scale, height, pointStyle);
    } else if (value >= scale.minimum && value <= scale.maximum) {
      result = canvas.point({static_cast<std::int32_t>(index * stride), row(value, scale, height)}, pointStyle);
    }

    if (!result) {
      return result;
    }

    previous = value;
  }

  return {};
}

struct PlotColumn {
  std::int32_t left;
  std::int32_t right;
  std::int64_t center;
  ChartRange scale;
  std::int32_t height;
  CellStyle style;
};

std::expected<void, TreeError> paintBody(Canvas &body, Canvas &doji, const PlotColumn &column, double first,
                                         double last) {
  if (std::max(first, last) < column.scale.minimum || std::min(first, last) > column.scale.maximum) {
    return {};
  }

  const auto open = row(first, column.scale, column.height);
  const auto close = row(last, column.scale, column.height);

  for (auto x = column.left; x <= column.right; ++x) {
    auto result = open == close ? doji.point({x, open}, column.style) : body.line({x, open}, {x, close}, column.style);

    if (!result) {
      return result;
    }
  }

  return {};
}

std::expected<void, TreeError> paintStem(Canvas &wick, const PlotColumn &column, const Ohlc &sample) {
  if (column.center > column.right) {
    return {};
  }

  const auto x = static_cast<std::int32_t>(column.center);

  return wick.line({x, row(sample.high, column.scale, column.height)},
                   {x, row(sample.low, column.scale, column.height)}, column.style);
}

std::expected<void, TreeError> paintTicks(Canvas &tick, const PlotColumn &column, const Ohlc &sample) {
  // Test logical endpoints first: clipping must never invent a tick on the plot edge.
  if (sample.open >= column.scale.minimum && sample.open <= column.scale.maximum) {
    const auto y = row(sample.open, column.scale, column.height);
    auto result =
      tick.line({column.left, y},
                {static_cast<std::int32_t>(std::min(column.center - 1, std::int64_t{column.right})), y}, column.style);

    if (!result) {
      return result;
    }
  }

  if (column.center + 1 <= column.right && sample.close >= column.scale.minimum &&
      sample.close <= column.scale.maximum) {
    const auto y = row(sample.close, column.scale, column.height);

    return tick.line({static_cast<std::int32_t>(column.center + 1), y}, {column.right, y}, column.style);
  }

  return {};
}

} // namespace

std::expected<void, TreeError> paintChart(PaintContext &context, CellSize viewport, ChartOptions options,
                                          std::span<const std::optional<Ohlc>> samples, const ChartGlyphs &glyphs,
                                          std::span<const CellStyle> primaryStyles) {
  if (!primaryStyles.empty() && primaryStyles.size() != samples.size()) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  const auto bounds = CellRect::from({}, viewport);

  if (!bounds) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  if (viewport.width == 0 || viewport.height == 0) {
    return {};
  }

  const std::array<RenderCommand, 1> background{FillCommand{*bounds, *bounds, options.background}};

  auto result = context.submit(background);

  if (!result) {
    return result;
  }

  const auto scale = visibleScale(samples, options);

  if (options.mode == ChartMode::LINE) {
    Canvas line(context, *bounds, &glyphs.line);

    return paintLine(line, samples, scale, viewport.height, chartStride(options), options.line, primaryStyles);
  }

  Canvas wick(context, *bounds, &glyphs.wick);
  Canvas body(context, *bounds, &glyphs.body);
  Canvas doji(context, *bounds, &glyphs.doji);
  Canvas tick(context, *bounds, &glyphs.tick);
  const auto width = chartColumnWidth(options);
  const auto stride = chartStride(options);

  for (std::size_t index = 0; index < samples.size(); ++index) {
    const auto column = static_cast<std::int64_t>(index) * stride;

    if (column >= viewport.width) {
      break;
    }

    if (!samples[index]) {
      continue;
    }

    const auto &sample = *samples[index];
    // Clip before narrowing or looping: even INT32_MAX width costs only visible cells.
    const auto style = !primaryStyles.empty() ? primaryStyles[index]
                       : options.mode == ChartMode::BARS
                         ? (sample.close >= 0 ? options.rising : options.falling)
                         : (sample.close >= sample.open ? options.rising : options.falling);
    const PlotColumn geometry{static_cast<std::int32_t>(column),
                              static_cast<std::int32_t>(std::min(column + width - 1, std::int64_t{viewport.width} - 1)),
                              column + (width - 1) / 2,
                              scale,
                              viewport.height,
                              style};

    if (options.mode == ChartMode::BARS) {
      result = paintBody(body, body, geometry, 0, sample.close);
    } else if (sample.high >= scale.minimum && sample.low <= scale.maximum) {
      result = paintStem(wick, geometry, sample);

      if (result) {
        result = options.mode == ChartMode::OHLC ? paintTicks(tick, geometry, sample)
                                                 : paintBody(body, doji, geometry, sample.open, sample.close);
      }
    }

    if (!result) {
      return result;
    }
  }

  return {};
}
} // namespace detail
} // namespace portals
