// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/render.hpp>

#include <array>

namespace portals::detail::cell_shadow {
struct ShadowRegions {
  std::array<CellRect, 4> areas{*CellRect::from({}, {}), *CellRect::from({}, {}), *CellRect::from({}, {}),
                                *CellRect::from({}, {})};
};

inline ShadowRegions shadowRegions(const ShadowCommand &command, CellRect surface) noexcept {
  ShadowRegions result;
  const auto area = command.area.intersection(command.clip).intersection(surface);
  const auto covered = area.intersection(command.occluder);

  if (covered.empty()) {
    result.areas[0] = area;
    return result;
  }

  result.areas[0] = *CellRect::from(area.origin(), {area.size().width, covered.origin().y - area.origin().y});
  result.areas[1] =
    *CellRect::from({area.origin().x, covered.bottom()}, {area.size().width, area.bottom() - covered.bottom()});
  result.areas[2] = *CellRect::from({area.origin().x, covered.origin().y},
                                    {covered.origin().x - area.origin().x, covered.size().height});
  result.areas[3] =
    *CellRect::from({covered.right(), covered.origin().y}, {area.right() - covered.right(), covered.size().height});
  return result;
}

inline ShadowCommand shadowGeometry(const TexturedShadowCommand &command) noexcept {
  const auto &appearance = command.paint->appearance;

  return {command.area,       command.clip,    command.occluder, appearance.color,
          appearance.opacity, appearance.mode, command.paint->z};
}

inline std::expected<void, RenderError> checkShadow(const ShadowCommand &shadow, CellRect surface,
                                                    const RenderLimits &limits, std::size_t &work) noexcept {
  if ((shadow.mode != ShadowMode::NONE && shadow.mode != ShadowMode::OVERLAY && shadow.mode != ShadowMode::SOLID) ||
      shadow.opacity > 100) {
    return std::unexpected(RenderError{RenderErrorKind::INVALID_SHADOW});
  }

  if (shadow.mode == ShadowMode::NONE || (shadow.mode == ShadowMode::OVERLAY && shadow.opacity == 0)) {
    return {};
  }

  for (const auto area : shadowRegions(shadow, surface).areas) {
    const auto width = static_cast<std::size_t>(area.size().width);
    const auto height = static_cast<std::size_t>(area.size().height);

    if (height != 0 && width > (limits.max_work - work) / height / 2) {
      return std::unexpected(RenderError{RenderErrorKind::WORK_LIMIT});
    }

    work += 2 * width * height;
  }

  return {};
}

inline std::expected<void, RenderError> checkTexturedShadow(const TexturedShadowCommand &command, CellRect surface,
                                                            WidthPolicy policy, const RenderLimits &limits,
                                                            std::size_t &textBytes, std::size_t &work) noexcept {
  if (!command.paint || !command.paint->tile || command.paint->source.empty()) {
    return std::unexpected(RenderError{RenderErrorKind::INVALID_SHADOW});
  }

  const auto &tile = *command.paint->tile;

  if (tile.policy() != policy) {
    return std::unexpected(RenderError{RenderErrorKind::POLICY_MISMATCH});
  }

  if (tile.byteSize() > limits.max_text_bytes - textBytes) {
    return std::unexpected(RenderError{RenderErrorKind::TEXT_BYTE_LIMIT});
  }

  textBytes += tile.byteSize();

  return checkShadow(shadowGeometry(command), surface, limits, work);
}

// The standalone renderer has already admitted its full paint cost. The owning
// scene substitutes budgeted cell access and observes actual opaque footprints.
struct CellAccess {
  const GraphemeText &space;

  void step() const noexcept {
  }

  void opaque(CellRect) const noexcept {
  }

  std::expected<void, CellBufferError> restyle(CellBuffer &buffer, CellPoint point, CellStyle style) const noexcept {
    return buffer.restyle(point, style);
  }

  std::expected<void, CellBufferError> blank(CellBuffer &buffer, CellPoint point, CellStyle style) const {
    return buffer.put(point, space, 0, style);
  }

