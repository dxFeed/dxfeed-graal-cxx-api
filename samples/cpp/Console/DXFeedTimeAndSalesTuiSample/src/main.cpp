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
#include <expected>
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

/// The period from a text: a whole number of hours from 1 to MAX_HISTORY_HOURS, or nothing.
std::optional<std::chrono::hours> parseHours(std::string_view text) {
    long long hours{};
    const auto [end, errorCode] = std::from_chars(text.data(), text.data() + text.size(), hours);

    if (errorCode != std::errc{} || end != text.data() + text.size() || hours <= 0 || hours > MAX_HISTORY_HOURS) {
        return std::nullopt;
    }

    return std::chrono::hours{hours};
}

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
 * The scene: a title, the fields of the parameters, a status line and a table of the latest trades, the newest first.
 * The feed threads change the mailbox; a timer of the UI scheduler takes the view when it has changed and publishes
 * it as a new snapshot of the model of the table.
 *
 * Keys: Tab and Shift+Tab move the focus between the table and the fields; Enter in a field applies both fields; Esc in
 * a field drops the changes and returns the focus to the table; q or Esc with the focus on the table, and Ctrl+C or F10
 * anywhere, quit. Portals offers a typed character to the scene before the focused widget, so the scene lets the
 * characters pass while a field has the focus.
 */
class Presentation final {
    std::string symbol_;
    std::chrono::hours history_;
    dxfeed::tui::ModelFeeder<TradeRow> feeder_{};
    portals::ManagedModel<TradeRow> model_{};
    portals::ui::Ref<portals::Label> title_{};
    portals::ui::Ref<portals::LineEdit> symbolEdit_{};
    portals::ui::Ref<portals::LineEdit> hoursEdit_{};
    // The models of the fields: a field publishes its text to its model on Enter (EditMode::EXPLICIT).
    portals::ManagedState<std::string> symbolText_{};
    portals::ManagedState<std::string> hoursText_{};
    std::string symbolInput_{};
    std::string hoursInput_{};
    portals::ui::Ref<portals::Label> status_{};
    portals::ui::Ref<portals::VirtualTable<TradeRow>> table_{};
    portals::Application *app_{};
    std::unique_ptr<FeedController> controller_{};
    std::unique_ptr<dxfeed::tui::PeriodicTask> task_{};
    ViewState view_{};
    std::string notice_{};
    bool focusTable_{};

    void refresh() {
        if (focusTable_) {
            focusTable_ = false;
            // A failure leaves the focus where it is: the user moves it with Tab.
            (void)app_->router().setFocus(table_.node());
        }

        const auto view = controller_->takeViewIfChanged();

        if (!view) {
            feeder_.flush();

            return;
        }

        view_ = *view;

        std::vector<portals::ModelRow<TradeRow>> rows;
        rows.reserve(view_.rows.size());

        // The newest trade is the first row, so the table needs no scrolling. The id of a row is its position: the table
        // keeps the row of its first line by id, and the ids of the trades would move the view down as new trades come.
        for (const auto &row : std::views::reverse(view_.rows)) {
            rows.push_back({{static_cast<std::uint64_t>(rows.size()) + 1, 1}, toTradeRow(row)});
        }

        feeder_.publish(std::move(rows));
        showStatus();
    }

    /// The message about the last input, or else the state of the subscription.
    void showStatus() {
        std::string line;

        if (!notice_.empty()) {
            line = notice_;
        } else if (!controller_->error().empty()) {
            line = controller_->error();
        } else if (view_.symbol.empty()) {
            line = "No symbol";
        } else if (view_.rows.empty()) {
            line = std::format("No trades of {} in the last {} h (the Hours field sets the period)", view_.symbol,
                               history_.count());
        } else {
            line = std::format("{}: {} trades", view_.symbol, view_.rows.size());

            if (!view_.description.empty()) {
                line += " | " + view_.description;
            }
        }

        status_.text() = dxfeed::tui::clean(line);
    }

    /// Puts the applied values into the models of the fields, and so into the fields. The inputs get them at once as
    /// well: the observers deliver the new values one by one, and apply() must not mix a new value with an old one.
    void showFields() {
        symbolInput_ = symbol_;
        hoursInput_ = std::to_string(history_.count());
        (void)symbolText_.set(symbolInput_);
        (void)hoursText_.set(hoursInput_);
    }

    /// Subscribes to what the fields published; an invalid input is reported in the status line and changes nothing.
    void apply() {
        if (!controller_) {
            return;
        }

        const auto symbol = dxfeed::ui::trim(symbolInput_);
        const auto hoursText = dxfeed::ui::trim(hoursInput_);
        const auto hours = parseHours(hoursText);

        if (symbol.empty()) {
            notice_ = "The symbol is empty";
        } else if (!hours) {
            notice_ = std::format("Hours must be a whole number from 1 to {}, not '{}'", MAX_HISTORY_HOURS, hoursText);
        } else {
            notice_.clear();

            // The models also deliver their first values and the values that showFields() puts: nothing to change.
            if (symbol != symbol_ || *hours != history_) {
                symbol_ = symbol;
                history_ = *hours;
                controller_->subscribe(symbol_, history_);
                focusTable_ = true;
            }

            // The fields show what is applied: " AAPL" becomes AAPL, 02 becomes 2.
            showFields();
        }

        showStatus();
    }

