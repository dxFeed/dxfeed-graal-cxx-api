// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <ILexer.h>
#include <memory>
#include <portals/code_language.hpp>

namespace portals::detail {
/** @param profile Candidate profile pointer.
 * @return True only for an exact element address in codeLanguageProfiles().
 * Foreign or null profile pointers are rejected without allocation or I/O.
 */
bool staticCodeProfile(const CodeLanguageProfile *profile) noexcept;

/** @brief Configure one private vendor lexer with the shared profile policy.
 * @param lexer Fresh private lexer created from profile.lexer.
 * @param profile Static profile whose keywords/properties are applied synchronously.
 * Applies the exact shared keyword lists and lexer properties used by the worker
 * highlight pass. No document content is read here.
 */
void configureCodeLexer(Scintilla::ILexer5 &lexer, const CodeLanguageProfile &profile);

/** @brief Deleter for private vendor lexer owners. */
struct ReleaseCodeLexer {
  /** @param lexer Owned lexer, or null.
   * @brief Calls Release() exactly once on non-null lexer.
   */
  void operator()(Scintilla::ILexer5 *lexer) const noexcept;
};

/** @brief Owning pointer to a private vendor lexer. */
using CodeLexer = std::unique_ptr<Scintilla::ILexer5, ReleaseCodeLexer>;
} // namespace portals::detail
