// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "IsolatedEventQueue.hpp"

#include "../../../include/dxfeed_graal_cpp_api/event/EventMapper.hpp"
#include "../../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../../../include/dxfeed_graal_cpp_api/exceptions/RuntimeException.hpp"
#include "../../internal/CallbackBarrier.hpp"
#include "../IsolatedCommon.hpp"

#include <dxfg_v4_api.h>

#include <memory>
#include <string>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::api::IsolatedEventQueue {

namespace {

dxfg_v4_event_queue_t *toGraal(const JavaObjectHandle<EventQueue> &queue, const char *function) {
    if (!queue) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `queue` handle is invalid");
    }

    return static_cast<dxfg_v4_event_queue_t *>(queue.get());
}

} // namespace

/// dxfg_v4_EventQueue_new
JavaObjectHandle<EventQueue> create(const JavaObjectHandle<DXFeedSubscription> &sub) {
    if (!sub) {
        throw InvalidArgumentException(
            "Unable to execute function `dxfg_v4_EventQueue_new`. The `sub` handle is invalid");
    }

    return JavaObjectHandle<EventQueue>(runGraalV4FunctionWithNonNullResult(
        dxfg_v4_EventQueue_new, static_cast<dxfg_v4_subscription_t *>(sub.get())));
}

/// dxfg_v4_EventQueue_poll
EventQueue::PollResult poll(const JavaObjectHandle<EventQueue> &queue, std::int64_t timeoutInMilliseconds,
                            std::int32_t limit) {
    using PollStatus = EventQueue::PollStatus;

    dxfg_v4_event_type_list *events{};
    const auto status = runGraalV4FunctionWithStatus(dxfg_v4_EventQueue_poll,
                                                     toGraal(queue, "dxfg_v4_EventQueue_poll"),
                                                     timeoutInMilliseconds, limit, &events);

    switch (status) {
    case DXFG_EXECUTE_SUCCESSFULLY:
        break;
    case DXFG_EVENT_QUEUE_NO_EVENTS:
        return {PollStatus::NO_EVENTS, {}};
    case DXFG_EVENT_QUEUE_CLOSED:
        return {PollStatus::CLOSED, {}};
    default:
        throw RuntimeException("Unknown status of `dxfg_v4_EventQueue_poll`: " + std::to_string(status));
    }

    if (events == nullptr) {
        return {PollStatus::NO_EVENTS, {}};
    }

    // A failure to free the list must not replace the events or an exception of the conversion.
    const auto releaseList = [](dxfg_v4_event_type_list *toRelease) noexcept {
        runRelease("EventQueue", [toRelease] {
            runGraalV4Function(dxfg_v4_event_type_list_release, toRelease);
        });
    };
    const std::unique_ptr<dxfg_v4_event_type_list, decltype(releaseList)> guard{events, releaseList};

    auto mapped = EventMapper::fromGraalListSkippingErrors(events);
    const auto mappedStatus = mapped.empty() ? PollStatus::NO_EVENTS : PollStatus::EVENTS;

    return {mappedStatus, std::move(mapped)};
}

/// dxfg_v4_EventQueue_wakeUp
void wakeUp(const JavaObjectHandle<EventQueue> &queue) {
    runGraalV4Function(dxfg_v4_EventQueue_wakeUp, toGraal(queue, "dxfg_v4_EventQueue_wakeUp"));
}

/// dxfg_v4_EventQueue_close
void close(const JavaObjectHandle<EventQueue> &queue) {
    runGraalV4Function(dxfg_v4_EventQueue_close, toGraal(queue, "dxfg_v4_EventQueue_close"));
}

/// dxfg_v4_EventQueue_getDroppedEvents
std::int64_t getDroppedEvents(const JavaObjectHandle<EventQueue> &queue) {
    return runGraalV4FunctionWithResult(dxfg_v4_EventQueue_getDroppedEvents,
                                        toGraal(queue, "dxfg_v4_EventQueue_getDroppedEvents"));
}

} // namespace isolated::api::IsolatedEventQueue

DXFCPP_END_NAMESPACE
