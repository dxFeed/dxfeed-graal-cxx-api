// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "../../include/dxfeed_graal_cpp_api/symbols/SymbolWrapper.hpp"
#include "../../include/dxfeed_graal_cpp_api/exceptions/InvalidArgumentException.hpp"
#include "../internal/utils/debug/Debug.hpp"
#include "../internal/utils/GraalArena.hpp"
#include "../internal/utils/StringUtils.hpp"
#include "../internal/Common.hpp"

#include <algorithm>
#include <cstddef>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>

#include <dxfg_v4_api.h>
#include <fmt/format.h>

DXFCPP_BEGIN_NAMESPACE

std::ptrdiff_t SymbolWrapper::SymbolListUtils::calculateGraalListSize(std::ptrdiff_t initSize) noexcept {
    return GraalListUtils<dxfg_v4_symbol_list, SymbolWrapper>::calculateSize(initSize);
}

void *SymbolWrapper::SymbolListUtils::newGraalList(std::ptrdiff_t size) {
    return GraalListUtils<dxfg_v4_symbol_list, SymbolWrapper>::newList(size);
}

bool SymbolWrapper::SymbolListUtils::setGraalListElement(void *graalList, std::ptrdiff_t elementIdx,
                                                         void *element) noexcept {
    return GraalListUtils<dxfg_v4_symbol_list, SymbolWrapper>::setElement(graalList, elementIdx, element);
}

bool SymbolWrapper::SymbolListUtils::freeGraalListElements(void *graalList, std::ptrdiff_t count) {
    return GraalListUtils<dxfg_v4_symbol_list, SymbolWrapper>::freeElements(graalList, count);
}

void SymbolWrapper::SymbolListUtils::freeGraalList(void *graalList) {
    GraalListUtils<dxfg_v4_symbol_list, SymbolWrapper>::freeList(graalList);
}

std::unique_ptr<void, decltype(&SymbolWrapper::SymbolListUtils::freeGraalList)>
SymbolWrapper::SymbolListUtils::toGraalListUnique(std::initializer_list<SymbolWrapper> collection) {
    return {toGraalList(collection), freeGraalList};
}

std::vector<SymbolWrapper> SymbolWrapper::SymbolListUtils::fromGraalList(void *graalList) {
    return GraalListUtils<dxfg_v4_symbol_list, SymbolWrapper>::fromList(graalList);
}

namespace {

// The list of an arena with the arena before it, so that freeGraalListInArena() finds the arena by the list.
// `outside` marks the symbols converted on the heap (a byte per symbol), or is nullptr when all are in the arena: the
// list is freed without a look at each symbol (GraalArena::owns() walks the blocks, a million symbols take hundreds).
struct ArenaSymbolList {
    GraalArena *arena;
    unsigned char *outside;
    dxfg_v4_symbol_list list;
};

static_assert(std::is_standard_layout_v<ArenaSymbolList>);

// The first block holds the list, its array and this many bytes per symbol: a string symbol of up to 15 characters fits.
constexpr std::size_t FIRST_BLOCK_BYTES_PER_SYMBOL = 32;
constexpr std::size_t FIRST_BLOCK_MIN_CAPACITY = 1024;

ArenaSymbolList *arenaSymbolListOf(void *graalList) noexcept {
    return reinterpret_cast<ArenaSymbolList *>(static_cast<unsigned char *>(graalList) -
                                               offsetof(ArenaSymbolList, list));
}

// The string symbol, its structure and its characters, in the arena. The string is checked before anything is allocated.
dxfg_v4_symbol_t *newStringSymbolInArena(GraalArena *arena, std::string_view symbol) {
    const GraalArena::Scope scope(arena);
    auto *chars = createCString(symbol, "StringSymbol(symbol)");
    auto *graalSymbol = new (arena->allocate(sizeof(dxfg_v4_string_symbol_t), alignof(dxfg_v4_string_symbol_t)))
        dxfg_v4_string_symbol_t{{STRING}, chars};

    return &graalSymbol->supper;
}

// The symbols whose conversion did not take its memory from the arena are freed on their own.
void freeSymbolsOutsideArena(const unsigned char *outside, dxfg_v4_symbol_t *const *elements,
                             std::size_t count) noexcept {
    if (outside == nullptr) {
        return;
    }

    for (std::size_t i = 0; i < count; i++) {
        if (outside[i] != 0 && elements[i] != nullptr) {
            try {
                SymbolWrapper::freeGraal(elements[i]);
            } catch (...) {
                // Nothing else can be done with it.
            }
        }
    }
}

} // namespace

