// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/raster.hpp>

#include <optional>

namespace portals {
/** @brief Admission of an immutable publication, independent of writer admission. */
enum class FramePublishResult {
  ACCEPTED,       ///< No unstarted publication was replaced.
  REPLACED_LATEST ///< The previous unstarted publication released its own image pin.
};

/** @brief First source-close cause, independent of presentation progress. */
enum class FrameSourceCause {
  OPEN,            ///< The source still admits publications.
  EOF_REACHED,     ///< The producer explicitly finished normally.
  SOURCE_FAILED,   ///< The producer reported an owning failure.
  CANCELLED,       ///< Stop or consumer retirement closed admission.
  SOURCE_ABANDONED ///< An open producer was destroyed or overwritten.
};

/** @brief Exactly one terminal presentation decision for a stream. */
enum class FramePresentationStatus {
  DRAINED,              ///< EOF and the final sequence fully committed, including zero-frame EOF.
  SKIPPED_NOT_ATTACHED, ///< EOF arrived before the single attachment.
  SKIPPED_NOT_VISIBLE,  ///< EOF arrived while the view could not present.
  CANCELLED,            ///< The view was stopped or retired.
  FAILED                ///< Source, preparation or output failed.
};

/** @brief Owning terminal observation; later source changes cannot rewrite it. */
struct FramePresentationOutcome {
  FramePresentationStatus status{FramePresentationStatus::CANCELLED}; ///< Presentation decision.
  FrameSourceCause source{FrameSourceCause::OPEN};                    ///< Source cause at completion.
  std::optional<RasterError> source_error;                            ///< Original owning source error.
  std::optional<RasterError> presentation_error;                      ///< Owning presentation failure and phase.
};

/** @brief Thread-safe owning snapshot, without mutable UI references. */
struct FrameStreamSnapshot {
  FrameSourceCause source{FrameSourceCause::OPEN}; ///< Current first source cause.
  std::optional<RasterError> source_error;         ///< Original source failure, if supplied.
  std::uint64_t last_sequence{};                   ///< Last successfully admitted publication, initially zero.
  std::uint64_t committed_sequence{};              ///< Last sequence acknowledged after full output commit.
  bool attached{};                                 ///< Whether the single allowed attachment was used.
  bool consumer_alive{};                           ///< Whether the consumer still admits host work.
  std::optional<FramePresentationOutcome> outcome; ///< First terminal presentation decision.
  /** @brief Distinct source publications acknowledged after complete writer output.
   * Sequence gaps count once; repainting the same sequence does not add a frame.
   * This is not a display-presentation acknowledgement.
   */
  std::uint64_t committed_frames{};
};

/** @brief Owning image and source sequence transferred to host preparation. */
struct FramePublication {
  RasterImage image;        ///< Immutable domain storage, charged once regardless of aliases.
  std::uint64_t sequence{}; ///< Positive monotonically increasing publication identity.
};

namespace detail {
struct FrameStreamState;
struct FrameMetadataCharge;
struct FrameStreamAccess;
} // namespace detail

/** @brief Move-only source endpoint; publishes never wait for UI, encoder or terminal I/O.
 * Distinct endpoint operations synchronize through bounded channel state. Moving or destroying
 * the same wrapper concurrently with its methods requires external synchronization.
 */
class FrameProducer {
public:
  /** @brief Construct an empty, closed endpoint. */
  FrameProducer() noexcept = default;
  FrameProducer(const FrameProducer &) = delete;
  FrameProducer &operator=(const FrameProducer &) = delete;

  /** @brief Transfer endpoint ownership, emptying the source.
   * @param other Endpoint to consume.
   */
  FrameProducer(FrameProducer &&other) noexcept;

  /** @brief Abandon this open source, then transfer ownership.
   * @param other Endpoint to consume.
   * @return This endpoint after transfer.
   */
  FrameProducer &operator=(FrameProducer &&other) noexcept;

  /** @brief Close an open source as SOURCE_ABANDONED, without joining workers. */
  ~FrameProducer();

  /** @brief Retain one immutable image, replacing only the unstarted publication.
   * @param image Valid image from the channel's domain; ownership remains with the caller.
   * @return Admission result or a typed error preserving the previous latest and sequence.
   * Before attachment, the admitted channel itself latches the wake; attachment must reserve
   * a terminal-capable wake before exposing the consumer to a host.
   */
  [[nodiscard]] std::expected<FramePublishResult, RasterError> publish(const RasterImage &image);

