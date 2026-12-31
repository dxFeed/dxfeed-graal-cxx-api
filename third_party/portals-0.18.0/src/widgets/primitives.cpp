// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "frame_text.hpp"
#include "glyph_profiles.hpp"
#include <portals/primitives.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace portals {
namespace {
bool validGlyphs(PrimitiveGlyphs glyphs) {
  return glyphs == PrimitiveGlyphs::UNICODE || glyphs == PrimitiveGlyphs::ASCII;
}

GraphemeText glyph(std::string_view unicode, std::string_view ascii, WidthPolicy policy, PrimitiveGlyphs mode) {
  auto text = GraphemeText::from(mode == PrimitiveGlyphs::ASCII ? ascii : unicode, policy).value();

  if (text.measure() != 1) {
    return GraphemeText::from(ascii, policy).value();
  }

  return text;
}

// Glyph ramps are static descriptions; each Gauge owns its prepared glyph text.
std::string_view fillRamp(ProgressFill fill) noexcept {
  static constexpr std::array<std::string_view, 13> RAMPS{
    "", " ▏▎▍▌▋▊▉█", " >=", "○◔◑◕●", " ░▒▓█", "▱▰", " .oO@", " ⠁⠃⠇⡇⣇⣧⣷⣿", "-=≡", "☆★", " ▁▂▃▄▅▆▇█", "·•●", "_/|"};

  const auto index = static_cast<std::size_t>(fill);

  return index < RAMPS.size() ? RAMPS[index] : std::string_view{};
}

void prepareFillRamp(std::vector<GraphemeText> &result, ProgressFill fill, PrimitiveGlyphs mode, WidthPolicy policy) {
  if (fill < ProgressFill::EIGHTHS || fill > ProgressFill::STICKS) {
    return;
  }

  auto text = GraphemeText::from(mode == PrimitiveGlyphs::ASCII ? " #" : fillRamp(fill), policy).value();
  const auto incompatible = std::ranges::any_of(text.graphemes(), [](const Grapheme &part) {
    return part.cells != 1 || part.display != TextDisplay::PRINTABLE;
  });

  if (incompatible) {
    text = GraphemeText::from(" #", policy).value();
  }

  result.reserve(text.graphemes().size());

  for (const auto &part : text.graphemes()) {
    result.push_back(
      GraphemeText::from(text.bytes().substr(part.byte_begin, part.byte_end - part.byte_begin), policy).value());
  }
}

using GlyphSources = std::array<std::string_view, 6>;
constexpr GlyphSources ASCII_FRAME{"+", "+", "+", "+", "-", "|"};
constexpr std::size_t MAX_CUSTOM_GLYPH_BYTES = 64;

GlyphSources customSources(const FrameGlyphs &custom) noexcept {
  return {custom.topLeft, custom.topRight, custom.bottomLeft, custom.bottomRight, custom.horizontal, custom.vertical};
}

GlyphSources patternSources(FramePattern pattern) noexcept {
  switch (pattern) {
  case FramePattern::SINGLE:
    return {"\xe2\x94\x8c", "\xe2\x94\x90", "\xe2\x94\x94", "\xe2\x94\x98", "\xe2\x94\x80", "\xe2\x94\x82"};
  case FramePattern::ROUNDED:
    return {"\xe2\x95\xad", "\xe2\x95\xae", "\xe2\x95\xb0", "\xe2\x95\xaf", "\xe2\x94\x80", "\xe2\x94\x82"};
  case FramePattern::DOUBLE:
    return {"\xe2\x95\x94", "\xe2\x95\x97", "\xe2\x95\x9a", "\xe2\x95\x9d", "\xe2\x95\x90", "\xe2\x95\x91"};
  case FramePattern::HEAVY:
    return {"\xe2\x94\x8f", "\xe2\x94\x93", "\xe2\x94\x97", "\xe2\x94\x9b", "\xe2\x94\x81", "\xe2\x94\x83"};
  case FramePattern::ASCII:
    return ASCII_FRAME;
  }

  return {};
}

LinearOptions frameLayout(FrameSides sides) {
  LinearOptions options;

  options.padding = sides.insets();

  return options;
}

ComputedStyle defaults(ControlStyle style) {
  ComputedStyle result;

  result.normal = style.normal;
  result.focused = style.focused;
  result.disabled = style.disabled;

  return result;
}

std::expected<void, TreeError> submitGlyph(PaintContext &context, CellPoint origin, const GraphemeText &text,
                                           CellRect clip, CellStyle style) {
  const RenderCommand command = TextCommand{origin, text, clip, style};

  return context.submit(std::span(&command, 1));
}

struct TitlePlacement {
  std::int32_t start{};
  std::int32_t width{};
  std::int32_t titleWidth{};
};

struct Interval {
  std::int32_t begin{};
  std::int32_t end{};
};

Interval horizontalIntersection(CellRect rect, std::int32_t y, Interval extent) noexcept {
  if (y < rect.origin().y || y >= static_cast<std::int64_t>(rect.origin().y) + rect.size().height) {
    return {};
  }

  const auto begin = std::max(extent.begin, rect.origin().x);
  const auto end = static_cast<std::int32_t>(
    std::min<std::int64_t>(extent.end, static_cast<std::int64_t>(rect.origin().x) + rect.size().width));

  return {begin, std::max(begin, end)};
}

std::array<Interval, 2> horizontalExclusions(std::span<const CellRect> exclusions, std::int32_t y,
                                             Interval extent) noexcept {
  std::array<Interval, 2> result;

  for (std::size_t index = 0; index < exclusions.size(); ++index) {
    result[index] = horizontalIntersection(exclusions[index], y, extent);
  }

  if (result[1].begin < result[0].begin) {
    std::swap(result[0], result[1]);
  }

  return result;
}

TitlePlacement titlePlacement(const detail::PreparedFrameText &text, const FrameOptions &options, CellSize size,
                              std::span<const CellRect> exclusions, std::int32_t titleInset) noexcept {
  if (!options.sides.top || size.width <= 0 || size.height <= 0 || text.title.bytes().empty()) {
    return {};
  }

  const auto start = std::min(options.sides.left ? 1 : 0, size.width);
  const auto end = std::max(start, size.width - (options.sides.right ? 1 : 0));
  const auto excluded = horizontalExclusions(exclusions, 0, {start, end});
  Interval best{start, start};
  auto next = start;

  // At most two track intervals create at most three free runs. Prefer the first largest run.
  for (const auto interval : excluded) {
    const auto stop = std::clamp(interval.begin, next, end);

    if (stop - next > best.end - best.begin) {
      best = {next, stop};
    }

    next = std::clamp(std::max(next, interval.end), start, end);
  }

  if (end - next > best.end - best.begin) {
    best = {next, end};
  }

  // Dialog title spacing reduces only the title run; these cells still paint horizontal strokes.
  const auto inset = std::min(std::max(0, titleInset), (best.end - best.begin) / 2);

  best.begin += inset;
  best.end -= inset;

  const auto available = best.end - best.begin;
  const auto ends = text.prefix.measure() + text.suffix.measure();

  if (ends > available) {
    return {};
  }

  const auto titleWidth = text.title.clipPrefix(available - ends).cells;

  if (titleWidth == 0) {
    return {};
  }

  const auto visible = ends + titleWidth;
  const auto spare = available - visible;
  const auto offset = options.titleAlignment == FrameTitleAlignment::END      ? spare
                      : options.titleAlignment == FrameTitleAlignment::CENTER ? spare / 2
                                                                              : 0;

  return {best.begin + offset, visible, titleWidth};
}

std::uint64_t excludedHorizontal(std::int32_t y, Interval extent, std::span<const CellRect> exclusions) noexcept {
  const auto intervals = horizontalExclusions(exclusions, y, extent);
  const auto overlap =
    std::max(0, std::min(intervals[0].end, intervals[1].end) - std::max(intervals[0].begin, intervals[1].begin));

  return static_cast<std::uint64_t>(intervals[0].end - intervals[0].begin) +
         static_cast<std::uint64_t>(intervals[1].end - intervals[1].begin) - overlap;
}

std::uint64_t perimeterCells(FrameSides sides, CellSize size, std::span<const CellRect> exclusions) noexcept {
  if (size.width <= 0 || size.height <= 0) {
    return 0;
  }

  const auto horizontalRows = (sides.top ? 1 : 0) + (sides.bottom && (!sides.top || size.height > 1) ? 1 : 0);
  const auto verticalColumns = (sides.left ? 1 : 0) + (sides.right && (!sides.left || size.width > 1) ? 1 : 0);

  auto cells = static_cast<std::uint64_t>(horizontalRows) * size.width +
               static_cast<std::uint64_t>(verticalColumns) * (size.height - horizontalRows);

  if (sides.top) {
    cells -= excludedHorizontal(0, {0, size.width}, exclusions);
  }

  if (sides.bottom && (!sides.top || size.height > 1)) {
    cells -= excludedHorizontal(size.height - 1, {0, size.width}, exclusions);
  }

  std::array<CellRect, 2> transposed;

  for (std::size_t index = 0; index < exclusions.size(); ++index) {
    // Swapping axes preserves validity and makes the same bounded union calculation reusable.
    transposed[index] = *CellRect::from({exclusions[index].origin().y, exclusions[index].origin().x},
                                        {exclusions[index].size().height, exclusions[index].size().width});
  }

  const auto verticalExclusions = std::span(transposed).first(exclusions.size());
  const Interval vertical{sides.top ? 1 : 0, size.height - (sides.bottom ? 1 : 0)};

  if (vertical.end > vertical.begin) {
    if (sides.left) {
      cells -= excludedHorizontal(0, vertical, verticalExclusions);
    }

    if (sides.right && (!sides.left || size.width > 1)) {
      cells -= excludedHorizontal(size.width - 1, vertical, verticalExclusions);
    }
  }

  return cells;
}

// The path includes title/exclusion/absent-side gaps, keeping animation stationary across updates.
bool frameProgressActive(const ProgressState &progress, CellSize size, CellPoint point) noexcept {
  if (progress.mode == ProgressMode::HIDDEN) {
    return false;
  }

  const auto width = static_cast<std::uint64_t>(size.width);
  const auto height = static_cast<std::uint64_t>(size.height);
  const auto x = static_cast<std::uint64_t>(point.x);
  const auto y = static_cast<std::uint64_t>(point.y);

  if (width == 1) {
    return progressCellActive(progress, y, height);
  }

  if (height == 1) {
    return progressCellActive(progress, x, width);
  }

  const auto count = 2 * width + 2 * height - 4;
  std::uint64_t position{};

  if (point.y == 0) {
    position = x;
  } else if (point.x == size.width - 1) {
    position = width - 1 + y;
  } else if (point.y == size.height - 1) {
    position = width + height - 2 + width - 1 - x;
  } else {
    position = 2 * width + height - 3 + height - 1 - y;
  }

  return progressCellActive(progress, position, count);
}

CellStyle frameProgressStyle(CellStyle line, const FrameOptions &options, CellSize size, CellPoint point) noexcept {
  if (!frameProgressActive(options.progress, size, point)) {
    return line;
  }

  if (!options.progressStyle) {
    line.bold = true;

    return line;
  }

  const auto &active = *options.progressStyle;

  if (active.foreground) {
    line.foreground = active.foreground;
  }

  if (active.background) {
    line.background = active.background;
  }

  line.bold = active.bold;
  line.italic = active.italic;
  line.underline = active.underline;

  return line;
}
} // namespace

