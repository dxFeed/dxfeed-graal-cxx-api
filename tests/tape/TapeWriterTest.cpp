// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The tape writer of the SDK: QD tapes written by native code, read back through a STREAM_FEED endpoint.

#include <doctest.h>
#include <dxfeed_graal_cpp_api/api.hpp>

#include "../support/TapeSupport.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace dxfcpp;

namespace {

std::string freshPath(const std::string &name) {
    auto path = test::temporaryFilePath(name);

    std::remove(path.c_str());

    return path;
}

std::string textAddress(const std::string &path) {
    return "tape:" + path + "[format=text]";
}

// The records of the tape that are Quote events of the given symbol, in the order of the tape.
std::shared_ptr<Quote> findQuote(const std::vector<std::shared_ptr<EventType>> &events, const std::string &symbol) {
    for (const auto &event : events) {
        if (const auto quote = event->sharedAs<Quote>(); quote && quote->getEventSymbol() == symbol) {
            return quote;
        }
    }

    return nullptr;
}

std::string messageOf(const auto &callable) {
    try {
        callable();
    } catch (const std::exception &e) {
        return e.what();
    }

    return {};
}

void writeQuote(TapeWriter &writer, std::int32_t record, const std::vector<std::int32_t> &fields,
                const std::string &symbol, double bid, double ask) {
    writer.writeRecord(record, symbol, EventFlagsMask{}, 0, [&] {
        writer.setDouble(fields[0], bid);
        writer.setDouble(fields[1], 100.0);
        writer.setDouble(fields[2], ask);
        writer.setDouble(fields[3], 200.0);
    });
}

} // namespace

TEST_CASE("The library has the tape writer, and its scheme has Quote") {
    REQUIRE(TapeWriter::isAvailable());
    CHECK(TapeWriter::getQdVersion().starts_with("QDS-"));

    const auto records = TapeWriter::getRecordNames();

    CHECK(std::find(records.begin(), records.end(), "Quote") != records.end());

    const auto quote = TapeWriter::findRecord("Quote");
    const auto fields = TapeWriter::getFieldNames(quote);

    CHECK(std::find(fields.begin(), fields.end(), "BidPrice") != fields.end());
    CHECK(std::find(fields.begin(), fields.end(), "AskPrice") != fields.end());
}

TEST_CASE("Two quotes written to a text tape are read back through a STREAM_FEED endpoint") {
    const auto path = freshPath("tape-writer-quotes.txt");

    {
        TapeWriter writer{textAddress(path)};
        const auto quote = TapeWriter::findRecord("Quote");
        const auto fields = writer.findFields(quote, {"BidPrice", "BidSize", "AskPrice", "AskSize"});

        writeQuote(writer, quote, fields, "TEST1", 10.1, 10.2);
        writeQuote(writer, quote, fields, "TEST2", 17.1, 17.2);
        writer.endBatch();
        CHECK(writer.close() == TapeWriter::CloseOutcome::OK);
    }

    const auto events = test::readTape(path);
    const auto quote1 = findQuote(events, "TEST1");
    const auto quote2 = findQuote(events, "TEST2");

    REQUIRE(quote1);
    REQUIRE(quote2);
    CHECK(quote1->getBidPrice() == doctest::Approx(10.1));
    CHECK(quote1->getAskPrice() == doctest::Approx(10.2));
    CHECK(quote1->getBidSize() == doctest::Approx(100.0));
    CHECK(quote1->getAskSize() == doctest::Approx(200.0));
    CHECK(quote2->getBidPrice() == doctest::Approx(17.1));
    CHECK(quote2->getAskPrice() == doctest::Approx(17.2));
}

