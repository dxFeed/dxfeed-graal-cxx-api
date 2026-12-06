// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

// The hiding of logins, passwords and tokens in the text that the tools print or write: an address, the arguments of
// the command line, an error message.

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>

namespace dxfcpp::tools {

namespace redact_detail {

inline std::string lowered(std::string_view text) {
    std::string result(text);

    std::transform(result.begin(), result.end(), result.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    });

    return result;
}

inline bool endsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

inline bool isBlank(char c) {
    return c == ' ' || c == '\t';
}

inline bool isSecretKey(std::string_view key) {
    static constexpr std::array<std::string_view, 5> SECRET_NAMES{"login", "user", "username", "auth",
                                                                  "authorization"};
    // Any key that ends so: "keyStorePassword", "authToken", "apiKey", "clientSecret".
    static constexpr std::array<std::string_view, 7> SECRET_SUFFIXES{"password", "passwd",     "pwd",       "token",
                                                                     "secret",   "credentials", "apikey"};

    // A system property of the command line: "-Duser=..." is the key "user".
    if (key.size() > 2 && key.substr(0, 2) == "-D") {
        key.remove_prefix(2);
    }

    // The last segment of a dotted key: "dxfeed.password" is a password too.
    if (const auto dot = key.rfind('.'); dot != std::string_view::npos) {
        key = key.substr(dot + 1);
    }

    const auto lowerKey = lowered(key);

    return std::find(SECRET_NAMES.begin(), SECRET_NAMES.end(), lowerKey) != SECRET_NAMES.end() ||
           std::any_of(SECRET_SUFFIXES.begin(), SECRET_SUFFIXES.end(),
                       [&lowerKey](std::string_view suffix) { return endsWith(lowerKey, suffix); });
}

inline bool isKeyChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '_' || c == '-';
}

inline bool isQuote(char c) {
    return c == '"' || c == '\'';
}

/// The end of a value that is not quoted: the next property, the end of a property block, a space or a quote.
inline bool isValueEnd(char c) {
    return c == ',' || c == ']' || isQuote(c) || std::isspace(static_cast<unsigned char>(c)) != 0;
}

/// The characters that cannot be inside "user:password@": the text around an address. "=" is not one of them: a
/// password may have it ("dGVzdA=="), and "key=" before the user information is cut off by findUserInfoStart.
inline bool isUserInfoBoundary(char c) {
    return c == '(' || c == ')' || c == ',' || c == '[' || c == ']' || isQuote(c) ||
           std::isspace(static_cast<unsigned char>(c)) != 0;
}

/**
 * Returns the start of "user:password" in the fragment of text before "@", or npos when it has no password. The
 * fragment is the text after a boundary; it may start with "key=", a scheme ("wss://", the first "://") or codecs
 * ("tls+"). The user name has no ":", "/", "+" and "="; the password may have any of them.
 */
inline std::size_t findUserInfoStart(std::string_view fragment) {
    std::size_t start = 0;

    // The first "://" ends the scheme: "//" elsewhere belongs to the password ("me:pa//ss").
    if (const auto scheme = fragment.find("://"); scheme != std::string_view::npos) {
        start = scheme + 3;
    }

    const auto colon = fragment.find(':', start);

    if (colon == std::string_view::npos) {
        return std::string_view::npos;
    }

    if (const auto prefix = fragment.substr(0, colon).find_last_of("+/="); prefix != std::string_view::npos &&
                                                                           prefix + 1 > start) {
        start = prefix + 1;
    }

    return start;
}

} // namespace redact_detail

/**
 * Hides the logins, passwords and tokens in the text: the value after "=" of a key login, user, username, auth,
 * authorization or of a key that ends with password, passwd, pwd, token, secret, credentials or apikey (with any prefix
 * before a dot or a "-D" prefix, any case, blanks around "="; a quoted value up to its closing quote) becomes "***", and
 * "user:password@" before a host becomes "***@" (the password may have ":", "/", "+", "=" and "@"). The text is handled as
 * bytes, so a multibyte character is kept whole or hidden whole.
 */
inline std::string redact(std::string_view text) {
    using namespace redact_detail;

    std::string result{};
    result.reserve(text.size());

    for (std::size_t i = 0; i < text.size(); i++) {
        const char c = text[i];

        if (c == '=') {
            // The key ends before the blanks in front of "=".
            std::size_t keyEnd = i;

            while (keyEnd > 0 && isBlank(text[keyEnd - 1])) {
                keyEnd--;
            }

            std::size_t keyStart = keyEnd;

            while (keyStart > 0 && isKeyChar(text[keyStart - 1])) {
                keyStart--;
            }

            if (keyStart < keyEnd && isSecretKey(text.substr(keyStart, keyEnd - keyStart))) {
                result += '=';

                // The blanks after "=" stay as they are; the value starts after them.
                while (i + 1 < text.size() && isBlank(text[i + 1])) {
                    result += text[++i];
                }

                result += "***";

                if (i + 1 < text.size() && isQuote(text[i + 1])) {
                    // A quoted value ends with the same quote (or with the text).
                    const auto closing = text.find(text[i + 1], i + 2);

                    i = closing == std::string_view::npos ? text.size() - 1 : closing;
                } else {
                    while (i + 1 < text.size() && !isValueEnd(text[i + 1])) {
                        i++;
                    }
                }

                continue;
            }
        } else if (c == '@') {
            // "user:password@host": the fragment back to a boundary, which the result holds as is, has a password.
            std::size_t fragmentStart = i;

            while (fragmentStart > 0 && !isUserInfoBoundary(text[fragmentStart - 1])) {
                fragmentStart--;
            }

            const auto fragment = text.substr(fragmentStart, i - fragmentStart);

            if (const auto infoStart = findUserInfoStart(fragment); infoStart != std::string_view::npos) {
                // The password may have "@" too: the user information ends with the last "@" before a boundary.
                std::size_t lastAt = i;

                for (std::size_t j = i + 1; j < text.size() && !isUserInfoBoundary(text[j]); j++) {
                    if (text[j] == '@') {
                        lastAt = j;
                    }
                }

                result.erase(result.size() - (fragment.size() - infoStart));
                result += "***@";
                i = lastAt;

                continue;
            }
        }

        result += c;
    }

    return result;
}

} // namespace dxfcpp::tools
