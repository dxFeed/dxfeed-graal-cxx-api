// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "editable_document_text.hpp"

#include <utf8proc.h>

#include <algorithm>
#include <limits>

namespace portals::detail {
namespace {
constexpr auto MAX_OFFSET = std::numeric_limits<std::uint64_t>::max();
constexpr std::size_t MAPPING_ALLOCATION_ALLOWANCE = 1024;

std::size_t utf8ScalarLength(unsigned char lead) noexcept {
  if (lead <= 0x7f) {
    return 1;
  }

  if (lead >= 0xc2 && lead <= 0xdf) {
    return 2;
  }

  if (lead >= 0xe0 && lead <= 0xef) {
    return 3;
  }

  return lead >= 0xf0 && lead <= 0xf4 ? 4 : 0;
}

bool validAffinity(PositionAffinity affinity) noexcept {
  return affinity == PositionAffinity::FORWARD || affinity == PositionAffinity::BACKWARD;
}

bool validDomain(TextMappingDomain domain) noexcept {
  return domain.first <= domain.last && (!domain.exactExtent || domain.last <= *domain.exactExtent);
}

template <class Container, class T> void appendBounded(Container &values, T value, std::size_t capacity) noexcept {
  if (values.size() == capacity) {
    values.erase(values.begin());
  }

  values.push_back(value);
}
} // namespace

bool TextMappingCore::valid(ModelResource resource, TextMappingDomain domain, TextAnchorOptions options,
                            std::uint64_t revision, std::uint64_t contentState) noexcept {
  return resource.identity.instance && resource.identity.epoch && resource.lineage && validDomain(domain) &&
         options.maxChanges && options.maxChanges != std::numeric_limits<std::size_t>::max() && revision &&
         contentState;
}

std::expected<std::size_t, SourceError> TextMappingCore::storageBytes(TextAnchorOptions options) noexcept {
  constexpr auto PER_CHANGE = sizeof(ChangeNode) + sizeof(RevisionState) + sizeof(std::uint64_t);
  constexpr auto OVERHEAD = sizeof(TextMappingCore) + sizeof(RevisionState) + MAPPING_ALLOCATION_ALLOWANCE;

  if (!options.maxChanges || options.maxChanges > (std::numeric_limits<std::size_t>::max() - OVERHEAD) / PER_CHANGE) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  return OVERHEAD + PER_CHANGE * options.maxChanges;
}

TextMappingCore::TextMappingCore(ModelResource resource, TextMappingDomain domain, TextAnchorOptions options,
                                 std::uint64_t revision, std::uint64_t contentState, std::pmr::memory_resource *storage)
    : resource_(resource), options_(options), nodes_(0, storage), revisions_(0, storage), forward_(0, storage),
      largestState_(contentState) {
  // Count construction stays inside the caller's fallible allocation boundary on MSVC Debug.
  nodes_.reserve(options.maxChanges);
  revisions_.reserve(options.maxChanges + 1);
  forward_.reserve(options.maxChanges);
  revisions_.push_back({revision, contentState, domain});
}

const TextMappingCore::ChangeNode *TextMappingCore::node(std::uint64_t state) const noexcept {
  const auto found = std::ranges::find(nodes_, state, &ChangeNode::state);

  return found == nodes_.end() ? nullptr : &*found;
}

void TextMappingCore::publish(std::uint64_t state, TextMappingDomain domain) noexcept {
  appendBounded(revisions_, RevisionState{revision() + 1, state, domain}, options_.maxChanges + 1);
}

TextMappingCore::TextMappingCore(const TextMappingCore &other, std::pmr::memory_resource *storage)
    : TextMappingCore(other.resource_, other.domain(), other.options_, other.revision(), other.largestState_, storage) {
  nodes_ = other.nodes_;
  revisions_ = other.revisions_;
}

std::expected<void, SourceError> TextMappingCore::edit(TextSplice change, std::uint64_t contentState) noexcept {
  return edit(std::span<const TextSplice>(&change, 1), contentState);
}

std::expected<void, SourceError> TextMappingCore::edit(std::span<const TextSplice> changes,
                                                       std::uint64_t contentState) noexcept {
  const auto current = domain();
  std::uint64_t erased{};
  std::uint64_t inserted{};
  std::uint64_t end = current.first;

  if (changes.empty() || contentState <= largestState_) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (changes.size() > options_.maxChanges) {
    return std::unexpected(SourceError::WOULD_BLOCK);
  }

  for (const auto change : changes) {
    if (change.offset < end || change.offset > current.last || change.erased > current.last - change.offset ||
        change.erased > MAX_OFFSET - erased || change.inserted > MAX_OFFSET - inserted) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }

    end = change.offset + change.erased;
    erased += change.erased;
    inserted += change.inserted;
  }

