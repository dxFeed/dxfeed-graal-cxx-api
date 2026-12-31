// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include "document_view_code.hpp"
#include "document_view_highlight.hpp"
#include "document_view_search.hpp"
#include "scroll_controls_state.hpp"
#include <array>
#include <limits>
#include <portals/document_view.hpp>
#include <portals/style.hpp>

namespace portals::ui::detail {
struct SceneActivity;
}

namespace portals::detail {
inline constexpr std::int32_t DOCUMENT_GUTTER_CELLS = 9;
inline constexpr std::size_t DOCUMENT_PREPARATION_ENVELOPE = 64 * 1024;
inline constexpr std::size_t DOCUMENT_PREPARED_CELL_BYTES = 128;
// One raw-row object, shared ownership bookkeeping and checked allocator metadata.
inline constexpr std::size_t DOCUMENT_HEX_RAW_ROW_BYTES = 128;

inline std::expected<HexRowOptions, HexError> documentHexRowOptions(const DocumentHexOptions &options,
                                                                    std::size_t viewportWidth) noexcept {
  HexRowOptions selected{options.bytesPerRow, options.groupSize, options.uppercase, options.showAscii};
  const auto columns = hexRowWidth(selected);

  if (!columns) {
    return std::unexpected(columns.error());
  }
  if (!options.autoFit || *columns <= viewportWidth) {
    return selected;
  }

  // Width is monotonic in the slot count. Keep at least one slot when even it is clipped.
  std::size_t first = 1;
  auto last = selected.bytesPerRow;

  while (first < last) {
    const auto middle = first + (last - first + 1) / 2;
    auto candidate = selected;

    candidate.bytesPerRow = middle;
    if (*hexRowWidth(candidate) <= viewportWidth) {
      first = middle;
    } else {
      last = middle - 1;
    }
  }
  selected.bytesPerRow = first;
  return selected;
}

struct DocumentColumnLayout {
  std::uint8_t count{1};
  std::int32_t width{};
  std::int32_t height{};
  std::int32_t capacity{};
  std::int32_t gap{};
  bool operator==(const DocumentColumnLayout &) const noexcept = default;
};

inline DocumentColumnLayout documentColumnLayout(CellSize viewport, const DocumentViewConfig &config) noexcept {
  DocumentColumnLayout result{1, viewport.width, viewport.height, viewport.height, 0};
  const auto minimum = std::int64_t{2} * config.minColumnCells + config.columnGapCells;

  if (config.mode == DocumentViewMode::TEXT && config.columnCount == 2 && viewport.width >= minimum) {
    result.count = 2;
    result.gap = config.columnGapCells;
    result.width = (viewport.width - result.gap) / 2;
    result.capacity = viewport.height <= std::numeric_limits<std::int32_t>::max() / 2 ? viewport.height * 2 : 0;
  }

  return result;
}

inline CellSize documentProjectionViewport(CellSize viewport, const DocumentViewConfig &config) noexcept {
  const auto layout = documentColumnLayout(viewport, config);

  return {layout.width, layout.capacity};
}

struct DocumentPreparationStorage {
  std::size_t hexRows{};
  std::size_t textMaps{};
  std::size_t replayBytes{};
  bool frame{};
  bool preview{};
  bool suppressPreview{};
  bool search{};
};

// One calculator keeps job/frame admission and peak overlap consistent.
// Separate gutter text has its own vector/object/cluster capacity even when
// only a narrow clipped prefix is visible in the actual viewport.
inline std::expected<std::size_t, SourceError>
documentPreparationBytes(CellSize viewport, const DocumentViewConfig &config,
                         DocumentPreparationStorage storage = {}) noexcept {
  constexpr auto MAX = std::numeric_limits<std::size_t>::max();
  if (viewport.width <= 0 || viewport.height <= 0) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }
  const auto width = static_cast<std::size_t>(viewport.width);
  const auto physicalHeight = static_cast<std::size_t>(viewport.height);
  const auto projection = documentProjectionViewport(viewport, config);

