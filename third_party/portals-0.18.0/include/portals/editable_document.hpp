// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/document_source.hpp>
#include <portals/model_position.hpp>
#include <portals/text.hpp>
#include <portals/text_document.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string_view>

namespace portals {
/** @brief Exact local document version; independent of the backing provider revision. */
struct EditableDocumentVersion {
  ModelResource resource;   ///< Logical identity and compatible-history lineage.
  std::uint64_t revision{}; ///< Nonzero monotonic local revision; not a save sequence.
  /** @param other Version to compare.
   * @return Equality of logical identity, lineage and revision.
   */
  bool operator==(const EditableDocumentVersion &other) const noexcept = default;
};

/** @brief View-independent UTF-8 byte selection, including offsets above 4 GiB. */
struct EditableDocumentSelection {
  std::uint64_t cursor{}; ///< Active byte-boundary end in the observed local version.
  std::uint64_t anchor{}; ///< Fixed byte-boundary end in the observed local version.
  /** @param other Selection to compare.
   * @return Equality of both byte offsets.
   */
  bool operator==(const EditableDocumentSelection &other) const noexcept = default;
};

/** @brief Owning scalar observation; retains neither the model nor its source pages. */
struct EditableDocumentObservation {
  EditableDocumentVersion version; ///< Authoritative local identity, lineage and revision.
  std::uint64_t contentState{};    ///< Nonzero logical content token; independent of publication order.
  std::optional<std::uint64_t>
    byteExtent;                        ///< Exact representable local extent; absent while unknown or unrepresentable.
  EditableDocumentSelection selection; ///< Selection belonging to this local version.
  bool canUndo{};                      ///< A retained history transition is available.
  bool canRedo{};                      ///< A retained forward history transition is available.
  bool dirty{};                        ///< Local content differs from its acknowledged baseline/savepoint.
  std::optional<DocumentError> sourceFailure; ///< Observed backing failure; local metadata remains authoritative.
};

/** @brief Bounded proof admission; neither field limits document or line length. */
struct EditableTextProofOptions {
  /** @brief Separate maximum for bytes read and bytes processed per advance. */
  std::size_t maxStepBytes{64 * 1024};
  /** @brief Positive admission limit for one complete grapheme cluster. */
  std::size_t maxClusterBytes{TextLimits{}.max_cluster_bytes};
  /** @param other Work and cluster bounds to compare. @return Equality of both bounds. */
  bool operator==(const EditableTextProofOptions &other) const noexcept = default;
};

/** @brief Exact text failure, retaining provider diagnostics and uint64 byte location. */
struct EditableTextProofError {
  DocumentError source;                  ///< Source branch when textKind is absent; otherwise code is INVALID_ARGUMENT.
  std::optional<TextErrorKind> textKind; ///< Text-specific cause, absent for source failures.
  std::uint64_t byteOffset{};            ///< Invalid scalar, rejected cluster or requested non-boundary.
};

/** @brief A proof is usable only after both requested edges are validated. */
enum class EditableTextProofState {
  PENDING, ///< Owned bounded work can resume; no edit or TEXT boundary is certified yet.
  READY    ///< Both exact requested edges are grapheme boundaries in the captured version.
};

/** @brief Scalar progress receipt; it does not retain source storage. */
struct EditableTextProofProgress {
  EditableTextProofState state{EditableTextProofState::PENDING}; ///< Current proof outcome.
  std::uint64_t examinedBytes{}; ///< Monotonic bytes examined, including a bounded reset search.
  std::size_t bytesRead{};       ///< Source bytes read by this advancement, at most maxStepBytes.
  std::size_t bytesProcessed{};  ///< Bytes examined by this advancement, at most maxStepBytes.
};

/** @brief Move-only owned worker continuation; cancellation does not release live credit.
 * No native read session survives an advancement. The caller serializes this owner.
 * Moving allocates nothing; destruction releases storage before credit.
 */
class EditableTextProof {
public:
  EditableTextProof() noexcept; ///< Empty owner; cannot be advanced.
  ~EditableTextProof();         ///< Destroy retained work and return its shared-root reservation.
  /** @param other Owner to transfer without allocation. */
  EditableTextProof(EditableTextProof &&other) noexcept;
  /** @param other Owner replacing this work. @return This owner after releasing old work. */
  EditableTextProof &operator=(EditableTextProof &&other) noexcept;
  EditableTextProof(const EditableTextProof &) = delete;
  EditableTextProof &operator=(const EditableTextProof &) = delete;

private:
  friend class EditableDocument;
  struct State;
  explicit EditableTextProof(std::unique_ptr<State> state) noexcept;
  std::unique_ptr<State> state_;
};

/** @brief One replacement in the same captured base revision as every other range. */
struct EditableTextReplacement {
  std::uint64_t first{}; ///< Inclusive UTF-8 byte edge; must be a complete grapheme boundary.
  std::uint64_t last{};  ///< Exclusive UTF-8 byte edge, at or after first.
  std::string_view text; ///< Borrowed input, copied into credited immutable storage by beginEdit().
};

/** @brief Refused local operation, with original source and Unicode diagnostics. */
struct EditableDocumentError {
  TextDocumentError code{TextDocumentError::INVALID_ARGUMENT}; ///< Domain cause when source is absent.
  std::optional<DocumentError> source;   ///< Authoritative source/admission cause, including UNSUPPORTED and CANCELLED.
  std::optional<TextErrorKind> textKind; ///< Detailed Unicode cause, when available.
  std::uint64_t byteOffset{};            ///< Rejected edge or offending scalar in its relevant input.
};

/** @brief Whether an owned transaction has completed all fallible preparation. */
enum class EditableDocumentPreparationState {
  EMPTY,   ///< Default, moved-from or successfully committed owner.
  PENDING, ///< More bounded worker work is required; no publication is possible yet.
  READY,   ///< Root, final joins, selection, history, maps and metadata are staged.
  FAILED   ///< Preparation cannot resume; its terminal error is retained until owner destruction.
};

/** @brief One bounded preparation step; counts do not claim whole-document validation. */
struct EditableDocumentPreparationProgress {
  EditableDocumentPreparationState state{EditableDocumentPreparationState::PENDING}; ///< Current operation phase.
  std::uint64_t examinedBytes{}; ///< Monotonic amount examined for this operation.
  std::size_t bytesRead{};       ///< Source bytes read by this call, at most maxStepBytes.
  std::size_t bytesProcessed{};  ///< Bytes processed by this call, independently bounded by maxStepBytes.
};

/** @brief Owning staged replacement or history traversal.
 * Destruction abandons only this work. Input spans and strings are copied by beginEdit().
 * Retained roots, storage and cancelled live work share the model's SourceBudget.
 * The caller serializes this owner. Moves and destruction perform no provider I/O.
 */
class PreparedDocumentEdit {
public:
  PreparedDocumentEdit() noexcept; ///< Empty nonallocating owner.
  ~PreparedDocumentEdit();         ///< Release staging storage before returning its credit.
  /** @param other Owner to transfer without allocating. */
  PreparedDocumentEdit(PreparedDocumentEdit &&other) noexcept;
  /** @param other Owner replacing this staging. @return This owner; self-assignment is supported. */
  PreparedDocumentEdit &operator=(PreparedDocumentEdit &&other) noexcept;
  PreparedDocumentEdit(const PreparedDocumentEdit &) = delete;
  PreparedDocumentEdit &operator=(const PreparedDocumentEdit &) = delete;

