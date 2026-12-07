// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_cpp_api/auth/LoginRequest.hpp"

#include "../../include/dxfeed_graal_cpp_api/auth/AuthToken.hpp"
#include "../../include/dxfeed_graal_cpp_api/detail/CallbackBarrier.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../isolated/auth/IsolatedLoginRequest.hpp"

#include <string>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

LoginRequest::LoginRequest(LockExternalConstructionTag, JavaObjectHandle<LoginRequest> &&handle,
                           std::string reason) noexcept
    : handle_{std::move(handle)}, reason_{std::move(reason)} {
}

LoginRequest::~LoginRequest() noexcept {
    // Without an answer the connection would wait for one until the server closes it.
    if (!answered_.exchange(true)) {
        runRelease("LoginRequest", [this] {
            isolated::auth::IsolatedLoginRequest::fail(handle_, "The login request was dropped without an answer");
        });
    }
}

const std::string &LoginRequest::getReason() const noexcept {
    return reason_;
}

bool LoginRequest::complete(const AuthToken &token) {
    if (!token.getHandle()) {
        throw InvalidArgumentException("LoginRequest::complete(): the token is AuthToken::NULL_TOKEN");
    }

    if (answered_.exchange(true)) {
        return false;
    }

    try {
        isolated::auth::IsolatedLoginRequest::complete(handle_, token.getHandle());
    } catch (...) {
        // The SDK left the request unanswered: it can be answered again, and the destructor fails it.
        answered_ = false;

        throw;
    }

    return true;
}

bool LoginRequest::fail(StringParam message) {
    if (answered_.exchange(true)) {
        return false;
    }

    try {
        isolated::auth::IsolatedLoginRequest::fail(handle_, message.view());
    } catch (...) {
        // The SDK left the request unanswered: it can be answered again, and the destructor fails it.
        answered_ = false;

        throw;
    }

    return true;
}

bool LoginRequest::isAnswered() const noexcept {
    return answered_.load();
}

DXFCPP_END_NAMESPACE
