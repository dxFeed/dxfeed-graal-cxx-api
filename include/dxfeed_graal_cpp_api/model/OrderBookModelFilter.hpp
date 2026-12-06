// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../event/market/Scope.hpp"

#include <cstdint>
#include <ostream>
#include <string>

/**
 * \addtogroup dxfcpp_model
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

/**
 * The filter of OrderBookModel: it specifies which scopes of the order events are shown in the book.
 *
 * If several scopes are allowed, an order of a more detailed scope hides the orders of a less detailed one on the same
 * side of the book: an aggregate order of an exchange and a market maker hides the regional order of that exchange,
 * and an individual order of that exchange and market maker hides their aggregate order. A regional order hides the
 * composite order, so the composite order is shown only if no other order is shown on its side. The model keeps the
 * orders of all scopes, so a change of the filter shows the orders again without waiting for new events.
 */
enum class OrderBookModelFilter : std::uint8_t {
    /// Only the @ref Scope::COMPOSITE "composite" orders (the best bid or offer of the market) are shown.
    COMPOSITE,
    /// Only the @ref Scope::REGIONAL "regional" orders (the best bid or offer of an exchange) are shown.
    REGIONAL,
    /// Only the @ref Scope::AGGREGATE "aggregate" orders (a price level or a market maker's best) are shown.
    AGGREGATE,
    /// Only the @ref Scope::ORDER "individual" orders are shown.
    ORDER,
    /// The composite and the regional orders are shown.
    COMPOSITE_REGIONAL,
    /// All the orders except the individual ones are shown.
    COMPOSITE_REGIONAL_AGGREGATE,
    /// The orders of all scopes are shown.
    ALL,
};

/**
 * Returns whether the filter allows the orders of the scope (before the hiding of the less detailed orders, see
 * OrderBookModelFilter).
 *
 * @param filter The filter.
 * @param scope The scope of an order.
 * @return `true` if the filter allows the scope.
 */
inline bool allowScope(OrderBookModelFilter filter, const Scope &scope) noexcept {
    switch (filter) {
    case OrderBookModelFilter::COMPOSITE:
        return scope == Scope::COMPOSITE;
    case OrderBookModelFilter::REGIONAL:
        return scope == Scope::REGIONAL;
    case OrderBookModelFilter::AGGREGATE:
        return scope == Scope::AGGREGATE;
    case OrderBookModelFilter::ORDER:
        return scope == Scope::ORDER;
    case OrderBookModelFilter::COMPOSITE_REGIONAL:
        return scope == Scope::COMPOSITE || scope == Scope::REGIONAL;
    case OrderBookModelFilter::COMPOSITE_REGIONAL_AGGREGATE:
        return scope == Scope::COMPOSITE || scope == Scope::REGIONAL || scope == Scope::AGGREGATE;
    case OrderBookModelFilter::ALL:
        return true;
    }

    return false;
}

/**
 * Returns the name of the filter, as the Java enum constant: `"COMPOSITE"`, `"ALL"` and so on.
 *
 * @param filter The filter.
 * @return The name of the filter, or `"UNKNOWN"` for a value that is not a filter.
 */
inline std::string toString(OrderBookModelFilter filter) {
    switch (filter) {
    case OrderBookModelFilter::COMPOSITE:
        return "COMPOSITE";
    case OrderBookModelFilter::REGIONAL:
        return "REGIONAL";
    case OrderBookModelFilter::AGGREGATE:
        return "AGGREGATE";
    case OrderBookModelFilter::ORDER:
        return "ORDER";
    case OrderBookModelFilter::COMPOSITE_REGIONAL:
        return "COMPOSITE_REGIONAL";
    case OrderBookModelFilter::COMPOSITE_REGIONAL_AGGREGATE:
        return "COMPOSITE_REGIONAL_AGGREGATE";
    case OrderBookModelFilter::ALL:
        return "ALL";
    }

    return "UNKNOWN";
}

inline std::ostream &operator<<(std::ostream &os, OrderBookModelFilter filter) {
    return os << toString(filter);
}

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
