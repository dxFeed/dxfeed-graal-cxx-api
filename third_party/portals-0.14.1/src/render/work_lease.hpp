// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <algorithm>
#include <portals/scene_writer.hpp>
#include <utility>

namespace portals {
namespace detail {
// A synchronous encoder owns only its unconsumed work credits, never storage or
// a terminal. The borrowed preparation outlives this nonescaping stack lease.
class RasterWorkLease {
public:
  RasterWorkLease(RasterPreparation &preparation, std::size_t reservation) noexcept
      : preparation_(preparation), reservation_(reservation) {
  }

  ~RasterWorkLease() noexcept {
    release();
  }

  RasterWorkLease(const RasterWorkLease &) = delete;
  RasterWorkLease &operator=(const RasterWorkLease &) = delete;
  RasterWorkLease(RasterWorkLease &&) = delete;
  RasterWorkLease &operator=(RasterWorkLease &&) = delete;

  std::expected<void, SceneWriterError> spend(std::size_t units) noexcept {
    if (reservation_ == 1 || units == 0) {
      return preparation_.spend(units);
    }

    if (units > remaining_) {
      release();

      auto reserved = preparation_.spend(std::max(reservation_, units));

      if (!reserved) {
        if (reserved.error().kind != SceneWriterErrorKind::WORK_LIMIT) {
          return reserved;
        }

        // A nearly exhausted budget may still admit this exact operation.
        return preparation_.spend(units);
      }

      remaining_ = std::max(reservation_, units);
    }

    remaining_ -= units;

    return {};
  }

  void release() noexcept {
    const auto unused = std::exchange(remaining_, 0);

    preparation_.refundWork(unused);
  }

private:
  RasterPreparation &preparation_;
  const std::size_t reservation_;
  std::size_t remaining_{};
};
} // namespace detail
} // namespace portals
