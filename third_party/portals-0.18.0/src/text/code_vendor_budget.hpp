// Private bounded Lexilla compatibility helpers. Not a public SDK header.
// Budgeted C++23 allowlists for pinned headless Lexilla generated copies.
#pragma once

#include "ILexer.h"
#include "code_allocation_budget.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace portals::detail {
// Enabled only around a fresh lexer's single full immutable Lex(0, EOF).
// Restart/Fold callers leave the original editor-history behavior enabled.
inline thread_local bool CODE_VENDOR_SINGLE_PASS = false;

class CodeVendorSinglePassScope {
public:
  CodeVendorSinglePassScope() noexcept
      : previous_(std::exchange(CODE_VENDOR_SINGLE_PASS, true)) {}
  ~CodeVendorSinglePassScope() { CODE_VENDOR_SINGLE_PASS = previous_; }
  CodeVendorSinglePassScope(const CodeVendorSinglePassScope &) = delete;
  CodeVendorSinglePassScope &
  operator=(const CodeVendorSinglePassScope &) = delete;

private:
  bool previous_;
};

inline bool codeVendorSinglePass() noexcept { return CODE_VENDOR_SINGLE_PASS; }

#if defined(_MSVC_STL_VERSION) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
/** @brief Private MSVC Debug string whose proxy allocations can report failure.
 * Public inheritance preserves the pinned vendor's value API, not polymorphic
 * ownership. Never delete through Base or explicitly move a Base subobject.
 * Fallible moves allocate their proxy before taking source storage. Assignment
 * stages with the source allocator and swaps only after successful admission.
 */
class CodeString : public std::basic_string<char, std::char_traits<char>, CodeAllocator<char>> {
public:
  using Base = std::basic_string<char, std::char_traits<char>, CodeAllocator<char>>;
  using allocator_type = Base::allocator_type;
  using size_type = Base::size_type;
  using Base::assign;
  using Base::Base;
  using Base::operator=;

  /** @brief Empty value through a fallible pointer/count constructor. */
  CodeString() : Base("", 0, allocator_type{}) {
  }

  /** @param allocator Existing lexical owner used for the empty value's proxy. */
  explicit CodeString(const allocator_type &allocator) : Base("", 0, allocator) {
  }

  /** @param source Source whose ordinary fallible Base copy is retained. */
  CodeString(const CodeString &source) = default;
  /** @param source Source copied by the ordinary fallible Base assignment. @return This value. */
  CodeString &operator=(const CodeString &source) = default;

  /** @param source Base-returning expression copied through a fallible constructor. */
  CodeString(const Base &source) : Base(source) {
  }

  /** @param source Base temporary whose original allocator owns both resulting proxies. */
  CodeString(Base &&source) : Base(std::move(source), source.get_allocator()) {
  }

  /** @param source Value moved only after a source-allocator proxy is admitted. */
  CodeString(CodeString &&source) : Base(std::move(static_cast<Base &>(source)), source.get_allocator()) {
  }

  /** @param source Base value to adopt. @param allocator Explicit lexical allocation owner. */
  CodeString(Base &&source, const allocator_type &allocator) : Base(std::move(source), allocator) {
  }

  /** @param source Value to adopt. @param allocator Explicit lexical allocation owner. */
  CodeString(CodeString &&source, const allocator_type &allocator)
      : Base(std::move(static_cast<Base &>(source)), allocator) {
  }

  /** @param source Value staged with its own allocator; self-move is unchanged. @return This value. */
  CodeString &operator=(CodeString &&source) {
    return moveFrom(source);
  }

  /** @param source Base expression staged before swapping ownership. @return This value. */
  CodeString &operator=(Base &&source) {
    return moveFrom(source);
  }

  /** @param source Value staged through fallible assignment. @return This value. */
  CodeString &assign(CodeString &&source) {
    return moveFrom(source);
  }

  /** @param source Base expression; never call Base's noexcept rvalue assign. @return This value. */
  CodeString &assign(Base &&source) {
    return moveFrom(source);
  }

  /** @param offset First source byte. @param count Maximum copied bytes.
   * @return Fallible substring retaining the original allocator, including on rvalues.
   */
  CodeString substr(size_type offset = 0, size_type count = Base::npos) const & {
    return CodeString(static_cast<const Base &>(*this), offset, count, get_allocator());
  }