  if (inserted > MAX_OFFSET - (current.last - erased) ||
      (current.exactExtent && inserted > MAX_OFFSET - (*current.exactExtent - erased))) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (revision() == MAX_OFFSET) {
    return std::unexpected(SourceError::IDENTITY_EXHAUSTED);
  }

  auto next = current;

  next.last = current.last - erased + inserted;

  if (next.exactExtent) {
    next.exactExtent = *next.exactExtent - erased + inserted;
  }

  // A grouped edge is evicted whole; a retained half-batch cannot prove a map.
  while (nodes_.size() + changes.size() > options_.maxChanges) {
    const auto oldest = nodes_.front().state;
    const auto last = std::find_if(nodes_.begin(), nodes_.end(), [oldest](const ChangeNode &node) {
      return node.state != oldest;
    });

    nodes_.erase(nodes_.begin(), last);
  }

  const auto parent = revisions_.back().state;

  for (const auto change : changes) {
    nodes_.push_back({contentState, parent, change});
  }

  largestState_ = contentState;
  publish(contentState, next);

  return {};
}

bool TextMappingCore::mapBatch(ModelPosition &position, std::uint64_t state, bool inverse,
                               bool &nearest) const noexcept {
  std::uint64_t base{};
  std::uint64_t target{};
  const auto original = position.offset;

  for (const auto &edge : nodes_) {
    if (edge.state != state) {
      continue;
    }

    const auto &change = edge.change;
    const auto unchanged = change.offset - base;

    if (unchanged > MAX_OFFSET - target || change.inserted > MAX_OFFSET - target - unchanged) {
      return false;
    }

    const auto mappedStart = target + unchanged;
    const auto first = inverse ? mappedStart : change.offset;
    const auto removed = inverse ? change.inserted : change.erased;
    const auto added = inverse ? change.erased : change.inserted;
    const auto destination = inverse ? change.offset : mappedStart;

    if (original < first) {
      position.offset = inverse ? base + (original - target) : target + (original - base);

      return true;
    }

    if (original < first + removed || (original == first && !removed)) {
      if (!removed && position.affinity == PositionAffinity::FORWARD) {
        // Forward affinity follows every insertion at a shared source edge.
        // This also covers adjacent deletions restored as collocated inverse insertions.
        base = change.offset + change.erased;
        target = mappedStart + change.inserted;

        continue;
      }

      nearest = nearest || (original > first && original < first + removed);
      position.offset = destination + (position.affinity == PositionAffinity::FORWARD ? added : 0);

      return true;
    }

    // At a shared adjacent edge, the next splice applies its declared affinity.
    if (original == first && removed) {
      position.offset = destination + (position.affinity == PositionAffinity::FORWARD ? added : 0);

      return true;
    }

    base = change.offset + change.erased;
    target = mappedStart + change.inserted;
  }

  if (inverse) {
    if (original < target || original - target > MAX_OFFSET - base) {
      return false;
    }

    position.offset = base + (original - target);
  } else {
    if (original < base || original - base > MAX_OFFSET - target) {
      return false;
    }

    position.offset = target + (original - base);
  }

  return true;
}

std::expected<void, SourceError> TextMappingCore::extendDomain(std::uint64_t last,
                                                               std::optional<std::uint64_t> extent) noexcept {
  auto next = domain();

  next.last = std::max(next.last, last);

  if (extent) {
    if (next.exactExtent && next.exactExtent != extent) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }

    next.exactExtent = extent;
  }

  if (!validDomain(next)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  revisions_.back().domain = next;

  return {};
}

std::expected<void, SourceError>
TextMappingCore::canQualifyContentDomain(std::uint64_t content, std::uint64_t last,
                                         std::optional<std::uint64_t> extent) const noexcept {
  if (!content || content > largestState_) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  for (const auto &known : revisions_) {
    if (known.state != content) {
      continue;
    }

    auto domain = known.domain;

    domain.last = std::max(domain.last, last);

    if (extent) {
      if (domain.exactExtent && domain.exactExtent != extent) {
        return std::unexpected(SourceError::INVALID_ARGUMENT);
      }

      domain.exactExtent = extent;
    }

    if (!validDomain(domain)) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }
  }

  return {};
}

