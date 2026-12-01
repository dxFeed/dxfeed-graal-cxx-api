// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "LastError.hpp"

#include <cstring>
#include <string>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

namespace {

struct LastError final {
    std::string message{};
    std::string function{};
    std::string component{};
    std::string javaClassName{};
    std::string javaStackTrace{};

    void clear() noexcept {
        message.clear();
        function.clear();
        component.clear();
        javaClassName.clear();
        javaStackTrace.clear();
    }
};

// The code is trivial thread-local data: it stays readable while the other thread-local objects are destroyed at the
// exit of the thread.
constinit thread_local dxfc_error_code_t threadLastErrorCode{DXFC_EC_SUCCESS};

// The texts of the last error, created on the first error of the thread and destroyed at its exit. The pointer is
// trivial, so a call of the library from the destructor of another thread-local object sees nullptr instead of a
// destroyed object, and the flag keeps the texts from being created again then.
constinit thread_local LastError *threadLastError{nullptr};
constinit thread_local bool threadLastErrorDestroyed{false};

struct LastErrorHolder final {
    LastError value{};

    LastErrorHolder() noexcept = default;

    ~LastErrorHolder() noexcept {
        threadLastError = nullptr;
        threadLastErrorDestroyed = true;
    }

    LastErrorHolder(const LastErrorHolder &) = delete;
    LastErrorHolder &operator=(const LastErrorHolder &) = delete;
};

LastError *lastErrorForWrite() noexcept {
    if (threadLastError != nullptr) {
        return threadLastError;
    }

    if (threadLastErrorDestroyed) {
        return nullptr;
    }

    thread_local LastErrorHolder holder{};

    threadLastError = &holder.value;

    return threadLastError;
}

} // namespace

void setLastError(dxfc_error_code_t code, std::string_view function, std::string_view component,
                  std::string_view message, std::string_view javaClassName, std::string_view javaStackTrace) noexcept {
    threadLastErrorCode = code;

    auto *lastError = lastErrorForWrite();

    if (lastError == nullptr) {
        return;
    }

    try {
        lastError->message.assign(function).append(": ").append(message);
        lastError->function.assign(function);
        lastError->component.assign(component);
        lastError->javaClassName.assign(javaClassName);
        lastError->javaStackTrace.assign(javaStackTrace);
    } catch (...) {
        // std::bad_alloc: the code is kept, the texts are dropped rather than left from the previous error.
        lastError->clear();
    }
}

void clearLastError() noexcept {
    threadLastErrorCode = DXFC_EC_SUCCESS;

    if (threadLastError != nullptr) {
        threadLastError->clear();
    }
}

SavedLastError saveLastError() noexcept {
    SavedLastError saved{};

    saved.code = threadLastErrorCode;

    if (const auto *lastError = threadLastError; lastError != nullptr) {
        try {
            saved.message = lastError->message;
            saved.function = lastError->function;
            saved.component = lastError->component;
            saved.javaClassName = lastError->javaClassName;
            saved.javaStackTrace = lastError->javaStackTrace;
        } catch (...) {
            // std::bad_alloc: the code is kept, the texts are dropped.
            saved = SavedLastError{};
            saved.code = threadLastErrorCode;
        }
    }

    return saved;
}

void restoreLastError(SavedLastError &saved) noexcept {
    threadLastErrorCode = saved.code;

    // No texts to restore: the storage is not created for them.
    auto *lastError = saved.message.empty() && threadLastError == nullptr ? nullptr : lastErrorForWrite();

    if (lastError == nullptr) {
        return;
    }

    // Moved, not copied: nothing allocates here.
    lastError->message = std::move(saved.message);
    lastError->function = std::move(saved.function);
    lastError->component = std::move(saved.component);
    lastError->javaClassName = std::move(saved.javaClassName);
    lastError->javaStackTrace = std::move(saved.javaStackTrace);
}

dxfc_error_code_t getLastErrorCode() noexcept {
    return threadLastErrorCode;
}

std::string_view getLastErrorField(dxfc_error_field_t field) noexcept {
    const auto *lastError = threadLastError;

    if (lastError == nullptr) {
        return {};
    }

    switch (field) {
    case DXFC_EF_MESSAGE:
        return lastError->message;
    case DXFC_EF_FUNCTION:
        return lastError->function;
    case DXFC_EF_COMPONENT:
        return lastError->component;
    case DXFC_EF_JAVA_CLASS_NAME:
        return lastError->javaClassName;
    case DXFC_EF_JAVA_STACK_TRACE:
        return lastError->javaStackTrace;
    }

    return {};
}

dxfc_error_code_t copyToCallerBuffer(std::string_view value, char *buffer, std::size_t bufferSize,
                                     std::size_t *requiredSize) noexcept {
    if (buffer == nullptr && (bufferSize != 0 || requiredSize == nullptr)) {
        return DXFC_EC_INVALID_ARGUMENT;
    }

    const std::size_t size = value.size() + 1;

    if (requiredSize != nullptr) {
        *requiredSize = size;
    }

    if (buffer == nullptr) {
        return DXFC_EC_SUCCESS;
    }

    if (bufferSize < size) {
        return DXFC_EC_BUFFER_TOO_SMALL;
    }

    if (!value.empty()) {
        std::memcpy(buffer, value.data(), value.size());
    }

    buffer[value.size()] = '\0';

    return DXFC_EC_SUCCESS;
}

} // namespace c_api

DXFCPP_END_NAMESPACE
