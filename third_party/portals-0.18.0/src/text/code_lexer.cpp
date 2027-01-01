// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_lexer.hpp"

#include <cstddef>

namespace portals::detail {
bool staticCodeProfile(const CodeLanguageProfile *profile) noexcept {
  if (!profile)
    return false;
  for (const auto &candidate : codeLanguageProfiles())
    if (&candidate == profile)
      return true;
  return false;
}

void configureCodeLexer(Scintilla::ILexer5 &lexer, const CodeLanguageProfile &profile) {
  const auto words = codeLanguageKeywords(profile.name);
  for (std::size_t index = 0; index != words.size(); ++index)
    if (*words[index])
      lexer.WordListSet(static_cast<int>(index), words[index]);
  lexer.PropertySet("lexer.cpp.track.preprocessor", "0");
  lexer.PropertySet("lexer.markdown.header.eolfill", "1");
  if (profile.name == "javascript" || profile.name == "typescript") {
    lexer.PropertySet("lexer.cpp.allow.dollars", "1");
    lexer.PropertySet("lexer.cpp.backquoted.strings", "1");
    lexer.PropertySet("lexer.cpp.escape.sequence", "1");
  }
  if (profile.name == "kotlin" || profile.name == "scala")
    lexer.PropertySet("lexer.cpp.triplequoted.strings", "1");
  if (profile.name == "kotlin")
    lexer.PropertySet("lexer.cpp.digit.separator", "_");
}

void ReleaseCodeLexer::operator()(Scintilla::ILexer5 *lexer) const noexcept {
  if (lexer)
    lexer->Release();
}
} // namespace portals::detail
