// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <dxfeed_graal_cpp_api/api.hpp>

#include <algorithm>
#include <cctype>
#include <ranges>
#include <string>
#include <utility>

namespace dxfeed::ui {

/**
 * Removes the leading and trailing whitespace of a text entered by the user.
 *
 * @param value The text.
 * @return The text without the whitespace around it; empty when it holds nothing else.
 */
inline std::string trim(std::string value) {
    const auto isNotSpace = [](unsigned char c) {
        return !std::isspace(c);
    };
    const auto first = std::ranges::find_if(value, isNotSpace);
    const auto last = std::ranges::find_if(value | std::views::reverse, isNotSpace).base();

    if (first >= last) {
        return {};
    }

    return {first, last};
}

/**
 * The text of the state of the connection for a status line.
 *
 * @param state The state of the endpoint.
 * @return The text, e.g. "Connected".
 */
inline std::string connectionText(dxfcpp::DXEndpoint::State state) {
    switch (state) {
    case dxfcpp::DXEndpoint::State::NOT_CONNECTED:
        return "Not connected";
    case dxfcpp::DXEndpoint::State::CONNECTING:
        return "Connecting...";
    case dxfcpp::DXEndpoint::State::CONNECTED:
        return "Connected";
    case dxfcpp::DXEndpoint::State::CLOSED:
        return "Closed";
    }

    return {};
}

} // namespace dxfeed::ui