namespace detail {
std::expected<PreparedFrameText, TreeError> prepareFrameText(WidthPolicy policy, const FrameOptions &options) {
  const auto valid = Border::validateFrame(options);

  if (!valid) {
    return std::unexpected(valid.error());
  }

  const auto sources =
    options.customGlyphs ? customSources(*options.customGlyphs)
    : options.border.glyphs == PrimitiveGlyphs::ASCII || options.border.glyphSelection.profile == GlyphProfile::ASCII
      ? ASCII_FRAME
      : patternSources(options.pattern);
  auto compile = [&](std::size_t index) -> std::expected<GraphemeText, TreeError> {
    auto text = GraphemeText::from(sources[index], policy);

    if (!text) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }

    const bool singleCell = text->graphemes().size() == 1 && text->measure() == 1 &&
                            text->graphemes().front().display == TextDisplay::PRINTABLE;

    if (singleCell) {
      return std::move(*text);
    }

    if (options.customGlyphs) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }

    text = GraphemeText::from(ASCII_FRAME[index], policy);

    return text ? std::expected<GraphemeText, TreeError>(std::move(*text))
                : std::unexpected(TreeError::INVALID_ARGUMENT);
  };
  std::array compiled{compile(0), compile(1), compile(2), compile(3), compile(4), compile(5)};

  for (const auto &text : compiled) {
    if (!text) {
      return std::unexpected(text.error());
    }
  }

  TextLimits limits;

  limits.max_input_bytes = options.maxTitleBytes;

  auto title = GraphemeText::from(options.title, policy, limits);

  if (!title) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  std::optional<CustomTitleDecoration> profileEnds;

  if (!options.customTitleDecoration && options.titleDecoration == TitleDecoration::PROFILE &&
      options.border.glyphSelection.profile != GlyphProfile::DEFAULT) {
    auto prepared = profileTitleEnds(options.border.glyphSelection, policy);

    if (!prepared) {
      return std::unexpected(prepared.error());
    }

    profileEnds.emplace(*prepared);
  }

  const auto ends = [&]() -> std::array<std::string_view, 2> {
    if (options.customTitleDecoration) {
      return {options.customTitleDecoration->prefix, options.customTitleDecoration->suffix};
    }

    if (profileEnds) {
      return {profileEnds->prefix, profileEnds->suffix};
    }

    switch (options.titleDecoration) {
    case TitleDecoration::SPACED:
      return {" ", " "};
    case TitleDecoration::SQUARE:
      return {"[ ", " ]"};
    case TitleDecoration::ANGLE:
      return {"< ", " >"};
    case TitleDecoration::ROUND:
      return {"( ", " )"};
    default:
      return {"", ""};
    }
  }();
  const auto compileEnd = [&](std::string_view source) -> std::expected<GraphemeText, TreeError> {
    TextLimits endLimits;
    endLimits.max_input_bytes = MAX_FRAME_TITLE_END_BYTES;

    auto result = GraphemeText::from(source, policy, endLimits);

    if (!result || result->measure() > MAX_FRAME_TITLE_END_CELLS ||
        !std::ranges::all_of(result->graphemes(), [](const auto &grapheme) {
          return grapheme.cells == 1 && grapheme.display == TextDisplay::PRINTABLE;
        })) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }

    return std::move(*result);
  };
  auto prefix = compileEnd(ends[0]);
  auto suffix = compileEnd(ends[1]);

  if (!prefix || !suffix) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  return PreparedFrameText{{std::move(*compiled[0]), std::move(*compiled[1]), std::move(*compiled[2]),
                            std::move(*compiled[3]), std::move(*compiled[4]), std::move(*compiled[5])},
                           std::move(*title),
                           std::move(*prefix),
                           std::move(*suffix)};
}