void *SymbolWrapper::SymbolListUtils::newGraalListInArena(std::ptrdiff_t size, NextSymbolFunction next, void *state) {
    using SizeType = decltype(dxfg_v4_symbol_list::size);
    using ElementType = dxfg_v4_symbol_t;

    const auto count = static_cast<std::size_t>(std::max<std::ptrdiff_t>(size, 0));
    const auto capacity =
        std::clamp(sizeof(ArenaSymbolList) + count * (sizeof(ElementType *) + FIRST_BLOCK_BYTES_PER_SYMBOL),
                   FIRST_BLOCK_MIN_CAPACITY, GraalArena::BLOCK_CAPACITY);
    auto *arena = GraalArena::create(capacity);
    ElementType **elements = nullptr;
    unsigned char *outside = nullptr;
    std::size_t converted = 0;

    try {
        auto *arenaList = new (arena->allocate(sizeof(ArenaSymbolList), alignof(ArenaSymbolList)))
            ArenaSymbolList{arena, nullptr, {static_cast<SizeType>(count), nullptr}};

        // Zero size is needed, for example, to clear the list of symbols.
        if (count == 0) {
            return &arenaList->list;
        }

        elements = static_cast<ElementType **>(arena->allocate(count * sizeof(ElementType *), alignof(ElementType *)));
        std::fill_n(elements, count, nullptr);
        arenaList->list.elements = elements;

        // The elements and the symbols that are not strings are converted on the heap, even if a scope of another
        // arena is open.
        const GraalArena::Scope heap(nullptr);
        SymbolWrapper scratch{};

        for (; converted < count; converted++) {
            const auto symbol = next(state, scratch);
            ElementType *element = nullptr;
            bool onHeap = false;

            switch (symbol.kind) {
            case NextSymbol::Kind::STRING:
                element = newStringSymbolInArena(arena, symbol.string);

                break;

            case NextSymbol::Kind::WRAPPER:
                if (const auto *stringSymbol = std::get_if<StringSymbol>(&symbol.wrapper->getData())) {
                    element = newStringSymbolInArena(arena, stringSymbol->getData());
                } else {
                    element = static_cast<ElementType *>(symbol.wrapper->toGraal());
                    onHeap = true;
                }

                break;

            case NextSymbol::Kind::GRAAL:
                element = static_cast<ElementType *>(symbol.graal);
                onHeap = true;

                break;
            }

            if (element == nullptr) {
                throw InvalidArgumentException("Unable to convert the symbol " + std::to_string(converted) +
                                               " of the list: the conversion returned null");
            }

            if (onHeap) {
                if (outside == nullptr) {
                    // The marks of the symbols on the heap, made at the first of them. If this throws, the symbol is
                    // not in the list yet: it is freed here.
                    try {
                        outside = static_cast<unsigned char *>(arena->allocate(count, 1));
                    } catch (...) {
                        SymbolWrapper::freeGraal(element);

                        throw;
                    }

                    std::fill_n(outside, count, static_cast<unsigned char>(0));
                    arenaList->outside = outside;
                }

                outside[converted] = 1;
            }

            elements[converted] = element;
        }

        return &arenaList->list;
    } catch (...) {
        if (elements != nullptr) {
            freeSymbolsOutsideArena(outside, elements, converted);
        }

        GraalArena::destroy(arena);

        throw;
    }
}

void SymbolWrapper::SymbolListUtils::freeGraalListInArena(void *graalList) noexcept {
    if (graalList == nullptr) {
        return;
    }

    const auto *arenaList = arenaSymbolListOf(graalList);
    auto *arena = arenaList->arena;

    if (arenaList->list.size > 0 && arenaList->list.elements != nullptr) {
        freeSymbolsOutsideArena(arenaList->outside, arenaList->list.elements,
                                static_cast<std::size_t>(arenaList->list.size));
    }

    GraalArena::destroy(arena);
}

