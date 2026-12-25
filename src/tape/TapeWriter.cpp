// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_cpp_api/tape/TapeWriter.hpp"

#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/RuntimeException.hpp"

#include <dxfg_v4_api.h>
#include <fmt/format.h>

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

DXFCPP_BEGIN_NAMESPACE

namespace {

constexpr std::int32_t MESSAGE_SIZE = 1024;

// The writer needs no isolate: the check and the scheme functions are plain C calls.
void requireAvailable() {
    if (!TapeWriter::isAvailable()) {
        throw RuntimeException(fmt::format(
            "The tape writer (the feature '{}') is not supported by the Graal Native SDK library",
            DXFG_V4_FEATURE_TAPE_WRITER));
    }
}

// A NUL-terminated copy of a string that has no NUL inside (the SDK reads it up to the NUL).
std::string cString(std::string_view value, const char *what) {
    if (value.find('\0') != std::string_view::npos) {
        throw InvalidArgumentException(fmt::format("{} must not contain a NUL character", what));
    }

    return std::string{value};
}

// The SDK takes `host:port`, `:port` and several addresses in parentheses too: it opens network connections for them.
// With the prefix `tape:` an address is always the one of a single file.
std::string tapeAddress(const std::string &address) {
    constexpr std::string_view PREFIX = "tape:";

    return address.starts_with(PREFIX) ? address : fmt::format("{}{}", PREFIX, address);
}

// The class keeps the handle under the type of the first version of the SDK writer: the type is a part of the exported
// symbols of the class.
dxfg_v4_qtp_writer_t *toSdk(dxfg_v4_tape_writer_t *handle) {
    return reinterpret_cast<dxfg_v4_qtp_writer_t *>(handle);
}

std::int32_t checkedSize(std::string_view value, const char *what) {
    if (value.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        throw InvalidArgumentException(fmt::format("{} is too long: {} bytes", what, value.size()));
    }

    return static_cast<std::int32_t>(value.size());
}

std::string recordNameOf(std::int32_t record) {
    const char *name = nullptr;

    if (dxfg_v4_qtp_get_record_name(record, &name) != DXFG_EXECUTE_SUCCESSFULLY || name == nullptr) {
        return fmt::format("#{}", record);
    }

    return name;
}

[[noreturn]] void throwWithCode(std::int32_t code, std::string text) {
    if (code == DXFG_V4_QTP_ERROR_INVALID_ARGUMENT) {
        throw InvalidArgumentException(std::move(text));
    }

    throw RuntimeException(std::move(text));
}

} // namespace

bool TapeWriter::isAvailable() noexcept {
    std::int32_t available{};

    return dxfg_v4_qtp_is_available(&available) == DXFG_EXECUTE_SUCCESSFULLY && available != 0;
}

std::string TapeWriter::getQdVersion() {
    requireAvailable();

    const char *version = nullptr;

    if (dxfg_v4_qtp_get_qd_version(&version) != DXFG_EXECUTE_SUCCESSFULLY || version == nullptr) {
        throw RuntimeException("Cannot get the QD version of the tape writer");
    }

    return version;
}

std::vector<std::string> TapeWriter::getRecordNames() {
    requireAvailable();

    std::int32_t count{};

    if (dxfg_v4_qtp_get_record_count(&count) != DXFG_EXECUTE_SUCCESSFULLY) {
        throw RuntimeException("Cannot get the number of the records of the tape writer");
    }

    std::vector<std::string> names{};

    names.reserve(static_cast<std::size_t>(count));

    for (std::int32_t record = 0; record < count; record++) {
        const char *name = nullptr;

        if (dxfg_v4_qtp_get_record_name(record, &name) != DXFG_EXECUTE_SUCCESSFULLY || name == nullptr) {
            throw RuntimeException(fmt::format("Cannot get the name of the tape record #{}", record));
        }

        names.emplace_back(name);
    }

    return names;
}

std::vector<std::string> TapeWriter::getFieldNames(std::int32_t record) {
    requireAvailable();

    std::int32_t count{};

    if (dxfg_v4_qtp_get_field_count(record, &count) != DXFG_EXECUTE_SUCCESSFULLY) {
        throw InvalidArgumentException(fmt::format("The tape record #{} is out of range", record));
    }

    std::vector<std::string> names{};

    names.reserve(static_cast<std::size_t>(count));

    for (std::int32_t field = 0; field < count; field++) {
        const char *name = nullptr;

        if (dxfg_v4_qtp_get_field_name(record, field, &name) != DXFG_EXECUTE_SUCCESSFULLY || name == nullptr) {
            throw RuntimeException(fmt::format("Cannot get the name of the field #{} of the tape record '{}'", field,
                                               recordNameOf(record)));
        }

        names.emplace_back(name);
    }

    return names;
}

std::int32_t TapeWriter::findRecord(StringParam name) {
    requireAvailable();

    const auto cName = cString(name.view(), "The name of the tape record");
    std::int32_t record{};

    if (dxfg_v4_qtp_find_record(cName.c_str(), &record) != DXFG_EXECUTE_SUCCESSFULLY) {
        throw InvalidArgumentException(fmt::format("The tape writer has no record '{}'", cName));
    }

    return record;
}

