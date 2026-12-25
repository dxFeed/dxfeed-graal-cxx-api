// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/document_highlight_types.hpp>
#include <portals/model_position.hpp>
#include <portals/source_budget.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace portals {

/** @brief Semantic identity of one immutable UTF-8 region, independent of view and palette.
 * Strings own their values through their allocator. Snapshot::create clones them into its
 * fixed arena; key() borrows that clone and must not outlive the snapshot owner.
 */
struct TextAnnotationKey {
  ModelResource resource;                      ///< Logical resource and compatible-history lineage.
  SourceStamp session;                         ///< Nonzero document delivery session, not a content revision.
  std::uint64_t revision{};                    ///< Exact nonzero content revision; Undo also advances it.
  std::pmr::string representation{"raw-utf8"}; ///< Source representation, including newline policy.
  std::pmr::string decoding{"utf8-strict"};    ///< Decoding policy used to obtain these bytes.
  std::pmr::string language{"plain"};          ///< Explicit lexical profile, not autodetection confidence.
  std::pmr::string options;                    ///< Canonical backend option serialization.
  std::pmr::string backend;                    ///< Backend identity.
  std::pmr::string backendVersion;             ///< Backend implementation/profile version.
  std::pmr::string region{"document"};         ///< Stable region identity within this resource revision.
  std::uint64_t sourceOffset{};                ///< Region origin in the declared logical source representation.
  std::uint64_t sourceLength{};                ///< Exact snapshot byte count; origin plus length must not overflow.

  /** @param other Fully qualified semantic key. @return Equality of every source and backend qualifier. */
  bool operator==(const TextAnnotationKey &other) const noexcept;
};

/** @brief Separate finite storage limits; admission capacity is not process RSS. */
struct TextAnnotationLimits {
  std::size_t maxSnapshotBytes{512 * 1024};    ///< Maximum copied source bytes.
  std::size_t maxKeyBytes{8192};               ///< Sum of semantic-key string bytes.
  std::size_t maxRoles{64};                    ///< Maximum interned semantic roles.
  std::size_t maxRoleBytes{16 * 1024};         ///< Sum of interned role-key bytes.
  std::size_t maxRuns{32768};                  ///< Maximum nonempty published intervals.
  std::size_t maxResultBytes{2 * 1024 * 1024}; ///< Fixed result/staging arena capacity, including metadata.
  std::size_t maxWorkBytes{1024 * 1024};       ///< Scanner workspace capacity, independent of result storage.
};

/** @brief Immutable owning scalar-valid UTF-8, shareable across workers and views. */
class TextAnnotationSnapshot {
public:
  /** @param key Source and backend qualifiers, borrowed only during this call.
   * @param text UTF-8 source to copy without newline or grapheme normalization.
   * @param budget Capacity root; reservation precedes allocation.
   * @param limits Finite source, metadata, result and workspace policy.
   * @return Immutable owner or INVALID_ARGUMENT, PAGE_TOO_LARGE, WOULD_BLOCK or NO_MEMORY.
   */
  static std::expected<std::shared_ptr<const TextAnnotationSnapshot>, SourceError>
  create(const TextAnnotationKey &key, std::string_view text, std::shared_ptr<SourceBudget> budget,
         TextAnnotationLimits limits = {});
  ~TextAnnotationSnapshot(); ///< Destroy storage before releasing its reservation; no callbacks.

  /** @return Semantic identity borrowed for this snapshot's lifetime. */
  const TextAnnotationKey &key() const noexcept;
  /** @return Immutable raw UTF-8 borrowed for this snapshot's lifetime. */
  std::string_view text() const noexcept;
  /** @return Immutable configured finite limits. */
  const TextAnnotationLimits &limits() const noexcept;
  /** @param offset Snapshot-local source-byte offset. @return Scalar boundary, including zero and EOF. */
  bool scalarBoundary(std::uint64_t offset) const noexcept;

private:
  friend class TextAnnotationBuilder;
  friend class TextAnnotationScan;
  struct Impl;
  explicit TextAnnotationSnapshot(std::unique_ptr<Impl> impl) noexcept;
  std::shared_ptr<SourceBudget> capacityRoot() const noexcept;
  std::unique_ptr<Impl> impl_;
};

/** @brief Extensible semantic identity with a direct known fallback; no fallback chains.
 * Key bytes belong to the immutable result's compact intern pool. Retain the result
 * while borrowing/copying this view; a standalone role value does not pin the pool.
 */
struct TextAnnotationRole {
  std::string_view key;                 ///< Namespaced key pinned by the result; consumers preserve unknown names.
  std::optional<SemanticRole> fallback; ///< Empty means body/no style override.
};

