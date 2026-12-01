// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/api/DXEndpoint.hpp"
#include "Barrier.hpp"
#include "Handles.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

namespace {

constexpr const char *COMPONENT = "DXEndpoint";

struct EndpointWrapper final {
    std::shared_ptr<DXEndpoint> endpoint{};
    void *userData{};
    std::unordered_map<dxfc_dxendpoint_state_change_listener, std::size_t> listeners{};

    EndpointWrapper(std::shared_ptr<DXEndpoint> wrappedEndpoint, void *listenerUserData)
        : endpoint{std::move(wrappedEndpoint)}, userData{listenerUserData} {
    }
};

using BuilderRegistry = HandleRegistry<dxfc_dxendpoint_builder_t, DXEndpoint::Builder, HandleType::BUILDER>;
using EndpointRegistry = HandleRegistry<dxfc_dxendpoint_t, EndpointWrapper, HandleType::ENDPOINT>;

std::shared_ptr<DXEndpoint::Builder> requireBuilder(dxfc_dxendpoint_builder_t builder, std::string_view name) {
    return BuilderRegistry::getInstance().require(builder, name, "a builder");
}

std::shared_ptr<EndpointWrapper> requireEndpoint(dxfc_dxendpoint_t endpoint) {
    return EndpointRegistry::getInstance().require(endpoint, "endpoint", "an endpoint");
}

void requireOpen(const EndpointWrapper &wrapper) {
    if (wrapper.endpoint->isClosed()) {
        throw CApiError(DXFC_EC_ILLEGAL_STATE, "the endpoint is closed");
    }
}

// The role is taken by reference: copying a value out of the range of the enumeration would load it (see rawEnumValue).
DXEndpoint::Role cApiRoleToRole(const dxfc_dxendpoint_role_t &role) {
    const auto value = rawEnumValue(role);

    switch (value) {
    case DXFC_DXENDPOINT_ROLE_FEED:
        return DXEndpoint::Role::FEED;
    case DXFC_DXENDPOINT_ROLE_ON_DEMAND_FEED:
        return DXEndpoint::Role::ON_DEMAND_FEED;
    case DXFC_DXENDPOINT_ROLE_STREAM_FEED:
        return DXEndpoint::Role::STREAM_FEED;
    case DXFC_DXENDPOINT_ROLE_PUBLISHER:
        return DXEndpoint::Role::PUBLISHER;
    case DXFC_DXENDPOINT_ROLE_STREAM_PUBLISHER:
        return DXEndpoint::Role::STREAM_PUBLISHER;
    case DXFC_DXENDPOINT_ROLE_LOCAL_HUB:
        return DXEndpoint::Role::LOCAL_HUB;
    }

    throw CApiError(DXFC_EC_INVALID_ARGUMENT, "role is out of range: " + std::to_string(value));
}

dxfc_dxendpoint_role_t roleToCApiRole(DXEndpoint::Role role) noexcept {
    switch (role) {
    case DXEndpoint::Role::FEED:
        return DXFC_DXENDPOINT_ROLE_FEED;
    case DXEndpoint::Role::ON_DEMAND_FEED:
        return DXFC_DXENDPOINT_ROLE_ON_DEMAND_FEED;
    case DXEndpoint::Role::STREAM_FEED:
        return DXFC_DXENDPOINT_ROLE_STREAM_FEED;
    case DXEndpoint::Role::PUBLISHER:
        return DXFC_DXENDPOINT_ROLE_PUBLISHER;
    case DXEndpoint::Role::STREAM_PUBLISHER:
        return DXFC_DXENDPOINT_ROLE_STREAM_PUBLISHER;
    case DXEndpoint::Role::LOCAL_HUB:
        return DXFC_DXENDPOINT_ROLE_LOCAL_HUB;
    }

    return DXFC_DXENDPOINT_ROLE_FEED;
}

dxfc_dxendpoint_state_t stateToCApiState(DXEndpoint::State state) noexcept {
    switch (state) {
    case DXEndpoint::State::NOT_CONNECTED:
        return DXFC_DXENDPOINT_STATE_NOT_CONNECTED;
    case DXEndpoint::State::CONNECTING:
        return DXFC_DXENDPOINT_STATE_CONNECTING;
    case DXEndpoint::State::CONNECTED:
        return DXFC_DXENDPOINT_STATE_CONNECTED;
    case DXEndpoint::State::CLOSED:
        return DXFC_DXENDPOINT_STATE_CLOSED;
    }

    return DXFC_DXENDPOINT_STATE_NOT_CONNECTED;
}

// Registers a new endpoint (or a new handle of the default one) and writes its handle.
void addEndpoint(std::shared_ptr<DXEndpoint> endpoint, void *userData, dxfc_dxendpoint_t *endpointHandle) {
    if (!endpoint) {
        throw CApiError(DXFC_EC_ERROR, "the endpoint was not created");
    }

    *endpointHandle =
        EndpointRegistry::getInstance().add(std::make_shared<EndpointWrapper>(std::move(endpoint), userData));
}

} // namespace

} // namespace c_api

