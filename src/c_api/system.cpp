// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/system/System.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>
#include <utf8.h>

dxfc_error_code_t dxfc_system_set_property(const char *key, const char *value) {
    try {
        return dxfcpp::System::setProperty(key, value) ? DXFC_EC_SUCCESS : DXFC_EC_ERROR;
    } catch (...) {
        // For example, the creation of the isolate failed: an exception does not leave the C function.
        return DXFC_EC_ERROR;
    }
}

// ReSharper disable once CppDFAConstantFunctionResult
dxfc_error_code_t dxfc_system_get_property(const char *key, char *buffer, size_t bufferSize) {
    std::string value;

    try {
        value = dxfcpp::System::getProperty(key);
    } catch (...) {
        // For example, the creation of the isolate failed: an exception does not leave the C function.
        if (buffer != nullptr && bufferSize > 0ULL) {
            buffer[0] = '\0';
        }

        return DXFC_EC_ERROR;
    }

    if (buffer != nullptr && bufferSize > 0ULL) {
        auto size = std::min(value.size(), bufferSize - 1);

        buffer[size] = '\0';

        if (size == 0ULL) {
            return DXFC_EC_SUCCESS;
        }

        memcpy(buffer, value.c_str(), size);

        const auto begin = buffer;
        const auto end = buffer + size;

        // Looks for the first invalid UTF-8 character.
        // An invalid character position was found. Trim the result string buffer to this invalid character.
        if (const auto found = utf8::find_invalid(begin, end); found != end) {
            *found = '\0';
        }
    }

    return DXFC_EC_SUCCESS;
}