std::uint64_t framePaintWork(const PreparedFrameText &text, const FrameOptions &options, CellSize size,
                             std::span<const CellRect> exclusions, std::int32_t titleInset) noexcept {
  if (exclusions.size() > 2 || titleInset < 0) {
    return std::numeric_limits<std::uint64_t>::max();
  }

  const auto placement = titlePlacement(text, options, size, exclusions, titleInset);
  auto work = perimeterCells(options.sides, size, exclusions);

  if (placement.width > 0) {
    // TextCommand borrows the complete source, so even its clipped tail consumes renderer work.
    work -= placement.width;
    work += text.title.bytes().size();
    work += text.title.graphemes().size();
    work += text.prefix.bytes().size() + text.prefix.graphemes().size();
    work += text.suffix.bytes().size() + text.suffix.graphemes().size();
  }

  return work;
}

std::expected<void, TreeError> paintFrame(PaintContext &context, const PreparedFrameText &text,
                                          const FrameOptions &options, CellRect bounds, CellStyle style,
                                          std::span<const CellRect> exclusions, FrameAppearance appearance,
                                          std::int32_t titleInset) {
  const auto [width, height] = bounds.size();

  if (bounds.empty()) {
    return {};
  }

  if (exclusions.size() > 2 || titleInset < 0) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  if (framePaintWork(text, options, bounds.size(), exclusions, titleInset) > options.border.maxPaintCells) {
    return std::unexpected(TreeError::WOULD_BLOCK);
  }

  if (!options.progress.valid()) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  const auto placement = titlePlacement(text, options, bounds.size(), exclusions, titleInset);
  const auto sides = options.sides;
  auto draw = [&](std::int32_t x, std::int32_t y, std::size_t index) {
    for (const auto excluded : exclusions) {
      if (excluded.contains({x, y})) {
        return std::expected<void, TreeError>{};
      }
    }

    const auto lineStyle = frameProgressStyle(appearance.line.value_or(style), options, bounds.size(), {x, y});

    return submitGlyph(context, {x, y}, text.glyphs[index], bounds, lineStyle);
  };
  auto row = [&](std::int32_t y, bool top) -> std::expected<void, TreeError> {
    for (std::int32_t x = 0; x < width;) {
      if (top && x >= placement.start && x - placement.start < placement.width) {
        x = placement.start + placement.width;

        continue;
      }

      auto next = x;

      for (const auto excluded : exclusions) {
        if (excluded.contains({x, y})) {
          next = std::max(next, excluded.right());
        }
      }

      if (next > x) {
        x = next;

        continue;
      }

      const auto index = x == 0 && sides.left ? (top ? 0u : 2u) : x == width - 1 && sides.right ? (top ? 1u : 3u) : 4u;
      const auto result = draw(x, y, index);

      if (!result) {
        return result;
      }

      ++x;
    }

    return {};
  };

  if (sides.top) {
    const auto result = row(0, true);

    if (!result) {
      return result;
    }
  }

  if (sides.bottom && (!sides.top || height > 1)) {
    const auto result = row(height - 1, false);

    if (!result) {
      return result;
    }
  }

  const auto firstRow = sides.top ? 1 : 0;
  const auto lastRow = std::max(firstRow, height - (sides.bottom ? 1 : 0));

  auto column = [&](std::int32_t x) -> std::expected<void, TreeError> {
    for (auto y = firstRow; y < lastRow;) {
      auto next = y;

      for (const auto excluded : exclusions) {
        if (excluded.contains({x, y})) {
          next = std::max(next, excluded.bottom());
        }
      }

      if (next > y) {
        y = next;

        continue;
      }

      const auto result = draw(x, y, 5);

      if (!result) {
        return result;
      }

      ++y;
    }

    return {};
  };

  if (sides.left) {
    const auto result = column(0);

    if (!result) {
      return result;
    }
  }

  if (sides.right && (!sides.left || width > 1)) {
    const auto result = column(width - 1);

    if (!result) {
      return result;
    }
  }

  if (placement.width > 0) {
    const auto titleStart = placement.start + text.prefix.measure();
    const auto clip = CellRect::from({titleStart, 0}, {placement.titleWidth, 1});

    if (!clip) {
      return std::unexpected(TreeError::INVALID_GEOMETRY);
    }

    if (!text.prefix.bytes().empty()) {
      const auto painted =
        submitGlyph(context, {placement.start, 0}, text.prefix, bounds, appearance.ends.value_or(style));

      if (!painted) {
        return painted;
      }
    }

    const auto painted = submitGlyph(context, {titleStart, 0}, text.title, *clip, appearance.title.value_or(style));

    if (!painted) {
      return painted;
    }

    if (!text.suffix.bytes().empty()) {
      return submitGlyph(context, {titleStart + placement.titleWidth, 0}, text.suffix, bounds,
                         appearance.ends.value_or(style));
    }
  }

  return {};
}
} // namespace detail

