// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../detail/StringParam.hpp"
#include "../event/EventFlag.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct dxfg_v4_tape_writer_t;

/**
 * \defgroup dxfcpp_tape "Tape" Module
 * \ingroup dxfcpp_modules
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

/**
 * Writes QD tapes (text or binary) from native code: without an endpoint, a publisher, a Graal isolate or any Java
 * code. A record is opened with beginRecord(), its fields are set with the `set*` methods, and endRecord() writes it;
 * endBatch() ends a batch of records, as the end of one `DXPublisher::publishEvents()` call does. The bytes of a tape
 * are those that QD writes for the same records and batches.
 *
 * The records and the fields are those of QD, not the C++ events: `Quote` has the fields `BidPrice`, `BidSize`,
 * `AskPrice`, `AskSize` and others. A writer numbers the fields of a record itself (with `time=field`, the default of
 * the text format, `EventTime` and `EventSequence` come first), so a field is found with findField() or findFields() of
 * the same writer and a record with findRecord().
 *
 * The prices and the sizes are decimal fields: setDouble() rounds a number as QD does, setWideDecimal() takes the raw
 * value of the `WideDecimal` class of QD. A field that is not set is 0 (a null string for the strings).
 *
 * Errors are exceptions. A failed call of an open record fails that record at endRecord(), which throws the first of
 * those errors, does not write the record and leaves no record open: so call endRecord() after a failed `set*` call
 * too (writeRecord() does it itself). An error of the file (a disk that is full, for example) is sticky: it comes at a
 * later call, and every call after it and close() throws it.
 *
 * The writer is not thread-safe: one thread at a time uses one writer; different writers are independent. It writes the
 * file on a thread of its own, through two buffers, so a call waits only when both are full.
 *
 * The destructor closes the writer, as close() does, but loses its error: call close() before the object goes away to
 * get it. close() may be called several times.
 *
 * Availability: the library of the dxFeed Graal Native SDK must have the tape writer (isAvailable()); the constructor
 * throws otherwise.
 *
 * This is an experimental API, it may change in future versions.
 *
 * \code{.cpp}
 * TapeWriter writer{"quotes.txt[format=text]"};
 * const auto quote = TapeWriter::findRecord("Quote");
 * const auto fields = writer.findFields(quote, {"BidPrice", "AskPrice"});
 *
 * writer.writeRecord(quote, "AAPL", EventFlagsMask{}, 0, [&] {
 *     writer.setDouble(fields[0], 150.5);
 *     writer.setDouble(fields[1], 150.7);
 * });
 * writer.endBatch();
 * writer.close();
 * \endcode
 */
class DXFCPP_EXPORT TapeWriter final {
  public:
    /// The result of close() that is not an error.
    enum class CloseOutcome {
        /// Everything is written.
        OK,

        /// A record was open: it is not written, the rest of the tape is.
        RECORD_DISCARDED,

        /// The writer holds no tape (it is moved from): there is nothing to close.
        NOT_OPEN
    };

    /**
     * Tells whether the library of the dxFeed Graal Native SDK has the tape writer. It needs no Graal isolate.
     *
     * @return `true` if the library has the writer.
     */
    static bool isAvailable() noexcept;

    /**
     * Returns the version of QD whose default dxFeed scheme the writer writes, as QD writes it into the header of a
     * tape, e.g. `QDS-3.358`.
     *
     * @return The version.
     * @throws RuntimeException if the library has no tape writer.
     */
    static std::string getQdVersion();

    /**
     * Returns the names of the records that the writer writes, in the order of the scheme: `Quote`, `Quote&Q`,
     * `Trade.1min` and so on.
     *
     * The records `Message` and `Configuration` are in the list too, but this class cannot set their field with a
     * serialized Java object, and a text tape does not take them at all (see beginRecord()).
     *
     * @return The names of the records.
     * @throws RuntimeException if the library has no tape writer.
     */
    static std::vector<std::string> getRecordNames();

    /**
     * Returns the names of the fields of a record that a tape carries, in their order, as the header of a text tape
     * lists them (without `EventTime` and `EventSequence` of `time=field`).
     *
     * @param record The number of the record (see findRecord()).
     * @return The names of the fields.
     * @throws InvalidArgumentException if the record is out of range.
     * @throws RuntimeException if the library has no tape writer.
     */
    static std::vector<std::string> getFieldNames(std::int32_t record);

    /**
     * Finds a record by its name.
     *
     * @param name The name of the record, e.g. `Quote` or `Trade.1min`.
     * @return The number of the record.
     * @throws InvalidArgumentException if there is no such record; the message has the name.
     * @throws RuntimeException if the library has no tape writer.
     */
    static std::int32_t findRecord(StringParam name);

