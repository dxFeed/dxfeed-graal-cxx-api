// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_cpp_api/model/TimeSeriesEventModel.hpp"

#include "../../include/dxfeed_graal_cpp_api/api/DXFeed.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../internal/CallbackBarrier.hpp"
#include "../isolated/internal/IsolatedObject.hpp"
#include "../isolated/model/IsolatedObservableListModel.hpp"
#include "../isolated/model/IsolatedTimeSeriesEventModel.hpp"
#include "ModelListenerSet.hpp"

#include <dxfg_v4_api.h>

#include <atomic>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

// Deliberately parallel to IndexedEventModel.cpp, like IndexedTxModel and TimeSeriesTxModel:
// a change here must be mirrored there.
struct TimeSeriesEventModelImpl::Impl {
    using Listeners = ModelListenerSet<ObservableListModelListenerTag>;

    JavaObjectHandle<TimeSeriesEventModelTag> handle{};
    std::atomic<bool> closed{false};
    // Declared after the handle to be destroyed first: the registrations are released before the model handle, so the
    // native listeners are not called after that.
    Listeners listeners{};

    // typedef void (*dxfg_v4_observable_list_model_listener_function)(graal_isolatethread_t *thread,
    // dxfg_v4_event_type_list *events, void *user_data);
    static void onListChanged(graal_isolatethread_t * /* thread */, dxfg_v4_event_type_list * /* events */,
                              void *userData) {
        runCallback("TimeSeriesEventModelListener", [userData] {
            Listeners::deliver(userData);
        });
    }
};

TimeSeriesEventModelImpl::TimeSeriesEventModelImpl() : impl_{std::make_unique<Impl>()} {
}

TimeSeriesEventModelImpl::~TimeSeriesEventModelImpl() noexcept = default;

void TimeSeriesEventModelImpl::createImpl(const EventTypeEnum &eventType) {
    impl_->handle = isolated::model::IsolatedTimeSeriesEventModel::create(eventType);
}

void TimeSeriesEventModelImpl::attachImpl(const std::shared_ptr<DXFeed> &feed) const {
    if (!feed) {
        throw InvalidArgumentException("The `feed` is nullptr");
    }

    isolated::model::IsolatedTimeSeriesEventModel::attach(impl_->handle, feed->handle_);
}

void TimeSeriesEventModelImpl::detachImpl(const std::shared_ptr<DXFeed> &feed) const {
    if (!feed) {
        throw InvalidArgumentException("The `feed` is nullptr");
    }

    isolated::model::IsolatedTimeSeriesEventModel::detach(impl_->handle, feed->handle_);
}

void TimeSeriesEventModelImpl::closeImpl() const {
    if (!impl_->handle) {
        return;
    }

    impl_->closed = true;

    // The native model removes its listeners.
    isolated::model::IsolatedTimeSeriesEventModel::close(impl_->handle);
    impl_->listeners.clear();
}

std::optional<SymbolWrapper> TimeSeriesEventModelImpl::getSymbolImpl() const {
    return isolated::model::IsolatedTimeSeriesEventModel::getSymbol(impl_->handle);
}

void TimeSeriesEventModelImpl::setSymbolImpl(const SymbolWrapper &symbol) const {
    isolated::model::IsolatedTimeSeriesEventModel::setSymbol(impl_->handle, symbol);
}

void TimeSeriesEventModelImpl::clearImpl() const {
    isolated::model::IsolatedTimeSeriesEventModel::clear(impl_->handle);
}

std::int64_t TimeSeriesEventModelImpl::getFromTimeImpl() const {
    return isolated::model::IsolatedTimeSeriesEventModel::getFromTime(impl_->handle);
}

void TimeSeriesEventModelImpl::setFromTimeImpl(std::int64_t fromTime) const {
    isolated::model::IsolatedTimeSeriesEventModel::setFromTime(impl_->handle, fromTime);
}

std::int32_t TimeSeriesEventModelImpl::getSizeLimitImpl() const {
    return isolated::model::IsolatedTimeSeriesEventModel::getSizeLimit(impl_->handle);
}

void TimeSeriesEventModelImpl::setSizeLimitImpl(std::int32_t sizeLimit) const {
    isolated::model::IsolatedTimeSeriesEventModel::setSizeLimit(impl_->handle, sizeLimit);
}

std::vector<std::shared_ptr<EventType>> TimeSeriesEventModelImpl::getEventsListImpl() const {
    using namespace isolated::model;

    return IsolatedObservableListModel::toArray(IsolatedTimeSeriesEventModel::getEventsList(impl_->handle));
}

bool TimeSeriesEventModelImpl::addListenerImpl(const void *key, std::function<void()> notify) const {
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
            IsolatedObservableListModel::addListener(IsolatedTimeSeriesEventModel::getEventsList(handle), native);
        });
}

void TimeSeriesEventModelImpl::removeListenerImpl(const void *key) const {
    using namespace isolated::model;

    const auto &handle = impl_->handle;

    impl_->listeners.remove(key, [&handle](const JavaObjectHandle<ObservableListModelListenerTag> &native) {
        IsolatedObservableListModel::removeListener(IsolatedTimeSeriesEventModel::getEventsList(handle), native);
    });
}

void TimeSeriesEventModelImpl::setExecutorImpl(void *executor) const {
    isolated::model::IsolatedTimeSeriesEventModel::setExecutor(impl_->handle, executor);
}

JavaObjectHandle<ExecutorTag> TimeSeriesEventModelImpl::getExecutorImpl() const {
    return isolated::model::IsolatedTimeSeriesEventModel::getExecutor(impl_->handle);
}

std::string TimeSeriesEventModelImpl::toStringImpl() const {
    return JavaObject::toString(impl_->handle.get());
}

DXFCPP_END_NAMESPACE
