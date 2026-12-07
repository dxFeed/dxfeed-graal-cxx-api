// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "CandleStore.hpp"

#include <dxfeed_graal_cpp_api/api.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <memory>

// The feed side that the window and the terminal candle samples share: the periods that the user can choose and the
// conversion of a Candle event into the row of the store. It depends on dxFeed but not on a GUI.
namespace dxfeed::candle_chart_sample {

/// A period of the candles and the depth of history that is requested for it.
struct PeriodChoice {
    const char *label;
    dxfcpp::CandlePeriod period;
    std::chrono::hours history;
};

// 1D and 15m are the periods of the Java DXFeedCandleChart sample; the others are the usual ones in between.
inline const std::array<PeriodChoice, 6> PERIODS{{
    {"1m", dxfcpp::CandlePeriod::valueOf(1, dxfcpp::CandleType::MINUTE), std::chrono::hours{2 * 24}},
    {"5m", dxfcpp::CandlePeriod::valueOf(5, dxfcpp::CandleType::MINUTE), std::chrono::hours{5 * 24}},
    {"15m", dxfcpp::CandlePeriod::valueOf(15, dxfcpp::CandleType::MINUTE), std::chrono::hours{15 * 24}},
    {"1h", dxfcpp::CandlePeriod::valueOf(1, dxfcpp::CandleType::HOUR), std::chrono::hours{60 * 24}},
    {"1D", dxfcpp::CandlePeriod::DAY, std::chrono::hours{2 * 365 * 24}},
    {"1W", dxfcpp::CandlePeriod::valueOf(1, dxfcpp::CandleType::WEEK), std::chrono::hours{5 * 365 * 24}},
}};

/// The index in PERIODS of the period that is chosen by default (1D).
inline constexpr std::size_t DEFAULT_PERIOD = 4;

/// Copies the fields of a Candle event that the store needs.
inline CandleRow toRow(const std::shared_ptr<dxfcpp::Candle> &event) {
    return CandleRow{
        .time = event->getTime(),
        .index = event->getIndex(),
        .open = event->getOpen(),
        .high = event->getHigh(),
        .low = event->getLow(),
        .close = event->getClose(),
        .volume = event->getVolume(),
        .remove = dxfcpp::EventFlag::isRemove(event),
    };
}

} // namespace dxfeed::candle_chart_sample