    /**
     * Opens a writer of a tape: creates or truncates its file (a tape with `split` creates its files later).
     *
     * The address is the one of a QD tape: an optional `tape:` prefix, the name of the file and its options in square
     * brackets, e.g. `quotes.qds[format=text,time=none]`:
     *  - `format`: `binary` (the default), `text`, `csv` or `blob:<record>:<symbol>`;
     *  - `time`: `message` (heartbeats, the default of the binary format), `none`, `field` (the fields `EventTime` and
     *    `EventSequence` in front of the fields of each record, the default of the text and csv formats), `long` or
     *    `text` (a file of the times next to the tape);
     *  - `opt`: `hs` (the default: the event flags are written) or empty.
     *
     * The other options (`saveAs`, `compression`, `split` and so on) and the details are those of
     * dxfg_v4_qtp_writer_open() of the dxFeed Graal Native SDK; a file name that ends in `.gz` or `.zip` compresses the
     * tape. An unknown option or value is an error, and so is a file that cannot be created: its directory must exist.
     * A tape with `split` creates its files on the thread of the writer, the first one with the first record, so their
     * errors come at a later call or at close(), as the other errors of the file do.
     *
     * The address is always the one of one tape: `localhost:7400` is a file name here, not a network address.
     *
     * @param address The address of the tape.
     * @throws InvalidArgumentException if the address has a NUL character.
     * @throws RuntimeException if the address is malformed or has an unsupported option, the file cannot be created or
     * the library has no tape writer.
     */
    explicit TapeWriter(StringParam address);

    TapeWriter(const TapeWriter &) = delete;
    TapeWriter &operator=(const TapeWriter &) = delete;

    /// Moves the writer: the source is closed (it holds no tape).
    TapeWriter(TapeWriter &&other) noexcept;

    /// Closes this writer (its error is lost) and takes the tape of the other one.
    TapeWriter &operator=(TapeWriter &&other) noexcept;

    /// Closes the writer and releases it. An error of the close is lost: call close() before to get it.
    ~TapeWriter() noexcept;

    /**
     * Finds a field of a record by its name, as the setters of this writer number it.
     *
     * @param record The number of the record (see findRecord()).
     * @param name The name of the field, e.g. `BidPrice`.
     * @return The number of the field for this writer.
     * @throws InvalidArgumentException if the record has no such field; the message has the names of the record and of
     * the field.
     */
    std::int32_t findField(std::int32_t record, StringParam name) const;

    /**
     * Finds several fields of a record by their names.
     *
     * @param record The number of the record (see findRecord()).
     * @param names The names of the fields.
     * @return The numbers of the fields for this writer, in the order of the names.
     * @throws InvalidArgumentException if a name is not a field of the record; the message has the names of the record
     * and of the first field that is not found.
     */
    std::vector<std::int32_t> findFields(std::int32_t record, const std::vector<std::string> &names) const;

    /**
     * Opens a record: its fields start as 0 (a null string for the strings) until they are set.
     *
     * @param record The number of the record (see findRecord()).
     * @param symbol The symbol of the event.
     * @param eventFlags The event flags of QD. As in QD, the flags that the tape does not carry are dropped silently:
     * all of them with an empty `opt`, all but `TX_PENDING`, `REMOVE_EVENT`, `SNAPSHOT_BEGIN`, `SNAPSHOT_END`,
     * `SNAPSHOT_SNIP` and `SNAPSHOT_MODE` with `opt=hs`. A record with `REMOVE_EVENT` keeps only its time in the tape.
     * @param timeMillis The time of the event in milliseconds since the epoch, 0 for none. With `time=message` the
     * heartbeats of the tape carry it (the wall clock until a record has a time); with `time=field` it sets the fields
     * `EventTime` and `EventSequence`.
     * @throws InvalidArgumentException if the record is out of range, the symbol is not valid UTF-8, or the tape is a
     * text one and the record is `Message` or `Configuration`.
     * @throws RuntimeException if a record is already open (that record fails at its end), the writer is closed, or an
     * error of the file comes.
     */
    void beginRecord(std::int32_t record, StringParam symbol, const EventFlagsMask &eventFlags = EventFlagsMask{},
                     std::int64_t timeMillis = 0);

    /**
     * Sets a field of the open record from an int: a field of the serial types `COMPACT_INT`, `DECIMAL` (its raw
     * value), `TIME_SECONDS`, `SEQUENCE`, `DATE` and `SHORT_STRING` (its code), or a `UTF_CHAR` field (a code point).
     * The writer does not convert between the serial types.
     *
     * @param field The number of the field for this writer (see findField()).
     * @param value The value.
     * @throws InvalidArgumentException if the field is out of range, has another serial type or the value is out of
     * range (the record then fails at its end).
     * @throws RuntimeException if no record is open, the writer is closed, or an error of the file comes.
     */
    void setInt(std::int32_t field, std::int32_t value);

