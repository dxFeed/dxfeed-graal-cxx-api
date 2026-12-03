/* Copyright (c) 2026 Devexperts LLC. */
/* SPDX-License-Identifier: MPL-2.0 */

/*
 * The contract of the C API (C_API.md) from a program in C11 that sees only the C header: every NULL argument that the
 * table of the document forbids, the last error of the thread, the error handler, the handles, the caller buffers, the
 * states of an endpoint, its listeners and freeing it while they run. A failed check prints "FAILED" and the program
 * returns 1.
 */

#ifndef _WIN32
/* nanosleep is POSIX: strict C11 (no extensions) hides it without this macro. */
#    define _POSIX_C_SOURCE 200809L
#endif

#include <dxfeed_graal_c_api/api.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    include <windows.h>

typedef volatile LONG64 test_atomic_t;
typedef HANDLE test_thread_t;

#    define THREAD_FUNCTION(name) static DWORD WINAPI name(LPVOID argument)
#    define THREAD_RETURN return 0

static long long atomic_load_value(test_atomic_t *value) {
    return InterlockedCompareExchange64(value, 0, 0);
}

static void atomic_store_value(test_atomic_t *value, long long newValue) {
    InterlockedExchange64(value, newValue);
}

static void atomic_increment(test_atomic_t *value) {
    InterlockedIncrement64(value);
}

static void sleep_ms(unsigned milliseconds) {
    Sleep(milliseconds);
}

static int start_thread(test_thread_t *thread, LPTHREAD_START_ROUTINE function) {
    *thread = CreateThread(NULL, 0, function, NULL, 0, NULL);

    return *thread != NULL;
}

static void join_thread(test_thread_t thread) {
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
}
#else
#    include <pthread.h>
#    include <stdatomic.h>
#    include <time.h>

typedef atomic_llong test_atomic_t;
typedef pthread_t test_thread_t;

#    define THREAD_FUNCTION(name) static void *name(void *argument)
#    define THREAD_RETURN return NULL

static long long atomic_load_value(test_atomic_t *value) {
    return atomic_load(value);
}

static void atomic_store_value(test_atomic_t *value, long long newValue) {
    atomic_store(value, newValue);
}

static void atomic_increment(test_atomic_t *value) {
    atomic_fetch_add(value, 1);
}

static void sleep_ms(unsigned milliseconds) {
    struct timespec duration;

    duration.tv_sec = (time_t)(milliseconds / 1000U);
    duration.tv_nsec = (long)(milliseconds % 1000U) * 1000000L;
    nanosleep(&duration, NULL);
}

static int start_thread(test_thread_t *thread, void *(*function)(void *)) {
    return pthread_create(thread, NULL, function, NULL) == 0;
}

static void join_thread(test_thread_t thread) {
    pthread_join(thread, NULL);
}
#endif

/* An address that the Java code rejects when it parses it: an unknown property of the connector. */
static const char *const INVALID_ADDRESS = "127.0.0.1:1[noSuchProperty=1]";

static test_atomic_t failures;

static void check(int condition, const char *text, int line) {
    if (!condition) {
        fprintf(stderr, "FAILED at line %d: %s\n", line, text);
        atomic_increment(&failures);
    }
}

#define CHECK(condition) check((condition) != 0, #condition, __LINE__)

/* Copies a field of the last error; an empty string if it does not fit (the size of the field is checked apart). */
static const char *last_error_field(dxfc_error_field_t field, char *buffer, size_t size) {
    if (dxfc_get_last_error_message(field, buffer, size, NULL) != DXFC_EC_SUCCESS) {
        buffer[0] = '\0';
    }

    return buffer;
}

static void expect_success(dxfc_error_code_t result, const char *text, int line) {
    char message[512];

    check(result == DXFC_EC_SUCCESS, text, line);
    check(dxfc_get_last_error() == DXFC_EC_SUCCESS, "the last error is cleared after a success", line);
    check(last_error_field(DXFC_EF_MESSAGE, message, sizeof(message))[0] == '\0',
          "the message of the last error is empty after a success", line);
}

/* The call failed with the code, the last error has the code, the name of the function and the text. */
static void expect_failure(dxfc_error_code_t result, dxfc_error_code_t code, const char *function, const char *text,
                           const char *call, int line) {
    char message[4096];
    char name[256];

    if (result != code) {
        fprintf(stderr, "FAILED at line %d: %s returned %d, expected %d\n", line, call, (int)result, (int)code);
        atomic_increment(&failures);
    }

    check(dxfc_get_last_error() == code, "the last error has the code of the failure", line);
    check(strcmp(last_error_field(DXFC_EF_FUNCTION, name, sizeof(name)), function) == 0,
          "the last error names the function", line);
    last_error_field(DXFC_EF_MESSAGE, message, sizeof(message));

    if (strncmp(message, function, strlen(function)) != 0 || strstr(message, text) == NULL) {
        fprintf(stderr, "FAILED at line %d: %s: the message '%s' has no '%s'\n", line, call, message, text);
        atomic_increment(&failures);
    }
}

#define EXPECT_SUCCESS(call) expect_success((call), #call, __LINE__)
#define EXPECT_FAILURE(call, code, function, text) expect_failure((call), (code), (function), (text), #call, __LINE__)
#define EXPECT_INVALID(call, function, text) EXPECT_FAILURE(call, DXFC_EC_INVALID_ARGUMENT, function, text)

static void listener(dxfc_dxendpoint_state_t old_state, dxfc_dxendpoint_state_t new_state, void *user_data) {
    (void)old_state;
    (void)new_state;
    (void)user_data;
}

