// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../../../include/dxfeed_graal_cpp_api/detail/JavaObjectHandle.hpp"
#include "../../../include/dxfeed_graal_cpp_api/event/EventType.hpp"

#include <memory>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

// The tags of the handles of the lists of the models (the buy and sell orders of OrderBookModel, the events of
// IndexedEventModel and TimeSeriesEventModel) and of the listeners of the lists.
struct ObservableListModelTag {};
struct ObservableListModelListenerTag {};

// The generic layer of the lists of events that the list models return: it does not depend on the model that owns the
// list. The dxfg_v4_ObservableListModel_ functions are experimental: the model that returns the list checks the
// advanced revision of the SDK library first, so a list handle exists only if the revision is supported.
namespace isolated::model::IsolatedObservableListModel {

// int32_t dxfg_v4_ObservableListModel_toArray(graal_isolatethread_t *thread, dxfg_v4_observable_list_model_t *list,
// DXFG_OUT dxfg_v4_event_type_list **events);
// The copy of the events of the list: it does not change when the list changes.
std::vector<std::shared_ptr<EventType>> toArray(const JavaObjectHandle<ObservableListModelTag> &list);

// int32_t dxfg_v4_ObservableListModelListener_new(graal_isolatethread_t *thread,
// dxfg_v4_observable_list_model_listener_function user_func, void *user_data,
// DXFG_OUT dxfg_v4_observable_list_model_listener_t **observableListModelListener);
// The function is `void (*)(graal_isolatethread_t *, dxfg_v4_event_type_list *events, void *userData)`.
JavaObjectHandle<ObservableListModelListenerTag> createListener(void * /* function */ function, void *userData);

// int32_t dxfg_v4_ObservableListModel_addListener(graal_isolatethread_t *thread, dxfg_v4_observable_list_model_t *list,
// dxfg_v4_observable_list_model_listener_t *listener);
void addListener(const JavaObjectHandle<ObservableListModelTag> &list,
                 const JavaObjectHandle<ObservableListModelListenerTag> &listener);

// int32_t dxfg_v4_ObservableListModel_removeListener(graal_isolatethread_t *thread,
// dxfg_v4_observable_list_model_t *list, dxfg_v4_observable_list_model_listener_t *listener);
void removeListener(const JavaObjectHandle<ObservableListModelTag> &list,
                    const JavaObjectHandle<ObservableListModelListenerTag> &listener);

} // namespace isolated::model::IsolatedObservableListModel

DXFCPP_END_NAMESPACE

DXFCXX_DISABLE_MSC_WARNINGS_POP()
