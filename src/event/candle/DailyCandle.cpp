// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../../include/dxfeed_graal_cpp_api/event/candle/DailyCandle.hpp"
#include "../../../include/dxfeed_graal_cpp_api/event/EventTypeEnum.hpp"
#include "../../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../../internal/resources/Strings.hpp"
#include "../../internal/utils/debug/Debug.hpp"
#include "../../internal/utils/GraalEventUtils.hpp"
#include "../../isolated/IsolatedCommon.hpp"

#include <dxfg_v4_api.h>
#include <fmt/format.h>
#include <memory>
#include <string>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

const EventTypeEnum &DailyCandle::TYPE = EventTypeEnum::DAILY_CANDLE;

std::shared_ptr<DailyCandle> DailyCandle::fromGraal(void *graalNative) {
    if (!graalNative) {
        throw InvalidArgumentException(
            fmt::format(ires::Strings::Events::UNABLE_TO_CREATE, "DailyCandle", "graalNative"));
    }

    if (static_cast<dxfg_v4_event_type_t *>(graalNative)->clazz != DXFG_EVENT_DAILY_CANDLE) {
        const auto eventType = static_cast<dxfg_v4_event_type_t *>(graalNative)->clazz;

        throw InvalidArgumentException(fmt::format(ires::Strings::Events::UNABLE_TO_CREATE2, "DailyCandle",
                                                   isolated::toString(eventType), std::to_string(eventType),
                                                   isolated::toString(DXFG_EVENT_DAILY_CANDLE)));
    }

    auto dailyCandle = std::make_shared<DailyCandle>();

    // dxfg_daily_candle_t holds nothing but dxfg_candle_t.
    dailyCandle->fillData(graalNative);

    return dailyCandle;
}

void *DailyCandle::toGraal() const {
    if constexpr (Debugger::isDebug) {
        // ReSharper disable once CppDFAUnreachableCode
        Debugger::debug(toString() + "::toGraal()");
    }

    return newGraalEvent<dxfg_v4_daily_candle_t>(
        DXFG_EVENT_DAILY_CANDLE,
        [this](void *graalNative) {
            fillGraalData(graalNative);

            // Candle::fillGraalData() sets the class of a candle.
            static_cast<dxfg_v4_event_type_t *>(graalNative)->clazz = DXFG_EVENT_DAILY_CANDLE;
        },
        freeGraalData);
}

void DailyCandle::freeGraal(void *graalNative) {
    if (!graalNative) {
        return;
    }

    if (static_cast<dxfg_v4_event_type_t *>(graalNative)->clazz != DXFG_EVENT_DAILY_CANDLE) {
        const auto eventType = static_cast<dxfg_v4_event_type_t *>(graalNative)->clazz;

        throw InvalidArgumentException(fmt::format(ires::Strings::Events::UNABLE_TO_FREE, "DailyCandle",
                                                   isolated::toString(eventType), std::to_string(eventType),
                                                   isolated::toString(DXFG_EVENT_DAILY_CANDLE)));
    }

    const auto graalDailyCandle = static_cast<dxfg_v4_daily_candle_t *>(graalNative);

    freeGraalData(graalNative);

    delete graalDailyCandle;
}

DailyCandle::DailyCandle() noexcept = default;

DailyCandle::DailyCandle(CandleSymbol eventSymbol) noexcept : Candle{std::move(eventSymbol)} {
}

DailyCandle &DailyCandle::withEventSymbol(const CandleSymbol &eventSymbol) noexcept {
    Candle::setEventSymbol(eventSymbol);

    return *this;
}

DailyCandle &DailyCandle::withEventTime(std::int64_t eventTime) noexcept {
    Candle::setEventTime(eventTime);

    return *this;
}

DailyCandle &DailyCandle::withEventFlags(std::int32_t eventFlags) noexcept {
    Candle::setEventFlags(eventFlags);

    return *this;
}

DailyCandle &DailyCandle::withEventFlags(const EventFlagsMask &eventFlags) noexcept {
    Candle::setEventFlags(eventFlags);

    return *this;
}

DailyCandle &DailyCandle::withIndex(std::int64_t index) noexcept {
    Candle::setIndex(index);

    return *this;
}

DailyCandle &DailyCandle::withTime(std::int64_t time) noexcept {
    Candle::setTime(time);

    return *this;
}

DailyCandle &DailyCandle::withSequence(std::int32_t sequence) {
    Candle::setSequence(sequence);

    return *this;
}

DailyCandle &DailyCandle::withCount(std::int64_t count) noexcept {
    Candle::setCount(count);

    return *this;
}

DailyCandle &DailyCandle::withOpen(double open) noexcept {
    Candle::setOpen(open);

    return *this;
}

DailyCandle &DailyCandle::withHigh(double high) noexcept {
    Candle::setHigh(high);

    return *this;
}

DailyCandle &DailyCandle::withLow(double low) noexcept {
    Candle::setLow(low);

    return *this;
}

DailyCandle &DailyCandle::withClose(double close) noexcept {
    Candle::setClose(close);

    return *this;
}

DailyCandle &DailyCandle::withVolume(double volume) noexcept {
    Candle::setVolume(volume);

    return *this;
}

DailyCandle &DailyCandle::withVWAP(double vwap) noexcept {
    Candle::setVWAP(vwap);

    return *this;
}

DailyCandle &DailyCandle::withBidVolume(double bidVolume) noexcept {
    Candle::setBidVolume(bidVolume);

    return *this;
}

DailyCandle &DailyCandle::withAskVolume(double askVolume) noexcept {
    Candle::setAskVolume(askVolume);

    return *this;
}

DailyCandle &DailyCandle::withImpVolatility(double impVolatility) noexcept {
    Candle::setImpVolatility(impVolatility);

    return *this;
}

DailyCandle &DailyCandle::withOpenInterest(double openInterest) noexcept {
    Candle::setOpenInterest(openInterest);

    return *this;
}

std::string DailyCandle::toString() const {
    // The text of a candle starts with its class name.
    return "Daily" + Candle::toString();
}

DXFCPP_END_NAMESPACE