Border::Border(WidthPolicy width, BorderOptions options, ControlStyle style, SizePolicy policy)
    : Border(width, FrameOptions{options}, style, policy, std::in_place) {
}

Border::Border(WidthPolicy width, FrameOptions options, ControlStyle style, SizePolicy policy, std::in_place_t)
    : SizedWidget(policy), layout_(frameLayout(options.sides)), options_(std::move(options)), style_(style) {
  auto prepared = detail::prepareFrameText(width, options_);

  if (prepared) {
    text_.emplace(std::move(*prepared));
  } else {
    preparationError_ = prepared.error();
  }
}

std::expected<void, TreeError> Border::validate(BorderOptions options) {
  if (!validGlyphs(options.glyphs) || options.maxPaintCells == 0 ||
      !detail::validGlyphSelection(options.glyphSelection)) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  return {};
}

std::expected<void, TreeError> Border::validateFrame(const FrameOptions &options) noexcept {
  if (!options.progress.valid()) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  if (!validGlyphs(options.border.glyphs) || options.border.maxPaintCells == 0 || options.maxTitleBytes == 0 ||
      options.title.size() > options.maxTitleBytes ||
      (options.titleAlignment != FrameTitleAlignment::START && options.titleAlignment != FrameTitleAlignment::CENTER &&
       options.titleAlignment != FrameTitleAlignment::END) ||
      patternSources(options.pattern)[0].empty() || options.titleDecoration < TitleDecoration::NONE ||
      options.titleDecoration > TitleDecoration::PROFILE ||
      !detail::validGlyphSelection(options.border.glyphSelection) ||
      (options.customTitleDecoration && (options.customTitleDecoration->prefix.size() > MAX_FRAME_TITLE_END_BYTES ||
                                         options.customTitleDecoration->suffix.size() > MAX_FRAME_TITLE_END_BYTES))) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  if (options.customGlyphs) {
    for (const auto source : customSources(*options.customGlyphs)) {
      if (source.empty() || source.size() > MAX_CUSTOM_GLYPH_BYTES) {
        return std::unexpected(TreeError::INVALID_ARGUMENT);
      }
    }
  }

  return {};
}

