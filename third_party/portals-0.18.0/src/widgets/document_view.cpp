// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "document_view_state.hpp"
#include <algorithm>
#include <limits>

namespace portals::detail {
ScrollAreaOptions documentScrollOptions() {
  ScrollAreaOptions options;
  options.wheelStep = 1;
  options.horizontal = ScrollBarPolicy::NEVER;
  options.vertical = ScrollBarPolicy::AUTO;
  options.placement = ScrollPlacement::ON_FRAME;
  options.frame = BorderOptions{};
  return options;
}

} // namespace portals::detail

namespace portals {
namespace {
SourceError documentTreeError(TreeError error) noexcept {
  switch (error) {
  case TreeError::WRONG_THREAD:
    return SourceError::WRONG_THREAD;
  case TreeError::NO_MEMORY:
    return SourceError::NO_MEMORY;
  case TreeError::CLOSED:
    return SourceError::CLOSED;
  case TreeError::WOULD_BLOCK:
    return SourceError::WOULD_BLOCK;
  default:
    return SourceError::INVALID_ARGUMENT;
  }
}
} // namespace

DocumentView::DocumentView(WidthPolicy width, DocumentViewConfig config, ControlStyle style, FrameOptions frame,
                           std::optional<ScrollAreaOptions> scroll)
    : ScrollArea({}, width, scroll.value_or(detail::documentScrollOptions()), style, DEFAULT_VIEWPORT_POLICY,
                 std::move(frame), std::in_place),
      document_(std::make_shared<detail::DocumentViewState>()) {
  document_->width = width;
  document_->config = config;
  document_->status.mode = config.mode;
  document_->status.language = config.language;
  document_->status.syntax = config.syntax;
  document_->status.highlighting = config.mode == DocumentViewMode::TEXT && config.language != DocumentLanguage::PLAIN
                                     ? DocumentSyntaxState::PENDING
                                     : DocumentSyntaxState::DISABLED;
  if (!scroll) {
    document_->textHorizontalPolicy = ScrollBarPolicy::NEVER;
    if (config.mode == DocumentViewMode::HEX) {
      detail::ScrollWidgetAccess::state(*this).area.horizontal = ScrollBarPolicy::AUTO;
    }
  }
}

DocumentView::~DocumentView() = default;

std::expected<CellSize, TreeError> DocumentView::measureChildren(std::span<const MeasuredChild> children) const {
  if (!children.empty()) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  const auto &scroll = detail::ScrollWidgetAccess::state(*this);
  const auto insets = detail::scrollFrameInsets(scroll);
  const auto frame = document_->frame;
  const auto rows = frame
                      ? (frame->columns.count == 2 ? std::min<std::size_t>(frame->rows.size(), frame->columns.height)
                                                   : frame->rows.size())
                      : 0;
  const auto width = frame && frame->hex ? static_cast<std::int32_t>(frame->hex->columns)
                     : frame             ? frame->viewport.width
                                         : 0;
  // The vertical chrome projects byte position, never the size of the resident row window.
  // Unknown extents have no global thumb; keyboard and wheel navigation remain available.
  scroll.extent = {static_cast<std::uint64_t>(std::max(width, 0)),
                   frame && frame->status.byteExtent ? *frame->status.byteExtent : 0};

  return CellSize{width + insets.left + insets.right, static_cast<std::int32_t>(rows) + insets.top + insets.bottom};
}

std::expected<void, TreeError> DocumentView::paint(PaintContext &context) {
  // Capture owning payload and value-only presentation before sink callbacks.
  // Submission uses only captured owning payload and value-only presentation.
  const auto &scroll = detail::ScrollWidgetAccess::state(*this);
  const auto viewport = CellRect::from(scroll.geometry.viewportOrigin, scroll.geometry.viewport);
  const bool arranged = scroll.arranged;
  const auto frame = document_->frame;
  const auto palette = document_->roles.snapshot();
  const auto searchSelection = document_->search ? document_->search->selection : std::nullopt;
  const bool showSearch = frame && frame->search && searchSelection && frame->search->selection == *searchSelection &&
                          frame->status.revision == searchSelection->revision &&
                          frame->status.mode == document_->config.mode &&
                          detail::sameDocumentDecoderOptions(frame->search->decoderOptions, document_->config.decoder);
  const bool statusError = document_->status.error.has_value();
  const auto *errorCaption = statusError ? document_->errorCaption.get() : nullptr;
  std::optional<ComputedStyle> manual;
  const auto computed = computedStyle();
  if (!computed) {
    manual.emplace(styleDefaults());
  }
  const auto resolved = computed ? detail::ComputedStyleView(*computed) : detail::ComputedStyleView(*manual);
  const auto state = !scroll.enabled ? StyleState::DISABLED : scroll.focused ? StyleState::FOCUSED : StyleState::NORMAL;
  const auto surface = !scroll.enabled ? resolved.disabled : scroll.focused ? resolved.focused : resolved.normal;
  const auto roleStyle = [&](std::string_view name) {
    return palette ? palette->find(name, state).value_or(surface) : surface;
  };
  const auto body = roleStyle("body");
  const auto gutter = roleStyle("gutter");
  const auto position = roleStyle("position");
  const auto match = roleStyle("match");
  const auto *options = detail::scrollFrameOptions(scroll);
  std::optional<CellRect> footer;
  const bool currentPosition =
    frame && frame->footer && !statusError && (!document_->status.waiting || frame->status.waiting);
  if (currentPosition && options && options->sides.bottom && scroll.allocation.width > 2 &&
      scroll.allocation.height > 1) {
    auto area = CellRect::from({1, scroll.allocation.height - 1}, {scroll.allocation.width - 2, 1});
    if (area) {
      footer = *area;
    }
  }
  const auto chrome = ScrollArea::paint(context);
  if (!chrome) {
    return chrome;
  }
  if (!arranged || !viewport || viewport->empty()) {
    return {};
  }
  const auto code = document_->code.frame;
  const bool sharedColors =
    frame && frame->status.mode == DocumentViewMode::TEXT && code && code->base == frame &&
    (code->accuracy == DocumentSyntaxAccuracy::EXACT || frame->status.syntaxAccuracy != DocumentSyntaxAccuracy::EXACT);
  const auto columns = frame && frame->columns.capacity > 0
                         ? frame->columns
                         : detail::documentColumnLayout(viewport->size(), DocumentViewConfig{});
  const auto columnArea = [&](std::int32_t column) -> std::optional<CellRect> {
    const auto left =
      std::int64_t{viewport->origin().x} + std::int64_t{column} * (std::int64_t{columns.width} + columns.gap);
    const auto right = std::int64_t{viewport->origin().x} + viewport->size().width;

    if (left >= right) {
      return std::nullopt;
    }

    const auto width = static_cast<std::int32_t>(std::min<std::int64_t>(columns.width, right - left));
    const auto area =
      CellRect::from({static_cast<std::int32_t>(left), viewport->origin().y}, {width, viewport->size().height});

    return area ? std::optional(*area) : std::nullopt;
  };
  const auto firstColumn = columnArea(0);

  if (!firstColumn) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }

