// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

#include <dxfeed_graal_c_api/api.h>
#include <dxfeed_graal_cpp_api/api.hpp>
#include <dxfg_v4_api.h>

#include <doctest.h>

#if defined(DXFCXX_TEST_C_API_INTERNALS)
#    include "../../src/c_api/events.hpp"
#endif

using namespace dxfcpp;

namespace {

struct RawQuote {
    std::int64_t bidTime;
    std::int64_t askTime;
    std::int32_t timeMillisSequence;
    std::int32_t timeNanoPart;
};

// The C++ quote with exactly these stored members: the setters of Quote would recompute time_millis_sequence.
std::shared_ptr<Quote> cxxQuote(const RawQuote &raw) {
    dxfg_v4_quote_t graalQuote{};

    graalQuote.market_event.event_type.clazz = DXFG_EVENT_QUOTE;
    graalQuote.time_millis_sequence = raw.timeMillisSequence;
    graalQuote.time_nano_part = raw.timeNanoPart;
    graalQuote.bid_time = raw.bidTime;
    graalQuote.ask_time = raw.askTime;

    return Quote::fromGraal(&graalQuote);
}

} // namespace

TEST_CASE("The Quote helpers of the C header derive the values of the C++ Quote") {
    // The times stay where the C++ arithmetic does not overflow: the nanoseconds of the time plus up to 1023
    // milliseconds of time_millis_sequence and the nanosecond part.
    constexpr std::int64_t maxMillis = std::numeric_limits<std::int64_t>::max() / 1'000'000 - 5'000;
    constexpr std::int64_t minMillis = std::numeric_limits<std::int64_t>::min() / 1'000'000 + 5'000;

    const std::vector<RawQuote> raws{
        {0, 0, 0, 0},
        {1'700'000'000'123, 1'700'000'005'999, static_cast<std::int32_t>((999U << 22U) | 12'345U), 678},
        {1'700'000'000'123, 0, static_cast<std::int32_t>(0xFFFF'FFFFU), 999'999},
        {-1, -1'500, static_cast<std::int32_t>(999U << 22U), -1},
        {maxMillis, minMillis, std::numeric_limits<std::int32_t>::max(), std::numeric_limits<std::int32_t>::max()},
        {minMillis, minMillis, std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::min()},
        // The milliseconds of time_millis_sequence need not match the times: they are taken as they are.
        {5'000, 3'000, static_cast<std::int32_t>((7U << 22U) | 1U), 0},
    };

    for (const auto &raw : raws) {
        CAPTURE(raw.bidTime);
        CAPTURE(raw.askTime);
        CAPTURE(raw.timeMillisSequence);
        CAPTURE(raw.timeNanoPart);

        dxfc_quote_t quote;

        dxfc_quote_init(&quote);
        quote.bid_time = raw.bidTime;
        quote.ask_time = raw.askTime;
        quote.time_millis_sequence = raw.timeMillisSequence;
        quote.time_nano_part = raw.timeNanoPart;

        const auto expected = cxxQuote(raw);

        CHECK(dxfc_quote_get_sequence(&quote) == expected->getSequence());
        CHECK(dxfc_quote_get_time(&quote) == expected->getTime());
        CHECK(dxfc_quote_get_time_nanos(&quote) == expected->getTimeNanos());
    }
}

TEST_CASE("dxfc_quote_init() sets the defaults of the C++ Quote") {
    dxfc_quote_t quote;
    const Quote expected{};

    dxfc_quote_init(&quote);

    CHECK(quote.event.struct_size == sizeof(dxfc_quote_t));
    CHECK(quote.event.event_type == DXFC_ET_QUOTE);
    CHECK(quote.event.event_symbol == nullptr);
    CHECK(quote.event.event_time == expected.getEventTime());
    CHECK(dxfc_quote_get_sequence(&quote) == expected.getSequence());
    CHECK(dxfc_quote_get_time(&quote) == expected.getTime());
    CHECK(quote.time_nano_part == expected.getTimeNanoPart());
    CHECK(quote.bid_time == expected.getBidTime());
    CHECK(quote.ask_time == expected.getAskTime());
    CHECK(static_cast<std::int16_t>(quote.bid_exchange_code) == expected.getBidExchangeCode());
    CHECK(static_cast<std::int16_t>(quote.ask_exchange_code) == expected.getAskExchangeCode());
    CHECK(std::isnan(quote.bid_price));
    CHECK(std::isnan(quote.bid_size));
    CHECK(std::isnan(quote.ask_price));
    CHECK(std::isnan(quote.ask_size));
    CHECK(std::isnan(expected.getBidPrice()));
    CHECK(std::isnan(expected.getAskSize()));
}

#if defined(DXFCXX_TEST_C_API_INTERNALS)

TEST_CASE("The C API converts every member of dxfc_quote_t to the C++ Quote") {
    dxfc_quote_t quote;

    dxfc_quote_init(&quote);
    quote.event.event_symbol = "AAPL";
    quote.event.event_time = 1'700'000'000'001;
    quote.time_millis_sequence = static_cast<std::int32_t>((123U << 22U) | 4'567U);
    quote.time_nano_part = 89;
    quote.bid_time = 1'700'000'000'000;
    quote.bid_exchange_code = 0x8000U;
    quote.bid_price = 10.5;
    quote.bid_size = 100.0;
    quote.ask_time = 1'700'000'001'000;
    quote.ask_exchange_code = 0xFFFFU;
    quote.ask_price = 10.75;
    quote.ask_size = 200.0;

    const auto cxx = c_api::toCxxEvent(&quote.event)->sharedAs<Quote>();

    REQUIRE(cxx != nullptr);
    CHECK(cxx->getEventSymbol() == "AAPL");
    CHECK(cxx->getEventTime() == quote.event.event_time);
    CHECK(cxx->getSequence() == dxfc_quote_get_sequence(&quote));
    CHECK(cxx->getTime() == dxfc_quote_get_time(&quote));
    CHECK(cxx->getTimeNanoPart() == quote.time_nano_part);
    CHECK(cxx->getBidTime() == quote.bid_time);
    CHECK(static_cast<std::uint16_t>(cxx->getBidExchangeCode()) == quote.bid_exchange_code);
    CHECK(cxx->getBidPrice() == doctest::Approx(quote.bid_price));
    CHECK(cxx->getBidSize() == doctest::Approx(quote.bid_size));
    CHECK(cxx->getAskTime() == quote.ask_time);
    CHECK(static_cast<std::uint16_t>(cxx->getAskExchangeCode()) == quote.ask_exchange_code);
    CHECK(cxx->getAskPrice() == doctest::Approx(quote.ask_price));
    CHECK(cxx->getAskSize() == doctest::Approx(quote.ask_size));
}

TEST_CASE("The C API converts the C++ Quote back to every member of dxfc_quote_t") {
    dxfc_quote_t quote;

    dxfc_quote_init(&quote);
    quote.event.event_symbol = "AAPL";
    quote.event.event_time = 1'700'000'000'001;
    // The milliseconds of time_millis_sequence differ from the times: they are taken as they are, not recomputed.
    quote.time_millis_sequence = static_cast<std::int32_t>((123U << 22U) | 4'567U);
    quote.time_nano_part = 89;
    quote.bid_time = 1'700'000'000'000;
    quote.bid_exchange_code = 0x8000U;
    quote.bid_price = 10.5;
    quote.bid_size = 100.0;
    quote.ask_time = 1'700'000'001'000;
    quote.ask_exchange_code = 0xFFFFU;
    quote.ask_price = 10.75;
    quote.ask_size = 200.0;

    const auto cxx = c_api::toCxxEvent(&quote.event)->sharedAs<Quote>();

    REQUIRE(cxx != nullptr);

    dxfc_quote_t result;

    std::memset(&result, 0xAB, sizeof(result));
    c_api::quoteToCApi(*cxx, result);

    CHECK(result.event.struct_size == sizeof(dxfc_quote_t));
    CHECK(result.event.event_type == DXFC_ET_QUOTE);
    // The symbol points into the C++ quote.
    CHECK(result.event.event_symbol == cxx->getEventSymbol().c_str());
    CHECK(result.event.event_time == quote.event.event_time);
    CHECK(result.time_millis_sequence == quote.time_millis_sequence);
    CHECK(result.time_nano_part == quote.time_nano_part);
    CHECK(result.bid_time == quote.bid_time);
    CHECK(result.bid_exchange_code == quote.bid_exchange_code);
    CHECK(result.bid_price == quote.bid_price);
    CHECK(result.bid_size == quote.bid_size);
    CHECK(result.ask_time == quote.ask_time);
    CHECK(result.ask_exchange_code == quote.ask_exchange_code);
    CHECK(result.ask_price == quote.ask_price);
    CHECK(result.ask_size == quote.ask_size);

    // The defaults of the C++ Quote give the defaults of dxfc_quote_init(), the NaN prices included.
    const Quote empty{};
    dxfc_quote_t defaults;

    c_api::quoteToCApi(empty, defaults);
    CHECK(defaults.event.event_symbol == empty.getEventSymbol().c_str());
    CHECK(defaults.time_millis_sequence == 0);
    CHECK(defaults.bid_exchange_code == 0);
    CHECK(std::isnan(defaults.bid_price));
    CHECK(std::isnan(defaults.ask_size));
}

#endif
