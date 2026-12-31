// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "document_view_state.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <utf8proc.h>

namespace portals::detail {
namespace {
constexpr std::uint64_t LOCAL_PRECONTEXT_BYTES = DOCUMENT_CLUSTER_BYTES;
constexpr std::uint64_t LOCAL_LOOKBEHIND_BYTES = 3;
constexpr std::size_t CHECKPOINT_DISTANCE = 64 * 1024;

struct PreparationFailure {
  DocumentError error;
};

[[noreturn]] void fail(SourceError error) {
  throw PreparationFailure{DocumentError{error, {}, {}}};
}

void appendScalar(std::string &text, char32_t scalar) {
  std::array<utf8proc_uint8_t, 4> encoded{};
  const auto count = utf8proc_encode_char(static_cast<utf8proc_int32_t>(scalar), encoded.data());
  text.append(reinterpret_cast<const char *>(encoded.data()), static_cast<std::size_t>(count));
}

std::int32_t contentWidth(const DocumentPrepareIntent &intent) {
  return std::max(1, documentProjectionViewport(intent.viewport, intent.config).width -
                       (intent.config.lineNumbers ? DOCUMENT_GUTTER_CELLS : 0));
}

void saveCheckpoint(DocumentScan &scan, const DocumentLayoutCheckpoint &point) {
  if (!point.decoder && point.offset != 0) {
    return;
  }

  std::uint64_t latest{};
  for (std::size_t index = 0; index < scan.checkpointCount; ++index) {
    latest = std::max(latest, scan.checkpoints[index].offset);
  }

  if (point.offset <= latest || point.offset - latest < CHECKPOINT_DISTANCE) {
    return;
  }

  scan.checkpoints[scan.checkpointCursor] = point;
  scan.checkpointCursor = (scan.checkpointCursor + 1) % DOCUMENT_CHECKPOINTS;
  scan.checkpointCount = std::min(scan.checkpointCount + 1, DOCUMENT_CHECKPOINTS);
}

void discardFirst(DocumentScan &scan) {
  scan.payload -= scan.rows.front().bytes.size();
  scan.rows.erase(scan.rows.begin());
  trimDocumentSearch(scan, scan.rows.empty() ? scan.rowOffset : scan.rows.front().offset);
  trimDocumentCodeMaps(scan, scan.rows.empty() ? scan.rowOffset : scan.rows.front().offset);
  if (scan.highlight) {
    trimDocumentHighlightMaps(*scan.highlight, scan.rows.empty() ? scan.rowOffset : scan.rows.front().offset);
  }
}

bool enoughRows(const DocumentScan &scan, const DocumentPrepareIntent &intent) {
  return !intent.tail && scan.reached && !scan.precedingRows &&
         scan.rows.size() >=
           static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).height);
}

bool needsCrLfLookahead(const DocumentScan &scan, const DocumentPrepareIntent &intent) noexcept {
  // Resolve only the CR on the last displayed row. A subsequent CR creates
  // a hidden row and must not extend this lookahead again.
  return scan.afterCR && scan.rows.size() ==
                           static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).height);
}

void checkPayload(const DocumentScan &scan, const DocumentPrepareIntent &intent, std::size_t current = 0,
                  std::size_t incoming = 0) {
  // A full screen can leave one flushed and one pending grapheme in the
  // decoder's final drain. Charge their combined scratch once; never enlarge
  // the rendered frame limit. The fixed preparation envelope covers this.
  constexpr std::size_t LOOKAHEAD_BYTES = DOCUMENT_CLUSTER_BYTES * 2;
  auto remaining = intent.config.maxFrameBytes;
  auto scratch =
    !scan.precedingRows &&
        scan.rows.size() >= static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).height)
      ? LOOKAHEAD_BYTES
      : std::size_t{};
  for (auto bytes : {scan.payload, current, incoming}) {
    const auto covered = std::min(bytes, remaining);
    remaining -= covered;
    bytes -= covered;
    if (bytes > scratch) {
      fail(SourceError::PAGE_TOO_LARGE);
    }
    scratch -= bytes;
  }
}

void finishRow(DocumentScan &scan, const DocumentPrepareIntent &intent, std::uint64_t end) {
  const auto height = static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).height);
  const bool forward = intent.rowDelta > 0;
  const auto preceding = forward ? height
                         : intent.rowDelta < 0
                           ? std::min<std::uint64_t>(static_cast<std::uint64_t>(-(intent.rowDelta + 1)) + 1, height)
                           : 0;
  const bool contains = scan.rowOffset <= intent.anchor && (intent.anchor < end || scan.rowOffset == intent.anchor);

  if (!scan.reached && contains && !intent.tail) {
    scan.reached = true;
    scan.anchorLine = scan.lineKnown ? std::optional(scan.line) : std::nullopt;
    while (scan.rows.size() > preceding) {
      discardFirst(scan);
    }
    scan.precedingRows = forward ? scan.rows.size() : 0;
  }

  const bool skipped = scan.reached && scan.skipRows;
  if (skipped) {
    --scan.skipRows;
  }
  if (!skipped || forward) {
    DocumentPreparedRow row;
    row.offset = scan.rowOffset;
    row.line = scan.line;
    const auto horizontal = intent.config.wrap ? 0 : intent.horizontal;
    const bool rightEdgeVisible = intent.config.wrap || scan.column <= horizontal ||
                                  scan.column - horizontal <= static_cast<std::uint64_t>(contentWidth(intent));
    row.end = rightEdgeVisible ? end : scan.rowEnd;
    row.bytes.swap(scan.row);
    scan.payload += row.bytes.size();
    scan.rows.push_back(std::move(row));
    if (skipped) {
      ++scan.precedingRows;
    }
  }

  // A forward request retains at most one screen, including predecessors.
  // At EOF this fills the last screen instead of scrolling content into air.
  if (forward && scan.reached && scan.precedingRows) {
    while (scan.rows.size() > height) {
      discardFirst(scan);
      if (scan.precedingRows) {
        --scan.precedingRows;
      }
    }
  }

  if (!scan.reached || intent.tail) {
    const auto retained = intent.tail ? height : std::max<std::size_t>(preceding, 1);
    while (scan.rows.size() > retained) {
      discardFirst(scan);
    }
  }

  checkPayload(scan, intent);

  if (scan.visualRow) {
    if (*scan.visualRow == std::numeric_limits<std::uint64_t>::max()) {
      fail(SourceError::POSITION_EXHAUSTED);
    }

    ++*scan.visualRow;
  }

  scan.row.clear();
  scan.rowTouched = false;
  scan.column = 0;
  scan.rowOffset = end;
  scan.rowEnd = end;
  trimDocumentSearch(scan, scan.rows.empty() ? end : scan.rows.front().offset);
  trimDocumentCodeMaps(scan, scan.rows.empty() ? end : scan.rows.front().offset);
  if (scan.highlight) {
    trimDocumentHighlightMaps(*scan.highlight, scan.rows.empty() ? end : scan.rows.front().offset);
  }
}

