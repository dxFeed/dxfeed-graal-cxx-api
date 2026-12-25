// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <optional>
#include <portals/code_language.hpp>
#include <portals/document_encoding.hpp>
#include <portals/document_hex.hpp>
#include <portals/document_highlight_types.hpp>
#include <portals/document_source.hpp>
#include <portals/input.hpp>
#include <portals/scroll_controls.hpp>
#include <string_view>

namespace portals {
class ManagedScene;
struct ManagedError;

namespace detail {
struct DocumentViewState;
struct DocumentViewAccess;
/// @cond INTERNAL
enum class DocumentNavigation {
  ROWS,
  PAGES,
  HOME,
  END
};
/// @endcond
} // namespace detail

/** @brief Optional Viewer-only absolute fast navigation policy; no runtime or source ownership. */
struct DocumentFastScroll {
  std::uint64_t step{8};             ///< Positive visual rows per modified arrow/wheel unit, at most INT64_MAX.
  key::Modifier keyboard{key::CTRL}; ///< Exact modifier for Up/Down; no additional modifiers are accepted.
  key::Modifier wheel{key::ALT};     ///< Exact wheel modifier, subject to host-terminal input forwarding.
};

/** @brief Projection of the same original source bytes. */
enum class DocumentViewMode {
  TEXT, ///< Decode and lay out text using retained text settings.
  HEX   ///< Project raw fixed-width byte rows without decoding.
};

/** @brief Fixed raw-byte rows; auto-fit may choose a smaller row at preparation time. */
struct DocumentHexOptions {
  std::size_t bytesPerRow{16}; ///< Byte slots per row, from 1 through MAX_HEX_ROW_BYTES.
  std::size_t groupSize{8};    ///< Group separation, from 1 through MAX_HEX_ROW_BYTES.
  bool uppercase{true};        ///< Uppercase hexadecimal digits.
  bool showAscii{true};        ///< Safe printable ASCII alongside byte values.
  bool autoFit{};              ///< Fit up to bytesPerRow slots to the viewport; fixed by default.
  bool operator==(const DocumentHexOptions &) const noexcept = default; ///< @return Value equality.
};

/** @brief Shared source-code policy independent of viewport geometry.
 * The decoder remains DocumentViewConfig::decoder. Profile pointers have static
 * SDK lifetime. AUTO shows a finite preview and schedules source-wide refinement.
 */
struct DocumentCodeSyntaxOptions {
  const CodeLanguageProfile *language{};   ///< Static entry returned by findCodeLanguage.
  std::size_t lexerBytes{4 * 1024 * 1024}; ///< Source-job requested heap ceiling, excluding viewport work.
  std::uint64_t scratchBytes{4ULL * 1024 * 1024 * 1024}; ///< Source-job aggregate physical scratch ceiling.
  std::size_t previewBytes{64 * 1024};                   ///< Maximum original bytes in one local preview.
  std::size_t previewLexerBytes{1024 * 1024};            ///< Local canonical-buffer and lexer heap ceiling.
  bool operator==(const DocumentCodeSyntaxOptions &) const noexcept = default; ///< @return Equal shared code policy.
};

/** @brief Bounded text projection; these limits never restrict logical line length. */
struct DocumentViewConfig {
  DocumentDecoderOptions decoder{.hint = DocumentEncoding::UTF8}; ///< UTF-8 hint; explicit encoding takes precedence.
  std::size_t maxFrameCells{16384};     ///< Maximum actual viewport area; larger views report PAGE_TOO_LARGE.
  std::size_t maxFrameBytes{64 * 1024}; ///< Rendered payload cap, including escaped controls and cluster continuations.
  std::size_t workBytes{256 * 1024};    ///< Maximum source bytes admitted per preparation quantum.
  bool wrap{true};                      ///< Wrap complete ordinary graphemes at the viewport edge.
  DocumentViewMode mode{DocumentViewMode::TEXT}; ///< Active projection; text settings remain retained in HEX.
  DocumentHexOptions hex{};                      ///< Raw-byte row options, used only by HEX.
  bool lineNumbers{};                            ///< Show proven logical line numbers in a fixed gutter.
  std::optional<DocumentFastScroll> fastScroll;  ///< Absent keeps modified scrolling disabled.
  DocumentLanguage language{
    DocumentLanguage::PLAIN}; ///< Optional source highlighting; plain allocates no lexical cache.
  DocumentSyntaxPolicy syntax{DocumentSyntaxPolicy::AUTO}; ///< Recovery policy; full-prefix work is explicit.
  std::size_t maxAutoHighlightBytes{512 * 1024}; ///< Positive extra source-admission cap per AUTO viewport intent.
  std::uint8_t tailWorkTurns{32}; ///< Maximum quanta per managed seekable TEXT-tail job; 1 disables batching.
  std::uint8_t columnCount{1};    ///< Requested TEXT columns, 1 or 2; retained during narrow fallback and HEX.
  std::int32_t columnGapCells{2}; ///< Nonnegative blank cells between two equal-width TEXT columns.
  std::int32_t minColumnCells{32}; ///< Positive minimum complete column width, including any line-number gutter.
  std::optional<DocumentCodeSyntaxOptions> codeSyntax; ///< Optional shared code backend; absent keeps native behavior.
};

/** @brief Owning scalar observation; no source I/O or preparation is performed by status commands. */
struct DocumentViewStatus {
  DocumentRevision revision;                     ///< Last worker-observed exact source revision.
  DocumentViewMode mode{DocumentViewMode::TEXT}; ///< Committed projection; HEX has no logical line counts.
  std::uint64_t byteOffset{};                    ///< Requested original byte anchor, preserved during reflow.
  std::uint64_t visibleByteOffset{}; ///< Proven first rendered row/fragment byte, independent of the requested anchor.
  std::optional<std::uint64_t> byteExtent;  ///< Last observed exact extent, or unknown.
  std::optional<std::uint64_t> logicalLine; ///< One-based proven line containing the anchor.
  std::optional<std::uint64_t> totalLines;  ///< Proven final logical count, or unknown.
  std::optional<DocumentError> error;       ///< Latest preparation failure, if any.
  bool anchorBeyondExtent{}; ///< Requested anchor exceeds the last known extent; rendering projects available content.
  bool backpressured{};      ///< Shared capacity is busy; source-budget capacity notification permits a bounded retry.
  bool preparing{true};      ///< Bounded work remains for the latest intent.
  bool waiting{};            ///< Provider returned no bytes without definitive EOF; explicit refresh resumes it.
  bool finalEnd{};           ///< Latest worker reached definitive EOF.
  bool fragmentedCluster{};  ///< Grapheme continuation used when a cluster or bounded context cannot be proven locally.
  DocumentLanguage language{DocumentLanguage::PLAIN}; ///< Active lexical profile retained across HEX projection.
  DocumentSyntaxState highlighting{DocumentSyntaxState::DISABLED}; ///< Proven state of displayed syntax roles.
  std::optional<std::uint64_t> highlightErrorOffset; ///< Original byte offset of a lexical limitation, if reported.
  DocumentSyntaxAccuracy syntaxAccuracy{DocumentSyntaxAccuracy::NONE}; ///< Accuracy of the displayed roles.
  DocumentSyntaxPolicy syntax{DocumentSyntaxPolicy::AUTO};             ///< Requested recovery policy.
  std::uint8_t effectiveColumnCount{}; ///< Accepted frame columns, 1 or 2; HEX uses 1, zero before a frame.
  std::int32_t rowsPerColumn{};        ///< Accepted physical body height in rows; zero before a frame.
  std::int32_t visibleRowCapacity{};   ///< Accepted read-order row capacity; columns times rowsPerColumn.
  std::optional<DocumentError> highlightError; ///< Optional shared-backend failure; readable content stays accepted.
  bool sourceHighlighting{};                   ///< A viewport-independent source syntax job is pending or running.
  std::string_view codeLanguage;               ///< Static shared code profile name; empty when disabled.
};

/** @brief Read-only retained document viewport; source I/O, decoding and layout run on application workers.
 * Construct with ui::viewer for automatic scene-owned preparation. Paint only consumes immutable frames.
 * Raw tree emplacement provides an empty viewport until a managed source is attached.
 */
class DocumentView : public ScrollArea {
public:
  /** @param width Immutable terminal width policy. @param config Bounded preparation settings.
   * @param style Manual appearances beneath theme rules. @param frame Owning standard frame options.
   * @param scroll Optional native scroll input/chrome overrides; absent selects viewer defaults.
   * @throws std::bad_alloc On construction allocation before mounting.
   */
  explicit DocumentView(WidthPolicy width = {}, DocumentViewConfig config = {}, ControlStyle style = {},
                        FrameOptions frame = {}, std::optional<ScrollAreaOptions> scroll = {});
  ~DocumentView() override; ///< Release bounded UI ownership without joining background work.
  /** @param children Must be empty. @return Prepared intrinsic extent or INVALID_ARGUMENT. */
  std::expected<CellSize, TreeError> measureChildren(std::span<const MeasuredChild> children) const override;
  /** @param context Borrowed renderer. @return Existing frame/sink error; never reads or parses a source. */
  std::expected<void, TreeError> paint(PaintContext &context) override;