  /** @return Current phase without I/O, allocation or a model lock. */
  EditableDocumentPreparationState state() const noexcept;
  /** @return Exact resource/lineage/revision captured at admission, or an empty version. */
  EditableDocumentVersion baseVersion() const noexcept;

private:
  friend class EditableDocument;
  struct State;
  explicit PreparedDocumentEdit(std::unique_ptr<State> state) noexcept;
  std::unique_ptr<State> state_;
};

/** @brief Scalar accepted result, safe to retain before fallible completion delivery. */
struct EditableDocumentReceipt {
  EditableDocumentVersion version;     ///< Authoritative local version after acceptance.
  std::uint64_t contentState{};        ///< Logical content token; Undo/Redo restore earlier tokens.
  EditableDocumentSelection selection; ///< Published final selection.
  bool changed{};                      ///< Bytes changed; false for a proven equal-byte selection-only operation.
};

/** @brief Bounded worker windows and per-session position-proof retention, never document size. */
struct EditableDocumentOptions {
  std::size_t maxReadBytes{64 * 1024}; ///< Positive maximum destination passed to one baseline read.
  /** @brief Positive scalar intent-cache capacity; additional sessions replace least-recently-used progress. */
  std::size_t maxPositionProofs{2};
  /** @brief Journal retention/grouping; content-state tracking is always enabled for this model.
   * The legacy trackContentStates flag is forced true. maxOperations counts whole Undo/Redo groups.
   * maxBytes bounds logical payload cost: entry and token-pair objects, piece-vector capacity,
   * and unique inserted-byte vector capacities in each before and after snapshot. Shared buffers
   * can occur in several snapshots/groups in this conservative cost; untouched baseline bytes
   * are absent. Finite history instead counts its owning string capacities.
   * Arena/control-block bookkeeping, unused arena allowance, journal containers and mapping/work
   * storage are excluded from this logical count. All actual implementation allocations remain
   * charged exactly once to SourceBudget. Neither bound is a whole-process RSS limit.
   */
  TextHistoryOptions history;
  TextAnchorOptions anchors; ///< Positive retained mapping-edge capacity, independent of document size.
};

/** @brief Local editable-document owner and internally serialized read-only byte bridge.
 * Creation is cold and can run on any thread. observe(), metadata(), discoverExtent() and read()
 * are worker-only by caller contract; dispatch them through the existing worker executor.
 * This provider has no UI-thread identity: creation does not bind it to a thread.
 * Independent ByteDocumentSource instances may safely share this provider: its internal
 * gate serializes baseline operations and root capture. No mutable aliases escape.
 * Use budget() for every associated source/view descriptor so retained owners and pages
 * share one accounting root. Already returned DocumentBytePage pins own their exact bytes
 * independently of this model and remain valid after model destruction or source conflict.
 * A mutable baseline is qualified only by its existing observed provider token. In particular,
 * the stock file adapter's identity/extent/timestamps are not an OS snapshot: an overwrite
 * preserving that token may affect unread bytes. A detected mismatch never silently rebases
 * the local document. Physical writes and whole-document UTF-8 validation are not performed.
 */
class EditableDocument final : public ByteDocumentProvider, public PositionResolver {
public:
  /** @param baseline Shared existing byte provider; no metadata/read or file I/O is performed here.
   * Its mutable operations must be owned by this model; external wrappers must not bypass its gate.
   * @param budget Shared accounting root for the document, views and retained pages.
   * @param options Positive per-call read bound.
   * @return Cold owner or exact typed validation/admission/allocation failure.
   * Reserves implementation-owned capacities before allocation. The initial local version
   * is independent of the provider revision, which is captured on the first worker observation.
   */
  static std::expected<std::shared_ptr<EditableDocument>, DocumentError>
  create(std::shared_ptr<ByteDocumentProvider> baseline, std::shared_ptr<SourceBudget> budget,
         EditableDocumentOptions options = {});

