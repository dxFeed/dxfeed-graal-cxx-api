// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/line_edit.hpp>
#include <portals/masked_input.hpp>

namespace portals::detail {
struct LineEditValidationGate;

using LineEditSourceFailure = MaskedInputFailure;

// Private numeric/masked source seam. No second text Property or retained draft is introduced.
struct LineEditSource {
  virtual ~LineEditSource() = default;

  virtual LineEditStatus failedPublication() const noexcept {
    return LineEditStatus::FAILED;
  }

  virtual std::shared_ptr<LineEditValidationGate> gate() {
    return {};
  }

  virtual std::expected<std::optional<PropertyUpdate<std::string>>, TreeError> publish(const std::string &value) {
    auto result = set(value);
    return result ? std::expected<std::optional<PropertyUpdate<std::string>>, TreeError>(std::move(*result))
                  : std::unexpected(result.error());
  }

  // Cancel requires an admitted baseline; display snapshots may intentionally retain an older value.
  virtual std::expected<std::shared_ptr<const PropertyChange<std::string>>, TreeError> cancelSnapshot() {
    return snapshot();
  }

  virtual std::expected<std::shared_ptr<const PropertyChange<std::string>>, TreeError> snapshot() = 0;
  virtual std::expected<PropertyUpdate<std::string>, TreeError> set(const std::string &) = 0;
  virtual std::expected<Subscription, TreeError> observe(Node<LineEdit>, std::function<void()>) = 0;

  virtual const InputMask *inputMask() const noexcept {
    return nullptr;
  }

  virtual std::expected<std::shared_ptr<const PropertyChange<std::string>>, LineEditSourceFailure> checkedSnapshot() {
    auto value = snapshot();
    return value ? std::expected<std::shared_ptr<const PropertyChange<std::string>>, LineEditSourceFailure>(*value)
                 : std::unexpected(LineEditSourceFailure{value.error()});
  }

  virtual std::expected<std::shared_ptr<const PropertyChange<std::string>>, LineEditSourceFailure>
  checkedCancelSnapshot() {
    auto value = cancelSnapshot();
    return value ? std::expected<std::shared_ptr<const PropertyChange<std::string>>, LineEditSourceFailure>(*value)
                 : std::unexpected(LineEditSourceFailure{value.error()});
  }

  virtual bool hasSteps() const noexcept {
    return false;
  }

  virtual std::expected<std::optional<std::string>, TreeError> step(std::string_view, bool, int, bool) {
    return std::optional<std::string>{};
  }
};

struct LineEditSourceAccess {
  static std::expected<LineEditBinding, LineEditSourceFailure>
  bind(WidgetTree &, EventRouter &, Node<LineEdit>, std::shared_ptr<LineEditSource>,
       std::function<void(LineEditResult)>, std::function<bool(std::string_view)>, LineEditEvents = {},
       std::shared_ptr<Property<std::string>> legacy = {}, std::shared_ptr<Clipboard> clipboard = {});

  static std::function<std::expected<LineEditResult, TreeError>(bool)> completion(LineEditBinding &);
  static std::function<std::expected<LineEditResult, TreeError>(const std::string &)> setter(LineEditBinding &);

  static LineEditOptions options(const LineEdit &edit) {
    return edit.options_;
  }

  static std::expected<LineEditResult, TreeError> set(LineEditBinding &, GraphemeText);
  static std::expected<void, TreeError> step(LineEditBinding &, int, bool = false);
  static std::expected<void, LineEditSourceFailure> sync(LineEditBinding &, Node<Widget>);
  static std::expected<std::shared_ptr<const PropertyChange<std::string>>, LineEditSourceFailure>
  snapshot(const LineEditBinding &);
  static std::expected<void, LineEditSourceFailure> setDraft(LineEditBinding &, GraphemeText, std::uint64_t,
                                                             std::optional<ProgrammaticChange>);
};

// Shared checked source attachment for managed and typed-native MaskedInput. No public editor state is copied.
std::expected<LineEditBinding, LineEditSourceFailure>
bindMaskedLineEdit(WidgetTree &, EventRouter &, Node<LineEdit>, std::shared_ptr<Property<std::string>>, InputMask,
                   std::function<void(LineEditResult)>, std::shared_ptr<Clipboard>,
                   std::function<bool(std::string_view)>, LineEditEvents);
} // namespace portals::detail
