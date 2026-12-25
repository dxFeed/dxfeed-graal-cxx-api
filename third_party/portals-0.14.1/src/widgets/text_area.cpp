// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "text_area_state.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>

namespace portals {
namespace {
using detail::TextAreaLayoutError;

constexpr std::int32_t INTRINSIC_WIDTH = 80;
constexpr std::int32_t INTRINSIC_HEIGHT = 8;

TreeError layoutError(TextAreaLayoutError error) noexcept {
  switch (error) {
  case TextAreaLayoutError::NO_MEMORY:
    return TreeError::NO_MEMORY;
  case TextAreaLayoutError::LIMIT_EXCEEDED:
    return TreeError::WOULD_BLOCK;
  default:
    return TreeError::INVALID_ARGUMENT;
  }
}

TextAreaVersion version(const detail::TextAreaState &state) noexcept {
  if (!state.view) {
    return {};
  }

  const auto current = state.view->snapshot();

  return {current.resource, current.revision, current.viewIdentity, current.selectionGeneration};
}

std::size_t addClamped(std::size_t value, std::int64_t amount, std::size_t maximum) noexcept {
  value = std::min(value, maximum);

  if (amount < 0) {
    const auto magnitude = static_cast<std::uint64_t>(-(amount + 1)) + 1;

    return magnitude >= value ? 0 : value - static_cast<std::size_t>(magnitude);
  }

  const auto magnitude = static_cast<std::uint64_t>(amount);

  return magnitude >= maximum - value ? maximum : value + static_cast<std::size_t>(magnitude);
}

std::size_t maxFirstLine(const detail::TextAreaState &state) noexcept {
  const auto height = static_cast<std::size_t>(std::max(state.bounds.size().height, 1));
  const auto count = state.layout ? state.layout->rowCount() : 0;

  return count > height ? count - height : 0;
}

void clampViewport(detail::TextAreaState &state) noexcept {
  state.firstLine = std::min(state.firstLine, maxFirstLine(state));

  const auto width = static_cast<std::size_t>(std::max(state.bounds.size().width, 1));
  const auto maximum = state.maxColumn >= width ? state.maxColumn - width + 1 : 0;

  state.firstColumn = std::min(state.firstColumn, maximum);
}

void revealCaret(detail::TextAreaState &state) noexcept {
  if (!state.layout || !state.view) {
    return;
  }

  const auto current = state.view->snapshot();
  const auto location = state.layout->locate(current.selection.cursor);

  if (!location) {
    return;
  }

  const auto height = static_cast<std::size_t>(std::max(state.bounds.size().height, 1));
  const auto width = static_cast<std::size_t>(std::max(state.bounds.size().width, 1));

  if (location->row < state.firstLine) {
    state.firstLine = location->row;
  } else if (location->row - state.firstLine >= height) {
    state.firstLine = location->row - height + 1;
  }

  std::size_t caretWidth = 1;
  const auto &text = state.layout->text();
  const auto next = text.nextCursor(current.selection.cursor);

  if (next && *next > current.selection.cursor) {
    const auto after = state.layout->locate(*next);

    if (after && after->row == location->row) {
      caretWidth = std::min(width, std::max<std::size_t>(after->column - location->column, 1));
    }
  }

  if (location->column < state.firstColumn) {
    state.firstColumn = location->column;
  } else if (location->column - state.firstColumn > width - caretWidth) {
    state.firstColumn = location->column - (width - caretWidth);
  }

  clampViewport(state);
}

std::expected<void, TreeError> projectFrame(detail::TextAreaState &state) {
  if (!state.layout || !state.view) {
    state.frame.reset();

    return {};
  }

  const auto currentVersion = version(state);

  if (state.frame && state.frame->version == currentVersion && state.frame->bounds == state.bounds &&
      state.frame->firstLine == state.firstLine && state.frame->firstColumn == state.firstColumn) {
    return {};
  }

  // Retire stale text before any allocation. A preparation failure must not paint
  // an old revision as though it were the newly accepted document.
  state.frame.reset();

  const auto width = static_cast<std::size_t>(state.bounds.size().width);
  const auto height = static_cast<std::size_t>(state.bounds.size().height);

  if (height && width > state.options.maxFrameCells / height) {
    return std::unexpected(TreeError::WOULD_BLOCK);
  }

  try {
    auto frame = std::make_shared<detail::TextAreaFrame>();

    frame->version = currentVersion;
    frame->selection = state.view->snapshot().selection;
    frame->layout = state.layout;
    frame->bounds = state.bounds;
    frame->firstLine = state.firstLine;
    frame->firstColumn = state.firstColumn;

    const auto available = state.layout->rowCount() - state.firstLine;
    const auto count = std::min(height, available);
    std::size_t remainingBytes = state.options.maxFrameBytes;
    std::size_t remainingCells = state.options.maxFrameCells;

    frame->rows.reserve(count);

    for (std::size_t row = 0; row < count; ++row) {
      auto projected =
        state.layout->projectRow(state.firstLine + row, state.firstColumn, width, {remainingBytes, remainingCells});

      if (!projected) {
        return std::unexpected(layoutError(projected.error()));
      }

      remainingBytes -= projected->text.bytes().size();
      remainingCells -= width;
      frame->rows.push_back(std::move(*projected));
    }

    const auto caret = state.layout->locate(frame->selection.cursor);

    if (caret && caret->row >= state.firstLine && caret->row - state.firstLine < height &&
        caret->column >= state.firstColumn && caret->column - state.firstColumn < width) {
      const auto x = caret->column - state.firstColumn;
      const auto y = caret->row - state.firstLine;
      std::size_t cells = 1;

      if (y < frame->rows.size()) {
        const auto &spans = frame->rows[y].spans;
        const auto span =
          std::ranges::find(spans, frame->selection.cursor, &detail::TextAreaProjectedSpan::sourceBegin);

        if (span != spans.end() && span->column == x) {
          cells = std::max<std::size_t>(1, span->cells);
        }
      }

      cells = std::min(cells, width - x);
      frame->caret = CellRect::from({static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)},
                                    {static_cast<std::int32_t>(cells), 1})
                       .value();
    }

    state.frame = std::move(frame);

    return {};
  } catch (const std::bad_alloc &) {
    return std::unexpected(TreeError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TreeError::NO_MEMORY);
  }
}

TextAreaResult prepare(detail::TextAreaState &state, bool reveal) {
  TextAreaResult result;

  if (state.configurationError) {
    result.presentationError = state.configurationError;

    return result;
  }

  if (state.attachmentError) {
    result.documentError = state.attachmentError;

    return result;
  }

  if (!state.document || !state.view || !state.view->snapshot().live) {
    result.presentationError = TreeError::CLOSED;

    return result;
  }

  const auto current = state.view->snapshot();
  const auto currentVersion = version(state);
  const bool changedSource = !state.layout || state.layoutVersion.resource != current.resource ||
                             state.layoutVersion.revision != current.revision;

  if (changedSource) {
    result.changed = static_cast<bool>(state.frame) || static_cast<bool>(state.layout);
    state.frame.reset();
    state.layout.reset();

    try {
      const auto &source = state.document->text();
      std::shared_ptr<const GraphemeText> snapshot;

      if (source.policy() == state.width) {
        snapshot = std::make_shared<const GraphemeText>(source);
      } else {
        // Model admission bounds remain authoritative. Re-measuring an already
        // valid finite source must not silently restore the default byte cap.
        TextLimits limits;

        limits.max_input_bytes = source.bytes().size();
        limits.max_cluster_bytes = source.bytes().size();
        limits.max_graphemes = source.graphemes().size();
        limits.max_cells = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());

        auto measured = GraphemeText::from(source.bytes(), state.width, limits);

        if (!measured) {
          result.presentationError = TreeError::INVALID_ARGUMENT;

          return result;
        }

        snapshot = std::make_shared<const GraphemeText>(std::move(*measured));
      }

      auto indexed = detail::TextAreaLayout::create(
        std::move(snapshot), {.tabWidth = state.options.tabWidth, .maxLines = state.options.maxLines});

      if (!indexed) {
        result.presentationError = layoutError(indexed.error());

        return result;
      }

      auto layout = std::make_shared<const detail::TextAreaLayout>(std::move(*indexed));
      const auto top = layout->locate(current.firstVisibleByte);

      state.firstLine = top ? top->row : 0;
      state.maxColumn = 0;

      for (const auto &line : layout->rows()) {
        state.maxColumn = std::max(state.maxColumn, line.cells);
      }

      state.layout = std::move(layout);
      state.layoutVersion = currentVersion;
      result.changed = true;
    } catch (const std::bad_alloc &) {
      result.presentationError = TreeError::NO_MEMORY;

      return result;
    } catch (const std::length_error &) {
      result.presentationError = TreeError::NO_MEMORY;

      return result;
    }
  }