  /** @return True for the read-only style selector. */
  bool styleReadOnly() const noexcept override {
    return true;
  }

private:
  friend struct detail::DocumentViewAccess;
  std::shared_ptr<detail::DocumentViewState> document_;
};

/** @param tree UI owner outside frames. @param node Live managed viewer. @param offset Original byte anchor.
 * @return Deferred seek admission; no source I/O or decoder work is performed.
 */
std::expected<void, SourceError> seekDocumentByte(WidgetTree &tree, Node<DocumentView> node, std::uint64_t offset);
/** @param tree UI owner outside frames. @param node Live managed viewer.
 * @return Deferred metadata/read refresh admission, preserving the byte anchor.
 */
std::expected<void, SourceError> refreshDocument(WidgetTree &tree, Node<DocumentView> node);
/** @param tree UI owner outside frames. @param node Live managed viewer.
 * @return Owning status or exact tree/affinity error; never reports errors or invalidates.
 */
std::expected<DocumentViewStatus, TreeError> documentViewStatus(WidgetTree &tree, Node<DocumentView> node);
/// @cond INTERNAL
std::expected<void, ManagedError> setDocumentMode(ManagedScene &, Node<DocumentView>, DocumentViewMode);
std::expected<void, ManagedError> setDocumentHexOptions(ManagedScene &, Node<DocumentView>, DocumentHexOptions);
std::expected<void, ManagedError> setDocumentLineNumbers(ManagedScene &, Node<DocumentView>, bool);
std::expected<void, ManagedError> setDocumentWrap(ManagedScene &, Node<DocumentView>, bool);
std::expected<void, ManagedError> setDocumentLanguage(ManagedScene &, Node<DocumentView>, DocumentLanguage);
/** @param scene Receiving scene. @param node Viewer. @param options Shared code profile/policy or disabled.
 * @return Deferred checked configuration admission. Rejected admission preserves the accepted policy.
 * Source I/O remains on workers; a completed full-source artifact survives geometry-only changes.
 */
std::expected<void, ManagedError> setDocumentCodeSyntax(ManagedScene &scene, Node<DocumentView> node,
                                                        std::optional<DocumentCodeSyntaxOptions> options);

/** @param scene Receiving scene. @param node Viewer. @param policy Recovery policy.
 * @return Checked deferred policy change; no source I/O is performed here.
 */
std::expected<void, ManagedError> setDocumentSyntax(ManagedScene &scene, Node<DocumentView> node,
                                                    DocumentSyntaxPolicy policy);
std::expected<void, ManagedError> setDocumentEncoding(ManagedScene &, Node<DocumentView>, DocumentEncoding);
/// @endcond
} // namespace portals
