// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../../../include/dxfeed_graal_cpp_api/detail/JavaObjectHandle.hpp"

#include <string_view>

DXFCPP_BEGIN_NAMESPACE

struct AuthToken;
struct LoginHandler;

// The login handler of the SDK (dxfg_v4_endpoint.h). Its functions are experimental: each wrapper checks the advanced
// revision of the SDK library first (Isolate::checkAdvancedRevision()).
namespace isolated::auth::IsolatedLoginHandler {

/**
 * Calls `dxfg_v4_LoginHandler_new`.
 *
 * @param name The name of the handler.
 * @param initialToken The initial token; an empty handle (AuthToken::NULL_TOKEN) is no token.
 * @param userFunc The function of the handler (`dxfg_v4_login_handler_func`); must not be `nullptr`.
 * @param userData The user data of the function.
 * @return The handle of the handler.
 * @throws InvalidArgumentException if `userFunc` is `nullptr` or the name is not valid UTF-8.
 * @throws JavaException if the SDK rejects the name (empty, with white space or `[](),`, or already used).
 */
/* dxfg_v4_login_handler_t* */ JavaObjectHandle<LoginHandler>
create(/* const char* */ std::string_view name,
       /* dxfg_v4_auth_token_t* */ const JavaObjectHandle<AuthToken> &initialToken,
       /* dxfg_v4_login_handler_func */ void *userFunc, void *userData);

/**
 * Calls `dxfg_v4_LoginHandler_setToken`.
 *
 * @param handler The handler.
 * @param token The new token; an empty handle (AuthToken::NULL_TOKEN) clears the token.
 * @throws InvalidArgumentException if the handle of the handler is empty.
 */
void setToken(/* dxfg_v4_login_handler_t* */ const JavaObjectHandle<LoginHandler> &handler,
              /* dxfg_v4_auth_token_t* */ const JavaObjectHandle<AuthToken> &token);

} // namespace isolated::auth::IsolatedLoginHandler

DXFCPP_END_NAMESPACE

DXFCXX_DISABLE_MSC_WARNINGS_POP()