void flushCluster(DocumentScan &scan, const DocumentPrepareIntent &intent) {
  if (!scan.clusterBytes) {
    return;
  }

  std::string_view bytes(scan.cluster.data(), scan.clusterBytes);
  auto measured = GraphemeText::from(
    bytes, intent.width,
    {DOCUMENT_CLUSTER_BYTES, DOCUMENT_CLUSTER_BYTES, DOCUMENT_CLUSTER_BYTES, DOCUMENT_CLUSTER_BYTES * 2});
  if (!measured) {
    fail(SourceError::INVALID_REPLY);
  }
  if (measured->graphemes().size() == 1 && measured->graphemes().front().display == TextDisplay::UNSUPPORTED) {
    // Preserve the per-source-cluster placeholder through whole-row segmentation.
    // A standalone extender must not attach to the final digit of an escaped control.
    bytes = "?";
  }

  const bool atKnownEnd = scan.metadata.byteExtent && intent.anchor >= *scan.metadata.byteExtent;

  // EOF has no containing scalar. Keep the ordinary last available row from
  // bounded precontext, including an empty final row after a separator. The
  // requested byte anchor stays unchanged, even when it lies beyond the extent.
  if (scan.localStart && !scan.reached && !atKnownEnd) {
    if (scan.clusterEnd <= intent.anchor) {
      scan.clusterBytes = 0;
      scan.clusterScalars = 0;

      return;
    }

    // Precontext establishes the ordinary containing cluster. Its preceding
    // partial line is not a displayed row, nor evidence of a global line number.
    scan.rows.clear();
    scan.payload = 0;
    scan.row.clear();
    scan.rowOffset = scan.clusterOffset;
    trimDocumentSearch(scan, scan.rowOffset);
    trimDocumentCodeMaps(scan, scan.rowOffset);
    if (scan.highlight) {
      trimDocumentHighlightMaps(*scan.highlight, scan.rowOffset);
    }
    scan.column = 0;
    scan.rowTouched = false;
    scan.reached = true;
    scan.fragmented = scan.fragmented || scan.clusterCheckpoint.continuedCluster;
  }

  const auto cells = static_cast<std::uint64_t>(measured->measure());
  const auto width = static_cast<std::uint64_t>(contentWidth(intent));

  if (intent.config.wrap && scan.rowTouched && cells > width - std::min(scan.column, width)) {
    finishRow(scan, intent, scan.clusterOffset);
    saveCheckpoint(scan, scan.clusterCheckpoint);
  }

  // The newly touched row replaces a predecessor before consuming its
  // payload allowance, including when a grapheme started a wrapped row.
  if (intent.rowDelta > 0 && !scan.rowTouched && scan.precedingRows &&
      scan.rows.size() >= static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).height)) {
    discardFirst(scan);
    --scan.precedingRows;
  }

  const auto horizontal = intent.config.wrap ? 0 : intent.horizontal;
  const auto endColumn = scan.column + cells;
  if (endColumn < scan.column) {
    fail(SourceError::POSITION_EXHAUSTED);
  }

  if (scan.column >= horizontal && (endColumn <= horizontal + width || (intent.config.wrap && !scan.rowTouched))) {
    checkPayload(scan, intent, scan.row.size(), bytes.size());
    if (scan.highlight && intent.config.language != DocumentLanguage::PLAIN) {
      mapDocumentCluster(*scan.highlight, scan.rowOffset, scan.row.size(), scan.clusterOffset);
    }
    mapDocumentSearch(scan, scan.rowOffset, scan.row.size(), scan.row.size() + bytes.size(), scan.clusterOffset,
                      scan.clusterEnd);
    mapDocumentCode(scan, intent, scan.rowOffset, scan.row.size(), scan.clusterOffset, scan.clusterEnd);
    scan.row.append(bytes);
    scan.rowEnd = scan.clusterEnd;
  } else if (scan.column < horizontal && endColumn > horizontal) {
    // Preserve alignment when a horizontal window starts inside a wide cluster.
    if (scan.highlight && intent.config.language != DocumentLanguage::PLAIN) {
      mapDocumentCluster(*scan.highlight, scan.rowOffset, scan.row.size(), scan.clusterOffset);
    }
    const auto padding = static_cast<std::size_t>(endColumn - horizontal);

    mapDocumentSearch(scan, scan.rowOffset, scan.row.size(), scan.row.size() + padding, scan.clusterOffset,
                      scan.clusterEnd);
    mapDocumentCode(scan, intent, scan.rowOffset, scan.row.size(), scan.clusterOffset, scan.clusterEnd);
    scan.row.append(padding, ' ');
    scan.rowEnd = scan.clusterEnd;
  }

  scan.column = endColumn;
  scan.rowTouched = true;
  scan.clusterBytes = 0;
  scan.clusterScalars = 0;
}

void addScalar(DocumentScan &scan, const DocumentPrepareIntent &intent, const DecodedScalar &decoded,
               const DocumentLayoutCheckpoint &before) {
  const auto scalar = decoded.scalar;
  constexpr char32_t FIRST_REGIONAL_INDICATOR = 0x1f1e6;
  constexpr char32_t LAST_REGIONAL_INDICATOR = 0x1f1ff;

  // A leading RI run can hide arbitrary parity beyond our bounded precontext,
  // even when each flag is short. Only leaving that run resolves this context.
  scan.regionalContextUnknown =
    scan.regionalContextUnknown && scalar >= FIRST_REGIONAL_INDICATOR && scalar <= LAST_REGIONAL_INDICATOR;

  if (scalar == U'\r' || scalar == U'\n') {
    flushCluster(scan, intent);
    const auto end = decoded.byteOffset + decoded.byteLength;

    if (!(scalar == U'\n' && scan.afterCR)) {
      finishRow(scan, intent, end);
      if (scan.line == std::numeric_limits<std::uint64_t>::max()) {
        fail(SourceError::POSITION_EXHAUSTED);
      }
      ++scan.line;
    } else {
      scan.rowOffset = end;
      scan.rowEnd = end;
      if (!scan.rows.empty() && scan.rows.back().end == decoded.byteOffset) {
        scan.rows.back().end = end;
      }
    }

    scan.afterCR = scalar == U'\r';
    scan.havePrevious = false;
    scan.graphemeState = 0;
    return;
  }

  scan.afterCR = false;
  if (!scan.localStart && !scan.reached && !intent.tail && !intent.rowDelta &&
      decoded.byteOffset + decoded.byteLength > intent.anchor) {
    scan.reached = true;
    scan.anchorLine = scan.lineKnown ? std::optional(scan.line) : std::nullopt;
    scan.rows.clear();
    scan.payload = 0;
    trimDocumentSearch(scan, scan.rowOffset);
    trimDocumentCodeMaps(scan, scan.rowOffset);
    if (scan.highlight) {
      trimDocumentHighlightMaps(*scan.highlight, scan.rowOffset);
    }
  }
  std::string safe(0, '\0');
  if (scalar < 0x20 || (scalar >= 0x7f && scalar <= 0x9f)) {
    std::array<char, 12> escaped{};
    std::snprintf(escaped.data(), escaped.size(), "\\u%04X", static_cast<unsigned>(scalar));
    safe.assign(escaped.data());
  } else {
    appendScalar(safe, scalar);
  }

  const bool boundary =
    scan.havePrevious &&
    utf8proc_grapheme_break_stateful(scan.previousScalar, static_cast<std::int32_t>(scalar), &scan.graphemeState);
  const bool forced =
    !boundary && scan.clusterBytes &&
    (scan.clusterScalars >= DOCUMENT_CLUSTER_SCALARS || safe.size() > DOCUMENT_CLUSTER_BYTES - scan.clusterBytes);

  if (boundary || forced) {
    flushCluster(scan, intent);
  }

  if (!scan.clusterBytes) {
    scan.clusterOffset = decoded.byteOffset;
    if (scan.highlight) {
      scan.highlight->clusterOffset = decoded.byteOffset;
      scan.highlight->clusterClassified = false;
      if (scan.highlight->previewLayout && scan.highlight->preview) {
        auto &preview = *scan.highlight->preview;
        preview.clusterOffset = decoded.byteOffset;
        preview.clusterClassified = false;
        if (preview.lastRun && decoded.byteOffset >= preview.lastRun->byteOffset &&
            decoded.byteOffset - preview.lastRun->byteOffset < preview.lastRun->byteLength) {
          // Immediate roles arrive before this cluster exists. Keep its first
          // scalar role until the next grapheme boundary creates its map.
          preview.clusterRole = preview.lastRun->role;
          preview.clusterClassified = true;
        }
      }
    }
    scan.clusterCheckpoint = before;
    scan.clusterCheckpoint.line = scan.line;
    scan.clusterCheckpoint.afterCR = scan.afterCR;
    scan.clusterCheckpoint.regionalContextUnknown = scan.regionalContextUnknown;
  }

  if (forced || scan.resumeContinuation || (!scan.clusterBytes && scan.regionalContextUnknown)) {
    // A visible continuation marks a bounded EGC or unproven leading RI context.
    // Original bytes and decoder positions remain untouched.
    constexpr std::string_view CONTINUATION = "\xE2\x97\x8C";
    std::copy(CONTINUATION.begin(), CONTINUATION.end(), scan.cluster.begin());
    scan.clusterBytes = CONTINUATION.size();
    scan.fragmented =
      scan.fragmented || !scan.localStart || scan.reached || decoded.byteOffset + decoded.byteLength > intent.anchor;
    scan.clusterCheckpoint.continuedCluster = true;
    if (forced || scan.resumeContinuation) {
      scan.graphemeState = 0;
    }
    scan.resumeContinuation = false;
  }

  std::copy(safe.begin(), safe.end(), scan.cluster.begin() + static_cast<std::ptrdiff_t>(scan.clusterBytes));
  scan.clusterBytes += safe.size();
  scan.clusterEnd = decoded.byteOffset + decoded.byteLength;
  ++scan.clusterScalars;
  scan.previousScalar = static_cast<std::int32_t>(scalar);
  scan.havePrevious = true;
}

