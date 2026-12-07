// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <dxfeed_graal_cpp_api/api.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <compare>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <io.h>
#    include <windows.h>
#else
#    include <unistd.h>
#endif

using namespace dxfcpp;
using namespace std::literals;

/*
 * Shows the order book of a symbol that OrderBookModel builds: the buy orders (BID) and the sell orders (ASK) side by
 * side, the best prices on top, redrawn in place on each change of the model.
 *
 * Without an address the sample publishes a small book to a local hub and keeps changing it (sizes, new and removed
 * orders, moving prices), so it runs offline. With an address it shows the book of the feed. The sample runs until
 * Ctrl+C or until --duration has passed. With the filter ALL the book mixes the sources; --source shows only some of
 * them (the model keeps all, the sample drops the rest before drawing).
 *
 * In a terminal the book is drawn on the alternate screen (on exit the terminal shows what it showed before) and
 * redrawn in place with ANSI escape sequences, in colors, with a status line: the state of
 * the book (crossed or locked prices are possible when it mixes sources), the order counts, the updates per second and
 * the spread. When the output is not a terminal (a file, a pipe), the sample prints the book as plain text at most once
 * per second.
 *
 * OrderBookModel is used in runOnline and runOffline; BookSimulation and BookPublisher only feed the offline mode.
 */

void printUsage() {
    const auto usageString = R"(
Usage:
OrderBookModelSample [<address>] [--symbol <symbol>] [--filter <filter>] [--source <sources>] [--lot-size <n>]
                     [--depth <n>] [--duration <seconds>]

Where:
    address  - The address to connect to (e.g. "demo.dxfeed.com:7300"). Without it the sample publishes a changing
               book to a local hub.
    symbol   - The symbol of the book. The default is BOOK-SAMPLE (the symbol of the local hub).
    filter   - COMPOSITE, REGIONAL, AGGREGATE, ORDER, COMPOSITE_REGIONAL, COMPOSITE_REGIONAL_AGGREGATE or ALL
               (the default).
    sources  - The sources to show, separated by commas (e.g. "ntv" or "NTV,ntv"); all of them by default. A name
               without the _BID or _ASK suffix matches both sides: REGIONAL matches REGIONAL_BID and REGIONAL_ASK.
               The model keeps the orders of all sources; the sample shows only these. The filter applies first:
               with ALL the more detailed orders may hide the composite and regional ones, so use
               --filter COMPOSITE_REGIONAL --source REGIONAL to see them.
    lot-size - The multiplier of the sizes of the composite, regional and aggregate orders. The default is 1.
    depth    - How many rows of each side to show. The default is 10.
    duration - Run for the given number of seconds and exit. Without it the sample runs until Ctrl+C.

Examples:
    OrderBookModelSample
    OrderBookModelSample --filter COMPOSITE_REGIONAL --lot-size 100 --duration 10
    OrderBookModelSample demo.dxfeed.com:7300 --symbol AAPL --filter ORDER --depth 15
    OrderBookModelSample demo.dxfeed.com:7300 --symbol AAPL --source ntv)";

    std::cout << usageString << std::endl;
}

struct Options {
    std::string address{};
    std::string symbol{"BOOK-SAMPLE"};
    OrderBookModelFilter filter{OrderBookModelFilter::ALL};
    std::vector<std::string> sources{};
    std::int32_t lotSize{1};
    std::size_t depth{10};
    std::int64_t durationSeconds{0};
};

OrderBookModelFilter parseFilter(const std::string &name) {
    using F = OrderBookModelFilter;

    for (const auto filter : {F::COMPOSITE, F::REGIONAL, F::AGGREGATE, F::ORDER, F::COMPOSITE_REGIONAL,
                              F::COMPOSITE_REGIONAL_AGGREGATE, F::ALL}) {
        if (toString(filter) == name) {
            return filter;
        }
    }

    throw std::invalid_argument("Unknown filter: " + name);
}

std::vector<std::string> parseSources(const std::string &list) {
    std::vector<std::string> sources{};
    std::size_t start = 0;

    while (true) {
        const auto end = list.find(',', start);
        auto name = list.substr(start, end == std::string::npos ? std::string::npos : end - start);

        if (name.empty()) {
            throw std::invalid_argument("Empty source name in: " + list);
        }

        sources.push_back(std::move(name));

        if (end == std::string::npos) {
            return sources;
        }

        start = end + 1;
    }
}

// Whether the sample shows the orders of the source: --source is not given, or a name in it is the name of the source
// as it is or without the _BID or _ASK suffix.
bool showsSource(const std::vector<std::string> &sources, const OrderSource &source) {
    if (sources.empty()) {
        return true;
    }

    const auto name = source.name();
    const std::string_view sv = name;
    const auto base = sv.ends_with("_BID") || sv.ends_with("_ASK") ? sv.substr(0, sv.size() - 4) : sv;

    return std::ranges::any_of(sources, [&](const std::string &wanted) {
        return wanted == sv || wanted == base;
    });
}

