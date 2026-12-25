// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>

namespace portals {
class SourceBudget;

/** @brief Positive RGB24 image dimensions, measured in pixels. */
struct RasterExtent {
  std::int32_t width{};  ///< Number of pixels in each row.
  std::int32_t height{}; ///< Number of rows.

  /** @brief Compare both dimensions.
   * @param other Dimensions to compare.
   * @return Whether width and height are equal.
   */
  bool operator==(const RasterExtent &other) const = default;
};

/** @brief Synchronously borrowed, row-major opaque RGB24 pixels. */
struct Rgb24View {
  RasterExtent extent;                 ///< Positive dimensions of the visible pixels.
  std::size_t stride{};                ///< Bytes between row starts; at least width times three.
  std::span<const std::uint8_t> bytes; ///< Input storage; the final row needs no trailing padding.
};

/** @brief Owning value identity, never derived from pointers or pixel hashes. */
struct RasterResourceId {
  std::uint64_t domain{}; ///< Nonzero process-wide domain identity; never reused.
  std::uint64_t value{};  ///< Nonzero resource identity within its domain; never reused.

  /** @brief Compare domain and resource values.
   * @param other Identity to compare.
   * @return Whether both identities identify the same resource.
   */
  bool operator==(const RasterResourceId &other) const = default;
};

/** @brief Typed raster validation, resource, lifecycle and preparation failures. */
enum class RasterErrorKind {
  INVALID_ARGUMENT,     ///< An option, byte span or empty handle is invalid.
  INVALID_GEOMETRY,     ///< Dimensions, stride, source bounds or coordinate arithmetic are invalid.
  RESOURCE_LIMIT,       ///< A configured pixel, retained-byte or metadata cap would be exceeded.
  WORK_LIMIT,           ///< Initialization or copying would exceed its operation work cap.
  ALLOCATION_FAILURE,   ///< An allocation failed after validation; reservations are rolled back.
  CLOSED,               ///< The resource domain or endpoint no longer admits the operation.
  IDENTITY_EXHAUSTED,   ///< A monotonic identity cannot advance without reuse.
  UNSUPPORTED,          ///< The selected paint host has no compatible raster extension.
  PREPARATION_FAILED,   ///< A raster extension threw a non-allocation exception.
  GEOMETRY_UNAVAILABLE, ///< The sink lacks valid explicit or negotiated graphics metrics.
  ALREADY_CLOSED,       ///< A source-close cause was already recorded.
  ALREADY_ATTACHED,     ///< The single consumer attachment was already used.
  CANCELLED             ///< The endpoint or its host requested cancellation.
};

/** @brief Processing boundary that rejected a raster operation. */
enum class RasterErrorPhase {
  VALIDATE, ///< Validate arguments before retaining or copying resources.
  ADMIT,    ///< Reserve resource capacity or seal an existing writable allocation.
  SOURCE,   ///< Read or decode an application-owned source.
  PREPARE,  ///< Prepare immutable raster data for a renderer.
  COMPOSE,  ///< Validate or compose an owning paint operation.
  SUBMIT,   ///< Admit a complete output transaction.
  FLUSH,    ///< Advance an already admitted output transaction.
  RECOVERY  ///< Recover a poisoned output session under its protocol contract.
};

/** @brief Owning failure diagnostic with no borrowed exception text. */
struct RasterError {
  RasterErrorKind kind{RasterErrorKind::INVALID_ARGUMENT}; ///< Reason for rejection.
  RasterErrorPhase phase{RasterErrorPhase::VALIDATE};      ///< Boundary that produced the error.
  RasterResourceId id{};                                   ///< Related domain/resource, or zero if unavailable.
};

/** @brief Configurable hard limits for one resource domain; every numeric limit must be positive.
 * Shared admission is additive to these limits. Metadata usage follows implementation object
 * sizes, so adding bookkeeping can change exact metadata thresholds even without a shared root.
 */
struct RasterOptions {
  std::size_t max_pixels{1920 * 1080};              ///< Maximum pixel count of one resident resource.
  std::size_t max_resource_bytes{8 * 1024 * 1024};  ///< Maximum full pixel allocation of one resource.
  std::size_t max_resident_bytes{32 * 1024 * 1024}; ///< Maximum sum of all retained pixel allocations.
  std::size_t max_metadata_bytes{4 * 1024 * 1024};  ///< Maximum logical domain/storage bookkeeping bytes.
  std::size_t max_copy_work{64 * 1024 * 1024};      ///< Maximum bytes initialized or copied by one operation.
  std::shared_ptr<SourceBudget> budget{}; ///< Optional shared byte ledger; null keeps independent domain admission.
};

/** @brief Owning snapshot of logical domain charges, including in-flight allocation reservations.
 * Pixel allocations have exact capacity. Metadata counts the domain and each retained storage
 * object once; allocator and shared-owner control-block overhead are not RSS measurements.
 */
struct RasterUsage {
  std::size_t resident_bytes{}; ///< Full SDK pixel allocations, each charged once until its last owner.
  std::size_t metadata_bytes{}; ///< Logical domain/storage object bytes, excluding caller handle copies.
  std::size_t resources{};      ///< Retained or reserved pixel storage objects.
};

namespace detail {
struct RasterDomain;
struct RasterStorage;
} // namespace detail

class WritableRaster;
struct FrameStream;

/** @brief Copyable immutable RGB24 owner, independent of context and UI lifetime.
 * Concurrent reads and copies of distinct handles are safe. Mutating the same handle requires
 * external synchronization. Empty handles return empty pixels, zero geometry and zero identity.
 */
class RasterImage {
public:
  /** @brief Construct an empty image. */
  RasterImage() noexcept = default;

