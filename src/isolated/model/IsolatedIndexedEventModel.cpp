// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "IsolatedIndexedEventModel.hpp"

#include "../../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../../internal/CallbackBarrier.hpp"
#include "../IsolatedCommon.hpp"

#include <dxfg_v4_api.h>

#include <memory>
#include <string>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::model::IsolatedIndexedEventModel {

namespace {

dxfg_v4_indexed_event_model_t *toGraal(const JavaObjectHandle<IndexedEventModelTag> &model, const char *function) {
    if (!model) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `model` handle is invalid");
    }

    return static_cast<dxfg_v4_indexed_event_model_t *>(model.get());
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

    runRelease("IndexedEventModel", [symbol] {
        runGraalV4Function(dxfg_v4_Symbol_release, symbol);
    });
}

} // namespace

JavaObjectHandle<IndexedEventModelTag> create(const EventTypeEnum &eventType) {
    Isolate::checkAdvancedRevision();

    return JavaObjectHandle<IndexedEventModelTag>{runGraalV4FunctionWithNonNullResult(
        dxfg_v4_IndexedEventModel_new, static_cast<dxfg_v4_event_clazz_t>(eventType.getId()))};
}

void attach(const JavaObjectHandle<IndexedEventModelTag> &model, const JavaObjectHandle<DXFeed> &feed) {
    constexpr auto function = "dxfg_v4_IndexedEventModel_attach";

    runGraalV4Function(dxfg_v4_IndexedEventModel_attach, toGraal(model, function), toGraal(feed, function));
}

void detach(const JavaObjectHandle<IndexedEventModelTag> &model, const JavaObjectHandle<DXFeed> &feed) {
    constexpr auto function = "dxfg_v4_IndexedEventModel_detach";

    runGraalV4Function(dxfg_v4_IndexedEventModel_detach, toGraal(model, function), toGraal(feed, function));
}

void close(const JavaObjectHandle<IndexedEventModelTag> &model) {
    runGraalV4Function(dxfg_v4_IndexedEventModel_close, toGraal(model, "dxfg_v4_IndexedEventModel_close"));
}

JavaObjectHandle<ExecutorTag> getExecutor(const JavaObjectHandle<IndexedEventModelTag> &model) {
    return JavaObjectHandle<ExecutorTag>{runGraalV4FunctionWithResult(
        dxfg_v4_IndexedEventModel_getExecutor, toGraal(model, "dxfg_v4_IndexedEventModel_getExecutor"))};
}

void setExecutor(const JavaObjectHandle<IndexedEventModelTag> &model, void *executor) {
    runGraalV4Function(dxfg_v4_IndexedEventModel_setExecutor, toGraal(model, "dxfg_v4_IndexedEventModel_setExecutor"),
                       static_cast<dxfg_v4_executor_t *>(executor));
}

void clear(const JavaObjectHandle<IndexedEventModelTag> &model) {
    runGraalV4Function(dxfg_v4_IndexedEventModel_clear, toGraal(model, "dxfg_v4_IndexedEventModel_clear"));
}

std::optional<SymbolWrapper> getSymbol(const JavaObjectHandle<IndexedEventModelTag> &model) {
    auto *symbol = runGraalV4FunctionWithResult(dxfg_v4_IndexedEventModel_getSymbol,
                                                toGraal(model, "dxfg_v4_IndexedEventModel_getSymbol"));

    if (!symbol) {
        return std::nullopt;
    }

    const std::unique_ptr<dxfg_v4_symbol_t, decltype(&releaseSymbol)> guard{symbol, releaseSymbol};

    return SymbolWrapper::fromGraal(symbol);
}

void setSymbol(const JavaObjectHandle<IndexedEventModelTag> &model, const SymbolWrapper &symbol) {
    auto *graalModel = toGraal(model, "dxfg_v4_IndexedEventModel_setSymbol");
    const auto graalSymbol = symbol.toGraalUnique();

    runGraalV4Function(dxfg_v4_IndexedEventModel_setSymbol, graalModel,
                       static_cast<dxfg_v4_symbol_t *>(graalSymbol.get()));
}

std::int32_t getSizeLimit(const JavaObjectHandle<IndexedEventModelTag> &model) {
    return runGraalV4FunctionWithResult(dxfg_v4_IndexedEventModel_getSizeLimit,
                                        toGraal(model, "dxfg_v4_IndexedEventModel_getSizeLimit"));
}

void setSizeLimit(const JavaObjectHandle<IndexedEventModelTag> &model, std::int32_t sizeLimit) {
    runGraalV4Function(dxfg_v4_IndexedEventModel_setSizeLimit, toGraal(model, "dxfg_v4_IndexedEventModel_setSizeLimit"),
                       sizeLimit);
}

JavaObjectHandle<ObservableListModelTag> getEventsList(const JavaObjectHandle<IndexedEventModelTag> &model) {
    return JavaObjectHandle<ObservableListModelTag>{runGraalV4FunctionWithNonNullResult(
        dxfg_v4_IndexedEventModel_getEventsList, toGraal(model, "dxfg_v4_IndexedEventModel_getEventsList"))};
}

} // namespace isolated::model::IsolatedIndexedEventModel

DXFCPP_END_NAMESPACE