std::string joinSources(const std::vector<std::string> &sources) {
    std::string result{};

    for (const auto &source : sources) {
        result += (result.empty() ? "" : ",") + source;
    }

    return result;
}

Options parseOptions(int argc, char **argv) {
    Options options{};

    for (int i = 1; i < argc; i++) {
        const std::string arg = argv[i];
        const auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                throw std::invalid_argument("No value of " + arg);
            }

            return argv[++i];
        };

        if (arg == "--symbol") {
            options.symbol = value();
        } else if (arg == "--filter") {
            options.filter = parseFilter(value());
        } else if (arg == "--source") {
            options.sources = parseSources(value());
        } else if (arg == "--lot-size") {
            options.lotSize = std::stoi(value());
        } else if (arg == "--depth") {
            options.depth = static_cast<std::size_t>(std::stoul(value()));
        } else if (arg == "--duration") {
            options.durationSeconds = std::stoll(value());
        } else if (arg.starts_with("--")) {
            throw std::invalid_argument("Unknown option: " + arg);
        } else {
            options.address = arg;
        }
    }

    return options;
}

// Ctrl+C (SIGINT) and SIGTERM stop the sample: the handler only sets the flag, the main thread polls it.
std::atomic<bool> stopRequested{false};

extern "C" void onStopSignal(int) {
    stopRequested = true;
}

/*
 * The output of the book. In a terminal it redraws the book in place: it moves the cursor home, overwrites the lines,
 * and erases what is left of the previous frame. Otherwise it prints each frame as plain text.
 */
class Screen {
    bool interactive_{};

    static bool isTerminal() {
#ifdef _WIN32
        return _isatty(_fileno(stdout)) != 0;
#else
        return isatty(fileno(stdout)) != 0;
#endif
    }

    // Windows Terminal handles the escape sequences anyway; the classic console needs the virtual terminal mode.
    static bool enableEscapeSequences() {
#ifdef _WIN32
        const auto handle = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;

        if (handle == INVALID_HANDLE_VALUE || !GetConsoleMode(handle, &mode)) {
            return false;
        }

        return (mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0 ||
               SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
#else
        return true;
#endif
    }

    public:
    Screen() : interactive_(isTerminal() && enableEscapeSequences()) {
        if (interactive_) {
            // Switch to the alternate screen (as full-screen programs do), clear it and hide the cursor.
            std::cout << "\x1b[?1049h\x1b[2J\x1b[H\x1b[?25l" << std::flush;
        }
    }

    ~Screen() {
        if (interactive_) {
            // Reset the colors, show the cursor and return to the main screen: the terminal looks as it did before.
            std::cout << "\x1b[0m\x1b[?25h\x1b[?1049l" << std::flush;
        }
    }

    Screen(const Screen &) = delete;
    Screen &operator=(const Screen &) = delete;

    bool isInteractive() const {
        return interactive_;
    }

    void draw(const std::vector<std::string> &lines) const {
        std::string frame{};

        if (interactive_) {
            frame += "\x1b[H";

            for (const auto &line : lines) {
                frame += line + "\x1b[K\n";
            }

            frame += "\x1b[J";
        } else {
            for (const auto &line : lines) {
                // The columns are padded with spaces; the plain text has no trailing ones.
                frame += line.substr(0, line.find_last_not_of(' ') + 1) + "\n";
            }

            frame += "\n";
        }

        std::cout << frame << std::flush;
    }
};

// What the screen shows: the copies of the top orders of each side, taken by the listener of the model.
struct BookView {
    std::vector<std::shared_ptr<Order>> buy{};
    std::vector<std::shared_ptr<Order>> sell{};
    std::size_t buyCount{};
    std::size_t sellCount{};
    std::uint64_t updates{};
};

// The book shared between the listener of the model (the executor of the feed) and the main thread that draws it.
class SharedBook {
    mutable std::mutex mutex_{};
    BookView view_{};

    public:
    // Called by the listener of the model: the model can be read only there. Keeps the orders of the given sources.
    void update(const OrderBookModel &model, std::size_t depth, const std::vector<std::string> &sources) {
        auto buy = model.getBuyOrders();
        auto sell = model.getSellOrders();
        const auto hidden = [&sources](const std::shared_ptr<Order> &order) {
            return !showsSource(sources, order->getSource());
        };

        std::erase_if(buy, hidden);
        std::erase_if(sell, hidden);

        std::lock_guard lock(mutex_);

        view_.buyCount = buy.size();
        view_.sellCount = sell.size();
        buy.resize(std::min(buy.size(), depth));
        sell.resize(std::min(sell.size(), depth));
        view_.buy = std::move(buy);
        view_.sell = std::move(sell);
        view_.updates++;
    }

