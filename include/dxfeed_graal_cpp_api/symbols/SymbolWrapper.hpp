// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../detail/Conf.hpp"

DXFCXX_DISABLE_MSC_WARNINGS_PUSH(4251)

#include "../api/osub/IndexedEventSubscriptionSymbol.hpp"
#include "../api/osub/TimeSeriesSubscriptionSymbol.hpp"
#include "../api/osub/WildcardSymbol.hpp"
#include "../event/candle/CandleSymbol.hpp"
#include "../detail/Concepts.hpp"
#include "./StringSymbol.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <ostream>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

/**
 * \addtogroup dxfcpp_symbols
 * @{
 */

DXFCPP_BEGIN_NAMESPACE

/**
 * A concept describing a symbol that can be wrapped.
 *
 * @tparam T Probable symbol type
 */
template <typename T>
concept ConvertibleToSymbolWrapper =
    ConvertibleToStringSymbol<std::decay_t<T>> || std::is_same_v<std::decay_t<T>, WildcardSymbol> ||
    std::is_same_v<std::decay_t<T>, IndexedEventSubscriptionSymbol> ||
    std::is_same_v<std::decay_t<T>, TimeSeriesSubscriptionSymbol> || std::is_same_v<std::decay_t<T>, CandleSymbol>;

/**
 * A concept that defines a collection of wrapped or wrapping symbols.
 *
 * @tparam Collection The collection type
 */
template <typename Collection>
concept ConvertibleToSymbolWrapperCollection =
    requires(Collection c) {
        std::begin(c);
        std::end(c);
    } &&
    (
        requires(Collection c) {
            { *std::begin(c) } -> ConvertibleTo<SymbolWrapper>;
        } ||
        requires(Collection c) {
            { *std::begin(c) } -> ConvertibleToSymbolWrapper;
        });

/**
 * A helper wrapper class needed to pass heterogeneous symbols using a container and convert them to internal Graal
 * representation.
 */
struct DXFCPP_EXPORT SymbolWrapper final {
    using DataType = typename std::variant<WildcardSymbol, StringSymbol, IndexedEventSubscriptionSymbol,
                                           TimeSeriesSubscriptionSymbol, CandleSymbol>;

    class DXFCPP_EXPORT SymbolListUtils final {
        static std::ptrdiff_t calculateGraalListSize(std::ptrdiff_t initSize) noexcept;
        static void *newGraalList(std::ptrdiff_t size);
        static bool setGraalListElement(void *graalList, std::ptrdiff_t elementIdx, void *element) noexcept;
        static bool freeGraalListElements(void *graalList, std::ptrdiff_t count);

        public:
        template <typename SymbolIt> static void *toGraalList(SymbolIt begin, SymbolIt end) {
            auto size = calculateGraalListSize(std::distance(begin, end));

            // Zero size is needed, for example, to clear the list of symbols.
            auto *list = newGraalList(size);

            if (!list || size == 0) {
                return list;
            }

            std::ptrdiff_t elementIdx = 0;
            bool needToFree = false;

            try {
                for (auto it = begin; it != end && elementIdx < size; it++, elementIdx++) {
                    if constexpr (requires { it->toGraal(); }) {
                        needToFree = setGraalListElement(list, elementIdx, it->toGraal()) == false;
                    } else if constexpr (std::is_convertible_v<decltype(*it), SymbolWrapper> ||
                                         dxfcpp::ConvertibleToSymbolWrapper<decltype(*it)>) {
                        needToFree = setGraalListElement(list, elementIdx, SymbolWrapper(*it).toGraal()) == false;
                    }

                    if (needToFree) {
                        break;
                    }
                }
            } catch (...) {
                // For example, a symbol that is not valid UTF-8: the symbols converted before are freed.
                freeGraalListElements(list, elementIdx);

                throw;
            }

            if (needToFree) {
                freeGraalListElements(list, elementIdx);

                return nullptr;
            }

            return list;
        }

        template <ConvertibleToSymbolWrapperCollection SymbolsCollection>
        static void *toGraalList(const SymbolsCollection &collection) {
            return SymbolListUtils::toGraalList(std::begin(collection), std::end(collection));
        }

        static void *toGraalList(std::initializer_list<SymbolWrapper> collection) {
            return SymbolListUtils::toGraalList(collection.begin(), collection.end());
        }

