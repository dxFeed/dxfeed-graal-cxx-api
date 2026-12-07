// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <doctest.h>
#include <dxfeed_graal_cpp_api/api.hpp>

#include "../support/TestSupport.hpp"

#include <atomic>
#include <compare>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::literals;
using namespace dxfcpp;

// The scenarios publish time and sales to a LOCAL_HUB endpoint. The model notifies its listeners through the executor
// of the endpoint (see process()) unless it has its own one.
namespace {

constexpr auto SYMBOL = "TIME-SERIES-MODEL-TEST";
constexpr auto OTHER_SYMBOL = "TIME-SERIES-MODEL-OTHER";

constexpr std::int32_t TX_PENDING = 0x01;
constexpr std::int32_t REMOVE_EVENT = 0x02;
constexpr std::int32_t SNAPSHOT_BEGIN = 0x04;
constexpr std::int32_t SNAPSHOT_END = 0x08;

constexpr auto NOT_SUBSCRIBED = std::numeric_limits<std::int64_t>::max();

using Model = TimeSeriesEventModel<TimeAndSale>;

// The event of a list: the time and the size that tells the events apart.
struct Item {
    std::int64_t time;
    double size;

    bool operator==(const Item &other) const {
        return std::is_eq(this->time <=> other.time) && std::is_eq(size <=> other.size);
    }
};

[[maybe_unused]] std::ostream &operator<<(std::ostream &os, const Item &item) {
    return os << '{' << item.time << ", " << item.size << '}';
}

std::vector<Item> itemsOf(const std::vector<std::shared_ptr<TimeAndSale>> &events) {
    std::vector<Item> result{};

    for (const auto &event : events) {
        result.push_back({event->getTime(), event->getSize()});
    }

    return result;
}

std::vector<Item> itemsOf(const Model &model) {
    return itemsOf(model.getEventsList());
}

std::shared_ptr<TimeAndSale> makeEvent(const char *symbol, std::int64_t time, double size, std::int32_t flags) {
    auto event = std::make_shared<TimeAndSale>(symbol);

    event->setTime(time);
    event->setSize(size);
    event->setEventFlags(flags);

    return event;
}

struct TimeSeriesEventModelFixture : test::LocalHubFixture {
    std::shared_ptr<Model> model = Model::create();
    std::size_t changes{};

    TimeSeriesEventModelFixture() {
        model->setSymbol(SYMBOL);
        model->setFromTime(0);
        model->addListener([this](const Model &) {
            changes++;
        });
        model->attach(feed);
        process();
    }

    // A snapshot: the first event begins it, the last one ends it.
    void publishSnapshot(const std::vector<Item> &items, const char *symbol = SYMBOL) {
        std::vector<std::shared_ptr<TimeAndSale>> events{};

        for (std::size_t i = 0; i < items.size(); i++) {
            auto flags = 0;

            if (i == 0) {
                flags |= SNAPSHOT_BEGIN;
            }

            if (i + 1 == items.size()) {
                flags |= SNAPSHOT_END;
            }

            events.push_back(makeEvent(symbol, items[i].time, items[i].size, flags));
        }

        publisher->publishEvents(events);
        process();
    }