  clampViewport(state);

  if (reveal) {
    revealCaret(state);
  }

  const auto anchor = state.layout->rows()[state.firstLine].begin;

  if (state.view->snapshot().firstVisibleByte != anchor) {
    auto anchored = state.document->setViewAnchor(state.view, anchor);

    if (!anchored) {
      result.documentError = anchored.error();

      return result;
    }
  }

  const auto projected = projectFrame(state);

  if (!projected) {
    result.presentationError = projected.error();
  }

  return result;
}

bool changesSource(TextAreaCommand command) noexcept {
  switch (command) {
  case TextAreaCommand::TYPE:
  case TextAreaCommand::INSERT:
  case TextAreaCommand::PASTE:
  case TextAreaCommand::CUT:
  case TextAreaCommand::CLEAR:
  case TextAreaCommand::NEWLINE:
  case TextAreaCommand::TAB:
  case TextAreaCommand::ERASE_BACKWARD:
  case TextAreaCommand::ERASE_FORWARD:
  case TextAreaCommand::UNDO:
  case TextAreaCommand::REDO:
    return true;
  default:
    return false;
  }
}

std::string_view newlineBytes(TextAreaNewline newline) noexcept {
  switch (newline) {
  case TextAreaNewline::CRLF:
    return "\r\n";
  case TextAreaNewline::CR:
    return "\r";
  default:
    return "\n";
  }
}