    /// The interceptor of the scene: it runs before the focused widget and returns true for the keys it takes.
    std::expected<bool, portals::ManagedError> handleInput(const portals::InputEvent &event) {
        if (dxfeed::tui::isQuitEverywhere(event)) {
            app_->requestStop();

            return true;
        }

        const bool inSymbol = dxfeed::tui::hasFocus(*app_, symbolEdit_);
        const bool inField = inSymbol || dxfeed::tui::hasFocus(*app_, hoursEdit_);

        if (dxfeed::tui::isPlainKey(event, portals::InputKey::ESCAPE)) {
            if (!inField) {
                app_->requestStop();

                return true;
            }

            const auto applied = inSymbol ? symbol_ : std::to_string(history_.count());

            if (dxfeed::tui::draftText(inSymbol ? symbolEdit_ : hoursEdit_) != applied) {
                // Esc in an edited field: the model gets the applied value back, and the field itself drops the draft
                // for the model (the focus stays in the field).
                notice_.clear();
                showFields();
                showStatus();

                return false;
            }

            // Esc in a field that shows the applied value: back to the table.
            (void)app_->router().setFocus(table_.node());

            return true;
        }

        const auto typed = dxfeed::tui::typedCharacter(event);

        if (!inField && (typed == U'q' || typed == U'Q')) {
            app_->requestStop();

            return true;
        }

        return false;
    }

    public:
    Presentation(std::string symbol, std::chrono::hours history) : symbol_(std::move(symbol)), history_(history) {
    }

    portals::ui::Description<portals::Column> recipe(portals::ManagedScene &owner, portals::Application &app) {
        using namespace portals;

        const auto policy = app.widthPolicy();

        model_ = dxfeed::tui::take(owner.model<TradeRow>(feeder_.initial()), "make the model");
        feeder_.bind(model_);

        symbolInput_ = symbol_;
        hoursInput_ = std::to_string(history_.count());
        symbolText_ = dxfeed::tui::take(owner.state(symbolInput_), "make the model of the symbol");
        hoursText_ = dxfeed::tui::take(owner.state(hoursInput_), "make the model of the hours");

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
            ui::label(title_, "DXFeed Time & Sales | Tab: fields | Enter: apply | Esc: back | q, Ctrl+C: quit",
                      dxfeed::tui::titleStyle()),
            ui::hbox(
                ui::label("Symbol ", dxfeed::tui::dimStyle()),
                ui::lineEdit(symbolEdit_, symbolText_, dxfeed::tui::inputConfig()).width(18),
                ui::label("  Hours ", dxfeed::tui::dimStyle()),
                ui::lineEdit(hoursEdit_, hoursText_, dxfeed::tui::inputConfig()).width(8)),
            ui::label(status_, "Starting...", dxfeed::tui::statusStyle()),
            ui::virtualTable(table_, model_, columns, std::move(tableConfig)).flexY());
        // clang-format on
    }

    std::expected<void, portals::ManagedError> configure(portals::ManagedScene &scene, portals::Application &app) {
        app_ = &app;
        dxfeed::tui::take(app.router().setFocus(table_.node()), "focus the table");
        dxfeed::tui::take(scene.onInput([this](const portals::InputEvent &event) {
                              return handleInput(event);
                          }),
                          "handle the keys");
        // Enter publishes the text of a field to its model; the scene delivers every new value here.
        dxfeed::tui::take(scene.observe(symbolText_,
                                        [this](const std::string &text) {
                                            symbolInput_ = text;
                                            apply();
                                        }),
                          "observe the symbol");
        dxfeed::tui::take(scene.observe(hoursText_,
                                        [this](const std::string &text) {
                                            hoursInput_ = text;
                                            apply();
                                        }),
                          "observe the hours");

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
        | ui::configure([presentation](ManagedScene &owner, Application &app) {
              return presentation->configure(owner, app);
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
                         "The Symbol and Hours fields change both while the sample runs: Tab moves the focus to them,\n"
                         "Enter applies, Esc drops the changes and returns to the table.\n"
                         "Quit: q or Esc (the focus is on the table), Ctrl+C or F10.\n";

            return 0;
        }

        symbol = first;
    }

    if (argc > 2) {
        const std::string_view text = argv[2];
        const auto hours = parseHours(text);

        if (!hours) {
            std::cerr << "The period must be a whole number of hours from 1 to " << MAX_HISTORY_HOURS << ", not '"
                      << text << "'\n";

            return 2;
        }

        history = *hours;
    }

    try {
        return run(std::move(symbol), history);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
