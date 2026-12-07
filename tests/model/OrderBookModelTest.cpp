// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <doctest.h>
#include <dxfeed_graal_cpp_api/api.hpp>

#include "../support/TestSupport.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::literals;
using namespace dxfcpp;

// The model notifies its listeners through the executor of the endpoint (see process()) unless it has its own one.
namespace {

constexpr auto SYMBOL = "BOOK-TEST";

constexpr std::int32_t SNAPSHOT_BEGIN = 0x04;
constexpr std::int32_t SNAPSHOT_END = 0x08;

// What a book shows: the prices of the buy and the sell orders, from the top of each side.
struct Book {
    std::vector<double> buy;
    std::vector<double> sell;

    bool operator==(const Book &) const = default;
};

std::ostream &operator<<(std::ostream &os, const Book &book) {
    os << "buy [";

    for (const auto price : book.buy) {
        os << price << ' ';
    }

    os << "] sell [";

    for (const auto price : book.sell) {
        os << price << ' ';
    }

    return os << ']';
}

std::vector<double> prices(const std::vector<std::shared_ptr<Order>> &orders) {
    std::vector<double> result{};

    for (const auto &order : orders) {
        result.push_back(order->getPrice());
    }

    return result;
}

std::vector<double> sizes(const std::vector<std::shared_ptr<Order>> &orders) {
    std::vector<double> result{};

    for (const auto &order : orders) {
        result.push_back(order->getSize());
    }

    return result;
}

Book bookOf(const OrderBookModel &model) {
    return {prices(model.getBuyOrders()), prices(model.getSellOrders())};
}

// An order of the book: all the orders have the default source, so they form one snapshot.
struct Spec {
    std::int64_t index;
    Side side;
    const Scope &scope;
    double price;
    double size;
    char exchange{'\0'};
    std::string marketMaker{};
};

struct OrderBookModelFixture : test::LocalHubFixture {
    std::shared_ptr<OrderBookModel> model = OrderBookModel::create();
    std::size_t changes{};

    OrderBookModelFixture() {
        model->setSymbol(SYMBOL);
        model->addListener([this](const OrderBookModel &) {
            changes++;
        });
        model->attach(feed);
    }

    // The SDK requires index 0 for an order with SNAPSHOT_END: the order that ends a snapshot gets index 0, and the
    // later orders of the test with the same index (updates, removals) get it too.
    std::int64_t endIndex{-1};

    std::shared_ptr<Order> makeOrder(const Spec &spec, std::int32_t flags) {
        auto order = std::make_shared<Order>(SYMBOL);

        if ((flags & SNAPSHOT_END) != 0) {
            endIndex = spec.index;
        }

        order->setIndex(spec.index == endIndex ? 0 : spec.index);
        order->setSource(OrderSource::DEFAULT);
        order->setOrderSide(spec.side);
        order->setScope(spec.scope);
        order->setPrice(spec.price);
        order->setSize(spec.size);
        order->setEventFlags(flags);

        if (spec.exchange != '\0') {
            order->setExchangeCode(spec.exchange);
        }

        if (!spec.marketMaker.empty()) {
            order->setMarketMaker(spec.marketMaker);
        }

        return order;
    }

    // Publishes the orders as one snapshot and delivers the notifications.
    void publishSnapshot(const std::vector<Spec> &specs) {
        std::vector<std::shared_ptr<Order>> orders{};

        for (std::size_t i = 0; i < specs.size(); i++) {
            auto flags = 0;

            if (i == 0) {
                flags |= SNAPSHOT_BEGIN;
            }

            if (i + 1 == specs.size()) {
                flags |= SNAPSHOT_END;
            }

            orders.push_back(makeOrder(specs[i], flags));
        }

        publisher->publishEvents(orders);
        process();
    }

    // Publishes an update of the book (after a snapshot) and delivers the notifications.
    void publish(const Spec &spec) {
        publisher->publishEvents(makeOrder(spec, 0));
        process();
    }

    // The orders of all the scopes, on both sides of the book.
    static std::vector<Spec> allScopes() {
        return {
            // The buy side: each order hides the one before it (the composite one by the regional one of the exchange,
            // that one by the aggregate one of the market maker, that one by the individual one).
            {1, Side::BUY, Scope::COMPOSITE, 99, 2},
            {2, Side::BUY, Scope::REGIONAL, 98, 3, 'N'},
            {3, Side::BUY, Scope::AGGREGATE, 97, 4, 'N', "MM1"},
            {4, Side::BUY, Scope::ORDER, 96, 1, 'N', "MM1"},
            // The sell side: the regional order hides the composite one.
            {5, Side::SELL, Scope::COMPOSITE, 101, 2},
            {6, Side::SELL, Scope::REGIONAL, 102, 3, 'N'},
        };
    }
};

} // namespace

