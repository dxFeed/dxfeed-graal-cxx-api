// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_cpp_api/api/EventQueue.hpp"

#include "../../include/dxfeed_graal_cpp_api/api/DXFeedSubscription.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/RuntimeException.hpp"
#include "../../include/dxfeed_graal_cpp_api/util/Handler.hpp"
#include "../isolated/api/IsolatedEventQueue.hpp"

#include <algorithm>
#include <limits>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace {

// Zero and the negative timeouts return at once; the maximum waits without a limit (a negative timeout of the SDK).
std::int64_t toSdkTimeout(std::chrono::milliseconds timeout) noexcept {
    if (timeout == std::chrono::milliseconds::max()) {
        return -1;
    }

    return std::max<std::int64_t>(0, static_cast<std::int64_t>(timeout.count()));
}

std::int32_t toSdkLimit(std::size_t limit) noexcept {
    constexpr auto maxLimit = static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)());

    return static_cast<std::int32_t>((std::min)(limit, maxLimit));
}

} // namespace

EventQueue::EventQueue(LockExternalConstructionTag, JavaObjectHandle<EventQueue> &&handle)
    : handle_(std::move(handle)) {
}

// Releasing the handle closes the queue.
EventQueue::~EventQueue() noexcept = default;

EventQueue::Ptr EventQueue::create(const std::shared_ptr<DXFeedSubscription> &subscription) {
    if (!subscription) {
        throw InvalidArgumentException("The `subscription` is nullptr");
    }

    return createShared(isolated::api::IsolatedEventQueue::create(subscription->handle_));
}

EventQueue::PollResult EventQueue::poll(std::chrono::milliseconds timeout, std::size_t limit) {
    if (closed_.load(std::memory_order_acquire)) {
        return {PollStatus::CLOSED, {}};
    }

    if (ListenerCallScope::isActive()) {
        throw RuntimeException("EventQueue::poll() cannot be called from a listener or a callback of the library");
    }

    // dxfcpp::shutdown() released the queue.
    if (!handle_) {
        return {PollStatus::CLOSED, {}};
    }

    return isolated::api::IsolatedEventQueue::poll(handle_, toSdkTimeout(timeout), toSdkLimit(limit));
}

void EventQueue::wakeUp() const {
    if (handle_) {
        isolated::api::IsolatedEventQueue::wakeUp(handle_);
    }
}

void EventQueue::close() {
    if (closed_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    if (handle_) {
        isolated::api::IsolatedEventQueue::close(handle_);
    }
}

std::int64_t EventQueue::getDroppedEvents() const {
    return isolated::api::IsolatedEventQueue::getDroppedEvents(handle_);
}

std::string EventQueue::toString() const {
    return "EventQueue{" + handle_.toString() + "}";
}

DXFCPP_END_NAMESPACE
