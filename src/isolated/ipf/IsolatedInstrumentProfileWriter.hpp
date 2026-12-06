// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include <cstdint>
#include <string_view>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::ipf::IsolatedInstrumentProfileWriter {

/// dxfg_v4_InstrumentProfileWriter_writeHandlesToFile
/// @param handles The handles of the instrument profiles (dxfg_v4_instrument_profile_t *); must not be nullptr.
void writeToFile(std::string_view file, const std::vector<void *> &handles);

/// dxfg_v4_InstrumentProfileWriter_writeHandlesToBytes
/// @param handles The handles of the instrument profiles (dxfg_v4_instrument_profile_t *); must not be nullptr.
std::vector<std::uint8_t> writeToBytes(std::string_view name, const std::vector<void *> &handles);

} // namespace isolated::ipf::IsolatedInstrumentProfileWriter

DXFCPP_END_NAMESPACE

DXFCXX_DISABLE_MSC_WARNINGS_POP()