  /** @param offset First source byte. @param count Maximum retained bytes.
   * @return Fallible rvalue substring using the source allocator.
   */
  CodeString substr(size_type offset = 0, size_type count = Base::npos) && {
    return CodeString(std::move(static_cast<Base &>(*this)), offset, count, get_allocator());
  }

private:
  CodeString &moveFrom(Base &source) {
    if (static_cast<Base *>(this) != &source) {
      CodeString prepared(std::move(source), source.get_allocator());
      Base::swap(prepared);
    }
    return *this;
  }
};

/** @brief Private MSVC Debug vector with fallible proxy construction and moves.
 * @tparam T Pinned vendor element type; vector<bool> is outside this allowlist.
 * Base-subobject moves bypass this compatibility boundary and are not supported.
 */
template <class T> class CodeVector : public std::vector<T, CodeAllocator<T>> {
  static_assert(!std::is_same_v<T, bool>, "Pinned vendor code does not use CodeVector<bool>; its nested MSVC Debug "
                                          "word vector needs a separate fallible boundary.");

public:
  using Base = std::vector<T, CodeAllocator<T>>;
  using allocator_type = typename Base::allocator_type;
  using Base::Base;
  using Base::operator=;

  /** @brief Empty vector through a fallible, sized, typed empty range. */
  CodeVector() : CodeVector(allocator_type{}) {
  }

  /** @param allocator Existing lexical owner used for the empty vector proxy. */
  explicit CodeVector(const allocator_type &allocator)
      : Base(std::from_range, std::views::as_rvalue(std::ranges::empty_view<T>{}), allocator) {
    // The range's size is zero without subtracting null pointers. Rvalue
    // references avoid requiring a default or copy constructor for T.
  }

  /** @param source Value copied through the ordinary fallible Base constructor. */
  CodeVector(const CodeVector &source) = default;
  /** @param source Value copied by fallible Base assignment. @return This value. */
  CodeVector &operator=(const CodeVector &source) = default;

  /** @param source Base-returning value copied without invoking a noexcept move. */
  CodeVector(const Base &source) : Base(source) {
  }

  /** @param source Base value adopted after a source-allocator proxy is admitted. */
  CodeVector(Base &&source) : Base(std::move(source), source.get_allocator()) {
  }

  /** @param source Value moved through the fallible allocator-extended Base constructor. */
  CodeVector(CodeVector &&source) : Base(std::move(static_cast<Base &>(source)), source.get_allocator()) {
  }

  /** @param source Base value to adopt. @param allocator Explicit lexical allocation owner. */
  CodeVector(Base &&source, const allocator_type &allocator) : Base(std::move(source), allocator) {
  }

  /** @param source Value to adopt. @param allocator Explicit lexical allocation owner. */
  CodeVector(CodeVector &&source, const allocator_type &allocator)
      : Base(std::move(static_cast<Base &>(source)), allocator) {
  }

  /** @param source Value staged with its own allocator; self-move is unchanged. @return This value. */
  CodeVector &operator=(CodeVector &&source) {
    return moveFrom(source);
  }

  /** @param source Base expression staged before swapping ownership. @return This value. */
  CodeVector &operator=(Base &&source) {
    return moveFrom(source);
  }

private:
  CodeVector &moveFrom(Base &source) {
    if (static_cast<Base *>(this) != &source) {
      CodeVector prepared(std::move(source), source.get_allocator());
      Base::swap(prepared);
    }
    return *this;
  }
};
#else
using CodeString = std::basic_string<char, std::char_traits<char>, CodeAllocator<char>>;
template <class T> using CodeVector = std::vector<T, CodeAllocator<T>>;
#endif
template <class Key, class Value, class Compare = std::less<Key>>
using CodeMap = std::map<Key, Value, Compare, CodeAllocator<std::pair<const Key, Value>>>;
template <class Key, class Compare = std::less<Key>> using CodeSet = std::set<Key, Compare, CodeAllocator<Key>>;

inline std::string_view codeVendorView(const CodeString &text) noexcept {
  return std::string_view(text.data(), text.size());
}

/** @brief Comparison participates only for a real allocator-backed operand.
 * @tparam Left Actual left type, never deduced through an implicit CodeString conversion.
 * @tparam Right Actual right type; both operands expose a borrowed string view.
 */
