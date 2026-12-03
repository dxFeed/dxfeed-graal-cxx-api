// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "events.hpp"

#include "../../include/dxfeed_graal_cpp_api/api/DXFeed.hpp"
#include "../../include/dxfeed_graal_cpp_api/api/osub/WildcardSymbol.hpp"
#include "../../include/dxfeed_graal_cpp_api/event/market/Quote.hpp"
#include "../../include/dxfeed_graal_cpp_api/symbols/StringSymbol.hpp"
#include "../internal/utils/StringUtils.hpp"
#include "Barrier.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <dxfg_v4_api.h>
#include <string>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

namespace {

// The sizes of the first version of each structure (C API 0.3.0), up to the end of its last member: a smaller structure
// lacks members that every version has. They never change; the sizes of the library are sizeof of the structures.
constexpr std::size_t QUOTE_FIRST_VERSION_SIZE = offsetof(dxfc_quote_t, ask_size) + sizeof(double);
constexpr std::size_t SYMBOL_FIRST_VERSION_SIZE = offsetof(dxfc_symbol_t, string) + sizeof(const char *);

// Each structure is still its first version. A member appended to it fails the check: then the check goes, the size of
// the first version stays.
static_assert(QUOTE_FIRST_VERSION_SIZE == sizeof(dxfc_quote_t), "dxfc_quote_t has grown: remove this check");
static_assert(SYMBOL_FIRST_VERSION_SIZE == sizeof(dxfc_symbol_t), "dxfc_symbol_t has grown: remove this check");

void requireStructSize(std::size_t structSize, std::size_t firstVersionSize, std::size_t librarySize,
                       std::string_view name, std::string_view structName) {
    if (structSize < firstVersionSize || structSize > librarySize) {
        const auto message = std::string{name} + ".struct_size is " + std::to_string(structSize) + ", the size of " +
                             std::string{structName} + " is from " + std::to_string(firstVersionSize) + " to " +
                             std::to_string(librarySize);

        throw CApiError(DXFC_EC_INVALID_ARGUMENT, message);
    }
}

void requireValidString(const char *string, std::string_view name, bool allowEmpty) {
    requireNotNull(string, name);

    const std::string_view value{string};

    if (!allowEmpty && value.empty()) {
        throw CApiError(DXFC_EC_INVALID_ARGUMENT, std::string{name} + " is empty");
    }

    const std::string place{name};

    // InvalidArgumentException with the place and the offset, which the barrier reports as DXFC_EC_INVALID_ARGUMENT.
    checkUtf8(value, StringLabel{place, false});
}

std::shared_ptr<EventType> quoteToCxx(const dxfc_event_t *event) {
    // A structure of an earlier version is shorter: the members it lacks keep the defaults of dxfc_quote_init().
    dxfc_quote_t quote;

    dxfc_quote_init(&quote);
    std::memcpy(&quote, event, std::min(event->struct_size, sizeof(quote)));

    // Quote::fromGraal() takes the stored members as they are, the setters of Quote would recompute
    // time_millis_sequence from the times.
    dxfg_v4_quote_t graalQuote{};

    graalQuote.market_event.event_type.clazz = DXFG_EVENT_QUOTE;
    graalQuote.market_event.event_symbol = quote.event.event_symbol;
    graalQuote.market_event.event_time = quote.event.event_time;
    graalQuote.time_millis_sequence = quote.time_millis_sequence;
    graalQuote.time_nano_part = quote.time_nano_part;
    graalQuote.bid_time = quote.bid_time;
    graalQuote.bid_exchange_code = static_cast<std::int16_t>(quote.bid_exchange_code);
    graalQuote.bid_price = quote.bid_price;
    graalQuote.bid_size = quote.bid_size;
    graalQuote.ask_time = quote.ask_time;
    graalQuote.ask_exchange_code = static_cast<std::int16_t>(quote.ask_exchange_code);
    graalQuote.ask_price = quote.ask_price;
    graalQuote.ask_size = quote.ask_size;

    return Quote::fromGraal(&graalQuote);
}

} // namespace

void requireValidEvent(const dxfc_event_t *event, std::string_view name) {
    requireNotNull(event, name);

    switch (event->event_type) {
    case DXFC_ET_QUOTE:
        requireStructSize(event->struct_size, QUOTE_FIRST_VERSION_SIZE, sizeof(dxfc_quote_t), name, "dxfc_quote_t");
        break;
    default:
        throw CApiError(DXFC_EC_INVALID_ARGUMENT, std::string{name} + ".event_type is " +
                                                      std::to_string(event->event_type) + ", not a type of an event");
    }

    requireValidString(event->event_symbol, std::string{name} + ".event_symbol", false);
}

std::shared_ptr<EventType> toCxxEvent(const dxfc_event_t *event) {
    switch (event->event_type) {
    case DXFC_ET_QUOTE:
        return quoteToCxx(event);
    default:
        throw CApiError(DXFC_EC_INVALID_ARGUMENT, "not a type of an event: " + std::to_string(event->event_type));
    }
}

