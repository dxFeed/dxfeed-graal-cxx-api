// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

// The text functions of the Diagnose tool that need no network: the hosts and ports of an address and the verdict over
// the summary of a run. The hiding of logins, passwords and tokens (redact) is shared by the tools.

#include "../../../../include/dxfeed_graal_cpp_api/api/ConnectionError.hpp"
#include "../Redact/Redact.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dxfcpp::tools::diagnose {

/// A host and port of an address that the network probe checks, or the reason why the part is not probed.
struct ProbeTarget {
    /// The part of the address as written (with its properties), for the output.
    std::string part{};
    std::string host{};
    std::uint16_t port{};
    /// Empty when the part is a host and port; otherwise the reason why the probe skips it.
    std::string skipped{};
};

namespace detail {

inline std::string trimmed(std::string_view text) {
    const auto isSpace = [](char c) {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    };

    while (!text.empty() && isSpace(text.front())) {
        text.remove_prefix(1);
    }

    while (!text.empty() && isSpace(text.back())) {
        text.remove_suffix(1);
    }

    return std::string(text);
}

// Splits the text by the separator outside of (...) and [...].
inline std::vector<std::string> splitTopLevel(std::string_view text, char separator) {
    std::vector<std::string> result{};
    std::size_t depth = 0;
    std::size_t start = 0;

    for (std::size_t i = 0; i < text.size(); i++) {
        const char c = text[i];

        if (c == '(' || c == '[') {
            depth++;
        } else if ((c == ')' || c == ']') && depth > 0) {
            depth--;
        } else if (c == separator && depth == 0) {
            result.emplace_back(text.substr(start, i - start));
            start = i + 1;
        }
    }

    result.emplace_back(text.substr(start));

    return result;
}

// The position of the last separator outside of (...) and [...], or npos.
inline std::size_t findLastTopLevel(std::string_view text, char separator) {
    std::size_t depth = 0;
    std::size_t found = std::string_view::npos;

    for (std::size_t i = 0; i < text.size(); i++) {
        const char c = text[i];

        if (c == '(' || c == '[') {
            depth++;
        } else if ((c == ')' || c == ']') && depth > 0) {
            depth--;
        } else if (c == separator && depth == 0) {
            found = i;
        }
    }

    return found;
}

inline void addTarget(std::vector<ProbeTarget> &targets, const std::string &part, std::string_view text);

// Adds the targets of one part of an address: a group "(a,b)[properties]" or a single address.
inline void addPart(std::vector<ProbeTarget> &targets, const std::string &part) {
    const auto text = trimmed(part);

    if (text.empty()) {
        return;
    }

    if (text.front() == '(') {
        std::size_t depth = 0;
        std::size_t close = std::string::npos;

        for (std::size_t i = 0; i < text.size(); i++) {
            if (text[i] == '(' || text[i] == '[') {
                depth++;
            } else if ((text[i] == ')' || text[i] == ']') && depth > 0) {
                if (--depth == 0 && text[i] == ')') {
                    close = i;

                    break;
                }
            }
        }

        if (close != std::string::npos) {
            // The properties after the group belong to each of its addresses: the group is split again.
            for (const auto &inner : splitTopLevel(std::string_view(text).substr(1, close - 1), ',')) {
                addPart(targets, inner);
            }

            return;
        }
    }

    addTarget(targets, text, text);
}

inline void addTarget(std::vector<ProbeTarget> &targets, const std::string &part, std::string_view text) {
    ProbeTarget target{part};
    std::string address{};
    bool ipv6 = false;

    // The property blocks are dropped; a block without "=" is an IPv6 literal such as [::1].
    for (std::size_t i = 0; i < text.size(); i++) {
        if (text[i] == '[') {
            const auto close = text.find(']', i);

            if (close == std::string_view::npos) {
                break;
            }

            if (text.substr(i, close - i).find('=') == std::string_view::npos) {
                ipv6 = true;
            }

            i = close;

            continue;
        }

        address += text[i];
    }

    if (ipv6) {
        target.skipped = "an IPv6 literal is not probed";
        targets.push_back(std::move(target));

        return;
    }

    if (address.find("://") != std::string::npos) {
        target.skipped = "not a host:port socket address";
        targets.push_back(std::move(target));

        return;
    }

    // The codecs before the last "+" (tls+, ssl+, gzip+) and the "user:password@" before the host are dropped.
    if (const auto plus = findLastTopLevel(address, '+'); plus != std::string::npos) {
        address = address.substr(plus + 1);
    }

    if (const auto at = address.rfind('@'); at != std::string::npos) {
        address = address.substr(at + 1);
    }

    address = trimmed(address);

    const auto colon = address.rfind(':');

    if (colon == std::string::npos) {
        target.skipped = "no port";
    } else if (colon == 0) {
        target.skipped = "a server address (no host)";
    } else {
        const auto host = address.substr(0, colon);
        const auto port = address.substr(colon + 1);

        if (host.find(':') != std::string::npos || host.find('/') != std::string::npos) {
            target.skipped = "not a host:port socket address";
        } else if (port.find('-') != std::string::npos) {
            target.skipped = "a range of ports";
        } else if (port.empty() || port.size() > 5 || !std::all_of(port.begin(), port.end(), [](char c) {
                       return std::isdigit(static_cast<unsigned char>(c)) != 0;
                   })) {
            target.skipped = "not a host:port socket address";
        } else if (const auto value = std::stoul(port); value == 0 || value > 65535) {
            target.skipped = "the port is out of range";
        } else {
            target.host = host;
            target.port = static_cast<std::uint16_t>(value);
        }
    }

    targets.push_back(std::move(target));
}

} // namespace detail