static void test_last_error(void) {
    char buffer[8];
    char text[256];
    size_t required_size = 0;
    const char *const expected = "dxfc_dxendpoint_connect: endpoint is NULL";

    /* A thread that never called a failing function. */
    CHECK(dxfc_get_last_error() == DXFC_EC_SUCCESS);
    CHECK(dxfc_get_last_error_message(DXFC_EF_MESSAGE, buffer, sizeof(buffer), &required_size) == DXFC_EC_SUCCESS);
    CHECK(required_size == 1 && buffer[0] == '\0');

    EXPECT_INVALID(dxfc_dxendpoint_connect(NULL, "127.0.0.1:1"), "dxfc_dxendpoint_connect", "endpoint is NULL");
    CHECK(strcmp(last_error_field(DXFC_EF_MESSAGE, text, sizeof(text)), expected) == 0);
    CHECK(strcmp(last_error_field(DXFC_EF_COMPONENT, text, sizeof(text)), "DXEndpoint") == 0);
    CHECK(last_error_field(DXFC_EF_JAVA_CLASS_NAME, text, sizeof(text))[0] == '\0');
    CHECK(last_error_field(DXFC_EF_JAVA_STACK_TRACE, text, sizeof(text))[0] == '\0');

    /* A message longer than the buffer: the buffer is not changed, the size is reported, the last error stays. */
    memset(buffer, 'x', sizeof(buffer));
    required_size = 0;
    CHECK(dxfc_get_last_error_message(DXFC_EF_MESSAGE, buffer, sizeof(buffer), &required_size) ==
          DXFC_EC_BUFFER_TOO_SMALL);
    CHECK(required_size == strlen(expected) + 1);
    CHECK(memcmp(buffer, "xxxxxxxx", sizeof(buffer)) == 0);
    CHECK(dxfc_get_last_error() == DXFC_EC_INVALID_ARGUMENT);

    /* A query of the size, and the calls that break the rules of the buffer: none of them changes the last error. */
    required_size = 0;
    CHECK(dxfc_get_last_error_message(DXFC_EF_MESSAGE, NULL, 0, &required_size) == DXFC_EC_SUCCESS);
    CHECK(required_size == strlen(expected) + 1);
    CHECK(dxfc_get_last_error_message(DXFC_EF_MESSAGE, NULL, 0, NULL) == DXFC_EC_INVALID_ARGUMENT);
    CHECK(dxfc_get_last_error_message(DXFC_EF_MESSAGE, NULL, 5, &required_size) == DXFC_EC_INVALID_ARGUMENT);
    CHECK(dxfc_get_last_error_message(DXFC_EF_MESSAGE, buffer, 0, NULL) == DXFC_EC_BUFFER_TOO_SMALL);
    CHECK(dxfc_get_last_error_message((dxfc_error_field_t)99, text, sizeof(text), NULL) == DXFC_EC_INVALID_ARGUMENT);
    CHECK(dxfc_get_last_error() == DXFC_EC_INVALID_ARGUMENT);
    CHECK(strcmp(last_error_field(DXFC_EF_MESSAGE, text, sizeof(text)), expected) == 0);

    /* dxfc_clear_last_error() clears it. */
    dxfc_clear_last_error();
    CHECK(dxfc_get_last_error() == DXFC_EC_SUCCESS);
    CHECK(last_error_field(DXFC_EF_MESSAGE, text, sizeof(text))[0] == '\0');
    CHECK(last_error_field(DXFC_EF_FUNCTION, text, sizeof(text))[0] == '\0');

    /* A success after a failure clears the last error. */
    EXPECT_INVALID(dxfc_system_set_property(NULL, "v"), "dxfc_system_set_property", "key is NULL");
    EXPECT_SUCCESS(dxfc_system_set_property("dxfc.c.test.last.error", "v"));
}

static void test_null_arguments(void) {
    dxfc_dxendpoint_builder_t builder = NULL;
    dxfc_dxendpoint_t endpoint = NULL;
    char buffer[64];
    size_t required_size = 0;
    int supports = 0;
    dxfc_dxendpoint_role_t role = DXFC_DXENDPOINT_ROLE_FEED;
    dxfc_dxendpoint_state_t state = DXFC_DXENDPOINT_STATE_NOT_CONNECTED;
    dxfc_dxfeed_t feed = NULL;
    dxfc_dxpublisher_t publisher = NULL;
    dxfc_dxendpoint_property_t property = {"dxfc.c.test.key", "value"};
    dxfc_dxendpoint_property_t null_key = {NULL, "value"};
    dxfc_dxendpoint_property_t null_value = {"dxfc.c.test.key", NULL};
    const dxfc_dxendpoint_property_t *properties[2] = {&property, NULL};

    EXPECT_SUCCESS(dxfc_dxendpoint_new_builder(&builder));
    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_LOCAL_HUB, NULL, &endpoint));

    EXPECT_INVALID(dxfc_system_set_property(NULL, "v"), "dxfc_system_set_property", "key is NULL");
    EXPECT_INVALID(dxfc_system_set_property("k", NULL), "dxfc_system_set_property", "value is NULL");
    EXPECT_INVALID(dxfc_system_get_property(NULL, buffer, sizeof(buffer), &required_size), "dxfc_system_get_property",
                   "key is NULL");

    EXPECT_INVALID(dxfc_dxendpoint_new_builder(NULL), "dxfc_dxendpoint_new_builder", "builder is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_role(NULL, DXFC_DXENDPOINT_ROLE_FEED),
                   "dxfc_dxendpoint_builder_with_role", "builder is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_name(NULL, "name"), "dxfc_dxendpoint_builder_with_name",
                   "builderHandle is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_name(builder, NULL), "dxfc_dxendpoint_builder_with_name",
                   "name is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_property(NULL, "k", "v"), "dxfc_dxendpoint_builder_with_property",
                   "builder is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_property(builder, NULL, "v"), "dxfc_dxendpoint_builder_with_property",
                   "key is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_property(builder, "k", NULL), "dxfc_dxendpoint_builder_with_property",
                   "value is NULL");

    EXPECT_INVALID(dxfc_dxendpoint_builder_with_properties(NULL, properties, 1),
                   "dxfc_dxendpoint_builder_with_properties", "builder is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_properties(builder, NULL, 1),
                   "dxfc_dxendpoint_builder_with_properties", "properties is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_properties(builder, properties, 2),
                   "dxfc_dxendpoint_builder_with_properties", "properties[1] is NULL");
    properties[1] = &null_key;
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_properties(builder, properties, 2),
                   "dxfc_dxendpoint_builder_with_properties", "properties[1].key is NULL");
    properties[1] = &null_value;
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_properties(builder, properties, 2),
                   "dxfc_dxendpoint_builder_with_properties", "properties[1].value is NULL");
    EXPECT_SUCCESS(dxfc_dxendpoint_builder_with_properties(builder, NULL, 0));
    EXPECT_SUCCESS(dxfc_dxendpoint_builder_with_properties(builder, properties, 1));

    EXPECT_INVALID(dxfc_dxendpoint_builder_supports_property(NULL, "k", &supports),
                   "dxfc_dxendpoint_builder_supports_property", "builder is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_supports_property(builder, NULL, &supports),
                   "dxfc_dxendpoint_builder_supports_property", "key is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_supports_property(builder, "k", NULL),
                   "dxfc_dxendpoint_builder_supports_property", "supports is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_build(NULL, NULL, &endpoint), "dxfc_dxendpoint_builder_build",
                   "builder is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_build(builder, NULL, NULL), "dxfc_dxendpoint_builder_build",
                   "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_builder_free(NULL), "dxfc_dxendpoint_builder_free", "builder is NULL");

    EXPECT_INVALID(dxfc_dxendpoint_get_instance(NULL, NULL), "dxfc_dxendpoint_get_instance", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_get_instance2(DXFC_DXENDPOINT_ROLE_FEED, NULL, NULL),
                   "dxfc_dxendpoint_get_instance2", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_create(NULL, NULL), "dxfc_dxendpoint_create", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, NULL, NULL), "dxfc_dxendpoint_create2",
                   "endpoint is NULL");

    EXPECT_INVALID(dxfc_dxendpoint_close(NULL), "dxfc_dxendpoint_close", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_close_and_await_termination(NULL), "dxfc_dxendpoint_close_and_await_termination",
                   "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_get_role(NULL, &role), "dxfc_dxendpoint_get_role", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_get_role(endpoint, NULL), "dxfc_dxendpoint_get_role", "role is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_user(NULL, "user"), "dxfc_dxendpoint_user", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_user(endpoint, NULL), "dxfc_dxendpoint_user", "user is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_password(NULL, "password"), "dxfc_dxendpoint_password", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_password(endpoint, NULL), "dxfc_dxendpoint_password", "password is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_connect(NULL, "127.0.0.1:1"), "dxfc_dxendpoint_connect", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_connect(endpoint, NULL), "dxfc_dxendpoint_connect", "address is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_reconnect(NULL), "dxfc_dxendpoint_reconnect", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_disconnect(NULL), "dxfc_dxendpoint_disconnect", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_disconnect_and_clear(NULL), "dxfc_dxendpoint_disconnect_and_clear",
                   "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_await_processed(NULL), "dxfc_dxendpoint_await_processed", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_await_not_connected(NULL), "dxfc_dxendpoint_await_not_connected",
                   "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_get_state(NULL, &state), "dxfc_dxendpoint_get_state", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_get_state(endpoint, NULL), "dxfc_dxendpoint_get_state", "state is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_add_state_change_listener(NULL, listener),
                   "dxfc_dxendpoint_add_state_change_listener", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_add_state_change_listener(endpoint, NULL),
                   "dxfc_dxendpoint_add_state_change_listener", "listener is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_remove_state_change_listener(NULL, listener),
                   "dxfc_dxendpoint_remove_state_change_listener", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_remove_state_change_listener(endpoint, NULL),
                   "dxfc_dxendpoint_remove_state_change_listener", "listener is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_get_feed(NULL, &feed), "dxfc_dxendpoint_get_feed", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_get_feed(endpoint, NULL), "dxfc_dxendpoint_get_feed", "feed is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_get_publisher(NULL, &publisher), "dxfc_dxendpoint_get_publisher",
                   "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_get_publisher(endpoint, NULL), "dxfc_dxendpoint_get_publisher",
                   "publisher is NULL");
    EXPECT_INVALID(dxfc_dxendpoint_free(NULL), "dxfc_dxendpoint_free", "endpoint is NULL");
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(NULL, NULL, 0), "dxfc_dxpublisher_publish_events",
                   "publisher is NULL");
    EXPECT_SUCCESS(dxfc_dxendpoint_get_publisher(endpoint, &publisher));
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, NULL, 1), "dxfc_dxpublisher_publish_events",
                   "events is NULL");
    EXPECT_SUCCESS(dxfc_dxpublisher_publish_events(publisher, NULL, 0));

    /* A value of an enumeration out of its range; the out handle is not written. */
    endpoint = NULL;
    EXPECT_INVALID(dxfc_dxendpoint_create2((dxfc_dxendpoint_role_t)42, NULL, &endpoint), "dxfc_dxendpoint_create2",
                   "role is out of range");
    CHECK(endpoint == NULL);
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_role(builder, (dxfc_dxendpoint_role_t)-1),
                   "dxfc_dxendpoint_builder_with_role", "role is out of range");

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_LOCAL_HUB, NULL, &endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_close(endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_builder_free(builder));
}