template <class Left, class Right>
concept CodeStringOperands =
  (std::is_same_v<Left, CodeString> || std::is_same_v<Right, CodeString>) &&
  std::is_convertible_v<const Left &, std::string_view> && std::is_convertible_v<const Right &, std::string_view>;

/** @tparam Left Deduced left text type. @tparam Right Deduced right text type.
 * @param left Borrowed text. @param right Borrowed text. @return Lexical equality without allocation.
 */
template <class Left, class Right>
  requires CodeStringOperands<Left, Right>
inline bool operator==(const Left &left, const Right &right) noexcept(noexcept(std::string_view(left)) &&
                                                                      noexcept(std::string_view(right))) {
  return std::string_view(left) == std::string_view(right);
}

/** @tparam Left Deduced left text type. @tparam Right Deduced right text type.
 * @param left Borrowed text. @param right Borrowed text. @return Lexical inequality without allocation.
 */
template <class Left, class Right>
  requires CodeStringOperands<Left, Right>
inline bool operator!=(const Left &left, const Right &right) noexcept(noexcept(std::string_view(left)) &&
                                                                      noexcept(std::string_view(right))) {
  return std::string_view(left) != std::string_view(right);
}

/** @tparam Left Deduced left text type. @tparam Right Deduced right text type.
 * @param left Borrowed text. @param right Borrowed text. @return Whether left precedes right lexically.
 */
template <class Left, class Right>
  requires CodeStringOperands<Left, Right>
inline bool operator<(const Left &left, const Right &right) noexcept(noexcept(std::string_view(left)) &&
                                                                     noexcept(std::string_view(right))) {
  return std::string_view(left) < std::string_view(right);
}

/** @tparam Left Deduced left text type. @tparam Right Deduced right text type.
 * @param left Borrowed text. @param right Borrowed text. @return Whether left does not follow right lexically.
 */
template <class Left, class Right>
  requires CodeStringOperands<Left, Right>
inline bool operator<=(const Left &left, const Right &right) noexcept(noexcept(std::string_view(left)) &&
                                                                      noexcept(std::string_view(right))) {
  return std::string_view(left) <= std::string_view(right);
}

/** @tparam Left Deduced left text type. @tparam Right Deduced right text type.
 * @param left Borrowed text. @param right Borrowed text. @return Whether left follows right lexically.
 */
template <class Left, class Right>
  requires CodeStringOperands<Left, Right>
inline bool operator>(const Left &left, const Right &right) noexcept(noexcept(std::string_view(left)) &&
                                                                     noexcept(std::string_view(right))) {
  return std::string_view(left) > std::string_view(right);
}

/** @tparam Left Deduced left text type. @tparam Right Deduced right text type.
 * @param left Borrowed text. @param right Borrowed text. @return Whether left does not precede right lexically.
 */
template <class Left, class Right>
  requires CodeStringOperands<Left, Right>
inline bool operator>=(const Left &left, const Right &right) noexcept(noexcept(std::string_view(left)) &&
                                                                      noexcept(std::string_view(right))) {
  return std::string_view(left) >= std::string_view(right);
}

#if defined(_MSVC_STL_VERSION) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
/** @brief Concatenate through fallible wrapper construction, never std's rvalue Base move.
 * @param allocator Existing source-string allocator, independent of the current TLS scope.
 * @param left Borrowed left text. @param right Borrowed right text.
 * @return Fresh bounded string; Debug may require more transient credit than an in-place append.
 */
inline CodeString codeVendorConcat(const CodeString::allocator_type &allocator, std::string_view left,
                                   std::string_view right) {
  if (left.size() > std::numeric_limits<std::size_t>::max() - right.size()) {
    if (auto budget = currentCodeAllocationBudget())
      budget->fail(SourceError::PAGE_TOO_LARGE);
    throw std::bad_array_new_length{};
  }
  CodeString result(allocator);
  result.reserve(left.size() + right.size());
  if (!left.empty())
    result.append(left.data(), left.size());
  if (!right.empty())
    result.append(right.data(), right.size());
  return result;
}

/** @tparam Left Deduced left text type. @tparam Right Deduced right text type.
 * @param left Borrowed text. @param right Borrowed text. @return Fallible source-owned concatenation.
 */
template <class Left, class Right>
  requires CodeStringOperands<Left, Right>
