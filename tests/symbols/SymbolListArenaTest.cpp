// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The native list of symbols in one arena (SymbolWrapper::SymbolListUtils::toGraalListInArenaUnique) against the list
// of separate allocations (toGraalListUnique). A leak of a list or a symbol is reported by LeakSanitizer in the sanitizer
// builds.

#include <doctest.h>
#include <dxfeed_graal_cpp_api/api.hpp>

#include "../../src/internal/utils/GraalArena.hpp"

#include <dxfg_v4_api.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

using namespace dxfcpp;
using namespace std::literals;

namespace {

using SymbolListUtils = SymbolWrapper::SymbolListUtils;

std::vector<SymbolWrapper> mixedSymbols() {
    return {
        "AAPL"s,
        ".AAPL261218C150.5"s, // longer than the small string buffer
        ""s,
        "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82"s, // Привет
        CandleSymbol::valueOf("AAPL{=d}"),
        WildcardSymbol::ALL,
        IndexedEventSubscriptionSymbol("IBM"s, IndexedEventSource(7, "NTV")),
        TimeSeriesSubscriptionSymbol("MSFT"s, 1000),
    };
}

template <typename It> std::vector<SymbolWrapper> viaHeap(It begin, It end) {
    const auto list = SymbolListUtils::toGraalListUnique(begin, end);

    return SymbolListUtils::fromGraalList(list.get());
}

template <typename It> std::vector<SymbolWrapper> viaArena(It begin, It end) {
    const auto list = SymbolListUtils::toGraalListInArenaUnique(begin, end);

    REQUIRE(list != nullptr);
    CHECK(static_cast<dxfg_v4_symbol_list *>(list.get())->size ==
          static_cast<std::int32_t>(std::distance(begin, end)));

    return SymbolListUtils::fromGraalList(list.get());
}

std::vector<SymbolWrapper> wrap(const std::vector<std::string> &strings) {
    return {strings.begin(), strings.end()};
}

// A forward iterator whose element lives in the iterator itself and changes when the iterator moves on.
class StashingIterator {
    int index_{};
    std::string current_;

    public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = std::string;
    using difference_type = std::ptrdiff_t;
    using pointer = const std::string *;
    using reference = const std::string &;

    StashingIterator() = default;

    explicit StashingIterator(int index) : index_(index), current_(nameOf(index)) {
    }

    static std::string nameOf(int index) {
        return "STASHED_SYMBOL_" + std::to_string(index); // longer than the small string buffer
    }

    reference operator*() const {
        return current_;
    }

    pointer operator->() const {
        return &current_;
    }

    StashingIterator &operator++() {
        current_ = nameOf(++index_);

        return *this;
    }

    StashingIterator operator++(int) {
        auto copy = *this;

        ++*this;

        return copy;
    }

    bool operator==(const StashingIterator &other) const {
        return index_ == other.index_;
    }
};

// Converts a list of its own inside its conversion, as a symbol of a user may do.
struct NestedConversion {
    void *toGraal() const {
        const std::vector<std::string> inner{"INNER_A", "INNER_B"};

        CHECK(GraalArena::current() == nullptr);

        const auto list = SymbolListUtils::toGraalListInArenaUnique(inner.begin(), inner.end());

        CHECK(SymbolListUtils::fromGraalList(list.get()) == wrap(inner));

        return SymbolWrapper("NESTED"s).toGraal();
    }
};

struct NullConversion {
    void *toGraal() const {
        return nullptr;
    }
};

} // namespace

TEST_CASE("SymbolListUtils: the list in an arena holds the same symbols as the list of separate allocations") {
    const auto symbols = mixedSymbols();

    CHECK(viaArena(symbols.begin(), symbols.end()) == symbols);
    CHECK(viaArena(symbols.begin(), symbols.end()) == viaHeap(symbols.begin(), symbols.end()));
}

TEST_CASE("SymbolListUtils: the list in an arena takes strings, string views, C strings and symbols") {
    const std::vector<std::string> strings{"AAPL", "IBM", ".AAPL261218C150.5", ""};
    const auto expected = wrap(strings);

    std::vector<std::string_view> views(strings.begin(), strings.end());
    std::vector<const char *> cStrings;
    std::vector<StringSymbol> stringSymbols;

    for (const auto &string : strings) {
        cStrings.push_back(string.c_str());
        stringSymbols.emplace_back(string);
    }

    const char chars[][8] = {"AAPL", "IBM"};

    CHECK(viaArena(strings.begin(), strings.end()) == expected);
    CHECK(viaArena(views.begin(), views.end()) == expected);
    CHECK(viaArena(cStrings.begin(), cStrings.end()) == expected);
    CHECK(viaArena(stringSymbols.begin(), stringSymbols.end()) == expected);
    CHECK(viaArena(std::begin(chars), std::end(chars)) == wrap({"AAPL", "IBM"}));

    const std::vector<CandleSymbol> candles{CandleSymbol::valueOf("AAPL{=d}"), CandleSymbol::valueOf("IBM{=1m}")};

    CHECK(viaArena(candles.begin(), candles.end()) == viaHeap(candles.begin(), candles.end()));
}