static void test_handles(void) {
    dxfc_dxendpoint_builder_t builder = NULL;
    dxfc_dxendpoint_t endpoint = NULL;
    dxfc_dxendpoint_role_t role = (dxfc_dxendpoint_role_t)77;
    dxfc_dxendpoint_state_t state = (dxfc_dxendpoint_state_t)77;

    EXPECT_SUCCESS(dxfc_dxendpoint_new_builder(&builder));
    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_LOCAL_HUB, NULL, &endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_get_role(endpoint, &role));
    CHECK(role == DXFC_DXENDPOINT_ROLE_LOCAL_HUB);

    /* A handle of another type passed through a cast, and a handle that the library never returned. */
    role = (dxfc_dxendpoint_role_t)77;
    EXPECT_INVALID(dxfc_dxendpoint_get_role((dxfc_dxendpoint_t)builder, &role), "dxfc_dxendpoint_get_role",
                   "endpoint is not a valid handle of an endpoint");
    CHECK(role == (dxfc_dxendpoint_role_t)77);
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_role((dxfc_dxendpoint_builder_t)endpoint, DXFC_DXENDPOINT_ROLE_FEED),
                   "dxfc_dxendpoint_builder_with_role", "builder is not a valid handle of a builder");
    EXPECT_INVALID(dxfc_dxendpoint_free((dxfc_dxendpoint_t)builder), "dxfc_dxendpoint_free",
                   "endpoint is not a valid handle of an endpoint");
    EXPECT_INVALID(dxfc_dxendpoint_close((dxfc_dxendpoint_t)(uintptr_t)0x1234), "dxfc_dxendpoint_close",
                   "endpoint is not a valid handle of an endpoint");

    /* A freed handle and a double free: an error, not a crash. */
    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
    EXPECT_INVALID(dxfc_dxendpoint_get_state(endpoint, &state), "dxfc_dxendpoint_get_state",
                   "endpoint is not a valid handle of an endpoint");
    CHECK(state == (dxfc_dxendpoint_state_t)77);
    EXPECT_INVALID(dxfc_dxendpoint_free(endpoint), "dxfc_dxendpoint_free",
                   "endpoint is not a valid handle of an endpoint");
    EXPECT_SUCCESS(dxfc_dxendpoint_builder_free(builder));
    EXPECT_INVALID(dxfc_dxendpoint_builder_free(builder), "dxfc_dxendpoint_builder_free",
                   "builder is not a valid handle of a builder");
    EXPECT_INVALID(dxfc_dxendpoint_builder_with_name(builder, "name"), "dxfc_dxendpoint_builder_with_name",
                   "builderHandle is not a valid handle of a builder");
}

