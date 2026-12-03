// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_c_api/api.h"

#include "Barrier.hpp"
#include "events.hpp"
#include "publisher.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

namespace {

constexpr const char *COMPONENT = "DXPublisher";

} // namespace

} // namespace c_api

DXFCPP_END_NAMESPACE

using namespace dxfcpp::c_api;

dxfc_error_code_t dxfc_dxpublisher_publish_events(dxfc_dxpublisher_t publisher, const dxfc_event_t *const *events,
                                                  size_t size) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = PublisherRegistry::getInstance().require(publisher, "publisher", "a publisher");

        if (size > 0) {
            requireNotNull(events, "events");
        }

        // All the events are checked first: an invalid one fails the call before any is published.
        for (std::size_t i = 0; i < size; i++) {
            requireValidEvent(events[i], "events[" + std::to_string(i) + "]");
        }

        // The C++ and the Java publishers drop the events of a closed endpoint silently.
        if (wrapper->endpoint->isClosed()) {
            throw CApiError(DXFC_EC_ILLEGAL_STATE, "the endpoint of the publisher is closed");
        }

        if (size == 0) {
            return;
        }

        std::vector<std::shared_ptr<dxfcpp::EventType>> cxxEvents{};

        cxxEvents.reserve(size);

        for (std::size_t i = 0; i < size; i++) {
            cxxEvents.push_back(toCxxEvent(events[i]));
        }

        wrapper->publisher->publishEvents(cxxEvents.begin(), cxxEvents.end());
    });
}
