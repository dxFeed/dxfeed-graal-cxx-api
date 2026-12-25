// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "windowed_line_edit_state.hpp"

#include <algorithm>
#include <array>

namespace portals {
namespace {
constexpr std::int32_t INTRINSIC_EDITOR_WIDTH = 24;

std::int32_t cellAt(const detail::WindowedEditorFrame &frame, std::uint64_t offset) noexcept {
  std::int32_t cells{};

  if (!frame.text || offset <= frame.first) {
    return cells;
  }

  for (const auto &cluster : frame.text->graphemes()) {
    if (cluster.byte_begin >= offset - frame.first) {
      break;
    }

    cells += cluster.cells;
  }

  return cells;
}
} // namespace

WindowedLineEdit::WindowedLineEdit(WindowedLineEditOptions options, WidthPolicy width, SizePolicy policy)
    : SizedWidget(policy), editor_(std::make_shared<detail::WindowedLineEditState>()) {
  editor_->options = options;
  editor_->width = width;
}

WindowedLineEdit::~WindowedLineEdit() = default;

std::expected<CellSize, TreeError> WindowedLineEdit::measure(CellSize) {
  return CellSize{INTRINSIC_EDITOR_WIDTH, 1};
}

std::expected<void, TreeError> WindowedLineEdit::arrange(CellRect local) {
  auto bounds = CellRect::from({0, 0}, local.size());

  if (!bounds) {
    return std::unexpected(TreeError::INVALID_GEOMETRY);
  }

  editor_->bounds = *bounds;

  return {};
}

ComputedStyle WindowedLineEdit::styleDefaults() const {
  ComputedStyle style;

  style.normal = editor_->options.style.normal;
  style.focused = editor_->options.style.focused;
  style.disabled = editor_->options.style.disabled;
  style.selected = editor_->options.selection;
  style.caret = editor_->options.cursor;

  return style;
}

bool WindowedLineEdit::styleReadOnly() const noexcept {
  return editor_->options.readOnly;
}

std::expected<void, TreeError> WindowedLineEdit::paint(PaintContext &context) {
  const auto state = editor_;
  const auto fallback = styleDefaults();
  const auto style =
    computedStyle() ? detail::ComputedStyleView(*computedStyle()) : detail::ComputedStyleView(fallback);
  const auto normal = !state->enabled ? style.disabled : state->focused ? style.focused : style.normal;
  const std::array<RenderCommand, 1> background{FillCommand{state->bounds, state->bounds, normal}};
  auto submitted = context.submit(background);
  const auto frame = state->frame;

  if (!submitted || !frame || !frame->text || state->bounds.empty()) {
    return submitted;
  }

  const auto caret = cellAt(*frame, frame->selection.cursor);
  const auto viewport = state->bounds.size().width;
  const auto localCursor = frame->selection.cursor - frame->first;
  const auto cluster = std::ranges::find(frame->text->graphemes(), localCursor, &Grapheme::byte_begin);
  const auto caretWidth = cluster != frame->text->graphemes().end() && cluster->cells <= viewport ? cluster->cells : 1;

  if (caret < state->scroll) {
    state->scroll = caret;
  }

  std::int32_t origin{};

  for (const auto &cluster : frame->text->graphemes()) {
    if (static_cast<std::int64_t>(caret) + caretWidth - state->scroll <= viewport) {
      break;
    }

    origin += cluster.cells;

    if (origin > state->scroll) {
      state->scroll = origin;
    }
  }

  const auto first = cellAt(*frame, std::min(frame->selection.cursor, frame->selection.anchor)) - state->scroll;
  const auto last = cellAt(*frame, std::max(frame->selection.cursor, frame->selection.anchor)) - state->scroll;
  const auto selected = CellRect::from({first, 0}, {last - first, 1}).value();
  const std::array<RenderCommand, 2> text{TextCommand{{-state->scroll, 0}, *frame->text, state->bounds, normal},
                                          TextCommand{{-state->scroll, 0},
                                                      *frame->text,
                                                      selected.intersection(state->bounds),
                                                      state->enabled ? style.selected : normal}};

  submitted = context.submit(text);

  if (!submitted || !state->focused || !state->enabled) {
    return submitted;
  }

  const auto area = CellRect::from({caret - state->scroll, 0}, {caretWidth, 1}).value();
  const std::array<RenderCommand, 2> cursor{
    FillCommand{area, state->bounds, style.caret},
    TextCommand{{-state->scroll, 0}, *frame->text, area.intersection(state->bounds), style.caret}};

  return context.submit(cursor);
}

std::expected<WindowedLineEditStatus, TreeError> windowedLineEditStatus(WidgetTree &tree, Node<WindowedLineEdit> node) {
  WindowedLineEditStatus result;
  auto read = tree.read(node, [&](const WindowedLineEdit &widget) {
    // The accessor borrows only during this synchronous tree observation.
    result = detail::WindowedLineEditAccess::shared(widget)->status;
  });

  return read ? std::expected<WindowedLineEditStatus, TreeError>{result} : std::unexpected(read.error());
}
} // namespace portals