    BookView get() const {
        std::lock_guard lock(mutex_);

        return view_;
    }
};

// A size or a price: an integer without a fraction, other numbers with up to 10 significant digits.
std::string formatNumber(double value) {
    if (std::isnan(value)) {
        return "NaN";
    }

    std::ostringstream out{};

    if (std::abs(value) < 1e15 && std::abs(value - std::round(value)) < 1e-9) {
        out << static_cast<std::int64_t>(std::round(value));
    } else {
        out << std::setprecision(10) << value;
    }

    return out.str();
}

// The exchange code as one printable character; the composite and aggregate orders have none.
char exchangeChar(std::int16_t exchangeCode) {
    return exchangeCode > 32 && exchangeCode < 127 ? static_cast<char>(exchangeCode) : ' ';
}

// The scope as one letter: C - composite, R - regional, A - aggregate, O - order.
char scopeChar(const Scope &scope) {
    return scope.toString().empty() ? '?' : scope.toString().front();
}

std::string fit(const std::string &text, std::size_t width, bool right) {
    const auto cut = text.substr(0, width);
    const auto padding = std::string(width - cut.size(), ' ');

    return right ? padding + cut : cut + padding;
}

// Splits the text into lines of at most the width, at the spaces; a word longer than the width is cut.
std::vector<std::string> wrap(const std::string &text, std::size_t width) {
    std::vector<std::string> lines{};
    std::string line{};
    std::size_t start = 0;

    while (start < text.size()) {
        const auto end = std::min(text.find(' ', start), text.size());
        const auto word = text.substr(start, std::min(end - start, width));

        if (!line.empty() && line.size() + 1 + word.size() > width) {
            lines.push_back(line);
            line.clear();
        }

        line += (line.empty() ? "" : " ") + word;
        start = end + 1;
    }

    if (!line.empty() || lines.empty()) {
        lines.push_back(line);
    }

    return lines;
}

// The columns of one side: source, exchange (2), scope (1), size and price; both sides fit into 80 columns. The bid
// side is mirrored so that both prices are next to the middle line.
constexpr std::size_t SOURCE_COLUMN = 13;
constexpr std::size_t SIZE_COLUMN = 8;
constexpr std::size_t PRICE_COLUMN = 10;
constexpr std::size_t SIDE_COLUMN = SOURCE_COLUMN + 1 + 2 + 1 + 1 + 1 + SIZE_COLUMN + 1 + PRICE_COLUMN;
constexpr auto MIDDLE = " | ";

// How many decimals the prices of the rows need (at most 8), so that all of them are printed with the same number of
// decimals and their decimal points line up.
int priceDecimals(const BookView &view) {
    int decimals = 0;

    for (const auto *side : {&view.buy, &view.sell}) {
        for (const auto &order : *side) {
            const auto text = formatNumber(order->getPrice());
            const auto point = text.find('.');

            if (point != std::string::npos && text.find('e') == std::string::npos) {
                decimals = std::max(decimals, static_cast<int>(text.size() - point - 1));
            }
        }
    }

    return std::min(decimals, 8);
}

std::string formatPrice(double price, int decimals) {
    if (std::isnan(price)) {
        return "NaN";
    }

    std::ostringstream out{};

    out << std::fixed << std::setprecision(decimals) << price;

    return out.str();
}

constexpr std::size_t BOOK_WIDTH = SIDE_COLUMN * 2 + 3;

// A color of the palette (24 bits).
struct Rgb {
    int r{};
    int g{};
    int b{};
};

/*
 * A muted dark palette: the base colors are those of the "modern" theme of the Portals terminal UI library (the
 * background, the text, the muted text, the accent and the selection), the colors of the sides and the scopes are
 * toned down to match them.
 */
namespace palette {
constexpr Rgb PANEL{24, 28, 36};     // The background of the book.
constexpr Rgb STRIPE{31, 36, 46};    // Every other row.
constexpr Rgb BAR{37, 43, 55};       // The column header and the status line.
constexpr Rgb TITLE{45, 75, 110};    // The title.
constexpr Rgb TEXT{220, 225, 232};   // The text.
constexpr Rgb MUTED{125, 130, 140};  // Headers, separators and the legend.
constexpr Rgb STATUS{170, 176, 186}; // The text of the status line.
constexpr Rgb ACCENT{75, 180, 220};  // Regional orders.
constexpr Rgb VIOLET{170, 150, 210}; // Composite orders.
constexpr Rgb AMBER{205, 172, 110};  // Aggregate orders and crossed prices.
constexpr Rgb BUY{126, 186, 140};    // Bid prices.
constexpr Rgb SELL{214, 125, 125};   // Ask prices.
constexpr Rgb BUY_BAR{36, 58, 46};   // The header of the bid side.
constexpr Rgb SELL_BAR{66, 38, 42};  // The header of the ask side.
} // namespace palette

/*
 * The colors of the book in a terminal (SGR escape sequences with 24-bit colors); without a terminal all of them are
 * empty and the book is plain text. Each row has a background: the colored parts inside it change only the
 * foreground and return to the color of the text, and each line ends with a full reset.
 */
class Style {
    bool on_{};

    static std::string sgr(const std::string &codes) {
        return "\x1b[" + codes + "m";
    }

    static std::string fg(Rgb color) {
        return "38;2;" + std::to_string(color.r) + ";" + std::to_string(color.g) + ";" + std::to_string(color.b);
    }

    static std::string bg(Rgb color) {
        return "48;2;" + std::to_string(color.r) + ";" + std::to_string(color.g) + ";" + std::to_string(color.b);
    }

