// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/mixed_document.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <type_traits>
#include <utility>

namespace portals {
namespace detail {
struct MixedSliceData {
  ~MixedSliceData() {
    while (count) {
      std::destroy_at(fragments + --count);
    }
    // Image owners and their root credits retire before the page arena credit.
  }

  std::shared_ptr<SourceArena> arena;
  MixedReadRequest request;
  MixedReadResult result;
  std::optional<MixedAnchor> revealed;
  std::optional<MixedBlockContext> context;
  MixedFragment *fragments{};
  std::size_t count{};
};
} // namespace detail

namespace {
constexpr auto MAX_OFFSET = std::numeric_limits<std::uint64_t>::max();
constexpr auto MAX_BYTES = std::numeric_limits<std::size_t>::max();

bool valid(RowId block) noexcept {
  return block.value && block.generation;
}

RowId blockOf(const MixedAnchor &anchor) noexcept {
  return std::visit(
    [](const auto &position) {
      return position.block;
    },
    anchor.position);
}

bool valid(const MixedAnchor &anchor) noexcept {
  if (!anchor.resource.identity.instance || !anchor.resource.identity.epoch || !anchor.resource.lineage ||
      !anchor.revision || !valid(blockOf(anchor))) {
    return false;
  }

  const auto image = std::get_if<MixedImagePosition>(&anchor.position);

  return !image || image->fraction <= MixedImagePosition::IMAGE_END;
}

bool sameStart(const SourceAnchor &first, const SourceAnchor &second) noexcept {
  return first.kind == second.kind && first.cursor == second.cursor && first.row == second.row;
}

bool sameRequest(const MixedReadRequest &first, const MixedReadRequest &second) noexcept {
  return first.resource == second.resource && first.revision == second.revision &&
         first.generation == second.generation && sameStart(first.start, second.start) &&
         first.reveal == second.reveal && first.limits == second.limits;
}

bool validStart(const SourceAnchor &start, SourceStamp stamp) noexcept {
  if (start.kind == SourceAnchorKind::ENTRY) {
    return start.cursor == SourceCursor{} && start.row == RowId{};
  }

  return start.kind == SourceAnchorKind::CURSOR && start.cursor.source == stamp && start.row == RowId{};
}

bool validEdge(SourceEdge edge) noexcept {
  return edge == SourceEdge::MORE || edge == SourceEdge::TEMPORARY_TAIL || edge == SourceEdge::FINAL_END;
}

bool validOptions(const MixedDocumentOptions &options) noexcept {
  return options.pageBytes > SourceArena::METADATA_BYTES && options.maxFragments && options.maxTextBytes &&
         options.maxSpans && options.envelopeBytes >= SourceArena::METADATA_BYTES &&
         options.maxFragments <= MAX_BYTES / sizeof(MixedFragment) &&
         options.maxFragments * sizeof(MixedFragment) <= options.pageBytes - SourceArena::METADATA_BYTES &&
         options.maxParagraphSpacingRows <= static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
}

bool valid(const MixedTableRow &table, SourceStamp stamp) noexcept {
  if (!table.cellCount || table.cellCount > table.cells.size() || table.firstColumn >= table.totalColumns ||
      table.cellCount > table.totalColumns - table.firstColumn || table.nextRowCursor.source != stamp ||
      (table.edgeAfter != SourceEdge::MORE && table.edgeAfter != SourceEdge::FINAL_END)) {
    return false;
  }

  std::uint64_t previousEnd{};

  for (std::size_t index = 0; index < table.cellCount; ++index) {
    const auto &cell = table.cells[index];

    if (cell.begin < previousEnd || cell.begin > cell.end || cell.end > table.sourceBytes ||
        (!(cell.begin == cell.end) && cell.start.source != stamp) || !cell.preferredCells ||
        cell.alignment < MixedParagraphAlignment::LEFT || cell.alignment > MixedParagraphAlignment::JUSTIFY) {
      return false;
    }

    previousEnd = cell.end;
  }

  return true;
}

bool valid(const MixedParagraphStructure &format) noexcept {
  if (format.quoteDepth > format.quoteIndents.size() ||
      !std::is_sorted(format.quoteIndents.begin(), format.quoteIndents.begin() + format.quoteDepth) ||
      (format.quoteDepth && format.quoteIndents[format.quoteDepth - 1] > format.contentIndent) ||
      (format.markerBytes && static_cast<std::uint64_t>(format.firstLineMarkerOffset) + format.markerBytes >
                               static_cast<std::uint64_t>(format.contentIndent) + format.quoteDepth * 2) ||
      format.markerBytes > format.firstLineMarker.size() || format.markerBytes > format.contentIndent ||
      !std::all_of(format.firstLineMarker.begin(), format.firstLineMarker.begin() + format.markerBytes,
                   [](unsigned char ch) {
                     return ch >= 0x20 && ch <= 0x7e;
                   })) {
    return false;
  }

  return true;
}

bool valid(const MixedParagraphFormat &format) noexcept {
  return format.wrap >= MixedParagraphWrap::GRAPHEME && format.wrap <= MixedParagraphWrap::PREFORMATTED &&
         format.alignment >= MixedParagraphAlignment::LEFT && format.alignment <= MixedParagraphAlignment::JUSTIFY &&
         format.spanPolicy >= MixedSpanPolicy::STRICT_BOUNDARIES &&
         format.spanPolicy <= MixedSpanPolicy::CLUSTER_FIRST && std::isfinite(format.leftInset) &&
         std::isfinite(format.rightInset) && std::isfinite(format.firstLineIndent) &&
         std::isfinite(format.spaceBefore) && std::isfinite(format.spaceAfter) && format.tabColumns &&
         format.tabColumns <= static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) &&
         format.hyphenation >= TextHyphenationLanguage::NONE && format.hyphenation <= TextHyphenationLanguage::RUSSIAN;
}

std::expected<void, SourceError> appendContinuity(const detail::MixedSliceData &data, RowId block,
                                                  std::optional<std::uint64_t> offset) noexcept {
  if (data.count) {
    const auto last = std::get_if<MixedTextFragment>(data.fragments + data.count - 1);

    if (last && !last->blockEnd && last->block != block) {
      return std::unexpected(SourceError::INVALID_REPLY);
    }

    if (last && last->block == block) {
      if (!offset || last->blockEnd || last->offset + last->bytes.size() != *offset) {
        return std::unexpected(SourceError::INVALID_REPLY);
      }

      return {};
    }

    if (offset && *offset != 0) {
      return std::unexpected(SourceError::INVALID_REPLY);
    }
  }

  for (std::size_t index = 0; index < data.count; ++index) {
    const auto &fragment = data.fragments[index];
    const auto previousBlock = std::visit(
      [](const auto &value) {
        return value.block;
      },
      fragment);

    if (previousBlock != block) {
      continue;
    }

    return std::unexpected(SourceError::INVALID_REPLY);
  }

  return {};
}
} // namespace