CodeString operator+(const Left &left, const Right &right) {
  if constexpr (std::is_same_v<Left, CodeString>)
    return codeVendorConcat(left.get_allocator(), std::string_view(left), std::string_view(right));
  else
    return codeVendorConcat(right.get_allocator(), std::string_view(left), std::string_view(right));
}

/** @tparam String Actual CodeString type.
 * @param left Borrowed source string. @param right Appended byte. @return Fallible source-owned concatenation.
 */
template <class String>
  requires std::is_same_v<String, CodeString>
CodeString operator+(const String &left, char right) {
  return codeVendorConcat(left.get_allocator(), std::string_view(left), std::string_view(&right, 1));
}

/** @tparam String Actual CodeString type.
 * @param left Prepended byte. @param right Borrowed source string. @return Fallible source-owned concatenation.
 */
template <class String>
  requires std::is_same_v<String, CodeString>
CodeString operator+(char left, const String &right) {
  return codeVendorConcat(right.get_allocator(), std::string_view(&left, 1), std::string_view(right));
}
#endif

/** @brief Integer-to-CodeString conversion with a fixed stack buffer and no
 * transient string. */
template <class T>
  requires std::is_integral_v<T> && (!std::is_same_v<std::remove_cv_t<T>, bool>)
CodeString codeVendorToString(T value) {
  char buffer[32]{};
  const auto converted = std::to_chars(buffer, buffer + sizeof(buffer), value);
  if (converted.ec != std::errc{}) {
    if (auto budget = currentCodeAllocationBudget()) {
      budget->fail(SourceError::PAGE_TOO_LARGE);
    }
    throw std::bad_alloc{};
  }
  return CodeString(buffer, static_cast<std::size_t>(converted.ptr - buffer));
}

template <class T>
  requires std::is_same_v<std::remove_cv_t<T>, bool>
CodeString codeVendorToString(T value) {
  return value ? CodeString("1") : CodeString("0");
}

inline constexpr std::size_t MAX_VENDOR_ALLOCATION_ALIGNMENT = 64;

/** @brief Hidden prefix storing owning budget and original allocation metadata.
 */
struct alignas(MAX_VENDOR_ALLOCATION_ALIGNMENT) CodeVendorAllocationHeader {
  CodeVendorAllocationHeader(std::shared_ptr<CodeAllocationBudget> budget_,
                             void *base_, std::size_t bytes_,
                             std::size_t alignment_) noexcept
      : budget(std::move(budget_)), base(base_), bytes(bytes_),
        alignment(alignment_) {}
  std::shared_ptr<CodeAllocationBudget> budget;
  void *base{};
  std::size_t bytes{};
  std::size_t alignment{};
};

static_assert(sizeof(CodeVendorAllocationHeader) %
                  MAX_VENDOR_ALLOCATION_ALIGNMENT ==
              0);

/** @brief Allocates payload prefixed by the header from the active TLS lexical
 * budget. Throws bad_alloc with no unbudgeted fallback; rejects over-aligned
 * payloads explicitly.
 */
inline void *codeVendorAllocatePayload(std::size_t payloadBytes,
                                       std::size_t payloadAlignment) {
  if (payloadAlignment == 0 ||
      (payloadAlignment & (payloadAlignment - 1)) != 0 ||
      payloadAlignment > MAX_VENDOR_ALLOCATION_ALIGNMENT) {
    if (auto budget = currentCodeAllocationBudget()) {
      budget->fail(SourceError::PAGE_TOO_LARGE);
    }
    throw std::bad_alloc{};
  }
  auto budget = currentCodeAllocationBudget();
  if (!budget) {
    throw std::bad_alloc{};
  }
  constexpr auto HEADER_BYTES = sizeof(CodeVendorAllocationHeader);
  if (payloadBytes > std::numeric_limits<std::size_t>::max() - HEADER_BYTES) {
    budget->fail(SourceError::PAGE_TOO_LARGE);
    throw std::bad_array_new_length{};
  }
  const auto totalBytes = HEADER_BYTES + payloadBytes;
  auto storage =
      budget->allocate(totalBytes, alignof(CodeVendorAllocationHeader));
  if (!storage) {
    throw std::bad_alloc{};
  }
  auto *base = *storage;
  auto *header = std::construct_at(
      static_cast<CodeVendorAllocationHeader *>(base), std::move(budget), base,
      totalBytes, alignof(CodeVendorAllocationHeader));
  (void)header;
  return static_cast<std::byte *>(base) + HEADER_BYTES;
}

