// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../detail/JavaObjectHandle.hpp"
#include "../detail/StringParam.hpp"
#include "../entity/SharedEntity.hpp"
#include "../event/market/Order.hpp"
#include "../executors/InPlaceExecutor.hpp"
#include "./OrderBookModelFilter.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

/**
 * \addtogroup dxfcpp_model
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

struct DXFeed;
struct OrderBookModel;

struct DXFCPP_EXPORT OrderBookModelTag {};

/**
 * The listener of the changes of an OrderBookModel.
 *
 * The listener says which model has changed, not what has changed: read the new orders with
 * OrderBookModel::getBuyOrders() and OrderBookModel::getSellOrders(). It is called by the executor of the model, after
 * the model has changed. An exception of the listener is not propagated: it goes to ErrorManager.
 *
 * The same listener can be added to several models.
 */
struct DXFCPP_EXPORT OrderBookModelListener final : RequireMakeShared<OrderBookModelListener> {
    /// The function that is called after a model has changed.
    using Callback = std::function<void(const OrderBookModel & /* model */)>;

    explicit OrderBookModelListener(LockExternalConstructionTag, Callback callback);

    ~OrderBookModelListener() noexcept override;

    /**
     * Creates a listener.
     *
     * ```cpp
     * auto listener = OrderBookModelListener::create([](const OrderBookModel &model) {
     *     std::cout << model.getBuyOrders().size() << " buy orders" << std::endl;
     * });
     *
     * model->addListener(listener);
     * ```
     *
     * @param callback The function (a lambda, a function or a functional object) that is called after a model has
     * changed.
     * @return The new listener.
     * @throws InvalidArgumentException if the callback is empty.
     */
    static std::shared_ptr<OrderBookModelListener> create(Callback callback);

    /**
     * Calls the callback of the listener.
     *
     * @param model The model that has changed.
     */
    void modelChanged(const OrderBookModel &model) const;

    std::string toString() const override;

    private:
    Callback callback_;
};

/**
 * The model of an order book: it arranges the orders of a symbol into the lists of the
 * @ref OrderBookModel::getBuyOrders() "buy" and the @ref OrderBookModel::getSellOrders() "sell" orders, ordered by
 * price, so that the first order of a list is at the top of its side of the book (the `OrderBookModel` of dxFeed Java
 * API).
 *
 * The model handles all the snapshot and transaction logic of the Order events: its users see the book in a consistent
 * state only. The model delays the events of an incomplete snapshot or of an ongoing transaction until the snapshot is
 * complete or the transaction has ended, so the pending events are visible neither through the lists nor through the
 * listener, and the @ref IndexedEvent::getEventFlags() "event flags" of the orders in the model are 0.
 *
 * <h3>OrderBookModel or MarketDepthModel</h3>
 *
 * - OrderBookModel is the model of dxFeed Java API: it keeps the orders of all scopes and shows those that the
 *   @ref OrderBookModel::setFilter() "filter" allows, with the orders of a more detailed scope hiding those of a less
 *   detailed one (see OrderBookModelFilter). The filter and the @ref OrderBookModel::setLotSize() "lot size" can be
 *   changed at any time, and the book changes at once. The model has no depth limit and no aggregation period; its
 *   listener is called after each change. It is an experimental API of the dxFeed Graal Native SDK.
 * - MarketDepthModel is a C++ model over IndexedTxModel: the book of the orders of one set of sources, with a depth
 *   limit and an aggregation period, without the filter by scope, the hiding of orders and the lot size.
 *   Choose it for the book of an exchange (a source) of a limited depth that is notified at most once per period.
 *
 * <h3>Configuration</h3>
 *
 * A new model is not attached to a feed and not subscribed to a symbol: its filter is
 * @ref OrderBookModelFilter::ALL "ALL" and its lot size is 1. Set the @ref OrderBookModel::setSymbol() "symbol" and
 * @ref OrderBookModel::attach() "attach" the model to a feed to start receiving orders.
 *
 * <h3>Resource management and closed models</h3>
 *
 * An attached model is a potential memory leak: if the pointer to it is lost, there is no way to detach it from the
 * feed. The convenient way to detach the model from the feed is its @ref OrderBookModel::close() "close" method (it is
 * called by the destructor, i.e. RAII). A closed model is permanently detached from all feeds and removes all its
 * listeners; a closed model does not add listeners. Closing a model twice is safe.
 *
 * <h3>Threads and locks</h3>
 *
 * This class is **not** thread-safe, as the Java model: only attach(), detach() and close() can be called from any
 * thread. Call the other functions of an attached model only from a listener, or from the thread of the executor that
 * calls the listeners, or synchronize the calls.
 *
 * The @ref OrderBookModelListener "listeners" are called by the executor of the model: by default it is the executor of
 * the endpoint of the feed (see DXEndpoint::Builder::withExecutor()); each model can use its own one with
 * @ref OrderBookModel::setExecutor() "setExecutor", for example InPlaceExecutor, whose
 * @ref InPlaceExecutor::processAllPendingTasks() "processAllPendingTasks" calls the listeners in the calling thread.
 * The calls of the listeners of one model are never concurrent, even if the executor has several threads.
 *
 * Sample:
 *
 * ```cpp
 * auto endpoint = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::FEED)->build();
 * auto model = OrderBookModel::create();
 *
 * model->setFilter(OrderBookModelFilter::COMPOSITE_REGIONAL);
 * model->setSymbol("AAPL");
 * model->addListener(OrderBookModelListener::create([](const OrderBookModel &m) {
 *     for (const auto &order : m.getBuyOrders()) {
 *         std::cout << "Buy: " << order << std::endl;
 *     }
 *
 *     for (const auto &order : m.getSellOrders()) {
 *         std::cout << "Sell: " << order << std::endl;
 *     }
 * }));
 * model->attach(endpoint->getFeed());
 * endpoint->connect("demo.dxfeed.com:7300");
 * ```
 */
