// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/raster_paint.hpp>
#include <portals/render.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <stop_token>

namespace portals {
/** @brief Structural revisions captured before paint; publication is a separate sequence. */
struct SceneStamp {
  std::uint64_t binding{};    ///< View/resource binding revision.
  std::uint64_t occlusion{};  ///< Scene ordering and clipping revision.
  std::uint64_t viewport{};   ///< Viewport/layout revision.
  std::uint64_t capability{}; ///< Terminal capability revision.
  std::uint64_t profile{};    ///< Immutable renderer/profile revision.

  /** @brief Compare every structural revision.
   * @param other Structural snapshot to compare.
   * @return Whether all revisions match.
   */
  bool operator==(const SceneStamp &other) const noexcept = default;
};

/** @brief Snapshot/composition limits, excluding RGB storage already charged by RasterContext. */
struct SceneLimits {
  RenderLimits render{}; ///< Existing cell, command, selected text/texture bytes and paint-work caps.
  std::size_t max_metadata_bytes{
    4 * 1024 * 1024}; ///< Snapshot/preparation bookkeeping and per-command logical retained texture payload cap.
  std::size_t max_visible_tiles{64};               ///< Maximum fragments retained across the complete scene.
  std::size_t max_geometry_work{64 * 1024 * 1024}; ///< Composition visits/intersections/copied bytes per call.
};

/** @brief Snapshot or baseline-independent composition rejection. */
enum class SceneErrorKind {
  INVALID_ARGUMENT,   ///< Invalid or moved-from scene input.
  COMMAND_LIMIT,      ///< Submitted operation count exceeds its cap.
  TEXT_BYTE_LIMIT,    ///< Selected text and retained texture tile bytes exceed their cap.
  METADATA_LIMIT,     ///< Owning bookkeeping would exceed its cap.
  WORK_LIMIT,         ///< Snapshot or composition work exceeds its cap.
  TILE_LIMIT,         ///< Opaque subtraction would exceed the whole-scene fragment cap.
  POLICY_MISMATCH,    ///< A text operation or retained texture has a different complete width policy.
  GEOMETRY_MISMATCH,  ///< Graphics metrics/domain/revision differ from the captured geometry.
  CANCELLED,          ///< Cooperative preparation cancellation; no partial result is returned.
  ALLOCATION_FAILURE, ///< Owning storage could not be allocated.
  RENDER_ERROR,       ///< Cell rendering rejected the scene; render_error contains the cause.
  RASTER_ERROR        ///< Raster validation rejected an operation; raster_error contains the cause.
};

/** @brief Owning diagnostic with no scene, resource, exception or UI borrow. */
struct SceneError {
  SceneErrorKind kind{SceneErrorKind::INVALID_ARGUMENT}; ///< Rejection category.
  RenderError render_error{};                            ///< Meaningful for RENDER_ERROR.
  RasterError raster_error{};                            ///< Meaningful for RASTER_ERROR.
};

namespace detail {
struct SceneFrameState;
struct PreparedSceneState;
} // namespace detail

class PreparedScene;

/** @brief Owning paint collector; no text/tree/context borrow survives a submit call.
 * One executor mutates the collector. A stable const snapshot may be prepared on another
 * executor after paint. There is no terminal I/O, encoding, callback, or implicit job.
 * Destruction and moves are worker-safe. Rejected submissions retain the previous snapshot.
 */
class SceneFrame {
public:
  /** @brief Destroy owned snapshot storage without output or joining a worker. */
  ~SceneFrame();
  /** @brief Transfer snapshot ownership and leave the source invalid.
   * @param other Snapshot whose ownership is transferred.
   */
  SceneFrame(SceneFrame &&other) noexcept;
  /** @brief Replace snapshot ownership and invalidate the source.
   * @param other Snapshot whose ownership is transferred; self-move is a no-op.
   * @return This collector.
   */
  SceneFrame &operator=(SceneFrame &&other) noexcept;
  SceneFrame(const SceneFrame &) = delete;            ///< A mutable collector has one owner.
  SceneFrame &operator=(const SceneFrame &) = delete; ///< A mutable collector cannot be copied.

