// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include "Indicators.hpp"

#include <cmath>
#include <vector>

using dxfeed::candle_chart_tui::ema;
using dxfeed::candle_chart_tui::macd;
using dxfeed::candle_chart_tui::NOT_A_NUMBER;
using dxfeed::candle_chart_tui::rsi;

TEST_CASE("the average is seeded with the simple average of the first values") {
    const std::vector<double> closes{1, 2, 3, 4, 5};
    const auto average = ema(closes, 3);

    REQUIRE(average.size() == 5);
    CHECK(std::isnan(average[0]));
    CHECK(std::isnan(average[1]));
    CHECK(average[2] == doctest::Approx(2.0));
    CHECK(average[3] == doctest::Approx(3.0));
    CHECK(average[4] == doctest::Approx(4.0));
}

TEST_CASE("RSI uses the smoothing of Wilder") {
    // The changes are +1 +1 -1 +2. The first averages: gains 2/3, losses 1/3, RS = 2, RSI = 100 - 100 / 3.
    // Then gains (2/3 * 2 + 2) / 3 = 10/9, losses (1/3 * 2 + 0) / 3 = 2/9, RS = 5, RSI = 100 - 100 / 6.
    const std::vector<double> closes{10, 11, 12, 11, 13};
    const auto index = rsi(closes, 3);

    REQUIRE(index.size() == 5);
    CHECK(std::isnan(index[0]));
    CHECK(std::isnan(index[1]));
    CHECK(std::isnan(index[2]));
    CHECK(index[3] == doctest::Approx(200.0 / 3.0));
    CHECK(index[4] == doctest::Approx(500.0 / 6.0));
}

TEST_CASE("RSI is 100 for a price that only rises and 50 for a price that does not change") {
    const auto rising = rsi(std::vector<double>{1, 2, 3, 4, 5}, 2);
    const auto flat = rsi(std::vector<double>{7, 7, 7, 7}, 2);

    CHECK(rising[4] == doctest::Approx(100.0));
    CHECK(flat[3] == doctest::Approx(50.0));
}

TEST_CASE("a close that is not finite is skipped and shows as NaN") {
    const std::vector<double> closes{10, 11, NOT_A_NUMBER, 12, 11, 13};
    const auto index = rsi(closes, 3);

    REQUIRE(index.size() == 6);
    CHECK(std::isnan(index[2]));
    // The same series without the gap: 10 11 12 11 13.
    CHECK(index[4] == doctest::Approx(200.0 / 3.0));
    CHECK(index[5] == doctest::Approx(500.0 / 6.0));
}

TEST_CASE("MACD is the difference of two averages and the histogram is the line minus its signal") {
    // EMA(2) of 1 2 3 4 6: 1.5, 2.5, 3.5, 5.1667 (the smoothing 2/3). EMA(3): 2, 3, 4.5 (the smoothing 1/2).
    // The line: 0.5, 0.5, 2/3. The signal (period 2): 0.5 at the index 3, then 2/3 * 2/3 + 1/2 / 3 = 11/18.
    // The histogram at the index 4: 2/3 - 11/18 = 1/18.
    const std::vector<double> closes{1, 2, 3, 4, 6};
    const auto result = macd(closes, 2, 3, 2);

    REQUIRE(result.line.size() == 5);
    CHECK(std::isnan(result.line[1]));
    CHECK(result.line[2] == doctest::Approx(0.5));
    CHECK(result.line[4] == doctest::Approx(2.0 / 3.0));
    CHECK(std::isnan(result.signal[2]));
    CHECK(result.signal[3] == doctest::Approx(0.5));
    CHECK(result.signal[4] == doctest::Approx(11.0 / 18.0));
    CHECK(std::isnan(result.histogram[2]));
    CHECK(result.histogram[3] == doctest::Approx(0.0));
    CHECK(result.histogram[4] == doctest::Approx(1.0 / 18.0));
}