  ~EditableDocument() override; ///< Release owned roots before returning their shared-root credit.

  /** @return Existing accounting root without I/O, allocation or a blocking lock. */
  std::shared_ptr<SourceBudget> budget() const noexcept;

  /** @param stop Cooperative cancellation, checked before and after baseline callbacks.
   * @return Authoritative local metadata, or a typed cancellation/operation failure.
   * Backing failure is included in sourceFailure while local revision/content/history/selection
   * remain observable. An observed backing-revision mismatch remains a conflict; an observation
   * never accepts a new baseline, rolls back a local publication or silently resets history.
   */
  std::expected<EditableDocumentObservation, DocumentError> observe(std::stop_token stop = {});

  /** @param version Exact resource, lineage and revision; stale writes never follow navigation snaps.
   * @param replacements Disjoint ranges in base coordinates, accepted in any order.
   * Adjacent ranges stay distinct. Overlaps and duplicate insertion anchors reject the whole operation.
   * @param selection Requested grapheme-boundary selection in the final text.
   * @param kind Existing journal grouping category for the whole transaction.
   * @param options Per-advance read, processing and cluster admission bounds.
   * @param stop Cancellation before admission and callbacks; cancellation does not publish.
   * @return Credited owning preparation or typed refusal. Input is copied before success.
   * Bounded advanceEdit calls validate UTF-8, source edges and final joins.
   * Selection proofs certify each endpoint independently, not the unexamined selected interval.
   * Replacement source ranges and final joins retain their complete validation.
   * Finite ranges do not require EOF discovery. Without qualified nearby Unicode context,
   * bounded prefix replay may be necessary to prove a boundary.
   * EOF-relative append needs an independently proven end; no offset sentinel means append.
   * Worker-only. Failed preparation cannot evict current history or reset save metadata.
   */
  std::expected<PreparedDocumentEdit, EditableDocumentError>
  beginEdit(EditableDocumentVersion version, std::span<const EditableTextReplacement> replacements,
            EditableDocumentSelection selection, TextHistoryKind kind = TextHistoryKind::PROGRAMMATIC,
            EditableTextProofOptions options = {}, std::stop_token stop = {});

