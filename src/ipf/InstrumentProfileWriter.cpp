// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_cpp_api/ipf/InstrumentProfileWriter.hpp"

#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../isolated/ipf/IsolatedInstrumentProfileWriter.hpp"

#include <memory>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

std::vector<void *>
InstrumentProfileWriter::handlesOf(const std::vector<std::shared_ptr<InstrumentProfile>> &profiles) {
    std::vector<void *> handles{};

    handles.reserve(profiles.size());

    for (const auto &profile : profiles) {
        if (!profile || !profile->handle_) {
            throw InvalidArgumentException("The list of the instrument profiles has a null or an invalid element");
        }

        handles.emplace_back(profile->handle_.get());
    }

    return handles;
}

void InstrumentProfileWriter::writeToFile(StringParam file,
                                          const std::vector<std::shared_ptr<InstrumentProfile>> &profiles) {
    isolated::ipf::IsolatedInstrumentProfileWriter::writeToFile(file.view(), handlesOf(profiles));
}

std::vector<std::uint8_t>
InstrumentProfileWriter::writeToBytes(StringParam name,
                                      const std::vector<std::shared_ptr<InstrumentProfile>> &profiles) {
    return isolated::ipf::IsolatedInstrumentProfileWriter::writeToBytes(name.view(), handlesOf(profiles));
}

DXFCPP_END_NAMESPACE
