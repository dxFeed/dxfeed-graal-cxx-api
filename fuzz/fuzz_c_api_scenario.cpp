// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// A scenario fuzzer of the C API (C_API.md, "How the contract is checked"): the input is a sequence of dxfc_* calls on a
// pool of live, freed, foreign and made-up handles, with random, long and NULL arguments. The target links the shared
// dxfc, as the users of the C API do, and calls only the C API. One process has one isolate; the endpoints have no
// network (the addresses are local or rejected). After every call it checks the contract:
// - the last error of the thread is the code of the call: empty after a success, with a message after a failure;
// - a NULL, freed, foreign or made-up handle gives DXFC_EC_INVALID_ARGUMENT;
// - a closed endpoint answers as the table "Endpoint states" of C_API.md says;
// - the caller buffers follow the rules of dxfc_system_get_property();
// - an invalid event or symbol in an array fails the call; a closed subscription takes no symbols and no listeners;
// - dxfc_dxfeed_get_last_event() keeps the header of the caller, writes nothing past the structure of the library and
//   leaves the event as it was without a subscription;
// - no listener runs after dxfc_dxendpoint_free() or dxfc_dxfeedsubscription_free() has returned (its user_data is
//   deleted then, so ASan finds a late call), an event listener gets complete Quotes, and the error handler gets a
//   complete dxfc_error_info_t.
// A broken rule aborts with a message, so libFuzzer saves the input.
#include <dxfeed_graal_c_api/api.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace {

[[noreturn]] void fail(const char *what, int code) {
    std::fprintf(stderr, "fuzz_c_api_scenario: %s (code %d, last error %d)\n", what, code,
                 static_cast<int>(dxfc_get_last_error()));
    std::abort();
}

void require(bool condition, const char *what, int code = 0) {
    if (!condition) {
        fail(what, code);
    }
}

// The rule of the last error: a success clears it, a failure sets it to the code with a message.
dxfc_error_code_t checked(dxfc_error_code_t code) {
    require(dxfc_get_last_error() == code, "the last error is not the code of the call", code);

    if (code != DXFC_EC_SUCCESS) {
        std::size_t size = 0;

        require(dxfc_get_last_error_message(DXFC_EF_MESSAGE, nullptr, 0, &size) == DXFC_EC_SUCCESS,
                "the size of the message of the last error is not returned", code);
        require(size > 1, "a failure left an empty message", code);
    }

    return code;
}

void expect(dxfc_error_code_t code, dxfc_error_code_t expected, const char *what) {
    if (code != expected) {
        fail(what, code);
    }
}

// The user_data of an endpoint handle: deleted after dxfc_dxendpoint_free() returns, so a listener call after that is a
// heap-use-after-free under ASan.
struct EndpointContext {
    static constexpr std::uint32_t MAGIC = 0x0dfc0dfcU;

    std::uint32_t magic = MAGIC;
    std::atomic<dxfc_dxendpoint_t> handle{nullptr};
};

void checkListenerCall(dxfc_dxendpoint_state_t oldState, dxfc_dxendpoint_state_t newState, void *userData) {
    require(userData != nullptr, "a listener got NULL user_data");
    require(static_cast<const EndpointContext *>(userData)->magic == EndpointContext::MAGIC,
            "a listener got wrong user_data");
    require(oldState >= DXFC_DXENDPOINT_STATE_NOT_CONNECTED && oldState <= DXFC_DXENDPOINT_STATE_CLOSED,
            "a listener got an unknown old state", oldState);
    require(newState >= DXFC_DXENDPOINT_STATE_NOT_CONNECTED && newState <= DXFC_DXENDPOINT_STATE_CLOSED,
            "a listener got an unknown new state", newState);
}

void quietListener(dxfc_dxendpoint_state_t oldState, dxfc_dxendpoint_state_t newState, void *userData) {
    checkListenerCall(oldState, newState, userData);
}

// Calls the library from the callback: the handle may be freed on the fuzzing thread at the same time.
void callingListener(dxfc_dxendpoint_state_t oldState, dxfc_dxendpoint_state_t newState, void *userData) {
    checkListenerCall(oldState, newState, userData);

    dxfc_dxendpoint_state_t state{};
    const auto code = dxfc_dxendpoint_get_state(static_cast<EndpointContext *>(userData)->handle.load(), &state);

    require(code == DXFC_EC_SUCCESS || code == DXFC_EC_INVALID_ARGUMENT, "get_state in a listener failed", code);
}

// The user_data of the event listeners of a subscription: deleted after dxfc_dxfeedsubscription_free() returns, so a
// listener call after that is a heap-use-after-free under ASan.
struct SubscriptionContext {
    static constexpr std::uint32_t MAGIC = 0x5dfc5dfcU;

    std::uint32_t magic = MAGIC;
};

// The events of a call: at least one, each a Quote of the library with a symbol (the fuzzer publishes only Quotes with
// non-empty symbols).
void checkEventCall(dxfc_dxfeedsubscription_t subscription, const dxfc_event_t *const *events, std::size_t size,
                    void *userData) {
    require(subscription != nullptr, "an event listener got a NULL subscription");
    require(userData != nullptr, "an event listener got NULL user_data");
    require(static_cast<const SubscriptionContext *>(userData)->magic == SubscriptionContext::MAGIC,
            "an event listener got wrong user_data");
    require(events != nullptr && size > 0, "an event listener got no events", static_cast<int>(size));

    for (std::size_t i = 0; i < size; i++) {
        const auto *event = events[i];

        require(event != nullptr, "an event listener got a NULL event");
        require(event->event_type == DXFC_ET_QUOTE, "an event listener got an event of another type",
                event->event_type);
        require(event->struct_size == sizeof(dxfc_quote_t), "an event listener got a wrong struct_size",
                static_cast<int>(event->struct_size));
        require(event->event_symbol != nullptr && event->event_symbol[0] != '\0', "an event listener got no symbol");
    }
}

void quietEventListener(dxfc_dxfeedsubscription_t subscription, const dxfc_event_t *const *events, std::size_t size,
                        void *userData) {
    checkEventCall(subscription, events, size, userData);
}

// Adds a listener from the callback: the subscription may be closed or freed on the fuzzing thread at the same time.
void callingEventListener(dxfc_dxfeedsubscription_t subscription, const dxfc_event_t *const *events, std::size_t size,
                          void *userData) {
    checkEventCall(subscription, events, size, userData);

    const auto code = dxfc_dxfeedsubscription_add_event_listener(subscription, quietEventListener, userData);

    require(code == DXFC_EC_SUCCESS || code == DXFC_EC_INVALID_ARGUMENT || code == DXFC_EC_ILLEGAL_STATE,
            "add_event_listener in a listener failed", code);
}

// The user_data of the error handlers.
int handlerUserData{};

void checkErrorInfo(const dxfc_error_info_t *info, void *userData) {
    require(userData == &handlerUserData, "the error handler got foreign user_data");
    require(info != nullptr, "the error handler got NULL");
    require(info->struct_size >= sizeof(dxfc_error_info_t), "the error handler got a short dxfc_error_info_t",
            static_cast<int>(info->struct_size));
    require(info->level >= DXFC_EL_ERROR && info->level <= DXFC_EL_INFO, "the error handler got an unknown level",
            info->level);
    require(info->component != nullptr && info->location != nullptr && info->message != nullptr &&
                info->java_class_name != nullptr && info->java_stack_trace != nullptr,
            "the error handler got a NULL string");
}

void quietHandler(const dxfc_error_info_t *info, void *userData) {
    checkErrorInfo(info, userData);
}

// Fails a call of the library inside the handler. When the handler runs on the thread of a failed call, checked()
// after that call sees whether the failure in the handler changed the last error of the thread.
void callingHandler(const dxfc_error_info_t *info, void *userData) {
    checkErrorInfo(info, userData);
    (void)dxfc_system_set_property(nullptr, nullptr);
}