SymbolWrapper::SymbolWrapper(const SymbolWrapper &) noexcept = default;
SymbolWrapper::SymbolWrapper(SymbolWrapper &&) noexcept = default;
// The bad_variant_access of the visit of a valueless variant: data_ never is one, it is set only by noexcept functions,
// where a throwing copy terminates.
SymbolWrapper &SymbolWrapper::operator=(const SymbolWrapper &) noexcept = default; // NOLINT(bugprone-exception-escape)
SymbolWrapper &SymbolWrapper::operator=(SymbolWrapper &&) noexcept = default;      // NOLINT(bugprone-exception-escape)
SymbolWrapper::SymbolWrapper() noexcept {
}
SymbolWrapper::~SymbolWrapper() noexcept {
}

SymbolWrapper::SymbolWrapper(const StringSymbol &stringSymbol) noexcept : data_{stringSymbol} {
    if constexpr (Debugger::isDebug) {
        Debugger::debug("SymbolWrapper(stringSymbol = " + toStringAny(stringSymbol) + ")");
    }
}

SymbolWrapper::SymbolWrapper(const WildcardSymbol &wildcardSymbol) noexcept : data_{wildcardSymbol} {
    if constexpr (Debugger::isDebug) {
        Debugger::debug("SymbolWrapper(wildcardSymbol = " + toStringAny(wildcardSymbol) + ")");
    }
}

SymbolWrapper::SymbolWrapper(const IndexedEventSubscriptionSymbol &indexedEventSubscriptionSymbol) noexcept
    : data_{indexedEventSubscriptionSymbol} {
    if constexpr (Debugger::isDebug) {
        Debugger::debug(
            "SymbolWrapper(indexedEventSubscriptionSymbol = " + toStringAny(indexedEventSubscriptionSymbol) + ")");
    }
}

SymbolWrapper::SymbolWrapper(const TimeSeriesSubscriptionSymbol &timeSeriesSubscriptionSymbol) noexcept
    : data_{timeSeriesSubscriptionSymbol} {
    if constexpr (Debugger::isDebug) {
        Debugger::debug("SymbolWrapper(timeSeriesSubscriptionSymbol = " + toStringAny(timeSeriesSubscriptionSymbol) +
                        ")");
    }
}

SymbolWrapper::SymbolWrapper(const CandleSymbol &candleSymbol) noexcept : data_{candleSymbol} {
    if constexpr (Debugger::isDebug) {
        Debugger::debug("SymbolWrapper(candleSymbol = " + toStringAny(candleSymbol) + ")");
    }
}

// Doxygen does not match an explicit instantiation to the declaration of the template and would warn on it.
/// @cond
template void *SymbolWrapper::SymbolListUtils::toGraalList<SymbolWrapper const *>(SymbolWrapper const *,
                                                                                  SymbolWrapper const *);
/// @endcond

void SymbolWrapper::freeGraal(void *graalNative) {
    if constexpr (Debugger::isDebug) {
        // ReSharper disable once CppDFAUnreachableCode
        Debugger::debug("SymbolWrapper::SymbolListUtils::freeGraal(graalNative = " + toStringAny(graalNative) + ")");
    }

    if (graalNative == nullptr) {
        return;
    }

    switch (static_cast<dxfg_v4_symbol_t *>(graalNative)->type) {
    case STRING:
        StringSymbol::freeGraal(graalNative);

        break;

    case CANDLE:
        CandleSymbol::freeGraal(graalNative);

        break;

    case WILDCARD:
        WildcardSymbol::freeGraal(graalNative);

        break;

    case INDEXED_EVENT_SUBSCRIPTION:
        IndexedEventSubscriptionSymbol::freeGraal(graalNative);

        break;

    case TIME_SERIES_SUBSCRIPTION:
        TimeSeriesSubscriptionSymbol::freeGraal(graalNative);

        break;
    }
}

