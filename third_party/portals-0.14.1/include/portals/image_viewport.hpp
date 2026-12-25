// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <portals/controls.hpp>
#include <portals/image_viewport_source.hpp>

namespace portals {
class ManagedScene;
struct ManagedError;

namespace detail {
struct ImageViewportState;
struct ImageViewportAccess;
} // namespace detail

/** @brief Presentation policy while a different logical image source prepares. */
enum class ImageViewportFrameRetention {
  DISCARD, ///< Hide a preceding different-source frame; storage may remain owned until replacement.
  PRESERVE ///< Show the preceding frame only under compatible current viewport and raster geometry.
};

/** @brief Owning input/presentation settings; pixel and decode bounds remain on the source. */
struct ImageViewportConfig {
  ImageViewportSettings initial;     ///< Initial mode/zoom/pan; zoom is clamped to source options on mount.
  std::int32_t panStepCells{1};      ///< Positive arrow/wheel step in captured terminal cells.
  std::uint32_t zoomStepPercent{25}; ///< Positive Ctrl+Up/Down zoom increment.
  bool drag{true};                   ///< Allow left-button drag to pan, without page navigation.
};

/** @brief UI-affine observation distinguishing desired page/settings from committed pixels. */
struct ImageViewportStatus {
  ModelResource requestedResource;                 ///< Requested logical page namespace.
  std::uint64_t requestedRevision{};               ///< Exact requested content revision.
  ImageViewportSettings requested;                 ///< Desired settings; pan may lie outside actual boundaries.
  std::optional<ModelResource> committedResource;  ///< Last completely prepared owner, possibly an older page.
  std::uint64_t committedRevision{};               ///< Its exact content revision, zero before the first result.
  std::optional<ImageViewportPlacement> committed; ///< Actual clamped pan/scale/crop and logical anchor.
  bool preparing{};                                ///< One complete replacement is pending.
  std::optional<SourceError> error;                ///< Last attempt failed; no automatic retry spin.
};

/** @brief Retained bounded image viewport; no I/O/decode/resampling occurs in frame hooks. */
class ImageViewport final : public SizedWidget {
public:
  /** @param width Text-width policy for the visible focus marker. @param config Input settings.
   * @param style Manual body/focus styles beneath the theme. */
  explicit ImageViewport(WidthPolicy width = {}, ImageViewportConfig config = {}, ControlStyle style = {});
  ~ImageViewport() override; ///< Retire without joining worker code.
  /** @param available Actual available cell extent. @return Bounded viewport preference. */
  std::expected<CellSize, TreeError> measure(CellSize available) override;
  /** @param local Parent-relative rectangle. @return Checked arrangement without source access. */
  std::expected<void, TreeError> arrange(CellRect local) override;
  /** @param context Borrowed synchronous sink. @return Clipped cell/raster commands or typed sink failure. */
  std::expected<void, TreeError> paint(PaintContext &context) override;
  /** @return Manual owning appearances. */
  ComputedStyle styleDefaults() const override;

  /** @return Read-only content style selector. */
  bool styleReadOnly() const noexcept override {
    return true;
  }

private:
  friend struct detail::ImageViewportAccess;
  std::shared_ptr<detail::ImageViewportState> state_;
};

/** @param scene UI owner. @param node Mounted viewport. @param source Cold logical page source.
 * @param revision Positive exact content revision.
 * @return Deferred replacement admission; different page identity never paints the previous page. */
std::expected<void, ManagedError> setImageViewportSource(ManagedScene &scene, Node<ImageViewport> node,
                                                         std::shared_ptr<ImageViewportSource> source,
                                                         std::uint64_t revision = 1);
/** @brief Replace a source with an explicit policy for the preceding committed pixels.
 * @param scene UI owner. @param node Mounted viewport. @param source Cold source on the same accounting root.
 * @param revision Positive exact content revision.
 * @param retention DISCARD preserves the existing different-source hiding policy. PRESERVE may show the old
 * owning frame while replacement prepares or fails, but only with the same viewport and raster geometry/domain.
 * A discarded different-source frame cannot be revived by a later PRESERVE before another frame commits.
 * @return Deferred replacement admission, or a typed error without changing the source/policy for invalid input.
 * Requested and committed identities remain distinct until a matching completion commits. This does not
 * promise atomic terminal presentation, enable source access from paint, or transfer an old page's anchor.
 */
std::expected<void, ManagedError> setImageViewportSource(ManagedScene &scene, Node<ImageViewport> node,
                                                         std::shared_ptr<ImageViewportSource> source,
                                                         std::uint64_t revision, ImageViewportFrameRetention retention);
/** @param scene UI owner. @param node Mounted viewport. @param mode Fit-page/fit-width/actual baseline.
 * @return Deferred intent preserving the current original-image center. */
std::expected<void, ManagedError> setImageViewportMode(ManagedScene &scene, Node<ImageViewport> node,
                                                       ImageViewportMode mode);
/** @param scene UI owner. @param node Mounted viewport. @param percent Desired zoom, clamped to source bounds.
 * @return Deferred intent preserving the current original-image center. */
std::expected<void, ManagedError> setImageViewportZoom(ManagedScene &scene, Node<ImageViewport> node,
                                                       std::uint32_t percent);
/** @param scene UI owner. @param node Mounted viewport. @param pan Absolute scaled pixel offsets.
 * @return Deferred intent; status reports the eventual clamped committed point separately. */
std::expected<void, ManagedError> setImageViewportPan(ManagedScene &scene, Node<ImageViewport> node,
                                                      ImageViewportPan pan);
/** @param scene UI owner. @param node Mounted viewport. @param delta Relative scaled pixel movement.
 * @return Deferred coalesced pan; no domain page transition is generated. */
std::expected<void, ManagedError> panImageViewport(ManagedScene &scene, Node<ImageViewport> node,
                                                   ImageViewportPan delta);
/** @param scene UI owner. @param node Mounted viewport. @param anchor Finite normalized original-image center.
 * @return Deferred position restoration, or INVALID_ARGUMENT for an invalid fraction. */
std::expected<void, ManagedError> setImageViewportAnchor(ManagedScene &scene, Node<ImageViewport> node,
                                                         ImageViewportAnchor anchor);
/** @param scene UI owner. @param node Mounted viewport. @return One explicit retry, never a polling loop. */
std::expected<void, ManagedError> retryImageViewport(ManagedScene &scene, Node<ImageViewport> node);
/** @param tree UI owner. @param node Mounted viewport. @return Owning status without source I/O. */
std::expected<ImageViewportStatus, TreeError> imageViewportStatus(WidgetTree &tree, Node<ImageViewport> node);
} // namespace portals
