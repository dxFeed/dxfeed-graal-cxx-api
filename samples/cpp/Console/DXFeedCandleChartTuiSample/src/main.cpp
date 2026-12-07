// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The terminal twin of DXFeedCandleChartSample (cpp/UI): the same store and mailbox of candles, drawn by Portals.

#include "Indicators.hpp" // RSI and MACD.

#include <CandleFeed.hpp> // The store, the mailbox, the periods and the feed helpers of DXFeedCandleChartSample.
#include <common/UiText.hpp> // dxfeed::ui::connectionText of the UI samples.

#include <tui/TuiSupport.hpp>

#include <dxfeed_graal_cpp_api/api.hpp>

#include <portals/ui.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <format>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace dxfcpp;
using dxfeed::candle_chart_sample::CandleMailbox;
using dxfeed::candle_chart_sample::CandleRow;
using dxfeed::candle_chart_sample::DEFAULT_PERIOD;
using dxfeed::candle_chart_sample::PERIODS;
using dxfeed::candle_chart_sample::toRow;
using dxfeed::candle_chart_sample::ViewState;

namespace {

constexpr std::size_t MAX_CANDLES = 1000;
constexpr portals::SchedulerTime REFRESH_PERIOD_MS = 100;
constexpr std::int32_t CANDLE_GAP = 1;
constexpr std::size_t RSI_PERIOD = 14;
constexpr std::size_t MACD_FAST = 12;
constexpr std::size_t MACD_SLOW = 26;
constexpr std::size_t MACD_SIGNAL = 9;

std::string lower(std::string value) {
    std::ranges::transform(value, value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });

    return value;
}

/// The index of the period with the label (the case is ignored), or nothing.
std::optional<std::size_t> findPeriod(const std::string &label) {
    const auto found = std::ranges::find_if(PERIODS, [&](const auto &choice) {
        return lower(choice.label) == lower(label);
    });

    if (found == PERIODS.end()) {
        return std::nullopt;
    }

    return static_cast<std::size_t>(found - PERIODS.begin());
}

/// A symbol and the label of the period that it carries (AAPL{=1m}), if any.
struct SymbolAndPeriod {
    std::string symbol{};
    std::optional<std::string> period{};
};

SymbolAndPeriod splitPeriod(std::string text) {
    if (const auto open = text.find("{="); open != std::string::npos && text.back() == '}') {
        return {dxfeed::ui::trim(text.substr(0, open)), text.substr(open + 2, text.size() - open - 3)};
    }

    return {std::move(text), std::nullopt};
}

/**
 * Owns the dxFeed model of the scene and converts its callbacks into updates of the mailbox (see FeedController of
 * DXFeedCandleChartSample, which this one repeats without the window).
 */
class FeedController final {
    std::shared_ptr<DXEndpoint> endpoint_{DXEndpoint::getInstance()};
    std::shared_ptr<DXFeed> feed_{DXFeed::getInstance()};
    std::shared_ptr<CandleMailbox> mailbox_{std::make_shared<CandleMailbox>(MAX_CANDLES)};
    std::shared_ptr<TimeSeriesTxModel<Candle>> model_{};
    std::size_t stateListenerId_{};

    public:
    FeedController() {
        const std::weak_ptr weakMailbox{mailbox_};

        mailbox_->publishConnection(dxfeed::ui::connectionText(endpoint_->getState()));
        stateListenerId_ = endpoint_->addStateChangeListener([weakMailbox](auto, auto newState) {
            if (const auto mailbox = weakMailbox.lock()) {
                mailbox->publishConnection(dxfeed::ui::connectionText(newState));
            }
        });
    }

    ~FeedController() {
        endpoint_->removeStateChangeListener(stateListenerId_);
        model_.reset();
    }

    FeedController(const FeedController &) = delete;
    FeedController &operator=(const FeedController &) = delete;

