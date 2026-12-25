// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/frame_stream.hpp>
#include <portals/raster.hpp>
#include <portals/source_budget.hpp>

#include <atomic>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <utility>

namespace portals {
namespace detail {
struct RasterDomain {
  RasterDomain(RasterOptions limits, std::uint64_t identity, SourceCredit credit) noexcept
      : root_credit(std::move(credit)), options(std::move(limits)), id(identity) {
    usage.metadata_bytes = sizeof(RasterDomain);
  }

  SourceCredit root_credit;
  RasterOptions options;
  std::uint64_t id;
  mutable std::mutex mutex;
  RasterUsage usage;
  std::uint64_t next_resource{1};
  bool closed{};
};

struct RasterStorage {
  RasterStorage(std::shared_ptr<RasterDomain> owner, RasterExtent dimensions, std::size_t row_bytes,
                std::size_t byte_count, RasterResourceId identity, std::unique_ptr<std::uint8_t[]> data,
                SourceCredit credit) noexcept
      : root_credit(std::move(credit)), domain(std::move(owner)), extent(dimensions), stride(row_bytes),
        size(byte_count), id(identity), pixels(std::move(data)) {
  }

  ~RasterStorage() {
    // Free pixels before publishing their capacity as available to another allocation.
    pixels.reset();

    {
      std::lock_guard lock(domain->mutex);

      domain->usage.resident_bytes -= size;
      domain->usage.metadata_bytes -= sizeof(RasterStorage);
      --domain->usage.resources;
    }
    // SourceCredit may wake capacity observers; its member destruction follows unlock.
  }

  SourceCredit root_credit;
  std::shared_ptr<RasterDomain> domain;
  RasterExtent extent;
  std::size_t stride;
  std::size_t size;
  RasterResourceId id;
  std::unique_ptr<std::uint8_t[]> pixels;
};

// Host storage and in-flight notifications share one domain charge without retaining UI owners.
struct FrameMetadataCharge {
  FrameMetadataCharge(std::shared_ptr<RasterDomain> owner, std::size_t charge, SourceCredit credit) noexcept
      : root_credit(std::move(credit)), domain(std::move(owner)), bytes(charge) {
  }

  ~FrameMetadataCharge() {
    std::lock_guard lock(domain->mutex);

    domain->usage.metadata_bytes -= bytes;
  }

  SourceCredit root_credit;
  std::shared_ptr<RasterDomain> domain;
  std::size_t bytes;
};

struct FrameWakeRegistration {
  FrameWakeRegistration(std::shared_ptr<FrameMetadataCharge> metadata, std::shared_ptr<FrameStreamWake> signal) noexcept
      : charge(std::move(metadata)), wake(std::move(signal)) {
  }

  ~FrameWakeRegistration() {
    // The last quota pin releases only after worker-safe host cleanup has returned.
    wake.reset();
    charge.reset();
  }

  std::shared_ptr<FrameMetadataCharge> charge;
  std::shared_ptr<FrameStreamWake> wake;
};

struct FrameStreamState {
  FrameStreamState(std::shared_ptr<RasterDomain> owner, SourceCredit credit) noexcept
      : root_credit(std::move(credit)), domain(std::move(owner)) {
    observation.consumer_alive = true;
  }

  ~FrameStreamState() {
    // Storage and registration release take the domain mutex themselves.
    latest.reset();
    wake.reset();

    std::lock_guard lock(domain->mutex);

    domain->usage.metadata_bytes -= sizeof(FrameStreamState);
  }

