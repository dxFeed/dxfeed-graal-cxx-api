// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "MarketDepthMailbox.hpp"

#include <dxfeed_graal_cpp_api/api.hpp>

#include <common/UiText.hpp>
#include <common/UiWindow.hpp>

#include <fmt/chrono.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <memory>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace dxfcpp;
using dxfeed::market_depth_sample::BookSides;
using dxfeed::market_depth_sample::MarketDepthMailbox;
using dxfeed::market_depth_sample::OrderRow;
using dxfeed::market_depth_sample::ViewState;

namespace {

/// The most orders of one side the window keeps: the filter ORDER of a liquid symbol has thousands of them.
constexpr std::size_t MAX_ROWS_PER_SIDE = 1000;

/// The filters of the book in the order of the combo box.
constexpr std::array FILTERS{OrderBookModelFilter::COMPOSITE,
                             OrderBookModelFilter::REGIONAL,
                             OrderBookModelFilter::AGGREGATE,
                             OrderBookModelFilter::ORDER,
                             OrderBookModelFilter::COMPOSITE_REGIONAL,
                             OrderBookModelFilter::COMPOSITE_REGIONAL_AGGREGATE,
                             OrderBookModelFilter::ALL};

OrderRow toRow(const Order &order) {
    return OrderRow{
        .time = order.getTime(),
        .exchangeCode = order.getExchangeCode(),
        .marketMaker = order.getMarketMaker(),
        .price = order.getPrice(),
        .size = order.getSize(),
        .scope = order.getScope().toString(),
        .source = order.getSource().name(),
    };
}

std::vector<OrderRow> toRows(const std::vector<std::shared_ptr<Order>> &orders) {
    std::vector<OrderRow> rows;

    rows.reserve(std::min(orders.size(), MAX_ROWS_PER_SIDE));

    for (const auto &order : orders | std::views::take(MAX_ROWS_PER_SIDE)) {
        rows.push_back(toRow(*order));
    }

    return rows;
}

/**
 * Owns the OrderBookModel and the Profile subscription of the window.
 *
 * OrderBookModel is not thread-safe: its setters and getters must be called from the thread of the executor that calls
 * its listeners. The sample gives the model an InPlaceExecutor and runs it from the render loop (processEvents()),
 * so the listener, the setters and the getters all run on the UI thread, as the Swing sample does with its Swing
 * executor.
 * The Profile subscription calls its listener from a dxFeed thread and writes to the synchronized mailbox.
 */
class FeedController final {
    std::shared_ptr<DXFeed> feed_{DXFeed::getInstance()};
    std::shared_ptr<MarketDepthMailbox> mailbox_{std::make_shared<MarketDepthMailbox>()};
    std::shared_ptr<InPlaceExecutor> executor_{InPlaceExecutor::create()};
    std::shared_ptr<OrderBookModel> model_{OrderBookModel::create()};
    std::shared_ptr<DXFeedSubscription> profileSubscription_{feed_->createSubscription(Profile::TYPE)};
    bool bookChanged_{}; // Touched on the UI thread only.

    void publishBook() {
        bookChanged_ = false;
        mailbox_->publishBook(BookSides{toRows(model_->getBuyOrders()), toRows(model_->getSellOrders())});
    }

    public:
    /// Creates the model and the Profile subscription and starts them.
    FeedController() {
        const std::weak_ptr weakMailbox{mailbox_};

        profileSubscription_->addEventListener<Profile>([weakMailbox](const auto &profiles) {
            const auto mailbox = weakMailbox.lock();

            if (!mailbox) {
                return;
            }

            for (const auto &profile : profiles) {
                mailbox->publishProfile(profile->getEventSymbol(), profile->getDescriptionOpt());
            }
        });

        model_->setExecutor(executor_);
        // Called by processEvents() on the UI thread: reading the model is safe here.
        // The listener only marks the book: processEvents() copies it once per frame, however many changes came.
        model_->addListener([this](const OrderBookModel &) {
            bookChanged_ = true;
        });
        model_->attach(feed_);
    }

    ~FeedController() {
        model_->close();
        profileSubscription_->close();
    }

    FeedController(const FeedController &) = delete;
    FeedController &operator=(const FeedController &) = delete;

    /**
     * Switches the book to a new symbol; the filter and the lot size stay.
     *
     * @param symbol The symbol entered by the user; the whitespace around it is removed. An empty symbol clears the
     *               book. A regional symbol such as AAPL&Q is used as it is for the book, its base symbol AAPL for
     *               Profile (Profile exists only for composite symbols).
     */
    void subscribe(std::string symbol) {
        symbol = dxfeed::ui::trim(std::move(symbol));

        const auto profileSymbol = MarketEventSymbols::getBaseSymbol(symbol);

        model_->setSymbol(symbol);
        mailbox_->reset(symbol, profileSymbol);
        // The model keeps its orders (and does not call the listener) when the symbol is the same.
        publishBook();
        profileSubscription_->setSymbols(profileSymbol.empty() ? std::vector<std::string>{}
                                                              : std::vector{profileSymbol});
    }

    /// Changes the filter of the book: the book changes at once.
    void setFilter(OrderBookModelFilter filter) {
        model_->setFilter(filter);
    }

    /// Changes the lot size (1 or greater): the sizes of the composite, regional and aggregate orders are multiplied.
    void setLotSize(std::int32_t lotSize) {
        model_->setLotSize(lotSize);
    }

