// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../include/dxfeed_graal_c_api/api.h"
#include "../../include/dxfeed_graal_cpp_api/exceptions/GraalException.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/JavaException.hpp"
#include "../../include/dxfeed_graal_cpp_api/util/Handler.hpp"
#include "../internal/Isolate.hpp"
#include "LastError.hpp"

#include <exception>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

/**
 * A failure that a C function reports with its own code, thrown by the body of the function to the barrier (see
 * runBarrier()). The message does not repeat the name of the function: the barrier adds it.
 */
struct CApiError final : std::runtime_error {
    CApiError(dxfc_error_code_t code, const std::string &message) : std::runtime_error{message}, code_{code} {
    }

    dxfc_error_code_t getCode() const noexcept {
        return code_;
    }

  private:
    dxfc_error_code_t code_;
};

/**
 * Checks a pointer argument.
 *
 * @param pointer The argument (a data or a function pointer, or a handle).
 * @param name The name of the parameter, for the message: `<name> is NULL`.
 * @throws CApiError with DXFC_EC_INVALID_ARGUMENT if the pointer is null.
 */
template <typename Pointer> void requireNotNull(Pointer pointer, std::string_view name) {
    if (pointer == nullptr) {
        throw CApiError(DXFC_EC_INVALID_ARGUMENT, std::string{name} + " is NULL");
    }
}

/**
 * Fails a call that would wait inside a callback of the library: the wait could never end there.
 *
 * @throws CApiError with DXFC_EC_ILLEGAL_STATE inside a listener or a callback of the library.
 */
inline void requireOutsideCallbacks() {
    if (ListenerCallScope::isActive()) {
        throw CApiError(DXFC_EC_ILLEGAL_STATE, "the function waits, so it cannot be called inside a callback of the "
                                               "library");
    }
}

/**
 * Runs the body of a C function of the library: no exception leaves it.
 *
 * The body checks the arguments first (CApiError with DXFC_EC_INVALID_ARGUMENT), then does the work, and writes the
 * out parameters only when nothing can fail after them. On success the last error of the thread is cleared; on failure
 * it is replaced, and the code of the failure is returned. After the library has shut down (the exit of the process),
 * the body does not run and the call returns DXFC_EC_ILLEGAL_STATE.
 *
 * @param function The name of the C function, for the last error.
 * @param component The component of the library, for the last error.
 * @param body The body of the function.
 * @return DXFC_EC_SUCCESS or the code of the failure.
 */
template <typename Body>
dxfc_error_code_t runBarrier(const char *function, const char *component, Body &&body) noexcept {
    try {
        if (Isolate::isShutDown()) {
            throw CApiError(DXFC_EC_ILLEGAL_STATE, "the library is shut down");
        }

        std::forward<Body>(body)();
        clearLastError();

        return DXFC_EC_SUCCESS;
    } catch (const CApiError &e) {
        setLastError(e.getCode(), function, component, e.what());

        return e.getCode();
    } catch (const JavaException &e) {
        const auto &message = e.getJavaMessage();

        try {
            setLastError(DXFC_EC_JAVA_EXCEPTION, function, component,
                         message.empty() ? e.getJavaClassName() : e.getJavaClassName() + ": " + message,
                         e.getJavaClassName(), e.getJavaStackTrace());
        } catch (...) {
            // std::bad_alloc of the message: the class and the stack trace are kept.
            setLastError(DXFC_EC_JAVA_EXCEPTION, function, component, e.getJavaClassName(), e.getJavaClassName(),
                         e.getJavaStackTrace());
        }

        return DXFC_EC_JAVA_EXCEPTION;
    } catch (const GraalException &e) {
        // The isolate is not entered anymore once the library shuts down: not an error of the runtime, but a call too
        // late.
        const auto code =
            Isolate::isShutDown() || Isolate::isShuttingDown() ? DXFC_EC_ILLEGAL_STATE : DXFC_EC_G_ERR;

        setLastError(code, function, component, e.what());

        return code;
    } catch (const InvalidArgumentException &e) {
        setLastError(DXFC_EC_INVALID_ARGUMENT, function, component, e.what());

        return DXFC_EC_INVALID_ARGUMENT;
    } catch (const std::bad_alloc &) {
        setLastError(DXFC_EC_OUT_OF_MEMORY, function, component, "out of memory");

        return DXFC_EC_OUT_OF_MEMORY;
    } catch (const std::exception &e) {
        setLastError(DXFC_EC_ERROR, function, component, e.what());

        return DXFC_EC_ERROR;
    } catch (...) {
        setLastError(DXFC_EC_ERROR, function, component, "unknown exception");

        return DXFC_EC_ERROR;
    }
}

} // namespace c_api

DXFCPP_END_NAMESPACE