  SourceCredit root_credit;
  std::shared_ptr<RasterDomain> domain;
  mutable std::mutex mutex;
  FrameStreamSnapshot observation;
  std::optional<FramePublication> latest;
  std::uint64_t last_taken_sequence{};
  std::shared_ptr<FrameWakeRegistration> wake;
};
} // namespace detail

namespace {
constexpr std::size_t RGB_CHANNELS = 3;
// Conservative allowance per shared allocation, not an allocator/RSS measurement.
constexpr std::size_t SHARED_OWNER_BYTES = 64;
std::atomic<std::uint64_t> next_domain{1};

struct RasterLayout {
  std::size_t row_bytes;
  std::size_t pixels;
  std::size_t bytes;
};

RasterError failure(RasterErrorKind kind, RasterErrorPhase phase, RasterResourceId id = {}) noexcept {
  return {kind, phase, id};
}

std::expected<SourceCredit, RasterError> reserveRoot(const std::shared_ptr<SourceBudget> &root, std::size_t bytes,
                                                     std::size_t owners, RasterResourceId id = {}) {
  if (!root) {
    return SourceCredit{};
  }

  if (owners > (std::numeric_limits<std::size_t>::max() - bytes) / SHARED_OWNER_BYTES) {
    return std::unexpected(failure(RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT, id));
  }

  try {
    auto credit = root->reserve({bytes + owners * SHARED_OWNER_BYTES, 0, 0, 0});

    if (!credit) {
      return std::unexpected(failure(credit.error() == SourceError::NO_MEMORY ? RasterErrorKind::ALLOCATION_FAILURE
                                                                              : RasterErrorKind::RESOURCE_LIMIT,
                                     RasterErrorPhase::ADMIT, id));
    }

    return std::move(*credit);
  } catch (const std::bad_alloc &) {
    return std::unexpected(failure(RasterErrorKind::ALLOCATION_FAILURE, RasterErrorPhase::ADMIT, id));
  }
}

bool sourceFailed(FrameSourceCause cause) noexcept {
  return cause == FrameSourceCause::SOURCE_FAILED || cause == FrameSourceCause::SOURCE_ABANDONED;
}

void storeOutcome(detail::FrameStreamState &state, FramePresentationStatus status,
                  std::optional<RasterError> error = {}) noexcept {
  auto &observation = state.observation;

  observation.outcome = FramePresentationOutcome{status, observation.source, observation.source_error, error};
}

std::expected<void, RasterError> closeSource(const std::shared_ptr<detail::FrameStreamState> &state,
                                             FrameSourceCause cause, std::optional<RasterError> error = {}) noexcept {
  if (!state) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::SOURCE));
  }

  std::shared_ptr<detail::FrameWakeRegistration> wake;

  {
    std::lock_guard lock(state->mutex);
    auto &observation = state->observation;

    if (observation.source != FrameSourceCause::OPEN) {
      return std::unexpected(
        failure(RasterErrorKind::ALREADY_CLOSED, RasterErrorPhase::SOURCE, {state->domain->id, 0}));
    }

    observation.source = cause;
    observation.source_error = error;
    wake = state->wake;

    if (!observation.attached && !observation.outcome) {
      const auto status = cause == FrameSourceCause::EOF_REACHED ? FramePresentationStatus::SKIPPED_NOT_ATTACHED
                          : sourceFailed(cause)                  ? FramePresentationStatus::FAILED
                                                                 : FramePresentationStatus::CANCELLED;

      storeOutcome(*state, status);
    }
  }

  if (wake) {
    wake->wake->notify();
  }

  return {};
}

bool multiply(std::size_t left, std::size_t right, std::size_t &result) noexcept {
  if (right != 0 && left > std::numeric_limits<std::size_t>::max() / right) {
    return false;
  }

  result = left * right;

  return true;
}

std::expected<RasterLayout, RasterError> layoutFor(RasterExtent extent, RasterResourceId id) noexcept {
  if (extent.width <= 0 || extent.height <= 0) {
    return std::unexpected(failure(RasterErrorKind::INVALID_GEOMETRY, RasterErrorPhase::VALIDATE, id));
  }

  const auto width = static_cast<std::size_t>(extent.width);
  const auto height = static_cast<std::size_t>(extent.height);
  RasterLayout layout{};

  if (!multiply(width, RGB_CHANNELS, layout.row_bytes) || !multiply(width, height, layout.pixels) ||
      !multiply(layout.row_bytes, height, layout.bytes)) {
    return std::unexpected(failure(RasterErrorKind::INVALID_GEOMETRY, RasterErrorPhase::VALIDATE, id));
  }

  return layout;
}