    /**
     * Sets a field of the open record from a long: a field of the serial types `LONG`, `TIME_MILLIS` and `WIDE_DECIMAL`
     * (its raw value).
     *
     * @param field The number of the field for this writer (see findField()).
     * @param value The value.
     * @throws InvalidArgumentException, RuntimeException as setInt() does.
     */
    void setLong(std::int32_t field, std::int64_t value);

    /**
     * Sets a `WIDE_DECIMAL` field of the open record (e.g. `BidPrice`) from its raw value, the `long` of the
     * `WideDecimal` class of QD (an integer n is `n << 8 | 128`).
     *
     * @param field The number of the field for this writer (see findField()).
     * @param raw The raw value.
     * @throws InvalidArgumentException, RuntimeException as setInt() does.
     */
    void setWideDecimal(std::int32_t field, std::int64_t raw);

    /**
     * Sets a decimal field of the open record from a double, rounded as QD rounds it: a `WIDE_DECIMAL` field (e.g.
     * `BidPrice`) or a `DECIMAL` field.
     *
     * @param field The number of the field for this writer (see findField()).
     * @param value The value.
     * @throws InvalidArgumentException, RuntimeException as setInt() does.
     */
    void setDouble(std::int32_t field, double value);

    /**
     * Sets a field of the open record from a string: a `UTF_CHAR_ARRAY` field (any string), a `UTF_CHAR` field (one
     * char, or the empty string for 0) or a `SHORT_STRING` field (up to 4 chars from U+0000 to U+00FF).
     *
     * @param field The number of the field for this writer (see findField()).
     * @param value The string; an empty one is the empty string, not the null string (see setNullString()).
     * @throws InvalidArgumentException if the string is not valid UTF-8, or as setInt() does.
     * @throws RuntimeException as setInt() does.
     */
    void setString(std::int32_t field, StringParam value);

    /**
     * Sets a field of the open record to the null string of QD (the value of a field that is not set): a
     * `UTF_CHAR_ARRAY` field. The other string fields get the empty string.
     *
     * @param field The number of the field for this writer (see findField()).
     * @throws InvalidArgumentException, RuntimeException as setInt() does.
     */
    void setNullString(std::int32_t field);

    /**
     * Ends the open record and writes it into the tape, or, when a call inside the record failed, drops it and throws
     * the first of those errors. Either way no record is open after the call.
     *
     * @throws InvalidArgumentException, RuntimeException the error of a call inside the record, no record open, the
     * writer closed, or an error of the file.
     */
    void endRecord();

    /**
     * Writes a record: beginRecord(), `set` and endRecord(). The record is ended also when `set` throws (the exception
     * of `set` is rethrown, not that of the end). A record whose `set` threw an exception that is not the tape's is
     * written with the fields set so far.
     *
     * @tparam Set A callable without arguments that sets the fields.
     * @param record The number of the record.
     * @param symbol The symbol of the event.
     * @param eventFlags The event flags.
     * @param timeMillis The time of the event in milliseconds since the epoch, 0 for none.
     * @param set Sets the fields.
     */
    template <typename Set>
    void writeRecord(std::int32_t record, StringParam symbol, const EventFlagsMask &eventFlags, std::int64_t timeMillis,
                     Set &&set) {
        beginRecord(record, symbol, eventFlags, timeMillis);

        try {
            set();
        } catch (...) {
            try {
                endRecord();
            } catch (...) {
                // The first error of the record is the one of `set`.
            }

            throw;
        }

        endRecord();
    }

    /**
     * Ends a batch of records, as the end of one `DXPublisher::publishEvents()` call in QD: the heartbeats and the
     * messages of the tape follow the batches, so the same records in the same batches make the same tape. A batch also
     * ends by itself once a message of the tape has 8000 bytes; a batch without records writes nothing.
     *
     * @throws RuntimeException if a record is open, the writer is closed, or an error of the file comes.
     */
    void endBatch();

    /**
     * Closes the writer: ends the batch, writes what is not written yet and the end of the tape, waits for the thread
     * of the writer and closes the file. A record that is open is not written. A closed writer is not used any more; a
     * second call does nothing and returns the result of the first one. On a writer that is moved from, it does
     * nothing and returns NOT_OPEN.
     *
     * @return RECORD_DISCARDED when a record was open, NOT_OPEN for a writer that is moved from, else OK.
     * @throws RuntimeException if the file thread failed, now or before.
     */
    CloseOutcome close();

  private:
    dxfg_v4_tape_writer_t *handle() const;
    [[noreturn]] void throwLastError(const char *what) const;
    void check(std::int32_t result, const char *what) const;

    dxfg_v4_tape_writer_t *handle_{};
};

DXFCPP_END_NAMESPACE

/// @}

DXFCXX_DISABLE_MSC_WARNINGS_POP()
