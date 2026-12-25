// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/code_language.hpp>
#include <portals/code_syntax.hpp>
#include <portals/document_encoding.hpp>
#include <portals/source_budget.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>

namespace portals::detail {
using CodeSyntaxFragmentOptions = CodeSyntaxPreviewOptions;

/** @brief Produce a finite role preview for caller-provided decoded scalars.
 *
 * PREVIEW ONLY: no source snapshot, revision seal or EXACT whole-document claim
 * is made. The caller borrows its original scalar records; this function never
 * mutates them. SQL/MySQL profiles reuse DocumentHighlighter over the borrowed
 * scalar span with fixed credited workspace, without a converted-text copy,
 * vendor lexer or scratch files. The native policy matches the default SQL
 * dialect selected by complete source artifacts, with fragment-local context.
 * Other profiles allocate a bounded canonical UTF-8 window and canonical start
 * vector under CodeAllocationBudget, then use CodeLexicalDocument and one fresh
 * Lex(0, fragmentCanonicalEOF) under CodeVendorSinglePassScope. Generic roles
 * use shared configure policy and codeStyleRole runtime metadata. Both paths
 * coalesce contiguous original encoded intervals; no source-sized style array
 * is built. lexerBytes bounds native workspace or generic vendor allocations;
 * scratchBytes is required positive but unused by native SQL previews.
 *
 * Validation rejects foreign profiles, null budget, zero caps, invalid Unicode
 * scalar values (surrogates/out of range), byte lengths outside 1..4, raw
 * offset/length overflow, noncontiguous scalar raw intervals, and canonical
 * UTF-8 lengths exceeding maxCanonicalBytes before reserving or allocating.
 * Empty input succeeds with zero runs and no I/O; nonempty input with empty
 * output is invalid. Output is a finite prefix: it may stop before an unaccepted
 * scalar when output fills, returning that scalar's raw byte offset in
 * nextSourceOffset for resume. Retry with the entire original input and set
 * projectionBegin to that cursor; dropping an input prefix would create a new
 * local lexical context and can change later roles. A full output span may
 * return a finite accepted prefix before a later unsupported native construct;
 * this remains PREVIEW, never a whole-fragment EXACT claim. On any failure the
 * supplied output prefix is discarded and credits/scratch extents are returned
 * before return. Fragment
 * lexical context (including a comment opened inside the fragment through EOF)
 * is local preview context, not proof of full-document context.
 *
 * @param input Caller-owned finite decoded scalars in contiguous original byte intervals.
 * @param budget Shared SourceBudget root; fragment allowance, CodeAllocationBudget and stores precharge here.
 * @param options Static profile, canonical cap, lexer heap and scratch quota.
 * @param output Caller-owned finite run storage, borrowed for this call only.
 * @param stop Cooperative cancellation checked around reads and scalar loops.
 * @return Finite preview progress or a typed source/budget/admission failure.
 */
std::expected<CodeSyntaxProjection, CodeSyntaxFailure> previewCodeSyntaxFragment(std::span<const DecodedScalar> input,
                                                                                 std::shared_ptr<SourceBudget> budget,
                                                                                 CodeSyntaxFragmentOptions options,
                                                                                 std::span<CodeSyntaxRun> output,
                                                                                 std::stop_token stop = {});
} // namespace portals::detail