constexpr std::size_t ENDPOINT_SLOTS = 4;
constexpr std::size_t BUILDER_SLOTS = 2;
constexpr std::size_t FREED_HANDLES = 8;
constexpr std::size_t MAX_CALLS = 64;
constexpr std::size_t SUBSCRIPTION_SLOTS = 4;
constexpr std::size_t MAX_EVENTS = 4;
constexpr std::size_t MAX_SYMBOLS = 4;
constexpr int ROLES = DXFC_DXENDPOINT_ROLE_LOCAL_HUB + 1;

struct EndpointSlot {
    dxfc_dxendpoint_t handle = nullptr;
    EndpointContext *context = nullptr;
    // The feed and the publisher of the handle, once the fuzzer got them: the same handles on every call.
    dxfc_dxfeed_t feed = nullptr;
    dxfc_dxpublisher_t publisher = nullptr;
    // The default endpoint of a role (dxfc_dxendpoint_get_instance2()), -1 for an endpoint of the handle.
    int instanceRole = -1;
    bool closed = false;
    bool connected = false;
};

// The default endpoints live as long as the process, so their state outlives an input.
struct DefaultEndpoint {
    bool closed = false;
    bool connected = false;
};

std::array<EndpointSlot, ENDPOINT_SLOTS> endpoints{};
std::array<dxfc_dxendpoint_builder_t, BUILDER_SLOTS> builders{};
std::array<DefaultEndpoint, ROLES> defaultEndpoints{};

// Handles that were freed: the ids are never reused, so they stay invalid for the whole run.
std::array<dxfc_dxendpoint_t, FREED_HANDLES> freedEndpoints{};
std::array<dxfc_dxendpoint_builder_t, FREED_HANDLES> freedBuilders{};
std::size_t freedEndpointCount = 0;
std::size_t freedBuilderCount = 0;

struct SubscriptionSlot {
    dxfc_dxfeedsubscription_t handle = nullptr;
    SubscriptionContext *context = nullptr;
    bool closed = false;
};

std::array<SubscriptionSlot, SUBSCRIPTION_SLOTS> subscriptions{};

// The feeds and the publishers of the freed endpoint handles, and the freed subscriptions.
std::array<dxfc_dxfeed_t, FREED_HANDLES> freedFeeds{};
std::array<dxfc_dxpublisher_t, FREED_HANDLES> freedPublishers{};
std::array<dxfc_dxfeedsubscription_t, FREED_HANDLES> freedSubscriptions{};
std::size_t freedFeedCount = 0;
std::size_t freedPublisherCount = 0;
std::size_t freedSubscriptionCount = 0;

bool &endpointClosed(EndpointSlot &slot) {
    return slot.instanceRole < 0 ? slot.closed : defaultEndpoints[static_cast<std::size_t>(slot.instanceRole)].closed;
}

bool &endpointConnected(EndpointSlot &slot) {
    return slot.instanceRole < 0 ? slot.connected : defaultEndpoints[static_cast<std::size_t>(slot.instanceRole)].connected;
}

class Input {
    const std::uint8_t *data_;
    const std::uint8_t *end_;

  public:
    Input(const std::uint8_t *data, std::size_t size) : data_{data}, end_{data + size} {
    }

    bool empty() const {
        return data_ == end_;
    }

    std::uint8_t byte() {
        return data_ < end_ ? *data_++ : 0;
    }

    std::uint64_t u64() {
        std::uint64_t value = 0;

        for (int i = 0; i < 8; i++) {
            value = value << 8 | byte();
        }

        return value;
    }

    // A string of up to maxSize bytes; a 0 byte ends it early, so the string is any C string. A first byte of 255 makes
    // a long one: such a short string repeated to 256-16384 bytes, so that a short input reaches the long paths.
    std::string string(std::size_t maxSize) {
        if (data_ == end_ || *data_ != 0xFF) {
            return shortString(maxSize);
        }

        data_++;

        const std::size_t size = 256 * (1 + byte() % 64);
        auto piece = shortString(maxSize);

        if (piece.empty()) {
            piece = "x";
        }

        std::string result;

        result.reserve(size);

        while (result.size() < size) {
            result.append(piece, 0, size - result.size());
        }

        return result;
    }

  private:
    std::string shortString(std::size_t maxSize) {
        std::size_t size = byte() % (maxSize + 1);
        std::string result;

        while (size-- > 0 && data_ < end_) {
            const auto c = static_cast<char>(*data_++);

            if (c == '\0') {
                break;
            }

            result.push_back(c);
        }

        return result;
    }
};

bool isAscii(const std::string &s) {
    for (const auto c : s) {
        if (static_cast<unsigned char>(c) >= 0x80) {
            return false;
        }
    }

    return true;
}

// The keys of the properties of a builder that the endpoint knows; a fuzzed key without "address", so that no endpoint
// connects anywhere.
std::string builderKey(Input &input) {
    static constexpr std::array<const char *, 8> KNOWN_KEYS{
        "dxendpoint.name",       "dxfeed.wildcard.enable",      "dxfeed.aggregationPeriod", "dxendpoint.eventTime",
        "dxendpoint.storeEverything", "dxscheme.nanoTime", "dxscheme.enabled.TimeAndSale", "dxfeed.user",
    };
    const auto choice = input.byte();

    if (choice < 128) {
        return KNOWN_KEYS[choice % KNOWN_KEYS.size()];
    }

    auto key = input.string(40);

    return key.find("ddress") == std::string::npos ? key : std::string{"fuzz.key"};
}

// Local addresses that fail fast, the addresses of web services (rejected by the C API) and malformed ones.
const char *address(Input &input) {
    static constexpr std::array<const char *, 9> ADDRESSES{
        nullptr, "", "127.0.0.1:1", "localhost:1", "http://127.0.0.1:1", "wss://127.0.0.1:1", "(", ":::", "127.0.0.1:x",
    };

    return ADDRESSES[input.byte() % ADDRESSES.size()];
}

dxfc_dxendpoint_state_change_listener listener(Input &input) {
    switch (input.byte() % 3) {
    case 0:
        return quietListener;
    case 1:
        return callingListener;
    default:
        return nullptr;
    }
}

// The values of the enumerations are kept as int and cast in the call: a C caller may pass any value, but in C++ a
// variable of the enumeration type with a value out of its range is undefined behavior (UBSan reports its load).
int role(Input &input) {
    // Mostly LOCAL_HUB (no network), sometimes another role, and values out of the range.
    const auto choice = input.byte();

    if (choice < 160) {
        return DXFC_DXENDPOINT_ROLE_LOCAL_HUB;
    }

    return choice % (ROLES + 3) - 1;
}

bool validRole(int value) {
    return value >= 0 && value < ROLES;
}

template <typename Handle> bool isHandle(Handle handle, std::uintptr_t value) {
    return handle != nullptr && reinterpret_cast<std::uintptr_t>(handle) == value;
}

bool isLiveHandle(std::uintptr_t value) {
    for (const auto &slot : endpoints) {
        if (isHandle(slot.handle, value) || isHandle(slot.feed, value) || isHandle(slot.publisher, value)) {
            return true;
        }
    }

    for (const auto &slot : subscriptions) {
        if (isHandle(slot.handle, value)) {
            return true;
        }
    }

    for (const auto builder : builders) {
        if (builder != nullptr && reinterpret_cast<std::uintptr_t>(builder) == value) {
            return true;
        }
    }

    return false;
}

