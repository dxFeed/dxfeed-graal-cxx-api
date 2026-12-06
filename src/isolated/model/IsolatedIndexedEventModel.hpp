// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../../../include/dxfeed_graal_cpp_api/api/DXFeed.hpp"
#include "../../../include/dxfeed_graal_cpp_api/executors/InPlaceExecutor.hpp"
#include "../../../include/dxfeed_graal_cpp_api/model/IndexedEventModel.hpp"
#include "../../../include/dxfeed_graal_cpp_api/symbols/SymbolWrapper.hpp"
#include "IsolatedObservableListModel.hpp"

#include <cstdint>
#include <optional>

DXFCPP_BEGIN_NAMESPACE

// The dxfg_v4_IndexedEventModel_ functions are experimental: create() checks the advanced revision of the SDK library
// first (Isolate::checkAdvancedRevision()).
namespace isolated::model::IsolatedIndexedEventModel {

// int32_t dxfg_v4_IndexedEventModel_new(graal_isolatethread_t *thread, dxfg_v4_event_clazz_t clazz,
// DXFG_OUT dxfg_v4_indexed_event_model_t **indexedEventModel);
JavaObjectHandle<IndexedEventModelTag> create(const EventTypeEnum &eventType);

// int32_t dxfg_v4_IndexedEventModel_attach(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model,
// dxfg_v4_feed_t *feed);
void attach(const JavaObjectHandle<IndexedEventModelTag> &model, const JavaObjectHandle<DXFeed> &feed);

// int32_t dxfg_v4_IndexedEventModel_detach(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model,
// dxfg_v4_feed_t *feed);
void detach(const JavaObjectHandle<IndexedEventModelTag> &model, const JavaObjectHandle<DXFeed> &feed);

// int32_t dxfg_v4_IndexedEventModel_close(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model);
void close(const JavaObjectHandle<IndexedEventModelTag> &model);

// int32_t dxfg_v4_IndexedEventModel_getExecutor(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model,
// DXFG_OUT dxfg_v4_executor_t **executor);
// An empty handle means the default executor of the feed.
JavaObjectHandle<ExecutorTag> getExecutor(const JavaObjectHandle<IndexedEventModelTag> &model);

// int32_t dxfg_v4_IndexedEventModel_setExecutor(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model,
// dxfg_v4_executor_t *executor);
// A null executor means the default executor of the feed.
void setExecutor(const JavaObjectHandle<IndexedEventModelTag> &model, void * /* dxfg_v4_executor_t* */ executor);

// int32_t dxfg_v4_IndexedEventModel_clear(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model);
void clear(const JavaObjectHandle<IndexedEventModelTag> &model);

// int32_t dxfg_v4_IndexedEventModel_getSymbol(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model,
// DXFG_OUT dxfg_v4_symbol_t **symbol);
// An empty value means that the model is not subscribed.
std::optional<SymbolWrapper> getSymbol(const JavaObjectHandle<IndexedEventModelTag> &model);

// int32_t dxfg_v4_IndexedEventModel_setSymbol(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model,
// dxfg_v4_symbol_t *symbol);
void setSymbol(const JavaObjectHandle<IndexedEventModelTag> &model, const SymbolWrapper &symbol);

// int32_t dxfg_v4_IndexedEventModel_getSizeLimit(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model,
// DXFG_OUT int32_t *sizeLimit);
std::int32_t getSizeLimit(const JavaObjectHandle<IndexedEventModelTag> &model);

// int32_t dxfg_v4_IndexedEventModel_setSizeLimit(graal_isolatethread_t *thread, dxfg_v4_indexed_event_model_t *model,
// int32_t sizeLimit);
void setSizeLimit(const JavaObjectHandle<IndexedEventModelTag> &model, std::int32_t sizeLimit);

// int32_t dxfg_v4_IndexedEventModel_getEventsList(graal_isolatethread_t *thread,
// dxfg_v4_indexed_event_model_t *model, DXFG_OUT dxfg_v4_observable_list_model_t **eventsList);
JavaObjectHandle<ObservableListModelTag> getEventsList(const JavaObjectHandle<IndexedEventModelTag> &model);

} // namespace isolated::model::IsolatedIndexedEventModel

DXFCPP_END_NAMESPACE

DXFCXX_DISABLE_MSC_WARNINGS_POP()