/** @brief Nonempty half-open interval in snapshot-local UTF-8 source bytes. */
struct TextAnnotationRun {
  std::uint64_t byteOffset{}; ///< Inclusive scalar-aligned start.
  std::uint64_t byteLength{}; ///< Positive scalar-aligned byte extent.
  std::uint32_t role{};       ///< Index in the immutable role table.
};

/** @brief Declared contiguous source coverage; gaps between runs mean no override. */
struct TextAnnotationCoverage {
  std::uint64_t byteOffset{}; ///< Inclusive scalar-aligned coverage start.
  std::uint64_t byteLength{}; ///< Coverage extent, possibly zero only for an empty source.
  DocumentSyntaxAccuracy accuracy{DocumentSyntaxAccuracy::PREVIEW}; ///< Proven lexical accuracy.
  bool completed{}; ///< All output for this declared coverage has been finalized and drained.
};

/** @brief Validated immutable semantic result; owns no view, mutable document or active-work lease. */
class TextAnnotations {
public:
  ~TextAnnotations(); ///< Release arena and snapshot pins without UI callbacks.
  /** @return Source owner retained independently of its requesting view. */
  const std::shared_ptr<const TextAnnotationSnapshot> &snapshot() const noexcept;
  /** @return Role table pinned by this result. */
  std::span<const TextAnnotationRole> roles() const noexcept;
  /** @return Sorted nonoverlapping scalar-aligned intervals pinned by this result. */
  std::span<const TextAnnotationRun> runs() const noexcept;
  /** @return Explicit coverage and accuracy; EXACT also requires completed. */
  TextAnnotationCoverage coverage() const noexcept;

private:
  friend class TextAnnotationBuilder;
  struct Impl;
  explicit TextAnnotations(std::unique_ptr<Impl> impl) noexcept;
  std::unique_ptr<Impl> impl_;
};

/** @brief Single-owner bounded staging; validation failure never mutates a live document. */
class TextAnnotationBuilder {
public:
  /** @param maxRoles Role-table capacity. @param maxRoleBytes Total role-key characters.
   * @param maxRuns Interval capacity.
   * @return Fixed staging/result reservation including metadata, or PAGE_TOO_LARGE on overflow.
   * Use this value as maxResultBytes for a tightly sized finite request.
   */
  static std::expected<std::size_t, SourceError> storageBytes(std::size_t maxRoles, std::size_t maxRoleBytes,
                                                              std::size_t maxRuns) noexcept;
  /** @param snapshot Immutable source and capacity policy to pin.
   * @return Precharged fixed-capacity staging or a typed admission failure.
   */
  static std::expected<TextAnnotationBuilder, SourceError>
  create(std::shared_ptr<const TextAnnotationSnapshot> snapshot);
  ~TextAnnotationBuilder();                                 ///< Release unfinished staging.
  TextAnnotationBuilder(TextAnnotationBuilder &&) noexcept; ///< Transfer unfinished staging.
  /** @param other Staging to transfer. @return This builder after releasing previous staging. */
  TextAnnotationBuilder &operator=(TextAnnotationBuilder &&other) noexcept;
  TextAnnotationBuilder(const TextAnnotationBuilder &) = delete;

  /** @param key Namespaced role, copied before returning; unknown keys remain intact.
   * @param fallback Direct known role, or body/no override.
   * @return Stable result-local index, INVALID_ARGUMENT on conflicting/malformed role, or a storage error.
   */
  std::expected<std::uint32_t, SourceError> internRole(std::string_view key, std::optional<SemanticRole> fallback = {});
  /** @param run Next sorted nonoverlapping source interval; adjacent equal roles may coalesce.
   * @return Success, INVALID_ARGUMENT for malformed intervals, or PAGE_TOO_LARGE for configured capacity.
   */
  std::expected<void, SourceError> append(TextAnnotationRun run);
  /** @param coverage Fully finalized declared coverage. EXACT requires completed lexical work.
   * @return Immutable validated result. On success this builder is closed; failure preserves staging.
   * Providers remain responsible for proving their lexical initial context and backend/profile identity;
   * structural validation does not infer a parser's correctness from a completed flag.
   */
  std::expected<std::shared_ptr<const TextAnnotations>, SourceError> finish(TextAnnotationCoverage coverage);

private:
  struct Impl;
  explicit TextAnnotationBuilder(std::unique_ptr<Impl> impl) noexcept;
  std::unique_ptr<Impl> impl_;
};

/** @brief Immutable delivery qualifier; it never retains a slot, view or active-work lease. */
class TextAnnotationTicket {
public:
  TextAnnotationTicket() = default; ///< Empty invalid delivery ticket.
  /** @return Owning immutable requested source, or empty for an invalid ticket. */
  const std::shared_ptr<const TextAnnotationSnapshot> &snapshot() const noexcept;

private:
  friend class TextAnnotationSlot;
  SourceStamp slot_;
  std::uint64_t generation_{};
  std::shared_ptr<const TextAnnotationSnapshot> snapshot_;
};