  /** @brief Close normally and wake the reserved terminal path.
   * @return Success, ALREADY_CLOSED for repeated close, or CLOSED for an empty endpoint.
   */
  [[nodiscard]] std::expected<void, RasterError> finish() noexcept;

  /** @brief Close with an owning source failure, preserving its phase and identity.
   * @param error Original failure; retained by value.
   * @return Success, ALREADY_CLOSED for repeated close, or CLOSED for an empty endpoint.
   */
  [[nodiscard]] std::expected<void, RasterError> fail(RasterError error) noexcept;

  /** @brief Request source cancellation without waiting for application decoder cleanup.
   * @return Success, ALREADY_CLOSED for repeated close, or CLOSED for an empty endpoint.
   */
  [[nodiscard]] std::expected<void, RasterError> cancel() noexcept;

private:
  friend class RasterContext;
  explicit FrameProducer(std::shared_ptr<detail::FrameStreamState> state) noexcept;
  std::shared_ptr<detail::FrameStreamState> state_;
};

/** @brief Move-only consumer; destruction retires admission without joining workers. */
class FrameConsumer {
public:
  /** @brief Construct an empty consumer. */
  FrameConsumer() noexcept = default;
  FrameConsumer(const FrameConsumer &) = delete;
  FrameConsumer &operator=(const FrameConsumer &) = delete;

  /** @brief Transfer the single consumer endpoint.
   * @param other Endpoint to consume and empty.
   */
  FrameConsumer(FrameConsumer &&other) noexcept;

  /** @brief Retire this consumer, then transfer the single endpoint.
   * @param other Endpoint to consume and empty.
   * @return This consumer after transfer.
   */
  FrameConsumer &operator=(FrameConsumer &&other) noexcept;

  /** @brief Retire admission and release host wake ownership without waiting. */
  ~FrameConsumer();

  /** @brief Observe source and presentation state without borrowing channel storage.
   * @return Owning snapshot; a default closed snapshot for an empty consumer.
   */
  [[nodiscard]] FrameStreamSnapshot snapshot() const noexcept;

private:
  friend class RasterContext;
  friend struct detail::FrameStreamAccess;
  explicit FrameConsumer(std::shared_ptr<detail::FrameStreamState> state) noexcept;
  std::shared_ptr<detail::FrameStreamState> state_;
};

/** @brief Pair of endpoints sharing one bounded domain-accounted mailbox. */
struct FrameStream {
  FrameProducer producer; ///< Unique source ownership; destruction abandons an open source.
  FrameConsumer consumer; ///< Unique host consumer, including one possible late attachment.
};

namespace detail {
/** @brief Internal owning worker-safe host signal, never a borrowed UI callback.
 * Implementations own a bounded terminal wake reservation for their entire lifetime.
 * Both methods are bounded, noexcept and nonreentrant: they may signal a host service but
 * must never synchronously enter channel operations or access a UI owner. Ordinary queue
 * exhaustion must never prevent notify from waking source-close observation.
 */
class FrameStreamWake {
public:
  /** @brief Release host wake ownership. */
  virtual ~FrameStreamWake() = default;

  /** @brief Guarantee the next coalesced publication signal, under the channel mutex.
   * @return False if the publication must be rejected before changing the mailbox.
   */
  [[nodiscard]] virtual bool reservePublication() noexcept = 0;

  /** @brief Signal the reserved host path after releasing the channel mutex. */
  virtual void notify() noexcept = 0;

