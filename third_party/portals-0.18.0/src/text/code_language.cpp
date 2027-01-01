// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/code_language.hpp>

#include <algorithm>
#include <array>
#include <tuple>

namespace portals {
namespace {
struct LanguageRecord {
  std::string_view name;                ///< Canonical profile identifier.
  std::string_view lexer;               ///< Backend metadata identity.
  std::array<const char *, 9> keywords; ///< Static keyword sets from the generated source corpus.
};

using Alias = CodeLanguageAlias;

struct LegacyStyle {
  std::string_view lexer;
  int style;
  std::string_view name;
};

#include "../../vendor/code-language-data/catalogue.inc"

constexpr char lower(char value) noexcept {
  return value >= 'A' && value <= 'Z' ? static_cast<char>(value + ('a' - 'A')) : value;
}

constexpr bool separator(char value) noexcept {
  return value == ' ' || value == '\t' || value == '_' || value == '-';
}

bool equalName(std::string_view left, std::string_view right) noexcept {
  std::size_t a{}, b{};

  for (;;) {
    while (a < left.size() && separator(left[a])) {
      ++a;
    }

    while (b < right.size() && separator(right[b])) {
      ++b;
    }

    if (a == left.size() || b == right.size()) {
      return a == left.size() && b == right.size();
    }

    if (lower(left[a++]) != lower(right[b++])) {
      return false;
    }
  }
}

bool identifier(char ch) noexcept {
  const auto folded = lower(ch);
  return (folded >= 'a' && folded <= 'z') || (ch >= '0' && ch <= '9') || ch == '_';
}

bool contains(std::string_view text, std::string_view part, bool wholeWord = false) noexcept {
  if (part.empty() || part.size() > text.size()) {
    return false;
  }
  for (std::size_t offset = 0; offset <= text.size() - part.size(); ++offset) {
    if (wholeWord && ((offset != 0 && identifier(text[offset - 1])) ||
                      (offset + part.size() != text.size() && identifier(text[offset + part.size()])))) {
      continue;
    }
    if (std::equal(part.begin(), part.end(), text.begin() + static_cast<std::ptrdiff_t>(offset),
                   [](char left, char right) {
                     return lower(left) == lower(right);
                   })) {
      return true;
    }
  }
  return false;
}

std::string_view namedStyleRole(std::string_view tags, std::string_view name) noexcept {
  const auto has = [&](std::string_view key) {
    return contains(tags, key, true) || contains(name, key);
  };
  if (has("comment"))
    return "syntax.comment";
  if (has("error"))
    return "syntax.error";
  if (has("preprocessor") || has("directive"))
    return "syntax.preprocessor";
  if (has("string") || has("character") || has("regex"))
    return "syntax.string";
  if (has("number") || has("numeric") || has("integer") || has("float"))
    return "syntax.number";
  if (has("type") || has("class"))
    return "syntax.type";
  if (has("keyword") || has("reserved") || contains(name, "word"))
    return "syntax.keyword";
  if (has("function") || has("method"))
    return "syntax.function";
  if (has("tag"))
    return "syntax.tag";
  if (has("attribute"))
    return "syntax.attribute";
  if (has("operator"))
    return "syntax.operator";
  if (has("punctuation"))
    return "syntax.punctuation";
  if (has("variable"))
    return "syntax.variable";
  return "syntax.normal";
}

std::string_view lexerStyleNameRole(std::string_view lexer, std::string_view name) noexcept {
  const auto is = [&](std::string_view candidate) {
    return equalName(name, candidate);
  };
  if (lexer == "gui4cli") {
    // These pinned word-list classes are built-in declarations/events/control
    // commands; arbitrary user names retain the default style.
    constexpr std::string_view KEYWORD_CLASSES[] = {
      "global", "event", "control", "command", "SCE_GC_GLOBAL", "SCE_GC_EVENT", "SCE_GC_CONTROL", "SCE_GC_COMMAND"};
    if (std::ranges::any_of(KEYWORD_CLASSES, is))
      return "syntax.keyword";
  }
  if (lexer == "cmake") {
    if (is("commands") || is("parameters") || is("SCE_CMAKE_COMMANDS") || is("SCE_CMAKE_PARAMETERS"))
      return "syntax.keyword";
  }
  if (lexer == "csound") {
    if (is("opcode") || is("headerstmt") || is("SCE_CSOUND_OPCODE") || is("SCE_CSOUND_HEADERSTMT"))
      return "syntax.keyword";
  }
  if (lexer == "scriptol") {
    if (is("cstyle") || is("SCE_SCRIPTOL_CSTYLE"))
      return "syntax.comment";
  }
  if (lexer == "ps") {
    if (is("text") || is("SCE_PS_TEXT"))
      return "syntax.string";
  }
  if (lexer == "metapost") {
    if (is("command") || is("SCE_METAPOST_COMMAND"))
      return "syntax.keyword";
  }
  if (lexer == "css") {
    // CSS property-name identifier styles map to attribute; tag, class,
    // pseudoclass/pseudoelement and unknown identifier/value styles stay unchanged.
    if (is("identifier") || is("identifier2") || is("identifier3") || is("extended_identifier") ||
        is("SCE_CSS_IDENTIFIER") || is("SCE_CSS_IDENTIFIER2") || is("SCE_CSS_IDENTIFIER3") ||
        is("SCE_CSS_EXTENDED_IDENTIFIER"))
      return "syntax.attribute";
  }
  if (lexer == "yaml") {
    if (is("identifier") || is("key") || is("SCE_YAML_IDENTIFIER") || is("SCE_YAML_KEY"))
      return "syntax.attribute";
  }
  if (lexer == "haskell") {
    // SCE_HA_CAPITAL is a lexical editor class covering uppercase constructors,
    // data names and types; the pinned lexer has no separate type style. This
    // type projection is therefore intentionally approximate, not a grammar claim.
    if (is("capital") || is("SCE_HA_CAPITAL"))
      return "syntax.type";
  }
  if (lexer == "tcl") {
    if (is("in_quote") || is("SCE_TCL_IN_QUOTE"))
      return "syntax.string";
  }
  if (lexer == "markdown") {
    if (is("header1") || is("header2") || is("header3") || is("header4") || is("header5") || is("header6") ||
        is("SCE_MARKDOWN_HEADER1") || is("SCE_MARKDOWN_HEADER2") || is("SCE_MARKDOWN_HEADER3") ||
        is("SCE_MARKDOWN_HEADER4") || is("SCE_MARKDOWN_HEADER5") || is("SCE_MARKDOWN_HEADER6"))
      return "syntax.heading";
    if (is("em1") || is("em2") || is("strong1") || is("strong2") || is("SCE_MARKDOWN_EM1") || is("SCE_MARKDOWN_EM2") ||
        is("SCE_MARKDOWN_STRONG1") || is("SCE_MARKDOWN_STRONG2"))
      return "syntax.markup";
    if (is("code") || is("code2") || is("codebk") || is("SCE_MARKDOWN_CODE") || is("SCE_MARKDOWN_CODE2") ||
        is("SCE_MARKDOWN_CODEBK"))
      return "syntax.string";
  }
  if (lexer == "forth") {
    if (is("control") || is("SCE_FORTH_CONTROL"))
      return "syntax.keyword";
  }
  if (lexer == "gui4cli") {
    if (is("control") || is("command") || is("SCE_GC_CONTROL") || is("SCE_GC_COMMAND"))
      return "syntax.keyword";
  }
  return {};
}

std::string_view legacyStyleRole(std::string_view lexer, std::string_view name) noexcept {
  if (lexer == "diff") {
    if (equalName(name, "added") || equalName(name, "patch_add"))
      return "syntax.diff-added";
    if (equalName(name, "deleted") || equalName(name, "patch_delete") || equalName(name, "removed_patch_add") ||
        equalName(name, "removed_patch_delete"))
      return "syntax.diff-removed";
    if (equalName(name, "header") || equalName(name, "position") || equalName(name, "command") ||
        equalName(name, "changed"))
      return "syntax.diff-header";
  }
  if (lexer == "json") {
    if (name == "propertyname")
      return "syntax.attribute";
    if (name == "uri" || name == "compactiri" || name == "escapesequence")
      return "syntax.string";
  }
  if (lexer == "lisp" && (name == "symbol" || name == "special"))
    return "syntax.variable";
  if (name == "stringeol")
    return "syntax.error";
  if (lexer == "fsharp" && (name == "verbatim" || name == "format_spec"))
    return "syntax.string";
  const auto role = namedStyleRole({}, name);
  if (role != "syntax.normal")
    return role;
  const auto specific = lexerStyleNameRole(lexer, name);
  return specific.empty() ? role : specific;
}
} // namespace

std::span<const CodeLanguageProfile> codeLanguageProfiles() noexcept {
  return LANGUAGE_CATALOGUE;
}

std::span<const CodeLanguageAlias> codeLanguageAliases() noexcept {
  return LANGUAGE_ALIASES;
}

const CodeLanguageProfile *findCodeLanguage(std::string_view name) noexcept {
  for (const auto &alias : LANGUAGE_ALIASES) {
    if (equalName(name, alias.name)) {
      name = alias.canonical;
      break;
    }
  }
  for (const auto &profile : LANGUAGE_CATALOGUE) {
    if (equalName(name, profile.name))
      return &profile;
  }
  return nullptr;
}

std::string_view canonicalCodeLanguage(std::string_view name) noexcept {
  const auto *profile = findCodeLanguage(name);
  return profile ? profile->name : std::string_view{};
}

std::span<const char *const> codeLanguageKeywords(std::string_view name) noexcept {
  const auto *profile = findCodeLanguage(name);
  if (profile) {
    for (const auto &record : LANGUAGE_RECORDS) {
      if (record.name == profile->name)
        return record.keywords;
    }
  }
  return {};
}

std::string_view codeStyleRole(std::string_view lexer, int style, std::string_view tags,
                               std::string_view name) noexcept {
  if (style < 0) {
    return "syntax.normal";
  }
  if (!tags.empty() || !name.empty()) {
    constexpr std::string_view DIFF_PREFIX = "SCE_DIFF_";
    if (lexer == "diff" && name.size() >= DIFF_PREFIX.size() &&
        equalName(name.substr(0, DIFF_PREFIX.size()), DIFF_PREFIX)) {
      // The pinned diff module uses broad default/string tags. Its named style
      // carries the more precise addition/removal/header semantics.
      return legacyStyleRole(lexer, name.substr(DIFF_PREFIX.size()));
    }
    const auto role = namedStyleRole(tags, name);
    if (role != "syntax.normal")
      return role;
    const auto specific = lexerStyleNameRole(lexer, name);
    return specific.empty() ? role : specific;
  }
  // Private pinned MetaPost fixes append these styles without changing the
  // upstream ABI headers. Runtime names/tags above always take precedence.
  if (lexer == "metapost" && style == 7)
    return "syntax.comment";
  if (lexer == "metapost" && style == 8)
    return "syntax.number";
  const auto key = std::tuple(lexer, style);
  const auto found = std::lower_bound(std::begin(LEGACY_STYLES), std::end(LEGACY_STYLES), key,
                                      [](const LegacyStyle &entry, const auto &wanted) {
                                        return std::tie(entry.lexer, entry.style) < wanted;
                                      });
  if (found == std::end(LEGACY_STYLES) || found->lexer != lexer || found->style != style) {
    return "syntax.normal";
  }
  return legacyStyleRole(lexer, found->name);
}
} // namespace portals