TEST_CASE("The string setters, the int setter, the event flags and the time go into the tape") {
    const auto path = freshPath("tape-writer-strings.txt");
    constexpr std::int64_t TIME = 1700000000123;

    {
        TapeWriter writer{textAddress(path)};
        const auto profile = TapeWriter::findRecord("Profile");
        const auto description = writer.findField(profile, "Description");
        const auto statusReason = writer.findField(profile, "StatusReason");
        const auto flags = writer.findField(profile, "Flags");
        const auto timeAndSale = TapeWriter::findRecord("TimeAndSale");

        writer.writeRecord(profile, "STR", EventFlagsMask{}, 0, [&] {
            writer.setString(description, "Some text");
            writer.setNullString(statusReason);
            writer.setInt(flags, 5);
        });
        writer.writeRecord(profile, "EMPTY", EventFlagsMask{}, 0, [&] {
            writer.setString(description, "");
            writer.setString(statusReason, "Reason");
        });
        writer.writeRecord(profile, "NUL", EventFlagsMask{}, 0, [&] {
            writer.setNullString(description);
            writer.setString(statusReason, "");
        });
        writer.writeRecord(timeAndSale, "FLAGS", EventFlagsMask{EventFlag::TX_PENDING, EventFlag::REMOVE_EVENT}, TIME,
                           [] {});
        writer.close();
    }

    std::map<std::string, test::TapeRecord> bySymbol{};

    for (auto &record : test::parseTextTape(path)) {
        auto symbol = record.fields["EventSymbol"];

        bySymbol.emplace(std::move(symbol), std::move(record));
    }

    REQUIRE(bySymbol.size() == 4);

    // The text tape writes a string with a space in double quotes, the empty one as "" and the null one as \NULL.
    CHECK(bySymbol["STR"].fields["Description"] == "\"Some text\"");
    CHECK(bySymbol["STR"].fields["StatusReason"] == "\\NULL");
    CHECK(bySymbol["STR"].fields["Flags"] == "5");
    CHECK(bySymbol["EMPTY"].fields["Description"] == "\"\"");
    CHECK(bySymbol["EMPTY"].fields["StatusReason"] == "Reason");
    CHECK(bySymbol["NUL"].fields["Description"] == "\\NULL");
    CHECK(bySymbol["NUL"].fields["StatusReason"] == "\"\"");
    CHECK(bySymbol["FLAGS"].fields["EventFlags"] == "TX_PENDING,REMOVE_EVENT");
    CHECK(bySymbol["FLAGS"].fields["EventTime"] == std::to_string(TIME));
    CHECK(bySymbol["STR"].fields.count("EventFlags") == 0);

    // The event of the tape has the same strings.
    const auto events = test::readTape(path);
    bool found = false;

    for (const auto &event : events) {
        if (const auto profileEvent = event->sharedAs<Profile>();
            profileEvent && profileEvent->getEventSymbol() == "STR") {
            found = true;
            CHECK(profileEvent->getDescription() == "Some text");
        }
    }

    CHECK(found);
}

TEST_CASE("The raw WideDecimal goes into the tape") {
    const auto path = freshPath("tape-writer-raw.txt");

    {
        TapeWriter writer{textAddress(path)};
        const auto quote = TapeWriter::findRecord("Quote");
        const auto bidPrice = writer.findField(quote, "BidPrice");
        const auto askPrice = writer.findField(quote, "AskPrice");

        // An integer n is n << 8 | 128.
        writer.writeRecord(quote, "RAW", EventFlagsMask{}, 0, [&] {
            writer.setWideDecimal(bidPrice, 20 << 8 | 128);
            writer.setLong(askPrice, 21 << 8 | 128);
        });
        writer.close();
    }

    const auto quote = findQuote(test::readTape(path), "RAW");

    REQUIRE(quote);
    CHECK(quote->getBidPrice() == doctest::Approx(20.0));
    CHECK(quote->getAskPrice() == doctest::Approx(21.0));
}

TEST_CASE("The tape of the writer is the one of the publisher") {
    const auto expectedPath = freshPath("tape-writer-expected.txt");
    const auto actualPath = freshPath("tape-writer-actual.txt");
    auto quote1 = std::make_shared<Quote>("TEST1");
    auto quote2 = std::make_shared<Quote>("TEST2");

    quote1->setBidPrice(10.1);
    quote1->setAskPrice(10.2);
    quote1->setBidSize(100.0);
    quote1->setAskSize(200.0);
    quote2->setBidPrice(17.1);
    quote2->setAskPrice(17.2);
    quote2->setBidSize(100.0);
    quote2->setAskSize(200.0);
    test::writeTextTape(expectedPath, {quote1, quote2});

    {
        TapeWriter writer{textAddress(actualPath)};
        const auto quote = TapeWriter::findRecord("Quote");
        const auto fields = writer.findFields(quote, {"BidPrice", "BidSize", "AskPrice", "AskSize"});

        writeQuote(writer, quote, fields, "TEST1", 10.1, 10.2);
        writeQuote(writer, quote, fields, "TEST2", 17.1, 17.2);
    }

    test::checkDifferences(test::compareTapes(expectedPath, actualPath), {}, false);
}

