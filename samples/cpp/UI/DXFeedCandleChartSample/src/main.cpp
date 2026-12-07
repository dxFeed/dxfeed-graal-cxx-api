// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "CandleStore.hpp"

#include <dxfeed_graal_cpp_api/api.hpp>

#include <common/UiText.hpp>
#include <common/UiWindow.hpp>

#include <implot.h>
#include <implot_internal.h> // BeginItem, EndItem, FitThisFrame and FitPoint: the items of a custom plot

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <exception>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

using namespace dxfcpp;
using dxfeed::candle_chart_sample::CandleMailbox;
using dxfeed::candle_chart_sample::CandleRow;
using dxfeed::candle_chart_sample::ViewState;

namespace {

constexpr std::size_t MAX_CANDLES = 1000;

/// A period of the candles and the depth of history that is requested for it.
struct PeriodChoice {
    const char *label;
    CandlePeriod period;
    std::chrono::hours history;
};

// 1D and 15m are the periods of the Java DXFeedCandleChart sample; the others are the usual ones in between.
const std::array<PeriodChoice, 6> PERIODS{{
    {"1m", CandlePeriod::valueOf(1, CandleType::MINUTE), std::chrono::hours{2 * 24}},
    {"5m", CandlePeriod::valueOf(5, CandleType::MINUTE), std::chrono::hours{5 * 24}},
    {"15m", CandlePeriod::valueOf(15, CandleType::MINUTE), std::chrono::hours{15 * 24}},
    {"1h", CandlePeriod::valueOf(1, CandleType::HOUR), std::chrono::hours{60 * 24}},
    {"1D", CandlePeriod::DAY, std::chrono::hours{2 * 365 * 24}},
    {"1W", CandlePeriod::valueOf(1, CandleType::WEEK), std::chrono::hours{5 * 365 * 24}},
}};

constexpr std::size_t DEFAULT_PERIOD = 4;

CandleRow toRow(const std::shared_ptr<Candle> &event) {
    return CandleRow{
        .time = event->getTime(),
        .index = event->getIndex(),
        .open = event->getOpen(),
        .high = event->getHigh(),
        .low = event->getLow(),
        .close = event->getClose(),
        .volume = event->getVolume(),
        .remove = EventFlag::isRemove(event),
    };
}

std::string connectionText(DXEndpoint::State state) {
    switch (state) {
    case DXEndpoint::State::NOT_CONNECTED:
        return "Not connected";
    case DXEndpoint::State::CONNECTING:
        return "Connecting...";
    case DXEndpoint::State::CONNECTED:
        return "Connected";
    case DXEndpoint::State::CLOSED:
        return "Closed";
    }

    return {};
}

/**
 * Owns the dxFeed model of the window and converts its callbacks into UI state updates.
 *
 * The model is a TimeSeriesTxModel<Candle> of the candle symbol made of the symbol that the user entered and the chosen
 * period (AAPL{=15m}). A new symbol or period closes the model and builds a new one, so the history of the new symbol
 * comes as a snapshot.
 */
class FeedController final {
    std::shared_ptr<DXEndpoint> endpoint_{DXEndpoint::getInstance()};
    std::shared_ptr<DXFeed> feed_{DXFeed::getInstance()};
    std::shared_ptr<CandleMailbox> mailbox_{std::make_shared<CandleMailbox>(MAX_CANDLES)};
    std::shared_ptr<TimeSeriesTxModel<Candle>> model_{};
    std::size_t stateListenerId_{};

    public:
    /// Installs the listener of the state of the connection; it feeds the status line.
    FeedController() {
        const std::weak_ptr weakMailbox{mailbox_};

        stateListenerId_ = endpoint_->addStateChangeListener([weakMailbox](auto, auto newState) {
            if (const auto mailbox = weakMailbox.lock()) {
                mailbox->publishConnection(connectionText(newState));
            }
        });

        // The current state is read after the listener is installed: a transition between the two calls is not lost.
        mailbox_->publishConnection(connectionText(endpoint_->getState()));
    }

    /// Removes the listener and closes the model (its destructor closes it).
    ~FeedController() {
        endpoint_->removeStateChangeListener(stateListenerId_);
        model_.reset();
    }

    FeedController(const FeedController &) = delete;
    FeedController &operator=(const FeedController &) = delete;