  std::expected<void, CellBufferError> put(CellBuffer &buffer, CellPoint point, const GraphemeText &text,
                                           std::size_t index, CellStyle style) const {
    return buffer.put(point, text, index, style);
  }
};

inline RgbColor tinted(RgbColor original, RgbColor color, std::uint8_t opacity) noexcept {
  const auto blend = [opacity](std::uint8_t from, std::uint8_t to) {
    return static_cast<std::uint8_t>((from * (100 - opacity) + to * opacity + 50) / 100);
  };

  return {blend(original.red, color.red), blend(original.green, color.green), blend(original.blue, color.blue)};
}

inline CellStyle shadowStyle(CellStyle original, const ShadowCommand &command) noexcept {
  if (command.mode == ShadowMode::SOLID) {
    return {.background = command.color};
  }

  if (original.foreground) {
    original.foreground = tinted(*original.foreground, command.color, command.opacity);
  }

  if (original.background) {
    original.background = tinted(*original.background, command.color, command.opacity);
  }

  return original;
}

template <class Access>
std::expected<void, CellBufferError> paintShadowGrapheme(CellBuffer &buffer, CellRect footprint, CellStyle original,
                                                         const ShadowCommand &command, Access &access) {
  const auto style = shadowStyle(original, command);

  if (command.mode == ShadowMode::OVERLAY) {
    return access.restyle(buffer, footprint.origin(), style);
  }

  for (auto column = footprint.origin().x; column < footprint.right(); ++column) {
    const auto changed = access.blank(buffer, {column, footprint.origin().y}, style);

    if (!changed) {
      return changed;
    }
  }

  return {};
}

template <class Access>
std::expected<void, CellBufferError> paintShadowRegion(CellBuffer &buffer, CellRect area, CellRect clip,
                                                       const ShadowCommand &command, Access &access) {
  for (auto y = area.origin().y; y < area.bottom(); ++y) {
    for (auto x = area.origin().x; x < area.right();) {
      access.step();
      const auto cell = *buffer.at({x, y});
      const auto lead = cell.cell.kind == CellKind::CONTINUATION ? x - 1 : x;
      const auto first = *buffer.at({lead, y});
      const auto footprint = *CellRect::from({lead, y}, {first.cell.columns, 1});

      x = footprint.right();

      if (!clip.contains(footprint) || !footprint.intersection(command.occluder).empty()) {
        continue;
      }

      const auto painted = paintShadowGrapheme(buffer, footprint, first.style, command, access);

      if (!painted) {
        return painted;
      }

      if (command.mode == ShadowMode::SOLID) {
        access.opaque(footprint);
      }
    }
  }

  return {};
}

template <class Access>
std::expected<void, CellBufferError> paintShadow(CellBuffer &buffer, const ShadowCommand &command, CellRect surface,
                                                 Access &access) {
  if (command.mode == ShadowMode::NONE || (command.mode == ShadowMode::OVERLAY && command.opacity == 0)) {
    return {};
  }

  const auto clip = command.clip.intersection(surface);

  for (const auto area : shadowRegions(command, surface).areas) {
    const auto painted = paintShadowRegion(buffer, area, clip, command, access);

    if (!painted) {
      return painted;
    }
  }

  return {};
}

inline std::optional<std::size_t> textureCell(const TexturedShadowCommand &command, std::int32_t x,
                                              std::int32_t y) noexcept {
  const auto &tile = *command.paint->tile;
  const auto size = tile.size();
  // Expand before subtracting: two int32 coordinates need not have an int32 difference.
  const auto column = (static_cast<std::int64_t>(x) - command.area.origin().x) % size.width;
  const auto row = (static_cast<std::int64_t>(y) - command.area.origin().y) % size.height;

  return tile.graphemeIndex(static_cast<std::size_t>((column + size.width) % size.width),
                            static_cast<std::size_t>((row + size.height) % size.height));
}

inline bool textureCovers(const TexturedShadowCommand &command, CellRect footprint, CellRect clip) noexcept {
  if (!command.area.contains(footprint) || !clip.contains(footprint) ||
      !footprint.intersection(command.occluder).empty()) {
    return false;
  }

  for (auto column = footprint.origin().x; column < footprint.right(); ++column) {
    if (!textureCell(command, column, footprint.origin().y)) {
      return false;
    }
  }

  return true;
}

template <class Access>
std::expected<void, CellBufferError> paintTextureGrapheme(CellBuffer &buffer, CellRect footprint, CellStyle original,
                                                          const TexturedShadowCommand &command,
                                                          const ShadowCommand &geometry, Access &access) {
  if (geometry.mode == ShadowMode::OVERLAY) {
    return access.restyle(buffer, footprint.origin(), shadowStyle(original, geometry));
  }

  const CellStyle style{.foreground = geometry.color, .background = original.background};

  for (auto column = footprint.origin().x; column < footprint.right(); ++column) {
    const auto changed = access.put(buffer, {column, footprint.origin().y}, command.paint->tile->text(),
                                    *textureCell(command, column, footprint.origin().y), style);

    if (!changed) {
      return changed;
    }
  }

  return {};
}

template <class Access>
std::expected<void, CellBufferError> paintTextureRegion(CellBuffer &buffer, CellRect region, CellRect clip,
                                                        const TexturedShadowCommand &command, Access &access) {
  const auto geometry = shadowGeometry(command);

  for (auto y = region.origin().y; y < region.bottom(); ++y) {
    for (auto x = region.origin().x; x < region.right();) {
      access.step();
      const auto cell = *buffer.at({x, y});
      const auto lead = cell.cell.kind == CellKind::CONTINUATION ? x - 1 : x;
      const auto first = *buffer.at({lead, y});
      const auto footprint = *CellRect::from({lead, y}, {first.cell.columns, 1});

      x = footprint.right();

      if (!textureCovers(command, footprint, clip)) {
        continue;
      }

      const auto changed = paintTextureGrapheme(buffer, footprint, first.style, command, geometry, access);

      if (!changed) {
        return changed;
      }

      if (geometry.mode == ShadowMode::SOLID) {
        access.opaque(footprint);
      }
    }
  }

  return {};
}

template <class Access>
std::expected<void, CellBufferError> paintShadow(CellBuffer &buffer, const TexturedShadowCommand &command,
                                                 CellRect surface, Access &access) {
  const auto geometry = shadowGeometry(command);

  if (geometry.mode == ShadowMode::NONE || (geometry.mode == ShadowMode::OVERLAY && geometry.opacity == 0)) {
    return {};
  }

  const auto clip = command.clip.intersection(surface);

  for (const auto area : shadowRegions(geometry, surface).areas) {
    const auto painted = paintTextureRegion(buffer, area, clip, command, access);

    if (!painted) {
      return painted;
    }
  }

  return {};
}

} // namespace portals::detail::cell_shadow
