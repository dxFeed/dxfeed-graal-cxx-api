// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include "code_document_storage.hpp"
#include <ILexer.h>
#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <stop_token>

namespace portals::detail {

/** @brief Worker-local bounded byte input with an exact immutable extent.
 * Ownership and revision sealing belong to the enclosing worker operation.
 */
class CodeByteInput {
public:
  virtual ~CodeByteInput() = default;
  /** @return Exact byte extent captured by the input owner. */
  virtual std::uint64_t size() const noexcept = 0;
  /** @param offset Byte start in this input's declared coordinate system.
   * @param destination Exact bounded caller storage, entirely within size().
   * @param stop Cooperative cancellation; no destination alias may be retained.
   * @return All requested bytes initialized, or a typed failure; a short success is forbidden.
   */
  virtual std::expected<void, SourceError> read(std::uint64_t offset, std::span<std::byte> destination,
                                                std::stop_token stop) = 0;
};

/** @brief Canonical UTF-8 byte input, distinct from an encoded source's raw bytes.
 * Canonical extent excludes an omitted encoding BOM. The owning caller keeps
 * the source and immutable read transaction alive until Lex completes, then
 * seals that transaction before publishing exact roles. No whole-source pointer
 * or text copy is provided. Malformed input validation belongs to the decoder.
 */
class CodeCanonicalInput : public CodeByteInput {};

/** @brief Internal callback-unwind marker; the document retains the first typed failure. */
struct CodeLexicalAbort final {};

/** @brief Worker-only one-call Lexilla document with bounded RAM and paged scratch metadata.
 * A full index pass precedes Lex; source text is never copied into scratch. Line
 * starts/states/fold levels and style bytes use separately quota-accounted stores.
 * The caller owns input for this object's complete lifetime and must discard this
 * mutable document after any failure. No result is source-qualified until the
 * caller successfully seals its underlying input transaction after Lex+flush.
 * Style callbacks return false on failure (including destructor-driven flushes);
 * read callbacks unwind with CodeLexicalAbort to stop vendor computation promptly.
 * Neither object nor its scratch files may be owned by a UI frame or callback.
 */
class CodeLexicalDocument final : public Scintilla::IDocument {
public:
  static constexpr std::size_t INPUT_PAGE_BYTES = 8 * 1024;
  /** @param input Borrowed immutable canonical source, retained by caller.
   * @param budget Shared source RAM ledger, non-null.
   * @param disk Shared scratch logical extent quota, non-null.
   * @param stop Worker job cancellation.
   * @return Fully indexed document, or a typed admission/source/index failure.
   */
  static std::expected<CodeLexicalDocument, SourceError> create(CodeCanonicalInput &input,
                                                                std::shared_ptr<SourceBudget> budget,
                                                                std::shared_ptr<CodeScratchBudget> disk,
                                                                std::stop_token stop = {});
  /** @param input Canonical source whose decoder pass built indexedLines on the same immutable revision.
   * @param indexedLines Complete starts from that proven contiguous pass, transferred on success.
   * @param budget Shared RAM root. @param disk Shared scratch quota. @param stop Cancellation.
   * @return Document reusing the supplied index without another full source pass.
   * This internal boundary trusts the decoder's index/source identity; its owner must
   * still seal the underlying read transaction after Lex and before exact publication.
   */
  static std::expected<CodeLexicalDocument, SourceError>
  createIndexed(CodeCanonicalInput &input, CodeLineIndex &&indexedLines, std::shared_ptr<SourceBudget> budget,
                std::shared_ptr<CodeScratchBudget> disk, std::stop_token stop = {});
  CodeLexicalDocument(CodeLexicalDocument &&) noexcept = default;
  CodeLexicalDocument(const CodeLexicalDocument &) = delete;
  CodeLexicalDocument &operator=(const CodeLexicalDocument &) = delete;
  ~CodeLexicalDocument() = default;

  /** @return First callback/source failure; vendor errors never overwrite its cause. */
  std::optional<SourceError> failure() const noexcept {
    return failure_;
  }

  /** @return Vendor status, independently of an earlier typed callback failure. */
  int errorStatus() const noexcept {
    return error_;
  }

