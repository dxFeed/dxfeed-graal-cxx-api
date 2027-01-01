// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/line_edit.hpp>
#include <portals/text_document.hpp>

namespace portals {
namespace detail {
struct TextAreaState;
struct TextAreaAccess;
} // namespace detail

/** @brief Source bytes inserted by Enter; existing separators remain unchanged. */
enum class TextAreaNewline {
  LF,   ///< Insert U+000A.
  CRLF, ///< Insert the unchanged two-byte CRLF separator.
  CR    ///< Insert U+000D.
};

/** @brief Direct document command; confirmation and model-publication policies are separate capabilities. */
enum class TextAreaCommand {
  TYPE,              ///< Insert input as a coalescible typing edit.
  INSERT,            ///< Insert input as an explicit programmatic edit.
  PASTE,             ///< Insert the already qualified clipboard payload.
  CUT,               ///< Remove the already qualified selection after a clipboard write.
  CLEAR,             ///< Remove the entire finite source.
  NEWLINE,           ///< Insert the configured raw newline separator.
  TAB,               ///< Insert one literal U+0009 tab.
  ERASE_BACKWARD,    ///< Remove selection or the preceding complete grapheme.
  ERASE_FORWARD,     ///< Remove selection or the following complete grapheme.
  LEFT,              ///< Move to the preceding complete grapheme boundary.
  RIGHT,             ///< Move to the following complete grapheme boundary.
  UP,                ///< Move to the previous logical row at the preferred cell column.
  DOWN,              ///< Move to the next logical row at the preferred cell column.
  HOME,              ///< Move to the current logical line start.
  END,               ///< Move to the current logical line end, before its separator.
  DOCUMENT_HOME,     ///< Move to the first source boundary.
  DOCUMENT_END,      ///< Move to the final source boundary.
  PAGE_UP,           ///< Move up by the current viewport height.
  PAGE_DOWN,         ///< Move down by the current viewport height.
  SELECT_ALL,        ///< Select the entire finite source.
  SELECT,            ///< Apply the supplied checked source-byte selection.
  UNDO,              ///< Traverse the shared document history backward.
  REDO,              ///< Traverse the shared document history forward.
  SCROLL,            ///< Scroll by the signed logical-row amount.
  HORIZONTAL_SCROLL, ///< Scroll by the signed terminal-cell amount.
  REFRESH            ///< Retry preparation without changing source or history.
};

/** @brief Immutable finite-view layout and appearance configuration. */
struct TextAreaOptions {
  ControlStyle style{};                         ///< Normal/focused/disabled body appearances beneath themes.
  CellStyle selection{{}, {}, true, true};      ///< Selected complete grapheme appearance.
  CellStyle cursor{{}, {}, true, false, true};  ///< Software caret appearance.
  std::size_t tabWidth{4};                      ///< Positive logical tab-stop width, in cells.
  std::size_t maxLines{65536};                  ///< Maximum indexed logical lines, including a final empty line.
  std::size_t maxFrameCells{16384};             ///< Maximum cells in one prepared viewport.
  std::size_t maxFrameBytes{64 * 1024};         ///< Maximum projected UTF-8 bytes retained for one viewport.
  std::size_t maxClipboardBytes{1024 * 1024};   ///< Maximum complete raw clipboard payload; no truncation.
  TextAreaNewline newline{TextAreaNewline::LF}; ///< Separator inserted by Enter.
  bool readOnly{}; ///< Disable view-originated mutation while preserving selection and copying.
};

/** @brief Independent scalar qualification for an operation crossing user code, such as clipboard access. */
struct TextAreaVersion {
  ModelResource resource;              ///< Logical resource and compatible-history lineage.
  std::uint64_t revision{};            ///< Exact monotonic content revision.
  std::uint64_t viewIdentity{};        ///< Non-reused document-local attachment lifetime.
  std::uint64_t selectionGeneration{}; ///< View selection/anchor generation captured before user code.
  /** @param other Complete qualification. @return Equality of every component. */
  bool operator==(const TextAreaVersion &other) const = default;
};

/** @brief Owning scalar command outcome; accepted edits are never rewritten as pre-acceptance failures. */
struct TextAreaResult {
  bool accepted{}; ///< Source mutation or history traversal was accepted, even if later presentation failed.
  bool changed{};  ///< Source, selection, viewport or presentation changed.
  std::optional<TextDocumentError> documentError; ///< Exact model failure, if any.
  std::optional<TreeError> presentationError;     ///< Layout, geometry or view-eligibility failure, if any.

