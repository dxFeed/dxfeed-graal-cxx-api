// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/image_viewport_source.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <utility>

namespace portals {
namespace {
constexpr auto MAX_COORD = std::numeric_limits<std::int32_t>::max();
constexpr auto MAX_PRODUCT = std::numeric_limits<std::uint64_t>::max();
constexpr std::uint64_t RGB_BYTES = 3;

bool validOptions(const ImageViewportSourceOptions &options) noexcept {
  return options.maxOriginalPixels && options.maxTileExtent.width > 0 && options.maxTileExtent.height > 0 &&
         options.maxTilePixels && options.maxTileBytes && options.minZoomPercent &&
         options.maxZoomPercent >= options.minZoomPercent && options.metadataBytes >= 4096 && options.workBytes >= 4096;
}

bool validGeometry(const RasterPaintGeometry &geometry) noexcept {
  return geometry.units_per_cell.width > 0 && geometry.units_per_cell.height > 0 && geometry.revision &&
         geometry.resource_domain;
}

bool multiply(std::uint64_t first, std::uint64_t second, std::uint64_t &product) noexcept {
  if (second && first > MAX_PRODUCT / second) {
    return false;
  }

  product = first * second;

  return true;
}

std::expected<std::int32_t, SourceError> scaledDimension(std::int32_t original, std::uint64_t numerator,
                                                         std::uint64_t denominator, std::uint32_t zoom) noexcept {
  std::uint64_t product{};

  if (!multiply(static_cast<std::uint64_t>(original), numerator, product) || !multiply(product, zoom, product) ||
      !multiply(denominator, 100, denominator)) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  const auto rounded = product / denominator + (product % denominator != 0);

  if (!rounded || rounded > static_cast<std::uint64_t>(MAX_COORD)) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  return static_cast<std::int32_t>(rounded);
}
} // namespace

std::expected<ImageViewportPlacement, SourceError>
imageViewportPlacement(RasterExtent original, const ImageViewportRequest &request,
                       const ImageViewportSourceOptions &options) noexcept {
  if (!validOptions(options) || !validGeometry(request.geometry) || original.width <= 0 || original.height <= 0 ||
      request.settings.zoomPercent < options.minZoomPercent || request.settings.zoomPercent > options.maxZoomPercent) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (request.viewport.width <= 0 || request.viewport.height <= 0) {
    return std::unexpected(SourceError::WOULD_BLOCK);
  }

  if (request.anchor &&
      (!std::isfinite(request.anchor->x) || !std::isfinite(request.anchor->y) || request.anchor->x < 0 ||
       request.anchor->x > 1 || request.anchor->y < 0 || request.anchor->y > 1)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  const auto originalPixels = static_cast<std::uint64_t>(original.width) * static_cast<std::uint64_t>(original.height);
  const auto viewWidth = static_cast<std::uint64_t>(request.viewport.width) *
                         static_cast<std::uint64_t>(request.geometry.units_per_cell.width);
  const auto viewHeight = static_cast<std::uint64_t>(request.viewport.height) *
                          static_cast<std::uint64_t>(request.geometry.units_per_cell.height);

  if (originalPixels > options.maxOriginalPixels || viewWidth > static_cast<std::uint64_t>(MAX_COORD) ||
      viewHeight > static_cast<std::uint64_t>(MAX_COORD)) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  std::uint64_t numerator{1};
  std::uint64_t denominator{1};

  switch (request.settings.mode) {
  case ImageViewportMode::FIT_PAGE:
    if (viewWidth * static_cast<std::uint64_t>(original.height) <=
        viewHeight * static_cast<std::uint64_t>(original.width)) {
      numerator = viewWidth;
      denominator = static_cast<std::uint64_t>(original.width);
    } else {
      numerator = viewHeight;
      denominator = static_cast<std::uint64_t>(original.height);
    }
    break;
  case ImageViewportMode::FIT_WIDTH:
    numerator = viewWidth;
    denominator = static_cast<std::uint64_t>(original.width);
    break;
  case ImageViewportMode::ACTUAL_SIZE:
    break;
  default:
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  const auto width = scaledDimension(original.width, numerator, denominator, request.settings.zoomPercent);
  const auto height = scaledDimension(original.height, numerator, denominator, request.settings.zoomPercent);

  if (!width || !height) {
    return std::unexpected(!width ? width.error() : height.error());
  }

  const auto cropWidth = std::min(*width, static_cast<std::int32_t>(viewWidth));
  const auto cropHeight = std::min(*height, static_cast<std::int32_t>(viewHeight));
  const auto tilePixels = static_cast<std::uint64_t>(cropWidth) * static_cast<std::uint64_t>(cropHeight);

  if (cropWidth > options.maxTileExtent.width || cropHeight > options.maxTileExtent.height ||
      tilePixels > options.maxTilePixels || tilePixels > options.maxTileBytes / RGB_BYTES) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  const auto maxX = static_cast<std::int64_t>(*width - cropWidth);
  const auto maxY = static_cast<std::int64_t>(*height - cropHeight);
  auto pan = request.settings.pan;

  if (request.anchor) {
    pan.x = static_cast<std::int64_t>(std::llround(request.anchor->x * *width - cropWidth / 2.0));
    pan.y = static_cast<std::int64_t>(std::llround(request.anchor->y * *height - cropHeight / 2.0));
  }

  pan.x = std::clamp(pan.x, std::int64_t{}, maxX);
  pan.y = std::clamp(pan.y, std::int64_t{}, maxY);

  ImageViewportPlacement result;

  result.originalExtent = original;
  result.scaledExtent = {*width, *height};
  result.crop = {static_cast<std::int32_t>(pan.x), static_cast<std::int32_t>(pan.y), cropWidth, cropHeight};
  result.pan = pan;
  result.anchor = {(static_cast<double>(pan.x) + cropWidth / 2.0) / *width,
                   (static_cast<double>(pan.y) + cropHeight / 2.0) / *height};
  result.atLeft = pan.x == 0;
  result.atRight = pan.x == maxX;
  result.atTop = pan.y == 0;
  result.atBottom = pan.y == maxY;

  return result;
}

ImageViewportSource::ImageViewportSource(std::shared_ptr<ImageViewportProvider> provider,
                                         std::shared_ptr<SourceBudget> budget, SourceCredit credit,
                                         ModelResource resource, std::uint64_t domain,
                                         ImageViewportSourceOptions options)
    : credit_(std::move(credit)), provider_(std::move(provider)), budget_(std::move(budget)), resource_(resource),
      domain_(domain), options_(options), uiThread_(std::this_thread::get_id()) {
}

std::expected<std::shared_ptr<ImageViewportSource>, SourceError>
ImageViewportSource::create(std::shared_ptr<ImageViewportProvider> provider, std::shared_ptr<SourceBudget> budget,
                            std::uint64_t resourceDomain, ImageViewportSourceOptions options) {
  if (!provider || !budget || provider->budget() != budget || !resourceDomain || !validOptions(options)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  auto credit = budget->reserve({options.metadataBytes, 0, 0, 1});

  if (!credit) {
    return std::unexpected(credit.error());
  }

  auto resource = ModelResource::create();

  if (!resource) {
    return std::unexpected(resource.error());
  }

  try {
    static_assert(sizeof(ImageViewportSource) < 2048);

    return std::shared_ptr<ImageViewportSource>(new ImageViewportSource(
      std::move(provider), std::move(budget), std::move(*credit), *resource, resourceDomain, options));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

ModelResource ImageViewportSource::resource() const noexcept {
  return resource_;
}

std::shared_ptr<SourceBudget> ImageViewportSource::budget() const noexcept {
  return budget_;
}

std::uint64_t ImageViewportSource::resourceDomain() const noexcept {
  return domain_;
}

ImageViewportSourceOptions ImageViewportSource::options() const noexcept {
  return options_;
}

std::expected<std::shared_ptr<const ImageViewportFrame>, SourceError>
ImageViewportSource::prepare(const ImageViewportRequest &request, std::stop_token stop) {
  if (std::this_thread::get_id() == uiThread_) {
    return std::unexpected(SourceError::WRONG_THREAD);
  }

  if (request.resource != resource_) {
    return std::unexpected(SourceError::STALE_SOURCE);
  }

  if (!request.revision || !request.generation || !validGeometry(request.geometry) ||
      request.geometry.resource_domain != domain_) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (request.viewport.width <= 0 || request.viewport.height <= 0) {
    return std::unexpected(SourceError::WOULD_BLOCK);
  }

  if (stop.stop_requested()) {
    return std::unexpected(SourceError::CANCELLED);
  }

  const auto mode = request.settings.mode;
  if ((mode != ImageViewportMode::FIT_PAGE && mode != ImageViewportMode::FIT_WIDTH &&
       mode != ImageViewportMode::ACTUAL_SIZE) ||
      request.settings.zoomPercent < options_.minZoomPercent ||
      request.settings.zoomPercent > options_.maxZoomPercent ||
      (request.anchor &&
       (!std::isfinite(request.anchor->x) || !std::isfinite(request.anchor->y) || request.anchor->x < 0 ||
        request.anchor->x > 1 || request.anchor->y < 0 || request.anchor->y > 1))) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }
  const auto pixelWidth = static_cast<std::uint64_t>(request.viewport.width) * request.geometry.units_per_cell.width;
  const auto pixelHeight = static_cast<std::uint64_t>(request.viewport.height) * request.geometry.units_per_cell.height;
  if (pixelWidth > static_cast<std::uint64_t>(MAX_COORD) || pixelHeight > static_cast<std::uint64_t>(MAX_COORD)) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  auto pin = shared_from_this();
  const auto current = std::this_thread::get_id();

  {
    std::lock_guard lock(permitMutex_);

    if (busy_ && permitOwner_ == current) {
      return std::unexpected(SourceError::WOULD_BLOCK);
    }
  }

  auto work = budget_->reserve({options_.workBytes, 0, 1, 0});

  if (!work) {
    return std::unexpected(work.error());
  }

  {
    std::unique_lock lock(permitMutex_);

    if (!permitReady_.wait(lock, stop,
                           [this] {
                             return !busy_;
                           }) ||
        stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    busy_ = true;
    permitOwner_ = current;
  }

  const auto release = [this](void *) noexcept {
    {
      std::lock_guard lock(permitMutex_);

      busy_ = false;
      permitOwner_ = {};
    }

    permitReady_.notify_all();
  };
  std::unique_ptr<void, decltype(release)> permit(this, release);

  try {
    if (stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    const auto metadata = provider_->metadata(request.revision, stop);

    if (stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    if (!metadata) {
      return std::unexpected(metadata.error());
    }

    if (metadata->revision != request.revision) {
      return std::unexpected(SourceError::REVISION_CHANGED);
    }

    const auto placement = imageViewportPlacement(metadata->originalExtent, request, options_);

    if (!placement) {
      return std::unexpected(placement.error());
    }

    auto credit = budget_->reserve({options_.metadataBytes, 1, 0, 0});

    if (!credit) {
      return std::unexpected(credit.error());
    }

    if (stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    const ImageViewportSampleRequest sampleRequest{request.revision, metadata->originalExtent, placement->scaledExtent,
                                                   placement->crop};
    auto sampled = provider_->sample(sampleRequest, stop);

    if (stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    if (!sampled) {
      return std::unexpected(sampled.error());
    }

    if (stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    if (sampled->revision != request.revision) {
      return std::unexpected(SourceError::REVISION_CHANGED);
    }

    if (!sampled->image.valid() || sampled->image.budget() != budget_ || sampled->image.id().domain != domain_ ||
        sampled->image.extent() != RasterExtent{placement->crop.width, placement->crop.height}) {
      return std::unexpected(SourceError::INVALID_REPLY);
    }

    const auto confirmed = provider_->metadata(request.revision, stop);

    if (stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    if (!confirmed) {
      return std::unexpected(confirmed.error());
    }

    if (*confirmed != *metadata) {
      return std::unexpected(SourceError::REVISION_CHANGED);
    }

    if (stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    static_assert(sizeof(ImageViewportFrame) < 2048);

    auto frame = std::make_shared<ImageViewportFrame>();

    frame->credit = std::move(*credit);
    frame->request = request;
    frame->metadata = *metadata;
    frame->placement = *placement;
    frame->tile = std::move(sampled->image);

    return std::shared_ptr<const ImageViewportFrame>(std::move(frame));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  } catch (...) {
    return std::unexpected(SourceError::CALLBACK_FAILED);
  }
}
} // namespace portals
