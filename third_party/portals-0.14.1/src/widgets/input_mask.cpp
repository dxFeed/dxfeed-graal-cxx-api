// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "input_mask_state.hpp"
#include <portals/detail/line_edit_text.hpp>
#include <utf8proc.h>

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace portals {
namespace {
enum class Slot {
  DIGIT,
  LETTER,
  NONBLANK,
  LITERAL
};

struct Token {
  // MSVC Debug string moves can allocate; retain fallible copies inside the compile boundary.
  ~Token() = default;

  Slot slot;
  std::size_t offset;
  std::string literal;
};

constexpr std::string_view UNSUPPORTED_TOKENS = "0aNnxDd#HhBb><!;";
constexpr std::size_t MAX_UTF8_SCALAR_BYTES = 4;

bool letter(utf8proc_category_t category) noexcept {
  return category >= UTF8PROC_CATEGORY_LU && category <= UTF8PROC_CATEGORY_LO;
}

bool mark(utf8proc_category_t category) noexcept {
  return category >= UTF8PROC_CATEGORY_MN && category <= UTF8PROC_CATEGORY_ME;
}

bool matches(const Token &token, std::string_view bytes, const Grapheme &cluster) noexcept {
  if (token.slot == Slot::LITERAL) {
    return bytes == token.literal;
  }

  if (token.slot == Slot::DIGIT) {
    return bytes.size() == 1 && bytes[0] >= '0' && bytes[0] <= '9';
  }

  if (cluster.cells == 0 || cluster.display != TextDisplay::PRINTABLE) {
    return false;
  }

  bool first = true;

  for (std::size_t offset = 0; offset < bytes.size();) {
    utf8proc_int32_t scalar{};
    const auto size = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t *>(bytes.data() + offset),
                                       static_cast<utf8proc_ssize_t>(bytes.size() - offset), &scalar);

    if (size <= 0) {
      return false;
    }

    const auto category = utf8proc_category(scalar);

    if (token.slot == Slot::LETTER) {
      if (!(first ? letter(category) : mark(category))) {
        return false;
      }
    } else if ((first && (mark(category) || category == UTF8PROC_CATEGORY_CF)) || category == UTF8PROC_CATEGORY_ZS ||
               category == UTF8PROC_CATEGORY_ZL || category == UTF8PROC_CATEGORY_ZP ||
               category == UTF8PROC_CATEGORY_CC) {
      return false;
    }

    first = false;
    offset += static_cast<std::size_t>(size);
  }

  return true;
}

std::string_view bytesOf(const GraphemeText &text, const Grapheme &cluster) noexcept {
  return text.bytes().substr(cluster.byte_begin, cluster.byte_end - cluster.byte_begin);
}

std::optional<detail::MaskEdit> composeAcrossLiterals(const std::vector<Token> &tokens, const GraphemeText &old,
                                                      std::size_t after, std::string_view inserted, WidthPolicy width) {
  const auto clusters = old.graphemes();

  if (inserted.size() > MAX_UTF8_SCALAR_BYTES || (after < clusters.size() && tokens[after].slot == Slot::LITERAL)) {
    return {};
  }

  auto editable = after;

  while (editable && tokens[editable - 1].slot == Slot::LITERAL) {
    --editable;
  }

  if (!editable || editable == after || tokens[editable - 1].slot == Slot::DIGIT) {
    return {};
  }

  utf8proc_int32_t scalar{};
  const auto parsed = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t *>(inserted.data()),
                                       static_cast<utf8proc_ssize_t>(inserted.size()), &scalar);

  if (parsed <= 0 || static_cast<std::size_t>(parsed) != inserted.size()) {
    return {};
  }

  --editable;

  const auto &previous = clusters[editable];
  std::string joined(bytesOf(old, previous));

  joined.append(inserted);

  // Separators can advance the caret before the next scalar completes the preceding grapheme.
  // Classify this local join; the editor checks the whole candidate and its budgets before history acceptance.
  const TextLimits segmentationLimits{joined.size(), joined.size(), joined.size(),
                                      static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())};
  auto combined = GraphemeText::from(joined, width, segmentationLimits);

  if (!combined || combined->graphemes().size() != 1 ||
      !matches(tokens[editable], combined->bytes(), combined->graphemes().front())) {
    return {};
  }

  detail::MaskEdit result{std::string(old.bytes().substr(0, previous.byte_end)),
                          clusters[after - 1].byte_end + inserted.size()};

  result.text.append(inserted);
  result.text.append(old.bytes().substr(previous.byte_end));

  return result;
}

MaskFailure textFailure(TextError error) {
  return {MaskError::TEXT, 0, error.byte_offset, error};
}
} // namespace