bool asciiTailEligible(const DocumentScan &scan, const DocumentPrepareIntent &intent) noexcept {
  const auto encoding = scan.decoder.encoding();
  const bool asciiEncoding = encoding == DocumentEncoding::UTF8 || encoding == DocumentEncoding::WINDOWS1251 ||
                             encoding == DocumentEncoding::WINDOWS1252;
  const bool validWidth =
    (intent.width.ambiguous == AmbiguousWidth::NARROW || intent.width.ambiguous == AmbiguousWidth::WIDE) &&
    (intent.width.emoji == EmojiWidth::ONE || intent.width.emoji == EmojiWidth::TWO);
  const bool pendingAscii = scan.previousScalar >= 0x20 && scan.previousScalar <= 0x7e;

  return !(scan.highlight && scan.highlight->sequential) && intent.tail && intent.config.wrap && asciiEncoding &&
         validWidth && scan.origin && !scan.resumeContinuation && !scan.regionalContextUnknown && !scan.localStart &&
         (!scan.clusterBytes || (scan.havePrevious && pendingAscii)) && scan.decoder.checkpoint().has_value();
}

std::size_t asciiTailDiscardBytes(const DocumentScan &scan, const DocumentPrepareIntent &intent, std::size_t count,
                                  std::size_t mappedBegin, std::uint64_t width) noexcept {
  // A following full screen plus one row evicts every predecessor. Discard only
  // complete rows before that suffix, and retain every scalar the preview feeds.
  const auto retained =
    (static_cast<std::uint64_t>(documentProjectionViewport(intent.viewport, intent.config).height) + 1) * width;

  if (intent.rowDelta || count <= retained) {
    return 0;
  }

  const auto prefix = scan.highlight ? std::min<std::uint64_t>(count - retained, mappedBegin) : count - retained;
  const auto firstBoundary = width - std::min(scan.column, width);

  return prefix < firstBoundary ? 0
                                : static_cast<std::size_t>(firstBoundary + (prefix - firstBoundary) / width * width);
}

std::size_t consumeAsciiTail(DocumentScan &scan, const DocumentPrepareIntent &intent,
                             std::span<const std::byte> input) {
  if (input.size() < 2 || !asciiTailEligible(scan, intent)) {
    return 0;
  }

  const auto end = std::ranges::find_if(input, [](std::byte byte) {
    const auto value = std::to_integer<unsigned char>(byte);

    return value < 0x20 || value > 0x7e;
  });
  const auto printable = static_cast<std::size_t>(end - input.begin());

  if (printable < 2) {
    return 0;
  }

  // Keep the last scalar on the ordinary path: a following extender can still
  // join it, including across source-page seams. Every consumed scalar has a
  // proven printable ASCII successor, so its grapheme boundary and width are exact.
  const auto count = printable - 1;
  scan.visualRow.reset();
  const auto offset = scan.offset;
  // maxMaps covers at least (height + 1) complete content rows. A following
  // printable ASCII suffix of that length evicts every earlier cluster from
  // the tail window, even when this run starts in a partially occupied row.
  // Discard that prefix's maps as well as its optional lexical work.
  auto mappedBegin = scan.highlight && count > scan.highlight->maxMaps ? count - scan.highlight->maxMaps : 0;
  if (scan.highlight && scan.highlight->previewOriginalByteCutoff > offset) {
    mappedBegin = std::max(mappedBegin, static_cast<std::size_t>(std::min<std::uint64_t>(
                                          count, scan.highlight->previewOriginalByteCutoff - offset)));
  }
  const auto checkpoint = [&](std::size_t index) {
    const auto proof =
      DocumentDecoder::localCheckpoint(*scan.origin, input.subspan(index, 1), offset + index, offset + index);

    if (proof.status != DocumentDecoderLocalStatus::READY || !proof.checkpoint ||
        proof.restartByteOffset != offset + index) {
      fail(SourceError::INVALID_REPLY);
    }

    return DocumentLayoutCheckpoint{
      scan.metadata.revision, proof.checkpoint, offset + index, scan.line, false, false, scan.lineKnown, false};
  };

  flushCluster(scan, intent);
  scan.afterCR = false;
  const auto width = static_cast<std::uint64_t>(contentWidth(intent));
  std::uint64_t latestCheckpoint{};
  for (std::size_t index = 0; index < scan.checkpointCount; ++index) {
    latestCheckpoint = std::max(latestCheckpoint, scan.checkpoints[index].offset);
  }
  std::size_t consumed = asciiTailDiscardBytes(scan, intent, count, mappedBegin, width);

  if (consumed) {
    // Preserve the same checkpoint cadence at real wrap boundaries without
    // constructing the rows that the retained printable suffix will replace.
    auto boundary = width - std::min(scan.column, width);

    while (boundary <= consumed) {
      const auto position = offset + boundary;

      if (position > latestCheckpoint && position - latestCheckpoint >= CHECKPOINT_DISTANCE) {
        saveCheckpoint(scan, checkpoint(static_cast<std::size_t>(boundary)));
        latestCheckpoint = position;
      }

      const auto distance = position > latestCheckpoint ? position - latestCheckpoint : 0;
      const auto needed = CHECKPOINT_DISTANCE - std::min<std::uint64_t>(distance, CHECKPOINT_DISTANCE);
      const auto rows = std::max<std::uint64_t>(1, (needed + width - 1) / width);

      if (rows > (consumed - boundary) / width) {
        break;
      }

      boundary += rows * width;
    }

    scan.rows.clear();
    scan.payload = 0;
    scan.row.clear();
    scan.rowOffset = offset + consumed;
    scan.rowEnd = scan.rowOffset;
    scan.column = 0;
    scan.rowTouched = false;
    trimDocumentSearch(scan, scan.rowOffset);
    trimDocumentCodeMaps(scan, scan.rowOffset);

    if (scan.highlight) {
      trimDocumentHighlightMaps(*scan.highlight, scan.rowOffset);
    }
  }

  while (consumed < count) {
    if (scan.rowTouched && scan.column >= width) {
      finishRow(scan, intent, offset + consumed);
      const auto boundary = offset + consumed;

      if (boundary > latestCheckpoint && boundary - latestCheckpoint >= CHECKPOINT_DISTANCE) {
        saveCheckpoint(scan, checkpoint(consumed));
        latestCheckpoint = boundary;
      }
    }

    const auto chunk = static_cast<std::size_t>(std::min<std::uint64_t>(count - consumed, width - scan.column));

    checkPayload(scan, intent, scan.row.size(), chunk);
    if (scan.highlight && intent.config.language != DocumentLanguage::PLAIN) {
      for (auto position = std::max(consumed, mappedBegin); position < consumed + chunk; ++position) {
        const DecodedScalar scalar{static_cast<char32_t>(std::to_integer<unsigned char>(input[position])),
                                   offset + position, 1, false};
        feedDocumentPreview(*scan.highlight, std::span(&scalar, 1));
        mapDocumentCluster(*scan.highlight, scan.rowOffset, scan.row.size() + (position - consumed), offset + position);
      }
    }
    if (intent.config.codeSyntax)
      for (auto position = consumed; position < consumed + chunk; ++position)
        mapDocumentCode(scan, intent, scan.rowOffset, scan.row.size() + position - consumed, offset + position,
                        offset + position + 1);
    if (scan.search) {
      const auto begin = std::max(offset + consumed, scan.search->selection.begin);
      const auto end = std::min(offset + consumed + chunk, scan.search->selection.end);

      if (begin < end) {
        const auto rendered = scan.row.size() + static_cast<std::size_t>(begin - offset - consumed);

        mapDocumentSearch(scan, scan.rowOffset, rendered, rendered + static_cast<std::size_t>(end - begin), begin, end);
      }
    }
    scan.row.append(reinterpret_cast<const char *>(input.data() + consumed), chunk);
    consumed += chunk;
    scan.column += chunk;
    scan.rowEnd = offset + consumed;
    scan.rowTouched = true;
  }

  scan.scalarCheckpoint = checkpoint(count);
  scan.decoder = DocumentDecoder::restore(*scan.scalarCheckpoint.decoder);
  scan.offset += count;
  scan.previousScalar = std::to_integer<unsigned char>(input[count - 1]);
  scan.havePrevious = true;
  scan.graphemeState = 0;

  return count;
}

