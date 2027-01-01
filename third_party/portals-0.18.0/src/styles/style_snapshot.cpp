// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/style_types.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace portals {
namespace {
constexpr std::array<FrameAppearance, 6> EMPTY_FRAME{};
constexpr std::array<ScrollbarAppearance, 6> EMPTY_SCROLLBAR{};
constexpr std::array<GlyphAppearance, 6> EMPTY_GLYPHS{};

// Hash semantic values, including optional presence; object padding is not presentation.
struct StyleHash {
  std::size_t value{};

  template <class T> void add(T input) noexcept {
    value ^= static_cast<std::size_t>(input) + static_cast<std::size_t>(0x9e3779b9U) + (value << 6) + (value >> 2);
  }

  template <class T> void add(const std::optional<T> &input) noexcept {
    add(input.has_value());
    if (input) {
      add(*input);
    }
  }

  template <class T, std::size_t N> void add(const std::array<T, N> &input) noexcept {
    for (const auto &part : input) {
      add(part);
    }
  }

  void add(const RgbColor &input) noexcept {
    add(input.red);
    add(input.green);
    add(input.blue);
  }

  void add(const CellStyle &input) noexcept {
    add(input.foreground);
    add(input.background);
    add(input.bold);
    add(input.italic);
    add(input.underline);
  }

  void add(const FrameAppearance &input) noexcept {
    add(input.line);
    add(input.title);
    add(input.ends);
  }

  void add(const ScrollbarAppearance &input) noexcept {
    add(input.track);
    add(input.thumb);
    add(input.ends);
    add(input.corner);
    add(input.arrows);
    add(input.trackPattern);
    add(input.thumbPattern);
    add(input.arrowPattern);
  }

  void add(const ScrollbarThumbAppearance &input) noexcept {
    add(input.start);
    add(input.body);
    add(input.end);
    add(input.single);
  }

  void add(const SliderAppearance &input) noexcept {
    add(input.track);
    add(input.fill);
    add(input.thumb);
  }

  void add(const GlyphAppearance &input) noexcept {
    add(input.profile);
    add(input.fallback);
  }

  void add(const StyleAxisSize &input) noexcept {
    add(input.mode);
    add(input.extent);
    add(input.weight);
  }

  void add(const ShadowStyle &input) noexcept {
    add(input.mode);
    add(input.offset.x);
    add(input.offset.y);
    add(input.color);
    add(input.opacity);
  }

  void add(const ShadowTexture &input) noexcept {
    add(input.builtin());
    for (const auto rows : {input.unicodeRows(), input.asciiRows()}) {
      add(rows.size());
      for (const auto &row : rows) {
        add(row.size());
        for (const unsigned char byte : row) {
          add(byte);
        }
      }
    }
  }

  void add(const StyleSizing &input) noexcept {
    add(input.width);
    add(input.height);
    add(input.maxWidth);
    add(input.minHeight);
    add(input.maxHeight);
  }

  void add(const std::shared_ptr<const detail::ScrollbarGlyphLiteral> &input) noexcept {
    add(static_cast<bool>(input));
    if (input) {
      for (const unsigned char byte : input->text) {
        add(byte);
      }
    }
  }
};

std::size_t hashStyle(detail::ComputedStyleView input) noexcept {
  StyleHash hash;
  hash.add(input.normal);
  hash.add(input.focused);
  hash.add(input.disabled);
  hash.add(input.selected);
  hash.add(input.header);
  hash.add(input.caret);
  hash.add(input.minWidth);
  hash.add(input.sizing != nullptr);
  if (input.sizing) {
    hash.add(*input.sizing);
  }
  hash.add(input.shadow != nullptr);
  if (input.shadow) {
    hash.add(*input.shadow);
  }
  hash.add(input.shadowTexture);
  hash.add(input.frame);
  hash.add(input.scrollbar);
  hash.add(input.scrollbarThumbSegments != nullptr);
  if (input.scrollbarThumbSegments) {
    hash.add(*input.scrollbarThumbSegments);
  }
  hash.add(input.sliderParts != nullptr);
  if (input.sliderParts) {
    hash.add(*input.sliderParts);
  }
  hash.add(input.glyphs);
  hash.add(input.scrollbarGlyphs != nullptr);
  if (input.scrollbarGlyphs) {
    hash.add(*input.scrollbarGlyphs);
  }
  return hash.value;
}
} // namespace