std::expected<std::uint64_t, RasterError> issueDomainId() noexcept {
  auto candidate = next_domain.load(std::memory_order_relaxed);

  for (;;) {
    if (candidate == 0) {
      return std::unexpected(failure(RasterErrorKind::IDENTITY_EXHAUSTED, RasterErrorPhase::ADMIT));
    }

    const auto successor = candidate == std::numeric_limits<std::uint64_t>::max() ? 0 : candidate + 1;

    if (next_domain.compare_exchange_weak(candidate, successor, std::memory_order_relaxed)) {
      return candidate;
    }
  }
}

// Reservation lifetime covers every allocation failure, including shared-owner metadata.
class Reservation {
public:
  Reservation(detail::RasterDomain &owner, std::size_t bytes) noexcept : domain_(owner), bytes_(bytes) {
  }

  ~Reservation() {
    if (active_) {
      std::lock_guard lock(domain_.mutex);

      domain_.usage.resident_bytes -= bytes_;
      domain_.usage.metadata_bytes -= sizeof(detail::RasterStorage);
      --domain_.usage.resources;
    }
  }

  void commit() noexcept {
    active_ = false;
  }

private:
  detail::RasterDomain &domain_;
  std::size_t bytes_;
  bool active_{true};
};

std::expected<RasterResourceId, RasterError> reserve(detail::RasterDomain &domain, const RasterLayout &layout) {
  const RasterResourceId domain_id{domain.id, 0};
  std::lock_guard lock(domain.mutex);

  if (domain.closed) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT, domain_id));
  }

  const auto &options = domain.options;

  if (layout.pixels > options.max_pixels || layout.bytes > options.max_resource_bytes ||
      layout.bytes > options.max_resident_bytes - domain.usage.resident_bytes ||
      sizeof(detail::RasterStorage) > options.max_metadata_bytes - domain.usage.metadata_bytes) {
    return std::unexpected(failure(RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT, domain_id));
  }

  if (layout.bytes > options.max_copy_work) {
    return std::unexpected(failure(RasterErrorKind::WORK_LIMIT, RasterErrorPhase::ADMIT, domain_id));
  }

  if (domain.next_resource == 0) {
    return std::unexpected(failure(RasterErrorKind::IDENTITY_EXHAUSTED, RasterErrorPhase::ADMIT, domain_id));
  }

  const RasterResourceId id{domain.id, domain.next_resource};

  domain.next_resource =
    domain.next_resource == std::numeric_limits<std::uint64_t>::max() ? 0 : domain.next_resource + 1;
  domain.usage.resident_bytes += layout.bytes;
  domain.usage.metadata_bytes += sizeof(detail::RasterStorage);
  ++domain.usage.resources;

  return id;
}

std::expected<std::shared_ptr<detail::RasterStorage>, RasterError>
allocateStorage(const std::shared_ptr<detail::RasterDomain> &domain, RasterExtent extent, const RasterLayout &layout,
                bool initialize) {
  if (layout.bytes > std::numeric_limits<std::size_t>::max() - sizeof(detail::RasterStorage)) {
    return std::unexpected(failure(RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT, {domain->id, 0}));
  }

  auto credit = reserveRoot(domain->options.budget, layout.bytes + sizeof(detail::RasterStorage), 1, {domain->id, 0});

  if (!credit) {
    return std::unexpected(credit.error());
  }

  auto identity = reserve(*domain, layout);

  if (!identity) {
    return std::unexpected(identity.error());
  }

  Reservation reservation(*domain, layout.bytes);

  try {
    // The array has no spare capacity. Copy input needs no redundant zeroing pass.
    auto pixels =
      std::unique_ptr<std::uint8_t[]>(initialize ? new std::uint8_t[layout.bytes]() : new std::uint8_t[layout.bytes]);
    auto storage = std::make_shared<detail::RasterStorage>(domain, extent, layout.row_bytes, layout.bytes, *identity,
                                                           std::move(pixels), std::move(*credit));

    reservation.commit();

    return storage;
  } catch (const std::bad_alloc &) {
    return std::unexpected(failure(RasterErrorKind::ALLOCATION_FAILURE, RasterErrorPhase::ADMIT, *identity));
  }
}
} // namespace

