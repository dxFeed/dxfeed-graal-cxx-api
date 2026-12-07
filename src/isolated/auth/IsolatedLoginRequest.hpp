// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../../../include/dxfeed_graal_cpp_api/detail/JavaObjectHandle.hpp"

#include <string_view>

DXFCPP_BEGIN_NAMESPACE

struct AuthToken;
struct LoginRequest;

// The login requests of the SDK (dxfg_v4_endpoint.h). Their functions are experimental: each wrapper checks the
// advanced revision of the SDK library first (Isolate::checkAdvancedRevision()).
namespace isolated::auth::IsolatedLoginRequest {

/**
 * Calls `dxfg_v4_LoginRequest_complete`.
 *
 * @param request The request.
 * @param token The token.
 * @throws InvalidArgumentException if a handle is empty: the SDK takes a `NULL` token for an error and leaves the
 * request unanswered.
 */
void complete(/* dxfg_v4_login_request_t* */ const JavaObjectHandle<LoginRequest> &request,
              /* dxfg_v4_auth_token_t* */ const JavaObjectHandle<AuthToken> &token);

/**
 * Calls `dxfg_v4_LoginRequest_fail`.
 *
 * @param request The request.
 * @param message The message for the log of the SDK; an empty message is `NULL`.
 * @throws InvalidArgumentException if the handle of the request is empty or the message is not valid UTF-8.
 */
void fail(/* dxfg_v4_login_request_t* */ const JavaObjectHandle<LoginRequest> &request,
          /* const char* */ std::string_view message);

} // namespace isolated::auth::IsolatedLoginRequest

DXFCPP_END_NAMESPACE

DXFCXX_DISABLE_MSC_WARNINGS_POP()