  /** @brief Create an empty bounded collector with explicit graphics geometry.
   * @param size Cell viewport; negative dimensions normalize to zero.
   * @param policy Complete captured width policy for every text command.
   * @param geometry Positive explicit/negotiated metrics, revision and accepted resource domain.
   * @param stamp Structural validity snapshot, independent of publication sequence.
   * @param limits Snapshot and preparation caps; zero work/command limits permit only empty work.
   * @return Owning collector or checked validation/allocation failure.
   */
  [[nodiscard]] static std::expected<SceneFrame, SceneError>
  from(CellSize size, WidthPolicy policy, RasterPaintGeometry geometry, SceneStamp stamp, SceneLimits limits = {});
  /** @brief Freeze selected text and retain owning cell/shadow commands in emission order.
   * @param commands Synchronously borrowed text, fill and shadow operations. Selected text is copied; textured
   * shadows retain shared immutable paint/tile handles. No tree, widget or text borrow survives this call.
   * @return Success or a validation/resource/allocation rejection leaving the previous collector unchanged.
   * Texture tile bytes count toward render.max_text_bytes. Metadata admission conservatively charges the logical
   * retained texture payload per command, even for repeated shared handles; it does not measure allocator capacity.
   */
  [[nodiscard]] std::expected<void, SceneError> submit(std::span<const RenderCommand> commands);
  /** @brief Retain an immutable image lease and its owning placement values.
   * @param command Surface-transformed, ancestor-clipped raster operation, consumed by value.
   * @return Success or checked geometry/domain/resource failure without partial insertion.
   */
  [[nodiscard]] std::expected<void, SceneError> submit(RasterCommand command);
  /** @brief Whether this object still owns a collector.
   * @return False after moving its snapshot away.
   */
  [[nodiscard]] bool valid() const noexcept;
  /** @brief Read normalized cell extents.
   * @return Owning extent, or zero for a moved-from object.
   */
  [[nodiscard]] CellSize size() const noexcept;
  /** @brief Read the complete width policy.
   * @return Owning captured policy, or default policy after move.
   */
  [[nodiscard]] WidthPolicy policy() const noexcept;
  /** @brief Read explicit graphics geometry.
   * @return Owning geometry snapshot, or zero geometry after move.
   */
  [[nodiscard]] RasterPaintGeometry geometry() const noexcept;
  /** @brief Read structural revisions.
   * @return Owning stamp, or zero stamp after move.
   */
  [[nodiscard]] SceneStamp stamp() const noexcept;
  /** @brief Read the source publication sequence.
   * @return Captured sequence; zero is a valid initial sequence.
   */
  [[nodiscard]] std::uint64_t publication() const noexcept;
  /** @brief Set publication metadata without changing structural validity.
   * @param publication Source sequence; a newer sequence alone does not stale preparation.
   */
  void setPublication(std::uint64_t publication) noexcept;

private:
  explicit SceneFrame(std::unique_ptr<detail::SceneFrameState> state) noexcept;
  friend std::expected<PreparedScene, SceneError> prepareSceneFrame(const SceneFrame &, std::stop_token);
  std::unique_ptr<detail::SceneFrameState> state_;
};

/** @brief Immutable baseline-independent cells and visible raster fragments.
 * Each raster clip is a final visible half-open fragment; source/destination keep the
 * original scaling map. No protocol bytes, committed baseline, tree or paint borrow is retained.
 * Const access is safe on stable objects; synchronization is required against moves/destruction.
 */
class PreparedScene {
public:
  /** @brief Release owning cells, placements and image leases without output. */
  ~PreparedScene();
  /** @brief Transfer complete preparation ownership.
   * @param other Preparation to transfer, leaving it invalid.
   */
  PreparedScene(PreparedScene &&other) noexcept;
  /** @brief Replace owning preparation storage.
   * @param other Preparation to transfer; self-move is a no-op.
   * @return This preparation.
   */
  PreparedScene &operator=(PreparedScene &&other) noexcept;
  PreparedScene(const PreparedScene &) = delete;            ///< Preparation has one owning envelope.
  PreparedScene &operator=(const PreparedScene &) = delete; ///< Preparation cannot be copied.
  /** @brief Test whether this object owns a preparation.
   * @return False after moving the preparation away.
   */
  [[nodiscard]] bool valid() const noexcept;
  /** @brief Borrow complete cells until move/destruction.
   * @return Immutable cell buffer; requires valid().
   */
  [[nodiscard]] const CellBuffer &cells() const noexcept;
  /** @brief Borrow final visible fragments until move/destruction.
   * @return Immutable placements with composed clips, empty after move.
   */
  [[nodiscard]] std::span<const RasterCommand> rasters() const noexcept;
  /** @brief Read captured graphics metrics.
   * @return Owning geometry, or zero geometry after move.
   */
  [[nodiscard]] RasterPaintGeometry geometry() const noexcept;
  /** @brief Read structural validity metadata.
   * @return Owning stamp, or zero stamp after move.
   */
  [[nodiscard]] SceneStamp stamp() const noexcept;
  /** @brief Read source publication metadata.
   * @return Source sequence, or zero after move.
   */
  [[nodiscard]] std::uint64_t publication() const noexcept;

private:
  explicit PreparedScene(std::unique_ptr<detail::PreparedSceneState> state) noexcept;
  friend std::expected<PreparedScene, SceneError> prepareSceneFrame(const SceneFrame &, std::stop_token);
  std::unique_ptr<detail::PreparedSceneState> state_;
};

/** @brief Resolve opaque cell-box/raster overlap without terminal I/O or protocol encoding.
 * @param frame Stable owning snapshot, borrowed only until this synchronous call returns.
 * @param stop Cooperative cancellation checked between operations and at most 4096 work units apart.
 * @return Independent cells/visible image leases, or failure with no partial preparation.
 * @note Equal z values retain emission order. Upper raster touching a lower grapheme clears
 * its complete footprint; upper text/fill excludes raster pixels from complete painted cells.
 * Geometry, tiles, metadata and work are bounded. No reference into frame survives success.
 */
[[nodiscard]] std::expected<PreparedScene, SceneError> prepareSceneFrame(const SceneFrame &frame,
                                                                         std::stop_token stop = {});
} // namespace portals