  /** @param offset Canonical byte offset of requested styles.
   * @param destination Finite caller-owned style window.
   * @return Copied style bytes or typed failure; use only after successful Lex+flush.
   */
  std::expected<void, SourceError> readStyles(std::uint64_t offset, std::span<std::byte> destination);
  /** @return Success after both scratch stores are flushed, or the first failure. */
  std::expected<void, SourceError> flush();
  /** @return Move-only style storage after successful flush, or local failure.
   * The caller must complete its full Lex and successfully seal the original
   * source transaction before publishing the returned styles. Internal composition
   * may take and modify them before that final seal. The returned store retains no
   * input reference or build cancellation token. Line metadata can then retire.
   */
  std::expected<CodeStyleStore, SourceError> takeStyles();

  /// @name Scintilla callback contract
  /// Invalid positional reads use Scintilla sentinel values. Real source/storage
  /// failures retain their typed cause and unwind, except nonthrowing style writes.
  /// UTF-8 code points and CR/LF/CRLF lines use canonical byte coordinates.
  /// @{
  int SCI_METHOD Version() const override;
  void SCI_METHOD SetErrorStatus(int status) override;
  Sci_Position SCI_METHOD Length() const override;
  void SCI_METHOD GetCharRange(char *buffer, Sci_Position position, Sci_Position length) const override;
  char SCI_METHOD StyleAt(Sci_Position position) const override;
  Sci_Position SCI_METHOD LineFromPosition(Sci_Position position) const override;
  Sci_Position SCI_METHOD LineStart(Sci_Position line) const override;
  int SCI_METHOD GetLevel(Sci_Position line) const override;
  int SCI_METHOD SetLevel(Sci_Position line, int level) override;
  int SCI_METHOD GetLineState(Sci_Position line) const override;
  int SCI_METHOD SetLineState(Sci_Position line, int state) override;
  void SCI_METHOD StartStyling(Sci_Position position) override;
  bool SCI_METHOD SetStyleFor(Sci_Position length, char style) override;
  bool SCI_METHOD SetStyles(Sci_Position length, const char *styles) override;
  void SCI_METHOD DecorationSetCurrentIndicator(int indicator) override;
  void SCI_METHOD DecorationFillRange(Sci_Position position, int value, Sci_Position length) override;
  void SCI_METHOD ChangeLexerState(Sci_Position start, Sci_Position end) override;
  int SCI_METHOD CodePage() const override;
  bool SCI_METHOD IsDBCSLeadByte(char ch) const override;
  const char *SCI_METHOD BufferPointer() override;
  int SCI_METHOD GetLineIndentation(Sci_Position line) override;
  Sci_Position SCI_METHOD LineEnd(Sci_Position line) const override;
  Sci_Position SCI_METHOD GetRelativePosition(Sci_Position position, Sci_Position offset) const override;
  int SCI_METHOD GetCharacterAndWidth(Sci_Position position, Sci_Position *width) const override;
  /// @}

private:
  CodeLexicalDocument(SourceCredit credit, CodeCanonicalInput &input, CodeLineIndex lines, CodeStyleStore styles,
                      std::stop_token stop) noexcept;
  std::expected<void, SourceError> index();
  void check() const;
  [[noreturn]] void abort(SourceError failure) const;
  void fail(SourceError failure) const noexcept;
  unsigned char byteAt(std::uint64_t position) const;
  std::size_t characterWidth(std::uint64_t position) const;
  bool validStyleRange(Sci_Position length) const noexcept;
  SourceCredit credit_;
  CodeCanonicalInput &input_;
  const std::uint64_t extent_;
  mutable CodeLineIndex lines_;
  mutable CodeStyleStore styles_;
  std::stop_token stop_;
  mutable std::array<std::byte, INPUT_PAGE_BYTES> page_{};
  mutable std::uint64_t pageStart_{};
  mutable std::size_t pageSize_{};
  std::uint64_t styled_{};
  mutable std::optional<SourceError> failure_;
  int error_{};
  bool flushed_{};
};
} // namespace portals::detail
