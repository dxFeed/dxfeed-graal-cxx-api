// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <doctest.h>
#include <dxfeed_graal_cpp_api/api.hpp>

#include "../support/TestSupport.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace dxfcpp;
using namespace std::literals;

namespace {

using PollStatus = EventQueue::PollStatus;

constexpr auto DEADLINE = 10s;

// A `LOCAL_HUB` endpoint (no network): the events published on it arrive to the queues of its subscriptions. Unlike
// test::LocalHubFixture, it has no InPlaceExecutor: the events are delivered asynchronously, as in a real feed.
struct LocalHub {
    std::shared_ptr<DXEndpoint> endpoint = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::LOCAL_HUB)->build();
    std::shared_ptr<DXFeed> feed = endpoint->getFeed();
    std::shared_ptr<DXPublisher> publisher = endpoint->getPublisher();

    LocalHub() = default;

    ~LocalHub() {
        endpoint->close();
    }

    LocalHub(const LocalHub &) = delete;
    LocalHub &operator=(const LocalHub &) = delete;

    void publish(const std::string &symbol, double size) const {
        const auto tns = std::make_shared<TimeAndSale>(symbol);

        tns->setSize(size);
        publisher->publishEvents(tns);
    }
};

std::vector<double> sizesOf(const std::vector<std::shared_ptr<EventType>> &events) {
    std::vector<double> sizes{};

    for (const auto &event : events) {
        const auto tns = event->sharedAs<TimeAndSale>();

        REQUIRE(tns);
        sizes.push_back(tns->getSize());
    }

    return sizes;
}

// The errors and warnings in the journal of ErrorManager. The INFO messages of the library are not problems, nor is the
// warning about slow listeners: a busy computer is enough for it.
std::string reportedProblems() {
    std::string problems{};

    for (const auto &error : ErrorManager::getErrors()) {
        if (error.level != ErrorInfo::Level::INFO && error.message.find("the listeners took") == std::string::npos) {
            problems += error.component + ": " + error.message + "\n";
        }
    }

    return problems;
}

// Publishes probes (size 0) until one arrives: then the subscription has reached the hub.
void waitForDelivery(const LocalHub &hub, EventQueue &queue, const std::string &symbol) {
    REQUIRE(test::waitUntil(
        [&] {
            hub.publish(symbol, 0);

            return queue.poll(20ms).status == PollStatus::EVENTS;
        },
        DEADLINE));
}

// Polls until the expected number of the events of the given sizes (not probes) arrive or the deadline passes.
std::vector<double> pollSizes(EventQueue &queue, std::size_t expected, std::size_t limit = 4096) {
    std::vector<double> sizes{};

    test::waitUntil(
        [&] {
            const auto result = queue.poll(50ms, limit);

            REQUIRE(result.status != PollStatus::CLOSED);

            for (const auto size : sizesOf(result.events)) {
                if (size > 0) {
                    sizes.push_back(size);
                }
            }

            return sizes.size() >= expected;
        },
        DEADLINE);

    return sizes;
}

// Runs poll() on a thread created by the test.
std::future<EventQueue::PollResult> pollAsync(const std::shared_ptr<EventQueue> &queue,
                                              std::chrono::milliseconds timeout) {
    return std::async(std::launch::async, [queue, timeout] {
        return queue->poll(timeout);
    });
}

} // namespace