    void publish(std::int64_t time, double size, std::int32_t flags = 0, const char *symbol = SYMBOL) {
        publisher->publishEvents(makeEvent(symbol, time, size, flags));
        process();
    }
};

} // namespace

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: the defaults and an empty list") {
    const auto fresh = Model::create();

    CHECK_FALSE(fresh->getSymbol().has_value());
    CHECK(fresh->getFromTime() == NOT_SUBSCRIBED);
    CHECK(fresh->getSizeLimit() == std::numeric_limits<std::int32_t>::max());
    CHECK(fresh->getEventsList().empty());
    CHECK_FALSE(fresh->getExecutor());
    CHECK(fresh->toString().starts_with("TimeSeriesEventModel{"));

    CHECK(model->getSymbol().has_value());
    CHECK(model->getFromTime() == 0);
    CHECK(model->getEventsList().empty());
    CHECK(changes == 0);
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: a snapshot, an update and a removal") {
    std::vector<std::vector<Item>> seen{};

    model->addListener([&seen](const Model &m) {
        // The listener sees the new list.
        seen.push_back(itemsOf(m));
    });

    publishSnapshot({{3000, 3}, {2000, 2}, {1000, 1}, {0, 0}});

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 0}, {1000, 1}, {2000, 2}, {3000, 3}});
    CHECK(changes == 1); // one call for the whole snapshot

    // An update of an event and a new event.
    publish(2000, 22);
    publish(4000, 4);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 0}, {1000, 1}, {2000, 22}, {3000, 3}, {4000, 4}});
    CHECK(changes == 3);

    // The event with REMOVE_EVENT leaves the list.
    publish(3000, 3, REMOVE_EVENT);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 0}, {1000, 1}, {2000, 22}, {4000, 4}});
    CHECK(changes == 4);

    REQUIRE(seen.size() == 4);
    CHECK(seen[0] == std::vector<Item>{{0, 0}, {1000, 1}, {2000, 2}, {3000, 3}});
    CHECK(seen[3] == std::vector<Item>{{0, 0}, {1000, 1}, {2000, 22}, {4000, 4}});

    // The list that has been returned is a copy.
    const auto copy = model->getEventsList();

    publish(5000, 5);

    CHECK(copy.size() == 4);
    CHECK(model->getEventsList().size() == 5);
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: one call of the listener per transaction") {
    publishSnapshot({{2000, 2}, {0, 1}});
    REQUIRE(changes == 1);

    // The events of a transaction are pending until the event without TX_PENDING.
    publish(3000, 3, TX_PENDING);
    publish(4000, 4, TX_PENDING);

    CHECK(changes == 1);
    CHECK(model->getEventsList().size() == 2);

    publish(5000, 5);

    CHECK(changes == 2);
    CHECK(itemsOf(*model) == std::vector<Item>{{0, 1}, {2000, 2}, {3000, 3}, {4000, 4}, {5000, 5}});

    // The events of a transaction that are published together.
    publisher->publishEvents(std::vector{makeEvent(SYMBOL, 6000, 6, TX_PENDING), makeEvent(SYMBOL, 7000, 7, TX_PENDING),
                                         makeEvent(SYMBOL, 8000, 8, 0)});
    process();

    CHECK(changes == 3);
    CHECK(model->getEventsList().size() == 8);
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: the size limit") {
    CHECK(model->getSizeLimit() == std::numeric_limits<std::int32_t>::max());

    model->setSizeLimit(2);
    CHECK(model->getSizeLimit() == 2);

    publishSnapshot({{3000, 3}, {2000, 2}, {0, 1}});

    // The first (the oldest) events are dropped.
    CHECK(itemsOf(*model) == std::vector<Item>{{2000, 2}, {3000, 3}});

    publish(4000, 4);

    CHECK(itemsOf(*model) == std::vector<Item>{{3000, 3}, {4000, 4}});

    model->setSizeLimit(1);

    CHECK(itemsOf(*model) == std::vector<Item>{{4000, 4}});

    CHECK_THROWS_AS(model->setSizeLimit(-1), JavaException);
    CHECK(model->getSizeLimit() == 1);
}