  if (projection.height <= 0) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  const auto height = static_cast<std::size_t>(projection.height);
  const auto mapWidth = static_cast<std::size_t>(projection.width);
  if (width > MAX / physicalHeight || width * physicalHeight > config.maxFrameCells) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }
  auto bytes = DOCUMENT_PREPARATION_ENVELOPE;
  const auto include = [&](std::size_t count, std::size_t unit) {
    if (count > (MAX - bytes) / unit) {
      return false;
    }
    bytes += count * unit;
    return true;
  };
  auto preparedCells = width * physicalHeight;
  if (config.mode == DocumentViewMode::HEX) {
    const auto options = documentHexRowOptions(config.hex, width);
    if (!options) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }
    const auto columns = hexRowWidth(*options);

    // HEX retains clipped row strings/maps/runs, not the blank remainder of the UI surface.
    // Horizontal clipping can only reduce this bound; the full formatter scratch is separate.
    preparedCells = std::min(width, *columns) * height;
    if (!include(*columns, 2) || !include(options->bytesPerRow, sizeof(HexByteCell) + sizeof(std::byte)) ||
        !include(height, options->bytesPerRow + DOCUMENT_HEX_RAW_ROW_BYTES) ||
        !include(height, sizeof(std::shared_ptr<const void>)) ||
        !include(storage.hexRows, sizeof(std::shared_ptr<const void>)) ||
        !include(preparedCells, DOCUMENT_PREPARED_CELL_BYTES)) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }
  }
  constexpr auto GUTTER_ROW_BYTES = sizeof(GraphemeText) + DOCUMENT_GUTTER_CELLS * DOCUMENT_PREPARED_CELL_BYTES;
  // Original-byte endpoints live in the retained scan and its frame copy.
  if (!include(config.maxFrameBytes, 4) || !include(preparedCells, DOCUMENT_PREPARED_CELL_BYTES) ||
      !include(height, sizeof(std::uint64_t) * 2) ||
      (config.mode == DocumentViewMode::TEXT && config.lineNumbers && !include(height, GUTTER_ROW_BYTES))) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }
  if (config.mode == DocumentViewMode::TEXT && (config.language != DocumentLanguage::PLAIN || storage.replayBytes)) {
    if (storage.frame) {
      if (config.language != DocumentLanguage::PLAIN && (!include(preparedCells, sizeof(DocumentTextRun)) ||
                                                         !include(height, sizeof(std::vector<DocumentTextRun>)))) {
        return std::unexpected(SourceError::PAGE_TOO_LARGE);
      }
    } else {
      if (height == MAX || mapWidth > MAX / (height + 1) || !include(1, sizeof(DocumentHighlightScan)) ||
          !include(std::max(storage.textMaps, mapWidth * (height + 1)), sizeof(DocumentTextMap)) ||
          (!storage.suppressPreview && (storage.preview || config.syntax != DocumentSyntaxPolicy::EXACT) &&
           (!include(1, sizeof(DocumentHighlightPreview)) ||
            !include(std::max(storage.textMaps, mapWidth * (height + 1)), sizeof(DocumentTextMap)))) ||
          ((storage.textMaps || storage.replayBytes) &&
           !include(std::max(storage.textMaps, mapWidth * (height + 1)), sizeof(DocumentTextMap))) ||
          (storage.replayBytes && !include(storage.replayBytes, 2))) {
        return std::unexpected(SourceError::PAGE_TOO_LARGE);
      }
    }
  }
  if (config.mode == DocumentViewMode::TEXT && config.codeSyntax) {
    const auto maps = documentCodeMapCapacity(viewport, config);
    const auto factor = storage.frame ? 1 : DOCUMENT_CODE_MAP_STAGING_FACTOR;
    if (!maps || !include(*maps, sizeof(DocumentCodeMap) * factor))
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }
  if (storage.search) {
    // Worker maps retain at most one screen plus its pending row. The published
    // overlay owns an independent subcredit and at most one run per visible cell.
    if (!include(1, DOCUMENT_SEARCH_FRAME_BYTES) || !include(preparedCells, sizeof(DocumentSearchRun)) ||
        (!storage.frame && (height == MAX || mapWidth > MAX / (height + 1) ||
                            !include(1, sizeof(DocumentSearchScan) + DOCUMENT_SEARCH_OWNER_BYTES) ||
                            !include(mapWidth * (height + 1), sizeof(DocumentSearchMap))))) {
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    }
  }
  return bytes;
}