std::shared_ptr<DocumentScan> initialScan(const DocumentPrepareIntent &intent, DocumentMetadata metadata,
                                          const std::shared_ptr<const DocumentScan> &previous,
                                          std::shared_ptr<DocumentHighlightScan> highlight,
                                          std::optional<DocumentDecoderCheckpoint> origin) {
  // The caller qualifies the complete navigation intent before requesting resume.
  // Matching only anchor/horizontal would retain a different rowDelta's skip state.
  const auto previousSelection =
    previous && previous->search ? std::optional(previous->search->selection) : std::nullopt;
  const bool resume = previous && intent.resume && previousSelection == intent.searchSelection &&
                      (!intent.tail || !previous->tail ||
                       previous->tail->height == documentProjectionViewport(intent.viewport, intent.config).height);
  auto scan = resume ? std::make_shared<DocumentScan>(*previous) : std::make_shared<DocumentScan>();
  if (resume) {
    scan->waiting = false;
    return scan;
  }

  scan->metadata = metadata;
  scan->highlight = std::move(highlight);
  scan->origin = std::move(origin);
  scan->decoderOptions = intent.config.decoder;
  scan->layoutWidth = contentWidth(intent);
  scan->requestedAnchor = intent.anchor;
  scan->horizontal = intent.horizontal;
  scan->wrap = intent.config.wrap;
  if (previous && previous->layoutWidth == scan->layoutWidth && previous->wrap == scan->wrap) {
    scan->knownTotalRows = previous->done && previous->visualRow ? previous->visualRow : previous->knownTotalRows;
  }
  scan->decoder = DocumentDecoder(intent.config.decoder);
  scan->scalarCheckpoint.revision = metadata.revision;
  scan->clusterCheckpoint.revision = metadata.revision;
  scan->skipRows = intent.rowDelta > 0 ? static_cast<std::uint64_t>(intent.rowDelta) : 0;

  if (intent.tail && metadata.capabilities.seekable && metadata.byteExtent && *metadata.byteExtent) {
    scan->tail.emplace();
    scan->tail->height = documentProjectionViewport(intent.viewport, intent.config).height;
  }

  if (!intent.tail && !previous && intent.seed && intent.seed->revision == metadata.revision && intent.seed->decoder &&
      intent.seed->offset <= intent.anchor) {
    scan->decoder = DocumentDecoder::restore(*intent.seed->decoder);
    scan->offset = intent.seed->offset;
    scan->rowOffset = intent.seed->offset;
    scan->line = intent.seed->line;
    scan->lineKnown = intent.seed->lineKnown;
    scan->visualRow.reset();
    scan->regionalContextUnknown = intent.seed->regionalContextUnknown;
    scan->afterCR = intent.seed->afterCR;
    scan->scalarCheckpoint = *intent.seed;
    scan->resumeContinuation = intent.seed->continuedCluster;
  }
  if (previous) {
    scan->origin = previous->origin;
    scan->checkpoints = previous->checkpoints;
    scan->checkpointCount = previous->checkpointCount;
    scan->checkpointCursor = previous->checkpointCursor;
    auto target = intent.anchor;

    if (intent.tail) {
      // A byte distance cannot prove how many display rows remain. Restart before
      // a retained full screen with matching layout, or scan from the origin.
      const bool retainedScreen =
        previous->metadata.revision == metadata.revision &&
        previous->rows.size() >=
          static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).height) &&
        previous->layoutWidth == scan->layoutWidth && previous->wrap == scan->wrap &&
        previous->horizontal == intent.horizontal;

      target = retainedScreen ? previous->rows.front().offset : 0;
    }

    const DocumentLayoutCheckpoint *selected{};
    for (std::size_t index = 0; index < scan->checkpointCount; ++index) {
      const auto &candidate = scan->checkpoints[index];
      const bool retained =
        !scan->highlight || !scan->highlight->replay || candidate.offset >= scan->highlight->replay->begin;
      if (retained && candidate.revision == metadata.revision && candidate.offset < target && candidate.decoder &&
          (!selected || candidate.offset > selected->offset)) {
        selected = &candidate;
      }
    }
    if (selected && !scan->tail) {
      scan->decoder = DocumentDecoder::restore(*selected->decoder);
      scan->offset = selected->offset;
      scan->rowOffset = selected->offset;
      scan->line = selected->line;
      scan->lineKnown = selected->lineKnown;
      scan->visualRow.reset();
      scan->regionalContextUnknown = selected->regionalContextUnknown;
      scan->afterCR = selected->afterCR;
      scan->scalarCheckpoint = *selected;
      scan->resumeContinuation = selected->continuedCluster;
    }
  }
  const auto target = std::min(intent.anchor, metadata.byteExtent.value_or(intent.anchor));
  const bool buffered = scan->highlight && scan->highlight->replay && target >= scan->highlight->replay->begin &&
                        target <= scan->highlight->replay->end;
  scan->localPending = (metadata.capabilities.seekable || buffered) && !intent.tail && !intent.rowDelta &&
                       target > scan->offset && target - scan->offset > LOCAL_PRECONTEXT_BYTES;

  return scan;
}

bool readLocalProbe(DocumentScan &scan, ByteDocumentSource &source, const DocumentPrepareIntent &intent,
                    std::uint64_t base, std::uint64_t generation, std::size_t &work, std::stop_token stop,
                    DocumentReadBatch *batch) {
  if (scan.localProbeOffset != base) {
    scan.localProbeOffset = base;
    scan.localProbeSize = 0;
    scan.localProbeFinal = false;
  }

  while (scan.localProbeSize < scan.localProbe.size() && !scan.localProbeFinal) {
    if (stop.stop_requested()) {
      fail(SourceError::CANCELLED);
    }

    const auto count =
      std::min({source.maxPageBytes(), scan.localProbe.size() - scan.localProbeSize, intent.config.workBytes - work});

    if (!count) {
      return false;
    }

    auto page = readDocumentInput(source, {scan.metadata.revision, base + scan.localProbeSize, count, generation},
                                  scan.highlight.get(), stop, true, batch);

    if (!page) {
      if (page.error().code == SourceError::NO_PROGRESS) {
        scan.waiting = true;

        return false;
      }

      throw PreparationFailure{page.error()};
    }

    std::ranges::copy(page->bytes(), scan.localProbe.begin() + static_cast<std::ptrdiff_t>(scan.localProbeSize));
    scan.localProbeSize += page->bytes().size();
    work += page->bytes().size();
    scan.localProbeFinal = page->finalEnd();
  }

  return true;
}

