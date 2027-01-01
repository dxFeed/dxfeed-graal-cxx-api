// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/text.hpp>

#include <memory>
#include <optional>

namespace portals {
/** @brief Explicit finite bounds for compiled input masks; no repetition grammar is supported. */
struct MaskLimits {
  std::size_t maxPatternBytes{4096}; ///< Maximum UTF-8 pattern length.
  std::size_t maxTokens{256};        ///< Maximum required slots and literal graphemes together.
};

/** @brief Mask syntax, construction or external-source failure; draft mismatch is ordinary validation. */
enum class MaskError {
  INVALID_LIMITS,       ///< A configured bound is zero.
  PATTERN_LIMIT,        ///< Pattern bytes exceed the configured bound.
  TOKEN_LIMIT,          ///< Pattern tokens exceed the configured bound.
  NO_SLOTS,             ///< The pattern is empty or contains only literals.
  DANGLING_ESCAPE,      ///< A final backslash has no following grapheme.
  UNSUPPORTED_TOKEN,    ///< Optional slots, case directives or other reserved Qt tokens are not supported.
  INVALID_LITERAL,      ///< A literal is not printable single-line positive-width text.
  TEXT,                 ///< Original UTF-8/text preparation failure is retained in text.
  NO_MEMORY,            ///< Internal allocation failed before publication.
  INITIAL_CONFLICT,     ///< A text override competes with an explicit external model, even when equal.
  SOURCE_NOT_ACCEPTABLE ///< Nonempty external/initial text does not completely match this mask.
};

/** @brief Allocation-free owning failure, independent of pattern/value lifetime. */
struct MaskFailure {
  MaskError code{};                ///< Actual failure category.
  std::size_t patternOffset{};     ///< UTF-8 pattern byte offset; end denotes a missing token.
  std::size_t valueOffset{};       ///< UTF-8 value byte offset; end denotes a missing grapheme.
  std::optional<TextError> text{}; ///< Original text decoding/limit/policy cause, when applicable.
  /** @param other Complete owning cause. @return Equality of category, both positions and original text error. */
  bool operator==(const MaskFailure &other) const = default;
};

namespace detail {
struct InputMaskAccess;
}

/** @brief Immutable owning required-slot mask: 9 ASCII digit, A Unicode letter plus marks, X visible nonblank EGC.
 * Backslash escapes one whole literal grapheme. No case conversion, normalization or placeholder storage occurs.
 */
class InputMask {
public:
  /** @param other Immutable owner shared without copying tokens or pattern bytes. */
  InputMask(const InputMask &other) noexcept = default;
  /** @param other Immutable owner to share. @return This value observing the same compiled policy. */
  InputMask &operator=(const InputMask &other) noexcept = default;

  /** @param other Immutable owner shared by both values; the source remains usable. */
  InputMask(InputMask &&other) noexcept : state_(other.state_) {
  }

  /** @param other Immutable owner shared by both values, including self-move.
   * @return This value; neither value becomes empty.
   */
  InputMask &operator=(InputMask &&other) noexcept {
    state_ = other.state_;
    return *this;
  }

  /** @param pattern UTF-8 copied into the compiled value; unescaped optional/directive tokens are rejected.
   * @param limits Positive checked compilation bounds.
   * @return Shared immutable mask or exact owning syntax/text/allocation failure; no exceptions escape.
   */
  static std::expected<InputMask, MaskFailure> compile(std::string_view pattern, MaskLimits limits = {});
  /** @return Pattern borrowed until this value and all sharing copies are destroyed. */
  std::string_view pattern() const noexcept;
  /** @param text Already segmented text under the receiving editor's width policy.
   * @return Success only for complete matching text; empty is not a complete user candidate.
   */
  std::expected<void, MaskFailure> check(const GraphemeText &text) const noexcept;

private:
  friend struct detail::InputMaskAccess;
  struct State;

  explicit InputMask(std::shared_ptr<const State> state) : state_(std::move(state)) {
  }

  std::shared_ptr<const State> state_;
};
} // namespace portals
