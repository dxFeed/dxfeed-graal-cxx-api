// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <typeinfo>
#include <unordered_map>
#include <vector>

#include <dxfeed_graal_cpp_api/api.hpp>

#include <doctest.h>

#include "../support/TestSupport.hpp"

using namespace dxfcpp;

namespace {

constexpr std::int64_t EVENT_TIME = 1'701'703'226'537LL;
constexpr std::int64_t CANDLE_TIME = 1'701'648'000'000LL;

// A different value in every field.
std::shared_ptr<DailyCandle> makePopulated(const std::string &symbol) {
    auto candle = std::make_shared<DailyCandle>(CandleSymbol::valueOf(symbol));

    candle->withEventTime(EVENT_TIME)
        .withTime(CANDLE_TIME)
        .withSequence(5)
        .withCount(42)
        .withOpen(150.25)
        .withHigh(155.5)
        .withLow(149.75)
        .withClose(153.125)
        .withVolume(1000.5)
        .withVWAP(152.5)
        .withBidVolume(400.25)
        .withAskVolume(600.25)
        .withImpVolatility(0.25)
        .withOpenInterest(777.0);

    return candle;
}

template <typename Event> void checkPopulated(const Event &event, const std::string &symbol) {
    CHECK(event.getEventSymbol().toString() == symbol);
    CHECK(event.getEventTime() == EVENT_TIME);
    CHECK(event.getTime() == CANDLE_TIME);
    CHECK(event.getSequence() == 5);
    CHECK(event.getCount() == 42);
    CHECK(event.getOpen() == doctest::Approx(150.25));
    CHECK(event.getHigh() == doctest::Approx(155.5));
    CHECK(event.getLow() == doctest::Approx(149.75));
    CHECK(event.getClose() == doctest::Approx(153.125));
    CHECK(event.getVolume() == doctest::Approx(1000.5));
    CHECK(event.getVWAP() == doctest::Approx(152.5));
    CHECK(event.getBidVolume() == doctest::Approx(400.25));
    CHECK(event.getAskVolume() == doctest::Approx(600.25));
    CHECK(event.getImpVolatility() == doctest::Approx(0.25));
    CHECK(event.getOpenInterest() == doctest::Approx(777.0));
}

} // namespace

TEST_CASE("EventTypeEnum::DAILY_CANDLE resolves by name, by class name and by id") {
    CHECK(&EventTypeEnum::ALL_BY_NAME.at("DAILY_CANDLE").get() == &EventTypeEnum::DAILY_CANDLE);
    CHECK(&EventTypeEnum::ALL_BY_CLASS_NAME.at("DailyCandle").get() == &EventTypeEnum::DAILY_CANDLE);
    CHECK(&EventTypeEnum::ALL_BY_ID.at(EventTypeEnum::DAILY_CANDLE.getId()).get() == &EventTypeEnum::DAILY_CANDLE);
    CHECK(EventTypeEnum::DAILY_CANDLE.getName() == "DAILY_CANDLE");
    CHECK(EventTypeEnum::DAILY_CANDLE.getClassName() == "DailyCandle");
    CHECK(&DailyCandle::TYPE == &EventTypeEnum::DAILY_CANDLE);
    CHECK(DailyCandle::TYPE.getId() != Candle::TYPE.getId());

    // The flags are those of Candle.
    CHECK(DailyCandle::TYPE.isLasting() == Candle::TYPE.isLasting());
    CHECK(DailyCandle::TYPE.isIndexed() == Candle::TYPE.isIndexed());
    CHECK(DailyCandle::TYPE.isTimeSeries() == Candle::TYPE.isTimeSeries());
    CHECK(DailyCandle::TYPE.isOnlyIndexed() == Candle::TYPE.isOnlyIndexed());
    CHECK(DailyCandle::TYPE.isMarket() == Candle::TYPE.isMarket());
}