    void subscribe(const std::string &symbol, std::size_t periodIndex) {
        model_.reset();

        if (symbol.empty()) {
            mailbox_->reset("");

            return;
        }

        const auto &choice = PERIODS.at(periodIndex);

        try {
            const auto candleSymbol = CandleSymbol::valueOf(symbol, choice.period);
            const auto generation = mailbox_->reset(candleSymbol.toString());
            const auto fromTime = now() - std::chrono::duration_cast<std::chrono::milliseconds>(choice.history).count();
            const std::weak_ptr weakMailbox{mailbox_};

            model_ = TimeSeriesTxModel<Candle>::newBuilder()
                         ->withBatchProcessing(true)
                         ->withSnapshotProcessing(true)
                         ->withFeed(feed_)
                         ->withFromTime(fromTime)
                         ->withSymbol(candleSymbol)
                         ->withListener([weakMailbox, generation](const std::vector<std::shared_ptr<Candle>> &events,
                                                                  bool isSnapshot) {
                             const auto mailbox = weakMailbox.lock();

                             if (!mailbox) {
                                 return;
                             }

                             std::vector<CandleRow> rows;
                             rows.reserve(events.size());
                             std::ranges::transform(events, std::back_inserter(rows), toRow);
                             mailbox->publishCandles(generation, rows, isSnapshot);
                         })
                         ->build();
        } catch (const std::exception &error) {
            model_.reset();
            mailbox_->reset("");
            mailbox_->publishError(std::string{"Cannot subscribe to '"} + symbol + "': " + error.what());
        }
    }

    [[nodiscard]] std::optional<ViewState> takeViewIfChanged() const {
        return mailbox_->takeIfDirty();
    }
};

/// A row of the chart models: a candle, or a gap when the candle has no trades.
struct CandleView {
    std::optional<portals::Ohlc> prices{};
    double volume{};
    /// The histogram of MACD, or NaN while the indicator warms up.
    double histogram{dxfeed::candle_chart_tui::NOT_A_NUMBER};
};

/// A row of the model of the RSI chart: a column of the chart (not a candle) and the value in it, or NaN.
struct RsiPoint {
    double value{dxfeed::candle_chart_tui::NOT_A_NUMBER};
};

CandleView toView(const CandleRow &row) {
    CandleView view{.volume = std::isnan(row.volume) ? 0.0 : row.volume};

    if (std::isfinite(row.open) && std::isfinite(row.high) && std::isfinite(row.low) && std::isfinite(row.close)) {
        view.prices = portals::Ohlc{row.open, row.high, row.low, row.close};
    }

    return view;
}

/// The bar of the MACD histogram: a candle from zero to the value, so that its colour is the sign (green: positive).
std::optional<portals::Ohlc> histogramBar(const CandleView &view) {
    if (!std::isfinite(view.histogram)) {
        return std::nullopt;
    }

    return view.histogram < 0.0 ? portals::Ohlc{0.0, 0.0, view.histogram, view.histogram}
                                : portals::Ohlc{0.0, view.histogram, 0.0, view.histogram};
}

std::optional<portals::Ohlc> rsiPoint(const RsiPoint &point) {
    return std::isfinite(point.value) ? std::optional{portals::Ohlc{point.value, point.value, point.value, point.value}}
                                      : std::nullopt;
}

/**
 * The columns of the RSI chart. A candle k is in the column k * (CANDLE_GAP + 1) of the candle charts, but a line chart
 * has a column per row of its model and joins only the neighbours (a gap would break the line), so the columns between
 * the candles hold the values on the straight line between the neighbouring candles.
 *
 * @param values The values of the shown candles, the oldest first; NaN is a gap.
 * @return The values of the columns, from the column of the oldest candle to the column of the newest one.
 */
std::vector<double> rsiColumns(std::span<const double> values) {
    constexpr auto STRIDE = static_cast<std::size_t>(CANDLE_GAP + 1);
    std::vector<double> columns;
    columns.reserve(values.size() * STRIDE);

    for (std::size_t k = 0; k < values.size(); ++k) {
        columns.push_back(values[k]);

        if (k + 1 == values.size()) {
            break;
        }

        for (std::size_t step = 1; step < STRIDE; ++step) {
            columns.push_back(std::isfinite(values[k]) && std::isfinite(values[k + 1])
                                  ? values[k] + (values[k + 1] - values[k]) * static_cast<double>(step) /
                                                    static_cast<double>(STRIDE)
                                  : dxfeed::candle_chart_tui::NOT_A_NUMBER);
        }
    }

    return columns;
}

/**
 * The time scale under the charts: the start time of every few candles, written from the column of its candle.
 *
 * @param candles The candles shown, the oldest first; the candle k is in the column k * (CANDLE_GAP + 1).
 * @param width The width of the charts in cells.
 * @param intraday Whether the period is shorter than a day: MM-DD HH:MM then, YYYY-MM-DD in UTC otherwise.
 * @return The scale, exactly as wide as the charts.
 */
