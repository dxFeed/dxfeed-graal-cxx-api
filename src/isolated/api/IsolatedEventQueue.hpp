// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../../../include/dxfeed_graal_cpp_api/api/DXFeedSubscription.hpp"
#include "../../../include/dxfeed_graal_cpp_api/api/EventQueue.hpp"

#include <cstdint>
#include <memory>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::api::IsolatedEventQueue {

/**
 * Calls the Graal SDK function `dxfg_v4_EventQueue_new` in isolation.
 *
 * @param sub The subscription's handle.
 * @return The handle of the queue bound to the subscription.
 * @throws InvalidArgumentException if the subscription's handle is invalid.
 * @throws JavaException if the SDK refuses the subscription (it has an executor or a queue, or is attached to a feed
 * and has symbols).
 * @throws GraalException if something happened with the GraalVM.
 */
JavaObjectHandle<EventQueue> /* dxfg_v4_event_queue_t* */
create(/* dxfg_v4_subscription_t* */ const JavaObjectHandle<DXFeedSubscription> &sub);

/**
 * Calls the Graal SDK function `dxfg_v4_EventQueue_poll` in isolation. The events that cannot be converted are skipped
 * and reported to ErrorManager; the list of the SDK is released. A batch of the events none of which could be converted
 * gives EventQueue::PollStatus::NO_EVENTS.
 *
 * @param queue The queue's handle.
 * @param timeoutInMilliseconds The timeout: `0` returns at once, a negative value waits without a limit.
 * @param limit The maximum number of the events to retrieve, `0` for no limit.
 * @return The status and the events.
 * @throws InvalidArgumentException if the queue's handle is invalid.
 * @throws JavaException if the poll failed.
 * @throws RuntimeException if the SDK returned an unknown status.
 * @throws GraalException if something happened with the GraalVM.
 */
EventQueue::PollResult poll(/* dxfg_v4_event_queue_t* */ const JavaObjectHandle<EventQueue> &queue,
                std::int64_t timeoutInMilliseconds, std::int32_t limit);

/**
 * Calls the Graal SDK function `dxfg_v4_EventQueue_wakeUp` in isolation.
 *
 * @param queue The queue's handle.
 * @throws InvalidArgumentException if the queue's handle is invalid.
 * @throws JavaException if something happened with the dxFeed API backend.
 * @throws GraalException if something happened with the GraalVM.
 */
void wakeUp(/* dxfg_v4_event_queue_t* */ const JavaObjectHandle<EventQueue> &queue);

/**
 * Calls the Graal SDK function `dxfg_v4_EventQueue_close` in isolation.
 *
 * @param queue The queue's handle.
 * @throws InvalidArgumentException if the queue's handle is invalid.
 * @throws JavaException if something happened with the dxFeed API backend.
 * @throws GraalException if something happened with the GraalVM.
 */
void close(/* dxfg_v4_event_queue_t* */ const JavaObjectHandle<EventQueue> &queue);

/**
 * Calls the Graal SDK function `dxfg_v4_EventQueue_getDroppedEvents` in isolation.
 *
 * @param queue The queue's handle.
 * @return The number of the lost events.
 * @throws InvalidArgumentException if the queue's handle is invalid.
 * @throws JavaException if something happened with the dxFeed API backend.
 * @throws GraalException if something happened with the GraalVM.
 */
std::int64_t getDroppedEvents(/* dxfg_v4_event_queue_t* */ const JavaObjectHandle<EventQueue> &queue);

} // namespace isolated::api::IsolatedEventQueue

DXFCPP_END_NAMESPACE

DXFCXX_DISABLE_MSC_WARNINGS_POP()