// A handle that is not live: NULL, freed, of a builder or made up.
template <typename Handle> Handle invalidHandle(Input &input, const std::array<Handle, FREED_HANDLES> &freed,
                                                std::size_t freedCount) {
    switch (input.byte() % 4) {
    case 0:
        return nullptr;
    case 1: {
        // The byte is read in any case, so that the rest of the input means the same in a new process.
        const auto index = input.byte();

        return freedCount > 0 ? freed[index % (freedCount < FREED_HANDLES ? freedCount : FREED_HANDLES)] : nullptr;
    }
    case 2: {
        // A live handle of the other type, passed through a cast.
        if constexpr (std::is_same_v<Handle, dxfc_dxendpoint_t>) {
            const auto builder = builders[input.byte() % BUILDER_SLOTS];

            return builder != nullptr ? reinterpret_cast<Handle>(builder) : nullptr;
        } else {
            const auto endpoint = endpoints[input.byte() % ENDPOINT_SLOTS].handle;

            return endpoint != nullptr ? reinterpret_cast<Handle>(endpoint) : nullptr;
        }
    }
    default: {
        auto value = static_cast<std::uintptr_t>(input.u64());

        return isLiveHandle(value) ? nullptr : reinterpret_cast<Handle>(value);
    }
    }
}

void remember(dxfc_dxendpoint_t handle) {
    freedEndpoints[freedEndpointCount++ % FREED_HANDLES] = handle;
}

void remember(dxfc_dxendpoint_builder_t handle) {
    freedBuilders[freedBuilderCount++ % FREED_HANDLES] = handle;
}

void remember(dxfc_dxfeedsubscription_t handle) {
    freedSubscriptions[freedSubscriptionCount++ % FREED_HANDLES] = handle;
}

// Frees an endpoint handle; its feed and its publisher are released with it.
void freeEndpoint(EndpointSlot &slot) {
    expect(checked(dxfc_dxendpoint_free(slot.handle)), DXFC_EC_SUCCESS, "free of a live endpoint failed");
    remember(slot.handle);

    if (slot.feed != nullptr) {
        freedFeeds[freedFeedCount++ % FREED_HANDLES] = slot.feed;
    }

    if (slot.publisher != nullptr) {
        freedPublishers[freedPublisherCount++ % FREED_HANDLES] = slot.publisher;
    }

    delete slot.context;
    slot = EndpointSlot{};
}

void freeSubscription(SubscriptionSlot &slot) {
    expect(checked(dxfc_dxfeedsubscription_free(slot.handle)), DXFC_EC_SUCCESS, "free of a live subscription failed");
    remember(slot.handle);
    // No listener runs after free has returned: a late call reads the deleted context.
    delete slot.context;
    slot = SubscriptionSlot{};
}

// The feed and the publisher of a live endpoint handle: the same handle on every call, for a closed endpoint too.
dxfc_dxfeed_t feedOf(EndpointSlot &slot) {
    dxfc_dxfeed_t feed = nullptr;

    expect(checked(dxfc_dxendpoint_get_feed(slot.handle, &feed)), DXFC_EC_SUCCESS,
           "get_feed failed on a live endpoint handle");
    require(feed != nullptr && (slot.feed == nullptr || slot.feed == feed), "get_feed returned another handle");
    slot.feed = feed;

    return feed;
}

dxfc_dxpublisher_t publisherOf(EndpointSlot &slot) {
    dxfc_dxpublisher_t publisher = nullptr;

    expect(checked(dxfc_dxendpoint_get_publisher(slot.handle, &publisher)), DXFC_EC_SUCCESS,
           "get_publisher failed on a live endpoint handle");
    require(publisher != nullptr && (slot.publisher == nullptr || slot.publisher == publisher),
            "get_publisher returned another handle");
    slot.publisher = publisher;

    return publisher;
}

void freeBuilder(dxfc_dxendpoint_builder_t &builder) {
    expect(checked(dxfc_dxendpoint_builder_free(builder)), DXFC_EC_SUCCESS, "free of a live builder failed");
    remember(builder);
    builder = nullptr;
}

// Stores a new endpoint handle in the slot, or frees it if the call wrote it but failed.
void adopt(EndpointSlot &slot, dxfc_error_code_t code, dxfc_dxendpoint_t handle, EndpointContext *context,
           int instanceRole) {
    if (code != DXFC_EC_SUCCESS) {
        require(handle == nullptr, "a failed call wrote the endpoint handle", code);
        delete context;

        return;
    }

    require(handle != nullptr, "a successful call wrote no endpoint handle");
    context->handle.store(handle);
    slot.handle = handle;
    slot.context = context;
    slot.instanceRole = instanceRole;
}

// The calls that make endpoint handles. An occupied slot is passed as a NULL out parameter.
void createEndpoint(Input &input, EndpointSlot &slot) {
    const auto kind = input.byte() % 4;
    const auto chosenRole = role(input);
    auto *context = new EndpointContext{};
    dxfc_dxendpoint_t handle = nullptr;
    dxfc_dxendpoint_t *out = slot.handle == nullptr ? &handle : nullptr;
    dxfc_error_code_t code{};
    int instanceRole = -1;

    switch (kind) {
    case 0:
        code = checked(dxfc_dxendpoint_create2(static_cast<dxfc_dxendpoint_role_t>(chosenRole), context, out));
        break;
    case 1:
        code = checked(dxfc_dxendpoint_get_instance2(static_cast<dxfc_dxendpoint_role_t>(chosenRole), context, out));
        instanceRole = chosenRole;
        break;
    case 2: {
        const auto builder = builders[input.byte() % BUILDER_SLOTS];

        if (builder == nullptr) {
            delete context;

            return;
        }

        code = checked(dxfc_dxendpoint_builder_build(builder, context, out));
        break;
    }
    default:
        // The FEED endpoints of create and get_instance; the role chosen above is not used.
        if (input.byte() % 2 == 0) {
            code = checked(dxfc_dxendpoint_create(context, out));
        } else {
            code = checked(dxfc_dxendpoint_get_instance(context, out));
            instanceRole = DXFC_DXENDPOINT_ROLE_FEED;
        }

        break;
    }

    if (out == nullptr) {
        expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL out handle is accepted");
        delete context;

        return;
    }

    // A valid role gives an endpoint; a builder may fail for a reason of Java (its fuzzed properties).
    if (kind == 3 || (kind != 2 && validRole(chosenRole))) {
        expect(code, DXFC_EC_SUCCESS, "an endpoint of a valid role is not created");
    } else if (kind != 2) {
        expect(code, DXFC_EC_INVALID_ARGUMENT, "a role out of the range is accepted");
    }

    adopt(slot, code, handle, context, instanceRole);
}

// The calls on an endpoint handle that is not live: every function returns DXFC_EC_INVALID_ARGUMENT.
void callInvalidEndpoint(Input &input, dxfc_dxendpoint_t handle) {
    dxfc_dxendpoint_state_t state{};
    dxfc_dxendpoint_role_t endpointRole{};
    dxfc_dxfeed_t feed{};
    dxfc_dxpublisher_t publisher{};
    dxfc_error_code_t code{};

    switch (input.byte() % 17) {
    case 0:
        code = dxfc_dxendpoint_close(handle);
        break;
    case 1:
        code = dxfc_dxendpoint_close_and_await_termination(handle);
        break;
    case 2:
        code = dxfc_dxendpoint_get_role(handle, &endpointRole);
        break;
    case 3:
        code = dxfc_dxendpoint_user(handle, "user");
        break;
    case 4:
        code = dxfc_dxendpoint_password(handle, "password");
        break;
    case 5:
        code = dxfc_dxendpoint_connect(handle, "127.0.0.1:1");
        break;
    case 6:
        code = dxfc_dxendpoint_reconnect(handle);
        break;
    case 7:
        code = dxfc_dxendpoint_disconnect(handle);
        break;
    case 8:
        code = dxfc_dxendpoint_disconnect_and_clear(handle);
        break;
    case 9:
        code = dxfc_dxendpoint_await_processed(handle);
        break;
    case 10:
        code = dxfc_dxendpoint_await_not_connected(handle);
        break;
    case 11:
        code = dxfc_dxendpoint_get_state(handle, &state);
        break;
    case 12:
        code = dxfc_dxendpoint_add_state_change_listener(handle, quietListener);
        break;
    case 13:
        code = dxfc_dxendpoint_remove_state_change_listener(handle, quietListener);
        break;
    case 14:
        code = dxfc_dxendpoint_get_feed(handle, &feed);
        break;
    case 15:
        code = dxfc_dxendpoint_get_publisher(handle, &publisher);
        break;
    default:
        code = dxfc_dxendpoint_free(handle);
        break;
    }

    expect(checked(code), DXFC_EC_INVALID_ARGUMENT, "an invalid endpoint handle is accepted");
}

