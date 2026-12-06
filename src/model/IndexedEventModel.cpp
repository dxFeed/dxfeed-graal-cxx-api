// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_cpp_api/model/IndexedEventModel.hpp"

#include "../../include/dxfeed_graal_cpp_api/api/DXFeed.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../internal/CallbackBarrier.hpp"
#include "../isolated/internal/IsolatedObject.hpp"
#include "../isolated/model/IsolatedIndexedEventModel.hpp"
#include "../isolated/model/IsolatedObservableListModel.hpp"
#include "ModelListenerSet.hpp"

#include <dxfg_v4_api.h>

#include <atomic>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

// Deliberately parallel to TimeSeriesEventModel.cpp, like IndexedTxModel and TimeSeriesTxModel:
// a change here must be mirrored there.
struct IndexedEventModelImpl::Impl {
    using Listeners = ModelListenerSet<ObservableListModelListenerTag>;

    JavaObjectHandle<IndexedEventModelTag> handle{};
    std::atomic<bool> closed{false};
    // Declared after the handle to be destroyed first: the registrations are released before the model handle, so the
    // native listeners are not called after that.
    Listeners listeners{};

    // typedef void (*dxfg_v4_observable_list_model_listener_function)(graal_isolatethread_t *thread,
    // dxfg_v4_event_type_list *events, void *user_data);
    static void onListChanged(graal_isolatethread_t * /* thread */, dxfg_v4_event_type_list * /* events */,
                              void *userData) {
        runCallback("IndexedEventModelListener", [userData] {
            Listeners::deliver(userData);
        });
    }
};

IndexedEventModelImpl::IndexedEventModelImpl() : impl_{std::make_unique<Impl>()} {
}

IndexedEventModelImpl::~IndexedEventModelImpl() noexcept = default;

void IndexedEventModelImpl::createImpl(const EventTypeEnum &eventType) {
    impl_->handle = isolated::model::IsolatedIndexedEventModel::create(eventType);
}

void IndexedEventModelImpl::attachImpl(const std::shared_ptr<DXFeed> &feed) const {
    if (!feed) {
        throw InvalidArgumentException("The `feed` is nullptr");
    }

    isolated::model::IsolatedIndexedEventModel::attach(impl_->handle, feed->handle_);
}

void IndexedEventModelImpl::detachImpl(const std::shared_ptr<DXFeed> &feed) const {
    if (!feed) {
        throw InvalidArgumentException("The `feed` is nullptr");
    }

    isolated::model::IsolatedIndexedEventModel::detach(impl_->handle, feed->handle_);
}

void IndexedEventModelImpl::closeImpl() const {
    if (!impl_->handle) {
        return;
    }

    impl_->closed = true;

    // The native model removes its listeners.
    isolated::model::IsolatedIndexedEventModel::close(impl_->handle);
    impl_->listeners.clear();
}

std::optional<SymbolWrapper> IndexedEventModelImpl::getSymbolImpl() const {
    return isolated::model::IsolatedIndexedEventModel::getSymbol(impl_->handle);
}

void IndexedEventModelImpl::setSymbolImpl(const SymbolWrapper &symbol) const {
    isolated::model::IsolatedIndexedEventModel::setSymbol(impl_->handle, symbol);
}

void IndexedEventModelImpl::clearImpl() const {
    isolated::model::IsolatedIndexedEventModel::clear(impl_->handle);
}

std::int32_t IndexedEventModelImpl::getSizeLimitImpl() const {
    return isolated::model::IsolatedIndexedEventModel::getSizeLimit(impl_->handle);
}

void IndexedEventModelImpl::setSizeLimitImpl(std::int32_t sizeLimit) const {
    isolated::model::IsolatedIndexedEventModel::setSizeLimit(impl_->handle, sizeLimit);
}

std::vector<std::shared_ptr<EventType>> IndexedEventModelImpl::getEventsListImpl() const {
    using namespace isolated::model;

    return IsolatedObservableListModel::toArray(IsolatedIndexedEventModel::getEventsList(impl_->handle));
}

bool IndexedEventModelImpl::addListenerImpl(const void *key, std::function<void()> notify) const {
    using namespace isolated::model;

    if (impl_->closed) {
        return false;
    }

    const auto &handle = impl_->handle;

    return impl_->listeners.add(
        key, std::move(notify),
        [](void *userData) {
            return IsolatedObservableListModel::createListener(dxfcpp::bit_cast<void *>(&Impl::onListChanged),
                                                               userData);
        },
        [&handle](const JavaObjectHandle<ObservableListModelListenerTag> &native) {
            IsolatedObservableListModel::addListener(IsolatedIndexedEventModel::getEventsList(handle), native);
        });
}

void IndexedEventModelImpl::removeListenerImpl(const void *key) const {
    using namespace isolated::model;

    const auto &handle = impl_->handle;

    impl_->listeners.remove(key, [&handle](const JavaObjectHandle<ObservableListModelListenerTag> &native) {
        IsolatedObservableListModel::removeListener(IsolatedIndexedEventModel::getEventsList(handle), native);
    });
}

void IndexedEventModelImpl::setExecutorImpl(void *executor) const {
    isolated::model::IsolatedIndexedEventModel::setExecutor(impl_->handle, executor);
}

JavaObjectHandle<ExecutorTag> IndexedEventModelImpl::getExecutorImpl() const {
    return isolated::model::IsolatedIndexedEventModel::getExecutor(impl_->handle);
}

std::string IndexedEventModelImpl::toStringImpl() const {
    return JavaObject::toString(impl_->handle.get());
}

DXFCPP_END_NAMESPACE
