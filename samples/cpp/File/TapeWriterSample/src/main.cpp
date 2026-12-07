// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <dxfeed_graal_cpp_api/api.hpp>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

using namespace dxfcpp;

/**
 * Writes quotes to a tape file with the tape writer of the SDK: QD records written by native code, without an
 * endpoint, a publisher or a Graal isolate. This is an experimental API.
 *
 * Usage: `TapeWriterSample [<address>]`. The default address is `TapeWriter.out.txt[format=text]`;
 * `[format=binary]` writes a binary tape.
 */
int main(int argc, char *argv[]) {
    try {
        const std::string address = argc > 1 ? argv[1] : "TapeWriter.out.txt[format=text]";

        if (!TapeWriter::isAvailable()) {
            std::cerr << "The SDK library has no tape writer.\n";

            return 1;
        }

        std::cout << "Writing the " << TapeWriter::getQdVersion() << " scheme to " << address << '\n';

        // The records and the fields are those of QD: Quote, its BidPrice, AskPrice and so on.
        const auto quote = TapeWriter::findRecord("Quote");

        // Open the tape: its file is created now.
        TapeWriter writer{address};

        // The numbers of the fields depend on the writer: with time=field, the default of text tapes, the fields
        // EventTime and EventSequence come first.
        const auto fields = writer.findFields(quote, {"BidPrice", "BidSize", "AskPrice", "AskSize"});
        const std::int64_t nowMillis = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::system_clock::now().time_since_epoch())
                              .count();

        // A record at a time: writeRecord begins it, sets its fields and ends it, even when a setter throws.
        // A field that is not set is 0.
        const struct {
            const char *symbol;
            double bid;
            double ask;
        } quotes[] = {{"TEST1", 10.1, 10.2}, {"TEST2", 17.1, 17.2}};

        for (const auto &[symbol, bid, ask] : quotes) {
            writer.writeRecord(quote, symbol, EventFlagsMask{}, nowMillis, [&] {
                writer.setDouble(fields[0], bid);
                writer.setDouble(fields[1], 100.0);
                writer.setDouble(fields[2], ask);
                writer.setDouble(fields[3], 200.0);
            });
        }

        // The end of a batch, as the end of one publishEvents() call in QD.
        writer.endBatch();

        // Or the raw WideDecimal of QD for the prices (an integer n is n << 8 | 128).
        writer.writeRecord(quote, "TEST3", EventFlagsMask{}, nowMillis, [&] {
            writer.setWideDecimal(fields[0], 20 << 8 | 128);
            writer.setWideDecimal(fields[2], 21 << 8 | 128);
        });
        writer.endBatch();

        // Close the writer and report the last error of the file, if any.
        writer.close();
        std::cout << "Done.\n";
    } catch (const RuntimeException &e) {
        std::cerr << e << '\n';

        return 1;
    }

    return 0;
}