// The SDK requires time 0 for an event with SNAPSHOT_END, so the snapshots of the scenarios end with the event of time
// 0; the model keeps only the events that are not earlier than the from-time of its subscription.
TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: the from-time and its change") {
    model->setFromTime(NOT_SUBSCRIBED);
    process();

    CHECK(model->getFromTime() == NOT_SUBSCRIBED);

    // Not subscribed: the model receives nothing.
    publishSnapshot({{3000, 3}, {0, 0}});

    CHECK(model->getEventsList().empty());

    const auto changesBefore = changes;

    model->setFromTime(3500);
    process();

    CHECK(model->getFromTime() == 3500);

    publishSnapshot({{4000, 4}, {3000, 3}, {0, 0}});

    CHECK(itemsOf(*model) == std::vector<Item>{{4000, 4}});
    CHECK(changes > changesBefore);

    // Not subscribed again: the list is cleared.
    model->setFromTime(NOT_SUBSCRIBED);
    process();

    CHECK(model->getEventsList().empty());

    // An earlier from-time: the events from it are kept.
    model->setFromTime(1500);
    process();

    publishSnapshot({{4000, 4}, {2000, 2}, {1000, 1}, {0, 0}});

    CHECK(itemsOf(*model) == std::vector<Item>{{2000, 2}, {4000, 4}});
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: the symbol") {
    REQUIRE(model->getSymbol().has_value());
    CHECK(model->getSymbol()->asStringSymbol() == SYMBOL);

    publishSnapshot({{2000, 2}, {0, 1}});

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 1}, {2000, 2}});

    // A change of the symbol removes the events of the old one and subscribes for the new one.
    model->setSymbol(OTHER_SYMBOL);
    process();

    REQUIRE(model->getSymbol().has_value());
    CHECK(model->getSymbol()->asStringSymbol() == OTHER_SYMBOL);
    CHECK(model->getEventsList().empty());

    publishSnapshot({{2000, 22}, {0, 11}}, OTHER_SYMBOL);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 11}, {2000, 22}});

    // The events of the old symbol are not received any more.
    publish(3000, 3, 0, SYMBOL);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 11}, {2000, 22}});

    publish(3000, 33, 0, OTHER_SYMBOL);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 11}, {2000, 22}, {3000, 33}});

    // clear() drops the symbol, the from-time and the events.
    model->clear();
    process();

    CHECK_FALSE(model->getSymbol().has_value());
    CHECK(model->getFromTime() == NOT_SUBSCRIBED);
    CHECK(model->getEventsList().empty());
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: the model of candles") {
    const auto candleSymbol = CandleSymbol::valueOf("CANDLE-MODEL{=d}");
    const auto candles = TimeSeriesEventModel<Candle>::create();

    candles->setSymbol(candleSymbol);
    candles->setFromTime(0);

    std::size_t calls{};

    candles->addListener([&calls](const TimeSeriesEventModel<Candle> &) {
        calls++;
    });
    candles->attach(feed);
    process();

    auto first = std::make_shared<Candle>(candleSymbol);
    auto second = std::make_shared<Candle>(candleSymbol);

    second->setTime(2000);
    second->setClose(20);
    second->setEventFlags(SNAPSHOT_BEGIN);
    first->setTime(0);
    first->setClose(10);
    first->setEventFlags(SNAPSHOT_END);
    publishAndProcess(std::vector{second, first});

    CHECK(calls == 1);

    const auto list = candles->getEventsList();

    REQUIRE(list.size() == 2);
    CHECK(list[0]->getClose() == 10);
    CHECK(list[1]->getClose() == 20);
    CHECK(candles->getSymbol()->toString() == SymbolWrapper(candleSymbol).toString());

    candles->close();
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: the listener and its removal") {
    std::vector<std::size_t> sizes{};
    const auto listener = TimeSeriesEventModelListener<TimeAndSale>::create([&sizes](const Model &m) {
        sizes.push_back(m.getEventsList().size());
    });

    model->addListener(listener);
    model->addListener(listener); // the same listener is added once

    publishSnapshot({{2000, 2}, {0, 1}});

    CHECK(sizes == std::vector<std::size_t>{2});
    CHECK(changes == 1);

    publish(3000, 3);

    CHECK(sizes == std::vector<std::size_t>{2, 3});

    model->removeListener(listener);
    model->removeListener(listener); // nothing happens

    publish(4000, 4);

    CHECK(sizes.size() == 2); // not called any more
    CHECK(changes == 3);      // the listener of the fixture is still called

    const auto added = model->addListener([&sizes](const Model &) {
        sizes.push_back(0);
    });

    publish(5000, 5);

    CHECK(sizes.size() == 3);

    model->removeListener(added);
    publish(6000, 6);

    CHECK(sizes.size() == 3);

    CHECK_THROWS_AS(model->addListener(std::shared_ptr<TimeSeriesEventModelListener<TimeAndSale>>{}),
                    InvalidArgumentException);
    CHECK_THROWS_AS(model->addListener(TimeSeriesEventModelListener<TimeAndSale>::Callback{}),
                    InvalidArgumentException);
    CHECK_THROWS_AS(TimeSeriesEventModelListener<TimeAndSale>::create({}), InvalidArgumentException);
    CHECK_NOTHROW(model->removeListener(nullptr));
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: the executor") {
    const auto modelExecutor = InPlaceExecutor::create();

    // Before the attach: the model that is not attached yet has its executor already.
    const auto fresh = Model::create();

    fresh->setExecutor(modelExecutor);
    CHECK(fresh->getExecutor());

    // The executor of the model notifies the listeners instead of the executor of the endpoint.
    model->setExecutor(modelExecutor);
    CHECK(model->getExecutor());

    publisher->publishEvents(makeEvent(SYMBOL, 0, 1, SNAPSHOT_BEGIN | SNAPSHOT_END));
    process();

    CHECK(changes == 0); // the endpoint executor does not notify the listener

    modelExecutor->processAllPendingTasks();

    CHECK(changes == 1);

    // Back to the executor of the endpoint.
    model->setExecutor(nullptr);
    CHECK_FALSE(model->getExecutor());

    publish(2000, 2);

    CHECK(changes == 2);

    model->setExecutor(modelExecutor);
    publish(3000, 3);

    CHECK(changes == 2);

    modelExecutor->processAllPendingTasks();

    CHECK(changes == 3);

    // The empty pointer of any executor type is the default executor too.
    model->setExecutor(std::shared_ptr<InPlaceExecutor>{});
    CHECK_FALSE(model->getExecutor());
}