  /** @return True when no model or presentation failure is present. */
  bool hasValue() const noexcept {
    return !documentError && !presentationError;
  }
};

/** @brief Current attachment and viewport state; observing it does not allocate or call user code. */
struct TextAreaStatus {
  TextAreaVersion version;          ///< Exact current source and attachment qualification.
  TextSelection selection;          ///< This view's source-byte EGC endpoints.
  std::size_t firstVisibleLine{};   ///< Zero-based first displayed logical line.
  std::size_t firstVisibleColumn{}; ///< Horizontal origin in logical terminal cells.
  std::size_t lineCount{};          ///< Prepared logical-line count; zero when preparation is unavailable.
  bool canUndo{};                   ///< Writable enabled view has shared history in the Undo direction.
  bool canRedo{};                   ///< Writable enabled view has shared history in the Redo direction.
  bool prepared{};                  ///< Current source revision has a usable immutable layout.
  bool live{};                      ///< Model and attachment are present and live.
  bool enabled{true};               ///< Last synchronized subtree eligibility; does not grant router authority.
  bool focused{};                   ///< Last synchronized router focus presentation.
  bool readOnly{};                  ///< Current view-local write gate.
  PositionResolution mapping{
    PositionResolution::UNAVAILABLE}; ///< Current position proof or explicit baseline fallback.
  TextAreaResult result;              ///< Last explicit command or synchronization outcome.
};

/** @brief Owning exact raw-source observation that survives edits and view removal. */
struct TextAreaTextSnapshot {
  TextAreaVersion version;                  ///< Exact document and observing-view qualification at capture.
  std::string bytes = std::string(0, '\0'); ///< Complete admitted source bytes; no normalization or decoration.

  TextAreaTextSnapshot() = default; ///< Empty owning snapshot.
  /** @param other Source copied independently. */
  TextAreaTextSnapshot(const TextAreaTextSnapshot &other) = default;

  /** @param other Source transferred after throwable Debug bookkeeping preparation. */
  TextAreaTextSnapshot(TextAreaTextSnapshot &&other) : version(other.version), bytes(0, '\0') {
    bytes.swap(other.bytes);
  }

  /** @param other Source copied independently. @return This snapshot. */
  TextAreaTextSnapshot &operator=(const TextAreaTextSnapshot &other) = default;

  /** @param other Source transferred without allocation. @return This snapshot. */
  TextAreaTextSnapshot &operator=(TextAreaTextSnapshot &&other) noexcept {
    if (this != &other) {
      version = other.version;
      bytes.swap(other.bytes);
    }

    return *this;
  }
};

/** @brief Owning plain-source clipboard payload and its exact pre-service qualification. */
struct TextAreaClipboardSnapshot {
  TextAreaVersion version; ///< Source/view qualification that must still match after calling user code.
  TextSelection selection; ///< Captured source endpoints, independent of clipping and decoration.
  std::string bytes = std::string(0, '\0'); ///< Selected raw UTF-8 bytes, without style or line numbers.

  TextAreaClipboardSnapshot() = default; ///< Empty owning payload.
  /** @param other Owning payload copied independently. */
  TextAreaClipboardSnapshot(const TextAreaClipboardSnapshot &other) = default;

  /** @param other Payload transferred after throwable Debug bookkeeping preparation. */
  TextAreaClipboardSnapshot(TextAreaClipboardSnapshot &&other)
      : version(other.version), selection(other.selection), bytes(0, '\0') {
    bytes.swap(other.bytes);
  }

  /** @param other Payload copied independently. @return This payload. */
  TextAreaClipboardSnapshot &operator=(const TextAreaClipboardSnapshot &other) = default;

