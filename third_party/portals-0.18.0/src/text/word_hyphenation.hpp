// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/text_hyphenation.hpp>

namespace portals::detail {
// One fixed-capacity, independently owned matcher. advance() performs at most one
// trie edge search plus one bounded weight merge. The scanner charges STEP_WORK
// before each call, so a quantum never restarts already completed pattern work.
class WordHyphenationWork {
public:
  static constexpr std::size_t STEP_WORK = WordHyphenation::MAX_WORD_LETTERS + 16;

  WordHyphenationWork() = default;
  WordHyphenationWork(std::string_view word, TextHyphenationLanguage language) noexcept;

  bool valid() const noexcept {
    return length_ != 0;
  }

  bool complete() const noexcept {
    return start_ >= length_;
  }

  void advance() noexcept;
  WordHyphenation result() const noexcept;

  // Accept exactly one unmodified source letter/grapheme in the selected script.
  static bool acceptsLetter(std::string_view bytes, TextHyphenationLanguage language) noexcept;

private:
  static constexpr std::size_t CAPACITY = WordHyphenation::MAX_WORD_LETTERS + 2;
  TextHyphenationLanguage language_{};
  std::array<std::uint8_t, CAPACITY> letters_{};
  std::array<std::uint8_t, CAPACITY + 1> weights_{};
  std::array<std::uint16_t, CAPACITY> offsets_{};
  std::size_t length_{};
  std::size_t start_{};
  std::size_t position_{};
  std::uint32_t node_{};
};
} // namespace portals::detail
