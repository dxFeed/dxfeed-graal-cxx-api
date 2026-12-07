// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include "MarketDepthMailbox.hpp"
#include "MarketDepthRows.hpp"

#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using namespace dxfeed::market_depth_sample;

namespace {

OrderRow row(double price, double size) {
    return OrderRow{.price = price, .size = size};
}

} // namespace

TEST_CASE("numbers are fixed-point with the thousands separated") {
    CHECK(formatNumber(47184000.0, 0, 2) == "47,184,000");
    CHECK(formatNumber(1234.5, 0, 2) == "1,234.5");
    CHECK(formatNumber(1234.5, 2, 6) == "1,234.50");
    CHECK(formatNumber(-1234567.0, 0, 0) == "-1,234,567");
    CHECK(formatNumber(999.0, 0, 2) == "999");
    CHECK(formatNumber(1000.0, 0, 2) == "1,000");
    CHECK(formatNumber(0.125, 2, 6) == "0.125");
    CHECK(formatNumber(-0.001, 0, 0) == "0");
    CHECK(formatPrice(-1e-9) == "0.00");
    CHECK(formatPrice(-0.0) == "0.00");
}

TEST_CASE("prices keep two decimals and sizes drop the empty ones") {
    CHECK(formatPrice(189.0) == "189.00");
    CHECK(formatPrice(189.123456789) == "189.123457");
    CHECK(formatSize(100.0) == "100");
    CHECK(formatSize(1500.25) == "1,500.25");
    CHECK(formatSize(0.0013) == "0.0013");
}

TEST_CASE("a number that is not finite has no text") {
    CHECK(formatPrice(std::numeric_limits<double>::quiet_NaN()).empty());
    CHECK(formatSize(std::numeric_limits<double>::infinity()).empty());
}

TEST_CASE("the exchange is shown as its character") {
    CHECK(formatExchange('Q') == "Q");
    CHECK(formatExchange(0).empty());
    CHECK(formatExchange(-1).empty());
}

TEST_CASE("the book is published as the model reports it") {
    MarketDepthMailbox mailbox;
    mailbox.reset("AAPL", "AAPL");
    mailbox.publishBook(BookSides{{row(100.0, 10.0), row(99.0, 5.0)}, {row(101.0, 7.0)}});

    const auto view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->symbol == "AAPL");
    REQUIRE(view->book.buy.size() == 2);
    CHECK(view->book.buy[0].price == doctest::Approx(100.0));
    REQUIRE(view->book.sell.size() == 1);
    CHECK(view->book.sell[0].size == doctest::Approx(7.0));
}

TEST_CASE("a view is taken once per change") {
    MarketDepthMailbox mailbox;
    mailbox.reset("AAPL", "AAPL");

    CHECK(mailbox.takeIfDirty().has_value());
    CHECK_FALSE(mailbox.takeIfDirty().has_value());

    mailbox.publishBook(BookSides{{row(100.0, 10.0)}, {}});

    CHECK(mailbox.takeIfDirty().has_value());
}

TEST_CASE("a new symbol clears the book") {
    MarketDepthMailbox mailbox;
    mailbox.reset("AAPL", "AAPL");
    mailbox.publishBook(BookSides{{row(100.0, 10.0)}, {row(101.0, 7.0)}});
    (void)mailbox.takeIfDirty();

    mailbox.reset("MSFT", "MSFT");

    const auto view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->symbol == "MSFT");
    CHECK(view->book.buy.empty());
    CHECK(view->book.sell.empty());
}

TEST_CASE("an empty symbol clears the book and the description") {
    MarketDepthMailbox mailbox;
    mailbox.reset("AAPL", "AAPL");
    mailbox.publishProfile("AAPL", "Apple Inc.");
    mailbox.publishBook(BookSides{{row(100.0, 10.0)}, {}});
    (void)mailbox.takeIfDirty();

    mailbox.reset("", "");

    const auto view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->symbol.empty());
    CHECK(view->description.empty());
    CHECK(view->book.buy.empty());
}

TEST_CASE("the description is kept for a regional symbol with the same base symbol") {
    MarketDepthMailbox mailbox;
    mailbox.reset("AAPL", "AAPL");
    mailbox.publishProfile("AAPL", "Apple Inc.");
    (void)mailbox.takeIfDirty();

    mailbox.reset("AAPL&Q", "AAPL");

    const auto view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->symbol == "AAPL&Q");
    CHECK(view->description == "Apple Inc.");
}

TEST_CASE("the description is cleared when the base symbol changes") {
    MarketDepthMailbox mailbox;
    mailbox.reset("AAPL", "AAPL");
    mailbox.publishProfile("AAPL", "Apple Inc.");
    (void)mailbox.takeIfDirty();

    mailbox.reset("MSFT&Q", "MSFT");

    const auto view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->description.empty());
}

TEST_CASE("a profile of another symbol or without a description changes nothing") {
    MarketDepthMailbox mailbox;
    mailbox.reset("AAPL", "AAPL");
    mailbox.publishProfile("AAPL", "Apple Inc.");
    (void)mailbox.takeIfDirty();

    mailbox.publishProfile("MSFT", "Microsoft");
    mailbox.publishProfile("AAPL", std::nullopt);

    CHECK_FALSE(mailbox.takeIfDirty().has_value());

    mailbox.reset("AAPL", "AAPL");
    CHECK(mailbox.takeIfDirty()->description == "Apple Inc.");
}
