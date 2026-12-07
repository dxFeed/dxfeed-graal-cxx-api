// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <dxfeed_graal_cpp_api/api.hpp>

#include <iostream>
#include <string>
#include <vector>

using namespace dxfcpp;

void printUsage() {
    std::cout << R"(
Usage:
IpfWriteSample [<ipf-file>]

Where:
    ipf-file - Is name of the file to write; the format follows the name: *.zip, *.gz or plain text.
               The default is profiles.ipf.zip.

Examples:
    IpfWriteSample
    IpfWriteSample profiles.ipf.gz
)";
}

int main(int argc, char *argv[]) {
    if (argc > 2 || (argc == 2 && std::string{argv[1]} == "--help")) {
        printUsage();

        return argc > 2 ? 1 : 0;
    }

    const std::string file = argc == 2 ? argv[1] : "profiles.ipf.zip";

    auto stock = InstrumentProfile::create();

    stock->setType("STOCK");
    stock->setSymbol("TEST");
    stock->setDescription("Test stock");
    stock->setCurrency("USD");
    stock->setField("MYFIELD", "a custom field");

    auto currency = InstrumentProfile::create();

    currency->setType("CURRENCY");
    currency->setSymbol("EUR/USD");
    currency->setDescription("Euro / US dollar");

    try {
        InstrumentProfileWriter::writeToFile(file, {stock, currency});

        std::cout << "Written to " << file << "\n";

        const auto profiles = InstrumentProfileReader::create()->readFromFile(file);

        std::cout << "Read back " << profiles.size() << " profiles:\n";

        for (const auto &profile : profiles) {
            std::cout << "  " << profile->getType() << " " << profile->getSymbol();

            for (const auto &name : profile->getNonEmptyCustomFieldNames()) {
                std::cout << " " << name << "=" << profile->getField(name);
            }

            std::cout << "\n";
        }
    } catch (const std::exception &e) {
        std::cerr << "Error: " << e.what() << "\n";

        return 2;
    }

    return 0;
}