MixedSliceBuilder::MixedSliceBuilder(detail::MixedSliceData &data, std::shared_ptr<SourceBudget> budget,
                                     MixedDocumentOptions options) noexcept
    : data_(data), budget_(std::move(budget)), options_(options) {
}

std::expected<void, SourceError> MixedSliceBuilder::fail(SourceError error) noexcept {
  if (!error_) {
    error_ = error;
  }

  return std::unexpected(*error_);
}

std::expected<void, SourceError> MixedSliceBuilder::text(RowId block, std::uint64_t offset, std::string_view bytes,
                                                         bool blockEnd, std::span<const MixedTextSpan> spans,
                                                         CellStyle style, MixedParagraphFormat format) {
  return structuredText(block, offset, bytes, blockEnd, spans, style, format, nullptr);
}

std::expected<void, SourceError> MixedSliceBuilder::structuredText(RowId block, std::uint64_t offset,
                                                                   std::string_view bytes, bool blockEnd,
                                                                   std::span<const MixedTextSpan> spans,
                                                                   CellStyle style, MixedParagraphFormat format,
                                                                   const MixedParagraphStructure *structure) {
  if (error_) {
    return std::unexpected(*error_);
  }

  if (!valid(block) || !valid(format) || bytes.size() > MAX_OFFSET - offset || (bytes.empty() && !blockEnd) ||
      (structure &&
       (!valid(*structure) || (structure->table && (offset || !bytes.empty() || !blockEnd || !spans.empty() ||
                                                    !valid(*structure->table, data_.request.resource.identity)))))) {
    return fail(SourceError::INVALID_ARGUMENT);
  }

  if (data_.count == options_.maxFragments || bytes.size() > options_.maxTextBytes - textBytes_ ||
      spans.size() > options_.maxSpans - spans_ || spans.size() > MAX_BYTES / sizeof(MixedTextSpan)) {
    return fail(SourceError::PAGE_TOO_LARGE);
  }

  if (auto continuity = appendContinuity(data_, block, offset); !continuity) {
    return fail(continuity.error());
  }

  if (data_.count) {
    const auto previous = std::get_if<MixedTextFragment>(data_.fragments + data_.count - 1);

    if (previous && previous->block == block &&
        (previous->format != format || bool(previous->structure) != bool(structure) ||
         (structure && *previous->structure != *structure))) {
      return fail(SourceError::INVALID_REPLY);
    }
  }

  std::size_t previousEnd{};

  for (const auto &span : spans) {
    if (span.begin < previousEnd || span.begin >= span.end || span.end > bytes.size() ||
        (span.link && !valid(*span.link))) {
      return fail(SourceError::INVALID_ARGUMENT);
    }

    previousEnd = span.end;
  }

  try {
    static_assert(std::is_trivially_destructible_v<MixedTextSpan>);
    static_assert(std::is_nothrow_copy_constructible_v<MixedTextSpan>);

    auto copiedBytes =
      bytes.empty() ? nullptr : static_cast<char *>(data_.arena->allocate(bytes.size(), alignof(char)));
    auto copiedSpans =
      spans.empty() ? nullptr
                    : static_cast<MixedTextSpan *>(data_.arena->allocate(spans.size_bytes(), alignof(MixedTextSpan)));

    if (!bytes.empty()) {
      std::memcpy(copiedBytes, bytes.data(), bytes.size());
    }

    for (std::size_t index = 0; index < spans.size(); ++index) {
      std::construct_at(copiedSpans + index, spans[index]);
    }

    const auto copied = bytes.empty() ? std::string_view{} : std::string_view(copiedBytes, bytes.size());
    MixedParagraphStructure *copiedStructure{};

    if (structure) {
      copiedStructure = static_cast<MixedParagraphStructure *>(
        data_.arena->allocate(sizeof(MixedParagraphStructure), alignof(MixedParagraphStructure)));
      std::construct_at(copiedStructure, *structure);
    }

    const MixedTextFragment text{block, offset,   copied, {copiedSpans, spans.size()},
                                 style, blockEnd, format, copiedStructure};

    std::construct_at(data_.fragments + data_.count, text);
    ++data_.count;
    textBytes_ += bytes.size();
    spans_ += spans.size();

    return {};
  } catch (const std::bad_alloc &) {
    return fail(SourceError::PAGE_TOO_LARGE);
  }
}