RasterImage::RasterImage(std::shared_ptr<const detail::RasterStorage> storage) noexcept : storage_(std::move(storage)) {
}

std::span<const std::uint8_t> RasterImage::pixels() const noexcept {
  return storage_ ? std::span<const std::uint8_t>(storage_->pixels.get(), storage_->size)
                  : std::span<const std::uint8_t>{};
}

RasterExtent RasterImage::extent() const noexcept {
  return storage_ ? storage_->extent : RasterExtent{};
}

std::size_t RasterImage::stride() const noexcept {
  return storage_ ? storage_->stride : 0;
}

RasterResourceId RasterImage::id() const noexcept {
  return storage_ ? storage_->id : RasterResourceId{};
}

std::shared_ptr<SourceBudget> RasterImage::budget() const noexcept {
  return storage_ ? storage_->domain->options.budget : nullptr;
}

bool RasterImage::valid() const noexcept {
  return static_cast<bool>(storage_);
}

WritableRaster::WritableRaster(std::shared_ptr<detail::RasterStorage> storage) noexcept : storage_(std::move(storage)) {
}

std::span<std::uint8_t> WritableRaster::pixels() noexcept {
  return storage_ ? std::span<std::uint8_t>(storage_->pixels.get(), storage_->size) : std::span<std::uint8_t>{};
}

RasterExtent WritableRaster::extent() const noexcept {
  return storage_ ? storage_->extent : RasterExtent{};
}

std::size_t WritableRaster::stride() const noexcept {
  return storage_ ? storage_->stride : 0;
}

bool WritableRaster::valid() const noexcept {
  return static_cast<bool>(storage_);
}

std::expected<RasterImage, RasterError> WritableRaster::seal() && {
  if (!storage_) {
    return std::unexpected(failure(RasterErrorKind::INVALID_ARGUMENT, RasterErrorPhase::VALIDATE));
  }

  std::lock_guard lock(storage_->domain->mutex);

  if (storage_->domain->closed) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT, storage_->id));
  }

  return RasterImage(std::move(storage_));
}

RasterContext::RasterContext(std::shared_ptr<detail::RasterDomain> domain) noexcept : domain_(std::move(domain)) {
}

RasterContext::RasterContext(RasterContext &&other) noexcept : domain_(std::move(other.domain_)) {
}

RasterContext &RasterContext::operator=(RasterContext &&other) noexcept {
  if (this != &other) {
    close();
    domain_ = std::move(other.domain_);
  }

  return *this;
}

RasterContext::~RasterContext() {
  close();
}

std::expected<RasterContext, RasterError> RasterContext::create(RasterOptions options) {
  if (options.max_pixels == 0 || options.max_resource_bytes == 0 || options.max_resident_bytes == 0 ||
      options.max_metadata_bytes == 0 || options.max_copy_work == 0) {
    return std::unexpected(failure(RasterErrorKind::INVALID_ARGUMENT, RasterErrorPhase::VALIDATE));
  }

  if (sizeof(detail::RasterDomain) > options.max_metadata_bytes) {
    return std::unexpected(failure(RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT));
  }

  auto credit = reserveRoot(options.budget, sizeof(detail::RasterDomain), 1);

  if (!credit) {
    return std::unexpected(credit.error());
  }

  auto identity = issueDomainId();

  if (!identity) {
    return std::unexpected(identity.error());
  }

  try {
    return RasterContext(std::make_shared<detail::RasterDomain>(std::move(options), *identity, std::move(*credit)));
  } catch (const std::bad_alloc &) {
    return std::unexpected(failure(RasterErrorKind::ALLOCATION_FAILURE, RasterErrorPhase::ADMIT, {*identity, 0}));
  }
}

std::expected<WritableRaster, RasterError> RasterContext::makeBuffer(RasterExtent extent) const {
  if (!domain_) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT));
  }

  auto layout = layoutFor(extent, {domain_->id, 0});

  if (!layout) {
    return std::unexpected(layout.error());
  }

  auto storage = allocateStorage(domain_, extent, *layout, true);

  if (!storage) {
    return std::unexpected(storage.error());
  }

  return WritableRaster(std::move(*storage));
}