        static void freeGraalList(void *graalList);

        template <typename SymbolIt>
        static std::unique_ptr<void, decltype(&freeGraalList)> toGraalListUnique(SymbolIt begin, SymbolIt end) {
            return {toGraalList(begin, end), freeGraalList};
        }

        template <ConvertibleToSymbolWrapperCollection SymbolsCollection>
        static std::unique_ptr<void, decltype(&freeGraalList)> toGraalListUnique(const SymbolsCollection &collection) {
            return {toGraalList(collection), freeGraalList};
        }

        static std::unique_ptr<void, decltype(&freeGraalList)>
        toGraalListUnique(std::initializer_list<SymbolWrapper> collection);

        /**
         * Frees a list made by toGraalListInArenaUnique(): the arena of the list and the symbols that are not in it.
         *
         * @param graalList The list or nullptr.
         */
        static void freeGraalListInArena(void *graalList) noexcept;

        /**
         * Converts the symbols to the native list of the dxFeed Graal SDK, as toGraalListUnique() does, but the list, its
         * array and the string symbols (their structures and strings) take their memory from one arena: a few heap
         * operations per list instead of two per symbol. A string symbol is copied into the arena straight from the
         * element (`std::string`, `std::string_view`, a C string, StringSymbol or SymbolWrapper) without a copy into a
         * SymbolWrapper first. The other symbols (candle, wildcard, indexed event and time series subscription symbols)
         * are converted on the heap, as by toGraalListUnique(). The pointer frees the list with freeGraalListInArena().
         *
         * The iterators are walked once more after `std::distance`, as by toGraalListUnique(); an element is read
         * before the iterator moves to the next one.
         *
         * @tparam SymbolIt The iterator of the symbols.
         * @param begin The beginning of the symbols.
         * @param end The end of the symbols.
         * @return The list.
         * @throws InvalidArgumentException if a symbol is not valid UTF-8 or the conversion of a symbol returns null;
         * nothing is left allocated then.
         */
        template <typename SymbolIt>
        static std::unique_ptr<void, decltype(&freeGraalListInArena)> toGraalListInArenaUnique(SymbolIt begin,
                                                                                               SymbolIt end) {
            struct Range {
                SymbolIt it;
                bool started;
            };

            Range range{begin, false};

            // Called once per symbol by the library. The iterator moves on at the next call, so that the element read
            // (for example, the string of an input iterator) is still there while the library copies it.
            NextSymbolFunction next = [](void *state, SymbolWrapper &scratch) -> NextSymbol {
                auto &r = *static_cast<Range *>(state);

                if (r.started) {
                    ++r.it;
                } else {
                    r.started = true;
                }

                using Reference = decltype(*r.it);
                using Element = std::remove_cvref_t<Reference>;
                constexpr bool isLvalue = std::is_lvalue_reference_v<Reference>;
                // A string that does not own its characters may be used as it is even if it is not an lvalue.
                constexpr bool isView = std::is_same_v<Element, std::string_view> ||
                                        std::is_same_v<std::decay_t<Element>, const char *> ||
                                        std::is_same_v<std::decay_t<Element>, char *>;

                if constexpr (isLvalue && std::is_same_v<Element, SymbolWrapper>) {
                    return {NextSymbol::Kind::WRAPPER, {}, &*r.it, nullptr};
                } else if constexpr (isLvalue && std::is_same_v<Element, StringSymbol>) {
                    const std::string_view string = (*r.it).getData();

                    return {NextSymbol::Kind::STRING, string, nullptr, nullptr};
                } else if constexpr ((isLvalue || isView) && std::is_convertible_v<Reference, std::string_view>) {
                    // Copy-initialization: a C string (a char array too) up to its NUL, as StringSymbol takes it.
                    const std::string_view string = *r.it;

                    return {NextSymbol::Kind::STRING, string, nullptr, nullptr};
                } else if constexpr (std::is_same_v<Element, SymbolWrapper> || std::is_same_v<Element, StringSymbol> ||
                                     ConvertibleToStringSymbol<Element>) {
                    // A temporary: kept in the scratch wrapper of the library until the symbol is copied.
                    scratch = SymbolWrapper(*r.it);

                    return {NextSymbol::Kind::WRAPPER, {}, &scratch, nullptr};
                } else if constexpr (requires { (*r.it).toGraal(); }) {
                    // A candle, wildcard, indexed event or time series subscription symbol: on the heap, as by
                    // toGraalListUnique(), without a copy into a SymbolWrapper.
                    return {NextSymbol::Kind::GRAAL, {}, nullptr, (*r.it).toGraal()};
                } else {
                    scratch = SymbolWrapper(*r.it);

                    return {NextSymbol::Kind::WRAPPER, {}, &scratch, nullptr};
                }
            };

            return {newGraalListInArena(calculateGraalListSize(std::distance(begin, end)), next, &range),
                    freeGraalListInArena};
        }