static void test_buffers(void) {
    char buffer[4];
    char value[16];
    size_t required_size = 0;

    EXPECT_SUCCESS(dxfc_system_set_property("dxfc.c.test.buffer", "0123456789"));

    /* The value is never shortened: the buffer is not changed, the size is reported. */
    memset(buffer, 'x', sizeof(buffer));
    EXPECT_FAILURE(dxfc_system_get_property("dxfc.c.test.buffer", buffer, sizeof(buffer), &required_size),
                   DXFC_EC_BUFFER_TOO_SMALL, "dxfc_system_get_property", "too small");
    CHECK(required_size == 11);
    CHECK(memcmp(buffer, "xxxx", sizeof(buffer)) == 0);

    required_size = 0;
    EXPECT_SUCCESS(dxfc_system_get_property("dxfc.c.test.buffer", NULL, 0, &required_size));
    CHECK(required_size == 11);
    EXPECT_INVALID(dxfc_system_get_property("dxfc.c.test.buffer", NULL, 0, NULL), "dxfc_system_get_property",
                   "required_size is NULL");
    EXPECT_INVALID(dxfc_system_get_property("dxfc.c.test.buffer", NULL, 11, &required_size),
                   "dxfc_system_get_property", "buffer is NULL");

    EXPECT_SUCCESS(dxfc_system_get_property("dxfc.c.test.buffer", value, 11, NULL));
    CHECK(strcmp(value, "0123456789") == 0);

    /* A property that is not set reads as an empty string. */
    required_size = 0;
    EXPECT_SUCCESS(dxfc_system_get_property("dxfc.c.test.not.set", value, sizeof(value), &required_size));
    CHECK(required_size == 1 && value[0] == '\0');
}

static void test_java_exception(void) {
    dxfc_dxendpoint_t endpoint = NULL;
    char text[4096];
    size_t stack_trace_size = 0;

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, NULL, &endpoint));
    EXPECT_FAILURE(dxfc_dxendpoint_connect(endpoint, INVALID_ADDRESS), DXFC_EC_JAVA_EXCEPTION,
                   "dxfc_dxendpoint_connect", "");
    CHECK(last_error_field(DXFC_EF_JAVA_CLASS_NAME, text, sizeof(text))[0] != '\0');
    /* The stack trace may be longer than any fixed buffer: only its size is checked. */
    CHECK(dxfc_get_last_error_message(DXFC_EF_JAVA_STACK_TRACE, NULL, 0, &stack_trace_size) == DXFC_EC_SUCCESS);
    CHECK(stack_trace_size > 1);
    EXPECT_SUCCESS(dxfc_dxendpoint_close(endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
}

static void test_states(void) {
    dxfc_dxendpoint_t endpoint = NULL;
    dxfc_dxendpoint_role_t role = DXFC_DXENDPOINT_ROLE_LOCAL_HUB;
    dxfc_dxendpoint_state_t state = DXFC_DXENDPOINT_STATE_NOT_CONNECTED;
    dxfc_dxfeed_t feed = (dxfc_dxfeed_t)(uintptr_t)0x5;
    dxfc_dxpublisher_t publisher = NULL;
    dxfc_dxpublisher_t closed_publisher = NULL;
    dxfc_quote_t quote;
    const dxfc_event_t *events[1];

    dxfc_quote_init(&quote);
    quote.event.event_symbol = "AAPL";
    events[0] = &quote.event;

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, NULL, &endpoint));

    /* Not implemented yet: the out handle is not written. */
    EXPECT_FAILURE(dxfc_dxendpoint_get_feed(endpoint, &feed), DXFC_EC_NOT_IMPLEMENTED, "dxfc_dxendpoint_get_feed",
                   "not implemented");
    CHECK(feed == (dxfc_dxfeed_t)(uintptr_t)0x5);

    /* A FEED endpoint has a publisher too, as in Java. */
    EXPECT_SUCCESS(dxfc_dxendpoint_get_publisher(endpoint, &publisher));
    CHECK(publisher != NULL);

    EXPECT_SUCCESS(dxfc_dxendpoint_user(endpoint, "user"));
    EXPECT_SUCCESS(dxfc_dxendpoint_password(endpoint, "password"));
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_remove_state_change_listener(endpoint, listener));

    /* close and disconnect are idempotent; the role and the state are read on a closed endpoint. */
    EXPECT_SUCCESS(dxfc_dxendpoint_close(endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_close(endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_get_state(endpoint, &state));
    CHECK(state == DXFC_DXENDPOINT_STATE_CLOSED);
    EXPECT_SUCCESS(dxfc_dxendpoint_get_role(endpoint, &role));
    CHECK(role == DXFC_DXENDPOINT_ROLE_FEED);
    EXPECT_SUCCESS(dxfc_dxendpoint_disconnect(endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_disconnect_and_clear(endpoint));

    EXPECT_FAILURE(dxfc_dxendpoint_connect(endpoint, "127.0.0.1:1"), DXFC_EC_ILLEGAL_STATE, "dxfc_dxendpoint_connect",
                   "the endpoint is closed");
    EXPECT_FAILURE(dxfc_dxendpoint_reconnect(endpoint), DXFC_EC_ILLEGAL_STATE, "dxfc_dxendpoint_reconnect",
                   "the endpoint is closed");
    EXPECT_FAILURE(dxfc_dxendpoint_user(endpoint, "user"), DXFC_EC_ILLEGAL_STATE, "dxfc_dxendpoint_user",
                   "the endpoint is closed");
    EXPECT_FAILURE(dxfc_dxendpoint_password(endpoint, "password"), DXFC_EC_ILLEGAL_STATE,
                   "dxfc_dxendpoint_password", "the endpoint is closed");
    EXPECT_FAILURE(dxfc_dxendpoint_add_state_change_listener(endpoint, listener), DXFC_EC_ILLEGAL_STATE,
                   "dxfc_dxendpoint_add_state_change_listener", "the endpoint is closed");
    EXPECT_SUCCESS(dxfc_dxendpoint_remove_state_change_listener(endpoint, listener));

    /* The waits return at once on a closed endpoint. */
    EXPECT_SUCCESS(dxfc_dxendpoint_await_processed(endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_await_not_connected(endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_close_and_await_termination(endpoint));
    EXPECT_FAILURE(dxfc_dxendpoint_get_feed(endpoint, &feed), DXFC_EC_NOT_IMPLEMENTED, "dxfc_dxendpoint_get_feed",
                   "not implemented");

    /* A closed endpoint returns the same publisher, and publishing through it fails instead of dropping the events. */
    EXPECT_SUCCESS(dxfc_dxendpoint_get_publisher(endpoint, &closed_publisher));
    CHECK(closed_publisher == publisher);
    EXPECT_FAILURE(dxfc_dxpublisher_publish_events(publisher, events, 1), DXFC_EC_ILLEGAL_STATE,
                   "dxfc_dxpublisher_publish_events", "the endpoint of the publisher is closed");
    EXPECT_FAILURE(dxfc_dxpublisher_publish_events(publisher, NULL, 0), DXFC_EC_ILLEGAL_STATE,
                   "dxfc_dxpublisher_publish_events", "the endpoint of the publisher is closed");

    /* The events are checked before the state of the endpoint. */
    quote.event.event_symbol = NULL;
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 1), "dxfc_dxpublisher_publish_events",
                   "events[0].event_symbol is NULL");
    quote.event.event_symbol = "AAPL";

    /* The publisher handle is released with the endpoint handle. */
    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 1), "dxfc_dxpublisher_publish_events",
                   "publisher is not a valid handle of a publisher");
}