TEST_CASE("OrderBookModelFilter: the allowed scopes and the names") {
    using F = OrderBookModelFilter;

    for (const auto &scope : Scope::ALL) {
        CHECK(allowScope(F::ALL, scope));
        CHECK(allowScope(F::COMPOSITE, scope) == (scope.get() == Scope::COMPOSITE));
        CHECK(allowScope(F::REGIONAL, scope) == (scope.get() == Scope::REGIONAL));
        CHECK(allowScope(F::AGGREGATE, scope) == (scope.get() == Scope::AGGREGATE));
        CHECK(allowScope(F::ORDER, scope) == (scope.get() == Scope::ORDER));
        CHECK(allowScope(F::COMPOSITE_REGIONAL, scope) ==
              (scope.get() == Scope::COMPOSITE || scope.get() == Scope::REGIONAL));
        CHECK(allowScope(F::COMPOSITE_REGIONAL_AGGREGATE, scope) == (scope.get() != Scope::ORDER));
    }

    CHECK(toString(F::COMPOSITE) == "COMPOSITE");
    CHECK(toString(F::COMPOSITE_REGIONAL_AGGREGATE) == "COMPOSITE_REGIONAL_AGGREGATE");
    CHECK(toString(F::ALL) == "ALL");
    CHECK(toString(static_cast<F>(100)) == "UNKNOWN");
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: the defaults and an empty book") {
    const auto fresh = OrderBookModel::create();

    CHECK((fresh->getFilter() == OrderBookModelFilter::ALL));
    CHECK(fresh->getLotSize() == 1);
    CHECK(fresh->getSymbol().empty());
    CHECK_FALSE(fresh->getExecutor());
    CHECK(fresh->getBuyOrders().empty());
    CHECK(fresh->getSellOrders().empty());

    // Without a symbol or an attach nothing happens and nothing throws.
    CHECK_NOTHROW(fresh->attach(feed));
    CHECK_NOTHROW(fresh->detach(feed));
    CHECK_NOTHROW(fresh->clear());
    CHECK_NOTHROW(fresh->close());

    CHECK(model->getSymbol() == SYMBOL);
    CHECK(model->getBuyOrders().empty());
    CHECK(model->getSellOrders().empty());
    CHECK(changes == 0);
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: every filter and the hiding of the less detailed scopes") {
    // The model keeps the orders of all the scopes: the filter is changed at runtime, without a new publication.
    publishSnapshot(allScopes());

    using F = OrderBookModelFilter;

    struct Expected {
        F filter;
        Book book;
    };

    // The rule of Java OrderBookModel: a more detailed order hides a less detailed one of the same side, so the
    // composite orders are shown only when nothing else is, and so on.
    const std::vector<Expected> expected{
        {F::COMPOSITE, {{99}, {101}}},
        {F::REGIONAL, {{98}, {102}}},
        {F::AGGREGATE, {{97}, {}}},
        {F::ORDER, {{96}, {}}},
        {F::COMPOSITE_REGIONAL, {{98}, {102}}},
        {F::COMPOSITE_REGIONAL_AGGREGATE, {{97}, {102}}},
        {F::ALL, {{96}, {102}}},
    };

    for (const auto &[filter, book] : expected) {
        INFO("filter ", toString(filter));
        model->setFilter(filter);
        process();

        CHECK((model->getFilter() == filter));
        CHECK(bookOf(*model) == book);
    }
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: the orders are sorted by price") {
    publishSnapshot({
        {1, Side::BUY, Scope::ORDER, 100, 1},
        {2, Side::BUY, Scope::ORDER, 101, 2},
        {3, Side::BUY, Scope::ORDER, 99, 3},
        {4, Side::SELL, Scope::ORDER, 103, 1},
        {5, Side::SELL, Scope::ORDER, 102, 2},
        {6, Side::SELL, Scope::ORDER, 104, 3},
    });

    const auto buy = model->getBuyOrders();
    const auto sell = model->getSellOrders();

    CHECK(prices(buy) == std::vector<double>{101, 100, 99});
    CHECK(sizes(buy) == std::vector<double>{2, 1, 3});
    CHECK(prices(sell) == std::vector<double>{102, 103, 104});

    // The lists are copies: they do not change with the model.
    publish({7, Side::BUY, Scope::ORDER, 105, 1});

    CHECK(buy.size() == 3);
    CHECK(prices(model->getBuyOrders()) == std::vector<double>{105, 101, 100, 99});

    // An update with the size 0 removes the order.
    publish({7, Side::BUY, Scope::ORDER, 105, 0});

    CHECK(prices(model->getBuyOrders()) == std::vector<double>{101, 100, 99});
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: the lot size") {
    publishSnapshot(allScopes());
    model->setFilter(OrderBookModelFilter::COMPOSITE_REGIONAL_AGGREGATE);

    CHECK(sizes(model->getBuyOrders()) == std::vector<double>{4});
    CHECK(sizes(model->getSellOrders()) == std::vector<double>{3});

    // The lot size multiplies the sizes of the composite, regional and aggregate orders.
    model->setLotSize(100);

    CHECK(model->getLotSize() == 100);
    CHECK(sizes(model->getBuyOrders()) == std::vector<double>{400});
    CHECK(sizes(model->getSellOrders()) == std::vector<double>{300});

    // ...and not the sizes of the individual ones.
    model->setFilter(OrderBookModelFilter::ORDER);

    CHECK(sizes(model->getBuyOrders()) == std::vector<double>{1});

    // New orders get the lot size too.
    model->setFilter(OrderBookModelFilter::COMPOSITE);
    publish({7, Side::SELL, Scope::COMPOSITE, 100.5, 5});

    // The best sell order is the new one (100.5); the composite order of the snapshot (101) is behind it.
    CHECK(sizes(model->getSellOrders()) == std::vector<double>{500, 200});

    model->setLotSize(1);

    CHECK(sizes(model->getSellOrders()) == std::vector<double>{5, 2});

    CHECK_THROWS_AS(model->setLotSize(0), JavaException);
    CHECK_THROWS_AS(model->setLotSize(-1), JavaException);
    CHECK(model->getLotSize() == 1);
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: the symbol") {
    publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}});
    CHECK(model->getBuyOrders().size() == 1);

    // The orders of the old symbol are removed.
    model->setSymbol("OTHER-" + std::string(SYMBOL));

    CHECK(model->getSymbol() == "OTHER-" + std::string(SYMBOL));
    CHECK(model->getBuyOrders().empty());

    model->setSymbol(SYMBOL);
    model->clear();

    CHECK(model->getSymbol().empty());
    CHECK(model->getBuyOrders().empty());

    CHECK_THROWS_AS(model->setSymbol("\xFF\xFE"), InvalidArgumentException);
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: the listener and its removal") {
    std::vector<Book> seen{};
    const auto listener = OrderBookModelListener::create([&seen](const OrderBookModel &m) {
        // The listener sees the new lists.
        seen.push_back(bookOf(m));
    });

    model->addListener(listener);
    model->addListener(listener); // the same listener is added once

    publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}});

    REQUIRE(seen.size() == 1);
    CHECK(seen[0] == Book{{100}, {}});
    CHECK(changes == 1);

    publish({2, Side::SELL, Scope::ORDER, 101, 1});

    REQUIRE(seen.size() == 2);
    CHECK(seen[1] == Book{{100}, {101}});
    CHECK(changes == 2);

    // A change of the filter that changes the book notifies too.
    model->setFilter(OrderBookModelFilter::COMPOSITE);
    process();

    CHECK(seen.size() == 3);
    CHECK(seen[2] == Book{});

    model->removeListener(listener);
    model->removeListener(listener); // nothing happens
    model->setFilter(OrderBookModelFilter::ALL);
    process();

    CHECK(seen.size() == 3); // not called any more
    CHECK(changes == 4);     // the listener of the fixture is still called

    CHECK_THROWS_AS(model->addListener(std::shared_ptr<OrderBookModelListener>{}), InvalidArgumentException);
    CHECK_THROWS_AS(model->addListener(OrderBookModelListener::Callback{}), InvalidArgumentException);
    CHECK_THROWS_AS(OrderBookModelListener::create({}), InvalidArgumentException);
    CHECK_NOTHROW(model->removeListener(nullptr));
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: a listener of several models") {
    const auto second = OrderBookModel::create();
    std::vector<const OrderBookModel *> sources{};
    const auto listener = OrderBookModelListener::create([&sources](const OrderBookModel &m) {
        sources.push_back(&m);
    });

    second->setSymbol(SYMBOL);
    second->attach(feed);
    model->addListener(listener);
    second->addListener(listener);

    publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}});

    REQUIRE(sources.size() == 2);
    CHECK(((sources[0] == model.get() && sources[1] == second.get()) ||
           (sources[0] == second.get() && sources[1] == model.get())));
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: the executor") {
    const auto modelExecutor = InPlaceExecutor::create();

    // Before the attach: the model that is not attached yet has its executor already.
    const auto fresh = OrderBookModel::create();

    fresh->setExecutor(modelExecutor);
    CHECK(fresh->getExecutor());

    // The executor of the model notifies the listeners instead of the executor of the endpoint.
    model->setExecutor(modelExecutor);
    CHECK(model->getExecutor());

    publisher->publishEvents(makeOrder({1, Side::BUY, Scope::ORDER, 100, 1}, SNAPSHOT_BEGIN | SNAPSHOT_END));
    process();

    CHECK(changes == 0); // the endpoint executor does not notify the listener

    modelExecutor->processAllPendingTasks();

    CHECK(changes == 1);

    // Back to the executor of the endpoint.
    model->setExecutor(nullptr);
    CHECK_FALSE(model->getExecutor());

    publish({2, Side::BUY, Scope::ORDER, 101, 1});

    CHECK(changes == 2);

    model->setExecutor(modelExecutor);
    publish({3, Side::BUY, Scope::ORDER, 102, 1});

    CHECK(changes == 2);

    modelExecutor->processAllPendingTasks();

    CHECK(changes == 3);

    // The empty pointer of any executor type is the default executor too.
    model->setExecutor(std::shared_ptr<InPlaceExecutor>{});
    CHECK_FALSE(model->getExecutor());
}

