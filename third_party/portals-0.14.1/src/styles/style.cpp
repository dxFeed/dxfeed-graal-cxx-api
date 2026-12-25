// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0 AND MIT
// Portals implementation and test logic: BSL-1.0.
// Adapted Textual palette values: Copyright (c) 2021 Will McGugan, MIT.
// See vendor/textual/LICENSE and README.md for the retained notice and provenance.
#include "../widgets/glyph_profiles.hpp"
#include "style_roles.hpp"
#include "theme_receiver.hpp"
#include <portals/detail/layout_traversal.hpp>
#include <portals/detail/pss_parser.hpp>
#include <portals/style.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <optional>
#include <tuple>

namespace portals {
namespace {
// Owning layered staging must not retain references over a nested allocator mutation.
// The guard also rejects opt-in during legacy copies; sequential legacy replacement is preserved.
struct LayerMutationGuard {
  bool &staging;
  bool active;

  LayerMutationGuard(bool &value, bool enabled) : staging(value), active(enabled) {
    if (active) {
      staging = true;
    }
  }

  ~LayerMutationGuard() {
    if (active) {
      staging = false;
    }
  }
};

StyleError error(TreeError cause, std::string_view message) {
  return {cause, 1, 1, message};
}

// Ordered hash buckets keep allocation failures catchable with MSVC Debug iterator proxies.
// Lookup is logarithmic in live/staged values, followed by equality checks within a hash bucket.
template <class T> using StyleBlockIndex = std::multimap<std::size_t, std::shared_ptr<const T>>;

bool samePreparedShadow(const std::shared_ptr<const PreparedTexturedShadow> &left,
                        const std::shared_ptr<const PreparedTexturedShadow> &right) noexcept {
  return left == right || (left && right && *left == *right);
}

bool matchesPreparedStyle(const StyleSnapshot &snapshot, const ComputedStyle &next) noexcept {
  return snapshot == next && (!next.shadowPaint || samePreparedShadow(snapshot.texturedShadow(), next.shadowPaint));
}

template <class T> void seedStyleBlock(StyleBlockIndex<T> &index, const std::shared_ptr<const T> &value) {
  if (!value) {
    return;
  }

  const auto hash = detail::styleBlockHash(*value);
  const auto bucket = index.equal_range(hash);
  if (std::none_of(bucket.first, bucket.second, [&](const auto &entry) {
        return *entry.second == *value;
      })) {
    index.emplace(hash, value);
  }
}

template <class T> std::shared_ptr<const T> shareStyleBlock(StyleBlockIndex<T> &index, const T &value) {
  const auto hash = detail::styleBlockHash(value);
  const auto bucket = index.equal_range(hash);
  const auto found = std::find_if(bucket.first, bucket.second, [&](const auto &entry) {
    return *entry.second == value;
  });
  if (found != bucket.second) {
    return found->second;
  }

  auto shared = std::make_shared<const T>(value);
  index.emplace(hash, shared);
  return shared;
}

bool matches(const StyleSelector &selector, const StyleTarget &target, StyleState state, bool readOnly) {
  const auto bases = std::span(target.baseTypes).first(std::min(target.baseTypes.size(), MAX_STYLE_BASE_TYPES));

  return (selector.type.empty() || selector.type == "*" || selector.type == target.type ||
          std::ranges::find(bases, selector.type) != bases.end() || (target.control && selector.type == "Control")) &&
         (selector.id.empty() || selector.id == target.id) &&
         (selector.state == StyleState::ANY || selector.state == state) && (!selector.readOnly || readOnly) &&
         std::ranges::all_of(selector.classes, [&](const auto &name) {
           return std::ranges::find(target.classes, name) != target.classes.end();
         });
}

using Specificity = std::tuple<bool, std::size_t, bool>;

Specificity specificity(const StyleSelector &selector) {
  return {!selector.id.empty(), selector.classes.size() + (selector.state != StyleState::ANY) + selector.readOnly,
          !selector.type.empty() && selector.type != "*"};
}

using Rank = std::tuple<StyleTier, Specificity, std::uint64_t, std::size_t>;
constexpr std::array STYLE_STATES{StyleState::NORMAL,   StyleState::FOCUSED, StyleState::DISABLED,
                                  StyleState::SELECTED, StyleState::HEADER,  StyleState::CARET};

// Both value resolution and error provenance must visit precisely the same effective contributions.
template <class State, class Apply> void visitLayerRules(const State &state, NodeId node, Apply &&apply) {
  for (const auto &layer : state.layers) {
    if ((state.preview && layer.id == state.themeBase) || (layer.sheet.scope && *layer.sheet.scope != node)) {
      continue;
    }

    for (std::size_t index = 0; index < layer.sheet.rules.size(); ++index) {
      const auto &rule = layer.sheet.rules[index];

      apply(
        rule,
        [&layer, &rule, index] {
          return Rank{layer.tier, specificity(rule.selector), layer.order, index};
        },
        layer);
    }
  }
}

bool hasPaintDeclarations(const StylePaintDeclarations &values) noexcept {
  return values.foreground || values.background || values.bold || values.italic || values.underline;
}

CellStyle applyPaintOverrides(const StylePaintDeclarations &source, CellStyle resolved) noexcept {
  if (source.foreground) {
    resolved.foreground = source.foreground;
  }

  if (source.background) {
    resolved.background = source.background;
  }

  resolved.bold = source.bold.value_or(resolved.bold);
  resolved.italic = source.italic.value_or(resolved.italic);
  resolved.underline = source.underline.value_or(resolved.underline);

  return resolved;
}

template <class CascadeRank, bool FrameParts, bool ScrollbarParts, bool ThumbSegments, class Visit>
CellStyle resolvePaint(const Visit &visit, const StyleTarget &target, bool readOnly, StyleState state, CellStyle base,
                       FrameAppearance &parts, ScrollbarAppearance &scrollbar, ScrollbarThumbAppearance *segments,
                       bool preserveSegments) {
  // Ordinary rules retain the original five ranks; frame ranks exist only in the part specialization.
  constexpr std::size_t PAINT_ATTRIBUTE_COUNT = 5;
  constexpr std::size_t FRAME_PART_COUNT = FrameParts ? 3 : 0;
  constexpr std::size_t SCROLLBAR_PART_COUNT = ScrollbarParts ? 5 : 0;
  constexpr std::size_t THUMB_SEGMENT_COUNT = ThumbSegments ? 4 : 0;
  constexpr std::size_t PART_COUNT = FRAME_PART_COUNT + SCROLLBAR_PART_COUNT + THUMB_SEGMENT_COUNT;
  std::array<std::optional<CascadeRank>, PAINT_ATTRIBUTE_COUNT *(PART_COUNT + 1) + (ScrollbarParts ? 3 : 0)> ranks;
  [[maybe_unused]] std::array<StylePaintDeclarations, PART_COUNT> overrides;
  const auto assign = [&]<class T>(const std::optional<T> &value, auto &destination, std::size_t index,
                                   CascadeRank rank) {
    if (value && (!ranks[index] || rank >= *ranks[index])) {
      destination = *value;
      ranks[index] = rank;
    }
  };
  visit([&](const StyleRule &rule, auto &&makeRank) {
    if (!matches(rule.selector, target, state, readOnly)) {
      return;
    }

    const CascadeRank rank = makeRank();
    const auto &values = rule.declarations;
    assign(values.foreground, base.foreground, 0, rank);
    assign(values.background, base.background, 1, rank);
    assign(values.bold, base.bold, 2, rank);
    assign(values.italic, base.italic, 3, rank);
    assign(values.underline, base.underline, 4, rank);

    const auto applyParts = [&](const auto &sources, std::size_t first) {
      for (std::size_t part = 0; part < sources.size(); ++part) {
        const auto &source = *sources[part];

        if (!hasPaintDeclarations(source)) {
          continue;
        }

        auto &destination = overrides[first + part];
        const auto offset = PAINT_ATTRIBUTE_COUNT * (first + part + 1);
        assign(source.foreground, destination.foreground, offset, rank);
        assign(source.background, destination.background, offset + 1, rank);
        assign(source.bold, destination.bold, offset + 2, rank);
        assign(source.italic, destination.italic, offset + 3, rank);
        assign(source.underline, destination.underline, offset + 4, rank);
      }
    };

    if constexpr (FrameParts) {
      applyParts(std::array{&values.frameLine, &values.frameTitle, &values.frameEnds}, 0);
    }

    if constexpr (ScrollbarParts) {
      constexpr auto FIRST_PATTERN = PAINT_ATTRIBUTE_COUNT * (PART_COUNT + 1);
      assign(values.scrollbarTrackPattern, scrollbar.trackPattern, FIRST_PATTERN, rank);
      assign(values.scrollbarThumbPattern, scrollbar.thumbPattern, FIRST_PATTERN + 1, rank);
      assign(values.scrollbarArrowPattern, scrollbar.arrowPattern, FIRST_PATTERN + 2, rank);
      applyParts(std::array{&values.scrollbarTrack, &values.scrollbarThumb, &values.scrollbarEnds,
                            &values.scrollbarArrows, &values.scrollbarCorner},
                 FRAME_PART_COUNT);
    }

    if constexpr (ThumbSegments) {
      applyParts(std::array{&values.scrollbarThumbStart, &values.scrollbarThumbBody, &values.scrollbarThumbEnd,
                            &values.scrollbarThumbSingle},
                 FRAME_PART_COUNT + SCROLLBAR_PART_COUNT);
    }
  });

  const auto finishParts = [&](const auto &destinations, std::size_t first) {
    for (std::size_t index = 0; index < destinations.size(); ++index) {
      const auto &source = overrides[first + index];

      if (!hasPaintDeclarations(source)) {
        continue;
      }

      auto &destination = *destinations[index];
      destination = applyPaintOverrides(source, destination.value_or(base));
    }
  };

  if constexpr (FrameParts) {
    finishParts(std::array{&parts.line, &parts.title, &parts.ends}, 0);
  }

  if constexpr (ScrollbarParts) {
    finishParts(std::array{&scrollbar.track, &scrollbar.thumb, &scrollbar.ends, &scrollbar.arrows, &scrollbar.corner},
                FRAME_PART_COUNT);
  }

  if constexpr (ThumbSegments) {
    const auto destinations = std::array{&segments->start, &segments->body, &segments->end, &segments->single};
    const auto common = scrollbar.thumb.value_or(base);

    for (std::size_t index = 0; index < destinations.size(); ++index) {
      const auto &source = overrides[FRAME_PART_COUNT + SCROLLBAR_PART_COUNT + index];
      auto &destination = *destinations[index];

      destination = applyPaintOverrides(source, preserveSegments ? destination : common);
    }
  }

  return base;
}

// Slider paints are resolved only when used, after their ordinary inherited state is complete.
// They share the exact same matching/rank contract as frame and scrollbar paints, with no registry.
template <class CascadeRank, class Visit>
SliderAppearance resolveSliderPaint(const Visit &visit, const StyleTarget &target, bool readOnly, StyleState state,
                                    SliderAppearance base) noexcept {
  constexpr std::size_t PAINT_ATTRIBUTE_COUNT = 5;
  constexpr std::size_t SLIDER_PART_COUNT = 3;
  std::array<std::optional<CascadeRank>, PAINT_ATTRIBUTE_COUNT * SLIDER_PART_COUNT> ranks;
  const auto destinations = std::array{&base.track, &base.fill, &base.thumb};

  visit([&](const StyleRule &rule, auto &&makeRank) {
    if (!matches(rule.selector, target, state, readOnly)) {
      return;
    }

    const auto rank = makeRank();
    const auto sources =
      std::array{&rule.declarations.sliderTrack, &rule.declarations.sliderFill, &rule.declarations.sliderThumb};
    for (std::size_t part = 0; part < sources.size(); ++part) {
      const auto &source = *sources[part];
      auto &destination = *destinations[part];
      const auto first = part * PAINT_ATTRIBUTE_COUNT;
      const auto assign = [&]<class T>(const std::optional<T> &value, auto &leaf, std::size_t attribute) {
        auto &previous = ranks[first + attribute];
        if (value && (!previous || rank >= *previous)) {
          leaf = *value;
          previous = rank;
        }
      };

      assign(source.foreground, destination.foreground, 0);
      assign(source.background, destination.background, 1);
      assign(source.bold, destination.bold, 2);
      assign(source.italic, destination.italic, 3);
      assign(source.underline, destination.underline, 4);
    }
  });

  return base;
}

template <class CascadeRank, class Visit>
ComputedStyle resolveRules(const Visit &visit, const StyleTarget &target, ComputedStyle defaults,
                           bool readOnly) noexcept {
  bool frameParts{};
  bool scrollbarParts{};
  bool thumbSegments{};
  bool sliderParts{};
  bool glyphDeclarations{};
  const bool preserveSegments = defaults.scrollbarThumbSegments.has_value();
  std::optional<CascadeRank> rank;
  std::array<std::optional<CascadeRank>, 5> sizingRanks;
  std::array<std::optional<CascadeRank>, 6> shadowRanks;
  visit([&](const StyleRule &rule, auto &&makeRank) {
    // Test applicability once before inspecting any extension leaves. Using the selector's own
    // state preserves state-specific declarations for their later per-state paint resolution.
    if (!matches(rule.selector, target, rule.selector.state, readOnly)) {
      return;
    }

    const auto &values = rule.declarations;

    glyphDeclarations = glyphDeclarations || values.glyphProfile || values.glyphFallback || rule.scrollbarGlyphs;

    sliderParts = sliderParts || hasPaintDeclarations(values.sliderTrack) || hasPaintDeclarations(values.sliderFill) ||
                  hasPaintDeclarations(values.sliderThumb);

    // Reuse the metric pass; selector states here test applicability, not the current paint state.
    frameParts = frameParts || hasPaintDeclarations(values.frameLine) || hasPaintDeclarations(values.frameTitle) ||
                 hasPaintDeclarations(values.frameEnds);

    scrollbarParts = scrollbarParts || hasPaintDeclarations(values.scrollbarTrack) ||
                     hasPaintDeclarations(values.scrollbarThumb) || hasPaintDeclarations(values.scrollbarEnds) ||
                     hasPaintDeclarations(values.scrollbarArrows) || hasPaintDeclarations(values.scrollbarCorner) ||
                     values.scrollbarTrackPattern || values.scrollbarThumbPattern || values.scrollbarArrowPattern;

    thumbSegments = thumbSegments || hasPaintDeclarations(values.scrollbarThumbStart) ||
                    hasPaintDeclarations(values.scrollbarThumbBody) || hasPaintDeclarations(values.scrollbarThumbEnd) ||
                    hasPaintDeclarations(values.scrollbarThumbSingle);

    if ((!values.minWidth && !rule.sizing && values.shadow.empty() && !rule.shadowTexture) ||
        !matches(rule.selector, target, StyleState::ANY, readOnly)) {
      return;
    }
    const CascadeRank candidate = makeRank();
    if (values.minWidth && (!rank || candidate >= *rank)) {
      rank = candidate;
      defaults.minWidth = *values.minWidth;
    }

    const auto applySizing = [&](const auto &value, auto member, std::size_t index) {
      if (value && (!sizingRanks[index] || candidate >= *sizingRanks[index])) {
        sizingRanks[index] = candidate;

        if (!defaults.sizing) {
          defaults.sizing.emplace();
        }

        (*defaults.sizing).*member = value;
      }
    };

    const auto applyShadow = [&](const auto &value, auto member, std::size_t index) {
      if (value && (!shadowRanks[index] || candidate >= *shadowRanks[index])) {
        shadowRanks[index] = candidate;

        if (!defaults.shadow) {
          defaults.shadow = ShadowStyle{.mode = ShadowMode::NONE};
        }

        (*defaults.shadow).*member = *value;
      }
    };

    applyShadow(values.shadow.mode, &ShadowStyle::mode, 0);
    applyShadow(values.shadow.color, &ShadowStyle::color, 3);
    applyShadow(values.shadow.opacity, &ShadowStyle::opacity, 4);

    const auto applyOffset = [&](const auto &value, bool horizontal, std::size_t index) {
      if (value && (!shadowRanks[index] || candidate >= *shadowRanks[index])) {
        shadowRanks[index] = candidate;

        if (!defaults.shadow) {
          defaults.shadow = ShadowStyle{.mode = ShadowMode::NONE};
        }

        (horizontal ? defaults.shadow->offset.x : defaults.shadow->offset.y) = *value;
      }
    };

    applyOffset(values.shadow.offsetX, true, 1);
    applyOffset(values.shadow.offsetY, false, 2);

    if (rule.shadowTexture && (!shadowRanks[5] || candidate >= *shadowRanks[5])) {
      shadowRanks[5] = candidate;
      defaults.shadowTexture = *rule.shadowTexture;
      defaults.shadowPaint.reset();
      if (!defaults.shadow && !defaults.shadowTexture.empty()) {
        defaults.shadow = ShadowStyle{.mode = ShadowMode::NONE};
      }
    }

    if (rule.sizing) {
      applySizing(rule.sizing->width, &StyleSizing::width, 0);
      applySizing(rule.sizing->height, &StyleSizing::height, 1);
      applySizing(rule.sizing->maxWidth, &StyleSizing::maxWidth, 2);
      applySizing(rule.sizing->minHeight, &StyleSizing::minHeight, 3);
      applySizing(rule.sizing->maxHeight, &StyleSizing::maxHeight, 4);
    }
  });

  if (glyphDeclarations) {
    for (std::size_t index = 0; index < STYLE_STATES.size(); ++index) {
      std::optional<CascadeRank> profileRank;
      std::optional<CascadeRank> fallbackRank;
      std::array<std::optional<CascadeRank>, detail::SCROLLBAR_LITERAL_GLYPH_COUNT> literalRanks;

      visit([&](const StyleRule &rule, auto &&makeRank) {
        if (!matches(rule.selector, target, STYLE_STATES[index], readOnly)) {
          return;
        }

        const auto candidate = makeRank();
        const auto &values = rule.declarations;

        if (values.glyphProfile && (!profileRank || candidate >= *profileRank)) {
          defaults.glyphs[index].profile = *values.glyphProfile;
          profileRank = candidate;
        }

        if (values.glyphFallback && (!fallbackRank || candidate >= *fallbackRank)) {
          defaults.glyphs[index].fallback = *values.glyphFallback;
          fallbackRank = candidate;
        }

        if (rule.scrollbarGlyphs) {
          for (std::size_t glyph = 0; glyph < literalRanks.size(); ++glyph) {
            const auto &source = (*rule.scrollbarGlyphs)[glyph];
            if (source && (!literalRanks[glyph] || candidate >= *literalRanks[glyph])) {
              if (!defaults.scrollbarGlyphs) {
                defaults.scrollbarGlyphs.emplace();
              }
              (*defaults.scrollbarGlyphs)[index][glyph] = source;
              literalRanks[glyph] = candidate;
            }
          }
        }
      });
    }
  }

  if (thumbSegments && !preserveSegments) {
    defaults.scrollbarThumbSegments.emplace();
  }

  const auto applyPaintStates = [&]<bool FrameParts, bool ScrollbarParts, bool ThumbSegments>() {
    auto *segments = defaults.scrollbarThumbSegments ? defaults.scrollbarThumbSegments->data() : nullptr;
    defaults.normal = resolvePaint<CascadeRank, FrameParts, ScrollbarParts, ThumbSegments>(
      visit, target, readOnly, StyleState::NORMAL, defaults.normal, defaults.frame[0], defaults.scrollbar[0], segments,
      preserveSegments);
    defaults.focused = resolvePaint<CascadeRank, FrameParts, ScrollbarParts, ThumbSegments>(
      visit, target, readOnly, StyleState::FOCUSED, defaults.focused, defaults.frame[1], defaults.scrollbar[1],
      segments ? segments + 1 : nullptr, preserveSegments);
    defaults.disabled = resolvePaint<CascadeRank, FrameParts, ScrollbarParts, ThumbSegments>(
      visit, target, readOnly, StyleState::DISABLED, defaults.disabled, defaults.frame[2], defaults.scrollbar[2],
      segments ? segments + 2 : nullptr, preserveSegments);
    defaults.selected = resolvePaint<CascadeRank, FrameParts, ScrollbarParts, ThumbSegments>(
      visit, target, readOnly, StyleState::SELECTED, defaults.selected, defaults.frame[3], defaults.scrollbar[3],
      segments ? segments + 3 : nullptr, preserveSegments);
    defaults.header = resolvePaint<CascadeRank, FrameParts, ScrollbarParts, ThumbSegments>(
      visit, target, readOnly, StyleState::HEADER, defaults.header, defaults.frame[4], defaults.scrollbar[4],
      segments ? segments + 4 : nullptr, preserveSegments);
    defaults.caret = resolvePaint<CascadeRank, FrameParts, ScrollbarParts, ThumbSegments>(
      visit, target, readOnly, StyleState::CARET, defaults.caret, defaults.frame[5], defaults.scrollbar[5],
      segments ? segments + 5 : nullptr, preserveSegments);
  };
  const auto applyScrollbarStates = [&]<bool FrameParts>() {
    if (thumbSegments) {
      applyPaintStates.template operator()<FrameParts, true, true>();
    } else if (scrollbarParts) {
      applyPaintStates.template operator()<FrameParts, true, false>();
    } else {
      applyPaintStates.template operator()<FrameParts, false, false>();
    }
  };

  if (frameParts) {
    applyScrollbarStates.template operator()<true>();
  } else {
    applyScrollbarStates.template operator()<false>();
  }

  if (sliderParts) {
    const auto states = std::array{defaults.normal,   defaults.focused, defaults.disabled,
                                   defaults.selected, defaults.header,  defaults.caret};
    const bool preserveParts = defaults.sliderParts.has_value();

    if (!preserveParts) {
      defaults.sliderParts.emplace();
    }
    for (std::size_t index = 0; index < STYLE_STATES.size(); ++index) {
      const auto base =
        preserveParts ? (*defaults.sliderParts)[index] : SliderAppearance{states[index], states[index], states[index]};

      (*defaults.sliderParts)[index] =
        resolveSliderPaint<CascadeRank>(visit, target, readOnly, STYLE_STATES[index], base);
    }
  }

  return defaults;
}

template <class Visit>
StyleRolePalette projectRoles(const detail::StyleRoleState &registration, const StyleSnapshot &base,
                              const StyleTarget &target, bool readOnly, const Visit &visit) {
  StyleRolePalette result;
  result.values.reserve(registration.names.size());
  for (const auto &name : registration.names) {
    StyleRoleValue value;
    value.name = name;
    value.states = {base.normal, base.focused, base.disabled, base.selected, base.header, base.caret};
    for (std::size_t state = 0; state < STYLE_STATES.size(); ++state) {
      std::array<std::optional<Rank>, 5> ranks;
      const auto assign = [&]<class T>(const std::optional<T> &source, auto &destination, std::size_t leaf, Rank rank) {
        if (source && (!ranks[leaf] || rank >= *ranks[leaf])) {
          destination = *source;
          ranks[leaf] = rank;
        }
      };
      visit([&](const StyleRule &rule, auto &&makeRank) {
        if (!rule.roles || !matches(rule.selector, target, STYLE_STATES[state], readOnly)) {
          return;
        }
        const auto rank = makeRank();
        for (const auto &patch : *rule.roles) {
          if (patch.name == name) {
            auto &paint = value.states[state];
            assign(patch.paint.foreground, paint.foreground, 0, rank);
            assign(patch.paint.background, paint.background, 1, rank);
            assign(patch.paint.bold, paint.bold, 2, rank);
            assign(patch.paint.italic, paint.italic, 3, rank);
            assign(patch.paint.underline, paint.underline, 4, rank);
          }
        }
      });
    }
    result.values.push_back(std::move(value));
  }
  return result;
}

std::expected<void, StyleError> validate(const StyleSheet &sheet) {
  if (sheet.rules.size() > MAX_STYLE_RULES) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Too many style rules"));
  }

