// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/system/System.hpp"
#include "Barrier.hpp"

#include <cstddef>
#include <string>

namespace {

constexpr const char *COMPONENT = "System";

} // namespace

dxfc_error_code_t dxfc_system_set_property(const char *key, const char *value) {
    using namespace dxfcpp::c_api;

    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(key, "key");
        requireNotNull(value, "value");

        if (!dxfcpp::System::setProperty(key, value)) {
            throw CApiError(DXFC_EC_ERROR, "the SDK did not set the property");
        }
    });
}

dxfc_error_code_t dxfc_system_get_property(const char *key, DXFC_OUT char *buffer, size_t buffer_size,
                                           DXFC_OUT size_t *required_size) {
    using namespace dxfcpp::c_api;

    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(key, "key");

        if (buffer == nullptr && buffer_size != 0) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT, "buffer is NULL and buffer_size is not 0");
        }

        if (buffer == nullptr && required_size == nullptr) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT, "required_size is NULL in a query of the size (buffer is NULL)");
        }

        const auto value = dxfcpp::System::getProperty(key);

        if (copyToCallerBuffer(value, buffer, buffer_size, required_size) == DXFC_EC_BUFFER_TOO_SMALL) {
            throw CApiError(DXFC_EC_BUFFER_TOO_SMALL, "the buffer of " + std::to_string(buffer_size) +
                                                          " bytes is too small for the value of " +
                                                          std::to_string(value.size() + 1) + " bytes with the NUL");
        }
    });
}
