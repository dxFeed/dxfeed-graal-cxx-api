// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <span>
#include <string_view>

namespace portals {
/** @brief Immutable language-profile metadata shared by code consumers.
 * Entries include programming languages, data formats and conservative families.
 * Membership does not claim that a particular backend is available or that an
 * arbitrary fragment has a proven lexical context. All views have static lifetime.
 */
struct CodeLanguageProfile {
  std::string_view name;  ///< Canonical case-sensitive profile identifier, borrowed from static storage.
  std::string_view lexer; ///< Pinned backend lexer identity; descriptive metadata, not a loaded lexer owner.
};

/** @brief Static author/source spelling resolved to one canonical profile. */
struct CodeLanguageAlias {
  std::string_view name;      ///< Accepted case-insensitive spelling.
  std::string_view canonical; ///< Exact profile name in codeLanguageProfiles().
};

/** @return Static immutable spelling table; aliases do not increase the language count. */
std::span<const CodeLanguageAlias> codeLanguageAliases() noexcept;

/** @param name Borrowed profile name or alias, compared as canonicalCodeLanguage().
 * @return Static immutable profile, or nullptr if unknown. No allocation, I/O or lexer execution.
 */
const CodeLanguageProfile *findCodeLanguage(std::string_view name) noexcept;

/** @param name Borrowed profile name or alias.
 * @return Static NUL-terminated keyword strings in backend list order, or empty for an unknown profile.
 * Empty strings represent unused lists. Both the span and every string have process lifetime;
 * backend configuration consumes them synchronously and never reads document content here.
 */
std::span<const char *const> codeLanguageKeywords(std::string_view name) noexcept;

/** @return Process-lifetime immutable profile catalogue; no allocation, source read or lexer execution.
 * Aliases are excluded from this enumeration. Family profiles remain explicit entries.
 */
std::span<const CodeLanguageProfile> codeLanguageProfiles() noexcept;

/** @brief Resolve a profile identifier or author-supplied language alias.
 * @param name Borrowed ASCII identifier, such as C++, D, F#, fsharp or python3.
 * Comparison ignores ASCII case, spaces, underscores and hyphens; other bytes remain significant.
 * @return Canonical static-lifetime name, or empty for an unrecognized identifier.
 * No source inference, allocation, I/O or runtime capability claim is performed.
 */
std::string_view canonicalCodeLanguage(std::string_view name) noexcept;
/** @brief Project backend style metadata into a shared theme-independent role key.
 * @param lexer Canonical pinned backend identity, such as d, fsharp, cpp or json.
 * @param style Nonnegative backend numeric style; negative values produce syntax.normal.
 * @param tags Borrowed runtime semantic tags; preferred when either metadata field is nonempty.
 * @param name Borrowed runtime style name; numeric fallback is used only when both fields are empty.
 * @return Static-lifetime namespaced syntax role key; unknown styles produce syntax.normal.
 * No lexer is created and no source is read. Pinned numeric names provide a conservative
 * fallback for legacy modules; this projection does not prove a fragment's lexical accuracy.
 */
std::string_view codeStyleRole(std::string_view lexer, int style, std::string_view tags = {},
                               std::string_view name = {}) noexcept;
} // namespace portals
