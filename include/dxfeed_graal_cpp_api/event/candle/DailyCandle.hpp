// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "./Candle.hpp"

#include <cstdint>
#include <memory>
#include <string>

/**
 * \addtogroup dxfcpp_candle
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

class EventTypeEnum;
struct EventMapper;

/**
 * Daily Candle event with open, high, low, close prices and other information for a daily period.
 * It has exactly the same fields as Candle and is delivered and published like it, under its own event type
 * (EventTypeEnum::DAILY_CANDLE, the class name `DailyCandle`).
 *
 * <p> The type is kept for compatibility with the Java API, where it is deprecated.
 *
 * @deprecated Use Candle.
 */
class DXFCPP_EXPORT DailyCandle final : public Candle {
    friend struct EventMapper;

    public:
    /// The alias to a type of shared pointer to the DailyCandle object
    using Ptr = std::shared_ptr<DailyCandle>;

    /// The alias to a type of unique pointer to the DailyCandle object
    using Unique = std::unique_ptr<DailyCandle>;

    /// Type identifier and additional information about the current event class.
    static const EventTypeEnum &TYPE;

    /**
     * Creates an object of the current type and fills it with data from the dxFeed Graal SDK structure.
     *
     * @param graalNative The pointer to the dxFeed Graal SDK structure.
     * @return The object of the current type.
     * @throws InvalidArgumentException
     */
    static Ptr fromGraal(void *graalNative);

    /**
     * Allocates memory for the dxFeed Graal SDK structure (recursively if necessary).
     * Fills the dxFeed Graal SDK structure's fields by the data of the current entity (recursively if necessary).
     * Returns the pointer to the filled structure.
     *
     * @return The pointer to the filled dxFeed Graal SDK structure
     */
    void *toGraal() const override;

    /**
     * Releases the memory occupied by the dxFeed Graal SDK structure (recursively if necessary).
     *
     * @param graalNative The pointer to the dxFeed Graal SDK structure.
     * @throws InvalidArgumentException
     */
    static void freeGraal(void *graalNative);

    /**
     * Creates a new daily candle with default values.
     */
    DailyCandle() noexcept;

    /**
     * Creates a new daily candle with the specified candle event symbol.
     * @param eventSymbol candle event symbol.
     */
    explicit DailyCandle(CandleSymbol eventSymbol) noexcept;

    /**
     * Changes the event's symbol and returns the current daily candle.
     *
     * @param eventSymbol The symbol of this event.
     * @return The current daily candle.
     */
    DailyCandle &withEventSymbol(const CandleSymbol &eventSymbol) noexcept;

    /**
     * Changes the event's creation time and returns the current daily candle.
     *
     * @param eventTime the difference, measured in milliseconds, between the event creation time and midnight,
     * January 1, 1970 UTC.
     * @return The current daily candle.
     */
    DailyCandle &withEventTime(std::int64_t eventTime) noexcept;

    /**
     * Changes event's flags and returns the current daily candle.
     *
     * @param eventFlags The event's flags.
     * @return The current daily candle.
     */
    DailyCandle &withEventFlags(std::int32_t eventFlags) noexcept;

    /**
     * Changes event's flags and returns the current daily candle.
     *
     * @param eventFlags The event's flags.
     * @return The current daily candle.
     */
    DailyCandle &withEventFlags(const EventFlagsMask &eventFlags) noexcept;

    /**
     * Changes unique per-symbol index of this event and returns the current daily candle.
     *
     * @param index unique per-symbol index of this event.
     * @return The current daily candle.
     */
    DailyCandle &withIndex(std::int64_t index) noexcept;

    /**
     * Changes timestamp of the candle in milliseconds and returns the current daily candle.
     *
     * @param time timestamp of the candle in milliseconds.
     * @return The current daily candle.
     */
    DailyCandle &withTime(std::int64_t time) noexcept;

    /**
     * Changes @ref Candle::getSequence() "sequence number" of this event and returns the current daily candle.
     *
     * @param sequence the sequence.
     * @return The current daily candle.
     * @throws InvalidArgumentException if the sequence is below zero or above ::MAX_SEQUENCE.
     */
    DailyCandle &withSequence(std::int32_t sequence);

    /**
     * Changes total number of original trade (or quote) events in this candle and returns the current daily candle.
     *
     * @param count The total number of original trade (or quote) events in this candle.
     * @return The current daily candle.
     */
    DailyCandle &withCount(std::int64_t count) noexcept;

    /**
     * Changes the first (open) price of this candle and returns the current daily candle.
     *
     * @param open The first (open) price of this candle.
     * @return The current daily candle.
     */
    DailyCandle &withOpen(double open) noexcept;

    /**
     * Changes the maximal (high) price of this candle and returns the current daily candle.
     *
     * @param high The maximal (high) price of this candle.
     * @return The current daily candle.
     */
    DailyCandle &withHigh(double high) noexcept;

    /**
     * Changes the minimal (low) price of this candle and returns the current daily candle.
     *
     * @param low The minimal (low) price of this candle.
     * @return The current daily candle.
     */
    DailyCandle &withLow(double low) noexcept;

    /**
     * Changes the last (close) price of this candle and returns the current daily candle.
     *
     * @param close The last (close) price of this candle.
     * @return The current daily candle.
     */
    DailyCandle &withClose(double close) noexcept;

    /**
     * Changes total volume in this candle and returns the current daily candle.
     *
     * @param volume The total volume in this candle.
     * @return The current daily candle.
     */
    DailyCandle &withVolume(double volume) noexcept;

    /**
     * Changes volume-weighted average price (VWAP) in this candle and returns the current daily candle.
     *
     * @param vwap The volume-weighted average price (VWAP) in this candle.
     * @return The current daily candle.
     */
    DailyCandle &withVWAP(double vwap) noexcept;

    /**
     * Changes bid volume in this candle and returns the current daily candle.
     *
     * @param bidVolume The bid volume in this candle.
     * @return The current daily candle.
     */
    DailyCandle &withBidVolume(double bidVolume) noexcept;

    /**
     * Changes ask volume in this candle and returns the current daily candle.
     *
     * @param askVolume The ask volume in this candle.
     * @return The current daily candle.
     */
    DailyCandle &withAskVolume(double askVolume) noexcept;

    /**
     * Changes implied volatility and returns the current daily candle.
     *
     * @param impVolatility The implied volatility.
     * @return The current daily candle.
     */
    DailyCandle &withImpVolatility(double impVolatility) noexcept;

    /**
     * Changes open interest and returns the current daily candle.
     *
     * @param openInterest The open interest.
     * @return The current daily candle.
     */
    DailyCandle &withOpenInterest(double openInterest) noexcept;

    // EventType methods

    std::string toString() const override;
};

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