inline constexpr std::size_t DOCUMENT_CHECKPOINTS = 256;
inline constexpr std::size_t DOCUMENT_CLUSTER_BYTES = 4096;
inline constexpr std::size_t DOCUMENT_CLUSTER_SCALARS = 512;

struct DocumentLayoutCheckpoint {
  DocumentRevision revision;
  std::optional<DocumentDecoderCheckpoint> decoder;
  std::uint64_t offset{};
  std::uint64_t line{1};
  bool afterCR{};
  bool continuedCluster{};
  bool lineKnown{true};
  bool regionalContextUnknown{};
};

struct DocumentPreparedRow {
  std::uint64_t offset{};
  std::uint64_t line{1};
  std::string bytes = std::string(0, '\0');
  std::uint64_t end{};
};

enum class DocumentTailPhase {
  ORIGIN,
  SEARCH,
  RESTART,
  DECODE
};

struct DocumentTailSearch {
  DocumentTailPhase phase{DocumentTailPhase::ORIGIN};
  std::int32_t height{};
  std::uint64_t cursor{};
  std::uint64_t start{};
  std::size_t separators{};
  std::size_t readLimit{};
  std::array<std::byte, 4> unit{};
  std::uint8_t unitSize{};
  bool terminal{true};
  bool followingLf{};
};

enum class DocumentHexRole : std::uint8_t {
  BODY,
  GUTTER,
  ZERO,
  PRINTABLE,
  CONTROL,
  HIGH_BYTE
};

struct DocumentHexRawRow {
  SourceCredit credit; // Raw storage is destroyed before returning its independent subcredit.
  std::uint64_t offset{};
  std::vector<std::byte> bytes = std::vector<std::byte>(0);
};

struct DocumentHexRoleRow {
  ~DocumentHexRoleRow() = default; // Preserve fallible copies when MSVC debug vectors grow.
  std::vector<DocumentHexRole> columns = std::vector<DocumentHexRole>(0);
};

// Allocated only for an actual HEX worker; TEXT does not allocate row scratch or maps.
struct DocumentHexScan {
  DocumentHexOptions options;
  std::size_t bytesPerRow{};
  std::int32_t height{};
  std::uint64_t first{};
  std::vector<std::byte> pending = std::vector<std::byte>(0);
  std::vector<DocumentHexRoleRow> roles = std::vector<DocumentHexRoleRow>(0);
  std::vector<std::shared_ptr<const DocumentHexRawRow>> rawRows =
    std::vector<std::shared_ptr<const DocumentHexRawRow>>(0);
  bool tailUnknown{};
};

struct DocumentHexRun {
  std::int32_t column{};
  DocumentHexRole role{};
  GraphemeText text;
};

struct DocumentHexFrame {
  std::vector<std::vector<DocumentHexRun>> rows = std::vector<std::vector<DocumentHexRun>>(0);
  std::size_t columns{};
};