void captureOrigin(DocumentScan &scan, const DocumentPrepareIntent &intent) {
  DocumentDecoder decoder(intent.config.decoder);
  const auto bytes = std::span(scan.localProbe).first(scan.localProbeSize);
  std::size_t consumed{};

  do {
    std::array<DecodedScalar, 1> output{};
    // Capture a real resolved boundary before EOF; BOM-only input may have none.
    const auto decoded = decoder.feed(bytes.subspan(consumed), consumed, false, output);
    consumed += decoded.inputConsumed;
    scan.origin = decoder.checkpoint();

    if (decoded.status == DocumentDecodeStatus::MALFORMED ||
        decoded.status == DocumentDecodeStatus::ENCODING_UNRESOLVED ||
        decoded.status == DocumentDecodeStatus::UNSUPPORTED_POLICY) {
      fail(SourceError::INVALID_REPLY);
    }

    if (!decoded.inputConsumed && !decoded.outputProduced) {
      break;
    }
  } while (!scan.origin && consumed < bytes.size());
}

std::uint8_t tailUnitWidth(DocumentEncoding encoding) noexcept {
  switch (encoding) {
  case DocumentEncoding::UTF16LE:
  case DocumentEncoding::UTF16BE:
    return 2;
  case DocumentEncoding::UTF32LE:
  case DocumentEncoding::UTF32BE:
    return 4;
  default:
    return 1;
  }
}

char32_t tailUnitValue(const DocumentTailSearch &tail, DocumentEncoding encoding, std::uint8_t width) noexcept {
  const bool bigEndian = encoding == DocumentEncoding::UTF16BE || encoding == DocumentEncoding::UTF32BE;
  char32_t value{};

  for (std::uint8_t index = 0; index < width; ++index) {
    const auto byte = bigEndian ? index : width - 1 - index;
    value = (value << 8) | std::to_integer<std::uint8_t>(tail.unit[byte]);
  }

  return value;
}

bool findTailBoundary(DocumentScan &scan, ByteDocumentSource &source, const DocumentPrepareIntent &intent,
                      std::uint64_t generation, std::size_t &work, std::stop_token stop, DocumentReadBatch *batch) {
  auto &tail = *scan.tail;
  const auto encoding = DocumentDecoder::restore(*scan.origin).encoding();
  const auto width = tailUnitWidth(encoding);

  while (tail.cursor && work < intent.config.workBytes) {
    if (stop.stop_requested()) {
      fail(SourceError::CANCELLED);
    }

    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(
      std::min({source.maxPageBytes(), tail.readLimit, intent.config.workBytes - work}), tail.cursor));
    auto page = readDocumentInput(source, {scan.metadata.revision, tail.cursor - count, count, generation},
                                  scan.highlight.get(), stop, true, batch);

    if (!page) {
      if (page.error().code == SourceError::NO_PROGRESS) {
        scan.waiting = true;

        return false;
      }

      throw PreparationFailure{page.error()};
    }

    const auto bytes = page->bytes();
    work += bytes.size();

    if (bytes.size() < count) {
      // A short reply contains the left prefix, not the right edge needed here.
      // Retry the same cursor with a geometrically smaller bound; charge discarded I/O.
      tail.readLimit = std::min(bytes.size(), std::max<std::size_t>(1, count / 2));

      continue;
    }

    for (auto index = bytes.size(); index > 0; --index) {
      tail.unit[width - 1 - tail.unitSize] = bytes[index - 1];
      ++tail.unitSize;
      --tail.cursor;

      if (tail.unitSize != width) {
        continue;
      }

      tail.unitSize = 0;
      const auto value = tailUnitValue(tail, encoding, width);
      const bool separator = value == U'\n' || value == U'\r';
      const bool joinedCr = value == U'\r' && tail.followingLf;

      if (separator && !joinedCr) {
        if (tail.terminal) {
          // The final separator terminates a row; it does not add a phantom row.
          tail.terminal = false;
        } else if (++tail.separators >= static_cast<std::size_t>(tail.height)) {
          tail.start = tail.cursor + width;
          tail.phase = DocumentTailPhase::RESTART;

          return true;
        }
      } else if (!separator) {
        tail.terminal = false;
      }

      tail.followingLf = value == U'\n';
    }
  }

  return tail.cursor == 0;
}

bool prepareTailStart(DocumentScan &scan, ByteDocumentSource &source, const DocumentPrepareIntent &intent,
                      std::uint64_t generation, std::size_t &work, std::stop_token stop, DocumentReadBatch *batch) {
  if (!scan.tail || scan.tail->phase == DocumentTailPhase::DECODE) {
    return true;
  }

  if (scan.tail->phase == DocumentTailPhase::ORIGIN) {
    if (!scan.origin) {
      if (!readLocalProbe(scan, source, intent, 0, generation, work, stop, batch)) {
        return false;
      }

      captureOrigin(scan, intent);
    }

    if (!scan.origin) {
      scan.tail->phase = DocumentTailPhase::DECODE;

      return true;
    }

    auto &tail = *scan.tail;
    const auto width = tailUnitWidth(DocumentDecoder::restore(*scan.origin).encoding());
    const auto extent = *scan.metadata.byteExtent;
    tail.cursor = extent - extent % width;
    tail.terminal = extent % width == 0;
    tail.readLimit = source.maxPageBytes();
    tail.phase = DocumentTailPhase::SEARCH;
  }

  if (scan.tail->phase == DocumentTailPhase::SEARCH) {
    if (!findTailBoundary(scan, source, intent, generation, work, stop, batch)) {
      return false;
    }

    if (scan.tail->phase != DocumentTailPhase::RESTART) {
      // Too few complete rows: retain the original decoder and exact origin line count.
      scan.tail->phase = DocumentTailPhase::DECODE;

      return true;
    }
  }

  const auto start = scan.tail->start;
  const auto base = start > LOCAL_LOOKBEHIND_BYTES ? start - LOCAL_LOOKBEHIND_BYTES : 0;

  if (!readLocalProbe(scan, source, intent, base, generation, work, stop, batch)) {
    return false;
  }

  const auto bytes = std::span(scan.localProbe).first(scan.localProbeSize);
  const auto proof = DocumentDecoder::localCheckpoint(*scan.origin, bytes, base, start, scan.localProbeFinal);

  if (proof.status != DocumentDecoderLocalStatus::READY || !proof.checkpoint || proof.restartByteOffset != start) {
    fail(SourceError::INVALID_REPLY);
  }

  scan.decoder = DocumentDecoder::restore(*proof.checkpoint);
  scan.offset = start;
  scan.rowOffset = start;
  scan.rowEnd = start;
  scan.lineKnown = false;
  if (start != scan.decoder.bomLength()) {
    scan.visualRow.reset();
  }
  scan.scalarCheckpoint = {scan.metadata.revision, proof.checkpoint, start, 1, false, false, false};
  // Keep the height proof while decoding: a waiting suffix may outlive a resize.
  scan.tail->phase = DocumentTailPhase::DECODE;

  return true;
}