TextAreaResult replace(detail::TextAreaState &state, TextAreaCommand command, std::string_view input) {
  const auto current = state.view->snapshot();
  const auto &source = state.document->text();
  auto begin = std::min(current.selection.cursor, current.selection.anchor);
  auto end = std::max(current.selection.cursor, current.selection.anchor);
  auto kind = TextHistoryKind::PROGRAMMATIC;

  switch (command) {
  case TextAreaCommand::TYPE:
    kind = begin == end ? TextHistoryKind::TYPING : TextHistoryKind::REPLACEMENT;
    break;
  case TextAreaCommand::PASTE:
    kind = TextHistoryKind::PASTE;
    break;
  case TextAreaCommand::CUT:
    kind = TextHistoryKind::CUT;
    input = {};
    break;
  case TextAreaCommand::CLEAR:
    begin = 0;
    end = source.bytes().size();
    input = {};
    break;
  case TextAreaCommand::NEWLINE:
    input = newlineBytes(state.options.newline);
    kind = TextHistoryKind::REPLACEMENT;
    break;
  case TextAreaCommand::TAB:
    input = "\t";
    kind = TextHistoryKind::REPLACEMENT;
    break;
  case TextAreaCommand::ERASE_BACKWARD:
    input = {};
    kind = begin == end ? TextHistoryKind::BACKSPACE : TextHistoryKind::REPLACEMENT;

    if (begin == end) {
      begin = source.previousCursor(begin).value();
    }

    break;
  case TextAreaCommand::ERASE_FORWARD:
    input = {};
    kind = begin == end ? TextHistoryKind::FORWARD_DELETE : TextHistoryKind::REPLACEMENT;

    if (begin == end) {
      end = source.nextCursor(end).value();
    }

    break;
  default:
    break;
  }

  TextAreaResult result;
  const auto changed = state.document->replaceFromView(state.view, begin, end, input, kind);

  if (!changed) {
    result.documentError = changed.error();

    return result;
  }

  result.accepted = state.document->revision() != current.revision;
  result.changed = result.accepted || state.view->snapshot().selection != current.selection;
  state.preferredColumn.reset();

  const auto display = prepare(state, true);

  result.changed = result.changed || display.changed;
  result.documentError = display.documentError;
  result.presentationError = display.presentationError;

  return result;
}