  std::size_t rolePatches{};
  for (const auto &rule : sheet.rules) {
    const auto &d = rule.declarations;
    if (rule.roles) {
      if (rule.roles->size() > MAX_STYLE_ROLE_PATCHES - rolePatches) {
        return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Too many semantic role patches"));
      }
      rolePatches += rule.roles->size();
      for (const auto &patch : *rule.roles) {
        if (!detail::validStyleRoleName(patch.name)) {
          return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid semantic role name"));
        }
      }
    }

    if ((d.glyphProfile && (*d.glyphProfile < GlyphProfile::DEFAULT || *d.glyphProfile > GlyphProfile::NF_BACKSLASH)) ||
        (d.glyphFallback &&
         (*d.glyphFallback < GlyphFallback::UNICODE_GLYPHS || *d.glyphFallback > GlyphFallback::ASCII)) ||
        (d.scrollbarTrackPattern && (*d.scrollbarTrackPattern < ScrollbarPattern::LEGACY ||
                                     *d.scrollbarTrackPattern > ScrollbarPattern::FRACTIONAL_BLOCK)) ||
        (d.scrollbarThumbPattern && (*d.scrollbarThumbPattern < ScrollbarThumbPattern::LEGACY ||
                                     *d.scrollbarThumbPattern > ScrollbarThumbPattern::FRACTIONAL_BLOCK)) ||
        (d.scrollbarArrowPattern && (*d.scrollbarArrowPattern < ScrollbarArrowPattern::LEGACY ||
                                     *d.scrollbarArrowPattern > ScrollbarArrowPattern::ASCII))) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid scrollbar pattern"));
    }

