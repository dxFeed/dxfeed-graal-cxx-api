// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/document_source.hpp>
#include <portals/model_position.hpp>
#include <portals/raster.hpp>
#include <portals/style.hpp>
#include <portals/text_hyphenation.hpp>

#include <array>
#include <condition_variable>
#include <optional>
#include <string_view>
#include <variant>

namespace portals {
/** @brief Original UTF-8 byte mark in one stable logical text block. */
struct MixedTextPosition {
  RowId block;                ///< Logical block identity, independent of screen rows.
  std::uint64_t byteOffset{}; ///< Original block-relative byte mark; projection validates grapheme boundaries.
  bool operator==(const MixedTextPosition &) const noexcept = default; ///< @return Value equality.
};

/** @brief Logical position in a block image, independent of its displayed size. */
struct MixedImagePosition {
  RowId block;                                      ///< Stable logical image block.
  std::uint32_t fraction{};                         ///< Vertical fraction from zero through IMAGE_END, inclusive.
  static constexpr std::uint32_t IMAGE_END = 65536; ///< Exact bottom boundary.
  bool operator==(const MixedImagePosition &) const noexcept = default; ///< @return Value equality.
};

/** @brief Metadata-only typed bookmark; retains no source, slice, text or pixels. */
struct MixedAnchor {
  ModelResource resource;                                        ///< Compatible logical namespace and lineage.
  std::uint64_t revision{};                                      ///< Positive original data revision.
  std::variant<MixedTextPosition, MixedImagePosition> position;  ///< Typed logical position.
  bool operator==(const MixedAnchor &) const noexcept = default; ///< @return Value equality.
};

/** @brief Owning style/link metadata over one raw text fragment's byte interval. */
struct MixedTextSpan {
  std::size_t begin{};             ///< Inclusive fragment-relative original byte offset.
  std::size_t end{};               ///< Exclusive byte offset, greater than begin.
  CellStyle style;                 ///< Complete style replacing the fragment base style.
  std::optional<MixedAnchor> link; ///< Optional typed reveal target; no URI or external owner.
};

/** @brief Paragraph wrapping without changing source byte coordinates. */
enum class MixedParagraphWrap {
  GRAPHEME,    ///< Existing safe hard wrapping.
  WORD,        ///< Trim row-edge ASCII spaces and prefer complete words.
  PREFORMATTED ///< Preserve LF/spaces and expand TAB at authored logical stops.
};

/** @brief Horizontal placement within a paragraph's inset content area. */
enum class MixedParagraphAlignment {
  LEFT,   ///< Align to the paragraph's left inset.
  CENTER, ///< Center within the paragraph's content width.
  RIGHT,  ///< Align to the paragraph's right inset.
  JUSTIFY ///< Stretch interior gaps on nonfinal WORD rows; otherwise align left.
};

/** @brief Explicit policy for source style boundaries inside one extended grapheme. */
enum class MixedSpanPolicy {
  STRICT_BOUNDARIES, ///< Reject interior style/span boundaries.
  CLUSTER_FIRST      ///< Apply the first scalar's style/link to the complete grapheme; anchors remain strict.
};

/** @brief Scalar visible-column identity from one committed table row; retains no source owner. */
struct MixedTableWindow {
  RowId block;                  ///< Canonical source table-row block.
  std::uint64_t firstColumn{};  ///< Zero-based first visible column.
  std::uint64_t totalColumns{}; ///< All available columns, including hidden windows.
  std::uint8_t cellCount{};     ///< Visible consecutive columns.
  bool operator==(const MixedTableWindow &) const noexcept = default; ///< @return Exact window equality.
};

/** @brief One provider-qualified semantic cell restart in an original table row.
 * The cursor starts exactly at begin in the same canonical row namespace/revision.
 * Unlike an arbitrary bookmark, the cell start proves a new grapheme, word and tab
 * context. Reads retain the original block and offsets, and must not emit a table
 * descriptor again or claim blockEnd at end unless end is the actual row end.
 */
struct MixedTableCell {
  std::uint64_t begin{}; ///< Inclusive canonical row byte boundary.
  std::uint64_t end{};   ///< Exclusive canonical row byte boundary; empty cells are permitted.
  SourceCursor start;    ///< Provider-qualified raw stream cursor at begin; ignored for an empty cell.
  MixedParagraphAlignment alignment{MixedParagraphAlignment::LEFT}; ///< Authored horizontal cell alignment.
  std::uint32_t preferredCells{8}; ///< Positive preferred width; projection may narrow it to fit.
  bool operator==(const MixedTableCell &) const noexcept = default; ///< @return Exact descriptor equality.
};

/** @brief Bounded visible column window of a semantic table row.
 * A descriptor is published as empty text at byte zero with blockEnd=true and no
 * spans. sourceBytes declares its original canonical extent; it is not an empty
 * source paragraph. Raw cell cursors read canonical bytes through the same source.
 * All retained metadata is inline and charged with the enclosing source page.
 */
struct MixedTableRow {
  static constexpr std::size_t MAX_VISIBLE_CELLS = 16; ///< Maximum simultaneously decoded columns, never total columns.
  std::uint64_t sourceBytes{};                         ///< Full canonical row extent, including nonrendered separators.
  std::uint64_t totalColumns{};                        ///< Total columns available through provider-selected windows.
  std::uint64_t firstColumn{};                         ///< Zero-based first represented column.
  std::uint8_t cellCount{};                            ///< Positive used prefix of cells.
  bool header{};                                       ///< Emit a display-only header divider after this row.
  std::array<MixedTableCell, MAX_VISIBLE_CELLS> cells; ///< Ordered canonical cell ranges in this column window.
  SourceCursor nextRowCursor;             ///< Continuation after this complete row, independent of raw cell reads.
  SourceEdge edgeAfter{SourceEdge::MORE}; ///< Edge proven immediately after the descriptor row.
  bool operator==(const MixedTableRow &) const noexcept = default; ///< @return Exact descriptor equality.
};

/** @brief Owning structural hints copied into each structured source page arena.
 * Ordinary paragraphs omit this record. Geometry and decoration never change canonical bytes.
 */
struct MixedParagraphStructure {
  static constexpr std::size_t MAX_QUOTE_DEPTH = 256;        ///< Maximum represented quote nesting.
  std::array<std::uint32_t, MAX_QUOTE_DEPTH> quoteIndents{}; ///< List-only inset before each quote level.
  std::uint32_t firstLineMarkerOffset{};                     ///< Marker start in the combined quote/list gutter.
  std::uint32_t quoteDepth{};             ///< Display-only quote bars, clamped to leave readable content cells.
  std::uint32_t contentIndent{};          ///< Fixed-cell content inset after quote bars; clamped at narrow widths.
  std::array<char, 32> firstLineMarker{}; ///< Owning printable ASCII list marker, never part of source bytes.
  std::uint8_t markerBytes{};             ///< Used prefix of firstLineMarker; must fit contentIndent and the array.
  std::optional<MixedTableRow> table;     ///< Semantic table descriptor; absent for ordinary or raw-cell text.
  bool markSoftWrap{};                    ///< Reserve a two-cell gutter and mark only PREFORMATTED soft continuations.
  bool operator==(const MixedParagraphStructure &) const noexcept = default; ///< @return Exact structural equality.
};

/** @brief Owning paragraph geometry, copied without allocating or laying out source text.
 * Insets are finite fractions of viewport width, clamped to[-1,1] before nearest-integer rounding.
 * Negative left/right requests become zero; firstLineIndent may produce a hanging indent.
 * Spacing is a nominal finite row count, clamped by the source's configured spacing limit.
 */
struct MixedParagraphFormat {
  MixedParagraphWrap wrap{MixedParagraphWrap::GRAPHEME}; ///< Existing default; opt into word/preformatted behavior.
  MixedParagraphAlignment alignment{MixedParagraphAlignment::LEFT}; ///< Placement or nonfinal WORD justification.
  MixedSpanPolicy spanPolicy{MixedSpanPolicy::STRICT_BOUNDARIES};   ///< Grapheme style-boundary policy.
  double leftInset{};                                               ///< Relative block inset from the left edge.
  double rightInset{};                                              ///< Relative block inset from the right edge.
  double firstLineIndent{};    ///< Additional relative first-row inset, including negative hanging requests.
  double spaceBefore{};        ///< Requested blank rows before the paragraph.
  double spaceAfter{};         ///< Requested blank rows after the paragraph.
  std::uint32_t tabColumns{4}; ///< Positive int32-compatible authored tab stop for PREFORMATTED.
  /** @brief Optional fill across each content row, including blank lines and horizontal insets.
   * The focus gutter and structural spacing rows are excluded. Absent retains the viewport background.
   * This value, like the rest of the paragraph format, must match across every fragment of a block.
   */
  std::optional<RgbColor> rowBackground;
  TextHyphenationLanguage hyphenation{TextHyphenationLanguage::NONE};     ///< Optional WORD-only discretionary breaks.
  bool operator==(const MixedParagraphFormat &) const noexcept = default; ///< @return Compare every format field.
};

/** @brief Borrow of immutable source bytes valid through the enclosing owning slice.
 * Fragments may split UTF-8 scalars/graphemes. They are not laid-out rows. A projector must
 * preserve decoder/grapheme carry across successive fragments of the same logical block.
 */
struct MixedTextFragment {
  RowId block;                          ///< Stable paragraph identity, not a fragment ordinal.
  std::uint64_t offset{};               ///< Original block-relative first byte.
  std::string_view bytes;               ///< Arena-owned raw UTF-8 bytes.
  std::span<const MixedTextSpan> spans; ///< Arena-owned ordered, nonoverlapping byte ranges.
  CellStyle style;                      ///< Base complete style for otherwise unstyled bytes.
  bool blockEnd{};                      ///< Definitive logical end immediately after these bytes.
  MixedParagraphFormat format{};        ///< Fixed for every fragment of the logical block, including its empty end.
  const MixedParagraphStructure *structure{}; ///< Slice-arena borrow; valid through the owning source slice.
};

/** @brief Immutable image owner published as one logical block. */
struct MixedImageFragment {
  RowId block;       ///< Stable image block identity.
  RasterImage image; ///< Full underlying storage remains charged, including when cropped later.
  std::optional<RgbColor> transparent_color{}; ///< Exact source RGB key, preserved through projection.
};

/** @brief One raw source fragment, not a child widget or a rendered screen row. */
using MixedFragment = std::variant<MixedTextFragment, MixedImageFragment>;

/** @brief Fixed source-page limits; none imposes a logical paragraph or document length. */
struct MixedDocumentOptions {
  std::size_t pageBytes{256 * 1024};        ///< Entire fixed page capacity including accounting metadata.
  std::size_t maxFragments{64};             ///< Maximum fragments admitted by one provider callback.
  std::size_t maxTextBytes{64 * 1024};      ///< Total copied raw bytes in one page.
  std::size_t maxSpans{256};                ///< Total copied style/link records in one page.
  std::size_t envelopeBytes{4096};          ///< Source and each live work/control-object allowance.
  std::uint32_t maxParagraphSpacingRows{2}; ///< Maximum before/after blank rows; zero hides spacing.
};

/** @brief Immutable bounded worker read command. */
struct MixedReadCommand {
  DocumentRevision revision;  ///< Exact source namespace and positive data revision.
  SourceAnchor start;         ///< ENTRY or provider-validated CURSOR.
  std::size_t maxFragments{}; ///< Positive append count cap, never total source extent.
  std::size_t maxTextBytes{}; ///< Positive copied-text capacity.
  std::size_t maxSpans{};     ///< Positive copied-span capacity.
};

/** @brief Explicit continuation; short pages alone never imply end. */
struct MixedReadResult {
  SourceCursor next;                 ///< Exact provider continuation in the command namespace.
  SourceEdge edge{SourceEdge::MORE}; ///< MORE, temporary tail, or definitive end.
};

/** @brief Provider proof of immediate adjacency and the actual final block at one exact revision.
 * Starts use text byte zero or image fraction zero. Absence of previous proves the first block.
 * Hints may cross text/image kinds and retain no provider or source storage. When the last block
 * is the resolved block, its start must use the resolved anchor's actual text/image kind.
 */
struct MixedBlockContext {
  std::optional<MixedAnchor> previousBlockStart; ///< Immediate predecessor, or proven document origin.
  MixedAnchor lastBlockStart;                    ///< Actual final block in the same source namespace and revision.
};

/** @brief A provider proof that one typed target exists at the requested revision. */
struct MixedAnchorResolution {
  MixedAnchor anchor;  ///< Validated/remapped logical mark in the exact target revision.
  SourceCursor cursor; ///< For text, the block's byte-zero entry; for images, its block entry. No ordinal guess.
  std::optional<MixedBlockContext> context{}; ///< Absent means adjacency/tail hints are unsupported.
};

namespace detail {
struct MixedSliceData;
}

/** @brief One worker-only bounded sink; no mutable storage or allocator escapes to a provider.
 * A failed append poisons the complete page. Ignoring an error cannot publish a partial page.
 */
class MixedSliceBuilder {
public:
  /** @param block Stable text block ID. @param offset Original block byte offset.
   * @param bytes Borrowed raw bytes copied before success. @param blockEnd Definitive block end.
   * @param spans Ordered nonoverlapping fragment-relative styles/links, copied before success.
   * @param style Complete base style.
   * @param format Fixed paragraph policy; invalid values poison the page before any copying.
   * @return Success or a sticky validation/capacity/allocation error. Text can continue on another page.
   */
  std::expected<void, SourceError> text(RowId block, std::uint64_t offset, std::string_view bytes, bool blockEnd,
                                        std::span<const MixedTextSpan> spans = {}, CellStyle style = {},
                                        MixedParagraphFormat format = {});
  /** @brief Copy one text fragment together with optional owning structural hints.
   * @param block Stable source text block. @param offset Canonical first byte.
   * @param bytes Borrowed UTF-8 bytes copied into the slice. @param blockEnd Actual block end.
   * @param spans Fragment-relative source styles and links. @param style Fallback source style.
   * @param format Unchanging paragraph geometry and wrap policy.
   * @param structure Optional borrowed metadata, validated and copied into the slice arena.
   * @return Success or a sticky validation/capacity/allocation error; never publishes partial state.
   */
  std::expected<void, SourceError> structuredText(RowId block, std::uint64_t offset, std::string_view bytes,
                                                  bool blockEnd, std::span<const MixedTextSpan> spans, CellStyle style,
                                                  MixedParagraphFormat format,
                                                  const MixedParagraphStructure *structure);
  /** @brief Append one image block with an optional exact source color key.
   * @param block Stable image block ID. @param image Immutable fully accounted image handle.
   * @param transparentColor Optional exact source RGB omitted by a qualified renderer with conservative cleanup.
   * The full image clip occludes lower rasters; keyed pixels expose terminal cells, not underlying graphics.
   * @return Success or a sticky error; foreign/unbudgeted image roots are rejected.
   */
  std::expected<void, SourceError> image(RowId block, const RasterImage &image,
                                         std::optional<RgbColor> transparentColor = {});
  /** @return Remaining copied-byte allowance, without allocating or invoking source code. */
  std::size_t remainingTextBytes() const noexcept;
  /** @return Remaining fragment slots. */
  std::size_t remainingFragments() const noexcept;

private:
  friend class MixedDocumentSource;
  explicit MixedSliceBuilder(detail::MixedSliceData &data, std::shared_ptr<SourceBudget> budget,
                             MixedDocumentOptions options) noexcept;
  std::expected<void, SourceError> fail(SourceError error) noexcept;
  detail::MixedSliceData &data_;
  std::shared_ptr<SourceBudget> budget_;
  MixedDocumentOptions options_;
  std::optional<SourceError> error_;
  std::size_t textBytes_{};
  std::size_t spans_{};
};

/** @brief Worker provider; source serializes callbacks, never calls read/resolve on its creating UI thread.
 * Provider-owned retained storage and decode scratch must reserve the returned shared budget before
 * allocation. No unaccounted whole-book buffer/cache is implied or permitted by this protocol.
 * All bytes/styles passed to the builder are synchronously copied; no writable builder alias exists.
 * Sharing one provider across distinct sources requires provider-level synchronization; each source
 * serializes only its own callbacks. Final provider destruction can occur on any releasing thread.
 */
class MixedDocumentProvider {
public:
  virtual ~MixedDocumentProvider() = default; ///< Release only provider-owned worker-safe storage.
  /** @return Actual shared accounting root; no allocation, I/O, blocking or callback. */
  virtual std::shared_ptr<SourceBudget> budget() const noexcept = 0;