TextAreaResult navigate(detail::TextAreaState &state, TextAreaCommand command, bool extend,
                        std::optional<TextSelection> requested) {
  TextAreaResult result;
  const auto current = state.view->snapshot();
  auto selection = current.selection;
  std::expected<std::size_t, detail::TextAreaLayoutError> position{selection.cursor};
  const bool vertical = command == TextAreaCommand::UP || command == TextAreaCommand::DOWN ||
                        command == TextAreaCommand::PAGE_UP || command == TextAreaCommand::PAGE_DOWN;

  if (command == TextAreaCommand::SELECT) {
    state.preferredColumn.reset();

    if (!requested) {
      result.presentationError = TreeError::INVALID_ARGUMENT;

      return result;
    }

    selection = *requested;
  } else if (command == TextAreaCommand::SELECT_ALL) {
    state.preferredColumn.reset();
    selection = {state.document->text().bytes().size(), 0};
  } else {
    const auto &text = state.layout->text();

    if (vertical) {
      const auto location = state.layout->locate(selection.cursor);

      if (!location) {
        result.presentationError = layoutError(location.error());

        return result;
      }

      if (!state.preferredColumn) {
        state.preferredColumn = location->column;
      }

      auto delta = std::ptrdiff_t{1};

      if (command == TextAreaCommand::PAGE_UP || command == TextAreaCommand::PAGE_DOWN) {
        delta = std::max<std::ptrdiff_t>(state.bounds.size().height - 1, 1);
      }

      if (command == TextAreaCommand::UP || command == TextAreaCommand::PAGE_UP) {
        delta = -delta;
      }

      position = state.layout->moveVertical(selection.cursor, delta, *state.preferredColumn);
    } else {
      state.preferredColumn.reset();

      switch (command) {
      case TextAreaCommand::LEFT:
        position = !extend && selection.cursor != selection.anchor ? std::min(selection.cursor, selection.anchor)
                                                                   : text.previousCursor(selection.cursor).value();
        break;
      case TextAreaCommand::RIGHT:
        position = !extend && selection.cursor != selection.anchor ? std::max(selection.cursor, selection.anchor)
                                                                   : text.nextCursor(selection.cursor).value();
        break;
      case TextAreaCommand::HOME:
        position = state.layout->lineStart(selection.cursor);
        break;
      case TextAreaCommand::END:
        position = state.layout->lineEnd(selection.cursor);
        break;
      case TextAreaCommand::DOCUMENT_HOME:
        position = 0;
        break;
      case TextAreaCommand::DOCUMENT_END:
        position = text.bytes().size();
        break;
      default:
        result.presentationError = TreeError::INVALID_ARGUMENT;

        return result;
      }
    }

    if (!position) {
      result.presentationError = layoutError(position.error());

      return result;
    }

    selection = {*position, extend ? selection.anchor : *position};
  }

  const auto moved = state.document->setViewSelection(state.view, selection);

  if (!moved) {
    result.documentError = moved.error();

    return result;
  }

  result.changed = selection != current.selection;

  const auto display = prepare(state, true);

  result.changed = result.changed || display.changed;
  result.documentError = display.documentError;
  result.presentationError = display.presentationError;

  return result;
}
} // namespace

