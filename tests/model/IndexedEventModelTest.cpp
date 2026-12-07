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

// The scenarios publish orders to a LOCAL_HUB endpoint. The model notifies its listeners through the executor of the
// endpoint (see process()) unless it has its own one.
namespace {

constexpr auto SYMBOL = "INDEXED-MODEL-TEST";
constexpr auto OTHER_SYMBOL = "INDEXED-MODEL-OTHER";

constexpr std::int32_t TX_PENDING = 0x01;
constexpr std::int32_t REMOVE_EVENT = 0x02;
constexpr std::int32_t SNAPSHOT_BEGIN = 0x04;
constexpr std::int32_t SNAPSHOT_END = 0x08;

using Model = IndexedEventModel<Order>;

// The event of a list: the index and the price that tells the events apart.
struct Item {
    std::int64_t index;
    double price;

    bool operator==(const Item &other) const {
        return std::is_eq(this->index <=> other.index) && std::is_eq(price <=> other.price);
    }
};

[[maybe_unused]] std::ostream &operator<<(std::ostream &os, const Item &item) {
    return os << '{' << item.index << ", " << item.price << '}';
}

std::vector<Item> itemsOf(const std::vector<std::shared_ptr<Order>> &orders) {
    std::vector<Item> result{};

    for (const auto &order : orders) {
        result.push_back({order->getIndex(), order->getPrice()});
    }

    return result;
}

std::vector<Item> itemsOf(const Model &model) {
    return itemsOf(model.getEventsList());
}

std::shared_ptr<Order> makeOrder(const char *symbol, std::int64_t index, double price, std::int32_t flags) {
    auto order = std::make_shared<Order>(symbol);

    order->setIndex(index);
    order->setSource(OrderSource::DEFAULT);
    order->setOrderSide(Side::BUY);
    order->setScope(Scope::ORDER);
    order->setPrice(price);
    order->setSize(1);
    order->setEventFlags(flags);

    return order;
}

struct IndexedEventModelFixture : test::LocalHubFixture {
    std::shared_ptr<Model> model = Model::create();
    std::size_t changes{};

    IndexedEventModelFixture() {
        model->setSymbol(SYMBOL);
        model->addListener([this](const Model &) {
            changes++;
        });
        model->attach(feed);
    }

    // The SDK requires index 0 for an order with SNAPSHOT_END: the last item of a snapshot has index 0.
    void publishSnapshot(const std::vector<Item> &items, const char *symbol = SYMBOL) {
        std::vector<std::shared_ptr<Order>> orders{};

        for (std::size_t i = 0; i < items.size(); i++) {
            auto flags = 0;

            if (i == 0) {
                flags |= SNAPSHOT_BEGIN;
            }

            if (i + 1 == items.size()) {
                flags |= SNAPSHOT_END;
            }

            orders.push_back(makeOrder(symbol, items[i].index, items[i].price, flags));
        }

        publisher->publishEvents(orders);
        process();
    }

    void publish(std::int64_t index, double price, std::int32_t flags = 0, const char *symbol = SYMBOL) {
        publisher->publishEvents(makeOrder(symbol, index, price, flags));
        process();
    }
};

} // namespace

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: the defaults and an empty list") {
    const auto fresh = Model::create();

    CHECK_FALSE(fresh->getSymbol().has_value());
    CHECK(fresh->getSizeLimit() == std::numeric_limits<std::int32_t>::max());
    CHECK(fresh->getEventsList().empty());
    CHECK_FALSE(fresh->getExecutor());
    CHECK(fresh->toString().starts_with("IndexedEventModel{"));

    CHECK(model->getSymbol().has_value());
    CHECK(model->getEventsList().empty());
    CHECK(changes == 0);
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: a snapshot, an update and a removal") {
    std::vector<std::vector<Item>> seen{};

    model->addListener([&seen](const Model &m) {
        // The listener sees the new list.
        seen.push_back(itemsOf(m));
    });

    publishSnapshot({{1, 101}, {2, 102}, {0, 100}});

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 100}, {1, 101}, {2, 102}});
    CHECK(changes == 1); // one call for the whole snapshot

    // An update of an event and a new event.
    publish(1, 111);
    publish(3, 103);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 100}, {1, 111}, {2, 102}, {3, 103}});
    CHECK(changes == 3);

    // The event with REMOVE_EVENT leaves the list.
    publish(2, 102, REMOVE_EVENT);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 100}, {1, 111}, {3, 103}});
    CHECK(changes == 4);

    REQUIRE(seen.size() == 4);
    CHECK(seen[0] == std::vector<Item>{{0, 100}, {1, 101}, {2, 102}});
    CHECK(seen[3] == std::vector<Item>{{0, 100}, {1, 111}, {3, 103}});

    // The list that has been returned is a copy.
    const auto copy = model->getEventsList();

    publish(4, 104);

    CHECK(copy.size() == 3);
    CHECK(model->getEventsList().size() == 4);
}