    /**
     * Switches the chart to a new symbol and period.
     *
     * The previous model is closed before the mailbox is reset. An empty symbol clears the chart and leaves no model
     * active. A symbol that cannot be a candle symbol, or a model that cannot be built, leaves no model active and puts
     * the reason into the status line.
     *
     * @param symbol The symbol entered by the user; leading and trailing whitespace is removed.
     * @param periodIndex The index of the period in PERIODS.
     */
    void subscribe(std::string symbol, std::size_t periodIndex) {
        symbol = dxfeed::ui::trim(std::move(symbol));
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

    /**
     * Returns a new detached view only when a feed callback or a subscription change modified the visible state.
     *
     * @return Updated UI data, or std::nullopt when no redraw data needs to be copied.
     */
    [[nodiscard]] std::optional<ViewState> takeViewIfChanged() const {
        return mailbox_->takeIfDirty();
    }
};

/// Creates the ImPlot context after the ImGui one and destroys it before.
class ImPlotContextHandle final {
    public:
    ImPlotContextHandle() {
        ImPlot::CreateContext();
        ImPlot::GetStyle().UseLocalTime = true;
    }

    ~ImPlotContextHandle() {
        ImPlot::DestroyContext();
    }

    ImPlotContextHandle(const ImPlotContextHandle &) = delete;
    ImPlotContextHandle &operator=(const ImPlotContextHandle &) = delete;
};

/**
 * Formats a volume in the fixed-point notation with the thousands separated: 47,184,000.
 *
 * A fractional volume (of a currency or a crypto pair) keeps two decimals: 1,234.50; ".00" is dropped.
 *
 * @param volume The volume.
 * @return The text of the volume.
 */
std::string formatVolume(double volume) {
    std::array<char, 64> buffer{};
    const auto length = std::snprintf(buffer.data(), buffer.size(), "%.2f", volume);

    if (length <= 0 || static_cast<std::size_t>(length) >= buffer.size()) {
        return std::to_string(volume);
    }

    std::string text{buffer.data(), static_cast<std::size_t>(length)};

    // The decimals are compared as text: -Wfloat-equal forbids comparing the value with its integral part.
    if (text.ends_with(".00")) {
        text.resize(text.size() - 3);
    }

    const std::size_t digitsBegin = text.starts_with('-') ? 1U : 0U;
    const auto point = text.find('.');

    for (auto position = point == std::string::npos ? text.size() : point; position > digitsBegin + 3;
         position -= 3) {
        text.insert(position - 3, 1, ',');
    }

    return text;
}

/// Formats a tick of the volume axis for ImPlot as formatVolume does.
int formatVolumeTick(double value, char *buffer, int size, void * /*userData*/) {
    return std::snprintf(buffer, static_cast<std::size_t>(size), "%s", formatVolume(value).c_str());
}

/// The data of the chart as the arrays that ImPlot reads; the time is in seconds.
struct ChartData {
    std::vector<double> times{};
    std::vector<double> opens{};
    std::vector<double> highs{};
    std::vector<double> lows{};
    std::vector<double> closes{};
    std::vector<double> volumes{};

    explicit ChartData(const std::vector<CandleRow> &candles) {
        for (const auto &candle : candles) {
            // A candle without trades has no prices (NaN): there is nothing to draw.
            if (std::isnan(candle.open) || std::isnan(candle.high) || std::isnan(candle.low) ||
                std::isnan(candle.close)) {
                continue;
            }

            times.push_back(static_cast<double>(candle.time) / 1000.0);
            opens.push_back(candle.open);
            highs.push_back(candle.high);
            lows.push_back(candle.low);
            closes.push_back(candle.close);
            volumes.push_back(std::isnan(candle.volume) ? 0.0 : candle.volume);
        }
    }

    [[nodiscard]] int count() const {
        return static_cast<int>(times.size());
    }

