// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "MarketDepthRows.hpp"

#include <common/UiMailbox.hpp>

#include <optional>
#include <string>
#include <utility>

namespace dxfeed::market_depth_sample {

/** A detached copy of all data required to render one UI frame. */
struct ViewState {
    std::string symbol{};       ///< Currently subscribed symbol of the book.
    std::string description{};  ///< Latest instrument description, or an empty string if unavailable.
    BookSides book{};           ///< Both sides of the book.
};

/**
 * Synchronizes the data of the feed with the UI thread.
 *
 * The book is published on the UI thread once per frame after the listener of OrderBookModel has marked it as changed
 * (see FeedController in main.cpp), the instrument description by the Profile subscription from a dxFeed thread. The
 * render loop takes a detached ViewState when anything has changed. The hand-over itself is the shared
 * dxfeed::ui::UiMailbox.
 */
class MarketDepthMailbox final {
    struct Data {
        std::string symbol{};
        std::string profileSymbol{};
        std::string description{};
        BookSides book{};
    };

    dxfeed::ui::UiMailbox<Data> mailbox_{Data{}};

    public:
    /**
     * Starts a new subscription: clears the book.
     *
     * The description is kept when the base Profile symbol does not change (AAPL and AAPL&Q share the profile of
     * AAPL): DXFeedSubscription::setSymbols does not redeliver an event when its symbol set stays the same.
     *
     * @param symbol The new symbol of the book, or an empty string when unsubscribing.
     * @param profileSymbol The symbol of the Profile subscription.
     */
    void reset(std::string symbol, std::string profileSymbol) {
        mailbox_.reset([&](Data &data) {
            data.symbol = std::move(symbol);

            if (data.profileSymbol != profileSymbol) {
                data.description.clear();
            }

            data.profileSymbol = std::move(profileSymbol);
            data.book = {};
        });
    }

    /**
     * Replaces both sides of the book with the current ones of the model.
     *
     * @param book The sides.
     */
    void publishBook(BookSides book) {
        mailbox_.modify([&](Data &data) {
            data.book = std::move(book);

            return true;
        });
    }

    /**
     * Publishes an instrument description received from the Profile subscription.
     *
     * @param symbol The symbol of the profile. Profiles of other symbols are ignored.
     * @param description The optional description; an event without one keeps the previous text, as the Swing sample.
     */
    void publishProfile(const std::string &symbol, const std::optional<std::string> &description) {
        mailbox_.modify([&](Data &data) {
            if (symbol != data.profileSymbol || !description) {
                return false;
            }

            data.description = *description;

            return true;
        });
    }

    /// Takes the latest detached view when the state has changed since the previous call, or std::nullopt.
    [[nodiscard]] std::optional<ViewState> takeIfDirty() {
        return mailbox_.takeIfDirty([](const Data &data) {
            return ViewState{data.symbol, data.description, data.book};
        });
    }
};

} // namespace dxfeed::market_depth_sample