TEST_CASE("EventQueue: the published events arrive by poll() in order") {
    const test::ErrorManagerGuard errorManagerGuard{};
    std::vector<double> sizes{};

    {
        const LocalHub hub{};
        const auto sub = hub.feed->createSubscription(TimeAndSale::TYPE);
        auto queue = EventQueue::create(sub);

        REQUIRE(queue->toString().rfind("EventQueue{", 0) == 0);

        sub->addSymbols("EQ_ORDER");
        waitForDelivery(hub, *queue, "EQ_ORDER");

        for (int i = 1; i <= 10; ++i) {
            hub.publish("EQ_ORDER", i);
        }

        sizes = pollSizes(*queue, 10);

        REQUIRE(queue->getDroppedEvents() == 0);

        // The order of the stop: the queue, the subscription, the endpoint.
        queue->close();
        queue.reset();
        sub->close();
        hub.endpoint->closeAndAwaitTermination();
    }

    REQUIRE(sizes == std::vector<double>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    REQUIRE(reportedProblems() == "");
}

TEST_CASE("EventQueue: the limit of a poll") {
    const LocalHub hub{};
    const auto sub = hub.feed->createSubscription(TimeAndSale::TYPE);
    const auto queue = EventQueue::create(sub);

    sub->addSymbols("EQ_LIMIT");
    waitForDelivery(hub, *queue, "EQ_LIMIT");

    // Drain the probes.
    while (queue->poll(0ms).status == PollStatus::EVENTS) {
    }

    hub.publish("EQ_LIMIT", 1);
    hub.publish("EQ_LIMIT", 2);
    hub.publish("EQ_LIMIT", 3);

    REQUIRE(pollSizes(*queue, 3, 1) == std::vector<double>{1, 2, 3});
}

TEST_CASE("EventQueue: no events after the timeout") {
    const auto sub = DXFeedSubscription::create(TimeAndSale::TYPE);
    const auto queue = EventQueue::create(sub);

    REQUIRE(queue->poll(0ms).status == PollStatus::NO_EVENTS);

    auto start = std::chrono::steady_clock::now();

    REQUIRE(queue->poll(-1000ms).status == PollStatus::NO_EVENTS);
    REQUIRE(std::chrono::steady_clock::now() - start < 900ms);

    start = std::chrono::steady_clock::now();

    const auto result = queue->poll(100ms, 10);

    REQUIRE(result.status == PollStatus::NO_EVENTS);
    REQUIRE(result.events.empty());
    REQUIRE(std::chrono::steady_clock::now() - start >= 50ms);

    sub->close();
}

TEST_CASE("EventQueue: wakeUp() ends a poll with no events") {
    const auto sub = DXFeedSubscription::create(TimeAndSale::TYPE);
    const auto queue = EventQueue::create(sub);

    SUBCASE("before the poll") {
        queue->wakeUp();
        queue->wakeUp();

        const auto start = std::chrono::steady_clock::now();

        REQUIRE(queue->poll(DEADLINE).status == PollStatus::NO_EVENTS);
        REQUIRE(std::chrono::steady_clock::now() - start < DEADLINE / 2);
        // Several calls before a poll wake up one poll.
        REQUIRE(queue->poll(0ms).status == PollStatus::NO_EVENTS);
    }

    SUBCASE("during an endless poll") {
        auto poll = pollAsync(queue, std::chrono::milliseconds::max());
        const auto deadline = std::chrono::steady_clock::now() + DEADLINE;

        // A call before the poll starts wakes it up too.
        do {
            queue->wakeUp();
        } while (poll.wait_for(20ms) != std::future_status::ready && std::chrono::steady_clock::now() < deadline);

        REQUIRE(poll.wait_for(0ms) == std::future_status::ready);
        REQUIRE(poll.get().status == PollStatus::NO_EVENTS);
    }

    sub->close();
}

TEST_CASE("EventQueue: close() ends a poll and the later polls") {
    const auto sub = DXFeedSubscription::create(TimeAndSale::TYPE);
    const auto queue = EventQueue::create(sub);
    auto poll = pollAsync(queue, std::chrono::milliseconds::max());

    std::this_thread::sleep_for(50ms);
    queue->close();

    REQUIRE(poll.wait_for(DEADLINE) == std::future_status::ready);
    REQUIRE(poll.get().status == PollStatus::CLOSED);
    REQUIRE(queue->poll(0ms).status == PollStatus::CLOSED);
    REQUIRE(queue->poll(std::chrono::milliseconds::max()).status == PollStatus::CLOSED);
    REQUIRE_NOTHROW(queue->close());
    REQUIRE_NOTHROW(queue->wakeUp());
    REQUIRE(queue->getDroppedEvents() == 0);

    sub->close();
}

TEST_CASE("EventQueue: closing the subscription closes the queue") {
    const auto sub = DXFeedSubscription::create(TimeAndSale::TYPE);
    const auto queue = EventQueue::create(sub);
    auto poll = pollAsync(queue, std::chrono::milliseconds::max());

    std::this_thread::sleep_for(50ms);
    sub->close();

    REQUIRE(poll.wait_for(DEADLINE) == std::future_status::ready);
    REQUIRE(poll.get().status == PollStatus::CLOSED);
    // The closed status is sticky in the SDK as well.
    REQUIRE(queue->poll(0ms).status == PollStatus::CLOSED);
    REQUIRE(queue->poll(DEADLINE).status == PollStatus::CLOSED);
}

TEST_CASE("EventQueue: getDroppedEvents() counts the events of a closed queue") {
    const LocalHub hub{};
    const auto sub = hub.feed->createSubscription(TimeAndSale::TYPE);
    const auto queue = EventQueue::create(sub);

    sub->addSymbols("EQ_DROPPED");
    waitForDelivery(hub, *queue, "EQ_DROPPED");

    REQUIRE(queue->getDroppedEvents() == 0);

    queue->close();

    double size = 1;

    REQUIRE(test::waitUntil([&] {
        hub.publish("EQ_DROPPED", size++);

        return queue->getDroppedEvents() > 0;
    }));

    const auto dropped = queue->getDroppedEvents();

    hub.publish("EQ_DROPPED", size++);

    REQUIRE(queue->getDroppedEvents() >= dropped);

    sub->close();
}

TEST_CASE("EventQueue: the subscriptions that cannot get a queue") {
    SUBCASE("nullptr") {
        REQUIRE_THROWS_AS(EventQueue::create(nullptr), InvalidArgumentException);
    }

    SUBCASE("a subscription with a queue") {
        const auto sub = DXFeedSubscription::create(TimeAndSale::TYPE);
        const auto queue = EventQueue::create(sub);

        REQUIRE_THROWS_AS(EventQueue::create(sub), JavaException);

        sub->close();
    }

    SUBCASE("a subscription attached to a feed that has symbols") {
        const LocalHub hub{};
        const auto sub = hub.feed->createSubscription(TimeAndSale::TYPE);

        sub->addSymbols("EQ_REFUSED");

        REQUIRE_THROWS_AS(EventQueue::create(sub), JavaException);

        sub->close();
    }

    SUBCASE("a closed subscription") {
        const auto sub = DXFeedSubscription::create(TimeAndSale::TYPE);

        sub->close();

        const auto queue = EventQueue::create(sub);

        REQUIRE(queue->poll(0ms).status == PollStatus::CLOSED);
    }
}

TEST_CASE("EventQueue: the listeners of the subscription") {
    SUBCASE("a listener added after the queue to a subscription with symbols is refused") {
        const auto sub = DXFeedSubscription::create(TimeAndSale::TYPE);

        sub->addSymbols("EQ_LATE_LISTENER");

        const auto queue = EventQueue::create(sub);

        REQUIRE_THROWS_AS(sub->onEvent(), JavaException);

        sub->close();
    }

    SUBCASE("a listener added before the queue is called on the polling thread") {
        const test::ErrorManagerGuard errorManagerGuard{};
        const LocalHub hub{};
        const auto sub = DXFeedSubscription::create(TimeAndSale::TYPE);
        std::shared_ptr<EventQueue> queue{};
        std::atomic<bool> calledOnPollingThread{};
        std::atomic<bool> calledOnOtherThread{};
        std::atomic<bool> pollRefused{};
        const auto pollingThread = std::this_thread::get_id();

        sub->addSymbols("EQ_LISTENER");
        sub->onEvent() += [&](const std::vector<std::shared_ptr<EventType>> &) {
            (std::this_thread::get_id() == pollingThread ? calledOnPollingThread : calledOnOtherThread) = true;

            try {
                (void)queue->poll(0ms);
            } catch (const RuntimeException &) {
                pollRefused = true;
            }
        };

        queue = EventQueue::create(sub);
        sub->attach(hub.feed);

        REQUIRE(test::waitUntil([&] {
            hub.publish("EQ_LISTENER", 1);
            (void)queue->poll(20ms);

            return calledOnPollingThread.load();
        }));
        REQUIRE_FALSE(calledOnOtherThread);
        REQUIRE(pollRefused);
        REQUIRE(reportedProblems() == "");

        queue->close();
        sub->close();
    }
}

TEST_CASE("EventQueue: wakeUp() and close() race with a polling thread") {
    for (int i = 0; i < 200; ++i) {
        const auto sub = DXFeedSubscription::create(TimeAndSale::TYPE);
        const auto queue = EventQueue::create(sub);
        std::atomic<int> wakeUps{};

        std::thread poller([queue, &wakeUps] {
            while (queue->poll(std::chrono::milliseconds::max()).status != PollStatus::CLOSED) {
                ++wakeUps;
            }
        });

        std::thread closer([queue, i] {
            for (int j = 0; j < i % 4; ++j) {
                queue->wakeUp();
            }

            queue->close();
        });

        closer.join();
        poller.join();

        REQUIRE(wakeUps <= i % 4);
        REQUIRE(queue->poll(0ms).status == PollStatus::CLOSED);

        sub->close();
    }
}