        static std::vector<SymbolWrapper> fromGraalList(void *graalList);

        private:
        // One symbol of a list for newGraalListInArena(): a string, a wrapped symbol, or a symbol converted already.
        struct NextSymbol {
            enum class Kind : std::uint8_t { STRING, WRAPPER, GRAAL };

            Kind kind;
            std::string_view string;
            const SymbolWrapper *wrapper;
            void *graal;
        };

        using NextSymbolFunction = NextSymbol (*)(void *state, SymbolWrapper &scratch);

        static void *newGraalListInArena(std::ptrdiff_t size, NextSymbolFunction next, void *state);
    };

    private:
    DataType data_;

    public:
    SymbolWrapper(const SymbolWrapper &) noexcept;
    SymbolWrapper(SymbolWrapper &&) noexcept;
    SymbolWrapper &operator=(const SymbolWrapper &) noexcept;
    SymbolWrapper &operator=(SymbolWrapper &&) noexcept;
    SymbolWrapper() noexcept;
    ~SymbolWrapper() noexcept;

    /**
     * Constructor for any wrapped symbol.
     * Must be implicit to wrap symbols passed to collection or container
     *
     * @tparam Symbol The symbol type
     * @param symbol The symbol
     */
    template <ConvertibleToStringSymbol Symbol>
    SymbolWrapper(Symbol &&symbol) noexcept : SymbolWrapper(StringSymbol(std::forward<Symbol>(symbol))) {
    }

    /**
     * Constructor for any wrapped string symbol.
     * Must be implicit to wrap symbols passed to collection or container
     *
     * @param stringSymbol The wrapped string (std::string, std::string_view, const char*) symbol
     */
    SymbolWrapper(const StringSymbol &stringSymbol) noexcept;

    /**
     * Constructor for any wrapped wildcard (*) symbol.
     *
     * @param wildcardSymbol The wrapped wildcard symbol
     */
    SymbolWrapper(const WildcardSymbol &wildcardSymbol) noexcept;

    /**
     * Constructor for IndexedEventSubscriptionSymbol.
     *
     * @param indexedEventSubscriptionSymbol The IndexedEventSubscriptionSymbol
     */
    SymbolWrapper(const IndexedEventSubscriptionSymbol &indexedEventSubscriptionSymbol) noexcept;

    /**
     * Constructor for TimeSeriesSubscriptionSymbol.
     *
     * @param timeSeriesSubscriptionSymbol The TimeSeriesSubscriptionSymbol
     */
    SymbolWrapper(const TimeSeriesSubscriptionSymbol &timeSeriesSubscriptionSymbol) noexcept;

    /**
     * Constructor for CandleSymbol.
     *
     * @param candleSymbol The CandleSymbol
     */
    SymbolWrapper(const CandleSymbol &candleSymbol) noexcept;

    /**
     * Releases the memory occupied by the dxFeed Graal SDK structure (recursively if necessary).
     *
     * @param graalNative The pointer to the dxFeed Graal SDK structure.
     * @throws InvalidArgumentException
     */
    static void freeGraal(void *graalNative);

    /**
     * Creates an object of the current type and fills it with data from the dxFeed Graal SDK structure.
     *
     * @param graalNative The pointer to the dxFeed Graal SDK structure.
     * @return The object of the current type.
     * @throws InvalidArgumentException
     * @throws RuntimeException if symbol type is unknown
     */
    static SymbolWrapper fromGraal(void *graalNative);