    public:
    explicit Style(bool on) : on_(on) {
    }

    bool isOn() const {
        return on_;
    }

    // The text in the given color; then the color of the text (or the given one) again, the background stays.
    std::string paint(Rgb color, const std::string &text, Rgb back = palette::TEXT) const {
        return on_ ? sgr(fg(color)) + text + sgr(fg(back)) : text;
    }

    // A bar: the text padded to the width, in the given colors.
    std::string bar(Rgb color, Rgb background, const std::string &text, std::size_t width, bool bold = false) const {
        return on_ ? sgr(std::string(bold ? "0;1;" : "0;") + fg(color) + ";" + bg(background)) +
                         fit(text, width, false) + sgr("0")
                   : text;
    }

    // The start of a row: the text color on the background of the book; every other row is a little lighter, so that
    // a row is easy to follow.
    std::string rowStart(std::size_t row, Rgb color = palette::TEXT) const {
        return on_ ? sgr("0;" + fg(color) + ";" + bg(row % 2 == 1 ? palette::STRIPE : palette::PANEL)) : "";
    }

    std::string rowEnd() const {
        return on_ ? sgr("0") : "";
    }

    // A price that crosses the other side: dark on amber, then the colors of the row again.
    std::string crossed(const std::string &text, std::size_t row, Rgb color = palette::TEXT) const {
        return on_ ? sgr(fg(palette::PANEL) + ";" + bg(palette::AMBER)) + text + rowStart(row, color) : text;
    }
};

// The color of a scope, the same for the source name and the scope letter: composite, regional, aggregate, order.
Rgb scopeColor(const Scope &scope) {
    switch (scopeChar(scope)) {
    case 'C':
        return palette::VIOLET;
    case 'R':
        return palette::ACCENT;
    case 'A':
        return palette::AMBER;
    default:
        return palette::TEXT;
    }
}

std::string formatBid(const Order *order, int decimals, bool crosses, std::size_t row, const Style &style) {
    if (order == nullptr) {
        return std::string(SIDE_COLUMN, ' ');
    }

    const auto color = scopeColor(order->getScope());
    const auto price = fit(formatPrice(order->getPrice(), decimals), PRICE_COLUMN, true);

    return style.paint(color, fit(order->getSource().name(), SOURCE_COLUMN, false)) + " " +
           fit(std::string(1, exchangeChar(order->getExchangeCode())), 2, true) + " " +
           style.paint(color, std::string(1, scopeChar(order->getScope()))) + " " +
           fit(formatNumber(order->getSize()), SIZE_COLUMN, true) + " " +
           (crosses ? style.crossed(price, row) : style.paint(palette::BUY, price));
}

std::string formatAsk(const Order *order, int decimals, bool crosses, std::size_t row, const Style &style) {
    if (order == nullptr) {
        return std::string(SIDE_COLUMN, ' ');
    }

    const auto color = scopeColor(order->getScope());
    const auto price = fit(formatPrice(order->getPrice(), decimals), PRICE_COLUMN, false);

    return (crosses ? style.crossed(price, row) : style.paint(palette::SELL, price)) + " " +
           fit(formatNumber(order->getSize()), SIZE_COLUMN, true) + " " +
           style.paint(color, std::string(1, scopeChar(order->getScope()))) + " " +
           fit(std::string(1, exchangeChar(order->getExchangeCode())), 2, false) + " " +
           style.paint(color, fit(order->getSource().name(), SOURCE_COLUMN, false));
}

// The state of the book for the status line: no orders on a side yet, the best bid above the best ask (possible when
// the book mixes sources), the best prices equal, or a normal book.
std::string bookState(const BookView &view) {
    if (view.buy.empty() || view.sell.empty()) {
        return "WAITING";
    }

    const auto bid = view.buy.front()->getPrice();
    const auto ask = view.sell.front()->getPrice();

    return bid > ask ? "CROSSED" : !(bid < ask) ? "LOCKED" : "LIVE";
}

// The background of the state badge: green for a normal book, gray while waiting, amber for crossed or locked prices.
Rgb stateColor(const std::string &state) {
    return state == "LIVE" ? palette::BUY : state == "WAITING" ? palette::MUTED : palette::AMBER;
}

std::vector<std::string> formatBook(const BookView &view, const Options &options, const std::string &feedName,
                                    double updatesPerSecond, const Style &style) {
    using namespace palette;

    const auto rule = std::string(BOOK_WIDTH, '-');
    std::vector<std::string> lines{};

    const auto addRule = [&] {
        if (!style.isOn()) {
            lines.push_back(rule);
        }
    };

    const auto title = "Order book of " + options.symbol + " from " + feedName + ": filter " +
                       toString(options.filter) +
                       (options.sources.empty() ? "" : ", sources " + joinSources(options.sources)) + ", lot size " +
                       std::to_string(options.lotSize);

    if (style.isOn()) {
        // The title bar starts with a space and wraps at the width of the book (a long address or list of sources).
        for (const auto &line : wrap(title, BOOK_WIDTH - 2)) {
            lines.push_back(style.bar(TEXT, TITLE, " " + line, BOOK_WIDTH, true));
        }
    } else {
        lines.push_back(title);
    }
    addRule();
    lines.push_back(style.bar(BUY, BUY_BAR, fit("BID ", SIDE_COLUMN, true), SIDE_COLUMN, true) +
                    style.bar(MUTED, BAR, MIDDLE, 3) + style.bar(SELL, SELL_BAR, " ASK", SIDE_COLUMN, true));
    lines.push_back(style.bar(MUTED, BAR,
                              fit("Source", SOURCE_COLUMN, false) + " EX S " + fit("Size", SIZE_COLUMN, true) + " " +
                                  fit("Price", PRICE_COLUMN, true) + MIDDLE + fit("Price", PRICE_COLUMN, false) + " " +
                                  fit("Size", SIZE_COLUMN, true) + " S EX Source",
                              BOOK_WIDTH));
    addRule();

    const auto decimals = priceDecimals(view);
    const auto bestBid = view.buy.empty() ? std::nan("") : view.buy.front()->getPrice();
    const auto bestAsk = view.sell.empty() ? std::nan("") : view.sell.front()->getPrice();

    for (std::size_t i = 0; i < options.depth; i++) {
        const auto *bid = i < view.buy.size() ? view.buy[i].get() : nullptr;
        const auto *ask = i < view.sell.size() ? view.sell[i].get() : nullptr;
        // NaN compares false: nothing crosses an empty side.
        const auto bidCrosses = bid != nullptr && bid->getPrice() >= bestAsk;
        const auto askCrosses = ask != nullptr && ask->getPrice() <= bestBid;

        lines.push_back(style.rowStart(i) + formatBid(bid, decimals, bidCrosses, i, style) +
                        style.paint(MUTED, MIDDLE) + formatAsk(ask, decimals, askCrosses, i, style) + style.rowEnd());
    }

    addRule();

    const auto state = bookState(view);
    const auto spread =
        view.buy.empty() || view.sell.empty() ? std::string("-") : formatPrice(bestAsk - bestBid, decimals);
    std::ostringstream rate{};

    rate << std::fixed << std::setprecision(0) << updatesPerSecond;

    lines.push_back((style.isOn() ? style.bar(PANEL, stateColor(state), " " + state, 9, true) : state + ":") +
                    style.bar(STATUS, BAR,
                              " " + std::to_string(view.buyCount) + " buy and " + std::to_string(view.sellCount) +
                                  " sell orders, " + std::to_string(view.updates) + " updates (" + rate.str() +
                                  "/s), spread " + spread,
                              BOOK_WIDTH - 9));

    // The legend of the scope column (S) and of the highlighted prices, in the muted color on the background of the
    // book.
    const std::string legend = "C composite, R regional, A aggregate, O order" +
                               std::string(style.isOn() ? ", crossed price" : "") + ". Ctrl+C to exit.";

    lines.push_back(style.rowStart(0, MUTED) + style.paint(VIOLET, "C composite", MUTED) + ", " +
                    style.paint(ACCENT, "R regional", MUTED) + ", " + style.paint(AMBER, "A aggregate", MUTED) + ", " +
                    style.paint(TEXT, "O order", MUTED) +
                    (style.isOn() ? ", " + style.crossed("crossed price", 0, MUTED) : "") + ". Ctrl+C to exit." +
                    (style.isOn() ? std::string(BOOK_WIDTH - std::min(legend.size(), BOOK_WIDTH), ' ') : "") +
                    style.rowEnd());

    return lines;
}

/*
 * Draws the book on the screen while the sample runs: in a terminal at most every 50 ms when the book has changed,
 * otherwise at most once per second.
 */
class BookPrinter {
    const Screen &screen_;
    const Options &options_;
    std::string feedName_;
    Style style_;
    std::uint64_t drawnUpdates_{};
    std::chrono::steady_clock::time_point lastDraw_{};
    // The rate of the updates, measured over about a second.
    std::chrono::steady_clock::time_point rateStart_{std::chrono::steady_clock::now()};
    std::uint64_t rateStartUpdates_{};
    double updatesPerSecond_{};

