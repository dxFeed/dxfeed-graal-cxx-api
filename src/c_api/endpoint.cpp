// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/api/DXEndpoint.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/ErrorManager.hpp"
#include "../../include/dxfeed_graal_cpp_api/util/Handler.hpp"
#include "../internal/CallbackBarrier.hpp"
#include "Barrier.hpp"
#include "Handles.hpp"
#include "feed.hpp"
#include "publisher.hpp"

#include <condition_variable>
#include <cstddef>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

namespace {

constexpr const char *COMPONENT = "DXEndpoint";

using StateChangeHandler = SimpleHandler<void(DXEndpoint::State, DXEndpoint::State)>;

// The object behind an endpoint handle. A call holds it while it runs, so it may outlive dxfc_dxendpoint_free().
struct EndpointWrapper final {
    const std::shared_ptr<DXEndpoint> endpoint;
    void *const userData;

    // The endpoint of dxfc_dxendpoint_create(), dxfc_dxendpoint_create2() or dxfc_dxendpoint_builder_build(): the
    // handle owns it. The default endpoint is shared by the process and stays open.
    const bool owned;

    std::mutex mutex{};

    // The listeners added through this handle, by the id of their registration in the handler of the endpoint.
    // Guarded by mutex.
    std::unordered_map<dxfc_dxendpoint_state_change_listener, std::size_t> listeners{};

    // dxfc_dxendpoint_free() has released the handle: no listener is added anymore. Guarded by mutex.
    bool freed{};

    // The listeners being removed (see ListenerRemoval). A listener added again and removed again while its first
    // removal is in progress is in it twice. Guarded by mutex.
    std::unordered_multiset<dxfc_dxendpoint_state_change_listener> removing{};
    std::condition_variable removalsEnded{};

    // The feed handle of this endpoint handle, created by the first dxfc_dxendpoint_get_feed() and released by
    // dxfc_dxendpoint_free(). Guarded by mutex.
    dxfc_dxfeed_t feed{};

    // The publisher handle of this endpoint handle, created by the first dxfc_dxendpoint_get_publisher() and released
    // by dxfc_dxendpoint_free(). Guarded by mutex.
    dxfc_dxpublisher_t publisher{};

    EndpointWrapper(std::shared_ptr<DXEndpoint> wrappedEndpoint, void *listenerUserData, bool ownsEndpoint) noexcept
        : endpoint{std::move(wrappedEndpoint)}, userData{listenerUserData}, owned{ownsEndpoint} {
    }
};

// Closes an owned endpoint when released. dxfc_dxendpoint_free() passes it to releaseOutsideCallbacks(), so an endpoint
// freed from a callback of the library is closed on another thread, not inside its own notification.
struct EndpointCloser final {
    const std::shared_ptr<DXEndpoint> endpoint;

    explicit EndpointCloser(std::shared_ptr<DXEndpoint> closedEndpoint) noexcept : endpoint{std::move(closedEndpoint)} {
    }

    ~EndpointCloser() noexcept {
        try {
            endpoint->close();
        } catch (...) {
            ErrorManager::reportException(COMPONENT, std::current_exception());
        }
    }

    EndpointCloser(const EndpointCloser &) = delete;
    EndpointCloser &operator=(const EndpointCloser &) = delete;
};

// A removal of a listener, from taking its entry out of the map of the handle until its registration is removed from
// the endpoint. The listener is in the removing set of the wrapper meanwhile, and dxfc_dxendpoint_free() and another
// removal of the same listener wait for it: the entry is not in the map in the meantime, so a listener being removed
// on another thread would otherwise be called after they return.
struct ListenerRemoval final {
    EndpointWrapper &wrapper;
    const dxfc_dxendpoint_state_change_listener listener;

    // Called under the mutex of the wrapper, with the listener already in the removing set.
    ListenerRemoval(EndpointWrapper &removalWrapper, dxfc_dxendpoint_state_change_listener removedListener) noexcept
        : wrapper{removalWrapper}, listener{removedListener} {
    }

    ~ListenerRemoval() noexcept {
        {
            std::lock_guard lock{wrapper.mutex};

            // One entry: another removal of the same listener may still be in progress.
            wrapper.removing.erase(wrapper.removing.find(listener));
        }

        wrapper.removalsEnded.notify_all();
    }