// The calls on a live endpoint handle. A closed endpoint answers by the table "Endpoint states" of C_API.md; an open
// one may fail for a reason of Java (a malformed address), so only the rule of the last error is checked.
void callEndpoint(Input &input, EndpointSlot &slot) {
    const auto handle = slot.handle;
    const bool closed = endpointClosed(slot);
    dxfc_error_code_t code{};
    dxfc_error_code_t closedCode = DXFC_EC_SUCCESS;
    bool nullArgument = false;

    switch (input.byte() % 17) {
    case 0:
        code = checked(dxfc_dxendpoint_close(handle));
        expect(code, DXFC_EC_SUCCESS, "close failed");
        endpointClosed(slot) = true;

        return;
    case 1:
        code = checked(dxfc_dxendpoint_close_and_await_termination(handle));
        expect(code, DXFC_EC_SUCCESS, "close_and_await_termination failed");
        endpointClosed(slot) = true;

        return;
    case 2: {
        dxfc_dxendpoint_role_t endpointRole{};
        nullArgument = input.byte() % 4 == 0;
        code = checked(dxfc_dxendpoint_get_role(handle, nullArgument ? nullptr : &endpointRole));
        require(nullArgument || code != DXFC_EC_SUCCESS || validRole(static_cast<int>(endpointRole)),
                "get_role gave an unknown role", endpointRole);
        break;
    }
    case 3:
    case 4: {
        const auto value = input.string(40);
        nullArgument = input.byte() % 4 == 0;
        const char *argument = nullArgument ? nullptr : value.c_str();

        code = checked(input.byte() % 2 == 0 ? dxfc_dxendpoint_user(handle, argument)
                                             : dxfc_dxendpoint_password(handle, argument));
        closedCode = DXFC_EC_ILLEGAL_STATE;
        break;
    }
    case 5: {
        const char *addressValue = address(input);
        nullArgument = addressValue == nullptr;
        code = checked(dxfc_dxendpoint_connect(handle, addressValue));
        closedCode = DXFC_EC_ILLEGAL_STATE;

        if (!closed && !nullArgument) {
            endpointConnected(slot) = true;
        }

        break;
    }
    case 6:
        code = checked(dxfc_dxendpoint_reconnect(handle));
        closedCode = DXFC_EC_ILLEGAL_STATE;
        break;
    case 7:
        code = checked(dxfc_dxendpoint_disconnect(handle));
        break;
    case 8:
        code = checked(dxfc_dxendpoint_disconnect_and_clear(handle));
        break;
    case 9:
    case 10:
        // A connecting endpoint can wait without end: only one that never connected, or a closed one.
        if (!closed && endpointConnected(slot)) {
            return;
        }

        code = checked(input.byte() % 2 == 0 ? dxfc_dxendpoint_await_processed(handle)
                                             : dxfc_dxendpoint_await_not_connected(handle));
        expect(code, DXFC_EC_SUCCESS, "an await failed");

        return;
    case 11: {
        dxfc_dxendpoint_state_t state{};
        nullArgument = input.byte() % 4 == 0;
        code = checked(dxfc_dxendpoint_get_state(handle, nullArgument ? nullptr : &state));

        if (closed && !nullArgument) {
            expect(code, DXFC_EC_SUCCESS, "get_state of a closed endpoint failed");
            require(state == DXFC_DXENDPOINT_STATE_CLOSED, "a closed endpoint is not CLOSED", state);
        }

        break;
    }
    case 12: {
        const auto added = listener(input);
        nullArgument = added == nullptr;
        code = checked(dxfc_dxendpoint_add_state_change_listener(handle, added));
        closedCode = DXFC_EC_ILLEGAL_STATE;
        break;
    }
    case 13: {
        const auto removed = listener(input);
        nullArgument = removed == nullptr;
        code = checked(dxfc_dxendpoint_remove_state_change_listener(handle, removed));
        break;
    }
    case 14:
    case 15: {
        dxfc_dxfeed_t feed{};
        dxfc_dxpublisher_t publisher{};
        nullArgument = input.byte() % 4 == 0;
        const bool getsFeed = input.byte() % 2 == 0;
        code = checked(getsFeed ? dxfc_dxendpoint_get_feed(handle, nullArgument ? nullptr : &feed)
                                : dxfc_dxendpoint_get_publisher(handle, nullArgument ? nullptr : &publisher));

        if (nullArgument) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL argument is accepted");
        } else {
            // A closed endpoint returns its feed and its publisher too.
            expect(code, DXFC_EC_SUCCESS, "get_feed or get_publisher failed on a live endpoint handle");
            require(getsFeed ? feed != nullptr : publisher != nullptr,
                    "get_feed or get_publisher returned a NULL handle");

            if (getsFeed) {
                require(slot.feed == nullptr || slot.feed == feed, "get_feed returned another handle");
                slot.feed = feed;
            } else {
                require(slot.publisher == nullptr || slot.publisher == publisher,
                        "get_publisher returned another handle");
                slot.publisher = publisher;
            }
        }

        return;
    }
    default:
        freeEndpoint(slot);

        return;
    }

    if (nullArgument) {
        expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL argument is accepted");
    } else if (closed) {
        expect(code, closedCode, "a closed endpoint answers against the table of states");
    }
}

void callBuilder(Input &input, dxfc_dxendpoint_builder_t &builder) {
    dxfc_error_code_t code{};

    switch (input.byte() % 7) {
    case 0: {
        const auto chosenRole = role(input);
        code = checked(dxfc_dxendpoint_builder_with_role(builder, static_cast<dxfc_dxendpoint_role_t>(chosenRole)));

        if (!validRole(chosenRole)) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "a role out of the range is accepted");
        }

        break;
    }
    case 1: {
        const auto name = input.string(40);
        const bool nullName = input.byte() % 4 == 0;
        code = checked(dxfc_dxendpoint_builder_with_name(builder, nullName ? nullptr : name.c_str()));

        if (nullName) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL name is accepted");
        }

        break;
    }
    case 2: {
        const auto key = builderKey(input);
        const auto value = input.string(40);
        const auto nulls = input.byte() % 8;
        code = checked(dxfc_dxendpoint_builder_with_property(builder, nulls == 0 ? nullptr : key.c_str(),
                                                             nulls == 1 ? nullptr : value.c_str()));

        if (nulls < 2) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL key or value is accepted");
        }

        break;
    }
    case 3: {
        // Up to 4 pairs; a pair, its key or its value may be NULL; the array may be NULL.
        const std::size_t size = input.byte() % 5;
        std::vector<std::string> strings{};
        std::vector<dxfc_dxendpoint_property_t> pairs(size);
        std::vector<const dxfc_dxendpoint_property_t *> pointers(size);
        bool hasNull = false;

        strings.reserve(size * 2);

        for (std::size_t i = 0; i < size; i++) {
            strings.push_back(builderKey(input));
            strings.push_back(input.string(40));
            const auto nulls = input.byte() % 16;

            pairs[i] = {nulls == 0 ? nullptr : strings[i * 2].c_str(), nulls == 1 ? nullptr : strings[i * 2 + 1].c_str()};
            pointers[i] = nulls == 2 ? nullptr : &pairs[i];
            hasNull = hasNull || nulls < 3;
        }

        const bool nullArray = input.byte() % 8 == 0;
        const std::size_t passedSize = nullArray ? std::size_t{input.byte()} % 3 : size;
        code = checked(dxfc_dxendpoint_builder_with_properties(builder, nullArray ? nullptr : pointers.data(),
                                                               passedSize));

        if (nullArray ? passedSize > 0 : hasNull) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL pair is accepted");
        }

        break;
    }
    case 4: {
        const auto key = builderKey(input);
        int supports = -1;
        const auto nulls = input.byte() % 8;
        code = checked(dxfc_dxendpoint_builder_supports_property(builder, nulls == 0 ? nullptr : key.c_str(),
                                                                 nulls == 1 ? nullptr : &supports));

        if (nulls < 2) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL argument is accepted");
        } else if (code == DXFC_EC_SUCCESS) {
            require(supports == 0 || supports == 1, "supports_property wrote neither 0 nor 1", supports);
        }

        break;
    }
    case 5: {
        dxfc_dxendpoint_state_t state{};
        // A builder passed as an endpoint.
        code = checked(dxfc_dxendpoint_get_state(reinterpret_cast<dxfc_dxendpoint_t>(builder), &state));
        expect(code, DXFC_EC_INVALID_ARGUMENT, "a builder handle is accepted as an endpoint");

        break;
    }
    default:
        freeBuilder(builder);

        break;
    }
}