std::expected<RasterImage, RasterError> RasterContext::copyRgb(Rgb24View view) const {
  if (!domain_) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT));
  }

  const RasterResourceId domain_id{domain_->id, 0};
  auto layout = layoutFor(view.extent, domain_id);

  if (!layout) {
    return std::unexpected(layout.error());
  }

  std::size_t preceding_rows{};

  if (view.stride < layout->row_bytes ||
      !multiply(static_cast<std::size_t>(view.extent.height - 1), view.stride, preceding_rows) ||
      preceding_rows > std::numeric_limits<std::size_t>::max() - layout->row_bytes) {
    return std::unexpected(failure(RasterErrorKind::INVALID_GEOMETRY, RasterErrorPhase::VALIDATE, domain_id));
  }

  if (view.bytes.size() < preceding_rows + layout->row_bytes) {
    return std::unexpected(failure(RasterErrorKind::INVALID_ARGUMENT, RasterErrorPhase::VALIDATE, domain_id));
  }

  auto storage = allocateStorage(domain_, view.extent, *layout, false);

  if (!storage) {
    return std::unexpected(storage.error());
  }

  for (std::size_t row = 0; row < static_cast<std::size_t>(view.extent.height); ++row) {
    std::memcpy((*storage)->pixels.get() + row * layout->row_bytes, view.bytes.data() + row * view.stride,
                layout->row_bytes);
  }

  // Admission is the linearization point: an already accepted synchronous copy may finish
  // after close. It retains no mutable external aliases and does not need another admission.
  return RasterImage(std::move(*storage));
}

void RasterContext::close() noexcept {
  if (domain_) {
    std::lock_guard lock(domain_->mutex);

    domain_->closed = true;
  }
}

RasterUsage RasterContext::usage() const noexcept {
  if (!domain_) {
    return {};
  }

  std::lock_guard lock(domain_->mutex);

  return domain_->usage;
}

std::uint64_t RasterContext::domainId() const noexcept {
  return domain_ ? domain_->id : 0;
}

std::expected<FrameStream, RasterError> RasterContext::makeFrameStream() const {
  if (!domain_) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT));
  }

  const RasterResourceId id{domain_->id, 0};

  auto credit = reserveRoot(domain_->options.budget, sizeof(detail::FrameStreamState), 1, id);

  if (!credit) {
    return std::unexpected(credit.error());
  }

  {
    std::lock_guard lock(domain_->mutex);

    if (domain_->closed) {
      return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT, id));
    }

    if (sizeof(detail::FrameStreamState) > domain_->options.max_metadata_bytes - domain_->usage.metadata_bytes) {
      return std::unexpected(failure(RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT, id));
    }

    domain_->usage.metadata_bytes += sizeof(detail::FrameStreamState);
  }

  try {
    auto state = std::make_shared<detail::FrameStreamState>(domain_, std::move(*credit));

    return FrameStream{FrameProducer(state), FrameConsumer(std::move(state))};
  } catch (const std::bad_alloc &) {
    std::lock_guard lock(domain_->mutex);

    domain_->usage.metadata_bytes -= sizeof(detail::FrameStreamState);

    return std::unexpected(failure(RasterErrorKind::ALLOCATION_FAILURE, RasterErrorPhase::ADMIT, id));
  }
}

FrameProducer::FrameProducer(std::shared_ptr<detail::FrameStreamState> state) noexcept : state_(std::move(state)) {
}

FrameProducer::FrameProducer(FrameProducer &&other) noexcept : state_(std::move(other.state_)) {
}

FrameProducer &FrameProducer::operator=(FrameProducer &&other) noexcept {
  if (this != &other) {
    (void)closeSource(state_, FrameSourceCause::SOURCE_ABANDONED);
    state_ = std::move(other.state_);
  }

  return *this;
}

FrameProducer::~FrameProducer() {
  (void)closeSource(state_, FrameSourceCause::SOURCE_ABANDONED);
}

