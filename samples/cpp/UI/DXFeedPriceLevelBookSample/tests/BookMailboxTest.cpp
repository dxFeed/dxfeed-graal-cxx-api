// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include "BookMailbox.hpp"

using dxfeed::price_level_book_sample::BookMailbox;
using dxfeed::price_level_book_sample::formatPrice;
using dxfeed::price_level_book_sample::formatSize;
using dxfeed::price_level_book_sample::LevelRow;

TEST_CASE("the first view is empty, the next one comes only after a change") {
    BookMailbox mailbox;

    const auto first = mailbox.takeIfDirty();
    REQUIRE(first.has_value());
    CHECK(first->symbol.empty());
    CHECK(first->bids.empty());
    CHECK_FALSE(mailbox.takeIfDirty().has_value());
}

TEST_CASE("the levels replace the previous ones and keep their order") {
    BookMailbox mailbox;
    const auto generation = mailbox.reset("AAPL", "NTV");

    CHECK(mailbox.publishLevels(generation, {{10.5, 3.0}, {10.0, 2.0}}, {{11.0, 1.0}}));
    CHECK(mailbox.publishLevels(generation, {{10.6, 4.0}}, {{11.0, 1.0}, {11.5, 7.0}}));

    const auto view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->symbol == "AAPL");
    CHECK(view->source == "NTV");
    REQUIRE(view->bids.size() == 1);
    CHECK(view->bids[0].price == doctest::Approx(10.6));
    REQUIRE(view->asks.size() == 2);
    CHECK(view->asks[1].size == doctest::Approx(7.0));
}

TEST_CASE("a notification of a closed book is dropped and a new subscription clears the levels") {
    BookMailbox mailbox;
    const auto oldGeneration = mailbox.reset("AAPL", "NTV");
    mailbox.publishLevels(oldGeneration, {{10.0, 1.0}}, {{11.0, 1.0}});

    const auto newGeneration = mailbox.reset("MSFT", "NTV");

    CHECK_FALSE(mailbox.publishLevels(oldGeneration, {{99.0, 9.0}}, {}));

    const auto view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->symbol == "MSFT");
    CHECK(view->bids.empty());
    CHECK(view->asks.empty());
    CHECK(mailbox.publishLevels(newGeneration, {{20.0, 2.0}}, {}));
}

TEST_CASE("the status is the connection until an error comes, a new subscription drops the error") {
    BookMailbox mailbox;
    mailbox.publishConnection("Connected");
    auto view = mailbox.takeIfDirty();
    CHECK(view->status == "Connected");
    CHECK_FALSE(view->failed);

    mailbox.reset("AAPL", "XYZ");
    mailbox.publishError("Unknown source");
    view = mailbox.takeIfDirty();
    CHECK(view->status == "Unknown source");
    CHECK(view->failed);

    mailbox.reset("AAPL", "NTV");
    view = mailbox.takeIfDirty();
    CHECK(view->status == "Connected");
    CHECK_FALSE(view->failed);
}

TEST_CASE("an unchanged connection does not make the view dirty") {
    BookMailbox mailbox;
    mailbox.publishConnection("Connected");
    static_cast<void>(mailbox.takeIfDirty());

    mailbox.publishConnection("Connected");
    CHECK_FALSE(mailbox.takeIfDirty().has_value());
}

TEST_CASE("sizes have the thousands separated, prices four decimals") {
    CHECK(formatSize(47184000.0) == "47,184,000");
    CHECK(formatSize(1234.5) == "1,234.50");
    CHECK(formatSize(0.0) == "0");
    CHECK(formatSize(-1234567.0) == "-1,234,567");
    CHECK(formatSize(999.0) == "999");
    CHECK(formatPrice(189.5) == "189.5000");
}
