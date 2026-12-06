// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../detail/StringParam.hpp"
#include "./InstrumentProfile.hpp"

#include <cstdint>
#include <memory>
#include <vector>

/**
 * \addtogroup dxfcpp_ipf
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

/**
 * Writes instrument profiles using Instrument Profile Format (IPF).
 * Please see <b>Instrument Profile Format</b> documentation for complete description.
 *
 * <p>The format of the output follows the name, as in Java: a name that ends with `.zip` (in any case of the letters)
 * gives a zip archive with one entry, a name that ends with `.gz` gives gzip data, any other name gives plain text.
 * For each type of the profiles a header lists the fields that have values (the custom fields included), and the data
 * ends with the `##COMPLETE` tag. InstrumentProfileReader reads the data back and recognizes the compression
 * automatically.
 *
 * <p>The class has no state, so all its methods are static.
 *
 * Usage:
 * \code
 * auto profiles = InstrumentProfileReader::create()->readFromFile("profiles.ipf");
 * InstrumentProfileWriter::writeToFile("copy.ipf.zip", profiles);
 * \endcode
 */
class DXFCPP_EXPORT InstrumentProfileWriter final {
    InstrumentProfileWriter() = delete;

    static std::vector<void *> handlesOf(const std::vector<std::shared_ptr<InstrumentProfile>> &profiles);

    public:
    /**
     * Writes the instrument profiles to the file; an existing file is overwritten. The format of the file (plain,
     * `.zip` or `.gz`) follows its name.
     *
     * @param file The path of the file.
     * @param profiles The instrument profiles; a null element is an error.
     * @throws InvalidArgumentException if an element of the list is null.
     * @throws JavaException("IOException") if an I/O error occurs, e.g. the directory of the file does not exist. A
     * file that was opened may be left incomplete.
     */
    static void writeToFile(StringParam file, const std::vector<std::shared_ptr<InstrumentProfile>> &profiles);

    /**
     * Returns the bytes that InstrumentProfileWriter::writeToFile() writes to a file with the given name; nothing is
     * written to a file. The name only selects the format (plain, `.zip` or `.gz`), and gives the zip entry its name.
     *
     * @param name The name that selects the format, e.g. `"profiles.ipf.gz"`.
     * @param profiles The instrument profiles; a null element is an error.
     * @return The content of the file.
     * @throws InvalidArgumentException if an element of the list is null.
     */
    static std::vector<std::uint8_t> writeToBytes(StringParam name,
                                                  const std::vector<std::shared_ptr<InstrumentProfile>> &profiles);
};

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
