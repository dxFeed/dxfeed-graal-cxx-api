// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <common/UiMailbox.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

// This header depends neither on a GUI nor on dxFeed: the window of the sample and any other front end (for example, a
// terminal one) draw the same ViewState.
namespace dxfeed::candle_chart_sample {

/**
 * A presentation-oriented copy of the fields used from a Candle event.
 *
 * The sample copies events into this value type before passing them from a dxFeed callback to the UI thread. This
 * keeps the accumulator independent of the feed objects and makes it straightforward to test without a connection.
 */
struct CandleRow {
    std::int64_t time{};   ///< Start time of the candle in milliseconds since the Unix epoch.
    std::int64_t index{};  ///< Unique index of the candle used to replace or remove it.
    double open{};         ///< The first price of the candle.
    double high{};         ///< The maximal price of the candle.
    double low{};          ///< The minimal price of the candle.
    double close{};        ///< The last price of the candle.
    double volume{};       ///< Total volume of the candle.
    bool remove{};         ///< Whether this row removes the candle with the same index.
};

/**
 * Accumulates TimeSeriesTxModel transactions into a bounded, presentation-ready list of candles.
 *
 * Rows are keyed by the candle index, so a later event replaces the earlier version (the last candle is updated as the
 * trades come) and REMOVE events erase the candle. A snapshot transaction clears the previously accumulated state before
 * its events are applied. Only the newest candles are retained when the size limit is exceeded.
 *
 * This class is not thread-safe. The sample serializes access to it in CandleMailbox.
 */
class CandleStore final {
    std::size_t sizeLimit_;
    std::map<std::int64_t, CandleRow, std::greater<>> rowsByIndex_{};

    void trim() {
        while (rowsByIndex_.size() > sizeLimit_) {
            rowsByIndex_.erase(std::prev(rowsByIndex_.end()));
        }
    }

    public:
    /**
     * Creates an empty store.
     *
     * @param sizeLimit Maximum number of candles retained after each transaction. A zero limit discards every row.
     */
    explicit CandleStore(std::size_t sizeLimit) : sizeLimit_(sizeLimit) {
    }

    /// Removes all accumulated candles.
    void clear() noexcept {
        rowsByIndex_.clear();
    }

    /**
     * Applies one complete transaction delivered by TimeSeriesTxModel.
     *
     * @param events Rows belonging to the transaction. Rows marked as REMOVE erase their matching indexes.
     * @param isSnapshot Whether the transaction represents a complete snapshot and must replace existing state.
     */
    void apply(const std::vector<CandleRow> &events, bool isSnapshot) {
        if (isSnapshot) {
            rowsByIndex_.clear();
        }

        for (const auto &event : events) {
            if (event.remove) {
                rowsByIndex_.erase(event.index);
            } else {
                rowsByIndex_.insert_or_assign(event.index, event);
            }
        }

        trim();
    }

    /// Returns the number of currently accumulated candles.
    [[nodiscard]] std::size_t size() const noexcept {
        return rowsByIndex_.size();
    }

    /**
     * Creates a detached copy ordered from the oldest candle to the newest, as a chart draws it.
     *
     * @return A copy of all retained candles in time order.
     */
    [[nodiscard]] std::vector<CandleRow> snapshot() const {
        std::vector<CandleRow> result;
        result.reserve(rowsByIndex_.size());

        for (const auto &[index, row] : std::views::reverse(rowsByIndex_)) {
            result.push_back(row);
        }

        std::ranges::stable_sort(result, {}, [](const auto &row) {
            return std::pair{row.time, row.index};
        });

        return result;
    }
};

/** A detached copy of all data required to draw one frame. */
struct ViewState {
    std::string symbol{};      ///< The candle symbol of the subscription (for example AAPL{=15m}), or empty.
    std::string connection{};  ///< The state of the connection to the endpoint, or empty when unknown.
    std::string error{};       ///< The error of the last subscription attempt, or empty.
    std::vector<CandleRow> candles{};  ///< Accumulated candles from the oldest to the newest.
};

/**
 * Synchronizes dxFeed callback data with the UI thread (dxfeed::ui::UiMailbox over the candles of one symbol).
 *
 * A change of the symbol, including a change of the period (it is a part of the candle symbol), starts a new generation:
 * the store is cleared, and the transactions of the previous model that arrive late are dropped.
 */
class CandleMailbox final {
    struct Data {
        CandleStore store;
        std::string symbol{};
        std::string connection{};
        std::string error{};
    };

    dxfeed::ui::UiMailbox<Data> mailbox_;

    public:
    /**
     * Creates an empty mailbox.
     *
     * @param sizeLimit Maximum number of candles retained in the view.
     */
    explicit CandleMailbox(std::size_t sizeLimit) : mailbox_(Data{CandleStore{sizeLimit}}) {
    }

    /**
     * Starts a new generation: the candles of the previous symbol and the previous error are dropped.
     *
     * @param symbol The new candle symbol, or an empty string when unsubscribing.
     * @return The generation token that the listener of the new model must use when publishing transactions.
     */
    std::uint64_t reset(std::string symbol) {
        return mailbox_.reset([&](auto &data) {
            data.symbol = std::move(symbol);
            data.error.clear();
            data.store.clear();
        });
    }

    /**
     * Applies a transaction received from TimeSeriesTxModel; it is ignored when the generation is stale.
     *
     * @param generation The generation of the model that received the transaction.
     * @param events Rows belonging to the transaction.
     * @param isSnapshot Whether the transaction replaces the previously accumulated snapshot.
     */
    void publishCandles(std::uint64_t generation, const std::vector<CandleRow> &events, bool isSnapshot) {
        mailbox_.apply(generation, [&](auto &data) {
            data.store.apply(events, isSnapshot);
        });
    }

    /// Publishes the state of the connection (for the status line).
    void publishConnection(std::string connection) {
        mailbox_.modify([&](auto &data) {
            if (data.connection == connection) {
                return false;
            }

            data.connection = std::move(connection);

            return true;
        });
    }

    /// Publishes the error of the subscription attempt; an empty text clears it.
    void publishError(std::string error) {
        mailbox_.modify([&](auto &data) {
            if (data.error == error) {
                return false;
            }

            data.error = std::move(error);

            return true;
        });
    }

    /// Takes the latest detached view when the state has changed since the previous call.
    [[nodiscard]] std::optional<ViewState> takeIfDirty() {
        return mailbox_.takeIfDirty([](const auto &data) {
            return ViewState{data.symbol, data.connection, data.error, data.store.snapshot()};
        });
    }
};

} // namespace dxfeed::candle_chart_sample