    const auto validRequest = [](const std::optional<StyleAxisSize> &request) {
      return !request || (request->extent >= 0 && request->weight > 0 && request->mode >= StyleSizeMode::AUTOMATIC &&
                          request->mode <= StyleSizeMode::CONTENT);
    };
    const auto validBound = [](std::optional<std::int32_t> value) {
      return !value || *value >= 0;
    };
    const auto &sizing = rule.sizing ? *rule.sizing : StyleSizing{};
    const bool metrics = d.minWidth || rule.sizing || !d.shadow.empty() || rule.shadowTexture;

    if ((d.shadow.mode && (*d.shadow.mode < ShadowMode::NONE || *d.shadow.mode > ShadowMode::SOLID)) ||
        (d.shadow.opacity && *d.shadow.opacity > 100)) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid shadow mode or opacity"));
    }

    if (rule.selector.state < StyleState::ANY || rule.selector.state > StyleState::CARET ||
        (metrics && (rule.selector.state != StyleState::ANY || rule.selector.readOnly)) || !validBound(d.minWidth) ||
        !validBound(sizing.maxWidth) || !validBound(sizing.minHeight) || !validBound(sizing.maxHeight) ||
        !validRequest(sizing.width) || !validRequest(sizing.height)) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid state or state-dependent metric"));
    }
  }

  return {};
}
} // namespace

std::expected<void, StyleError> validateStyleTarget(const StyleTarget &target) noexcept {
  if (target.baseTypes.size() > MAX_STYLE_BASE_TYPES) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style type lineage is too deep"));
  }

  if (!target.baseTypes.empty() && (target.type.empty() || target.type == "*")) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style lineage requires a concrete type"));
  }

  for (std::size_t index = 0; index < target.baseTypes.size(); ++index) {
    const auto &name = target.baseTypes[index];

    if (name.empty() || name == "*" || name == target.type) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid style ancestor name"));
    }

    const auto preceding = std::span(target.baseTypes).first(index);

    if (std::ranges::find(preceding, name) != preceding.end()) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Duplicate style ancestor name"));
    }
  }

  return {};
}

ComputedStyle resolveStyle(const StyleSheet &sheet, const StyleTarget &target, ComputedStyle defaults,
                           bool readOnly) noexcept {
  if (!validateStyleTarget(target)) {
    return defaults;
  }

  return resolveRules<Specificity>(
    [&](auto &&apply) {
      // Source order resolves specificity ties through >=; legacy needs no layer rank fields.
      for (const auto &rule : sheet.rules) {
        apply(rule, [&rule] {
          return specificity(rule.selector);
        });
      }
    },
    target, defaults, readOnly);
}

StyleSheet themeFromTokens(ThemeTokens tokens) {
  StyleSheet sheet;
  StyleRule normal;

  normal.declarations.foreground = tokens.foreground;
  normal.declarations.background = tokens.background;
  sheet.rules.push_back(normal);

  const auto stateRule = [&](StyleState state, RgbColor foreground, RgbColor background, bool bold) {
    StyleRule rule;

    rule.selector.state = state;
    rule.declarations.foreground = foreground;
    rule.declarations.background = background;
    rule.declarations.bold = bold;
    sheet.rules.push_back(std::move(rule));
  };

  stateRule(StyleState::FOCUSED, tokens.background, tokens.accent, true);
  // Focused chrome uses accent ink on the surface instead of an action fill.
  auto &focused = sheet.rules.back().declarations;
  const StylePaintDeclarations accentOnSurface{
    .foreground = tokens.accent, .background = tokens.background, .bold = true};

  focused.frameLine = accentOnSurface;
  focused.frameTitle = accentOnSurface;
  focused.frameEnds = accentOnSurface;
  // A full-block thumb uses foreground ink; an action fill would hide it in the surface color.
  focused.scrollbarTrack = accentOnSurface;
  focused.scrollbarThumb = accentOnSurface;
  focused.scrollbarEnds = accentOnSurface;
  focused.scrollbarArrows = accentOnSurface;
  focused.scrollbarCorner = accentOnSurface;

  const auto focusedDeclarations = focused;

  stateRule(StyleState::DISABLED, tokens.muted, tokens.background, false);
  stateRule(StyleState::SELECTED, tokens.foreground, tokens.selection, true);
  sheet.rules.back().declarations.italic = false;
  stateRule(StyleState::HEADER, tokens.heading, tokens.background, true);
  // Reverse the focused field palette so the caret remains visible over any glyph.
  stateRule(StyleState::CARET, tokens.accent, tokens.background, false);

  // A text viewport keeps its surface; focus is carried by its frame and scrollbar.
  StyleRule logFocus;

  logFocus.selector.type = "LogView";
  logFocus.selector.state = StyleState::FOCUSED;
  logFocus.declarations.foreground = tokens.foreground;
  logFocus.declarations.background = tokens.background;
  logFocus.declarations.bold = false;
  sheet.rules.push_back(std::move(logFocus));

  StyleRule documentSurface;

  documentSurface.selector.type = "DocumentView";
  documentSurface.selector.state = StyleState::FOCUSED;
  documentSurface.declarations.foreground = tokens.foreground;
  documentSurface.declarations.background = tokens.background;
  documentSurface.declarations.bold = false;
  sheet.rules.push_back(std::move(documentSurface));

  // A multiline editing surface stays readable; focus belongs to chrome and caret.
  StyleRule textAreaFocus;

  textAreaFocus.selector.type = "TextArea";
  textAreaFocus.selector.state = StyleState::FOCUSED;
  textAreaFocus.declarations.foreground = tokens.foreground;
  textAreaFocus.declarations.background = tokens.background;
  textAreaFocus.declarations.bold = false;
  sheet.rules.push_back(std::move(textAreaFocus));

  StyleRule textAreaCaret;

  textAreaCaret.selector.type = "TextArea";
  textAreaCaret.selector.state = StyleState::CARET;
  textAreaCaret.declarations.foreground = tokens.background;
  textAreaCaret.declarations.background = tokens.accent;
  textAreaCaret.declarations.bold = false;
  sheet.rules.push_back(std::move(textAreaCaret));

  StyleRule syntax;
  syntax.selector.type = "DocumentView";
  syntax.roles = std::make_shared<const std::vector<StyleRolePatch>>(
    std::initializer_list<StyleRolePatch>{{"keyword", {.foreground = tokens.accent, .bold = true}},
                                          {"number", {.foreground = tokens.heading}},
                                          {"string", {.foreground = tokens.accent}},
                                          {"comment", {.foreground = tokens.muted}},
                                          {"identifier", {.foreground = tokens.foreground}},
                                          {"operator", {.foreground = tokens.foreground}},
                                          {"heading", {.foreground = tokens.heading, .bold = true}},
                                          {"markup", {.foreground = tokens.accent}},
                                          {"type", {.foreground = tokens.heading}},
                                          {"function", {.foreground = tokens.accent}},
                                          {"tag", {.foreground = tokens.accent, .bold = true}},
                                          {"attribute", {.foreground = tokens.heading}},
                                          {"preprocessor", {.foreground = tokens.accent, .bold = true}},
                                          {"punctuation", {.foreground = tokens.foreground}},
                                          {"variable", {.foreground = tokens.heading}},
                                          {"error", {.foreground = tokens.heading, .bold = true}},
                                          {"diff-added", {.foreground = tokens.heading}},
                                          {"diff-removed", {.foreground = tokens.accent, .bold = true}},
                                          {"diff-header", {.foreground = tokens.heading, .bold = true}},
                                          {"prompt", {.foreground = tokens.accent, .bold = true}},
                                          {"output", {.foreground = tokens.muted}}});
  const auto syntaxRoles = syntax.roles;
  sheet.rules.push_back(std::move(syntax));

  const auto matchRoles = std::make_shared<const std::vector<StyleRolePatch>>(std::initializer_list<StyleRolePatch>{
    {"match", {.foreground = tokens.background, .background = tokens.accent, .bold = true}}});
  const auto disabledMatchRoles =
    std::make_shared<const std::vector<StyleRolePatch>>(std::initializer_list<StyleRolePatch>{
      {"match", {.foreground = tokens.background, .background = tokens.muted, .bold = false}}});

  for (const auto type : {"DocumentView", "LogView"}) {
    StyleRule match;

    match.selector.type = type;
    match.roles = matchRoles;
    sheet.rules.push_back(std::move(match));

    StyleRule disabledMatch;

    disabledMatch.selector.type = type;
    disabledMatch.selector.state = StyleState::DISABLED;
    disabledMatch.roles = disabledMatchRoles;
    sheet.rules.push_back(std::move(disabledMatch));
  }

  StyleRule syntaxDisabled;
  syntaxDisabled.selector.type = "DocumentView";
  syntaxDisabled.selector.state = StyleState::DISABLED;
  auto disabledRoles = std::make_shared<std::vector<StyleRolePatch>>(0);
  for (const auto &role : *syntaxRoles) {
    disabledRoles->push_back({role.name, {.foreground = tokens.muted, .bold = false}});
  }
  syntaxDisabled.roles = std::move(disabledRoles);
  sheet.rules.push_back(std::move(syntaxDisabled));

  // Sliders distinguish the filled prefix and thumb without painting the whole rail as an action.
  StyleRule slider;

  slider.selector.type = "Slider";
  slider.declarations.sliderTrack.foreground = tokens.muted;
  slider.declarations.sliderFill.foreground = tokens.accent;
  slider.declarations.sliderThumb.foreground = tokens.foreground;
  sheet.rules.push_back(std::move(slider));

  StyleRule sliderFocus;

  sliderFocus.selector.type = "Slider";
  sliderFocus.selector.state = StyleState::FOCUSED;
  sliderFocus.declarations.foreground = tokens.foreground;
  sliderFocus.declarations.background = tokens.background;
  sliderFocus.declarations.bold = false;
  sliderFocus.declarations.sliderThumb.foreground = tokens.accent;
  sliderFocus.declarations.sliderThumb.bold = true;
  sheet.rules.push_back(std::move(sliderFocus));

  for (const bool readOnly : {false, true}) {
    StyleRule inactiveSlider;

    inactiveSlider.selector.type = "Slider";
    inactiveSlider.selector.readOnly = readOnly;
    inactiveSlider.selector.state = readOnly ? StyleState::ANY : StyleState::DISABLED;
    inactiveSlider.declarations.foreground = tokens.muted;
    inactiveSlider.declarations.background = tokens.background;
    inactiveSlider.declarations.bold = false;
    inactiveSlider.declarations.italic = false;
    inactiveSlider.declarations.underline = false;
    const StylePaintDeclarations muted{.foreground = tokens.muted, .bold = false, .italic = false, .underline = false};

    inactiveSlider.declarations.sliderTrack = muted;
    inactiveSlider.declarations.sliderFill = muted;
    inactiveSlider.declarations.sliderThumb = muted;
    sheet.rules.push_back(std::move(inactiveSlider));
  }

  StyleRule selectedMarker;
  selectedMarker.selector.type = "RadioGroup";
  selectedMarker.selector.state = StyleState::SELECTED;
  selectedMarker.declarations.background = tokens.background;
  sheet.rules.push_back(std::move(selectedMarker));

  StyleRule readOnly;
  readOnly.selector.type = "RadioGroup";
  readOnly.selector.readOnly = true;
  readOnly.declarations.foreground = tokens.muted;
  readOnly.declarations.background = tokens.background;
  readOnly.declarations.bold = false;
  readOnly.declarations.italic = false;
  readOnly.declarations.underline = false;
  sheet.rules.push_back(std::move(readOnly));

  StyleRule readOnlyFocused;
  readOnlyFocused.selector.type = "RadioGroup";
  readOnlyFocused.selector.state = StyleState::FOCUSED;
  readOnlyFocused.selector.readOnly = true;
  readOnlyFocused.declarations = focusedDeclarations;
  sheet.rules.push_back(std::move(readOnlyFocused));

  // The common chooser uses real painted controls for each surface. Scoped
  // rules keep its hierarchy available to every consumer of the standard themes.
  constexpr unsigned FIELD_FOREGROUND_PERCENT = 8;
  const auto fieldChannel = [&](std::uint8_t background, std::uint8_t foreground) {
    return static_cast<std::uint8_t>(
      (background * (100 - FIELD_FOREGROUND_PERCENT) + foreground * FIELD_FOREGROUND_PERCENT + 50) / 100);
  };
  const RgbColor fieldBackground{fieldChannel(tokens.background.red, tokens.foreground.red),
                                 fieldChannel(tokens.background.green, tokens.foreground.green),
                                 fieldChannel(tokens.background.blue, tokens.foreground.blue)};
  const auto chooserRule = [&](std::string_view type, std::string_view role, StyleState state, RgbColor foreground,
                               RgbColor background, bool bold = false, bool underline = false) {
    StyleRule rule;

    rule.selector.type = type;
    rule.selector.classes = {std::string(role)};
    rule.selector.state = state;
    rule.declarations.foreground = foreground;
    rule.declarations.background = background;
    rule.declarations.bold = bold;
    rule.declarations.italic = false;
    rule.declarations.underline = underline;
    sheet.rules.push_back(std::move(rule));
  };

  for (const auto role : {"file-dialog-surface", "file-dialog-header", "file-dialog-footer"}) {
    chooserRule("Label", role, StyleState::ANY, tokens.foreground, tokens.background,
                std::string_view(role) == "file-dialog-header");
  }

  chooserRule("Label", "file-dialog-list-surface", StyleState::ANY, tokens.foreground, tokens.background);
  chooserRule("FileDialogList", "file-dialog-list", StyleState::ANY, tokens.foreground, tokens.background);
  chooserRule("FileDialogList", "file-dialog-list", StyleState::SELECTED, tokens.background, tokens.accent, true);
  chooserRule("LineEdit", "file-dialog-input", StyleState::ANY, tokens.foreground, fieldBackground);
  chooserRule("LineEdit", "file-dialog-input", StyleState::FOCUSED, tokens.foreground, fieldBackground, true);
  chooserRule("LineEdit", "file-dialog-input", StyleState::SELECTED, tokens.background, tokens.accent, true);
  chooserRule("LineEdit", "file-dialog-input", StyleState::CARET, tokens.background, tokens.foreground);
  chooserRule("Button", "file-dialog-control", StyleState::ANY, tokens.foreground, tokens.background);
  chooserRule("Button", "file-dialog-control", StyleState::FOCUSED, tokens.foreground, tokens.background, true, true);
  chooserRule("Button", "file-dialog-control", StyleState::DISABLED, tokens.muted, tokens.background);
  chooserRule("Button", "file-dialog-primary", StyleState::ANY, tokens.background, tokens.accent, true);
  chooserRule("Button", "file-dialog-primary", StyleState::FOCUSED, tokens.background, tokens.accent, true, true);
  chooserRule("Button", "file-dialog-primary", StyleState::DISABLED, tokens.muted, tokens.background);

  return sheet;
}

