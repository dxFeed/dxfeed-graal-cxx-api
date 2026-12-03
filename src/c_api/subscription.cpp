// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_c_api/api.h"

#include "../../include/dxfeed_graal_cpp_api/api/DXFeed.hpp"
#include "../../include/dxfeed_graal_cpp_api/event/market/Quote.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/ErrorManager.hpp"
#include "../../include/dxfeed_graal_cpp_api/util/Handler.hpp"
#include "Barrier.hpp"
#include "events.hpp"
#include "subscription.hpp"

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

namespace {

constexpr const char *COMPONENT = "DXFeedSubscription";

// The listeners of the C API of a subscription: the arguments of a call after the handle.
using EventListeners = SimpleHandler<void(const dxfc_event_t *const *, std::size_t)>;

// A listener of the C API: the function and its data.
struct ListenerKey final {
    dxfc_dxfeedsubscription_event_listener listener;
    void *userData;

    bool operator==(const ListenerKey &other) const noexcept {
        return listener == other.listener && userData == other.userData;
    }
};

struct ListenerKeyHash final {
    std::size_t operator()(const ListenerKey &key) const noexcept {
        const auto listenerHash = std::hash<dxfc_dxfeedsubscription_event_listener>{}(key.listener);
        const auto userDataHash = std::hash<void *>{}(key.userData);

        return listenerHash ^
               (userDataHash + static_cast<std::size_t>(0x9e3779b9U) + (listenerHash << 6U) + (listenerHash >> 2U));
    }
};

// Passes the events of a notification to the listeners of the C API: the quotes are converted into structures that live
// until the listeners return, and the listeners get the pointers to them. The events of the other types are skipped:
// the C API has no structures for them yet.
void passEvents(EventListeners &listeners, const std::vector<std::shared_ptr<EventType>> &events) {
    std::vector<dxfc_quote_t> quotes{};

    quotes.reserve(events.size());

    for (const auto &event : events) {
        if (const auto *quote = dynamic_cast<const Quote *>(event.get()); quote != nullptr) {
            quoteToCApi(*quote, quotes.emplace_back());
        }
    }

    if (quotes.empty()) {
        return;
    }

    std::vector<const dxfc_event_t *> pointers{};

    pointers.reserve(quotes.size());

    for (const auto &quote : quotes) {
        pointers.push_back(&quote.event);
    }

    listeners.handle(pointers.data(), pointers.size());
}

} // namespace

/**
 * The object behind a subscription handle. A call holds it while it runs, so it may outlive
 * dxfc_dxfeedsubscription_free().
 */
struct SubscriptionWrapper final {
    const std::shared_ptr<DXFeedSubscription> subscription;

    // The listeners of the C API. The only listener of the C++ subscription calls them: it holds them, not the wrapper,
    // so that the subscription does not hold its own wrapper.
    const std::shared_ptr<EventListeners> listeners;

    std::mutex mutex{};

    // The ids of the listeners of the C API in listeners. Guarded by mutex.
    std::unordered_map<ListenerKey, std::size_t, ListenerKeyHash> ids{};

    // The listeners being removed: taken out of ids, their registrations not yet removed from listeners. Another
    // removal of such a listener waits until it is out of this set (see ListenerRemoval). A listener added again and
    // removed again while its first removal is in progress is in it twice. Guarded by mutex.
    std::unordered_multiset<ListenerKey, ListenerKeyHash> removing{};
    std::condition_variable removalsEnded{};

    // dxfc_dxfeedsubscription_free() has released the handle: no listener is added anymore. Guarded by mutex.
    bool freed{};

    SubscriptionWrapper(std::shared_ptr<DXFeedSubscription> wrappedSubscription,
                        std::shared_ptr<EventListeners> eventListeners) noexcept
        : subscription{std::move(wrappedSubscription)}, listeners{std::move(eventListeners)} {
    }
};

namespace {

// A removal of a listener, from taking it out of the ids of the wrapper until its registration is removed: the listener
// is in the removing set of the wrapper meanwhile, so another removal of it waits instead of returning while it may
// still be called.
struct ListenerRemoval final {
    SubscriptionWrapper &wrapper;
    const ListenerKey key;

    // Called under the mutex of the wrapper, with the key already in the removing set.
    ListenerRemoval(SubscriptionWrapper &removalWrapper, const ListenerKey &removedKey) noexcept
        : wrapper{removalWrapper}, key{removedKey} {
    }

