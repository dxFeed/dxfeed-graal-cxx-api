// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../detail/CallbackBarrier.hpp"
#include "../detail/Concepts.hpp"
#include "../detail/JavaObjectHandle.hpp"
#include "../entity/SharedEntity.hpp"
#include "../event/EventType.hpp"
#include "../event/EventTypeEnum.hpp"
#include "../event/TimeSeriesEvent.hpp"
#include "../executors/InPlaceExecutor.hpp"
#include "../symbols/SymbolWrapper.hpp"
#include "./EventModelListener.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

/**
 * \addtogroup dxfcpp_model
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

struct DXFeed;

struct DXFCPP_EXPORT TimeSeriesEventModelTag{};

/// The part of TimeSeriesEventModel that does not depend on the type of the event (defined in the library).
struct DXFCPP_EXPORT TimeSeriesEventModelImpl {
    /// The implementation of the model (defined in the library).
    struct Impl;

    protected:
    TimeSeriesEventModelImpl();

    ~TimeSeriesEventModelImpl() noexcept;

    TimeSeriesEventModelImpl(const TimeSeriesEventModelImpl &) = delete;
    TimeSeriesEventModelImpl &operator=(const TimeSeriesEventModelImpl &) = delete;

    void createImpl(const EventTypeEnum &eventType);

    void attachImpl(const std::shared_ptr<DXFeed> &feed) const;

    void detachImpl(const std::shared_ptr<DXFeed> &feed) const;

    void closeImpl() const;

    std::optional<SymbolWrapper> getSymbolImpl() const;

    void setSymbolImpl(const SymbolWrapper &symbol) const;

    void clearImpl() const;

    std::int64_t getFromTimeImpl() const;

    void setFromTimeImpl(std::int64_t fromTime) const;

    std::int32_t getSizeLimitImpl() const;

    void setSizeLimitImpl(std::int32_t sizeLimit) const;

    std::vector<std::shared_ptr<EventType>> getEventsListImpl() const;

    // The notification is called by the executor of the model, after the list of events has changed. Returns `false`
    // if the key is already added or the model is closed.
    bool addListenerImpl(const void *key, std::function<void()> notify) const;

    void removeListenerImpl(const void *key) const;

    void setExecutorImpl(void *executor) const;

    JavaObjectHandle<ExecutorTag> getExecutorImpl() const;

    std::string toStringImpl() const;

    private:
    std::unique_ptr<Impl> impl_;
};

/**
 * The model of a list of time-series events of a symbol (the `TimeSeriesEventModel` of dxFeed Java API): it keeps the
 * events with the time not less than the @ref TimeSeriesEventModel::setFromTime() "from-time" ordered by time, and
 * removes the events that the flags of the incoming events remove.
 *
 * The model handles all the snapshot and transaction logic: its users see the list in a consistent state only. The
 * model delays the events of an incomplete snapshot or of an ongoing transaction until the snapshot is complete or the
 * transaction has ended, so the pending events are visible neither through the list nor through the listener.
 *
 * <h3>TimeSeriesEventModel or TimeSeriesTxModel</h3>
 *
 * - TimeSeriesEventModel keeps the list of events itself and notifies the
 *   @ref TimeSeriesEventModelListener "listeners" that the list has changed: they read the whole list with
 *   getEventsList(). It can limit the size of the list (see setSizeLimit()). It is an experimental API of the dxFeed
 *   Graal Native SDK.
 * - TimeSeriesTxModel does not keep a list: its listener receives the events of every transaction or snapshot, with the
 *   @ref TimeSeriesEvent::getEventFlags() "event flags", and the user builds the list. It supports the batch and
 *   snapshot processing modes and is thread-safe. Choose it to process each transaction as it comes.
 *
 * <h3>Configuration</h3>
 *
 * A new model is not attached to a feed and not subscribed: it has no symbol, its from-time is the maximum value of
 * `std::int64_t` (not subscribed) and its size limit is not set (the whole list is kept). Set the
 * @ref TimeSeriesEventModel::setSymbol() "symbol" and the @ref TimeSeriesEventModel::setFromTime() "from-time" and
 * @ref TimeSeriesEventModel::attach() "attach" the model to a feed to start receiving events. A change of the symbol or
 * of the from-time rebuilds the list.
 *
 * <h3>Resource management and closed models</h3>
 *
 * An attached model is a potential memory leak: if the pointer to it is lost, there is no way to detach it from the
 * feed. The convenient way to detach the model from the feed is its @ref TimeSeriesEventModel::close() "close" method
 * (it is called by the destructor, i.e. RAII). A closed model is permanently detached from all feeds and removes all
 * its listeners; a closed model does not add listeners. Closing a model twice is safe.
 *
 * <h3>Threads and locks</h3>
 *
 * This class is **not** thread-safe, as the Java model: only attach(), detach() and close() can be called from any
 * thread. Call the other functions of an attached model only from a listener, or from the thread of the executor that
 * calls the listeners, or synchronize the calls.
 *
 * The @ref TimeSeriesEventModelListener "listeners" are called by the executor of the model: by default it is the
 * executor of the endpoint of the feed (see DXEndpoint::Builder::withExecutor()); each model can use its own one with
 * @ref TimeSeriesEventModel::setExecutor() "setExecutor", for example InPlaceExecutor, whose
 * @ref InPlaceExecutor::processAllPendingTasks() "processAllPendingTasks" calls the listeners in the calling thread.
 * The calls of the listeners of one model are never concurrent, even if the executor has several threads.
 *
 * Sample:
 *
 * ```cpp
 * auto endpoint = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::FEED)->build();
 * auto model = TimeSeriesEventModel<Candle>::create();
 *
 * model->setSymbol("AAPL{=d}");
 * model->setFromTime(now() - 30 * 24 * 3600 * 1000);
 * model->addListener(TimeSeriesEventModelListener<Candle>::create([](const TimeSeriesEventModel<Candle> &m) {
 *     for (const auto &candle : m.getEventsList()) {
 *         std::cout << candle << std::endl;
 *     }
 * }));
 * model->attach(endpoint->getFeed());
 * endpoint->connect("demo.dxfeed.com:7300");
 * ```
 *
 * @tparam E The type of event (derived from TimeSeriesEvent)
 */
