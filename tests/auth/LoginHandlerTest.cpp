// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The login handler against a PUBLISHER on the loopback interface that requires a login (`auth=<user>:<password>`):
// no external network. The user, the passwords and the tokens are made up for the tests.

#include <doctest.h>
#include <dxfeed_graal_cpp_api/api.hpp>

#include "../support/TestSupport.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace dxfcpp;
using namespace std::literals;

namespace {

constexpr auto LOGIN_USER = "login-test-user";
constexpr auto LOGIN_PASSWORD = "login-test-password";
constexpr auto LOGIN_SYMBOL = "LOGIN_TEST";
constexpr auto LOGIN_WAIT = 20s;
// How long a test waits to see that no data comes.
constexpr auto NO_DATA_WAIT = 2s;

bool contains(const std::string &text, const std::string &part) {
    return text.find(part) != std::string::npos;
}

AuthToken basicToken(const char *password = LOGIN_PASSWORD) {
    return AuthToken::createBasicToken(LOGIN_USER, password);
}

/// A PUBLISHER on a free loopback port that requires the login of LOGIN_USER with the password.
struct LoginServer {
    std::string port;
    std::shared_ptr<DXEndpoint> endpoint{DXEndpoint::create(DXEndpoint::Role::PUBLISHER)};
    double bid{};

    explicit LoginServer(const std::string &password = LOGIN_PASSWORD,
                         std::string serverPort = std::to_string(test::findFreeLoopbackPort()))
        : port{std::move(serverPort)} {
        // The port of a server that has just been closed may be busy for a moment. By default, the PUBLISHER tries
        // again only after 10 s or more, that is after the wait below.
        endpoint->connect(":" + port + "[bindAddr=127.0.0.1,reconnectDelay=100,auth=" + LOGIN_USER + ":" + password +
                          "]");

        // A FEED refused before the PUBLISHER listens reconnects only after 10-20 s.
        REQUIRE(test::waitUntil([&] {
            return endpoint->getState() == DXEndpoint::State::CONNECTED;
        }));
    }

    ~LoginServer() {
        endpoint->close();
    }

    LoginServer(const LoginServer &) = delete;
    LoginServer &operator=(const LoginServer &) = delete;

    void publish() {
        const auto quote = std::make_shared<Quote>(LOGIN_SYMBOL);

        quote->setBidPrice(++bid);
        endpoint->getPublisher()->publishEvents(quote);
    }

    std::string address() const {
        return "127.0.0.1:" + port + "[reconnectDelay=100]";
    }
};

/// A FEED subscribed to the quotes of LOGIN_SYMBOL.
struct LoginClient {
    // Declared before the subscription, so it outlives the listener.
    std::atomic<std::size_t> quotes{};
    std::shared_ptr<DXEndpoint> endpoint{DXEndpoint::create(DXEndpoint::Role::FEED)};
    std::shared_ptr<DXFeedSubscription> subscription{endpoint->getFeed()->createSubscription(Quote::TYPE)};

    LoginClient() {
        subscription->addEventListener([this](const auto &events) {
            quotes += events.size();
        });
        subscription->addSymbols(std::string{LOGIN_SYMBOL});
    }

    ~LoginClient() {
        endpoint->close();
    }

    LoginClient(const LoginClient &) = delete;
    LoginClient &operator=(const LoginClient &) = delete;

    void connect(const LoginHandler &handler, const LoginServer &server) {
        endpoint->connect(handler.address(server.address()));
    }
};

/// Publishes quotes until the client gets a new one, within the time.
bool dataFlows(LoginServer &server, LoginClient &client, std::chrono::milliseconds within = LOGIN_WAIT) {
    const auto before = client.quotes.load();
    const auto deadline = std::chrono::steady_clock::now() + within;

    while (std::chrono::steady_clock::now() < deadline) {
        server.publish();
        std::this_thread::sleep_for(20ms);

        if (client.quotes.load() > before) {
            return true;
        }
    }

    return false;
}

/// The login requests that a handler got, for the test thread: the requests are kept and answered by the test.
struct Requests {
    std::mutex mutex{};
    std::condition_variable changed{};
    std::deque<std::shared_ptr<LoginRequest>> requests{};
    std::vector<std::string> reasons{};
    std::atomic<std::size_t> calls{};

    LoginHandler::Callback callback() {
        return [this](const std::shared_ptr<LoginRequest> &request, const std::string &reason) {
            {
                std::lock_guard lock{mutex};

                requests.push_back(request);
                reasons.push_back(reason);
            }

            ++calls;
            changed.notify_all();
        };
    }

