// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"
#include "../detail/ConstantMap.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

/**
 * \addtogroup dxfcpp_event
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

class EventTypeEnum;

inline namespace literals {

DXFCPP_EXPORT EventTypeEnum operator""_et(const char *eventTypeString, size_t) noexcept;

} // namespace literals

/**
 * The enumeration type that provides additional information about the dxFeed Graal C++-API event type.
 * Useful when used as a subscription parameter.
 */
class DXFCPP_EXPORT EventTypeEnum {
    friend EventTypeEnum literals::operator""_et(const char *eventTypeString, size_t) noexcept;

    /// The dxFeed Graal Native C-API event class id corresponding to the current enum element.
    const std::uint32_t id_;

    const std::string_view name_;

    const std::string_view className_;

    // A flag that indicates that the current enum element is characterizing the Lasting (TICKER) event.
    const bool isLasting_;

    // A flag that indicates that the current enum element is characterizing the Indexed event.
    const bool isIndexed_;

    // A flag that indicates that the current enum element is characterizing the TimeSeries (HISTORY) event.
    const bool isTimeSeries_;

    // A flag that indicates that the current enum element is characterizing the OnlyIndexed (Indexed, but not
    // TimeSeries) event.
    const bool isOnlyIndexed_;

    // A flag that indicates that the current enum element is characterizing the Market event.
    const bool isMarket_;

    constexpr EventTypeEnum(std::uint32_t id, std::string_view name, std::string_view className, bool isLasting,
                            bool isIndexed = false, bool isTimeSeries = false, bool isMarket = true) noexcept
        : id_{id}, name_{name}, className_{className}, isLasting_{isLasting}, isIndexed_{isIndexed || isTimeSeries},
          isTimeSeries_{isTimeSeries}, isOnlyIndexed_{isIndexed && !isTimeSeries}, isMarket_{isMarket} {
    }

    public:
    using RefSetType =
        std::unordered_set<std::reference_wrapper<const EventTypeEnum>, decltype([](auto &&eventTypeRef) {
                               return static_cast<std::size_t>(eventTypeRef.get().getId());
                           })>;

    static const EventTypeEnum INVALID_EVENT_TYPE;

    static const EventTypeEnum QUOTE;
    static const EventTypeEnum PROFILE;
    static const EventTypeEnum SUMMARY;
    static const EventTypeEnum GREEKS;
    static const EventTypeEnum CANDLE;

    /// The DailyCandle event type (deprecated in Java: use ::CANDLE).
    static const EventTypeEnum DAILY_CANDLE;

    static const EventTypeEnum UNDERLYING;
    static const EventTypeEnum THEO_PRICE;
    static const EventTypeEnum TRADE;
    static const EventTypeEnum TRADE_ETH;
    static const EventTypeEnum CONFIGURATION;
    static const EventTypeEnum MESSAGE;
    static const EventTypeEnum TIME_AND_SALE;

    // static const EventTypeEnum ORDER_BASE; // non abstract, unusable

    static const EventTypeEnum ORDER;
    static const EventTypeEnum ANALYTIC_ORDER;
    static const EventTypeEnum OTC_MARKETS_ORDER;
    static const EventTypeEnum SPREAD_ORDER;
    static const EventTypeEnum SERIES;
    static const EventTypeEnum OPTION_SALE;

    static const EventTypeEnum TEXT_MESSAGE;
    static const EventTypeEnum ORDER_IMBALANCE;
    static const EventTypeEnum NUAM_ORDER;
    static const EventTypeEnum NUAM_TRADE;
    static const EventTypeEnum NUAM_TIME_AND_SALE;
    static const EventTypeEnum MARKET_MAKER;
    static const EventTypeEnum TEXT_CONFIGURATION;

    /// All event types (constant-initialized, so it can be used in the dynamic initialization of global variables).
    static const std::span<const std::reference_wrapper<const EventTypeEnum>> ALL;

    // The maps below are constant-initialized, so they can be used in the dynamic initialization and the
    // destruction of global variables.