std::expected<void, SourceError> MixedSliceBuilder::image(RowId block, const RasterImage &image,
                                                          std::optional<RgbColor> transparentColor) {
  if (error_) {
    return std::unexpected(*error_);
  }

  if (!valid(block) || !image.valid() || image.budget() != budget_) {
    return fail(SourceError::INVALID_ARGUMENT);
  }

  if (data_.count == options_.maxFragments) {
    return fail(SourceError::PAGE_TOO_LARGE);
  }

  if (auto continuity = appendContinuity(data_, block, {}); !continuity) {
    return fail(continuity.error());
  }

  std::construct_at(data_.fragments + data_.count, MixedImageFragment{block, image, transparentColor});
  ++data_.count;

  return {};
}

std::size_t MixedSliceBuilder::remainingTextBytes() const noexcept {
  return options_.maxTextBytes - textBytes_;
}

std::size_t MixedSliceBuilder::remainingFragments() const noexcept {
  return options_.maxFragments - data_.count;
}

std::expected<MixedAnchorResolution, SourceError> MixedDocumentProvider::resolve(const MixedAnchor &, std::uint64_t,
                                                                                 std::stop_token) {
  return std::unexpected(SourceError::UNSUPPORTED);
}

MixedDocumentSlice::MixedDocumentSlice(std::shared_ptr<const detail::MixedSliceData> data) noexcept
    : data_(std::move(data)) {
}