  /** @param version Exact resource, lineage and revision; stale writes never follow navigation snaps.
   * @param replacements Disjoint ranges in the captured base, copied before successful return.
   * @param beforeSelection Caller-owned view selection in the captured base, independent of the model selection.
   * @param afterSelection Requested grapheme-boundary selection in the final text.
   * @param kind Existing journal grouping category for the whole transaction.
   * @param options Per-advance source, processing and cluster admission bounds.
   * @param stop Cooperative cancellation before acceptance.
   * @return Credited owning preparation or typed refusal; no selection is published by preparation.
   * Worker-only. Bounded advances prove both beforeSelection endpoints against the captured base,
   * replacement edges, final joins and afterSelection before READY. The proven pre-edit selection
   * becomes journal.before atomically with commit acceptance, so Undo restores this view's position.
   * Failed proof, cancellation or stale staging leaves live selection and history unchanged.
   * The original beginEdit overload keeps its model-selection capture semantics.
   */
  std::expected<PreparedDocumentEdit, EditableDocumentError>
  beginEditWithSelection(EditableDocumentVersion version, std::span<const EditableTextReplacement> replacements,
                         EditableDocumentSelection beforeSelection, EditableDocumentSelection afterSelection,
                         TextHistoryKind kind = TextHistoryKind::PROGRAMMATIC, EditableTextProofOptions options = {},
                         std::stop_token stop = {});

  /** @param version Exact current resource, lineage and revision.
   * @param options Per-advance source and proof bounds.
   * @param stop Cooperative cancellation before acceptance.
   * @return Owned Undo staging or EMPTY/typed refusal; current history is unchanged.
   * Worker-only. Uses the same private journal and publication path as beginEdit.
   */
  std::expected<PreparedDocumentEdit, EditableDocumentError>
  beginUndo(EditableDocumentVersion version, EditableTextProofOptions options = {}, std::stop_token stop = {});

  /** @param version Exact current resource, lineage and revision.
   * @param options Per-advance source and proof bounds.
   * @param stop Cooperative cancellation before acceptance.
   * @return Owned Redo staging or EMPTY/typed refusal; branching stays staged until acceptance.
   * Worker-only. Uses the same private journal and publication path as beginEdit.
   */
  std::expected<PreparedDocumentEdit, EditableDocumentError>
  beginRedo(EditableDocumentVersion version, EditableTextProofOptions options = {}, std::stop_token stop = {});