void requireValidSymbol(const dxfc_symbol_t *symbol, std::string_view name) {
    requireNotNull(symbol, name);
    requireStructSize(symbol->struct_size, SYMBOL_FIRST_VERSION_SIZE, sizeof(dxfc_symbol_t), name, "dxfc_symbol_t");

    switch (symbol->kind) {
    case DXFC_SK_STRING:
        // An empty symbol is a valid argument: whether it is a valid value is decided by the Java code.
        requireValidString(symbol->string, std::string{name} + ".string", true);
        break;
    case DXFC_SK_WILDCARD:
        break;
    default:
        throw CApiError(DXFC_EC_INVALID_ARGUMENT,
                        std::string{name} + ".kind is " + std::to_string(symbol->kind) + ", not a kind of a symbol");
    }
}

SymbolWrapper toCxxSymbol(const dxfc_symbol_t *symbol) {
    switch (symbol->kind) {
    case DXFC_SK_STRING:
        return StringSymbol{std::string_view{symbol->string}};
    case DXFC_SK_WILDCARD:
        return WildcardSymbol::ALL;
    default:
        throw CApiError(DXFC_EC_INVALID_ARGUMENT, "not a kind of a symbol: " + std::to_string(symbol->kind));
    }
}

std::vector<EventTypeEnum> toCxxEventTypes(const dxfc_event_type_t *eventTypes, std::size_t size) {
    requireNotNull(eventTypes, "event_types");

    if (size == 0) {
        throw CApiError(DXFC_EC_INVALID_ARGUMENT, "event_types is empty");
    }

    std::vector<EventTypeEnum> result{};

    result.reserve(size);

    for (std::size_t i = 0; i < size; i++) {
        switch (eventTypes[i]) {
        case DXFC_ET_QUOTE:
            result.push_back(EventTypeEnum::QUOTE);
            break;
        default:
            throw CApiError(DXFC_EC_INVALID_ARGUMENT, "event_types[" + std::to_string(i) + "] is " +
                                                          std::to_string(eventTypes[i]) + ", not a type of an event");
        }
    }

    return result;
}

void quoteToCApi(const Quote &quote, dxfc_quote_t &result) {
    dxfc_quote_init(&result);

    // The stored members as they are: the getters of Quote derive the times and the sequence from them.
    const std::unique_ptr<void, decltype(&Quote::freeGraal)> graal{quote.toGraal(), &Quote::freeGraal};
    const auto *graalQuote = static_cast<const dxfg_v4_quote_t *>(graal.get());

    result.event.event_symbol = quote.getEventSymbol().c_str();
    result.event.event_time = graalQuote->market_event.event_time;
    result.time_millis_sequence = graalQuote->time_millis_sequence;
    result.time_nano_part = graalQuote->time_nano_part;
    result.bid_time = graalQuote->bid_time;
    result.bid_exchange_code = static_cast<std::uint16_t>(graalQuote->bid_exchange_code);
    result.bid_price = graalQuote->bid_price;
    result.bid_size = graalQuote->bid_size;
    result.ask_time = graalQuote->ask_time;
    result.ask_exchange_code = static_cast<std::uint16_t>(graalQuote->ask_exchange_code);
    result.ask_price = graalQuote->ask_price;
    result.ask_size = graalQuote->ask_size;
}

void requireValidLastEvent(const dxfc_event_t *event, std::string_view name) {
    requireNotNull(event, name);

    switch (event->event_type) {
    case DXFC_ET_QUOTE:
        // A newer structure than the one of the library is allowed: the library fills its members, the rest stays.
        if (event->struct_size < QUOTE_FIRST_VERSION_SIZE) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT,
                            std::string{name} + ".struct_size is " + std::to_string(event->struct_size) +
                                ", the size of dxfc_quote_t is at least " + std::to_string(QUOTE_FIRST_VERSION_SIZE));
        }

        break;
    default:
        throw CApiError(DXFC_EC_INVALID_ARGUMENT, std::string{name} + ".event_type is " +
                                                      std::to_string(event->event_type) +
                                                      ", not a type of a lasting event");
    }

    requireValidString(event->event_symbol, std::string{name} + ".event_symbol", false);
}

bool fillLastEvent(DXFeed &feed, dxfc_event_t *event) {
    const StringSymbol symbol{std::string_view{event->event_symbol}};

    switch (event->event_type) {
    case DXFC_ET_QUOTE: {
        const auto last = feed.getLastEventIfSubscribed<Quote>(symbol);

        if (!last) {
            return false;
        }

        dxfc_quote_t quote;

        quoteToCApi(*last, quote);
        // The header of the caller stays: its size, and its symbol pointer rather than the string of the C++ quote.
        quote.event.struct_size = event->struct_size;
        quote.event.event_symbol = event->event_symbol;
        std::memcpy(event, &quote, std::min(event->struct_size, sizeof(quote)));

        return true;
    }
    default:
        throw CApiError(DXFC_EC_INVALID_ARGUMENT,
                        "not a type of a lasting event: " + std::to_string(event->event_type));
    }
}

} // namespace c_api

DXFCPP_END_NAMESPACE
