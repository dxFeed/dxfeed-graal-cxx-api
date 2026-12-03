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
// - no listener runs after dxfc_dxendpoint_free() has returned (its user_data is deleted then, so ASan finds a late
//   call), and the error handler gets a complete dxfc_error_info_t.
// A broken rule aborts with a message, so libFuzzer saves the input.
#include <dxfeed_graal_c_api/api.h>

#include <array>
#include <atomic>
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
constexpr int ROLES = DXFC_DXENDPOINT_ROLE_LOCAL_HUB + 1;

struct EndpointSlot {
    dxfc_dxendpoint_t handle = nullptr;
    EndpointContext *context = nullptr;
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

bool isLiveHandle(std::uintptr_t value) {
    for (const auto &slot : endpoints) {
        if (slot.handle != nullptr && reinterpret_cast<std::uintptr_t>(slot.handle) == value) {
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

void freeEndpoint(EndpointSlot &slot) {
    expect(checked(dxfc_dxendpoint_free(slot.handle)), DXFC_EC_SUCCESS, "free of a live endpoint failed");
    remember(slot.handle);
    delete slot.context;
    slot = EndpointSlot{};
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
        } else if (getsFeed) {
            expect(code, DXFC_EC_NOT_IMPLEMENTED, "get_feed did not return NOT_IMPLEMENTED");
        } else {
            // A closed endpoint returns its publisher too.
            expect(code, DXFC_EC_SUCCESS, "get_publisher failed on a live endpoint handle");
            require(publisher != nullptr, "get_publisher returned a NULL handle");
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

// An input is a sequence of calls: the first byte of a call chooses its kind below, the next bytes choose the slot, the
// function and the arguments, in the order the functions above read them (a missing byte reads as 0). The seeds in
// corpus/c_api_scenario follow this order: a change of the numbering or of the order of the reads changes what they
// call, so update them together.
void call(Input &input) {
    switch (input.byte() % 10) {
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

    // The handles of an input do not outlive it: freeing an endpoint of create, create2 or builder_build closes it.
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
