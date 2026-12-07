// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "IsolatedObservableListModel.hpp"

#include "../../../include/dxfeed_graal_cpp_api/event/EventMapper.hpp"
#include "../../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../../internal/CallbackBarrier.hpp"
#include "../IsolatedCommon.hpp"

#include <dxfg_v4_api.h>

#include <string>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::model::IsolatedObservableListModel {

namespace {

dxfg_v4_observable_list_model_t *toGraal(const JavaObjectHandle<ObservableListModelTag> &list, const char *function) {
    if (!list) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `list` handle is invalid");
    }

    return static_cast<dxfg_v4_observable_list_model_t *>(list.get());
}

dxfg_v4_observable_list_model_listener_t *toGraal(const JavaObjectHandle<ObservableListModelListenerTag> &listener,
                                                  const char *function) {
    if (!listener) {
        throw InvalidArgumentException(std::string("Unable to execute function `") + function +
                                       "`. The `listener` handle is invalid");
    }

    return static_cast<dxfg_v4_observable_list_model_listener_t *>(listener.get());
}

} // namespace

std::vector<std::shared_ptr<EventType>> toArray(const JavaObjectHandle<ObservableListModelTag> &list) {
    auto *events = runGraalV4FunctionWithResult(dxfg_v4_ObservableListModel_toArray,
                                                toGraal(list, "dxfg_v4_ObservableListModel_toArray"));

    if (events == nullptr) {
        return {};
    }

    // A failure to free the list must not replace the events or an exception of the conversion.
    const auto releaseList = [](dxfg_v4_event_type_list *toRelease) noexcept {
        runRelease("ObservableListModel", [toRelease] {
            runGraalV4Function(dxfg_v4_event_type_list_release, toRelease);
        });
    };
    const std::unique_ptr<dxfg_v4_event_type_list, decltype(releaseList)> guard{events, releaseList};

    return EventMapper::fromGraalListSkippingErrors(events);
}

JavaObjectHandle<ObservableListModelListenerTag> createListener(void *function, void *userData) {
    if (!function) {
        throw InvalidArgumentException("Unable to execute function `dxfg_v4_ObservableListModelListener_new`. The "
                                       "`function` is nullptr");
    }

    // The listener functions are experimental, as the models are.
    Isolate::checkAdvancedRevision();

    return JavaObjectHandle<ObservableListModelListenerTag>{runGraalV4FunctionWithNonNullResult(
        dxfg_v4_ObservableListModelListener_new,
        dxfcpp::bit_cast<dxfg_v4_observable_list_model_listener_function>(function), userData)};
}

void addListener(const JavaObjectHandle<ObservableListModelTag> &list,
                 const JavaObjectHandle<ObservableListModelListenerTag> &listener) {
    constexpr auto function = "dxfg_v4_ObservableListModel_addListener";

    runGraalV4Function(dxfg_v4_ObservableListModel_addListener, toGraal(list, function), toGraal(listener, function));
}

void removeListener(const JavaObjectHandle<ObservableListModelTag> &list,
                    const JavaObjectHandle<ObservableListModelListenerTag> &listener) {
    constexpr auto function = "dxfg_v4_ObservableListModel_removeListener";

    runGraalV4Function(dxfg_v4_ObservableListModel_removeListener, toGraal(list, function),
                       toGraal(listener, function));
}

} // namespace isolated::model::IsolatedObservableListModel

DXFCPP_END_NAMESPACE
