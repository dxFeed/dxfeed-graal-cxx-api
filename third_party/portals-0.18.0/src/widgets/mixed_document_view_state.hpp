// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include "mixed_document_projection.hpp"
#include <portals/mixed_document_view.hpp>

#include <algorithm>
#include <limits>

namespace portals::ui::detail {
struct SceneActivity;
}

namespace portals::detail {
/** @brief Allocation-free cursor over linked runs of one pinned immutable frame.
 * Equal adjacent targets share one ordinal across wrapping/style splits. Unlinked runs
 * and images break adjacency. The borrowed previous target never escapes this stack cursor.
 */
struct MixedLinkGroups {
  const MixedAnchor *previous{};
  std::size_t count{};

  std::optional<std::size_t> visit(const std::optional<MixedAnchor> &target) noexcept {
    if (!target) {
      separate();
      return {};
    }

    if (!previous || *previous != *target) {
      ++count;
    }

    previous = &*target;

    return count - 1;
  }

  void separate() noexcept {
    previous = nullptr;
  }
};

struct MixedViewLayout {
  CellSize flow;
  MixedProjectionPresentation presentation;
};

// Only the physical allocation and immutable configuration determine this mapping.
// All columns have the same wrap width; an odd spare cell remains background.
inline MixedViewLayout mixedViewLayout(CellSize size, const MixedDocumentViewConfig &config) noexcept {
  const CellSize physical{size.width > 0 ? size.width - 1 : 0, std::max(0, size.height)};
  const auto minimum = static_cast<std::int64_t>(config.minColumnCells) * 2 + config.columnGapCells;
  const bool two = config.columnCount == 2 && physical.width >= minimum &&
                   physical.height <= std::numeric_limits<std::int32_t>::max() / 2;
  const auto count = static_cast<std::uint8_t>(two ? 2 : 1);
  const auto gap = two ? config.columnGapCells : 0;
  const auto width = two ? (physical.width - gap) / 2 : physical.width;

  return {{width, physical.height * count}, {physical, count, gap}};
}

struct MixedViewState {
  SourceCredit credit;
  WidthPolicy width;
  MixedDocumentViewConfig config;
  ControlStyle style;
  CellSize size;
  bool focused{};
  std::optional<GraphemeText> focusMark;
  std::optional<GraphemeText> errorCaption;
  std::shared_ptr<MixedDocumentSource> source;
  std::shared_ptr<const MixedProjectionFrame> frame;
  std::shared_ptr<ui::detail::SceneActivity> activity;
  MixedDocumentViewStatus status;
  // Every input wakes layout; only an absolute command supersedes its target.
  std::uint64_t serial{1};
  std::uint64_t navigationSerial{1};
  // The accepted frame proves EOF only for this absolute navigation base.
  std::uint64_t frameNavigationSerial{};
  // Outstanding movement from the committed frame, including the active batch.
  std::int64_t rows{};
  std::optional<MixedAnchor> reveal;
  bool home{};
  bool tail{};
  std::optional<std::size_t> selectedLink;
  bool paintPending{};
};

struct MixedViewAccess {
  static MixedViewState &state(MixedDocumentView &view) {
    return *view.state_;
  }

  static const MixedViewState &state(const MixedDocumentView &view) {
    return *view.state_;
  }

  static std::shared_ptr<MixedViewState> shared(MixedDocumentView &view) {
    return view.state_;
  }
};
} // namespace portals::detail