    /// All event types by their names.
    static const ConstantMap<std::string_view, EventTypeEnum> ALL_BY_NAME;

    /// All event types by their class names.
    static const ConstantMap<std::string_view, EventTypeEnum> ALL_BY_CLASS_NAME;

    /// All event types by their ids.
    static const ConstantMap<std::uint32_t, EventTypeEnum> ALL_BY_ID;

    EventTypeEnum() noexcept;

    /**
     * @return The dxFeed Graal Native C-API event class id
     */
    [[nodiscard]] std::uint32_t getId() const noexcept;

    /**
     * @return The current enum element name
     */
    [[nodiscard]] std::string getName() const;

    /**
     * @return The current enum element class name
     */
    [[nodiscard]] std::string getClassName() const;

    bool operator==(const EventTypeEnum &eventTypeEnum) const noexcept;

    bool operator==(const std::reference_wrapper<const EventTypeEnum> &eventTypeEnum) const noexcept;

    // The friend functions are not covered by DXFCPP_EXPORT of the class.
    friend DXFCPP_EXPORT bool operator==(const std::reference_wrapper<const EventTypeEnum> &eventTypeEnum1,
                                         const std::reference_wrapper<const EventTypeEnum> &eventTypeEnum2) noexcept;

    friend DXFCPP_EXPORT bool operator==(const std::reference_wrapper<const EventTypeEnum> &eventTypeEnum1,
                                         const EventTypeEnum &eventTypeEnum2) noexcept;

    bool operator<(const EventTypeEnum &eventTypeEnum) const noexcept;

    bool operator<(const std::reference_wrapper<const EventTypeEnum> &eventTypeEnum) const noexcept;

    friend DXFCPP_EXPORT bool operator<(const std::reference_wrapper<const EventTypeEnum> &eventTypeEnum1,
                                        const std::reference_wrapper<const EventTypeEnum> &eventTypeEnum2) noexcept;

    friend DXFCPP_EXPORT bool operator<(const std::reference_wrapper<const EventTypeEnum> &eventTypeEnum1,
                                        const EventTypeEnum &eventTypeEnum2) noexcept;

    /**
     * @return `true` if the current enum element is characterizing the Lasting (TICKER) event
     */
    [[nodiscard]] bool isLasting() const noexcept;

    /**
     * @return `true` if the current enum element is characterizing the Indexed event.
     */
    [[nodiscard]] bool isIndexed() const noexcept;

    /**
     * @return `true` if the current enum element is characterizing the TimeSeries (HISTORY) event.
     */
    [[nodiscard]] bool isTimeSeries() const noexcept;

    /**
     * @return `true` if the current enum element is characterizing the OnlyIndexed (Indexed, but not TimeSeries) event.
     */
    [[nodiscard]] bool isOnlyIndexed() const noexcept;

    /**
     * @return `true` if the current enum element is characterizing the Market event.
     */
    [[nodiscard]] bool isMarket() const noexcept;
};

inline namespace literals {

/**
 * String literal that helps to construct EventTypeEnum from a char array.
 *
 * @param eventTypeString The event type name's char array
 * @return EventTypeEnum built on the char array
 */
DXFCPP_EXPORT EventTypeEnum operator""_et(const char *eventTypeString, size_t) noexcept;

} // namespace literals

DXFCPP_END_NAMESPACE

/// @}

template <> struct DXFCPP_EXPORT std::hash<dxfcpp::EventTypeEnum> {
    std::size_t operator()(const dxfcpp::EventTypeEnum &eventType) const noexcept {
        return eventType.getId();
    }
};

template <> struct DXFCPP_EXPORT std::hash<std::reference_wrapper<const dxfcpp::EventTypeEnum>> {
    std::size_t operator()(const std::reference_wrapper<const dxfcpp::EventTypeEnum> &eventType) const noexcept {
        return eventType.get().getId();
    }
};

DXFCXX_DISABLE_MSC_WARNINGS_POP()