  /** @return Whether ENTRY always denotes the actual document origin, beginning at block byte zero.
   * Captured once at source creation without allocation, I/O, blocking or callbacks. The false
   * default permits a bounded local entry but does not prove global/Home/replay navigation.
   */
  virtual bool hasGlobalOrigin() const noexcept {
    return false;
  }

  /** @param command Exact qualified bounded read, borrowed during this callback.
   * @param out Fixed-capacity copy/handle sink. @param stop Cooperative worker cancellation.
   * @return Explicit next gap/edge or typed failure. Return REVISION_CHANGED if exact data is unavailable.
   * Cursor tokens contain no revision field: validate their meaning against command.revision,
   * encode a revision in provider tokens when needed, or reject a token from an older revision.
   */
  virtual std::expected<MixedReadResult, SourceError> read(const MixedReadCommand &command, MixedSliceBuilder &out,
                                                           std::stop_token stop) = 0;

  /** @brief Declare explicit anchor remapping support within one resource and stable block identity.
   * @return Whether resolve can prove mappings across revisions or between text and image positions.
   * A text/image kind change is permitted at the same or another target revision only when true.
   * The resolved offset or fraction must be valid for the actual target block; no numeric conversion
   * between bytes and image fractions is implied. Captured once at source creation without
   * allocation, I/O, blocking or callbacks.
   */
  virtual bool remapsAnchors() const noexcept {
    return false;
  }