bool prepareLocalStart(DocumentScan &scan, ByteDocumentSource &source, const DocumentPrepareIntent &intent,
                       std::uint64_t generation, std::size_t &work, std::stop_token stop, DocumentReadBatch *batch) {
  if (!scan.localPending) {
    return true;
  }

  const auto target = std::min(intent.anchor, scan.metadata.byteExtent.value_or(intent.anchor));
  const auto restartTarget = target - LOCAL_PRECONTEXT_BYTES;

  while (scan.localPending) {
    const auto base =
      scan.origin && restartTarget > LOCAL_LOOKBEHIND_BYTES ? restartTarget - LOCAL_LOOKBEHIND_BYTES : 0;

    if (!readLocalProbe(scan, source, intent, base, generation, work, stop, batch)) {
      return false;
    }

    if (!scan.origin) {
      captureOrigin(scan, intent);

      if (!scan.origin) {
        scan.localPending = false;

        return true;
      }

      continue;
    }

    const auto bytes = std::span(scan.localProbe).first(scan.localProbeSize);
    const auto proof = DocumentDecoder::localCheckpoint(*scan.origin, bytes, base, restartTarget, scan.localProbeFinal);

    if (proof.status != DocumentDecoderLocalStatus::READY || !proof.checkpoint) {
      fail(SourceError::INVALID_REPLY);
    }

    scan.decoder = DocumentDecoder::restore(*proof.checkpoint);
    scan.offset = proof.restartByteOffset;
    scan.rowOffset = scan.offset;
    scan.lineKnown = false;
    scan.visualRow.reset();
    scan.line = 1;
    scan.afterCR = false;
    scan.scalarCheckpoint = {scan.metadata.revision, proof.checkpoint, scan.offset, 1, false, false, false};
    scan.localStart = true;
    scan.regionalContextUnknown = true;
    scan.localPending = false;
    // A pathological cluster may need the existing explicit continuation policy.
    scan.resumeContinuation = true;
  }

  return true;
}

std::shared_ptr<const DocumentPreparedFrame> makeFrame(std::shared_ptr<ByteDocumentSource> source,
                                                       const DocumentPrepareIntent &intent, const DocumentScan &scan) {
  const auto amount = documentPreparationBytes(intent.viewport, intent.config,
                                               {.frame = true, .search = intent.searchSelection.has_value()});
  if (!amount) {
    fail(amount.error());
  }
  const auto reserved = *amount;
  auto credit = source->budget()->reserve({reserved, 0, 0, 0});
  if (!credit) {
    DocumentError error{credit.error(), {}, {}};
    error.budgetDemand = SourceBudgetUsage{reserved, 0, 0, 0};
    throw PreparationFailure{error};
  }

  auto frame = std::make_shared<DocumentPreparedFrame>();
  frame->credit = std::move(*credit);
  frame->viewport = intent.viewport;
  frame->columns = documentColumnLayout(intent.viewport, intent.config);
  frame->status.effectiveColumnCount = frame->columns.count;
  frame->status.rowsPerColumn = frame->columns.height;
  frame->status.visibleRowCapacity = frame->columns.capacity;
  frame->status.revision = scan.metadata.revision;
  frame->status.byteOffset = intent.anchor;
  frame->status.anchorBeyondExtent = scan.metadata.byteExtent && intent.anchor > *scan.metadata.byteExtent;
  frame->status.byteExtent = scan.metadata.byteExtent;
  frame->status.totalLines = scan.totalLines;
  frame->status.preparing = false;
  frame->status.waiting = scan.waiting;
  frame->status.finalEnd = scan.done;
  frame->status.fragmentedCluster = scan.fragmented;
  frame->rows.reserve(scan.rows.size() + 1);
  if (intent.config.lineNumbers) {
    frame->gutters.emplace(std::initializer_list<GraphemeText>{});
    frame->gutters->reserve(scan.rows.size() + 1);
    frame->gutterCells = DOCUMENT_GUTTER_CELLS;
  }
  frame->anchors.reserve(scan.rows.size() + 1);

  auto rows = scan.rows;
  if (scan.precedingRows && (!scan.done || frame->columns.count == 2)) {
    const bool exhaustedAdvance = scan.done && frame->columns.count == 2 && scan.precedingRows == rows.size();

    if (exhaustedAdvance) {
      // An unknown-length source may prove EOF only after a full spread. Keep
      // its original nonempty origin, without backfilling earlier duplicate rows.
      const auto containing = std::ranges::find_if(rows, [&](const DocumentPreparedRow &row) {
        return row.offset <= intent.anchor && (intent.anchor < row.end || row.offset == intent.anchor);
      });

      if (containing == rows.end()) {
        fail(SourceError::NO_PROGRESS);
      }

      rows.erase(rows.begin(), containing);
    } else {
      rows.erase(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(scan.precedingRows));
    }
  }
  if (scan.reached && !scan.skipRows && scan.rowTouched &&
      rows.size() < static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).height)) {
    rows.push_back({scan.rowOffset, scan.line, scan.row, scan.rowEnd});
  }
  if (intent.tail && frame->columns.count == 2 && scan.done && !rows.empty()) {
    const auto total = scan.visualRow ? scan.visualRow : scan.knownTotalRows;

    if (total && *total) {
      const auto capacity = static_cast<std::uint64_t>(frame->columns.capacity);
      const auto keep = *total % capacity ? *total % capacity : capacity;

      if (rows.size() > keep) {
        rows.erase(rows.begin(), rows.end() - static_cast<std::ptrdiff_t>(keep));
      }
    }
  }

  // Derive the published position from displayed rows, after excluding
  // predecessors that are still hidden while a provider is waiting.
  frame->status.visibleByteOffset = rows.empty() ? scan.rowOffset : rows.front().offset;
  frame->status.logicalLine = scan.anchorLine;
  if (scan.lineKnown && !rows.empty() && (intent.tail || intent.rowDelta || !scan.anchorLine)) {
    frame->status.logicalLine = rows.front().line;
  }
  if (intent.tail || intent.rowDelta) {
    frame->status.byteOffset = frame->status.visibleByteOffset;
  }

  // DONE has flushed decoder/cluster state; every retained text row must fit.
  // An empty logical row after the final separator adds no unseen content.
  frame->finalEndVisible =
    scan.done && !scan.waiting && !rows.empty() &&
    rows.size() <= static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).height);

  std::size_t renderedBytes{};
  for (const auto &row : std::span(rows).first(std::min(
         rows.size(), static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).height)))) {
    std::string rendered(0, '\0');
    if (intent.config.lineNumbers) {
      std::array<char, 32> number{};
      if (!scan.lineKnown) {
        std::snprintf(number.data(), number.size(), "      ?  ");
      } else if (row.line <= 9999999) {
        std::snprintf(number.data(), number.size(), "%7llu  ", static_cast<unsigned long long>(row.line));
      } else {
        std::snprintf(number.data(), number.size(), "      +  ");
      }
      rendered.assign(number.data());
    }
    renderedBytes += rendered.size() + row.bytes.size();
    if (renderedBytes > intent.config.maxFrameBytes) {
      fail(SourceError::PAGE_TOO_LARGE);
    }
    if (frame->gutters) {
      auto gutter = GraphemeText::from(
        rendered, intent.width,
        {DOCUMENT_GUTTER_CELLS, DOCUMENT_GUTTER_CELLS, DOCUMENT_GUTTER_CELLS, DOCUMENT_GUTTER_CELLS});
      if (!gutter) {
        fail(SourceError::PAGE_TOO_LARGE);
      }
      frame->gutters->push_back(std::move(*gutter));
    }
    auto text = GraphemeText::from(
      row.bytes, intent.width,
      {intent.config.maxFrameBytes + 32, DOCUMENT_CLUSTER_BYTES, intent.config.maxFrameBytes + 32,
       static_cast<std::size_t>(documentProjectionViewport(intent.viewport, intent.config).width) + 32});
    if (!text) {
      fail(SourceError::PAGE_TOO_LARGE);
    }
    frame->rows.push_back(std::move(*text));
    frame->anchors.push_back(row.offset);
    frame->visibleByteEnd = std::max(row.offset, row.end);
  }

  if (intent.config.codeSyntax)
    projectDocumentCodeMaps(*frame, scan);
  const auto search = projectDocumentSearch(*frame, scan);

  if (!search) {
    throw PreparationFailure{search.error()};
  }

  frame->status.language = intent.config.language;
  frame->status.syntax = intent.config.syntax;
  if (scan.highlight && intent.config.language != DocumentLanguage::PLAIN) {
    try {
      bool ready{};
      if (scan.highlight->started) {
        frame->text = projectDocumentHighlight(*frame, *scan.highlight, ready);
      }
      if (ready) {
        frame->status.syntaxAccuracy = DocumentSyntaxAccuracy::EXACT;
      } else if (scan.highlight->preview) {
        frame->text.reset();
        bool provisional{};
        auto projected = projectDocumentHighlight(*frame, *scan.highlight, provisional, true);
        if (provisional) {
          frame->text = std::move(projected);
          frame->status.syntaxAccuracy = DocumentSyntaxAccuracy::PREVIEW;
        } else {
          frame->text.reset();
        }
      } else {
        frame->text.reset();
      }
      frame->status.highlighting = ready ? DocumentSyntaxState::READY : scan.highlight->status;
      if (!ready && intent.config.syntax == DocumentSyntaxPolicy::PREVIEW && scan.highlight->preview &&
          scan.highlight->preview->failed) {
        frame->status.highlighting = DocumentSyntaxState::RESOURCE_LIMIT;
      }
      if (!ready &&
          (intent.config.syntax == DocumentSyntaxPolicy::PREVIEW ||
           (scan.highlight->attempt && scan.highlight->attempt->exhausted)) &&
          frame->status.highlighting == DocumentSyntaxState::PENDING) {
        frame->status.highlighting = DocumentSyntaxState::PREVIEW;
      }
      if (scan.highlight->failure) {
        frame->status.highlightErrorOffset = scan.highlight->failure->errorOffset;
      }
    } catch (const std::bad_alloc &) {
      // Syntax projection is optional; the already prepared text stays usable.
      frame->text.reset();
      frame->status.syntaxAccuracy = DocumentSyntaxAccuracy::NONE;
      frame->status.highlighting = DocumentSyntaxState::RESOURCE_LIMIT;
    }
  }

  std::array<char, 192> footer{};
  std::array<char, 32> progress{};

  if (const auto value = documentProgress(frame->status, frame->finalEndVisible && frame->visibleByteEnd == scan.offset,
                                          frame->visibleByteEnd)) {
    std::snprintf(progress.data(), progress.size(), "%u.%u%%", static_cast<unsigned>(*value / 10),
                  static_cast<unsigned>(*value % 10));
  } else {
    std::snprintf(progress.data(), progress.size(), "progress unknown");
  }

  std::snprintf(footer.data(), footer.size(), "%s%s%s%s", progress.data(), scan.waiting ? " | waiting" : "",
                scan.fragmented ? " | cluster continuation" : "",
                frame->status.syntaxAccuracy == DocumentSyntaxAccuracy::PREVIEW ? " ~" : "");
  auto caption = GraphemeText::from(footer.data(), intent.width);
  if (!caption) {
    fail(SourceError::INVALID_ARGUMENT);
  }
  frame->footer = std::make_unique<GraphemeText>(std::move(*caption));
  return frame;
}