SymbolWrapper SymbolWrapper::fromGraal(void *graalNative) {
    if constexpr (Debugger::isDebug) {
        // ReSharper disable once CppDFAUnreachableCode
        Debugger::debug("SymbolWrapper::fromGraal(graalNative = " + toStringAny(graalNative) + ")");
    }

    if (graalNative == nullptr) {
        throw InvalidArgumentException("Unable to create SymbolWrapper. The `graalNative` parameter is nullptr");
    }

    switch (static_cast<dxfg_v4_symbol_t *>(graalNative)->type) {
    case STRING:
        return StringSymbol::fromGraal(graalNative);

    case CANDLE:
        return CandleSymbol::fromGraal(graalNative);

    case WILDCARD:
        return WildcardSymbol::fromGraal(graalNative);

    case INDEXED_EVENT_SUBSCRIPTION:
        return IndexedEventSubscriptionSymbol::fromGraal(graalNative);

    case TIME_SERIES_SUBSCRIPTION:
        return TimeSeriesSubscriptionSymbol::fromGraal(graalNative);

    default:
        throw RuntimeException(fmt::format("Unable to create SymbolWrapper. Unknown symbol type: {}",
                                           static_cast<int>(static_cast<dxfg_v4_symbol_t *>(graalNative)->type)));
    }
}

void *SymbolWrapper::toGraal() const {
    if constexpr (Debugger::isDebug) {
        Debugger::debug("SymbolWrapper::toGraal()");
    }

    return std::visit(
        [](const auto &symbol) {
            return symbol.toGraal();
        },
        data_);
}

std::unique_ptr<void, decltype(&SymbolWrapper::freeGraal)> SymbolWrapper::toGraalUnique() const {
    return {toGraal(), SymbolWrapper::freeGraal};
}

std::string SymbolWrapper::toString() const {
    return "SymbolWrapper{" +
           std::visit(
               [](const auto &symbol) {
                   return toStringAny(symbol);
               },
               data_) +
           "}";
}

std::string SymbolWrapper::toStringUnderlying() const {
    return std::visit(
        [](const auto &symbol) {
            return toStringAny(symbol);
        },
        data_);
}

bool SymbolWrapper::isStringSymbol() const noexcept {
    return std::holds_alternative<StringSymbol>(data_);
}

std::string SymbolWrapper::asStringSymbol() const noexcept {
    const auto *stringSymbol = std::get_if<StringSymbol>(&data_);

    return stringSymbol ? stringSymbol->getData() : String::EMPTY;
}

bool SymbolWrapper::isWildcardSymbol() const noexcept {
    return std::holds_alternative<WildcardSymbol>(data_);
}

std::optional<WildcardSymbol> SymbolWrapper::asWildcardSymbol() const noexcept {
    return isWildcardSymbol() ? std::make_optional(WildcardSymbol::ALL) : std::nullopt;
}

bool SymbolWrapper::isIndexedEventSubscriptionSymbol() const noexcept {
    return std::holds_alternative<IndexedEventSubscriptionSymbol>(data_);
}

std::optional<IndexedEventSubscriptionSymbol> SymbolWrapper::asIndexedEventSubscriptionSymbol() const noexcept {
    const auto *value = std::get_if<IndexedEventSubscriptionSymbol>(&data_);

    return value ? std::make_optional<IndexedEventSubscriptionSymbol>(*value) : std::nullopt;
}

bool SymbolWrapper::isTimeSeriesSubscriptionSymbol() const noexcept {
    return std::holds_alternative<TimeSeriesSubscriptionSymbol>(data_);
}

std::optional<TimeSeriesSubscriptionSymbol> SymbolWrapper::asTimeSeriesSubscriptionSymbol() const noexcept {
    const auto *value = std::get_if<TimeSeriesSubscriptionSymbol>(&data_);

    return value ? std::make_optional<TimeSeriesSubscriptionSymbol>(*value) : std::nullopt;
}

bool SymbolWrapper::isCandleSymbol() const noexcept {
    return std::holds_alternative<CandleSymbol>(data_);
}

std::optional<CandleSymbol> SymbolWrapper::asCandleSymbol() const noexcept {
    const auto *value = std::get_if<CandleSymbol>(&data_);

    return value ? std::make_optional<CandleSymbol>(*value) : std::nullopt;
}

const SymbolWrapper::DataType &SymbolWrapper::getData() const noexcept {
    return data_;
}

bool SymbolWrapper::operator==(const SymbolWrapper &symbolWrapper) const {
    return getData() == symbolWrapper.getData();
}

bool SymbolWrapper::operator<(const SymbolWrapper &symbolWrapper) const {
    return getData() < symbolWrapper.getData();
}

DXFCPP_END_NAMESPACE
