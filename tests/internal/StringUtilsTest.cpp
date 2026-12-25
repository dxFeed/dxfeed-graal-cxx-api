// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <doctest.h>
#include <dxfeed_graal_cpp_api/api.hpp>
#include "../../src/internal/utils/StringUtils.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace dxfcpp;

namespace {

// Takes the string made by createCString() and frees it.
std::optional<std::string> take(const char *s) {
    if (s == nullptr) {
        return std::nullopt;
    }

    std::string result{s};

    delete[] s;

    return result;
}

} // namespace

TEST_CASE("createCString() copies the text \"<null>\" as text, only an empty optional is null") {
    CHECK(take(createCString(std::string_view{"<null>"}, "Foo::bar")) == "<null>");
    CHECK(take(createCString(std::string_view{""}, "Foo::bar")) == "");
    CHECK(take(createCString(std::optional<std::string>{"<null>"}, "Foo::bar")) == "<null>");
    CHECK(take(createCString(std::optional<std::string>{}, "Foo::bar")) == std::nullopt);
}

TEST_CASE("createCString() checks the string before it allocates") {
    CHECK_THROWS_WITH_AS(createCString(std::string_view{"a\xFF"}, "Foo::bar"),
                         "Foo::bar: invalid UTF-8 at byte 1: 0xFF", InvalidArgumentException);
    CHECK_THROWS_WITH_AS(createCString(std::optional<std::string>{"\xC0\xAF"}, StringLabel::secretOf("Foo::secret")),
                         "Foo::secret: invalid UTF-8 at byte 0", InvalidArgumentException);
}

TEST_CASE("utf8to16() and utf16to8() convert the characters up to U+00FF as Latin-1, as Java converts char and byte") {
    CHECK(utf8to16('\0') == 0);
    CHECK(utf8to16('Q') == 'Q');
    CHECK(utf8to16('\x80') == 0x80);
    CHECK(utf8to16('\xE2') == 0xE2);
    CHECK(utf8to16('\xFF') == 0xFF);

    CHECK(utf16to8(0) == '\0');
    CHECK(utf16to8('Q') == 'Q');
    CHECK(utf16to8(0x80) == '\x80');
    CHECK(utf16to8(0xE2) == '\xE2');
    CHECK(utf16to8(0xFF) == '\xFF');
    CHECK(utf16to8(0x0100) == '\0');
    CHECK(utf16to8(0x20AC) == '\0');
    CHECK(utf16to8(static_cast<std::int16_t>(0xFFFF)) == '\0');
}

TEST_CASE("utf16toUtf8String() converts a UTF-16 code unit, a surrogate alone gives an empty string") {
    CHECK(utf16toUtf8String(std::int16_t{0}) == std::string(1, '\0'));
    CHECK(utf16toUtf8String(std::int16_t{'Q'}) == "Q");
    CHECK(utf16toUtf8String(std::int16_t{0xE9}) == "\xC3\xA9");       // U+00E9
    CHECK(utf16toUtf8String(std::int16_t{0x20AC}) == "\xE2\x82\xAC"); // U+20AC

    // The code units from 0x8000 are negative int16 values.
    CHECK(utf16toUtf8String(static_cast<std::int16_t>(0x8000)) == "\xE8\x80\x80");
    CHECK(utf16toUtf8String(static_cast<std::int16_t>(0xFFFF)) == "\xEF\xBF\xBF");

    CHECK(utf16toUtf8String(static_cast<std::int16_t>(0xD800)).empty());
    CHECK(utf16toUtf8String(static_cast<std::int16_t>(0xDBFF)).empty());
    CHECK(utf16toUtf8String(static_cast<std::int16_t>(0xDC00)).empty());
    CHECK(utf16toUtf8String(static_cast<std::int16_t>(0xDFFF)).empty());
}

