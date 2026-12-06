// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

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

} // namespace dxfeed::ui
