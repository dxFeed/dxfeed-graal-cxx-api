// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "TimeAndSalesStore.hpp"

#include <common/UiMailbox.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dxfeed::time_and_sales_sample {

/** A detached copy of all data required to render one UI frame. */
struct ViewState {
    std::string symbol{};                 ///< Currently subscribed TimeAndSale symbol.
    std::string description{};            ///< Latest instrument description, or an empty string if unavailable.
    std::vector<TimeAndSaleRow> rows{};    ///< Accumulated trades in presentation order.
};

/**
 * Synchronizes dxFeed callback data with the UI thread.
 *
 * Feed callbacks publish transactions and profile updates from dxFeed-managed threads. The render loop periodically
 * takes a detached ViewState when anything has changed. Updates are coalesced into the latest state rather than queued,
 * which keeps feed callbacks independent of the GLFW event loop and avoids requiring a custom dxFeed executor.
 * The hand-over itself is the shared dxfeed::ui::UiMailbox.
 */
class UiMailbox final {
    struct Data {
        TimeAndSalesStore store;
        std::string symbol{};
        std::string profileSymbol{};
        std::string description{};
    };

    dxfeed::ui::UiMailbox<Data> mailbox_;

    public:
    /**
     * Creates an empty mailbox.
     *
     * @param sizeLimit Maximum number of TimeAndSale rows retained in the view.
     */
    explicit UiMailbox(std::size_t sizeLimit) : mailbox_(Data{TimeAndSalesStore{sizeLimit}}) {
    }

    /**
     * Starts a new subscription generation and clears trades belonging to the previous symbol.
     *
     * The description is retained when the base Profile symbol does not change. For example, switching from AAPL to
     * AAPL&Q keeps the already received AAPL profile because DXFeedSubscription::setSymbols does not redeliver an
     * event when its symbol set remains unchanged.
     *
     * @param symbol New normalized TimeAndSale symbol, or an empty string when unsubscribing.
     * @param profileSymbol Base symbol used by the Profile subscription.
     * @return Generation token that the corresponding TimeSeriesTxModel listener must use when publishing transactions.
     */
    std::uint64_t reset(std::string symbol, std::string profileSymbol) {
        return mailbox_.reset([&](Data &data) {
            data.symbol = std::move(symbol);

            if (data.profileSymbol != profileSymbol) {
                data.description.clear();
            }

            data.profileSymbol = std::move(profileSymbol);
            data.store.clear();
        });
    }

    /**
     * Applies a TimeAndSale transaction received from TimeSeriesTxModel.
     *
     * Transactions from an already closed model may arrive after a symbol change. Such transactions are ignored when
     * their generation token no longer matches the active subscription.
     *
     * @param generation Subscription generation captured when the listener was created.
     * @param events Rows belonging to the transaction.
     * @param isSnapshot Whether the transaction replaces the previously accumulated snapshot.
     */
    void publishTrades(std::uint64_t generation, const std::vector<TimeAndSaleRow> &events, bool isSnapshot) {
        mailbox_.apply(generation, [&](Data &data) {
            data.store.apply(events, isSnapshot);
        });
    }

    /**
     * Publishes an instrument description received from the Profile subscription.
     *
     * @param symbol Symbol to which the profile belongs. Profiles for inactive symbols are ignored.
     * @param description Optional instrument description.
     */
    void publishProfile(const std::string &symbol, const std::optional<std::string> &description) {
        mailbox_.modify([&](Data &data) {
            if (symbol != data.profileSymbol) {
                return false;
            }

            data.description = description.value_or("");

            return true;
        });
    }

    /**
     * Takes the latest detached view when state has changed since the previous call.
     *
     * Taking a view clears the dirty flag. A later callback sets it again, causing another view to be produced.
     *
     * @return The latest view, or std::nullopt when the UI already has the current state.
     */
    [[nodiscard]] std::optional<ViewState> takeIfDirty() {
        return mailbox_.takeIfDirty([](const Data &data) {
            return ViewState{data.symbol, data.description, data.store.snapshot()};
        });
    }
};

} // namespace dxfeed::time_and_sales_sample