void callInvalidBuilder(Input &input, dxfc_dxendpoint_builder_t handle) {
    dxfc_dxendpoint_t endpoint = nullptr;
    int supports = 0;
    const dxfc_dxendpoint_property_t pair{"dxendpoint.name", "name"};
    const dxfc_dxendpoint_property_t *pairs[]{&pair};
    dxfc_error_code_t code{};

    switch (input.byte() % 7) {
    case 0:
        code = dxfc_dxendpoint_builder_with_role(handle, DXFC_DXENDPOINT_ROLE_LOCAL_HUB);
        break;
    case 1:
        code = dxfc_dxendpoint_builder_with_name(handle, "name");
        break;
    case 2:
        code = dxfc_dxendpoint_builder_with_property(handle, "dxendpoint.name", "name");
        break;
    case 3:
        code = dxfc_dxendpoint_builder_with_properties(handle, pairs, 1);
        break;
    case 4:
        code = dxfc_dxendpoint_builder_supports_property(handle, "dxendpoint.name", &supports);
        break;
    case 5:
        code = dxfc_dxendpoint_builder_build(handle, nullptr, &endpoint);
        require(endpoint == nullptr, "build with an invalid builder wrote a handle");
        break;
    default:
        code = dxfc_dxendpoint_builder_free(handle);
        break;
    }

    expect(checked(code), DXFC_EC_INVALID_ARGUMENT, "an invalid builder handle is accepted");
}

// The rules of a caller buffer: a value that fits is written with its NUL; a short buffer is not changed and gets
// DXFC_EC_BUFFER_TOO_SMALL with the required size; NULL with the size 0 is a query of the size.
void checkBuffer(dxfc_error_code_t code, const char *buffer, std::size_t bufferSize, bool nullBuffer,
                 bool nullRequiredSize, std::size_t requiredSize, const std::vector<char> &before) {
    if (nullBuffer && bufferSize != 0) {
        expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL buffer of a non-zero size is accepted");

        return;
    }

    if (nullBuffer && nullRequiredSize) {
        expect(code, DXFC_EC_INVALID_ARGUMENT, "a size query without required_size is accepted");

        return;
    }

    if (code == DXFC_EC_BUFFER_TOO_SMALL) {
        require(!nullBuffer, "a size query returned BUFFER_TOO_SMALL");
        require(std::memcmp(before.data(), buffer, bufferSize) == 0, "a short buffer was changed");
        require(nullRequiredSize || requiredSize > bufferSize, "BUFFER_TOO_SMALL with a size that fits",
                static_cast<int>(requiredSize));

        return;
    }

    if (code == DXFC_EC_SUCCESS && !nullBuffer) {
        const auto length = strnlen(buffer, bufferSize);

        require(length < bufferSize, "the value is not terminated in the buffer");
        require(nullRequiredSize || requiredSize == length + 1, "the required size is not the length of the value",
                static_cast<int>(requiredSize));
    }
}

void callSystemProperty(Input &input) {
    // Only the keys of the fuzzer are set: a property of the library or of Java could make an endpoint connect.
    const auto key = "dxfc.fuzz." + input.string(16);
    const auto value = input.string(40);
    const auto nulls = input.byte() % 8;

    if (input.byte() % 2 == 0) {
        const auto code = checked(dxfc_system_set_property(nulls == 0 ? nullptr : key.c_str(),
                                                           nulls == 1 ? nullptr : value.c_str()));

        if (nulls < 2) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL key or value is accepted");

            return;
        }

        if (code != DXFC_EC_SUCCESS || !isAscii(key) || !isAscii(value)) {
            return;
        }

        // An ASCII value reads back as it was set.
        std::size_t requiredSize = 0;
        std::vector<char> buffer(value.size() + 1);

        expect(checked(dxfc_system_get_property(key.c_str(), buffer.data(), buffer.size(), &requiredSize)),
               DXFC_EC_SUCCESS, "get_property of a set property failed");
        require(requiredSize == value.size() + 1 && value == buffer.data(), "a property reads back changed");

        return;
    }

    const std::size_t bufferSize = input.byte() % 48;
    const bool nullBuffer = input.byte() % 4 == 0;
    const bool nullRequiredSize = input.byte() % 4 == 0;
    std::vector<char> buffer(bufferSize + 1, '\x5a');
    const std::vector<char> before = buffer;
    std::size_t requiredSize = 0;
    const auto code = checked(dxfc_system_get_property(nulls == 0 ? nullptr : key.c_str(),
                                                       nullBuffer ? nullptr : buffer.data(), bufferSize,
                                                       nullRequiredSize ? nullptr : &requiredSize));

    if (nulls == 0) {
        expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL key is accepted");

        return;
    }

    checkBuffer(code, buffer.data(), bufferSize, nullBuffer, nullRequiredSize, requiredSize, before);
    require(buffer[bufferSize] == '\x5a', "the value is written past the buffer");
}

// The functions of the last error never change it, even when they fail.
void callLastError(Input &input) {
    const auto lastError = dxfc_get_last_error();

    switch (input.byte() % 3) {
    case 0: {
        const int field = input.byte() % 7 - 1;
        const std::size_t bufferSize = input.byte() % 48;
        const bool nullBuffer = input.byte() % 4 == 0;
        const bool nullRequiredSize = input.byte() % 4 == 0;
        std::vector<char> buffer(bufferSize + 1, '\x5a');
        const std::vector<char> before = buffer;
        std::size_t requiredSize = 0;
        const auto code = dxfc_get_last_error_message(static_cast<dxfc_error_field_t>(field),
                                                      nullBuffer ? nullptr : buffer.data(), bufferSize,
                                                      nullRequiredSize ? nullptr : &requiredSize);

        require(dxfc_get_last_error() == lastError, "get_last_error_message changed the last error", code);

        if (field < static_cast<int>(DXFC_EF_MESSAGE) || field > static_cast<int>(DXFC_EF_JAVA_STACK_TRACE)) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "an unknown field is accepted");
        } else {
            checkBuffer(code, buffer.data(), bufferSize, nullBuffer, nullRequiredSize, requiredSize, before);
        }

        require(buffer[bufferSize] == '\x5a', "the message is written past the buffer");

        break;
    }
    case 1:
        dxfc_clear_last_error();
        require(dxfc_get_last_error() == DXFC_EC_SUCCESS, "clear_last_error left an error");

        break;
    default: {
        const auto choice = input.byte() % 3;
        const auto handler = choice == 0 ? quietHandler : choice == 1 ? callingHandler : nullptr;

        expect(checked(dxfc_set_error_handler(handler, &handlerUserData)), DXFC_EC_SUCCESS,
               "set_error_handler failed");

        break;
    }
    }
}