struct InputMask::State {
  // MSVC Debug iterator proxies can allocate; use fallible constructors inside compile's checked boundary.
  State() : pattern(0, '\0'), tokens(0) {
  }

  std::string pattern;
  std::vector<Token> tokens;
};

std::expected<InputMask, MaskFailure> InputMask::compile(std::string_view pattern, MaskLimits limits) {
  if (!limits.maxPatternBytes || !limits.maxTokens) {
    return std::unexpected(MaskFailure{MaskError::INVALID_LIMITS});
  }

  if (pattern.size() > limits.maxPatternBytes) {
    return std::unexpected(MaskFailure{MaskError::PATTERN_LIMIT});
  }

  try {
    TextLimits textLimits{limits.maxPatternBytes, limits.maxPatternBytes, limits.maxPatternBytes,
                          static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())};
    auto text = GraphemeText::from(pattern, {}, textLimits);

    if (!text) {
      auto failure = textFailure(text.error());
      failure.patternOffset = failure.valueOffset;
      failure.valueOffset = 0;

      return std::unexpected(failure);
    }

    auto state = std::make_shared<State>();

    state->pattern = pattern;

    bool escaped{};
    bool hasSlots{};

    for (const auto &cluster : text->graphemes()) {
      const auto bytes = bytesOf(*text, cluster);

      if (!escaped && bytes == "\\") {
        escaped = true;

        continue;
      }

      if (state->tokens.size() == limits.maxTokens) {
        return std::unexpected(MaskFailure{MaskError::TOKEN_LIMIT, cluster.byte_begin});
      }

      Slot slot = Slot::LITERAL;

      if (!escaped) {
        if (bytes == "9") {
          slot = Slot::DIGIT;
        } else if (bytes == "A") {
          slot = Slot::LETTER;
        } else if (bytes == "X") {
          slot = Slot::NONBLANK;
        } else if (bytes.size() == 1 && UNSUPPORTED_TOKENS.find(bytes[0]) != std::string_view::npos) {
          return std::unexpected(MaskFailure{MaskError::UNSUPPORTED_TOKEN, cluster.byte_begin});
        }
      }

      if (slot == Slot::LITERAL &&
          (cluster.cells == 0 || cluster.display != TextDisplay::PRINTABLE || detail::hasLineSeparator(bytes))) {
        return std::unexpected(MaskFailure{MaskError::INVALID_LITERAL, cluster.byte_begin});
      }

      hasSlots = hasSlots || slot != Slot::LITERAL;

      // Keep the conditional non-owning: older MSVC Debug string moves can allocate inside noexcept.
      const auto literalBytes = slot == Slot::LITERAL ? bytes : std::string_view{};

      state->tokens.push_back({slot, cluster.byte_begin, std::string(literalBytes)});
      escaped = false;
    }

    if (escaped) {
      return std::unexpected(MaskFailure{MaskError::DANGLING_ESCAPE, pattern.size() - 1});
    }

    if (!hasSlots) {
      return std::unexpected(MaskFailure{MaskError::NO_SLOTS});
    }

    return InputMask(std::move(state));
  } catch (const std::bad_alloc &) {
    return std::unexpected(MaskFailure{MaskError::NO_MEMORY});
  } catch (const std::length_error &) {
    return std::unexpected(MaskFailure{MaskError::PATTERN_LIMIT});
  }
}

std::string_view InputMask::pattern() const noexcept {
  return state_->pattern;
}

std::expected<void, MaskFailure> InputMask::check(const GraphemeText &text) const noexcept {
  const auto clusters = text.graphemes();

  for (std::size_t i = 0; i < std::min(clusters.size(), state_->tokens.size()); ++i) {
    if (!matches(state_->tokens[i], bytesOf(text, clusters[i]), clusters[i])) {
      return std::unexpected(
        MaskFailure{MaskError::SOURCE_NOT_ACCEPTABLE, state_->tokens[i].offset, clusters[i].byte_begin});
    }
  }

  if (clusters.size() != state_->tokens.size()) {
    const auto i = std::min(clusters.size(), state_->tokens.size());

    return std::unexpected(MaskFailure{MaskError::SOURCE_NOT_ACCEPTABLE,
                                       i < state_->tokens.size() ? state_->tokens[i].offset : state_->pattern.size(),
                                       i < clusters.size() ? clusters[i].byte_begin : text.bytes().size()});
  }

  return {};
}