std::expected<void, SourceError> TextMappingCore::qualifyContentDomain(std::uint64_t content, std::uint64_t last,
                                                                       std::optional<std::uint64_t> extent) noexcept {
  auto checked = canQualifyContentDomain(content, last, extent);

  if (!checked) {
    return checked;
  }

  // Merge knowledge into retained receipts only. Expired revisions stay expired;
  // observing bytes never allocates a new revision or recreates an evicted edge.
  for (auto &known : revisions_) {
    if (known.state == content) {
      known.domain.last = std::max(known.domain.last, last);

      if (extent) {
        known.domain.exactExtent = extent;
      }
    }
  }

  return {};
}

std::optional<TextMappingDomain> TextMappingCore::contentDomain(std::uint64_t content) const noexcept {
  for (auto entry = revisions_.rbegin(); entry != revisions_.rend(); ++entry) {
    if (entry->state == content) {
      return entry->domain;
    }
  }

  return std::nullopt;
}

std::expected<void, SourceError> TextMappingCore::traverse(std::uint64_t contentState,
                                                           TextMappingDomain target) noexcept {
  if (!contentState || contentState > largestState_ || !validDomain(target)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (revision() == MAX_OFFSET) {
    return std::unexpected(SourceError::IDENTITY_EXHAUSTED);
  }

  for (const auto &known : revisions_) {
    if (known.state == contentState && known.domain.exactExtent && target.exactExtent &&
        known.domain.exactExtent != target.exactExtent) {
      return std::unexpected(SourceError::INVALID_ARGUMENT);
    }
  }

  publish(contentState, target);

  return {};
}

std::expected<ModelBookmark, SourceError> TextMappingCore::bookmark(std::uint64_t offset,
                                                                    PositionAffinity affinity) const {
  const auto current = domain();

  if (offset < current.first || offset > current.last || !validAffinity(affinity)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  return ModelBookmark::create(resource_, {PositionKind::TEXT, {}, offset, revision(), affinity});
}

std::expected<TextMappedPosition, SourceError> TextMappingCore::map(const ModelBookmark &bookmark,
                                                                    std::stop_token stop) const {
  if (stop.stop_requested()) {
    return std::unexpected(SourceError::CANCELLED);
  }

  TextMappedPosition reply;

  if (bookmark.resource() != resource_) {
    reply.state = PositionResolution::INCOMPATIBLE;

    return reply;
  }

  auto position = bookmark.position();

  if (position.kind != PositionKind::TEXT) {
    reply.state = PositionResolution::UNSUPPORTED;

    return reply;
  }

  const auto origin = std::ranges::find(revisions_, position.revision, &RevisionState::revision);

  if (origin == revisions_.end()) {
    return reply;
  }

  if (position.offset < origin->domain.first || position.offset > origin->domain.last ||
      !validAffinity(position.affinity)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  auto from = origin->state;
  auto to = revisions_.back().state;
  bool nearest{};

  forward_.clear();

  // Tokens increase along edit edges, including branches. Walk only the bounded retained proof.
  while (from != to) {
    const auto *edge = node(std::max(from, to));

    if (!edge) {
      return reply;
    }

    if (from > to) {
      if (!mapBatch(position, from, true, nearest)) {
        return reply;
      }

      from = edge->parent;
    } else {
      forward_.push_back(to);
      to = edge->parent;
    }
  }

  for (auto change = forward_.rbegin(); change != forward_.rend(); ++change) {
    if (!mapBatch(position, *change, false, nearest)) {
      return reply;
    }
  }

  position.revision = revision();
  reply.state = nearest ? PositionResolution::NEAREST : PositionResolution::EXACT;
  reply.position = position;

  return reply;
}

std::uint64_t TextMappingCore::revision() const noexcept {
  return revisions_.back().revision;
}

TextMappingDomain TextMappingCore::domain() const noexcept {
  return revisions_.back().domain;
}

bool EditableTextCheckpoint::reusable(EditableDocumentVersion target, EditableTextProofOptions options,
                                      std::uint64_t first) const noexcept {
  return version == target && policy == EDITABLE_TEXT_POLICY && maxClusterBytes == options.maxClusterBytes &&
         cursor <= first;
}

EditableTextScanner::EditableTextScanner(EditableDocumentVersion target, std::uint64_t begin, std::uint64_t end,
                                         EditableTextProofOptions bounds,
                                         const EditableTextCheckpoint *trusted) noexcept
    : version(target), options(bounds), first(begin), last(end), searchEnd(begin) {
  if (trusted && trusted->reusable(target, bounds, begin)) {
    fallback = *trusted;
    searchFloor = trusted->cursor;
  }

  // A checkpoint is a lower bound for reverse search, not permission to bypass a
  // newer local reset. This keeps warm and cold proofs identical after an observed LF.
  if (begin == searchFloor) {
    resumeCheckpoint();
  }
}

void EditableTextScanner::resumeCheckpoint() noexcept {
  phase = Phase::SCAN;

  if (fallback) {
    cursor = fallback->cursor;
    clusterOrigin = fallback->clusterOrigin;
    previous = fallback->previous;
    state = fallback->state;
    hasPrevious = fallback->hasPrevious;
  } else {
    cursor = 0;
  }
}

void EditableTextScanner::fail(TextErrorKind kind, std::uint64_t offset) noexcept {
  error = EditableTextProofError{DocumentError{SourceError::INVALID_ARGUMENT, {}, {}}, kind, offset};
  phase = Phase::FAILED;
}

void EditableTextScanner::fail(SourceError code, std::uint64_t offset) noexcept {
  error = EditableTextProofError{DocumentError{code, {}, {}}, {}, offset};
  phase = Phase::FAILED;
}

bool EditableTextScanner::accountByte() noexcept {
  if (examined == MAX_OFFSET) {
    fail(SourceError::POSITION_EXHAUSTED, cursor);

    return false;
  }

  ++examined;

  return true;
}

std::pair<std::uint64_t, std::size_t> EditableTextScanner::reverseWindow(std::size_t capacity) noexcept {
  if (reverseNext == reverseEnd) {
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(capacity, searchEnd - searchFloor));

    reverseFirst = searchEnd - count;
    reverseNext = reverseFirst;
    reverseEnd = searchEnd;
    resetCandidate.reset();
    followingAscii = reverseLeadingAscii;
    reverseLeadingAscii = false;
    reverseTrailingAscii = false;
  }

  return {reverseNext, static_cast<std::size_t>(std::min<std::uint64_t>(capacity, reverseEnd - reverseNext))};
}

std::size_t EditableTextScanner::seekReset(std::span<const std::byte> bytes, std::uint64_t offset) noexcept {
  std::size_t processed{};

  const auto consider = [&](std::uint64_t position, bool afterLf) {
    if (!resetCandidate || position > *resetCandidate) {
      resetCandidate = position;
      resetAfterLf = afterLf;
    }
  };

  // Prefix-only short reads arrive left to right inside each reverse window. Keep
  // adjacency at both window edges, then choose the nearest reset after its tail.
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    if (!accountByte()) {
      return processed;
    }

    ++processed;

    const auto value = std::to_integer<unsigned char>(bytes[i]);
    const bool ascii = value >= 0x20 && value <= 0x7e;

    if (offset + i == reverseFirst) {
      reverseLeadingAscii = ascii;
    }

    if (bytes[i] == std::byte{'\n'}) {
      consider(offset + i + 1, true);
    } else if (ascii && reverseTrailingAscii) {
      // The first printable ASCII may join Prepend. The second always starts a
      // fresh cluster, independent of preceding RI, emoji and Indic context.
      consider(offset + i, false);
    }

    reverseTrailingAscii = ascii;
  }

  reverseNext = offset + bytes.size();

  if (reverseNext != reverseEnd) {
    return processed;
  }

  if (reverseTrailingAscii && followingAscii) {
    consider(reverseEnd, false);
  }

  if (resetCandidate) {
    cursor = *resetCandidate;
    clusterOrigin = resetAfterLf ? cursor - 1 : cursor;
    previous = resetAfterLf ? '\n' : 0;
    state = 0;
    scalarSize = 0;
    scalarLength = 0;
    hasPrevious = resetAfterLf;
    phase = Phase::SCAN;

    return processed;
  }

  searchEnd = reverseFirst;

  if (searchEnd == searchFloor) {
    resumeCheckpoint();
  }

  return processed;
}

void EditableTextScanner::acceptScalar(std::int32_t cp) noexcept {
  const auto boundary = !hasPrevious || utf8proc_grapheme_break_stateful(previous, cp, &state);

  if (boundary) {
    if (navigation && nearest && scalarOrigin > last) {
      nearestRight = scalarOrigin;
      phase = Phase::READY;
    }

    clusterOrigin = scalarOrigin;
  }

  const auto edge = [&](std::uint64_t offset, bool &proven) {
    if (offset < scalarOrigin || offset >= cursor) {
      return;
    }

    if (offset == scalarOrigin && boundary) {
      proven = true;
    } else if (navigation) {
      nearest = true;
      nearestLeft = clusterOrigin;
    } else {
      fail(TextErrorKind::NOT_BOUNDARY, offset);
    }
  };

  edge(first, firstBoundary);

  if (phase != Phase::FAILED) {
    edge(last, lastBoundary);
  }

  previous = cp;
  hasPrevious = true;

  if (phase == Phase::FAILED) {
    return;
  }

  if (cursor - clusterOrigin > options.maxClusterBytes) {
    fail(TextErrorKind::CLUSTER_LIMIT, clusterOrigin);

    return;
  }

  if (firstBoundary && lastBoundary) {
    phase = Phase::READY;
  }
}

std::size_t EditableTextScanner::consume(std::span<const std::byte> bytes) noexcept {
  std::size_t processed{};

  for (const auto byte : bytes) {
    if (phase != Phase::SCAN || !accountByte()) {
      break;
    }

    const auto value = std::to_integer<unsigned char>(byte);

    if (!scalarSize) {
      scalarOrigin = cursor;
      scalarLength = utf8ScalarLength(value);
    }

    ++processed;

    if (cursor == MAX_OFFSET) {
      fail(SourceError::POSITION_EXHAUSTED, cursor);

      break;
    }

    ++cursor;

    if (!scalarLength || (scalarSize && (value < 0x80 || value > 0xbf))) {
      fail(TextErrorKind::INVALID_UTF8, scalarOrigin);

      break;
    }

    scalar[scalarSize++] = byte;

    if (scalarSize == scalarLength) {
      utf8proc_int32_t cp{};
      const auto length = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t *>(scalar.data()),
                                           static_cast<utf8proc_ssize_t>(scalarSize), &cp);

      if (length < 0) {
        fail(TextErrorKind::INVALID_UTF8, scalarOrigin);

        break;
      }

      scalarSize = 0;
      acceptScalar(cp);
    }
  }

  return processed;
}