StyleSheet modernTheme() {
  return themeFromTokens(
    {{220, 225, 232}, {24, 28, 36}, {75, 180, 220}, {125, 130, 140}, {45, 75, 110}, {75, 180, 220}});
}

StyleSheet turboTheme() {
  return themeFromTokens({{255, 255, 85}, {0, 0, 170}, {0, 170, 170}, {170, 170, 170}, {170, 0, 0}, {255, 255, 255}});
}

// The following four palettes adapt Textual's MIT-licensed theme definitions.
// Copyright (c) 2021 Will McGugan. See vendor/textual/LICENSE and README.md for provenance.
StyleSheet nordTheme() {
  return themeFromTokens({.foreground = {0xD8, 0xDE, 0xE9},
                          .background = {0x2E, 0x34, 0x40},
                          .accent = {0x88, 0xC0, 0xD0},
                          .muted = {0x81, 0xA1, 0xC1},
                          .selection = {0x43, 0x4C, 0x5E},
                          .heading = {0xB4, 0x8E, 0xAD}});
}

StyleSheet gruvboxTheme() {
  return themeFromTokens({.foreground = {0xFB, 0xF1, 0xC7},
                          .background = {0x28, 0x28, 0x28},
                          .accent = {0x85, 0xA5, 0x98},
                          .muted = {0xA8, 0x9A, 0x85},
                          .selection = {0x50, 0x49, 0x45},
                          .heading = {0xFA, 0xBD, 0x2F}});
}

StyleSheet tokyoNightTheme() {
  return themeFromTokens({.foreground = {0xA9, 0xB1, 0xD6},
                          .background = {0x1A, 0x1B, 0x26},
                          .accent = {0xBB, 0x9A, 0xF7},
                          .muted = {0x7A, 0xA2, 0xF7},
                          .selection = {0x41, 0x48, 0x68},
                          .heading = {0xFF, 0x9E, 0x64}});
}

StyleSheet catppuccinLatteTheme() {
  return themeFromTokens({.foreground = {0x4C, 0x4F, 0x69},
                          .background = {0xEF, 0xF1, 0xF5},
                          .accent = {0x88, 0x39, 0xEF},
                          .muted = {0xDC, 0x8A, 0x78},
                          .selection = {0xCC, 0xD0, 0xDA},
                          .heading = {0xFE, 0x64, 0x0B}});
}

StyleEngine::StyleEngine(WidgetTree &tree, std::size_t maxBindings, StyleRoleLimits roleLimits, WidthPolicy widthPolicy)
    : tree_(tree), maxBindings_(maxBindings), roleLimits_(roleLimits), widthPolicy_(widthPolicy) {
}

ComputedStyle StyleEngine::resolve(const StyleSheet &sheet, const LayerState &state, const StyleTarget &target,
                                   ComputedStyle defaults, NodeId node, bool readOnly) const noexcept {
  if (!state.enabled) {
    return !sheet.scope || *sheet.scope == node ? resolveStyle(sheet, target, defaults, readOnly) : defaults;
  }
  return resolveRules<Rank>(
    [&](auto &&apply) {
      visitLayerRules(state, node, [&](const StyleRule &rule, auto &&makeRank, const auto &) {
        apply(rule, makeRank);
      });
    },
    target, defaults, readOnly);
}

StyleLayerHandle StyleEngine::handle(std::uint64_t id, std::uint64_t epoch) const noexcept {
  StyleLayerHandle result;
  result.lifetime_ = lifetime_;
  result.owner_ = owner_;
  result.epoch_ = epoch;
  result.id_ = id;
  return result;
}

std::expected<void, StyleError> StyleEngine::validateHandle(const StyleLayerHandle &value) const {
  if (owner_ != std::this_thread::get_id()) {
    return std::unexpected(error(TreeError::WRONG_THREAD, "Style layer requires its UI thread"));
  }
  if (value.owner_ != owner_ || value.lifetime_.lock() != lifetime_ || !layerState_.enabled ||
      value.epoch_ != layerState_.epoch ||
      std::ranges::find(layerState_.layers, value.id_, &Layer::id) == layerState_.layers.end()) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style layer handle is foreign or stale"));
  }
  return {};
}

detail::StyleThemeLease StyleEngine::themeLease() const noexcept {
  return {layerState_.enabled, layerState_.epoch, layerState_.enabled ? layerState_.themeBase : 0, layerState_.owner};
}

StyleEngine::PreviewCapture StyleEngine::capturePreview() const noexcept {
  return {revision_, themeLease(), lifetime_};
}

std::expected<void, StyleError> StyleEngine::validatePreviewCapture(const PreviewCapture &capture) const {
  if (capture.lifetime.lock() != lifetime_ || capture.revision != revision_) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Theme selection changed during staging"));
  }

  return validateLease(capture.lease);
}

bool StyleEngine::ownsPreview(const StyleLayerHandle &value) const noexcept {
  return value.owner_ == owner_ && value.lifetime_.lock() == lifetime_ && layerState_.enabled &&
         value.epoch_ == layerState_.epoch && value.id_ && value.id_ == layerState_.preview;
}

std::expected<void, StyleError> StyleEngine::validateLease(detail::StyleThemeLease lease) const {
  auto allowed = checkBoundary(true);
  if (!allowed) {
    return allowed;
  }
  const auto current = themeLease();
  if (lease.layered != current.layered || lease.epoch != current.epoch ||
      (lease.layered && (lease.id != current.id || lease.owner != current.owner))) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Live theme authority is stale"));
  }
  return {};
}

std::expected<StyleLayerHandle, StyleError> StyleEngine::baseLayer(StyleTier tier) const {
  auto allowed = checkBoundary();
  if (!allowed) {
    return std::unexpected(allowed.error());
  }
  if (!layerState_.enabled || (tier != StyleTier::DEFAULTS && tier != StyleTier::THEME)) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Requested style base slot is unavailable"));
  }
  return handle(tier == StyleTier::DEFAULTS ? layerState_.layers[0].id : layerState_.themeBase, layerState_.epoch);
}

std::expected<Invalidation, StyleError> StyleEngine::enableLayers(StyleLayerOptions options) {
  return mutate(Mutation::ENABLE, options, {}, {}, nullptr, {}, {});
}

std::expected<StyleLayerHandle, StyleError> StyleEngine::addLayer(StyleTier tier, std::string_view name,
                                                                  const StyleSheet &sheet) {
  StyleLayerHandle added;
  auto installed = mutate(Mutation::ADD, {}, tier, name, &sheet, {}, {}, &added);
  if (!installed) {
    return std::unexpected(installed.error());
  }
  return added;
}

std::expected<Invalidation, StyleError> StyleEngine::replaceLayer(StyleLayerHandle value, const StyleSheet &sheet) {
  // Keep borrowed input borrowed through budget admission; updateLayers owns its supplied values.
  return mutate(Mutation::UPDATE, {}, {}, {}, &sheet, std::span<const StyleLayerUpdate>{}, {}, &value);
}

std::expected<Invalidation, StyleError> StyleEngine::removeLayer(StyleLayerHandle value) {
  const StyleLayerUpdate update{value, std::nullopt};
  return updateLayers(std::span(&update, 1));
}

std::expected<Invalidation, StyleError> StyleEngine::updateLayers(std::span<const StyleLayerUpdate> updates) {
  return mutate(Mutation::UPDATE, {}, {}, {}, nullptr, updates, {});
}

std::expected<Invalidation, StyleError> StyleEngine::defaults(const StyleSheet &sheet) {
  return mutate(Mutation::DEFAULTS, {}, {}, {}, &sheet, {}, {});
}

std::expected<Invalidation, StyleError> StyleEngine::theme(const StyleSheet &sheet) {
  auto allowed = checkBoundary();
  if (!allowed) {
    return std::unexpected(allowed.error());
  }
  if (layerState_.enabled) {
    return mutate(Mutation::THEME, {}, {}, {}, &sheet, {}, {});
  }
  try {
    return replace(sheet);
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Style theme allocation failed"));
  }
}