TEST_CASE("OrderBookModel: the executor of the model before the attach runs the listener in the calling thread") {
    test::LocalHubFixture hub{};
    const auto modelExecutor = InPlaceExecutor::create();
    const auto model = OrderBookModel::create();
    std::mutex mutex{};
    std::vector<std::thread::id> threads{};

    model->setExecutor(modelExecutor);
    model->setSymbol(SYMBOL);
    model->addListener([&](const OrderBookModel &) {
        std::lock_guard lock{mutex};

        threads.push_back(std::this_thread::get_id());
    });
    model->attach(hub.feed);

    auto order = std::make_shared<Order>(SYMBOL);

    order->setIndex(0);
    order->setSource(OrderSource::DEFAULT);
    order->setOrderSide(Side::BUY);
    order->setScope(Scope::ORDER);
    order->setPrice(100);
    order->setSize(1);
    order->setEventFlags(SNAPSHOT_BEGIN | SNAPSHOT_END);
    hub.publisher->publishEvents(order);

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

TEST_CASE("OrderBookModel: the default executor of an endpoint calls the listener in a thread of the SDK") {
    const auto endpoint = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::LOCAL_HUB)->build();
    const auto model = OrderBookModel::create();
    std::mutex mutex{};
    std::vector<std::thread::id> threads{};

    model->setSymbol(SYMBOL);
    model->addListener([&](const OrderBookModel &) {
        std::lock_guard lock{mutex};

        threads.push_back(std::this_thread::get_id());
    });
    model->attach(endpoint->getFeed());

    auto order = std::make_shared<Order>(SYMBOL);

    order->setIndex(0);
    order->setSource(OrderSource::DEFAULT);
    order->setOrderSide(Side::BUY);
    order->setScope(Scope::ORDER);
    order->setPrice(100);
    order->setSize(1);
    order->setEventFlags(SNAPSHOT_BEGIN | SNAPSHOT_END);
    endpoint->getPublisher()->publishEvents(order);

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

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: a closed model") {
    publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}});
    CHECK(changes == 1);

    model->close();
    model->close(); // safe

    publish({2, Side::BUY, Scope::ORDER, 101, 1});

    CHECK(changes == 1); // the listeners are removed

    // The closed model does not add listeners.
    std::size_t calls{};

    model->addListener([&calls](const OrderBookModel &) {
        calls++;
    });
    publish({3, Side::BUY, Scope::ORDER, 102, 1});

    CHECK(calls == 0);
    CHECK(changes == 1);

    // The SDK does not reject the executor of a closed model.
    CHECK_NOTHROW(model->setExecutor(InPlaceExecutor::create()));
    CHECK_NOTHROW(model->setExecutor(nullptr));
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: invalid arguments") {
    CHECK_THROWS_AS(model->attach(nullptr), InvalidArgumentException);
    CHECK_THROWS_AS(model->detach(nullptr), InvalidArgumentException);
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: detach stops the notifications") {
    publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}});
    CHECK(changes == 1);

    model->detach(feed);
    publish({2, Side::BUY, Scope::ORDER, 101, 1});

    CHECK(changes == 1);

    model->attach(feed);
    publishSnapshot({{3, Side::BUY, Scope::ORDER, 102, 1}});

    CHECK(changes >= 2);
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: close during the delivery") {
    std::size_t calls{};
    std::vector<double> topAfterClose{};

    model->addListener([&calls, &topAfterClose](const OrderBookModel &m) {
        calls++;
        m.close(); // removes the listeners during the call; the call goes on
        topAfterClose = prices(m.getBuyOrders());
    });

    publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}});

    CHECK(calls == 1);
    CHECK(changes == 1); // the listener of the fixture was called before the closing one, or not at all after it
    CHECK(topAfterClose == std::vector<double>{100});

    publish({2, Side::BUY, Scope::ORDER, 101, 1});

    CHECK(calls == 1); // no calls after the close
    CHECK(changes == 1);
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: the model is destroyed by its listener") {
    std::size_t calls{};

    model->addListener([this, &calls](const OrderBookModel &) {
        calls++;
        model.reset(); // closes the model and releases its listeners during this call
    });

    publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}});

    CHECK(calls == 1);
    CHECK_FALSE(model);

    publishSnapshot({{2, Side::BUY, Scope::ORDER, 101, 1}});

    CHECK(calls == 1);
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: a listener removes itself and another one") {
    std::shared_ptr<OrderBookModelListener> self{};
    std::size_t selfCalls{};
    std::size_t otherCalls{};
    const auto other = OrderBookModelListener::create([&otherCalls](const OrderBookModel &) {
        otherCalls++;
    });

    self = OrderBookModelListener::create([&](const OrderBookModel &) {
        selfCalls++;
        model->removeListener(self);
        model->removeListener(other);
    });
    model->addListener(self);
    model->addListener(other);

    publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}});
    publish({2, Side::BUY, Scope::ORDER, 101, 1});
    publish({3, Side::BUY, Scope::ORDER, 102, 1});

    CHECK(selfCalls == 1);
    CHECK(otherCalls <= 1);
}

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: an exception of the listener is not propagated") {
    test::ErrorManagerGuard guard{};
    std::size_t calls{};

    model->addListener([&calls](const OrderBookModel &) {
        calls++;

        throw std::runtime_error("listener failure");
    });

    CHECK_NOTHROW(publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}}));
    CHECK_NOTHROW(publish({2, Side::BUY, Scope::ORDER, 101, 1}));

    CHECK(calls == 2);
    CHECK(changes == 2); // the other listeners are called

    bool reported = false;

    for (const auto &error : ErrorManager::getErrors()) {
        if (error.component == "OrderBookModelListener" &&
            error.message.find("listener failure") != std::string::npos) {
            reported = true;
        }
    }

    CHECK(reported);
}

