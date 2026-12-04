// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFEED_NATIVE_API_H_INCLUDED
#define DXFEED_NATIVE_API_H_INCLUDED

#ifdef __cplusplus
#    include <cstddef>
#    include <cstdint>
#    include <limits>

extern "C" {
#else
#    include <stddef.h>
#    include <stdint.h>
#endif

#define DXFC_OUT

/**
 * @brief The major version of the C API: the version of the library `dxfc`, independent of the C++ API.
 *
 * While the C API is preliminary, the major version is 0 and a minor version may change it.
 */
#define DXFC_API_VERSION_MAJOR 0
/// The minor version of the C API.
#define DXFC_API_VERSION_MINOR 3
/// The patch version of the C API.
#define DXFC_API_VERSION_PATCH 0
/// The version of the C API as one number: major * 1000000 + minor * 1000 + patch.
#define DXFC_API_VERSION (DXFC_API_VERSION_MAJOR * 1000000 + DXFC_API_VERSION_MINOR * 1000 + DXFC_API_VERSION_PATCH)

// The shared library dxfc exports the functions of this header and nothing else (LIBDXFC_EXPORTS is defined only while
// it is built). The users of the shared and of the static library need no definition.
#ifndef DXFC_EXPORT
#    if defined(LIBDXFC_EXPORTS) && defined(_WIN32)
#        define DXFC_EXPORT __declspec(dllexport)
#    elif defined(LIBDXFC_EXPORTS)
#        define DXFC_EXPORT __attribute__((visibility("default")))
#    else
#        define DXFC_EXPORT
#    endif
#endif

/**
 * @file
 * @brief dxFeed Native C API enums, structs and functions declarations
 *
 * The Graal isolate of the library takes arguments (the sizes of the heap, the system properties that must be set
 * before the first Java code runs, the options of the runtime). The C API has no function to set them yet: use the
 * `DXFCPP_ISOLATE_ARGUMENTS` environment variable, set before the first call of the library. The value is split into
 * arguments by the whitespace characters; a part in `'...'` or in `"..."` keeps them and loses the quotes, for example
 * `-Dmy.prop="a b" -Xmx512m`; there are no escape sequences; an unmatched quote and an argument that starts with `@`
 * are errors. When the isolate cannot be created (an invalid argument; the SDK prints the reason to the standard error
 * output), dxfc_system_set_property(), dxfc_system_get_property(), dxfc_dxendpoint_new_builder(),
 * dxfc_dxendpoint_get_instance(), dxfc_dxendpoint_get_instance2(), dxfc_dxendpoint_create() and
 * dxfc_dxendpoint_create2() return DXFC_EC_G_ERR; the other functions need a handle that these return. The creation
 * is not retried.
 *
 * The rules that every function follows (the checks of the arguments, the last error of the thread, the handles, the
 * caller buffers, the states of an endpoint) are in the design document of the C API, C_API.md. The rules, the table of the arguments and the examples for the shells are in the C++ documentation
 * of the library, the page "Isolate arguments".
 */

/**
 * @brief The codes that the functions return.
 *
 * A failed call fills the last error of the calling thread: dxfc_get_last_error(), dxfc_get_last_error_message().
 */
typedef enum dxfc_error_code_t {
    /// The call succeeded.
    DXFC_EC_SUCCESS = 0,

    /// An error of the Graal runtime, for example the isolate could not be created or the thread could not be attached.
    DXFC_EC_G_ERR,

    /// A failure that no other code describes.
    DXFC_EC_ERROR = 10000,

    /// A `NULL` pointer that is not allowed, a value out of range, or a handle that is freed, unknown or of another type.
    DXFC_EC_INVALID_ARGUMENT,

    /// The call is not allowed in the current state: a closed endpoint, a blocking call inside a callback of the
    /// library, or a call after the library shut down at process exit.
    DXFC_EC_ILLEGAL_STATE,

    /// The Java code threw an exception: its class and stack trace are in the last error.
    DXFC_EC_JAVA_EXCEPTION,

    /// Memory allocation failed.
    DXFC_EC_OUT_OF_MEMORY,

    /// The caller buffer is too small: the required size is reported, the buffer is not changed.
    DXFC_EC_BUFFER_TOO_SMALL,

    /// The function is declared but not implemented yet.
    DXFC_EC_NOT_IMPLEMENTED,
} dxfc_error_code_t;

/**
 * @brief The text fields of the last error of a thread, see dxfc_get_last_error_message().
 */
typedef enum dxfc_error_field_t {
    /// The message, for example `dxfc_dxendpoint_connect: address is NULL`.
    DXFC_EF_MESSAGE = 0,

    /// The function that failed, for example `dxfc_dxendpoint_connect`.
    DXFC_EF_FUNCTION,

    /// The component of the library, for example `DXEndpoint`.
    DXFC_EF_COMPONENT,

    /// The class of the Java exception, empty when the error is not a Java exception.
    DXFC_EF_JAVA_CLASS_NAME,

    /// The stack trace of the Java exception, empty when the error is not a Java exception.
    DXFC_EF_JAVA_STACK_TRACE,
} dxfc_error_field_t;

/**
 * Returns the code of the last error of the calling thread.
 *
 * A failed call of a function of the library replaces the last error of its thread, a successful call clears it. This
 * function, dxfc_get_last_error_message() and dxfc_clear_last_error() never change it.
 *
 * @return The code of the last error, DXFC_EC_SUCCESS when there is none.
 */
DXFC_EXPORT dxfc_error_code_t dxfc_get_last_error(void);

/**
 * Copies one text field of the last error of the calling thread into the caller buffer (UTF-8, with the terminating
 * NUL). A field without a value is an empty string.
 *
 * The rules of the buffer are those of dxfc_system_get_property(): a value is never shortened; with a buffer that is too
 * short the call returns DXFC_EC_BUFFER_TOO_SMALL and writes only the required size; `buffer` `NULL` with
 * `buffer_size` 0 is a query of the size. The call does not change the last error, even when it fails.
 *
 * @param field The field to copy.
 * @param[out] buffer The buffer, or `NULL` with `buffer_size` 0.
 * @param buffer_size The size of the buffer in bytes.
 * @param[out] required_size The size of the field in bytes with the NUL, or `NULL` (except in a query of the size).
 * @return DXFC_EC_SUCCESS, DXFC_EC_BUFFER_TOO_SMALL or DXFC_EC_INVALID_ARGUMENT.
 */
DXFC_EXPORT dxfc_error_code_t dxfc_get_last_error_message(dxfc_error_field_t field, DXFC_OUT char *buffer,
                                                          size_t buffer_size, DXFC_OUT size_t *required_size);

/**
 * Clears the last error of the calling thread.
 */
DXFC_EXPORT void dxfc_clear_last_error(void);

/**
 * @brief The level of a report to the error handler, see dxfc_set_error_handler().
 */
typedef enum dxfc_error_level_t {
    /// A failure.
    DXFC_EL_ERROR = 0,

    /// A warning: the call that reported it went on.
    DXFC_EL_WARN,

    /// A message of the library that is not a problem, for example the versions at the creation of the first endpoint.
    DXFC_EL_INFO,
} dxfc_error_level_t;

/**
 * @brief An error without a caller, passed to the error handler. It and its strings are valid only during the call of
 * the handler.
 *
 * The struct only grows at the end: read `struct_size` before reading a member added in a later version.
 */
typedef struct dxfc_error_info_t {
    /// The size of this struct in the library, `sizeof(dxfc_error_info_t)` of its version.
    size_t struct_size;

    /// The level of the report.
    dxfc_error_level_t level;

    /// The number of the report, from 1, increasing in the order of the reports.
    uint64_t id;

    /// The time of the report, in milliseconds since the UNIX epoch (UTC).
    int64_t time;

    /// A hash of the id of the thread that reported the error.
    uint64_t thread_id;

    /// The component of the library, for example `DXEndpoint`.
    const char *component;

    /// The source file and the line of the report.
    const char *location;

    /// The message.
    const char *message;

    /// The class of the Java exception, empty when the error is not a Java exception.
    const char *java_class_name;

    /// The stack trace of the Java exception, empty when the error is not a Java exception.
    const char *java_stack_trace;
} dxfc_error_info_t;

/**
 * @brief The error handler, see dxfc_set_error_handler().
 *
 * @param info The error; all its strings are UTF-8 and never `NULL`.
 * @param user_data The value given to dxfc_set_error_handler().
 */
typedef void (*dxfc_error_handler_t)(const dxfc_error_info_t *info, void *user_data);

/**
 * Sets the error handler of the library: it receives the errors that have no caller to return to (a failure in a
 * callback of the SDK, a failure while the library releases an object), the warnings and the INFO messages. Until a
 * handler is set, they go to the standard error stream.
 *
 * The process has one handler: setting a handler replaces the previous one, `NULL` turns the delivery off. Called
 * outside the callbacks of the library, the function returns after the running calls of the previous handler on the
 * other threads have finished; called inside a callback, including the handler itself, it does not wait.
 *
 * The handler runs on the thread that reported the error, often a thread of the SDK, and may run on several threads at
 * once: it must be thread-safe. It may call the functions of the library: an error that such a call reports is not
 * delivered again. A call of the handler does not change the last error of the thread.
 *
 * @param handler The handler, or `NULL` to turn the delivery off.
 * @param user_data The value passed to the handler; the library never reads it.
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_set_error_handler(dxfc_error_handler_t handler, void *user_data);

/**
 * Sets the system property indicated by the specified key.
 *
 * @param key The name of the system property (UTF-8 string).
 * @param value The value of the system property (UTF-8 string).
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_system_set_property(const char *key, const char *value);

/**
 * Gets the system property indicated by the specified key. A property that is not set reads as an empty string.
 *
 * The value (UTF-8, with the terminating NUL) is copied into the caller buffer and is never shortened:
 * - the buffer fits the value: DXFC_EC_SUCCESS, the value is written, and `*required_size` when it is not `NULL`;
 * - the buffer is shorter than the value (or `buffer_size` is 0): DXFC_EC_BUFFER_TOO_SMALL, the buffer is not changed,
 *   `*required_size` is written when it is not `NULL`;
 * - `buffer` is `NULL` and `buffer_size` is 0, a query of the size: DXFC_EC_SUCCESS, `*required_size` is written;
 *   `required_size` must not be `NULL` then;
 * - `buffer` is `NULL` and `buffer_size` is not 0: DXFC_EC_INVALID_ARGUMENT.
 *
 * @param key The name of the system property (UTF-8 string).
 * @param[out] buffer The buffer, or `NULL` with `buffer_size` 0.
 * @param buffer_size The size of the buffer in bytes.
 * @param[out] required_size The size of the value in bytes with the NUL, or `NULL` (except in a query of the size).
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_system_get_property(const char *key, DXFC_OUT char *buffer, size_t buffer_size,
                                                       DXFC_OUT size_t *required_size);

/**
 * Represents the role of an endpoint that was specified during its @ref dxfc_dxendpoint_create() "creation".
 */
typedef enum dxfc_dxendpoint_role_t {
    /**
     * `FEED` endpoint connects to the remote data feed provider and is optimized for real-time or
     * delayed data processing (<b>this is a default role</b>). dxfc_dxendpoint_get_feed() function
     * returns a feed object that subscribes to the remote data feed provider and receives events from it.
     * When event processing threads cannot keep up (don't have enough CPU time), data is dynamically conflated to
     * minimize latency between received events and their processing time.
     *
     * This endpoint is automatically connected to the configured data feed.
     */
    DXFC_DXENDPOINT_ROLE_FEED = 0,

    /**
     * `ON_DEMAND_FEED` endpoint is similar to ::DXFC_DXENDPOINT_ROLE_FEED, but it is designed to be used with
     * dxfc_on_demand_service_t for historical data replay only.
     *
     * `ON_DEMAND_FEED` endpoint cannot be connected to an ordinary data feed at all.
     */
    DXFC_DXENDPOINT_ROLE_ON_DEMAND_FEED = 1,

    /**
     * `STREAM_FEED` endpoint is similar to ::DXFC_DXENDPOINT_ROLE_FEED and also connects to the remote data feed
     * provider, but is designed for bulk parsing of data from files. dxfc_dxendpoint_get_feed() function returns a feed
     * object that subscribes to the data from the opened files and receives events from them. Events from the files are
     * not conflated, are not skipped, and are processed as fast as possible. Note that in this role,
     * the dxfc_dxfeed_get_last_event() function does not work.
     */
    DXFC_DXENDPOINT_ROLE_STREAM_FEED = 2,

    /**
     * `PUBLISHER` endpoint connects to the remote publisher hub (also known as multiplexor) or
     * creates a publisher on the local host. dxfc_dxendpoint_get_publisher() function returns
     * a publisher object that publishes events to all connected feeds.
     * Note that in this role, time-series subscription is not supported. The feed of this role keeps the last
     * events published to it, see dxfc_dxfeed_get_last_event().
     *
     * This endpoint is automatically connected to the configured data feed.
     */
    DXFC_DXENDPOINT_ROLE_PUBLISHER = 3,

    /**
     * `STREAM_PUBLISHER` endpoint is similar to ::DXFC_DXENDPOINT_ROLE_PUBLISHER and also connects to the remote
     * publisher hub, but is designed for bulk publishing of data. dxfc_dxendpoint_get_publisher() function returns a
     * publisher object that publishes events to all connected feeds. Published events are not conflated, are not
     * skipped, and are processed as fast as possible. Note that in this role, the dxfc_dxfeed_get_last_event()
     * function does not work, and time-series subscription is not supported.
     */
    DXFC_DXENDPOINT_ROLE_STREAM_PUBLISHER = 4,

    /**
     * `LOCAL_HUB` endpoint is a local hub without the ability to establish network connections.
     * Events that are published via @ref dxfc_dxendpoint_get_publisher() "publisher" are delivered to local
     * @ref dxfc_dxendpoint_get_feed() "feed" only.
     */
    DXFC_DXENDPOINT_ROLE_LOCAL_HUB = 5,
} dxfc_dxendpoint_role_t;

/**
 * Represents the current state of endpoint.
 */
typedef enum dxfc_dxendpoint_state_t {
    /**
     * Endpoint was created by is not connected to remote endpoints.
     */
    DXFC_DXENDPOINT_STATE_NOT_CONNECTED = 0,

    /**
     * The @ref dxfc_dxendpoint_connect() "connect" function was called to establish connection to
     * remove endpoint, but the connection is not established yet or was lost.
     */
    DXFC_DXENDPOINT_STATE_CONNECTING = 1,

    /**
     * The connection to the remote endpoint is established.
     */
    DXFC_DXENDPOINT_STATE_CONNECTED = 2,

    /**
     * Endpoint was @ref dxfc_dxendpoint_close() "closed".
     */
    DXFC_DXENDPOINT_STATE_CLOSED = 3,
} dxfc_dxendpoint_state_t;

/**
 * The endpoint current state change listener
 *
 * @see dxfc_dxendpoint_add_state_change_listener()
 * @see dxfc_dxendpoint_remove_state_change_listener()
 */
typedef void (*dxfc_dxendpoint_state_change_listener)(dxfc_dxendpoint_state_t old_state,
                                                      dxfc_dxendpoint_state_t new_state, void *user_data);

/**
 * The simple key-value structure that represents an endpoint's property
 */
typedef struct dxfc_dxendpoint_property_t {
    /// The property's key
    const char *key;
    /// The property's value
    const char *value;
} dxfc_dxendpoint_property_t;

/**
 * The handle of an endpoint, released by dxfc_dxendpoint_free().
 *
 * A handle is not a pointer to memory: never dereference it. Each kind of handle is a type of its own, and the library
 * checks every handle: a freed, unknown or foreign handle, or a handle of another kind passed through a cast, gives
 * DXFC_EC_INVALID_ARGUMENT.
 */
typedef struct dxfc_dxendpoint_s *dxfc_dxendpoint_t;

/**
 * The handle of a builder of endpoints, released by dxfc_dxendpoint_builder_free(). See dxfc_dxendpoint_t.
 */
typedef struct dxfc_dxendpoint_builder_s *dxfc_dxendpoint_builder_t;

/**
 * The handle of a feed. See dxfc_dxendpoint_t.
 */
typedef struct dxfc_dxfeed_s *dxfc_dxfeed_t;

/**
 * The handle of a publisher. See dxfc_dxendpoint_t.
 */
typedef struct dxfc_dxpublisher_s *dxfc_dxpublisher_t;

/**
 * The handle of a subscription to events, released by dxfc_dxfeedsubscription_free(). See dxfc_dxendpoint_t.
 */
typedef struct dxfc_dxfeedsubscription_s *dxfc_dxfeedsubscription_t;

/**
 * @brief The type of an event: one of the constants `DXFC_ET_*`.
 *
 * A fixed-width integer rather than an enumeration, so that the layout of the event structures does not depend on the
 * compiler. An unknown value in an argument gives DXFC_EC_INVALID_ARGUMENT.
 */
typedef int32_t dxfc_event_type_t;

/// The values of dxfc_event_type_t.
enum {
    /// Quote, the structure dxfc_quote_t.
    DXFC_ET_QUOTE = 1,
};

/**
 * @brief The common header of all events: the first member of every event structure.
 *
 * A pointer to an event structure converts to a pointer to its header and back, so the arrays of events are arrays of
 * pointers to the headers (`const dxfc_event_t *const *`). The header never grows: the members that later versions add
 * to all events go to the end of each event structure.
 */
typedef struct dxfc_event_t {
    /// The size of the whole event structure, for example `sizeof(dxfc_quote_t)` of the version the caller was compiled
    /// with. The initialization functions, such as dxfc_quote_init(), set it.
    size_t struct_size;

    /// The type of the event, which tells the structure that the header belongs to.
    dxfc_event_type_t event_type;

    /// The symbol of the event, a UTF-8 string with the terminating NUL. In an event that the library passes to the
    /// caller, the string belongs to the library and is valid only as long as the event is.
    const char *event_symbol;

    /// The time when the event was created, in milliseconds since the UNIX epoch (UTC), or 0 when it is not available.
    int64_t event_time;
} dxfc_event_t;

/**
 * @brief Quote: the best bid and the best offer (ask) of a symbol.
 *
 * The members follow the stored fields of `com.dxfeed.event.market.Quote` of Java. The values that Java derives from
 * them are read with dxfc_quote_get_sequence(), dxfc_quote_get_time() and dxfc_quote_get_time_nanos(). Initialize a
 * quote with dxfc_quote_init(): a zeroed structure has no size and type, and zero prices instead of "no price".
 *
 * The structure only grows at the end: read `event.struct_size` before reading a member added in a later version.
 */
typedef struct dxfc_quote_t {
    /// The common header, dxfc_event_t, with the type DXFC_ET_QUOTE.
    dxfc_event_t event;

    /// The milliseconds part of the time of the last bid or ask change (bits 22 to 31) and the sequence (bits 0 to 21),
    /// see dxfc_quote_get_time() and dxfc_quote_get_sequence().
    int32_t time_millis_sequence;

    /// The microseconds and nanoseconds part of the time of the last bid or ask change, see
    /// dxfc_quote_get_time_nanos().
    int32_t time_nano_part;

    /// The time of the last bid change, in milliseconds since the UNIX epoch (UTC).
    int64_t bid_time;

    /// The exchange code of the bid, a UTF-16 code unit (`char` of Java), 0 when there is none.
    uint16_t bid_exchange_code;

    /// The bid price, NaN when there is none.
    double bid_price;

    /// The bid size, NaN when there is none.
    double bid_size;

    /// The time of the last ask change, in milliseconds since the UNIX epoch (UTC).
    int64_t ask_time;

    /// The exchange code of the ask, a UTF-16 code unit (`char` of Java), 0 when there is none.
    uint16_t ask_exchange_code;

    /// The ask price, NaN when there is none.
    double ask_price;

    /// The ask size, NaN when there is none.
    double ask_size;
} dxfc_quote_t;

/**
 * Initializes a quote: sets the size of the structure, the type DXFC_ET_QUOTE and the default values of Java (NaN in
 * the prices and the sizes, zero in the other members, no symbol).
 *
 * The function is defined in the header, so it takes the size of the structure the caller was compiled with.
 *
 * @param[out] quote The quote, not `NULL`.
 */
static inline void dxfc_quote_init(DXFC_OUT dxfc_quote_t *quote) {
#ifdef __cplusplus
    const double not_a_number = std::numeric_limits<double>::quiet_NaN();
#else
    // The quiet NaN of IEEE 754, without <math.h>: older Windows SDKs define NAN by an overflowing constant expression.
    // Reading the other member of a union is defined in C (C11 6.5.2.3). The bits assume that double is IEEE 754
    // binary64 with the byte order of uint64_t and the NaN encoding of IEEE 754-2008, as on every platform of the
    // library; on MIPS with the legacy NaN encoding and on PA-RISC they are a signaling NaN, still a NaN for isnan().
    const union {
        uint64_t bits;
        double value;
    } not_a_number_bits = {UINT64_C(0x7FF8000000000000)};
    const double not_a_number = not_a_number_bits.value;
#endif

    quote->event.struct_size = sizeof(dxfc_quote_t);
    quote->event.event_type = DXFC_ET_QUOTE;
    quote->event.event_symbol = NULL;
    quote->event.event_time = 0;
    quote->time_millis_sequence = 0;
    quote->time_nano_part = 0;
    quote->bid_time = 0;
    quote->bid_exchange_code = 0;
    quote->bid_price = not_a_number;
    quote->bid_size = not_a_number;
    quote->ask_time = 0;
    quote->ask_exchange_code = 0;
    quote->ask_price = not_a_number;
    quote->ask_size = not_a_number;
}

/**
 * Returns the sequence number of a quote: bits 0 to 21 of `time_millis_sequence`, as `Quote.getSequence()` of Java.
 *
 * @param quote The quote, not `NULL`.
 * @return The sequence, from 0 to 4194303.
 */
static inline int32_t dxfc_quote_get_sequence(const dxfc_quote_t *quote) {
    return (int32_t)((uint32_t)quote->time_millis_sequence & UINT32_C(0x3FFFFF));
}

/**
 * Returns the time of the last bid or ask change of a quote, in milliseconds since the UNIX epoch (UTC), as
 * `Quote.getTime()` of Java: the seconds of the later of `bid_time` and `ask_time` plus the milliseconds of
 * `time_millis_sequence`.
 *
 * @param quote The quote, not `NULL`.
 * @return The time in milliseconds.
 */
static inline int64_t dxfc_quote_get_time(const dxfc_quote_t *quote) {
    const int64_t latest = quote->bid_time > quote->ask_time ? quote->bid_time : quote->ask_time;
    // The seconds rounded towards negative infinity, as Math.floorDiv of Java.
    const int64_t seconds = latest / 1000 - (latest % 1000 < 0 ? 1 : 0);

    // The unsigned arithmetic wraps where Java does instead of overflowing.
    return (int64_t)((uint64_t)seconds * 1000U + ((uint32_t)quote->time_millis_sequence >> 22));
}

/**
 * Returns the time of the last bid or ask change of a quote, in nanoseconds since the UNIX epoch (UTC), as
 * `Quote.getTimeNanos()` of Java: dxfc_quote_get_time() in nanoseconds plus `time_nano_part`.
 *
 * @param quote The quote, not `NULL`.
 * @return The time in nanoseconds.
 */
static inline int64_t dxfc_quote_get_time_nanos(const dxfc_quote_t *quote) {
    return (int64_t)((uint64_t)dxfc_quote_get_time(quote) * 1000000U + (uint64_t)(int64_t)quote->time_nano_part);
}

/**
 * @brief The kind of a symbol: one of the constants `DXFC_SK_*`. A fixed-width integer, as dxfc_event_type_t.
 */
typedef int32_t dxfc_symbol_kind_t;

/// The values of dxfc_symbol_kind_t.
enum {
    /// A symbol given by a string, such as `AAPL`: the member `string` of dxfc_symbol_t.
    DXFC_SK_STRING = 1,

    /// The wildcard symbol: all symbols of the subscribed event types. The endpoint needs the property
    /// `dxfeed.wildcard.enable` set to `true`.
    DXFC_SK_WILDCARD = 2,
};

/**
 * @brief A symbol of a subscription: a string or the wildcard. The arrays of symbols are arrays of pointers
 * (`const dxfc_symbol_t *const *`).
 *
 * The structure only grows at the end, with the members of new kinds.
 */
typedef struct dxfc_symbol_t {
    /// The size of this structure, `sizeof(dxfc_symbol_t)` of the version the caller was compiled with.
    size_t struct_size;

    /// The kind of the symbol.
    dxfc_symbol_kind_t kind;

    /// The symbol of the kind DXFC_SK_STRING, a UTF-8 string with the terminating NUL, not `NULL`. Not read for the
    /// other kinds.
    const char *string;
} dxfc_symbol_t;

/**
 * @brief The listener of the events of a subscription.
 *
 * <p>A call gets the events of one notification: an array of pointers to the headers of the events. The events, their
 * strings and the array belong to the library and are valid only until the listener returns: copy what is needed
 * later. The type of an event tells its structure (DXFC_ET_QUOTE: dxfc_quote_t). Its `struct_size` is the size of the
 * structure of the library, which may be larger than the one the caller was compiled with: the members the caller
 * knows are there, and newer members are read only after checking `struct_size`.
 *
 * @param subscription The subscription of the events
 * @param events The pointers to the events
 * @param size The number of the events, at least 1
 * @param user_data The `user_data` passed with the listener to dxfc_dxfeedsubscription_add_event_listener()
 * @see dxfc_dxfeedsubscription_add_event_listener()
 */
typedef void (*dxfc_dxfeedsubscription_event_listener)(dxfc_dxfeedsubscription_t subscription,
                                                       const dxfc_event_t *const *events, size_t size, void *user_data);

/**
 * Creates a new dxFeed endpoint's builder instance.
 * Use dxfc_dxendpoint_builder_build to build an instance of dxFeed endpoint when all configuration properties were set.
 *
 * @param[out] builder The created endpoint's builder.
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_new_builder(DXFC_OUT dxfc_dxendpoint_builder_t *builder);

/**
 * Sets role for the created dxFeed endpoint.
 * Default role is @ref DXFC_DXENDPOINT_ROLE_FEED "FEED".
 *
 * @param builder The endpoint's builder
 * @param role The endpoint's role
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_builder_with_role(dxfc_dxendpoint_builder_t builder,
                                                                dxfc_dxendpoint_role_t role);

/**
 * Changes the name used to distinguish multiple endpoints
 * in the same process (GraalVM Isolate) in logs and in other diagnostic means.
 *
 * @param builderHandle The endpoint's builder
 * @param name The endpoint's name
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_builder_with_name(dxfc_dxendpoint_builder_t builderHandle,
                                                                const char *name);

/**
 * Sets the specified property. Unsupported properties are ignored.
 *
 * @param builder The endpoint's builder
 * @param key The endpoint's property key
 * @param value The endpoint's property value
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_builder_with_property(dxfc_dxendpoint_builder_t builder, const char *key,
                                                                    const char *value);

/**
 * Sets all supported properties from the provided properties object.
 *
 * @param builder The endpoint's builder
 * @param properties The endpoint's properties
 * @param size The size of the endpoint's properties
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_builder_with_properties(dxfc_dxendpoint_builder_t builder,
                                                                      const dxfc_dxendpoint_property_t **properties,
                                                                      size_t size);

/**
 * Checks if a property is supported
 *
 * @param builder The endpoint's builder
 * @param key The property's key to be checked for support
 * @param[out] supports `1` if the corresponding property key is supported.
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_builder_supports_property(dxfc_dxendpoint_builder_t builder,
                                                                        const char *key, DXFC_OUT int *supports);

/**
 * Builds the new dxFeed endpoint instance.
 *
 * @param builder The endpoint's builder
 * @param user_data User data that will be passed to the endpoint's state transition listeners.
 * @param[out] endpoint The created endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_builder_build(dxfc_dxendpoint_builder_t builder, void *user_data,
                                                            DXFC_OUT dxfc_dxendpoint_t *endpoint);

/**
 * Removes a builder from the registry.
 *
 * @param builder The endpoint's builder
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_builder_free(dxfc_dxendpoint_builder_t builder);

/**
 * Returns a default application-wide singleton instance of dxFeed endpoint with a @ref DXFC_DXENDPOINT_ROLE_FEED "FEED"
 * role. Most applications use only a single data-source and should rely on this function to get one. This function
 * creates an endpoint on the first use with a default configuration. You can provide configuration via system
 * properties.
 *
 * This is a shortcut to
 * ```c
 *  dxfc_dxendpoint_t endpoint;
 *
 *  dxfc_dxendpoint_get_instance2(DXFC_DXENDPOINT_ROLE_FEED, user_data, &endpoint);
 *  ```
 *
 * @param user_data User data that will be passed to the endpoint's state transition listeners.
 * @param[out] endpoint The created endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_get_instance(void *user_data, DXFC_OUT dxfc_dxendpoint_t *endpoint);

/**
 * Returns a default application-wide singleton instance of DXEndpoint for a specific role.
 * Most applications use only a single data-source and should rely on this function to get one.
 * This function creates an endpoint with the corresponding role on the first use with a default
 * configuration.
 * You can provide configuration via system properties.
 *
 * The configuration does not have to include an address. You can use @ref dxfc_dxendpoint_connect()
 * "connect(endpoint, address)" and dxfc_dxendpoint_disconnect() functions on the instance that is returned by this
 * function to programmatically
 * establish and tear-down connection to a user-provided address.
 *
 * If you need a fully programmatic configuration and/or multiple endpoints of the same role in your
 * application, then create a custom instance of dxFeed endpoint with dxfc_dxendpoint_new_builder() function, configure
 * it, and use dxfc_dxendpoint_builder_build() function.
 *
 * @param role The role of dxFeed endpoint instance
 * @param user_data User data that will be passed to the endpoint's state transition listeners.
 * @param[out] endpoint The created endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_get_instance2(dxfc_dxendpoint_role_t role, void *user_data,
                                                            DXFC_OUT dxfc_dxendpoint_t *endpoint);

/**
 * Creates an endpoint with @ref DXFC_DXENDPOINT_ROLE_FEED "FEED" role.
 * The result of this function is the same as <b>`dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, user_data,
 * &endpoint)`</b>. This is a shortcut to
 * ```c
 * dxfc_dxendpoint_builder_t builder;
 * dxfc_dxendpoint_t endpoint;
 *
 * dxfc_dxendpoint_new_builder(&builder);
 * dxfc_dxendpoint_builder_build(builder, user_data, &endpoint);
 * ```
 *
 * @param user_data User data that will be passed to the endpoint's state transition listeners.
 * @param[out] endpoint The created endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_create(void *user_data, DXFC_OUT dxfc_dxendpoint_t *endpoint);

/**
 * Creates an endpoint with a specified role.
 * This is a shortcut to
 * ```c
 * dxfc_dxendpoint_builder_t builder;
 * dxfc_dxendpoint_t endpoint;
 *
 * dxfc_dxendpoint_new_builder(&builder);
 * dxfc_dxendpoint_builder_with_role(builder, role);
 * dxfc_dxendpoint_builder_build(builder, user_data, &endpoint);
 * ```
 *
 * @param role The role of dxFeed endpoint instance
 * @param user_data User data that will be passed to the endpoint's state transition listeners.
 * @param[out] endpoint The created endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_create2(dxfc_dxendpoint_role_t role, void *user_data,
                                                      DXFC_OUT dxfc_dxendpoint_t *endpoint);

/**
 * Closes this endpoint. All network connections are terminated as with the dxfc_dxendpoint_disconnect () function, and
 * no further connections can be established.
 *
 * The endpoint @ref dxfc_dxendpoint_get_state() "state" immediately becomes @ref DXFC_DXENDPOINT_STATE_CLOSED "CLOSED".
 * All resources associated with this endpoint are released.
 *
 * @param endpoint The dxFeed endpoint to close
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_close(dxfc_dxendpoint_t endpoint);

/**
 * Closes this endpoint and wait until all pending data processing tasks are completed.
 * This function performs the same actions as dxfc_dxendpoint_close() but also awaits
 * termination of all outstanding data processing tasks. It is designed to be used
 * with @ref DXFC_DXENDPOINT_ROLE_STREAM_FEED "STREAM_FEED" role after the dxfc_dxendpoint_await_not_connected ()
 * function returns to make sure that the file was completely processed.
 *
 * <p><b>This function is blocking.</b>
 *
 * @param endpoint The dxFeed endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_close_and_await_termination(dxfc_dxendpoint_t endpoint);

/**
 * Returns the role of this endpoint.
 *
 * @param endpoint The dxFeed endpoint
 * @param[out] role The role of this endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_get_role(dxfc_dxendpoint_t endpoint,
                                                       DXFC_OUT dxfc_dxendpoint_role_t *role);

/**
 * Changes username for this endpoint.
 * This function shall be called before @ref dxfc_dxendpoint_connect() "connect"
 * with @ref dxfc_dxendpoint_password() "password" to configure service access credentials.
 * A @ref DXFC_DXENDPOINT_STATE_CLOSED "CLOSED" endpoint returns DXFC_EC_ILLEGAL_STATE.
 *
 * @param endpoint The dxFeed endpoint
 * @param user The username
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_user(dxfc_dxendpoint_t endpoint, const char *user);

/**
 * Changes password for this endpoint.
 * This function shall be called before @ref dxfc_dxendpoint_connect() "connect"
 * with @ref dxfc_dxendpoint_user() "user" to configure service access credentials.
 * A @ref DXFC_DXENDPOINT_STATE_CLOSED "CLOSED" endpoint returns DXFC_EC_ILLEGAL_STATE.
 *
 * @param endpoint The dxFeed endpoint
 * @param password The user password
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_password(dxfc_dxendpoint_t endpoint, const char *password);

/**
 * Connects to the specified remote address. Previously established connections are closed if
 * the new address is different from the old one.
 * This function does nothing if the address does not change, and returns DXFC_EC_ILLEGAL_STATE if this endpoint is
 * @ref DXFC_DXENDPOINT_STATE_CLOSED "CLOSED". The endpoint @ref dxfc_dxendpoint_get_state() "state" immediately becomes
 * @ref DXFC_DXENDPOINT_STATE_CONNECTING "CONNECTING" otherwise.
 *
 * <p> The address string is provided with the market data vendor agreement.
 * Use "demo.dxfeed.com:7300" for a demo quote feed.
 *
 * <p> The simplest address strings have the following format:
 * * `host:port` to establish a TCP/IP connection.
 * * `:port` to listen for a TCP/IP connection with a plain socket connector (good for up to a
 * few hundred of connections).
 *
 * <p>An address that starts with `http://`, `https://`, `ws://` or `wss://` is not an address of an endpoint (for
 * example, the URLs of REST, CometD and IPF services): the function returns DXFC_EC_INVALID_ARGUMENT. A QD
 * configuration URL `http(s)://host/path/<name>.config#<name>` is passed to the SDK.
 *
 * <p>For premium services access credentials must be configured before invocation of the ` connect ` function
 * using @ref dxfc_dxendpoint_user() "user" and @ref dxfc_dxendpoint_password() "password" functions.
 *
 * <p> <b>This function does not wait until the connection actually gets established</b>. The actual connection
 * establishment happens asynchronously after the invocation of this function. However, this function waits until
 * notification about state transition from DXFC_DXENDPOINT_STATE_NOT_CONNECTED to DXFC_DXENDPOINT_STATE_CONNECTING gets
 * processed by all listeners.
 *
 * [Javadoc.](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXEndpoint.html#connect-java.lang.String-)
 *
 * @param endpoint The dxFeed endpoint
 * @param address The data source address
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_connect(dxfc_dxendpoint_t endpoint, const char *address);

/**
 * Terminates all established network connections and initiates connecting again with the same address.
 *
 * <p>The effect of the function is alike to invoking dxfc_dxendpoint_disconnect() and dxfc_dxendpoint_connect()
 * with the current address, but internal resources used for connections may be reused by implementation.
 * TCP connections with multiple target addresses will try to switch to an alternative address, configured
 * reconnect timeouts will apply.
 *
 * <p><b>Note:</b> The function will not connect an endpoint that was not initially connected with
 * dxfc_dxendpoint_connect() function or was disconnected with dxfc_dxendpoint_disconnect() function.
 *
 * <p>The function initiates a short-pathway for reconnecting, so whether observers will have a chance to see
 * an intermediate state DXFC_DXENDPOINT_STATE_NOT_CONNECTED depends on the implementation.
 *
 * <p>A @ref DXFC_DXENDPOINT_STATE_CLOSED "CLOSED" endpoint returns DXFC_EC_ILLEGAL_STATE.
 *
 * @param endpoint The dxFeed endpoint to reconnect
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_reconnect(dxfc_dxendpoint_t endpoint);

/**
 * Terminates all remote network connections.
 * This function does nothing if this endpoint is @ref DXFC_DXENDPOINT_STATE_CLOSED "CLOSED".
 * The endpoint @ref dxfc_dxendpoint_get_state() "state" immediately becomes @ref DXFC_DXENDPOINT_STATE_NOT_CONNECTED
 * "NOT_CONNECTED" otherwise.
 *
 * <p>This function does not release all resources that are associated with this endpoint.
 * Use dxfc_dxendpoint_disconnect() function to release all resources.
 *
 * @param endpoint The dxFeed endpoint to disconnect
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_disconnect(dxfc_dxendpoint_t endpoint);

/**
 * Terminates all remote network connections and clears stored data.
 * This function does nothing if this endpoint is @ref DXFC_DXENDPOINT_STATE_CLOSED "CLOSED".
 * The endpoint @ref dxfc_dxendpoint_get_state() "state" immediately becomes @ref DXFC_DXENDPOINT_STATE_NOT_CONNECTED
 * "NOT_CONNECTED" otherwise.
 *
 * <p>This function does not release all resources that are associated with this endpoint.
 * Use dxfc_dxendpoint_close() function to release all resources.
 *
 * @param endpoint The dxFeed endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_disconnect_and_clear(dxfc_dxendpoint_t endpoint);

/**
 * Waits until this endpoint stops processing data (becomes quiescent).
 * This is important when writing data to file via "tape:..." connector to make sure that
 * all published data was written before closing this endpoint.
 *
 * @param endpoint The dxFeed endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_await_processed(dxfc_dxendpoint_t endpoint);

/**
 * Waits while this endpoint @ref dxfc_dxendpoint_get_state() "state" becomes @ref DXFC_DXENDPOINT_STATE_NOT_CONNECTED
 * "NOT_CONNECTED" or
 * @ref DXFC_DXENDPOINT_STATE_CLOSED "CLOSED". It is a signal that any files opened with
 * @ref dxfc_dxendpoint_connect() "dxfc_dxendpoint_connect(endpoint, \"file:...\")" function were finished reading, but
 * not necessarily were completely processed by the corresponding subscription listeners. Use
 * dxfc_dxendpoint_close_and_await_termination() after this function returns to make sure that all processing has
 * completed.
 *
 * <p><b>This function is blocking.</b>
 *
 * @param endpoint The dxFeed endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_await_not_connected(dxfc_dxendpoint_t endpoint);

/**
 * Returns the state of this endpoint.
 *
 * @param endpoint The dxFeed endpoint
 * @param[out] state The state of this endpoint
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_get_state(dxfc_dxendpoint_t endpoint,
                                                        DXFC_OUT dxfc_dxendpoint_state_t *state);

/**
 * Adds a listener notified about changes in @ref dxfc_dxendpoint_get_state() "state" property.
 *
 * <p>Installed listener can be removed by dxfc_dxendpoint_remove_state_change_listener() function.
 * A @ref DXFC_DXENDPOINT_STATE_CLOSED "CLOSED" endpoint returns DXFC_EC_ILLEGAL_STATE.
 *
 * <p>The listener is called on a thread of the library with the `user_data` of the handle. Adding a listener that the
 * handle already has does nothing: it is called once per change. The listeners belong to the handle: another handle of
 * the same endpoint has its own. The function is thread-safe and may be called from a listener.
 *
 * @param endpoint The dxFeed endpoint
 * @param listener The listener to add
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_add_state_change_listener(dxfc_dxendpoint_t endpoint,
                                                                        dxfc_dxendpoint_state_change_listener listener);

/**
 * Removes a listener notified about changes in @ref dxfc_dxendpoint_get_state() "state" property.
 * It removes the listener previously installed with the dxfc_dxendpoint_add_state_change_listener () function.
 *
 * <p>The listener is not called after this function returns: it waits for the calls of the listener in progress on the
 * other threads, also when another thread removes the same listener at the same time. Called from a listener or another
 * callback of the library, it does not wait, so a call in progress on another thread may still run. Removing a listener
 * that the handle does not have does nothing; a removed listener can be added again. The function is thread-safe.
 *
 * @param endpoint The dxFeed endpoint
 * @param listener The listener to remove
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_remove_state_change_listener(
    dxfc_dxendpoint_t endpoint, dxfc_dxendpoint_state_change_listener listener);

/**
 * Returns the feed of this endpoint.
 *
 * <p>The feed handle is borrowed from the endpoint handle, as the publisher handle (dxfc_dxendpoint_get_publisher()):
 * every call with the same endpoint handle returns the same feed handle, another handle of the same endpoint gets a
 * feed handle of its own, and dxfc_dxendpoint_free() of the endpoint handle releases it. A closed endpoint returns its
 * feed too; creating or attaching a subscription through it returns DXFC_EC_ILLEGAL_STATE.
 *
 * @param endpoint The dxFeed endpoint
 * @param[out] feed The feed
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_get_feed(dxfc_dxendpoint_t endpoint, DXFC_OUT dxfc_dxfeed_t *feed);

/**
 * Returns the publisher of this endpoint.
 *
 * <p>The publisher handle is borrowed from the endpoint handle: every call with the same endpoint handle returns the
 * same publisher handle, and another handle of the same endpoint (dxfc_dxendpoint_get_instance()) gets a publisher
 * handle of its own. There is no function to free it: dxfc_dxendpoint_free() of the endpoint handle releases it, and it
 * is invalid afterwards. A closed endpoint returns its publisher too; publishing through it returns
 * DXFC_EC_ILLEGAL_STATE.
 *
 * @param endpoint The dxFeed endpoint
 * @param[out] publisher The publisher
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_get_publisher(dxfc_dxendpoint_t endpoint,
                                                            DXFC_OUT dxfc_dxpublisher_t *publisher);

/**
 * Frees the handle of an endpoint.
 *
 * <p>The listeners added through the handle are removed as by dxfc_dxendpoint_remove_state_change_listener(): they are
 * not called after this function returns, and it does not wait when called from a callback of the library. An endpoint
 * of dxfc_dxendpoint_create(), dxfc_dxendpoint_create2() or dxfc_dxendpoint_builder_build() is closed (on another
 * thread when the function is called from a callback of the library); the default endpoint of
 * dxfc_dxendpoint_get_instance() stays open. The listeners are removed before the endpoint is closed, so they do not
 * receive the DXFC_DXENDPOINT_STATE_CLOSED notification: close the endpoint first (dxfc_dxendpoint_close()) to see it.
 * The handle is invalid afterwards, even when the function fails, and so are the feed and the publisher handles
 * borrowed from it (dxfc_dxendpoint_get_feed(), dxfc_dxendpoint_get_publisher()). The subscriptions created through the
 * feed stay valid until dxfc_dxfeedsubscription_free(); a closed endpoint passes no events to them.
 *
 * @param endpoint The dxFeed endpoint to free
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxendpoint_free(dxfc_dxendpoint_t endpoint);

/**
 * Publishes events to the feeds of the endpoint of this publisher.
 *
 * <p>All the events are checked before any is published: each must not be `NULL`, must have a known type and a
 * `struct_size` from the first version of its structure to the version of the library (a larger structure, from a
 * newer version of the header, is rejected), and a non-empty UTF-8 symbol. An invalid event fails the call with
 * DXFC_EC_INVALID_ARGUMENT, the message names its index, and no event is published. The members of a structure of an
 * earlier version that it does not have are published with their default values.
 *
 * <p>The events are copied before the function returns. Events without subscribers are dropped, as in Java; this is
 * not an error. A publisher of a closed endpoint returns DXFC_EC_ILLEGAL_STATE, even for an empty array: Java would
 * drop the events silently. The events are checked first, so an invalid event fails with DXFC_EC_INVALID_ARGUMENT
 * whatever the state. An empty array (`events` may be `NULL` when `size` is 0) does nothing.
 *
 * @param publisher The publisher, see dxfc_dxendpoint_get_publisher()
 * @param events The array of pointers to the events: the headers of event structures such as dxfc_quote_t
 * @param size The number of the events
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxpublisher_publish_events(dxfc_dxpublisher_t publisher,
                                                              const dxfc_event_t *const *events, size_t size);

/**
 * Creates a subscription to the events of the given types and attaches it to this feed, as
 * dxfc_dxfeedsubscription_create() followed by dxfc_dxfeed_attach_subscription().
 *
 * <p>The feed of a closed endpoint returns DXFC_EC_ILLEGAL_STATE: Java would create a subscription that never receives
 * events.
 *
 * @param feed The feed, see dxfc_dxendpoint_get_feed()
 * @param event_types The types of the events (`DXFC_ET_*`), not empty
 * @param size The number of the types
 * @param[out] subscription The new subscription, released by dxfc_dxfeedsubscription_free()
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeed_create_subscription(dxfc_dxfeed_t feed, const dxfc_event_type_t *event_types,
                                                              size_t size,
                                                              DXFC_OUT dxfc_dxfeedsubscription_t *subscription);

/**
 * Attaches a subscription to this feed: the feed receives the events of the symbols of the subscription and passes
 * them to its listeners. A subscription may be attached to several feeds.
 *
 * <p>The feed of a closed endpoint and a closed subscription return DXFC_EC_ILLEGAL_STATE: Java would ignore the
 * call.
 *
 * @param feed The feed, see dxfc_dxendpoint_get_feed()
 * @param subscription The subscription
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeed_attach_subscription(dxfc_dxfeed_t feed,
                                                              dxfc_dxfeedsubscription_t subscription);

/**
 * Detaches a subscription from this feed. The symbols and the listeners of the subscription stay. Detaching a
 * subscription that is not attached to the feed, or is closed, or detaching from the feed of a closed endpoint does
 * nothing.
 *
 * @param feed The feed, see dxfc_dxendpoint_get_feed()
 * @param subscription The subscription
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeed_detach_subscription(dxfc_dxfeed_t feed,
                                                              dxfc_dxfeedsubscription_t subscription);

/**
 * Fills an event with the last value of its type and symbol that this feed has, as `DXFeed.getLastEvent` in Java.
 *
 * <p>The caller sets the type, the symbol and `struct_size` of the event, for example with dxfc_quote_init(). When the
 * feed has a subscription to the type and the symbol, the members of the event get the last value, or their defaults
 * when no event has come yet; otherwise the event is not changed. Only a subscription to the symbol itself counts, not
 * a wildcard one. The feed of a closed endpoint and the feeds of the roles ::DXFC_DXENDPOINT_ROLE_STREAM_FEED and
 * ::DXFC_DXENDPOINT_ROLE_STREAM_PUBLISHER have no last events: for them the event is not changed. Use
 * dxfc_dxfeed_get_last_event_if_subscribed() to know whether the event was filled.
 *
 * <p>`event_symbol` is only read: the pointer of the caller stays. A structure smaller than the one of the library gets
 * only its own members; a larger one gets the members of the library, and the rest is not changed. Only lasting events
 * (Quote) have last values.
 *
 * @param feed The feed, see dxfc_dxendpoint_get_feed()
 * @param[in,out] event The event: the header of an event structure such as dxfc_quote_t
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeed_get_last_event(dxfc_dxfeed_t feed, dxfc_event_t *event);

/**
 * Fills an event with the last value of its type and symbol, as dxfc_dxfeed_get_last_event(), and tells whether the
 * feed has a subscription to them. Without a subscription the event is not changed and `subscribed` is `0`; this is not
 * an error.
 *
 * @param feed The feed, see dxfc_dxendpoint_get_feed()
 * @param[in,out] event The event: the header of an event structure such as dxfc_quote_t
 * @param[out] subscribed `1` if the feed has a subscription to the type and the symbol of the event and the event was
 * filled, `0` otherwise.
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeed_get_last_event_if_subscribed(dxfc_dxfeed_t feed, dxfc_event_t *event,
                                                                       DXFC_OUT int *subscribed);

/**
 * Creates a detached subscription to the events of the given types: it receives events once attached to a feed
 * (dxfc_dxfeed_attach_subscription()).
 *
 * <p>The subscription does not belong to an endpoint: it stays valid after dxfc_dxendpoint_free() of the endpoints it
 * is attached to, until dxfc_dxfeedsubscription_free(). An empty array of types or an unknown type gives
 * DXFC_EC_INVALID_ARGUMENT; a type given twice counts once.
 *
 * @param event_types The types of the events (`DXFC_ET_*`), not empty
 * @param size The number of the types
 * @param[out] subscription The new subscription, released by dxfc_dxfeedsubscription_free()
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeedsubscription_create(const dxfc_event_type_t *event_types, size_t size,
                                                             DXFC_OUT dxfc_dxfeedsubscription_t *subscription);

/**
 * Adds symbols to this subscription.
 *
 * <p>All the symbols are checked before any is added: each must not be `NULL`, must have a known kind and a
 * `struct_size` from the first version of dxfc_symbol_t to the version of the library, and a symbol of the kind
 * DXFC_SK_STRING a UTF-8 string. An invalid symbol fails the call with DXFC_EC_INVALID_ARGUMENT, the message names its
 * index, and no symbol is added. The wildcard (DXFC_SK_WILDCARD) needs the property `dxfeed.wildcard.enable` set to
 * `true` on the endpoint; without it, the endpoint passes no events for the wildcard.
 *
 * <p>A closed subscription returns DXFC_EC_ILLEGAL_STATE, even for an empty array: Java would ignore the symbols. The
 * symbols are checked first. An empty array (`symbols` may be `NULL` when `size` is 0) does nothing.
 *
 * @param subscription The subscription
 * @param symbols The array of pointers to the symbols
 * @param size The number of the symbols
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeedsubscription_add_symbols(dxfc_dxfeedsubscription_t subscription,
                                                                  const dxfc_symbol_t *const *symbols, size_t size);

/**
 * Removes symbols from this subscription. The symbols are checked as by dxfc_dxfeedsubscription_add_symbols().
 * Removing a symbol that the subscription does not have, or removing from a closed subscription, does nothing.
 *
 * @param subscription The subscription
 * @param symbols The array of pointers to the symbols
 * @param size The number of the symbols
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeedsubscription_remove_symbols(dxfc_dxfeedsubscription_t subscription,
                                                                     const dxfc_symbol_t *const *symbols, size_t size);

/**
 * Adds a listener of the events of this subscription.
 *
 * <p>A listener is the pair of the function and `user_data`: adding a pair that the subscription already has does
 * nothing, and the same function with another `user_data` is another listener. A listener may be added at any time,
 * before or after the symbols and the attachment. A closed subscription returns DXFC_EC_ILLEGAL_STATE.
 *
 * <p>The listeners are called on a thread of the library, one after another in the order of addition; the calls for
 * one subscription do not overlap. A listener delays the events of its endpoint while it runs: the library reports
 * slow listeners to the error handler (dxfc_set_error_handler()). The function is thread-safe and may be called from
 * a listener: a listener added there is called from the next notification.
 *
 * @param subscription The subscription
 * @param listener The listener to add
 * @param user_data The data passed to the listener, may be `NULL`
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeedsubscription_add_event_listener(
    dxfc_dxfeedsubscription_t subscription, dxfc_dxfeedsubscription_event_listener listener, void *user_data);

/**
 * Removes a listener of the events of this subscription: the pair of the function and `user_data` added by
 * dxfc_dxfeedsubscription_add_event_listener().
 *
 * <p>The listener is not called after this function returns: it waits for the calls of the listener in progress on the
 * other threads, also when another thread removes the same listener at the same time. Called from a listener or another
 * callback of the library, it does not wait, so a call in progress on another thread may still run. Removing a listener
 * that the subscription does not have does nothing; a removed listener can be added again. The function is
 * thread-safe.
 *
 * @param subscription The subscription
 * @param listener The listener to remove
 * @param user_data The data the listener was added with
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeedsubscription_remove_event_listener(
    dxfc_dxfeedsubscription_t subscription, dxfc_dxfeedsubscription_event_listener listener, void *user_data);

/**
 * Closes this subscription: it is detached from all feeds, and its listeners are not called after the function
 * returns (it waits for their calls in progress, except when called from a callback of the library). A closed
 * subscription cannot be used again: adding symbols or listeners and attaching it return DXFC_EC_ILLEGAL_STATE.
 * Closing a closed subscription does nothing. The handle stays valid until dxfc_dxfeedsubscription_free().
 *
 * @param subscription The subscription
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeedsubscription_close(dxfc_dxfeedsubscription_t subscription);

/**
 * Frees the handle of a subscription and closes the subscription, as dxfc_dxfeedsubscription_close().
 *
 * <p>The listeners of the subscription are not called after this function returns: it waits for their calls in
 * progress. Called from a listener or another callback of the library, it does not wait, so a call in progress on
 * another thread may still run; the listener that called the function runs to its end. The handle is invalid
 * afterwards, even when the function fails.
 *
 * @param subscription The subscription to free
 * @return DXFC_EC_SUCCESS, or an error code: the reason is in the last error (dxfc_get_last_error()).
 */
DXFC_EXPORT dxfc_error_code_t dxfc_dxfeedsubscription_free(dxfc_dxfeedsubscription_t subscription);

#ifdef __cplusplus
}
#endif

#endif // DXFEED_NATIVE_API_H_INCLUDED