/** @brief Move-only active-work admission; retain until actual worker execution has ended.
 * Destruction releases activity atomically, on any thread, without callbacks. Copying its
 * ticket into a completion does not retain this lease. Cancellation is cooperative polling.
 */
class TextAnnotationWork {
public:
  ~TextAnnotationWork();                              ///< Mark actual execution complete and release its work credit.
  TextAnnotationWork(TextAnnotationWork &&) noexcept; ///< Transfer active execution ownership.
  /** @param other Active execution to transfer. @return This owner after ending its previous lease. */
  TextAnnotationWork &operator=(TextAnnotationWork &&other) noexcept;
  TextAnnotationWork(const TextAnnotationWork &) = delete;
  /** @return Immutable ticket; a copy may outlive execution without retaining activity. */
  const TextAnnotationTicket &ticket() const noexcept;
  /** @return Whether newer intent or retirement requested cooperative cancellation. */
  bool stopRequested() const noexcept;

private:
  friend class TextAnnotationSlot;
  struct Control;
  TextAnnotationWork(TextAnnotationTicket ticket, std::shared_ptr<Control> control) noexcept;
  void release() noexcept;
  TextAnnotationTicket ticket_;
  std::shared_ptr<Control> control_;
};

/** @brief Mutation-owner publication and one-active/one-newest-pending admission.
 * All methods except destruction run on its creating thread. Serialize live document
 * edits, intent invalidation and retirement on that same owner. Obtain any outer UI
 * lifetime guard before borrowing a live model/key, then call publish without callbacks
 * or suspension; issue notifications only after accepted state. This is not a scheduler.
 */
class TextAnnotationSlot {
public:
  /** @param budget Shared capacity root for slot and active-work metadata.
   * @return Owner-affine slot or a typed admission/allocation failure.
   */
  static std::expected<TextAnnotationSlot, SourceError> create(std::shared_ptr<SourceBudget> budget);
  ~TextAnnotationSlot(); ///< Retire without callbacks; worker leases/results remain independently owned.
  TextAnnotationSlot(TextAnnotationSlot &&) noexcept; ///< Transfer ownership; creating-thread affinity is retained.
  /** @param other Slot to transfer. @return This slot after retiring its old identity. */
  TextAnnotationSlot &operator=(TextAnnotationSlot &&other) noexcept;
  TextAnnotationSlot(const TextAnnotationSlot &) = delete;

  /** @param snapshot New immutable intent, replacing the single pending request.
   * @return Ticket after advancing generation, or WRONG_THREAD/CLOSED/IDENTITY_EXHAUSTED/INVALID_ARGUMENT.
   * New intent cancels active work and removes an incompatible current result immediately.
   */
  std::expected<TextAnnotationTicket, SourceError> request(std::shared_ptr<const TextAnnotationSnapshot> snapshot);
  /** @return Move-only lease for pending intent, WOULD_BLOCK while previous execution still lives,
   * ROW_NOT_FOUND if no pending intent, or an admission failure leaving pending intent intact.
   */
  std::expected<TextAnnotationWork, SourceError> takePending();
  /** @brief Advance generation and clear current/pending intent before fallible new-source preparation.
   * @return Success or WRONG_THREAD/CLOSED/IDENTITY_EXHAUSTED; exhaustion retires without reuse.
   */
  std::expected<void, SourceError> invalidate();
  /** @brief Permanently retire this identity and cancel active work without invoking callbacks.
   * @return Success or WRONG_THREAD; repeated retirement is harmless.
   */
  std::expected<void, SourceError> retire();
  /** @param ticket Immutable delivery qualifier captured at request admission.
   * @param liveKey Fresh key read from the live model under the mutation-owner lifetime guard.
   * @param result Immutable validated result, reusable across compatible views.
   * @return Success after callback-free installation, or a typed stale/thread/lifetime failure.
   */
  std::expected<void, SourceError> publish(const TextAnnotationTicket &ticket, const TextAnnotationKey &liveKey,
                                           std::shared_ptr<const TextAnnotations> result);
  /** @param liveKey Fresh key read under the mutation-owner lifetime guard before preparing paint.
   * @return Compatible current immutable result, empty for changed source, WRONG_THREAD or CLOSED.
   * A direct model edit therefore cannot reuse old colors even before an explicit invalidate call.
   * Call outside paint, then retain it with immutable prepared text qualified by the same frame key.
   * Paint itself does not read or allocate a fresh key from a mutable document.
   */
  std::expected<std::shared_ptr<const TextAnnotations>, SourceError> current(const TextAnnotationKey &liveKey) const;

private:
  struct Impl;
  explicit TextAnnotationSlot(std::unique_ptr<Impl> impl) noexcept;
  std::unique_ptr<Impl> impl_;
};

} // namespace portals
