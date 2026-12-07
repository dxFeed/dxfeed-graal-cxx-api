// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "IsolatedOrderBookModel.hpp"

#include "../../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../IsolatedCommon.hpp"
#include "../SdkString.hpp"
#include "../internal/IsolatedString.hpp"

#include <dxfg_v4_api.h>

#include <memory>
#include <string>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::model::IsolatedOrderBookModel {

namespace {

dxfg_v4_order_book_model_t *toGraal(const JavaObjectHandle<OrderBookModelTag> &model, const char *function) {
    if (!model) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `model` handle is invalid");
    }

    return static_cast<dxfg_v4_order_book_model_t *>(model.get());
}

dxfg_v4_feed_t *toGraal(const JavaObjectHandle<DXFeed> &feed, const char *function) {
    if (!feed) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `feed` handle is invalid");
    }

    return static_cast<dxfg_v4_feed_t *>(feed.get());
}

dxfg_v4_order_book_model_listener_t *toGraal(const JavaObjectHandle<OrderBookModelListenerTag> &listener,
                                             const char *function) {
    if (!listener) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `listener` handle is invalid");
    }

    return static_cast<dxfg_v4_order_book_model_listener_t *>(listener.get());
}

// The order of the values is the one of the dxfg_v4_order_book_model_filter_t.
dxfg_v4_order_book_model_filter_t toGraal(OrderBookModelFilter filter) {
    switch (filter) {
    case OrderBookModelFilter::COMPOSITE:
        return COMPOSITE;
    case OrderBookModelFilter::REGIONAL:
        return REGIONAL;
    case OrderBookModelFilter::AGGREGATE:
        return AGGREGATE;
    case OrderBookModelFilter::ORDER:
        return ORDER;
    case OrderBookModelFilter::COMPOSITE_REGIONAL:
        return COMPOSITE_REGIONAL;
    case OrderBookModelFilter::COMPOSITE_REGIONAL_AGGREGATE:
        return COMPOSITE_REGIONAL_AGGREGATE;
    case OrderBookModelFilter::ALL:
        return ALL;
    }

    throw InvalidArgumentException("Unable to execute function `dxfg_v4_OrderBookModel_setFilter`. The `filter` is "
                                   "unknown");
}

OrderBookModelFilter fromGraal(dxfg_v4_order_book_model_filter_t filter) {
    switch (filter) {
    case COMPOSITE:
        return OrderBookModelFilter::COMPOSITE;
    case REGIONAL:
        return OrderBookModelFilter::REGIONAL;
    case AGGREGATE:
        return OrderBookModelFilter::AGGREGATE;
    case ORDER:
        return OrderBookModelFilter::ORDER;
    case COMPOSITE_REGIONAL:
        return OrderBookModelFilter::COMPOSITE_REGIONAL;
    case COMPOSITE_REGIONAL_AGGREGATE:
        return OrderBookModelFilter::COMPOSITE_REGIONAL_AGGREGATE;
    case ALL:
        return OrderBookModelFilter::ALL;
    }

    throw RuntimeException("Unknown filter of `dxfg_v4_OrderBookModel_getFilter`: " +
                           std::to_string(static_cast<int>(filter)));
}

} // namespace

JavaObjectHandle<OrderBookModelTag> create() {
    Isolate::checkAdvancedRevision();

    return JavaObjectHandle<OrderBookModelTag>{runGraalV4FunctionWithNonNullResult(dxfg_v4_OrderBookModel_new)};
}

void attach(const JavaObjectHandle<OrderBookModelTag> &model, const JavaObjectHandle<DXFeed> &feed) {
    constexpr auto function = "dxfg_v4_OrderBookModel_attach";

    runGraalV4Function(dxfg_v4_OrderBookModel_attach, toGraal(model, function), toGraal(feed, function));
}

void detach(const JavaObjectHandle<OrderBookModelTag> &model, const JavaObjectHandle<DXFeed> &feed) {
    constexpr auto function = "dxfg_v4_OrderBookModel_detach";

    runGraalV4Function(dxfg_v4_OrderBookModel_detach, toGraal(model, function), toGraal(feed, function));
}

void close(const JavaObjectHandle<OrderBookModelTag> &model) {
    runGraalV4Function(dxfg_v4_OrderBookModel_close, toGraal(model, "dxfg_v4_OrderBookModel_close"));
}

JavaObjectHandle<ExecutorTag> getExecutor(const JavaObjectHandle<OrderBookModelTag> &model) {
    return JavaObjectHandle<ExecutorTag>{runGraalV4FunctionWithResult(
        dxfg_v4_OrderBookModel_getExecutor, toGraal(model, "dxfg_v4_OrderBookModel_getExecutor"))};
}

void setExecutor(const JavaObjectHandle<OrderBookModelTag> &model, void *executor) {
    runGraalV4Function(dxfg_v4_OrderBookModel_setExecutor, toGraal(model, "dxfg_v4_OrderBookModel_setExecutor"),
                       static_cast<dxfg_v4_executor_t *>(executor));
}