    void measureRate(std::uint64_t updates, std::chrono::steady_clock::time_point now) {
        const std::chrono::duration<double> elapsed = now - rateStart_;

        if (elapsed.count() >= 1.0) {
            updatesPerSecond_ = static_cast<double>(updates - rateStartUpdates_) / elapsed.count();
            rateStart_ = now;
            rateStartUpdates_ = updates;
        }
    }

    public:
    BookPrinter(const Screen &screen, const Options &options, std::string feedName)
        : screen_(screen), options_(options), feedName_(std::move(feedName)), style_(screen.isInteractive()) {
    }

    void draw(const BookView &view, bool force = false) {
        const auto now = std::chrono::steady_clock::now();

        measureRate(view.updates, now);

        if (!force && (view.updates == drawnUpdates_ || (!screen_.isInteractive() && now - lastDraw_ < 1s))) {
            return;
        }

        screen_.draw(formatBook(view, options_, feedName_, updatesPerSecond_, style_));
        drawnUpdates_ = view.updates;
        lastDraw_ = now;
    }
};

// Whether the sample should go on: no Ctrl+C, and the --duration has not passed.
class RunTime {
    std::chrono::steady_clock::time_point deadline_{};
    bool limited_{};

    public:
    explicit RunTime(std::int64_t durationSeconds)
        : deadline_(std::chrono::steady_clock::now() + std::chrono::seconds(durationSeconds)),
          limited_(durationSeconds > 0) {
    }