std::expected<detail::MaskEdit, MaskFailure>
detail::InputMaskAccess::prepare(const InputMask &mask, const GraphemeText &old, std::size_t begin, std::size_t end,
                                 std::string_view inserted, TextHistoryKind kind, WidthPolicy width,
                                 TextLimits limits) {
  try {
    const auto &tokens = mask.state_->tokens;
    const auto oldClusters = old.graphemes();
    bool mapped = oldClusters.size() <= tokens.size();

    for (std::size_t i = 0; mapped && i < oldClusters.size(); ++i) {
      mapped = matches(tokens[i], bytesOf(old, oldClusters[i]), oldClusters[i]);
    }

    if (mapped && begin == end && !inserted.empty()) {
      std::size_t at{};

      while (at < oldClusters.size() && oldClusters[at].byte_begin < begin) {
        ++at;
      }

      if (at && oldClusters[at - 1].byte_end == begin) {
        auto composed = composeAcrossLiterals(tokens, old, at, inserted, width);

        if (composed) {
          return std::move(*composed);
        }
      }

      if (at < oldClusters.size() && tokens[at].slot == Slot::LITERAL && tokens[at].literal == inserted) {
        return MaskEdit{std::string(old.bytes()), oldClusters[at].byte_end};
      }

      if (at && oldClusters[at - 1].byte_end == begin && tokens[at - 1].slot == Slot::LITERAL) {
        // Any character of the mapped run can confirm an already inserted literal, unless it is real next-slot data.
        const bool acceptedNext = at < tokens.size() && matches(tokens[at], inserted, oldClusters[at - 1]);

        if (!acceptedNext) {
          for (auto literal = at; literal && tokens[literal - 1].slot == Slot::LITERAL; --literal) {
            if (tokens[literal - 1].literal == inserted) {
              return MaskEdit{std::string(old.bytes()), begin};
            }
          }
        }
      }
    }
    // Extend only a single grapheme deletion through a literal run on a proved mapping.
    if (mapped && inserted.empty() && (kind == TextHistoryKind::BACKSPACE || kind == TextHistoryKind::FORWARD_DELETE)) {
      auto index = std::size_t{};

      while (index < oldClusters.size() && oldClusters[index].byte_begin < begin) {
        ++index;
      }

      if (kind == TextHistoryKind::BACKSPACE) {
        while (index > 0 && tokens[index].slot == Slot::LITERAL) {
          --index;
          begin = oldClusters[index].byte_begin;
        }
      } else {
        while (index < oldClusters.size() && tokens[index].slot == Slot::LITERAL) {
          ++index;
          end = index < oldClusters.size() ? oldClusters[index].byte_end : old.bytes().size();
        }
      }
    }

    MaskEdit raw{std::string(old.bytes().substr(0, begin)), begin + inserted.size()};

    raw.text.append(inserted);
    raw.text.append(old.bytes().substr(end));
    // Deletions keep their exact snapshot; never reinsert a separator just removed by the user.
    if (inserted.empty()) {
      return raw;
    }

    auto candidate = GraphemeText::from(raw.text, width, limits);

    if (!candidate) {
      return std::unexpected(textFailure(candidate.error()));
    }

    MaskEdit formatted{std::string(0, '\0')};
    std::size_t input{};
    bool cursorSet{};

    for (const auto &token : tokens) {
      if (token.slot == Slot::LITERAL) {
        if (input < candidate->graphemes().size() &&
            bytesOf(*candidate, candidate->graphemes()[input]) == token.literal) {
          const auto &cluster = candidate->graphemes()[input++];
          formatted.text.append(token.literal);

          if (cluster.byte_end <= raw.cursor) {
            formatted.cursor = formatted.text.size();
            cursorSet = true;
          }
        } else {
          formatted.text.append(token.literal);

          if (!input || candidate->graphemes()[input - 1].byte_end <= raw.cursor) {
            formatted.cursor = formatted.text.size();
            cursorSet = true;
          }
        }

        continue;
      }

      if (input == candidate->graphemes().size()) {
        break;
      }

      const auto &cluster = candidate->graphemes()[input++];

      if (!matches(token, bytesOf(*candidate, cluster), cluster)) {
        return raw;
      }

      formatted.text.append(bytesOf(*candidate, cluster));

      if (cluster.byte_end <= raw.cursor) {
        formatted.cursor = formatted.text.size();
        cursorSet = true;
      }
    }

    if (input != candidate->graphemes().size()) {
      return raw;
    }

    if (!cursorSet) {
      formatted.cursor = 0;
    }
    // Re-segmentation/limits are checked by the existing editor before its only history accept.
    return formatted;
  } catch (const std::bad_alloc &) {
    return std::unexpected(MaskFailure{MaskError::NO_MEMORY});
  }
}
} // namespace portals
