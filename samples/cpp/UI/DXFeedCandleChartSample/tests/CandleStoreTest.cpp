// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include "CandleStore.hpp"

#include <cstdint>
#include <vector>

using dxfeed::candle_chart_sample::CandleMailbox;
using dxfeed::candle_chart_sample::CandleRow;
using dxfeed::candle_chart_sample::CandleStore;

namespace {

CandleRow candle(std::int64_t time, double close, double volume = 1.0, bool remove = false) {
    return CandleRow{.time = time,
                     .index = time,
                     .open = close - 1.0,
                     .high = close + 1.0,
                     .low = close - 2.0,
                     .close = close,
                     .volume = volume,
                     .remove = remove};
}

} // namespace

TEST_CASE("a snapshot replaces the previous contents and is ordered from the oldest candle") {
    CandleStore store{100};
    store.apply({candle(10, 1.0)}, true);
    store.apply({candle(30, 3.0), candle(20, 2.0)}, true);

    const auto snapshot = store.snapshot();
    REQUIRE(snapshot.size() == 2);
    CHECK(snapshot[0].time == 20);
    CHECK(snapshot[1].time == 30);
}

TEST_CASE("an update of the last candle replaces it and adds a new one after it") {
    CandleStore store{100};
    store.apply({candle(10, 1.0, 5.0), candle(20, 2.0, 6.0)}, true);

    store.apply({candle(20, 2.5, 9.0)}, false);

    auto snapshot = store.snapshot();
    REQUIRE(snapshot.size() == 2);
    CHECK(snapshot[1].time == 20);
    CHECK(snapshot[1].close == 2.5);
    CHECK(snapshot[1].volume == 9.0);

    store.apply({candle(30, 3.0)}, false);

    snapshot = store.snapshot();
    REQUIRE(snapshot.size() == 3);
    CHECK(snapshot[2].time == 30);
}

TEST_CASE("the remove flag erases the candle with the same index") {
    CandleStore store{100};
    store.apply({candle(10, 1.0), candle(20, 2.0), candle(30, 3.0)}, true);

    store.apply({candle(20, 0.0, 0.0, true), candle(99, 0.0, 0.0, true)}, false);

    const auto snapshot = store.snapshot();
    REQUIRE(snapshot.size() == 2);
    CHECK(snapshot[0].time == 10);
    CHECK(snapshot[1].time == 30);
}

TEST_CASE("only the newest candles are retained") {
    CandleStore store{2};
    store.apply({candle(10, 1.0), candle(20, 2.0), candle(30, 3.0)}, true);

    const auto snapshot = store.snapshot();
    REQUIRE(snapshot.size() == 2);
    CHECK(snapshot[0].time == 20);
    CHECK(snapshot[1].time == 30);
}

TEST_CASE("a change of the symbol clears the store and drops the transactions of the previous model") {
    CandleMailbox mailbox{100};

    const auto first = mailbox.reset("AAPL{=d}");
    mailbox.publishCandles(first, {candle(10, 1.0), candle(20, 2.0)}, true);

    auto view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->symbol == "AAPL{=d}");
    CHECK(view->candles.size() == 2);
    CHECK_FALSE(mailbox.takeIfDirty().has_value());

    const auto second = mailbox.reset("AAPL{=15m}");
    mailbox.publishCandles(first, {candle(30, 3.0)}, false);

    view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->symbol == "AAPL{=15m}");
    CHECK(view->candles.empty());

    mailbox.publishCandles(second, {candle(40, 4.0)}, true);

    view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    REQUIRE(view->candles.size() == 1);
    CHECK(view->candles[0].time == 40);
}

TEST_CASE("an error stays until the next subscription and a repeated status does not mark the view as changed") {
    CandleMailbox mailbox{100};

    mailbox.reset("AAPL{=d}");
    mailbox.publishConnection("Connected");
    mailbox.publishError("bad symbol");
    REQUIRE(mailbox.takeIfDirty().has_value());

    mailbox.publishConnection("Connected");
    mailbox.publishError("bad symbol");
    CHECK_FALSE(mailbox.takeIfDirty().has_value());

    mailbox.reset("MSFT{=d}");

    const auto view = mailbox.takeIfDirty();
    REQUIRE(view.has_value());
    CHECK(view->error.empty());
    CHECK(view->connection == "Connected");
}