TEST_CASE("OrderBookModel: close from another thread during the delivery") {
    test::LocalHubFixture hub{};
    const auto model = OrderBookModel::create();
    std::atomic<std::int64_t> calls{};

    model->setSymbol(SYMBOL);
    model->addListener([&calls](const OrderBookModel &) {
        calls++;
    });
    model->attach(hub.feed);

    std::atomic<bool> stop{};
    std::thread publisher{[&] {
        for (std::int64_t i = 1; !stop; i++) {
            auto order = std::make_shared<Order>(SYMBOL);

            order->setIndex(i - 1);
            order->setSource(OrderSource::DEFAULT);
            order->setOrderSide(Side::BUY);
            order->setScope(Scope::ORDER);
            order->setPrice(100.0 + static_cast<double>(i));
            order->setSize(1);
            order->setEventFlags(i == 1 ? (SNAPSHOT_BEGIN | SNAPSHOT_END) : 0);
            hub.publisher->publishEvents(order);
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

TEST_CASE_FIXTURE(OrderBookModelFixture, "OrderBookModel: destruction detaches the model") {
    publishSnapshot({{1, Side::BUY, Scope::ORDER, 100, 1}});
    CHECK(changes == 1);

    std::weak_ptr<OrderBookModel> weak = model;

    model.reset();

    CHECK(weak.expired());

    CHECK_NOTHROW(publish({2, Side::BUY, Scope::ORDER, 101, 1}));
}