TEST_CASE("An unknown record or field is an exception with its name, and the writer stays usable") {
    const auto path = freshPath("tape-writer-unknown.txt");

    CHECK(messageOf([] { TapeWriter::findRecord("NoSuchRecord"); }).find("NoSuchRecord") != std::string::npos);
    CHECK_THROWS_AS(TapeWriter::findRecord("NoSuchRecord"), InvalidArgumentException);

    {
        TapeWriter writer{textAddress(path)};
        const auto quote = TapeWriter::findRecord("Quote");

        const auto message = messageOf([&] { writer.findField(quote, "NoSuchField"); });

        CHECK(message.find("NoSuchField") != std::string::npos);
        CHECK(message.find("Quote") != std::string::npos);
        CHECK_THROWS_AS(writer.findField(quote, "NoSuchField"), InvalidArgumentException);
        CHECK(messageOf([&] { writer.findFields(quote, {"BidPrice", "NoSuchField"}); }).find("NoSuchField") !=
              std::string::npos);
        CHECK_THROWS_AS(writer.beginRecord(-1, "SYMBOL"), InvalidArgumentException);

        const auto fields = writer.findFields(quote, {"BidPrice", "BidSize", "AskPrice", "AskSize"});

        writeQuote(writer, quote, fields, "STILL-OK", 1.5, 1.6);
        writer.close();
    }

    const auto quote = findQuote(test::readTape(path), "STILL-OK");

    REQUIRE(quote);
    CHECK(quote->getBidPrice() == doctest::Approx(1.5));
}

TEST_CASE("A failed call fails its record at the end and the next record is written") {
    const auto path = freshPath("tape-writer-failed.txt");

    {
        TapeWriter writer{textAddress(path)};
        const auto quote = TapeWriter::findRecord("Quote");
        const auto bidPrice = writer.findField(quote, "BidPrice");

        writer.beginRecord(quote, "BAD");
        // BidPrice is a decimal, not an int: the record fails at its end with the first error.
        CHECK_THROWS_AS(writer.setInt(bidPrice, 1), InvalidArgumentException);
        CHECK_THROWS_AS(writer.endRecord(), InvalidArgumentException);
        // No record is open now.
        CHECK_THROWS_AS(writer.endRecord(), RuntimeException);
        CHECK_THROWS_AS(writer.setDouble(bidPrice, 1.0), RuntimeException);

        // writeRecord ends the record when the callable throws and rethrows its exception.
        CHECK_THROWS_AS(writer.writeRecord(quote, "BAD2", EventFlagsMask{}, 0, [&] { writer.setInt(bidPrice, 1); }),
                        InvalidArgumentException);
        CHECK_THROWS_AS(writer.writeRecord(quote, "BAD3", EventFlagsMask{}, 0, [] { throw std::logic_error("x"); }),
                        std::logic_error);

        writer.writeRecord(quote, "GOOD", EventFlagsMask{}, 0, [&] { writer.setDouble(bidPrice, 2.5); });
        writer.close();
    }

    const auto events = test::readTape(path);

    CHECK(!findQuote(events, "BAD"));
    CHECK(!findQuote(events, "BAD2"));
    // An exception that is not the tape's ends the record too: it is written with the fields set so far.
    CHECK(findQuote(events, "BAD3"));
    REQUIRE(findQuote(events, "GOOD"));
}

TEST_CASE("A double close and a destruction after the close are quiet, a destruction without close writes the tape") {
    const auto closedPath = freshPath("tape-writer-closed.txt");
    const auto destroyedPath = freshPath("tape-writer-destroyed.txt");

    {
        TapeWriter writer{textAddress(closedPath)};
        const auto quote = TapeWriter::findRecord("Quote");
        const auto fields = writer.findFields(quote, {"BidPrice", "BidSize", "AskPrice", "AskSize"});

        writeQuote(writer, quote, fields, "CLOSED", 3.5, 3.6);
        CHECK(writer.close() == TapeWriter::CloseOutcome::OK);
        CHECK(writer.close() == TapeWriter::CloseOutcome::OK);
        // A closed writer takes no more calls.
        CHECK_THROWS_AS(writer.beginRecord(quote, "LATE"), RuntimeException);
        CHECK_THROWS_AS(writer.endBatch(), RuntimeException);
    }

    {
        TapeWriter writer{textAddress(destroyedPath)};
        const auto quote = TapeWriter::findRecord("Quote");
        const auto fields = writer.findFields(quote, {"BidPrice", "BidSize", "AskPrice", "AskSize"});

        writeQuote(writer, quote, fields, "DESTROYED", 4.5, 4.6);
        // The destructor closes the writer.
    }

    REQUIRE(findQuote(test::readTape(closedPath), "CLOSED"));
    REQUIRE(findQuote(test::readTape(destroyedPath), "DESTROYED"));
}

