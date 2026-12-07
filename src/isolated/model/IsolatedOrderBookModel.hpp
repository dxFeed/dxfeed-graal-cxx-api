// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../../../include/dxfeed_graal_cpp_api/api/DXFeed.hpp"
#include "../../../include/dxfeed_graal_cpp_api/executors/InPlaceExecutor.hpp"
#include "../../../include/dxfeed_graal_cpp_api/model/OrderBookModel.hpp"
#include "IsolatedObservableListModel.hpp"

#include <cstdint>
#include <string>
#include <string_view>

DXFCPP_BEGIN_NAMESPACE

// The tag of the handle of the native listener of the model.
struct OrderBookModelListenerTag {};

// The dxfg_v4_OrderBookModel_ functions are experimental: create() checks the advanced revision of the SDK library first
// (Isolate::checkAdvancedRevision()).
namespace isolated::model::IsolatedOrderBookModel {

// int32_t dxfg_v4_OrderBookModel_new(graal_isolatethread_t *thread, DXFG_OUT dxfg_v4_order_book_model_t **orderBookModel);
JavaObjectHandle<OrderBookModelTag> create();

// int32_t dxfg_v4_OrderBookModel_attach(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// dxfg_v4_feed_t *feed);
void attach(const JavaObjectHandle<OrderBookModelTag> &model, const JavaObjectHandle<DXFeed> &feed);

// int32_t dxfg_v4_OrderBookModel_detach(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// dxfg_v4_feed_t *feed);
void detach(const JavaObjectHandle<OrderBookModelTag> &model, const JavaObjectHandle<DXFeed> &feed);

// int32_t dxfg_v4_OrderBookModel_close(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model);
void close(const JavaObjectHandle<OrderBookModelTag> &model);

// int32_t dxfg_v4_OrderBookModel_getExecutor(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// DXFG_OUT dxfg_v4_executor_t **executor);
// An empty handle means the default executor of the feed.
JavaObjectHandle<ExecutorTag> getExecutor(const JavaObjectHandle<OrderBookModelTag> &model);

// int32_t dxfg_v4_OrderBookModel_setExecutor(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// dxfg_v4_executor_t *executor);
// A null executor means the default executor of the feed.
void setExecutor(const JavaObjectHandle<OrderBookModelTag> &model, void * /* dxfg_v4_executor_t* */ executor);

// int32_t dxfg_v4_OrderBookModel_clear(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model);
void clear(const JavaObjectHandle<OrderBookModelTag> &model);

// int32_t dxfg_v4_OrderBookModel_getFilter(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// DXFG_OUT dxfg_v4_order_book_model_filter_t *filter);
OrderBookModelFilter getFilter(const JavaObjectHandle<OrderBookModelTag> &model);

// int32_t dxfg_v4_OrderBookModel_setFilter(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// dxfg_v4_order_book_model_filter_t filter);
void setFilter(const JavaObjectHandle<OrderBookModelTag> &model, OrderBookModelFilter filter);

// int32_t dxfg_v4_OrderBookModel_getSymbol(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// DXFG_OUT const char **symbol);
// An empty string means that the model is not subscribed.
std::string getSymbol(const JavaObjectHandle<OrderBookModelTag> &model);

// int32_t dxfg_v4_OrderBookModel_setSymbol(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// const char *symbol);
// An empty symbol unsubscribes the model.
void setSymbol(const JavaObjectHandle<OrderBookModelTag> &model, std::string_view symbol);

// int32_t dxfg_v4_OrderBookModel_getLotSize(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// DXFG_OUT int32_t *lotSize);
std::int32_t getLotSize(const JavaObjectHandle<OrderBookModelTag> &model);

// int32_t dxfg_v4_OrderBookModel_setLotSize(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// int32_t lotSize);
void setLotSize(const JavaObjectHandle<OrderBookModelTag> &model, std::int32_t lotSize);

// int32_t dxfg_v4_OrderBookModel_getBuyOrders(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// DXFG_OUT dxfg_v4_observable_list_model_t **buyOrders);
JavaObjectHandle<ObservableListModelTag> getBuyOrders(const JavaObjectHandle<OrderBookModelTag> &model);

// int32_t dxfg_v4_OrderBookModel_getSellOrders(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// DXFG_OUT dxfg_v4_observable_list_model_t **sellOrders);
JavaObjectHandle<ObservableListModelTag> getSellOrders(const JavaObjectHandle<OrderBookModelTag> &model);

namespace Listener {

// int32_t dxfg_v4_OrderBookModelListener_new(graal_isolatethread_t *thread,
// dxfg_v4_order_book_model_listener_function user_func, void *user_data,
// DXFG_OUT dxfg_v4_order_book_model_listener_t **orderBookModelListener);
// The function is `void (*)(graal_isolatethread_t *, dxfg_v4_order_book_model_t *model, void *userData)`.
JavaObjectHandle<OrderBookModelListenerTag> create(void * /* function */ function, void *userData);

// int32_t dxfg_v4_OrderBookModel_addListener(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// dxfg_v4_order_book_model_listener_t *listener);
void add(const JavaObjectHandle<OrderBookModelTag> &model, const JavaObjectHandle<OrderBookModelListenerTag> &listener);

// int32_t dxfg_v4_OrderBookModel_removeListener(graal_isolatethread_t *thread, dxfg_v4_order_book_model_t *model,
// dxfg_v4_order_book_model_listener_t *listener);
void remove(const JavaObjectHandle<OrderBookModelTag> &model,
            const JavaObjectHandle<OrderBookModelListenerTag> &listener);

} // namespace Listener

} // namespace isolated::model::IsolatedOrderBookModel

DXFCPP_END_NAMESPACE

DXFCXX_DISABLE_MSC_WARNINGS_POP()