TEST_CASE_FIXTURE(IndexedEventModelFixture,
                  "IndexedEventModel: the events of a snapshot are not visible before its end") {
    publisher->publishEvents(makeOrder(SYMBOL, 1, 101, SNAPSHOT_BEGIN));
    process();

    CHECK(changes == 0);
    CHECK(model->getEventsList().empty());

    publisher->publishEvents(makeOrder(SYMBOL, 0, 100, SNAPSHOT_END));
    process();

    CHECK(changes == 1);
    CHECK(itemsOf(*model) == std::vector<Item>{{0, 100}, {1, 101}});
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: one call of the listener per transaction") {
    publishSnapshot({{1, 101}, {0, 100}});
    REQUIRE(changes == 1);

    // The events of a transaction are pending until the event without TX_PENDING.
    publish(2, 102, TX_PENDING);
    publish(3, 103, TX_PENDING);

    CHECK(changes == 1);
    CHECK(model->getEventsList().size() == 2);

    publish(4, 104);

    CHECK(changes == 2);
    CHECK(itemsOf(*model) == std::vector<Item>{{0, 100}, {1, 101}, {2, 102}, {3, 103}, {4, 104}});

    // The events of a transaction that are published together.
    publisher->publishEvents(std::vector{makeOrder(SYMBOL, 5, 105, TX_PENDING), makeOrder(SYMBOL, 6, 106, TX_PENDING),
                                         makeOrder(SYMBOL, 7, 107, 0)});
    process();

    CHECK(changes == 3);
    CHECK(model->getEventsList().size() == 8);
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: the size limit") {
    CHECK(model->getSizeLimit() == std::numeric_limits<std::int32_t>::max());

    model->setSizeLimit(2);
    CHECK(model->getSizeLimit() == 2);

    publishSnapshot({{1, 101}, {2, 102}, {0, 100}});

    // The first events are dropped.
    CHECK(itemsOf(*model) == std::vector<Item>{{1, 101}, {2, 102}});

    publish(3, 103);

    CHECK(itemsOf(*model) == std::vector<Item>{{2, 102}, {3, 103}});

    model->setSizeLimit(1);

    CHECK(itemsOf(*model) == std::vector<Item>{{3, 103}});

    CHECK_THROWS_AS(model->setSizeLimit(-1), JavaException);
    CHECK(model->getSizeLimit() == 1);
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: the symbol") {
    REQUIRE(model->getSymbol().has_value());
    CHECK(model->getSymbol()->asStringSymbol() == SYMBOL);

    publishSnapshot({{1, 101}, {0, 100}});

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 100}, {1, 101}});

    // A change of the symbol removes the events of the old one and subscribes for the new one.
    model->setSymbol(OTHER_SYMBOL);
    process();

    REQUIRE(model->getSymbol().has_value());
    CHECK(model->getSymbol()->asStringSymbol() == OTHER_SYMBOL);
    CHECK(model->getEventsList().empty());

    publishSnapshot({{1, 201}, {0, 200}}, OTHER_SYMBOL);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 200}, {1, 201}});

    // The events of the old symbol are not received any more.
    publish(2, 102, 0, SYMBOL);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 200}, {1, 201}});

    publish(2, 202, 0, OTHER_SYMBOL);

    CHECK(itemsOf(*model) == std::vector<Item>{{0, 200}, {1, 201}, {2, 202}});

    model->clear();
    process();

    CHECK_FALSE(model->getSymbol().has_value());
    CHECK(model->getEventsList().empty());
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: the listener and its removal") {
    std::vector<std::size_t> sizes{};
    const auto listener = IndexedEventModelListener<Order>::create([&sizes](const Model &m) {
        sizes.push_back(m.getEventsList().size());
    });

    model->addListener(listener);
    model->addListener(listener); // the same listener is added once

    publishSnapshot({{1, 101}, {0, 100}});

    CHECK(sizes == std::vector<std::size_t>{2});
    CHECK(changes == 1);

    publish(2, 102);

    CHECK(sizes == std::vector<std::size_t>{2, 3});

    model->removeListener(listener);
    model->removeListener(listener); // nothing happens

    publish(3, 103);

    CHECK(sizes.size() == 2); // not called any more
    CHECK(changes == 3);      // the listener of the fixture is still called

    const auto added = model->addListener([&sizes](const Model &) {
        sizes.push_back(0);
    });

    publish(4, 104);

    CHECK(sizes.size() == 3);

    model->removeListener(added);
    publish(5, 105);

    CHECK(sizes.size() == 3);

    CHECK_THROWS_AS(model->addListener(std::shared_ptr<IndexedEventModelListener<Order>>{}), InvalidArgumentException);
    CHECK_THROWS_AS(model->addListener(IndexedEventModelListener<Order>::Callback{}), InvalidArgumentException);
    CHECK_THROWS_AS(IndexedEventModelListener<Order>::create({}), InvalidArgumentException);
    CHECK_NOTHROW(model->removeListener(nullptr));
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: a listener of several models") {
    const auto second = Model::create();
    std::vector<const Model *> sources{};
    const auto listener = IndexedEventModelListener<Order>::create([&sources](const Model &m) {
        sources.push_back(&m);
    });

    second->setSymbol(SYMBOL);
    second->attach(feed);
    model->addListener(listener);
    second->addListener(listener);

    publishSnapshot({{1, 101}, {0, 100}});

    REQUIRE(sources.size() == 2);
    CHECK(((sources[0] == model.get() && sources[1] == second.get()) ||
           (sources[0] == second.get() && sources[1] == model.get())));
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: the executor") {
    const auto modelExecutor = InPlaceExecutor::create();

    // Before the attach: the model that is not attached yet has its executor already.
    const auto fresh = Model::create();

    fresh->setExecutor(modelExecutor);
    CHECK(fresh->getExecutor());

    // The executor of the model notifies the listeners instead of the executor of the endpoint.
    model->setExecutor(modelExecutor);
    CHECK(model->getExecutor());

    publisher->publishEvents(makeOrder(SYMBOL, 0, 100, SNAPSHOT_BEGIN | SNAPSHOT_END));
    process();

    CHECK(changes == 0); // the endpoint executor does not notify the listener

    modelExecutor->processAllPendingTasks();

    CHECK(changes == 1);

    // Back to the executor of the endpoint.
    model->setExecutor(nullptr);
    CHECK_FALSE(model->getExecutor());

    publish(1, 101);

    CHECK(changes == 2);

    model->setExecutor(modelExecutor);
    publish(2, 102);

    CHECK(changes == 2);

    modelExecutor->processAllPendingTasks();

    CHECK(changes == 3);

    // The empty pointer of any executor type is the default executor too.
    model->setExecutor(std::shared_ptr<InPlaceExecutor>{});
    CHECK_FALSE(model->getExecutor());
}

