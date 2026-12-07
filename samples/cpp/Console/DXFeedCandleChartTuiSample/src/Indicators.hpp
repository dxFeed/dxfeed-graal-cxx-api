// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

/**
 * The indicators of DXFeedCandleChartTuiSample: pure functions over a series of closes. Each result has the length of
 * the series; the warm-up part (and a position whose close is not finite) is NaN. A close that is not finite (a candle
 * without trades) is skipped: the next value continues from the previous finite one.
 */
namespace dxfeed::candle_chart_tui {

constexpr double NOT_A_NUMBER = std::numeric_limits<double>::quiet_NaN();

/**
 * The exponential moving average with the smoothing 2 / (period + 1), seeded with the simple average of the first
 * `period` finite values.
 *
 * @param values The series.
 * @param period The period, at least 1.
 * @return The average; NaN until `period` finite values have been seen.
 */
inline std::vector<double> ema(std::span<const double> values, std::size_t period) {
    std::vector<double> result(values.size(), NOT_A_NUMBER);

    if (period == 0) {
        return result;
    }

    const double alpha = 2.0 / (static_cast<double>(period) + 1.0);
    std::size_t seen = 0;
    double sum = 0.0;
    double average = 0.0;

    for (std::size_t i = 0; i < values.size(); ++i) {
        if (!std::isfinite(values[i])) {
            continue;
        }

        ++seen;

        if (seen < period) {
            sum += values[i];
        } else if (seen == period) {
            average = (sum + values[i]) / static_cast<double>(period);
            result[i] = average;
        } else {
            average += alpha * (values[i] - average);
            result[i] = average;
        }
    }

    return result;
}

/**
 * The relative strength index with the smoothing of Wilder: the first averages of the gains and the losses are simple
 * averages of the first `period` changes, then each is (previous * (period - 1) + current) / period.
 *
 * @param closes The closes.
 * @param period The period, at least 1.
 * @return The index in the range 0..100: 100 when the price only rises, 50 when it does not change; NaN until
 * `period` changes have been seen (that is, the first `period` finite closes after the first one).
 */
inline std::vector<double> rsi(std::span<const double> closes, std::size_t period = 14) {
    std::vector<double> result(closes.size(), NOT_A_NUMBER);

    if (period == 0) {
        return result;
    }

    const auto n = static_cast<double>(period);
    std::size_t changes = 0;
    double previous = NOT_A_NUMBER;
    double gains = 0.0;
    double losses = 0.0;

    for (std::size_t i = 0; i < closes.size(); ++i) {
        if (!std::isfinite(closes[i])) {
            continue;
        }

        if (std::isfinite(previous)) {
            const double change = closes[i] - previous;
            const double gain = change > 0.0 ? change : 0.0;
            const double loss = change < 0.0 ? -change : 0.0;

            ++changes;

            if (changes <= period) {
                gains += gain;
                losses += loss;

                if (changes == period) {
                    gains /= n;
                    losses /= n;
                }
            } else {
                gains = (gains * (n - 1.0) + gain) / n;
                losses = (losses * (n - 1.0) + loss) / n;
            }

            if (changes >= period) {
                // -Wfloat-equal forbids comparing with zero: a sum that is not positive is zero here.
                if (!(losses > 0.0)) {
                    result[i] = gains > 0.0 ? 100.0 : 50.0;
                } else {
                    result[i] = 100.0 - 100.0 / (1.0 + gains / losses);
                }
            }
        }

        previous = closes[i];
    }

    return result;
}

/// The result of macd(): the three series have the length of the closes.
struct Macd {
    std::vector<double> line{};      ///< The fast average minus the slow one.
    std::vector<double> signal{};    ///< The average of the line.
    std::vector<double> histogram{}; ///< The line minus the signal.
};

/**
 * The moving average convergence divergence.
 *
 * @param closes The closes.
 * @param fast The period of the fast average (12 usually).
 * @param slow The period of the slow average (26 usually).
 * @param signalPeriod The period of the signal average (9 usually).
 * @return The line (NaN until the slow average exists), the signal and the histogram (NaN until the signal exists).
 */
inline Macd macd(std::span<const double> closes, std::size_t fast = 12, std::size_t slow = 26,
                 std::size_t signalPeriod = 9) {
    const auto fastAverage = ema(closes, fast);
    const auto slowAverage = ema(closes, slow);
    Macd result;
    result.line.assign(closes.size(), NOT_A_NUMBER);

    for (std::size_t i = 0; i < closes.size(); ++i) {
        if (std::isfinite(fastAverage[i]) && std::isfinite(slowAverage[i])) {
            result.line[i] = fastAverage[i] - slowAverage[i];
        }
    }

    result.signal = ema(result.line, signalPeriod);
    result.histogram.assign(closes.size(), NOT_A_NUMBER);

    for (std::size_t i = 0; i < closes.size(); ++i) {
        if (std::isfinite(result.line[i]) && std::isfinite(result.signal[i])) {
            result.histogram[i] = result.line[i] - result.signal[i];
        }
    }

    return result;
}

} // namespace dxfeed::candle_chart_tui
