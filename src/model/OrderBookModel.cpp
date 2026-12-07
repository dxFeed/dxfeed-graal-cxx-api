// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_cpp_api/model/OrderBookModel.hpp"

#include "../../include/dxfeed_graal_cpp_api/api/DXFeed.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../internal/CallbackBarrier.hpp"
#include "../isolated/model/IsolatedObservableListModel.hpp"
#include "../isolated/model/IsolatedOrderBookModel.hpp"
#include "ModelListenerSet.hpp"

#include <dxfg_v4_api.h>

#include <utility>

DXFCPP_BEGIN_NAMESPACE

OrderBookModelListener::OrderBookModelListener(LockExternalConstructionTag, Callback callback)
    : callback_{std::move(callback)} {
}

OrderBookModelListener::~OrderBookModelListener() noexcept = default;

std::shared_ptr<OrderBookModelListener> OrderBookModelListener::create(Callback callback) {
    if (!callback) {
        throw InvalidArgumentException("The `callback` is empty");
    }

    return createShared(std::move(callback));
}

void OrderBookModelListener::modelChanged(const OrderBookModel &model) const {
    callback_(model);
}

std::string OrderBookModelListener::toString() const {
    return "OrderBookModelListener{}";
}

struct OrderBookModel::Impl {
    using Listeners = ModelListenerSet<OrderBookModelListenerTag>;

    JavaObjectHandle<OrderBookModelTag> handle{};
    // Declared after the handle to be destroyed first: the registrations are released before the model handle, so the
    // native listeners are not called after that.
    Listeners listeners{};
    std::weak_ptr<OrderBookModel> self{};

    // typedef void (*dxfg_v4_order_book_model_listener_function)(graal_isolatethread_t *thread,
    // dxfg_v4_order_book_model_t *model, void *user_data);
    static void onModelChanged(graal_isolatethread_t * /* thread */, dxfg_v4_order_book_model_t * /* model */,
                               void *userData) {
        runCallback("OrderBookModelListener", [userData] {
            Listeners::deliver(userData);
        });
    }
};

OrderBookModel::OrderBookModel(LockExternalConstructionTag) : impl_{std::make_unique<Impl>()} {
}

OrderBookModel::~OrderBookModel() noexcept {
    runRelease("OrderBookModel", [this] {
        close();
    });
}

std::shared_ptr<OrderBookModel> OrderBookModel::create() {
    auto model = createShared();

    model->impl_->handle = isolated::model::IsolatedOrderBookModel::create();
    model->impl_->self = model;

    return model;
}

void OrderBookModel::attach(const std::shared_ptr<DXFeed> &feed) const {
    if (!feed) {
        throw InvalidArgumentException("The `feed` is nullptr");
    }

    isolated::model::IsolatedOrderBookModel::attach(impl_->handle, feed->handle_);
}

void OrderBookModel::detach(const std::shared_ptr<DXFeed> &feed) const {
    if (!feed) {
        throw InvalidArgumentException("The `feed` is nullptr");
    }

    isolated::model::IsolatedOrderBookModel::detach(impl_->handle, feed->handle_);
}

void OrderBookModel::close() const {
    if (!impl_->handle) {
        return;
    }

    // The native model removes its listeners.
    isolated::model::IsolatedOrderBookModel::close(impl_->handle);
    impl_->listeners.clear();
}

OrderBookModelFilter OrderBookModel::getFilter() const {
    return isolated::model::IsolatedOrderBookModel::getFilter(impl_->handle);
}

void OrderBookModel::setFilter(OrderBookModelFilter filter) {
    isolated::model::IsolatedOrderBookModel::setFilter(impl_->handle, filter);
}

std::string OrderBookModel::getSymbol() const {
    return isolated::model::IsolatedOrderBookModel::getSymbol(impl_->handle);
}

void OrderBookModel::setSymbol(StringParam symbol) {
    isolated::model::IsolatedOrderBookModel::setSymbol(impl_->handle, symbol.view());
}

void OrderBookModel::clear() {
    isolated::model::IsolatedOrderBookModel::clear(impl_->handle);
}

std::int32_t OrderBookModel::getLotSize() const {
    return isolated::model::IsolatedOrderBookModel::getLotSize(impl_->handle);
}

void OrderBookModel::setLotSize(std::int32_t lotSize) {
    isolated::model::IsolatedOrderBookModel::setLotSize(impl_->handle, lotSize);
}

std::vector<std::shared_ptr<Order>> OrderBookModel::toOrders(bool buy) const {
    using namespace isolated::model;

    const auto list = buy ? IsolatedOrderBookModel::getBuyOrders(impl_->handle)
                          : IsolatedOrderBookModel::getSellOrders(impl_->handle);
    const auto events = IsolatedObservableListModel::toArray(list);

    std::vector<std::shared_ptr<Order>> result{};

    result.reserve(events.size());

    for (const auto &event : events) {
        if (auto order = event->sharedAs<Order>(); order) {
            result.emplace_back(std::move(order));
        }
    }

    return result;
}

std::vector<std::shared_ptr<Order>> OrderBookModel::getBuyOrders() const {
    return toOrders(true);
}

std::vector<std::shared_ptr<Order>> OrderBookModel::getSellOrders() const {
    return toOrders(false);
}

void OrderBookModel::addListener(const std::shared_ptr<OrderBookModelListener> &listener) {
    using namespace isolated::model;

    if (!listener) {
        throw InvalidArgumentException("The `listener` is nullptr");
    }

    const auto &handle = impl_->handle;

    impl_->listeners.add(
        listener.get(),
        // The weak pointer: a call that is already scheduled must not use a destroyed model.
        [self = impl_->self, listener] {
            if (const auto model = self.lock(); model) {
                listener->modelChanged(*model);
            }
        },
        [](void *userData) {
            return IsolatedOrderBookModel::Listener::create(dxfcpp::bit_cast<void *>(&Impl::onModelChanged),
                                                            userData);
        },
        [&handle](const JavaObjectHandle<OrderBookModelListenerTag> &native) {
            IsolatedOrderBookModel::Listener::add(handle, native);
        });
}

std::shared_ptr<OrderBookModelListener> OrderBookModel::addListener(Callback callback) {
    auto listener = OrderBookModelListener::create(std::move(callback));

    addListener(listener);

    return listener;
}

void OrderBookModel::removeListener(const std::shared_ptr<OrderBookModelListener> &listener) {
    using namespace isolated::model;

    if (!listener) {
        return;
    }

    const auto &handle = impl_->handle;

    impl_->listeners.remove(listener.get(), [&handle](const JavaObjectHandle<OrderBookModelListenerTag> &native) {
        IsolatedOrderBookModel::Listener::remove(handle, native);
    });
}

void OrderBookModel::setExecutor(std::nullptr_t) {
    setExecutorImpl(nullptr);
}

void OrderBookModel::setExecutorImpl(void *executor) {
    isolated::model::IsolatedOrderBookModel::setExecutor(impl_->handle, executor);
}

JavaObjectHandle<ExecutorTag> OrderBookModel::getExecutor() const {
    return isolated::model::IsolatedOrderBookModel::getExecutor(impl_->handle);
}

std::string OrderBookModel::toString() const {
    return "OrderBookModel{" + JavaObject::toString(impl_->handle.get()) + "}";
}

DXFCPP_END_NAMESPACE