  const auto gutterCells = frame ? std::min(frame->gutterCells, firstColumn->size().width) : 0;
  const auto bodyArea = CellRect::from({viewport->origin().x + gutterCells, viewport->origin().y},
                                       {firstColumn->size().width - gutterCells, viewport->size().height});
  const auto gutterArea = CellRect::from(viewport->origin(), {gutterCells, viewport->size().height});
  if (!bodyArea || !gutterArea) {
    return std::unexpected(TreeError::INVALID_ARGUMENT);
  }
  const auto fillPart = [&](CellRect area, CellStyle paint) {
    if (area.empty()) {
      return std::expected<void, TreeError>{};
    }
    const RenderCommand fill = FillCommand{area, area, paint};
    return context.submit(std::span(&fill, 1));
  };
  auto painted = fillPart(*viewport, body);
  if (!painted) {
    return painted;
  }
  for (std::uint8_t column = 0; column < columns.count; ++column) {
    const auto area = columnArea(column);

    if (!area) {
      continue;
    }

    const auto part = CellRect::from(area->origin(), {std::min(gutterCells, area->size().width), area->size().height});

    if (!part) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }

    painted = fillPart(*part, gutter);

    if (!painted) {
      return painted;
    }
  }
  if (statusError) {
    if (errorCaption && !bodyArea->empty()) {
      const RenderCommand command = TextCommand{bodyArea->origin(), errorCaption->text, *bodyArea, body};
      return context.submit(std::span(&command, 1));
    }
    return {};
  }
  if (!frame) {
    return painted;
  }
  const auto count = std::min<std::size_t>(frame->rows.size(), static_cast<std::size_t>(columns.capacity));
  for (std::size_t row = 0; row < count; ++row) {
    const auto column = static_cast<std::int32_t>(row / columns.height);
    const auto localRow = static_cast<std::int32_t>(row % columns.height);
    const auto area = columnArea(column);

    if (!area || localRow >= viewport->size().height) {
      continue;
    }

    const auto y = viewport->origin().y + localRow;
    const auto gutterWidth = std::min(gutterCells, area->size().width);
    const auto bodyRect = CellRect::from({area->origin().x + gutterWidth, viewport->origin().y},
                                         {area->size().width - gutterWidth, viewport->size().height});
    const auto gutterRect = CellRect::from(area->origin(), {gutterWidth, viewport->size().height});

    if (!bodyRect || !gutterRect) {
      return std::unexpected(TreeError::INVALID_ARGUMENT);
    }

    const auto bodyArea = std::optional(bodyRect->intersection(*viewport));
    const auto gutterArea = std::optional(gutterRect->intersection(*viewport));
    if (!bodyArea->empty()) {
      const RenderCommand command = TextCommand{{bodyArea->origin().x, y}, frame->rows[row], *bodyArea, body};
      painted = context.submit(std::span(&command, 1));
      if (!painted) {
        return painted;
      }
    }
    if (!sharedColors && frame->text && row < frame->text->rows.size()) {
      for (const auto &run : frame->text->rows[row]) {
        const auto name = run.role == SemanticRole::KEYWORD      ? "keyword"
                          : run.role == SemanticRole::NUMBER     ? "number"
                          : run.role == SemanticRole::STRING     ? "string"
                          : run.role == SemanticRole::COMMENT    ? "comment"
                          : run.role == SemanticRole::IDENTIFIER ? "identifier"
                          : run.role == SemanticRole::OPERATOR   ? "operator"
                          : run.role == SemanticRole::HEADING    ? "heading"
                                                                 : "markup";
        const RenderCommand command = TextCommand{{bodyArea->origin().x + run.column, y},
                                                  frame->rows[row],
                                                  *bodyArea,
                                                  roleStyle(name),
                                                  0,
                                                  run.first,
                                                  run.count};
        painted = context.submit(std::span(&command, 1));
        if (!painted) {
          return painted;
        }
      }
    }
    if (sharedColors && row < code->rows.size()) {
      for (const auto &run : code->rows[row]) {
        if (run.role == "syntax.normal")
          continue;
        const auto name = run.role.starts_with("syntax.") ? run.role.substr(7) : std::string_view{"body"};
        const RenderCommand command = TextCommand{{bodyArea->origin().x + run.column, y},
                                                  frame->rows[row],
                                                  *bodyArea,
                                                  roleStyle(name),
                                                  0,
                                                  run.first,
                                                  run.count};
        painted = context.submit(std::span(&command, 1));
        if (!painted)
          return painted;
      }
    }
    if (frame->hex && row < frame->hex->rows.size()) {
      for (const auto &run : frame->hex->rows[row]) {
        const auto name = run.role == detail::DocumentHexRole::GUTTER      ? "gutter"
                          : run.role == detail::DocumentHexRole::ZERO      ? "hex-zero"
                          : run.role == detail::DocumentHexRole::PRINTABLE ? "hex-printable"
                          : run.role == detail::DocumentHexRole::CONTROL   ? "hex-control"
                                                                           : "hex-high-byte";
        const RenderCommand command =
          TextCommand{{bodyArea->origin().x + run.column, y}, run.text, *bodyArea, roleStyle(name)};
        painted = context.submit(std::span(&command, 1));
        if (!painted) {
          return painted;
        }
      }
    }
    if (showSearch) {
      for (const auto &run : frame->search->runs) {
        if (run.row != row) {
          continue;
        }

        const RenderCommand command = TextCommand{
          {bodyArea->origin().x + run.column, y}, frame->rows[row], *bodyArea, match, 0, run.first, run.count};

        painted = context.submit(std::span(&command, 1));
        if (!painted) {
          return painted;
        }
      }
    }
    if (!gutterArea->empty() && frame->gutters && row < frame->gutters->size()) {
      const RenderCommand command =
        TextCommand{{gutterArea->origin().x, y}, (*frame->gutters)[row], *gutterArea, gutter};
      painted = context.submit(std::span(&command, 1));
      if (!painted) {
        return painted;
      }
    }
  }
  if (footer) {
    const RenderCommand command = TextCommand{footer->origin(), *frame->footer, *footer, position};
    return context.submit(std::span(&command, 1));
  }
  return {};
}