TEST_CASE("utf16toUtf8String() converts a UTF-16 string, invalid UTF-16 gives an empty string") {
    // The overloads for std::u16string and for the code units as int16 values give the same.
    const auto convert = [](const std::u16string &string) {
        const auto result = utf16toUtf8String(string);

        CHECK(utf16toUtf8String(std::vector<std::int16_t>(string.begin(), string.end())) == result);

        return result;
    };

    CHECK(convert({}).empty());
    CHECK(convert({u'A', 0x20AC, u'z'}) == "A\xE2\x82\xACz");
    CHECK(convert({0xD83D, 0xDE00}) == "\xF0\x9F\x98\x80");            // U+1F600
    CHECK(convert({0xD800, 0xDC00}) == "\xF0\x90\x80\x80");            // U+10000
    CHECK(convert({u'a', 0xDBFF, 0xDFFF, u'b'}) == "a\xF4\x8F\xBF\xBF" // U+10FFFF
                                                   "b");

    CHECK(convert({u'a', 0xD83D}).empty());                 // a lead surrogate at the end
    CHECK(convert({u'a', 0xD83D, u'b'}).empty());           // a lead surrogate before an ordinary character
    CHECK(convert({u'a', 0xD83D, 0xD83D, 0xDE00}).empty()); // two lead surrogates
    CHECK(convert({u'a', 0xDE00, u'b'}).empty());           // a trail surrogate alone
    CHECK(convert({0xDE00, 0xD83D}).empty());               // the surrogates of a pair swapped
}

namespace {

using Arguments = std::vector<std::string>;

} // namespace

TEST_CASE("parseIsolateArguments() gives no arguments for an empty or whitespace-only text") {
    for (const char *text : {"", "   ", "\t\n\v\f\r", " \t \n "}) {
        const auto result = parseIsolateArguments(text);

        CHECK(result.ok());
        CHECK(result.error.empty());
        CHECK(result.arguments.empty());
    }
}

TEST_CASE("parseIsolateArguments() splits by the ASCII whitespaces") {
    auto result = parseIsolateArguments("-Xmx64m  -Dp=1");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Xmx64m", "-Dp=1"});

    result = parseIsolateArguments(" \t-a\n-b\v-c\f-d\r-e ");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-a", "-b", "-c", "-d", "-e"});
}

TEST_CASE("parseIsolateArguments() removes the quotes and keeps the whitespaces inside a group") {
    auto result = parseIsolateArguments("-Dp=\"a b\"");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Dp=a b"});

    result = parseIsolateArguments("'-Dp=a b'");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Dp=a b"});

    result = parseIsolateArguments("-Dp=\"a 'b' c\"");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Dp=a 'b' c"});

    result = parseIsolateArguments("-Dp='a \"b\" c' -Dq=\"x\ty\"");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Dp=a \"b\" c", "-Dq=x\ty"});
}

TEST_CASE("parseIsolateArguments() joins a quoted group with the rest of the argument") {
    auto result = parseIsolateArguments("a\"\"b");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"ab"});

    result = parseIsolateArguments("-Dname=\"a b\"c'd e'");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Dname=a bcd e"});
}

TEST_CASE("parseIsolateArguments() gives an empty argument for an empty group") {
    auto result = parseIsolateArguments("\"\"");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{""});

    result = parseIsolateArguments("'' -a \"\"");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"", "-a", ""});
}

TEST_CASE("parseIsolateArguments() has no escapes: the backslash is an ordinary character") {
    auto result = parseIsolateArguments("-Dp=C:\\dir\\x");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Dp=C:\\dir\\x"});

    result = parseIsolateArguments("\"a\\\" b");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"a\\", "b"});
}

TEST_CASE("parseIsolateArguments() keeps the bytes above 0x7F as is") {
    const std::string value = "-Dp=\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 \xE2\x82\xAC";

    auto result = parseIsolateArguments(value);

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Dp=\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82", "\xE2\x82\xAC"});

    result = parseIsolateArguments("-Dp=\"\xD0\xBF \xD1\x80\"");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Dp=\xD0\xBF \xD1\x80"});
}

TEST_CASE("parseIsolateArguments() reports an unmatched quote with its offset and without the text") {
    auto result = parseIsolateArguments("-Dp=\"a");

    CHECK_FALSE(result.ok());
    CHECK(result.arguments.empty());
    CHECK(result.error.find("unmatched") != std::string::npos);
    CHECK(result.error.find('"') != std::string::npos);
    CHECK(result.error.find('4') != std::string::npos);
    CHECK(result.error.find("-Dp") == std::string::npos);

    result = parseIsolateArguments("-Xmx1g -Dsecret=top'secret");

    CHECK_FALSE(result.ok());
    CHECK(result.arguments.empty());
    CHECK(result.error.find("unmatched") != std::string::npos);
    CHECK(result.error.find('\'') != std::string::npos);
    CHECK(result.error.find("19") != std::string::npos);
    CHECK(result.error.find("secret") == std::string::npos);
    CHECK(result.error.find("Xmx") == std::string::npos);

    // The other kind of the quote does not close the group.
    result = parseIsolateArguments("'a\"");

    CHECK_FALSE(result.ok());
    CHECK(result.error.find("unmatched") != std::string::npos);
    CHECK(result.error.find('\'') != std::string::npos);
    CHECK(result.error.find('0') != std::string::npos);
}

