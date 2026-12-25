// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "line_edit_source.hpp"
#include <portals/masked_input.hpp>

namespace portals {
namespace {
struct MaskedSource final : detail::LineEditSource {
  std::shared_ptr<Property<std::string>> model;
  InputMask mask;
  WidthPolicy width;
  TextLimits limits;
  std::optional<std::uint64_t> admittedRevision;

  MaskedSource(std::shared_ptr<Property<std::string>> source, InputMask policy, WidthPolicy receivingWidth,
               TextLimits receivingLimits)
      : model(std::move(source)), mask(std::move(policy)), width(receivingWidth), limits(receivingLimits) {
  }

  const InputMask *inputMask() const noexcept override {
    return &mask;
  }

  std::expected<std::shared_ptr<const PropertyChange<std::string>>, MaskedInputFailure> checkedSnapshot() override {
    try {
      auto current = model->snapshot();

      if (!current) {
        return std::unexpected(MaskedInputFailure{current.error()});
      }

      if (admittedRevision == (*current)->revision || (*current)->value.empty()) {
        admittedRevision = (*current)->revision;

        return *current;
      }

      auto text = GraphemeText::from((*current)->value, width, limits);

      if (!text) {
        return std::unexpected(
          MaskedInputFailure{TreeError::INVALID_ARGUMENT,
                             MaskFailure{MaskError::SOURCE_NOT_ACCEPTABLE, 0, text.error().byte_offset, text.error()}});
      }

      auto valid = mask.check(*text);

      if (valid) {
        admittedRevision = (*current)->revision;
      }

      return valid ? std::expected<std::shared_ptr<const PropertyChange<std::string>>, MaskedInputFailure>(*current)
                   : std::unexpected(MaskedInputFailure{TreeError::INVALID_ARGUMENT, valid.error()});
    } catch (const std::bad_alloc &) {
      return std::unexpected(MaskedInputFailure{TreeError::NO_MEMORY});
    }
  }

  std::expected<std::shared_ptr<const PropertyChange<std::string>>, MaskedInputFailure>
  checkedCancelSnapshot() override {
    return checkedSnapshot();
  }

  std::expected<std::shared_ptr<const PropertyChange<std::string>>, TreeError> snapshot() override {
    auto current = checkedSnapshot();

    return current ? std::expected<std::shared_ptr<const PropertyChange<std::string>>, TreeError>(*current)
                   : std::unexpected(current.error().cause);
  }

  std::expected<PropertyUpdate<std::string>, TreeError> set(const std::string &text) override {
    return model->set(text);
  }

  std::expected<Subscription, TreeError> observe(Node<LineEdit> node, std::function<void()> callback) override {
    return model->observe(node, [callback = std::move(callback)](LineEdit &, auto) {
      callback();
    });
  }
};
} // namespace

std::expected<LineEditBinding, detail::LineEditSourceFailure>
detail::bindMaskedLineEdit(WidgetTree &tree, EventRouter &router, Node<LineEdit> node,
                           std::shared_ptr<Property<std::string>> model, InputMask mask,
                           std::function<void(LineEditResult)> result, std::shared_ptr<Clipboard> clipboard,
                           std::function<bool(std::string_view)> validate, LineEditEvents events) {
  if (!model || !result) {
    return std::unexpected(MaskedInputFailure{TreeError::INVALID_ARGUMENT});
  }

  try {
    LineEditOptions options;
    bool typed{};
    auto inspected = tree.read(node, [&](const LineEdit &edit) {
      typed = dynamic_cast<const MaskedInput *>(&edit) != nullptr;
      options = detail::LineEditSourceAccess::options(edit);
    });

    if (!inspected || !typed || options.displayMode != LineEditDisplayMode::NORMAL) {
      return std::unexpected(MaskedInputFailure{inspected ? TreeError::INVALID_ARGUMENT : inspected.error()});
    }

    auto source =
      std::make_shared<MaskedSource>(std::move(model), std::move(mask), options.widthPolicy, options.limits);

    return detail::LineEditSourceAccess::bind(tree, router, node, std::move(source), std::move(result),
                                              std::move(validate), std::move(events), {}, std::move(clipboard));
  } catch (const std::bad_alloc &) {
    return std::unexpected(MaskedInputFailure{TreeError::NO_MEMORY});
  } catch (...) {
    return std::unexpected(MaskedInputFailure{TreeError::CALLBACK_FAILED});
  }
}

std::expected<LineEditBinding, MaskedInputFailure>
bindMaskedInput(WidgetTree &tree, EventRouter &router, Node<MaskedInput> node,
                std::shared_ptr<Property<std::string>> model, InputMask mask,
                std::function<void(LineEditResult)> result, std::shared_ptr<Clipboard> clipboard,
                std::function<bool(std::string_view)> validate, LineEditEvents events) {
  return detail::bindMaskedLineEdit(tree, router, node, std::move(model), std::move(mask), std::move(result),
                                    std::move(clipboard), std::move(validate), std::move(events));
}

std::expected<void, MaskedInputFailure> syncMaskedInput(LineEditBinding &binding, Node<Widget> focused) {
  return detail::LineEditSourceAccess::sync(binding, focused);
}
} // namespace portals
