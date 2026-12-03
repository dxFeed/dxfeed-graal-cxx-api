// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/api/DXEndpoint.hpp"
#include "../../include/dxfeed_graal_cpp_api/api/DXFeed.hpp"
#include "Handles.hpp"

#include <memory>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

/**
 * The object behind a feed handle. The handle is borrowed from an endpoint handle: dxfc_dxendpoint_get_feed() creates
 * it on the first call, and dxfc_dxendpoint_free() of that endpoint handle releases it.
 */
struct FeedWrapper final {
    /// The endpoint of the feed: creating or attaching a subscription through a closed endpoint fails.
    const std::shared_ptr<DXEndpoint> endpoint;
    const std::shared_ptr<DXFeed> feed;

    FeedWrapper(std::shared_ptr<DXEndpoint> feedEndpoint, std::shared_ptr<DXFeed> wrappedFeed) noexcept
        : endpoint{std::move(feedEndpoint)}, feed{std::move(wrappedFeed)} {
    }
};

using FeedRegistry = HandleRegistry<dxfc_dxfeed_t, FeedWrapper, HandleType::FEED>;

} // namespace c_api

DXFCPP_END_NAMESPACE