TapeWriter::TapeWriter(StringParam address) {
    requireAvailable();

    const auto cAddress = cString(address.view(), "The address of the tape");

    char message[MESSAGE_SIZE]{};

    dxfg_v4_qtp_writer_t *writer = nullptr;

    if (dxfg_v4_qtp_writer_open(tapeAddress(cAddress).c_str(), message, MESSAGE_SIZE, &writer) !=
        DXFG_EXECUTE_SUCCESSFULLY) {
        throw RuntimeException(fmt::format("Cannot open the tape '{}': {}", cAddress, message));
    }

    handle_ = reinterpret_cast<dxfg_v4_tape_writer_t *>(writer);
}

TapeWriter::TapeWriter(TapeWriter &&other) noexcept : handle_{std::exchange(other.handle_, nullptr)} {
}

TapeWriter &TapeWriter::operator=(TapeWriter &&other) noexcept {
    if (this != &other) {
        if (handle_ != nullptr) {
            dxfg_v4_qtp_writer_release(toSdk(handle_));
        }

        handle_ = std::exchange(other.handle_, nullptr);
    }

    return *this;
}

TapeWriter::~TapeWriter() noexcept {
    // Closes the writer first when it is open; an error of that close is lost.
    if (handle_ != nullptr) {
        dxfg_v4_qtp_writer_release(toSdk(handle_));
    }
}

dxfg_v4_tape_writer_t *TapeWriter::handle() const {
    if (handle_ == nullptr) {
        throw RuntimeException("The tape writer holds no tape: it is moved from");
    }

    return handle_;
}

void TapeWriter::throwLastError(const char *what) const {
    char message[MESSAGE_SIZE]{};
    std::int32_t code{};

    if (dxfg_v4_qtp_writer_get_error(toSdk(handle_), message, MESSAGE_SIZE, &code) != DXFG_EXECUTE_SUCCESSFULLY) {
        throw RuntimeException(fmt::format("{} failed", what));
    }

    throwWithCode(code, fmt::format("{} failed: {}", what, message));
}

void TapeWriter::check(std::int32_t result, const char *what) const {
    if (result != DXFG_EXECUTE_SUCCESSFULLY) {
        throwLastError(what);
    }
}

std::int32_t TapeWriter::findField(std::int32_t record, StringParam name) const {
    const auto cName = cString(name.view(), "The name of the tape field");
    std::int32_t field{};

    if (dxfg_v4_qtp_writer_find_field(toSdk(handle()), record, cName.c_str(), &field) != DXFG_EXECUTE_SUCCESSFULLY) {
        throw InvalidArgumentException(
            fmt::format("The tape record '{}' has no field '{}'", recordNameOf(record), cName));
    }

    return field;
}

std::vector<std::int32_t> TapeWriter::findFields(std::int32_t record, const std::vector<std::string> &names) const {
    std::vector<std::int32_t> fields{};

    fields.reserve(names.size());

    for (const auto &name : names) {
        fields.push_back(findField(record, name));
    }

    return fields;
}

void TapeWriter::beginRecord(std::int32_t record, StringParam symbol, const EventFlagsMask &eventFlags,
                             std::int64_t timeMillis) {
    const auto view = symbol.view();

    check(dxfg_v4_qtp_writer_begin_record(toSdk(handle()), record, view.data(), checkedSize(view, "The symbol"),
                                          static_cast<std::int32_t>(eventFlags.getMask()), timeMillis),
          "Begin of a tape record");
}

void TapeWriter::setInt(std::int32_t field, std::int32_t value) {
    check(dxfg_v4_qtp_writer_set_int(toSdk(handle()), field, value), "Set of an int field of the tape record");
}

void TapeWriter::setLong(std::int32_t field, std::int64_t value) {
    check(dxfg_v4_qtp_writer_set_long(toSdk(handle()), field, value), "Set of a long field of the tape record");
}

void TapeWriter::setWideDecimal(std::int32_t field, std::int64_t raw) {
    check(dxfg_v4_qtp_writer_set_wide_decimal(toSdk(handle()), field, raw),
          "Set of a wide decimal field of the tape record");
}

void TapeWriter::setDouble(std::int32_t field, double value) {
    check(dxfg_v4_qtp_writer_set_double(toSdk(handle()), field, value), "Set of a double field of the tape record");
}

void TapeWriter::setString(std::int32_t field, StringParam value) {
    const auto view = value.view();
    // A non-NULL pointer even for an empty string: NULL is the null string.
    const char *data = view.empty() ? "" : view.data();

    check(dxfg_v4_qtp_writer_set_string(toSdk(handle()), field, data, checkedSize(view, "The string")),
          "Set of a string field of the tape record");
}

void TapeWriter::setNullString(std::int32_t field) {
    check(dxfg_v4_qtp_writer_set_string(toSdk(handle()), field, nullptr, 0),
          "Set of a null string field of the tape record");
}

void TapeWriter::endRecord() {
    check(dxfg_v4_qtp_writer_end_record(toSdk(handle())), "End of the tape record");
}

void TapeWriter::endBatch() {
    check(dxfg_v4_qtp_writer_end_batch(toSdk(handle())), "End of the tape batch");
}

TapeWriter::CloseOutcome TapeWriter::close() {
    if (handle_ == nullptr) {
        return CloseOutcome::NOT_OPEN;
    }

    const auto result = dxfg_v4_qtp_writer_close(toSdk(handle_));

    if (result == DXFG_V4_QTP_RECORD_DISCARDED) {
        return CloseOutcome::RECORD_DISCARDED;
    }

    check(result, "Close of the tape writer");

    return CloseOutcome::OK;
}

DXFCPP_END_NAMESPACE
