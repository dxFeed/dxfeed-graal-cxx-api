// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The terminal twin of DXFeedTimeAndSalesSample (cpp/UI): the same store of trades and the same mailbox, drawn by
// Portals instead of Dear ImGui.

#include <common/UiText.hpp>     // dxfeed::ui::trim of the UI samples.
#include <TimeAndSalesStore.hpp> // The store of DXFeedTimeAndSalesSample.
#include <UiMailbox.hpp>         // The mailbox of DXFeedTimeAndSalesSample.

#include <tui/TuiSupport.hpp>

#include <dxfeed_graal_cpp_api/api.hpp>

#include <portals/table_column.hpp>
#include <portals/ui.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

using namespace dxfcpp;
using dxfeed::time_and_sales_sample::TimeAndSaleRow;
using dxfeed::time_and_sales_sample::UiMailbox;
using dxfeed::time_and_sales_sample::ViewState;

namespace {

constexpr std::size_t NUMBER_OF_PRESENT_TRADES = 30;
constexpr portals::SchedulerTime REFRESH_PERIOD_MS = 100;
constexpr std::chrono::hours DEFAULT_HISTORY{1};
/// The longest period that can be asked for (ten years): the conversion to milliseconds cannot overflow.
constexpr long long MAX_HISTORY_HOURS = 24LL * 366 * 10;

/// A row of the table: the texts of a trade.
struct TradeRow {
    std::string time{};
    std::string index{};
    std::string exchange{};
    std::string price{};
    std::string size{};
    std::string bid{};
    std::string ask{};
    std::string conditions{};
};

TradeRow toTradeRow(const TimeAndSaleRow &row) {
    return TradeRow{
        .time = dxfeed::tui::timeOfDay(row.time),
        .index = std::to_string(row.index),
        .exchange = row.exchangeCode > 0 ? std::string(1, static_cast<char>(row.exchangeCode)) : std::string{},
        .price = dxfeed::tui::number(row.price),
        .size = dxfeed::tui::number(row.size),
        .bid = dxfeed::tui::number(row.bidPrice),
        .ask = dxfeed::tui::number(row.askPrice),
        .conditions = row.saleConditions,
    };
}

TimeAndSaleRow toRow(const std::shared_ptr<TimeAndSale> &event) {
    return TimeAndSaleRow{
        .time = event->getTime(),
        .index = event->getIndex(),
        .exchangeCode = event->getExchangeCode(),
        .price = event->getPrice(),
        .size = event->getSize(),
        .bidPrice = event->getBidPrice(),
        .askPrice = event->getAskPrice(),
        .saleConditions = event->getExchangeSaleConditionsOpt().value_or(""),
        .remove = EventFlag::isRemove(event),
    };
}

// TODO: MDAPI-749 share FeedController with DXFeedTimeAndSalesSample: both use TimeSeriesTxModel now.
/**
 * Owns the dxFeed subscriptions and converts their callbacks into updates of the mailbox (see FeedController of
 * DXFeedTimeAndSalesSample, which this one repeats without the window).
 */
class FeedController final {
    std::shared_ptr<DXFeed> feed_{DXFeed::getInstance()};
    std::shared_ptr<UiMailbox> mailbox_{std::make_shared<UiMailbox>(NUMBER_OF_PRESENT_TRADES)};
    std::shared_ptr<DXFeedSubscription> profileSubscription_{};
    std::shared_ptr<TimeSeriesTxModel<TimeAndSale>> timeAndSalesModel_{};
    std::string error_{};

    public:
    FeedController() : profileSubscription_(feed_->createSubscription(Profile::TYPE)) {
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
    }

    ~FeedController() {
        timeAndSalesModel_.reset();

        if (profileSubscription_) {
            profileSubscription_->close();
        }
    }

    FeedController(const FeedController &) = delete;
    FeedController &operator=(const FeedController &) = delete;

