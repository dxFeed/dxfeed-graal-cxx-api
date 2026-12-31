// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include "code_lexical_document.hpp"
#include <portals/document_source.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <thread>

namespace portals::detail {
class CodeSourceInput;

/** @brief Worker-local synchronous borrow of one externally owned read batch.
 * The input and batch must both outlive this binding and remain at stable
 * addresses. Retire this binding on the binding worker before moving, sealing
 * or destroying the batch. Retirement drops only the input's one cached page
 * and batch borrow; it neither seals nor destroys the external batch.
 */
class CodeSourceBinding {
public:
  CodeSourceBinding() = default;                         ///< Empty non-owning binding.
  ~CodeSourceBinding();                                  ///< Clear only this binding's cached page and borrow.
  CodeSourceBinding(CodeSourceBinding &&other) noexcept; ///< Transfer the synchronous borrow.
  /** @return This binding after retiring the old borrow and transferring the new one. */
  CodeSourceBinding &operator=(CodeSourceBinding &&other) noexcept;
  CodeSourceBinding(const CodeSourceBinding &) = delete;

private:
  friend class CodeSourceInput;
  explicit CodeSourceBinding(CodeSourceInput &input) noexcept;
  CodeSourceInput *input_{};
};

/** @brief Cold stable-address raw-byte bridge for separately sealed worker passes.
 * Creation performs no provider I/O. Only a bound synchronous worker can read;
 * it retains at most one source-qualified owning page under the existing root.
 * The enclosing operation owns the read batch and seals it after all lexical,
 * projection and scratch flush work succeeds. Every page remains provisional
 * until that seal. This bridge owns no threads, UI state or whole-source text.
 */
class CodeSourceInput final : public CodeByteInput {
public:
  /** @param source Existing owning cold source and shared budget root.
   * @param snapshot Exact known extent/revision with seekable read-session support.
   * @return Cold stable-address owner, typed unsupported/stale/invalid metadata,
   * admission failure or NO_MEMORY. Workspace credit precedes object allocation.
   */
  static std::expected<std::unique_ptr<CodeSourceInput>, DocumentError>
  create(std::shared_ptr<ByteDocumentSource> source, DocumentMetadata snapshot);

  ~CodeSourceInput() override;
  CodeSourceInput(CodeSourceInput &&) = delete;
  CodeSourceInput(const CodeSourceInput &) = delete;
  CodeSourceInput &operator=(const CodeSourceInput &) = delete;

  /** @param batch Stable worker-owned transaction with exactly matching metadata.
   * @return Light binding or CONTEXT_ERROR if already bound, STALE_SOURCE for
   * foreign namespace, or REVISION_CHANGED for a revision/extent mismatch.
   * Captures this worker and resets the previous binding's failure. The batch
   * itself checks its worker affinity on read; bind performs no probe I/O.
   */
  std::expected<CodeSourceBinding, DocumentError> bind(DocumentReadBatch &batch);
  /** @return Captured original encoded extent, in unsigned 64-bit bytes. */
  std::uint64_t size() const noexcept override;
  /** @return Only this bridge's credited resident workspace allowance. Excludes
   * shared upstream source ownership and any transient binding/page pin. No I/O;
   * take this snapshot on the worker at an exclusive unbound artifact boundary.
   */
  std::size_t workspaceBytes() const noexcept;
  /** @param offset Original byte start in inclusive [0,size()].
   * @param destination Finite caller output entirely within the captured extent.
   * @param stop Cooperative cancellation before/after each bounded provider operation.
   * @return Fully copied bytes or first binding failure, CLOSED if unbound, or
   * WRONG_THREAD without mutating worker state. Short MORE pages advance by the
   * actual returned count; no page-alignment retry or prefix reread is used.
   */
  std::expected<void, SourceError> read(std::uint64_t offset, std::span<std::byte> destination,
                                        std::stop_token stop) override;
  /** @return First worker-read failure including native/budget details for the
   * current or last binding. Borrow this accessor on the binding worker or
   * after the synchronous operation has returned; no concurrent access is supported.
   */
  std::optional<DocumentError> failure() const;

private:
  friend class CodeSourceBinding;
  CodeSourceInput(SourceCredit credit, std::shared_ptr<ByteDocumentSource> source, DocumentMetadata snapshot) noexcept;
  void releaseBinding() noexcept;
  SourceError fail(DocumentError error);
  SourceCredit credit_; // Returned after the source and retained page are destroyed.
  std::shared_ptr<ByteDocumentSource> source_;
  DocumentMetadata snapshot_;
  DocumentReadBatch *batch_{};
  std::thread::id worker_;
  std::optional<DocumentBytePage> page_;
  std::optional<DocumentError> failure_;
};

} // namespace portals::detail
