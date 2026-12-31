// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "mixed_document_view_state.hpp"
#include <portals/canvas.hpp>

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace portals {
MixedDocumentView::MixedDocumentView(WidthPolicy width, MixedDocumentViewConfig config, ControlStyle style)
    : SizedWidget(DEFAULT_VIEWPORT_POLICY), state_(std::make_shared<detail::MixedViewState>()) {
  if (!config.maxFrameCells || !config.maxFrameBytes || !config.maxClusterBytes || !config.workBytes ||
      !config.workerQuanta || config.maxPendingRows <= 0 || config.imageMaxWidth < 0 ||
      (config.columnCount != 1 && config.columnCount != 2) || config.columnGapCells < 0 || config.minColumnCells <= 0) {
    throw std::invalid_argument("Invalid mixed document capacities");
  }

  state_->width = width;
  state_->config = config;
  state_->style = style;
  state_->focusMark = GraphemeText::from(">", width).value();
  state_->errorCaption = GraphemeText::from("Unable to prepare document.", width).value();
}

MixedDocumentView::~MixedDocumentView() = default;

std::expected<CellSize, TreeError> MixedDocumentView::measure(CellSize available) {
  return CellSize{std::max(0, available.width), std::max(0, available.height)};
}

std::expected<void, TreeError> MixedDocumentView::arrange(CellRect local) {
  state_->size = local.size();

  return {};
}

ComputedStyle MixedDocumentView::styleDefaults() const {
  ComputedStyle result;

  result.normal = state_->style.normal;
  result.focused = state_->style.focused;
  result.disabled = state_->style.disabled;

  return result;
}

std::expected<void, TreeError> MixedDocumentView::paint(PaintContext &context) {
  // A synchronous sink callback must not retire the frame currently being emitted.
  const auto stateOwner = state_;
  const auto frameOwner = stateOwner->frame;
  const auto &state = *stateOwner;
  const auto area = CellRect::from({}, state.size);

  if (!area || area->empty()) {
    return {};
  }

  const auto body = computedStyle() ? computedStyle()->normal : state.style.normal;
  const RenderCommand background = FillCommand{*area, *area, body};
  auto painted = context.submit(std::span(&background, 1));

  if (!painted) {
    return painted;
  }

  if (state.config.showFocusMarker && state.focused && state.focusMark) {
    const auto focused = computedStyle() ? computedStyle()->focused : state.style.focused;
    const RenderCommand marker = TextCommand{{0, 0}, *state.focusMark, *area, focused};

    painted = context.submit(std::span(&marker, 1));

    if (!painted) {
      return painted;
    }
  }

  const bool matchingSource =
    frameOwner && state.source && frameOwner->intent.request.resource == state.source->resource();

  if (!matchingSource || state.size.width <= 1 || frameOwner->intent.width != state.width) {
    if (!state.frame && state.status.error && state.errorCaption && state.size.width > 1) {
      const RenderCommand error = TextCommand{{1, 0}, *state.errorCaption, *area, body};

      return context.submit(std::span(&error, 1));
    }

    return {};
  }

  const auto &frame = *frameOwner;
  const auto &presentation = frame.intent.presentation;
  const auto columns = presentation.columnCount;
  const auto columnRows =
    presentation.viewport.height > 0 ? presentation.viewport.height : frame.intent.viewport.height;
  const auto columnWidth = frame.intent.viewport.width;
  const auto gap = presentation.columnGapCells;
  const auto count = std::min(frame.rows.size(), static_cast<std::size_t>(frame.intent.viewport.height));
  detail::MixedLinkGroups links;
  const auto selection =
    frame.intent.request.revision.dataRevision == state.status.revision ? state.selectedLink : std::nullopt;

  for (std::size_t index = 0; index < count;) {
    const auto column = static_cast<std::int32_t>(index / static_cast<std::size_t>(columnRows));
    const auto y = static_cast<std::int32_t>(index % static_cast<std::size_t>(columnRows));
    if (column >= columns) {
      break;
    }

    const auto left = 1 + column * (columnWidth + gap);
    const auto columnArea = CellRect::from({left, 0}, {columnWidth, columnRows});

    if (!columnArea) {
      return std::unexpected(TreeError::INVALID_GEOMETRY);
    }

    const auto clip = columnArea->intersection(*area);
    const bool rowVisible = y < state.size.height && !clip.empty();

    if (const auto *text = std::get_if<detail::MixedProjectionTextRow>(&frame.rows[index])) {
      if (text->rowBackground && rowVisible) {
        auto rowStyle = body;
        rowStyle.background = *text->rowBackground;
        const auto row = CellRect::from({left, y}, {columnWidth, 1});
        const RenderCommand fill = FillCommand{*row, clip, rowStyle};

        painted = context.submit(std::span(&fill, 1));
        if (!painted) {
          return painted;
        }
      }

      for (const auto &run : text->runs) {
        auto style = run.style == CellStyle{} ? body : run.style;
        const auto linkIndex = links.visit(run.link);

        if (run.link) {
          style.underline = true;

          if (state.focused && linkIndex == selection) {
            style = computedStyle() ? computedStyle()->selected : state.style.focused;
            style.underline = true;
          }
        }

        if (rowVisible) {
          const RenderCommand command = TextCommand{{left + run.column, y},
                                                    run.isolatedText ? *run.isolatedText : text->text,
                                                    clip,
                                                    style,
                                                    0,
                                                    run.first,
                                                    run.count};

          painted = context.submit(std::span(&command, 1));

          if (!painted) {
            return painted;
          }
        }
      }

      ++index;

      continue;
    }

    links.separate();

    const auto &image = std::get<detail::MixedProjectionImageRow>(frame.rows[index]);
    auto end = index + 1;
    const auto columnEnd = std::min(count, index + static_cast<std::size_t>(columnRows - y));

    // The same owning image may continue in the next column, with a separate
    // physical clip and origin. Never combine a raster command across the gutter.
    while (end < columnEnd) {
      const auto *next = std::get_if<detail::MixedProjectionImageRow>(&frame.rows[end]);

      if (!next || next->block != image.block || next->image.id() != image.image.id() ||
          next->rowWithinImage != image.rowWithinImage + end - index) {
        break;
      }

      ++end;
    }

    auto *raster = context.rasterPaint();

    if (!raster) {
      return std::unexpected(TreeError::INVALID_GEOMETRY);
    }

    const auto geometry = raster->geometry();
    const auto &expected = frame.intent.geometry;

    // Keep the old owning frame while reflow prepares, but never submit pixels
    // under a different captured metric/domain revision.
    if (rowVisible && geometry.units_per_cell.width == expected.units_per_cell.width &&
        geometry.units_per_cell.height == expected.units_per_cell.height && geometry.revision == expected.revision &&
        geometry.resource_domain == expected.resource_domain && geometry.provenance == expected.provenance) {
      const auto originY = (static_cast<std::int64_t>(y) - static_cast<std::int64_t>(image.rowWithinImage)) *
                           geometry.units_per_cell.height;

      if (originY < std::numeric_limits<std::int32_t>::min() || originY > std::numeric_limits<std::int32_t>::max()) {
        return std::unexpected(TreeError::INVALID_GEOMETRY);
      }

      const auto originX = static_cast<std::int64_t>(left) * geometry.units_per_cell.width + image.horizontalOffset;

      if (originX > std::numeric_limits<std::int32_t>::max() || originX < 0) {
        return std::unexpected(TreeError::INVALID_GEOMETRY);
      }

      const auto imageArea = CellRect::from({left, y}, {columnWidth, static_cast<std::int32_t>(end - index)});
      const auto imageClip = imageArea->intersection(clip);
      Canvas canvas(context, imageClip);
      const auto extent = image.image.extent();
      const auto submitted = canvas.image(image.image,
                                          {static_cast<std::int32_t>(originX), static_cast<std::int32_t>(originY),
                                           image.destination.width, image.destination.height},
                                          {0, 0, extent.width, extent.height}, 0, image.transparent_color);

      if (!submitted) {
        return std::unexpected(submitted.error().kind == RasterErrorKind::ALLOCATION_FAILURE
                                 ? TreeError::NO_MEMORY
                                 : TreeError::INVALID_GEOMETRY);
      }
    }

    index = end;
  }

  return {};
}

std::expected<MixedDocumentViewStatus, TreeError> mixedDocumentViewStatus(WidgetTree &tree,
                                                                          Node<MixedDocumentView> node) {
  MixedDocumentViewStatus status;
  const auto read = tree.read(node, [&](const MixedDocumentView &view) {
    const auto &state = detail::MixedViewAccess::state(view);

    status = state.status;
    status.table.reset();

    if (state.frame && state.source && state.frame->intent.request.resource == state.source->resource() &&
        state.frame->intent.request.revision.dataRevision == state.status.revision) {
      for (const auto &row : state.frame->rows) {
        if (const auto *text = std::get_if<detail::MixedProjectionTextRow>(&row); text && text->table) {
          status.table = text->table;
          break;
        }
      }
    }
  });

  if (!read) {
    return std::unexpected(read.error());
  }

  return status;
}
} // namespace portals