    /// The width of a candle (and of a bar of the volume) in seconds: 70% of the smallest gap between the candles.
    [[nodiscard]] double candleWidth() const {
        double gap = 0.0;

        for (std::size_t i = 1; i < times.size(); ++i) {
            const auto delta = times[i] - times[i - 1];

            if (delta > 0.0 && (gap <= 0.0 || delta < gap)) {
                gap = delta;
            }
        }

        return (gap > 0.0 ? gap : 60.0) * 0.7;
    }
};

/// The index of the candle that is the nearest to the time, or -1.
int nearestCandle(const ChartData &data, double time, double width) {
    const auto found = std::ranges::lower_bound(data.times, time);
    const auto index = static_cast<int>(found - data.times.begin());
    int best = -1;

    for (const auto candidate : {index - 1, index}) {
        if (candidate >= 0 && candidate < data.count() &&
            std::abs(data.times[static_cast<std::size_t>(candidate)] - time) <= width &&
            (best < 0 || std::abs(data.times[static_cast<std::size_t>(candidate)] - time) <
                             std::abs(data.times[static_cast<std::size_t>(best)] - time))) {
            best = candidate;
        }
    }

    return best;
}

/// Draws the candles (the body from the open to the close, the wick from the low to the high) as an ImPlot item.
void plotCandles(const ChartData &data, double width, bool tooltip) {
    constexpr auto bullColor = ImVec4{0.13F, 0.62F, 0.35F, 1.0F};
    constexpr auto bearColor = ImVec4{0.85F, 0.22F, 0.20F, 1.0F};

    if (data.count() == 0) {
        return;
    }

    if (ImPlot::BeginItem("Price")) {
        if (ImPlot::FitThisFrame()) {
            for (std::size_t i = 0; i < data.times.size(); ++i) {
                ImPlot::FitPoint(ImPlotPoint{data.times[i], data.lows[i]});
                ImPlot::FitPoint(ImPlotPoint{data.times[i], data.highs[i]});
            }
        }

        const auto drawList = ImPlot::GetPlotDrawList();
        const auto halfWidth = width / 2.0;

        for (std::size_t i = 0; i < data.times.size(); ++i) {
            const auto color = ImGui::GetColorU32(data.closes[i] < data.opens[i] ? bearColor : bullColor);
            const auto top = ImPlot::PlotToPixels(data.times[i], data.highs[i]);
            const auto bottom = ImPlot::PlotToPixels(data.times[i], data.lows[i]);
            auto openPos = ImPlot::PlotToPixels(data.times[i] - halfWidth, data.opens[i]);
            auto closePos = ImPlot::PlotToPixels(data.times[i] + halfWidth, data.closes[i]);

            // A flat candle (the open equals the close) still shows a line.
            if (std::abs(openPos.y - closePos.y) < 1.0F) {
                closePos.y = openPos.y + 1.0F;
            }

            drawList->AddLine(top, bottom, color);
            drawList->AddRectFilled(openPos, closePos, color);
        }

        ImPlot::EndItem();
    }

    if (tooltip && ImPlot::IsPlotHovered()) {
        const auto index = nearestCandle(data, ImPlot::GetPlotMousePos().x, width);

        if (index >= 0) {
            const auto i = static_cast<std::size_t>(index);
            const auto time = static_cast<std::time_t>(data.times[i]);

            ImGui::BeginTooltip();
            std::tm localTime{};
#if defined(_WIN32)
            localtime_s(&localTime, &time);
#else
            localtime_r(&time, &localTime);
#endif
            std::array<char, 32> timeText{};

            if (std::strftime(timeText.data(), timeText.size(), "%Y-%m-%d %H:%M:%S", &localTime) == 0) {
                timeText[0] = '\0';
            }

            ImGui::Text("Time:   %s", timeText.data());
            ImGui::Text("Open:   %.6g", data.opens[i]);
            ImGui::Text("High:   %.6g", data.highs[i]);
            ImGui::Text("Low:    %.6g", data.lows[i]);
            ImGui::Text("Close:  %.6g", data.closes[i]);
            ImGui::Text("Volume: %s", formatVolume(data.volumes[i]).c_str());
            ImGui::EndTooltip();
        }
    }
}

/// Draws the prices and the volume in two plots that share the time axis.
void renderChart(const ViewState &view, bool &fitPending) {
    const ChartData data{view.candles};
    const auto width = data.candleWidth();
    auto rowRatios = std::array{0.75F, 0.25F};

    // Fit the axes when the symbol changed or the first candles of the symbol came, then let the user move the view.
    if (fitPending && data.count() > 0) {
        ImPlot::SetNextAxesToFit();
        fitPending = false;
    }

    // The status line is below the chart.
    const auto size = ImVec2{-1.0F, -ImGui::GetFrameHeightWithSpacing()};

    if (!ImPlot::BeginSubplots("##chart", 2, 1, size, ImPlotSubplotFlags_NoTitle | ImPlotSubplotFlags_LinkAllX,
                               rowRatios.data())) {
        return;
    }

    if (ImPlot::BeginPlot("##price", ImVec2{-1.0F, -1.0F}, ImPlotFlags_NoTitle | ImPlotFlags_Crosshairs)) {
        ImPlot::SetupAxes(nullptr, "Price", ImPlotAxisFlags_NoTickLabels, ImPlotAxisFlags_AutoFit);
        ImPlot::SetupAxisScale(ImAxis_X1, ImPlotScale_Time);
        ImPlot::SetupAxisFormat(ImAxis_Y1, "%.6g");
        plotCandles(data, width, true);
        ImPlot::EndPlot();
    }

    if (ImPlot::BeginPlot("##volume", ImVec2{-1.0F, -1.0F}, ImPlotFlags_NoTitle | ImPlotFlags_NoLegend)) {
        ImPlot::SetupAxes(nullptr, "Volume", 0, ImPlotAxisFlags_AutoFit);
        ImPlot::SetupAxisScale(ImAxis_X1, ImPlotScale_Time);
        ImPlot::SetupAxisFormat(ImAxis_Y1, formatVolumeTick);

        if (data.count() > 0) {
            ImPlot::PlotBars("Volume", data.times.data(), data.volumes.data(), data.count(), width);
        }

        ImPlot::EndPlot();
    }

    ImPlot::EndSubplots();
}

void renderStatus(const ViewState &view) {
    if (!view.error.empty()) {
        ImGui::TextColored(ImVec4{0.80F, 0.10F, 0.10F, 1.0F}, "%s", view.error.c_str());

        return;
    }

    if (view.symbol.empty()) {
        ImGui::TextDisabled("%s. Enter a symbol (for example AAPL) and press Enter or Subscribe.",
                            view.connection.c_str());
    } else if (view.candles.empty()) {
        ImGui::TextDisabled("%s. Waiting for the candles of %s...", view.connection.c_str(), view.symbol.c_str());
    } else {
        ImGui::TextUnformatted(
            (view.connection + ". " + view.symbol + ": " + std::to_string(view.candles.size()) + " candles").c_str());
    }
}

/// The symbol of the chart when the command line names none: the window shows a chart right after the start.
constexpr const char *DEFAULT_SYMBOL = "AAPL";

/**
 * Runs the window until it is closed.
 *
 * @param symbol The symbol that the chart shows at once; the user can change it in the window.
 * @return The exit code of the process.
 */
int runUi(const std::string &symbol) {
    dxfeed::ui::UiWindow window{"DXFeed Candle Chart", 1100, 700};
    const ImPlotContextHandle plotContext;
    FeedController controller;
    std::array<char, 128> symbolInput{};
    std::size_t periodIndex = DEFAULT_PERIOD;
    ViewState view{};
    bool fitPending = true;

    // The last element stays the terminating zero.
    std::ranges::copy(symbol | std::views::take(symbolInput.size() - 1), symbolInput.begin());
    controller.subscribe(symbolInput.data(), periodIndex);

    while (!window.shouldClose()) {
        window.beginFrame();

        if (const auto newView = controller.takeViewIfChanged()) {
            if (newView->symbol != view.symbol) {
                fitPending = true;
            }

            view = *newView;
        }

        dxfeed::ui::UiWindow::beginFullWindow("DXFeed Candle Chart");
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Symbol");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(180.0F);

        bool resubscribe = ImGui::InputText("##symbol", symbolInput.data(), symbolInput.size(),
                                            ImGuiInputTextFlags_EnterReturnsTrue);

        ImGui::SameLine();
        ImGui::TextUnformatted("Period");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(80.0F);

        if (ImGui::BeginCombo("##period", PERIODS[periodIndex].label)) {
            for (std::size_t i = 0; i < PERIODS.size(); ++i) {
                if (ImGui::Selectable(PERIODS[i].label, i == periodIndex) && i != periodIndex) {
                    periodIndex = i;
                    // A new period is a new candle symbol: it is subscribed at once if there is a symbol.
                    resubscribe = resubscribe || !view.symbol.empty() || !view.error.empty();
                }
            }

            ImGui::EndCombo();
        }

        ImGui::SameLine();
        resubscribe = ImGui::Button("Subscribe") || resubscribe;

        if (resubscribe) {
            controller.subscribe(symbolInput.data(), periodIndex);
        }

        ImGui::Separator();
        renderChart(view, fitPending);
        renderStatus(view);
        ImGui::End();

        window.endFrame();
    }

    return 0;
}

} // namespace

// Usage: DXFeedCandleChartSample [symbol]; the chart of the symbol (AAPL by default) opens at once.
int main(int argc, char *argv[]) {
    try {
        return runUi(argc > 1 ? argv[1] : DEFAULT_SYMBOL);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