std::expected<void, TreeError> Border::preparation() const noexcept {
  return preparationError_ ? std::unexpected(*preparationError_) : std::expected<void, TreeError>{};
}

std::expected<CellSize, TreeError> Border::measure(CellSize) {
  const auto valid = preparation();
  const auto padding = options_.sides.insets();

  return valid
           ? std::expected<CellSize, TreeError>(CellSize{padding.left + padding.right, padding.top + padding.bottom})
           : std::unexpected(valid.error());
}

std::expected<CellSize, TreeError> Border::childAvailable(CellSize available) const {
  return layout_.childAvailable(available);
}

std::expected<std::vector<CellRect>, TreeError> Border::arrangeChildren(std::span<const MeasuredChild> children,
                                                                        CellSize available) const {
  return layout_.arrangeChildren(children, available);
}

std::expected<CellSize, TreeError> Border::measureChildren(std::span<const MeasuredChild> children) const {
  auto result = layout_.measureChildren(children);

  if (result && computedStyle()) {
    result->width = std::max(result->width, computedStyle()->minWidth);
  }

  return result;
}

std::expected<void, TreeError> Border::arrange(CellRect local) {
  const auto bounds = CellRect::from({}, local.size());

  if (!bounds) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  bounds_ = *bounds;

  return {};
}