template <Derived<TimeSeriesEvent> E>
struct /* DXFCPP_EXPORT */ TimeSeriesEventModel final : TimeSeriesEventModelImpl,
                                                        RequireMakeShared<TimeSeriesEventModel<E>> {
    /// The listener of the model: it is called after the list of events has changed.
    using Listener = EventModelListener<TimeSeriesEventModel<E>>;

    /// The function that is called after the model has changed.
    using Callback = typename Listener::Callback;

    explicit TimeSeriesEventModel(typename RequireMakeShared<TimeSeriesEventModel<E>>::LockExternalConstructionTag) {
    }

    /// Calls @ref TimeSeriesEventModel::close "close" and destructs the model.
    ~TimeSeriesEventModel() noexcept override {
        runRelease("TimeSeriesEventModel", [this] {
            closeImpl();
        });
    }

    /**
     * Creates a new model. The model is not attached to any feed and not subscribed to any symbol.
     *
     * @return The new model.
     * @throws RuntimeException if the Graal Native SDK library has no event models (an old revision).
     */
    static std::shared_ptr<TimeSeriesEventModel> create() {
        auto model = TimeSeriesEventModel::createShared();

        model->createImpl(E::TYPE);
        model->self_ = model;

        return model;
    }

    /**
     * Attaches the model to the feed: the model starts receiving the events of its symbol. The feed keeps the model
     * until it is detached or closed. This function can be called from any thread.
     *
     * @param feed The feed to attach to.
     * @throws InvalidArgumentException if the feed is `nullptr`.
     */
    void attach(const std::shared_ptr<DXFeed> &feed) const {
        attachImpl(feed);
    }

    /**
     * Detaches the model from the feed. This function can be called from any thread.
     *
     * @param feed The feed to detach from.
     * @throws InvalidArgumentException if the feed is `nullptr`.
     */
    void detach(const std::shared_ptr<DXFeed> &feed) const {
        detachImpl(feed);
    }

    /**
     * Closes the model and makes it <i>permanently detached</i> from all feeds. The model removes all its listeners.
     * The next calls of close() do nothing. This function can be called from any thread and from a listener.
     */
    void close() const {
        closeImpl();
    }

    /**
     * Returns the subscription symbol of the model.
     *
     * @return The symbol, or an empty value if the model is not subscribed (the default).
     */
    std::optional<SymbolWrapper> getSymbol() const {
        return getSymbolImpl();
    }

    /**
     * Sets the subscription symbol of the model. A change of the symbol removes the events of the old one and
     * subscribes for the new one.
     *
     * ```cpp
     * model->setSymbol("AAPL");
     * ```
     *
     * @param symbol The symbol (see clear() to unsubscribe).
     */
    void setSymbol(const SymbolWrapper &symbol) {
        setSymbolImpl(symbol);
    }

    /**
     * Clears the subscription symbol, sets the from-time to the maximum value of `std::int64_t` and, with it, clears
     * all the events of the model.
     */
    void clear() {
        clearImpl();
    }

    /**
     * Returns the time from which the model subscribes for events.
     *
     * @return The time in milliseconds since the epoch; the maximum value of `std::int64_t` means not subscribed (the
     * default).
     */
    std::int64_t getFromTime() const {
        return getFromTimeImpl();
    }

    /**
     * Sets the time from which the model subscribes for events. A change of the time rebuilds the list: the events
     * before the time are not kept.
     *
     * @param fromTime The time in milliseconds since the epoch; the maximum value of `std::int64_t` unsubscribes.
     */
    void setFromTime(std::int64_t fromTime) {
        setFromTimeImpl(fromTime);
    }

    /**
     * Returns the size limit of the list of events.
     *
     * @return The size limit; the maximum value of `std::int32_t` means no limit (the default).
     */
    std::int32_t getSizeLimit() const {
        return getSizeLimitImpl();
    }

    /**
     * Sets the size limit of the list of events. When the limit is exceeded, the first events of the list (the oldest
     * ones) are dropped.
     *
     * @param sizeLimit The size limit, not negative.
     * @throws JavaException if the size limit is negative.
     */
    void setSizeLimit(std::int32_t sizeLimit) {
        setSizeLimitImpl(sizeLimit);
    }

    /**
     * Returns the events of the model as a copy: they are ordered by time. The copy
     * does not change when the model changes.
     *
     * @return The events.
     */
    std::vector<std::shared_ptr<E>> getEventsList() const {
        std::vector<std::shared_ptr<E>> result{};
        const auto events = getEventsListImpl();

        result.reserve(events.size());

        for (const auto &event : events) {
            if (auto typed = event->template sharedAs<E>(); typed) {
                result.emplace_back(std::move(typed));
            }
        }

        return result;
    }

    /**
     * Adds the listener to the model: it is called by the executor of the model after each change of the list of
     * events. If the listener is already added to the model, nothing happens. A closed model does not add listeners.
     *
     * @param listener The listener.
     * @throws InvalidArgumentException if the listener is `nullptr`.
     */
    void addListener(const std::shared_ptr<Listener> &listener) {
        if (!listener) {
            throw InvalidArgumentException("The `listener` is nullptr");
        }

        // The weak pointer: a call that is already scheduled must not use a destroyed model.
        addListenerImpl(listener.get(), [self = self_, listener] {
            if (const auto model = self.lock(); model) {
                listener->modelChanged(*model);
            }
        });
    }

    /**
     * Creates a listener from the function and adds it to the model, see addListener() with a listener.
     *
     * @param callback The function that is called after each change of the list of events.
     * @return The new listener: pass it to removeListener() to remove it.
     */
    std::shared_ptr<Listener> addListener(Callback callback) {
        auto listener = Listener::create(std::move(callback));

        addListener(listener);

        return listener;
    }

    /**
     * Removes the listener from the model. If the listener is not added to the model, nothing happens. The function
     * waits for the call of the listener in progress on another thread; called from a listener, it does not wait.
     *
     * @param listener The listener.
     */
    void removeListener(const std::shared_ptr<Listener> &listener) {
        if (listener) {
            removeListenerImpl(listener.get());
        }
    }

    /**
     * Sets the executor that calls the listeners of the model (for example, InPlaceExecutor). By default it is the
     * executor of the endpoint of the feed that the model is attached to.
     *
     * @tparam Executor The type of the executor.
     * @param executor The executor, or `nullptr` to use the executor of the endpoint of the feed.
     * @throws JavaException if the executor is refused.
     */
    template <typename Executor> void setExecutor(const std::shared_ptr<Executor> &executor) {
        setExecutorImpl(executor ? executor->getHandle().get() : nullptr);
    }

    /**
     * Makes the executor of the endpoint of the feed call the listeners of the model.
     */
    void setExecutor(std::nullptr_t) {
        setExecutorImpl(nullptr);
    }

    /**
     * Returns the executor that calls the listeners of the model.
     *
     * @return The handle of the executor of the model, or an empty handle if the executor of the endpoint of the feed
     * is used (the default). Each call returns a new handle of the executor.
     */
    JavaObjectHandle<ExecutorTag> getExecutor() const {
        return getExecutorImpl();
    }

    std::string toString() const override {
        return "TimeSeriesEventModel{" + toStringImpl() + "}";
    }

    friend std::ostream &operator<<(std::ostream &os, const TimeSeriesEventModel &m) {
        return os << m.toString();
    }

    private:
    std::weak_ptr<TimeSeriesEventModel> self_{};
};

/**
 * The listener of the changes of the list of events of an TimeSeriesEventModel, see EventModelListener.
 *
 * @tparam E The type of event (derived from TimeSeriesEvent)
 */
template <Derived<TimeSeriesEvent> E> using TimeSeriesEventModelListener = EventModelListener<TimeSeriesEventModel<E>>;

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