namespace detail {
bool equalScrollbarGlyphs(const ScrollbarGlyphRefs &left, const ScrollbarGlyphRefs &right) noexcept {
  return std::ranges::equal(left, right, [](const auto &a, const auto &b) {
    return a == b || (a && b && *a == *b);
  });
}

bool equalScrollbarGlyphs(const ScrollbarGlyphStates &left, const ScrollbarGlyphStates &right) noexcept {
  return std::ranges::equal(left, right, [](const auto &a, const auto &b) {
    return equalScrollbarGlyphs(a, b);
  });
}

bool StyleGlyphBlock::operator==(const StyleGlyphBlock &other) const noexcept {
  const auto equalShadow = [&] {
    if (shadow.index() != other.shadow.index()) {
      return false;
    }
    if (const auto *plain = std::get_if<ShadowStyle>(&shadow)) {
      return *plain == std::get<ShadowStyle>(other.shadow);
    }
    if (const auto *paint = std::get_if<std::shared_ptr<const PreparedTexturedShadow>>(&shadow)) {
      const auto &right = std::get<std::shared_ptr<const PreparedTexturedShadow>>(other.shadow);
      return *paint == right || (*paint && right && **paint == *right);
    }
    return true;
  };
  return values == other.values && equalShadow() &&
         (literals == other.literals ||
          (literals && other.literals && equalScrollbarGlyphs(*literals, *other.literals))) &&
         (sizing == other.sizing || (sizing && other.sizing && *sizing == *other.sizing)) &&
         (sliderParts == other.sliderParts || (sliderParts && other.sliderParts && *sliderParts == *other.sliderParts));
}

std::size_t styleBlockHash(const StyleGlyphBlock &value) noexcept {
  StyleHash hash;
  hash.add(value.values);
  hash.add(value.shadow.index());
  if (const auto *plain = std::get_if<ShadowStyle>(&value.shadow)) {
    hash.add(*plain);
  } else if (const auto *paint = std::get_if<std::shared_ptr<const PreparedTexturedShadow>>(&value.shadow);
             paint && *paint) {
    hash.add((*paint)->appearance);
    hash.add((*paint)->source);
    hash.add((*paint)->z);
    hash.add((*paint)->selection.profile);
    hash.add((*paint)->selection.fallback);
    hash.add(static_cast<bool>((*paint)->tile));
    if ((*paint)->tile) {
      hash.add((*paint)->tile->policy().ambiguous);
      hash.add((*paint)->tile->policy().emoji);
      hash.add((*paint)->tile->policy().revision);
      for (const unsigned char byte : (*paint)->tile->text().bytes()) {
        hash.add(byte);
      }
    }
  }
  hash.add(static_cast<bool>(value.literals));
  if (value.literals) {
    hash.add(*value.literals);
  }
  hash.add(static_cast<bool>(value.sliderParts));
  if (value.sliderParts) {
    hash.add(*value.sliderParts);
  }
  hash.add(static_cast<bool>(value.sizing));
  if (value.sizing) {
    hash.add(*value.sizing);
  }
  return hash.value;
}

std::size_t styleBlockHash(const std::array<FrameAppearance, 6> &value) noexcept {
  StyleHash hash;
  hash.add(value);
  return hash.value;
}

std::size_t styleBlockHash(const std::array<ScrollbarAppearance, 6> &value) noexcept {
  StyleHash hash;
  hash.add(value);
  return hash.value;
}

std::size_t styleBlockHash(const std::array<ScrollbarThumbAppearance, 6> &value) noexcept {
  StyleHash hash;
  hash.add(value);
  return hash.value;
}

std::size_t styleBlockHash(const std::array<GlyphAppearance, 6> &value) noexcept {
  StyleHash hash;
  hash.add(value);
  return hash.value;
}
} // namespace detail

