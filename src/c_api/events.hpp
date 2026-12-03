// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"
#include "../../include/dxfeed_graal_cpp_api/event/EventType.hpp"
#include "../../include/dxfeed_graal_cpp_api/event/EventTypeEnum.hpp"
#include "../../include/dxfeed_graal_cpp_api/symbols/SymbolWrapper.hpp"

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

class Quote;

namespace c_api {

/**
 * Checks an event of an argument before anything is done with it: not `NULL`, a known type, a `struct_size` from the
 * first version of the type to the version of the library, and a symbol that is a non-empty UTF-8 string.
 *
 * @param event The event.
 * @param name The name of the argument, for the message, for example `events[1]`.
 * @throws CApiError with DXFC_EC_INVALID_ARGUMENT if the event is not valid.
 */
void requireValidEvent(const dxfc_event_t *event, std::string_view name);

/**
 * Converts an event checked by requireValidEvent() into an event of the C++ API. The members that a structure of an
 * earlier version does not have get their default values.
 *
 * @param event The event.
 * @return The new event of the C++ API.
 */
std::shared_ptr<EventType> toCxxEvent(const dxfc_event_t *event);

/**
 * Checks a symbol of an argument: not `NULL`, a `struct_size` from the first version to the version of the library, a
 * known kind, and a UTF-8 string for a symbol of the kind DXFC_SK_STRING.
 *
 * @param symbol The symbol.
 * @param name The name of the argument, for the message, for example `symbols[1]`.
 * @throws CApiError with DXFC_EC_INVALID_ARGUMENT if the symbol is not valid.
 */
void requireValidSymbol(const dxfc_symbol_t *symbol, std::string_view name);

/**
 * Converts a symbol checked by requireValidSymbol() into a symbol of the C++ API.
 *
 * @param symbol The symbol.
 * @return The symbol of the C++ API.
 */
SymbolWrapper toCxxSymbol(const dxfc_symbol_t *symbol);

/**
 * Checks the types of the events of an argument and converts them into the types of the C++ API.
 *
 * @param eventTypes The types, `event_types` of the call.
 * @param size The number of the types.
 * @return The types of the C++ API, in the order of the argument.
 * @throws CApiError with DXFC_EC_INVALID_ARGUMENT if the array is `NULL` or empty or a type is unknown.
 */
std::vector<EventTypeEnum> toCxxEventTypes(const dxfc_event_type_t *eventTypes, std::size_t size);

/**
 * Converts a quote of the C++ API into a quote of the C API. The event symbol points into the quote: it is valid while
 * the quote lives.
 *
 * @param quote The quote.
 * @param result The quote of the C API, initialized by this function.
 */
void quoteToCApi(const Quote &quote, dxfc_quote_t &result);

} // namespace c_api

DXFCPP_END_NAMESPACE