struct DXFCPP_EXPORT OrderBookModel final : RequireMakeShared<OrderBookModel> {
    /// The function that is called after the model has changed.
    using Callback = OrderBookModelListener::Callback;

    /// The implementation of the model (defined in the library).
    struct Impl;

    explicit OrderBookModel(LockExternalConstructionTag);

    /// Calls @ref OrderBookModel::close "close" and destructs the model.
    ~OrderBookModel() noexcept override;

    /**
     * Creates a new model. The model is not attached to any feed and not subscribed to any symbol; its filter is
     * @ref OrderBookModelFilter::ALL "ALL" and its lot size is 1.
     *
     * @return The new model.
     * @throws RuntimeException if the Graal Native SDK library has no order book model (an old revision).
     */
    static std::shared_ptr<OrderBookModel> create();

    /**
     * Attaches the model to the feed: the model starts receiving the orders of its symbol. The feed keeps the model
     * until it is detached or closed. This function can be called from any thread.
     *
     * @param feed The feed to attach to.
     * @throws InvalidArgumentException if the feed is `nullptr`.
     */
    void attach(const std::shared_ptr<DXFeed> &feed) const;

    /**
     * Detaches the model from the feed. This function can be called from any thread.
     *
     * @param feed The feed to detach from.
     * @throws InvalidArgumentException if the feed is `nullptr`.
     */
    void detach(const std::shared_ptr<DXFeed> &feed) const;

    /**
     * Closes the model and makes it <i>permanently detached</i> from all feeds. The model removes all its listeners.
     * The next calls of close() do nothing. This function can be called from any thread and from a listener.
     */
    void close() const;

    /**
     * Returns the filter of the model: it specifies which scopes of the orders are shown in the book.
     *
     * @return The filter; ALL by default.
     */
    OrderBookModelFilter getFilter() const;

    /**
     * Sets the filter of the model. The lists change at once, and the listeners are called if they change.
     *
     * @param filter The filter.
     */
    void setFilter(OrderBookModelFilter filter);

    /**
     * Returns the subscription symbol of the model.
     *
     * @return The symbol, or an empty string if the model is not subscribed (the default).
     */
    std::string getSymbol() const;

    /**
     * Sets the subscription symbol of the model. A change of the symbol removes the orders of the old one.
     *
     * @param symbol The symbol; an empty one unsubscribes the model (see clear()).
     * @throws InvalidArgumentException if the symbol is not valid UTF-8 (see StringParam).
     */
    void setSymbol(StringParam symbol);

    /**
     * Clears the subscription symbol and, with it, all the orders of the model: the same as setSymbol() with an empty
     * symbol.
     */
    void clear();

    /**
     * Returns the lot size.
     *
     * @return The lot size; 1 by default.
     */
    std::int32_t getLotSize() const;

    /**
     * Sets the lot size: a multiplier that the model applies to the sizes of the composite, regional and aggregate
     * orders (not to the individual ones). The orders in the lists change at once.
     *
     * @param lotSize The lot size, 1 or greater.
     * @throws JavaException if the lot size is less than 1.
     */
    void setLotSize(std::int32_t lotSize);

    /**
     * Returns the buy orders (the bid side) of the book as a copy: the first order is the top of the side (the
     * highest price). The copy does not change when the model changes.
     *
     * @return The buy orders.
     */
    std::vector<std::shared_ptr<Order>> getBuyOrders() const;

    /**
     * Returns the sell orders (the offer side) of the book as a copy: the first order is the top of the side (the
     * lowest price). The copy does not change when the model changes.
     *
     * @return The sell orders.
     */
    std::vector<std::shared_ptr<Order>> getSellOrders() const;

    /**
     * Adds the listener to the model: it is called by the executor of the model after each change of the book. If the
     * listener is already added to the model, nothing happens. A closed model does not add listeners.
     *
     * @param listener The listener.
     * @throws InvalidArgumentException if the listener is `nullptr`.
     */
    void addListener(const std::shared_ptr<OrderBookModelListener> &listener);

    /**
     * Creates a listener from the function and adds it to the model, see addListener() with a listener.
     *
     * @param callback The function that is called after each change of the book.
     * @return The new listener: pass it to removeListener() to remove it.
     */
    std::shared_ptr<OrderBookModelListener> addListener(Callback callback);

    /**
     * Removes the listener from the model. If the listener is not added to the model, nothing happens. The function
     * waits for the call of the listener in progress on another thread; called from a listener, it does not wait.
     *
     * @param listener The listener.
     */
    void removeListener(const std::shared_ptr<OrderBookModelListener> &listener);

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
    void setExecutor(std::nullptr_t);

    /**
     * Returns the executor that calls the listeners of the model.
     *
     * @return The handle of the executor of the model, or an empty handle if the executor of the endpoint of the feed
     * is used (the default). Each call returns a new handle of the executor.
     */
    JavaObjectHandle<ExecutorTag> getExecutor() const;

    std::string toString() const override;

    friend std::ostream &operator<<(std::ostream &os, const OrderBookModel &m) {
        return os << m.toString();
    }

    private:
    std::unique_ptr<Impl> impl_;

    void setExecutorImpl(void *executor);

    std::vector<std::shared_ptr<Order>> toOrders(bool buy) const;
};

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
