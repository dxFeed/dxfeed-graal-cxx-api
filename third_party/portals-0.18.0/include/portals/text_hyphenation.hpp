// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace portals {
/** @brief Explicit language for discretionary word breaks; no locale detection or runtime service. */
enum class TextHyphenationLanguage {
  NONE,       ///< Disable discretionary hyphenation.
  ENGLISH_US, ///< American English, with at least two letters before and three after a break.
  RUSSIAN     ///< Russian, with at least two letters on either side of a break.
};

/** @brief Fixed-capacity original UTF-8 byte boundaries for one complete word.
 * No source owner or borrowed text is retained. Unsupported input yields no boundaries.
 */
struct WordHyphenation {
  static constexpr std::size_t MAX_WORD_LETTERS = 64;                 ///< Maximum accepted letters in one word.
  static constexpr std::size_t MAX_WORD_BYTES = MAX_WORD_LETTERS * 2; ///< Maximum input bytes, including Cyrillic.
  std::array<std::uint16_t, MAX_WORD_LETTERS> byteOffsets{};          ///< Increasing original byte offsets.
  std::size_t count{}; ///< Valid entries in byteOffsets; zero means ordinary wrapping.

  /** @return Break boundaries strictly inside the original word; valid for this value's lifetime. */
  std::span<const std::uint16_t> boundaries() const noexcept {
    return {byteOffsets.data(), count};
  }
};

/** @brief Find dictionary-pattern discretionary breaks without allocating, I/O or locale state.
 * Accepts only one complete word of ASCII English letters or Russian Cyrillic letters, in the
 * requested script, with at most WordHyphenation::MAX_WORD_LETTERS letters. Uppercase is folded.
 * Digits, punctuation, URLs, mixed scripts, combining marks, malformed UTF-8 and overlong words
 * produce an empty result. Boundaries always separate complete input letters/graphemes.
 * Tables are immutable; simultaneous calls are independent. The input is borrowed only for this call.
 * @param word Complete original UTF-8 word, without surrounding punctuation or whitespace.
 * @param language Explicit pattern language; NONE and unknown values yield no boundaries.
 * @return Owning fixed-capacity break positions in original UTF-8 bytes, without inserted hyphens.
 */
WordHyphenation hyphenateWord(std::string_view word, TextHyphenationLanguage language) noexcept;
} // namespace portals