  /** @brief Resolve a logical mark to a proven position and restart cursor in the target revision.
   * @param anchor Qualified original typed mark. @param revision Exact target revision.
   * @param stop Cooperative worker cancellation.
   * @return Proven target/cursor, ROW_NOT_FOUND for deleted blocks, or UNSUPPORTED by default.
   * A same-revision result also proves block presence. The source rejects wrong resources, target
   * revisions and block identities. Changing text/image kind requires remapsAnchors() to be true;
   * the provider supplies the actual target position and canonical context in that kind. With the
   * default false capability, resolution must preserve the input kind as well as its block identity.
   * Text cursors must begin at block byte zero so a projector can prove grapheme/line state while
   * scanning bounded continuation pages to the mark. An arbitrary midparagraph byte is not a restart proof.
   */
  virtual std::expected<MixedAnchorResolution, SourceError> resolve(const MixedAnchor &anchor, std::uint64_t revision,
                                                                    std::stop_token stop);
};

/** @brief Optional per-read reductions of fixed source capacities; zero selects the source default. */
struct MixedReadLimits {
  std::size_t maxTextBytes{}; ///< Copied raw-byte cap, clamped to the source's positive capacity.
  std::size_t maxFragments{}; ///< Append-slot cap, clamped to the source's positive capacity.
  std::size_t maxSpans{};     ///< Copied-span cap, clamped to the source's positive capacity.
  bool operator==(const MixedReadLimits &) const noexcept = default; ///< @return Exact intent equality.
};

/** @brief Scalar UI-issued intent; load does not itself publish anything. */
struct MixedReadRequest {
  ModelResource resource;            ///< Exact logical source and compatible lineage.
  DocumentRevision revision;         ///< Exact requested data revision.
  std::uint64_t generation{};        ///< Positive UI request generation; never reused.
  SourceAnchor start;                ///< ENTRY/CURSOR used unless reveal resolves another entry.
  std::optional<MixedAnchor> reveal; ///< Optional typed search/link target resolved on the worker.
  MixedReadLimits limits;            ///< Exact requested caps; zero means source defaults.
};

/** @brief Copyable independently readable immutable page; no source/provider/UI owner is pinned. */
class MixedDocumentSlice {
public:
  MixedDocumentSlice() = default; ///< Empty allocation-free pin.
  /** @return Fragment borrows valid while this slice or another copy remains alive. */
  std::span<const MixedFragment> fragments() const noexcept;
  /** @return Qualified source request, or a zero request for an empty slice. */
  MixedReadRequest request() const noexcept;
  /** @return Explicit continuation and edge; meaningful for nonempty valid slices, including zero-fragment EOF. */
  MixedReadResult continuation() const noexcept;
  /** @return Proven reveal target, if requested; never inferred from an old ordinal. */
  std::optional<MixedAnchor> revealedAnchor() const noexcept;
  /** @return Validated owning context for revealedAnchor's block, if the provider supplied it. */
  std::optional<MixedBlockContext> blockContext() const noexcept;
  /** @return Whether this pin owns a fully validated page. */
  bool valid() const noexcept;

private:
  friend class MixedDocumentSource;
  explicit MixedDocumentSlice(std::shared_ptr<const detail::MixedSliceData> data) noexcept;
  std::shared_ptr<const detail::MixedSliceData> data_;
};

/** @brief Cold UI-affine source with synchronous worker preparation and atomic UI publication.
 * No runtime, scheduler, writer or mailbox is created. The host uses its existing background
 * executor for load. Source destruction does not invalidate independently pinned slices.
 * Distinct worker loads serialize provider callbacks through a cancellable logical permit;
 * no source mutex is held during provider code or budget/result destruction. Same-thread load
 * reentry returns WOULD_BLOCK before admission. A provider must not wait for a child load on
 * this source or form a cyclic cross-source dependency. UI methods require the creating thread.
 */
class MixedDocumentSource {
public:
  /** @param provider Owning worker provider on the exact supplied root. @param budget Shared aggregate root.
   * @param options Positive fixed page/work capacities.
   * @return Cold source or typed validation/admission/allocation failure; no source I/O.
   */
  static std::expected<std::shared_ptr<MixedDocumentSource>, SourceError>
  create(std::shared_ptr<MixedDocumentProvider> provider, std::shared_ptr<SourceBudget> budget,
         MixedDocumentOptions options = {});
  /** @return Logical namespace, fixed for this source lifetime. */
  ModelResource resource() const noexcept;
  /** @return Existing aggregate accounting root. */
  std::shared_ptr<SourceBudget> budget() const noexcept;
  /** @return Cold captured proof that ENTRY begins the actual document, never inferred from cursor values. */
  bool hasGlobalOrigin() const noexcept;
  /** @return The immutable provider anchor-remapping capability captured at creation; no callback occurs. */
  bool remapsAnchors() const noexcept;
  /** @return Configured bound for each nominal paragraph spacing request; zero hides it. */
  std::uint32_t maxParagraphSpacingRows() const noexcept;
  /** @param revision Positive desired revision, never older than the latest admitted revision.
   * @param start ENTRY/CURSOR. @param reveal Optional typed target, resolved on worker.
   * @param limits Optional reductions applied before provider copying; fixed page admission is unchanged.
   * @return Next generation, or failure without changing the current intent or published page.
   */
  std::expected<MixedReadRequest, SourceError> begin(std::uint64_t revision, SourceAnchor start = {},
                                                     std::optional<MixedAnchor> reveal = {},
                                                     MixedReadLimits limits = {});
  /** @param request Scalar intent captured on UI. @param stop Cooperative cancellation.
   * @return Fully owning bounded raw page, or typed failure. Never runs on creating UI thread.
   * Does not inspect/mutate UI intent; publish rejects stale completions after return.
   * The caller retains a shared source owner through this call. Worker projection can clone the
   * request with a checked next cursor and clear reveal while retaining its top-level generation.
   */
  std::expected<MixedDocumentSlice, SourceError> load(const MixedReadRequest &request, std::stop_token stop = {});
  /** @param slice Exact latest fully prepared page from this source.
   * @return Success after atomic pointer replacement, or stale/affinity failure preserving the last good pin.
   */
  std::expected<void, SourceError> publish(MixedDocumentSlice slice);
  /** @return Current owning pin on UI; WRONG_THREAD elsewhere. An empty initial pin is valid as state. */
  std::expected<MixedDocumentSlice, SourceError> snapshot() const;

private:
  MixedDocumentSource(std::shared_ptr<MixedDocumentProvider> provider, std::shared_ptr<SourceBudget> budget,
                      SourceCredit credit, ModelResource resource, MixedDocumentOptions options, bool globalOrigin,
                      bool anchorRemapping);
  SourceCredit credit_;
  std::shared_ptr<MixedDocumentProvider> provider_;
  std::shared_ptr<SourceBudget> budget_;
  ModelResource resource_;
  MixedDocumentOptions options_;
  bool globalOrigin_{};
  bool anchorRemapping_{};
  std::thread::id owner_;
  mutable std::mutex providerMutex_;
  std::condition_variable_any providerReady_;
  bool providerBusy_{};
  std::thread::id providerOwner_;
  MixedReadRequest desired_;
  MixedDocumentSlice published_;
};
} // namespace portals
