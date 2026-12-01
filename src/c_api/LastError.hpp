// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../include/dxfeed_graal_c_api/api.h"
#include "../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

/**
 * Replaces the last error of the calling thread.
 *
 * The message is stored as `<function>: <message>`. A failed allocation of the texts keeps the code and leaves the
 * texts empty. After the storage of the thread is destroyed (the exit of the thread), only the code is kept.
 *
 * @param code The code of the error.
 * @param function The C function that failed, for example `dxfc_dxendpoint_connect`.
 * @param component The component of the library, for example `DXEndpoint`.
 * @param message The message without the name of the function.
 * @param javaClassName The class of the Java exception, empty for other errors.
 * @param javaStackTrace The stack trace of the Java exception, empty for other errors.
 */
void setLastError(dxfc_error_code_t code, std::string_view function, std::string_view component,
                  std::string_view message, std::string_view javaClassName = {},
                  std::string_view javaStackTrace = {}) noexcept;

/// Clears the last error of the calling thread; it does not allocate.
void clearLastError() noexcept;

/// A copy of the last error of a thread, see saveLastError().
struct SavedLastError final {
    dxfc_error_code_t code{DXFC_EC_SUCCESS};
    std::string message{};
    std::string function{};
    std::string component{};
    std::string javaClassName{};
    std::string javaStackTrace{};
};

/**
 * Copies the last error of the calling thread, to restore it after a callback of the user that may call the library.
 *
 * @return The copy. A failed allocation keeps the code and leaves the texts empty.
 */
SavedLastError saveLastError() noexcept;

/**
 * Makes a saved copy the last error of the calling thread again. The texts are moved out of the copy.
 *
 * @param saved The copy from saveLastError() on this thread.
 */
void restoreLastError(SavedLastError &saved) noexcept;

/// @return The code of the last error of the calling thread, DXFC_EC_SUCCESS when there is none.
dxfc_error_code_t getLastErrorCode() noexcept;

/**
 * @param field A field of the last error.
 * @return The field of the last error of the calling thread, valid until the next call of the library on this thread;
 * empty when there is no error or the field has no value.
 */
std::string_view getLastErrorField(dxfc_error_field_t field) noexcept;

/**
 * Copies a string into a caller buffer by the rules of the caller buffers of the C API (the size includes the NUL, the
 * value is never shortened). It does not change the last error.
 *
 * @param value The string to copy.
 * @param buffer The buffer of the caller, or `nullptr` with `bufferSize` 0 (a query of the size).
 * @param bufferSize The size of the buffer in bytes.
 * @param requiredSize Receives the size of the value with the NUL, when not `nullptr`.
 * @return DXFC_EC_SUCCESS; DXFC_EC_BUFFER_TOO_SMALL (the required size is written, the buffer is not changed);
 * DXFC_EC_INVALID_ARGUMENT for `buffer` `nullptr` with `bufferSize` not 0, or a query of the size without
 * `requiredSize`.
 */
dxfc_error_code_t copyToCallerBuffer(std::string_view value, char *buffer, std::size_t bufferSize,
                                     std::size_t *requiredSize) noexcept;

/**
 * Reads an argument of an enumeration of the C API as its integer. C allows any value of the type, while in C++ loading
 * a value outside the range of the enumeration is undefined behaviour, so the bytes are copied instead of loaded.
 *
 * @param value The argument as the caller passed it.
 * @return The integer value of the argument.
 */
template <typename Enum> std::underlying_type_t<Enum> rawEnumValue(const Enum &value) noexcept {
    std::underlying_type_t<Enum> raw{};

    static_assert(sizeof(raw) == sizeof(Enum));
    std::memcpy(&raw, &value, sizeof(raw));

    return raw;
}

} // namespace c_api

DXFCPP_END_NAMESPACE