TEST_CASE("IndexedEventModel: the executor of the model before the attach runs the listener in the calling thread") {
    test::LocalHubFixture hub{};
    const auto modelExecutor = InPlaceExecutor::create();
    const auto model = Model::create();
    std::mutex mutex{};
    std::vector<std::thread::id> threads{};

    model->setExecutor(modelExecutor);
    model->setSymbol(SYMBOL);
    model->addListener([&](const Model &) {
        std::lock_guard lock{mutex};

        threads.push_back(std::this_thread::get_id());
    });
    model->attach(hub.feed);

    hub.publisher->publishEvents(makeOrder(SYMBOL, 0, 100, SNAPSHOT_BEGIN | SNAPSHOT_END));

    // The thread of the feed only queues the notification.
    CHECK(test::waitUntil(
        [&] {
            modelExecutor->processAllPendingTasks();
            std::lock_guard lock{mutex};

            return !threads.empty();
        },
        10s));

    std::lock_guard lock{mutex};

    CHECK(threads.front() == std::this_thread::get_id());
}

TEST_CASE("IndexedEventModel: the default executor of an endpoint calls the listener in a thread of the SDK") {
    const auto endpoint = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::LOCAL_HUB)->build();
    const auto model = Model::create();
    std::mutex mutex{};
    std::vector<std::thread::id> threads{};

    model->setSymbol(SYMBOL);
    model->addListener([&](const Model &) {
        std::lock_guard lock{mutex};

        threads.push_back(std::this_thread::get_id());
    });
    model->attach(endpoint->getFeed());

    endpoint->getPublisher()->publishEvents(makeOrder(SYMBOL, 0, 100, SNAPSHOT_BEGIN | SNAPSHOT_END));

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

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: a closed model") {
    publishSnapshot({{1, 101}, {0, 100}});
    CHECK(changes == 1);

    model->close();
    model->close(); // safe

    publish(2, 102);

    CHECK(changes == 1); // the listeners are removed

    // The closed model does not add listeners.
    std::size_t calls{};

    model->addListener([&calls](const Model &) {
        calls++;
    });
    publish(3, 103);

    CHECK(calls == 0);
    CHECK(changes == 1);
    CHECK(itemsOf(*model) == std::vector<Item>{{0, 100}, {1, 101}});
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: invalid arguments") {
    CHECK_THROWS_AS(model->attach(nullptr), InvalidArgumentException);
    CHECK_THROWS_AS(model->detach(nullptr), InvalidArgumentException);
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: detach stops the notifications") {
    publishSnapshot({{1, 101}, {0, 100}});
    CHECK(changes == 1);

    model->detach(feed);
    publish(2, 102);

    CHECK(changes == 1);

    model->attach(feed);
    publishSnapshot({{3, 103}, {0, 100}});

    CHECK(changes >= 2);
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: close during the delivery") {
    std::size_t calls{};
    std::size_t sizeAfterClose{};

    model->addListener([&calls, &sizeAfterClose](const Model &m) {
        calls++;
        m.close(); // removes the listeners during the call; the call goes on
        sizeAfterClose = m.getEventsList().size();
    });

    publishSnapshot({{1, 101}, {0, 100}});

    CHECK(calls == 1);
    CHECK(sizeAfterClose == 2);

    publish(2, 102);

    CHECK(calls == 1); // no calls after the close
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: the model is destroyed by its listener") {
    std::size_t calls{};

    model->addListener([this, &calls](const Model &) {
        calls++;
        model.reset(); // closes the model and releases its listeners during this call
    });

    publishSnapshot({{1, 101}, {0, 100}});

    CHECK(calls == 1);
    CHECK_FALSE(model);

    publishSnapshot({{2, 102}, {0, 100}});

    CHECK(calls == 1);
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: a listener removes itself and another one") {
    std::shared_ptr<IndexedEventModelListener<Order>> self{};
    std::size_t selfCalls{};
    std::size_t otherCalls{};
    const auto other = IndexedEventModelListener<Order>::create([&otherCalls](const Model &) {
        otherCalls++;
    });

    self = IndexedEventModelListener<Order>::create([&](const Model &) {
        selfCalls++;
        model->removeListener(self);
        model->removeListener(other);
    });
    model->addListener(self);
    model->addListener(other);

    publishSnapshot({{1, 101}, {0, 100}});
    publish(2, 102);
    publish(3, 103);

    CHECK(selfCalls == 1);
    CHECK(otherCalls <= 1);
}

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: an exception of the listener is not propagated") {
    test::ErrorManagerGuard guard{};
    std::size_t calls{};

    model->addListener([&calls](const Model &) {
        calls++;

        throw std::runtime_error("listener failure");
    });

    CHECK_NOTHROW(publishSnapshot({{1, 101}, {0, 100}}));
    CHECK_NOTHROW(publish(2, 102));

    CHECK(calls == 2);
    CHECK(changes == 2); // the other listeners are called

    bool reported = false;

    for (const auto &error : ErrorManager::getErrors()) {
        if (error.component == "IndexedEventModelListener" &&
            error.message.find("listener failure") != std::string::npos) {
            reported = true;
        }
    }

    CHECK(reported);
}

