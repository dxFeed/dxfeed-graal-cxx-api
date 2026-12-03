// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/api/DXFeedSubscription.hpp"
#include "../../include/dxfeed_graal_cpp_api/event/EventTypeEnum.hpp"
#include "Handles.hpp"

#include <memory>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

struct SubscriptionWrapper;

using SubscriptionRegistry = HandleRegistry<dxfc_dxfeedsubscription_t, SubscriptionWrapper, HandleType::SUBSCRIPTION>;

/**
 * Creates a subscription with the listener that passes its events to the listeners of the C API, and registers it.
 *
 * @param eventTypes The types of the events, not empty.
 * @param feed The feed to attach the subscription to, or `nullptr`.
 * @return The handle of the new subscription.
 */
dxfc_dxfeedsubscription_t createSubscription(const std::vector<EventTypeEnum> &eventTypes,
                                             const std::shared_ptr<DXFeed> &feed);

/**
 * @param subscription A handle argument.
 * @return The subscription of the handle.
 * @throws CApiError with DXFC_EC_INVALID_ARGUMENT if the handle is null, freed, unknown or of another type.
 */
std::shared_ptr<DXFeedSubscription> requireSubscription(dxfc_dxfeedsubscription_t subscription);

} // namespace c_api

DXFCPP_END_NAMESPACE