    ~ListenerRemoval() noexcept {
        {
            std::lock_guard lock{wrapper.mutex};

            // One entry: another removal of the same listener may still be in progress.
            wrapper.removing.erase(wrapper.removing.find(key));
        }

        wrapper.removalsEnded.notify_all();
    }

    ListenerRemoval(const ListenerRemoval &) = delete;
    ListenerRemoval &operator=(const ListenerRemoval &) = delete;
};

std::shared_ptr<SubscriptionWrapper> requireWrapper(dxfc_dxfeedsubscription_t subscription) {
    return SubscriptionRegistry::getInstance().require(subscription, "subscription", "a subscription");
}

// Checks the symbols of an argument and converts them, all before any is used.
std::vector<SymbolWrapper> toCxxSymbols(const dxfc_symbol_t *const *symbols, std::size_t size) {
    if (size > 0) {
        requireNotNull(symbols, "symbols");
    }

    for (std::size_t i = 0; i < size; i++) {
        requireValidSymbol(symbols[i], "symbols[" + std::to_string(i) + "]");
    }

    std::vector<SymbolWrapper> result{};

    result.reserve(size);

    for (std::size_t i = 0; i < size; i++) {
        result.push_back(toCxxSymbol(symbols[i]));
    }

    return result;
}

} // namespace

dxfc_dxfeedsubscription_t createSubscription(const std::vector<EventTypeEnum> &eventTypes,
                                             const std::shared_ptr<DXFeed> &feed) {
    const auto subscription = DXFeedSubscription::create(eventTypes.begin(), eventTypes.end());

    try {
        auto wrapper = std::make_shared<SubscriptionWrapper>(subscription, std::make_shared<EventListeners>(COMPONENT));

        // The C++ listener is added while the subscription is empty and detached: later it could not be added.
        const auto id = subscription->addEventListener([listeners = wrapper->listeners](const auto &events) {
            passEvents(*listeners, events);
        });

        if (id == DXFeedSubscription::OnEventHandler::FAKE_ID) {
            throw CApiError(DXFC_EC_ERROR, "the listener of the subscription is not added");
        }

        if (feed) {
            feed->attachSubscription(subscription);
        }

        return SubscriptionRegistry::getInstance().add(std::move(wrapper));
    } catch (...) {
        try {
            subscription->close();
        } catch (...) {
            ErrorManager::reportException(COMPONENT, std::current_exception());
        }

        throw;
    }
}

std::shared_ptr<DXFeedSubscription> requireSubscription(dxfc_dxfeedsubscription_t subscription) {
    return requireWrapper(subscription)->subscription;
}

} // namespace c_api

DXFCPP_END_NAMESPACE

using namespace dxfcpp::c_api;

dxfc_error_code_t dxfc_dxfeedsubscription_create(const dxfc_event_type_t *event_types, size_t size,
                                                 DXFC_OUT dxfc_dxfeedsubscription_t *subscription) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto eventTypes = toCxxEventTypes(event_types, size);

        requireNotNull(subscription, "subscription");

        *subscription = createSubscription(eventTypes, nullptr);
    });
}

dxfc_error_code_t dxfc_dxfeedsubscription_add_symbols(dxfc_dxfeedsubscription_t subscription,
                                                      const dxfc_symbol_t *const *symbols, size_t size) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireWrapper(subscription);
        const auto cxxSymbols = toCxxSymbols(symbols, size);

        // The C++ and the Java subscriptions ignore the symbols of a closed subscription silently.
        if (wrapper->subscription->isClosed()) {
            throw CApiError(DXFC_EC_ILLEGAL_STATE, "the subscription is closed");
        }

        if (cxxSymbols.empty()) {
            return;
        }

        wrapper->subscription->addSymbols(cxxSymbols.begin(), cxxSymbols.end());
    });
}

dxfc_error_code_t dxfc_dxfeedsubscription_remove_symbols(dxfc_dxfeedsubscription_t subscription,
                                                         const dxfc_symbol_t *const *symbols, size_t size) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireWrapper(subscription);
        const auto cxxSymbols = toCxxSymbols(symbols, size);

        if (cxxSymbols.empty()) {
            return;
        }

        wrapper->subscription->removeSymbols(cxxSymbols.begin(), cxxSymbols.end());
    });
}