    ListenerRemoval(const ListenerRemoval &) = delete;
    ListenerRemoval &operator=(const ListenerRemoval &) = delete;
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
void addEndpoint(std::shared_ptr<DXEndpoint> endpoint, void *userData, bool owned, dxfc_dxendpoint_t *endpointHandle) {
    if (!endpoint) {
        throw CApiError(DXFC_EC_ERROR, "the endpoint was not created");
    }

    *endpointHandle =
        EndpointRegistry::getInstance().add(std::make_shared<EndpointWrapper>(std::move(endpoint), userData, owned));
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
        addEndpoint(object->build(), user_data, true, endpoint);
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
        addEndpoint(dxfcpp::DXEndpoint::getInstance(), user_data, false, endpoint);
    });
}

dxfc_error_code_t dxfc_dxendpoint_get_instance2(dxfc_dxendpoint_role_t role, void *user_data,
                                                DXFC_OUT dxfc_dxendpoint_t *endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto cppRole = cApiRoleToRole(role);

        requireNotNull(endpoint, "endpoint");
        addEndpoint(dxfcpp::DXEndpoint::getInstance(cppRole), user_data, false, endpoint);
    });
}

dxfc_error_code_t dxfc_dxendpoint_create(void *user_data, DXFC_OUT dxfc_dxendpoint_t *endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(endpoint, "endpoint");
        addEndpoint(dxfcpp::DXEndpoint::create(), user_data, true, endpoint);
    });
}

dxfc_error_code_t dxfc_dxendpoint_create2(dxfc_dxendpoint_role_t role, void *user_data,
                                          DXFC_OUT dxfc_dxendpoint_t *endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto cppRole = cApiRoleToRole(role);

        requireNotNull(endpoint, "endpoint");
        addEndpoint(dxfcpp::DXEndpoint::create(cppRole), user_data, true, endpoint);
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

        // The registration runs under the lock, so a concurrent remove or free sees the listener with its id. Adding
        // does not wait for calls, so the lock is not held over a wait.
        std::lock_guard lock{wrapper->mutex};

        if (wrapper->freed) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT, "endpoint is freed");
        }

        // The slot is allocated first: once the listener is registered, nothing below can fail.
        const auto [slot, inserted] = wrapper->listeners.try_emplace(listener, StateChangeHandler::FAKE_ID);

        if (!inserted) {
            return;
        }

        std::size_t id{StateChangeHandler::FAKE_ID};

        try {
            id = wrapper->endpoint->onStateChange() +=
                [userData = wrapper->userData, listener](dxfcpp::DXEndpoint::State oldState,
                                                         dxfcpp::DXEndpoint::State newState) {
                    listener(stateToCApiState(oldState), stateToCApiState(newState), userData);
                };
        } catch (...) {
            wrapper->listeners.erase(slot);

            throw;
        }

        if (id == StateChangeHandler::FAKE_ID) {
            wrapper->listeners.erase(slot);

            throw CApiError(DXFC_EC_ERROR, "the ids of the listeners of the endpoint are exhausted");
        }

        slot->second = id;
    });
}

dxfc_error_code_t dxfc_dxendpoint_remove_state_change_listener(dxfc_dxendpoint_t endpoint,
                                                               dxfc_dxendpoint_state_change_listener listener) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(listener, "listener");

        decltype(wrapper->listeners)::node_type removed{};
        std::optional<ListenerRemoval> removal{};

        {
            std::unique_lock lock{wrapper->mutex};

            // Another thread removing the same listener may still be waiting for its call: this removal waits for it
            // too, except inside a callback of the library, where the call waited for may be this very one. A removal
            // that failed puts the listener back, and it is removed here then.
            while (wrapper->listeners.find(listener) == wrapper->listeners.end()) {
                if (wrapper->removing.find(listener) == wrapper->removing.end() ||
                    dxfcpp::ListenerCallScope::isActive()) {
                    return;
                }

                wrapper->removalsEnded.wait(lock);
            }

            // Into the set first: once the listener is out of the map, nothing below can fail.
            wrapper->removing.insert(listener);
            removed = wrapper->listeners.extract(listener);
            removal.emplace(*wrapper, listener);
        }

        // Outside the lock: the removal waits for the calls of the listener in progress, and such a call may add or
        // remove listeners of this endpoint.
        try {
            wrapper->endpoint->onStateChange() -= removed.mapped();
        } catch (...) {
            // Not removed: the listener is kept, unless it was added again meanwhile.
            std::lock_guard lock{wrapper->mutex};

            wrapper->listeners.insert(std::move(removed));

            throw;
        }
    });
}

