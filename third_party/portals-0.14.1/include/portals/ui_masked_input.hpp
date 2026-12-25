// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/ui_controls.hpp>

namespace portals::ui {
namespace detail {
/// @cond INTERNAL
inline ManagedError maskSettingsError(Node<Widget> node, MaskFailure cause, const ControlSettings &settings,
                                      std::string_view property) {
  auto failure = error(node, cause.code == MaskError::NO_MEMORY ? TreeError::NO_MEMORY : TreeError::INVALID_ARGUMENT);
  failure.mask = cause;

  if (cause.code == MaskError::NO_MEMORY) {
    return failure;
  }

  auto found = std::ranges::find(settings.origins, property, &ControlPropertyOrigin::path);

  if (property == "text" && (found == settings.origins.end() || !found->source)) {
    const auto changedMask = std::ranges::find(settings.origins, "mask", &ControlPropertyOrigin::path);

    if (changedMask != settings.origins.end() && changedMask->source) {
      property = "mask";
      found = changedMask;
    }
  }

  auto source = found != settings.origins.end() ? found->source : settings.origin;

  if (!source) {
    return failure;
  }

  try {
    auto diagnostic = std::make_shared<ControlContextDiagnostic>();
    diagnostic->path = "MaskedInput." + std::string(property);
    diagnostic->origin = std::move(source);
    auto contextual = controlContextError({ControlContextErrorCode::INVALID_VALUE, std::move(diagnostic)}, node);
    contextual.mask = cause;

    return contextual;
  } catch (const std::bad_alloc &) {
    return failure;
  }
}

struct MaskedRecipeData {
  ManagedState<std::string> model;
  std::optional<InputMask> mask;
};

inline Description<MaskedInput> maskedInputRecipe(ControlSettings arguments,
                                                  std::optional<ManagedState<std::string>> external = {},
                                                  std::optional<InputMask> compiled = {}, LineEditConfig config = {}) {
  auto prepared = std::make_shared<MaskedRecipeData>();

  if (external) {
    prepared->model = *external;
  }

  auto description = Access::cold<MaskedInput>(
    [prepared, external = external.has_value(), compiled = std::move(compiled), options = config.options,
     policy = config.policy](ManagedScene &scene, Node<Widget> parent,
                             MountContext &context) -> std::expected<Node<MaskedInput>, ManagedError> {
      const auto &settings = *context.controlSettings;

      if (external && settings.text) {
        return std::unexpected(maskSettingsError(parent, {MaskError::INITIAL_CONFLICT}, settings, "text"));
      }

      const auto pattern = settings.mask ? std::string_view(*settings.mask)
                           : compiled    ? compiled->pattern()
                                         : std::string_view{};
      auto mask = compiled && compiled->pattern() == pattern ? std::expected<InputMask, MaskFailure>(*compiled)
                                                             : InputMask::compile(pattern);

      if (!mask) {
        return std::unexpected(maskSettingsError(parent, mask.error(), settings, "mask"));
      }

      auto effective = controlLineEditOptions(settings, options, scene.widthPolicy(), {}, parent);

      if (!effective) {
        return std::unexpected(effective.error());
      }

      if (effective->displayMode != LineEditDisplayMode::NORMAL) {
        return std::unexpected(frameContextError(ControlContextErrorCode::INVALID_VALUE, "displayMode", parent));
      }

      auto placeholder = lineEditPlaceholder(*effective, parent);

      if (!placeholder) {
        return std::unexpected(placeholder.error());
      }

      if (!external) {
        auto initial = settings.text ? settings.text->resolve(scene.widthPolicy(), effective->limits)
                                     : TextValue("").resolve(scene.widthPolicy(), effective->limits);

        if (!initial) {
          auto failure = error(parent, TreeError::INVALID_ARGUMENT);

          if (const auto *text = std::get_if<TextError>(&initial.error())) {
            failure.text = *text;
          } else {
            failure.resource = std::get<TextResourceError>(initial.error());
          }

          return std::unexpected(failure);
        }

        if (!initial->bytes().empty()) {
          auto valid = mask->check(*initial);

          if (!valid) {
            return std::unexpected(maskSettingsError(parent, valid.error(), settings, "text"));
          }
        }

        auto source = scene.state(std::string(initial->bytes()));

        if (!source) {
          return std::unexpected(source.error());
        }

        prepared->model = *source;
      }

      prepared->mask = std::move(*mask);

      return scene.emplace<MaskedInput>(parent, *effective, policy, std::move(*placeholder));
    });

  return Access::controlSetup(
    Access::controlArguments(Access::configuredControl(std::move(description), "MaskedInput"), std::move(arguments)),
    [prepared, result = std::move(config.result), clipboard = std::move(config.clipboard),
     validate = std::move(config.validate)](ManagedScene &scene, Node<MaskedInput> node,
                                            const ControlSettings &settings) mutable {
      auto bound = scene.bind(node, prepared->model, *prepared->mask, std::move(result), std::move(clipboard),
                              std::move(validate));

      if (!bound && bound.error().mask && bound.error().mask->code == MaskError::SOURCE_NOT_ACCEPTABLE &&
          settings.mask) {
        // Context enriches the original bind failure; it never replaces its phase or technical/mask cause.
        auto contextual = maskSettingsError(node, *bound.error().mask, settings, "mask");

        if (contextual.sceneResource) {
          bound.error().sceneResource = std::move(contextual.sceneResource);
        }
      }

      return bound;
    });
}

/// @endcond
} // namespace detail

/** @param pattern Required-slot pattern copied now, compiled after final sparse settings merge.
 * @param initial Complete formatted initial value or explicit empty/unset baseline.
 * @return Single-use editor recipe with one scene-owned string Property and ordinary editor/history defaults.
 */
inline Description<MaskedInput> maskedInput(std::string_view pattern, std::string_view initial) {
  return detail::maskedInputRecipe({.text = TextValue(initial), .mask = std::string(pattern)});
}

/** @param pattern Required-slot pattern copied now. @return Empty/unset editor, inheriting sparse context defaults. */
inline Description<MaskedInput> maskedInput(std::string_view pattern) {
  return detail::maskedInputRecipe({.mask = std::string(pattern)});
}

/** @param reference Observing typed slot published after mount. @param pattern Required-slot pattern.
 * @param initial Complete formatted initial text or empty/unset. @return Existing typed masked recipe.
 */
inline Description<MaskedInput> maskedInput(Ref<MaskedInput> reference, std::string_view pattern,
                                            std::string_view initial) {
  return maskedInput(pattern, initial).reference(std::move(reference));
}

/** @param reference Weak typed slot. @param pattern Required-slot pattern. @return Existing empty/unset recipe. */
inline Description<MaskedInput> maskedInput(Ref<MaskedInput> reference, std::string_view pattern) {
  return maskedInput(pattern).reference(std::move(reference));
}

/** @tparam Model Exactly ManagedState<string>; braces do not select a model accidentally.
 * @param pattern Owning pattern copied now. @param model Existing source from the receiving scene.
 * @return Bound editor; explicit text overrides conflict even when equal to the source.
 */
template <class Model>
  requires std::same_as<std::remove_cvref_t<Model>, ManagedState<std::string>>
Description<MaskedInput> maskedInput(std::string_view pattern, Model &&model) {
  return detail::maskedInputRecipe({.mask = std::string(pattern)}, std::forward<Model>(model));
}

/** @tparam Model Exactly ManagedState<string>. @param reference Weak typed observation.
 * @param pattern Required-slot pattern copied now. @param model Existing source.
 * @return Existing bound recipe with the observing slot.
 */
template <class Model>
  requires std::same_as<std::remove_cvref_t<Model>, ManagedState<std::string>>
Description<MaskedInput> maskedInput(Ref<MaskedInput> reference, std::string_view pattern, Model &&model) {
  return maskedInput(pattern, std::forward<Model>(model)).reference(std::move(reference));
}

/** @tparam Model Exactly a checked managed string state. @param pattern Required-slot pattern.
 * @param model Original checked source admission. @return Existing bound recipe or its complete cold prerequisite
 * error.
 */
template <class Model>
  requires std::same_as<std::remove_cvref_t<Model>, std::expected<ManagedState<std::string>, ManagedError>>
Description<MaskedInput> maskedInput(std::string_view pattern, Model &&model) {
  if (!model) {
    return detail::Access::failed<MaskedInput>(model.error());
  }

  return maskedInput(pattern, *model);
}

/** @tparam Model Exactly a checked managed string state. @param reference Weak typed observation.
 * @param pattern Required-slot pattern. @param model Checked source admission.
 * @return Existing recipe preserving the original checked source error before any native construction.
 */
template <class Model>
  requires std::same_as<std::remove_cvref_t<Model>, std::expected<ManagedState<std::string>, ManagedError>>
Description<MaskedInput> maskedInput(Ref<MaskedInput> reference, std::string_view pattern, Model &&model) {
  return maskedInput(pattern, std::forward<Model>(model)).reference(std::move(reference));
}

/** @param mask Compiled immutable policy shared by value. @param initial Complete initial text or empty/unset.
 * @return Existing typed recipe; later present mask settings override the supplied pattern explicitly.
 */
inline Description<MaskedInput> maskedInput(InputMask mask, std::string_view initial = {}) {
  ControlSettings arguments{.text = TextValue(initial), .mask = std::string(mask.pattern())};

  return detail::maskedInputRecipe(std::move(arguments), {}, std::move(mask));
}

/** @param mask Checked compiled policy; original failure survives recipe erasure and nested containers.
 * @param initial Complete initial text or empty/unset. @return Existing recipe or cold failed recipe.
 */
inline Description<MaskedInput> maskedInput(std::expected<InputMask, MaskFailure> mask, std::string_view initial = {}) {
  if (!mask) {
    return detail::Access::failed<MaskedInput>(detail::maskSettingsError({}, mask.error(), {}, "mask"));
  }

  return maskedInput(std::move(*mask), initial);
}
} // namespace portals::ui