/* The helpers of the header: the defaults of a quote and the values derived from its members. */
static void test_quote_helpers(void) {
    dxfc_quote_t quote;

    memset(&quote, 0xAB, sizeof(quote));
    dxfc_quote_init(&quote);
    CHECK(quote.event.struct_size == sizeof(dxfc_quote_t));
    CHECK(quote.event.event_type == DXFC_ET_QUOTE);
    CHECK(quote.event.event_symbol == NULL);
    CHECK(quote.event.event_time == 0);
    CHECK(quote.time_millis_sequence == 0 && quote.time_nano_part == 0);
    CHECK(quote.bid_time == 0 && quote.ask_time == 0);
    CHECK(quote.bid_exchange_code == 0 && quote.ask_exchange_code == 0);
    /* NaN is the only value that differs from itself. */
    CHECK(quote.bid_price != quote.bid_price && quote.bid_size != quote.bid_size);
    CHECK(quote.ask_price != quote.ask_price && quote.ask_size != quote.ask_size);

    /* The later of the two times gives the seconds, time_millis_sequence the milliseconds and the sequence. */
    quote.bid_time = 1700000000123LL;
    quote.ask_time = 1700000005999LL;
    quote.time_millis_sequence = (int32_t)((999U << 22) | 12345U);
    quote.time_nano_part = 678;
    CHECK(dxfc_quote_get_sequence(&quote) == 12345);
    CHECK(dxfc_quote_get_time(&quote) == 1700000005999LL);
    CHECK(dxfc_quote_get_time_nanos(&quote) == 1700000005999000678LL);

    /* A time before the epoch rounds the seconds down. */
    quote.bid_time = -1LL;
    quote.ask_time = -1500LL;
    quote.time_millis_sequence = (int32_t)(999U << 22);
    quote.time_nano_part = 0;
    CHECK(dxfc_quote_get_sequence(&quote) == 0);
    CHECK(dxfc_quote_get_time(&quote) == -1LL);
}

/* The checks of the events before publishing, and the handles of the publisher. */
static void test_publisher(void) {
    dxfc_dxendpoint_t endpoint = NULL;
    dxfc_dxendpoint_t first = NULL;
    dxfc_dxendpoint_t second = NULL;
    dxfc_dxpublisher_t publisher = NULL;
    dxfc_dxpublisher_t again = NULL;
    dxfc_dxpublisher_t first_publisher = NULL;
    dxfc_dxpublisher_t second_publisher = NULL;
    dxfc_quote_t quotes[2];
    const dxfc_event_t *events[2];
    /* A byte that is never valid in UTF-8. */
    static const char invalid_symbol[] = {'A', '\xFF', '\0'};

    dxfc_quote_init(&quotes[0]);
    dxfc_quote_init(&quotes[1]);
    quotes[0].event.event_symbol = "AAPL";
    quotes[0].bid_price = 10.5;
    quotes[1].event.event_symbol = "IBM";
    events[0] = &quotes[0].event;
    events[1] = &quotes[1].event;

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_LOCAL_HUB, NULL, &endpoint));

    /* One publisher handle per endpoint handle. */
    EXPECT_SUCCESS(dxfc_dxendpoint_get_publisher(endpoint, &publisher));
    EXPECT_SUCCESS(dxfc_dxendpoint_get_publisher(endpoint, &again));
    CHECK(publisher != NULL && again == publisher);

    /* A publisher handle is not an endpoint handle. */
    EXPECT_INVALID(dxfc_dxendpoint_close((dxfc_dxendpoint_t)publisher), "dxfc_dxendpoint_close",
                   "endpoint is not a valid handle of an endpoint");
    EXPECT_INVALID(dxfc_dxpublisher_publish_events((dxfc_dxpublisher_t)endpoint, events, 2),
                   "dxfc_dxpublisher_publish_events", "publisher is not a valid handle of a publisher");

    /* Events without subscribers are dropped; an empty array does nothing. */
    EXPECT_SUCCESS(dxfc_dxpublisher_publish_events(publisher, events, 2));
    EXPECT_SUCCESS(dxfc_dxpublisher_publish_events(publisher, events, 0));

    /* Every event is checked before any is published; the message names the index. */
    quotes[1].event.event_symbol = invalid_symbol;
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 2), "dxfc_dxpublisher_publish_events",
                   "events[1].event_symbol: invalid UTF-8");
    quotes[1].event.event_symbol = NULL;
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 2), "dxfc_dxpublisher_publish_events",
                   "events[1].event_symbol is NULL");
    quotes[1].event.event_symbol = "";
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 2), "dxfc_dxpublisher_publish_events",
                   "events[1].event_symbol is empty");
    quotes[1].event.event_symbol = "IBM";

    events[1] = NULL;
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 2), "dxfc_dxpublisher_publish_events",
                   "events[1] is NULL");
    events[1] = &quotes[1].event;

    quotes[0].event.event_type = 0;
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 2), "dxfc_dxpublisher_publish_events",
                   "events[0].event_type is 0, not a type of an event");
    quotes[0].event.event_type = DXFC_ET_QUOTE;

    /* A structure larger than the one of the library (a newer header), and one smaller than its first version. */
    quotes[0].event.struct_size = sizeof(dxfc_quote_t) + 8;
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 2), "dxfc_dxpublisher_publish_events",
                   "events[0].struct_size is");
    quotes[0].event.struct_size = sizeof(dxfc_event_t);
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 2), "dxfc_dxpublisher_publish_events",
                   "events[0].struct_size is");
    quotes[0].event.struct_size = sizeof(dxfc_quote_t);
    EXPECT_SUCCESS(dxfc_dxpublisher_publish_events(publisher, events, 2));

    /* The handles of the default endpoint get publisher handles of their own. */
    EXPECT_SUCCESS(dxfc_dxendpoint_get_instance2(DXFC_DXENDPOINT_ROLE_PUBLISHER, NULL, &first));
    EXPECT_SUCCESS(dxfc_dxendpoint_get_instance2(DXFC_DXENDPOINT_ROLE_PUBLISHER, NULL, &second));
    EXPECT_SUCCESS(dxfc_dxendpoint_get_publisher(first, &first_publisher));
    EXPECT_SUCCESS(dxfc_dxendpoint_get_publisher(second, &second_publisher));
    CHECK(first_publisher != NULL && second_publisher != NULL && first_publisher != second_publisher);
    EXPECT_SUCCESS(dxfc_dxendpoint_free(first));
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(first_publisher, events, 1), "dxfc_dxpublisher_publish_events",
                   "publisher is not a valid handle of a publisher");
    EXPECT_SUCCESS(dxfc_dxpublisher_publish_events(second_publisher, events, 1));
    EXPECT_SUCCESS(dxfc_dxendpoint_free(second));

    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
    EXPECT_INVALID(dxfc_dxpublisher_publish_events(publisher, events, 2), "dxfc_dxpublisher_publish_events",
                   "publisher is not a valid handle of a publisher");
}