DXFCPP_END_NAMESPACE

using namespace dxfcpp::c_api;

dxfc_error_code_t dxfc_dxendpoint_new_builder(DXFC_OUT dxfc_dxendpoint_builder_t *builder) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(builder, "builder");

        *builder = BuilderRegistry::getInstance().add(dxfcpp::DXEndpoint::newBuilder());
    });
}

dxfc_error_code_t dxfc_dxendpoint_builder_with_role(dxfc_dxendpoint_builder_t builder, dxfc_dxendpoint_role_t role) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto object = requireBuilder(builder, "builder");

        object->withRole(cApiRoleToRole(role));
    });
}

dxfc_error_code_t dxfc_dxendpoint_builder_with_name(dxfc_dxendpoint_builder_t builderHandle, const char *name) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto object = requireBuilder(builderHandle, "builderHandle");

        requireNotNull(name, "name");
        object->withName(name);
    });
}

dxfc_error_code_t dxfc_dxendpoint_builder_with_property(dxfc_dxendpoint_builder_t builder, const char *key,
                                                        const char *value) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto object = requireBuilder(builder, "builder");

        requireNotNull(key, "key");
        requireNotNull(value, "value");
        object->withProperty(key, value);
    });
}

dxfc_error_code_t dxfc_dxendpoint_builder_with_properties(dxfc_dxendpoint_builder_t builder,
                                                          const dxfc_dxendpoint_property_t **properties, size_t size) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto object = requireBuilder(builder, "builder");

        if (properties == nullptr && size != 0) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT, "properties is NULL and size is not 0");
        }

        // Every pair is checked before any is set.
        for (std::size_t i = 0; i < size; i++) {
            const auto index = "properties[" + std::to_string(i) + "]";

            requireNotNull(properties[i], index);
            requireNotNull(properties[i]->key, index + ".key");
            requireNotNull(properties[i]->value, index + ".value");
        }

        // A pair that the Java code rejects fails the call; the pairs before it stay set.
        for (std::size_t i = 0; i < size; i++) {
            object->withProperty(properties[i]->key, properties[i]->value);
        }
    });
}

dxfc_error_code_t dxfc_dxendpoint_builder_supports_property(dxfc_dxendpoint_builder_t builder, const char *key,
                                                            DXFC_OUT int *supports) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto object = requireBuilder(builder, "builder");

        requireNotNull(key, "key");
        requireNotNull(supports, "supports");

        const bool result = object->supportsProperty(key);

        *supports = result ? 1 : 0;
    });
}

dxfc_error_code_t dxfc_dxendpoint_builder_build(dxfc_dxendpoint_builder_t builder, void *user_data,
                                                DXFC_OUT dxfc_dxendpoint_t *endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto object = requireBuilder(builder, "builder");

        requireNotNull(endpoint, "endpoint");
        addEndpoint(object->build(), user_data, endpoint);
    });
}

dxfc_error_code_t dxfc_dxendpoint_builder_free(dxfc_dxendpoint_builder_t builder) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(builder, "builder");

        if (!BuilderRegistry::getInstance().remove(builder)) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT,
                            "builder is not a valid handle of a builder (freed, unknown or of another type)");
        }
    });
}

dxfc_error_code_t dxfc_dxendpoint_get_instance(void *user_data, DXFC_OUT dxfc_dxendpoint_t *endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(endpoint, "endpoint");
        addEndpoint(dxfcpp::DXEndpoint::getInstance(), user_data, endpoint);
    });
}

dxfc_error_code_t dxfc_dxendpoint_get_instance2(dxfc_dxendpoint_role_t role, void *user_data,
                                                DXFC_OUT dxfc_dxendpoint_t *endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto cppRole = cApiRoleToRole(role);

        requireNotNull(endpoint, "endpoint");
        addEndpoint(dxfcpp::DXEndpoint::getInstance(cppRole), user_data, endpoint);
    });
}

dxfc_error_code_t dxfc_dxendpoint_create(void *user_data, DXFC_OUT dxfc_dxendpoint_t *endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(endpoint, "endpoint");
        addEndpoint(dxfcpp::DXEndpoint::create(), user_data, endpoint);
    });
}

dxfc_error_code_t dxfc_dxendpoint_create2(dxfc_dxendpoint_role_t role, void *user_data,
                                          DXFC_OUT dxfc_dxendpoint_t *endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto cppRole = cApiRoleToRole(role);

        requireNotNull(endpoint, "endpoint");
        addEndpoint(dxfcpp::DXEndpoint::create(cppRole), user_data, endpoint);
    });
}

dxfc_error_code_t dxfc_dxendpoint_close(dxfc_dxendpoint_t endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireEndpoint(endpoint)->endpoint->close();
    });
}

