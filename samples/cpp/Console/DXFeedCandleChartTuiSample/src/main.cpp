// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The terminal twin of DXFeedCandleChartSample (cpp/UI): the same store and mailbox of candles, drawn by Portals.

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
};

CandleView toView(const CandleRow &row) {
    CandleView view{.volume = std::isnan(row.volume) ? 0.0 : row.volume};

    if (std::isfinite(row.open) && std::isfinite(row.high) && std::isfinite(row.low) && std::isfinite(row.close)) {
        view.prices = portals::Ohlc{row.open, row.high, row.low, row.close};
    }

    return view;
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
 * The scene: a title, a status line, the last candle, the candles, the volume bars under them and the time scale. The
 * feed threads change the mailbox; a timer of the UI scheduler takes the view when it has changed (or the terminal was
 * resized), cuts the newest candles that fit the width of the chart and publishes them as a new snapshot of the model.
 */
class Presentation final {
    std::string symbol_;
    std::size_t periodIndex_;
    bool ascii_;
    dxfeed::tui::ModelFeeder<CandleView> feeder_{};
    portals::ManagedModel<CandleView> model_{};
    portals::ui::Ref<portals::Label> title_{};
    portals::ui::Ref<portals::Label> status_{};
    portals::ui::Ref<portals::Label> last_{};
    portals::ui::Ref<portals::Chart<CandleView>> prices_{};
    portals::ui::Ref<portals::Chart<CandleView>> volumes_{};
    portals::ui::Ref<portals::Label> scale_{};
    portals::Application *app_{};
    std::unique_ptr<FeedController> controller_{};
    std::unique_ptr<dxfeed::tui::PeriodicTask> task_{};
    ViewState view_{};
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

    void refresh() {
        const auto changed = controller_->takeViewIfChanged();
        const auto width = chartWidth();
        const auto visible = (width + CANDLE_GAP) / (CANDLE_GAP + 1);

        if (changed) {
            view_ = *changed;
        } else if (visible == visible_) {
            feeder_.flush();

            return;
        }

        visible_ = visible;

        const auto &candles = view_.candles;
        const auto first = candles.size() > static_cast<std::size_t>(visible)
                               ? candles.size() - static_cast<std::size_t>(visible)
                               : std::size_t{};
        std::vector<portals::ModelRow<CandleView>> rows;
        rows.reserve(candles.size() - first);

        double low = std::numeric_limits<double>::infinity();
        double high = -std::numeric_limits<double>::infinity();

        for (std::size_t i = first; i < candles.size(); ++i) {
            const auto view = toView(candles[i]);

            if (view.prices) {
                low = std::min(low, view.prices->low);
                high = std::max(high, view.prices->high);
            }

            rows.push_back({{static_cast<std::uint64_t>(i - first) + 1, 1}, view});
        }

        feeder_.publish(std::move(rows));
        status_.text() = dxfeed::tui::clean(statusLine(low, high));
        last_.text() = dxfeed::tui::clean(lastLine());

        scale_.text() = timeScale(std::span{candles}.subspan(first), width, intraday());
    }

    /// Whether the period is shorter than a day: the times of the candles matter then, not only the dates.
    bool intraday() const {
        return PERIODS.at(periodIndex_).period.getPeriodIntervalMillis() < 24 * 60 * 60 * 1000;
    }

    std::string statusLine(double low, double high) const {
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
                           dxfeed::tui::number(low), dxfeed::tui::number(high));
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

    public:
    Presentation(std::string symbol, std::size_t periodIndex, bool ascii)
        : symbol_(std::move(symbol)), periodIndex_(periodIndex), ascii_(ascii) {
    }

    portals::ui::Description<portals::Column> recipe(portals::ManagedScene &owner, portals::Application &app) {
        using namespace portals;

        app_ = &app;
        model_ = dxfeed::tui::take(owner.model<CandleView>(feeder_.initial()), "make the model");
        feeder_.bind(model_);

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

        ui::ChartConfig<CandleView> priceConfig;
        priceConfig.options = priceOptions;
        ui::ChartConfig<CandleView> volumeConfig;
        volumeConfig.options = volumeOptions;

        // clang-format off
        return ui::vbox(LinearOptions{.padding = {.left = 1, .right = 1}},
            ui::label(title_, "DXFeed Candle Chart | 1-6: period (1m 5m 15m 1h 1D 1W) | q, Esc or Ctrl+C: quit",
                      dxfeed::tui::titleStyle()),
            ui::label(status_, "Starting...", dxfeed::tui::statusStyle()),
            ui::label(last_, "", dxfeed::tui::accentStyle()),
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
            ui::label(scale_, "", dxfeed::tui::dimStyle()));
        // clang-format on
    }

    std::expected<void, portals::ManagedError> configure(portals::Application &app) {
        controller_ = std::make_unique<FeedController>();
        controller_->subscribe(symbol_, periodIndex_);
        task_ = std::make_unique<dxfeed::tui::PeriodicTask>(app, REFRESH_PERIOD_MS, [this] {
            refresh();
        });
        task_->start();

        return {};
    }

    /// Switches to another period of the same symbol.
    void selectPeriod(std::size_t index) {
        if (index == periodIndex_ || index >= PERIODS.size() || !controller_) {
            return;
        }

        periodIndex_ = index;
        controller_->subscribe(symbol_, periodIndex_);
        refresh();
    }

    /// Stops the timer and closes the feed before the scene retires its model.
    void stop() {
        if (task_) {
            task_->stop();
        }

        controller_.reset();
        task_.reset();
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
        | ui::onKey("q | Escape | Ctrl+C | F10", ui::quit)
        | ui::onKey("1", [presentation] { presentation->selectPeriod(0); })
        | ui::onKey("2", [presentation] { presentation->selectPeriod(1); })
        | ui::onKey("3", [presentation] { presentation->selectPeriod(2); })
        | ui::onKey("4", [presentation] { presentation->selectPeriod(3); })
        | ui::onKey("5", [presentation] { presentation->selectPeriod(4); })
        | ui::onKey("6", [presentation] { presentation->selectPeriod(5); })
        | ui::configure([presentation](ManagedScene &, Application &app) {
              return presentation->configure(app);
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
                 "(by default) or 1W; the symbol may carry it: AAPL{=1m}. Keys 1-6 change the period.\n"
                 "--ascii draws with ASCII characters only. The endpoint is set by dxfeed.system.properties of the\n"
                 "working directory. Quit: q, Esc or Ctrl+C.\n";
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
            symbol = argument;

            // The symbol may carry the period: AAPL{=1m}.
            if (const auto open = symbol.find("{="); open != std::string::npos && symbol.back() == '}') {
                const auto label = symbol.substr(open + 2, symbol.size() - open - 3);

                periodIndex = findPeriod(label);

                if (!periodIndex) {
                    std::cerr << "Unknown period '" << label << "'; use 1m, 5m, 15m, 1h, 1D or 1W\n";

                    return 1;
                }

                symbol.resize(open);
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