TEST_CASE("A record that is open at the close is discarded, the rest of the tape is written") {
    const auto path = freshPath("tape-writer-discarded.txt");

    {
        TapeWriter writer{textAddress(path)};
        const auto quote = TapeWriter::findRecord("Quote");
        const auto bidPrice = writer.findField(quote, "BidPrice");

        writer.writeRecord(quote, "WRITTEN", EventFlagsMask{}, 0, [&] { writer.setDouble(bidPrice, 5.5); });
        writer.beginRecord(quote, "OPEN");
        writer.setDouble(bidPrice, 6.5);
        CHECK(writer.close() == TapeWriter::CloseOutcome::RECORD_DISCARDED);
    }

    const auto events = test::readTape(path);

    REQUIRE(findQuote(events, "WRITTEN"));
    CHECK(!findQuote(events, "OPEN"));
}

TEST_CASE("The writer is moved, the source holds no tape") {
    const auto path = freshPath("tape-writer-moved.txt");
    TapeWriter first{textAddress(path)};
    const auto quote = TapeWriter::findRecord("Quote");
    const auto bidPrice = first.findField(quote, "BidPrice");

    TapeWriter second{std::move(first)};

    CHECK_THROWS_AS(first.endBatch(), RuntimeException);
    // Nothing to close: no exception, a distinct outcome.
    CHECK(first.close() == TapeWriter::CloseOutcome::NOT_OPEN);

    second.writeRecord(quote, "MOVED", EventFlagsMask{}, 0, [&] { second.setDouble(bidPrice, 7.5); });

    // The assignment closes the tape of the target and takes the other one.
    const auto otherPath = freshPath("tape-writer-moved-other.txt");
    TapeWriter other{textAddress(otherPath)};

    other = std::move(second);
    CHECK_THROWS_AS(second.endBatch(), RuntimeException);
    other.close();

    REQUIRE(findQuote(test::readTape(path), "MOVED"));
}

TEST_CASE("A tape in a missing directory is an exception that names the address and the directory") {
    const auto badDirectory = freshPath("no-such-directory");
    const auto address = "tape:" + badDirectory + "/tape.txt[format=text]";
    std::string message{};

    CHECK_THROWS_AS(
        [&] {
            try {
                TapeWriter writer{address};
            } catch (const RuntimeException &e) {
                message = e.what();
                throw;
            }
        }(),
        RuntimeException);

    const auto addressPosition = message.find(address);

    REQUIRE(addressPosition != std::string::npos);
    // The reason that the SDK gives comes after the address.
    CHECK(message.find(badDirectory, addressPosition + address.size()) != std::string::npos);
}

TEST_CASE("A text tape does not take the records with a serialized object") {
    const auto path = freshPath("serialized-object.txt");
    TapeWriter writer{"tape:" + path + "[format=text]"};

    for (const auto *name : {"Message", "Configuration"}) {
        const auto record = TapeWriter::findRecord(name);

        CAPTURE(name);
        CHECK_THROWS_AS(writer.beginRecord(record, "AAPL"), InvalidArgumentException);
    }

    CHECK(writer.close() == TapeWriter::CloseOutcome::OK);
}

// The SDK takes `(...)(...)` for several addresses, and `host:port` for a network connection.
TEST_CASE("An address without the prefix is the name of one file") {
    const std::string name = "(tape-writer-first.txt)(tape-writer-second.txt)";

    {
        TapeWriter writer{name};
    }

    CHECK(std::filesystem::remove(name));
    CHECK_FALSE(std::filesystem::remove("tape-writer-first.txt"));
    CHECK_FALSE(std::filesystem::remove("tape-writer-second.txt"));
}

TEST_CASE("A tape with an unsupported option is an exception") {
    CHECK_THROWS_AS(TapeWriter{"tape:" + freshPath("bad-option.txt") + "[format=nonsense]"}, RuntimeException);
}

TEST_CASE("An address with a NUL character is an invalid argument") {
    CHECK_THROWS_AS(TapeWriter{std::string("tape:a\0b.txt", 12)}, InvalidArgumentException);
}
