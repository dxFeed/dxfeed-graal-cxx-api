// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The process ends when main() returns while the Graal threads of the shared C API library (dxfc) are still running.
// c-api-endpoint uses only the C API; c-api-subscription too, with a subscription whose listener has received events.
// two-libraries uses the C API and the C++ library in one process: two Graal isolates
// (C_API.md, "Two instances in one process"), each must work and keep its own system properties. after-shutdown calls
// the C API from a handler of std::atexit that runs after the library has shut down. Each scenario is a separate
// process, and the test fails by its timeout when the process hangs at exit. Usage: <executable> <scenario>.

#include <dxfeed_graal_c_api/api.h>
#include <dxfeed_graal_cpp_api/api.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

using namespace dxfcpp;
using namespace std::literals;

namespace {

std::atomic<int> cApiStateChanges{0};
std::atomic<int> cxxQuotes{0};
std::atomic<int> cApiQuotes{0};

void require(bool condition, const char *reason) {
    if (!condition) {
        throw std::runtime_error(reason);
    }
}

template <typename Condition> bool waitFor(Condition condition) {
    const auto deadline = std::chrono::steady_clock::now() + 10s;

    while (!condition()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }

        std::this_thread::sleep_for(10ms);
    }

    return true;
}

/// A FEED endpoint of the C API that connects to an address without a server: it keeps reconnecting until the process
/// ends. Returns once its state listener has been called.
void startCApiEndpoint() {
    dxfc_dxendpoint_t endpoint{};

    require(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, nullptr, &endpoint) == DXFC_EC_SUCCESS,
            "dxfc_dxendpoint_create2() failed");
    require(dxfc_dxendpoint_add_state_change_listener(endpoint,
                                                      [](dxfc_dxendpoint_state_t, dxfc_dxendpoint_state_t, void *) {
                                                          ++cApiStateChanges;
                                                      }) == DXFC_EC_SUCCESS,
            "dxfc_dxendpoint_add_state_change_listener() failed");
    require(dxfc_dxendpoint_connect(endpoint, "127.0.0.1:1") == DXFC_EC_SUCCESS, "dxfc_dxendpoint_connect() failed");
    require(waitFor([] {
        return cApiStateChanges > 0;
    }),
            "The state listener of the C API was not called");
}

/// A LOCAL_HUB endpoint of the C++ library that delivers a published quote to a listener; returns once it has.
void startCxxEndpoint() {
    auto endpoint = DXEndpoint::create(DXEndpoint::Role::LOCAL_HUB);
    auto subscription = endpoint->getFeed()->createSubscription(Quote::TYPE);

    subscription->addEventListener([](const auto &events) {
        cxxQuotes += static_cast<int>(events.size());
    });
    subscription->addSymbols("C_API_EXIT_TEST"s);
    endpoint->getPublisher()->publishEvents(std::make_shared<Quote>("C_API_EXIT_TEST"));

    require(waitFor([] {
        return cxxQuotes > 0;
    }),
            "The quote of the C++ library was not received");
}