std::expected<void, SourceError> seekDocumentByte(WidgetTree &tree, Node<DocumentView> node, std::uint64_t offset) {
  std::expected<void, SourceError> result;
  const auto edited = tree.edit(node, [&](DocumentView &widget) {
    auto &state = detail::DocumentViewAccess::state(widget);
    if (!state.source || !state.activity) {
      result = std::unexpected(SourceError::INVALID_ARGUMENT);
      return;
    }
    if (!state.source->capabilities().seekable && offset != state.anchor) {
      result = std::unexpected(SourceError::UNSUPPORTED);
      return;
    }
    state.anchor = offset;
    state.rowDelta = 0;
    state.tail = false;
    state.refresh = true;
    state.status.preparing = true;
    ++state.serial;
  });
  if (!edited) {
    return std::unexpected(documentTreeError(edited.error()));
  }
  if (!result) {
    return result;
  }
  const auto invalidated = tree.invalidate(node, Invalidation::LAYOUT);
  return invalidated ? std::expected<void, SourceError>{} : std::unexpected(documentTreeError(invalidated.error()));
}

std::expected<void, SourceError> refreshDocument(WidgetTree &tree, Node<DocumentView> node) {
  std::expected<void, SourceError> result;
  const auto edited = tree.edit(node, [&](DocumentView &widget) {
    auto &state = detail::DocumentViewAccess::state(widget);
    if (!state.activity) {
      result = std::unexpected(SourceError::INVALID_ARGUMENT);
      return;
    }
    if (state.sourceRefreshSerial == std::numeric_limits<std::uint64_t>::max()) {
      result = std::unexpected(SourceError::IDENTITY_EXHAUSTED);
      return;
    }
    ++state.sourceRefreshSerial;
    const auto previousSerial = state.serial;

    state.refresh = true;
    state.status.preparing = true;
    ++state.serial;

    detail::refreshDocumentRelative(state, previousSerial);
  });
  if (!edited) {
    return std::unexpected(documentTreeError(edited.error()));
  }
  if (!result) {
    return result;
  }
  const auto invalidated = tree.invalidate(node, Invalidation::LAYOUT);
  return invalidated ? std::expected<void, SourceError>{} : std::unexpected(documentTreeError(invalidated.error()));
}

