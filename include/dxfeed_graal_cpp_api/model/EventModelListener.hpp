// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../entity/SharedEntity.hpp"
#include "../exceptions/InvalidArgumentException.hpp"

#include <functional>
#include <memory>
#include <string>
#include <utility>

/**
 * \addtogroup dxfcpp_model
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

/**
 * The listener of the changes of the list of events of a model: IndexedEventModelListener and
 * TimeSeriesEventModelListener are its names for the two models.
 *
 * The listener says which model has changed, not what has changed: read the new list of events with
 * `getEventsList()` of the model. It is called by the executor of the model after the model has changed, once for each
 * change of the list (for example, once for a whole transaction). An exception of the listener is not propagated: it
 * goes to ErrorManager.
 *
 * The same listener can be added to several models.
 *
 * @tparam Model The type of the model: IndexedEventModel or TimeSeriesEventModel of an event type.
 */
template <typename Model> struct EventModelListener final : RequireMakeShared<EventModelListener<Model>> {
    /// The function that is called after a model has changed.
    using Callback = std::function<void(const Model & /* model */)>;

    explicit EventModelListener(typename RequireMakeShared<EventModelListener<Model>>::LockExternalConstructionTag,
                                Callback callback)
        : callback_{std::move(callback)} {
    }

    /**
     * Creates a listener.
     *
     * ```cpp
     * auto listener = IndexedEventModelListener<Order>::create([](const IndexedEventModel<Order> &model) {
     *     std::cout << model.getEventsList().size() << " orders" << std::endl;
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
    static std::shared_ptr<EventModelListener> create(Callback callback) {
        if (!callback) {
            throw InvalidArgumentException("The `callback` is empty");
        }

        return EventModelListener::createShared(std::move(callback));
    }

    /**
     * Calls the callback of the listener.
     *
     * @param model The model that has changed.
     */
    void modelChanged(const Model &model) const {
        callback_(model);
    }

    std::string toString() const override {
        return "EventModelListener{}";
    }

    private:
    Callback callback_;
};

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