std::expected<FramePublishResult, RasterError> FrameProducer::publish(const RasterImage &image) {
  if (!state_) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT));
  }

  std::shared_ptr<detail::FrameWakeRegistration> wake;
  FramePublishResult result;
  std::optional<FramePublication> retired;

  {
    std::lock_guard lock(state_->mutex);
    auto &observation = state_->observation;
    const RasterResourceId id{state_->domain->id, 0};

    if (observation.source != FrameSourceCause::OPEN || !observation.consumer_alive) {
      return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT, id));
    }

    if (!image.valid() || image.id().domain != id.domain) {
      return std::unexpected(failure(RasterErrorKind::INVALID_ARGUMENT, RasterErrorPhase::VALIDATE, image.id()));
    }

    {
      std::lock_guard domain_lock(state_->domain->mutex);

      if (state_->domain->closed) {
        return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT, id));
      }
    }

    if (observation.last_sequence == std::numeric_limits<std::uint64_t>::max()) {
      return std::unexpected(failure(RasterErrorKind::IDENTITY_EXHAUSTED, RasterErrorPhase::ADMIT, id));
    }

    wake = state_->wake;

    if (wake && !wake->wake->reservePublication()) {
      return std::unexpected(failure(RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT, id));
    }

    result = state_->latest ? FramePublishResult::REPLACED_LATEST : FramePublishResult::ACCEPTED;
    ++observation.last_sequence;
    retired = std::move(state_->latest);
    state_->latest = FramePublication{image, observation.last_sequence};
  }

  if (wake) {
    wake->wake->notify();
  }

  return result;
}

std::expected<void, RasterError> FrameProducer::finish() noexcept {
  return closeSource(state_, FrameSourceCause::EOF_REACHED);
}

std::expected<void, RasterError> FrameProducer::fail(RasterError error) noexcept {
  return closeSource(state_, FrameSourceCause::SOURCE_FAILED, error);
}

std::expected<void, RasterError> FrameProducer::cancel() noexcept {
  return closeSource(state_, FrameSourceCause::CANCELLED);
}

FrameConsumer::FrameConsumer(std::shared_ptr<detail::FrameStreamState> state) noexcept : state_(std::move(state)) {
}

FrameConsumer::FrameConsumer(FrameConsumer &&other) noexcept : state_(std::move(other.state_)) {
}

FrameConsumer &FrameConsumer::operator=(FrameConsumer &&other) noexcept {
  if (this != &other) {
    detail::FrameStreamAccess::detach(*this);
    state_ = std::move(other.state_);
  }

  return *this;
}

FrameConsumer::~FrameConsumer() {
  detail::FrameStreamAccess::detach(*this);
}

FrameStreamSnapshot FrameConsumer::snapshot() const noexcept {
  if (!state_) {
    return {};
  }

  std::lock_guard lock(state_->mutex);

  return state_->observation;
}

detail::FrameAttachmentReservation::FrameAttachmentReservation(std::shared_ptr<FrameStreamState> state,
                                                               std::shared_ptr<FrameMetadataCharge> charge,
                                                               std::size_t host_bytes) noexcept
    : state_(std::move(state)), charge_(std::move(charge)), host_bytes_(host_bytes) {
}

detail::FrameAttachmentReservation::~FrameAttachmentReservation() = default;
detail::FrameAttachmentReservation::FrameAttachmentReservation(FrameAttachmentReservation &&other) noexcept = default;
detail::FrameAttachmentReservation &
detail::FrameAttachmentReservation::operator=(FrameAttachmentReservation &&other) noexcept = default;

bool detail::FrameAttachmentReservation::valid() const noexcept {
  return state_ && charge_;
}

std::shared_ptr<const void> detail::FrameAttachmentReservation::metadataPin() const noexcept {
  return charge_;
}