/* The handle of the endpoint and the result of the waits inside its listener: 0 not called, 1 all ILLEGAL_STATE, 2
 * another result. */
static test_atomic_t callback_endpoint;
static test_atomic_t callback_result;

static void waiting_listener(dxfc_dxendpoint_state_t old_state, dxfc_dxendpoint_state_t new_state, void *user_data) {
    dxfc_dxendpoint_t endpoint = (dxfc_dxendpoint_t)(uintptr_t)atomic_load_value(&callback_endpoint);
    int illegal = 1;

    (void)old_state;
    (void)user_data;

    if (new_state != DXFC_DXENDPOINT_STATE_CONNECTING || atomic_load_value(&callback_result) != 0) {
        return;
    }

    illegal = illegal && dxfc_dxendpoint_await_not_connected(endpoint) == DXFC_EC_ILLEGAL_STATE;
    illegal = illegal && dxfc_get_last_error() == DXFC_EC_ILLEGAL_STATE;
    illegal = illegal && dxfc_dxendpoint_await_processed(endpoint) == DXFC_EC_ILLEGAL_STATE;
    illegal = illegal && dxfc_dxendpoint_close_and_await_termination(endpoint) == DXFC_EC_ILLEGAL_STATE;
    atomic_store_value(&callback_result, illegal ? 1 : 2);
}