dxfc_error_code_t dxfc_dxendpoint_close_and_await_termination(dxfc_dxendpoint_t endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireOutsideCallbacks();
        wrapper->endpoint->closeAndAwaitTermination();
    });
}

dxfc_error_code_t dxfc_dxendpoint_get_role(dxfc_dxendpoint_t endpoint, DXFC_OUT dxfc_dxendpoint_role_t *role) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(role, "role");
        *role = roleToCApiRole(wrapper->endpoint->getRole());
    });
}

dxfc_error_code_t dxfc_dxendpoint_user(dxfc_dxendpoint_t endpoint, const char *user) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(user, "user");
        requireOpen(*wrapper);
        wrapper->endpoint->user(user);
    });
}

dxfc_error_code_t dxfc_dxendpoint_password(dxfc_dxendpoint_t endpoint, const char *password) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(password, "password");
        requireOpen(*wrapper);
        wrapper->endpoint->password(password);
    });
}

dxfc_error_code_t dxfc_dxendpoint_connect(dxfc_dxendpoint_t endpoint, const char *address) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(address, "address");
        requireOpen(*wrapper);
        wrapper->endpoint->connect(address);
    });
}

dxfc_error_code_t dxfc_dxendpoint_reconnect(dxfc_dxendpoint_t endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireOpen(*wrapper);
        wrapper->endpoint->reconnect();
    });
}

dxfc_error_code_t dxfc_dxendpoint_disconnect(dxfc_dxendpoint_t endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireEndpoint(endpoint)->endpoint->disconnect();
    });
}

dxfc_error_code_t dxfc_dxendpoint_disconnect_and_clear(dxfc_dxendpoint_t endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireEndpoint(endpoint)->endpoint->disconnectAndClear();
    });
}

dxfc_error_code_t dxfc_dxendpoint_await_processed(dxfc_dxendpoint_t endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireOutsideCallbacks();

        if (!wrapper->endpoint->isClosed()) {
            wrapper->endpoint->awaitProcessed();
        }
    });
}

dxfc_error_code_t dxfc_dxendpoint_await_not_connected(dxfc_dxendpoint_t endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireOutsideCallbacks();

        if (!wrapper->endpoint->isClosed()) {
            wrapper->endpoint->awaitNotConnected();
        }
    });
}

dxfc_error_code_t dxfc_dxendpoint_get_state(dxfc_dxendpoint_t endpoint, DXFC_OUT dxfc_dxendpoint_state_t *state) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(state, "state");
        *state = stateToCApiState(wrapper->endpoint->getState());
    });
}

dxfc_error_code_t dxfc_dxendpoint_add_state_change_listener(dxfc_dxendpoint_t endpoint,
                                                            dxfc_dxendpoint_state_change_listener listener) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(listener, "listener");
        requireOpen(*wrapper);

        if (wrapper->listeners.contains(listener)) {
            return;
        }

        wrapper->listeners[listener] = wrapper->endpoint->onStateChange() +=
            [userData = wrapper->userData, listener](dxfcpp::DXEndpoint::State oldState,
                                                     dxfcpp::DXEndpoint::State newState) {
                listener(stateToCApiState(oldState), stateToCApiState(newState), userData);
            };
    });
}

dxfc_error_code_t dxfc_dxendpoint_remove_state_change_listener(dxfc_dxendpoint_t endpoint,
                                                               dxfc_dxendpoint_state_change_listener listener) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(listener, "listener");

        if (!wrapper->listeners.contains(listener)) {
            return;
        }

        wrapper->endpoint->onStateChange() -= wrapper->listeners[listener];
    });
}

dxfc_error_code_t dxfc_dxendpoint_get_feed(dxfc_dxendpoint_t endpoint, DXFC_OUT dxfc_dxfeed_t *feed) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireEndpoint(endpoint);
        requireNotNull(feed, "feed");

        // TODO: implement
        throw CApiError(DXFC_EC_NOT_IMPLEMENTED, "the feed of the C API is not implemented yet");
    });
}

dxfc_error_code_t dxfc_dxendpoint_get_publisher(dxfc_dxendpoint_t endpoint, DXFC_OUT dxfc_dxpublisher_t *publisher) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireEndpoint(endpoint);
        requireNotNull(publisher, "publisher");

        // TODO: implement
        throw CApiError(DXFC_EC_NOT_IMPLEMENTED, "the publisher of the C API is not implemented yet");
    });
}

dxfc_error_code_t dxfc_dxendpoint_free(dxfc_dxendpoint_t endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(endpoint, "endpoint");

        // The wrapper is released here, outside the lock of the registry; the endpoint is closed with its last
        // reference (the default endpoint is also held by the library and stays open).
        if (!EndpointRegistry::getInstance().remove(endpoint)) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT,
                            "endpoint is not a valid handle of an endpoint (freed, unknown or of another type)");
        }
    });
}