void prepareTextQuantum(DocumentScan &scan, ByteDocumentSource &source, const DocumentPrepareIntent &intent,
                        std::uint64_t generation, std::stop_token stop, DocumentReadBatch *batch) {
  std::size_t work{};
  bool drain{};
  const bool tailReady = prepareTailStart(scan, source, intent, generation, work, stop, batch);
  const bool localReady = tailReady && prepareLocalStart(scan, source, intent, generation, work, stop, batch);

  while (localReady && !scan.done && !scan.waiting && (!enoughRows(scan, intent) || needsCrLfLookahead(scan, intent)) &&
         work < intent.config.workBytes) {
    if (stop.stop_requested()) {
      fail(SourceError::CANCELLED);
    }
    const auto remaining = std::numeric_limits<std::uint64_t>::max() - scan.offset;
    const auto requested = static_cast<std::size_t>(
      std::min<std::uint64_t>(std::min(source.maxPageBytes(), intent.config.workBytes - work), remaining));
    if (!requested) {
      fail(SourceError::POSITION_EXHAUSTED);
    }
    auto page = readDocumentInput(source, {scan.metadata.revision, scan.offset, requested, generation},
                                  scan.highlight.get(), stop, !scan.skipRows, batch);
    if (!page) {
      if (page.error().code == SourceError::NO_PROGRESS) {
        // Source222 classifies an empty non-final read as NO_PROGRESS.
        // The viewport waits for explicit refresh instead of treating it as EOF.
        scan.waiting = true;
        break;
      }
      throw PreparationFailure{page.error()};
    }
    auto input = page->bytes();
    work += input.size();
    if (input.empty() && !page->finalEnd()) {
      scan.waiting = true;
      break;
    }

    do {
      if (const auto consumed = consumeAsciiTail(scan, intent, input)) {
        input = input.subspan(consumed);

        continue;
      }

      const auto before = scan.scalarCheckpoint;
      std::array<DecodedScalar, 1> output{};
      const auto decoded = scan.decoder.feed(input, scan.offset, page->finalEnd(), output);
      scan.offset += decoded.inputConsumed;
      input = input.subspan(decoded.inputConsumed);
      drain = decoded.status == DocumentDecodeStatus::OUTPUT_FULL;

      if (decoded.status == DocumentDecodeStatus::MALFORMED ||
          decoded.status == DocumentDecodeStatus::ENCODING_UNRESOLVED ||
          decoded.status == DocumentDecodeStatus::INVALID_OFFSET ||
          decoded.status == DocumentDecodeStatus::UNSUPPORTED_POLICY) {
        fail(SourceError::INVALID_REPLY);
      }
      if (decoded.outputProduced) {
        if (scan.highlight && output[0].byteOffset >= scan.highlight->previewOriginalByteCutoff) {
          feedDocumentPreview(*scan.highlight, std::span(output).first(decoded.outputProduced));
        }
        addScalar(scan, intent, output[0], before);
        if (scan.highlight && scan.highlight->sequential) {
          scan.highlight->offset = scan.offset;
          feedDocumentHighlight(*scan.highlight, std::span(output).first(decoded.outputProduced));
        }
        if (auto checkpoint = scan.decoder.checkpoint()) {
          if (!scan.origin) {
            scan.origin = checkpoint;
          }
          scan.scalarCheckpoint = {scan.metadata.revision, checkpoint, scan.offset,    scan.line,
                                   scan.afterCR,           false,      scan.lineKnown, scan.regionalContextUnknown};
          if (output[0].scalar == U'\n' || output[0].scalar == U'\r') {
            saveCheckpoint(scan, scan.scalarCheckpoint);
          }
        }
      }
      if (decoded.status == DocumentDecodeStatus::DONE) {
        flushCluster(scan, intent);
        if (scan.highlight && scan.highlight->sequential) {
          scan.highlight->offset = scan.offset;
          feedDocumentHighlight(*scan.highlight, {}, true);
        }
        scan.totalLines = scan.lineKnown ? std::optional(scan.line) : std::nullopt;
        // A terminal separator ends the last row; it does not create a
        // new display row in a read-only viewer. Keep the empty document.
        if (scan.rowTouched || (scan.rows.empty() && scan.line == 1)) {
          finishRow(scan, intent, scan.offset);
        }
        scan.done = true;
        break;
      }
      // A final page may leave only the decoder's bounded empty-input drain.
      // Prove DONE now instead of requiring another scroll past a final LF.
      if (enoughRows(scan, intent) && !needsCrLfLookahead(scan, intent) &&
          !(input.empty() && page->finalEnd() && drain)) {
        break;
      }
      if (!decoded.inputConsumed && !decoded.outputProduced && !drain) {
        break;
      }
    } while (!input.empty() || drain);
  }
}

} // namespace

