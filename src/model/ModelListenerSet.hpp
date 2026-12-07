// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../../include/dxfeed_graal_cpp_api/detail/JavaObjectHandle.hpp"
#include "../internal/CallbackBarrier.hpp"

#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

/**
 * The listeners that are added to a list model (OrderBookModel, IndexedEventModel, TimeSeriesEventModel): the
 * registrations of the native listeners, which a model owns. It does not depend on the kind of the notification.
 *
 * Each registration is a native listener (a handle, created by the caller) and the function that the native callback
 * calls: the native callback of the caller passes the user data it has got to deliver(). A listener is identified by
 * its key (the address of the listener object): the set keeps one registration per key.
 *
 * The native listeners are released outside the callbacks of the library (see releaseOutsideCallbacks()): releasing a
 * native listener waits for its calls in progress on the other threads, which could deadlock inside a callback.
 * Release the set before the handle of the model, so a call that is already scheduled has nothing to call.
 *
 * @tparam Tag The tag of the handle of the native listener.
 */
template <typename Tag> class ModelListenerSet final {
    public:
    /// The function that a native callback calls.
    using Notify = std::function<void()>;

    /// Creates the native listener; the argument is the user data of the native callback.
    using Create = std::function<JavaObjectHandle<Tag>(void * /* userData */)>;

    /// Adds the native listener to the model, or removes it.
    using Apply = std::function<void(const JavaObjectHandle<Tag> &)>;

    private:
    struct Entry {
        const void *key;
        // Shared with the calls in progress: a registration that is removed from its own callback is not called after
        // that call.
        std::shared_ptr<const Notify> notify;
        // Declared last to be released first: releasing the native listener waits for its calls in progress, so
        // `this` (the user data of the native listener) is not used after that.
        JavaObjectHandle<Tag> handle;

        Entry(const void *k, Notify n) : key{k}, notify{std::make_shared<const Notify>(std::move(n))} {
        }
    };

    mutable std::mutex mutex_{};
    std::vector<std::shared_ptr<Entry>> entries_{};

    static void release(std::shared_ptr<Entry> entry) noexcept {
        if (entry) {
            releaseOutsideCallbacks(std::shared_ptr<void>(std::move(entry)));
        }
    }

    public:
    ModelListenerSet() = default;
    ModelListenerSet(const ModelListenerSet &) = delete;
    ModelListenerSet &operator=(const ModelListenerSet &) = delete;

    ~ModelListenerSet() noexcept {
        clear();
    }

    /**
     * Adds a registration.
     *
     * @param key The identity of the listener.
     * @param notify The function that is called by the native callback.
     * @param create Creates the native listener.
     * @param attach Adds the native listener to the model.
     * @return `false` if the key is already added (nothing is done).
     */
    bool add(const void *key, Notify notify, const Create &create, const Apply &attach) {
        std::lock_guard guard{mutex_};

        if (std::ranges::any_of(entries_, [key](const auto &e) {
                return e->key == key;
            })) {
            return false;
        }

        auto entry = std::make_shared<Entry>(key, std::move(notify));

        entry->handle = create(entry.get());
        attach(entry->handle);
        entries_.push_back(std::move(entry));

        return true;
    }

    /**
     * Removes the registration.
     *
     * @param key The identity of the listener.
     * @param detach Removes the native listener from the model.
     * @return `false` if the key is not added.
     */
    bool remove(const void *key, const Apply &detach) {
        std::shared_ptr<Entry> entry{};

        {
            std::lock_guard guard{mutex_};
            const auto it = std::ranges::find_if(entries_, [key](const auto &e) {
                return e->key == key;
            });

            if (it == entries_.end()) {
                return false;
            }

            detach((*it)->handle);
            entry = std::move(*it);
            entries_.erase(it);
        }

        release(std::move(entry));

        return true;
    }

    /// Drops all the registrations (the model has removed its native listeners, or it is being destroyed).
    void clear() noexcept {
        std::vector<std::shared_ptr<Entry>> entries{};

        {
            std::lock_guard guard{mutex_};

            entries.swap(entries_);
        }

        for (auto &entry : entries) {
            release(std::move(entry));
        }
    }

    /**
     * Calls the function of the registration. It is called by the native callback.
     *
     * @param userData The user data of the native callback: it is the one that the create function has got.
     */
    static void deliver(void *userData) {
        if (!userData) {
            return;
        }

        // The native listener of the entry is alive during its call, so is the entry.
        const auto notify = static_cast<Entry *>(userData)->notify;

        (*notify)();
    }
};

DXFCPP_END_NAMESPACE

DXFCXX_DISABLE_MSC_WARNINGS_POP()