std::expected<Invalidation, StyleError>
StyleEngine::mutate(Mutation mutation, StyleLayerOptions options, StyleTier tier, std::string_view name,
                    const StyleSheet *sheet, std::span<const StyleLayerUpdate> updates,
                    std::span<const StyleRegistration> registrations, StyleLayerHandle *added,
                    const detail::StyleThemeLease *lease, const PssDocument *document,
                    std::optional<StyleLayerOptions> admissionOptions, const PreviewCapture *previewCapture) {
  auto allowed = checkBoundary();

  if (!allowed) {
    return std::unexpected(allowed.error());
  }

  if (previewCapture) {
    allowed = validatePreviewCapture(*previewCapture);

    if (!allowed) {
      return std::unexpected(allowed.error());
    }
  }

  if (lease) {
    allowed = validateLease(*lease);

    if (!allowed) {
      return std::unexpected(allowed.error());
    }
  }

  const bool admitting = mutation == Mutation::ADMIT;
  const bool previewing = mutation == Mutation::PREVIEW;
  const bool promoting = mutation == Mutation::PREVIEW_COMMIT;
  const bool cancelling = mutation == Mutation::PREVIEW_CANCEL;

  if (((previewing || promoting || cancelling) && (!added || !previewCapture)) || (previewing && !sheet)) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Theme preview staging is incomplete"));
  }

  const bool updatingPreview = previewing && added && added->id_;
  const bool addingPreview = previewing && !updatingPreview;
  const bool enabling = !layerState_.enabled && (mutation == Mutation::ENABLE || admitting || addingPreview);

  if (addingPreview && layerState_.preview) {
    return std::unexpected(error(TreeError::WOULD_BLOCK, "A theme preview is already active"));
  }

  if ((updatingPreview || promoting || cancelling) && (!added || !ownsPreview(*added))) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Theme preview authority is stale"));
  }

  if (mutation == Mutation::ENABLE && layerState_.enabled) {
    if (options != layerState_.options) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style layer options already established"));
    }

    if (registrations.empty()) {
      return Invalidation::NONE;
    }

    return bindBatch(registrations);
  }

  if (admitting || previewing) {
    options = admissionOptions.value_or(layerState_.enabled ? layerState_.options : StyleLayerOptions{});

    if (layerState_.enabled && options != layerState_.options) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style layer options already established"));
    }
  } else if (layerState_.enabled) {
    options = layerState_.options;
  } else if (!enabling) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style layers are not enabled"));
  }

  if (enabling && (options.maxLayers < 2 || !options.maxRules || !options.maxDeclarations || !options.maxOwnedBytes)) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid style layer budgets"));
  }

  if (admitting &&
      (!document || options.maxLayers > std::numeric_limits<std::size_t>::max() / MAX_PSS_DOCUMENT_BYTES)) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid style document aggregate budget"));
  }

  std::uint64_t admittedId{};

  if (admitting) {
    for (const auto &layer : layerState_.layers) {
      if (layer.tier == tier && layer.name == name) {
        admittedId = layer.id;

        break;
      }
    }
  }

  const bool adding = mutation == Mutation::ADD || (admitting && !admittedId);
  const bool directReplacement = mutation == Mutation::UPDATE && sheet;
  const bool baseRemoval = std::ranges::any_of(updates, [&](const StyleLayerUpdate &update) {
    return !update.sheet && update.handle.id_ == layerState_.themeBase;
  });
  const bool externalTheme = mutation == Mutation::THEME || mutation == Mutation::OWNED_THEME || baseRemoval;
  const auto previewLayer = std::ranges::find(layerState_.layers, layerState_.preview, &Layer::id);

  const bool invalidTier = tier != StyleTier::APPLICATION && tier != StyleTier::USER;
  const bool invalidName = name.empty() || name == "DEFAULTS" || name == "THEME";
  const bool duplicateName =
    mutation == Mutation::ADD && std::ranges::any_of(layerState_.layers, [&](const Layer &layer) {
      return layer.tier == tier && layer.name == name;
    });

  if ((adding || admitting) && (invalidTier || invalidName || duplicateName)) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid or duplicate style layer name/tier"));
  }

  if (directReplacement) {
    allowed = validateHandle(*added);

    if (!allowed) {
      return std::unexpected(allowed.error());
    }

    const auto &layer = *std::ranges::find(layerState_.layers, added->id_, &Layer::id);

    if (layer.tier == StyleTier::DEFAULTS || layer.tier == StyleTier::THEME) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Base replacement requires its dedicated operation"));
    }
  }

  for (std::size_t index = 0; index < updates.size(); ++index) {
    allowed = validateHandle(updates[index].handle);

    if (!allowed) {
      return std::unexpected(allowed.error());
    }

    if (std::ranges::any_of(updates.first(index), [&](const StyleLayerUpdate &other) {
          return other.handle.id_ == updates[index].handle.id_;
        })) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Duplicate handle in style layer batch"));
    }

    const auto &layer = *std::ranges::find(layerState_.layers, updates[index].handle.id_, &Layer::id);

    if (updates[index].sheet && (layer.tier == StyleTier::DEFAULTS || layer.tier == StyleTier::THEME)) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Base replacement requires its dedicated operation"));
    }
  }

  const auto replacement = [&](const Layer &layer) -> const StyleSheet * {
    if (layer.id == layerState_.preview && (externalTheme || promoting || cancelling)) {
      return nullptr;
    }

    if ((updatingPreview && layer.id == layerState_.preview) || (promoting && layer.id == layerState_.themeBase)) {
      return promoting ? &previewLayer->sheet : sheet;
    }

    if ((admitting && layer.id == admittedId) || (directReplacement && layer.id == added->id_)) {
      return sheet;
    }

    if ((mutation == Mutation::DEFAULTS && layer.tier == StyleTier::DEFAULTS) ||
        ((mutation == Mutation::THEME || mutation == Mutation::OWNED_THEME) && layer.id == layerState_.themeBase)) {
      return sheet;
    }

    for (const auto &update : updates) {
      if (update.handle.id_ == layer.id) {
        return update.sheet ? &*update.sheet : nullptr;
      }
    }

    return &layer.sheet;
  };

  const auto removing = [&](const Layer &layer) {
    return !replacement(layer) && (layer.id == layerState_.preview ||
                                   (layer.tier != StyleTier::DEFAULTS && layer.id != layerState_.themeBase));
  };

  const bool handoff = mutation == Mutation::THEME || baseRemoval || addingPreview;
  bool changed = enabling || adding || handoff || previewing || promoting || cancelling;
  for (const auto &layer : layerState_.layers) {
    const auto next = replacement(layer);

    changed = changed || (next ? *next != layer.sheet : !layer.sheet.rules.empty() || removing(layer));
  }

  std::shared_ptr<const PssDocument> admittedDocument;
  const auto sourceFor = [&](const Layer &layer) -> std::shared_ptr<const PssDocument> {
    if (admitting && layer.id == admittedId) {
      return admittedDocument;
    }

    if ((directReplacement && layer.id == added->id_) ||
        (mutation == Mutation::DEFAULTS && layer.tier == StyleTier::DEFAULTS) ||
        ((mutation == Mutation::THEME || mutation == Mutation::OWNED_THEME || promoting) &&
         layer.id == layerState_.themeBase) ||
        (updatingPreview && layer.id == layerState_.preview) ||
        std::ranges::any_of(updates, [&](const StyleLayerUpdate &update) {
          return update.handle.id_ == layer.id;
        })) {
      return {};
    }

    return layer.document;
  };

  if (!changed && registrations.empty()) {
    // Metadata publication has no style callbacks or invalidation, even for equal low-level replacements.
    LayerMutationGuard guard(stagingLayers_, true);

    try {
      if (admitting) {
        const auto &layer = *std::ranges::find(layerState_.layers, admittedId, &Layer::id);

        if (layer.document && *layer.document == *document) {
          *added = handle(admittedId, layerState_.epoch);

          return Invalidation::NONE;
        }

        auto frozenDocument = std::make_shared<PssDocument>(*document);
        detail::freezePssRoles(*frozenDocument);
        admittedDocument = std::move(frozenDocument);
        sheet = &admittedDocument->sheet;
      }

      for (auto &layer : layerState_.layers) {
        layer.document = sourceFor(layer);
      }

      if (admitting) {
        *added = handle(admittedId, layerState_.epoch);
      }

      return Invalidation::NONE;
    } catch (const std::bad_alloc &) {
      return std::unexpected(error(TreeError::NO_MEMORY, "Style document allocation failed"));
    }
  }

  constexpr auto MAX_ID = std::numeric_limits<std::uint64_t>::max();
  const std::uint64_t identities = (enabling ? 2 : 0) + (adding ? 1 : 0) + (addingPreview ? 1 : 0);

  if ((enabling && layerState_.epoch == MAX_ID) || identities > MAX_ID - layerState_.nextId ||
      identities > MAX_ID - layerState_.nextOrder || (handoff && layerState_.owner == MAX_ID)) {
    return std::unexpected(error(TreeError::IDENTITY_EXHAUSTED, "Style layer identity exhausted"));
  }

  // Account borrowed final inputs before any owning copy, including replaced slots only once.
  std::size_t bytes{}, rules{}, declarations{}, layerCount{};
  const auto charge = [](std::size_t &used, std::size_t amount, std::size_t limit) {
    if (amount > limit - used) {
      return false;
    }
    used += amount;

    return true;
  };

  const auto chargeString = [&](std::string_view value) {
    return charge(bytes, value.size(), options.maxOwnedBytes) && charge(bytes, 1, options.maxOwnedBytes);
  };

  const auto account = [&](std::string_view layerName, const StyleSheet *value) -> std::expected<void, StyleError> {
    if (!charge(layerCount, 1, options.maxLayers) || !charge(bytes, sizeof(Layer), options.maxOwnedBytes) ||
        !chargeString(layerName)) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style layer payload budget exhausted"));
    }

    if (!value) {
      return {};
    }
    auto valid = validate(*value);

    if (!valid) {
      return valid;
    }

    if (!charge(rules, value->rules.size(), options.maxRules)) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Aggregate style rule budget exhausted"));
    }

    for (const auto &rule : value->rules) {
      const auto &d = rule.declarations;
      const auto &sizing = rule.sizing ? *rule.sizing : StyleSizing{};
      const auto partCount = [](const StylePaintDeclarations &part) {
        return part.foreground.has_value() + part.background.has_value() + part.bold.has_value() +
               part.italic.has_value() + part.underline.has_value();
      };
      const std::size_t count =
        partCount(d.frameLine) + partCount(d.frameTitle) + partCount(d.frameEnds) + partCount(d.scrollbarTrack) +
        partCount(d.scrollbarThumb) + partCount(d.scrollbarEnds) + partCount(d.scrollbarArrows) +
        partCount(d.scrollbarCorner) + partCount(d.scrollbarThumbStart) + partCount(d.scrollbarThumbBody) +
        partCount(d.scrollbarThumbEnd) + partCount(d.scrollbarThumbSingle) + partCount(d.sliderTrack) +
        partCount(d.sliderFill) + partCount(d.sliderThumb) + d.foreground.has_value() + d.background.has_value() +
        d.bold.has_value() + d.italic.has_value() + d.underline.has_value() + d.minWidth.has_value() +
        d.shadow.mode.has_value() + d.shadow.offsetX.has_value() + d.shadow.offsetY.has_value() +
        d.shadow.color.has_value() + d.shadow.opacity.has_value() + rule.shadowTexture.has_value() +
        sizing.width.has_value() + sizing.height.has_value() + sizing.maxWidth.has_value() +
        sizing.minHeight.has_value() + sizing.maxHeight.has_value() + d.scrollbarTrackPattern.has_value() +
        d.scrollbarThumbPattern.has_value() + d.scrollbarArrowPattern.has_value() +
        (rule.scrollbarGlyphs ? std::ranges::count_if(*rule.scrollbarGlyphs,
                                                      [](const auto &leaf) {
                                                        return bool(leaf);
                                                      })
                              : 0);
      if (!charge(declarations, count, options.maxDeclarations) ||
          !charge(bytes, sizeof(StyleRule), options.maxOwnedBytes) || !chargeString(rule.selector.type) ||
          !chargeString(rule.selector.id)) {
        return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style declaration/payload budget exhausted"));
      }

      if (rule.roles) {
        if (!charge(bytes, sizeof(std::vector<StyleRolePatch>), options.maxOwnedBytes)) {
          return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Semantic role payload budget exhausted"));
        }
        for (const auto &patch : *rule.roles) {
          if (!charge(bytes, sizeof(StyleRolePatch), options.maxOwnedBytes) || !chargeString(patch.name) ||
              !charge(declarations, partCount(patch.paint), options.maxDeclarations)) {
            return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Semantic role payload budget exhausted"));
          }
        }
      }

      if (rule.shadowTexture) {
        for (const auto rows : {rule.shadowTexture->unicodeRows(), rule.shadowTexture->asciiRows()}) {
          for (const auto &row : rows) {
            if (!charge(bytes, sizeof(std::string), options.maxOwnedBytes) || !chargeString(row)) {
              return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Shadow texture payload budget exhausted"));
            }
          }
        }
      }

      if (rule.sizing && !charge(bytes, sizeof(StyleSizing), options.maxOwnedBytes)) {
        return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style sizing payload budget exhausted"));
      }

      if (rule.scrollbarGlyphs) {
        if (!charge(bytes, sizeof(detail::ScrollbarGlyphRefs), options.maxOwnedBytes)) {
          return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Scrollbar literal payload budget exhausted"));
        }
        for (const auto &leaf : *rule.scrollbarGlyphs) {
          if (leaf && (!charge(bytes, sizeof(detail::ScrollbarGlyphLiteral), options.maxOwnedBytes) ||
                       !chargeString(leaf->text) || (leaf->source && !chargeString(*leaf->source)))) {
            return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Scrollbar literal payload budget exhausted"));
          }
        }
      }

      for (const auto &className : rule.selector.classes) {
        if (!charge(bytes, sizeof(std::string), options.maxOwnedBytes) || !chargeString(className)) {
          return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Style class payload budget exhausted"));
        }
      }
    }

    return {};
  };

  if (enabling) {
    allowed = account("DEFAULTS", nullptr);

    if (allowed) {
      allowed = account("THEME", &sheet_);
    }
  } else {
    for (const auto &layer : layerState_.layers) {
      if (!removing(layer)) {
        allowed = account(layer.name, replacement(layer));

        if (!allowed) {
          break;
        }
      }
    }
  }

  if (allowed && (adding || addingPreview)) {
    allowed = account(addingPreview ? "PREVIEW" : name, sheet);
  }

  if (!allowed) {
    return std::unexpected(allowed.error());
  }

  LayerMutationGuard guard(stagingLayers_, true);

  try {
    if (admitting) {
      auto frozenDocument = std::make_shared<PssDocument>(*document);
      detail::freezePssRoles(*frozenDocument);
      admittedDocument = std::move(frozenDocument);
      sheet = &admittedDocument->sheet;
    }

    const auto copySheetInto = [](StyleSheet &result, const StyleSheet *source) {
      if (!source) {
        return;
      }

      result.scope = source->scope;
      result.rules.reserve(source->rules.size());

      for (const auto &rule : source->rules) {
        StyleRule copied;

        copied.selector.type.assign(rule.selector.type.data(), rule.selector.type.size());
        copied.selector.id.assign(rule.selector.id.data(), rule.selector.id.size());
        copied.selector.state = rule.selector.state;
        copied.selector.readOnly = rule.selector.readOnly;
        copied.selector.classes.reserve(rule.selector.classes.size());

        for (const auto &className : rule.selector.classes) {
          copied.selector.classes.emplace_back(className.data(), className.size());
        }

        copied.declarations = rule.declarations;
        copied.scrollbarGlyphs = rule.scrollbarGlyphs;
        copied.shadowTexture = rule.shadowTexture;
        copied.sizing = rule.sizing;
        if (rule.roles) {
          copied.roles = std::make_shared<const std::vector<StyleRolePatch>>(*rule.roles);
        }
        result.rules.emplace_back();

        auto &destination = result.rules.back();

        destination.selector.type.swap(copied.selector.type);
        destination.selector.id.swap(copied.selector.id);
        destination.selector.classes.swap(copied.selector.classes);
        destination.selector.state = copied.selector.state;
        destination.selector.readOnly = copied.selector.readOnly;
        destination.declarations = copied.declarations;
        destination.scrollbarGlyphs = copied.scrollbarGlyphs;
        destination.shadowTexture = copied.shadowTexture;
        destination.sizing = copied.sizing;
        destination.roles = copied.roles;
      }
    };

    LayerState candidate;

    candidate.options = options;
    candidate.enabled = true;
    candidate.epoch = layerState_.epoch + enabling;
    candidate.nextId = layerState_.nextId;
    candidate.nextOrder = layerState_.nextOrder;
    candidate.owner = layerState_.owner + handoff;
    candidate.themeBase = layerState_.themeBase;
    candidate.preview = externalTheme || promoting || cancelling ? 0 : layerState_.preview;
    candidate.layers.reserve(layerCount);

    const auto append = [&](StyleTier nextTier, std::string_view nextName, const StyleSheet *value, std::uint64_t id,
                            std::uint64_t order, std::shared_ptr<const PssDocument> source = {}) {
      // Empty construction plus swaps avoids duplicate owning replacement payload in staging.
      candidate.layers.emplace_back(id, order, nextTier);

      auto &destination = candidate.layers.back();

      destination.name.assign(nextName.data(), nextName.size());
      copySheetInto(destination.sheet, value);
      destination.document = std::move(source);
    };

    if (enabling) {
      append(StyleTier::DEFAULTS, "DEFAULTS", nullptr, candidate.nextId++, candidate.nextOrder++);
      candidate.themeBase = candidate.nextId;
      append(StyleTier::THEME, "THEME", &sheet_, candidate.nextId++, candidate.nextOrder++);
    } else {
      for (const auto &layer : layerState_.layers) {
        if (!removing(layer)) {
          append(layer.tier, layer.name, replacement(layer), layer.id, layer.order, sourceFor(layer));
        }
      }
    }

    if (adding) {
      admittedId = candidate.nextId++;

      append(tier, name, sheet, admittedId, candidate.nextOrder++, admittedDocument);
    }

    if (addingPreview) {
      candidate.preview = candidate.nextId++;
      append(StyleTier::THEME, "PREVIEW", sheet, candidate.preview, candidate.nextOrder++);
    }

    std::optional<std::vector<Binding>> bindings;
    auto merged = mergeBindings(registrations, bindings);

    if (!merged) {
      return std::unexpected(merged.error());
    }

    if (lease) {
      allowed = validateLease(*lease);

      if (!allowed) {
        return std::unexpected(allowed.error());
      }
    }

    // A layered table owns all rules; the inactive legacy sheet is released at this commit.
    auto installed = install({}, std::move(*bindings), &candidate, false, lease, previewCapture,
                             previewing || promoting || cancelling || externalTheme);

    if (installed && (adding || admitting)) {
      *added = handle(admittedId, layerState_.epoch);
    }

    if (installed && previewing) {
      *added = handle(layerState_.preview, layerState_.epoch);
    }

    return installed;
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Style layer staging allocation failed"));
  }
}

