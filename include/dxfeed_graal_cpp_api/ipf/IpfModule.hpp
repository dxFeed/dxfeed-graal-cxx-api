// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

/**
 * \defgroup dxfcpp_ipf "Instrument Profile File" Module
 * \ingroup dxfcpp_modules
 */

#include "./InstrumentProfile.hpp"
#include "./InstrumentProfileField.hpp"
#include "./InstrumentProfileReader.hpp"
#include "./InstrumentProfileType.hpp"
#include "./InstrumentProfileWriter.hpp"
#include "./live/InstrumentProfileCollector.hpp"
#include "./live/InstrumentProfileConnection.hpp"
#include "./live/IterableInstrumentProfile.hpp"
#include "./option/OptionChainsBuilder.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_POP()