// The verdict of the C API on an argument, as far as the fuzzer knows it: a non-ASCII string is decided by the UTF-8
// check of the library.
enum class Verdict { VALID, INVALID, UNKNOWN };

Verdict combine(Verdict a, Verdict b) {
    if (a == Verdict::INVALID || b == Verdict::INVALID) {
        return Verdict::INVALID;
    }

    return a == Verdict::UNKNOWN || b == Verdict::UNKNOWN ? Verdict::UNKNOWN : Verdict::VALID;
}

Verdict stringVerdict(const std::string &value, bool allowEmpty) {
    if (value.empty() && !allowEmpty) {
        return Verdict::INVALID;
    }

    return isAscii(value) ? Verdict::VALID : Verdict::UNKNOWN;
}

// Mostly one of a few symbols, so that the published events reach the subscriptions; sometimes any string.
std::string symbolString(Input &input) {
    static constexpr std::array<const char *, 3> SYMBOLS{"AAPL", "IBM", "MSFT"};
    const auto choice = input.byte();

    return choice < 192 ? std::string{SYMBOLS[choice % SYMBOLS.size()]} : input.string(16);
}

// Up to 3 types of events, mostly Quote, sometimes an unknown value; the array may be NULL or empty.
struct EventTypes {
    std::array<dxfc_event_type_t, 3> values{};
    std::size_t size = 0;
    bool null = false;
    bool valid = false;

    const dxfc_event_type_t *data() const {
        return null ? nullptr : values.data();
    }
};

EventTypes eventTypes(Input &input) {
    EventTypes result{};
    const auto choice = input.byte();

    result.size = choice % 4;
    result.null = choice >= 224;
    result.valid = !result.null && result.size > 0;

    for (std::size_t i = 0; i < result.size; i++) {
        const auto value = input.byte();

        result.values[i] = value < 192 ? DXFC_ET_QUOTE : static_cast<dxfc_event_type_t>(value % 4) - 1;
        result.valid = result.valid && result.values[i] == DXFC_ET_QUOTE;
    }

    return result;
}

// A Quote in a structure of a newer version than the one of the library: a struct_size up to it stays in the memory of
// the event, and the tail shows whether the library wrote past its own structure.
struct LargeQuote {
    dxfc_quote_t quote;
    std::uint64_t tail;
};

constexpr std::uint64_t TAIL = 0x7a17a17a17a17a17ULL;

// An event of an argument. It is filled in place and never moved: the event points to its own symbol.
struct RandomEvent {
    LargeQuote storage{};
    std::string symbol;
    bool null = false;

    dxfc_event_t *pointer() {
        return null ? nullptr : &storage.quote.event;
    }

    // Publishing takes a struct_size up to the one of the library, a last event any from the first version on. The
    // first version of dxfc_quote_t is the one of the library.
    Verdict verdict(bool lastEvent) const {
        const auto &event = storage.quote.event;

        if (null || event.event_type != DXFC_ET_QUOTE || event.struct_size < sizeof(dxfc_quote_t) ||
            (!lastEvent && event.struct_size > sizeof(dxfc_quote_t)) || event.event_symbol == nullptr) {
            return Verdict::INVALID;
        }

        return stringVerdict(symbol, false);
    }
};

// Mostly a valid Quote; sometimes NULL, a wrong struct_size or type, a NULL symbol, or a symbol of any bytes.
void randomEvent(Input &input, RandomEvent &result) {
    const auto kind = input.byte() % 8;

    if (kind == 0) {
        result.null = true;

        return;
    }

    auto &quote = result.storage.quote;

    dxfc_quote_init(&quote);
    result.storage.tail = TAIL;

    if (kind == 1) {
        switch (input.byte() % 4) {
        case 0:
            quote.event.struct_size = sizeof(dxfc_event_t);
            break;
        case 1:
            quote.event.struct_size = sizeof(dxfc_quote_t) - sizeof(double);
            break;
        case 2:
            quote.event.struct_size = sizeof(LargeQuote);
            break;
        default:
            quote.event.struct_size = std::size_t{input.byte()} * 4;
            break;
        }
    } else if (kind == 2) {
        quote.event.event_type = static_cast<dxfc_event_type_t>(input.byte() % 4) - 1;
    }

    if (kind == 3) {
        quote.event.event_symbol = nullptr;
    } else {
        result.symbol = symbolString(input);
        quote.event.event_symbol = result.symbol.c_str();
    }

    quote.bid_price = input.byte();
}

// A symbol of an argument, filled in place: a string symbol points to its own string.
struct RandomSymbol {
    dxfc_symbol_t symbol{};
    std::string string;
    bool null = false;
    Verdict verdict = Verdict::VALID;

    const dxfc_symbol_t *pointer() const {
        return null ? nullptr : &symbol;
    }
};

// Mostly a string symbol; sometimes NULL, the wildcard, an unknown kind, a wrong struct_size or a NULL string.
void randomSymbol(Input &input, RandomSymbol &result) {
    const auto kind = input.byte() % 8;

    result.symbol.struct_size = sizeof(dxfc_symbol_t);
    result.symbol.kind = DXFC_SK_STRING;

    switch (kind) {
    case 0:
        result.null = true;
        result.verdict = Verdict::INVALID;

        return;
    case 1:
        result.symbol.kind = DXFC_SK_WILDCARD;

        return;
    case 2:
        result.symbol.kind = static_cast<dxfc_symbol_kind_t>(input.byte() % 8) + 3;
        result.verdict = Verdict::INVALID;

        return;
    case 3:
        result.symbol.struct_size = input.byte() % (2 * sizeof(dxfc_symbol_t));
        break;
    case 4:
        result.symbol.string = nullptr;
        result.verdict = Verdict::INVALID;

        return;
    default:
        break;
    }

    result.string = symbolString(input);
    result.symbol.string = result.string.c_str();
    // The first version of dxfc_symbol_t is the one of the library. An empty string is a valid symbol.
    result.verdict =
        result.symbol.struct_size == sizeof(dxfc_symbol_t) ? stringVerdict(result.string, true) : Verdict::INVALID;
}

dxfc_dxfeedsubscription_event_listener eventListener(Input &input) {
    switch (input.byte() % 3) {
    case 0:
        return quietEventListener;
    case 1:
        return callingEventListener;
    default:
        return nullptr;
    }
}

// Stores a new subscription handle in the slot, or checks that a failed call wrote none.
void adopt(SubscriptionSlot &slot, dxfc_error_code_t code, dxfc_dxfeedsubscription_t handle) {
    if (code != DXFC_EC_SUCCESS) {
        require(handle == nullptr, "a failed call wrote the subscription handle", code);

        return;
    }

    require(handle != nullptr, "a successful call wrote no subscription handle");
    slot.handle = handle;
    slot.context = new SubscriptionContext{};
    slot.closed = false;
}

