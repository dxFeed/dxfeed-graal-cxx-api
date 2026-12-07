// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "IsolatedLoginHandler.hpp"

#include "../../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../IsolatedCommon.hpp"
#include "../SdkString.hpp"

#include <dxfg_v4_api.h>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::auth::IsolatedLoginHandler {

/// dxfg_v4_LoginHandler_new
/* dxfg_v4_login_handler_t* */ JavaObjectHandle<LoginHandler>
create(/* const char* */ std::string_view name,
       /* dxfg_v4_auth_token_t* */ const JavaObjectHandle<AuthToken> &initialToken,
       /* dxfg_v4_login_handler_func */ void *userFunc, void *userData) {
    if (!userFunc) {
        throw InvalidArgumentException(
            "Unable to execute function `dxfg_v4_LoginHandler_new`. The `userFunc` parameter is nullptr");
    }

    Isolate::checkAdvancedRevision();

    return JavaObjectHandle<LoginHandler>(runGraalV4FunctionWithNonNullResult(
        dxfg_v4_LoginHandler_new, SdkString{name, "LoginHandler::create(name)"}.c_str(),
        static_cast<dxfg_v4_auth_token_t *>(initialToken.get()), dxfcpp::bit_cast<dxfg_v4_login_handler_func>(userFunc),
        userData));
}

/// dxfg_v4_LoginHandler_setToken
void setToken(/* dxfg_v4_login_handler_t* */ const JavaObjectHandle<LoginHandler> &handler,
              /* dxfg_v4_auth_token_t* */ const JavaObjectHandle<AuthToken> &token) {
    if (!handler) {
        throw InvalidArgumentException(
            "Unable to execute function `dxfg_v4_LoginHandler_setToken`. The `handler` handle is invalid");
    }

    Isolate::checkAdvancedRevision();

    runGraalV4Function(dxfg_v4_LoginHandler_setToken, static_cast<dxfg_v4_login_handler_t *>(handler.get()),
                       static_cast<dxfg_v4_auth_token_t *>(token.get()));
}

} // namespace isolated::auth::IsolatedLoginHandler

DXFCPP_END_NAMESPACE
