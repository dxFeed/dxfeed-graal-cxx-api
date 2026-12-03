// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// A C program on the C API: a system property set and read back, a LOCAL_HUB endpoint created, its role read, a
// subscription with a listener created through its feed, a quote published through it, the subscription freed, the
// endpoint closed and freed. It is compiled as C, so the header must be valid C and the library must link into a C
// program.

#include <dxfeed_graal_c_api/api.h>

#include <stdio.h>
#include <string.h>

#define CHECK(call)                                                                                                    \
    do {                                                                                                               \
        if ((call) != DXFC_EC_SUCCESS) {                                                                               \
            fprintf(stderr, "%s failed\n", #call);                                                                     \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

static void listener(dxfc_dxfeedsubscription_t subscription, const dxfc_event_t *const *events, size_t size,
                     void *user_data) {
    (void)subscription;
    (void)events;
    (void)size;
    (void)user_data;
}

int main(void) {
    char value[16] = {0};
    dxfc_dxendpoint_t endpoint = NULL;
    dxfc_dxendpoint_role_t role = DXFC_DXENDPOINT_ROLE_FEED;
    dxfc_dxfeed_t feed = NULL;
    dxfc_dxfeedsubscription_t subscription = NULL;
    const dxfc_event_type_t event_type = DXFC_ET_QUOTE;
    dxfc_symbol_t symbol;
    const dxfc_symbol_t *symbols[1];
    dxfc_dxpublisher_t publisher = NULL;
    dxfc_quote_t quote;
    const dxfc_event_t *events[1];

    printf("C API %d.%d.%d\n", DXFC_API_VERSION_MAJOR, DXFC_API_VERSION_MINOR, DXFC_API_VERSION_PATCH);

    CHECK(dxfc_system_set_property("dxfc.consumer.check", "yes"));
    CHECK(dxfc_system_get_property("dxfc.consumer.check", value, sizeof(value), NULL));

    if (strcmp(value, "yes") != 0) {
        fprintf(stderr, "The system property is '%s', not 'yes'\n", value);

        return 1;
    }

    CHECK(dxfc_dxendpoint_create2(DXFC_DXENDPOINT_ROLE_LOCAL_HUB, NULL, &endpoint));
    CHECK(dxfc_dxendpoint_get_role(endpoint, &role));

    if (role != DXFC_DXENDPOINT_ROLE_LOCAL_HUB) {
        fprintf(stderr, "The role of the endpoint is %d, not LOCAL_HUB\n", (int)role);

        return 1;
    }

    CHECK(dxfc_dxendpoint_get_feed(endpoint, &feed));
    CHECK(dxfc_dxfeed_create_subscription(feed, &event_type, 1, &subscription));
    CHECK(dxfc_dxfeedsubscription_add_event_listener(subscription, listener, NULL));
    symbol.struct_size = sizeof(symbol);
    symbol.kind = DXFC_SK_STRING;
    symbol.string = "AAPL";
    symbols[0] = &symbol;
    CHECK(dxfc_dxfeedsubscription_add_symbols(subscription, symbols, 1));

    CHECK(dxfc_dxendpoint_get_publisher(endpoint, &publisher));
    dxfc_quote_init(&quote);
    quote.event.event_symbol = "AAPL";
    quote.bid_price = 10.5;
    events[0] = &quote.event;
    CHECK(dxfc_dxpublisher_publish_events(publisher, events, 1));

    CHECK(dxfc_dxfeedsubscription_free(subscription));
    CHECK(dxfc_dxendpoint_close_and_await_termination(endpoint));
    CHECK(dxfc_dxendpoint_free(endpoint));
    puts("OK");

    return 0;
}
