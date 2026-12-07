// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../../../include/dxfeed_graal_cpp_api/api/DXFeed.hpp"
#include "../../../include/dxfeed_graal_cpp_api/executors/InPlaceExecutor.hpp"
#include "../../../include/dxfeed_graal_cpp_api/model/TimeSeriesEventModel.hpp"
#include "../../../include/dxfeed_graal_cpp_api/symbols/SymbolWrapper.hpp"
#include "IsolatedObservableListModel.hpp"

#include <cstdint>
#include <optional>

DXFCPP_BEGIN_NAMESPACE

// The dxfg_v4_TimeSeriesEventModel_ functions are experimental: create() checks the advanced revision of the SDK
// library first (Isolate::checkAdvancedRevision()).
namespace isolated::model::IsolatedTimeSeriesEventModel {

// int32_t dxfg_v4_TimeSeriesEventModel_new(graal_isolatethread_t *thread, dxfg_v4_event_clazz_t clazz,
// DXFG_OUT dxfg_v4_time_series_event_model_t **timeSeriesEventModel);
JavaObjectHandle<TimeSeriesEventModelTag> create(const EventTypeEnum &eventType);

// int32_t dxfg_v4_TimeSeriesEventModel_attach(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t *model,
// dxfg_v4_feed_t *feed);
void attach(const JavaObjectHandle<TimeSeriesEventModelTag> &model, const JavaObjectHandle<DXFeed> &feed);

// int32_t dxfg_v4_TimeSeriesEventModel_detach(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t *model,
// dxfg_v4_feed_t *feed);
void detach(const JavaObjectHandle<TimeSeriesEventModelTag> &model, const JavaObjectHandle<DXFeed> &feed);

// int32_t dxfg_v4_TimeSeriesEventModel_close(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t *model);
void close(const JavaObjectHandle<TimeSeriesEventModelTag> &model);

// int32_t dxfg_v4_TimeSeriesEventModel_getExecutor(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t
// *model, DXFG_OUT dxfg_v4_executor_t **executor); An empty handle means the default executor of the feed.
JavaObjectHandle<ExecutorTag> getExecutor(const JavaObjectHandle<TimeSeriesEventModelTag> &model);

// int32_t dxfg_v4_TimeSeriesEventModel_setExecutor(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t
// *model, dxfg_v4_executor_t *executor); A null executor means the default executor of the feed.
void setExecutor(const JavaObjectHandle<TimeSeriesEventModelTag> &model, void * /* dxfg_v4_executor_t* */ executor);

// int32_t dxfg_v4_TimeSeriesEventModel_clear(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t *model);
void clear(const JavaObjectHandle<TimeSeriesEventModelTag> &model);

// int32_t dxfg_v4_TimeSeriesEventModel_getSymbol(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t
// *model, DXFG_OUT dxfg_v4_symbol_t **symbol); An empty value means that the model is not subscribed.
std::optional<SymbolWrapper> getSymbol(const JavaObjectHandle<TimeSeriesEventModelTag> &model);

// int32_t dxfg_v4_TimeSeriesEventModel_setSymbol(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t
// *model, dxfg_v4_symbol_t *symbol);
void setSymbol(const JavaObjectHandle<TimeSeriesEventModelTag> &model, const SymbolWrapper &symbol);

// int32_t dxfg_v4_TimeSeriesEventModel_getSizeLimit(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t
// *model, DXFG_OUT int32_t *sizeLimit);
std::int32_t getSizeLimit(const JavaObjectHandle<TimeSeriesEventModelTag> &model);

// int32_t dxfg_v4_TimeSeriesEventModel_setSizeLimit(graal_isolatethread_t *thread, dxfg_v4_time_series_event_model_t
// *model, int32_t sizeLimit);
void setSizeLimit(const JavaObjectHandle<TimeSeriesEventModelTag> &model, std::int32_t sizeLimit);

// int32_t dxfg_v4_TimeSeriesEventModel_getFromTime(graal_isolatethread_t *thread,
// dxfg_v4_time_series_event_model_t *model, DXFG_OUT int64_t *fromTime);
std::int64_t getFromTime(const JavaObjectHandle<TimeSeriesEventModelTag> &model);

// int32_t dxfg_v4_TimeSeriesEventModel_setFromTime(graal_isolatethread_t *thread,
// dxfg_v4_time_series_event_model_t *model, int64_t fromTime);
void setFromTime(const JavaObjectHandle<TimeSeriesEventModelTag> &model, std::int64_t fromTime);

// int32_t dxfg_v4_TimeSeriesEventModel_getEventsList(graal_isolatethread_t *thread,
// dxfg_v4_time_series_event_model_t *model, DXFG_OUT dxfg_v4_observable_list_model_t **eventsList);
JavaObjectHandle<ObservableListModelTag> getEventsList(const JavaObjectHandle<TimeSeriesEventModelTag> &model);

} // namespace isolated::model::IsolatedTimeSeriesEventModel

DXFCPP_END_NAMESPACE

DXFCXX_DISABLE_MSC_WARNINGS_POP()
