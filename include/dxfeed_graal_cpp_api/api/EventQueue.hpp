// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../detail/JavaObjectHandle.hpp"
#include "../entity/SharedEntity.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/**
 * \addtogroup dxfcpp_api
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

struct EventType;
class DXFeedSubscription;

/**
 * Delivers the events of one subscription to the application by polling, instead of the listeners.
 *
 * The queue is created on a subscription before the symbols are added to it. Then the application polls the events
 * from its own thread: poll() waits for the events up to the given timeout and returns them in the order of receipt.
 *
 * ```cpp
 * auto sub = DXFeedSubscription::create(Quote::TYPE);
 * auto queue = EventQueue::create(sub);
 *
 * sub->addSymbols("AAPL");
 * sub->attach(DXFeed::getInstance());
 *
 * std::thread poller([queue] {
 *     while (true) {
 *         auto result = queue->poll(std::chrono::milliseconds(100), 4096);
 *
 *         if (result.status == EventQueue::PollStatus::CLOSED) {
 *             break;
 *         }
 *
 *         for (const auto &event : result.events) {
 *             std::cout << event->toString() << std::endl;
 *         }
 *     }
 * });
 *
 * // ...
 *
 * queue->close(); // or sub->close()
 * poller.join();
 * ```
 *
 * Rules of the dxFeed Graal Native SDK:
 * - A subscription that has a queue or an executor of its own already, or that is attached to a feed and has symbols,
 *   cannot get a queue: create() throws JavaException.
 * - The listeners of the subscription are called on the polling thread inside poll(). The native listener of the
 *   subscription is set lazily: the first DXFeedSubscription::onEvent(), DXFeedSubscription::addEventListener() or
 *   DXFeedSubscription::setSilenceWatchdog() called after the queue is created on a subscription with symbols throws
 *   JavaException. Add the listeners before the queue, or before the symbols.
 * - One thread polls the queue at a time.
 * - The events of the types that conflate (for example, Trade and Quote) are conflated while nobody polls; the events
 *   of the other types are kept, and the oldest of them are dropped when the queue overflows (getDroppedEvents()).
 *
 * The queue is closed by close(), by closing its subscription (also by releasing the last shared pointer to it: keep
 * the subscription while polling) and by dxfcpp::shutdown(). A poll in progress returns the events it has already
 * retrieved or PollStatus::CLOSED then, the later polls return PollStatus::CLOSED. To stop the polling thread: close
 * the queue (or set a flag of the application and call wakeUp()), join the thread, release the queue, then close the
 * subscription (and DXEndpoint::closeAndAwaitTermination() when the endpoint is closed). The polling thread holds
 * a shared pointer to the queue.
 *
 * The events that cannot be converted to C++ are skipped and reported to ErrorManager, as for the listeners.
 */
struct DXFCPP_EXPORT EventQueue final : RequireMakeShared<EventQueue> {
    /// The alias to a type of shared pointer to the EventQueue object
    using Ptr = std::shared_ptr<EventQueue>;

    /// The outcome of poll().
    enum class PollStatus {
        /// Events were retrieved: PollResult::events is not empty.
        EVENTS,

        /// No events: the timeout passed or wakeUp() was called.
        NO_EVENTS,

        /// The queue is closed; every later poll returns this status.
        CLOSED,
    };

    /// The result of poll().
    struct PollResult {
        /// The outcome of the poll.
        PollStatus status{PollStatus::NO_EVENTS};

        /// The events in the order of receipt (empty unless the status is PollStatus::EVENTS).
        std::vector<std::shared_ptr<EventType>> events{};
    };

    private:
    JavaObjectHandle<EventQueue> handle_;
    std::atomic<bool> closed_{};

    public:
    /// Creates the queue with the given handle (use create()).
    EventQueue(LockExternalConstructionTag, JavaObjectHandle<EventQueue> &&handle);

    /// Closes the queue and releases it.
    ~EventQueue() noexcept override;

    EventQueue(const EventQueue &) = delete;
    EventQueue(EventQueue &&) = delete;
    EventQueue &operator=(const EventQueue &) = delete;
    EventQueue &operator=(EventQueue &&) = delete;

    /**
     * Creates a queue that receives the events of the given subscription. Create it before the symbols are added to
     * the subscription. The queue of a closed subscription is closed.
     *
     * @param subscription The subscription.
     * @return The new queue.
     * @throws InvalidArgumentException if the subscription is `nullptr`.
     * @throws JavaException if the subscription cannot get a queue (see the rules in the description of the class).
     * @throws GraalException if something happened with the GraalVM.
     */
    static Ptr create(const std::shared_ptr<DXFeedSubscription> &subscription);

    /**
     * Retrieves the received events, waiting for them up to the timeout.
     *
     * Returns PollStatus::EVENTS with the events, PollStatus::NO_EVENTS when the timeout passed or wakeUp() was called,
     * PollStatus::CLOSED when the queue is closed (also when it is closed during the wait).
     *
     * @param timeout The timeout: zero or a negative value returns at once, `std::chrono::milliseconds::max()` waits
     * without a limit.
     * @param limit The maximum number of the events to retrieve, `0` for no limit (the values above `INT32_MAX` mean
     * `INT32_MAX`). A batch of the events received together may exceed it.
     * @return The status and the events.
     * @throws RuntimeException if it is called from a listener or a callback of the library (the wait could deadlock).
     * @throws JavaException if the poll failed (the queue stays usable).
     * @throws GraalException if something happened with the GraalVM.
     */
    PollResult poll(std::chrono::milliseconds timeout, std::size_t limit = 0);

    /**
     * Wakes up the poll in progress, or the next poll if none is in progress: it returns PollStatus::NO_EVENTS.
     * Several calls before a poll wake up one poll.
     *
     * @throws JavaException if something happened with the dxFeed API backend.
     * @throws GraalException if something happened with the GraalVM.
     */
    void wakeUp() const;

    /**
     * Closes the queue: the poll in progress returns the events it has already retrieved or PollStatus::CLOSED, the
     * later polls return PollStatus::CLOSED. It does not wait for the poll in progress. Closing a closed queue does
     * nothing.
     *
     * @throws JavaException if something happened with the dxFeed API backend.
     * @throws GraalException if something happened with the GraalVM.
     */
    void close();

    /**
     * Returns the number of the events dropped because the queue overflowed. It does not decrease and works after the
     * queue is closed.
     *
     * @return The number of the dropped events.
     * @throws InvalidArgumentException if the queue was released by dxfcpp::shutdown().
     * @throws JavaException if something happened with the dxFeed API backend.
     * @throws GraalException if something happened with the GraalVM.
     */
    std::int64_t getDroppedEvents() const;

    /**
     * Returns a string representation of the current object.
     *
     * @return a string representation
     */
    std::string toString() const override;
};

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
