// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/exceptions/ErrorManager.hpp"
#include "../../include/dxfeed_graal_cpp_api/util/Handler.hpp"
#include "Barrier.hpp"
#include "LastError.hpp"

#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

namespace {

constexpr const char *COMPONENT = "ErrorManager";

// The handler of the user with the count of its calls in progress, so that its replacement can wait for them.
struct ErrorHandler final {
    const dxfc_error_handler_t function;
    void *const userData;

    std::mutex mutex{};
    std::condition_variable callsEnded{};
    std::size_t calls{};
    bool removed{};

    ErrorHandler(dxfc_error_handler_t handler, void *handlerUserData) noexcept
        : function{handler}, userData{handlerUserData} {
    }
};

// The handler of the C API, one for the process. Never destroyed: errors are reported from the threads of the SDK
// during the exit of the process.
struct ErrorHandlers final {
    std::mutex mutex{};
    std::shared_ptr<ErrorHandler> current{};
    bool installed{};
};

ErrorHandlers &getErrorHandlers() noexcept {
    static auto &handlers = *new ErrorHandlers{};

    return handlers;
}

// ErrorInfo::Level::ERROR is not named: windows.h defines ERROR as a macro.
dxfc_error_level_t toCApiLevel(ErrorInfo::Level level) noexcept {
    if (level == ErrorInfo::Level::WARN) {
        return DXFC_EL_WARN;
    }

    if (level == ErrorInfo::Level::INFO) {
        return DXFC_EL_INFO;
    }

    return DXFC_EL_ERROR;
}

// The handler of ErrorManager of this library: passes the error to the handler of the user. ErrorManager does not pass
// to it the errors reported from inside it, so a call of the library from the handler of the user is not delivered
// again.
void deliver(const ErrorInfo &error) noexcept {
    std::shared_ptr<ErrorHandler> handler{};

    {
        auto &handlers = getErrorHandlers();
        std::lock_guard lock{handlers.mutex};

        handler = handlers.current;
    }

    if (!handler) {
        return;
    }

    {
        std::lock_guard lock{handler->mutex};

        if (handler->removed) {
            return;
        }

        handler->calls++;
    }

    {
        // A callback of the library: the waits of the library fail inside it instead of blocking forever, and a new
        // handler set from it does not wait for this call.
        const ListenerCallScope callScope{};
        auto lastError = saveLastError();
        const dxfc_error_info_t info{sizeof(dxfc_error_info_t),
                                     toCApiLevel(error.level),
                                     error.id,
                                     error.time,
                                     error.threadId,
                                     error.component.c_str(),
                                     error.location.c_str(),
                                     error.message.c_str(),
                                     error.javaClassName.c_str(),
                                     error.javaStackTrace.c_str()};

        handler->function(&info, handler->userData);
        restoreLastError(lastError);
    }

    std::lock_guard lock{handler->mutex};

    if (--handler->calls == 0 && handler->removed) {
        handler->callsEnded.notify_all();
    }
}

} // namespace

} // namespace c_api

DXFCPP_END_NAMESPACE

using namespace dxfcpp::c_api;

// These functions never change the last error of the thread, so they do not run through the barrier. They do not call
// the isolate and keep working after the library has shut down.

dxfc_error_code_t dxfc_get_last_error(void) {
    return getLastErrorCode();
}

dxfc_error_code_t dxfc_get_last_error_message(dxfc_error_field_t field, DXFC_OUT char *buffer, size_t buffer_size,
                                              DXFC_OUT size_t *required_size) {
    switch (rawEnumValue(field)) {
    case DXFC_EF_MESSAGE:
    case DXFC_EF_FUNCTION:
    case DXFC_EF_COMPONENT:
    case DXFC_EF_JAVA_CLASS_NAME:
    case DXFC_EF_JAVA_STACK_TRACE:
        return copyToCallerBuffer(getLastErrorField(field), buffer, buffer_size, required_size);
    }

    return DXFC_EC_INVALID_ARGUMENT;
}

void dxfc_clear_last_error(void) {
    clearLastError();
}

dxfc_error_code_t dxfc_set_error_handler(dxfc_error_handler_t handler, void *user_data) {
    return runBarrier(__func__, COMPONENT, [&] {
        auto replacement = handler == nullptr ? nullptr : std::make_shared<ErrorHandler>(handler, user_data);
        std::shared_ptr<ErrorHandler> previous{};

        {
            auto &handlers = getErrorHandlers();
            std::lock_guard lock{handlers.mutex};

            // The handler of ErrorManager is set once and stays: without a handler of the user it delivers nothing.
            if (!handlers.installed) {
                dxfcpp::ErrorManager::setHandler(deliver);
                handlers.installed = true;
            }

            previous = std::exchange(handlers.current, std::move(replacement));
        }

        if (!previous) {
            return;
        }

        std::unique_lock lock{previous->mutex};

        previous->removed = true;

        // Inside a callback of the library, the wait could be for the call that runs on this thread.
        if (!dxfcpp::ListenerCallScope::isActive()) {
            previous->callsEnded.wait(lock, [&previous] {
                return previous->calls == 0;
            });
        }
    });
}