  /** @brief Report logical retained host wake bytes, excluding this channel's registration.
   * @return Fixed ownership charge retained until the final in-flight signal releases it.
   */
  [[nodiscard]] virtual std::size_t metadataBytes() const noexcept = 0;
};

/** @brief Internal prepaid host metadata; admission precedes SDK host construction.
 * The reservation is move-only. Opaque pins can prolong the same charge without
 * retaining a UI object or invoking callbacks. Unused reservations roll back.
 */
class FrameAttachmentReservation {
public:
  FrameAttachmentReservation() noexcept = default; ///< Empty reservation.
  ~FrameAttachmentReservation();                   ///< Release prepaid metadata not retained by another pin.
  FrameAttachmentReservation(const FrameAttachmentReservation &) = delete;
  FrameAttachmentReservation &operator=(const FrameAttachmentReservation &) = delete;
  /** @param other Reservation to transfer and empty. */
  FrameAttachmentReservation(FrameAttachmentReservation &&other) noexcept;
  /** @param other Reservation replacing this one after its charge is released.
   * @return This reservation; self-move preserves it.
   */
  FrameAttachmentReservation &operator=(FrameAttachmentReservation &&other) noexcept;
  /** @return Whether prepaid admission is available for attachment. */
  [[nodiscard]] bool valid() const noexcept;
  /** @brief Retain metadata until host storage and in-flight signals have both retired.
   * @return Worker-safe opaque accounting owner; empty for an empty reservation.
   * It owns no UI callback, node, channel or pixel storage. No allocation occurs.
   */
  [[nodiscard]] std::shared_ptr<const void> metadataPin() const noexcept;

private:
  friend struct FrameStreamAccess;
  FrameAttachmentReservation(std::shared_ptr<FrameStreamState> state, std::shared_ptr<FrameMetadataCharge> charge,
                             std::size_t host_bytes) noexcept;
  std::shared_ptr<FrameStreamState> state_;
  std::shared_ptr<FrameMetadataCharge> charge_;
  std::size_t host_bytes_{};
};

/** @brief Internal bridge; the host owns UI affinity, worker admission and output progress. */
struct FrameStreamAccess {
  /** @brief Reserve channel/domain metadata before constructing SDK-owned host objects.
   * @param consumer Single live endpoint which has not attached.
   * @param domain_id Required host domain identity.
   * @param host_bytes Fixed logical host ownership bytes, including UI bookkeeping kept by metadataPin().
   * @return Prepaid reservation or typed rejection before allocation/growth. No attachment is committed.
   */
  [[nodiscard]] static std::expected<FrameAttachmentReservation, RasterError>
  reserveAttachment(FrameConsumer &consumer, std::uint64_t domain_id, std::size_t host_bytes);
  /** @brief Commit a prepaid attachment without charging the same host storage twice.
   * @param consumer Endpoint admitted by reservation.
   * @param reservation Prepaid admission, consumed when registration storage is created.
   * @param wake Owning host signal; metadataBytes() must equal the admitted host bytes.
   * @return Success or typed failure. Rejection preserves the unused consumer attachment;
   * registration/wake failure may consume the reservation and releases its unpinned charge.
   */
  [[nodiscard]] static std::expected<void, RasterError>
  attach(FrameConsumer &consumer, FrameAttachmentReservation &&reservation, std::shared_ptr<FrameStreamWake> wake);
  /** @brief Attach once after reserving a terminal-capable host wake.
   * @param consumer Single endpoint, including an endpoint already closed by source EOF.
   * @param domain_id Expected host resource domain identity.
   * @param wake Owning signal capability with no borrowed UI lifetime.
   * @return Success or a typed failure preserving the unused attachment on rejection.
   */
  [[nodiscard]] static std::expected<void, RasterError> attach(FrameConsumer &consumer, std::uint64_t domain_id,
                                                               std::shared_ptr<FrameStreamWake> wake);

  /** @brief Transfer the freshest unstarted publication to host preparation.
   * @param consumer Attached live endpoint.
   * @return Owning publication, or empty when no publication is ready.
   */
  [[nodiscard]] static std::optional<FramePublication> takeLatest(const FrameConsumer &consumer) noexcept;

  /** @brief Acknowledge a fully committed sequence, never merely a taken/prepared image.
   * @param consumer Attached endpoint.
   * @param sequence Previously taken source sequence, monotonically advancing.
   * @return Whether the sequence was valid and accepted.
   */
  [[nodiscard]] static bool markCommitted(const FrameConsumer &consumer, std::uint64_t sequence) noexcept;

  /** @brief Store the first terminal result; DRAINED requires final output acknowledgement.
   * @param consumer Endpoint whose owning outcome survives UI retirement.
   * @param status Requested terminal decision.
   * @param error Owning presentation failure with its actual processing phase.
   * @return Whether this call stored the first valid terminal outcome.
   */
  [[nodiscard]] static bool completePresentation(const FrameConsumer &consumer, FramePresentationStatus status,
                                                 std::optional<RasterError> error = {}) noexcept;

  /** @brief Retire the host binding without waiting; later publications are rejected.
   * @param consumer Endpoint whose snapshot remains available after retirement.
   */
  static void detach(FrameConsumer &consumer) noexcept;
};
} // namespace detail
} // namespace portals