StyleSnapshot::StyleSnapshot(const ComputedStyle &value) : StyleSnapshot(PreparedTag{}, value, {}) {
  if (!value.shadow && !value.shadowTexture.empty()) {
    throw std::invalid_argument("A shadow texture requires shadow appearance");
  }

  if (value.frame != EMPTY_FRAME) {
    blocks_.frame = std::make_shared<const std::array<FrameAppearance, 6>>(value.frame);
  }

  if (value.scrollbar != EMPTY_SCROLLBAR) {
    blocks_.scrollbar = std::make_shared<const std::array<ScrollbarAppearance, 6>>(value.scrollbar);
  }

  if (value.scrollbarThumbSegments) {
    blocks_.thumb = std::make_shared<const std::array<ScrollbarThumbAppearance, 6>>(*value.scrollbarThumbSegments);
  }

  if (value.glyphs != EMPTY_GLYPHS || value.scrollbarGlyphs.has_value() || value.sizing || value.sliderParts ||
      value.shadow) {
    detail::StyleGlyphBlock glyphs{value.glyphs};
    const GlyphSelection selection{value.glyphs[0].profile.value_or(GlyphProfile::DEFAULT),
                                   value.glyphs[0].fallback.value_or(GlyphFallback::UNICODE_GLYPHS)};
    if (value.shadowPaint && value.shadow && value.shadowPaint->tile &&
        value.shadowPaint->appearance == *value.shadow && value.shadowPaint->source == value.shadowTexture &&
        value.shadowPaint->selection == selection) {
      glyphs.shadow = value.shadowPaint;
    } else if (value.shadow) {
      if (value.shadowTexture.empty()) {
        glyphs.shadow = *value.shadow;
      } else {
        const auto policy =
          value.shadowPaint && value.shadowPaint->tile ? value.shadowPaint->tile->policy() : WidthPolicy{};
        auto tile = value.shadowTexture.prepare(policy, selection);
        if (!tile) {
          if (tile.error() == ShadowTextureError::ALLOCATION_FAILURE) {
            throw std::bad_alloc();
          }
          throw std::invalid_argument("Invalid shadow texture");
        }
        glyphs.shadow =
          std::make_shared<const PreparedTexturedShadow>(*value.shadow, value.shadowTexture, *tile, 0, selection);
      }
    }
    if (value.scrollbarGlyphs.has_value()) {
      glyphs.literals = std::make_shared<const detail::ScrollbarGlyphStates>(*value.scrollbarGlyphs);
    }
    if (value.sizing) {
      glyphs.sizing = std::make_shared<const StyleSizing>(*value.sizing);
    }
    if (value.sliderParts) {
      glyphs.sliderParts = std::make_shared<const std::array<SliderAppearance, 6>>(*value.sliderParts);
    }
    blocks_.glyphs = std::make_shared<const detail::StyleGlyphBlock>(std::move(glyphs));
  }
}

StyleSnapshot::StyleSnapshot(PreparedTag, const ComputedStyle &value, detail::StyleSnapshotBlocks blocks) noexcept
    : normal(value.normal), focused(value.focused), disabled(value.disabled), selected(value.selected),
      header(value.header), caret(value.caret), minWidth(value.minWidth), blocks_(std::move(blocks)) {
}

const std::array<FrameAppearance, 6> &StyleSnapshot::frame() const noexcept {
  return blocks_.frame ? *blocks_.frame : EMPTY_FRAME;
}

const std::array<ScrollbarAppearance, 6> &StyleSnapshot::scrollbar() const noexcept {
  return blocks_.scrollbar ? *blocks_.scrollbar : EMPTY_SCROLLBAR;
}

const std::array<ScrollbarThumbAppearance, 6> *StyleSnapshot::scrollbarThumbSegments() const noexcept {
  return blocks_.thumb.get();
}

const std::array<SliderAppearance, 6> *StyleSnapshot::sliderParts() const noexcept {
  return blocks_.glyphs ? blocks_.glyphs->sliderParts.get() : nullptr;
}

const std::array<GlyphAppearance, 6> &StyleSnapshot::glyphs() const noexcept {
  return blocks_.glyphs ? blocks_.glyphs->values : EMPTY_GLYPHS;
}

const detail::ScrollbarGlyphStates *StyleSnapshot::scrollbarGlyphs() const noexcept {
  return blocks_.glyphs ? blocks_.glyphs->literals.get() : nullptr;
}

const StyleSizing *StyleSnapshot::sizing() const noexcept {
  return blocks_.glyphs ? blocks_.glyphs->sizing.get() : nullptr;
}

const ShadowStyle *StyleSnapshot::shadow() const noexcept {
  if (!blocks_.glyphs) {
    return nullptr;
  }
  if (const auto *plain = std::get_if<ShadowStyle>(&blocks_.glyphs->shadow)) {
    return plain;
  }
  const auto paint = texturedShadow();
  return paint ? &paint->appearance : nullptr;
}

std::shared_ptr<const PreparedTexturedShadow> StyleSnapshot::texturedShadow() const noexcept {
  if (blocks_.glyphs) {
    if (const auto *paint = std::get_if<std::shared_ptr<const PreparedTexturedShadow>>(&blocks_.glyphs->shadow)) {
      return *paint;
    }
  }
  return {};
}

bool StyleSnapshot::hasFrame() const noexcept {
  return static_cast<bool>(blocks_.frame);
}

bool StyleSnapshot::hasScrollbar() const noexcept {
  return static_cast<bool>(blocks_.scrollbar);
}

bool StyleSnapshot::hasThumbSegments() const noexcept {
  return static_cast<bool>(blocks_.thumb);
}

bool StyleSnapshot::hasGlyphs() const noexcept {
  return blocks_.glyphs && (blocks_.glyphs->values != EMPTY_GLYPHS || blocks_.glyphs->literals);
}

