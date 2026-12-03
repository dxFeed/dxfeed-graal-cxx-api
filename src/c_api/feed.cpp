// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_c_api/api.h"

#include "Barrier.hpp"
#include "events.hpp"
#include "feed.hpp"
#include "subscription.hpp"

#include <memory>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

namespace {

constexpr const char *COMPONENT = "DXFeed";

std::shared_ptr<FeedWrapper> requireFeed(dxfc_dxfeed_t feed) {
    return FeedRegistry::getInstance().require(feed, "feed", "a feed");
}

// The C++ and the Java feeds of a closed endpoint ignore the subscriptions silently: they would never receive events.
void requireOpen(const FeedWrapper &wrapper) {
    if (wrapper.endpoint->isClosed()) {
        throw CApiError(DXFC_EC_ILLEGAL_STATE, "the endpoint of the feed is closed");
    }
}

} // namespace

} // namespace c_api

DXFCPP_END_NAMESPACE

using namespace dxfcpp::c_api;

dxfc_error_code_t dxfc_dxfeed_create_subscription(dxfc_dxfeed_t feed, const dxfc_event_type_t *event_types, size_t size,
                                                  DXFC_OUT dxfc_dxfeedsubscription_t *subscription) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireFeed(feed);
        const auto eventTypes = toCxxEventTypes(event_types, size);

        requireNotNull(subscription, "subscription");
        requireOpen(*wrapper);

        *subscription = createSubscription(eventTypes, wrapper->feed);
    });
}

dxfc_error_code_t dxfc_dxfeed_attach_subscription(dxfc_dxfeed_t feed, dxfc_dxfeedsubscription_t subscription) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireFeed(feed);
        const auto cxxSubscription = requireSubscription(subscription);

        requireOpen(*wrapper);

        if (cxxSubscription->isClosed()) {
            throw CApiError(DXFC_EC_ILLEGAL_STATE, "the subscription is closed");
        }

        wrapper->feed->attachSubscription(cxxSubscription);
    });
}

dxfc_error_code_t dxfc_dxfeed_detach_subscription(dxfc_dxfeed_t feed, dxfc_dxfeedsubscription_t subscription) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireFeed(feed);
        const auto cxxSubscription = requireSubscription(subscription);

        wrapper->feed->detachSubscription(cxxSubscription);
    });
}

dxfc_error_code_t dxfc_dxfeed_get_last_event(dxfc_dxfeed_t feed, dxfc_event_t *event) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireFeed(feed);

        requireValidLastEvent(event, "event");
        // The feed of a closed endpoint has no subscriptions: the event stays, as in Java.
        fillLastEvent(*wrapper->feed, event);
    });
}

dxfc_error_code_t dxfc_dxfeed_get_last_event_if_subscribed(dxfc_dxfeed_t feed, dxfc_event_t *event,
                                                           DXFC_OUT int *subscribed) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireFeed(feed);

        requireValidLastEvent(event, "event");
        requireNotNull(subscribed, "subscribed");

        *subscribed = fillLastEvent(*wrapper->feed, event) ? 1 : 0;
    });
}