  /** @param prepared Owned operation from this exact model, version and journal generation.
   * @param stop Cooperative cancellation; live cancelled staging stays charged until destruction.
   * @return Bounded PENDING/READY receipt or typed refusal; nothing is published.
   * Worker-only. READY includes final-join and selection proofs, equality comparison,
   * roots, mapping and history. No fixed halo certifies the untouched suffix.
   */
  std::expected<EditableDocumentPreparationProgress, EditableDocumentError> advanceEdit(PreparedDocumentEdit &prepared,
                                                                                        std::stop_token stop = {});

  /** @param prepared READY staging, consumed on success and unchanged on refusal.
   * @param stop Cancellation before acceptance; later cancellation never rolls back acceptance.
   * @return Scalar accepted result or typed refusal; all ranges publish in one local revision.
   * Worker-only. Requalifies resource, lineage, revision, journal generation and provider token.
   * Publication performs no allocation, provider/user callback or other fallible work.
   * Retiring old credit may send an internal nonthrowing capacity wake.
   * A later foreign write may make dependent reads fail, but cannot undo this receipt.
   * Equal-byte operations may change selection without advancing revision/content or losing Redo.
   * Observed file tokens do not promise strong physical snapshots. Undo/Redo may restore an
   * already accepted root whose total became unrepresentable after late EOF discovery; its
   * representable windows remain readable without claiming an exact total. New changed EDIT
   * targets with a proven unrepresentable result are refused before publication.
   */
  std::expected<EditableDocumentReceipt, EditableDocumentError> commitEdit(PreparedDocumentEdit &&prepared,
                                                                           std::stop_token stop = {}) noexcept;

  /** @brief End typing/deletion grouping and invalidate all older staging.
   * Byte revision is unchanged. Worker-only; performs no provider I/O or allocation.
   */
  void stopGrouping() noexcept;

  /** @param target Nonempty borrowed destination, copied into credited owning storage.
   * @param stop Cooperative worker cancellation before metadata capture.
   * @return Existing content-qualified save ticket or typed refusal; no physical write.
   * Export exactly the captured content before acknowledging a successful save.
   * Metadata alone does not preserve unread bytes of a weak mutable backing provider.
   */
  std::expected<TextSaveTicket, EditableDocumentError> beginSave(std::string_view target, std::stop_token stop = {});

  /** @param ticket Successful physical-write acknowledgement from this model/lineage.
   * @return Success or stale/conflict refusal; only newer acknowledgements change the savepoint.
   * Dirty compares content state, not publication revision. SaveAs preserves identity/history.
   * Worker-only; no physical write, allocation or provider callback occurs.
   */
  std::expected<void, EditableDocumentError> acknowledgeSave(const TextSaveTicket &ticket) noexcept;

  /** @return Owning acknowledged ticket, or an empty ticket before the first acknowledgement.
   * Worker-only. Copying allocates nothing and retains its shared-root charge.
   */
  TextSaveTicket savepoint() const noexcept;

  /** @param version Exact resource, lineage and local revision; never nearest-retargeted.
   * @param first Inclusive requested UTF-8 byte edge.
   * @param last Inclusive requested UTF-8 byte edge, at or after first.
   * @param options Separate per-step read/processing and cluster admission bounds.
   * @param stop Cooperative cancellation before admission or provider callbacks.
   * @return Credited pending owner or typed failure; no edit/history publication.
   * Worker-only. Sources without seek/replay support return UNSUPPORTED.
   * Addressability and total extent do not imply grapheme boundaries. READY certifies
   * these edges and examined text only; untouched suffix validity is never implied.
   */
  std::expected<EditableTextProof, EditableTextProofError> beginTextProof(EditableDocumentVersion version,
                                                                          std::uint64_t first, std::uint64_t last,
                                                                          EditableTextProofOptions options = {},
                                                                          std::stop_token stop = {}) const;