/** @brief Frees payload backing before releasing its budget ownership and
 * charge. */
inline void codeVendorDeallocatePayload(void *payload) noexcept {
  if (!payload) {
    return;
  }
  auto *header = reinterpret_cast<CodeVendorAllocationHeader *>(
      static_cast<std::byte *>(payload) - sizeof(CodeVendorAllocationHeader));
  void *base = header->base;
  const auto bytes = header->bytes;
  const auto alignment = header->alignment;
  auto budget = std::move(header->budget);
  std::destroy_at(header);
  if (budget) {
    budget->deallocate(base, bytes, alignment);
  }
}

template <class T, class... Args> T *codeVendorNewObject(Args &&...args) {
  static_assert(alignof(T) <= MAX_VENDOR_ALLOCATION_ALIGNMENT);
  auto *storage = codeVendorAllocatePayload(sizeof(T), alignof(T));
  try {
    return std::construct_at(static_cast<T *>(storage),
                             std::forward<Args>(args)...);
  } catch (...) {
    codeVendorDeallocatePayload(storage);
    throw;
  }
}

template <class T> void codeVendorDeleteObject(T *object) noexcept {
  if (!object) {
    return;
  }
  std::destroy_at(object);
  codeVendorDeallocatePayload(object);
}

template <class T> void codeVendorDeleteArray(T *pointer) noexcept {
  static_assert(std::is_trivially_destructible_v<T>);
  if (pointer) {
    codeVendorDeallocatePayload(pointer);
  }
}

template <class T> struct CodeArrayDeleter {
  void operator()(T *pointer) const noexcept { codeVendorDeleteArray(pointer); }
};

/** @brief Private-deleter unique_ptr array for released pointer ownership. */
template <class T> using CodeArray = std::unique_ptr<T[], CodeArrayDeleter<T>>;

template <class T> T *codeVendorAllocateArrayStorage(std::size_t count) {
  static_assert(sizeof(T) != 0);
  constexpr auto MAX_SIZE = std::numeric_limits<std::size_t>::max();
  if (count > (MAX_SIZE - sizeof(CodeVendorAllocationHeader)) / sizeof(T)) {
    if (auto budget = currentCodeAllocationBudget()) {
      budget->fail(SourceError::PAGE_TOO_LARGE);
    }
    throw std::bad_array_new_length{};
  }
  return static_cast<T *>(
      codeVendorAllocatePayload(count * sizeof(T), alignof(T)));
}

/** @brief Matches raw new T[count] default-initialization for audited trivial
 * elements. */
template <class T> T *codeVendorNewArray(std::size_t count) {
  static_assert(std::is_trivially_default_constructible_v<T> &&
                std::is_trivially_destructible_v<T>);
  return codeVendorAllocateArrayStorage<T>(count);
}

/** @brief RAII default-initialized array matching raw new T[count] semantics.
 * The payload is left uninitialized for audited trivial elements; a second
 * admitted allocation throwing cannot leak the first guard.
 */
template <class T> CodeArray<T> codeVendorMakeDefaultArray(std::size_t count) {
  return CodeArray<T>(codeVendorNewArray<T>(count));
}

/** @brief Value-initializes elements like std::make_unique<T[]>(count). */
template <class T> T *codeVendorNewArrayValue(std::size_t count) {
  static_assert(std::is_trivially_destructible_v<T>);
  auto *payload = codeVendorAllocateArrayStorage<T>(count);
  try {
    std::uninitialized_value_construct_n(payload, count);
  } catch (...) {
    codeVendorDeallocatePayload(payload);
    throw;
  }
  return payload;
}

template <class T> CodeArray<T> codeVendorMakeArray(std::size_t count) {
  return CodeArray<T>(codeVendorNewArrayValue<T>(count));
}

/** @brief Creates a pinned Lexilla lexer object under the active lexical scope.
 * Throws std::bad_alloc when no active CodeAllocationBudget exists or
 * allocation fails. Returns nullptr for an unknown module languageName. Aliases
 * are resolved by Portals metadata.
 */
Scintilla::ILexer5 *createVendorLexer(std::string_view name);
} // namespace portals::detail