TEST_CASE("parseIsolateArguments() does not support argument files, but accepts @ not in the first place") {
    auto result = parseIsolateArguments("@args.txt");

    CHECK_FALSE(result.ok());
    CHECK(result.arguments.empty());
    CHECK(result.error.find("@file") != std::string::npos);
    CHECK(result.error.find("not supported") != std::string::npos);
    CHECK(result.error.find("args.txt") == std::string::npos);

    result = parseIsolateArguments("-Xmx1g @f");

    CHECK_FALSE(result.ok());
    CHECK(result.arguments.empty());
    CHECK(result.error.find("@file") != std::string::npos);
    CHECK(result.error.find("Xmx1g") == std::string::npos);

    result = parseIsolateArguments("-Dp=@x");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"-Dp=@x"});

    // An @ inside the quotes is not the first character of the argument.
    result = parseIsolateArguments("\"@f\"");

    CHECK(result.ok());
    CHECK(result.arguments == Arguments{"@f"});
}

TEST_CASE("trimStr() removes the leading and trailing space, tab, vertical tab, CR and LF") {
    CHECK(trimStr("") == "");
    CHECK(trimStr(" \t\v\r\n") == "");
    CHECK(trimStr("abc") == "abc");
    CHECK(trimStr("  a b \r\n") == "a b");
    CHECK(trimStr("\t\vabc") == "abc");
    CHECK(trimStr(std::string{"x "}) == "x");
    CHECK(trimStr(std::string_view{" y"}) == "y");
}

TEST_CASE("splitStr() splits by the separator and keeps the empty parts") {
    using Parts = std::vector<std::string>;

    CHECK(splitStr("a,b,c") == Parts{"a", "b", "c"});
    CHECK(splitStr("a,,c") == Parts{"a", "", "c"});
    CHECK(splitStr("a;b", ';') == Parts{"a", "b"});
    CHECK(splitStr("abc") == Parts{"abc"});
    CHECK(splitStr(" a , b ") == Parts{" a ", " b "});
    // A trailing empty part is dropped (range-v3 split).
    CHECK(splitStr(",") == Parts{""});
    CHECK(splitStr("a,") == Parts{"a"});
    CHECK(splitStr("").empty());
}

TEST_CASE("joinStr() joins the strings by the separator, \", \" by default") {
    using namespace std::literals;

    CHECK(joinStr({}) == "");
    CHECK(joinStr({"a"sv}) == "a");
    CHECK(joinStr({"a"sv, "b"sv, "c"sv}) == "a, b, c");
    CHECK(joinStr({"a"sv, "b"sv, "c"sv}, "-") == "a-b-c");
    CHECK(joinStr({"a"sv, ""sv, "c"sv}, "") == "ac");
    CHECK(joinStr({""sv, ""sv}) == ", ");
}

TEST_CASE("toBool() is true for true, yes, y and on in any case, otherwise false") {
    CHECK(toBool("true"));
    CHECK(toBool("TRUE"));
    CHECK(toBool("Yes"));
    CHECK(toBool("y"));
    CHECK(toBool("On"));
    CHECK(toBool(std::string{"yes"}));

    CHECK_FALSE(toBool(""));
    CHECK_FALSE(toBool(" "));
    CHECK_FALSE(toBool("no"));
    CHECK_FALSE(toBool("off"));
    CHECK_FALSE(toBool("truee"));
    CHECK_FALSE(toBool(" true"));
}

TEST_CASE("iEquals() and icHash() ignore the case") {
    CHECK(iEquals("", ""));
    CHECK(iEquals("ABC", "abc"));
    CHECK(iEquals(std::string{"Abc"}, std::string_view{"aBC"}));
    CHECK_FALSE(iEquals("a", "ab"));
    CHECK_FALSE(iEquals("ab", "a"));
    CHECK_FALSE(iEquals("abc", "abd"));
    CHECK_FALSE(iEquals("a", ""));

    CHECK(icHash("") == icHash(""));
    CHECK(icHash("ABC") == icHash("abc"));
    CHECK(icHash(std::string{"MiXeD"}) == icHash("mixed"));
    CHECK(icHash("abc") != icHash("abd"));
}