    /**
     * Allocates memory for the dxFeed Graal SDK structure (recursively if necessary).
     * Fills the dxFeed Graal SDK structure's fields by the data of the current entity (recursively if necessary).
     * Returns the pointer to the filled structure.
     *
     * @return The pointer to the filled dxFeed Graal SDK structure
     * @throws InvalidArgumentException if a string of the symbol is not valid UTF-8.
     */
    void *toGraal() const;

    /**
     * Allocates memory for the dxFeed Graal SDK structure (recursively if necessary).
     * Fills the dxFeed Graal SDK structure's fields by the data of the current entity (recursively if necessary).
     * Returns the pointer to the filled structure.
     *
     * @return The smart unique pointer to the filled dxFeed Graal SDK structure
     * @throws InvalidArgumentException if a string of the symbol is not valid UTF-8.
     */
    std::unique_ptr<void, decltype(&SymbolWrapper::freeGraal)> toGraalUnique() const;

    /**
     * Returns a string representation of the current object.
     *
     * @return a string representation
     */
    std::string toString() const;

    /**
     * Returns a string representation of the underlying object.
     *
     * @return a string representation of the underlying object.
     */
    std::string toStringUnderlying() const;

    /**
     * @return `true` if current SymbolWrapper holds a StringSymbol.
     */
    bool isStringSymbol() const noexcept;

    /**
     * @return String representation of StringSymbol or an empty string.
     */
    std::string asStringSymbol() const noexcept;

    /**
     * @return `true` if current SymbolWrapper holds a WildcardSymbol.
     */
    bool isWildcardSymbol() const noexcept;

    /**
     * @return WildcardSymbol (optional) or std::nullopt if current SymbolWrapper doesn't hold WildcardSymbol.
     */
    std::optional<WildcardSymbol> asWildcardSymbol() const noexcept;

    /**
     * @return `true` if current SymbolWrapper holds a IndexedEventSubscriptionSymbol.
     */
    bool isIndexedEventSubscriptionSymbol() const noexcept;

    /**
     * @return IndexedEventSubscriptionSymbol (optional) or std::nullopt if current SymbolWrapper doesn't hold
     * IndexedEventSubscriptionSymbol.
     */
    std::optional<IndexedEventSubscriptionSymbol> asIndexedEventSubscriptionSymbol() const noexcept;

    /**
     * @return `true` if current SymbolWrapper holds a TimeSeriesSubscriptionSymbol.
     */
    bool isTimeSeriesSubscriptionSymbol() const noexcept;

    /**
     * @return TimeSeriesSubscriptionSymbol (optional) or std::nullopt if current SymbolWrapper doesn't hold
     * TimeSeriesSubscriptionSymbol.
     */
    std::optional<TimeSeriesSubscriptionSymbol> asTimeSeriesSubscriptionSymbol() const noexcept;

    /**
     * @return `true` if current SymbolWrapper holds a CandleSymbol.
     */
    bool isCandleSymbol() const noexcept;

    /**
     * @return CandleSymbol (optional) or std::nullopt if the current SymbolWrapper doesn't hold
     * CandleSymbol.
     */
    std::optional<CandleSymbol> asCandleSymbol() const noexcept;

    /**
     * @return The internal data.
     */
    const DataType &getData() const noexcept;

    bool operator==(const SymbolWrapper &symbolWrapper) const;

    bool operator<(const SymbolWrapper &symbolWrapper) const;

    using GraalPtr = std::unique_ptr<void, decltype(&SymbolWrapper::freeGraal)>;

    friend std::ostream &operator<<(std::ostream &os, const SymbolWrapper &symbolWrapper) {
        return os << symbolWrapper.toStringUnderlying();
    }
};

inline namespace literals {

/**
 * String literal that helps to construct SymbolWrapper from a char array.
 *
 * @param string The char array
 * @param length Tha char array's length
 * @return Wrapped string view built on char array
 */
inline SymbolWrapper operator""_sw(const char *string, size_t length) noexcept {
    return {std::string_view{string, length}};
}

} // namespace literals

DXFCPP_END_NAMESPACE

/// @}

template <> struct std::hash<dxfcpp::SymbolWrapper> {
    std::size_t operator()(const dxfcpp::SymbolWrapper &symbolWrapper) const noexcept {
        return std::hash<dxfcpp::SymbolWrapper::DataType>{}(symbolWrapper.getData());
    }
};

DXFCXX_DISABLE_MSC_WARNINGS_POP()