std::expected<CellRect, TreeError> Border::childClip(CellSize available) const {
  const auto size = available.normalized();
  const auto padding = options_.sides.insets();
  const auto clip = CellRect::from(
    {std::min(padding.left, size.width), std::min(padding.top, size.height)},
    {std::max(0, size.width - padding.left - padding.right), std::max(0, size.height - padding.top - padding.bottom)});

  return clip ? std::expected<CellRect, TreeError>(*clip) : std::unexpected(TreeError::INVALID_GEOMETRY);
}

std::expected<void, TreeError> Border::paint(PaintContext &context) {
  return paintReservedTitle(context, {}, 0);
}

std::expected<void, TreeError> Border::paintReservedTitle(PaintContext &context, std::span<const CellRect> exclusions,
                                                          std::int32_t titleInset) {
  const auto valid = preparation();

  if (!valid) {
    return valid;
  }

  std::optional<ComputedStyle> manualStyle;
  if (!computedStyle()) {
    manualStyle.emplace(styleDefaults());
  }
  const auto resolved =
    computedStyle() ? detail::ComputedStyleView(*computedStyle()) : detail::ComputedStyleView(*manualStyle);
  const auto style = !enabled_ ? resolved.disabled : focused_ ? resolved.focused : resolved.normal;

  const auto index = !enabled_ ? 2 : focused_ ? 1 : 0;
  const auto *profile = glyphProfiles_ ? glyphProfiles_->states[index].get() : nullptr;
  const auto &text = profile && profile->frame ? *profile->frame : *text_;

  return detail::paintFrame(context, text, options_, bounds_, style, exclusions,
                            resolved.frame[!enabled_  ? 2
                                           : focused_ ? 1
                                                      : 0],
                            titleInset);
}

ComputedStyle Border::styleDefaults() const {
  return defaults(style_);
}

