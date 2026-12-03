// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/api/DXEndpoint.hpp"
#include "../../include/dxfeed_graal_cpp_api/api/DXPublisher.hpp"
#include "Handles.hpp"

#include <memory>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

/**
 * The object behind a publisher handle. The handle is borrowed from an endpoint handle: dxfc_dxendpoint_get_publisher()
 * creates it on the first call, and dxfc_dxendpoint_free() of that endpoint handle releases it.
 */
struct PublisherWrapper final {
    /// The endpoint of the publisher: publishing through a closed endpoint fails instead of doing nothing.
    const std::shared_ptr<DXEndpoint> endpoint;
    const std::shared_ptr<DXPublisher> publisher;

    PublisherWrapper(std::shared_ptr<DXEndpoint> publisherEndpoint,
                     std::shared_ptr<DXPublisher> wrappedPublisher) noexcept
        : endpoint{std::move(publisherEndpoint)}, publisher{std::move(wrappedPublisher)} {
    }
};

using PublisherRegistry = HandleRegistry<dxfc_dxpublisher_t, PublisherWrapper, HandleType::PUBLISHER>;

} // namespace c_api

DXFCPP_END_NAMESPACE