std::expected<void, StyleError> StyleEngine::checkBoundary(bool completing) const {
  auto root = tree_.root();

  if (!root) {
    return std::unexpected(error(root.error(), "Style tree is unavailable"));
  }

  auto access = tree_.access(root->id(), true);

  if (!access) {
    return std::unexpected(error(access.error(), "Style mutation requires an idle UI tree"));
  }

  if (stagingLayers_ && !completing) {
    return std::unexpected(error(TreeError::WOULD_BLOCK, "Style layered staging is active"));
  }
  return {};
}

std::expected<Invalidation, StyleError> StyleEngine::bind(Node<Widget> node, StyleTarget target) {
  auto boundary = checkBoundary();

  if (!boundary) {
    return std::unexpected(boundary.error());
  }

  auto access = tree_.access(node.id(), true);

  if (!access) {
    return std::unexpected(error(access.error(), "Style target is unavailable"));
  }

  auto valid = validateStyleTarget(target);

  if (!valid) {
    return std::unexpected(valid.error());
  }

  LayerMutationGuard guard(stagingLayers_, true);

  try {
    auto bindings = bindings_;
    auto found = std::ranges::find(bindings, node, &Binding::node);

    if (found == bindings.end()) {
      // Prune stale observers before enforcing capacity; reuse cannot resurrect an old generation.
      std::erase_if(bindings, [&](const Binding &binding) {
        return !tree_.access(binding.node.id(), true);
      });

      if (bindings.size() >= maxBindings_) {
        return std::unexpected(error(TreeError::NODE_LIMIT, "Style binding budget exhausted"));
      }

      bindings.push_back({node, std::move(target)});
    } else {
      found->target = std::move(target);
    }

    return install(sheet_, std::move(bindings));
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Style allocation failed"));
  }
}

std::expected<Invalidation, StyleError> StyleEngine::bindBatch(std::span<const StyleRegistration> registrations) {
  auto boundary = checkBoundary();
  if (!boundary) {
    return std::unexpected(boundary.error());
  }
  LayerMutationGuard guard(stagingLayers_, true);

  try {
    std::optional<std::vector<Binding>> bindings;
    auto merged = mergeBindings(registrations, bindings);
    if (!merged) {
      return std::unexpected(merged.error());
    }
    return install(sheet_, std::move(*bindings));
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Style batch allocation failed"));
  }
}

std::expected<void, StyleError> StyleEngine::mergeBindings(std::span<const StyleRegistration> registrations,
                                                           std::optional<std::vector<Binding>> &destination) {
  auto boundary = checkBoundary(true);

  if (!boundary) {
    return std::unexpected(boundary.error());
  }

  bool identitiesValidated{};

  try {
    // Validate full identities before using slots as keys. Every admitted target belongs
    // to this tree's current generation; the temporary index owns no widget or metadata.
    std::map<std::size_t, std::optional<std::size_t>> positions;

    for (const auto &registration : registrations) {
      const auto node = registration.node;
      auto access = tree_.access(node.id(), true);

      if (!access) {
        return std::unexpected(error(access.error(), "Style target is unavailable"));
      }

      if (!positions.try_emplace(node.id().slot, std::nullopt).second) {
        return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Duplicate target in style batch"));
      }

      auto valid = validateStyleTarget(registration.target);

      if (!valid) {
        return std::unexpected(valid.error());
      }
    }

    identitiesValidated = true;

    destination.emplace(bindings_);
    auto &bindings = *destination;

    std::erase_if(bindings, [&](const Binding &binding) {
      return !tree_.access(binding.node.id(), true);
    });

    // Index surviving bindings without sorting them: custom defaults keep their original
    // evaluation order. Ordered lookup bounds identity work even for adversarial slot keys.
    for (std::size_t index = 0; index < bindings.size(); ++index) {
      auto found = positions.find(bindings[index].node.id().slot);

      if (found != positions.end()) {
        found->second = index;
      }
    }

    for (const auto &registration : registrations) {
      const auto position = positions.find(registration.node.id().slot)->second;

      if (position) {
        bindings[*position].target = registration.target;

        continue;
      }

      if (bindings.size() >= maxBindings_) {
        return std::unexpected(error(TreeError::NODE_LIMIT, "Style binding budget exhausted"));
      }

      bindings.push_back({registration.node, registration.target});
    }

    return {};
  } catch (const std::bad_alloc &) {
    // Argument errors preceded allocation in the original API. If building the index
    // fails, preserve that priority with an allocation-free scan; only this OOM path
    // pays quadratic duplicate detection. A completed validation needs no replay.
    if (!identitiesValidated) {
      for (std::size_t index = 0; index < registrations.size(); ++index) {
        const auto node = registrations[index].node;
        auto access = tree_.access(node.id(), true);

        if (!access) {
          return std::unexpected(error(access.error(), "Style target is unavailable"));
        }

        const auto preceding = registrations.first(index);

        if (std::ranges::find(preceding, node, &StyleRegistration::node) != preceding.end()) {
          return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Duplicate target in style batch"));
        }

        auto valid = validateStyleTarget(registrations[index].target);

        if (!valid) {
          return std::unexpected(valid.error());
        }
      }
    }

    return std::unexpected(error(TreeError::NO_MEMORY, "Style batch allocation failed"));
  }
}

std::expected<Invalidation, StyleError> StyleEngine::replace(StyleSheet sheet) {
  auto boundary = checkBoundary();

  if (!boundary) {
    return std::unexpected(boundary.error());
  }

  LayerMutationGuard guard(stagingLayers_, true);

  try {
    return install(std::move(sheet), std::vector<Binding>(bindings_), nullptr, true);
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Style allocation failed"));
  }
}

std::expected<Invalidation, StyleError> StyleEngine::replaceOwnedTheme(const StyleSheet &sheet,
                                                                       detail::StyleThemeLease lease) {
  auto boundary = checkBoundary();
  if (!boundary) {
    return std::unexpected(boundary.error());
  }
  auto authority = validateLease(lease);
  if (!authority) {
    return std::unexpected(authority.error());
  }
  LayerMutationGuard guard(stagingLayers_, true);
  try {
    return install(sheet, std::vector<Binding>(bindings_), nullptr, true, &lease);
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Live theme transfer allocation failed"));
  }
}

std::expected<Invalidation, StyleError> StyleEngine::replacePss(std::string_view source) {
  auto boundary = checkBoundary();

  if (!boundary) {
    return std::unexpected(boundary.error());
  }

  LayerMutationGuard guard(stagingLayers_, true);
  auto sheet = parsePss(source);

  if (!sheet) {
    return std::unexpected(sheet.error());
  }

  try {
    return install(*sheet, std::vector<Binding>(bindings_), nullptr, true);
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Style transfer allocation failed"));
  }
}

std::expected<Invalidation, StyleError> StyleEngine::refresh() {
  auto boundary = checkBoundary();

  if (!boundary) {
    return std::unexpected(boundary.error());
  }

  LayerMutationGuard guard(stagingLayers_, true);

  try {
    return install(sheet_, std::vector<Binding>(bindings_));
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Style allocation failed"));
  }
}

std::optional<CellStyle> StyleRolePalette::find(std::string_view name, StyleState state) const noexcept {
  if (state < StyleState::ANY || state > StyleState::CARET) {
    return std::nullopt;
  }
  const auto value = std::ranges::find(values, name, &StyleRoleValue::name);
  return value == values.end()
           ? std::nullopt
           : std::optional(value->states[state == StyleState::ANY ? 0 : static_cast<std::size_t>(state) - 1]);
}

std::shared_ptr<const StyleRolePalette> StyleRoleRegistration::snapshot() const noexcept {
  return state_ && state_->owner == std::this_thread::get_id() && state_->active && !state_->engine.expired() &&
             !state_->participation.expired()
           ? state_->palette
           : nullptr;
}

std::uint64_t StyleRoleRegistration::revision() const noexcept {
  return state_ && state_->owner == std::this_thread::get_id() && state_->active && !state_->engine.expired() &&
             !state_->participation.expired()
           ? state_->revision
           : 0;
}

