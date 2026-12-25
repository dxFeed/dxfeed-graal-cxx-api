// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

// Private fixture interface. Only tests/code_scratch_store.cpp and its dedicated
// test build of src/text/code_scratch_store.cpp are compiled with
// PORTALS_CODE_SCRATCH_STORE_TESTING.
#ifndef PORTALS_CODE_SCRATCH_STORE_TESTING
#  error "CodeScratchStore test hooks are private to the dedicated test target"
#endif

#include "code_scratch_store.hpp"

namespace portals::detail {

/** @brief Deterministic write-back fault injection for the dedicated test build.
 * The attached hooks object must outlive the store. A positive
 * failAfterSuccessfulFlushes value refuses the next dirty-page write-back after
 * that many real successful page flushes, before OS I/O for that failed flush.
 * This injects only the page write-back failure path, not general OS faults.
 */
struct CodeScratchTestHooks {
  unsigned failAfterSuccessfulFlushes{};
  unsigned successfulFlushes{};
  unsigned injectedFailures{};
};

/** @brief Attaches private write-back hooks without adding a public option. */
class CodeScratchTestAccess {
public:
  static void attach(CodeScratchStore &store, CodeScratchTestHooks &hooks) noexcept;
};

} // namespace portals::detail
