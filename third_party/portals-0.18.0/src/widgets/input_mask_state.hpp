// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/input_mask.hpp>
#include <portals/text_history.hpp>

namespace portals::detail {
struct MaskEdit {
  // MSVC Debug string moves can allocate; keep owning transfers inside the fallible preparation boundary.
  ~MaskEdit() = default;

  std::string text;
  std::size_t cursor{};
};

// Called only before the existing LineEdit history transaction. Byte positions are actual EGC boundaries.
struct InputMaskAccess {
  static std::expected<MaskEdit, MaskFailure> prepare(const InputMask &, const GraphemeText &, std::size_t begin,
                                                      std::size_t end, std::string_view inserted, TextHistoryKind,
                                                      WidthPolicy, TextLimits);
};
} // namespace portals::detail