std::expected<StyleRoleRegistration, StyleError> StyleEngine::registerRoles(Node<Widget> node,
                                                                            std::span<const std::string_view> names) {
  auto boundary = checkBoundary();
  if (!boundary) {
    return std::unexpected(boundary.error());
  }
  auto target = tree_.access(node.id(), false);
  if (!target) {
    return std::unexpected(error(target.error(), "Semantic target is unavailable"));
  }
  if (!roleLimits_.maxRegistrations || !roleLimits_.maxRolesPerRegistration || !roleLimits_.maxTotalRoles ||
      roleLimits_.maxRolesPerRegistration > roleLimits_.maxTotalRoles || names.empty() ||
      names.size() > roleLimits_.maxRolesPerRegistration || names.size() > roleLimits_.maxTotalRoles ||
      std::ranges::find(bindings_, node, &Binding::node) == bindings_.end()) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid semantic registration or limits"));
  }
  for (std::size_t index = 0; index < names.size(); ++index) {
    if (!detail::validStyleRoleName(names[index]) ||
        std::ranges::find(names.first(index), names[index]) != names.first(index).end()) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid or duplicate semantic role name"));
    }
  }
  LayerMutationGuard guard(stagingLayers_, true);

  try {
    RoleRegistry registrations(0);
    std::size_t roles = names.size();
    for (const auto &weak : roleRegistrations_ ? std::span(*roleRegistrations_)
                                               : std::span<const std::weak_ptr<detail::StyleRoleState>>{}) {
      if (auto current = weak.lock();
          current && current->active && !current->participation.expired() && tree_.access(current->node.id(), false)) {
        if (current->node == node || current->names.size() > roleLimits_.maxTotalRoles - roles) {
          return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Duplicate semantic target or role limit"));
        }
        roles += current->names.size();
        registrations.push_back(current);
      }
    }
    if (registrations.size() >= std::min(roleLimits_.maxRegistrations, maxBindings_)) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Semantic registration limit exhausted"));
    }
    StyleRoleRegistration result;
    result.state_ = std::make_shared<detail::StyleRoleState>();
    result.state_->node = node;
    result.state_->engine = lifetime_;
    result.participation_ = std::make_shared<const char>(char{});
    result.state_->participation = result.participation_;
    for (const auto name : names) {
      result.state_->names.emplace_back(name);
    }
    registrations.push_back(result.state_);
    auto candidate = registrations.empty() ? std::shared_ptr<const RoleRegistry>{}
                                           : std::make_shared<const RoleRegistry>(registrations);
    auto installed =
      install(sheet_, std::vector<Binding>(bindings_), nullptr, false, nullptr, nullptr, false, &candidate);
    if (!installed) {
      return std::unexpected(installed.error());
    }
    return result;
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Semantic registration allocation failed"));
  }
}

std::expected<StyleRoleRegistration, StyleError> StyleEngine::replaceRoles(const StyleRoleRegistration &registration,
                                                                           std::span<const std::string_view> names) {
  auto boundary = checkBoundary();

  if (!boundary) {
    return std::unexpected(boundary.error());
  }

  // Pin metadata, not participation: dropping the last consumer during staging must abort replacement.
  const auto state = registration.state_;

  if (!state || !state->active || state->participation.expired() || state->engine.lock() != lifetime_) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Semantic registration is not owned by this engine"));
  }

  auto target = tree_.access(state->node.id(), false);

  if (!target) {
    return std::unexpected(error(target.error(), "Semantic target is unavailable"));
  }
  if (!roleLimits_.maxRegistrations || !roleLimits_.maxRolesPerRegistration || !roleLimits_.maxTotalRoles ||
      roleLimits_.maxRolesPerRegistration > roleLimits_.maxTotalRoles || names.empty() ||
      names.size() > roleLimits_.maxRolesPerRegistration || names.size() > roleLimits_.maxTotalRoles ||
      std::ranges::find(bindings_, state->node, &Binding::node) == bindings_.end()) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid semantic replacement or limits"));
  }
  for (std::size_t index = 0; index < names.size(); ++index) {
    if (!detail::validStyleRoleName(names[index]) ||
        std::ranges::find(names.first(index), names[index]) != names.first(index).end()) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid or duplicate semantic role name"));
    }
  }
  if (std::ranges::equal(names, state->names)) {
    return registration;
  }

  LayerMutationGuard guard(stagingLayers_, true);

  try {
    RoleRegistry registrations(0);
    std::size_t roles = names.size();

    for (const auto &weak : roleRegistrations_ ? std::span(*roleRegistrations_)
                                               : std::span<const std::weak_ptr<detail::StyleRoleState>>{}) {
      if (auto current = weak.lock(); current && current != state && current->active &&
                                      !current->participation.expired() && tree_.access(current->node.id(), false)) {
        if (current->names.size() > roleLimits_.maxTotalRoles - roles) {
          return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Semantic role limit exhausted"));
        }

        roles += current->names.size();
        registrations.push_back(current);
      }
    }
    if (registrations.size() >= std::min(roleLimits_.maxRegistrations, maxBindings_)) {
      return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Semantic registration limit exhausted"));
    }

    StyleRoleRegistration result;
    result.state_ = std::make_shared<detail::StyleRoleState>();
    result.state_->node = state->node;
    result.state_->engine = lifetime_;
    result.participation_ = std::make_shared<const char>(char{});
    result.state_->participation = result.participation_;

    for (const auto name : names) {
      result.state_->names.emplace_back(name);
    }

    registrations.push_back(result.state_);

    auto candidate = std::make_shared<const RoleRegistry>(registrations);
    auto installed = install(sheet_, std::vector<Binding>(bindings_), nullptr, false, nullptr, nullptr, false,
                             &candidate, state.get());

    if (!installed) {
      return std::unexpected(installed.error());
    }

    return result;
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Semantic replacement allocation failed"));
  }
}

std::expected<Invalidation, StyleError> StyleEngine::unregisterRoles(const StyleRoleRegistration &registration) {
  auto boundary = checkBoundary();
  if (!boundary) {
    return std::unexpected(boundary.error());
  }
  const auto state = registration.state_;
  if (!state || !state->active || state->engine.lock() != lifetime_) {
    return std::unexpected(error(TreeError::INVALID_ARGUMENT, "Semantic registration is not owned by this engine"));
  }
  auto target = tree_.access(state->node.id(), false);
  if (!target) {
    return std::unexpected(error(target.error(), "Semantic target is unavailable"));
  }
  LayerMutationGuard guard(stagingLayers_, true);

  try {
    RoleRegistry registrations(0);
    for (const auto &weak : roleRegistrations_ ? std::span(*roleRegistrations_)
                                               : std::span<const std::weak_ptr<detail::StyleRoleState>>{}) {
      if (auto current = weak.lock(); current && current != state && current->active) {
        registrations.push_back(current);
      }
    }
    auto candidate = registrations.empty() ? std::shared_ptr<const RoleRegistry>{}
                                           : std::make_shared<const RoleRegistry>(registrations);
    auto installed =
      install(sheet_, std::vector<Binding>(bindings_), nullptr, false, nullptr, nullptr, false, &candidate);
    if (installed) {
      state->active = false;
    }
    return installed;
  } catch (const std::bad_alloc &) {
    return std::unexpected(error(TreeError::NO_MEMORY, "Semantic unregistration allocation failed"));
  }
}

std::uint64_t StyleEngine::revision() const noexcept {
  return revision_;
}