std::expected<detail::FrameAttachmentReservation, RasterError>
detail::FrameStreamAccess::reserveAttachment(FrameConsumer &consumer, std::uint64_t domain_id, std::size_t host_bytes) {
  if (!consumer.state_) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT));
  }

  auto &state = *consumer.state_;
  const RasterResourceId id{state.domain->id, 0};

  {
    std::lock_guard lock(state.mutex);

    if (!state.observation.consumer_alive) {
      return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT, id));
    }

    if (state.observation.attached) {
      return std::unexpected(failure(RasterErrorKind::ALREADY_ATTACHED, RasterErrorPhase::ADMIT, id));
    }

    if (domain_id != id.domain) {
      return std::unexpected(failure(RasterErrorKind::INVALID_ARGUMENT, RasterErrorPhase::VALIDATE, id));
    }
  }

  constexpr auto REGISTRATION_BYTES = sizeof(FrameMetadataCharge) + sizeof(FrameWakeRegistration);

  if (host_bytes > std::numeric_limits<std::size_t>::max() - REGISTRATION_BYTES) {
    return std::unexpected(failure(RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT, id));
  }

  const auto bytes = REGISTRATION_BYTES + host_bytes;
  // Back both channel shared allocations and the retained host wake's owner.
  auto credit = reserveRoot(state.domain->options.budget, bytes, 3, id);

  if (!credit) {
    return std::unexpected(credit.error());
  }

  // Root admission and its rollback must not wake observers under either raster
  // mutex. Recheck endpoint state after the independent root reservation.
  std::lock_guard lock(state.mutex);

  if (!state.observation.consumer_alive) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT, id));
  }

  if (state.observation.attached) {
    return std::unexpected(failure(RasterErrorKind::ALREADY_ATTACHED, RasterErrorPhase::ADMIT, id));
  }

  {
    std::lock_guard domain_lock(state.domain->mutex);

    if (state.domain->closed) {
      return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT, id));
    }

    if (bytes > state.domain->options.max_metadata_bytes - state.domain->usage.metadata_bytes) {
      return std::unexpected(failure(RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT, id));
    }

    state.domain->usage.metadata_bytes += bytes;
  }

  try {
    auto charge = std::make_shared<FrameMetadataCharge>(state.domain, bytes, std::move(*credit));

    return FrameAttachmentReservation(consumer.state_, std::move(charge), host_bytes);
  } catch (const std::bad_alloc &) {
    std::lock_guard domain_lock(state.domain->mutex);

    state.domain->usage.metadata_bytes -= bytes;

    return std::unexpected(failure(RasterErrorKind::ALLOCATION_FAILURE, RasterErrorPhase::ADMIT, id));
  }
}

std::expected<void, RasterError> detail::FrameStreamAccess::attach(FrameConsumer &consumer,
                                                                   FrameAttachmentReservation &&reservation,
                                                                   std::shared_ptr<FrameStreamWake> wake) {
  if (!consumer.state_ || !reservation.valid() || consumer.state_ != reservation.state_ || !wake) {
    return std::unexpected(failure(RasterErrorKind::INVALID_ARGUMENT, RasterErrorPhase::VALIDATE));
  }

  auto &state = *consumer.state_;
  std::unique_lock lock(state.mutex);
  const RasterResourceId id{state.domain->id, 0};

  if (!state.observation.consumer_alive) {
    return std::unexpected(failure(RasterErrorKind::CLOSED, RasterErrorPhase::ADMIT, id));
  }

  if (state.observation.attached) {
    return std::unexpected(failure(RasterErrorKind::ALREADY_ATTACHED, RasterErrorPhase::ADMIT, id));
  }

  if (wake->metadataBytes() != reservation.host_bytes_) {
    return std::unexpected(failure(RasterErrorKind::INVALID_ARGUMENT, RasterErrorPhase::VALIDATE, id));
  }

  std::shared_ptr<FrameWakeRegistration> registration;

  try {
    registration = std::make_shared<FrameWakeRegistration>(reservation.charge_, std::move(wake));
  } catch (const std::bad_alloc &) {
    return std::unexpected(failure(RasterErrorKind::ALLOCATION_FAILURE, RasterErrorPhase::ADMIT, id));
  }

  reservation.charge_.reset();
  reservation.state_.reset();
  reservation.host_bytes_ = 0;

  if (state.latest && !registration->wake->reservePublication()) {
    // A rejected capability may release host registration state in its destructor.
    lock.unlock();

    return std::unexpected(failure(RasterErrorKind::RESOURCE_LIMIT, RasterErrorPhase::ADMIT, id));
  }

  state.wake = registration;
  state.observation.attached = true;

  lock.unlock();
  registration->wake->notify();

  return {};
}