// Only a worker mutates a new copy. Published snapshots are never modified again.
struct DocumentScan {
  std::shared_ptr<const SourceCredit> reservation; // Outlives every copied/published scanner allocation.
  DocumentMetadata metadata;
  std::shared_ptr<DocumentHexScan> hex;
  std::shared_ptr<DocumentHighlightScan> highlight;
  std::shared_ptr<DocumentSearchScan> search;
  std::vector<DocumentCodeMap> codeMaps;
  bool codeMapsLimited{};
  DocumentDecoderOptions decoderOptions;
  std::int32_t layoutWidth{};
  std::uint64_t requestedAnchor{};
  std::optional<std::uint64_t> visualRow{0};
  std::optional<std::uint64_t> knownTotalRows;
  std::uint64_t horizontal{};
  bool wrap{};
  DocumentDecoder decoder;
  // The real original-prefix proof is revision/configuration qualified by this scan.
  // It survives eviction of layout checkpoints; fixed probes never retain source pages.
  std::optional<DocumentDecoderCheckpoint> origin;
  std::array<std::byte, DocumentDecoder::LOCAL_WINDOW_BYTES> localProbe{};
  std::size_t localProbeSize{};
  std::uint64_t localProbeOffset{};
  bool localProbeFinal{};
  bool localPending{};
  std::optional<DocumentTailSearch> tail;
  bool localStart{};
  bool regionalContextUnknown{};
  bool lineKnown{true};
  std::uint64_t offset{};
  std::uint64_t line{1};
  std::uint64_t column{};
  std::uint64_t rowOffset{};
  std::uint64_t rowEnd{};
  std::uint64_t clusterOffset{};
  std::uint64_t clusterEnd{};
  DocumentLayoutCheckpoint clusterCheckpoint;
  DocumentLayoutCheckpoint scalarCheckpoint;
  std::array<DocumentLayoutCheckpoint, DOCUMENT_CHECKPOINTS> checkpoints{};
  std::size_t checkpointCount{};
  std::size_t checkpointCursor{};
  std::array<char, DOCUMENT_CLUSTER_BYTES> cluster{};
  std::size_t clusterBytes{};
  std::size_t clusterScalars{};
  std::int32_t previousScalar{};
  std::int32_t graphemeState{};
  bool havePrevious{};
  bool resumeContinuation{};
  bool afterCR{};
  bool rowTouched{};
  std::uint64_t skipRows{};
  std::size_t precedingRows{};
  std::optional<std::uint64_t> anchorLine;
  std::optional<std::uint64_t> totalLines;
  bool reached{};
  bool done{};
  bool waiting{};
  bool fragmented{};
  std::size_t payload{};
  std::string row = std::string(0, '\0');
  std::vector<DocumentPreparedRow> rows = std::vector<DocumentPreparedRow>(0);
};

struct DocumentPreparedFrame {
  SourceCredit credit; // Declared first: payload is destroyed before returning credit.
  DocumentViewStatus status;
  std::vector<GraphemeText> rows = std::vector<GraphemeText>(std::initializer_list<GraphemeText>{});
  std::optional<std::vector<GraphemeText>> gutters;
  std::int32_t gutterCells{};
  std::unique_ptr<DocumentHexFrame> hex;
  std::unique_ptr<const DocumentTextFrame> text;
  std::vector<DocumentCodeMap> codeMaps;
  DocumentEncoding codeEncoding{DocumentEncoding::UNRESOLVED};
  bool codeMapsLimited{};
  std::shared_ptr<const DocumentSearchFrame> search;
  std::vector<std::uint64_t> anchors = std::vector<std::uint64_t>(0);
  std::unique_ptr<GraphemeText> footer;
  CellSize viewport;
  DocumentColumnLayout columns;
  bool finalEndVisible{};
  std::uint64_t visibleByteEnd{};
};

inline std::optional<std::uint16_t> documentProgress(const DocumentViewStatus &status, bool finalByteVisible,
                                                     std::uint64_t visibleByteEnd) noexcept {
  constexpr std::uint64_t FULL = 1000;

  if (finalByteVisible && !status.waiting && !status.error) {
    return static_cast<std::uint16_t>(FULL);
  }
  if (!status.byteExtent || !*status.byteExtent) {
    return std::nullopt;
  }

  const auto value = scrollMultiplyDivide(std::min(visibleByteEnd, *status.byteExtent), FULL, *status.byteExtent);
  return static_cast<std::uint16_t>(std::min(value.quotient, FULL - 1));
}

// The bar measures window position, independently of lower-edge read coverage.
// Variable row lengths make this local page-span projection approximate.
inline std::uint64_t documentScrollByteRange(const DocumentPreparedFrame &frame) noexcept {
  const auto extent = frame.status.byteExtent.value_or(0);
  const auto first = std::min(frame.status.visibleByteOffset, extent);
  const auto last = std::clamp(frame.visibleByteEnd, first, extent);
  return extent - (last - first);
}

struct DocumentErrorCaption {
  SourceCredit credit; // Declared first: text is destroyed before its reservation.
  std::shared_ptr<SourceBudget> ownerBudget;
  GraphemeText text;
};

struct DocumentExportPresentation {
  std::shared_ptr<ui::detail::SceneActivity> activity;
};