    /**
     * Subscribes to the trades of a symbol over a period up to now; an empty symbol clears the view.
     *
     * @param symbol The symbol; the whitespace around it is removed.
     * @param history How far back the trades are requested.
     */
    void subscribe(std::string symbol, std::chrono::hours history) {
        symbol = dxfeed::ui::trim(std::move(symbol));
        error_.clear();

        // Destroying the model closes it: a callback in progress ends before the mailbox is reset.
        timeAndSalesModel_.reset();

        const auto profileSymbol = MarketEventSymbols::getBaseSymbol(symbol);
        const auto generation = mailbox_->reset(symbol, profileSymbol);

        profileSubscription_->setSymbols(profileSymbol.empty() ? std::vector<std::string>{}
                                                              : std::vector{profileSymbol});

        if (symbol.empty()) {
            return;
        }

        const std::weak_ptr weakMailbox{mailbox_};

        // TimeAndSale is a time series: the feed sends it only to a subscription with a start time, so an
        // IndexedTxModel without one never gets an event.
        try {
            const auto fromTime = now() - std::chrono::duration_cast<std::chrono::milliseconds>(history).count();

            timeAndSalesModel_ =
                TimeSeriesTxModel<TimeAndSale>::newBuilder()
                    ->withBatchProcessing(true)
                    ->withSnapshotProcessing(true)
                    ->withFeed(feed_)
                    ->withFromTime(fromTime)
                    ->withSymbol(symbol)
                    ->withListener([weakMailbox, generation](const auto &events, bool isSnapshot) {
                        const auto mailbox = weakMailbox.lock();

                        if (!mailbox) {
                            return;
                        }

                        std::vector<TimeAndSaleRow> rows;
                        rows.reserve(events.size());
                        std::ranges::transform(events, std::back_inserter(rows), toRow);
                        mailbox->publishTrades(generation, rows, isSnapshot);
                    })
                    ->build();
        } catch (const std::exception &error) {
            timeAndSalesModel_.reset();
            error_ = std::string{"Cannot subscribe to '"} + symbol + "': " + error.what();
        }
    }

    [[nodiscard]] std::optional<ViewState> takeViewIfChanged() const {
        return mailbox_->takeIfDirty();
    }

    /// The reason why the last subscribe() failed, or an empty text. Like subscribe(), it is used by the UI thread only.
    [[nodiscard]] const std::string &error() const {
        return error_;
    }
};

/**
 * The scene: a title, a status line and a table of the latest trades, the newest first. The feed threads change the
 * mailbox; a timer of the UI scheduler takes the view when it has changed and publishes it as a new snapshot of the model
 * of the table.
 */
class Presentation final {
    std::string symbol_;
    std::chrono::hours history_;
    dxfeed::tui::ModelFeeder<TradeRow> feeder_{};
    portals::ManagedModel<TradeRow> model_{};
    portals::ui::Ref<portals::Label> title_{};
    portals::ui::Ref<portals::Label> status_{};
    portals::ui::Ref<portals::VirtualTable<TradeRow>> table_{};
    std::unique_ptr<FeedController> controller_{};
    std::unique_ptr<dxfeed::tui::PeriodicTask> task_{};

    void refresh() {
        const auto view = controller_->takeViewIfChanged();

        if (!view) {
            feeder_.flush();

            return;
        }

        std::vector<portals::ModelRow<TradeRow>> rows;
        rows.reserve(view->rows.size());

        // The newest trade is the first row, so the table needs no scrolling. The id of a row is its position: the table
        // keeps the row of its first line by id, and the ids of the trades would move the view down as new trades come.
        for (const auto &row : std::views::reverse(view->rows)) {
            rows.push_back({{static_cast<std::uint64_t>(rows.size()) + 1, 1}, toTradeRow(row)});
        }

        feeder_.publish(std::move(rows));

        std::string line;

        if (!controller_->error().empty()) {
            line = controller_->error();
        } else if (view->symbol.empty()) {
            line = "No symbol";
        } else if (view->rows.empty()) {
            line = std::format("No trades of {} in the last {} h (the second argument sets the period in hours)",
                               view->symbol, history_.count());
        } else {
            line = std::format("{}: {} trades", view->symbol, view->rows.size());

            if (!view->description.empty()) {
                line += " | " + view->description;
            }
        }

        status_.text() = dxfeed::tui::clean(line);
    }

    public:
    Presentation(std::string symbol, std::chrono::hours history) : symbol_(std::move(symbol)), history_(history) {
    }

