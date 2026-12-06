// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "IsolatedTimeSeriesEventModel.hpp"

#include "../../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../../internal/CallbackBarrier.hpp"
#include "../IsolatedCommon.hpp"

#include <dxfg_v4_api.h>

#include <memory>
#include <string>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::model::IsolatedTimeSeriesEventModel {

namespace {

dxfg_v4_time_series_event_model_t *toGraal(const JavaObjectHandle<TimeSeriesEventModelTag> &model,
                                           const char *function) {
    if (!model) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `model` handle is invalid");
    }

    return static_cast<dxfg_v4_time_series_event_model_t *>(model.get());
}

dxfg_v4_feed_t *toGraal(const JavaObjectHandle<DXFeed> &feed, const char *function) {
    if (!feed) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `feed` handle is invalid");
    }

    return static_cast<dxfg_v4_feed_t *>(feed.get());
}

// A deleter of std::unique_ptr: a failure to free the symbol must not escape it.
void releaseSymbol(dxfg_v4_symbol_t *symbol) noexcept {
    if (!symbol) {
        return;
    }

    runRelease("TimeSeriesEventModel", [symbol] {
        runGraalV4Function(dxfg_v4_Symbol_release, symbol);
    });
}

} // namespace

JavaObjectHandle<TimeSeriesEventModelTag> create(const EventTypeEnum &eventType) {
    Isolate::checkAdvancedRevision();

    return JavaObjectHandle<TimeSeriesEventModelTag>{runGraalV4FunctionWithNonNullResult(
        dxfg_v4_TimeSeriesEventModel_new, static_cast<dxfg_v4_event_clazz_t>(eventType.getId()))};
}

void attach(const JavaObjectHandle<TimeSeriesEventModelTag> &model, const JavaObjectHandle<DXFeed> &feed) {
    constexpr auto function = "dxfg_v4_TimeSeriesEventModel_attach";

    runGraalV4Function(dxfg_v4_TimeSeriesEventModel_attach, toGraal(model, function), toGraal(feed, function));
}

void detach(const JavaObjectHandle<TimeSeriesEventModelTag> &model, const JavaObjectHandle<DXFeed> &feed) {
    constexpr auto function = "dxfg_v4_TimeSeriesEventModel_detach";

    runGraalV4Function(dxfg_v4_TimeSeriesEventModel_detach, toGraal(model, function), toGraal(feed, function));
}

void close(const JavaObjectHandle<TimeSeriesEventModelTag> &model) {
    runGraalV4Function(dxfg_v4_TimeSeriesEventModel_close, toGraal(model, "dxfg_v4_TimeSeriesEventModel_close"));
}

JavaObjectHandle<ExecutorTag> getExecutor(const JavaObjectHandle<TimeSeriesEventModelTag> &model) {
    return JavaObjectHandle<ExecutorTag>{runGraalV4FunctionWithResult(
        dxfg_v4_TimeSeriesEventModel_getExecutor, toGraal(model, "dxfg_v4_TimeSeriesEventModel_getExecutor"))};
}

void setExecutor(const JavaObjectHandle<TimeSeriesEventModelTag> &model, void *executor) {
    runGraalV4Function(dxfg_v4_TimeSeriesEventModel_setExecutor,
                       toGraal(model, "dxfg_v4_TimeSeriesEventModel_setExecutor"),
                       static_cast<dxfg_v4_executor_t *>(executor));
}

void clear(const JavaObjectHandle<TimeSeriesEventModelTag> &model) {
    runGraalV4Function(dxfg_v4_TimeSeriesEventModel_clear, toGraal(model, "dxfg_v4_TimeSeriesEventModel_clear"));
}

std::optional<SymbolWrapper> getSymbol(const JavaObjectHandle<TimeSeriesEventModelTag> &model) {
    auto *symbol = runGraalV4FunctionWithResult(dxfg_v4_TimeSeriesEventModel_getSymbol,
                                                toGraal(model, "dxfg_v4_TimeSeriesEventModel_getSymbol"));

    if (!symbol) {
        return std::nullopt;
    }

    const std::unique_ptr<dxfg_v4_symbol_t, decltype(&releaseSymbol)> guard{symbol, releaseSymbol};

    return SymbolWrapper::fromGraal(symbol);
}

void setSymbol(const JavaObjectHandle<TimeSeriesEventModelTag> &model, const SymbolWrapper &symbol) {
    auto *graalModel = toGraal(model, "dxfg_v4_TimeSeriesEventModel_setSymbol");
    const auto graalSymbol = symbol.toGraalUnique();

    runGraalV4Function(dxfg_v4_TimeSeriesEventModel_setSymbol, graalModel,
                       static_cast<dxfg_v4_symbol_t *>(graalSymbol.get()));
}

std::int32_t getSizeLimit(const JavaObjectHandle<TimeSeriesEventModelTag> &model) {
    return runGraalV4FunctionWithResult(dxfg_v4_TimeSeriesEventModel_getSizeLimit,
                                        toGraal(model, "dxfg_v4_TimeSeriesEventModel_getSizeLimit"));
}

void setSizeLimit(const JavaObjectHandle<TimeSeriesEventModelTag> &model, std::int32_t sizeLimit) {
    runGraalV4Function(dxfg_v4_TimeSeriesEventModel_setSizeLimit,
                       toGraal(model, "dxfg_v4_TimeSeriesEventModel_setSizeLimit"), sizeLimit);
}

std::int64_t getFromTime(const JavaObjectHandle<TimeSeriesEventModelTag> &model) {
    return runGraalV4FunctionWithResult(dxfg_v4_TimeSeriesEventModel_getFromTime,
                                        toGraal(model, "dxfg_v4_TimeSeriesEventModel_getFromTime"));
}

void setFromTime(const JavaObjectHandle<TimeSeriesEventModelTag> &model, std::int64_t fromTime) {
    runGraalV4Function(dxfg_v4_TimeSeriesEventModel_setFromTime,
                       toGraal(model, "dxfg_v4_TimeSeriesEventModel_setFromTime"), fromTime);
}

JavaObjectHandle<ObservableListModelTag> getEventsList(const JavaObjectHandle<TimeSeriesEventModelTag> &model) {
    return JavaObjectHandle<ObservableListModelTag>{runGraalV4FunctionWithNonNullResult(
        dxfg_v4_TimeSeriesEventModel_getEventsList, toGraal(model, "dxfg_v4_TimeSeriesEventModel_getEventsList"))};
}

} // namespace isolated::model::IsolatedTimeSeriesEventModel

DXFCPP_END_NAMESPACE
