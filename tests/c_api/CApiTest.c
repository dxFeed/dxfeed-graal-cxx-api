/* Copyright (c) 2026 Devexperts LLC. */
/* SPDX-License-Identifier: MPL-2.0 */

/*
 * The contract of the C API (C_API.md) from a program in C11 that sees only the C header: every NULL argument that the
 * table of the document forbids, the last error of the thread, the handles, the caller buffers and the states of an
 * endpoint. A failed check prints "FAILED" and the program returns 1.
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
    dxfc_dxpublisher_t publisher = (dxfc_dxpublisher_t)(uintptr_t)0x7;

    EXPECT_SUCCESS(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_FEED, NULL, &endpoint));

    /* Not implemented yet: the out handle is not written. */
    EXPECT_FAILURE(dxfc_dxendpoint_get_feed(endpoint, &feed), DXFC_EC_NOT_IMPLEMENTED, "dxfc_dxendpoint_get_feed",
                   "not implemented");
    CHECK(feed == (dxfc_dxfeed_t)(uintptr_t)0x5);
    EXPECT_FAILURE(dxfc_dxendpoint_get_publisher(endpoint, &publisher), DXFC_EC_NOT_IMPLEMENTED,
                   "dxfc_dxendpoint_get_publisher", "not implemented");
    CHECK(publisher == (dxfc_dxpublisher_t)(uintptr_t)0x7);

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

    EXPECT_SUCCESS(dxfc_dxendpoint_free(endpoint));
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

int main(void) {
    printf("C API %d.%d.%d\n", DXFC_API_VERSION_MAJOR, DXFC_API_VERSION_MINOR, DXFC_API_VERSION_PATCH);

    test_last_error();
    test_null_arguments();
    test_handles();
    test_buffers();
    test_java_exception();
    test_states();
    test_waits_inside_a_callback();
    test_two_threads();

    if (atomic_load_value(&failures) != 0) {
        fprintf(stderr, "FAILED: %lld checks\n", atomic_load_value(&failures));

        return 1;
    }

    puts("All checks passed");

    return 0;
}