dxfc_error_code_t dxfc_dxendpoint_get_feed(dxfc_dxendpoint_t endpoint, DXFC_OUT dxfc_dxfeed_t *feed) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(feed, "feed");

        // The feed of a closed endpoint is returned too, as in Java: creating or attaching a subscription through it
        // fails. The Java call is made outside the mutex of the wrapper, which the callbacks of the endpoint take.
        auto feedWrapper = std::make_shared<FeedWrapper>(wrapper->endpoint, wrapper->endpoint->getFeed());

        std::lock_guard lock{wrapper->mutex};

        // dxfc_dxendpoint_free() has released the handle meanwhile: a new feed handle would never be released.
        if (wrapper->freed) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT,
                            "endpoint is not a valid handle of an endpoint (freed, unknown or of another type)");
        }

        if (wrapper->feed == nullptr) {
            wrapper->feed = FeedRegistry::getInstance().add(std::move(feedWrapper));
        }

        *feed = wrapper->feed;
    });
}

dxfc_error_code_t dxfc_dxendpoint_get_publisher(dxfc_dxendpoint_t endpoint, DXFC_OUT dxfc_dxpublisher_t *publisher) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireEndpoint(endpoint);

        requireNotNull(publisher, "publisher");

        // The publisher of a closed endpoint is returned too, as in Java: publishing through it fails. The Java call is
        // made outside the mutex of the wrapper, which the callbacks of the endpoint take.
        auto publisherWrapper =
            std::make_shared<PublisherWrapper>(wrapper->endpoint, wrapper->endpoint->getPublisher());

        std::lock_guard lock{wrapper->mutex};

        // dxfc_dxendpoint_free() has released the handle meanwhile: a new publisher handle would never be released.
        if (wrapper->freed) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT,
                            "endpoint is not a valid handle of an endpoint (freed, unknown or of another type)");
        }

        if (wrapper->publisher == nullptr) {
            wrapper->publisher = PublisherRegistry::getInstance().add(std::move(publisherWrapper));
        }

        *publisher = wrapper->publisher;
    });
}

dxfc_error_code_t dxfc_dxendpoint_free(dxfc_dxendpoint_t endpoint) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(endpoint, "endpoint");

        // The handle is invalid from here on; a call in progress on another thread keeps the wrapper alive.
        const auto wrapper = EndpointRegistry::getInstance().remove(endpoint);

        if (!wrapper) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT,
                            "endpoint is not a valid handle of an endpoint (freed, unknown or of another type)");
        }

        decltype(wrapper->listeners) listeners{};
        dxfc_dxfeed_t feed{};
        dxfc_dxpublisher_t publisher{};

        {
            std::lock_guard lock{wrapper->mutex};

            wrapper->freed = true;
            feed = wrapper->feed;
            publisher = wrapper->publisher;
        }

        // The handles borrowed from the endpoint handle are invalid before the endpoint is closed. A call in progress
        // with one of them keeps its wrapper alive.
        if (feed != nullptr) {
            FeedRegistry::getInstance().remove(feed);
        }

        if (publisher != nullptr) {
            PublisherRegistry::getInstance().remove(publisher);
        }

        // Inside a callback of the library nothing waits: a removal in progress on another thread may be waiting for
        // this very call.
        const bool waits = !dxfcpp::ListenerCallScope::isActive();

        // The listeners of the handle are removed: they are not called after this function returns, except a call in
        // progress when it is called from a callback of the library. The removals in progress on other threads end
        // first; one that fails puts its listener back, and it is removed on the next pass. The handle is already
        // freed, so a failure is reported rather than returned.
        while (true) {
            {
                std::unique_lock lock{wrapper->mutex};

                if (waits) {
                    wrapper->removalsEnded.wait(lock, [&wrapper] {
                        return wrapper->removing.empty();
                    });
                }

                listeners.swap(wrapper->listeners);
            }

            if (listeners.empty()) {
                break;
            }

            for (const auto &[listener, id] : listeners) {
                try {
                    wrapper->endpoint->onStateChange() -= id;
                } catch (...) {
                    dxfcpp::ErrorManager::reportException(COMPONENT, std::current_exception());
                }
            }

            listeners.clear();
        }

        // The endpoint of the handle is closed; the default endpoint is shared by the process and stays open.
        if (!wrapper->owned) {
            return;
        }

        std::shared_ptr<EndpointCloser> closer{};

        try {
            closer = std::make_shared<EndpointCloser>(wrapper->endpoint);
        } catch (...) {
            // std::bad_alloc: the endpoint is closed here.
            [[maybe_unused]] const EndpointCloser inlineCloser{wrapper->endpoint};

            return;
        }

        dxfcpp::releaseOutsideCallbacks(std::move(closer));
    });
}