static void test_waits_inside_a_callback(void) {
    dxfc_dxendpoint_t endpoint = NULL;
    dxfc_dxendpoint_state_t state = DXFC_DXENDPOINT_STATE_CLOSED;
    int waited = 0;

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, NULL, &endpoint));
    atomic_store_value(&callback_endpoint, (long long)(uintptr_t)endpoint);
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, waiting_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_connect(endpoint, "127.0.0.1:1"));

    while (atomic_load_value(&callback_result) == 0 && waited < 10000) {
        sleep_ms(10);
        waited += 10;
    }

    CHECK(atomic_load_value(&callback_result) == 1);

    /* close_and_await_termination inside the listener did not close the endpoint. */
    EXPECT_SUCCESS(dxfc_dxendpoint_get_state(endpoint, &state));
    CHECK(state != DXFC_DXENDPOINT_STATE_CLOSED);

    EXPECT_SUCCESS(dxfc_dxendpoint_remove_state_change_listener(endpoint, waiting_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_close(endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
}

enum { THREAD_CALLS = 200 };

static dxfc_dxendpoint_t java_endpoint;
static test_atomic_t threads_ready;

static void wait_for_both_threads(void) {
    atomic_increment(&threads_ready);

    while (atomic_load_value(&threads_ready) < 2) {
        sleep_ms(1);
    }
}

THREAD_FUNCTION(invalid_argument_thread) {
    dxfc_dxendpoint_role_t role = DXFC_DXENDPOINT_ROLE_FEED;
    int i = 0;

    (void)argument;
    wait_for_both_threads();

    for (i = 0; i < THREAD_CALLS; i++) {
        EXPECT_INVALID(dxfc_dxendpoint_get_role(NULL, &role), "dxfc_dxendpoint_get_role", "endpoint is NULL");
    }

    THREAD_RETURN;
}

THREAD_FUNCTION(java_exception_thread) {
    int i = 0;

    (void)argument;
    wait_for_both_threads();

    for (i = 0; i < THREAD_CALLS; i++) {
        EXPECT_FAILURE(dxfc_dxendpoint_connect(java_endpoint, INVALID_ADDRESS), DXFC_EC_JAVA_EXCEPTION,
                       "dxfc_dxendpoint_connect", "");
    }

    THREAD_RETURN;
}

static void test_two_threads(void) {
    test_thread_t first;
    test_thread_t second;

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, NULL, &java_endpoint));

    if (!start_thread(&first, invalid_argument_thread)) {
        CHECK(!"the first thread was not started");

        return;
    }

    if (!start_thread(&second, java_exception_thread)) {
        CHECK(!"the second thread was not started");
        atomic_increment(&threads_ready);
        join_thread(first);

        return;
    }

    join_thread(first);
    join_thread(second);

    /* The errors of the other threads did not reach this one. */
    CHECK(dxfc_get_last_error() == DXFC_EC_SUCCESS);

    EXPECT_SUCCESS(dxfc_dxendpoint_close(java_endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_free(java_endpoint));
}

/* Waits up to 10 seconds until the value reaches the expected one. */
static int wait_for(test_atomic_t *value, long long expected) {
    int waited = 0;

    while (atomic_load_value(value) < expected && waited < 10000) {
        sleep_ms(10);
        waited += 10;
    }

    return atomic_load_value(value) >= expected;
}

/*
 * The error handler. The library reports one message by itself: the INFO line of the versions at the first creation of
 * an endpoint in the process, on the creating thread. So the handler is checked first, and the scenario of a handler
 * that sets the handler again runs in a process of its own (see main).
 */
static int handler_marker;
static test_atomic_t handler_calls;
static test_atomic_t handler_entered;
static test_atomic_t handler_done;
static test_atomic_t handler_fields_valid;

static void blocking_handler(const dxfc_error_info_t *info, void *user_data) {
    dxfc_dxendpoint_role_t role = DXFC_DXENDPOINT_ROLE_FEED;
    int valid = 1;

    atomic_increment(&handler_calls);

    valid = valid && user_data == &handler_marker;
    valid = valid && info->struct_size == sizeof(dxfc_error_info_t);
    valid = valid && info->level == DXFC_EL_INFO;
    valid = valid && info->id >= 1 && info->time > 0;
    valid = valid && info->component != NULL && strcmp(info->component, "DXEndpoint") == 0;
    valid = valid && info->message != NULL && strstr(info->message, "dxFeed Graal") != NULL;
    valid = valid && info->location != NULL && info->java_class_name != NULL && info->java_class_name[0] == '\0';
    valid = valid && info->java_stack_trace != NULL && info->java_stack_trace[0] == '\0';

    /* The handler may call the library. */
    valid = valid && dxfc_dxendpoint_get_role(NULL, &role) == DXFC_EC_INVALID_ARGUMENT;
    valid = valid && dxfc_get_last_error() == DXFC_EC_INVALID_ARGUMENT;
    atomic_store_value(&handler_fields_valid, valid ? 1 : 2);

    /* Long enough for the main thread to replace the handler meanwhile: the replacement waits for this call. */
    atomic_store_value(&handler_entered, 1);
    sleep_ms(300);
    atomic_store_value(&handler_done, 1);
}

THREAD_FUNCTION(first_endpoint_thread) {
    dxfc_dxendpoint_t endpoint = NULL;

    (void)argument;
    EXPECT_SUCCESS(dxfc_dxendpoint_create(NULL, &endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));

    THREAD_RETURN;
}

static void test_error_handler(void) {
    test_thread_t thread;

    EXPECT_SUCCESS(dxfc_set_error_handler(blocking_handler, &handler_marker));

    if (!start_thread(&thread, first_endpoint_thread)) {
        CHECK(!"the thread was not started");

        return;
    }

    CHECK(wait_for(&handler_entered, 1));

    /* Called outside callbacks, the replacement returns after the running call of the previous handler. */
    EXPECT_SUCCESS(dxfc_set_error_handler(NULL, NULL));
    CHECK(atomic_load_value(&handler_done) == 1);

    join_thread(thread);
    CHECK(atomic_load_value(&handler_calls) == 1);
    CHECK(atomic_load_value(&handler_fields_valid) == 1);
}

static test_atomic_t reentry_calls;
static test_atomic_t reentry_results_valid;

static void reentrant_handler(const dxfc_error_info_t *info, void *user_data) {
    int valid = 1;

    (void)info;
    (void)user_data;
    atomic_increment(&reentry_calls);

    /* Inside the handler, replacing it does not wait for the call that runs on this thread. */
    valid = valid && dxfc_set_error_handler(reentrant_handler, NULL) == DXFC_EC_SUCCESS;
    valid = valid && dxfc_set_error_handler(NULL, NULL) == DXFC_EC_SUCCESS;
    atomic_store_value(&reentry_results_valid, valid ? 1 : 2);
}

/* A process of its own: the handler that receives the INFO line sets the handler from inside. */
static void test_error_handler_reentry(void) {
    dxfc_dxendpoint_t endpoint = NULL;

    EXPECT_SUCCESS(dxfc_set_error_handler(reentrant_handler, NULL));
    EXPECT_SUCCESS(dxfc_dxendpoint_create(NULL, &endpoint));
    CHECK(atomic_load_value(&reentry_calls) == 1);
    CHECK(atomic_load_value(&reentry_results_valid) == 1);
    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
    EXPECT_SUCCESS(dxfc_set_error_handler(NULL, NULL));
}

/*
 * Listeners added, added again, removed and added again: each is called once per change. The calls of the first
 * listener are compared with those of a listener added once, so the retries of the connection do not matter.
 */
static int listener_marker;
static test_atomic_t first_listener_calls;
static test_atomic_t second_listener_calls;
static test_atomic_t listener_user_data_valid;

static void count_connecting(test_atomic_t *calls, dxfc_dxendpoint_state_t new_state, void *user_data) {
    if (user_data != &listener_marker) {
        atomic_store_value(&listener_user_data_valid, 2);
    }

    if (new_state == DXFC_DXENDPOINT_STATE_CONNECTING) {
        atomic_increment(calls);
    }
}

static void first_listener(dxfc_dxendpoint_state_t old_state, dxfc_dxendpoint_state_t new_state, void *user_data) {
    (void)old_state;
    count_connecting(&first_listener_calls, new_state, user_data);
}

static void second_listener(dxfc_dxendpoint_state_t old_state, dxfc_dxendpoint_state_t new_state, void *user_data) {
    (void)old_state;
    count_connecting(&second_listener_calls, new_state, user_data);
}

static void test_listeners(void) {
    dxfc_dxendpoint_t endpoint = NULL;
    long long calls = 0;

    atomic_store_value(&listener_user_data_valid, 1);
    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, &listener_marker, &endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, first_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, first_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_remove_state_change_listener(endpoint, first_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_remove_state_change_listener(endpoint, first_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, first_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, first_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, second_listener));

    EXPECT_SUCCESS(dxfc_dxendpoint_connect(endpoint, "127.0.0.1:1"));
    CHECK(wait_for(&second_listener_calls, 1));
    EXPECT_SUCCESS(dxfc_dxendpoint_disconnect(endpoint));
    sleep_ms(200);
    CHECK(atomic_load_value(&first_listener_calls) == atomic_load_value(&second_listener_calls));
    CHECK(atomic_load_value(&first_listener_calls) >= 1);

    /* A removed listener is not called. */
    EXPECT_SUCCESS(dxfc_dxendpoint_remove_state_change_listener(endpoint, first_listener));
    calls = atomic_load_value(&second_listener_calls);
    EXPECT_SUCCESS(dxfc_dxendpoint_connect(endpoint, "127.0.0.1:1"));
    CHECK(wait_for(&second_listener_calls, calls + 1));
    EXPECT_SUCCESS(dxfc_dxendpoint_disconnect(endpoint));
    sleep_ms(200);
    CHECK(atomic_load_value(&first_listener_calls) < atomic_load_value(&second_listener_calls));

    CHECK(atomic_load_value(&listener_user_data_valid) == 1);
    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
}

/* free() from another thread while the listener runs: it waits for the call, and the listener is not called again. */
static test_atomic_t slow_listener_calls;
static test_atomic_t slow_listener_entered;
static test_atomic_t slow_listener_done;

static void slow_listener(dxfc_dxendpoint_state_t old_state, dxfc_dxendpoint_state_t new_state, void *user_data) {
    (void)old_state;
    (void)new_state;
    (void)user_data;
    atomic_increment(&slow_listener_calls);

    if (atomic_load_value(&slow_listener_entered) == 0) {
        atomic_store_value(&slow_listener_entered, 1);
        sleep_ms(300);
        atomic_store_value(&slow_listener_done, 1);
    }
}

static void test_free_waits_for_listeners(void) {
    dxfc_dxendpoint_t endpoint = NULL;
    long long calls = 0;

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, NULL, &endpoint));
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, slow_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_connect(endpoint, "127.0.0.1:1"));
    CHECK(wait_for(&slow_listener_entered, 1));

    /* Freed while connecting, without removing the listener or closing the endpoint first. */
    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
    CHECK(atomic_load_value(&slow_listener_done) == 1);

    calls = atomic_load_value(&slow_listener_calls);
    sleep_ms(200);
    CHECK(atomic_load_value(&slow_listener_calls) == calls);
}