    bool goesOn() const {
        return !stopRequested && (!limited_ || std::chrono::steady_clock::now() < deadline_);
    }
};

/*
 * A small book that changes over time: individual orders on three exchanges, a few price levels per side. Each step
 * changes sizes, adds and removes orders and sometimes moves the best price. The generator has a fixed seed and the
 * steps do not depend on the time, so the sequence of the books is the same in each run.
 */
class BookSimulation {
    public:
    struct SimOrder {
        std::int64_t id{};
        std::int64_t ticks{}; // The price in cents.
        std::int64_t size{};
        char exchange{};
    };

    private:
    static constexpr std::size_t MIN_ORDERS = 4;
    static constexpr std::size_t MAX_ORDERS = 14;
    static constexpr std::string_view EXCHANGES = "QNZ";

    std::mt19937 random_{20260743};
    std::vector<SimOrder> buy_{};
    std::vector<SimOrder> sell_{};
    std::int64_t nextId_{1};

    std::uint32_t next(std::uint32_t bound) {
        return static_cast<std::uint32_t>(random_() % bound);
    }

    void add(bool buy, std::int64_t ticks) {
        (buy ? buy_ : sell_).push_back({nextId_++, ticks, (1 + next(20)) * 100LL, EXCHANGES[next(3)]});
    }

    std::int64_t best(bool buy) const {
        const auto &orders = buy ? buy_ : sell_;

        return std::ranges::max(orders, {},
                                [buy](const SimOrder &o) {
                                    return buy ? o.ticks : -o.ticks;
                                })
            .ticks;
    }

    public:
    BookSimulation() {
        for (std::int64_t level = 0; level < 5; level++) {
            for (auto count = 1 + next(2); count > 0; count--) {
                add(true, 9999 - level);
                add(false, 10001 + level);
            }
        }
    }

    const std::vector<SimOrder> &orders(bool buy) const {
        return buy ? buy_ : sell_;
    }

    void step() {
        for (auto changes = 1 + next(3); changes > 0; changes--) {
            const bool buy = next(2) == 0;
            auto &orders = buy ? buy_ : sell_;
            const auto action = next(100);

            if (action < 50) {
                // A new size of an order.
                orders[next(static_cast<std::uint32_t>(orders.size()))].size = (1 + next(20)) * 100LL;
            } else if (action < 75 && orders.size() < MAX_ORDERS) {
                // A new order: a better price inside the spread now and then, otherwise at or behind the best price.
                const auto bestBid = best(true);
                const auto bestAsk = best(false);

                if (next(4) == 0 && bestAsk - bestBid > 1) {
                    add(buy, buy ? bestBid + 1 : bestAsk - 1);
                } else {
                    const auto offset = static_cast<std::int64_t>(next(6));

                    add(buy, buy ? bestBid - offset : bestAsk + offset);
                }
            } else if (orders.size() > MIN_ORDERS) {
                // A removed order: the best one now and then (it is filled, and the price moves), otherwise any.
                const auto it = action >= 90 ? std::ranges::find(orders, best(buy), &SimOrder::ticks)
                                             : orders.begin() + next(static_cast<std::uint32_t>(orders.size()));

                orders.erase(it);
            }
        }
    }
};

/*
 * Publishes a BookSimulation as a feed does: the individual orders (scope ORDER, source NTV) and the price levels
 * (AGGREGATE, source ntv) as Order events, the best prices of each exchange and of all the exchanges as Quote events
 * of the symbol with the exchange (AAPL&Q) and of the symbol. The model gets the quotes as orders of the scopes
 * REGIONAL and COMPOSITE, with the sources REGIONAL_BID, REGIONAL_ASK, COMPOSITE_BID and COMPOSITE_ASK. The first
 * publication of the orders is a snapshot of each source, the next ones publish only the changed and the removed
 * orders, one transaction per source; a quote is published when it changes.
 */
class BookPublisher {
    struct Key {
        std::int32_t source{};
        std::int64_t index{};

        auto operator<=>(const Key &) const = default;
    };

    struct Value {
        const OrderSource *source{};
        const Scope *scope{};
        bool buy{};
        std::int64_t ticks{};
        std::int64_t size{};
        char exchange{};

        bool operator==(const Value &) const = default;
    };

    // The best bid and ask of a quote: the price in ticks, the total size at it and the exchange; size 0 is no price.
    struct QuoteValue {
        std::int64_t bidTicks{};
        std::int64_t bidSize{};
        char bidExchange{};
        std::int64_t askTicks{};
        std::int64_t askSize{};
        char askExchange{};

