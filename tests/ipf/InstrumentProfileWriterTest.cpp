// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <doctest.h>
#include <dxfeed_graal_cpp_api/api.hpp>

#include "../support/TapeSupport.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace dxfcpp;

namespace {

using Profiles = std::vector<std::shared_ptr<InstrumentProfile>>;

Profiles makeProfiles() {
    auto stock = InstrumentProfile::create();

    stock->setType("STOCK");
    stock->setSymbol("TEST");
    stock->setDescription("Test stock, with a comma");
    stock->setCurrency("USD");
    stock->setExchanges("NYSE");
    stock->setField("MYFIELD", "custom value");
    stock->setField("ANOTHER", "x");

    auto currency = InstrumentProfile::create();

    currency->setType("CURRENCY");
    currency->setSymbol("EUR/USD");
    currency->setDescription("Euro / US dollar");
    currency->setField("MYFIELD", "other value");

    return {stock, currency};
}

void checkSame(const Profiles &expected, const Profiles &actual) {
    REQUIRE(actual.size() == expected.size());

    for (std::size_t i = 0; i < expected.size(); i++) {
        CAPTURE(i);
        CHECK(actual[i]->getType() == expected[i]->getType());
        CHECK(actual[i]->getSymbol() == expected[i]->getSymbol());
        CHECK(actual[i]->getDescription() == expected[i]->getDescription());
        CHECK(actual[i]->getCurrency() == expected[i]->getCurrency());
        CHECK(actual[i]->getExchanges() == expected[i]->getExchanges());

        auto expectedNames = expected[i]->getNonEmptyCustomFieldNames();
        auto actualNames = actual[i]->getNonEmptyCustomFieldNames();

        std::sort(expectedNames.begin(), expectedNames.end());
        std::sort(actualNames.begin(), actualNames.end());

        CHECK(actualNames == expectedNames);

        for (const auto &name : expectedNames) {
            CAPTURE(name);
            CHECK(actual[i]->getField(name) == expected[i]->getField(name));
        }

        CHECK(actual[i]->toString() == expected[i]->toString());
    }
}

// Removes the file when the test case ends.
struct TempFile {
    std::string path;

    explicit TempFile(const std::string &name) : path{test::temporaryFilePath(name)} {
    }

    ~TempFile() {
        std::error_code ec{};

        std::filesystem::remove(path, ec);
    }
};

void writeBytes(const std::string &path, const std::vector<std::uint8_t> &bytes) {
    std::ofstream out{path, std::ios::binary};

    out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

} // namespace

TEST_CASE("InstrumentProfileWriter writes a file that InstrumentProfileReader reads back") {
    const auto profiles = makeProfiles();

    for (const auto *name : {"writer.ipf", "writer.ipf.zip", "writer.ipf.gz"}) {
        SUBCASE(name) {
            TempFile file{name};

            InstrumentProfileWriter::writeToFile(file.path, profiles);

            CHECK(std::filesystem::exists(file.path));

            const auto reader = InstrumentProfileReader::create();

            checkSame(profiles, reader->readFromFile(file.path));
            CHECK(reader->wasComplete());
        }
    }
}

TEST_CASE("InstrumentProfileWriter gives in bytes the content of the file with the same name") {
    const auto profiles = makeProfiles();

    for (const auto *name : {"bytes.ipf", "bytes.ipf.zip", "bytes.ipf.gz"}) {
        SUBCASE(name) {
            const auto bytes = InstrumentProfileWriter::writeToBytes(name, profiles);

            CHECK_FALSE(bytes.empty());

            TempFile file{name};

            writeBytes(file.path, bytes);

            const auto reader = InstrumentProfileReader::create();

            checkSame(profiles, reader->readFromFile(file.path));
            CHECK(reader->wasComplete());
        }
    }
}

TEST_CASE("InstrumentProfileWriter bytes are compressed as the name tells") {
    const auto profiles = makeProfiles();
    const auto plain = InstrumentProfileWriter::writeToBytes("p.ipf", profiles);
    const auto zip = InstrumentProfileWriter::writeToBytes("p.ipf.zip", profiles);
    const auto gz = InstrumentProfileWriter::writeToBytes("p.ipf.gz", profiles);

    REQUIRE(plain.size() > 2);
    REQUIRE(zip.size() > 2);
    REQUIRE(gz.size() > 2);

    CHECK(plain[0] == '#');
    CHECK((zip[0] == 'P' && zip[1] == 'K'));
    CHECK((gz[0] == 0x1F && gz[1] == 0x8B));
}

TEST_CASE("InstrumentProfileWriter writes an empty list as a file without profiles") {
    TempFile file{"empty.ipf"};

    InstrumentProfileWriter::writeToFile(file.path, {});

    CHECK(std::filesystem::exists(file.path));

    const auto reader = InstrumentProfileReader::create();

    CHECK(reader->readFromFile(file.path).empty());
    CHECK(reader->wasComplete());

    TempFile otherFile{"empty-bytes.ipf.gz"};

    writeBytes(otherFile.path, InstrumentProfileWriter::writeToBytes(otherFile.path, {}));

    CHECK(InstrumentProfileReader::create()->readFromFile(otherFile.path).empty());
}

TEST_CASE("InstrumentProfileWriter reports a missing directory and does not create the file") {
    const auto path = test::temporaryFilePath("no-such-directory") + "/profiles.ipf";

    CHECK_THROWS_AS(InstrumentProfileWriter::writeToFile(path, makeProfiles()), JavaException);
    CHECK_FALSE(std::filesystem::exists(path));
}

TEST_CASE("InstrumentProfileWriter rejects a null element") {
    auto profiles = makeProfiles();

    profiles.emplace_back(nullptr);

    TempFile file{"null-element.ipf"};

    CHECK_THROWS_AS(InstrumentProfileWriter::writeToFile(file.path, profiles), InvalidArgumentException);
    CHECK_THROWS_AS(InstrumentProfileWriter::writeToBytes("x.ipf", profiles), InvalidArgumentException);
    CHECK_FALSE(std::filesystem::exists(file.path));
}