    portals::ui::Description<portals::Column> recipe(portals::ManagedScene &owner, portals::Application &app) {
        using namespace portals;

        const auto policy = app.widthPolicy();

        model_ = dxfeed::tui::take(owner.model<TradeRow>(feeder_.initial()), "make the model");
        feeder_.bind(model_);

        const auto cell = dxfeed::tui::textCell(policy);
        const auto columns = dxfeed::tui::take(
            tableColumns(policy, tableColumn("Time", &TradeRow::time, cell, 13),
                         tableColumn("Index", &TradeRow::index, cell, 21), tableColumn("EX", &TradeRow::exchange, cell, 3),
                         tableColumn("Price", &TradeRow::price, cell, 11), tableColumn("Size", &TradeRow::size, cell, 9),
                         tableColumn("Bid", &TradeRow::bid, cell, 11), tableColumn("Ask", &TradeRow::ask, cell, 11),
                         tableColumn("SC", &TradeRow::conditions, cell, 8)),
            "make the columns");

        ui::VirtualTableConfig<TradeRow> tableConfig;
        tableConfig.options.header = dxfeed::tui::headingStyle();

        // clang-format off
        return ui::vbox(LinearOptions{.padding = {.left = 1, .right = 1}},
            ui::label(title_, "DXFeed Time & Sales | q, Esc or Ctrl+C: quit", dxfeed::tui::titleStyle()),
            ui::label(status_, "Starting...", dxfeed::tui::statusStyle()),
            ui::virtualTable(table_, model_, columns, std::move(tableConfig)).flexY());
        // clang-format on
    }

    std::expected<void, portals::ManagedError> configure(portals::Application &app) {
        dxfeed::tui::take(app.router().setFocus(table_.node()), "focus the table");

        controller_ = std::make_unique<FeedController>();
        controller_->subscribe(symbol_, history_);
        task_ = std::make_unique<dxfeed::tui::PeriodicTask>(app, REFRESH_PERIOD_MS, [this] {
            refresh();
        });
        task_->start();

        return {};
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

int run(std::string symbol, std::chrono::hours history) {
    using namespace portals;

    // Disable the QD logging: it would write over the screen.
    Logging::init();

    auto presentation = std::make_shared<Presentation>(std::move(symbol), history);
    auto scene = ui::scene([presentation](ManagedScene &owner, Application &app) {
        return presentation->recipe(owner, app);
    });

    // clang-format off
    scene
        | ui::onKey("q | Escape | Ctrl+C | F10", ui::quit)
        | ui::configure([presentation](ManagedScene &, Application &app) {
              return presentation->configure(app);
          });
    // clang-format on
    scene.onStop([presentation] {
        presentation->stop();
    });

    return scene | ui::runApp();
}

} // namespace

int main(int argc, char *argv[]) {
    std::string symbol = "AAPL";
    auto history = DEFAULT_HISTORY;

    if (argc > 1) {
        const std::string first = argv[1];

        if (first == "-h" || first == "--help") {
            std::cout << "Usage: DXFeedTimeAndSalesTuiSample [symbol [hours]]\n"
                         "Shows the latest TimeAndSale events of the symbol (AAPL by default) in a table, the newest\n"
                         "first. They are requested for the last hour; the second argument sets another period in\n"
                         "hours (a symbol without trades in that time shows an empty table). The endpoint is set by\n"
                         "dxfeed.system.properties of the working directory.\n"
                         "Quit: q, Esc or Ctrl+C.\n";

            return 0;
        }

        symbol = first;
    }

    if (argc > 2) {
        const std::string_view text = argv[2];
        long long hours{};
        const auto [end, errorCode] = std::from_chars(text.data(), text.data() + text.size(), hours);

        if (errorCode != std::errc{} || end != text.data() + text.size() || hours <= 0 || hours > MAX_HISTORY_HOURS) {
            std::cerr << "The period must be a whole number of hours from 1 to " << MAX_HISTORY_HOURS << ", not '"
                      << text << "'\n";

            return 2;
        }

        history = std::chrono::hours{hours};
    }

    try {
        return run(std::move(symbol), history);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
