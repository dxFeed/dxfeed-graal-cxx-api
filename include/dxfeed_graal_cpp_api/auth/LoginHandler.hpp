// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../detail/JavaObjectHandle.hpp"
#include "../detail/StringParam.hpp"
#include "../entity/SharedEntity.hpp"
#include "./AuthToken.hpp"
#include "./LoginRequest.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

/**
 * \addtogroup dxfcpp_auth
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

/**
 * A login handler: a named source of the tokens of the connections, which answers the login requests of the servers
 * from a C++ function and renews a token without a restart.
 *
 * <h3>Address</h3>
 *
 * An address selects the handler by its name with the `login` property: `host:port[login=callback:<name>]`, made by
 * address() (or with getName() for an address that address() does not take). A `dxlink:` address selects it the same
 * way and sends the value of its tokens as the dxLink AUTH token. DXEndpoint::connect() binds the handler to the
 * connections of the address and throws an exception if no handler has that name; DXEndpoint::reconnect() keeps it.
 *
 * <h3>Current token and the function</h3>
 *
 * The handler keeps a current token: the initial token, the last one given to setToken() or the token of the last
 * completed request. Every new connection and every login request of a server sends the current token if it differs
 * from the token sent before, without calling the function. The function is called when there is no current token or
 * the server rejected that same token; it gets a LoginRequest and the text of the server (LoginRequest::getReason()).
 * A connection that is already authorized does not switch to a new token until it connects again: call
 * DXEndpoint::reconnect() after setToken() to switch at once.
 *
 * <h3>Threads</h3>
 *
 * The function runs on the thread that reads the connection, which receives nothing until the function returns, so the
 * function must not block. A token that takes time (an HTTP request) is fetched on another thread, which then answers
 * the request: the function passes the `std::shared_ptr` of the request to it. A handler shared by several connections
 * is called on several threads at once, so the function must be thread-safe. An exception of the function fails the
 * request (if it has no answer yet) and is reported to ErrorManager with the component `LoginHandler`.
 *
 * <h3>dxLink</h3>
 *
 * A dxLink server asks for a login on every connection and gives the same reason (`UNAUTHORIZED`) after a rejected
 * token, so the function cannot tell whether the server rejected the current token. It answers with that token only
 * when it is known to be still valid, otherwise it fetches a new one or fails the request: an answer with a rejected
 * token is rejected again and calls the function again.
 *
 * <h3>Lifetime</h3>
 *
 * Keep the handler while an endpoint is connected to its address: close the endpoint (or connect it to another
 * address) first, then destroy the handler. The destructor clears the current token, fails the pending requests and
 * frees the name; after it returns the function is not running and is not called anymore. The connections bound to a
 * destroyed handler fail every later login request of their servers. The function must not wait for a thread that
 * destroys the handler: the destructor waits for the calls of the function in progress on other threads.
 *
 * A call of the function in progress holds the handler: if the application releases its last pointer during such a
 * call, the destructor runs on the thread of that call when the function returns, so the function may still be running
 * after the release. The state that the function uses must be owned by it (captured by value or by a shared pointer),
 * not referenced from a scope that may end first.
 *
 * <h3>Secrets</h3>
 *
 * The library does not print the tokens of the handler: the handler and its requests have no string form, and the
 * messages of the library do not quote a token or an address. Note that AuthToken::toString() returns the whole token:
 * do not print it.
 *
 * This is an experimental API, it may change in future versions.
 *
 * Example:
 * @code{.cpp}
 * auto handler = LoginHandler::create([](const std::shared_ptr<LoginRequest> &request, const std::string &reason) {
 *     // Fetch the token on another thread: the function must not block.
 *     std::thread([request] {
 *         request->complete(AuthToken::createBearerToken(fetchToken()));
 *     }).detach();
 * });
 * auto endpoint = DXEndpoint::create();
 *
 * endpoint->connect(handler->address("demo.dxfeed.com:7300"));
 * @endcode
 */
struct DXFCPP_EXPORT LoginHandler final : RequireMakeShared<LoginHandler> {
    /**
     * The function of a handler: it gets a login request and the text of the server (LoginRequest::getReason()), and
     * answers the request now or later (see LoginRequest).
     */
    using Callback = std::function<void(const std::shared_ptr<LoginRequest> &request, const std::string &reason)>;

    /**
     * Creates a handler object without its native handler. Called by create() only.
     *
     * @param callback The function of the handler.
     */
    LoginHandler(LockExternalConstructionTag, Callback callback);

    /**
     * Clears the current token, fails the pending requests and releases the handler (see the Lifetime section of the
     * class).
     *
     * This is an experimental API, it may change in future versions.
     */
    ~LoginHandler() noexcept override;

    LoginHandler(const LoginHandler &) = delete;
    LoginHandler(LoginHandler &&) = delete;
    LoginHandler &operator=(const LoginHandler &) = delete;
    LoginHandler &operator=(LoginHandler &&) = delete;

    /**
     * Creates a handler with a unique name.
     *
     * This is an experimental API, it may change in future versions.
     *
     * @param callback The function to call on the login requests (see the class); must not be empty.
     * @param initialToken The initial current token, or AuthToken::NULL_TOKEN for none: then the first connection calls
     * the function. The handler keeps a copy of the token.
     * @return The new handler.
     * @throws InvalidArgumentException if the function is empty.
     * @throws RuntimeException if the Graal Native SDK library does not have the experimental functions of this
     * version of the API.
     * @throws JavaException if the SDK fails to create the handler.
     */
    static std::shared_ptr<LoginHandler> create(Callback callback,
                                                const AuthToken &initialToken = AuthToken::NULL_TOKEN);

    /**
     * Returns the name of the handler, unique in the process: `login=callback:<name>` selects it in an address.
     *
     * This is an experimental API, it may change in future versions.
     *
     * @return The name of the handler.
     */
    const std::string &getName() const noexcept;

    /**
     * Returns the address that connects through the handler: the address with the login property of the handler added
     * to its properties, e.g. `host:port[login=callback:<name>]`.
     *
     * It takes one address of a QTP or dxLink server. A group of addresses (`(a)(b)`), a file or tape address and an
     * address that already has a login property are errors; for a group, add `login=callback:<name>` (getName()) to the
     * properties of each address.
     *
     * This is an experimental API, it may change in future versions.
     *
     * @param address The address.
     * @return The address with the login property of the handler.
     * @throws InvalidArgumentException if the address is empty, is a group, a file or tape address, or already has a
     * login property. The message does not quote the address: it may hold a token or a password.
     */
    std::string address(StringParam address) const;

    /**
     * Replaces the current token, e.g. before the token expires.
     *
     * Every later connection and login request of a server on the connections bound to the handler sends the new token
     * without calling the function; a connection that is already authorized keeps working and sends the token when it
     * connects again: call DXEndpoint::reconnect() to switch it at once. AuthToken::NULL_TOKEN clears the current
     * token: the next connection or login request calls the function. Clearing the token of a live connection is not
     * recommended: when the server asks that connection for a login again, the SDK can fail it before it calls the
     * function.
     *
     * This is an experimental API, it may change in future versions.
     *
     * @param token The new current token or AuthToken::NULL_TOKEN; the handler keeps a copy of the token.
     * @throws JavaException if the SDK fails to set the token.
     */
    void setToken(const AuthToken &token);

    private:
    struct Impl;

    Callback callback_;
    std::string name_{};
    std::size_t id_{static_cast<std::size_t>(-1)};
    JavaObjectHandle<LoginHandler> handle_{};
};

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