  /** @param other Payload transferred without allocation. @return This payload. */
  TextAreaClipboardSnapshot &operator=(TextAreaClipboardSnapshot &&other) noexcept {
    if (this != &other) {
      version = other.version;
      selection = other.selection;
      bytes.swap(other.bytes);
    }

    return *this;
  }
};

/** @brief Default finite editor layout: flexible width, eight preferred rows. */
inline constexpr SizePolicy DEFAULT_TEXT_AREA_POLICY{.width = {.minimum = 1, .preferred = 80, .mode = SizeMode::FLEX},
                                                     .height = {.minimum = 1, .preferred = 8, .mode = SizeMode::FLEX}};

/** @brief Finite multiline document view with independent caret, selection and viewport.
 * One FiniteTextDocument owns source and shared history. This view owns presentation only.
 * Mutating methods run on the serialized UI owner outside a tree frame. Paint reads only
 * prepared owning text; it performs no model access, decoding, callbacks or lexical work.
 */
class TextArea : public SizedWidget {
public:
  /** @param document Required owning finite document shared with any sibling views.
   * @param options Immutable bounded layout and appearance settings.
   * @param width Terminal width policy used by this view's immutable text snapshots.
   * @param policy Existing layout constraints.
   * @throws std::bad_alloc If cold state allocation fails. Checked attachment/configuration
   * failures remain observable in status() and sync(); no partial attachment is published.
   */
  explicit TextArea(std::shared_ptr<FiniteTextDocument> document, TextAreaOptions options = {}, WidthPolicy width = {},
                    SizePolicy policy = DEFAULT_TEXT_AREA_POLICY);
  ~TextArea() override; ///< Release only this attachment and prepared presentation.
  /** @param available Offered extent. @return Finite intrinsic width/height; layout constraints apply separately. */
  std::expected<CellSize, TreeError> measure(CellSize available) override;
  /** @param local Parent-relative allocation. @return Checked geometry/projection outcome; no model mutation. */
  std::expected<void, TreeError> arrange(CellRect local) override;
  /** @param context Borrowed synchronous renderer. @return Unchanged sink error or success.
   * Prepared text remains owned until the enclosing tree.frame returns.
   */
  std::expected<void, TreeError> paint(PaintContext &context) override;
  /** @return Manual body/selection/caret appearances beneath theme declarations. */
  ComputedStyle styleDefaults() const override;
  /** @return Read-only selector fact, without reading the document. */
  bool styleReadOnly() const noexcept override;
  /** @param focused Current router focus presentation. @param enabled Current subtree eligibility.
   * @return Owning outcome after adopting the current exact document revision; no callbacks.
   */
  TextAreaResult sync(bool focused, bool enabled);
  /** @param command Direct semantic intent.
   * @param input Borrowed insertion bytes, copied by the model before accepted publication.
   * @param extend Keep the existing selection anchor for navigation commands.
   * @param selection Exact requested endpoints for SELECT; ignored otherwise.
   * @param amount Signed logical-row/cell delta for SCROLL/HORIZONTAL_SCROLL.
   * @return Exact model failure or owning accepted/presentation outcome. No user code runs here.
   */
  TextAreaResult command(TextAreaCommand command, std::string_view input = {}, bool extend = false,
                         std::optional<TextSelection> selection = {}, std::int64_t amount = 0);
  /** @param local Widget-local cell position. @param extend Preserve the current anchor when true.
   * @return Checked nearest whole-grapheme selection; never constructs a mid-EGC source offset.
   */
  TextAreaResult click(CellPoint local, bool extend = false);
  /** @param readOnly New view-local write gate. @return Owning presentation outcome; source/history are unchanged. */
  TextAreaResult setReadOnly(bool readOnly);
  /** @return Exact scalar attachment state and last outcome; no allocation or model mutation. */
  TextAreaStatus status() const noexcept;
  /** @return Captured immutable configuration; borrowed only during the synchronous caller observation. */
  const TextAreaOptions &options() const noexcept;
  /** @return Owning exact raw source/version, or checked attachment/allocation failure.
   * Capture runs on the serialized document owner; the result survives later edits or view removal.
   * This explicitly copies the complete admitted finite source, not a viewport or large-file window.
   */
  std::expected<TextAreaTextSnapshot, TextDocumentError> textSnapshot() const;
  /** @return Owning selected source bytes and qualification, or exact model/allocation failure. */
  std::expected<TextAreaClipboardSnapshot, TextDocumentError> clipboardSnapshot() const;
  /** @param snapshot Payload captured before calling a clipboard service.
   * @return True only while its exact source, attachment and selection qualification still applies.
   */
  bool matchesClipboardSnapshot(const TextAreaClipboardSnapshot &snapshot) const noexcept;

private:
  friend struct detail::TextAreaAccess;
  std::shared_ptr<detail::TextAreaState> editor_;
};
} // namespace portals
