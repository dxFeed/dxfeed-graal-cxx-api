// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/line_edit.hpp>

namespace portals::detail {
inline constexpr char MASKED_INPUT_VALIDATION_OPERATION[] = "maskedInput.validate";

struct EditorValidationIdentity {
  std::uint64_t generation{};
  std::uint64_t revision{};

  bool operator==(const EditorValidationIdentity &) const = default;
};

enum class EditorValidationDecision {
  ACCEPT,
  REJECT,
  PENDING
};

// The binding stages work inside its transaction. A routed flush still has an outer tree borrow;
// service and the weak widget retirement hook provide the final cancellation boundary.
struct LineEditValidationGate {
  virtual ~LineEditValidationGate() = default;

  virtual EditTextDraft *draft() const noexcept {
    return nullptr;
  }

  virtual void painted() noexcept {
  }

  virtual bool writable() const noexcept {
    return true;
  }

  virtual std::expected<void, TreeError> admit(std::size_t, bool) {
    return {};
  }

  virtual void accepted() noexcept {
  }

  virtual bool attach(std::shared_ptr<LineEditValidationGate>) {
    return false;
  }

  virtual std::expected<EditorValidationDecision, TreeError> check(std::string_view, EditorValidationIdentity) = 0;
  virtual void retire() noexcept = 0;
  virtual void hold() noexcept = 0;
  virtual void flush(bool afterBorrow) noexcept = 0;
  virtual void close() noexcept = 0;
  // Only the explicit completed worker-error branch carries worker diagnostic provenance.
  virtual void finished(LineEditResult &, bool workerFailure = false) = 0;
};

using EditorValidationComplete = std::function<std::expected<std::optional<LineEditResult>, TreeError>(
  EditorValidationIdentity, bool, std::optional<TreeError>)>;

struct LineEditValidationAccess {
  // Read the existing binding policy against already segmented draft text; no rule/worker/source call occurs.
  static std::expected<bool, TreeError> acceptsShape(const LineEditBinding &, const GraphemeText &);
  static std::expected<EditorValidationComplete, TreeError> attach(LineEditBinding &,
                                                                   std::shared_ptr<LineEditValidationGate>);
  // Used once during FormField mount. Reuses the existing validator/result slots, returning the prior predicate.
  static std::expected<std::function<bool(std::string_view)>, TreeError>
  fieldCallbacks(LineEditBinding &, std::function<bool(std::string_view)>,
                 std::function<std::expected<void, TreeError>(LineEditResult)>);
};
} // namespace portals::detail