std::string timeScale(std::span<const CandleRow> candles, std::int32_t width, bool intraday) {
    const auto columns = static_cast<std::size_t>(std::max(width, 0));
    std::string scale(columns, ' ');
    std::size_t nextFree = 0; // The first column that the next time may take: three spaces between the times.

    for (std::size_t k = 0; k < candles.size(); ++k) {
        const auto column = k * static_cast<std::size_t>(CANDLE_GAP + 1);

        if (column < nextFree) {
            continue;
        }

        // MM-DD HH:MM of the local time, or YYYY-MM-DD in UTC.
        const auto text =
            intraday ? dxfeed::tui::dateTime(candles[k].time).substr(5) : dxfeed::tui::utcDate(candles[k].time);

        if (column + text.size() > columns) {
            break;
        }

        scale.replace(column, text.size(), text);
        nextFree = column + text.size() + 3;
    }

    return scale;
}

/**
 * The scene: a title, the fields of the parameters, a status line, the last candle, the candles, the volume bars and
 * the optional RSI and MACD panels under them, and the time scale. The feed threads change the mailbox; a timer of the
 * UI scheduler takes the view when it has changed (or the terminal was resized), cuts the newest candles that fit the
 * width of the chart and publishes them as a new snapshot of the models.
 *
 * Keys: while the charts have the focus (they have it at the start), 1-6 change the period, r and m switch RSI and MACD
 * on and off, q or Esc quits. Tab and Shift+Tab move the focus between the charts and the fields; Enter in a field
 * applies both fields; Esc in a field drops the changes and returns the focus to the charts; Ctrl+C and F10 quit
 * anywhere. Portals offers a typed character to the scene before the focused widget, so the scene lets the characters
 * pass while a field has the focus.
 */
class Presentation final {
    std::string symbol_;
    std::size_t periodIndex_;
    bool ascii_;
    dxfeed::tui::ModelFeeder<CandleView> feeder_{};
    portals::ManagedModel<CandleView> model_{};
    dxfeed::tui::ModelFeeder<RsiPoint> rsiFeeder_{};
    portals::ManagedModel<RsiPoint> rsiModel_{};
    portals::ui::Ref<portals::Label> title_{};
    portals::ui::Ref<portals::LineEdit> symbolEdit_{};
    portals::ui::Ref<portals::LineEdit> periodEdit_{};
    portals::ui::Ref<portals::Label> status_{};
    portals::ui::Ref<portals::Label> last_{};
    portals::ui::Ref<portals::Column> charts_{};
    portals::ui::Ref<portals::Chart<CandleView>> prices_{};
    portals::ui::Ref<portals::Chart<CandleView>> volumes_{};
    portals::ui::Ref<portals::Column> rsiPanel_{};
    portals::ui::Ref<portals::Label> rsiCaption_{};
    portals::ui::Ref<portals::Column> macdPanel_{};
    portals::ui::Ref<portals::Label> macdCaption_{};
    portals::ui::Ref<portals::Label> scale_{};
    portals::Application *app_{};
    std::optional<portals::ActionBinding> chartsStop_{};
    std::unique_ptr<FeedController> controller_{};
    std::unique_ptr<dxfeed::tui::PeriodicTask> task_{};
    ViewState view_{};
    std::string notice_{};
    double low_{};
    double high_{};
    bool rsiOn_{};
    bool macdOn_{};
    bool focusCharts_{};
    std::int32_t visible_{};
    std::int32_t width_{80};

    /// The width of the price chart in cells, or the previous one when it is not known yet.
    std::int32_t chartWidth() {
        auto layout = portals::LayoutSnapshot::capture(app_->tree(), prices_.node());

        if (layout) {
            if (const auto size = layout->viewport(prices_.node()); size && size->width > 0) {
                width_ = size->width;
            }
        }

        return width_;
    }

    /// The timer: moves the focus requested by an input, then updates the charts.
    void tick() {
        if (focusCharts_) {
            focusCharts_ = false;
            // A failure leaves the focus where it is: the user moves it with Tab.
            (void)app_->router().setFocus(charts_.node());
        }

        refresh();
    }

