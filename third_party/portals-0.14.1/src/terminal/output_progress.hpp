// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/diff.hpp>

#include <utility>

namespace portals::detail {
// Both public writers use this exact progress boundary. The caller owns poisoning
// and frame promotion; this function neither retains a frame nor performs recovery.
inline TerminalWrite flushOutputBatch(FrameOutput &output, std::string &bytes, std::size_t &remaining, bool &submitted,
                                      TerminalDeadline deadline, std::stop_token stop) {
  if (!submitted) {
    auto accepted = output.submit(std::move(bytes));

    if (!accepted) {
      return {TerminalStatus::FAILED, 0, 0, accepted.error()};
    }

    submitted = true;
  }

  auto result = output.flush(deadline, stop);

  if (result.status == TerminalStatus::FAILED || result.error) {
    result.status = TerminalStatus::FAILED;

    if (!result.error) {
      result.error = TerminalError{TerminalErrorKind::SYSTEM};
    }

    return result;
  }

  if (result.completed > remaining || result.pending != remaining - result.completed ||
      result.status == TerminalStatus::END_OF_INPUT ||
      (result.status == TerminalStatus::PENDING && result.pending == 0) ||
      (result.status == TerminalStatus::PROGRESS && result.pending != 0)) {
    return {TerminalStatus::FAILED, 0, 0, TerminalError{TerminalErrorKind::SYSTEM}};
  }

  remaining = result.pending;

  return result;
}
} // namespace portals::detail