TEST_CASE("DailyCandle is a Candle with its own text") {
    const std::shared_ptr<EventType> daily = std::make_shared<DailyCandle>(CandleSymbol::valueOf("AAPL{=d}"));

    CHECK(daily->is<DailyCandle>());
    CHECK(daily->is<Candle>());
    CHECK(daily->is<LastingEvent>());
    CHECK(daily->is<TimeSeriesEvent>());
    CHECK_FALSE(std::make_shared<Candle>()->is<DailyCandle>());
    CHECK(daily->toString().rfind("DailyCandle{AAPL{=d}", 0) == 0);
}

TEST_CASE("DailyCandle is converted to the Graal structure and back with every field") {
    const auto published = makePopulated("AAPL{=d}");

    auto *graal = published->toGraal();

    REQUIRE(graal != nullptr);

    const auto restored = DailyCandle::fromGraal(graal);

    DailyCandle::freeGraal(graal);

    checkPopulated(*restored, "AAPL{=d}");
    CHECK(restored->toString() == published->toString());
    CHECK_THROWS_AS(DailyCandle::fromGraal(nullptr), InvalidArgumentException);

    // The structure of a candle is not a daily candle, and the other way round.
    Candle candle(CandleSymbol::valueOf("AAPL{=d}"));
    auto *graalCandle = candle.toGraal();

    CHECK_THROWS_AS(DailyCandle::fromGraal(graalCandle), InvalidArgumentException);
    CHECK_THROWS_AS(DailyCandle::freeGraal(graalCandle), InvalidArgumentException);

    Candle::freeGraal(graalCandle);

    auto *graalDaily = published->toGraal();

    CHECK_THROWS_AS(Candle::fromGraal(graalDaily), InvalidArgumentException);
    CHECK_THROWS_AS(Candle::freeGraal(graalDaily), InvalidArgumentException);

    DailyCandle::freeGraal(graalDaily);
}

TEST_CASE("assign() copies every field of DailyCandle") {
    const auto source = makePopulated("AAPL{=d}");
    const auto target = std::make_shared<DailyCandle>();

    target->assign(source);

    checkPopulated(*target, "AAPL{=d}");
}

namespace {

struct DailyCandleHubFixture : test::LocalHubFixture {
    DailyCandleHubFixture()
        : LocalHubFixture(
              std::unordered_map<std::string, std::string>{{DXEndpoint::DXENDPOINT_EVENT_TIME_PROPERTY, "true"}}) {
    }
};

} // namespace

TEST_CASE_FIXTURE(DailyCandleHubFixture, "DailyCandle is published and received with every field") {
    std::vector<std::shared_ptr<EventType>> received{};
    const auto subscription = feed->createSubscription(DailyCandle::TYPE);

    subscription->addEventListener([&received](const std::vector<std::shared_ptr<EventType>> &events) {
        received.insert(received.end(), events.begin(), events.end());
    });
    subscription->addSymbols(CandleSymbol::valueOf("AAPL{=d}"));

    publishAndProcess(makePopulated("AAPL{=d}"));

    REQUIRE(received.size() == 1);

    // The event comes back as a DailyCandle, not as a Candle.
    const auto daily = received[0]->sharedAs<DailyCandle>();

    REQUIRE(daily != nullptr);
    const auto &receivedEvent = *received[0];

    CHECK(typeid(receivedEvent) == typeid(DailyCandle));
    checkPopulated(*daily, "AAPL{=d}");
}

TEST_CASE_FIXTURE(DailyCandleHubFixture, "DXFeed::getLastEvent returns the last DailyCandle") {
    const auto subscription = feed->createSubscription(DailyCandle::TYPE);

    subscription->addSymbols(CandleSymbol::valueOf("AAPL{=d}"));
    publishAndProcess(makePopulated("AAPL{=d}"));

    const auto last = std::make_shared<DailyCandle>(CandleSymbol::valueOf("AAPL{=d}"));

    CHECK(feed->getLastEvent(last) == last);
    checkPopulated(*last, "AAPL{=d}");

    const auto other = std::make_shared<DailyCandle>(CandleSymbol::valueOf("IBM{=d}"));

    CHECK(feed->getLastEvent(other) == other);
    CHECK(std::isnan(other->getClose()));
}