    void refresh() {
        const auto changed = controller_->takeViewIfChanged();
        const auto width = chartWidth();
        const auto visible = (width + CANDLE_GAP) / (CANDLE_GAP + 1);

        if (changed) {
            view_ = *changed;
        } else if (visible == visible_) {
            feeder_.flush();
            rsiFeeder_.flush();

            return;
        }

        visible_ = visible;

        const auto &candles = view_.candles;
        const auto first = candles.size() > static_cast<std::size_t>(visible)
                               ? candles.size() - static_cast<std::size_t>(visible)
                               : std::size_t{};

        // The indicators are computed over the whole history, then the same tail as of the candles is cut.
        std::vector<double> closes;
        closes.reserve(candles.size());

        for (const auto &candle : candles) {
            const auto prices = toView(candle).prices;

            closes.push_back(prices ? prices->close : dxfeed::candle_chart_tui::NOT_A_NUMBER);
        }

        const auto rsi = dxfeed::candle_chart_tui::rsi(closes, RSI_PERIOD);
        const auto macd = dxfeed::candle_chart_tui::macd(closes, MACD_FAST, MACD_SLOW, MACD_SIGNAL);

        std::vector<portals::ModelRow<CandleView>> rows;
        rows.reserve(candles.size() - first);

        double low = std::numeric_limits<double>::infinity();
        double high = -std::numeric_limits<double>::infinity();

        for (std::size_t i = first; i < candles.size(); ++i) {
            auto view = toView(candles[i]);
            view.histogram = macd.histogram[i];

            if (view.prices) {
                low = std::min(low, view.prices->low);
                high = std::max(high, view.prices->high);
            }

            rows.push_back({{static_cast<std::uint64_t>(i - first) + 1, 1}, view});
        }

        std::vector<portals::ModelRow<RsiPoint>> rsiRows;
        const auto columns = rsiColumns(std::span{rsi}.subspan(first));
        rsiRows.reserve(columns.size());

        for (const auto value : columns) {
            rsiRows.push_back({{static_cast<std::uint64_t>(rsiRows.size()) + 1, 1}, RsiPoint{value}});
        }

        feeder_.publish(std::move(rows));
        rsiFeeder_.publish(std::move(rsiRows));

        low_ = low;
        high_ = high;
        showStatus();
        last_.text() = dxfeed::tui::clean(lastLine());

        const auto newest = candles.empty() ? dxfeed::candle_chart_tui::NOT_A_NUMBER : rsi.back();

        rsiCaption_.text() = std::isfinite(newest) ? std::format("RSI({}) {:.1f}", RSI_PERIOD, newest)
                                                   : std::format("RSI({}) -", RSI_PERIOD);
        macdCaption_.text() = std::format("MACD({},{},{}) hist {}", MACD_FAST, MACD_SLOW, MACD_SIGNAL,
                                          dxfeed::tui::number(candles.empty() ? dxfeed::candle_chart_tui::NOT_A_NUMBER
                                                                              : macd.histogram.back()));
        scale_.text() = timeScale(std::span{candles}.subspan(first), width, intraday());
    }

    /// Whether the period is shorter than a day: the times of the candles matter then, not only the dates.
    bool intraday() const {
        return PERIODS.at(periodIndex_).period.getPeriodIntervalMillis() < 24 * 60 * 60 * 1000;
    }

    /// The message about the last input, or else the state of the subscription.
    void showStatus() {
        status_.text() = dxfeed::tui::clean(notice_.empty() ? statusLine() : notice_);
    }

    std::string statusLine() const {
        if (!view_.error.empty()) {
            return view_.error;
        }

        if (view_.symbol.empty()) {
            return view_.connection + ". No symbol";
        }

        if (view_.candles.empty()) {
            return std::format("{}. Waiting for the candles of {}...", view_.connection, view_.symbol);
        }

        return std::format("{}. {}: {} candles, shown {} .. {}", view_.connection, view_.symbol, view_.candles.size(),
                           dxfeed::tui::number(low_), dxfeed::tui::number(high_));
    }

    /// The last candle, or an empty line while there are none.
    std::string lastLine() const {
        if (!view_.error.empty() || view_.candles.empty()) {
            return {};
        }

        const auto &last = view_.candles.back();
        const auto time = intraday() ? dxfeed::tui::dateTime(last.time) : dxfeed::tui::utcDate(last.time);

        return std::format("Last {}  O {}  H {}  L {}  C {}  V {}", time, dxfeed::tui::number(last.open),
                           dxfeed::tui::number(last.high), dxfeed::tui::number(last.low),
                           dxfeed::tui::number(last.close), dxfeed::tui::volume(last.volume));
    }