TEST_CASE("TimeSeriesEventModel: the default executor of an endpoint calls the listener in a thread of the SDK") {
    const auto endpoint = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::LOCAL_HUB)->build();
    const auto model = Model::create();
    std::mutex mutex{};
    std::vector<std::thread::id> threads{};

    model->setSymbol(SYMBOL);
    model->setFromTime(0);
    model->addListener([&](const Model &) {
        std::lock_guard lock{mutex};

        threads.push_back(std::this_thread::get_id());
    });
    model->attach(endpoint->getFeed());

    endpoint->getPublisher()->publishEvents(makeEvent(SYMBOL, 0, 1, SNAPSHOT_BEGIN | SNAPSHOT_END));

    CHECK(test::waitUntil([&] {
        std::lock_guard lock{mutex};

        return !threads.empty();
    }));

    {
        std::lock_guard lock{mutex};

        CHECK(threads.front() != std::this_thread::get_id());
    }

    model->close();
    endpoint->close();
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: a closed model") {
    publishSnapshot({{2000, 2}, {0, 1}});
    CHECK(changes == 1);

    model->close();
    model->close(); // safe

    publish(3000, 3);

    CHECK(changes == 1); // the listeners are removed

    // The closed model does not add listeners.
    std::size_t calls{};

    model->addListener([&calls](const Model &) {
        calls++;
    });
    publish(4000, 4);

    CHECK(calls == 0);
    CHECK(changes == 1);
    CHECK(itemsOf(*model) == std::vector<Item>{{0, 1}, {2000, 2}});
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: invalid arguments") {
    CHECK_THROWS_AS(model->attach(nullptr), InvalidArgumentException);
    CHECK_THROWS_AS(model->detach(nullptr), InvalidArgumentException);
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: detach stops the notifications") {
    publishSnapshot({{2000, 2}, {0, 1}});
    CHECK(changes == 1);

    model->detach(feed);
    publish(3000, 3);

    CHECK(changes == 1);

    model->attach(feed);
    publishSnapshot({{4000, 4}, {0, 1}});

    CHECK(changes >= 2);
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: close during the delivery") {
    std::size_t calls{};
    std::size_t sizeAfterClose{};

    model->addListener([&calls, &sizeAfterClose](const Model &m) {
        calls++;
        m.close(); // removes the listeners during the call; the call goes on
        sizeAfterClose = m.getEventsList().size();
    });

    publishSnapshot({{2000, 2}, {0, 1}});

    CHECK(calls == 1);
    CHECK(sizeAfterClose == 2);

    publish(3000, 3);

    CHECK(calls == 1); // no calls after the close
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: the model is destroyed by its listener") {
    std::size_t calls{};

    model->addListener([this, &calls](const Model &) {
        calls++;
        model.reset(); // closes the model and releases its listeners during this call
    });

    publishSnapshot({{2000, 2}, {0, 1}});

    CHECK(calls == 1);
    CHECK_FALSE(model);

    publish(3000, 3);

    CHECK(calls == 1);
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: a listener removes itself and another one") {
    std::shared_ptr<TimeSeriesEventModelListener<TimeAndSale>> self{};
    std::size_t selfCalls{};
    std::size_t otherCalls{};
    const auto other = TimeSeriesEventModelListener<TimeAndSale>::create([&otherCalls](const Model &) {
        otherCalls++;
    });

    self = TimeSeriesEventModelListener<TimeAndSale>::create([&](const Model &) {
        selfCalls++;
        model->removeListener(self);
        model->removeListener(other);
    });
    model->addListener(self);
    model->addListener(other);

    publishSnapshot({{2000, 2}, {0, 1}});
    publish(3000, 3);
    publish(4000, 4);

    CHECK(selfCalls == 1);
    CHECK(otherCalls <= 1);
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: an exception of the listener is not propagated") {
    test::ErrorManagerGuard guard{};
    std::size_t calls{};

    model->addListener([&calls](const Model &) {
        calls++;

        throw std::runtime_error("listener failure");
    });

    CHECK_NOTHROW(publishSnapshot({{2000, 2}, {0, 1}}));
    CHECK_NOTHROW(publish(3000, 3));

    CHECK(calls == 2);
    CHECK(changes == 2); // the other listeners are called

    bool reported = false;

    for (const auto &error : ErrorManager::getErrors()) {
        if (error.component == "TimeSeriesEventModelListener" &&
            error.message.find("listener failure") != std::string::npos) {
            reported = true;
        }
    }

    CHECK(reported);
}