  /** @param proof Owned continuation from this exact version and retained policy.
   * @param stop Cooperative cancellation; live work stays charged until destruction.
   * @return Bounded progress/READY or typed failure, without logical publication.
   * Worker-only. The owner can move between workers; no read session is retained.
   */
  std::expected<EditableTextProofProgress, EditableTextProofError> advanceTextProof(EditableTextProof &proof,
                                                                                    std::stop_token stop = {}) const;

  /** @param request Exact target/session/generation and owning TEXT bookmark.
   * @param stop Cooperative cancellation between bounded worker steps.
   * @return PENDING until genuine proof, then a boundary-validated receipt.
   * Worker-only. Scalar addressability alone never publishes an EXACT TEXT position.
   * Sessions keep independent scalar progress within maxPositionProofs. Additional sessions
   * may replace the least-recently-used cached intent; retrying reproves the same position.
   * Each worker step releases its transient window/work credit before returning. An explicitly
   * cancelled matching request may retire its cached intent without waiting on the gate; its token is never retained.
   */
  std::expected<PositionReply, SourceError> resolve(const PositionRequest &request,
                                                    std::stop_token stop = {}) const override;

  /** @return Captured seekability without upgrading forward-only input; the local model is mutable.
   * No I/O, allocation or blocking lock is performed. Read sessions are not advertised.
   */
  ByteDocumentCapabilities capabilities() const noexcept override;

  /** @param root Shared accounting root to inspect.
   * @return Mandatory provider-owned retained bytes charged to this root, without I/O or a blocking lock.
   * Excludes ByteDocumentSource pages/work and optional storage counted by their respective owners.
   */
  std::size_t pinnedBudgetBytes(const SourceBudget &root) const noexcept override;

  /** @return Whether the baseline released optional storage without changing data or navigation.
   * Thread-safe and nonblocking; delegates the existing provider hook without taking the I/O gate.
   * Mandatory model/root credit and retained owning pages are not released by this operation.
   */
  bool tryReleaseOptionalStorage() noexcept override;

  /** @param stop Cooperative worker cancellation.
   * @return Current local revision/optional extent, or the exact backing/cancellation failure.
   * The returned revision belongs to this logical model, not to the underlying provider.
   * An already accepted root may acquire an unrepresentable total after late baseline
   * discovery. Its total remains absent here; bounded reads and history recovery stay available.
   */
  std::expected<ByteDocumentMetadata, DocumentError> metadata(std::stop_token stop) override;

  /** @param stop Cooperative worker cancellation, including optional source end discovery.
   * @return Local metadata with a proven extent when available, or exact typed failure.
   * A short or empty non-final source read does not prove a total. A source without discovery
   * support retains an unknown extent; no prefix scan or invented seek capability is added.
   * POSITION_EXHAUSTED reports a known whole-root total that cannot fit uint64. This is not
   * a source conflict: ordinary metadata, representable windows and Undo/Redo remain available.
   */
  std::expected<ByteDocumentMetadata, DocumentError> discoverExtent(std::stop_token stop) override;

  /** @param command Required local revision and uint64 logical byte offset.
   * @param destination Borrowed writable window; at most options.maxReadBytes bytes are requested
   * from the baseline. No destination alias survives this call.
   * @param stop Cooperative worker cancellation, checked again after provider callbacks.
   * @return Initialized bounded prefix and explicit EOF, or an exact typed failure.
   * Offset overflow and malformed replies are rejected. Short non-final reads preserve unknown
   * extent. Calls through different views share the same baseline gate and revision qualification.
   */
  std::expected<ByteReadResult, DocumentError> read(const ByteReadCommand &command, std::span<std::byte> destination,
                                                    std::stop_token stop) override;

private:
  struct State;
  explicit EditableDocument(std::unique_ptr<State> state) noexcept;
  std::unique_ptr<State> state_;
};
} // namespace portals