    /// Runs the listener of the model for the changes of the book that the feed has delivered since the last call.
    void processEvents() {
        executor_->processAllPendingTasks();

        if (bookChanged_) {
            publishBook();
        }
    }

    /// Returns a new detached view only when the visible state has changed, or std::nullopt.
    [[nodiscard]] std::optional<ViewState> takeViewIfChanged() const {
        return mailbox_->takeIfDirty();
    }
};

std::string formatTime(std::int64_t milliseconds) {
    if (milliseconds <= 0) {
        return {};
    }

    const std::time_t seconds = milliseconds / 1000;

    std::tm localTime{};
#if defined(_WIN32)
    localtime_s(&localTime, &seconds);
#else
    localtime_r(&seconds, &localTime);
#endif

    return fmt::format("{:%H:%M:%S}.{:03}", localTime, milliseconds % 1000);
}

/// The side of the book as a table; the top of the side (the best price) is the first row.
void renderSide(const char *id, const std::vector<OrderRow> &rows) {
    constexpr auto flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                           ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;

    if (!ImGui::BeginTable(id, 7, flags, ImVec2{0.0F, 0.0F})) {
        return;
    }

    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("EX", ImGuiTableColumnFlags_WidthFixed, 34.0F);
    ImGui::TableSetupColumn("MM", ImGuiTableColumnFlags_WidthFixed, 46.0F);
    ImGui::TableSetupColumn("Price", ImGuiTableColumnFlags_WidthStretch, 1.2F);
    ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthStretch, 1.2F);
    ImGui::TableSetupColumn("Scope", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableHeadersRow();

    ImGuiListClipper clipper;

    clipper.Begin(static_cast<int>(rows.size()));

    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
            const auto &row = rows[static_cast<std::size_t>(i)];
            const auto exchange = dxfeed::market_depth_sample::formatExchange(row.exchangeCode);
            const auto price = dxfeed::market_depth_sample::formatPrice(row.price);
            const auto size = dxfeed::market_depth_sample::formatSize(row.size);
            const auto time = formatTime(row.time);

            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(exchange.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.marketMaker.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(price.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(size.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.scope.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.source.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(time.c_str());
        }
    }

    ImGui::EndTable();
}

/// The symbol of the book when the command line names none: the window shows a book right after the start.
constexpr const char *DEFAULT_SYMBOL = "AAPL";

/**
 * Runs the window until it is closed.
 *
 * @param symbol The symbol whose book the tables show at once; the user can change it in the window.
 * @return The exit code of the process.
 */
int runUi(const std::string &symbol) {
    dxfeed::ui::UiWindow window{"DXFeed Market Depth", 1200, 640};
    FeedController controller;
    std::array<char, 128> symbolInput{};
    std::size_t filterIndex = FILTERS.size() - 1; // OrderBookModelFilter::ALL, the default of the model.
    std::int32_t lotSize = 1;
    ViewState view{};

    // The last element stays the terminating zero.
    std::ranges::copy(symbol | std::views::take(symbolInput.size() - 1), symbolInput.begin());
    controller.subscribe(symbolInput.data());

    while (!window.shouldClose()) {
        window.beginFrame();
        controller.processEvents();

        if (auto changed = controller.takeViewIfChanged()) {
            view = std::move(*changed);
        }

        dxfeed::ui::UiWindow::beginFullWindow("DXFeed Market Depth");
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Symbol");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160.0F);

        const bool enterPressed =
            ImGui::InputText("##symbol", symbolInput.data(), symbolInput.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();

        if (enterPressed || ImGui::Button("Subscribe")) {
            controller.subscribe(symbolInput.data());
        }

        ImGui::SameLine();
        ImGui::TextUnformatted("Filter");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(260.0F);

        if (ImGui::BeginCombo("##filter", toString(FILTERS[filterIndex]).c_str())) {
            for (std::size_t i = 0; i < FILTERS.size(); i++) {
                if (ImGui::Selectable(toString(FILTERS[i]).c_str(), i == filterIndex)) {
                    filterIndex = i;
                    controller.setFilter(FILTERS[i]);
                }
            }

            ImGui::EndCombo();
        }

        ImGui::SameLine();
        ImGui::TextUnformatted("Lot size");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110.0F);

        if (ImGui::InputInt("##lot", &lotSize, 1, 100)) {
            lotSize = std::max<std::int32_t>(lotSize, 1);
            controller.setLotSize(lotSize);
        }

        ImGui::TextUnformatted(view.description.c_str());
        ImGui::Separator();

        if (view.symbol.empty()) {
            ImGui::TextDisabled("Enter a symbol (for example AAPL) and press Enter or Subscribe.");
        } else if (view.book.buy.empty() && view.book.sell.empty()) {
            ImGui::TextDisabled("Waiting for the orders of %s...", view.symbol.c_str());
        }

        const auto sideWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5F;

        ImGui::BeginChild("bid-side", ImVec2{sideWidth, 0.0F});
        ImGui::TextUnformatted("Bid");
        renderSide("bid", view.book.buy);
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("ask-side", ImVec2{sideWidth, 0.0F});
        ImGui::TextUnformatted("Ask");
        renderSide("ask", view.book.sell);
        ImGui::EndChild();
        ImGui::End();

        window.endFrame();
    }

    return 0;
}

} // namespace

// Usage: DXFeedMarketDepthSample [symbol]; the book of the symbol (AAPL by default) is shown at once.
int main(int argc, char *argv[]) {
    try {
        return runUi(argc > 1 ? argv[1] : DEFAULT_SYMBOL);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