    /// Waits for the next request.
    std::shared_ptr<LoginRequest> next(std::chrono::milliseconds timeout = LOGIN_WAIT) {
        std::unique_lock lock{mutex};

        if (!changed.wait_for(lock, timeout, [this] {
                return !requests.empty();
            })) {
            return {};
        }

        auto request = std::move(requests.front());

        requests.pop_front();

        return request;
    }

    std::vector<std::string> getReasons() {
        std::lock_guard lock{mutex};

        return reasons;
    }
};

/// No error of the library quotes the password of the tests or the value of its token.
void checkErrorsHaveNoSecrets() {
    const auto value = basicToken().getValue();

    for (const auto &error : ErrorManager::getErrors()) {
        INFO(error.component << ": " << error.message);
        CHECK_FALSE(contains(error.message, LOGIN_PASSWORD));
        CHECK_FALSE(contains(error.message, value));
    }
}

} // namespace

TEST_CASE("LoginHandler: create() rejects an empty function") {
    CHECK_THROWS_AS(LoginHandler::create({}), InvalidArgumentException);
}

TEST_CASE("LoginHandler: the names are unique and valid for the SDK") {
    const auto first = LoginHandler::create([](const auto &, const auto &) {
    });
    const auto second = LoginHandler::create(
        [](const auto &, const auto &) {
        },
        basicToken());

    CHECK(first->getName() != second->getName());

    for (const auto &name : {first->getName(), second->getName()}) {
        INFO(name);
        CHECK(name.starts_with("dxfcpp-login-"));
        CHECK(name.find_first_of(" \t\r\n[](),") == std::string::npos);
    }
}

TEST_CASE("LoginHandler: address() adds the login property of the handler") {
    const auto handler = LoginHandler::create([](const auto &, const auto &) {
    });
    const auto property = "login=callback:" + handler->getName();

    CHECK(handler->address("host:7500") == "host:7500[" + property + "]");
    CHECK(handler->address("host:7500[reconnectDelay=100]") == "host:7500[reconnectDelay=100," + property + "]");
    CHECK(handler->address("host:7500[]") == "host:7500[" + property + "]");
    CHECK(handler->address("[::1]:7500") == "[::1]:7500[" + property + "]");
    CHECK(handler->address("[::1]:7500[tls=true]") == "[::1]:7500[tls=true," + property + "]");
    CHECK(handler->address("dxlink:wss://host/ws") == "dxlink:wss://host/ws[" + property + "]");
    CHECK(handler->address("dxlink:wss://[::1]") == "dxlink:wss://[::1][" + property + "]");
    CHECK(handler->address("dxlink:wss://[::1][]") == "dxlink:wss://[::1][" + property + "]");
    CHECK(handler->address("dxlink:wss://user@[::1]") == "dxlink:wss://user@[::1][" + property + "]");
}

TEST_CASE("LoginHandler: address() rejects what it cannot take and does not quote the address") {
    const auto handler = LoginHandler::create([](const auto &, const auto &) {
    });

    for (const auto *address : {"", " ", "(a:1[login=entitle:secret])(b:2)", "tape:secret.qds", "FILE:x.qds",
                                "host:7500[login=entitle:secret]", "host:7500[LOGIN=entitle:secret]"}) {
        INFO(address);

        try {
            const auto result = handler->address(address);

            FAIL("No exception: " << result);
        } catch (const InvalidArgumentException &e) {
            CHECK_FALSE(contains(e.what(), "secret"));
        }
    }
}

TEST_CASE("LoginHandler: setToken() works without a connection") {
    const auto handler = LoginHandler::create([](const auto &, const auto &) {
    });

    CHECK_NOTHROW(handler->setToken(basicToken()));
    CHECK_NOTHROW(handler->setToken(AuthToken::NULL_TOKEN));
}

TEST_CASE("LoginHandler: a connect to the address of a destroyed handler throws with its name") {
    auto handler = LoginHandler::create([](const auto &, const auto &) {
    });
    const auto name = handler->getName();
    const auto address = handler->address("127.0.0.1:" + std::to_string(test::findFreeLoopbackPort()));
    const auto endpoint = DXEndpoint::create(DXEndpoint::Role::FEED);

    handler.reset();

    try {
        endpoint->connect(address);
        FAIL("No exception");
    } catch (const JavaException &e) {
        CHECK(contains(e.what(), name));
    }

    endpoint->close();
}

