// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace dxfeed::market_depth_sample {

/**
 * A presentation-oriented copy of the fields used from an Order event of the book.
 *
 * The sample copies the orders into this value type on the thread that reads OrderBookModel, so the window and the
 * tests do not depend on the feed objects.
 */
struct OrderRow {
    std::int64_t time{};          ///< Event time in milliseconds since the Unix epoch.
    std::int16_t exchangeCode{};  ///< Exchange code represented as an ASCII character when positive.
    std::string marketMaker{};    ///< Market maker or other aggregate key; empty when the order has none.
    double price{};               ///< Order price.
    double size{};                ///< Order size, with the lot size of the model applied.
    std::string scope{};          ///< Scope of the order: Composite, Regional, Aggregate or Order.
    std::string source{};         ///< Name of the source of the order.
};

/// Both sides of the book as the model returns them: the top of a side (the best price) comes first.
struct BookSides {
    std::vector<OrderRow> buy{};
    std::vector<OrderRow> sell{};
};

/**
 * Formats a number in the fixed-point notation with the thousands separated: 47,184,000 or 1,234.50.
 *
 * @param value The number.
 * @param minDecimals The least number of decimals shown.
 * @param maxDecimals The most number of decimals shown (the value is rounded to them); at most 9.
 * @return The text, or an empty string when the number is not finite (the size or the price of a removed order).
 */
inline std::string formatNumber(double value, std::size_t minDecimals, std::size_t maxDecimals) {
    if (!std::isfinite(value)) {
        return {};
    }

    maxDecimals = maxDecimals > 9 ? 9 : maxDecimals;
    minDecimals = minDecimals > maxDecimals ? maxDecimals : minDecimals;

    std::array<char, 64> buffer{};
    const auto length = std::snprintf(buffer.data(), buffer.size(), "%.*f", static_cast<int>(maxDecimals), value);

    if (length <= 0 || static_cast<std::size_t>(length) >= buffer.size()) {
        return std::to_string(value);
    }

    std::string text{buffer.data(), static_cast<std::size_t>(length)};
    const auto point = text.find('.');

    if (point != std::string::npos) {
        // Drop the trailing zeros, but keep minDecimals of the decimals; drop the point when nothing remains.
        const auto keep = point + 1 + minDecimals;

        while (text.size() > keep && text.back() == '0') {
            text.pop_back();
        }

        if (text.back() == '.') {
            text.pop_back();
        }
    }

    const std::size_t digitsBegin = text.starts_with('-') ? 1U : 0U;

    for (auto position = point == std::string::npos ? text.size() : point; position > digitsBegin + 3; position -= 3) {
        text.insert(position - 3, 1, ',');
    }

    // A value that rounds to zero must not show as "-0" or "-0.00".
    if (text.starts_with('-') && text.find_first_of("123456789") == std::string::npos) {
        text.erase(0, 1);
    }

    return text;
}

/// Formats the price of an order: at least 2 and at most 6 decimals.
inline std::string formatPrice(double price) {
    return formatNumber(price, 2, 6);
}

/// Formats the size of an order: whole numbers without decimals, a fractional size (a crypto pair) up to 8 decimals.
inline std::string formatSize(double size) {
    return formatNumber(size, 0, 8);
}

/// Formats the exchange code of an order: the character of the code, or an empty string when the order has none.
inline std::string formatExchange(std::int16_t code) {
    if (code <= 0 || code > 127) {
        return {};
    }

    return {static_cast<char>(code)};
}

} // namespace dxfeed::market_depth_sample
