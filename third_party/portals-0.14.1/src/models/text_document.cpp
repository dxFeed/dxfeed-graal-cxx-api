// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/text_document.hpp>

#include "editable_document_text.hpp"
#include "text_save_state.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <vector>

namespace portals {
namespace {
TextDocumentError documentError(TextHistoryError error) noexcept {
  switch (error) {
  case TextHistoryError::NO_MEMORY:
    return TextDocumentError::NO_MEMORY;
  case TextHistoryError::WOULD_BLOCK:
    return TextDocumentError::WOULD_BLOCK;
  case TextHistoryError::INVALID_TEXT:
    return TextDocumentError::INVALID_TEXT;
  case TextHistoryError::NOT_BOUNDARY:
    return TextDocumentError::NOT_BOUNDARY;
  case TextHistoryError::EMPTY:
    return TextDocumentError::EMPTY;
  case TextHistoryError::STALE:
    return TextDocumentError::STALE;
  case TextHistoryError::EXHAUSTED:
    return TextDocumentError::EXHAUSTED;
  }

  return TextDocumentError::INVALID_ARGUMENT;
}

TextDocumentError documentError(SourceError error) noexcept {
  if (error == SourceError::NO_MEMORY) {
    return TextDocumentError::NO_MEMORY;
  }

  if (error == SourceError::IDENTITY_EXHAUSTED) {
    return TextDocumentError::EXHAUSTED;
  }

  return TextDocumentError::INVALID_ARGUMENT;
}

TextHistoryOptions anchorHistory(TextHistoryOptions options) noexcept {
  options.trackContentStates = true;

  return options;
}

std::uint64_t ordinal(const GraphemeText &text, std::size_t byteOffset) noexcept {
  const auto clusters = text.graphemes();
  const auto found =
    std::lower_bound(clusters.begin(), clusters.end(), byteOffset, [](const Grapheme &cluster, std::size_t offset) {
      return cluster.byte_begin < offset;
    });

  return static_cast<std::uint64_t>(found - clusters.begin());
}

std::size_t snapBoundary(const GraphemeText &text, std::size_t offset, PositionAffinity affinity,
                         bool &nearest) noexcept {
  if (text.nextCursor(offset)) {
    return offset;
  }

  const auto clusters = text.graphemes();
  const auto found =
    std::lower_bound(clusters.begin(), clusters.end(), offset, [](const Grapheme &cluster, std::size_t value) {
      return cluster.byte_end < value;
    });

  nearest = true;

  return affinity == PositionAffinity::BACKWARD ? found->byte_begin : found->byte_end;
}

std::size_t mapByte(std::size_t offset, TextHistorySplice splice, PositionAffinity affinity, bool &nearest) noexcept {
  if (offset < splice.offset) {
    return offset;
  }

  const auto end = splice.offset + splice.erased;

  if (offset > end || (splice.erased && offset == end)) {
    return offset - splice.erased + splice.inserted;
  }

  nearest = nearest || (splice.erased && offset < end);

  return splice.offset + (affinity == PositionAffinity::FORWARD ? splice.inserted : 0);
}

PositionAffinity cursorAffinity(TextSelection selection) noexcept {
  return selection.cursor < selection.anchor ? PositionAffinity::BACKWARD : PositionAffinity::FORWARD;
}

PositionAffinity anchorAffinity(TextSelection selection) noexcept {
  return selection.anchor < selection.cursor ? PositionAffinity::BACKWARD : PositionAffinity::FORWARD;
}

} // namespace

struct TextChangeMap::State : detail::TextMappingCore {
  using TextMappingCore::TextMappingCore;
};

TextChangeMap::TextChangeMap(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {
}

TextChangeMap::~TextChangeMap() = default;

std::expected<std::unique_ptr<TextChangeMap>, SourceError>
TextChangeMap::create(ModelResource resource, std::uint64_t extent, TextAnchorOptions options,
                      std::uint64_t initialRevision, std::uint64_t initialContentState) {
  const detail::TextMappingDomain domain{0, extent, extent};

  if (!detail::TextMappingCore::valid(resource, domain, options, initialRevision, initialContentState)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  try {
    auto state = std::make_unique<State>(resource, domain, options, initialRevision, initialContentState);

    return std::unique_ptr<TextChangeMap>(new TextChangeMap(std::move(state)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::expected<void, SourceError> TextChangeMap::edit(TextSplice change, std::uint64_t contentState) noexcept {
  return state_->edit(change, contentState);
}

std::expected<void, SourceError> TextChangeMap::traverse(std::uint64_t contentState, std::uint64_t extent) noexcept {
  return state_->traverse(contentState, {0, extent, extent});
}

std::expected<ModelBookmark, SourceError> TextChangeMap::bookmark(std::uint64_t offset,
                                                                  PositionAffinity affinity) const {
  return state_->bookmark(offset, affinity);
}

std::expected<TextMappedPosition, SourceError> TextChangeMap::map(const ModelBookmark &bookmark,
                                                                  std::stop_token stop) const {
  return state_->map(bookmark, stop);
}

std::uint64_t TextChangeMap::revision() const noexcept {
  return state_->revision();
}

std::uint64_t TextChangeMap::extent() const noexcept {
  // The legacy adapter always constructs/publishes exact domains; unknown totals never reach this API.
  return *state_->domain().exactExtent;
}

std::string_view TextSaveTicket::target() const noexcept {
  return state_ ? std::string_view(state_->target) : std::string_view{};
}

std::uint64_t TextSaveTicket::revision() const noexcept {
  return state_ ? state_->revision : 0;
}

FiniteTextView::FiniteTextView(FiniteTextViewSnapshot snapshot) noexcept : snapshot_(snapshot) {
}

FiniteTextViewSnapshot FiniteTextView::snapshot() const noexcept {
  return snapshot_;
}

struct FiniteTextDocument::State {
  State(GraphemeText &&initial, FiniteTextDocumentOptions settings, ModelResource identity,
        std::unique_ptr<TextChangeMap> mapping)
      : options(settings), resource(identity), text(std::move(initial)),
        history(anchorHistory(settings.history), settings.widthPolicy, settings.limits), changes(std::move(mapping)) {
  }

  FiniteTextDocumentOptions options;
  ModelResource resource;
  GraphemeText text;
  TextHistory history;
  std::unique_ptr<TextChangeMap> changes;
  TextSelection selection;
  std::shared_ptr<const TextSaveTicket::State> savepoint;
  std::uint64_t nextSave{};
  bool conflict{};
  std::vector<std::weak_ptr<FiniteTextView>> views = std::vector<std::weak_ptr<FiniteTextView>>(0);
  std::uint64_t nextView{};

  struct ViewUpdate {
    std::shared_ptr<FiniteTextView> view;
    FiniteTextViewSnapshot snapshot;
  };

  bool ownsView(const std::shared_ptr<FiniteTextView> &view) const noexcept {
    return view && view->snapshot_.live && view->snapshot_.resource == resource &&
           view->snapshot_.revision == changes->revision();
  }

  std::expected<FiniteTextViewSnapshot, TextDocumentError> mapView(FiniteTextViewSnapshot next,
                                                                   const GraphemeText &target,
                                                                   std::span<const TextHistorySplice> proof,
                                                                   bool inverse) const noexcept {
    auto extent = text.bytes().size();
    bool nearest{};
    const auto apply = [&](TextHistorySplice splice) {
      if (splice.offset > extent || splice.erased > extent - splice.offset ||
          splice.inserted > std::numeric_limits<std::size_t>::max() - (extent - splice.erased)) {
        return false;
      }

      const auto selection = next.selection;

      next.selection.cursor = mapByte(selection.cursor, splice, cursorAffinity(selection), nearest);
      next.selection.anchor = mapByte(selection.anchor, splice, anchorAffinity(selection), nearest);
      next.firstVisibleByte = mapByte(next.firstVisibleByte, splice, PositionAffinity::BACKWARD, nearest);
      extent = extent - splice.erased + splice.inserted;

      return true;
    };

    if (inverse) {
      for (auto step = proof.rbegin(); step != proof.rend(); ++step) {
        if (!apply({step->offset, step->inserted, step->erased})) {
          return std::unexpected(TextDocumentError::STALE);
        }
      }
    } else {
      for (const auto step : proof) {
        if (!apply(step)) {
          return std::unexpected(TextDocumentError::STALE);
        }
      }
    }

    if (extent != target.bytes().size()) {
      return std::unexpected(TextDocumentError::STALE);
    }

    const auto selection = next.selection;

    next.selection.cursor = snapBoundary(target, selection.cursor, cursorAffinity(selection), nearest);
    next.selection.anchor = snapBoundary(target, selection.anchor, anchorAffinity(selection), nearest);
    next.firstVisibleByte = snapBoundary(target, next.firstVisibleByte, PositionAffinity::BACKWARD, nearest);

    if (next.mapping != PositionResolution::INCOMPATIBLE) {
      next.mapping = nearest ? PositionResolution::NEAREST : PositionResolution::EXACT;
    }

    return next;
  }

  std::expected<std::unique_ptr<std::vector<ViewUpdate>>, TextDocumentError>
  stageViews(const GraphemeText &target, std::span<const TextHistorySplice> proof, bool inverse,
             std::uint64_t initiator, TextSelection restored, ModelResource nextResource, std::uint64_t nextRevision,
             bool reset = false) const {
    if (views.empty()) {
      return std::unique_ptr<std::vector<ViewUpdate>>{};
    }

    try {
      // Keep the vector behind a pointer: its MSVC Debug move can allocate an
      // iterator proxy inside a noexcept constructor during fault injection.
      auto staged = std::make_unique<std::vector<ViewUpdate>>(0);

      staged->reserve(views.size());

      for (const auto &registration : views) {
        auto view = registration.lock();

        if (!view) {
          continue;
        }

        auto mapped = reset ? std::expected<FiniteTextViewSnapshot, TextDocumentError>(view->snapshot_)
                            : mapView(view->snapshot_, target, proof, inverse);

        if (!mapped) {
          return std::unexpected(mapped.error());
        }

        auto next = *mapped;

        if (reset) {
          next.selection = {};
          next.firstVisibleByte = 0;
          next.mapping = PositionResolution::INCOMPATIBLE;
        } else if (next.viewIdentity == initiator) {
          next.selection = restored;

          if (next.mapping == PositionResolution::INCOMPATIBLE) {
            next.mapping = PositionResolution::EXACT;
          }
        }

        const bool changed = next.resource != nextResource || next.revision != nextRevision ||
                             next.selection != view->snapshot_.selection ||
                             next.firstVisibleByte != view->snapshot_.firstVisibleByte ||
                             next.mapping != view->snapshot_.mapping;

        if (changed && next.selectionGeneration == std::numeric_limits<std::uint64_t>::max()) {
          return std::unexpected(TextDocumentError::EXHAUSTED);
        }

        next.resource = nextResource;
        next.revision = nextRevision;
        next.selectionGeneration += changed ? 1 : 0;
        staged->push_back({std::move(view), next});
      }

      return staged;
    } catch (const std::bad_alloc &) {
      return std::unexpected(TextDocumentError::NO_MEMORY);
    } catch (const std::length_error &) {
      return std::unexpected(TextDocumentError::NO_MEMORY);
    }
  }

  static void publishViews(const std::unique_ptr<std::vector<ViewUpdate>> &staged) noexcept {
    if (staged) {
      for (const auto &entry : *staged) {
        entry.view->snapshot_ = entry.snapshot;
      }
    }
  }
};

FiniteTextDocument::FiniteTextDocument(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {
}

FiniteTextDocument::~FiniteTextDocument() {
  for (const auto &registration : state_->views) {
    if (const auto view = registration.lock()) {
      view->snapshot_.live = false;
    }
  }
}

std::expected<std::unique_ptr<FiniteTextDocument>, TextDocumentError>
FiniteTextDocument::create(std::string_view text, FiniteTextDocumentOptions options) {
  if (!options.maxViews) {
    return std::unexpected(TextDocumentError::INVALID_ARGUMENT);
  }

  try {
    auto segmented = GraphemeText::from(text, options.widthPolicy, options.limits);

    if (!segmented) {
      return std::unexpected(TextDocumentError::INVALID_TEXT);
    }

    auto resource = ModelResource::create();

    if (!resource) {
      return std::unexpected(documentError(resource.error()));
    }

    auto changes = TextChangeMap::create(*resource, segmented->bytes().size(), options.anchors);

    if (!changes) {
      return std::unexpected(documentError(changes.error()));
    }

    auto state = std::make_unique<State>(std::move(*segmented), options, *resource, std::move(*changes));

    return std::unique_ptr<FiniteTextDocument>(new FiniteTextDocument(std::move(state)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  }
}

const GraphemeText &FiniteTextDocument::text() const noexcept {
  return state_->text;
}

ModelResource FiniteTextDocument::resource() const noexcept {
  return state_->resource;
}

SourceStamp FiniteTextDocument::session() const noexcept {
  return state_->resource.identity;
}

std::uint64_t FiniteTextDocument::revision() const noexcept {
  return state_->changes->revision();
}

TextSelection FiniteTextDocument::selection() const noexcept {
  return state_->selection;
}

std::expected<void, TextDocumentError> FiniteTextDocument::setSelection(TextSelection selection) noexcept {
  if (!state_->text.nextCursor(selection.cursor) || !state_->text.nextCursor(selection.anchor)) {
    return std::unexpected(TextDocumentError::NOT_BOUNDARY);
  }

  if (state_->selection != selection) {
    state_->history.stopGrouping();
    state_->selection = selection;
  }

  return {};
}

std::expected<std::shared_ptr<FiniteTextView>, TextDocumentError>
FiniteTextDocument::attachView(TextSelection selection, std::size_t firstVisibleByte) {
  if (!state_->text.nextCursor(selection.cursor) || !state_->text.nextCursor(selection.anchor) ||
      !state_->text.nextCursor(firstVisibleByte)) {
    return std::unexpected(TextDocumentError::NOT_BOUNDARY);
  }

  if (state_->nextView == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(TextDocumentError::EXHAUSTED);
  }

  try {
    std::vector<std::weak_ptr<FiniteTextView>> next(0);

    next.reserve(state_->views.size() + 1);

    for (const auto &registration : state_->views) {
      if (!registration.expired()) {
        next.push_back(registration);
      }
    }

    if (next.size() >= state_->options.maxViews) {
      return std::unexpected(TextDocumentError::WOULD_BLOCK);
    }

    const FiniteTextViewSnapshot snapshot{resource(), revision(),       state_->nextView + 1,      1,
                                          selection,  firstVisibleByte, PositionResolution::EXACT, true};
    auto view = std::shared_ptr<FiniteTextView>(new FiniteTextView(snapshot));

    next.push_back(view);
    state_->views.swap(next);
    ++state_->nextView;

    return view;
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  }
}

std::expected<void, TextDocumentError> FiniteTextDocument::setViewSelection(const std::shared_ptr<FiniteTextView> &view,
                                                                            TextSelection selection) noexcept {
  if (!state_->ownsView(view)) {
    return std::unexpected(TextDocumentError::STALE);
  }

  if (!state_->text.nextCursor(selection.cursor) || !state_->text.nextCursor(selection.anchor)) {
    return std::unexpected(TextDocumentError::NOT_BOUNDARY);
  }

  auto &snapshot = view->snapshot_;
  const bool changed = snapshot.selection != selection || snapshot.mapping != PositionResolution::EXACT;

  if (changed && snapshot.selectionGeneration == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(TextDocumentError::EXHAUSTED);
  }

  state_->history.stopGrouping();
  snapshot.selection = selection;
  snapshot.mapping = PositionResolution::EXACT;
  snapshot.selectionGeneration += changed ? 1 : 0;

  return {};
}

std::expected<void, TextDocumentError> FiniteTextDocument::setViewAnchor(const std::shared_ptr<FiniteTextView> &view,
                                                                         std::size_t firstVisibleByte) noexcept {
  if (!state_->ownsView(view)) {
    return std::unexpected(TextDocumentError::STALE);
  }

  if (!state_->text.nextCursor(firstVisibleByte)) {
    return std::unexpected(TextDocumentError::NOT_BOUNDARY);
  }

  auto &snapshot = view->snapshot_;

  if (snapshot.firstVisibleByte == firstVisibleByte) {
    return {};
  }

  if (snapshot.selectionGeneration == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(TextDocumentError::EXHAUSTED);
  }

  snapshot.firstVisibleByte = firstVisibleByte;
  ++snapshot.selectionGeneration;

  return {};
}

void FiniteTextDocument::stopGrouping() noexcept {
  state_->history.stopGrouping();
}

std::expected<void, TextDocumentError> FiniteTextDocument::replace(std::size_t begin, std::size_t end,
                                                                   std::string_view replacement, TextHistoryKind kind) {
  return replaceImpl({}, begin, end, replacement, kind);
}

std::expected<void, TextDocumentError> FiniteTextDocument::replaceFromView(const std::shared_ptr<FiniteTextView> &view,
                                                                           std::size_t begin, std::size_t end,
                                                                           std::string_view replacement,
                                                                           TextHistoryKind kind) {
  if (!state_->ownsView(view)) {
    return std::unexpected(TextDocumentError::STALE);
  }

  return replaceImpl(view, begin, end, replacement, kind);
}

std::expected<void, TextDocumentError> FiniteTextDocument::replaceImpl(const std::shared_ptr<FiniteTextView> &view,
                                                                       std::size_t begin, std::size_t end,
                                                                       std::string_view replacement,
                                                                       TextHistoryKind kind) {
  if (state_->conflict) {
    return std::unexpected(TextDocumentError::CONFLICT);
  }

  if (begin > end) {
    return std::unexpected(TextDocumentError::INVALID_ARGUMENT);
  }

  if (!state_->text.nextCursor(begin) || !state_->text.nextCursor(end)) {
    return std::unexpected(TextDocumentError::NOT_BOUNDARY);
  }

  try {
    TextHistorySnapshot before;
    TextHistorySnapshot after;
    const auto selection = view ? view->snapshot_.selection : state_->selection;
    const auto initiator = view ? view->snapshot_.viewIdentity : 0;

    before.bytes.assign(state_->text.bytes());
    before.cursor = selection.cursor;
    before.anchor = selection.anchor;
    before.viewIdentity = initiator;
    after.bytes.assign(before.bytes, 0, begin);
    after.bytes.append(replacement);
    after.bytes.append(before.bytes, end, before.bytes.size() - end);
    after.viewIdentity = initiator;

    auto segmented = GraphemeText::from(after.bytes, state_->options.widthPolicy, state_->options.limits);

    if (!segmented) {
      return std::unexpected(TextDocumentError::INVALID_TEXT);
    }

    bool snapped{};
    const auto cursor = snapBoundary(*segmented, begin + replacement.size(), PositionAffinity::FORWARD, snapped);

    after.cursor = cursor;
    after.anchor = cursor;

    const TextHistorySplice splice{begin, end - begin, replacement.size()};
    auto prepared = state_->history.prepareEdit(before, after, kind, splice);

    if (!prepared) {
      return std::unexpected(documentError(prepared.error()));
    }

    const auto checked = state_->history.checkPrepared(*prepared);

    if (!checked) {
      return std::unexpected(documentError(checked.error()));
    }

    const bool changed = before.bytes != after.bytes;
    const auto proof = changed ? std::span(&splice, 1) : std::span<const TextHistorySplice>{};
    auto views = state_->stageViews(*prepared->text(), proof, false, initiator, {cursor, cursor}, resource(),
                                    revision() + (changed ? 1 : 0));

    if (!views) {
      return std::unexpected(views.error());
    }

    if (changed) {
      const auto mapped = state_->changes->edit({begin, end - begin, replacement.size()}, prepared->contentState());

      if (!mapped) {
        return std::unexpected(documentError(mapped.error()));
      }
    }

    // Every throwing preparation precedes this allocation-free publication tail.
    prepared->takeText(state_->text);
    state_->selection = {cursor, cursor};
    (void)state_->history.commit(std::move(*prepared));
    State::publishViews(*views);

    return {};
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  }
}

std::expected<void, TextDocumentError> FiniteTextDocument::traverse(bool undoDirection) {
  if (state_->conflict) {
    return std::unexpected(TextDocumentError::CONFLICT);
  }

  auto prepared = undoDirection ? state_->history.prepareUndo() : state_->history.prepareRedo();

  if (!prepared) {
    return std::unexpected(documentError(prepared.error()));
  }

  const auto checked = state_->history.checkPrepared(*prepared);

  if (!checked) {
    return std::unexpected(documentError(checked.error()));
  }

  auto views =
    state_->stageViews(*prepared->text(), prepared->splices(), prepared->inverseSplices(), prepared->viewIdentity(),
                       {prepared->cursor(), prepared->anchor()}, resource(), revision() + 1);

  if (!views) {
    return std::unexpected(views.error());
  }

  const auto mapped = state_->changes->traverse(prepared->contentState(), prepared->text()->bytes().size());

  if (!mapped) {
    return std::unexpected(documentError(mapped.error()));
  }

  state_->selection = {prepared->cursor(), prepared->anchor()};
  prepared->takeText(state_->text);
  (void)state_->history.commit(std::move(*prepared));
  State::publishViews(*views);

  return {};
}

std::expected<void, TextDocumentError> FiniteTextDocument::undo() {
  return traverse(true);
}

std::expected<void, TextDocumentError> FiniteTextDocument::redo() {
  return traverse(false);
}

bool FiniteTextDocument::canUndo() const noexcept {
  return state_->history.canUndo();
}

bool FiniteTextDocument::canRedo() const noexcept {
  return state_->history.canRedo();
}

std::expected<ModelBookmark, SourceError> FiniteTextDocument::bookmark(std::size_t byteOffset,
                                                                       PositionAffinity affinity) const {
  if (!state_->text.nextCursor(byteOffset)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  return state_->changes->bookmark(byteOffset, affinity);
}

std::expected<PositionReply, SourceError> FiniteTextDocument::resolve(const PositionRequest &request,
                                                                      std::stop_token stop) const {
  if (request.session != session() || request.revision != revision() || request.sequence == 0) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  const auto mapped = state_->changes->map(request.bookmark, stop);

  if (!mapped) {
    return std::unexpected(mapped.error());
  }

  PositionReply reply{
    request.bookmark.resource(), request.session, request.revision, request.sequence, mapped->state, mapped->position};

  if ((reply.state == PositionResolution::EXACT || reply.state == PositionResolution::NEAREST) &&
      !state_->text.nextCursor(static_cast<std::size_t>(reply.position.offset))) {
    const auto clusters = state_->text.graphemes();
    const auto following =
      static_cast<std::size_t>(ordinal(state_->text, static_cast<std::size_t>(reply.position.offset)));
    const auto &cluster = clusters[following - 1];

    reply.position.offset =
      reply.position.affinity == PositionAffinity::FORWARD ? cluster.byte_end : cluster.byte_begin;
    reply.state = PositionResolution::NEAREST;
  }

  return reply;
}

std::expected<TextSaveTicket, TextDocumentError> FiniteTextDocument::beginSave(std::string_view target) {
  if (state_->conflict) {
    return std::unexpected(TextDocumentError::CONFLICT);
  }

  if (target.empty()) {
    return std::unexpected(TextDocumentError::INVALID_ARGUMENT);
  }

  if (state_->nextSave == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(TextDocumentError::EXHAUSTED);
  }

  try {
    auto data = std::make_shared<TextSaveTicket::State>();

    data->resource = resource();
    data->sequence = state_->nextSave + 1;
    data->revision = revision();
    data->contentState = state_->history.contentState();
    data->target.assign(target);

    TextSaveTicket ticket;

    ticket.state_ = std::move(data);
    ++state_->nextSave;

    return ticket;
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  }
}

std::expected<void, TextDocumentError> FiniteTextDocument::acknowledgeSave(const TextSaveTicket &ticket) noexcept {
  if (state_->conflict) {
    return std::unexpected(TextDocumentError::CONFLICT);
  }

  if (!ticket.state_ || ticket.state_->resource != resource() ||
      (state_->savepoint && ticket.state_->sequence <= state_->savepoint->sequence)) {
    return std::unexpected(TextDocumentError::STALE);
  }

  state_->savepoint = ticket.state_;

  return {};
}

bool FiniteTextDocument::dirty() const noexcept {
  const auto saved = state_->savepoint ? state_->savepoint->contentState : 1;

  return state_->conflict || state_->history.contentState() != saved;
}

std::string_view FiniteTextDocument::saveTarget() const noexcept {
  return state_->savepoint ? std::string_view(state_->savepoint->target) : std::string_view{};
}

void FiniteTextDocument::observeExternalReplacement() noexcept {
  state_->conflict = true;
}

bool FiniteTextDocument::conflicted() const noexcept {
  return state_->conflict;
}

std::expected<void, TextDocumentError> FiniteTextDocument::acceptExternalReplacement(std::string_view text) {
  if (resource().lineage == std::numeric_limits<std::uint64_t>::max() ||
      revision() == std::numeric_limits<std::uint64_t>::max()) {
    return std::unexpected(TextDocumentError::EXHAUSTED);
  }

  try {
    TextHistorySnapshot baseline;

    baseline.bytes.assign(text);

    auto prepared = state_->history.prepareResetBaseline(baseline);

    if (!prepared) {
      return std::unexpected(documentError(prepared.error()));
    }

    auto nextResource = resource();

    ++nextResource.lineage;

    auto changes = TextChangeMap::create(nextResource, prepared->text()->bytes().size(), state_->options.anchors,
                                         revision() + 1, prepared->contentState());

    if (!changes) {
      return std::unexpected(documentError(changes.error()));
    }

    auto saved = std::make_shared<TextSaveTicket::State>();

    saved->resource = nextResource;
    saved->sequence = state_->nextSave;
    saved->contentState = prepared->contentState();
    saved->revision = (*changes)->revision();

    if (state_->savepoint) {
      saved->target = state_->savepoint->target;
    }

    const auto checked = state_->history.checkPrepared(*prepared);

    if (!checked) {
      return std::unexpected(documentError(checked.error()));
    }

    auto views = state_->stageViews(*prepared->text(), {}, false, 0, {}, nextResource, (*changes)->revision(), true);

    if (!views) {
      return std::unexpected(views.error());
    }

    prepared->takeText(state_->text);
    (void)state_->history.commit(std::move(*prepared));
    state_->resource = nextResource;
    state_->changes = std::move(*changes);
    state_->selection = {};
    state_->savepoint = std::move(saved);
    state_->conflict = false;
    State::publishViews(*views);

    return {};
  } catch (const std::bad_alloc &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  } catch (const std::length_error &) {
    return std::unexpected(TextDocumentError::NO_MEMORY);
  }
}
} // namespace portals
