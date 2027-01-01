// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/diff.hpp>
#include <portals/scene_frame.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <stop_token>

namespace portals {
class SourceBudget;

/** @brief Immutable terminal-specific raster qualification, supplied by a trusted renderer. */
struct RasterWriterProfile {
  std::uint64_t identity{};            ///< Nonzero immutable profile identity, matching SceneStamp::profile.
  std::uint64_t capability_revision{}; ///< Nonzero qualification revision, matching SceneStamp::capability.
  bool cell_write_erases_graphics{};   ///< Qualified complete cell writes erase graphics in those cells.
  bool transparent_subcell_padding{};  ///< Qualified payload padding never paints outside a requested clip.
  bool screen_clear_erases_graphics{}; ///< Qualified full-screen clear removes old graphics after viewport changes.
  bool screen_origin{}; ///< Payload uses absolute screen coordinates; otherwise it starts at the clip's cell cursor.
  /** @brief Opt-in qualification for opaque updates without preliminary cell erasure.
   * Each payload must paint every pixel of its final clip opaquely, replacing prior graphics there;
   * transparent positioning/padding must leave everything outside the clip untouched.
   * Palette or auxiliary state changes must not recolor retained pixels outside that clip.
   * False retains conservative cell-row cleanup. This is not an atomic-presentation guarantee.
   */
  bool opaque_raster_updates{};

  /** @brief Compare the complete immutable qualification.
   * @param other Profile to compare.
   * @return Whether identity, revision, origin policy and qualification flags all match.
   */
  bool operator==(const RasterWriterProfile &other) const noexcept = default;
};

/** @brief Preparation/admission failure with no borrowed error text. */
enum class SceneWriterErrorKind {
  INVALID_ARGUMENT,    ///< Empty payload, moved-from scene, or invalid configured bound.
  UNSUPPORTED_PROFILE, ///< The renderer lacks the required terminal qualification.
  STALE_SCENE,         ///< Structural stamps or graphics geometry no longer match.
  RESOURCE_LIMIT,      ///< Exact retained encoding/scratch allocation would exceed its cap.
  WORK_LIMIT,          ///< The preparation batch's work cap would be exceeded.
  CANCELLED,           ///< Preparation stopped without publishing a partial result.
  PREPARATION_FAILED,  ///< A trusted provider threw a non-allocation exception.
  ALLOCATION_FAILURE,  ///< An owning allocation failed.
  PENDING,             ///< The previous immutable output suffix has not completed.
  POISONED,            ///< Unknown output effects permanently prohibit further output.
  FRAME_LIMIT,         ///< A cell frame exceeds its configured storage cap.
  OUTPUT_LIMIT         ///< The complete terminal transaction exceeds its byte cap.
};

/** @brief Owning failure diagnostic, independent of scene/provider lifetimes. */
struct SceneWriterError {
  SceneWriterErrorKind kind{SceneWriterErrorKind::INVALID_ARGUMENT}; ///< Failure category.
  RasterResourceId id{};                                             ///< Related resource, or zero when unavailable.
};

/** @brief Global resident preparation caps and an independent work cap for each batch.
 * Encoded/scratch allocations share the configured domain quota across every batch.
 * Metadata reservations may remain with a batch's final payload lease; they are
 * conservative logical charges, excluding allocator and shared-owner overhead.
 */
struct RasterPreparationLimits {
  std::size_t max_encoded_bytes{32 * 1024 * 1024}; ///< Retained encoded allocations across the domain.
  std::size_t max_scratch_bytes{32 * 1024 * 1024}; ///< Concurrent scratch allocations across the domain.
  std::size_t max_work{64 * 1024 * 1024};          ///< Per-batch byte visits/copies, texel samples and emitted bytes.
  std::size_t max_allocations{128};                ///< Concurrent encoded/scratch records across the domain.
  std::size_t max_metadata_bytes{4 * 1024 * 1024}; ///< Retained domain/batch/envelope/allocation record bytes.
  std::shared_ptr<SourceBudget> budget{}; ///< Optional root; reserves the complete encoded/scratch/metadata quota.
};

namespace detail {
struct RasterPreparationDomainState;
struct RasterPreparationState;
class RasterWorkLease;
struct RasterPreparationStorage;
struct PreparedSceneOutputState;
struct SceneFrameWriterState;
} // namespace detail

class RasterPayload;
class PreparedSceneOutput;
class RasterRenderer;

/** @brief Owning global preparation ledger snapshot; allocator/control-block overhead is excluded. */
struct RasterPreparationUsage {
  std::size_t encoded_bytes{};  ///< Retained exact encoded allocations across all batches and aliases.
  std::size_t scratch_bytes{};  ///< Retained exact scratch allocations across all batches.
  std::size_t metadata_bytes{}; ///< Logical domain/batch/envelope/allocation reservations.
  std::size_t allocations{};    ///< Concurrent encoded/scratch allocation records.
};

/** @brief Copyable preparation domain, shared by ready, pending and committed frames.
 * Each physical SDK allocation has one charge until its last real lease is destroyed.
 * Creating another batch does not create another resident quota. Domain handles and
 * allocation destruction are thread-safe on distinct objects; no UI affinity or I/O.
 */
class RasterPreparationDomain {
public:
  /** @brief Construct an invalid handle, suitable for explicit later configuration. */
  RasterPreparationDomain() noexcept = default;
  /** @brief Create a bounded shared preparation domain.
   * @param limits Global resident/metadata/allocation caps and per-batch work cap.
   * @return Owning domain or explicit argument/resource/allocation error.
   */
  [[nodiscard]] static std::expected<RasterPreparationDomain, SceneWriterError>
  create(RasterPreparationLimits limits = {});
  /** @brief Test whether this handle owns a domain.
   * @return Whether the domain is valid.
   */
  [[nodiscard]] bool valid() const noexcept;
  /** @brief Read immutable configured limits.
   * @return Owning limit values, or all-zero limits for an invalid handle.
   */
  [[nodiscard]] RasterPreparationLimits limits() const noexcept;
  /** @brief Read synchronized global charges, including admitted reservations.
   * @return Owning ledger snapshot, or zeros for an invalid handle.
   */
  [[nodiscard]] RasterPreparationUsage usage() const noexcept;

