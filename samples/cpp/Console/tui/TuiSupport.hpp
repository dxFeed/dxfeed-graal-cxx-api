// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <portals/table_column.hpp>
#include <portals/ui.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <expected>
#include <format>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

/**
 * The code shared by the terminal (TUI) samples on Portals: unwrapping of the results of Portals, display text, number
 * and time formatting, an immutable snapshot of rows for a Portals model and a timer on the UI scheduler.
 *
 * Nothing here depends on dxFeed: the samples take the data from the stores of the UI samples.
 */
namespace dxfeed::tui {

/**
 * Unwraps a result of Portals; a failure stops the sample with an exception that main() prints.
 *
 * @param result The result to unwrap.
 * @param what What was done, for the message.
 */
template <class T, class E> T take(std::expected<T, E> result, const char *what) {
    if (!result) {
        throw std::runtime_error(std::string{"Portals: cannot "} + what);
    }

    if constexpr (!std::is_void_v<T>) {
        return std::move(*result);
    }
}

/// The text without control characters (they are replaced by '?'), which a terminal would interpret.
inline std::string clean(std::string_view value) {
    std::string result{value};

    std::ranges::replace_if(
        result,
        [](char c) {
            return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
        },
        '?');

    return result;
}

/**
 * Makes a display text. Control characters are replaced by '?'; a text that is not valid UTF-8 becomes "?".
 *
 * @param value The text.
 * @param policy The width policy of the application.
 */
inline portals::GraphemeText text(std::string_view value, portals::WidthPolicy policy = {}) {
    if (auto result = portals::GraphemeText::from(clean(value), policy)) {
        return std::move(*result);
    }

    return take(portals::GraphemeText::from("?", policy), "make a text");
}

/// A callable for a table column of std::string values.
inline auto textCell(portals::WidthPolicy policy) {
    return [policy](const std::string &value) {
        return text(value, policy);
    };
}

/// The style of a label: the same colours whether it has the focus or not.
inline portals::ControlStyle labelStyle(portals::CellStyle cell) {
    portals::ControlStyle style;
    style.normal = cell;
    style.focused = cell;

    return style;
}

/// The title bar: light bold text on dark blue.
inline portals::ControlStyle titleStyle() {
    return labelStyle(
        portals::CellStyle{portals::RgbColor{235, 238, 245}, portals::RgbColor{30, 60, 120}, true, false, false});
}

/// The status line: the connection, the symbol and the totals.
inline portals::ControlStyle statusStyle() {
    return labelStyle(portals::CellStyle{portals::RgbColor{110, 200, 220}, {}, false, false, false});
}

/// The latest values, such as the last candle.
inline portals::ControlStyle accentStyle() {
    return labelStyle(portals::CellStyle{portals::RgbColor{235, 190, 90}, {}, false, false, false});
}

/// Secondary text: captions and scales.
inline portals::ControlStyle dimStyle() {
    return labelStyle(portals::CellStyle{portals::RgbColor{140, 145, 155}, {}, false, false, false});
}

/// An input field: light text on slate, on blue while it has the focus.
inline portals::ControlStyle inputStyle() {
    portals::ControlStyle style;
    style.normal =
        portals::CellStyle{portals::RgbColor{235, 238, 245}, portals::RgbColor{55, 60, 75}, false, false, false};
    style.focused =
        portals::CellStyle{portals::RgbColor{255, 255, 255}, portals::RgbColor{30, 60, 120}, false, false, false};

    return style;
}

/**
 * The configuration of an input field of a scene (see inputStyle()). The field keeps what is typed as a draft and
 * publishes it to its model on Enter only (EditMode::EXPLICIT); leaving the field keeps the draft.
 */
inline portals::ui::LineEditConfig inputConfig() {
    portals::ui::LineEditConfig config;
    config.options.style = inputStyle();
    config.options.editMode = portals::EditMode::EXPLICIT;

    return config;
}

/// The draft of an input field (the text the user sees), or an empty text when the field is not available.
inline std::string draftText(const portals::ui::Ref<portals::LineEdit> &field) {
    const auto text = field.draftText().snapshot();

    return text ? std::string{text->bytes()} : std::string{};
}

/// Whether the event is a press of the key without modifiers.
inline bool isPlainKey(const portals::InputEvent &event, portals::InputKey key) {
    const auto *press = std::get_if<portals::KeyEvent>(&event);

    return press && press->key == key && press->action != portals::KeyAction::RELEASE && !press->modifiers.shift &&
           !press->modifiers.alt && !press->modifiers.control && !press->modifiers.super;
}

/// Whether the event is Ctrl+C or F10: the keys that quit a sample wherever the focus is.
inline bool isQuitEverywhere(const portals::InputEvent &event) {
    if (isPlainKey(event, portals::InputKey::F10)) {
        return true;
    }

    const auto *press = std::get_if<portals::KeyEvent>(&event);

    return press && press->key == portals::InputKey::CHARACTER && press->action != portals::KeyAction::RELEASE &&
           (press->scalar == U'c' || press->scalar == U'C') && press->modifiers.control && !press->modifiers.shift &&
           !press->modifiers.alt && !press->modifiers.super;
}

/// The character of a typed text without Ctrl, Alt and Super (Portals delivers it as a text, not as a key), or zero.
inline char32_t typedCharacter(const portals::InputEvent &event) {
    const auto *typed = std::get_if<portals::TextInputEvent>(&event);

    return typed && !typed->modifiers.alt && !typed->modifiers.control && !typed->modifiers.super ? typed->scalar
                                                                                                    : char32_t{};
}

/// Whether the widget has the keyboard focus.
template <class T> bool hasFocus(portals::Application &app, const portals::ui::Ref<T> &widget) {
    const auto focused = app.router().focused();

    return focused && focused->id() == widget.node().id();
}

/// The headings of a table: light bold text on slate.
inline portals::CellStyle headingStyle() {
    return portals::CellStyle{portals::RgbColor{235, 238, 245}, portals::RgbColor{60, 66, 80}, true, false, false};
}

/// A price, a size or a volume: up to 6 significant digits, "-" for NaN and infinity.
inline std::string number(double value) {
    return std::isfinite(value) ? std::format("{:.6g}", value) : std::string{"-"};
}

/// A volume in the fixed-point notation with the thousands separated (47,184,000); a fractional one keeps two
/// decimals (1,234.50); "-" for NaN and infinity.
inline std::string volume(double value) {
    if (!std::isfinite(value)) {
        return "-";
    }

    auto text = std::format("{:.2f}", value);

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

/// The local time of day with milliseconds: HH:MM:SS.mmm.
inline std::string timeOfDay(std::int64_t milliseconds) {
    const std::time_t seconds = static_cast<std::time_t>(milliseconds / 1000);
    std::tm localTime{};

#if defined(_WIN32)
    localtime_s(&localTime, &seconds);
#else
    localtime_r(&seconds, &localTime);
#endif

    return std::format("{:02}:{:02}:{:02}.{:03}", localTime.tm_hour, localTime.tm_min, localTime.tm_sec,
                       (milliseconds % 1000 + 1000) % 1000);
}

/// The local date and time: YYYY-MM-DD HH:MM.
inline std::string dateTime(std::int64_t milliseconds) {
    const std::time_t seconds = static_cast<std::time_t>(milliseconds / 1000);
    std::tm localTime{};

#if defined(_WIN32)
    localtime_s(&localTime, &seconds);
#else
    localtime_r(&seconds, &localTime);
#endif

    return std::format("{:04}-{:02}-{:02} {:02}:{:02}", localTime.tm_year + 1900, localTime.tm_mon + 1,
                       localTime.tm_mday, localTime.tm_hour, localTime.tm_min);
}

/// The date in UTC: YYYY-MM-DD. Daily candles start at midnight UTC, so their local date can be the day before.
inline std::string utcDate(std::int64_t milliseconds) {
    const auto days = std::chrono::floor<std::chrono::days>(
        std::chrono::sys_time<std::chrono::milliseconds>{std::chrono::milliseconds{milliseconds}});
    const std::chrono::year_month_day date{days};

    return std::format("{:04}-{:02}-{:02}", static_cast<int>(date.year()), static_cast<unsigned>(date.month()),
                       static_cast<unsigned>(date.day()));
}

/**
 * An immutable snapshot of rows for a Portals model.
 *
 * Portals models are replaced as a whole: the sample builds a new snapshot with the next revision from the rows of the
 * store and publishes it.
 *
 * @tparam Row The row type of the model.
 */
template <class Row> class VectorSnapshot final : public portals::ModelSnapshot<Row> {
    std::vector<portals::ModelRow<Row>> rows_;

    public:
    VectorSnapshot(std::uint64_t revision, std::vector<portals::ModelRow<Row>> rows)
        : portals::ModelSnapshot<Row>(revision, rows.size()), rows_(std::move(rows)) {
    }

    portals::ModelRows<Row> read(portals::RowRange range) const override {
        if (range.first > rows_.size() || range.count > rows_.size() - static_cast<std::size_t>(range.first)) {
            return {portals::RangeState::FAILED, {}, "the range is out of the rows"};
        }

        return {portals::RangeState::READY, std::span(rows_).subspan(static_cast<std::size_t>(range.first), range.count),
                {}};
    }

    portals::RowLookup locateRow(portals::RowId id) const override {
        const auto found = std::ranges::find(rows_, id, &portals::ModelRow<Row>::id);

        return found == rows_.end() ? portals::RowLookup{portals::RowLookupState::NOT_FOUND}
                                    : portals::RowLookup{portals::RowLookupState::FOUND,
                                                         static_cast<std::uint64_t>(found - rows_.begin())};
    }
};

/**
 * Publishes the rows to a Portals model on the UI thread. A snapshot that the scheduler queue does not accept yet is kept
 * and retried by the next publish() or flush(); a newer snapshot replaces it, because every snapshot is complete.
 *
 * @tparam Row The row type of the model.
 */
template <class Row> class ModelFeeder final {
    portals::ManagedModel<Row> model_{};
    std::shared_ptr<const portals::ModelSnapshot<Row>> pending_{};
    std::uint64_t revision_{1};

    public:
    /// The empty first snapshot of the model.
    [[nodiscard]] std::shared_ptr<const portals::ModelSnapshot<Row>> initial() const {
        return std::make_shared<const VectorSnapshot<Row>>(revision_, std::vector<portals::ModelRow<Row>>{});
    }

    /// Binds the feeder to the model made from initial().
    void bind(portals::ManagedModel<Row> model) {
        model_ = std::move(model);
    }

    /// Publishes the new rows.
    void publish(std::vector<portals::ModelRow<Row>> rows) {
        pending_ = std::make_shared<const VectorSnapshot<Row>>(++revision_, std::move(rows));
        flush();
    }

    /// Retries the snapshot that was not accepted.
    void flush() {
        if (!pending_) {
            return;
        }

        const auto publisher = model_.publisher();

        if (!publisher) {
            // The scene is closing.
            pending_.reset();

            return;
        }

        const auto published = publisher->publish(pending_);

        if (published || published.error() != portals::SchedulerError::WOULD_BLOCK) {
            pending_.reset();
        }
    }
};

/**
 * Calls a function on the UI thread at a fixed period, between the frames. The scheduler of Portals sleeps between the
 * calls, so the sample does not spin.
 */
class PeriodicTask final {
    portals::Application &app_;
    portals::UiScope scope_;
    portals::Subscription timer_{};
    std::function<void()> function_;
    portals::SchedulerTime period_;
    bool stopped_{};

    void schedule() {
        timer_ = take(app_.scheduler().at(scope_, app_.now() + period_,
                                          [this] {
                                              if (stopped_) {
                                                  return;
                                              }

                                              function_();

                                              if (!stopped_) {
                                                  schedule();
                                              }
                                          }),
                      "start a timer");
    }

    public:
    /**
     * @param app The application; it must outlive the task.
     * @param period The period in milliseconds.
     * @param function What to call.
     */
    PeriodicTask(portals::Application &app, portals::SchedulerTime period, std::function<void()> function)
        : app_(app), scope_(take(app.scheduler().makeScope(), "make a scope")), function_(std::move(function)),
          period_(period) {
    }

    PeriodicTask(const PeriodicTask &) = delete;
    PeriodicTask &operator=(const PeriodicTask &) = delete;

    /// Starts the calls.
    void start() {
        schedule();
    }

    /// Stops the calls; it is safe to call it again.
    void stop() {
        if (stopped_) {
            return;
        }

        stopped_ = true;
        // A failed disconnect leaves nothing to undo when the calls stop: the scope still ends the timer.
        (void)timer_.disconnect();
    }
};

} // namespace dxfeed::tui