ComputedStyle StyleSnapshot::flatten() const noexcept {
  ComputedStyle result;
  result.normal = normal;
  result.focused = focused;
  result.disabled = disabled;
  result.selected = selected;
  result.header = header;
  result.caret = caret;
  result.minWidth = minWidth;
  if (const auto *effect = shadow()) {
    result.shadow = *effect;
  }
  result.shadowPaint = texturedShadow();
  if (result.shadowPaint) {
    result.shadowTexture = result.shadowPaint->source;
  }
  result.frame = frame();
  result.scrollbar = scrollbar();
  if (blocks_.thumb) {
    result.scrollbarThumbSegments = *blocks_.thumb;
  }
  if (const auto *parts = sliderParts()) {
    result.sliderParts = *parts;
  }
  result.glyphs = glyphs();
  if (const auto *literals = scrollbarGlyphs()) {
    result.scrollbarGlyphs = *literals;
  }
  if (const auto *constraints = sizing()) {
    result.sizing = *constraints;
  }
  return result;
}

bool StyleSnapshot::operator==(const ComputedStyle &other) const noexcept {
  return normal == other.normal && focused == other.focused && disabled == other.disabled &&
         selected == other.selected && header == other.header && caret == other.caret && minWidth == other.minWidth &&
         static_cast<bool>(shadow()) == other.shadow.has_value() && (!shadow() || *shadow() == *other.shadow) &&
         (texturedShadow() ? texturedShadow()->source : ShadowTexture{}) == other.shadowTexture &&
         frame() == other.frame && scrollbar() == other.scrollbar &&
         static_cast<bool>(blocks_.thumb) == other.scrollbarThumbSegments.has_value() &&
         (!blocks_.thumb || *blocks_.thumb == *other.scrollbarThumbSegments) && glyphs() == other.glyphs &&
         static_cast<bool>(scrollbarGlyphs()) == other.scrollbarGlyphs.has_value() &&
         (!other.scrollbarGlyphs || detail::equalScrollbarGlyphs(*scrollbarGlyphs(), *other.scrollbarGlyphs)) &&
         static_cast<bool>(sliderParts()) == other.sliderParts.has_value() &&
         (!sliderParts() || *sliderParts() == *other.sliderParts) &&
         static_cast<bool>(sizing()) == other.sizing.has_value() && (!sizing() || *sizing() == *other.sizing);
}

bool StyleSnapshot::operator==(const StyleSnapshot &other) const noexcept {
  return normal == other.normal && focused == other.focused && disabled == other.disabled &&
         selected == other.selected && header == other.header && caret == other.caret && minWidth == other.minWidth &&
         static_cast<bool>(shadow()) == static_cast<bool>(other.shadow()) &&
         (!shadow() || *shadow() == *other.shadow()) &&
         (texturedShadow() == other.texturedShadow() ||
          (texturedShadow() && other.texturedShadow() && *texturedShadow() == *other.texturedShadow())) &&
         frame() == other.frame() && scrollbar() == other.scrollbar() &&
         static_cast<bool>(blocks_.thumb) == static_cast<bool>(other.blocks_.thumb) &&
         (!blocks_.thumb || *blocks_.thumb == *other.blocks_.thumb) && glyphs() == other.glyphs() &&
         static_cast<bool>(scrollbarGlyphs()) == static_cast<bool>(other.scrollbarGlyphs()) &&
         (!scrollbarGlyphs() || detail::equalScrollbarGlyphs(*scrollbarGlyphs(), *other.scrollbarGlyphs())) &&
         static_cast<bool>(sliderParts()) == static_cast<bool>(other.sliderParts()) &&
         (!sliderParts() || *sliderParts() == *other.sliderParts()) &&
         static_cast<bool>(sizing()) == static_cast<bool>(other.sizing()) &&
         (!sizing() || *sizing() == *other.sizing());
}

bool ComputedStyle::operator==(const ComputedStyle &other) const noexcept {
  return normal == other.normal && focused == other.focused && disabled == other.disabled &&
         selected == other.selected && header == other.header && caret == other.caret && minWidth == other.minWidth &&
         frame == other.frame && scrollbar == other.scrollbar &&
         scrollbarThumbSegments == other.scrollbarThumbSegments && glyphs == other.glyphs &&
         scrollbarGlyphs.has_value() == other.scrollbarGlyphs.has_value() &&
         (!scrollbarGlyphs || detail::equalScrollbarGlyphs(*scrollbarGlyphs, *other.scrollbarGlyphs)) &&
         sizing == other.sizing && sliderParts == other.sliderParts && shadow == other.shadow &&
         shadowTexture == other.shadowTexture;
}

std::size_t StyleSnapshot::contentHash() const noexcept {
  return hashStyle(*this);
}

std::size_t StyleSnapshot::contentHash(const ComputedStyle &value) noexcept {
  return hashStyle(value);
}
} // namespace portals