Gauge::Gauge(double value, WidthPolicy width, GaugeOptions options, ControlStyle style, SizePolicy policy)
    : SizedWidget(policy), value_(value), options_(options), style_(style),
      glyph_(glyph("\xe2\x96\x88", "#", width, options.glyphs)) {
  prepareFillRamp(ramp_, options.fill, options.glyphs, width);
}

std::expected<void, TreeError> Gauge::validate(double value, GaugeOptions options) {
  if (!std::isfinite(value) || !std::isfinite(options.minimum) || !std::isfinite(options.maximum) ||
      options.minimum >= options.maximum || !std::isfinite(options.maximum - options.minimum) ||
      value < options.minimum || value > options.maximum || options.preferredWidth < 0 || options.maxPaintCells == 0 ||
      !validGlyphs(options.glyphs) || options.fill < ProgressFill::SOLID || options.fill > ProgressFill::STICKS) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  return {};
}

std::expected<CellSize, TreeError> Gauge::measure(CellSize) {
  const auto valid = validate(value_, options_);

  return valid ? std::expected<CellSize, TreeError>(CellSize{options_.preferredWidth, 1})
               : std::unexpected(valid.error());
}

std::expected<void, TreeError> Gauge::arrange(CellRect local) {
  const auto bounds = CellRect::from({}, local.size());

  if (!bounds) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  bounds_ = *bounds;

  return {};
}

std::expected<void, TreeError> Gauge::paint(PaintContext &context) {
  const auto valid = validate(value_, options_);

  if (!valid) {
    return valid;
  }

  const auto [width, height] = bounds_.size();

  if (static_cast<std::uint64_t>(width) * height > options_.maxPaintCells) {
    return std::unexpected(TreeError::WOULD_BLOCK);
  }

  if (bounds_.empty()) {
    return {};
  }

  std::optional<ComputedStyle> manualStyle;
  if (!computedStyle()) {
    manualStyle.emplace(styleDefaults());
  }
  const auto resolved =
    computedStyle() ? detail::ComputedStyleView(*computedStyle()) : detail::ComputedStyleView(*manualStyle);
  const auto style = enabled_ ? resolved.normal : resolved.disabled;
  const RenderCommand background = FillCommand{bounds_, bounds_, style};
  auto result = context.submit(std::span(&background, 1));

  if (!result) {
    return result;
  }

  const auto fraction = (value_ - options_.minimum) / (options_.maximum - options_.minimum);
  const auto filled =
    static_cast<std::int32_t>(std::clamp(std::floor(fraction * width), 0.0, static_cast<double>(width)));

  for (std::int32_t y = 0; y < height; ++y) {
    const auto columns = ramp_.empty() ? filled : width;

    for (std::int32_t x = 0; x < columns; ++x) {
      const auto step =
        ramp_.empty() ? 0 : *progressFillIndex(fraction, width, static_cast<std::uint32_t>(ramp_.size() - 1), x);
      const auto &symbol = ramp_.empty() ? glyph_ : ramp_[step];
      const auto tone = enabled_ && !ramp_.empty() && step == 0 ? resolved.disabled : style;

      result = submitGlyph(context, {x, y}, symbol, bounds_, tone);

      if (!result) {
        return result;
      }
    }
  }

  return {};
}

ComputedStyle Gauge::styleDefaults() const {
  return defaults(style_);
}

double Gauge::value() const noexcept {
  return value_;
}

std::expected<void, TreeError> Gauge::display(double value) {
  const auto valid = validate(value, options_);

  if (!valid) {
    return valid;
  }

  value_ = value;

  return {};
}

std::expected<void, TreeError> setGaugeValue(WidgetTree &tree, Node<Gauge> node, double value) {
  std::expected<void, TreeError> result;
  const auto edited = tree.edit(node, [&](Gauge &gauge) {
    result = Gauge::validate(value, gauge.options_);

    if (!result || gauge.value_ == value) {
      return;
    }

    result = tree.invalidate(node, Invalidation::PAINT);

    if (result) {
      gauge.value_ = value;
    }
  });

  return edited ? result : edited;
}

std::expected<void, TreeError> adjustGaugeValue(WidgetTree &tree, Node<Gauge> node, double delta) {
  std::expected<void, TreeError> result;
  const auto edited = tree.edit(node, [&](Gauge &gauge) {
    const auto value = gauge.value_ + delta;
    result = Gauge::validate(value, gauge.options_);

    if (!result || gauge.value_ == value) {
      return;
    }

    result = tree.invalidate(node, Invalidation::PAINT);

    if (result) {
      gauge.value_ = value;
    }
  });

  return edited ? result : edited;
}