std::expected<DocumentViewStatus, TreeError> documentViewStatus(WidgetTree &tree, Node<DocumentView> node) {
  DocumentViewStatus status;
  const auto read = tree.read(node, [&](const DocumentView &widget) {
    const auto &state = detail::DocumentViewAccess::state(widget);
    status = state.status;
    status.byteOffset = state.anchor;
    if (state.config.codeSyntax && detail::validDocumentCodeSyntax(state.config.codeSyntax)) {
      status.codeLanguage = state.config.codeSyntax->language->name;
      status.sourceHighlighting = state.code.refining;
      if (status.mode == DocumentViewMode::TEXT) {
        const auto &code = state.code.frame;
        if (code && code->base == state.frame &&
            (code->accuracy == DocumentSyntaxAccuracy::EXACT ||
             status.syntaxAccuracy != DocumentSyntaxAccuracy::EXACT)) {
          status.syntaxAccuracy = code->accuracy;
          status.highlighting =
            code->accuracy == DocumentSyntaxAccuracy::EXACT ? DocumentSyntaxState::READY : state.code.state;
        } else if (status.syntaxAccuracy != DocumentSyntaxAccuracy::EXACT) {
          status.highlighting = state.code.state;
        }
      }
      if (state.code.error) {
        status.highlightError = state.code.error->source;
        if (state.code.error->decoding)
          status.highlightErrorOffset = state.code.error->decoding->errorOffset;
      }
    }

  });
  return read ? std::expected<DocumentViewStatus, TreeError>(status) : std::unexpected(read.error());
}
} // namespace portals