TEST_CASE("LoginHandler: the function answers within the call") {
    const test::ErrorManagerGuard errors{};
    LoginServer server{};
    std::mutex mutex{};
    std::vector<std::string> reasons{};
    const auto handler =
        LoginHandler::create([&](const std::shared_ptr<LoginRequest> &request, const std::string &reason) {
            {
                std::lock_guard lock{mutex};

                reasons.push_back(reason);
            }

            request->complete(basicToken());
        });
    LoginClient client{};

    client.connect(*handler, server);

    REQUIRE(dataFlows(server, client));

    std::lock_guard lock{mutex};

    REQUIRE(reasons.size() == 1);
    CHECK(reasons[0].starts_with("LOGIN"));
    checkErrorsHaveNoSecrets();
}

TEST_CASE("LoginHandler: an initial token is sent without a call") {
    LoginServer server{};
    Requests requests{};
    const auto handler = LoginHandler::create(requests.callback(), basicToken());
    LoginClient client{};

    client.connect(*handler, server);

    CHECK(dataFlows(server, client));
    CHECK(requests.calls == 0);
}

TEST_CASE("LoginHandler: a request is answered later from another thread") {
    LoginServer server{};
    Requests requests{};
    const auto handler = LoginHandler::create(requests.callback());
    LoginClient client{};

    client.connect(*handler, server);

    const auto request = requests.next();

    REQUIRE(request);
    CHECK_FALSE(request->isAnswered());
    CHECK(request->getReason().starts_with("LOGIN"));
    CHECK(request->complete(basicToken()));
    CHECK(request->isAnswered());
    // Only the first answer counts.
    CHECK_FALSE(request->complete(basicToken()));
    CHECK_FALSE(request->fail("late"));
    CHECK(dataFlows(server, client));
    CHECK(requests.calls == 1);
}

TEST_CASE("LoginHandler: complete() rejects AuthToken::NULL_TOKEN and leaves the request unanswered") {
    LoginServer server{};
    Requests requests{};
    const auto handler = LoginHandler::create(requests.callback());
    LoginClient client{};

    client.connect(*handler, server);

    const auto request = requests.next();

    REQUIRE(request);
    CHECK_THROWS_AS(request->complete(AuthToken::NULL_TOKEN), InvalidArgumentException);
    CHECK_FALSE(request->isAnswered());
    CHECK(request->complete(basicToken()));
    CHECK(dataFlows(server, client));
}

TEST_CASE("LoginHandler: a rejected token calls the function again; a failed request gets no data") {
    const test::ErrorManagerGuard errors{};
    std::optional<LoginServer> server{std::in_place};
    Requests requests{};
    const auto handler = LoginHandler::create(requests.callback());
    LoginClient client{};

    client.connect(*handler, *server);

    const auto first = requests.next();

    REQUIRE(first);
    CHECK(first->complete(basicToken("wrong-password")));

    const auto second = requests.next();

    REQUIRE(second);
    CHECK_FALSE(second->getReason().empty());
    CHECK(second->getReason() != first->getReason());
    CHECK(second->fail("no token"));
    CHECK(second->isAnswered());
    CHECK_FALSE(dataFlows(*server, client, NO_DATA_WAIT));

    // setToken() and reconnect() let the data flow without a call.
    handler->setToken(basicToken());
    client.endpoint->reconnect();

    CHECK(dataFlows(*server, client));
    CHECK(requests.calls == 2);

    // Without a token, the next connection calls the function. The PUBLISHER of the test drops a FEED of the same
    // process that connects again after a login, so the server is restarted instead of reconnect().
    handler->setToken(AuthToken::NULL_TOKEN);

    const auto port = server->port;

    server.reset();
    server.emplace(LOGIN_PASSWORD, port);

    const auto third = requests.next();

    REQUIRE(third);
    CHECK(third->complete(basicToken()));
    CHECK(dataFlows(*server, client));
    checkErrorsHaveNoSecrets();
}

TEST_CASE("LoginHandler: a token set before a restart of the server is sent without a call") {
    Requests requests{};
    const auto handler = LoginHandler::create(requests.callback(), basicToken());
    LoginClient client{};
    std::string port{};

    {
        LoginServer server{};

        port = server.port;
        client.connect(*handler, server);

        REQUIRE(dataFlows(server, client));
        handler->setToken(basicToken("new-password"));
    }

    LoginServer restarted{"new-password", port};

    CHECK(dataFlows(restarted, client));
    CHECK(requests.calls == 0);
}