    /// Puts the applied values into the fields.
    void showFields() {
        symbolEdit_.text() = symbol_;
        periodEdit_.text() = PERIODS.at(periodIndex_).label;
    }

    /// Subscribes to what the fields say; an invalid input is reported in the status line and changes nothing.
    void apply() {
        auto parts = splitPeriod(dxfeed::ui::trim(dxfeed::tui::fieldText(symbolEdit_)));
        // The period that the symbol carries (AAPL{=1m}) wins over the field.
        const auto label =
            parts.period ? dxfeed::ui::trim(*parts.period) : dxfeed::ui::trim(dxfeed::tui::fieldText(periodEdit_));
        const auto index = findPeriod(label);

        if (parts.symbol.empty()) {
            notice_ = "The symbol is empty";
        } else if (!index) {
            notice_ = std::format("Unknown period '{}'; use 1m, 5m, 15m, 1h, 1D or 1W", label);
        } else {
            notice_.clear();
            symbol_ = parts.symbol;
            periodIndex_ = *index;
            controller_->subscribe(symbol_, periodIndex_);
            showFields();
            focusCharts_ = true;
        }

        showStatus();
    }

    /// Switches to another period of the same symbol.
    void selectPeriod(std::size_t index) {
        if (index == periodIndex_ || index >= PERIODS.size() || !controller_) {
            return;
        }

        periodIndex_ = index;
        notice_.clear();
        showFields();
        controller_->subscribe(symbol_, periodIndex_);
        refresh();
    }

    /// Shows or hides the panel; a hidden panel takes no room, so the other charts grow.
    void setPanel(portals::ui::Ref<portals::Column> &panel, bool on) {
        (void)app_->tree().setVisible(panel.node(), on);
    }

    /// The interceptor of the scene: it runs before the focused widget and returns true for the keys it takes.
    std::expected<bool, portals::ManagedError> handleInput(const portals::InputEvent &event) {
        if (dxfeed::tui::isQuitEverywhere(event)) {
            app_->requestStop();

            return true;
        }

        const bool inField = dxfeed::tui::hasFocus(*app_, symbolEdit_) || dxfeed::tui::hasFocus(*app_, periodEdit_);

        if (dxfeed::tui::isPlainKey(event, portals::InputKey::ESCAPE)) {
            if (!inField) {
                app_->requestStop();

                return true;
            }

            notice_.clear();
            showFields();
            showStatus();
            (void)app_->router().setFocus(charts_.node());

            return true;
        }

        const auto typed = dxfeed::tui::typedCharacter(event);

        if (inField || typed == char32_t{}) {
            return false;
        }

        if (typed == U'q' || typed == U'Q') {
            app_->requestStop();

            return true;
        }

        if (typed == U'r' || typed == U'R') {
            rsiOn_ = !rsiOn_;
            setPanel(rsiPanel_, rsiOn_);

            return true;
        }

        if (typed == U'm' || typed == U'M') {
            macdOn_ = !macdOn_;
            setPanel(macdPanel_, macdOn_);

            return true;
        }

        if (typed >= U'1' && typed <= U'6') {
            selectPeriod(static_cast<std::size_t>(typed - U'1'));

            return true;
        }

        return false;
    }

    public:
    Presentation(std::string symbol, std::size_t periodIndex, bool ascii)
        : symbol_(std::move(symbol)), periodIndex_(periodIndex), ascii_(ascii) {
    }