// The last event of a random event: an invalid one fails and stays; a closed endpoint and a symbol without a
// subscription leave the event as it was; a filled event keeps the header of the caller, and nothing past the
// structure of the library is written.
void callLastEvent(Input &input, dxfc_dxfeed_t feed, bool closed, bool ifSubscribed) {
    RandomEvent event{};

    randomEvent(input, event);

    const bool nullFlag = ifSubscribed && input.byte() % 8 == 0;
    std::array<unsigned char, sizeof(LargeQuote)> before{};
    int subscribed = -1;

    std::memcpy(before.data(), &event.storage, sizeof(LargeQuote));

    const auto code = checked(
        ifSubscribed ? dxfc_dxfeed_get_last_event_if_subscribed(feed, event.pointer(), nullFlag ? nullptr : &subscribed)
                     : dxfc_dxfeed_get_last_event(feed, event.pointer()));
    const bool unchanged = std::memcmp(before.data(), &event.storage, sizeof(LargeQuote)) == 0;
    const auto verdict = nullFlag ? Verdict::INVALID : event.verdict(true);

    if (verdict == Verdict::INVALID) {
        expect(code, DXFC_EC_INVALID_ARGUMENT, "an invalid argument of get_last_event is accepted");
    } else if (verdict == Verdict::VALID) {
        expect(code, DXFC_EC_SUCCESS, "get_last_event failed");
    }

    if (code != DXFC_EC_SUCCESS) {
        require(unchanged, "a failed get_last_event changed the event", code);
        require(subscribed == -1, "a failed get_last_event_if_subscribed wrote the flag", code);

        return;
    }

    const auto &header = event.storage.quote.event;
    dxfc_event_t headerBefore{};

    std::memcpy(&headerBefore, before.data(), sizeof(dxfc_event_t));
    require(header.struct_size == headerBefore.struct_size && header.event_type == headerBefore.event_type &&
                header.event_symbol == headerBefore.event_symbol,
            "get_last_event changed the header of the event");
    require(event.storage.tail == TAIL, "get_last_event wrote past the structure of the library");

    if (closed) {
        require(unchanged, "get_last_event of a closed endpoint changed the event");
    }

    // The plain call has no flag: a changed event needs a subscription, which only this thread changes.
    if (!ifSubscribed && !unchanged) {
        LargeQuote probe{};
        int probeSubscribed = -1;

        std::memcpy(&probe, before.data(), sizeof(LargeQuote));
        expect(checked(dxfc_dxfeed_get_last_event_if_subscribed(feed, &probe.quote.event, &probeSubscribed)),
               DXFC_EC_SUCCESS, "get_last_event_if_subscribed failed after get_last_event");
        require(probeSubscribed == 1, "get_last_event changed an event without a subscription");
    }

    if (ifSubscribed) {
        require(subscribed == 0 || subscribed == 1, "get_last_event_if_subscribed wrote neither 0 nor 1", subscribed);
        require(subscribed == 1 || unchanged, "get_last_event_if_subscribed changed an event without a subscription");
        require(!closed || subscribed == 0, "the feed of a closed endpoint has a subscription");
    }
}

// The calls on the feed of a live endpoint handle. The feed of a closed endpoint creates and attaches no subscriptions
// (C_API.md, "Endpoint states").
void callFeed(Input &input) {
    auto &slot = endpoints[input.byte() % ENDPOINT_SLOTS];

    if (slot.handle == nullptr) {
        return;
    }

    const auto feed = feedOf(slot);
    const bool closed = endpointClosed(slot);

    switch (input.byte() % 5) {
    case 0: {
        auto &subscription = subscriptions[input.byte() % SUBSCRIPTION_SLOTS];
        const auto types = eventTypes(input);
        dxfc_dxfeedsubscription_t handle = nullptr;
        // An occupied slot is passed as a NULL out parameter.
        auto *out = subscription.handle == nullptr ? &handle : nullptr;
        const auto code = checked(dxfc_dxfeed_create_subscription(feed, types.data(), types.size, out));

        if (!types.valid || out == nullptr) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "an invalid argument of create_subscription is accepted");
        } else {
            expect(code, closed ? DXFC_EC_ILLEGAL_STATE : DXFC_EC_SUCCESS,
                   "create_subscription answers against the table of states");
        }

        if (out != nullptr) {
            adopt(subscription, code, handle);
        }

        break;
    }
    case 1:
    case 2: {
        auto &subscription = subscriptions[input.byte() % SUBSCRIPTION_SLOTS];

        if (subscription.handle == nullptr) {
            break;
        }

        if (input.byte() % 2 == 0) {
            expect(checked(dxfc_dxfeed_attach_subscription(feed, subscription.handle)),
                   closed || subscription.closed ? DXFC_EC_ILLEGAL_STATE : DXFC_EC_SUCCESS,
                   "attach_subscription answers against the table of states");
        } else {
            expect(checked(dxfc_dxfeed_detach_subscription(feed, subscription.handle)), DXFC_EC_SUCCESS,
                   "detach_subscription failed");
        }

        break;
    }
    default:
        callLastEvent(input, feed, closed, input.byte() % 2 == 0);

        break;
    }
}

// Publishes up to 4 random events through the publisher of a live endpoint handle: all are checked before any is
// published, and a closed endpoint returns DXFC_EC_ILLEGAL_STATE.
void callPublisher(Input &input) {
    auto &slot = endpoints[input.byte() % ENDPOINT_SLOTS];

    if (slot.handle == nullptr) {
        return;
    }

    const std::size_t size = input.byte() % (MAX_EVENTS + 1);
    const bool nullArray = input.byte() % 8 == 0;
    std::array<RandomEvent, MAX_EVENTS> events{};
    std::array<const dxfc_event_t *, MAX_EVENTS> pointers{};
    auto verdict = nullArray && size > 0 ? Verdict::INVALID : Verdict::VALID;

    for (std::size_t i = 0; i < size; i++) {
        randomEvent(input, events[i]);
        pointers[i] = events[i].pointer();
        verdict = combine(verdict, events[i].verdict(false));
    }

    const auto code =
        checked(dxfc_dxpublisher_publish_events(publisherOf(slot), nullArray ? nullptr : pointers.data(), size));

    if (verdict == Verdict::INVALID) {
        expect(code, DXFC_EC_INVALID_ARGUMENT, "an invalid event is published");
    } else if (verdict == Verdict::VALID) {
        expect(code, endpointClosed(slot) ? DXFC_EC_ILLEGAL_STATE : DXFC_EC_SUCCESS,
               "publish_events answers against the table of states");
    }
}

// Adds or removes up to 4 random symbols: all are checked before any is used, and a closed subscription takes no new
// symbols.
void callSymbols(Input &input, SubscriptionSlot &slot, bool add) {
    const std::size_t size = input.byte() % (MAX_SYMBOLS + 1);
    const bool nullArray = input.byte() % 8 == 0;
    std::array<RandomSymbol, MAX_SYMBOLS> symbols{};
    std::array<const dxfc_symbol_t *, MAX_SYMBOLS> pointers{};
    auto verdict = nullArray && size > 0 ? Verdict::INVALID : Verdict::VALID;

    for (std::size_t i = 0; i < size; i++) {
        randomSymbol(input, symbols[i]);
        pointers[i] = symbols[i].pointer();
        verdict = combine(verdict, symbols[i].verdict);
    }

    const auto *array = nullArray ? nullptr : pointers.data();
    const auto code = checked(add ? dxfc_dxfeedsubscription_add_symbols(slot.handle, array, size)
                                  : dxfc_dxfeedsubscription_remove_symbols(slot.handle, array, size));

    if (verdict == Verdict::INVALID) {
        expect(code, DXFC_EC_INVALID_ARGUMENT, "an invalid symbol is accepted");
    } else if (verdict == Verdict::VALID) {
        expect(code, add && slot.closed ? DXFC_EC_ILLEGAL_STATE : DXFC_EC_SUCCESS,
               "add_symbols or remove_symbols answers against the table of states");
    }
}

