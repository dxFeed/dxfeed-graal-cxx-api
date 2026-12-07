// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "./detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251 4996)

/**
 * \defgroup dxfcpp_modules dxFeed Graal C++ API Modules
 */

#include "./api/ApiModule.hpp"
#include "./auth/AuthToken.hpp"
#include "./auth/LoginHandler.hpp"
#include "./auth/LoginRequest.hpp"
#include "./candlewebservice/HistoryEndpoint.hpp"
#include "./detail/CallbackBarrier.hpp"
#include "./detail/CEntryPointErrors.hpp"
#include "./detail/Concepts.hpp"
#include "./detail/Enum.hpp"
#include "./detail/EventClassList.hpp"
#include "./detail/JavaObjectHandle.hpp"
#include "./detail/Math.hpp"
#include "./detail/StringParam.hpp"
#include "./entity/EntityModule.hpp"
#include "./event/EventModule.hpp"
#include "./exceptions/ExceptionsModule.hpp"
#include "./executors/InPlaceExecutor.hpp"
#include "./glossary/GlossaryModule.hpp"
#include "./ipf/IpfModule.hpp"
#include "./logging/Logging.hpp"
#include "./model/IndexedEventTxModel.hpp"
#include "./model/EventModelListener.hpp"
#include "./model/IndexedEventModel.hpp"
#include "./model/IndexedTxModel.hpp"
#include "./model/MarketDepthModel.hpp"
#include "./model/MarketDepthModelListener.hpp"
#include "./model/OrderBookModel.hpp"
#include "./model/OrderBookModelFilter.hpp"
#include "./model/TimeSeriesEventModel.hpp"
#include "./model/TimeSeriesTxModel.hpp"
#include "./model/TxModelListener.hpp"
#include "./ondemand/OnDemandService.hpp"
#include "./orcs/OrcsModule.hpp"
#include "./promise/Promise.hpp"
#include "./promise/Promises.hpp"
#include "./schedule/ScheduleModule.hpp"
#include "./symbols/StringSymbol.hpp"
#include "./symbols/SymbolWrapper.hpp"
#include "./system/RuntimeStatistics.hpp"
#include "./system/System.hpp"
#include "./tape/TapeWriter.hpp"
#include "./util/CmdArgsUtils.hpp"
#include "./util/Handler.hpp"
#include "./util/StringUtils.hpp"
#include "./util/Time.hpp"
#include "./util/TimeFormat.hpp"
#include "./util/TimePeriod.hpp"
#include "./util/TimePeriodInfo.hpp"
#include "./util/Timer.hpp"
#include "./util/Tristate.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_POP()