std::span<const MixedFragment> MixedDocumentSlice::fragments() const noexcept {
  return data_ ? std::span<const MixedFragment>(data_->fragments, data_->count) : std::span<const MixedFragment>{};
}

MixedReadRequest MixedDocumentSlice::request() const noexcept {
  return data_ ? data_->request : MixedReadRequest{};
}

MixedReadResult MixedDocumentSlice::continuation() const noexcept {
  return data_ ? data_->result : MixedReadResult{};
}

std::optional<MixedAnchor> MixedDocumentSlice::revealedAnchor() const noexcept {
  return data_ ? data_->revealed : std::optional<MixedAnchor>{};
}

std::optional<MixedBlockContext> MixedDocumentSlice::blockContext() const noexcept {
  return data_ ? data_->context : std::optional<MixedBlockContext>{};
}

bool MixedDocumentSlice::valid() const noexcept {
  return static_cast<bool>(data_);
}

MixedDocumentSource::MixedDocumentSource(std::shared_ptr<MixedDocumentProvider> provider,
                                         std::shared_ptr<SourceBudget> budget, SourceCredit credit,
                                         ModelResource resource, MixedDocumentOptions options, bool globalOrigin,
                                         bool anchorRemapping)
    : credit_(std::move(credit)), provider_(std::move(provider)), budget_(std::move(budget)), resource_(resource),
      options_(options), globalOrigin_(globalOrigin), anchorRemapping_(anchorRemapping),
      owner_(std::this_thread::get_id()) {
}