TextArea::TextArea(std::shared_ptr<FiniteTextDocument> document, TextAreaOptions options, WidthPolicy width,
                   SizePolicy policy)
    : SizedWidget(policy), editor_(std::make_shared<detail::TextAreaState>()) {
  editor_->document = std::move(document);
  editor_->options = options;
  editor_->width = width;

  if (!editor_->document || !options.tabWidth || !options.maxLines || !options.maxFrameCells ||
      !options.maxFrameBytes || !options.maxClipboardBytes ||
      (options.newline != TextAreaNewline::LF && options.newline != TextAreaNewline::CRLF &&
       options.newline != TextAreaNewline::CR)) {
    editor_->configurationError = TreeError::INVALID_ARGUMENT;

    return;
  }

  auto view = editor_->document->attachView();

  if (!view) {
    editor_->attachmentError = view.error();

    return;
  }

  editor_->view = std::move(*view);
}

TextArea::~TextArea() = default;

std::expected<CellSize, TreeError> TextArea::measure(CellSize) {
  return CellSize{INTRINSIC_WIDTH, INTRINSIC_HEIGHT};
}

std::expected<void, TreeError> TextArea::arrange(CellRect local) {
  const auto bounds = CellRect::from({0, 0}, local.size());

  if (!bounds) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  editor_->bounds = *bounds;
  clampViewport(*editor_);

  return projectFrame(*editor_);
}

ComputedStyle TextArea::styleDefaults() const {
  ComputedStyle style;

  style.normal = editor_->options.style.normal;
  style.focused = editor_->options.style.focused;
  style.disabled = editor_->options.style.disabled;
  style.selected = editor_->options.selection;
  style.caret = editor_->options.cursor;

  return style;
}

bool TextArea::styleReadOnly() const noexcept {
  return editor_->options.readOnly;
}

std::expected<void, TreeError> TextArea::paint(PaintContext &context) {
  const auto state = editor_;
  const auto fallback = styleDefaults();
  const auto style =
    computedStyle() ? detail::ComputedStyleView(*computedStyle()) : detail::ComputedStyleView(fallback);
  const auto body = !state->enabled ? style.disabled : state->focused ? style.focused : style.normal;
  const std::array<RenderCommand, 1> background{FillCommand{state->bounds, state->bounds, body}};
  auto submitted = context.submit(background);
  const auto frame = state->frame;

  if (!submitted || !frame || state->bounds.empty()) {
    return submitted;
  }

  const auto begin = std::min(frame->selection.cursor, frame->selection.anchor);
  const auto end = std::max(frame->selection.cursor, frame->selection.anchor);

  for (std::size_t row = 0; row < frame->rows.size(); ++row) {
    const auto y = static_cast<std::int32_t>(row);
    const auto &projected = frame->rows[row];
    const RenderCommand text = TextCommand{{0, y}, projected.text, frame->bounds, body};

    submitted = context.submit(std::span(&text, 1));

    if (!submitted) {
      return submitted;
    }

    if (!state->enabled || begin == end) {
      continue;
    }

    for (const auto &span : projected.spans) {
      if (span.sourceEnd <= begin || span.sourceBegin >= end) {
        continue;
      }

      const auto area =
        CellRect::from({static_cast<std::int32_t>(span.column), y}, {static_cast<std::int32_t>(span.cells), 1}).value();
      const std::array<RenderCommand, 2> selected{FillCommand{area, frame->bounds, style.selected},
                                                  TextCommand{{static_cast<std::int32_t>(span.column), y},
                                                              projected.text,
                                                              area.intersection(frame->bounds),
                                                              style.selected,
                                                              0,
                                                              span.firstGrapheme,
                                                              span.graphemeCount}};

      submitted = context.submit(selected);

      if (!submitted) {
        return submitted;
      }
    }

    const auto &line = frame->layout->rows()[frame->firstLine + row];

    if (line.end >= begin && line.breakEnd > line.end && line.end < end && line.cells >= frame->firstColumn &&
        line.cells - frame->firstColumn < static_cast<std::size_t>(frame->bounds.size().width)) {
      const auto area = CellRect::from({static_cast<std::int32_t>(line.cells - frame->firstColumn), y}, {1, 1}).value();
      const RenderCommand newline = FillCommand{area, frame->bounds, style.selected};

      submitted = context.submit(std::span(&newline, 1));

      if (!submitted) {
        return submitted;
      }
    }
  }

  if (!state->focused || !state->enabled || !frame->caret) {
    return submitted;
  }

  const auto caret = *frame->caret;
  const RenderCommand fill = FillCommand{caret, frame->bounds, style.caret};

  submitted = context.submit(std::span(&fill, 1));

  if (!submitted) {
    return submitted;
  }

  const auto row = static_cast<std::size_t>(caret.origin().y);

  if (row < frame->rows.size()) {
    const auto &projected = frame->rows[row];
    const auto span =
      std::ranges::find(projected.spans, frame->selection.cursor, &detail::TextAreaProjectedSpan::sourceBegin);

    if (span != projected.spans.end() && span->column == static_cast<std::size_t>(caret.origin().x)) {
      const RenderCommand glyph =
        TextCommand{caret.origin(),      projected.text,     caret.intersection(frame->bounds), style.caret, 0,
                    span->firstGrapheme, span->graphemeCount};

      return context.submit(std::span(&glyph, 1));
    }
  }

  return submitted;
}