        bool operator==(const QuoteValue &) const = default;
    };

    // setSource keeps only the low 32 bits of the index and puts the source id above them: the side marker stays below.
    static constexpr std::int64_t SELL_INDEX = 1LL << 30;

    std::shared_ptr<DXPublisher> publisher_;
    std::string symbol_;
    std::map<Key, Value> published_{};
    std::map<char, QuoteValue> publishedQuotes_{};
    bool snapshotSent_{};

    static std::map<Key, Value> toOrders(const BookSimulation &book) {
        std::map<Key, Value> result{};

        for (const bool buy : {true, false}) {
            const auto sideIndex = buy ? 0 : SELL_INDEX;
            const auto &orders = book.orders(buy);
            // Price -> size of the level; exchange -> the best price of the exchange and its size.
            std::map<std::int64_t, std::int64_t> levels{};

            for (const auto &o : orders) {
                result[{OrderSource::NTV.id(), sideIndex + o.id}] = {&OrderSource::NTV, &Scope::ORDER, buy,
                                                                     o.ticks,           o.size,        o.exchange};
                levels[o.ticks] += o.size;
            }

            for (const auto &[ticks, size] : levels) {
                result[{OrderSource::ntv.id(), sideIndex + ticks}] = {
                    &OrderSource::ntv, &Scope::AGGREGATE, buy, ticks, size, '\0'};
            }
        }

        return result;
    }

    // The quotes by exchange: the best prices of each exchange and, under '\0', of all the exchanges.
    static std::map<char, QuoteValue> toQuotes(const BookSimulation &book) {
        std::map<char, QuoteValue> result{};

        for (const bool buy : {true, false}) {
            for (const auto &o : book.orders(buy)) {
                for (const char exchange : {o.exchange, '\0'}) {
                    auto &quote = result[exchange];
                    auto &ticks = buy ? quote.bidTicks : quote.askTicks;
                    auto &size = buy ? quote.bidSize : quote.askSize;
                    auto &code = buy ? quote.bidExchange : quote.askExchange;

                    if (size == 0 || (buy ? o.ticks > ticks : o.ticks < ticks)) {
                        ticks = o.ticks;
                        size = o.size;
                        code = o.exchange;
                    } else if (o.ticks == ticks) {
                        size += o.size;
                    }
                }
            }
        }

        return result;
    }

    // A quote of the symbol (composite) or of the symbol with the exchange (regional, as AAPL&Q); a side without
    // orders has no price.
    std::shared_ptr<Quote> makeQuote(char exchange, const QuoteValue &value) const {
        auto quote = std::make_shared<Quote>(exchange == '\0' ? symbol_ : symbol_ + "&" + exchange);

        quote->setBidPrice(value.bidSize == 0 ? std::nan("") : static_cast<double>(value.bidTicks) / 100.0);
        quote->setBidSize(static_cast<double>(value.bidSize));
        quote->setAskPrice(value.askSize == 0 ? std::nan("") : static_cast<double>(value.askTicks) / 100.0);
        quote->setAskSize(static_cast<double>(value.askSize));

        if (value.bidExchange != '\0') {
            quote->setBidExchangeCode(value.bidExchange);
        }

        if (value.askExchange != '\0') {
            quote->setAskExchangeCode(value.askExchange);
        }

        return quote;
    }

    std::shared_ptr<Order> makeOrder(std::int64_t index, const Value &value, std::int32_t flags) const {
        auto order = std::make_shared<Order>(symbol_);

        order->setIndex(index);
        order->setSource(*value.source);
        order->setScope(*value.scope);
        order->setOrderSide(value.buy ? Side::BUY : Side::SELL);
        order->setPrice(static_cast<double>(value.ticks) / 100.0);
        order->setSize(static_cast<double>(value.size));

        if (value.exchange != '\0') {
            order->setExchangeCode(value.exchange);
        }

        order->setEventFlags(flags);

        return order;
    }

    public:
    BookPublisher(std::shared_ptr<DXPublisher> publisher, std::string symbol)
        : publisher_(std::move(publisher)), symbol_(std::move(symbol)) {
    }