std::shared_ptr<const DocumentPreparation> prepareDocument(std::shared_ptr<ByteDocumentSource> source,
                                                           const DocumentPrepareIntent &intent,
                                                           std::shared_ptr<const DocumentScan> previous,
                                                           std::uint64_t generation, SourceCredit credit,
                                                           std::stop_token stop) {
  if (intent.kind == DocumentPreparationKind::HIGHLIGHT) {
    return prepareDocumentHighlight(std::move(source), intent, std::move(previous), generation, std::move(credit),
                                    stop);
  }
  if (intent.config.mode == DocumentViewMode::HEX) {
    return prepareHexDocument(std::move(source), intent, std::move(previous), generation, std::move(credit), stop);
  }
  if (previous && previous->hex) {
    previous.reset();
  }
  constexpr auto TAIL_JOB_SLICE = std::chrono::milliseconds(8);
  const bool batchTail =
    intent.managedTailBurst && intent.tail && intent.config.tailWorkTurns > 1 && source->capabilities().seekable;
  // Include initial inspection/staging in the soft slice. A blocking provider
  // quantum can exceed it; cancellation is still checked at each source page.
  const auto started = batchTail ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  auto result = std::make_shared<DocumentPreparation>();
  result->credit = std::move(credit);
  result->generation = generation;
  std::shared_ptr<DocumentScan> scan;
  bool provisionalBatch{};

  try {
    std::optional<DocumentReadBatch> batch;
    if ((intent.tail || intent.config.codeSyntax) && source->capabilities().seekable &&
        source->capabilities().readSessions) {
      auto opened = DocumentReadBatch::create(source, stop);
      if (!opened) {
        throw PreparationFailure{opened.error()};
      }
      // A session need not discover an unknown end. Preserve the provider's
      // explicit extent-discovery path instead of scanning its whole prefix.
      if (opened->metadata().byteExtent.has_value()) {
        batch.emplace(std::move(*opened));
        provisionalBatch = true;
      }
    }
    auto metadata = batch ? std::expected<DocumentMetadata, DocumentError>(batch->metadata())
                          : (intent.tail ? source->inspectEnd(stop) : source->inspect(stop));
    if (!metadata) {
      throw PreparationFailure{metadata.error()};
    }
    // Pin the old reservation before retaining any payload independently of its
    // geometry snapshot. Both stay alive until staging has completed or unwound.
    auto retainedReservation = previous ? previous->reservation : nullptr;
    auto origin = previous ? previous->origin : std::nullopt;
    auto highlight = previous ? previous->highlight : nullptr;
    if (highlight && (highlight->revision != metadata->revision ||
                      !sameDocumentDecoderOptions(highlight->decoderOptions, intent.config.decoder))) {
      highlight.reset();
      origin.reset();
    }
    if (previous && (previous->metadata.revision != metadata->revision ||
                     !sameDocumentDecoderOptions(previous->decoderOptions, intent.config.decoder))) {
      origin.reset();
    }
    if (intent.config.language == DocumentLanguage::PLAIN && metadata->capabilities.seekable) {
      highlight.reset();
    }
    if (previous && (previous->metadata.revision != metadata->revision ||
                     previous->layoutWidth != contentWidth(intent) || previous->wrap != intent.config.wrap ||
                     previous->decoderOptions.explicitEncoding != intent.config.decoder.explicitEncoding ||
                     previous->decoderOptions.hint != intent.config.decoder.hint ||
                     previous->decoderOptions.policy != intent.config.decoder.policy ||
                     previous->decoderOptions.workLimit != intent.config.decoder.workLimit ||
                     previous->decoderOptions.rejectNul != intent.config.decoder.rejectNul ||
                     previous->decoderOptions.recognizeBom != intent.config.decoder.recognizeBom)) {
      previous.reset();
    }
    constexpr std::size_t RESULT_ENVELOPE = 16 * 1024;
    auto reserved = result->credit.split({result->credit.usage().bytes - RESULT_ENVELOPE, 0, 0, 0});
    if (!reserved) {
      fail(reserved.error());
    }
    auto reservation = std::make_shared<SourceCredit>(std::move(*reserved));
    scan = initialScan(intent, *metadata, previous, std::move(highlight), std::move(origin));
    if (!intent.config.codeSyntax) {
      scan->codeMaps.clear();
      scan->codeMapsLimited = false;
    }
    stageDocumentSearch(*scan, intent);
    if (intent.config.language != DocumentLanguage::PLAIN ||
        (scan->highlight && scan->highlight->sequential && scan->highlight->replay)) {
      scan->highlight = stageDocumentHighlight(*scan, intent);
    } else {
      scan->highlight.reset();
    }
    scan->reservation = std::move(reservation);
    previous.reset();
    std::size_t turns{};
    do {
      if (stop.stop_requested()) {
        fail(SourceError::CANCELLED);
      }
      prepareTextQuantum(*scan, *source, intent, generation, stop, batch ? &*batch : nullptr);
      ++turns;

      // A complete horizontal window need not decode the remainder of its line.
      const bool horizontalReady = !intent.config.wrap && scan->reached && !scan->skipRows &&
                                   scan->column >= intent.horizontal + static_cast<std::uint64_t>(contentWidth(intent));
      result->continueWork = !scan->done && !scan->waiting &&
                             (!enoughRows(*scan, intent) || needsCrLfLookahead(*scan, intent)) && !horizontalReady;
      if (!result->continueWork || !batchTail || turns >= intent.config.tailWorkTurns ||
          std::chrono::steady_clock::now() - started >= TAIL_JOB_SLICE) {
        break;
      }
      // Keep the unpublished mutable scan and its one reservation. No UI owner,
      // credit handoff or new allocation envelope is needed between quanta.
    } while (true);
    // A retained continuation is evidence too. Validate the current path before
    // handing either a partial scan or a complete frame back to the UI owner.
    if (batch) {
      auto sealed = batch->seal(stop);
      if (!sealed) {
        throw PreparationFailure{sealed.error()};
      }
      batch.reset();
      provisionalBatch = false;
    }
    result->scan = scan;
    if (!result->continueWork) {
      if (scan->highlight) {
        feedDocumentPreview(*scan->highlight, {}, true);
      }
      result->frame = makeFrame(source, intent, *scan);
      result->syntax = result->frame->status.highlighting;
      result->syntaxAccuracy = result->frame->status.syntaxAccuracy;
      if (scan->highlight && !scan->highlight->sequential && intent.config.language != DocumentLanguage::PLAIN) {
        scan->highlight->plain = result->frame;
        scan->highlight->pending = false;
        result->continueWork = result->frame->status.highlighting == DocumentSyntaxState::PENDING;
      }
    }
  } catch (const PreparationFailure &failure) {
    if (provisionalBatch) {
      scan.reset();
    }
    if (failure.error.code == SourceError::NO_PROGRESS ||
        (failure.error.code == SourceError::WOULD_BLOCK && !failure.error.budgetDemand)) {
      if (scan) {
        scan->waiting = true;
      }
      result->scan = scan ? scan : previous;
      result->providerWaiting = true;
    } else {
      result->error = failure.error;
    }
  } catch (const std::bad_alloc &) {
    if (provisionalBatch) {
      scan.reset();
    }
    result->error = DocumentError{SourceError::NO_MEMORY, {}, {}};
  } catch (...) {
    if (provisionalBatch) {
      scan.reset();
    }
    result->error = DocumentError{SourceError::CALLBACK_FAILED, {}, {}};
  }
  if (!result->scan && scan) {
    // Keep accepted sequential input alive even when later projection allocation fails.
    result->scan = std::move(scan);
  }
  return result;
}
} // namespace portals::detail
