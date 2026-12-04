// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The run of NetTest: the endpoints, the publishing on `p`, the receiving and the e2e lag on `c`, and the reports.

#pragma once

#include "Args.hpp"
#include "StopControl.hpp"
#include "Summary.hpp"
#include "SymbolPool.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace dxfcpp::tools::nettest {

/// How long the start waits for a server socket to bind before it fails (a port in use).
inline constexpr std::chrono::milliseconds SERVER_START_TIMEOUT{3000};

/// The starvation watchdog of the consumer: with open connections, no records for this long after the last record...
inline constexpr std::chrono::milliseconds NO_DATA_AFTER_RECORD{30'000};
/// ...or for this long after the connection when no record came at all, stops the run with RunStatus::STARVED.
inline constexpr std::chrono::milliseconds NO_DATA_AFTER_CONNECT{60'000};

/// The consumer stops with RunStatus::NANO_MISSING when the first this many events all have the nanosecond part 0.
inline constexpr std::int64_t NANO_CHECK_EVENTS = 1'000;

/// How a run ended. The names avoid the macros ERROR (wingdi.h) and NO_DATA (winsock.h).
enum class RunStatus {
    /// The duration passed or the stop was requested.
    OK,
    /// An endpoint failed to start or a publishing call failed.
    FAILED,
    /// The starvation watchdog of the consumer.
    STARVED,
    /// The first NANO_CHECK_EVENTS events of the consumer had no nanosecond part.
    NANO_MISSING,
};

/// The name of the status: `ok`, `error`, `no_data`, `nano_missing`.
std::string runStatusName(RunStatus status);

/// The e2e lags of received records: their count, their sum in nanoseconds with the signs, how many are negative and
/// the largest one, which is valid when the count is not 0.
struct LagTotals {
    std::int64_t count = 0;
    std::int64_t sum = 0;
    std::int64_t negative = 0;
    std::int64_t max = 0;

    /// Adds one lag; a negative lag (a clock step or a skew between the hosts) enters the sum with its sign.
    void add(std::int64_t lag) {
        max = count == 0 ? lag : std::max(max, lag);
        ++count;
        sum += lag;
        negative += lag < 0 ? 1 : 0;
    }

    void add(const LagTotals &other) {
        if (other.count == 0) {
            return;
        }

        max = count == 0 ? other.max : std::max(max, other.max);
        count += other.count;
        sum += other.sum;
        negative += other.negative;
    }
};

/// The outcome of a run.
struct RunResult {
    /// 0, or 1 on a failure, the starvation watchdog or the check of the nanosecond part.
    int exitCode = 0;
    RunStatus status = RunStatus::OK;
    /// The message of the failure, empty on success; the statuses of the consumer's checks lead it (`no_data: ...`).
    std::string error{};
    /// The records published (on `p`) or received (on `c`) by all instances, and the batches published.
    std::int64_t records = 0;
    std::int64_t batches = 0;
    /// The records of each instance, in the order of the instances.
    std::vector<std::int64_t> instanceRecords{};
    /// The names of the endpoints that were created, in the order of the instances.
    std::vector<std::string> endpointNames{};
    /// On `c`: the e2e lags of all received records, and the distinct symbols received by all instances.
    LagTotals lags{};
    std::int64_t symbolsSeen = 0;
    /// What the summary file of the run writes.
    RunReport report{};
};

/// The seams of the tests; the defaults are the behavior of the tool.
struct RunHooks {
    /// The timeouts of the starvation watchdog of the consumer.
    std::chrono::milliseconds noDataAfterRecord = NO_DATA_AFTER_RECORD;
    std::chrono::milliseconds noDataAfterConnect = NO_DATA_AFTER_CONNECT;
    /// With -r: how far ahead of the schedule each generator is held (see runGenerator()), so that every batch waits at
    /// least this long before its clock read; 0 is the schedule of -r alone.
    std::chrono::nanoseconds holdAhead{0};
};

struct LiveCounters;

/// Runs the producer until the stop is requested, the duration of the settings passes or a failure: creates the
/// endpoints (a publisher with its generator thread each), publishes the batches on the schedule of -r, waits until the
/// endpoints have processed what was published (a failed wait fails the run), closes the endpoints and joins the
/// threads on every path. The system properties of the settings must already be set. The
/// statistics lines go to `out`. The run counts in `live` (the counters of /metrics) when it has a set per instance,
/// else in its own.
RunResult runProducer(const Settings &settings, const Symbols &symbols, StopControl &stop, std::ostream &out,
                      const RunHooks &hooks = {}, std::shared_ptr<LiveCounters> live = nullptr);

/// Runs the consumer until the stop is requested, the duration of the settings passes, the starvation watchdog fires or
/// the check of the nanosecond part fails: creates the feed endpoints (the listener first, then the symbols of the slice
/// of the instance, then the connection), measures the e2e lag of every record, closes the endpoints and joins the
/// threads on every path. The system properties of the settings must already be set. The statistics lines go to `out`.
/// The watchdog sees the open connections that the reporter read last, so it sees a connection up to one period of -s
/// late. The run counts in `live` (the counters of /metrics) when it has a set per instance, else in its own.
RunResult runConsumer(const Settings &settings, const Symbols &symbols, StopControl &stop, std::ostream &out,
                      const RunHooks &hooks = {}, std::shared_ptr<LiveCounters> live = nullptr);

/// The symbols of consumer instance `instance` (from 1) of `instances`: those with the index j (from 0) where
/// j % instances == instance - 1, in the order of the set.
std::vector<std::string> consumerSlice(const std::vector<std::string> &symbols, std::int32_t instance,
                                       std::int32_t instances);

/// The e2e lag of an event in nanoseconds: `nowNanos - (time_ms * 1000000 + nanoPart)`, where time_ms is the time packed
/// in Trade::getTimeSequence() or TimeAndSale::getIndex() (packTimeSequence()).
std::int64_t eventLagNanos(std::int64_t nowNanos, std::int64_t packedTime, std::int32_t nanoPart);

/// The e2e lag in nanoseconds of an event time in milliseconds and its nano part: `nowNanos - (timeMillis * 1000000 +
/// nanoPart)`; a Quote gives them in Quote::getTime() and Quote::getTimeNanoPart().
std::int64_t lagNanos(std::int64_t nowNanos, std::int64_t timeMillis, std::int32_t nanoPart);

/// Sets the system properties of the settings (-D) in the command line order. Returns false and fills `error` on a
/// failure.
bool applySystemProperties(const Settings &settings, std::string &error);

/// The line that NetTest prints to stderr when the isolate rejects one of its arguments, the same in the NetTest of every
/// language API: "NetTest: the isolate rejected one of the options: " and the arguments as they are, in the command line
/// order, separated by one space; no line break.
std::string isolateRejectionLine(const std::vector<std::string> &arguments);

/// Creates the Graal isolate with the isolate arguments of the settings (-X, -XX:), followed by those of the
/// `DXFCPP_ISOLATE_ARGUMENTS` variable. Does nothing without isolate arguments. Call it before anything else of the
/// process creates the isolate. Returns 0 when the isolate is created; 2 when it rejects one of the arguments (the
/// isolate prints its reason to stderr, then the line of isolateRejectionLine() goes to `err`); 1 when the isolate is
/// already created or cannot be created otherwise, with the message on `err`.
int createIsolate(const Settings &settings, std::ostream &err);

/// Requests the stop of the run on SIGINT, SIGTERM and, on Windows, SIGBREAK. The handler only sets a flag; a watcher
/// thread calls StopControl::request(). One object at a time; the previous handlers come back in the destructor.
class SignalWatcher {
    StopControl &stop_;
    std::atomic<bool> done_{false};
    std::vector<std::pair<int, void (*)(int)>> previous_{};
    std::thread thread_{};

    public:
    explicit SignalWatcher(StopControl &stop);
    SignalWatcher(const SignalWatcher &) = delete;
    SignalWatcher &operator=(const SignalWatcher &) = delete;
    ~SignalWatcher();

    /// Whether a signal was received.
    bool received() const;
};

/// Runs the tool with the validated settings: the statistics lines go to `out`, the messages of a failure to `err`.
/// Returns the exit code of the process.
int run(const Settings &settings, std::ostream &out, std::ostream &err);

} // namespace dxfcpp::tools::nettest