TEST_CASE("IndexedEventModel: close from another thread during the delivery") {
    test::LocalHubFixture hub{};
    const auto model = Model::create();
    std::atomic<std::int64_t> calls{};

    model->setSymbol(SYMBOL);
    model->addListener([&calls](const Model &) {
        calls++;
    });
    model->attach(hub.feed);

    std::atomic<bool> stop{};
    std::thread publisher{[&] {
        for (std::int64_t i = 1; !stop; i++) {
            hub.publisher->publishEvents(
                makeOrder(SYMBOL, i - 1, 100.0 + static_cast<double>(i), i == 1 ? (SNAPSHOT_BEGIN | SNAPSHOT_END) : 0));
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
TEST_CASE("IndexedEventModel: close waits for a listener call in flight") {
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
    endpoint->getPublisher()->publishEvents(makeOrder(SYMBOL, 0, 100, SNAPSHOT_BEGIN | SNAPSHOT_END));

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

        endpoint->getPublisher()->publishEvents(makeOrder(SYMBOL, 1, 101, 0));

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

TEST_CASE_FIXTURE(IndexedEventModelFixture, "IndexedEventModel: destruction detaches the model") {
    publishSnapshot({{1, 101}, {0, 100}});
    CHECK(changes == 1);

    std::weak_ptr<Model> weak = model;

    model.reset();

    CHECK(weak.expired());

    CHECK_NOTHROW(publish(2, 102));
}