void clear(const JavaObjectHandle<OrderBookModelTag> &model) {
    runGraalV4Function(dxfg_v4_OrderBookModel_clear, toGraal(model, "dxfg_v4_OrderBookModel_clear"));
}

OrderBookModelFilter getFilter(const JavaObjectHandle<OrderBookModelTag> &model) {
    return fromGraal(runGraalV4FunctionWithResult(dxfg_v4_OrderBookModel_getFilter,
                                                  toGraal(model, "dxfg_v4_OrderBookModel_getFilter")));
}

void setFilter(const JavaObjectHandle<OrderBookModelTag> &model, OrderBookModelFilter filter) {
    auto *graalModel = toGraal(model, "dxfg_v4_OrderBookModel_setFilter");

    runGraalV4Function(dxfg_v4_OrderBookModel_setFilter, graalModel, toGraal(filter));
}

std::string getSymbol(const JavaObjectHandle<OrderBookModelTag> &model) {
    const char *symbol = runGraalV4FunctionWithResult(dxfg_v4_OrderBookModel_getSymbol,
                                                      toGraal(model, "dxfg_v4_OrderBookModel_getSymbol"));

    const auto u = internal::IsolatedString::toUnique(symbol);

    return symbol ? std::string(symbol) : std::string();
}

void setSymbol(const JavaObjectHandle<OrderBookModelTag> &model, std::string_view symbol) {
    auto *graalModel = toGraal(model, "dxfg_v4_OrderBookModel_setSymbol");

    if (symbol.empty()) {
        runGraalV4Function(dxfg_v4_OrderBookModel_setSymbol, graalModel, static_cast<const char *>(nullptr));

        return;
    }

    const SdkString graalSymbol{symbol, "OrderBookModel::setSymbol(symbol)"};

    runGraalV4Function(dxfg_v4_OrderBookModel_setSymbol, graalModel, graalSymbol.c_str());
}

std::int32_t getLotSize(const JavaObjectHandle<OrderBookModelTag> &model) {
    return runGraalV4FunctionWithResult(dxfg_v4_OrderBookModel_getLotSize,
                                        toGraal(model, "dxfg_v4_OrderBookModel_getLotSize"));
}

void setLotSize(const JavaObjectHandle<OrderBookModelTag> &model, std::int32_t lotSize) {
    runGraalV4Function(dxfg_v4_OrderBookModel_setLotSize, toGraal(model, "dxfg_v4_OrderBookModel_setLotSize"),
                       lotSize);
}

JavaObjectHandle<ObservableListModelTag> getBuyOrders(const JavaObjectHandle<OrderBookModelTag> &model) {
    return JavaObjectHandle<ObservableListModelTag>{runGraalV4FunctionWithNonNullResult(
        dxfg_v4_OrderBookModel_getBuyOrders, toGraal(model, "dxfg_v4_OrderBookModel_getBuyOrders"))};
}

JavaObjectHandle<ObservableListModelTag> getSellOrders(const JavaObjectHandle<OrderBookModelTag> &model) {
    return JavaObjectHandle<ObservableListModelTag>{runGraalV4FunctionWithNonNullResult(
        dxfg_v4_OrderBookModel_getSellOrders, toGraal(model, "dxfg_v4_OrderBookModel_getSellOrders"))};
}

namespace Listener {

JavaObjectHandle<OrderBookModelListenerTag> create(void *function, void *userData) {
    if (!function) {
        throw InvalidArgumentException("Unable to execute function `dxfg_v4_OrderBookModelListener_new`. The "
                                       "`function` is nullptr");
    }

    // The listener functions are experimental, as the models are.
    Isolate::checkAdvancedRevision();

    return JavaObjectHandle<OrderBookModelListenerTag>{runGraalV4FunctionWithNonNullResult(
        dxfg_v4_OrderBookModelListener_new, dxfcpp::bit_cast<dxfg_v4_order_book_model_listener_function>(function),
        userData)};
}

void add(const JavaObjectHandle<OrderBookModelTag> &model, const JavaObjectHandle<OrderBookModelListenerTag> &listener) {
    constexpr auto function = "dxfg_v4_OrderBookModel_addListener";

    runGraalV4Function(dxfg_v4_OrderBookModel_addListener, toGraal(model, function), toGraal(listener, function));
}

void remove(const JavaObjectHandle<OrderBookModelTag> &model,
            const JavaObjectHandle<OrderBookModelListenerTag> &listener) {
    constexpr auto function = "dxfg_v4_OrderBookModel_removeListener";

    runGraalV4Function(dxfg_v4_OrderBookModel_removeListener, toGraal(model, function), toGraal(listener, function));
}

} // namespace Listener

} // namespace isolated::model::IsolatedOrderBookModel

DXFCPP_END_NAMESPACE
