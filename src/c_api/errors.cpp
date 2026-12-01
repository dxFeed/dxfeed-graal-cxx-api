// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_c_api/api.h"

#include "LastError.hpp"

// These functions never change the last error of the thread, so they do not run through the barrier. They do not call
// the isolate and keep working after the library has shut down.

dxfc_error_code_t dxfc_get_last_error(void) {
    return dxfcpp::c_api::getLastErrorCode();
}

dxfc_error_code_t dxfc_get_last_error_message(dxfc_error_field_t field, DXFC_OUT char *buffer, size_t buffer_size,
                                              DXFC_OUT size_t *required_size) {
    switch (dxfcpp::c_api::rawEnumValue(field)) {
    case DXFC_EF_MESSAGE:
    case DXFC_EF_FUNCTION:
    case DXFC_EF_COMPONENT:
    case DXFC_EF_JAVA_CLASS_NAME:
    case DXFC_EF_JAVA_STACK_TRACE:
        return dxfcpp::c_api::copyToCallerBuffer(dxfcpp::c_api::getLastErrorField(field), buffer, buffer_size,
                                                 required_size);
    }

    return DXFC_EC_INVALID_ARGUMENT;
}

void dxfc_clear_last_error(void) {
    dxfcpp::c_api::clearLastError();
}