std::expected<void, TreeError> syncBorder(WidgetTree &tree, Node<Border> node) {
  return syncBorder(tree, node, {});
}

std::expected<void, TreeError> setBorderProgress(WidgetTree &tree, Node<Border> node, ProgressState progress) {
  std::expected<void, TreeError> result;

  const auto edited = tree.edit(node, [&](Border &border) {
    if (!progress.valid()) {
      result = std::unexpected(TreeError::INVALID_ARGUMENT);

      return;
    }

    if (border.options_.progress == progress) {
      return;
    }

    result = tree.invalidate(node, Invalidation::PAINT);

    if (result) {
      border.options_.progress = progress;
    }
  });

  return edited ? result : edited;
}

std::expected<void, TreeError> setBorderTitle(WidgetTree &tree, Node<Border> node, const GraphemeText &title) try {
  std::expected<void, TreeError> result;
  auto edited = tree.edit(node, [&](Border &border) {
    // WidgetTree::edit translates arbitrary callback exceptions to CALLBACK_FAILED.
    // Keep checked preparation failures inside this adapter so allocation retains NO_MEMORY.
    try {
      if (!border.text_ || title.policy() != border.text_->title.policy()) {
        result = std::unexpected(TreeError::INVALID_ARGUMENT);

        return;
      }
      if (title.bytes() == border.options_.title) {
        return;
      }

      auto candidate = border.options_;

      candidate.title = title.bytes();

      auto prepared = detail::prepareFrameText(title.policy(), candidate);
      if (!prepared) {
        result = std::unexpected(prepared.error());

        return;
      }

      result = tree.invalidate(node, Invalidation::PAINT);
      if (result) {
        // All fallible preparation is complete. The old title remains alive through publication.
        static_assert(std::is_nothrow_move_assignable_v<detail::PreparedFrameText>);
        border.options_.title.swap(candidate.title);
        *border.text_ = std::move(*prepared);
      }
    } catch (const std::bad_alloc &) {
      result = std::unexpected(TreeError::NO_MEMORY);
    } catch (const std::length_error &) {
      result = std::unexpected(TreeError::NODE_LIMIT);
    } catch (...) {
      result = std::unexpected(TreeError::CALLBACK_FAILED);
    }
  });

  return edited ? result : edited;
} catch (const std::bad_alloc &) {
  return std::unexpected(TreeError::NO_MEMORY);
} catch (const std::length_error &) {
  return std::unexpected(TreeError::NODE_LIMIT);
} catch (...) {
  return std::unexpected(TreeError::CALLBACK_FAILED);
}

std::expected<void, TreeError> syncBorder(WidgetTree &tree, Node<Border> node, Node<Widget> focused) {
  const auto eligible = tree.inputEligible(node);

  if (!eligible) {
    return std::unexpected(eligible.error());
  }

  bool projected{};

  if (focused != Node<Widget>{}) {
    const auto contains = tree.contains(node, focused);

    if (!contains) {
      return std::unexpected(contains.error());
    }

    projected = *eligible && *contains;
  }

  std::expected<void, TreeError> result;
  const auto edited = tree.edit(node, [&](Border &border) {
    if (border.enabled_ == *eligible && border.focused_ == projected) {
      return;
    }

    result = tree.invalidate(node, Invalidation::PAINT);

    if (result) {
      border.enabled_ = *eligible;
      border.focused_ = projected;
    }
  });

  return edited ? result : edited;
}

std::expected<void, TreeError> syncGauge(WidgetTree &tree, Node<Gauge> node) {
  const auto eligible = tree.inputEligible(node);

  if (!eligible) {
    return std::unexpected(eligible.error());
  }

  std::expected<void, TreeError> result;
  const auto edited = tree.edit(node, [&](Gauge &gauge) {
    if (gauge.enabled_ == *eligible) {
      return;
    }

    result = tree.invalidate(node, Invalidation::PAINT);

    if (result) {
      gauge.enabled_ = *eligible;
    }
  });

  return edited ? result : edited;
}
} // namespace portals