TEST_CASE("SymbolListUtils: an element of the list in an arena is read before the iterator moves on") {
    const auto stashed = viaArena(StashingIterator(0), StashingIterator(3));

    CHECK(stashed == wrap({StashingIterator::nameOf(0), StashingIterator::nameOf(1), StashingIterator::nameOf(2)}));
    CHECK(stashed == viaHeap(StashingIterator(0), StashingIterator(3)));

    // Temporaries: the strings and the symbols made by the iterator.
    auto names = std::views::iota(0, 3) | std::views::transform([](int i) {
                     return "TEMPORARY_SYMBOL_" + std::to_string(i);
                 });
    auto wrappers = std::views::iota(0, 3) | std::views::transform([](int i) {
                        return SymbolWrapper("TEMPORARY_SYMBOL_" + std::to_string(i));
                    });
    const auto expected = wrap({"TEMPORARY_SYMBOL_0", "TEMPORARY_SYMBOL_1", "TEMPORARY_SYMBOL_2"});

    CHECK(viaArena(names.begin(), names.end()) == expected);
    CHECK(viaArena(wrappers.begin(), wrappers.end()) == expected);

    // String views made by the iterator over strings that live on.
    const std::vector<std::string> strings{"TEMPORARY_SYMBOL_0", "TEMPORARY_SYMBOL_1", "TEMPORARY_SYMBOL_2"};
    auto views = strings | std::views::transform([](const std::string &string) {
                     return std::string_view(string);
                 });

    CHECK(viaArena(views.begin(), views.end()) == expected);
}

TEST_CASE("SymbolListUtils: the list in an arena copies the bytes of a string as the list of separate allocations") {
    const std::vector<std::string> strings{"A\0B"s, "\0"s};
    const char chars[][8] = {"AA\0BB", "C"};

    CHECK(viaArena(strings.begin(), strings.end()) == viaHeap(strings.begin(), strings.end()));
    CHECK(viaArena(std::begin(chars), std::end(chars)) == viaHeap(std::begin(chars), std::end(chars)));
}

TEST_CASE("SymbolListUtils: an empty list in an arena") {
    const std::vector<std::string> symbols{};
    const auto list = SymbolListUtils::toGraalListInArenaUnique(symbols.begin(), symbols.end());

    REQUIRE(list != nullptr);
    CHECK(static_cast<dxfg_v4_symbol_list *>(list.get())->size == 0);
    CHECK(SymbolListUtils::fromGraalList(list.get()).empty());

    SymbolListUtils::freeGraalListInArena(nullptr);
}

TEST_CASE("SymbolListUtils: a list in an arena larger than a block, and a symbol larger than a block") {
    std::vector<std::string> symbols;

    for (int i = 0; i < 20000; i++) {
        symbols.push_back(".OPTION" + std::to_string(i) + "C150");
    }

    symbols.push_back(std::string(3 * GraalArena::BLOCK_CAPACITY, 'y'));

    CHECK(viaArena(symbols.begin(), symbols.end()) == wrap(symbols));
}

TEST_CASE("SymbolListUtils: a list in an arena whose conversion throws leaves nothing allocated") {
    auto symbols = mixedSymbols();

    symbols.emplace_back("x\xFF"s);

    CHECK_THROWS_WITH_AS(SymbolListUtils::toGraalListInArenaUnique(symbols.begin(), symbols.end()),
                         "StringSymbol(symbol): invalid UTF-8 at byte 1: 0xFF", InvalidArgumentException);

    // A symbol on the heap converted before the one that throws is freed too; the candle throws itself.
    const std::vector<SymbolWrapper> badCandle{CandleSymbol::valueOf("AAPL{=d}"), "IBM"s,
                                               CandleSymbol::valueOf("AAPL\xFF")};

    CHECK_THROWS_WITH_AS(SymbolListUtils::toGraalListInArenaUnique(badCandle.begin(), badCandle.end()),
                         "CandleSymbol(symbol): invalid UTF-8 at byte 4: 0xFF", InvalidArgumentException);

    const std::vector<std::string> strings{"AAPL", "\xE2\x82"};

    CHECK_THROWS_WITH_AS(SymbolListUtils::toGraalListInArenaUnique(strings.begin(), strings.end()),
                         "StringSymbol(symbol): invalid UTF-8 at byte 0: 0xE2 0x82", InvalidArgumentException);
    CHECK(GraalArena::current() == nullptr);
}

TEST_CASE("SymbolListUtils: a symbol type of its own in a list in an arena") {
    const std::vector<NestedConversion> nested(2);
    const auto list = SymbolListUtils::toGraalListInArenaUnique(nested.begin(), nested.end());

    CHECK(SymbolListUtils::fromGraalList(list.get()) == wrap({"NESTED", "NESTED"}));
    CHECK(GraalArena::current() == nullptr);

    const std::vector<NullConversion> nulls(2);

    CHECK_THROWS_AS(SymbolListUtils::toGraalListInArenaUnique(nulls.begin(), nulls.end()), InvalidArgumentException);
}

TEST_CASE("DXFeedSubscription: setSymbols, addSymbols and removeSymbols with the lists in an arena") {
    const auto endpoint = DXEndpoint::create(DXEndpoint::Role::FEED);
    const auto subscription = endpoint->getFeed()->createSubscription(Quote::TYPE);

    std::vector<std::string> symbols;

    for (int i = 0; i < 1000; i++) {
        symbols.push_back(".OPTION" + std::to_string(i) + "C150");
    }

    const auto sorted = [](std::vector<SymbolWrapper> v) {
        std::sort(v.begin(), v.end());

        return v;
    };

    subscription->setSymbols(symbols.begin(), symbols.end());
    CHECK(sorted(subscription->getSymbols()) == sorted(wrap(symbols)));

    subscription->removeSymbols(symbols.begin(), symbols.begin() + 600);
    CHECK(sorted(subscription->getSymbols()) == sorted(wrap({symbols.begin() + 600, symbols.end()})));

    subscription->addSymbols({SymbolWrapper("AAPL"s), SymbolWrapper("IBM"s)});
    CHECK(subscription->getSymbols().size() == 402);

    subscription->setSymbols(std::vector<std::string>{});
    CHECK(subscription->getSymbols().empty());

    endpoint->close();
}