/* free() from a listener of the same handle: no deadlock, and the listener is not called again. */
static test_atomic_t freeing_endpoint;
static test_atomic_t freeing_listener_calls;
static test_atomic_t freeing_listener_result;

static void freeing_listener(dxfc_dxendpoint_state_t old_state, dxfc_dxendpoint_state_t new_state, void *user_data) {
    dxfc_dxendpoint_t endpoint = (dxfc_dxendpoint_t)(uintptr_t)atomic_load_value(&freeing_endpoint);

    (void)old_state;
    (void)new_state;
    (void)user_data;
    atomic_increment(&freeing_listener_calls);

    if (atomic_load_value(&freeing_listener_result) == 0) {
        atomic_store_value(&freeing_listener_result, dxfc_dxendpoint_free(endpoint) == DXFC_EC_SUCCESS ? 1 : 2);
    }
}

static void test_free_from_listener(void) {
    dxfc_dxendpoint_t endpoint = NULL;
    dxfc_dxendpoint_state_t state = DXFC_DXENDPOINT_STATE_NOT_CONNECTED;

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, NULL, &endpoint));
    atomic_store_value(&freeing_endpoint, (long long)(uintptr_t)endpoint);
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(endpoint, freeing_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_connect(endpoint, "127.0.0.1:1"));
    CHECK(wait_for(&freeing_listener_result, 1));
    CHECK(atomic_load_value(&freeing_listener_result) == 1);

    sleep_ms(200);
    CHECK(atomic_load_value(&freeing_listener_calls) == 1);
    EXPECT_INVALID(dxfc_dxendpoint_get_state(endpoint, &state), "dxfc_dxendpoint_get_state", "not a valid handle");
}

/* Listeners added and removed on two threads while a third connects and disconnects (run under ThreadSanitizer). */
enum { STRESS_ITERATIONS = 100 };

static dxfc_dxendpoint_t stress_endpoint;
static test_atomic_t stress_threads_ready;

static void wait_for_stress_threads(void) {
    atomic_increment(&stress_threads_ready);

    while (atomic_load_value(&stress_threads_ready) < 3) {
        sleep_ms(1);
    }
}

static void stress_add_remove(dxfc_dxendpoint_state_change_listener stress_listener) {
    int i = 0;

    wait_for_stress_threads();

    for (i = 0; i < STRESS_ITERATIONS; i++) {
        EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(stress_endpoint, stress_listener));
        EXPECT_SUCCESS(dxfc_dxendpoint_remove_state_change_listener(stress_endpoint, stress_listener));
    }
}

THREAD_FUNCTION(stress_first_thread) {
    (void)argument;
    stress_add_remove(first_listener);

    THREAD_RETURN;
}

THREAD_FUNCTION(stress_second_thread) {
    (void)argument;
    stress_add_remove(second_listener);

    THREAD_RETURN;
}

THREAD_FUNCTION(stress_connect_thread) {
    int i = 0;

    (void)argument;
    wait_for_stress_threads();

    for (i = 0; i < STRESS_ITERATIONS; i++) {
        EXPECT_SUCCESS(dxfc_dxendpoint_connect(stress_endpoint, "127.0.0.1:1"));
        EXPECT_SUCCESS(dxfc_dxendpoint_disconnect(stress_endpoint));
    }

    THREAD_RETURN;
}

static void test_listener_threads(void) {
    test_thread_t threads[3];
    int started[3];
    int i = 0;

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, &listener_marker, &stress_endpoint));

    started[0] = start_thread(&threads[0], stress_first_thread);
    started[1] = start_thread(&threads[1], stress_second_thread);
    started[2] = start_thread(&threads[2], stress_connect_thread);

    for (i = 0; i < 3; i++) {
        if (!started[i]) {
            CHECK(!"a thread was not started");
            /* The started threads do not wait for it. */
            atomic_increment(&stress_threads_ready);
        }
    }

    for (i = 0; i < 3; i++) {
        if (started[i]) {
            join_thread(threads[i]);
        }
    }

    /* Freed with a listener left on it. */
    EXPECT_SUCCESS(dxfc_dxendpoint_add_state_change_listener(stress_endpoint, second_listener));
    EXPECT_SUCCESS(dxfc_dxendpoint_free(stress_endpoint));
}

/* The default endpoint is shared by the process: freeing one of its handles does not close it. */
static void test_free_default_endpoint(void) {
    dxfc_dxendpoint_t first = NULL;
    dxfc_dxendpoint_t second = NULL;
    dxfc_dxendpoint_state_t state = DXFC_DXENDPOINT_STATE_CLOSED;

    EXPECT_SUCCESS(dxfc_dxendpoint_get_instance2(DXFC_DXENDPOINT_ROLE_FEED, NULL, &first));
    EXPECT_SUCCESS(dxfc_dxendpoint_get_instance2(DXFC_DXENDPOINT_ROLE_FEED, NULL, &second));
    EXPECT_SUCCESS(dxfc_dxendpoint_free(first));
    EXPECT_SUCCESS(dxfc_dxendpoint_get_state(second, &state));
    CHECK(state != DXFC_DXENDPOINT_STATE_CLOSED);
    EXPECT_SUCCESS(dxfc_dxendpoint_free(second));
}

static void test_c_api(void) {
    test_last_error();
    test_null_arguments();
    test_handles();
    test_buffers();
    test_java_exception();
    test_states();
    test_quote_helpers();
    test_publisher();
    test_waits_inside_a_callback();
    test_two_threads();
    test_listeners();
    test_free_waits_for_listeners();
    test_free_from_listener();
    test_listener_threads();
    test_free_default_endpoint();
}

int main(int argc, char **argv) {
    printf("C API %d.%d.%d\n", DXFC_API_VERSION_MAJOR, DXFC_API_VERSION_MINOR, DXFC_API_VERSION_PATCH);

    if (argc > 1 && strcmp(argv[1], "error-handler-reentry") == 0) {
        test_error_handler_reentry();
    } else {
        /* First: the INFO line of the versions comes with the first endpoint of the process. */
        test_error_handler();
        test_c_api();
    }

    if (atomic_load_value(&failures) != 0) {
        fprintf(stderr, "FAILED: %lld checks\n", atomic_load_value(&failures));

        return 1;
    }

    puts("All checks passed");

    return 0;
}
