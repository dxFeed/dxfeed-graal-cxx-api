// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/model_position.hpp>
#include <portals/raster_paint.hpp>

#include <condition_variable>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>

namespace portals {
/** @brief Baseline scale before the configured percentage zoom. */
enum class ImageViewportMode {
  FIT_PAGE,   ///< Entire logical image fits both viewport axes at 100 percent.
  FIT_WIDTH,  ///< Logical image width fits viewport width at 100 percent.
  ACTUAL_SIZE ///< One original pixel per terminal graphics unit at 100 percent.
};

/** @brief Scaled-image pixel offsets; negative requests clamp to the image boundary. */
struct ImageViewportPan {
  std::int64_t x{};                                                   ///< Requested horizontal scaled pixel offset.
  std::int64_t y{};                                                   ///< Requested vertical scaled pixel offset.
  bool operator==(const ImageViewportPan &) const noexcept = default; ///< @return Value equality.
};

/** @brief Normalized original-image point, independent of scale and viewport dimensions. */
struct ImageViewportAnchor {
  double x{};                                                            ///< Finite horizontal fraction in [0,1].
  double y{};                                                            ///< Finite vertical fraction in [0,1].
  bool operator==(const ImageViewportAnchor &) const noexcept = default; ///< @return Exact value equality.
};

/** @brief Owning desired image presentation, without source data or pixel ownership. */
struct ImageViewportSettings {
  ImageViewportMode mode{ImageViewportMode::FIT_PAGE}; ///< Baseline fitting mode.
  std::uint32_t zoomPercent{100};                      ///< Positive zoom constrained by source options.
  ImageViewportPan pan; ///< Scaled pixel offsets, used when no logical anchor is supplied.
  bool operator==(const ImageViewportSettings &) const noexcept = default; ///< @return Value equality.
};

/** @brief Logical metadata; original extent never implies a full resident allocation. */
struct ImageViewportMetadata {
  std::uint64_t revision{};    ///< Exact positive requested content revision.
  RasterExtent originalExtent; ///< Positive logical source dimensions, possibly larger than raster limits.
  bool operator==(const ImageViewportMetadata &) const noexcept = default; ///< @return Value equality.
};

/** @brief Checked source/control bounds, independent of the original file size. */
struct ImageViewportSourceOptions {
  std::uint64_t maxOriginalPixels{std::uint64_t{1} << 36}; ///< Maximum logical extent product, not resident pixels.
  RasterExtent maxTileExtent{1920, 1080};    ///< Existing default frame-size boundary, never raised implicitly.
  std::size_t maxTilePixels{1920 * 1080};    ///< Maximum one owning visible tile.
  std::size_t maxTileBytes{8 * 1024 * 1024}; ///< Maximum full RGB tile bytes.
  std::uint32_t minZoomPercent{25};          ///< Inclusive positive zoom boundary.
  std::uint32_t maxZoomPercent{800};         ///< Inclusive zoom boundary.
  std::size_t metadataBytes{4096};           ///< Source/frame bookkeeping reservation.
  std::size_t workBytes{4096};               ///< Each active/waiting operation's control reservation.
};

/** @brief Exact provider sampling request; all coordinates are half-open in the complete scaled image. */
struct ImageViewportSampleRequest {
  std::uint64_t revision{};    ///< Exact UI-requested content revision.
  RasterExtent originalExtent; ///< Metadata extent that must remain valid through sampling.
  RasterExtent scaledExtent;   ///< Checked complete resampled image dimensions; never a requested full allocation.
  ImagePixelRect crop;         ///< Owning output must contain exactly this scaled rectangle.
};

/** @brief Owning sampled output with an explicit exact revision receipt. */
struct ImageViewportSample {
  std::uint64_t revision{}; ///< Requested revision, validated against actual backing contents.
  RasterImage image;        ///< Exactly crop.width by crop.height RGB pixels on the binding's root/domain.
};

/** @brief Worker-only image provider; no codec or resampler is installed by the SDK.
 * Every provider-owned or transitively retained full image, RGB cache, work buffer and tile uses
 * budget() before allocation and keeps its credit until actual storage destruction. Opaque
 * non-escaping codec-internal scratch may use explicitly documented separate codec limits;
 * it is not included in root credits or an RSS guarantee. Retained RGB owners are never exempt.
 * Published images may outlive provider/source.
 * A provider shared across distinct sources must synchronize that sharing itself. Callbacks
 * must not recursively wait for another thread loading this same source.
 */
class ImageViewportProvider {
public:
  virtual ~ImageViewportProvider() = default; ///< Worker-safe final owner cleanup.
  /** @return Actual accounting root without allocation, I/O, blocking or callbacks. */
  virtual std::shared_ptr<SourceBudget> budget() const noexcept = 0;
  /** @param revision Exact positive UI-requested revision. @param stop Cooperative cancellation.
   * @return Logical metadata or typed failure; reject real backing changes with REVISION_CHANGED.
   */
  virtual std::expected<ImageViewportMetadata, SourceError> metadata(std::uint64_t revision, std::stop_token stop) = 0;
  /** @param request Exact revision/scale/crop, borrowed only during this callback.
   * @param stop Cooperative cancellation.
   * @return Owning exact tile or typed failure. Verify backing stability before returning; a copied
   * revision number alone is not proof. I/O/decode/resampling and full-owner accounting belong here.
   */
  virtual std::expected<ImageViewportSample, SourceError> sample(const ImageViewportSampleRequest &request,
                                                                 std::stop_token stop) = 0;
};

/** @brief Scalar request qualified by source, content, UI generation and captured graphics geometry. */
struct ImageViewportRequest {
  ModelResource resource;                    ///< One logical image/page namespace.
  std::uint64_t revision{};                  ///< Positive exact requested content revision.
  std::uint64_t generation{};                ///< Positive host generation; stale completions must not commit.
  CellSize viewport;                         ///< Actual cell viewport; zero area is not a prepare request.
  RasterPaintGeometry geometry;              ///< Native captured units/domain/revision, never guessed font metrics.
  ImageViewportSettings settings;            ///< Owning desired fit/zoom/pan.
  std::optional<ImageViewportAnchor> anchor; ///< Preserve this original point at the viewport center when set.
};

/** @brief Owning checked layout; crop is relative to the complete scaled image. */
struct ImageViewportPlacement {
  RasterExtent originalExtent; ///< Logical original, without pixel ownership.
  RasterExtent scaledExtent;   ///< Logical resampled full image extent.
  ImagePixelRect crop;         ///< Exact bounded resident selection, in scaled-image pixels.
  ImageViewportPan pan;        ///< Actual clamped scaled offsets.
  ImageViewportAnchor anchor;  ///< Actual visible center in normalized original coordinates.
  bool atLeft{};               ///< No further negative horizontal pan.
  bool atRight{};              ///< No further positive horizontal pan.
  bool atTop{};                ///< No further negative vertical pan.
  bool atBottom{};             ///< No further positive vertical pan.
};

/** @brief Immutable published preparation; its tile/storage retires before final metadata credit. */
struct ImageViewportFrame {
  SourceCredit credit;              ///< Reservation declared first, released last.
  ImageViewportRequest request;     ///< Exact input qualification.
  ImageViewportMetadata metadata;   ///< Exact validated source metadata.
  ImageViewportPlacement placement; ///< Checked actual scale/crop/anchor.
  RasterImage tile;                 ///< Owning resident output, never a borrowed crop of uncharged storage.
};

/** @brief Pure checked fit/zoom/pan geometry; no source access, allocations or I/O.
 * @param original Positive logical original dimensions. @param request Actual captured view settings.
 * @param options Positive source/tile/zoom bounds.
 * @return Complete placement, typed argument/geometry/capacity error; never a partial viewport.
 */
std::expected<ImageViewportPlacement, SourceError>
imageViewportPlacement(RasterExtent original, const ImageViewportRequest &request,
                       const ImageViewportSourceOptions &options = {}) noexcept;

/** @brief Cold source owning provider and accounting metadata, not an executor or mailbox.
 * UI creates this source. Existing worker jobs retain a shared owner through prepare/wait/cleanup.
 * Each source serializes metadata/sample callbacks using a cancellable permit without holding a
 * source mutex across provider code or credit/result destruction. Same-thread reentry fails
 * WOULD_BLOCK before admission. Source cancellation cannot forcibly stop a blocking codec.
 */
class ImageViewportSource : public std::enable_shared_from_this<ImageViewportSource> {
public:
  /** @param provider Worker provider on the supplied budget. @param budget Shared aggregate root.
   * @param resourceDomain Exact RasterContext domain accepted by native paint.
   * @param options Positive finite logical/tile/work limits.
   * @return Cold owner or typed failure; invokes only the provider's cold budget query.
   */
  static std::expected<std::shared_ptr<ImageViewportSource>, SourceError>
  create(std::shared_ptr<ImageViewportProvider> provider, std::shared_ptr<SourceBudget> budget,
         std::uint64_t resourceDomain, ImageViewportSourceOptions options = {});
  /** @return Stable logical image/page resource using the existing identity issuer. */
  ModelResource resource() const noexcept;
  /** @return Exact shared accounting root. */
  std::shared_ptr<SourceBudget> budget() const noexcept;
  /** @return Accepted RasterContext domain. */
  std::uint64_t resourceDomain() const noexcept;
  /** @return Immutable positive source limits. */
  ImageViewportSourceOptions options() const noexcept;
  /** @param request Exact source/revision/generation/geometry qualification.
   * @param stop Cooperative worker cancellation, including permit wait.
   * @return Fully owning immutable frame or typed failure. Never runs on the creating UI thread;
   * rejects zero viewport before provider entry. Callers must retain shared source throughout.
   */
  std::expected<std::shared_ptr<const ImageViewportFrame>, SourceError> prepare(const ImageViewportRequest &request,
                                                                                std::stop_token stop = {});

private:
  ImageViewportSource(std::shared_ptr<ImageViewportProvider> provider, std::shared_ptr<SourceBudget> budget,
                      SourceCredit credit, ModelResource resource, std::uint64_t domain,
                      ImageViewportSourceOptions options);
  SourceCredit credit_;
  std::shared_ptr<ImageViewportProvider> provider_;
  std::shared_ptr<SourceBudget> budget_;
  ModelResource resource_;
  std::uint64_t domain_{};
  ImageViewportSourceOptions options_;
  std::thread::id uiThread_;
  std::mutex permitMutex_;
  std::condition_variable_any permitReady_;
  bool busy_{};
  std::thread::id permitOwner_;
};
} // namespace portals
