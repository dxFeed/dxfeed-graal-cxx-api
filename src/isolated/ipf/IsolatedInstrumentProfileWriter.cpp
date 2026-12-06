// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "IsolatedInstrumentProfileWriter.hpp"

#include "../../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../IsolatedCommon.hpp"

#include <dxfg_v4_api.h>

#include <algorithm>
#include <memory>

DXFCPP_BEGIN_NAMESPACE

namespace isolated::ipf::IsolatedInstrumentProfileWriter {

namespace {

// The list of handles that the SDK reads: it only borrows the elements and the array of the vector.
dxfg_v4_instrument_profile_list toGraalList(const std::vector<void *> &handles) {
    return {static_cast<std::int32_t>(handles.size()),
            handles.empty() ? nullptr
                            : reinterpret_cast<dxfg_instrument_profile_t **>(const_cast<void **>(handles.data()))};
}

void releaseBytes(dxfg_v4_byte_list *list) noexcept {
    if (!list) {
        return;
    }

    try {
        runGraalV4Function(dxfg_v4_byte_list_release, list);
    } catch (...) {
        // A failed release must not hide the result or the first error.
    }
}

} // namespace

void writeToFile(std::string_view file, const std::vector<void *> &handles) {
    auto list = toGraalList(handles);

    runGraalV4Function(dxfg_v4_InstrumentProfileWriter_writeHandlesToFile,
                       SdkString{file, "InstrumentProfileWriter::writeToFile(file)"}.c_str(), &list);
}

std::vector<std::uint8_t> writeToBytes(std::string_view name, const std::vector<void *> &handles) {
    auto list = toGraalList(handles);
    const std::unique_ptr<dxfg_v4_byte_list, decltype(&releaseBytes)> bytes{
        runGraalV4FunctionWithNonNullResult(dxfg_v4_InstrumentProfileWriter_writeHandlesToBytes,
                                            SdkString{name, "InstrumentProfileWriter::writeToBytes(name)"}.c_str(),
                                            &list),
        releaseBytes};

    if (bytes->size <= 0 || bytes->elements == nullptr) {
        return {};
    }

    const auto *data = reinterpret_cast<const std::uint8_t *>(bytes->elements);

    return {data, data + bytes->size};
}

} // namespace isolated::ipf::IsolatedInstrumentProfileWriter

DXFCPP_END_NAMESPACE