TEST_CASE("TimeSeriesEventModel: close from another thread during the delivery") {
    test::LocalHubFixture hub{};
    const auto model = Model::create();
    std::atomic<std::int64_t> calls{};

    model->setSymbol(SYMBOL);
    model->setFromTime(0);
    model->addListener([&calls](const Model &) {
        calls++;
    });
    model->attach(hub.feed);

    std::atomic<bool> stop{};
    std::thread publisher{[&] {
        for (std::int64_t i = 1; !stop; i++) {
            hub.publisher->publishEvents(makeEvent(SYMBOL, (i - 1) * 1000, static_cast<double>(i),
                                                   i == 1 ? (SNAPSHOT_BEGIN | SNAPSHOT_END) : 0));
            hub.process();
        }
    }};

    CHECK(test::waitUntil([&] {
        return calls > 3;
    }));

    // close() is the only thread-safe function besides attach() and detach().
    model->close();

    const auto afterClose = calls.load();

    std::this_thread::sleep_for(100ms);
    stop = true;
    publisher.join();

    // A call that was in progress at the close may end after it; none starts later.
    CHECK(calls.load() <= afterClose + 1);
}

// A listener call that is in progress keeps close() inside: it waits for the call, so the listener does not use the
// model after close() returns; dropping the last shared_ptr does not wait, the call keeps the model alive. The default
// executor of an endpoint calls the listener in a thread of the SDK, so the call can be blocked while the test thread
// goes on.
TEST_CASE("TimeSeriesEventModel: close waits for a listener call in flight") {
    const auto endpoint = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::LOCAL_HUB)->build();
    auto model = Model::create();
    std::mutex mutex{};
    std::condition_variable condition{};
    bool entered{};
    bool released{};
    std::atomic<std::int64_t> calls{};

    const auto release = [&] {
        {
            std::lock_guard lock{mutex};

            released = true;
        }

        condition.notify_all();
    };

    model->setSymbol(SYMBOL);
    model->setFromTime(0);
    model->addListener([&](const Model &) {
        calls++;

        std::unique_lock lock{mutex};

        entered = true;
        condition.notify_all();

        // Bounded: a failure of the test does not hang it.
        condition.wait_for(lock, 30s, [&] {
            return released;
        });
    });
    model->attach(endpoint->getFeed());
    endpoint->getPublisher()->publishEvents(makeEvent(SYMBOL, 0, 1, SNAPSHOT_BEGIN | SNAPSHOT_END));

    bool listenerEntered{};

    {
        std::unique_lock lock{mutex};

        listenerEntered = condition.wait_for(lock, 10s, [&] {
            return entered;
        });
    }

    CHECK(listenerEntered);

    if (!listenerEntered) {
        release();
        model->close();
        endpoint->close();

        return;
    }

    // No call starts after the model has stopped.
    const auto checkNoMoreCalls = [&] {
        const auto before = calls.load();

        CHECK(before == 1);

        endpoint->getPublisher()->publishEvents(makeEvent(SYMBOL, 1000, 2, 0));

        CHECK_FALSE(test::waitUntil(
            [&] {
                return calls.load() > before;
            },
            300ms));
    };

    SUBCASE("close") {
        std::atomic<bool> finished{};
        std::thread helper{[&] {
            model->close();
            finished = true;
        }};

        // The call is blocked: close() must not return. This wait is bounded and only negative: it cannot fail when
        // close() waits, as it must.
        CHECK_FALSE(test::waitUntil(
            [&] {
                return finished.load();
            },
            300ms));

        release();

        CHECK(test::waitUntil(
            [&] {
                return finished.load();
            },
            10s));

        helper.join();
        checkNoMoreCalls();
    }

    SUBCASE("the last shared_ptr is dropped") {
        std::weak_ptr<Model> weak = model;

        // The call in progress holds a shared_ptr of the model: the drop does not block, and the model is destroyed
        // when the call returns.
        model.reset();

        CHECK_FALSE(weak.expired());

        release();

        CHECK(test::waitUntil(
            [&] {
                return weak.expired();
            },
            10s));

        checkNoMoreCalls();
    }

    release();
    endpoint->close();
}

TEST_CASE_FIXTURE(TimeSeriesEventModelFixture, "TimeSeriesEventModel: destruction detaches the model") {
    publishSnapshot({{2000, 2}, {0, 1}});
    CHECK(changes == 1);

    std::weak_ptr<Model> weak = model;

    model.reset();

    CHECK(weak.expired());

    CHECK_NOTHROW(publish(3000, 3));
}
