// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "IsolatedLoginRequest.hpp"

#include "../../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../IsolatedCommon.hpp"
#include "../SdkString.hpp"

#include <dxfg_v4_api.h>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::auth::IsolatedLoginRequest {

namespace {

dxfg_v4_login_request_t *toGraal(const JavaObjectHandle<LoginRequest> &request, const char *function) {
    if (!request) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `request` handle is invalid");
    }

    return static_cast<dxfg_v4_login_request_t *>(request.get());
}

} // namespace

/// dxfg_v4_LoginRequest_complete
void complete(/* dxfg_v4_login_request_t* */ const JavaObjectHandle<LoginRequest> &request,
              /* dxfg_v4_auth_token_t* */ const JavaObjectHandle<AuthToken> &token) {
    constexpr auto function = "dxfg_v4_LoginRequest_complete";
    auto *graalRequest = toGraal(request, function);

    if (!token) {
        throw InvalidArgumentException(
            "Unable to execute function `dxfg_v4_LoginRequest_complete`. The `token` handle is invalid");
    }

    Isolate::checkAdvancedRevision();

    runGraalV4Function(dxfg_v4_LoginRequest_complete, graalRequest, static_cast<dxfg_v4_auth_token_t *>(token.get()));
}

/// dxfg_v4_LoginRequest_fail
void fail(/* dxfg_v4_login_request_t* */ const JavaObjectHandle<LoginRequest> &request,
          /* const char* */ std::string_view message) {
    constexpr auto function = "dxfg_v4_LoginRequest_fail";
    auto *graalRequest = toGraal(request, function);

    Isolate::checkAdvancedRevision();

    if (message.empty()) {
        runGraalV4Function(dxfg_v4_LoginRequest_fail, graalRequest, static_cast<const char *>(nullptr));

        return;
    }

    runGraalV4Function(dxfg_v4_LoginRequest_fail, graalRequest,
                       SdkString{message, "LoginRequest::fail(message)"}.c_str());
}

} // namespace isolated::auth::IsolatedLoginRequest

DXFCPP_END_NAMESPACE