/**
 * Returns the hosts and ports of a QD address that the network probe checks. The address is split by the commas
 * outside of (...) and [...]; a group "(a,b)" is split again; the property blocks [...], the codecs before the last
 * "+" (tls+, ssl[...]+, gzip+) and "user:password@" are dropped. A part that is not "host:port" (a server address
 * ":7300", "tape:", "file:", "dxlink:wss://...", a range of ports, an IPv6 literal) is returned with the reason why
 * it is skipped.
 */
inline std::vector<ProbeTarget> splitAddress(std::string_view address) {
    std::vector<ProbeTarget> targets{};

    for (const auto &part : detail::splitTopLevel(address, ',')) {
        detail::addPart(targets, part);
    }

    return targets;
}

/// The verdict of a run, from the best to the worst.
enum class VerdictKind : std::int32_t {
    DATA,
    PARTIAL_DATA,
    CONNECTED_NO_DATA,
    CANNOT_CONNECT,
    CANNOT_RESOLVE,
};

inline const char *verdictToString(VerdictKind kind) noexcept {
    switch (kind) {
    case VerdictKind::DATA:
        return "DATA";
    case VerdictKind::PARTIAL_DATA:
        return "PARTIAL DATA";
    case VerdictKind::CONNECTED_NO_DATA:
        return "CONNECTED, NO DATA";
    case VerdictKind::CANNOT_CONNECT:
        return "CANNOT CONNECT";
    case VerdictKind::CANNOT_RESOLVE:
        return "CANNOT RESOLVE";
    }

    return "UNKNOWN";
}

/// The exit code of the tool for a verdict: 0 for data, 2..5 for the problems (1 is a wrong argument or an error).
inline int exitCode(VerdictKind kind) noexcept {
    switch (kind) {
    case VerdictKind::DATA:
        return 0;
    case VerdictKind::PARTIAL_DATA:
        return 2;
    case VerdictKind::CONNECTED_NO_DATA:
        return 3;
    case VerdictKind::CANNOT_CONNECT:
        return 4;
    case VerdictKind::CANNOT_RESOLVE:
        return 5;
    }

    return 1;
}

/// What a run of one address found: the input of the verdict.
struct RunSummary {
    /// The requested event types (their names).
    std::vector<std::string> types{};
    /// The requested symbols; "*" stands for any symbol.
    std::vector<std::string> symbols{};
    /// The pairs (event type, symbol) that received events.
    std::set<std::pair<std::string, std::string>> received{};
    /// The endpoint was in the CONNECTED state during the run.
    bool wasConnected{};
    /// The last connection error of the endpoint.
    std::optional<ConnectionError> lastError{};
    /// The probe had host names and resolved none of them.
    bool noHostResolved{};
};

struct Verdict {
    VerdictKind kind{VerdictKind::CANNOT_CONNECT};
    std::string hint{};
    /// The pairs "Type Symbol" without events (for PARTIAL DATA).
    std::vector<std::string> missing{};
};

/// The verdict over the summary of a run.
inline Verdict computeVerdict(const RunSummary &summary) {
    Verdict verdict{};
    std::size_t present = 0;

    for (const auto &type : summary.types) {
        for (const auto &symbol : summary.symbols) {
            const bool hasData =
                symbol == "*"
                    ? std::any_of(summary.received.begin(), summary.received.end(),
                                  [&type](const auto &pair) {
                                      return pair.first == type;
                                  })
                    : summary.received.count({type, symbol}) > 0;

            if (hasData) {
                present++;
            } else {
                verdict.missing.push_back(type + " " + symbol);
            }
        }
    }

    if (present > 0 && verdict.missing.empty()) {
        verdict.kind = VerdictKind::DATA;

        return verdict;
    }

    if (present > 0) {
        verdict.kind = VerdictKind::PARTIAL_DATA;
        verdict.hint = "No events for some symbols: check the spelling of the symbols and the entitlements for them; "
                       "a symbol that does not trade now is silent too.";

        return verdict;
    }

    verdict.missing.clear();

    if (summary.wasConnected) {
        verdict.kind = VerdictKind::CONNECTED_NO_DATA;
        verdict.hint = "The endpoint connected but no events came: likely not entitled or not in the endpoint filter; "
                       "check the endpoint IPF. A symbol that does not trade now is silent too.";

        // A connection that broke after the login (a rejected login, a dropped link) is a likelier cause.
        if (summary.lastError) {
            verdict.hint += " Last connection error: " + summary.lastError->toString();
        }

        return verdict;
    }

    if (summary.lastError && summary.lastError->category == ConnectionError::Category::DNS) {
        verdict.kind = VerdictKind::CANNOT_RESOLVE;
        verdict.hint = "The host name does not resolve: check the address and the DNS of this machine. Last error: " +
                       summary.lastError->toString();

        return verdict;
    }

    if (!summary.lastError && summary.noHostResolved) {
        verdict.kind = VerdictKind::CANNOT_RESOLVE;
        verdict.hint = "The host name does not resolve: check the address and the DNS of this machine.";

        return verdict;
    }

    verdict.kind = VerdictKind::CANNOT_CONNECT;
    verdict.hint = summary.lastError ? "Last connection error: " + summary.lastError->toString()
                                     : std::string("The endpoint did not connect and reported no connection error.");

    return verdict;
}

} // namespace dxfcpp::tools::diagnose
