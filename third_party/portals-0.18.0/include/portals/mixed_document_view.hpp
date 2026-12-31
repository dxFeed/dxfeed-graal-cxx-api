// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/controls.hpp>
#include <portals/mixed_document.hpp>

namespace portals {
class ManagedScene;
struct ManagedError;

namespace detail {
struct MixedViewState;
struct MixedViewAccess;
} // namespace detail

/** @brief Bounded mixed-document worker projection; no limit restricts logical paragraph length. */
struct MixedDocumentViewConfig {
  std::size_t maxFrameCells{16384};     ///< Maximum actual viewport cell area.
  std::size_t maxFrameBytes{64 * 1024}; ///< Maximum owning text bytes in the published viewport.
  std::size_t maxClusterBytes{4096};    ///< Maximum complete UTF-8 grapheme carry; larger clusters fail explicitly.
  std::size_t workBytes{64 * 1024};     ///< Maximum input/copy/row work admitted per worker quantum.
  std::int64_t maxPendingRows{4096};    ///< Saturating bound on queued relative navigation.
  std::int32_t imageMaxWidth{};         ///< Maximum image width in graphics units; zero uses the viewport limit.
  bool imageUpscale{true};              ///< Permit enlarging images to the configured width limit.
  bool imageCentered{};                 ///< Center images within the content viewport, in exact graphics units.
  std::uint8_t workerQuanta{1};         ///< Advances per worker job, 1..255; each retains the workBytes limit.
  std::uint8_t columnCount{1};          ///< Requested reading columns, 1 or 2; narrow allocations fall back to one.
  std::int32_t columnGapCells{2};       ///< Nonnegative empty cell columns between two reading columns.
  std::int32_t minColumnCells{32};      ///< Positive minimum text width of each column before two-column admission.
  bool showFocusMarker{true};           ///< Paint the keyboard-focus marker; the one-cell gutter is always reserved.
};

/** @brief Accepted-frame ownership policy for an explicit model/presentation replacement. */
enum class MixedDocumentFrameRetention {
  PRESERVE, ///< Keep the previous accepted frame until a complete replacement commits; default behavior.
  DISCARD   ///< Retire the view's accepted frame after successful admission; pending replacement may paint empty.
};

/** @brief Owning observation; reading it performs no source I/O or navigation. */
struct MixedDocumentViewStatus {
  std::uint64_t revision{};          ///< Requested positive source revision.
  std::optional<MixedAnchor> anchor; ///< First logical position of the retained accepted frame; absent after DISCARD.
  std::optional<std::uint64_t> firstRow; ///< Proven global visual row, absent without origin proof.
  bool preparing{};                      ///< A complete replacement is being prepared.
  bool finalEnd{};                       ///< Committed slice reaches definitive source end.
  std::optional<SourceError> error;      ///< Last preparation error; PRESERVE keeps any retained accepted frame.
  std::uint8_t effectiveColumnCount{};   ///< Retained frame's column count, or zero when no frame is retained.
  std::int32_t rowsPerColumn{};          ///< Retained frame's physical column height, or zero without a frame.
  std::int32_t visibleRowCapacity{};     ///< Retained frame's read-order row capacity across all columns.
  std::optional<MixedTableWindow> table; ///< First table visible in the accepted current-revision frame.
};

/** @brief Retained mixed viewport; source reads and text/image layout run on existing workers.
 * Construct through ui::mixedDocument for automatic lifecycle and input integration.
 * Paint only borrows a committed immutable frame and emits ordinary text and Canvas commands.
 */
class MixedDocumentView final : public SizedWidget {
public:
  /** @param width Captured text width policy. @param config Finite preparation limits.
   * @param style Manual body and keyboard-focus appearances.
   */
  explicit MixedDocumentView(WidthPolicy width = {}, MixedDocumentViewConfig config = {}, ControlStyle style = {});
  ~MixedDocumentView() override; ///< Retire this view without joining background jobs.
  /** @param available Offered terminal cells. @return Bounded viewport preference, never document extent. */
  std::expected<CellSize, TreeError> measure(CellSize available) override;
  /** @param local Parent-relative allocation. @return Checked local geometry; no source preparation occurs. */
  std::expected<void, TreeError> arrange(CellRect local) override;
  /** @param context Synchronous frame sink. @return Exact sink/geometry error; no I/O, decode or worker wait. */
  std::expected<void, TreeError> paint(PaintContext &context) override;
  /** @return Manual owning style defaults beneath the theme. */
  ComputedStyle styleDefaults() const override;