std::expected<std::shared_ptr<MixedDocumentSource>, SourceError>
MixedDocumentSource::create(std::shared_ptr<MixedDocumentProvider> provider, std::shared_ptr<SourceBudget> budget,
                            MixedDocumentOptions options) {
  if (!provider || !budget || provider->budget() != budget || !validOptions(options)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  auto credit = budget->reserve({options.envelopeBytes, 0, 0, 1});

  if (!credit) {
    return std::unexpected(credit.error());
  }

  auto resource = ModelResource::create();

  if (!resource) {
    return std::unexpected(resource.error());
  }

  try {
    static_assert(sizeof(MixedDocumentSource) < SourceArena::METADATA_BYTES / 2);

    const auto globalOrigin = provider->hasGlobalOrigin();
    const auto anchorRemapping = provider->remapsAnchors();

    return std::shared_ptr<MixedDocumentSource>(new MixedDocumentSource(
      std::move(provider), std::move(budget), std::move(*credit), *resource, options, globalOrigin, anchorRemapping));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

ModelResource MixedDocumentSource::resource() const noexcept {
  return resource_;
}

std::shared_ptr<SourceBudget> MixedDocumentSource::budget() const noexcept {
  return budget_;
}

bool MixedDocumentSource::hasGlobalOrigin() const noexcept {
  return globalOrigin_;
}

bool MixedDocumentSource::remapsAnchors() const noexcept {
  return anchorRemapping_;
}

std::uint32_t MixedDocumentSource::maxParagraphSpacingRows() const noexcept {
  return options_.maxParagraphSpacingRows;
}

std::expected<MixedReadRequest, SourceError> MixedDocumentSource::begin(std::uint64_t revision, SourceAnchor start,
                                                                        std::optional<MixedAnchor> reveal,
                                                                        MixedReadLimits limits) {
  if (owner_ != std::this_thread::get_id()) {
    return std::unexpected(SourceError::WRONG_THREAD);
  }

  if (!revision || !validStart(start, resource_.identity) || (reveal && !valid(*reveal))) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (revision < desired_.revision.dataRevision) {
    return std::unexpected(SourceError::REVISION_CHANGED);
  }

  if (reveal && reveal->resource != resource_) {
    return std::unexpected(SourceError::STALE_SOURCE);
  }

  if (desired_.generation == MAX_OFFSET) {
    return std::unexpected(SourceError::IDENTITY_EXHAUSTED);
  }

  MixedReadRequest request{resource_, {resource_.identity, revision}, desired_.generation + 1, start, reveal, limits};

  desired_ = request;

  return request;
}

std::expected<MixedDocumentSlice, SourceError> MixedDocumentSource::load(const MixedReadRequest &request,
                                                                         std::stop_token stop) {
  if (owner_ == std::this_thread::get_id()) {
    return std::unexpected(SourceError::WRONG_THREAD);
  }

  if (request.resource != resource_ || request.revision.source != resource_.identity) {
    return std::unexpected(SourceError::STALE_SOURCE);
  }

  if (!request.revision.dataRevision || !request.generation || !validStart(request.start, resource_.identity) ||
      (request.reveal && (!valid(*request.reveal) || request.reveal->resource != resource_))) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  if (stop.stop_requested()) {
    return std::unexpected(SourceError::CANCELLED);
  }

  if (options_.pageBytes > MAX_BYTES - options_.envelopeBytes) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  try {
    const auto caller = std::this_thread::get_id();

    {
      const std::lock_guard lock(providerMutex_);

      if (providerBusy_ && providerOwner_ == caller) {
        return std::unexpected(SourceError::WOULD_BLOCK);
      }
    }

    // Waiting workers retain only this bounded envelope, never a page or decode allocation.
    auto admission = budget_->reserve({options_.envelopeBytes, 0, 1, 0});

    if (!admission) {
      return std::unexpected(admission.error());
    }

    {
      std::unique_lock lock(providerMutex_);

      if (!providerReady_.wait(lock, stop,
                               [&] {
                                 return !providerBusy_;
                               }) ||
          stop.stop_requested()) {
        return std::unexpected(SourceError::CANCELLED);
      }

      providerBusy_ = true;
      providerOwner_ = caller;
    }

    struct PermitGuard {
      MixedDocumentSource &source;

      ~PermitGuard() {
        {
          const std::lock_guard lock(source.providerMutex_);

          source.providerBusy_ = false;
          source.providerOwner_ = {};
        }

        source.providerReady_.notify_one();
      }
    } permit{*this};

    // All following allocation, callback and result destruction occurs without the state mutex.
    auto pageCredit = budget_->reserve({options_.pageBytes, 1, 0, 0});

    if (!pageCredit) {
      return std::unexpected(pageCredit.error());
    }

    auto arena = SourceArena::create(std::move(*pageCredit));

    if (!arena) {
      return std::unexpected(arena.error());
    }

    static_assert(sizeof(detail::MixedSliceData) < SourceArena::METADATA_BYTES / 2);

    auto data = std::make_shared<detail::MixedSliceData>();

    data->arena = std::move(*arena);
    data->request = request;
    auto selected = options_;

    if (request.limits.maxTextBytes) {
      selected.maxTextBytes = std::min(selected.maxTextBytes, request.limits.maxTextBytes);
    }

    if (request.limits.maxFragments) {
      selected.maxFragments = std::min(selected.maxFragments, request.limits.maxFragments);
    }

    if (request.limits.maxSpans) {
      selected.maxSpans = std::min(selected.maxSpans, request.limits.maxSpans);
    }

    data->fragments = static_cast<MixedFragment *>(
      data->arena->allocate(selected.maxFragments * sizeof(MixedFragment), alignof(MixedFragment)));

    MixedSliceBuilder builder(*data, budget_, selected);
    MixedReadCommand command{request.revision, request.start, selected.maxFragments, selected.maxTextBytes,
                             selected.maxSpans};
    std::expected<MixedReadResult, SourceError> result = std::unexpected(SourceError::CALLBACK_FAILED);

    {
      if (stop.stop_requested()) {
        return std::unexpected(SourceError::CANCELLED);
      }

      if (request.reveal) {
        if (request.reveal->revision != request.revision.dataRevision && !anchorRemapping_) {
          return std::unexpected(SourceError::REVISION_CHANGED);
        }

        auto resolved = provider_->resolve(*request.reveal, request.revision.dataRevision, stop);

        if (!resolved) {
          return std::unexpected(resolved.error());
        }

        if (!valid(resolved->anchor) || resolved->anchor.resource != resource_ ||
            resolved->anchor.revision != request.revision.dataRevision ||
            (!anchorRemapping_ && resolved->anchor.position.index() != request.reveal->position.index()) ||
            blockOf(resolved->anchor) != blockOf(*request.reveal) || resolved->cursor.source != resource_.identity) {
          return std::unexpected(SourceError::INVALID_REPLY);
        }

        command.start = {SourceAnchorKind::CURSOR, resolved->cursor, {}};
        data->revealed = resolved->anchor;

        if (resolved->context) {
          const auto canonical = [&](const MixedAnchor &hint) {
            return valid(hint) && hint.resource == resource_ && hint.revision == request.revision.dataRevision &&
                   std::visit(
                     [](const auto &position) {
                       if constexpr (std::same_as<std::remove_cvref_t<decltype(position)>, MixedTextPosition>) {
                         return position.byteOffset == 0;
                       } else {
                         return position.fraction == 0;
                       }
                     },
                     hint.position);
          };
          const auto &context = *resolved->context;

          if (!canonical(context.lastBlockStart) ||
              (blockOf(context.lastBlockStart) == blockOf(resolved->anchor) &&
               context.lastBlockStart.position.index() != resolved->anchor.position.index()) ||
              (context.previousBlockStart &&
               (!canonical(*context.previousBlockStart) ||
                blockOf(*context.previousBlockStart) == blockOf(resolved->anchor) ||
                blockOf(*context.previousBlockStart) == blockOf(context.lastBlockStart)))) {
            return std::unexpected(SourceError::INVALID_REPLY);
          }

          data->context = context;
        }
      }

      if (stop.stop_requested()) {
        return std::unexpected(SourceError::CANCELLED);
      }

      result = provider_->read(command, builder, stop);
    }

    if (stop.stop_requested()) {
      return std::unexpected(SourceError::CANCELLED);
    }

    if (!result) {
      return std::unexpected(result.error());
    }

    if (builder.error_) {
      return std::unexpected(*builder.error_);
    }

    if (result->next.source != resource_.identity || !validEdge(result->edge)) {
      return std::unexpected(SourceError::INVALID_REPLY);
    }

    if (globalOrigin_ && command.start.kind == SourceAnchorKind::ENTRY && data->count) {
      const auto text = std::get_if<MixedTextFragment>(data->fragments);

      if (text && text->offset != 0) {
        return std::unexpected(SourceError::INVALID_REPLY);
      }
    }

    if (result->edge == SourceEdge::MORE &&
        (!data->count || (command.start.kind == SourceAnchorKind::CURSOR && command.start.cursor == result->next))) {
      return std::unexpected(SourceError::NO_PROGRESS);
    }

    data->result = *result;

    return MixedDocumentSlice(std::move(data));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  } catch (...) {
    return std::unexpected(SourceError::CALLBACK_FAILED);
  }
}

std::expected<void, SourceError> MixedDocumentSource::publish(MixedDocumentSlice slice) {
  if (owner_ != std::this_thread::get_id()) {
    return std::unexpected(SourceError::WRONG_THREAD);
  }

  if (!slice.valid() || slice.request().resource != resource_) {
    return std::unexpected(SourceError::STALE_SOURCE);
  }

  if (!sameRequest(slice.request(), desired_)) {
    return std::unexpected(SourceError::REVISION_CHANGED);
  }

  published_ = std::move(slice);

  return {};
}

std::expected<MixedDocumentSlice, SourceError> MixedDocumentSource::snapshot() const {
  if (owner_ != std::this_thread::get_id()) {
    return std::unexpected(SourceError::WRONG_THREAD);
  }

  return published_;
}
} // namespace portals
