// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <common/UiMailbox.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dxfeed::price_level_book_sample {

/// One price level of the window: the price and the total size of the orders at it.
struct LevelRow {
    double price{};
    double size{};
};

/// A detached copy of all data required to render one UI frame.
struct BookView {
    std::string symbol{};         ///< The symbol of the book; empty when nothing is subscribed.
    std::string source{};         ///< The order source of the book.
    std::string status{};         ///< The state of the connection, or the reason why the book could not be built.
    bool failed{};                ///< Whether the book could not be built; the status then holds the reason.
    std::vector<LevelRow> bids{}; ///< The bid levels, the best price first.
    std::vector<LevelRow> asks{}; ///< The ask levels, the best price first.
};

/**
 * Formats a size in the fixed-point notation with the thousands separated: 47,184,000.
 *
 * A fractional size keeps two decimals: 1,234.50; ".00" is dropped.
 *
 * @param size The size.
 * @return The text of the size.
 */
inline std::string formatSize(double size) {
    std::array<char, 64> buffer{};
    const auto length = std::snprintf(buffer.data(), buffer.size(), "%.2f", size);

    if (length <= 0 || static_cast<std::size_t>(length) >= buffer.size()) {
        return std::to_string(size);
    }

    std::string text{buffer.data(), static_cast<std::size_t>(length)};

    // The decimals are compared as text: -Wfloat-equal forbids comparing the value with its integral part.
    if (text.ends_with(".00")) {
        text.resize(text.size() - 3);
    }

    const std::size_t digitsBegin = text.starts_with('-') ? 1U : 0U;
    const auto point = text.find('.');

    for (auto position = point == std::string::npos ? text.size() : point; position > digitsBegin + 3;
         position -= 3) {
        text.insert(position - 3, 1, ',');
    }

    return text;
}

/**
 * Formats a price with four decimals, as the console PriceLevelBookSample does.
 *
 * @param price The price.
 * @return The text of the price.
 */
inline std::string formatPrice(double price) {
    std::array<char, 64> buffer{};
    const auto length = std::snprintf(buffer.data(), buffer.size(), "%.4f", price);

    if (length <= 0 || static_cast<std::size_t>(length) >= buffer.size()) {
        return std::to_string(price);
    }

    return {buffer.data(), static_cast<std::size_t>(length)};
}

/**
 * Hands the levels of the price level book over from the feed threads to the UI thread.
 *
 * The book notifies its listener with the complete, sorted lists of the levels; the mailbox keeps the latest of them
 * and the render loop takes a detached view when anything has changed. A new subscription starts a new generation:
 * the notification of a closed book that arrives late carries the old one and is dropped.
 */
class BookMailbox final {
    struct Data {
        std::string symbol{};
        std::string source{};
        std::string connection{};
        std::string error{};
        std::vector<LevelRow> bids{};
        std::vector<LevelRow> asks{};
    };

    dxfeed::ui::UiMailbox<Data> mailbox_{Data{}};

    public:
    /**
     * Starts a new generation: clears the levels and the error, and names the new book.
     *
     * @param symbol The symbol of the book, or an empty string when unsubscribing.
     * @param source The name of the order source.
     * @return The token that the listener of the new book must pass to publishLevels().
     */
    std::uint64_t reset(std::string symbol, std::string source) {
        return mailbox_.reset([&](Data &data) {
            data.symbol = std::move(symbol);
            data.source = std::move(source);
            data.error.clear();
            data.bids.clear();
            data.asks.clear();
        });
    }

    /**
     * Replaces the levels with the ones of the notification of the book.
     *
     * @param generation The token of the book, returned by reset().
     * @param bids The bid levels, the best price first.
     * @param asks The ask levels, the best price first.
     * @return false when the notification belongs to a closed book and was dropped.
     */
    bool publishLevels(std::uint64_t generation, std::vector<LevelRow> bids, std::vector<LevelRow> asks) {
        return mailbox_.apply(generation, [&](Data &data) {
            data.bids = std::move(bids);
            data.asks = std::move(asks);
        });
    }

    /// Publishes the text of the state of the connection.
    void publishConnection(std::string connection) {
        mailbox_.modify([&](Data &data) {
            if (data.connection == connection) {
                return false;
            }

            data.connection = std::move(connection);

            return true;
        });
    }

    /// Publishes the reason why the book of the current generation could not be built.
    void publishError(std::string error) {
        mailbox_.modify([&](Data &data) {
            data.error = std::move(error);

            return true;
        });
    }

    /// Takes the latest detached view when the state has changed since the previous call.
    [[nodiscard]] std::optional<BookView> takeIfDirty() {
        return mailbox_.takeIfDirty([](const Data &data) {
            const auto failed = !data.error.empty();

            return BookView{data.symbol, data.source, failed ? data.error : data.connection, failed, data.bids,
                            data.asks};
        });
    }
};

} // namespace dxfeed::price_level_book_sample
