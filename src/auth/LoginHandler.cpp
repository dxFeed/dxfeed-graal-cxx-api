// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_cpp_api/auth/LoginHandler.hpp"

#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../../include/dxfeed_graal_cpp_api/util/Handler.hpp"
#include "../internal/CallbackBarrier.hpp"
#include "../internal/Common.hpp"
#include "../internal/Id.hpp"
#include "../internal/context/ApiContext.hpp"
#include "../internal/managers/EntityManager.hpp"
#include "../isolated/auth/IsolatedLoginHandler.hpp"

#include <dxfg_v4_api.h>

#include <fmt/format.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace {

// The first number of the names of the handlers: random, so that two copies of the library in one process (each with
// its own counter) are unlikely to give the same name, which the SDK rejects.
std::uint64_t firstNameNumber() {
    const auto time = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());

    try {
        std::random_device device{};

        return (static_cast<std::uint64_t>(device()) << 32U) ^ static_cast<std::uint64_t>(device()) ^ time;
    } catch (const std::exception &) {
        // No source of random numbers: the time is unique enough for the names of one process.
        return time;
    }
}

std::string nextName() {
    static const std::uint64_t first = firstNameNumber();
    // Trivially destructible: the names are unique for the whole life of the process.
    static constinit std::atomic<std::uint64_t> count{};

    return fmt::format("dxfcpp-login-{:016x}", first + count.fetch_add(1));
}

bool isBlank(std::string_view text) {
    return std::all_of(text.begin(), text.end(), [](char c) {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    });
}

std::string toLower(std::string_view text) {
    std::string result{text};

    std::transform(result.begin(), result.end(), result.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    });

    return result;
}

} // namespace

struct LoginHandler::Impl {
    static auto getManager() {
        return ApiContext::getInstance().getManager<WeakEntityManager<LoginHandler>>();
    }

    static void onLogin(graal_isolatethread_t * /* thread */, dxfg_v4_login_request_t *graalRequest, const char *reason,
                        void *userData) {
        // The function owns the handle of the request: taken first, it is released on every way out, also when the
        // library is shutting down and the body does not run.
        JavaObjectHandle<LoginRequest> handle{graalRequest};

        runCallback("LoginHandler", [&] {
            // Declared first, so destroyed last: the last pointer to the handler, released at the end of this call,
            // passes the native handler to the release thread instead of waiting for this call.
            const ListenerCallScope callScope{};
            const auto handler = getManager()->getEntity(Id<LoginHandler>::from(userData));
            // Without a handler (it is being destroyed) the destructor of the request fails it.
            const auto request =
                LoginRequest::createShared(std::move(handle), std::string{reason == nullptr ? "" : reason});

            if (!handler) {
                return;
            }

            try {
                handler->callback_(request, request->getReason());
            } catch (...) {
                // Failed now rather than when the last copy of the request is released. The message does not quote
                // the exception, which goes to ErrorManager: the log of the SDK is not the place for it.
                if (!request->isAnswered()) {
                    runRelease("LoginHandler", [&request] {
                        request->fail("The function of the login handler failed");
                    });
                }

                throw;
            }
        });
    }
};

LoginHandler::LoginHandler(LockExternalConstructionTag, Callback callback) : callback_{std::move(callback)} {
}

LoginHandler::~LoginHandler() noexcept {
    runRelease("LoginHandler", [this] {
        ignoreUnused(Impl::getManager()->unregisterEntity(Id<LoginHandler>::from(id_)));
    });

    if (!handle_) {
        return;
    }

    // Without a token the connections bound to the released handler do not send the old one when they connect again.
    runRelease("LoginHandler", [this] {
        isolated::auth::IsolatedLoginHandler::setToken(handle_, AuthToken::NULL_TOKEN.getHandle());
    });

    // Releasing the handler fails its pending requests and waits for the calls of the function in progress on the
    // other threads, which cannot reach this object anymore.
    runRelease("LoginHandler", [this] {
        releaseOutsideCallbacks(std::make_shared<JavaObjectHandle<LoginHandler>>(std::move(handle_)));
    });
}

std::shared_ptr<LoginHandler> LoginHandler::create(Callback callback, const AuthToken &initialToken) {
    if (!callback) {
        throw InvalidArgumentException("LoginHandler::create(): the function is empty");
    }

    auto handler = createShared(std::move(callback));

    handler->name_ = nextName();
    handler->id_ = Impl::getManager()->registerEntity(handler).getValue();
    handler->handle_ = isolated::auth::IsolatedLoginHandler::create(handler->name_, initialToken.getHandle(),
                                                                    dxfcpp::bit_cast<void *>(&Impl::onLogin),
                                                                    dxfcpp::bit_cast<void *>(handler->id_));

    return handler;
}

const std::string &LoginHandler::getName() const noexcept {
    return name_;
}

std::string LoginHandler::address(StringParam address) const {
    const auto value = address.view();

    // The messages do not quote the address: it may hold a token or a password.
    if (isBlank(value)) {
        throw InvalidArgumentException("LoginHandler::address(): the address is empty");
    }

    if (value.find_first_of("()") != std::string_view::npos) {
        throw InvalidArgumentException("LoginHandler::address(): a login handler takes one address, not a group");
    }

    const auto lower = toLower(value);

    if (lower.starts_with("file:") || lower.starts_with("tape:")) {
        throw InvalidArgumentException("LoginHandler::address(): a file or tape address has no login");
    }

    if (lower.find("login=") != std::string::npos) {
        throw InvalidArgumentException("LoginHandler::address(): the address already has a login property");
    }

    const auto property = "login=callback:" + name_;

    // A trailing "[...]" after the host holds the properties; "[" at the start or after "/", "@" or ":" is an IPv6 host
    // ("[::1]", "dxlink:wss://[::1]").
    if (value.ends_with(']')) {
        if (const auto open = value.rfind('[');
            open != std::string_view::npos && open > 0 &&
            std::string_view{"/@:"}.find(value[open - 1]) == std::string_view::npos) {
            if (open == value.size() - 2) {
                return std::string{value.substr(0, open + 1)} + property + "]";
            }

            return std::string{value.substr(0, value.size() - 1)} + "," + property + "]";
        }
    }

    return std::string{value} + "[" + property + "]";
}

void LoginHandler::setToken(const AuthToken &token) {
    isolated::auth::IsolatedLoginHandler::setToken(handle_, token.getHandle());
}

DXFCPP_END_NAMESPACE