  /** @brief Borrow immutable pixels while this image or another alias retains the resource.
   * @return Tight row-major RGB24 bytes, or an empty span for an empty image.
   */
  [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept;

  /** @brief Get resident image dimensions.
   * @return Pixel width and height, or zeros for an empty image.
   */
  [[nodiscard]] RasterExtent extent() const noexcept;

  /** @brief Get the distance between row starts.
   * @return Tight RGB24 row size in bytes, or zero for an empty image.
   */
  [[nodiscard]] std::size_t stride() const noexcept;

  /** @brief Get stable owning-domain resource identity.
   * @return Nonzero domain/value identity, or zero identity for an empty image.
   */
  [[nodiscard]] RasterResourceId id() const noexcept;

  /** @brief Get the root that admitted this full allocation, without allocating.
   * @return Actual shared root, or null for empty/unbudgeted images. Every image alias retains
   * the full pixel and bookkeeping charge until the final storage owner is destroyed, including
   * after context close. Raster admission uses root bytes only, not pages/work/consumers.
   */
  [[nodiscard]] std::shared_ptr<SourceBudget> budget() const noexcept;

  /** @brief Test whether this handle owns pixels.
   * @return Whether the image is nonempty.
   */
  [[nodiscard]] bool valid() const noexcept;

private:
  friend class WritableRaster;
  friend class RasterContext;
  explicit RasterImage(std::shared_ptr<const detail::RasterStorage> storage) noexcept;
  std::shared_ptr<const detail::RasterStorage> storage_;
};

/** @brief Single mutable producer owner of admitted, defined RGB24 storage.
 * No arbitrary external shared owner can be adopted. Successful seal invalidates every mutable
 * borrow; writing through an old pointer afterwards violates the caller contract. Concurrent
 * use of a writable owner requires external synchronization.
 */
class WritableRaster {
public:
  /** @brief Construct an empty writable owner. */
  WritableRaster() noexcept = default;
  WritableRaster(const WritableRaster &) = delete;
  WritableRaster &operator=(const WritableRaster &) = delete;

  /** @brief Transfer mutable ownership and empty the source.
   * @param other Owner whose pixel borrows now belong to this object.
   */
  WritableRaster(WritableRaster &&other) noexcept = default;

  /** @brief Release this storage and transfer mutable ownership.
   * @param other Owner to consume; emptied on success.
   * @return This owner after transfer.
   */
  WritableRaster &operator=(WritableRaster &&other) noexcept = default;

  /** @brief Borrow mutable pixels until successful seal, release or ownership transfer.
   * @return Tight row-major RGB24 bytes, or an empty span for an empty owner.
   */
  [[nodiscard]] std::span<std::uint8_t> pixels() noexcept;

  /** @brief Get resident buffer dimensions.
   * @return Pixel width and height, or zeros for an empty owner.
   */
  [[nodiscard]] RasterExtent extent() const noexcept;

