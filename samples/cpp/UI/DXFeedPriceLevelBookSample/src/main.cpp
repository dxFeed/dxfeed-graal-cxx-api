// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "BookMailbox.hpp"

#include <dxfeed_graal_cpp_api/api.hpp>

// The book of the console PriceLevelBookSample.
#include <PriceLevel.hpp>
#include <PriceLevelBook.hpp>

#include <common/UiText.hpp>
#include <common/UiWindow.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <iostream>
#include <memory>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

using namespace dxfcpp;
using dxfeed::price_level_book_sample::BookMailbox;
using dxfeed::price_level_book_sample::BookView;
using dxfeed::price_level_book_sample::LevelRow;

namespace {

constexpr const char *DEFAULT_SYMBOL = "AAPL";
constexpr const char *DEFAULT_SOURCE = "NTV";
constexpr int DEFAULT_DEPTH = 10;
constexpr int MAX_DEPTH = 100;
constexpr int DEFAULT_AGGREGATION_MS = 500;
constexpr int MAX_AGGREGATION_MS = 60000;

std::vector<LevelRow> toRows(const std::vector<std::shared_ptr<PriceLevel>> &levels) {
    std::vector<LevelRow> rows;
    rows.reserve(levels.size());
    std::ranges::transform(levels, std::back_inserter(rows), [](const auto &level) {
        return LevelRow{level->getPrice(), level->getSize()};
    });

    return rows;
}

/**
 * Owns the price level book of the window and converts its notifications into UI state updates.
 *
 * The book is the PriceLevelBook of the console sample over the market-by-order source that the user names (NTV by
 * default). A new symbol or source closes the book and builds a new one; the depth and the aggregation period change
 * the running book.
 */
class FeedController final {
    std::shared_ptr<DXEndpoint> endpoint_{DXEndpoint::getInstance()};
    std::shared_ptr<DXFeed> feed_{DXFeed::getInstance()};
    std::shared_ptr<BookMailbox> mailbox_{std::make_shared<BookMailbox>()};
    std::shared_ptr<PriceLevelBook<Order>> book_{};
    std::size_t stateListenerId_{};

    public:
    /// Installs the listener of the state of the connection; it feeds the status line.
    FeedController() {
        const std::weak_ptr weakMailbox{mailbox_};

        stateListenerId_ = endpoint_->addStateChangeListener([weakMailbox](auto, auto newState) {
            if (const auto mailbox = weakMailbox.lock()) {
                mailbox->publishConnection(dxfeed::ui::connectionText(newState));
            }
        });

        // The current state is read after the listener is installed: a transition between the two calls is not lost.
        mailbox_->publishConnection(dxfeed::ui::connectionText(endpoint_->getState()));
    }

    /// Removes the listener and closes the book (its destructor closes it).
    ~FeedController() {
        endpoint_->removeStateChangeListener(stateListenerId_);
        book_.reset();
    }

    FeedController(const FeedController &) = delete;
    FeedController &operator=(const FeedController &) = delete;

    /**
     * Switches the window to a new symbol and source.
     *
     * The previous book is closed before the mailbox is reset. An empty symbol clears the tables and leaves no book
     * active. A source or a symbol that cannot be used leaves no book active and puts the reason into the status line.
     *
     * @param symbol The symbol entered by the user; leading and trailing whitespace is removed.
     * @param source The name of the order source entered by the user.
     * @param depth The number of levels of each side; 0 means all of them.
     * @param aggregationMs The period of the aggregation of the notifications in milliseconds.
     */
    void subscribe(std::string symbol, std::string source, int depth, int aggregationMs) {
        symbol = dxfeed::ui::trim(std::move(symbol));
        source = dxfeed::ui::trim(std::move(source));

        // Destroying the book closes it. A notification already in progress may still publish, but the mailbox drops
        // it, because its generation is older than the one of the reset below.
        book_.reset();

        if (symbol.empty()) {
            mailbox_->reset("", source);

            return;
        }

        const auto generation = mailbox_->reset(symbol, source);

        try {
            const std::weak_ptr weakMailbox{mailbox_};

            book_ = PriceLevelBook<Order>::newBuilder()
                        ->withFeed(feed_)
                        ->withSymbol(symbol)
                        ->withSource(OrderSource::valueOf(source))
                        ->withDepthLimit(static_cast<std::size_t>(std::max(depth, 0)))
                        ->withAggregationPeriod(std::chrono::milliseconds{std::max(aggregationMs, 0)})
                        ->withListener([weakMailbox, generation](const auto &buyLevels, const auto &sellLevels) {
                            if (const auto mailbox = weakMailbox.lock()) {
                                mailbox->publishLevels(generation, toRows(buyLevels), toRows(sellLevels));
                            }
                        })
                        ->build();
        } catch (const std::exception &error) {
            book_.reset();
            mailbox_->publishError(error.what());
        }
    }

    /// Changes the depth of the running book.
    void setDepth(int depth) const {
        if (book_) {
            book_->setDepthLimit(static_cast<std::size_t>(std::max(depth, 0)));
        }
    }

    /// Changes the aggregation period of the running book.
    void setAggregationPeriod(int aggregationMs) const {
        if (book_) {
            book_->setAggregationPeriod(std::int64_t{std::max(aggregationMs, 0)});
        }
    }