    void publish(const BookSimulation &book) {
        const auto orders = toOrders(book);
        // The events of each source, in the order of publication.
        std::map<std::int32_t, std::vector<std::shared_ptr<Order>>> events{};

        if (!snapshotSent_) {
            // A snapshot of each source: from the greatest index down, the first event begins it, and a removed event
            // with index 0 ends it.
            for (auto it = orders.rbegin(); it != orders.rend(); ++it) {
                auto &list = events[it->first.source];
                const auto flags = list.empty() ? EventFlag::SNAPSHOT_BEGIN.getFlag() : 0U;

                list.push_back(makeOrder(it->first.index, it->second, static_cast<std::int32_t>(flags)));
            }

            for (const auto *source : {&OrderSource::NTV, &OrderSource::ntv}) {
                auto &list = events[source->id()];
                const auto flags = (list.empty() ? EventFlag::SNAPSHOT_BEGIN.getFlag() : 0U) |
                                   EventFlag::SNAPSHOT_END.getFlag() | EventFlag::REMOVE_EVENT.getFlag();

                list.push_back(
                    makeOrder(0, {source, &Scope::ORDER, true, 0, 0, '\0'}, static_cast<std::int32_t>(flags)));
            }

            snapshotSent_ = true;
        } else {
            for (const auto &[key, value] : orders) {
                const auto it = published_.find(key);

                if (it == published_.end() || !(it->second == value)) {
                    events[key.source].push_back(makeOrder(key.index, value, 0));
                }
            }

            for (const auto &[key, value] : published_) {
                if (!orders.contains(key)) {
                    auto removed =
                        makeOrder(key.index, value, static_cast<std::int32_t>(EventFlag::REMOVE_EVENT.getFlag()));

                    removed->setSize(0);
                    events[key.source].push_back(std::move(removed));
                }
            }

            // One transaction per source: all the events but the last are pending.
            for (auto &[source, list] : events) {
                for (std::size_t i = 0; i + 1 < list.size(); i++) {
                    list[i]->setEventFlags(list[i]->getEventFlags() |
                                           static_cast<std::int32_t>(EventFlag::TX_PENDING.getFlag()));
                }
            }
        }

        for (const auto &[source, list] : events) {
            publisher_->publishEvents(list);
        }

        published_ = orders;

        // The changed quotes, and an empty one for an exchange that has no orders any more.
        auto quotes = toQuotes(book);
        std::vector<std::shared_ptr<Quote>> changed{};

        for (const auto &[exchange, value] : quotes) {
            const auto it = publishedQuotes_.find(exchange);

            if (it == publishedQuotes_.end() || !(it->second == value)) {
                changed.push_back(makeQuote(exchange, value));
            }
        }

        for (const auto &[exchange, value] : publishedQuotes_) {
            if (!quotes.contains(exchange)) {
                changed.push_back(makeQuote(exchange, {}));
            }
        }

        if (!changed.empty()) {
            publisher_->publishEvents(changed);
        }

        publishedQuotes_ = std::move(quotes);
    }
};

// Publishes a changing book to a local hub and shows it until Ctrl+C or --duration.
int runOffline(const Options &options) {
    const auto executor = InPlaceExecutor::create();
    const auto hub = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::LOCAL_HUB)->withExecutor(executor)->build();
    const auto model = OrderBookModel::create();
    const auto book = std::make_shared<SharedBook>();
    const auto depth = options.depth;
    const Screen screen{};
    BookPrinter printer{screen, options, "a local hub"};
    BookSimulation simulation{};
    BookPublisher publisher{hub->getPublisher(), options.symbol};
    const RunTime runTime{options.durationSeconds};

    model->setFilter(options.filter);
    model->setLotSize(options.lotSize);
    model->setSymbol(options.symbol);
    // The listener runs on the executor of the hub, in this thread (processAllPendingTasks below).
    model->addListener([book, depth, sources = options.sources](const OrderBookModel &m) {
        book->update(m, depth, sources);
    });
    model->attach(hub->getFeed());

    for (auto nextStep = std::chrono::steady_clock::now(); runTime.goesOn();) {
        if (std::chrono::steady_clock::now() >= nextStep) {
            publisher.publish(simulation);
            simulation.step();
            nextStep += 300ms;
        }

        executor->processAllPendingTasks();
        printer.draw(book->get());
        std::this_thread::sleep_for(50ms);
    }

    printer.draw(book->get(), true);
    model->close();
    hub->close();

    return 0;
}

// Shows the book of the feed until Ctrl+C or --duration.
int runOnline(const Options &options) {
    const auto endpoint = DXEndpoint::newBuilder()->withRole(DXEndpoint::Role::FEED)->build();
    const auto model = OrderBookModel::create();
    const auto book = std::make_shared<SharedBook>();
    const auto depth = options.depth;
    const Screen screen{};
    BookPrinter printer{screen, options, options.address};
    const RunTime runTime{options.durationSeconds};

    model->setFilter(options.filter);
    model->setLotSize(options.lotSize);
    model->setSymbol(options.symbol);
    // The listener runs on the executor of the endpoint; it reads the model there, as the model requires.
    model->addListener([book, depth, sources = options.sources](const OrderBookModel &m) {
        book->update(m, depth, sources);
    });
    model->attach(endpoint->getFeed());
    endpoint->connect(options.address);
    printer.draw(book->get(), true);

    while (runTime.goesOn()) {
        printer.draw(book->get());
        std::this_thread::sleep_for(50ms);
    }

    printer.draw(book->get(), true);
    model->close();
    endpoint->close();

    return 0;
}

int main(int argc, char **argv) {
    std::signal(SIGINT, onStopSignal);
    std::signal(SIGTERM, onStopSignal);

    try {
        const auto options = parseOptions(argc, argv);

        return options.address.empty() ? runOffline(options) : runOnline(options);
    } catch (const std::invalid_argument &e) {
        std::cerr << e.what() << std::endl;
        printUsage();

        return 1;
    } catch (const std::exception &e) {
        std::cerr << e.what() << std::endl;

        return 1;
    }
}