  /** @brief Get the distance between row starts.
   * @return Tight RGB24 row size in bytes, or zero for an empty owner.
   */
  [[nodiscard]] std::size_t stride() const noexcept;

  /** @brief Test whether this owner holds mutable storage.
   * @return Whether the owner is nonempty.
   */
  [[nodiscard]] bool valid() const noexcept;

  /** @brief Publish the same allocation as immutable without allocating or copying pixels.
   * @return Owning image and an empty source on success; INVALID_ARGUMENT for an empty owner,
   * or CLOSED after domain closure. Any failure preserves the writable owner and its borrows.
   */
  [[nodiscard]] std::expected<RasterImage, RasterError> seal() &&;

private:
  friend class RasterContext;
  explicit WritableRaster(std::shared_ptr<detail::RasterStorage> storage) noexcept;
  std::shared_ptr<detail::RasterStorage> storage_;
};

/** @brief Move-only owner of a thread-safe resource admission domain; no UI or executor borrow.
 * Independent allocation, release, usage and close calls are synchronized. Moving/destroying
 * the same wrapper concurrently with its methods requires external synchronization.
 * Destruction closes admission without waiting; existing images retain pixels and accounting.
 */
class RasterContext {
public:
  RasterContext(const RasterContext &) = delete;
  RasterContext &operator=(const RasterContext &) = delete;

  /** @brief Transfer domain ownership and empty the source wrapper.
   * @param other Domain owner to consume.
   */
  RasterContext(RasterContext &&other) noexcept;

  /** @brief Close this domain, then transfer domain ownership.
   * @param other Domain owner to consume.
   * @return This context after transfer.
   */
  RasterContext &operator=(RasterContext &&other) noexcept;

  /** @brief Close admission; retained resources survive without callbacks or I/O. */
  ~RasterContext();

  /** @brief Create a bounded resource domain, translating allocation failures to typed errors.
   * @param options Positive hard limits; default values target bounded RGB24 resources.
   * @return Domain owner, INVALID_ARGUMENT for zero limits, RESOURCE_LIMIT for insufficient
   * metadata, IDENTITY_EXHAUSTED, or ALLOCATION_FAILURE. No partial domain is returned.
   */
  [[nodiscard]] static std::expected<RasterContext, RasterError> create(RasterOptions options = {});

  /** @brief Admit and allocate an exactly sized, zero-initialized tight RGB24 buffer.
   * @param extent Positive pixel dimensions, subject to resource, resident and work caps.
   * @return Mutable owner or a typed validation/admission/allocation error. Admission precedes
   * allocation and initialization; failures leave all charges unchanged.
   */
  [[nodiscard]] std::expected<WritableRaster, RasterError> makeBuffer(RasterExtent extent) const;

  /** @brief Synchronously copy borrowed RGB24 rows into immutable tight storage.
   * @param view Source unchanged during the call; padding and tail bytes are never read.
   * Minimum input size is (height-1)*stride+width*3, checked for overflow.
   * @return Owning image or a typed validation/admission/allocation error. The input is never
   * consumed or retained. One work unit is charged per copied RGB byte; padding is excluded.
   */
  [[nodiscard]] std::expected<RasterImage, RasterError> copyRgb(Rgb24View view) const;

  /** @brief Create one move-only producer and one single-attachment consumer.
   * @return Domain-accounted bounded stream or a typed admission/allocation failure.
   * Include frame_stream.hpp when using the returned endpoints.
   */
  [[nodiscard]] std::expected<FrameStream, RasterError> makeFrameStream() const;

  /** @brief Idempotently reject future admission and seal; retain all outstanding storage. */
  void close() noexcept;

  /** @brief Snapshot resource charges, including allocations currently in progress.
   * @return Owning counters; zeros for a moved-from wrapper.
   */
  [[nodiscard]] RasterUsage usage() const noexcept;

  /** @brief Get this domain's stable identity.
   * @return Nonzero domain identity, or zero for a moved-from wrapper.
   */
  [[nodiscard]] std::uint64_t domainId() const noexcept;

private:
  explicit RasterContext(std::shared_ptr<detail::RasterDomain> domain) noexcept;
  std::shared_ptr<detail::RasterDomain> domain_;
};
} // namespace portals