TEST_CASE("LoginHandler: a dropped request is failed; setToken() and reconnect() recover") {
    LoginServer server{};
    std::atomic<std::size_t> calls{};
    std::mutex mutex{};
    std::weak_ptr<LoginRequest> dropped{};
    const auto handler = LoginHandler::create([&](const std::shared_ptr<LoginRequest> &request, const auto &) {
        // The request is dropped without an answer.
        std::lock_guard lock{mutex};

        dropped = request;
        ++calls;
    });
    LoginClient client{};

    client.connect(*handler, server);

    REQUIRE(test::waitUntil([&] {
        return calls == 1;
    }));

    // The library keeps no copy of the request, so its destructor has failed it instead of leaving it pending (the SDK
    // logs the failure); the server gets no data through it.
    REQUIRE(test::waitUntil([&] {
        std::lock_guard lock{mutex};

        return dropped.expired();
    }));
    CHECK_FALSE(dataFlows(server, client, NO_DATA_WAIT));

    handler->setToken(basicToken());
    client.endpoint->reconnect();

    CHECK(dataFlows(server, client));
    CHECK(calls == 1);
}

TEST_CASE("LoginHandler: the function is not called after the destructor") {
    LoginServer server{};
    Requests requests{};
    auto handler = LoginHandler::create(requests.callback());
    LoginClient client{};

    client.connect(*handler, server);

    const auto request = requests.next();

    REQUIRE(request);

    handler.reset();

    const auto calls = requests.calls.load();

    // The SDK takes an answer without a connection.
    bool completed = false;

    CHECK_NOTHROW(completed = request->complete(basicToken("wrong-password")));
    CHECK(completed);

    client.endpoint->reconnect();
    std::this_thread::sleep_for(1s);

    CHECK(requests.calls == calls);
    CHECK_FALSE(dataFlows(server, client, NO_DATA_WAIT));
}

TEST_CASE("LoginHandler: the last pointer released by the function does not hang") {
    LoginServer server{};
    std::mutex mutex{};
    std::shared_ptr<LoginHandler> holder{};
    std::promise<void> released{};
    auto releasedFuture = released.get_future();

    holder = LoginHandler::create([&](const std::shared_ptr<LoginRequest> &request, const std::string &) {
        request->complete(basicToken());

        std::shared_ptr<LoginHandler> last{};

        {
            std::lock_guard lock{mutex};

            last = std::move(holder);
        }

        last.reset();
        released.set_value();
    });

    LoginClient client{};

    {
        std::lock_guard lock{mutex};

        client.connect(*holder, server);
    }

    REQUIRE(releasedFuture.wait_for(LOGIN_WAIT) == std::future_status::ready);
    CHECK(dataFlows(server, client));
}

TEST_CASE("LoginHandler: an exception of the function fails the request and goes to ErrorManager") {
    const test::ErrorManagerGuard errors{};
    LoginServer server{};
    std::mutex mutex{};
    std::shared_ptr<LoginRequest> kept{};
    const auto handler = LoginHandler::create([&](const std::shared_ptr<LoginRequest> &request, const std::string &) {
        {
            std::lock_guard lock{mutex};

            kept = request;
        }

        throw std::runtime_error("login test failure");
    });
    LoginClient client{};

    client.connect(*handler, server);

    REQUIRE(test::waitUntil([&] {
        const auto errorList = ErrorManager::getErrors();

        return std::any_of(errorList.begin(), errorList.end(), [](const ErrorInfo &error) {
            return error.component == "LoginHandler" && contains(error.message, "login test failure");
        });
    }));

    {
        std::lock_guard lock{mutex};

        REQUIRE(kept);
        CHECK(kept->isAnswered());
    }

    CHECK_FALSE(dataFlows(server, client, NO_DATA_WAIT));
    checkErrorsHaveNoSecrets();
}

TEST_CASE("LoginHandler: one handler serves two endpoints") {
    LoginServer server{};
    std::atomic<std::size_t> calls{};
    const auto handler = LoginHandler::create([&](const std::shared_ptr<LoginRequest> &request, const std::string &) {
        ++calls;
        request->complete(basicToken());
    });
    LoginClient first{};
    LoginClient second{};

    first.connect(*handler, server);
    REQUIRE(dataFlows(server, first));

    // The token of the completed request is the current token: the second connection sends it without a call.
    second.connect(*handler, server);

    CHECK(dataFlows(server, second));
    CHECK(dataFlows(server, first));
    CHECK(calls == 1);
}

TEST_CASE("LoginHandler: the user and the password of an endpoint still log in") {
    LoginServer server{};
    LoginClient client{};

    client.endpoint->user(LOGIN_USER)->password(LOGIN_PASSWORD);
    client.endpoint->connect(server.address());

    CHECK(dataFlows(server, client));
}