    /// Returns a new detached view only when something has changed since the previous call.
    [[nodiscard]] std::optional<BookView> takeViewIfChanged() const {
        return mailbox_->takeIfDirty();
    }
};

/// A right-aligned text in the current table cell.
void rightAlignedText(const std::string &text) {
    const auto width = ImGui::CalcTextSize(text.c_str()).x;
    const auto available = ImGui::GetContentRegionAvail().x;

    if (available > width) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + available - width);
    }

    ImGui::TextUnformatted(text.c_str());
}

void renderLevels(const char *id, const std::vector<LevelRow> &levels, const ImVec4 &priceColor) {
    constexpr auto flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                           ImGuiTableFlags_SizingStretchProp;

    if (!ImGui::BeginTable(id, 2, flags, ImVec2{0.0F, 0.0F})) {
        return;
    }

    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Price");
    ImGui::TableSetupColumn("Size");
    ImGui::TableHeadersRow();

    for (const auto &level : levels) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::PushStyleColor(ImGuiCol_Text, priceColor);
        rightAlignedText(dxfeed::price_level_book_sample::formatPrice(level.price));
        ImGui::PopStyleColor();
        ImGui::TableNextColumn();
        rightAlignedText(dxfeed::price_level_book_sample::formatSize(level.size));
    }

    ImGui::EndTable();
}

/**
 * Runs the window until it is closed.
 *
 * @param symbol The symbol whose book the tables show at once; the user can change it in the window.
 * @param sourceName The order source of the book at the start.
 * @return The exit code of the process.
 */
int runUi(const std::string &symbol, const std::string &sourceName) {
    dxfeed::ui::UiWindow window{"DXFeed Price Level Book", 900, 620};
    FeedController controller;
    std::array<char, 128> symbolInput{};
    std::array<char, 32> sourceInput{};
    int depth = DEFAULT_DEPTH;
    int aggregationMs = DEFAULT_AGGREGATION_MS;
    BookView view{};

    // The last element stays the terminating zero.
    std::ranges::copy(symbol | std::views::take(symbolInput.size() - 1), symbolInput.begin());
    std::ranges::copy(sourceName | std::views::take(sourceInput.size() - 1), sourceInput.begin());
    controller.subscribe(symbolInput.data(), sourceInput.data(), depth, aggregationMs);

    const ImVec4 bidColor{0.05F, 0.50F, 0.15F, 1.0F};
    const ImVec4 askColor{0.75F, 0.10F, 0.10F, 1.0F};

    while (!window.shouldClose()) {
        window.beginFrame();

        if (const auto changed = controller.takeViewIfChanged()) {
            view = *changed;
        }

        dxfeed::ui::UiWindow::beginFullWindow("DXFeed Price Level Book");
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Symbol");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(140.0F);

        bool apply =
            ImGui::InputText("##symbol", symbolInput.data(), symbolInput.size(), ImGuiInputTextFlags_EnterReturnsTrue);

        ImGui::SameLine();
        ImGui::TextUnformatted("Source");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(80.0F);
        apply |=
            ImGui::InputText("##source", sourceInput.data(), sourceInput.size(), ImGuiInputTextFlags_EnterReturnsTrue);

        ImGui::SameLine();

        if (ImGui::Button("Apply")) {
            apply = true;
        }

        ImGui::SameLine();
        ImGui::TextUnformatted("Depth");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110.0F);

        if (ImGui::InputInt("##depth", &depth, 1, 10)) {
            depth = std::clamp(depth, 0, MAX_DEPTH);
            controller.setDepth(depth);
        }

        ImGui::SameLine();
        ImGui::TextUnformatted("Aggregation, ms");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(130.0F);

        if (ImGui::InputInt("##aggregation", &aggregationMs, 100, 1000)) {
            aggregationMs = std::clamp(aggregationMs, 0, MAX_AGGREGATION_MS);
            controller.setAggregationPeriod(aggregationMs);
        }

        if (apply) {
            controller.subscribe(symbolInput.data(), sourceInput.data(), depth, aggregationMs);
        }

        ImGui::TextDisabled("%s", view.status.c_str());
        ImGui::Separator();

        if (view.symbol.empty()) {
            ImGui::TextDisabled("Enter a symbol (for example AAPL) and press Enter or Apply.");
        } else if (!view.failed && view.bids.empty() && view.asks.empty()) {
            ImGui::TextDisabled("Waiting for the orders of %s from the source %s...", view.symbol.c_str(),
                                view.source.c_str());
        }

        // The depth 0 means all the levels.
        const auto halfWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2.0F;

        if (ImGui::BeginChild("##bids", ImVec2{halfWidth, 0.0F})) {
            ImGui::TextUnformatted("BID");
            renderLevels("bid-levels", view.bids, bidColor);
        }

        ImGui::EndChild();
        ImGui::SameLine();

        if (ImGui::BeginChild("##asks", ImVec2{halfWidth, 0.0F})) {
            ImGui::TextUnformatted("ASK");
            renderLevels("ask-levels", view.asks, askColor);
        }

        ImGui::EndChild();
        ImGui::End();

        window.endFrame();
    }

    return 0;
}

} // namespace

// Usage: DXFeedPriceLevelBookSample [symbol [source]]; the levels of the symbol (AAPL by default) from the source
// (NTV by default) are shown at once.
int main(int argc, char *argv[]) {
    try {
        return runUi(argc > 1 ? argv[1] : DEFAULT_SYMBOL, argc > 2 ? argv[2] : DEFAULT_SOURCE);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