std::expected<Invalidation, StyleError>
StyleEngine::install(StyleSheet sheet, std::vector<Binding> &&bindings, LayerState *candidate, bool wholeReplace,
                     const detail::StyleThemeLease *lease, const PreviewCapture *previewCapture, bool notifyTheme,
                     std::shared_ptr<const RoleRegistry> *roleCandidate, detail::StyleRoleState *replacedRole) {
  if (previewCapture) {
    auto valid = validatePreviewCapture(*previewCapture);

    if (!valid) {
      return std::unexpected(valid.error());
    }
  }
  if (lease) {
    auto validLease = validateLease(*lease);
    if (!validLease) {
      return std::unexpected(validLease.error());
    }
  }
  if (wholeReplace && layerState_.enabled && layerState_.epoch == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(error(TreeError::IDENTITY_EXHAUSTED, "Style layer epoch exhausted"));
  }
  auto valid = validate(sheet);

  if (!valid) {
    return std::unexpected(valid.error());
  }

  if (revision_ == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(error(TreeError::IDENTITY_EXHAUSTED, "Style revision exhausted"));
  }

  auto root = tree_.root();

  if (!root) {
    return std::unexpected(error(root.error(), "Style tree is unavailable"));
  }

  std::expected<Invalidation, StyleError> result = Invalidation::NONE;
  auto edited = tree_.edit(*root, [&](Widget &) {
    try {
      if (wholeReplace) {
        for (auto &rule : sheet.rules) {
          if (rule.roles) {
            rule.roles = std::make_shared<const std::vector<StyleRolePatch>>(*rule.roles);
          }
        }
        auto frozenValid = validate(sheet);
        if (!frozenValid) {
          result = std::unexpected(frozenValid.error());
          return;
        }
      }
      struct PreparedStyle {
        std::shared_ptr<const StyleSnapshot> style;
        std::shared_ptr<const detail::PreparedGlyphProfiles> glyphs;
      };
      struct PreparedRole {
        std::shared_ptr<detail::StyleRoleState> registration;
        std::shared_ptr<const StyleRolePalette> palette;
      };
      struct PreparedTransaction {
        std::vector<PreparedStyle> staged = std::vector<PreparedStyle>(0);
        std::optional<std::vector<PreparedRole>> roles;
        StyleBlockIndex<StyleSnapshot> snapshots;
        StyleBlockIndex<std::array<FrameAppearance, 6>> frames;
        StyleBlockIndex<std::array<ScrollbarAppearance, 6>> scrollbars;
        StyleBlockIndex<std::array<ScrollbarThumbAppearance, 6>> thumbs;
        StyleBlockIndex<detail::StyleGlyphBlock> glyphs;
      };
      std::optional<PreparedTransaction> transaction;
      Invalidation invalidation = roleCandidate ? Invalidation::PAINT : Invalidation::NONE;

      std::erase_if(bindings, [&](const Binding &binding) {
        return !tree_.access(binding.node.id(), true);
      });
      {
        // Defaults and allocation hooks cannot mutate the tree or reenter style publication.
        WidgetTree::Borrow frameGuard(tree_, true);
        transaction.emplace();
        auto &staged = transaction->staged;
        auto &snapshots = transaction->snapshots;
        staged.reserve(bindings.size());

        // This index owns only live/staged values for one transaction; retirement leaves no pool behind.
        const StyleSnapshot *lastSeeded{};
        for (const auto &binding : bindings) {
          auto widget = tree_.access(binding.node.id(), false);
          if (!widget) {
            result = std::unexpected(error(widget.error(), "Style target became unavailable before snapshot sharing"));
            return;
          }

          const auto &previous = (*widget)->computedStyle_;
          if (previous && previous.get() != lastSeeded) {
            const auto hash = previous->contentHash();
            const auto bucket = snapshots.equal_range(hash);
            if (std::none_of(bucket.first, bucket.second, [&](const auto &entry) {
                  return entry.second == previous || *entry.second == *previous;
                })) {
              snapshots.emplace(hash, previous);
            }

            seedStyleBlock(transaction->frames, previous->blocks_.frame);
            seedStyleBlock(transaction->scrollbars, previous->blocks_.scrollbar);
            seedStyleBlock(transaction->thumbs, previous->blocks_.thumb);
            seedStyleBlock(transaction->glyphs, previous->blocks_.glyphs);
            lastSeeded = previous.get();
          }
        }

        for (const auto &binding : bindings) {
          auto widget = tree_.access(binding.node.id(), false);
          if (!widget) {
            result = std::unexpected(error(widget.error(), "Style target became unavailable during staging"));
            return;
          }
          const bool readOnly = (*widget)->styleReadOnly();
          auto defaults = (*widget)->styleDefaults();
          auto next = wholeReplace ? (!sheet.scope || *sheet.scope == binding.node.id()
                                        ? resolveStyle(sheet, binding.target, defaults, readOnly)
                                        : defaults)
                                   : resolve(sheet, candidate ? *candidate : layerState_, binding.target, defaults,
                                             binding.node.id(), readOnly);

          if (next.minWidth < 0) {
            result = std::unexpected(error(TreeError::INVALID_ARGUMENT, "Widget default minimum width is negative"));

            return;
          }

          if (next.shadow && ((next.shadow->mode < ShadowMode::NONE || next.shadow->mode > ShadowMode::SOLID) ||
                              next.shadow->opacity > 100)) {
            result = std::unexpected(error(TreeError::INVALID_ARGUMENT, "Invalid widget shadow defaults"));
            return;
          }

          if (!next.shadow && !next.shadowTexture.empty()) {
            result = std::unexpected(error(TreeError::INVALID_ARGUMENT, "A shadow texture requires shadow appearance"));
            return;
          }

          next.shadowPaint.reset();
          if (next.shadow && !next.shadowTexture.empty()) {
            const GlyphSelection selection{next.glyphs[0].profile.value_or(GlyphProfile::DEFAULT),
                                           next.glyphs[0].fallback.value_or(GlyphFallback::UNICODE_GLYPHS)};
            const auto previousPaint =
              (*widget)->computedStyle_ ? (*widget)->computedStyle_->texturedShadow() : nullptr;
            if (previousPaint && previousPaint->tile && previousPaint->source == next.shadowTexture &&
                previousPaint->selection == selection && previousPaint->tile->policy() == widthPolicy_) {
              next.shadowPaint = previousPaint->appearance == *next.shadow
                                   ? previousPaint
                                   : std::make_shared<const PreparedTexturedShadow>(*next.shadow, next.shadowTexture,
                                                                                    previousPaint->tile, 0, selection);
            } else {
              auto tile = next.shadowTexture.prepare(widthPolicy_, selection);

              if (!tile) {
                const auto kind = tile.error() == ShadowTextureError::ALLOCATION_FAILURE ? TreeError::NO_MEMORY
                                                                                         : TreeError::INVALID_ARGUMENT;
                result = std::unexpected(error(kind, "Shadow texture preparation failed"));
                return;
              }

              next.shadowPaint =
                std::make_shared<const PreparedTexturedShadow>(*next.shadow, next.shadowTexture, *tile, 0, selection);
            }
          }

          const auto policy =
            detail::effectiveSizePolicy(**widget, next.minWidth, next.sizing ? &*next.sizing : nullptr);

          if (!policy) {
            result =
              std::unexpected(error(policy.error(), "Style sizing conflicts with widget SizePolicy hard bounds"));

            return;
          }

          const auto &previous = (*widget)->computedStyle_;
          const auto *previousSizing = previous ? previous->sizing() : defaults.sizing ? &*defaults.sizing : nullptr;
          const bool sizingChanged =
            bool(previousSizing) != next.sizing.has_value() || (previousSizing && *previousSizing != *next.sizing);

          const auto *previousShadow = previous ? previous->shadow() : defaults.shadow ? &*defaults.shadow : nullptr;
          const bool previousHasShadow = previousShadow && previousShadow->mode != ShadowMode::NONE;
          const bool nextHasShadow = next.shadow && next.shadow->mode != ShadowMode::NONE;

          if ((previous ? previous->minWidth : defaults.minWidth) != next.minWidth || sizingChanged ||
              previousHasShadow != nextHasShadow) {
            invalidation = Invalidation::LAYOUT;
          } else if (invalidation == Invalidation::NONE &&
                     (previous ? !matchesPreparedStyle(*previous, next)
                               : defaults != next || !samePreparedShadow(defaults.shadowPaint, next.shadowPaint))) {
            invalidation = Invalidation::PAINT;
          }

          std::size_t failedLiteral = detail::SCROLLBAR_LITERAL_GLYPH_COUNT * 6;
          auto glyphs = detail::GlyphProfileAccess::prepare(**widget, next, nullptr, nullptr, &failedLiteral);

          if (!glyphs) {
            result = std::unexpected(error(glyphs.error(), "Glyph profile preparation failed"));
            if (failedLiteral < detail::SCROLLBAR_LITERAL_GLYPH_COUNT * 6) {
              const auto index = failedLiteral % detail::SCROLLBAR_LITERAL_GLYPH_COUNT;
              const auto &leaf = (*next.scrollbarGlyphs)[failedLiteral / detail::SCROLLBAR_LITERAL_GLYPH_COUNT][index];
              auto &failure = result.error();
              failure.line = leaf->line;
              failure.column = leaf->column;
              failure.property =
                detail::PSS_PROPERTY_NAMES[static_cast<std::size_t>(PssProperty::SCROLLBAR_HORIZONTAL_TRACK_GLYPH) +
                                           index]
                  .data();
              const auto *layers = candidate ? candidate : &layerState_;
              const Layer *origin{};
              std::optional<Rank> originRank;
              if (!wholeReplace && layers->enabled) {
                const auto state = STYLE_STATES[failedLiteral / detail::SCROLLBAR_LITERAL_GLYPH_COUNT];
                visitLayerRules(*layers, binding.node.id(),
                                [&](const StyleRule &rule, auto &&makeRank, const Layer &layer) {
                                  if (!rule.scrollbarGlyphs || !(*rule.scrollbarGlyphs)[index] ||
                                      !matches(rule.selector, binding.target, state, readOnly)) {
                                    return;
                                  }

                                  const auto rank = makeRank();

                                  if (!originRank || rank >= *originRank) {
                                    origin = &layer;
                                    originRank = rank;
                                  }
                                });
              }
              if (origin) {
                failure.layerId = origin->id;
              }
            }

            return;
          }

          std::shared_ptr<const StyleSnapshot> snapshot;
          if (!staged.empty() && matchesPreparedStyle(*staged.back().style, next)) {
            // Common control runs share a value without rehashing its absent extension states.
            snapshot = staged.back().style;
          } else {
            const auto hash = StyleSnapshot::contentHash(next);
            const auto bucket = snapshots.equal_range(hash);
            auto shared = std::find_if(bucket.first, bucket.second, [&](const auto &entry) {
              return matchesPreparedStyle(*entry.second, next);
            });
            if (shared != bucket.second) {
              snapshot = shared->second;
            } else {
              detail::StyleSnapshotBlocks blocks;
              if (next.frame != std::array<FrameAppearance, 6>{}) {
                blocks.frame = shareStyleBlock(transaction->frames, next.frame);
              }
              if (next.scrollbar != std::array<ScrollbarAppearance, 6>{}) {
                blocks.scrollbar = shareStyleBlock(transaction->scrollbars, next.scrollbar);
              }
              if (next.scrollbarThumbSegments) {
                blocks.thumb = shareStyleBlock(transaction->thumbs, *next.scrollbarThumbSegments);
              }
              if (next.glyphs != std::array<GlyphAppearance, 6>{} || next.scrollbarGlyphs.has_value() || next.sizing ||
                  next.shadow || next.sliderParts) {
                detail::StyleGlyphBlock block{next.glyphs};
                if (next.shadowPaint) {
                  block.shadow = next.shadowPaint;
                } else if (next.shadow) {
                  block.shadow = *next.shadow;
                }
                if (next.scrollbarGlyphs.has_value()) {
                  block.literals = std::make_shared<const detail::ScrollbarGlyphStates>(*next.scrollbarGlyphs);
                }
                if (next.sizing) {
                  block.sizing = std::make_shared<const StyleSizing>(*next.sizing);
                }
                if (next.sliderParts) {
                  block.sliderParts = std::make_shared<const std::array<SliderAppearance, 6>>(*next.sliderParts);
                }
                blocks.glyphs = shareStyleBlock(transaction->glyphs, block);
              }

              snapshot = std::make_shared<const StyleSnapshot>(StyleSnapshot::PreparedTag{}, next, std::move(blocks));
              snapshots.emplace(hash, snapshot);
            }
          }
          staged.push_back({std::move(snapshot), std::move(*glyphs)});
        }

        const auto &registry = roleCandidate ? *roleCandidate : roleRegistrations_;
        const auto registrations =
          registry ? std::span(*registry) : std::span<const std::weak_ptr<detail::StyleRoleState>>{};
        for (const auto &weak : registrations) {
          auto registration = weak.lock();
          if (!registration || !registration->active || registration->participation.expired()) {
            continue;
          }
          const auto binding = std::ranges::find(bindings, registration->node, &Binding::node);
          if (binding == bindings.end()) {
            continue;
          }
          auto widget = tree_.access(binding->node.id(), false);
          if (!widget) {
            result = std::unexpected(error(widget.error(), "Semantic target became unavailable during staging"));
            return;
          }
          const auto &layers = candidate ? *candidate : layerState_;
          const auto visit = [&](auto &&apply) {
            if (!wholeReplace && layers.enabled) {
              visitLayerRules(layers, binding->node.id(), [&](const StyleRule &rule, auto &&makeRank, const Layer &) {
                apply(rule, makeRank);
              });
            } else if (!sheet.scope || *sheet.scope == binding->node.id()) {
              for (std::size_t index = 0; index < sheet.rules.size(); ++index) {
                const auto &rule = sheet.rules[index];
                apply(rule, [&] {
                  return Rank{StyleTier::DEFAULTS, specificity(rule.selector), 0, index};
                });
              }
            }
          };
          const auto index = static_cast<std::size_t>(binding - bindings.begin());
          auto palette =
            projectRoles(*registration, *staged[index].style, binding->target, (*widget)->styleReadOnly(), visit);
          auto published = registration->palette;
          if (!published || *published != palette) {
            published = std::make_shared<const StyleRolePalette>(std::move(palette));
            if (invalidation == Invalidation::NONE) {
              invalidation = Invalidation::PAINT;
            }
          }
          if (!transaction->roles) {
            transaction->roles.emplace(0);
          }
          transaction->roles->push_back({std::move(registration), std::move(published)});
        }
      }

      // No external code runs from here through commit. Revalidate before the sole invalidation.
      auto rootAccess = tree_.access(root->id(), true);
      if (!rootAccess) {
        result = std::unexpected(error(rootAccess.error(), "Style tree changed during staging"));
        return;
      }
      for (const auto &binding : bindings) {
        auto widget = tree_.access(binding.node.id(), true);

        if (!widget) {
          result = std::unexpected(error(widget.error(), "Style target changed during staging"));

          return;
        }
      }

      if (lease) {
        auto validLease = validateLease(*lease);
        if (!validLease) {
          result = std::unexpected(validLease.error());
          return;
        }
      }

      if (previewCapture) {
        auto valid = validatePreviewCapture(*previewCapture);

        if (!valid) {
          result = std::unexpected(valid.error());

          return;
        }
      }

      if (replacedRole) {
        if (!replacedRole->active || replacedRole->participation.expired()) {
          result = std::unexpected(error(TreeError::INVALID_ARGUMENT, "Semantic consumer retired during replacement"));
          return;
        }

        auto target = tree_.access(replacedRole->node.id(), true);

        if (!target) {
          result = std::unexpected(error(target.error(), "Semantic target changed during replacement"));
          return;
        }
      }

      auto receiver = notifyTheme || wholeReplace ? themeReceiver_.lock() : nullptr;
      if (receiver && (receiver->retired || !tree_.access(receiver->node.id(), true))) {
        receiver.reset();
      }
      if (receiver && receiver->visible && invalidation == Invalidation::NONE) {
        const auto eligible = tree_.inputEligible(receiver->node);
        if (eligible && *eligible) {
          invalidation = Invalidation::PAINT;
        }
      }

      if (invalidation != Invalidation::NONE) {
        auto requested = tree_.invalidate(*root, invalidation);

        if (!requested) {
          result = std::unexpected(error(requested.error(), "Style invalidation rejected"));

          return;
        }
      }

      for (std::size_t index = 0; index < bindings.size(); ++index) {
        auto widget = tree_.access(bindings[index].node.id(), true);

        detail::GlyphProfileAccess::commit(**widget, std::move(transaction->staged[index].glyphs));
        (*widget)->computedStyle_ = std::move(transaction->staged[index].style);
        (*widget)->styleRevision_ = revision_ + 1;
      }

      if (transaction->roles) {
        for (auto &role : *transaction->roles) {
          if (!role.registration->active || role.registration->participation.expired()) {
            continue;
          }
          role.registration->palette = std::move(role.palette);
          role.registration->revision = revision_ + 1;
        }
      }
      if (replacedRole) {
        replacedRole->active = false;
      }
      if (roleCandidate) {
        roleRegistrations_.swap(*roleCandidate);
      }

      sheet_.rules.swap(sheet.rules);
      sheet_.scope = sheet.scope;
      bindings_.swap(bindings);
      if (candidate) {
        layerState_.layers.swap(candidate->layers);
        layerState_.options = candidate->options;
        layerState_.epoch = candidate->epoch;
        layerState_.nextId = candidate->nextId;
        layerState_.nextOrder = candidate->nextOrder;
        layerState_.owner = candidate->owner;
        layerState_.themeBase = candidate->themeBase;
        layerState_.preview = candidate->preview;
        layerState_.enabled = candidate->enabled;
      } else if (wholeReplace && layerState_.enabled) {
        layerState_.layers.clear();
        layerState_.enabled = false;
        layerState_.themeBase = 0;
        layerState_.preview = 0;
        ++layerState_.epoch;
      }
      ++revision_;
      if (receiver) {
        receiver->dirty = true;
      }
      result = invalidation;
    } catch (const std::bad_alloc &) {
      result = std::unexpected(error(TreeError::NO_MEMORY, "Style staging allocation failed"));
    } catch (...) {
      result = std::unexpected(error(TreeError::CALLBACK_FAILED, "Widget style defaults threw"));
    }
  });

  if (!edited) {
    return std::unexpected(error(edited.error(), "Style transaction rejected"));
  }

  return result;
}
} // namespace portals