std::expected<void, RasterError> detail::FrameStreamAccess::attach(FrameConsumer &consumer, std::uint64_t domain_id,
                                                                   std::shared_ptr<FrameStreamWake> wake) {
  if (!wake) {
    return std::unexpected(failure(RasterErrorKind::INVALID_ARGUMENT, RasterErrorPhase::VALIDATE));
  }

  auto reservation = reserveAttachment(consumer, domain_id, wake->metadataBytes());

  if (!reservation) {
    return std::unexpected(reservation.error());
  }

  return attach(consumer, std::move(*reservation), std::move(wake));
}

std::optional<FramePublication> detail::FrameStreamAccess::takeLatest(const FrameConsumer &consumer) noexcept {
  if (!consumer.state_) {
    return {};
  }

  auto &state = *consumer.state_;
  std::lock_guard lock(state.mutex);

  if (!state.observation.attached || !state.observation.consumer_alive || !state.latest) {
    return {};
  }

  auto publication = std::move(state.latest);

  state.latest.reset();
  state.last_taken_sequence = publication->sequence;

  return publication;
}

bool detail::FrameStreamAccess::markCommitted(const FrameConsumer &consumer, std::uint64_t sequence) noexcept {
  if (!consumer.state_) {
    return false;
  }

  auto &state = *consumer.state_;
  std::lock_guard lock(state.mutex);
  auto &observation = state.observation;

  if (!observation.attached || !observation.consumer_alive || sequence > state.last_taken_sequence ||
      sequence < observation.committed_sequence) {
    return false;
  }

  if (sequence > observation.committed_sequence) {
    ++observation.committed_frames;
  }

  observation.committed_sequence = sequence;

  return true;
}

bool detail::FrameStreamAccess::completePresentation(const FrameConsumer &consumer, FramePresentationStatus status,
                                                     std::optional<RasterError> error) noexcept {
  if (!consumer.state_) {
    return false;
  }

  auto &state = *consumer.state_;
  std::lock_guard lock(state.mutex);
  const auto &observation = state.observation;

  if (!observation.attached || !observation.consumer_alive || observation.outcome) {
    return false;
  }

  if (status == FramePresentationStatus::DRAINED &&
      (observation.source != FrameSourceCause::EOF_REACHED || state.latest ||
       observation.committed_sequence != observation.last_sequence)) {
    return false;
  }

  if (status == FramePresentationStatus::SKIPPED_NOT_ATTACHED ||
      (status == FramePresentationStatus::SKIPPED_NOT_VISIBLE && observation.source != FrameSourceCause::EOF_REACHED)) {
    return false;
  }

  if (sourceFailed(observation.source)) {
    status = FramePresentationStatus::FAILED;
  }

  storeOutcome(state, status, error);

  return true;
}

void detail::FrameStreamAccess::detach(FrameConsumer &consumer) noexcept {
  if (!consumer.state_) {
    return;
  }

  auto &state = *consumer.state_;
  std::shared_ptr<FrameWakeRegistration> wake;
  std::optional<FramePublication> retired;

  {
    std::lock_guard lock(state.mutex);
    auto &observation = state.observation;

    if (!observation.consumer_alive) {
      return;
    }

    observation.consumer_alive = false;

    if (observation.source == FrameSourceCause::OPEN) {
      observation.source = FrameSourceCause::CANCELLED;
    }

    if (!observation.outcome) {
      storeOutcome(state, sourceFailed(observation.source) ? FramePresentationStatus::FAILED
                                                           : FramePresentationStatus::CANCELLED);
    }

    retired = std::move(state.latest);
    state.latest.reset();
    wake = std::move(state.wake);
  }

  if (wake) {
    wake->wake->notify();
  }
}
} // namespace portals