  /** @return True for the read-only style selector. */
  bool styleReadOnly() const noexcept override {
    return true;
  }

private:
  friend struct detail::MixedViewAccess;
  std::shared_ptr<detail::MixedViewState> state_;
};

/** @param scene Live UI owner. @param node Mounted mixed viewport. @param anchor Typed link/search target.
 * @return Deferred worker reveal admission, preserving the last good frame on failure.
 */
std::expected<void, ManagedError> revealMixedDocument(ManagedScene &scene, Node<MixedDocumentView> node,
                                                      MixedAnchor anchor);
/** @param scene Live UI owner. @param node Mounted view. @param rows Signed visual cell-row movement.
 * @return Deferred navigation admission; image blocks scroll by rows rather than whole-page flips.
 */
std::expected<void, ManagedError> scrollMixedDocument(ManagedScene &scene, Node<MixedDocumentView> node,
                                                      std::int64_t rows);
/** @brief Change the requested column count without replacing the document or source.
 * @param scene Live UI owner. @param node Mounted view. @param count Requested count, 1 or 2.
 * @return Deferred reflow admission, preserving the accepted frame until replacement commits.
 * Narrow allocations use one column without changing the requested count. Reflow preserves
 * the first logical anchor; relative motion pending under the old layout is retired, while
 * an explicit reveal, Home or End remains pending. Invalid counts leave the view unchanged.
 */
std::expected<void, ManagedError> setMixedDocumentColumns(ManagedScene &scene, Node<MixedDocumentView> node,
                                                          std::uint8_t count);
/** @brief Show or hide the keyboard-focus marker without changing focus or document layout.
 * @param scene Live UI owner.
 * @param node Mounted mixed-document view.
 * @param show Whether to paint the marker while the view has keyboard focus.
 * @return Paint invalidation admission or a managed ownership/lifetime error.
 * The accepted frame, source, logical anchor, columns and one-cell focus gutter remain unchanged.
 */
std::expected<void, ManagedError> setMixedDocumentFocusMarker(ManagedScene &scene, Node<MixedDocumentView> node,
                                                              bool show);
/** @param scene Live UI owner. @param node Mounted view. @param previous Select in reverse visual order.
 * @return True when a visible link was selected, false when the committed current source has no links,
 * or a managed ownership/lifetime failure. Performs no source reads or navigation.
 * No link is selected initially. First forward/backward selects the first/last visual target group.
 * Adjacent equal targets share one group across wrap/style splits; unlinked runs and images separate groups.
 * Each new committed frame clears selection; failed same-revision preparation preserves the last good selection.
 */
std::expected<bool, ManagedError> selectMixedDocumentLink(ManagedScene &scene, Node<MixedDocumentView> node,
                                                          bool previous = false);
/** @param tree UI owner. @param node Mounted view.
 * @return Selected typed target from the committed current-source frame, nullopt when absent/stale,
 * or the original tree failure. An application can save its current reading anchor before reveal.
 * Enter without a selected target performs no mixed-document navigation.
 */
std::expected<std::optional<MixedAnchor>, TreeError> selectedMixedDocumentLink(WidgetTree &tree,
                                                                               Node<MixedDocumentView> node);
/** @param scene Live UI owner. @param node Mounted view. @param source Cold replacement on the same budget root.
 * @param revision Positive exact source revision.
 * @return Deferred replacement admission with PRESERVE; accepted pixels/text remain owned until replacement commits.
 */
std::expected<void, ManagedError> setMixedDocumentModel(ManagedScene &scene, Node<MixedDocumentView> node,
                                                        std::shared_ptr<MixedDocumentSource> source,
                                                        std::uint64_t revision = 1);
/** @param scene Live UI owner. @param node Mounted view. @param source Cold replacement on the same budget root.
 * @param revision Positive exact source revision.
 * @param retention Whether the view retains or retires its accepted frame after successful admission.
 * @return Deferred replacement admission, or the original argument/ownership/identity failure.
 * DISCARD resets the view's accepted frame, selected link, anchor, firstRow and finalEnd;
 * it does not wait for replacement work or release references owned by other frames/jobs.
 * The caller may save/rebase/reveal its logical anchor in the same UI dispatch. Source I/O stays deferred.
 * Invalid arguments retain view state. Identity exhaustion keeps the frame/navigation and records
 * the existing IDENTITY_EXHAUSTED diagnostic. Failed preparation after DISCARD cannot restore old pixels.
 */
std::expected<void, ManagedError> setMixedDocumentModel(ManagedScene &scene, Node<MixedDocumentView> node,
                                                        std::shared_ptr<MixedDocumentSource> source,
                                                        std::uint64_t revision, MixedDocumentFrameRetention retention);
/** @param tree UI owner. @param node Mounted view. @return Owning status or tree affinity/lifetime failure. */
std::expected<MixedDocumentViewStatus, TreeError> mixedDocumentViewStatus(WidgetTree &tree,
                                                                          Node<MixedDocumentView> node);
} // namespace portals
