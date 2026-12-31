// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "word_hyphenation.hpp"

#include <algorithm>

namespace portals::detail {
namespace {
struct HyphenationNode {
  std::uint32_t firstChild;
  std::uint32_t weightOffset;
  std::uint16_t childCount;
  std::uint8_t letter;
  std::uint8_t weightCount;
};

namespace english {
#include "../../vendor/hyphenation/generated/en_us.inc"
}

namespace russian {
#include "../../vendor/hyphenation/generated/ru.inc"
}

struct PatternTable {
  std::span<const HyphenationNode> nodes;
  std::span<const std::uint8_t> weights;
};

PatternTable patterns(TextHyphenationLanguage language) noexcept {
  if (language == TextHyphenationLanguage::ENGLISH_US) {
    return {english::NODES, english::WEIGHTS};
  }

  return {russian::NODES, russian::WEIGHTS};
}

// IDs match the generator's sorted alphabets. Cyrillic is intentionally limited
// to Russian letters; decoding never consults locale or accepts malformed UTF-8.
std::uint8_t letterId(std::string_view bytes, TextHyphenationLanguage language) noexcept {
  if (language == TextHyphenationLanguage::ENGLISH_US && bytes.size() == 1) {
    auto letter = static_cast<unsigned char>(bytes[0]);

    if (letter >= 'A' && letter <= 'Z') {
      letter = static_cast<unsigned char>(letter + ('a' - 'A'));
    }

    return letter >= 'a' && letter <= 'z' ? static_cast<std::uint8_t>(letter - 'a' + 1) : 0;
  }

  if (language != TextHyphenationLanguage::RUSSIAN || bytes.size() != 2) {
    return 0;
  }

  const auto first = static_cast<unsigned char>(bytes[0]);
  const auto second = static_cast<unsigned char>(bytes[1]);

  if ((first != 0xd0 && first != 0xd1) || second < 0x80 || second > 0xbf) {
    return 0;
  }

  auto scalar = static_cast<char32_t>(((first & 0x1f) << 6) | (second & 0x3f));

  if (scalar >= U'А' && scalar <= U'Я') {
    scalar += U'а' - U'А';
  } else if (scalar == U'Ё') {
    scalar = U'ё';
  }

  if (scalar == U'ё') {
    return 7;
  }

  if (scalar < U'а' || scalar > U'я') {
    return 0;
  }

  return static_cast<std::uint8_t>(scalar - U'а' + 1 + (scalar > U'е' ? 1 : 0));
}
} // namespace

WordHyphenationWork::WordHyphenationWork(std::string_view word, TextHyphenationLanguage language) noexcept
    : language_(language) {
  if (word.empty() || word.size() > WordHyphenation::MAX_WORD_BYTES) {
    return;
  }

  const auto letterBytes = language == TextHyphenationLanguage::ENGLISH_US ? std::size_t{1} : std::size_t{2};

  if (word.size() % letterBytes || word.size() / letterBytes > WordHyphenation::MAX_WORD_LETTERS) {
    return;
  }

  const auto count = word.size() / letterBytes;

  for (std::size_t index = 0; index < count; ++index) {
    const auto letter = letterId(word.substr(index * letterBytes, letterBytes), language);

    if (!letter) {
      return;
    }

    letters_[index + 1] = letter;
    offsets_[index + 1] = static_cast<std::uint16_t>(index * letterBytes);
  }

  // Both ends use the TeX boundary symbol. offsets_[n+1] is the final source mark.
  offsets_[count + 1] = static_cast<std::uint16_t>(word.size());
  length_ = count + 2;
}

bool WordHyphenationWork::acceptsLetter(std::string_view bytes, TextHyphenationLanguage language) noexcept {
  return letterId(bytes, language) != 0;
}

void WordHyphenationWork::advance() noexcept {
  if (complete()) {
    return;
  }

  const auto table = patterns(language_);
  const auto &parent = table.nodes[node_];
  const auto children = table.nodes.subspan(parent.firstChild, parent.childCount);
  const auto letter = letters_[position_];
  const auto found =
    std::lower_bound(children.begin(), children.end(), letter, [](const HyphenationNode &node, std::uint8_t value) {
      return node.letter < value;
    });

  if (found == children.end() || found->letter != letter) {
    position_ = ++start_;
    node_ = 0;

    return;
  }

  node_ = static_cast<std::uint32_t>(&*found - table.nodes.data());

  for (std::size_t index = 0; index < found->weightCount; ++index) {
    weights_[start_ + index] = std::max(weights_[start_ + index], table.weights[found->weightOffset + index]);
  }

  if (++position_ == length_) {
    position_ = ++start_;
    node_ = 0;
  }
}

WordHyphenation WordHyphenationWork::result() const noexcept {
  WordHyphenation result;

  if (!valid() || !complete()) {
    return result;
  }

  const auto count = length_ - 2;
  const auto right = language_ == TextHyphenationLanguage::ENGLISH_US ? std::size_t{3} : std::size_t{2};

  for (std::size_t index = 2; index + right <= count; ++index) {
    if (weights_[index + 1] % 2) {
      result.byteOffsets[result.count++] = offsets_[index + 1];
    }
  }

  return result;
}
} // namespace portals::detail

namespace portals {
WordHyphenation hyphenateWord(std::string_view word, TextHyphenationLanguage language) noexcept {
  detail::WordHyphenationWork work(word, language);

  while (!work.complete()) {
    work.advance();
  }

  return work.result();
}
} // namespace portals