  /** @brief Observe the optional shared admission root without allocating.
   * @return Root retaining the complete preparation quota until the last domain or payload alias retires.
   * This conservative reservation covers preparation storage only; writer/terminal transport buffers have
   * their own output-capacity limits and are not included in this quota.
   */
  [[nodiscard]] std::shared_ptr<SourceBudget> budget() const noexcept;

private:
  friend class RasterPreparation;
  friend class SceneFrameWriter;
  friend std::expected<PreparedSceneOutput, SceneWriterError>
  prepareSceneOutput(PreparedScene &&, std::shared_ptr<RasterRenderer>, RasterPreparationDomain, std::stop_token);
  explicit RasterPreparationDomain(std::shared_ptr<detail::RasterPreparationDomainState> state) noexcept;
  std::shared_ptr<detail::RasterPreparationDomainState> state_;
};

/** @brief Exact owning allocation issued by a preparation batch; no UI or transport affinity. */
class RasterPreparationBuffer {
public:
  /** @brief Release the allocation and its budget charge. */
  ~RasterPreparationBuffer();
  /** @brief Move ownership and invalidate the source.
   * @param other Buffer to transfer.
   */
  RasterPreparationBuffer(RasterPreparationBuffer &&other) noexcept;
  /** @brief Replace ownership and release the previous allocation.
   * @param other Buffer to transfer; self-move is supported.
   * @return This buffer.
   */
  RasterPreparationBuffer &operator=(RasterPreparationBuffer &&other) noexcept;
  RasterPreparationBuffer(const RasterPreparationBuffer &) = delete; ///< Writable allocations have one owner.
  RasterPreparationBuffer &operator=(const RasterPreparationBuffer &) = delete; ///< No writable aliases.
  /** @brief Borrow writable bytes until moving, sealing or destroying this buffer.
   * @return Exact allocated span, or empty after move.
   */
  [[nodiscard]] std::span<std::uint8_t> bytes() noexcept;
  /** @brief Seal encoded storage; scratch cannot become a protocol payload.
   * @return Immutable payload, or error retaining this allocation unchanged.
   */
  [[nodiscard]] std::expected<RasterPayload, SceneWriterError> seal() &&;

private:
  friend class RasterPreparation;
  explicit RasterPreparationBuffer(std::unique_ptr<detail::RasterPreparationStorage> storage) noexcept;
  std::unique_ptr<detail::RasterPreparationStorage> storage_;
};

/** @brief Immutable protocol-only image payload; contains no SDK cursor/erase commands.
 * A trusted provider supplies the protocol's self-contained image envelope/palette. This
 * interface is not a sandbox for arbitrary terminal bytes. The last owner releases the
 * exact allocation charge; allocator/shared-owner bookkeeping is excluded from that charge.
 */
class RasterPayload {
public:
  /** @brief Construct an empty, invalid payload. */
  RasterPayload() noexcept = default;
  /** @brief Borrow immutable encoded bytes while this or another alias retains them.
   * @return Exact protocol payload, or empty for an invalid payload.
   */
  [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept;
  /** @brief Test whether encoded storage is retained.
   * @return Whether this payload owns a nonempty encoded allocation.
   */
  [[nodiscard]] bool valid() const noexcept;

private:
  friend class RasterPreparationBuffer;
  friend class SceneFrameWriter;
  friend std::expected<PreparedSceneOutput, SceneWriterError>
  prepareSceneOutput(PreparedScene &&, std::shared_ptr<RasterRenderer>, RasterPreparationDomain, std::stop_token);
  explicit RasterPayload(std::shared_ptr<const detail::RasterPreparationStorage> storage) noexcept;
  std::shared_ptr<const detail::RasterPreparationStorage> storage_;
};

/** @brief Per-call bounded allocation/work services; never exposes a committed baseline.
 * One provider call sequence mutates this object. Payload/storage leases may outlive it.
 * Cancellation does not release a charge while any real allocation owner remains alive.
 */
class RasterPreparation {
public:
  /** @brief Create standalone bounded services with their own resident domain.
   * @param limits Global encoded/scratch/metadata caps and per-batch work cap.
   * @param stop Cooperative cancellation checked before allocations and work reservations.
   * @throws SceneWriterError If domain/metadata admission is invalid or full.
   * @throws std::bad_alloc If budget bookkeeping allocation fails.
   */
  explicit RasterPreparation(RasterPreparationLimits limits = {}, std::stop_token stop = {});
  /** @brief Borrow a global ledger for one independent work/cancellation batch.
   * @param domain Owning global resident quota retained by every allocation lease.
   * @param stop Cooperative batch cancellation.
   * @throws SceneWriterError If domain/metadata admission is invalid or full.
   * @throws std::bad_alloc If budget bookkeeping allocation fails.
   */
  explicit RasterPreparation(RasterPreparationDomain domain, std::stop_token stop = {});
  RasterPreparation(const RasterPreparation &) = delete; ///< Services are borrowed only during the provider call.
  RasterPreparation &operator=(const RasterPreparation &) = delete; ///< No escaping copies of mutable services.
  /** @brief Allocate exact zero-initialized encoded storage, charging initialization work.
   * @param bytes Positive allocation size; all encoded allocations share one cap.
   * @param stop Additional provider cancellation, checked together with the batch token during initialization.
   * @return Exclusive mutable storage or explicit error without increasing charges.
   */
  [[nodiscard]] std::expected<RasterPreparationBuffer, SceneWriterError> allocateEncoded(std::size_t bytes,
                                                                                         std::stop_token stop = {});
  /** @brief Allocate exact zero-initialized scratch storage, charging initialization work.
   * @param bytes Positive allocation size; only simultaneously retained scratch is charged.
   * @param stop Additional provider cancellation, checked together with the batch token during initialization.
   * @return Exclusive mutable scratch or explicit error without increasing charges.
   */
  [[nodiscard]] std::expected<RasterPreparationBuffer, SceneWriterError> allocateScratch(std::size_t bytes,
                                                                                         std::stop_token stop = {});
  /** @brief Reserve logical work before visiting/copying/emitting bytes or sampling texels.
   * @param units Conservative upper bound; bilinear sampling counts every sampled texel.
   * @return Success or work/cancellation error; cancellation checks occur at reservations.
   * @note Provider loops must reserve in chunks no larger than 4096 units and check between calls.
   */
  [[nodiscard]] std::expected<void, SceneWriterError> spend(std::size_t units) noexcept;

private:
  friend class detail::RasterWorkLease;
  // Only an owning internal lease may return its unused, successfully reserved work.
  void refundWork(std::size_t units) noexcept;
  friend std::expected<PreparedSceneOutput, SceneWriterError>
  prepareSceneOutput(PreparedScene &&, std::shared_ptr<RasterRenderer>, RasterPreparationDomain, std::stop_token);
  std::expected<RasterPreparationBuffer, SceneWriterError> allocate(std::size_t bytes, bool encoded,
                                                                    std::stop_token stop);
  std::shared_ptr<detail::RasterPreparationState> state_;
};

/** @brief Trusted native protocol preparation; implementations support concurrent independent calls.
 * No terminal I/O, committed baseline, cursor positioning or erase commands are allowed.
 * State is per-call or internally synchronized; no SDK lock is held on entry. Destruction
 * is worker-safe and performs no output. Runtime unloading and a plugin ABI are not promised.
 */
class RasterRenderer {
public:
  virtual ~RasterRenderer() = default; ///< Release provider state without terminal output.
  /** @brief Read immutable terminal qualification without I/O.
   * @return Owning profile frozen for the selected writer's lifetime.
   */
  [[nodiscard]] virtual RasterWriterProfile profile() const noexcept = 0;
  /** @brief Encode one final visible fragment, preserving source/destination scaling and clip.
   * @param command Immutable owning placement borrowed synchronously; do not retain the reference.
   * @param preparation Whole-batch allocation/work services; no uncharged retained encoder cache.
   * @param stop Cooperative token; check at most 4096 logical work units apart.
   * @return Immutable protocol payload using preparation's encoded allocation, or owning error.
   */
  [[nodiscard]] virtual std::expected<RasterPayload, SceneWriterError>
  prepare(const RasterCommand &command, RasterPreparation &preparation, std::stop_token stop) = 0;
};

/** @brief Owning baseline-independent cells, placements, protocol payloads and provider lease. */
class PreparedSceneOutput {
public:
  /** @brief Release storage without output or waiting for a worker. */
  ~PreparedSceneOutput();
  /** @brief Transfer complete preparation and invalidate source.
   * @param other Preparation to transfer.
   */
  PreparedSceneOutput(PreparedSceneOutput &&other) noexcept;
  /** @brief Replace preparation ownership.
   * @param other Preparation to transfer; self-move is supported.
   * @return This preparation.
   */
  PreparedSceneOutput &operator=(PreparedSceneOutput &&other) noexcept;
  PreparedSceneOutput(const PreparedSceneOutput &) = delete;            ///< One owning envelope.
  PreparedSceneOutput &operator=(const PreparedSceneOutput &) = delete; ///< No envelope copies.
  /** @brief Test whether the preparation is retained.
   * @return False after moving it away.
   */
  [[nodiscard]] bool valid() const noexcept;
  /** @brief Borrow immutable scene until move/destruction.
   * @return Complete prepared scene; requires valid().
   */
  [[nodiscard]] const PreparedScene &scene() const noexcept;

private:
  friend class SceneFrameWriter;
  friend std::expected<PreparedSceneOutput, SceneWriterError>
  prepareSceneOutput(PreparedScene &&, std::shared_ptr<RasterRenderer>, RasterPreparationDomain, std::stop_token);
  explicit PreparedSceneOutput(std::unique_ptr<detail::PreparedSceneOutputState> state) noexcept;
  std::unique_ptr<detail::PreparedSceneOutputState> state_;
};

/** @brief Prepare protocol payloads independently of any committed terminal generation.
 * @param scene Owning composed frame, consumed only on success.
 * @param renderer Shared trusted provider retained through prepared/pending/committed leases.
 * @param domain Shared global preparation quota; writer must use this same domain.
 * @param stop Cooperative cancellation; no partial preparation is published.
 * @return Owning preparation or failure preserving scene and all writer state.
 */
[[nodiscard]] std::expected<PreparedSceneOutput, SceneWriterError>
prepareSceneOutput(PreparedScene &&scene, std::shared_ptr<RasterRenderer> renderer, RasterPreparationDomain domain,
                   std::stop_token stop = {});

/** @brief Explicit mixed-output configuration; legacy FrameWriter defaults remain unchanged. */
struct SceneFrameWriterOptions {
  FrameWriterLimits limits{64 * 1024 * 1024, 64 * 1024 * 1024, ColorMode::TRUE_COLOR}; ///< Batch/cell caps and palette.
  RasterPaintGeometry geometry{};      ///< Frozen positive geometry/domain/revision, never guessed font metrics.
  RasterPreparationDomain preparation; ///< Shared global ledger used by every prepared/pending/committed batch.
  RasterWriterProfile profile{};       ///< Frozen terminal qualification and renderer identity.
  std::size_t output_capacity_bytes{}; ///< Explicit host transport batch capacity; zero is invalid.
  std::size_t max_transaction_work{64 * 1024 * 1024}; ///< Whole transaction comparison/encoding/copy work cap.
  /** @brief Opt into one DEC2026 synchronized-output envelope per nonempty transaction.
   * The exclusive host must support this mode and reset it after joining output on close
   * (native terminals use TerminalOptions::own_synchronized_output). Partial writes retain
   * the exact envelope suffix. Host watchdogs may expose intermediate output; this is not
   * an atomic-presentation or physical-display-completion guarantee.
   */
  bool synchronized_updates{};
};

/** @brief Validate mixed output configuration without opening a terminal or doing I/O.
 * @param options Explicit geometry, qualified profile and aligned transport/writer capacities.
 * @return Success or unsupported/invalid configuration error.
 */
[[nodiscard]] std::expected<void, SceneWriterError>
validateSceneWriterOptions(const SceneFrameWriterOptions &options) noexcept;

/** @brief One executor's exclusive mixed scene output owner; never nests a competing FrameWriter.
 * submit has no I/O and constructs state-dependent damage against the current committed
 * generation only after pending completion. Known stops retain exact suffixes. Unknown
 * progress poisons all committed belief. Destruction performs no flush/join; the host must
 * quiesce the transport before any replacement owner. DCS recovery needs a separately
 * qualified profile or fresh parser: the cell encoder's CAN guarantee is insufficient.
 */
class SceneFrameWriter {
public:
  /** @brief Borrow exclusive output with explicit configuration; allocation may throw.
   * @param output Stable transport outliving this writer, with no competing submissions.
   * @param options Validated immutable configuration; submit also checks it before admission.
   * @param diagnostics Optional shared metadata recorder; records no terminal payload bytes.
   */
  explicit SceneFrameWriter(FrameOutput &output, SceneFrameWriterOptions options,
                            std::shared_ptr<Diagnostics> diagnostics = {});
  /** @brief Release retained frames and buffers without output. */
  ~SceneFrameWriter();
  SceneFrameWriter(const SceneFrameWriter &) = delete;            ///< Exclusive transport owner.
  SceneFrameWriter &operator=(const SceneFrameWriter &) = delete; ///< Exclusive transport owner.
  /** @brief Admit one immutable preparation, without output or changing a rejected caller.
   * @param frame Baseline-independent scene and payloads, moved only on successful admission.
   * @param current Current structural validity; newer publication alone does not invalidate frame.
   * @param context Owning diagnostic frame token.
   * @return Success or explicit busy/stale/configuration/encoding/limit failure.
   */
  [[nodiscard]] std::expected<void, SceneWriterError> submit(PreparedSceneOutput &&frame, SceneStamp current,
                                                             DiagnosticContext context = {});
  /** @brief Admit legacy cells and clear graphics retained by the previous mixed scene.
   * @param frame Owning desired cells, moved only on successful admission.
   * @param context Owning diagnostic frame token.
   * @return Success or explicit busy/configuration/encoding/limit failure.
   */
  [[nodiscard]] std::expected<void, SceneWriterError> submit(CellBuffer &&frame, DiagnosticContext context = {});
  /** @brief Advance the exact transport-owned suffix and commit once on complete consistent progress.
   * @param deadline Absolute monotonic transport deadline.
   * @param stop Cooperative cancellation; known stop/deadline retains the immutable pending frame.
   * @return This call's progress; errors poison state, and exceptions poison before propagating.
   */
  [[nodiscard]] TerminalWrite flush(TerminalDeadline deadline, std::stop_token stop = {});
  /** @brief Borrow historical fully transmitted cells, never a display acknowledgement.
   * @return Cells until successful submit/completing flush/destruction, or null initially/after poison.
   */
  [[nodiscard]] const CellBuffer *committedFrame() const noexcept;
  /** @brief Test whether an immutable transaction still needs completion.
   * @return Whether pending output exists.
   */
  [[nodiscard]] bool pending() const noexcept;
  /** @brief Test whether uncertain effects permanently prohibit further output.
   * @return Whether the writer is poisoned.
   */
  [[nodiscard]] bool poisoned() const noexcept;

private:
  std::unique_ptr<detail::SceneFrameWriterState> state_;
};
} // namespace portals