    portals::ui::Description<portals::Column> recipe(portals::ManagedScene &owner, portals::Application &app) {
        using namespace portals;

        app_ = &app;
        model_ = dxfeed::tui::take(owner.model<CandleView>(feeder_.initial()), "make the model");
        feeder_.bind(model_);
        rsiModel_ = dxfeed::tui::take(owner.model<RsiPoint>(rsiFeeder_.initial()), "make the model of RSI");
        rsiFeeder_.bind(rsiModel_);

        const std::string periodLabel = PERIODS.at(periodIndex_).label;
        const auto glyphs = ascii_ ? ChartGlyphSet::ASCII : ChartGlyphSet::BOX_DRAWING;
        // The options are filled member by member: a partial designated initializer trips -Wmissing-field-initializers.
        ChartOptions priceOptions;
        priceOptions.mode = ChartMode::CANDLES;
        priceOptions.width_policy = app.widthPolicy();
        priceOptions.glyph_set = glyphs;
        priceOptions.candle_gap = CANDLE_GAP;
        // A volume bar is a candle from zero to the volume, so that the chart draws a filled column.
        ChartOptions volumeOptions = priceOptions;
        volumeOptions.rising = CellStyle{RgbColor{90, 130, 210}, {}, false, false, false};
        // The bars of MACD are drawn in the same way, the colour of a bar is the sign of the value.
        ChartOptions macdOptions = priceOptions;
        // RSI is a line with a fixed scale; the chart ignores candle_gap in this mode (see rsiColumns).
        ChartOptions rsiOptions;
        rsiOptions.mode = ChartMode::LINE;
        rsiOptions.y_range = ChartRange{0.0, 100.0};
        rsiOptions.width_policy = app.widthPolicy();
        rsiOptions.glyph_set = glyphs;
        rsiOptions.line = CellStyle{RgbColor{200, 150, 240}, {}, false, false, false};

        ui::ChartConfig<CandleView> priceConfig;
        priceConfig.options = priceOptions;
        ui::ChartConfig<CandleView> volumeConfig;
        volumeConfig.options = volumeOptions;
        ui::ChartConfig<CandleView> macdConfig;
        macdConfig.options = macdOptions;
        ui::ChartConfig<RsiPoint> rsiConfig;
        rsiConfig.options = rsiOptions;

        // clang-format off
        return ui::vbox(LinearOptions{.padding = {.left = 1, .right = 1}},
            ui::label(title_, "DXFeed Candle Chart | 1-6 period  r RSI  m MACD  Tab fields  Enter apply  q quit",
                      dxfeed::tui::titleStyle()),
            ui::hbox(
                ui::label("Symbol ", dxfeed::tui::dimStyle()),
                ui::lineEdit(symbolEdit_, std::string_view{symbol_}, dxfeed::tui::inputConfig()).width(18),
                ui::label("  Period ", dxfeed::tui::dimStyle()),
                ui::lineEdit(periodEdit_, std::string_view{periodLabel}, dxfeed::tui::inputConfig()).width(8)),
            ui::label(status_, "Starting...", dxfeed::tui::statusStyle()),
            ui::label(last_, "", dxfeed::tui::accentStyle()),
            ui::vbox(charts_, LinearOptions{},
                ui::vbox(ui::chart(prices_, model_,
                                   [](const CandleView &view) {
                                       return view.prices;
                                   },
                                   priceConfig)).flexY(3),
                ui::label("Volume", dxfeed::tui::dimStyle()),
                ui::vbox(ui::chart(volumes_, model_,
                                   [](const CandleView &view) {
                                       return view.prices ? std::optional{Ohlc{0.0, view.volume, 0.0, view.volume}}
                                                          : std::nullopt;
                                   },
                                   volumeConfig)).flexY(1),
                ui::vbox(rsiPanel_, LinearOptions{},
                    ui::label(rsiCaption_, "", dxfeed::tui::dimStyle()),
                    ui::vbox(ui::chart(rsiModel_, rsiPoint, rsiConfig)).flexY(1)).flexY(1).visible(false),
                ui::vbox(macdPanel_, LinearOptions{},
                    ui::label(macdCaption_, "", dxfeed::tui::dimStyle()),
                    ui::vbox(ui::chart(model_, histogramBar, macdConfig)).flexY(1)).flexY(1).visible(false)).flexY(1),
            ui::label(scale_, "", dxfeed::tui::dimStyle()));
        // clang-format on
    }

