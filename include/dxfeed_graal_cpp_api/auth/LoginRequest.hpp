// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../detail/JavaObjectHandle.hpp"
#include "../detail/StringParam.hpp"
#include "../entity/SharedEntity.hpp"

#include <atomic>
#include <memory>
#include <string>

/**
 * \addtogroup dxfcpp_auth
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

struct AuthToken;
struct LoginHandler;

/**
 * A login request: a server asked a LoginHandler for a token.
 *
 * The function of the handler gets the request and answers it with complete() or fail(), during the call or later from
 * any thread. The request is shared through `std::shared_ptr`: a copy of the pointer can be passed to the thread that
 * fetches the token.
 *
 * Only the first answer counts: complete() and fail() return `true` for it and `false` for a later one, which does not
 * reach the SDK. The destructor fails a request that has no answer, so that the connection does not wait for it.
 *
 * A request without an answer, as well as a failed one, leaves its connection connected without data until the server
 * closes it (an unauthorized connection is closed after the authentication timeout of the server, 5 minutes by default)
 * and the connection reconnects. To try again sooner, set a token with LoginHandler::setToken() or clear it, then call
 * DXEndpoint::reconnect().
 *
 * The request has no string form: it does not hold the token, and the token it is answered with is never printed by
 * the library.
 *
 * This is an experimental API, it may change in future versions.
 */
struct DXFCPP_EXPORT LoginRequest final : RequireMakeShared<LoginRequest> {
    /**
     * Creates a request for the handle the SDK gave the function of a LoginHandler. Called by the library only.
     *
     * @param handle The handle of the request.
     * @param reason The text of the server.
     */
    LoginRequest(LockExternalConstructionTag, JavaObjectHandle<LoginRequest> &&handle, std::string reason) noexcept;

    /**
     * Fails the request if it has no answer, then releases it.
     *
     * This is an experimental API, it may change in future versions.
     */
    ~LoginRequest() noexcept override;

    LoginRequest(const LoginRequest &) = delete;
    LoginRequest(LoginRequest &&) = delete;
    LoginRequest &operator=(const LoginRequest &) = delete;
    LoginRequest &operator=(LoginRequest &&) = delete;

    /**
     * Returns the text of the server, e.g. `LOGIN Required` for the first login or `Access denied` when the server
     * rejected the token; `UNAUTHORIZED` for a dxLink server, which sends it both at the first login and after a
     * rejected token. The text is not a secret.
     *
     * This is an experimental API, it may change in future versions.
     *
     * @return The text of the server (the same as the second argument of the function of the handler).
     */
    const std::string &getReason() const noexcept;

    /**
     * Answers the request with a token: the connection sends it to the server.
     *
     * The token also becomes the current token of the handler, unless LoginHandler::setToken() or another request
     * changed the current token after this request was made. An answer after the connection closed or after the
     * destruction of the handler goes to no connection, but still sets the current token by the same rule.
     *
     * This is an experimental API, it may change in future versions.
     *
     * @param token The token; the handler keeps a copy of it.
     * @return `true` if this call answered the request, `false` if it was answered already (the token is not used).
     * @throws InvalidArgumentException if the token is AuthToken::NULL_TOKEN.
     * @throws JavaException if the SDK fails to answer; the request then stays unanswered.
     */
    bool complete(const AuthToken &token);

    /**
     * Fails the request, e.g. when no token can be obtained. The SDK logs the failure with the message.
     *
     * This is an experimental API, it may change in future versions.
     *
     * @param message The message for the log, empty for none. It must not contain a secret.
     * @return `true` if this call answered the request, `false` if it was answered already.
     * @throws InvalidArgumentException if the message is not valid UTF-8.
     * @throws JavaException if the SDK fails to answer; the request then stays unanswered.
     */
    bool fail(StringParam message = {});

    /**
     * Returns whether the request has been answered with complete() or fail().
     *
     * This is an experimental API, it may change in future versions.
     *
     * @return `true` if the request has an answer.
     */
    bool isAnswered() const noexcept;

    private:
    JavaObjectHandle<LoginRequest> handle_;
    std::string reason_;
    std::atomic<bool> answered_{};
};

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