TextAreaResult TextArea::sync(bool focused, bool enabled) {
  const bool focusChanged = editor_->focused != focused;
  const bool eligibilityChanged = editor_->enabled != enabled;

  editor_->focused = focused;
  editor_->enabled = enabled;

  if (focusChanged && editor_->document) {
    editor_->document->stopGrouping();
  }

  auto result = prepare(*editor_, false);

  result.changed = result.changed || focusChanged || eligibilityChanged;
  editor_->last = result;

  return result;
}

TextAreaResult TextArea::command(TextAreaCommand command, std::string_view input, bool extend,
                                 std::optional<TextSelection> selection, std::int64_t amount) {
  auto &state = *editor_;
  auto initial = prepare(state, false);

  if (initial.documentError || state.configurationError || !state.document || !state.view) {
    state.last = initial;

    return initial;
  }

  TextAreaResult result;

  if (!state.enabled || (state.options.readOnly && changesSource(command))) {
    result.presentationError = TreeError::WOULD_BLOCK;
  } else if (changesSource(command)) {
    if (command == TextAreaCommand::UNDO || command == TextAreaCommand::REDO) {
      const auto before = state.document->revision();
      const auto traversed = command == TextAreaCommand::UNDO ? state.document->undo() : state.document->redo();

      if (!traversed) {
        result.documentError = traversed.error();
      } else {
        result = prepare(state, true);
        result.accepted = state.document->revision() != before;
        result.changed = result.changed || result.accepted;
        state.preferredColumn.reset();
      }
    } else {
      result = replace(state, command, input);
    }
  } else if (!initial.hasValue()) {
    result = initial;
  } else if (command == TextAreaCommand::REFRESH) {
    result = initial;
  } else if (command == TextAreaCommand::SCROLL || command == TextAreaCommand::HORIZONTAL_SCROLL) {
    const auto beforeLine = state.firstLine;
    const auto beforeColumn = state.firstColumn;

    if (command == TextAreaCommand::SCROLL) {
      state.firstLine = addClamped(state.firstLine, amount, maxFirstLine(state));
    } else {
      const auto width = static_cast<std::size_t>(std::max(state.bounds.size().width, 1));
      const auto maximum = state.maxColumn >= width ? state.maxColumn - width + 1 : 0;

      state.firstColumn = addClamped(state.firstColumn, amount, maximum);
    }

    state.document->stopGrouping();
    result = prepare(state, false);
    result.changed = result.changed || beforeLine != state.firstLine || beforeColumn != state.firstColumn;
  } else {
    result = navigate(state, command, extend, selection);
  }

  result.changed = result.changed || initial.changed;
  state.last = result;

  return result;
}