dxfc_error_code_t dxfc_dxfeedsubscription_add_event_listener(dxfc_dxfeedsubscription_t subscription,
                                                             dxfc_dxfeedsubscription_event_listener listener,
                                                             void *user_data) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireWrapper(subscription);

        requireNotNull(listener, "listener");

        // The listener of a closed subscription would never be called. The Java call is made outside the lock.
        if (wrapper->subscription->isClosed()) {
            throw CApiError(DXFC_EC_ILLEGAL_STATE, "the subscription is closed");
        }

        // The registration runs under the lock, so a concurrent remove or free sees the listener with its id. Adding
        // does not wait for calls, so the lock is not held over a wait.
        std::lock_guard lock{wrapper->mutex};

        if (wrapper->freed) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT, "subscription is freed");
        }

        // The slot is allocated first: once the listener is registered, nothing below can fail.
        const auto [slot, inserted] =
            wrapper->ids.try_emplace(ListenerKey{listener, user_data}, EventListeners::FAKE_ID);

        if (!inserted) {
            return;
        }

        std::size_t id{EventListeners::FAKE_ID};

        try {
            id = wrapper->listeners->add(
                [subscription, listener, user_data](const dxfc_event_t *const *events, std::size_t size) {
                    listener(subscription, events, size, user_data);
                });
        } catch (...) {
            wrapper->ids.erase(slot);

            throw;
        }

        if (id == EventListeners::FAKE_ID) {
            wrapper->ids.erase(slot);

            throw CApiError(DXFC_EC_ERROR, "the ids of the listeners of the subscription are exhausted");
        }

        slot->second = id;
    });
}

dxfc_error_code_t dxfc_dxfeedsubscription_remove_event_listener(dxfc_dxfeedsubscription_t subscription,
                                                                dxfc_dxfeedsubscription_event_listener listener,
                                                                void *user_data) {
    return runBarrier(__func__, COMPONENT, [&] {
        const auto wrapper = requireWrapper(subscription);

        requireNotNull(listener, "listener");

        const ListenerKey key{listener, user_data};
        decltype(wrapper->ids)::node_type removed{};
        std::optional<ListenerRemoval> removal{};

        {
            std::unique_lock lock{wrapper->mutex};

            // Another thread removing the same listener may still be waiting for its call: this removal waits for it
            // too, except inside a callback of the library, where the call waited for may be this very one. A removal
            // that failed puts the listener back, and it is removed here then.
            while (wrapper->ids.find(key) == wrapper->ids.end()) {
                if (wrapper->removing.find(key) == wrapper->removing.end() ||
                    dxfcpp::ListenerCallScope::isActive()) {
                    return;
                }

                wrapper->removalsEnded.wait(lock);
            }

            // Into the set first: once the listener is out of the ids, nothing below can fail.
            wrapper->removing.insert(key);
            removed = wrapper->ids.extract(key);
            removal.emplace(*wrapper, key);
        }

        // Outside the lock: the removal waits for the calls of the listener in progress, and such a call may add or
        // remove listeners of this subscription. A concurrent free does not wait for this removal: it closes the
        // subscription, which waits for the notification in progress, and so for the call of this listener too.
        try {
            wrapper->listeners->remove(removed.mapped());
        } catch (...) {
            // Not removed: the listener is kept, unless it was added again or the handle was freed meanwhile.
            std::lock_guard lock{wrapper->mutex};

            if (!wrapper->freed) {
                wrapper->ids.insert(std::move(removed));
            }

            throw;
        }
    });
}

dxfc_error_code_t dxfc_dxfeedsubscription_close(dxfc_dxfeedsubscription_t subscription) {
    return runBarrier(__func__, COMPONENT, [&] {
        // close() waits for the notification in progress, except when it is called from a callback of the library.
        requireWrapper(subscription)->subscription->close();
    });
}

dxfc_error_code_t dxfc_dxfeedsubscription_free(dxfc_dxfeedsubscription_t subscription) {
    return runBarrier(__func__, COMPONENT, [&] {
        requireNotNull(subscription, "subscription");

        // The handle is invalid from here on; a call in progress on another thread keeps the wrapper alive.
        const auto wrapper = SubscriptionRegistry::getInstance().remove(subscription);

        if (!wrapper) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT,
                            "subscription is not a valid handle of a subscription (freed, unknown or of another type)");
        }

        {
            std::lock_guard lock{wrapper->mutex};

            wrapper->freed = true;
            wrapper->ids.clear();
        }

        // The listeners of the C API are removed first: a subscription closed earlier from a callback did not wait for
        // the calls in progress. Neither waits inside a callback of the library.
        wrapper->listeners->removeAll();
        wrapper->subscription->close();
    });
}