    std::expected<void, portals::ManagedError> configure(portals::ManagedScene &scene, portals::Application &app) {
        // The charts take the focus when no field has it, so that the keys of the scene work (Portals has no empty
        // focus: it recovers to the first focusable widget).
        chartsStop_.emplace(dxfeed::tui::take(
            app.router().bind(charts_.node(),
                              [](portals::Column &, const portals::RoutedEvent &) {
                                  return portals::EventReply::IGNORED;
                              },
                              true),
            "make the charts focusable"));
        dxfeed::tui::take(app.router().setFocus(charts_.node()), "focus the charts");
        dxfeed::tui::take(scene.onInput([this](const portals::InputEvent &event) {
                              return handleInput(event);
                          }),
                          "handle the keys");

        controller_ = std::make_unique<FeedController>();
        controller_->subscribe(symbol_, periodIndex_);
        task_ = std::make_unique<dxfeed::tui::PeriodicTask>(app, REFRESH_PERIOD_MS, [this] {
            tick();
        });
        task_->start();

        return {};
    }

    /// Called when the editing of a field ends: Enter applies the fields, losing the focus does not.
    void editingFinished(const portals::EditingFinishedEvent &event) {
        if (event.reason == portals::EditingFinishedReason::ENTER) {
            apply();
        }
    }

    /// Stops the timer and closes the feed before the scene retires its model.
    void stop() {
        if (task_) {
            task_->stop();
        }

        controller_.reset();
        task_.reset();
        chartsStop_.reset();
    }

    [[nodiscard]] const portals::ui::Ref<portals::LineEdit> &symbolEdit() const {
        return symbolEdit_;
    }

    [[nodiscard]] const portals::ui::Ref<portals::LineEdit> &periodEdit() const {
        return periodEdit_;
    }
};

int run(std::string symbol, std::size_t periodIndex, bool ascii) {
    using namespace portals;

    // Disable the QD logging: it would write over the screen.
    Logging::init();

    auto presentation = std::make_shared<Presentation>(std::move(symbol), periodIndex, ascii);
    auto scene = ui::scene([presentation](ManagedScene &owner, Application &app) {
        return presentation->recipe(owner, app);
    });

    // clang-format off
    scene
        | ui::onEditingFinished(presentation->symbolEdit(), [presentation](const EditingFinishedEvent &event) {
              presentation->editingFinished(event);
          })
        | ui::onEditingFinished(presentation->periodEdit(), [presentation](const EditingFinishedEvent &event) {
              presentation->editingFinished(event);
          })
        | ui::configure([presentation](ManagedScene &owner, Application &app) {
              return presentation->configure(owner, app);
          });
    // clang-format on
    scene.onStop([presentation] {
        presentation->stop();
    });

    return scene | ui::runApp();
}

void usage() {
    std::cout << "Usage: DXFeedCandleChartTuiSample [symbol] [period] [--ascii]\n"
                 "Draws the candles and the volume of the symbol (AAPL by default). The period is 1m, 5m, 15m, 1h, 1D\n"
                 "(by default) or 1W; the symbol may carry it: AAPL{=1m}. --ascii draws with ASCII characters. The\n"
                 "endpoint is set by dxfeed.system.properties of the working directory.\n"
                 "Keys: 1-6 change the period; r and m switch the RSI(14) and MACD(12,26,9) panels (off at first);\n"
                 "Tab moves the focus to the Symbol and Period fields, Enter applies them, Esc drops the changes.\n"
                 "While a field has the focus, the keys type into it. Quit: q or Esc (the focus is not in a field),\n"
                 "Ctrl+C or F10.\n";
}

} // namespace

int main(int argc, char *argv[]) {
    std::string symbol = "AAPL";
    std::optional<std::size_t> periodIndex{};
    bool ascii = false;
    int positional = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];

        if (argument == "-h" || argument == "--help") {
            usage();

            return 0;
        }

        if (argument == "--ascii") {
            ascii = true;

            continue;
        }

        if (positional == 0) {
            // The symbol may carry the period: AAPL{=1m}.
            auto parts = splitPeriod(argument);
            symbol = std::move(parts.symbol);

            if (parts.period) {
                periodIndex = findPeriod(*parts.period);

                if (!periodIndex) {
                    std::cerr << "Unknown period '" << *parts.period << "'; use 1m, 5m, 15m, 1h, 1D or 1W\n";

                    return 1;
                }
            }
        } else if (positional == 1) {
            periodIndex = findPeriod(argument);

            if (!periodIndex) {
                std::cerr << "Unknown period '" << argument << "'; use 1m, 5m, 15m, 1h, 1D or 1W\n";

                return 1;
            }
        } else {
            usage();

            return 1;
        }

        ++positional;
    }

    try {
        return run(std::move(symbol), periodIndex.value_or(DEFAULT_PERIOD), ascii);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
