// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <dxfeed_graal_cpp_api/api.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace dxfcpp;
using namespace std::literals;

/*
 * Prints the order book of a symbol that OrderBookModel builds: the composite, regional, aggregate and individual
 * orders that a filter chooses, with the lot size applied.
 *
 * Without an address the sample publishes the orders of several scopes to a local hub and prints the book with the
 * filter COMPOSITE and then with the filter of the arguments, so it runs offline and exits with 0. With an address it
 * prints the best orders of the book on each change until it is stopped or --duration has passed.
 */

void printUsage() {
    const auto usageString = R"(
Usage:
OrderBookModelSample [<address>] [--symbol <symbol>] [--filter <filter>] [--lot-size <n>] [--depth <n>]
                     [--duration <seconds>]

Where:
    address  - The address to connect to (e.g. "demo.dxfeed.com:7300"). Without it the sample publishes orders to a
               local hub and prints the book.
    symbol   - The symbol of the book. The default is BOOK-SAMPLE (the symbol of the local hub).
    filter   - COMPOSITE, REGIONAL, AGGREGATE, ORDER, COMPOSITE_REGIONAL, COMPOSITE_REGIONAL_AGGREGATE or ALL
               (the default).
    lot-size - The multiplier of the sizes of the composite, regional and aggregate orders. The default is 1.
    depth    - How many orders of each side to print. The default is 10.
    duration - With an address: run for the given number of seconds and exit. Without it the sample runs until it is
               stopped.

Examples:
    OrderBookModelSample
    OrderBookModelSample --filter COMPOSITE_REGIONAL --lot-size 100
    OrderBookModelSample demo.dxfeed.com:7300 --symbol AAPL --filter COMPOSITE_REGIONAL --depth 5 --duration 10)";

    std::cout << usageString << std::endl;
}

struct Options {
    std::string address{};
    std::string symbol{"BOOK-SAMPLE"};
    OrderBookModelFilter filter{OrderBookModelFilter::ALL};
    std::int32_t lotSize{1};
    std::size_t depth{10};
    std::int64_t durationSeconds{0};
};

OrderBookModelFilter parseFilter(const std::string &name) {
    using F = OrderBookModelFilter;

    for (const auto filter : {F::COMPOSITE, F::REGIONAL, F::AGGREGATE, F::ORDER, F::COMPOSITE_REGIONAL,
                              F::COMPOSITE_REGIONAL_AGGREGATE, F::ALL}) {
        if (toString(filter) == name) {
            return filter;
        }
    }

    throw std::invalid_argument("Unknown filter: " + name);
}

Options parseOptions(int argc, char **argv) {
    Options options{};

    for (int i = 1; i < argc; i++) {
        const std::string arg = argv[i];
        const auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                throw std::invalid_argument("No value of " + arg);
            }

            return argv[++i];
        };

        if (arg == "--symbol") {
            options.symbol = value();
        } else if (arg == "--filter") {
            options.filter = parseFilter(value());
        } else if (arg == "--lot-size") {
            options.lotSize = std::stoi(value());
        } else if (arg == "--depth") {
            options.depth = static_cast<std::size_t>(std::stoul(value()));
        } else if (arg == "--duration") {
            options.durationSeconds = std::stoll(value());
        } else if (arg.starts_with("--")) {
            throw std::invalid_argument("Unknown option: " + arg);
        } else {
            options.address = arg;
        }
    }

    return options;
}

void printSide(const char *name, const std::vector<std::shared_ptr<Order>> &orders, std::size_t depth) {
    for (std::size_t i = 0; i < orders.size() && i < depth; i++) {
        const auto &order = orders[i];

        std::cout << "  " << name << " " << order->getPrice() << " x " << order->getSize() << " ("
                  << order->getScope().toString() << ", " << order->getSource().name() << ")\n";
    }
}

void printBook(const OrderBookModel &model, std::size_t depth) {
    const auto buy = model.getBuyOrders();
    const auto sell = model.getSellOrders();

    std::cout << "Filter " << toString(model.getFilter()) << ": " << buy.size() << " buy, " << sell.size() << " sell\n";
    printSide("Buy", buy, depth);
    printSide("Sell", sell, depth);
    std::cout << std::flush;
}

std::shared_ptr<Order> makeOrder(const Options &options, std::int64_t index, const Scope &scope, const Side &side,
                                 double price, double size, bool first, bool last) {
    auto order = std::make_shared<Order>(options.symbol);

    order->setIndex(index);
    order->setSource(OrderSource::DEFAULT);
    order->setScope(scope);
    order->setOrderSide(side);
    order->setPrice(price);
    order->setSize(size);
    order->setEventFlags(static_cast<std::int32_t>((first ? EventFlag::SNAPSHOT_BEGIN.getFlag() : 0U) |
                                                   (last ? EventFlag::SNAPSHOT_END.getFlag() : 0U)));

    return order;
}

// Publishes the orders of several scopes to a local hub and prints the book with the filter COMPOSITE and with the
// filter of the options.
int runOffline(const Options &options) {
    const auto executor = InPlaceExecutor::create();
    const auto hub = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::LOCAL_HUB)->withExecutor(executor)->build();
    const auto model = OrderBookModel::create();

    model->setFilter(OrderBookModelFilter::COMPOSITE);
    model->setLotSize(options.lotSize);
    model->setSymbol(options.symbol);
    model->attach(hub->getFeed());

    // One snapshot of the orders of all the scopes: the model keeps all of them, and the filter chooses the ones to show.
    hub->getPublisher()->publishEvents(std::vector{
        makeOrder(options, 1, Scope::ORDER, Side::BUY, 100, 10, true, false),
        makeOrder(options, 2, Scope::ORDER, Side::BUY, 101, 5, false, false),
        makeOrder(options, 3, Scope::ORDER, Side::SELL, 102, 7, false, false),
        makeOrder(options, 4, Scope::COMPOSITE, Side::BUY, 99, 2, false, false),
        // The order that ends a snapshot has index 0.
        makeOrder(options, 0, Scope::REGIONAL, Side::SELL, 103, 3, false, true),
    });
    executor->processAllPendingTasks();

    printBook(*model, options.depth);

    // The filter is changed without a new publication; the book changes at once.
    model->setFilter(options.filter);
    printBook(*model, options.depth);

    model->close();
    hub->close();

    return 0;
}

// Prints the best orders of the book on each change.
int runOnline(const Options &options) {
    const auto endpoint = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::FEED)->build();
    const auto model = OrderBookModel::create();
    const auto depth = options.depth;

    model->setFilter(options.filter);
    model->setLotSize(options.lotSize);
    model->setSymbol(options.symbol);
    // The listener runs on the executor of the endpoint; it reads the model there, as the model requires.
    model->addListener([depth](const OrderBookModel &m) {
        printBook(m, depth);
    });
    model->attach(endpoint->getFeed());
    endpoint->connect(options.address);

    if (options.durationSeconds > 0) {
        std::this_thread::sleep_for(std::chrono::seconds(options.durationSeconds));
    } else {
        for (;;) {
            std::this_thread::sleep_for(1h);
        }
    }

    model->close();
    endpoint->close();

    return 0;
}

int main(int argc, char **argv) {
    try {
        const auto options = parseOptions(argc, argv);

        return options.address.empty() ? runOffline(options) : runOnline(options);
    } catch (const std::invalid_argument &e) {
        std::cerr << e.what() << std::endl;
        printUsage();

        return 1;
    } catch (const std::exception &e) {
        std::cerr << e.what() << std::endl;

        return 1;
    }
}