TextAreaResult TextArea::click(CellPoint local, bool extend) {
  auto initial = prepare(*editor_, false);

  if (!initial.hasValue()) {
    editor_->last = initial;

    return initial;
  }

  const auto row =
    std::min(editor_->firstLine + static_cast<std::size_t>(std::max(local.y, 0)), editor_->layout->rowCount() - 1);
  const auto column = editor_->firstColumn + static_cast<std::size_t>(std::max(local.x, 0));
  const auto position = editor_->layout->hitTest(row, column, PositionAffinity::BACKWARD);

  if (!position) {
    initial.presentationError = layoutError(position.error());
    editor_->last = initial;

    return initial;
  }

  const auto current = editor_->view->snapshot().selection;

  return command(TextAreaCommand::SELECT, {}, false, TextSelection{*position, extend ? current.anchor : *position});
}

TextAreaResult TextArea::setReadOnly(bool readOnly) {
  auto result = TextAreaResult{};

  result.changed = editor_->options.readOnly != readOnly;
  editor_->options.readOnly = readOnly;
  editor_->last = result;

  return result;
}

TextAreaStatus TextArea::status() const noexcept {
  const auto &state = *editor_;
  TextAreaStatus status;

  status.version = version(state);
  status.firstVisibleLine = state.firstLine;
  status.firstVisibleColumn = state.firstColumn;
  status.enabled = state.enabled;
  status.focused = state.focused;
  status.readOnly = state.options.readOnly;
  status.result = state.last;

  if (state.view) {
    const auto current = state.view->snapshot();

    status.selection = current.selection;
    status.live = current.live;
    status.mapping = current.mapping;
  }

  status.prepared = state.layout && state.layoutVersion.resource == status.version.resource &&
                    state.layoutVersion.revision == status.version.revision;
  status.lineCount = status.prepared ? state.layout->rowCount() : 0;
  status.canUndo = status.live && state.enabled && !state.options.readOnly && state.document->canUndo();
  status.canRedo = status.live && state.enabled && !state.options.readOnly && state.document->canRedo();

  return status;
}

const TextAreaOptions &TextArea::options() const noexcept {
  return editor_->options;
}

std::expected<TextAreaTextSnapshot, TextDocumentError> TextArea::textSnapshot() const {
  const auto &state = *editor_;

  if (!state.document || !state.view || !state.view->snapshot().live) {
    return std::unexpected(TextDocumentError::STALE);
  }

  const auto current = state.view->snapshot();

  if (current.resource != state.document->resource() || current.revision != state.document->revision()) {
    return std::unexpected(TextDocumentError::STALE);
  }

  try {
    TextAreaTextSnapshot snapshot;

    snapshot.version = version(state);
    snapshot.bytes.assign(state.document->text().bytes());

    return snapshot;
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  }
}

std::expected<TextAreaClipboardSnapshot, TextDocumentError> TextArea::clipboardSnapshot() const {
  const auto &state = *editor_;

  if (!state.document || !state.view || !state.view->snapshot().live) {
    return std::unexpected(TextDocumentError::STALE);
  }

  const auto current = state.view->snapshot();

  if (current.resource != state.document->resource() || current.revision != state.document->revision()) {
    return std::unexpected(TextDocumentError::STALE);
  }

  const auto begin = std::min(current.selection.cursor, current.selection.anchor);
  const auto end = std::max(current.selection.cursor, current.selection.anchor);

  if (end - begin > state.options.maxClipboardBytes) {
    return std::unexpected(TextDocumentError::WOULD_BLOCK);
  }

  try {
    TextAreaClipboardSnapshot snapshot;

    snapshot.version = version(state);
    snapshot.selection = current.selection;
    snapshot.bytes.assign(state.document->text().bytes().substr(begin, end - begin));

    return snapshot;
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  }
}

bool TextArea::matchesClipboardSnapshot(const TextAreaClipboardSnapshot &snapshot) const noexcept {
  const auto &state = *editor_;

  return state.view && state.view->snapshot().live && version(state) == snapshot.version &&
         state.view->snapshot().selection == snapshot.selection;
}
} // namespace portals
