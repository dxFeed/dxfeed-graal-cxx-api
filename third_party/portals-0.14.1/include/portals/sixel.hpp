// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/scene_writer.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace portals {
/** @brief Number of vertical graphics pixels in one encoded SIXEL band.
 * Work estimates round each processed column up to a complete band, including
 * the unused rows of a partial final band.
 */
inline constexpr std::uint32_t SIXEL_BAND_HEIGHT = 6;

/** @brief Additional logical work units per active anchor and rounded-band pixel, per encoding pass.
 * This bounds color comparison work; it measures neither bytes nor resident memory.
 * For W processed columns, B intersected bands and P encoding passes, the additional allowance is
 * P * W * B * SIXEL_BAND_HEIGHT * active anchor count * this value. B includes partial first and
 * final bands. For visible height H at an unknown vertical offset, ceil((H + 5) / 6) bounds B.
 * This is additional to ordinary palette, sampling, traversal and emitted-byte work.
 * Two-pass encoding uses P=2; optional staging uses P=1. Callers must check arithmetic overflow.
 */
inline constexpr std::size_t SIXEL_COLOR_WORK_PER_ANCHOR = 32;

/** @brief Bounds for one screen-origin SIXEL image, in terminal graphics pixels. */
struct SixelRendererOptions {
  /** @brief Maximum DCS extent in 1..65535 units, including transparent prefix from the screen origin. */
  CanvasPixelSize max_encoded_extent{1920, 1080};
  /** @brief Preferred work reservation in 1..4096 units; 1 retains exact per-call admission.
   * Larger values reduce accounting overhead for sequential use of one preparation.
   * Live unused credits temporarily reduce that preparation's shared availability;
   * they are returned before encoded allocation and on every provider exit.
   * Cancellation is still checked at most 4096 logical work units apart.
   */
  std::size_t work_reservation_units{1};
  /** @brief Optional single-pass staging block size in bytes; 0 retains two-pass encoding.
   * Positive values up to 1 MiB enable at most 64 temporary scratch blocks.
   * Scratch, encoded, metadata, allocation and work limits remain independent;
   * final exact encoded storage is admitted while staging is still charged.
   * All staging is released before return, including on failure or cancellation.
   */
  std::size_t staging_chunk_bytes{};
  /** @brief Owned RGB anchors, active only through exact_color_count; unused entries are ignored.
   * Each active color receives a stable reserved palette register for this renderer's lifetime.
   * Supply all session/theme colors before creation; duplicate active RGB values are rejected.
   * SIXEL RGB channels are integer percentages, rounded to the nearest representable value;
   * exact matching selects the anchor register but cannot promise an exact 8-bit terminal color.
   */
  std::array<RgbColor, 16> exact_colors{};
  /** @brief Number of active exact_colors entries, from zero through 16; zero preserves RGB332 output. */
  std::size_t exact_color_count{};
};

/** @brief Create an optional fixed-palette SIXEL provider without terminal I/O or detection.
 * @param qualifiedProfile Explicit host qualification, including nonzero identity/revision
 * and the writer's three required erase/padding guarantees plus screen_origin=true.
 * Identity does not detect a host; the output owner must establish the qualified screen-origin mode.
 * @param options Encoded extent, work/staging bounds and owned exact-color anchors; preparation services separately
 * bound memory, encoded bytes and work. Large/high-entropy images can exceed their default work cap.
 * @return Shared, concurrently usable renderer, or INVALID_ARGUMENT, UNSUPPORTED_PROFILE
 * or ALLOCATION_FAILURE. No terminal state changes on success or failure.
 * @note Each call uses nearest-neighbor scaling and the same complete immutable 256-color palette.
 * Without anchors the palette and payload retain the default RGB332 encoding. Active anchors replace
 * the last registers; other pixels use a fixed RGB332 fallback or a closer supplied anchor. Changing
 * image content or preparation order never reassigns colors. Keep one renderer for retained images;
 * replacing its palette requires repainting all graphics that share terminal color registers.
 * Payloads contain DCS/SIXEL only. They preserve final clipping with a transparent
 * prefix from the screen origin; ordinary commands paint every visible pixel opaquely.
 * A command transparent_color omits only exact source RGB matches before palette quantization,
 * leaving terminal cells visible. Such commands require opaque_raster_updates=false and conservative
 * writer cleanup; an opaque-update profile is rejected during preparation. Near-key/antialiased pixels
 * remain colored. The entire clip still occludes lower raster operations: keyed pixels expose
 * terminal cells rather than compositing over underlying graphics. No cursor or erase commands occur in the payload.
 * The caller retains its immutable resource throughout preparation. No encoder cache or
 * mutable per-call state is retained by the provider; scratch/payload leases use the supplied
 * RasterPreparation ledger. This component does not make a presentation/FPS guarantee.
 */
[[nodiscard]] std::expected<std::shared_ptr<RasterRenderer>, SceneWriterError>
createSixelRenderer(RasterWriterProfile qualifiedProfile, SixelRendererOptions options = {});
} // namespace portals