void EditableTextScanner::finishEnd() noexcept {
  if (phase != Phase::SCAN) {
    return;
  }

  if (scalarSize) {
    fail(TextErrorKind::INVALID_UTF8, scalarOrigin);

    return;
  }

  if (last > cursor) {
    fail(SourceError::INVALID_ARGUMENT, last);

    return;
  }

  firstBoundary = firstBoundary || first == cursor;
  lastBoundary = lastBoundary || last == cursor;

  if (navigation && nearest) {
    nearestRight = cursor;
    phase = Phase::READY;
  } else if (firstBoundary && lastBoundary) {
    phase = Phase::READY;
  } else {
    fail(TextErrorKind::NOT_BOUNDARY, firstBoundary ? last : first);
  }
}

EditableTextCheckpoint EditableTextScanner::checkpoint() const noexcept {
  return {version, policy, options.maxClusterBytes, cursor, clusterOrigin, previous, state, hasPrevious};
}
} // namespace portals::detail

namespace portals {
EditableTextProof::State::State(SourceCredit bytes, SourceCredit active, EditableDocumentVersion version,
                                std::uint64_t first, std::uint64_t last, EditableTextProofOptions options,
                                std::size_t size, const detail::EditableTextCheckpoint *checkpoint)
    : credit(std::move(bytes)), work(std::move(active)), scanner(version, first, last, options, checkpoint),
      window(new std::byte[size]), capacity(size) {
}

EditableTextProof::EditableTextProof() noexcept = default;
EditableTextProof::~EditableTextProof() = default;
EditableTextProof::EditableTextProof(EditableTextProof &&) noexcept = default;
EditableTextProof &EditableTextProof::operator=(EditableTextProof &&) noexcept = default;

EditableTextProof::EditableTextProof(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {
}
} // namespace portals