struct DocumentViewState {
  WidthPolicy width;
  DocumentViewConfig config;
  std::shared_ptr<const DocumentPreparedFrame> frame;
  std::shared_ptr<ui::detail::SceneActivity> activity;
  std::shared_ptr<ui::detail::SceneActivity> codeActivity;
  DocumentCodeStatus code;
  // Once published, keep the borrowed caption alive across source replacement.
  std::unique_ptr<DocumentErrorCaption> errorCaption;
  std::shared_ptr<ByteDocumentSource> source;
  std::unique_ptr<DocumentSearchPresentation> search;
  std::unique_ptr<DocumentExportPresentation> exporting;
  StyleRoleRegistration roles;
  DocumentViewStatus status;
  std::uint64_t anchor{};
  std::uint64_t horizontal{};
  std::uint64_t serial{};
  std::uint64_t sourceRefreshSerial{};
  std::int64_t rowDelta{};
  bool tail{};
  bool refresh{true};
  std::optional<ScrollBarPolicy> textHorizontalPolicy;
};

struct DocumentViewAccess {
  static DocumentViewState &state(DocumentView &widget) noexcept {
    return *widget.document_;
  }

  static const DocumentViewState &state(const DocumentView &widget) noexcept {
    return *widget.document_;
  }

  static std::shared_ptr<DocumentViewState> shared(const DocumentView &widget) noexcept {
    return widget.document_;
  }
};

enum class DocumentPreparationKind {
  LAYOUT,
  HIGHLIGHT
};

struct DocumentPrepareIntent {
  DocumentViewConfig config;
  WidthPolicy width;
  CellSize viewport;
  std::uint64_t anchor{};
  std::uint64_t horizontal{};
  std::int64_t rowDelta{};
  bool tail{};
  bool resume{};
  std::optional<DocumentLayoutCheckpoint> seed;
  std::size_t retainedHexRows{};
  std::size_t replayBytes{};
  std::size_t retainedTextMaps{};
  bool retainPreview{};
  DocumentPreparationKind kind{DocumentPreparationKind::LAYOUT};
  bool suppressPreview{};
  std::optional<DocumentSearchSelection> searchSelection;
  bool searchReflow{};
  bool managedTailBurst{}; // Only the managed job may batch unpublished tail preparation quanta.
};

struct DocumentPreparation {
  SourceCredit credit;
  std::shared_ptr<const DocumentScan> scan;
  std::shared_ptr<const DocumentPreparedFrame> frame;
  std::optional<DocumentError> error;
  std::uint64_t generation{};
  bool continueWork{};
  bool providerWaiting{};
  DocumentPreparationKind kind{DocumentPreparationKind::LAYOUT};
  DocumentSyntaxState syntax{DocumentSyntaxState::DISABLED};
  DocumentSyntaxAccuracy syntaxAccuracy{DocumentSyntaxAccuracy::NONE};
  std::optional<std::uint64_t> syntaxErrorOffset;
  std::shared_ptr<const DocumentPreparedFrame> baseFrame;
};

/** @brief Preserve an ordered head through an explicit UI-thread refresh.
 * @param state Attached view whose serial already identifies the new refresh.
 * @param previousSerial Serial immediately before this refresh; an earlier seek supersedes intent.
 */
void refreshDocumentRelative(DocumentViewState &state, std::uint64_t previousSerial) noexcept;

ScrollAreaOptions documentScrollOptions();
std::shared_ptr<const DocumentPreparation> prepareHexDocument(std::shared_ptr<ByteDocumentSource> source,
                                                              const DocumentPrepareIntent &intent,
                                                              std::shared_ptr<const DocumentScan> previous,
                                                              std::uint64_t generation, SourceCredit credit,
                                                              std::stop_token stop);

std::shared_ptr<const DocumentPreparation> prepareDocumentHighlight(std::shared_ptr<ByteDocumentSource> source,
                                                                    const DocumentPrepareIntent &intent,
                                                                    std::shared_ptr<const DocumentScan> previous,
                                                                    std::uint64_t generation, SourceCredit credit,
                                                                    std::stop_token stop);

// Run only on a worker. All capacity is precharged by the job before calling.
std::shared_ptr<const DocumentPreparation> prepareDocument(std::shared_ptr<ByteDocumentSource> source,
                                                           const DocumentPrepareIntent &intent,
                                                           std::shared_ptr<const DocumentScan> previous,
                                                           std::uint64_t generation, SourceCredit credit,
                                                           std::stop_token stop);
} // namespace portals::detail