// The calls on a subscription slot: an empty slot gets a detached subscription; a live one takes symbols and
// listeners, is closed or freed.
void callSubscription(Input &input) {
    auto &slot = subscriptions[input.byte() % SUBSCRIPTION_SLOTS];

    if (slot.handle == nullptr) {
        const auto types = eventTypes(input);
        const bool nullOut = input.byte() % 8 == 0;
        dxfc_dxfeedsubscription_t handle = nullptr;
        const auto code =
            checked(dxfc_dxfeedsubscription_create(types.data(), types.size, nullOut ? nullptr : &handle));

        expect(code, types.valid && !nullOut ? DXFC_EC_SUCCESS : DXFC_EC_INVALID_ARGUMENT,
               "dxfeedsubscription_create answers against its arguments");

        if (!nullOut) {
            adopt(slot, code, handle);
        }

        return;
    }

    switch (input.byte() % 6) {
    case 0:
    case 1:
        callSymbols(input, slot, input.byte() % 2 == 0);

        break;
    case 2: {
        const auto added = eventListener(input);

        expect(checked(dxfc_dxfeedsubscription_add_event_listener(slot.handle, added, slot.context)),
               added == nullptr ? DXFC_EC_INVALID_ARGUMENT
               : slot.closed    ? DXFC_EC_ILLEGAL_STATE
                                : DXFC_EC_SUCCESS,
               "add_event_listener answers against the table of states");

        break;
    }
    case 3: {
        const auto removed = eventListener(input);

        expect(checked(dxfc_dxfeedsubscription_remove_event_listener(slot.handle, removed, slot.context)),
               removed == nullptr ? DXFC_EC_INVALID_ARGUMENT : DXFC_EC_SUCCESS, "remove_event_listener failed");

        break;
    }
    case 4:
        expect(checked(dxfc_dxfeedsubscription_close(slot.handle)), DXFC_EC_SUCCESS, "close of a subscription failed");
        slot.closed = true;

        break;
    default:
        freeSubscription(slot);

        break;
    }
}

// The calls on a feed, a publisher or a subscription handle that is not live: every function returns
// DXFC_EC_INVALID_ARGUMENT and writes nothing.
void callInvalidFeedHandle(Input &input) {
    auto quote = []() {
        dxfc_quote_t result;

        dxfc_quote_init(&result);
        result.event.event_symbol = "AAPL";

        return result;
    }();
    const dxfc_event_t *const events[1]{&quote.event};
    const dxfc_symbol_t symbol{sizeof(dxfc_symbol_t), DXFC_SK_STRING, "AAPL"};
    const dxfc_symbol_t *const symbols[1]{&symbol};
    const dxfc_event_type_t type = DXFC_ET_QUOTE;
    dxfc_dxfeedsubscription_t created = nullptr;
    int subscribed = -1;
    dxfc_error_code_t code{};

    switch (input.byte() % 3) {
    case 0: {
        const auto feed = invalidHandle(input, freedFeeds, freedFeedCount);
        const auto live = subscriptions[0].handle;

        switch (input.byte() % 5) {
        case 0:
            code = dxfc_dxfeed_create_subscription(feed, &type, 1, &created);
            break;
        case 1:
            code = dxfc_dxfeed_attach_subscription(feed, live);
            break;
        case 2:
            code = dxfc_dxfeed_detach_subscription(feed, live);
            break;
        case 3:
            code = dxfc_dxfeed_get_last_event(feed, &quote.event);
            break;
        default:
            code = dxfc_dxfeed_get_last_event_if_subscribed(feed, &quote.event, &subscribed);
            break;
        }

        break;
    }
    case 1:
        code = dxfc_dxpublisher_publish_events(invalidHandle(input, freedPublishers, freedPublisherCount), events, 1);

        break;
    default: {
        const auto subscription = invalidHandle(input, freedSubscriptions, freedSubscriptionCount);

        switch (input.byte() % 7) {
        case 0:
            code = dxfc_dxfeedsubscription_add_symbols(subscription, symbols, 1);
            break;
        case 1:
            code = dxfc_dxfeedsubscription_remove_symbols(subscription, symbols, 1);
            break;
        case 2:
            code = dxfc_dxfeedsubscription_add_event_listener(subscription, quietEventListener, nullptr);
            break;
        case 3:
            code = dxfc_dxfeedsubscription_remove_event_listener(subscription, quietEventListener, nullptr);
            break;
        case 4:
            code = dxfc_dxfeedsubscription_close(subscription);
            break;
        case 5:
            code = dxfc_dxfeedsubscription_free(subscription);
            break;
        default: {
            // A live feed with an invalid subscription.
            auto &slot = endpoints[0];

            if (slot.handle == nullptr) {
                return;
            }

            const auto feed = feedOf(slot);

            code = input.byte() % 2 == 0 ? dxfc_dxfeed_attach_subscription(feed, subscription)
                                         : dxfc_dxfeed_detach_subscription(feed, subscription);
            break;
        }
        }

        break;
    }
    }

    expect(checked(code), DXFC_EC_INVALID_ARGUMENT, "an invalid feed, publisher or subscription handle is accepted");
    require(created == nullptr && subscribed == -1, "a call with an invalid handle wrote its out parameter");
    require(std::isnan(quote.bid_price), "a call with an invalid handle changed the event");
}

// An input is a sequence of calls: the first byte of a call chooses its kind below, the next bytes choose the slot, the
// function and the arguments, in the order the functions above read them (a missing byte reads as 0). The seeds in
// corpus/c_api_scenario follow this order: a change of the numbering or of the order of the reads changes what they
// call, so update them together.
void call(Input &input) {
    switch (input.byte() % 14) {
    case 0:
        callSystemProperty(input);

        break;
    case 1:
        callLastError(input);

        break;
    case 2: {
        auto &builder = builders[input.byte() % BUILDER_SLOTS];

        if (builder != nullptr) {
            callBuilder(input, builder);

            break;
        }

        const bool nullOut = input.byte() % 8 == 0;
        const auto code = checked(dxfc_dxendpoint_new_builder(nullOut ? nullptr : &builder));

        if (nullOut) {
            expect(code, DXFC_EC_INVALID_ARGUMENT, "a NULL out builder is accepted");
        } else {
            expect(code, DXFC_EC_SUCCESS, "new_builder failed");
            require(builder != nullptr, "new_builder wrote no handle");
        }

        break;
    }
    case 3:
        callInvalidBuilder(input, invalidHandle(input, freedBuilders, freedBuilderCount));

        break;
    case 4:
    case 5:
        createEndpoint(input, endpoints[input.byte() % ENDPOINT_SLOTS]);

        break;
    case 6:
        callInvalidEndpoint(input, invalidHandle(input, freedEndpoints, freedEndpointCount));

        break;
    case 10:
        callFeed(input);

        break;
    case 11:
        callPublisher(input);

        break;
    case 12:
        callSubscription(input);

        break;
    case 13:
        callInvalidFeedHandle(input);

        break;
    default: {
        auto &slot = endpoints[input.byte() % ENDPOINT_SLOTS];

        if (slot.handle != nullptr) {
            callEndpoint(input, slot);
        }

        break;
    }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    Input input{data, size};

    // The error handler of an earlier input does not stay.
    expect(checked(dxfc_set_error_handler(nullptr, nullptr)), DXFC_EC_SUCCESS, "set_error_handler failed");

    for (std::size_t calls = 0; calls < MAX_CALLS && !input.empty(); calls++) {
        call(input);
    }

    // The handles of an input do not outlive it: freeing a subscription closes it and detaches it from the default
    // endpoints, freeing an endpoint of create, create2 or builder_build closes it.
    for (auto &slot : subscriptions) {
        if (slot.handle != nullptr) {
            freeSubscription(slot);
        }
    }

    for (auto &slot : endpoints) {
        if (slot.handle != nullptr) {
            freeEndpoint(slot);
        }
    }

    for (auto &builder : builders) {
        if (builder != nullptr) {
            freeBuilder(builder);
        }
    }

    return 0;
}