/// A LOCAL_HUB endpoint of the C API with a subscription whose listener has received a published quote. The endpoint,
/// the subscription and the listener stay when the process ends.
int cApiSubscription() {
    dxfc_dxendpoint_t endpoint{};
    dxfc_dxfeed_t feed{};
    dxfc_dxpublisher_t publisher{};
    dxfc_dxfeedsubscription_t subscription{};
    const dxfc_event_type_t eventType = DXFC_ET_QUOTE;
    dxfc_symbol_t symbol{};
    const dxfc_symbol_t *const symbols[1] = {&symbol};
    dxfc_quote_t quote{};
    const dxfc_event_t *const events[1] = {&quote.event};

    symbol.struct_size = sizeof(symbol);
    symbol.kind = DXFC_SK_STRING;
    symbol.string = "C_API_EXIT_TEST";
    dxfc_quote_init(&quote);
    quote.event.event_symbol = "C_API_EXIT_TEST";

    require(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_LOCAL_HUB, nullptr, &endpoint) == DXFC_EC_SUCCESS,
            "dxfc_dxendpoint_create2() failed");
    require(dxfc_dxendpoint_get_feed(endpoint, &feed) == DXFC_EC_SUCCESS, "dxfc_dxendpoint_get_feed() failed");
    require(dxfc_dxendpoint_get_publisher(endpoint, &publisher) == DXFC_EC_SUCCESS,
            "dxfc_dxendpoint_get_publisher() failed");
    require(dxfc_dxfeed_create_subscription(feed, &eventType, 1, &subscription) == DXFC_EC_SUCCESS,
            "dxfc_dxfeed_create_subscription() failed");
    require(dxfc_dxfeedsubscription_add_event_listener(
                subscription,
                [](dxfc_dxfeedsubscription_t, const dxfc_event_t *const *, size_t size, void *) {
                    cApiQuotes += static_cast<int>(size);
                },
                nullptr) == DXFC_EC_SUCCESS,
            "dxfc_dxfeedsubscription_add_event_listener() failed");
    require(dxfc_dxfeedsubscription_add_symbols(subscription, symbols, 1) == DXFC_EC_SUCCESS,
            "dxfc_dxfeedsubscription_add_symbols() failed");
    require(dxfc_dxpublisher_publish_events(publisher, events, 1) == DXFC_EC_SUCCESS,
            "dxfc_dxpublisher_publish_events() failed");
    require(waitFor([] {
        return cApiQuotes > 0;
    }),
            "The quote of the C API was not received");

    return 0;
}

int twoLibraries() {
    const auto key = "dxfc.test.instance";

    require(System::setProperty(key, "cxx"), "System::setProperty() failed");
    require(dxfc_system_set_property(key, "c") == DXFC_EC_SUCCESS, "dxfc_system_set_property() failed");

    char buffer[16]{};

    require(dxfc_system_get_property(key, buffer, sizeof(buffer), nullptr) == DXFC_EC_SUCCESS,
            "dxfc_system_get_property() failed");
    require(std::string_view{buffer} == "c", "The C API does not see its own system property");
    require(System::getProperty(key) == "cxx",
            "The C++ library sees the system property of the C API: the two libraries share one isolate");

    startCxxEndpoint();
    startCApiEndpoint();

    return 0;
}

// Runs after the exit handler of the library (registered later, when the isolate is created), so the library is shut
// down: every function returns DXFC_EC_ILLEGAL_STATE and keeps the last error.
void checkAfterShutdown() {
    if (dxfc_system_set_property("dxfc.test.late", "late") != DXFC_EC_ILLEGAL_STATE ||
        dxfc_get_last_error() != DXFC_EC_ILLEGAL_STATE) {
        std::fputs("Expected DXFC_EC_ILLEGAL_STATE after the shutdown of the library\n", stderr);
        std::fflush(stderr);
        std::_Exit(1);
    }

    std::puts("after-shutdown: DXFC_EC_ILLEGAL_STATE");
    std::fflush(stdout);
}

int afterShutdown() {
    require(std::atexit(checkAfterShutdown) == 0, "std::atexit() failed");
    require(dxfc_system_set_property("dxfc.test.late", "early") == DXFC_EC_SUCCESS,
            "dxfc_system_set_property() failed");

    return 0;
}

} // namespace

int main(int argc, char *argv[]) {
    if (argc != 2) {
        std::fputs("Usage: <executable> c-api-endpoint | c-api-subscription | two-libraries | after-shutdown\n", stderr);

        return 1;
    }

    const std::string_view scenario = argv[1];

    try {
        if (scenario == "c-api-endpoint") {
            startCApiEndpoint();

            return 0;
        }

        if (scenario == "c-api-subscription") {
            return cApiSubscription();
        }

        if (scenario == "two-libraries") {
            return twoLibraries();
        }

        if (scenario == "after-shutdown") {
            return afterShutdown();
        }
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Exception: %s\n", e.what());

        return 1;
    }

    std::fprintf(stderr, "Unknown scenario: %s\n", argv[1]);

    return 1;
}
