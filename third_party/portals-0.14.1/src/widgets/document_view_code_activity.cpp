// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "document_view_code_activity.hpp"
#include "../text/code_syntax_fragment.hpp"
#include "document_view_state.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <portals/background.hpp>
#include <portals/ui.hpp>
#include <portals/worker_storage.hpp>
#include <utility>

namespace portals::detail {
namespace {
constexpr std::size_t ACTIVITY_BYTES = 64 * 1024;
constexpr std::size_t JOB_BYTES = 8 * 1024;
constexpr std::size_t SOURCE_RESIDENT_BYTES = 512 * 1024;
constexpr std::size_t SOURCE_EXTRA_BYTES = 256 * 1024;
constexpr std::size_t PROJECTION_BYTES = 64 * 1024;
constexpr std::size_t ROLE_BATCH = 256;
constexpr std::size_t WORK_ALLOWANCE = 64 * 1024;

CodeSyntaxFailure codeFailure(SourceError code) {
  return DocumentError{code, {}, {}};
}

SourceError backgroundFailure(BackgroundError error) noexcept {
  switch (error) {
  case BackgroundError::WOULD_BLOCK:
    return SourceError::WOULD_BLOCK;
  case BackgroundError::NO_MEMORY:
    return SourceError::NO_MEMORY;
  case BackgroundError::LIMIT_EXCEEDED:
    return SourceError::PAGE_TOO_LARGE;
  case BackgroundError::CLOSED:
    return SourceError::CLOSED;
  case BackgroundError::WRONG_THREAD:
    return SourceError::WRONG_THREAD;
  default:
    return SourceError::UNSUPPORTED;
  }
}

AsyncError deliveryFailure(SchedulerError error) noexcept {
  return error == SchedulerError::WOULD_BLOCK ? AsyncError::WOULD_BLOCK
         : error == SchedulerError::NO_MEMORY ? AsyncError::NO_MEMORY
                                              : AsyncError::CLOSED;
}

ManagedError activityFailure(Node<DocumentView> node, SourceError code) {
  const auto tree = code == SourceError::NO_MEMORY      ? TreeError::NO_MEMORY
                    : code == SourceError::WOULD_BLOCK  ? TreeError::WOULD_BLOCK
                    : code == SourceError::WRONG_THREAD ? TreeError::WRONG_THREAD
                    : code == SourceError::CLOSED       ? TreeError::CLOSED
                                                        : TreeError::INVALID_ARGUMENT;
  ManagedError error{ManagedPhase::PREPARE, node.id(), tree, {}, {}};
  error.source = code;
  error.operation = "DocumentView optional syntax presentation";
  return error;
}

ManagedError connectionFailure(Node<DocumentView> node, TreeError cause) {
  const auto source = cause == TreeError::NO_MEMORY      ? SourceError::NO_MEMORY
                      : cause == TreeError::WOULD_BLOCK  ? SourceError::WOULD_BLOCK
                      : cause == TreeError::WRONG_THREAD ? SourceError::WRONG_THREAD
                      : cause == TreeError::CLOSED       ? SourceError::CLOSED
                                                         : SourceError::CONTEXT_ERROR;
  auto error = activityFailure(node, source);
  error.cause = cause;
  return error;
}

bool addBytes(std::size_t &total, std::size_t count, std::size_t unit = 1) noexcept {
  if (unit && count > (std::numeric_limits<std::size_t>::max() - total) / unit)
    return false;
  total += count * unit;
  return true;
}

bool sameDecoder(const DocumentDecoderOptions &a, const DocumentDecoderOptions &b) noexcept {
  return a.explicitEncoding == b.explicitEncoding && a.hint == b.hint && a.policy == b.policy &&
         a.workLimit == b.workLimit && a.rejectNul == b.rejectNul && a.recognizeBom == b.recognizeBom;
}

struct SourceIdentity {
  const ByteDocumentSource *source{};
  DocumentRevision revision;
  DocumentDecoderOptions decoder;
  const CodeLanguageProfile *language{};
  DocumentLanguage sql{DocumentLanguage::PLAIN};
  std::size_t lexerBytes{};
  std::uint64_t scratchBytes{};

  bool operator==(const SourceIdentity &other) const noexcept {
    return source == other.source && revision == other.revision && sameDecoder(decoder, other.decoder) &&
           language == other.language && sql == other.sql && lexerBytes == other.lexerBytes &&
           scratchBytes == other.scratchBytes;
  }
};

SourceIdentity sourceIdentity(const DocumentViewState &state, DocumentRevision revision) {
  const auto &policy = *state.config.codeSyntax;
  const bool sql = policy.language->name == "sql" || policy.language->name == "mysql";
  const auto dialect = sql && (state.config.language == DocumentLanguage::MYSQL_LEXICAL ||
                               state.config.language == DocumentLanguage::POSTGRESQL_LEXICAL)
                         ? state.config.language
                         : DocumentLanguage::PLAIN;
  return {state.source.get(), revision,           state.config.decoder, policy.language, dialect,
          policy.lexerBytes,  policy.scratchBytes};
}

SourceIdentity sourceIdentity(const DocumentViewState &state) {
  return sourceIdentity(state, state.frame->status.revision);
}

enum class CodeWork {
  SOURCE,
  PREVIEW,
  EXACT
};

struct CodeDelivery {
  SourceCredit credit;
  CodeWork kind{};
  std::uint64_t sourceGeneration{};
  std::uint64_t frameGeneration{};
  std::shared_ptr<const DocumentPreparedFrame> base;
  std::shared_ptr<const DocumentCodeFrame> overlay;
  std::optional<CodeSyntaxFailure> error;
  DocumentEncoding encoding{DocumentEncoding::UNRESOLVED};
  bool storageBlocked{};
  bool artifactMissing{};
  bool projectionBlocked{};
  std::uint64_t storageEpoch{};
  std::size_t previewBytes{};
  std::size_t previewLexerBytes{};
  std::size_t maxFrameBytes{};

  explicit CodeDelivery(SourceCredit reservation) : credit(std::move(reservation)) {
  }
};

class CodeJob : public BackgroundJob {
public:
  CodeJob(BackgroundWorkClass work, SourceCredit credit, Publisher<UiDeliveryEnvelope> publisher, CodeWork kind,
          std::uint64_t sourceGeneration, std::uint64_t frameGeneration = 0)
      : BackgroundJob(work), result_(std::make_shared<CodeDelivery>(std::move(credit))),
        publisher_(std::move(publisher)) {
    result_->kind = kind;
    result_->sourceGeneration = sourceGeneration;
    result_->frameGeneration = frameGeneration;
  }

  std::expected<void, AsyncError> publish() override {
    if (stopToken().stop_requested())
      return std::unexpected(AsyncError::CANCELLED);
    auto sent = postUiDelivery(publisher_, result_, false);
    return sent ? std::expected<void, AsyncError>{} : std::unexpected(deliveryFailure(sent.error()));
  }

protected:
  std::shared_ptr<CodeDelivery> result_;

private:
  Publisher<UiDeliveryEnvelope> publisher_;
};

class SourceCodeJob final : public CodeJob {
public:
  SourceCodeJob(std::shared_ptr<ByteDocumentSource> source, SourceIdentity identity, BackgroundWorkerStorage &storage,
                WorkerStorageId slot, SourceCredit credit, Publisher<UiDeliveryEnvelope> publisher,
                std::uint64_t generation)
      : CodeJob(BackgroundWorkClass::LONG_RUNNING, std::move(credit), std::move(publisher), CodeWork::SOURCE,
                generation),
        source_(std::move(source)), identity_(identity), storage_(storage), slot_(slot) {
  }

  void run(std::stop_token stop) noexcept override {
    try {
      bool entered = false;
      result_->storageEpoch = storage_.changeEpoch();
      const auto built = storage_.withBuild(slot_, SOURCE_RESIDENT_BYTES, identity_.lexerBytes + SOURCE_EXTRA_BYTES,
                                            [&](WorkerStorageBuild &build) {
                                              entered = true;
                                              return buildArtifact(build, stop);
                                            });
      if (!built && !result_->error) {
        result_->error = codeFailure(backgroundFailure(built.error()));
        result_->storageBlocked = !entered && built.error() == BackgroundError::WOULD_BLOCK;
      }
    } catch (const std::bad_alloc &) {
      result_->error = codeFailure(SourceError::NO_MEMORY);
    } catch (...) {
      result_->error = codeFailure(SourceError::CALLBACK_FAILED);
    }
  }

private:
  std::expected<void, BackgroundError> buildArtifact(WorkerStorageBuild &build, std::stop_token stop) {
    const auto observed = source_->inspect(stop);
    if (!observed || observed->revision != identity_.revision) {
      result_->error = observed ? codeFailure(SourceError::REVISION_CHANGED) : CodeSyntaxFailure{observed.error()};
      return std::unexpected(BackgroundError::CALLBACK_FAILED);
    }
    CodeSyntaxOptions options;
    options.language = identity_.language;
    options.decoder = identity_.decoder;
    options.lexerBytes = identity_.lexerBytes;
    options.scratchBytes = identity_.scratchBytes;
    options.projectionBytes = PROJECTION_BYTES;
    options.sql.language = identity_.sql;
    auto artifact = CodeSyntaxDocument::create(source_, options, stop);
    if (!artifact) {
      result_->error = artifact.error();
      return std::unexpected(BackgroundError::CALLBACK_FAILED);
    }
    if ((*artifact)->metadata().revision != identity_.revision) {
      result_->error = codeFailure(SourceError::REVISION_CHANGED);
      return std::unexpected(BackgroundError::CALLBACK_FAILED);
    }
    result_->encoding = (*artifact)->encoding();
    const auto bytes = (*artifact)->workspaceBytes();
    std::unique_ptr<WorkerStorageValue> value = std::move(*artifact);
    return build.commit(value, bytes);
  }

  std::shared_ptr<ByteDocumentSource> source_;
  SourceIdentity identity_;
  BackgroundWorkerStorage &storage_;
  WorkerStorageId slot_;
};

std::expected<void, SourceError> validMaps(const DocumentPreparedFrame &frame) {
  if (frame.codeMapsLimited || frame.rows.size() != frame.anchors.size())
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  std::uint64_t end = 0;
  for (const auto &map : frame.codeMaps) {
    if (map.sourceBegin >= map.sourceEnd || map.sourceBegin < end ||
        (frame.status.byteExtent && map.sourceEnd > *frame.status.byteExtent))
      return std::unexpected(SourceError::INVALID_REPLY);
    end = map.sourceEnd;
  }
  return {};
}

std::expected<std::size_t, SourceError> overlayBytes(const DocumentPreparedFrame &frame) {
  std::size_t bytes = sizeof(DocumentCodeFrame) + JOB_BYTES;
  if (!addBytes(bytes, frame.rows.size(), sizeof(std::vector<DocumentCodeRun>) + 64))
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  for (const auto &row : frame.rows)
    if (!addBytes(bytes, row.graphemes().size(), sizeof(DocumentCodeRun)))
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
  return bytes;
}

std::expected<std::shared_ptr<const DocumentCodeFrame>, SourceError>
makeOverlay(std::shared_ptr<const DocumentPreparedFrame> frame, std::span<const std::string_view> roles,
            DocumentSyntaxAccuracy accuracy, SourceCredit credit) {
  auto overlay = std::make_shared<DocumentCodeFrame>();
  overlay->credit = std::move(credit);
  overlay->base = std::move(frame);
  overlay->accuracy = accuracy;
  overlay->rows.resize(overlay->base->rows.size());
  std::size_t mapped = 0;
  for (std::size_t row = 0; row < overlay->rows.size(); ++row) {
    const auto clusters = overlay->base->rows[row].graphemes();
    auto &runs = overlay->rows[row];
    runs.reserve(clusters.size());
    std::int32_t column = 0;
    std::string_view role;
    for (std::size_t index = 0; index < clusters.size(); ++index) {
      if (mapped < overlay->base->codeMaps.size()) {
        const auto &map = overlay->base->codeMaps[mapped];
        if (map.rowOffset < overlay->base->anchors[row] ||
            (map.rowOffset == overlay->base->anchors[row] && map.renderedBegin < clusters[index].byte_begin))
          return std::unexpected(SourceError::INVALID_REPLY);
        if (map.rowOffset == overlay->base->anchors[row] && map.renderedBegin == clusters[index].byte_begin) {
          if (mapped >= roles.size() || roles[mapped].empty())
            return std::unexpected(SourceError::INVALID_REPLY);
          role = roles[mapped++];
        }
      }
      // One raw source cluster can expand into several safe escape/padding
      // graphemes. Its first-scalar role lasts until the next mapped segment.
      if (!role.empty() && role != "syntax.normal" && role != "body") {
        if (!runs.empty() && runs.back().role == role && runs.back().first + runs.back().count == index)
          ++runs.back().count;
        else
          runs.push_back({column, index, 1, role});
      }
      if (column > std::numeric_limits<std::int32_t>::max() - clusters[index].cells)
        return std::unexpected(SourceError::PAGE_TOO_LARGE);
      column += clusters[index].cells;
    }
  }
  if (mapped != roles.size())
    return std::unexpected(SourceError::INVALID_REPLY);
  return std::shared_ptr<const DocumentCodeFrame>(std::move(overlay));
}

std::expected<void, CodeSyntaxFailure> exactRoles(const CodeSyntaxDocument &artifact,
                                                  const DocumentPreparedFrame &frame, std::span<std::string_view> roles,
                                                  std::stop_token stop) {
  if (artifact.metadata().revision != frame.status.revision || artifact.encoding() != frame.codeEncoding ||
      (frame.status.byteExtent && artifact.metadata().byteExtent != frame.status.byteExtent))
    return std::unexpected(codeFailure(SourceError::REVISION_CHANGED));
  std::size_t mapped = 0;
  std::array<CodeSyntaxRun, ROLE_BATCH> runs{};
  while (mapped < frame.codeMaps.size()) {
    const auto begin = frame.codeMaps[mapped].sourceBegin;
    const auto end =
      std::min(frame.codeMaps.back().sourceEnd, begin > std::numeric_limits<std::uint64_t>::max() - PROJECTION_BYTES
                                                  ? std::numeric_limits<std::uint64_t>::max()
                                                  : begin + PROJECTION_BYTES);
    auto cursor = begin;
    while (cursor < end) {
      const auto projected = artifact.project(cursor, end, runs, stop);
      if (!projected)
        return std::unexpected(projected.error());
      for (std::size_t run = 0; run < projected->produced; ++run) {
        const auto &token = runs[run];
        while (mapped < frame.codeMaps.size() && frame.codeMaps[mapped].sourceBegin >= token.sourceOffset &&
               frame.codeMaps[mapped].sourceBegin - token.sourceOffset < token.sourceLength)
          roles[mapped++] = token.role;
      }
      if (projected->nextSourceOffset <= cursor)
        return std::unexpected(codeFailure(SourceError::NO_PROGRESS));
      cursor = projected->nextSourceOffset;
    }
    if (mapped < frame.codeMaps.size() && frame.codeMaps[mapped].sourceBegin < end)
      return std::unexpected(codeFailure(SourceError::INVALID_REPLY));
  }
  return {};
}

std::expected<std::vector<DecodedScalar>, CodeSyntaxFailure>
previewScalars(ByteDocumentSource &source, DocumentReadBatch &batch, const DocumentPreparedFrame &frame,
               DocumentDecoderOptions options, std::stop_token stop) {
  const auto begin = frame.codeMaps.front().sourceBegin;
  const auto count = static_cast<std::size_t>(frame.codeMaps.back().sourceEnd - begin);
  std::array<std::byte, 4> prefix{};
  std::size_t prefixBytes = 1;
  switch (frame.codeEncoding) {
  case DocumentEncoding::UTF16LE:
    prefixBytes = 2;
    prefix[0] = std::byte{32};
    break;
  case DocumentEncoding::UTF16BE:
    prefixBytes = 2;
    prefix[1] = std::byte{32};
    break;
  case DocumentEncoding::UTF32LE:
    prefixBytes = 4;
    prefix[0] = std::byte{32};
    break;
  case DocumentEncoding::UTF32BE:
    prefixBytes = 4;
    prefix[3] = std::byte{32};
    break;
  case DocumentEncoding::UNRESOLVED:
    return std::unexpected(codeFailure(SourceError::UNSUPPORTED));
  default:
    prefix[0] = std::byte{32};
    break;
  }
  std::vector<std::byte> bytes(count + prefixBytes);
  std::copy_n(prefix.begin(), prefixBytes, bytes.begin());
  std::size_t copied = 0;
  while (copied < count) {
    const auto amount = std::min(source.maxPageBytes(), count - copied);
    auto page = batch.read({frame.status.revision, begin + copied, amount, 1}, stop);
    if (!page)
      return std::unexpected(CodeSyntaxFailure{page.error()});
    if (page->bytes().empty())
      return std::unexpected(codeFailure(SourceError::NO_PROGRESS));
    std::copy(page->bytes().begin(), page->bytes().end(), bytes.begin() + prefixBytes + copied);
    copied += page->bytes().size();
  }
  options.explicitEncoding = frame.codeEncoding;
  options.hint = frame.codeEncoding;
  DocumentDecoder decoder(options);
  std::vector<DecodedScalar> scalars;
  scalars.reserve(count + 4);
  std::array<DecodedScalar, ROLE_BATCH> decoded{};
  std::size_t offset = 0;
  bool synthetic = true;
  for (;;) {
    if (stop.stop_requested())
      return std::unexpected(codeFailure(SourceError::CANCELLED));
    const auto result = decoder.feed(std::span<const std::byte>(bytes).subspan(offset), offset, true, decoded);
    if (result.status == DocumentDecodeStatus::MALFORMED || result.status == DocumentDecodeStatus::INVALID_OFFSET ||
        result.status == DocumentDecodeStatus::UNSUPPORTED_POLICY ||
        result.status == DocumentDecodeStatus::ENCODING_UNRESOLVED) {
      auto diagnostic = result;
      if (diagnostic.errorOffset >= prefixBytes)
        diagnostic.errorOffset = begin + diagnostic.errorOffset - prefixBytes;
      return std::unexpected(CodeSyntaxFailure{DocumentError{SourceError::INVALID_REPLY, {}, {}}, diagnostic});
    }
    offset += result.inputConsumed;
    for (std::size_t index = 0; index < result.outputProduced; ++index) {
      auto scalar = decoded[index];
      if (synthetic) {
        if (scalar.scalar != U' ' || scalar.byteOffset != 0 || scalar.byteLength != prefixBytes)
          return std::unexpected(codeFailure(SourceError::INVALID_REPLY));
        synthetic = false;
        continue;
      }
      if (scalar.byteOffset < prefixBytes)
        return std::unexpected(codeFailure(SourceError::INVALID_REPLY));
      scalar.byteOffset = begin + scalar.byteOffset - prefixBytes;
      scalars.push_back(scalar);
    }
    if (result.status == DocumentDecodeStatus::DONE)
      break;
    if (!result.inputConsumed && !result.outputProduced)
      return std::unexpected(codeFailure(SourceError::NO_PROGRESS));
  }
  return scalars;
}

class ViewCodeJob final : public CodeJob {
public:
  ViewCodeJob(std::shared_ptr<ByteDocumentSource> source, std::shared_ptr<const DocumentPreparedFrame> frame,
              DocumentViewConfig config, BackgroundWorkerStorage *storage, WorkerStorageId slot, bool exact,
              std::size_t overlayBytes, SourceCredit credit, Publisher<UiDeliveryEnvelope> publisher,
              std::uint64_t sourceGeneration, std::uint64_t frameGeneration)
      : CodeJob(BackgroundWorkClass::INTERACTIVE, std::move(credit), std::move(publisher),
                exact ? CodeWork::EXACT : CodeWork::PREVIEW, sourceGeneration, frameGeneration),
        source_(std::move(source)), frame_(std::move(frame)), config_(config), storage_(storage), slot_(slot),
        exact_(exact), overlayBytes_(overlayBytes) {
    result_->base = frame_;
    result_->previewBytes = config.codeSyntax->previewBytes;
    result_->previewLexerBytes = config.codeSyntax->previewLexerBytes;
    result_->maxFrameBytes = config.maxFrameBytes;
  }

  void run(std::stop_token stop) noexcept override {
    try {
      const auto valid = validMaps(*frame_);
      if (!valid) {
        result_->error = codeFailure(valid.error());
        return;
      }
      std::vector<std::string_view> roles(frame_->codeMaps.size());
      if (exact_) {
        const auto beforeEpoch = storage_->changeEpoch();
        bool enteredBorrow = false;
        const auto projected =
          storage_->withRead(slot_, [&](const WorkerStorageValue &value) -> std::expected<void, BackgroundError> {
            enteredBorrow = true;
            // This activity alone registers/builds the fenced slot and always commits this type.
            const auto &artifact = static_cast<const CodeSyntaxDocument &>(value);
            const auto prepared = exactRoles(artifact, *frame_, roles, stop);
            if (!prepared) {
              result_->error = prepared.error();
              return std::unexpected(BackgroundError::CALLBACK_FAILED);
            }
            result_->encoding = artifact.encoding();
            return {};
          });
        if (!projected && !result_->error) {
          result_->error = codeFailure(backgroundFailure(projected.error()));
          result_->artifactMissing = !enteredBorrow && projected.error() == BackgroundError::WOULD_BLOCK;
        }
        if (result_->error && result_->error->source.code == SourceError::WOULD_BLOCK && !result_->artifactMissing) {
          result_->projectionBlocked = true;
          // withRead releases an entered borrow exactly once. Discount only
          // that release; concurrent external progress must remain observable.
          result_->storageEpoch = beforeEpoch + (enteredBorrow ? std::uint64_t{1} : std::uint64_t{0});
        }
      } else if (!frame_->codeMaps.empty()) {
        if (frame_->codeMaps.back().sourceEnd - frame_->codeMaps.front().sourceBegin >
            config_.codeSyntax->previewBytes) {
          result_->error = codeFailure(SourceError::PAGE_TOO_LARGE);
          return;
        }
        auto batch = DocumentReadBatch::create(source_, stop);
        if (!batch) {
          result_->error = batch.error();
          return;
        }
        if (batch->metadata().revision != frame_->status.revision ||
            batch->metadata().byteExtent != frame_->status.byteExtent) {
          result_->error = codeFailure(SourceError::REVISION_CHANGED);
          return;
        }
        auto scalars = previewScalars(*source_, *batch, *frame_, config_.decoder, stop);
        if (!scalars) {
          result_->error = scalars.error();
          return;
        }
        std::vector<CodeSyntaxRun> runs(scalars->size() + 1);
        CodeSyntaxFragmentOptions options;
        options.language = config_.codeSyntax->language;
        options.lexerBytes = config_.codeSyntax->previewLexerBytes;
        options.scratchBytes = 2 * 1024 * 1024;
        options.maxCanonicalBytes = std::min(config_.maxFrameBytes, config_.codeSyntax->previewBytes) * 4;
        const auto preview = previewCodeSyntax(*scalars, source_->budget(), options, runs, stop);
        if (!preview) {
          result_->error = preview.error();
          return;
        }
        if (!preview->complete) {
          result_->error = codeFailure(SourceError::INVALID_REPLY);
          return;
        }
        std::size_t mapped = 0;
        for (std::size_t run = 0; run < preview->produced; ++run)
          while (mapped < frame_->codeMaps.size() && frame_->codeMaps[mapped].sourceBegin >= runs[run].sourceOffset &&
                 frame_->codeMaps[mapped].sourceBegin - runs[run].sourceOffset < runs[run].sourceLength)
            roles[mapped++] = runs[run].role;
        if (mapped != roles.size()) {
          result_->error = codeFailure(SourceError::INVALID_REPLY);
          return;
        }
        const auto sealed = batch->seal(stop);
        if (!sealed) {
          result_->error = sealed.error();
          return;
        }
        result_->encoding = frame_->codeEncoding;
      }
      if (result_->error)
        return;
      if (exact_ && frame_->codeMaps.empty()) {
        auto batch = DocumentReadBatch::create(source_, stop);
        if (!batch) {
          result_->error = batch.error();
          return;
        }
        if (batch->metadata().revision != frame_->status.revision ||
            batch->metadata().byteExtent != frame_->status.byteExtent) {
          result_->error = codeFailure(SourceError::REVISION_CHANGED);
          return;
        }
        const auto sealed = batch->seal(stop);
        if (!sealed) {
          result_->error = sealed.error();
          return;
        }
      }
      auto credit = result_->credit.split({overlayBytes_, 0, 0, 0});
      if (!credit) {
        result_->error = codeFailure(credit.error());
        return;
      }
      const auto overlay = makeOverlay(
        frame_, roles, exact_ ? DocumentSyntaxAccuracy::EXACT : DocumentSyntaxAccuracy::PREVIEW, std::move(*credit));
      if (!overlay)
        result_->error = codeFailure(overlay.error());
      else
        result_->overlay = *overlay;
    } catch (const std::bad_alloc &) {
      result_->error = codeFailure(SourceError::NO_MEMORY);
    } catch (...) {
      result_->error = codeFailure(SourceError::CALLBACK_FAILED);
    }
  }

private:
  std::shared_ptr<ByteDocumentSource> source_;
  std::shared_ptr<const DocumentPreparedFrame> frame_;
  DocumentViewConfig config_;
  BackgroundWorkerStorage *storage_;
  WorkerStorageId slot_;
  bool exact_;
  std::size_t overlayBytes_;
};

class CodeActivity final : public ui::detail::SceneActivity, public std::enable_shared_from_this<CodeActivity> {
public:
  CodeActivity(ManagedScene &scene, Node<DocumentView> node, std::weak_ptr<const void> lifetime,
               std::weak_ptr<DocumentViewState> state, SourceCredit credit)
      : credit_(std::move(credit)), app_(ui::detail::SceneAccess::application(scene)), node_(node),
        lifetime_(std::move(lifetime)), state_(std::move(state)) {
  }

  ~CodeActivity() override {
    cancel();
  }

  bool active() const noexcept override {
    return !closed_ && !lifetime_.expired() && !state_.expired();
  }

  bool requiresPreparedLayout() const noexcept override {
    return true;
  }

  void prepared() noexcept override {
    service();
  }

  void layoutPrepared(const LayoutSnapshot &) noexcept override {
    service();
  }

  void retire() noexcept override {
    cancel();
  }

  std::expected<void, ManagedError> connect(const std::shared_ptr<SourceBudget> &budget) {
    auto delivery = app_.tree().connect<UiDeliveryEnvelope>(
      node_, [weak = weak_from_this()](Widget &, std::shared_ptr<const UiDeliveryEnvelope> envelope) {
        if (auto self = weak.lock(); self && self->active()) {
          auto state = self->state_.lock();
          const auto result = std::static_pointer_cast<const CodeDelivery>(envelope->payload);
          // A setter may run before service has advanced our local generation.
          if (state && state->source && state->config.codeSyntax && result && self->identity_ &&
              self->identity_->revision.source == state->source->stamp() &&
              sourceIdentity(*state, self->identity_->revision) == *self->identity_ &&
              (!state->frame || state->frame->status.revision == self->identity_->revision) &&
              result->sourceGeneration == self->sourceGeneration_) {
            if (result->kind == CodeWork::SOURCE)
              self->sourceCompletion_ = result;
            else if (state->frame && result->frameGeneration == self->frameGeneration_ &&
                     result->base == state->frame &&
                     (result->kind != CodeWork::PREVIEW ||
                      (state->config.syntax != DocumentSyntaxPolicy::EXACT &&
                       result->previewBytes == state->config.codeSyntax->previewBytes &&
                       result->previewLexerBytes == state->config.codeSyntax->previewLexerBytes &&
                       result->maxFrameBytes == state->config.maxFrameBytes)))
              self->viewCompletion_ = result;
          }
        }
        envelope->complete({});
      });
    if (!delivery)
      return std::unexpected(connectionFailure(node_, delivery.error()));
    auto wake = app_.tree().connect<int>(node_, [](Widget &, std::shared_ptr<const int>) {
    });
    if (!wake)
      return std::unexpected(connectionFailure(node_, wake.error()));
    auto sourceCapacity = budget->observeCapacity(wake->publisher);
    if (!sourceCapacity)
      return std::unexpected(activityFailure(node_, sourceCapacity.error()));
    auto viewCapacity = budget->observeCapacity(wake->publisher);
    if (!viewCapacity)
      return std::unexpected(activityFailure(node_, viewCapacity.error()));
    connection_ = std::move(*delivery);
    wake_ = std::move(*wake);
    sourceCapacity_ = std::move(*sourceCapacity);
    viewCapacity_ = std::move(*viewCapacity);
    observedBudget_ = budget.get();
    return {};
  }

  void cancel() noexcept override {
    if (closed_)
      return;
    closed_ = true;
    if (sourceLatest_)
      sourceLatest_->cancel();
    if (viewLatest_)
      viewLatest_->cancel();
    lease_.retire();
    sourceCapacity_.disarm();
    viewCapacity_.disarm();
    sourceCapacity_ = {};
    viewCapacity_ = {};
    (void)connection_.subscription.disconnect();
    (void)wake_.subscription.disconnect();
    sourceCompletion_.reset();
    viewCompletion_.reset();
    frame_.reset();
    if (auto state = state_.lock(); state && state->codeActivity.get() == this) {
      state->code.frame.reset();
      state->code.refining = false;
      state->code.state = DocumentSyntaxState::DISABLED;
    }
  }

  void service() noexcept override {
    if (!active()) {
      cancel();
      return;
    }
    try {
      update();
    } catch (const std::bad_alloc &) {
      optionalFailure(SourceError::NO_MEMORY);
    } catch (...) {
      optionalFailure(SourceError::CALLBACK_FAILED);
    }
  }

private:
  void optionalFailure(SourceError error) noexcept {
    if (auto state = state_.lock()) {
      state->code.error = codeFailure(error);
      state->code.state = error == SourceError::PAGE_TOO_LARGE || error == SourceError::NO_MEMORY
                            ? DocumentSyntaxState::RESOURCE_LIMIT
                            : DocumentSyntaxState::UNAVAILABLE;
    }
  }

  void invalidate() noexcept {
    (void)app_.tree().invalidate(node_, Invalidation::PAINT);
  }

  void clearSource(DocumentViewState &state) {
    if (sourceLatest_)
      sourceLatest_->cancel();
    if (viewLatest_)
      viewLatest_->cancel();
    lease_.retire();
    lease_ = {};
    ++sourceGeneration_;
    ++frameGeneration_;
    sourceCompletion_.reset();
    viewCompletion_.reset();
    sourceFailure_.reset();
    viewFailure_.reset();
    sourceReady_ = false;
    sourceRunning_ = false;
    sourceAttempted_ = false;
    sourceCapacityBlocked_ = false;
    viewStorageBlocked_ = false;
    viewRunning_ = false;
    viewAttempted_ = false;
    viewCapacityBlocked_ = false;
    storageBlocked_ = false;
    frame_.reset();
    sourceCapacity_.disarm();
    viewCapacity_.disarm();
    state.code = {};
  }

  void consume(DocumentViewState &state) {
    if (auto completed = std::exchange(sourceCompletion_, {})) {
      sourceRunning_ = false;
      sourceFailure_ = completed->error;
      sourceReady_ = !completed->error;
      storageBlocked_ = completed->storageBlocked;
      storageEpoch_ = completed->storageEpoch;
      if (sourceReady_) {
        state.code.encoding = completed->encoding;
        viewAttempted_ = false;
        if (viewLatest_)
          viewLatest_->cancel();
        viewRunning_ = false;
        ++frameGeneration_;
      } else if (sourceFailure_ && sourceFailure_->source.code == SourceError::WOULD_BLOCK &&
                 sourceFailure_->source.budgetDemand) {
        auto armed = sourceCapacity_.arm(*sourceFailure_->source.budgetDemand);
        if (armed)
          sourceCapacityBlocked_ = true;
        else
          sourceFailure_ = codeFailure(armed.error());
      }
      invalidate();
    }
    if (auto completed = std::exchange(viewCompletion_, {})) {
      if (completed->base != state.frame || completed->frameGeneration != frameGeneration_)
        return;
      viewRunning_ = false;
      viewFailure_ = completed->error;
      if (completed->artifactMissing) {
        sourceReady_ = false;
        sourceAttempted_ = false;
        viewAttempted_ = false;
      } else if (completed->projectionBlocked && storage_) {
        viewStorageBlocked_ = true;
        viewStorageEpoch_ = completed->storageEpoch;
      } else if (completed->overlay) {
        state.code.frame = completed->overlay;
        state.code.encoding = completed->encoding;
        viewFailure_.reset();
        invalidate();
      } else if (viewFailure_ && viewFailure_->source.code == SourceError::WOULD_BLOCK &&
                 viewFailure_->source.budgetDemand) {
        auto armed = viewCapacity_.arm(*viewFailure_->source.budgetDemand);
        if (armed)
          viewCapacityBlocked_ = true;
      }
      invalidate();
    }
  }

  std::expected<SourceBudgetUsage, SourceError> sourcePeak(const DocumentViewState &state) const {
    const auto viewport = documentPreparationBytes(state.frame->viewport, state.config);
    if (!viewport)
      return std::unexpected(viewport.error());
    std::size_t bytes = JOB_BYTES + SOURCE_RESIDENT_BYTES + SOURCE_EXTRA_BYTES;
    if (!addBytes(bytes, state.config.codeSyntax->lexerBytes) || !addBytes(bytes, *viewport, 2))
      return std::unexpected(SourceError::PAGE_TOO_LARGE);
    // Two viewport workspaces remain available while the long worker owns its pass.
    return SourceBudgetUsage{bytes, 12, 2, 0};
  }

  void dispatchSource(DocumentViewState &state) {
    if (sourceRunning_ || sourceReady_ || sourceAttempted_ || !executor_)
      return;
    const auto capabilities = state.source->capabilities();
    if (!executor_->supportsWorkClass(BackgroundWorkClass::LONG_RUNNING) || !storage_ || !capabilities.readSessions ||
        !capabilities.independentReadSessions) {
      sourceFailure_ = codeFailure(SourceError::UNSUPPORTED);
      sourceAttempted_ = true;
      return;
    }
    if (!lease_.id().value) {
      const auto epoch = storage_->changeEpoch();
      auto slot = storage_->registerSlot();
      if (!slot) {
        sourceFailure_ = codeFailure(backgroundFailure(slot.error()));
        storageBlocked_ = slot.error() == BackgroundError::WOULD_BLOCK;
        storageEpoch_ = epoch;
        sourceAttempted_ = true;
        return;
      }
      lease_ = std::move(*slot);
    }
    const auto peak = sourcePeak(state);
    if (!peak) {
      sourceFailure_ = codeFailure(peak.error());
      sourceAttempted_ = true;
      return;
    }
    auto credit = sourceCapacity_.reserve({JOB_BYTES, 0, 0, 0}, *peak);
    if (!credit) {
      sourceFailure_ = codeFailure(credit.error());
      sourceAttempted_ = true;
      if (credit.error() == SourceError::WOULD_BLOCK) {
        const auto armed = sourceCapacity_.arm(*peak);
        sourceCapacityBlocked_ = armed.has_value();
        if (!armed)
          sourceFailure_ = codeFailure(armed.error());
      }
      return;
    }
    auto job = std::make_unique<SourceCodeJob>(state.source, *identity_, *storage_, lease_.id(), std::move(*credit),
                                               connection_.publisher, sourceGeneration_);
    const auto admitted = sourceLatest_->replace(std::move(job));
    sourceAttempted_ = true;
    if (!admitted)
      sourceFailure_ = codeFailure(backgroundFailure(admitted.error()));
    else {
      sourceRunning_ = true;
      sourceFailure_.reset();
    }
  }

  void dispatchView(DocumentViewState &state) {
    if (viewRunning_ || viewAttempted_ || !executor_ || state.config.mode != DocumentViewMode::TEXT)
      return;
    const bool exact = sourceReady_;
    if (!exact && state.config.syntax == DocumentSyntaxPolicy::EXACT)
      return;
    const auto valid = validMaps(*frame_);
    if (!valid) {
      viewFailure_ = codeFailure(valid.error());
      viewAttempted_ = true;
      return;
    }
    const auto overlay = overlayBytes(*frame_);
    if (!overlay) {
      viewFailure_ = codeFailure(overlay.error());
      viewAttempted_ = true;
      return;
    }
    std::size_t bytes = *overlay;
    if (!addBytes(bytes, JOB_BYTES + WORK_ALLOWANCE) ||
        !addBytes(bytes, frame_->codeMaps.size(), sizeof(std::string_view))) {
      viewFailure_ = codeFailure(SourceError::PAGE_TOO_LARGE);
      viewAttempted_ = true;
      return;
    }
    std::size_t extra = SOURCE_EXTRA_BYTES;
    if (!exact && !frame_->codeMaps.empty()) {
      const auto raw = frame_->codeMaps.back().sourceEnd - frame_->codeMaps.front().sourceBegin;
      if (raw > state.config.codeSyntax->previewBytes || raw > std::numeric_limits<std::size_t>::max() - 4 ||
          !addBytes(bytes, static_cast<std::size_t>(raw) + 4, sizeof(DecodedScalar) + sizeof(CodeSyntaxRun) + 1) ||
          !addBytes(extra, state.config.codeSyntax->previewLexerBytes) || !addBytes(extra, SOURCE_EXTRA_BYTES)) {
        viewFailure_ = codeFailure(SourceError::PAGE_TOO_LARGE);
        viewAttempted_ = true;
        return;
      }
    }
    auto peakBytes = bytes;
    if (!addBytes(peakBytes, extra)) {
      viewFailure_ = codeFailure(SourceError::PAGE_TOO_LARGE);
      viewAttempted_ = true;
      return;
    }
    const SourceBudgetUsage peak{peakBytes, exact ? std::size_t{1} : std::size_t{8}, 1, 0};
    auto credit = viewCapacity_.reserve({bytes, 0, 0, 0}, peak);
    if (!credit) {
      viewFailure_ = codeFailure(credit.error());
      viewAttempted_ = true;
      if (credit.error() == SourceError::WOULD_BLOCK)
        viewCapacityBlocked_ = viewCapacity_.arm(peak).has_value();
      return;
    }
    auto job =
      std::make_unique<ViewCodeJob>(state.source, frame_, state.config, storage_, lease_.id(), exact, *overlay,
                                    std::move(*credit), connection_.publisher, sourceGeneration_, frameGeneration_);
    const auto admitted = viewLatest_->replace(std::move(job));
    viewAttempted_ = true;
    if (!admitted)
      viewFailure_ = codeFailure(backgroundFailure(admitted.error()));
    else {
      viewRunning_ = true;
      viewFailure_.reset();
    }
  }

  void update() {
    auto state = state_.lock();
    if (!state || !state->config.codeSyntax || !state->source) {
      cancel();
      return;
    }
    // Replacement/codec/profile retirement cannot wait for the next readable
    // frame. A temporarily absent viewport alone does not retire source work.
    if (identity_ && (identity_->revision.source != state->source->stamp() ||
                      sourceIdentity(*state, identity_->revision) != *identity_)) {
      clearSource(*state);
      identity_.reset();
    }
    if (state->source->budget().get() != observedBudget_) {
      // Replacement may have its own ledger. Stage all new observer ownership
      // before releasing the metadata reservation on the previous source.
      auto credit = state->source->budget()->reserve({ACTIVITY_BYTES, 0, 0, 1});
      if (!credit) {
        optionalFailure(credit.error());
        return;
      }
      auto sourceCapacity = state->source->budget()->observeCapacity(wake_.publisher);
      if (!sourceCapacity) {
        optionalFailure(sourceCapacity.error());
        return;
      }
      auto viewCapacity = state->source->budget()->observeCapacity(wake_.publisher);
      if (!viewCapacity) {
        optionalFailure(viewCapacity.error());
        return;
      }
      sourceCapacity_ = std::move(*sourceCapacity);
      viewCapacity_ = std::move(*viewCapacity);
      credit_ = std::move(*credit);
      observedBudget_ = state->source->budget().get();
    }
    if (!state->frame || !state->frame->status.revision.dataRevision)
      return;
    const auto key = sourceIdentity(*state);
    if (!identity_ || *identity_ != key) {
      clearSource(*state);
      identity_ = key;
      refreshSerial_ = state->sourceRefreshSerial;
    }
    auto *executor = app_.background();
    if (!executor) {
      optionalFailure(SourceError::UNSUPPORTED);
      return;
    }
    if (executor_ != executor) {
      clearSource(*state);
      executor_ = executor;
      storage_ = executor_->workerStorage();
      sourceLatest_ = std::make_unique<BackgroundLatest>(*executor_);
      viewLatest_ = std::make_unique<BackgroundLatest>(*executor_);
    }
    if (sourceLatest_) {
      const auto serviced = sourceLatest_->service();
      if (!serviced) {
        sourceFailure_ = codeFailure(backgroundFailure(serviced.error()));
        sourceRunning_ = false;
      }
    }
    if (viewLatest_) {
      const auto serviced = viewLatest_->service();
      if (!serviced) {
        viewFailure_ = codeFailure(backgroundFailure(serviced.error()));
        viewRunning_ = false;
      }
    }
    consume(*state);
    if (sourceCapacity_.takeReady()) {
      sourceCapacityBlocked_ = false;
      if (!sourceRunning_ && !sourceReady_)
        sourceAttempted_ = false;
    }
    if (viewCapacity_.takeReady()) {
      viewCapacityBlocked_ = false;
      viewAttempted_ = false;
    }
    if (storageBlocked_ && storage_ && storage_->changeEpoch() != storageEpoch_) {
      storageBlocked_ = false;
      sourceAttempted_ = false;
    }
    if (viewStorageBlocked_ && storage_ && storage_->changeEpoch() != viewStorageEpoch_) {
      viewStorageBlocked_ = false;
      viewAttempted_ = false;
    }
    if (state->sourceRefreshSerial != refreshSerial_) {
      refreshSerial_ = state->sourceRefreshSerial;
      if (!sourceRunning_ && !sourceReady_) {
        sourceAttempted_ = false;
        sourceFailure_.reset();
      }
    }
    if (state->config.syntax == DocumentSyntaxPolicy::PREVIEW && sourceRunning_) {
      sourceLatest_->cancel();
      lease_.retire();
      lease_ = {};
      sourceRunning_ = false;
      sourceAttempted_ = false;
      sourceFailure_.reset();
      ++sourceGeneration_;
    }
    if (frame_ != state->frame || policy_ != state->config.syntax ||
        previewBytes_ != state->config.codeSyntax->previewBytes ||
        previewLexerBytes_ != state->config.codeSyntax->previewLexerBytes ||
        maxFrameBytes_ != state->config.maxFrameBytes) {
      if (viewLatest_)
        viewLatest_->cancel();
      frame_ = state->frame;
      policy_ = state->config.syntax;
      previewBytes_ = state->config.codeSyntax->previewBytes;
      previewLexerBytes_ = state->config.codeSyntax->previewLexerBytes;
      maxFrameBytes_ = state->config.maxFrameBytes;
      ++frameGeneration_;
      viewRunning_ = false;
      viewAttempted_ = false;
      viewCapacityBlocked_ = false;
      viewStorageBlocked_ = false;
      viewCapacity_.disarm();
      viewCompletion_.reset();
      viewFailure_.reset();
      if (state->code.frame &&
          (state->code.frame->base != frame_ || (policy_ == DocumentSyntaxPolicy::EXACT && !sourceReady_)))
        state->code.frame.reset();
    }
    // Immediate finite preview gets first interactive admission. Full-source
    // work has its independent lane/identity and never captures this viewport.
    dispatchView(*state);
    if (state->config.syntax != DocumentSyntaxPolicy::PREVIEW)
      dispatchSource(*state);
    state->code.refining = sourceRunning_;
    state->code.error = viewFailure_ ? viewFailure_ : sourceFailure_;
    if (state->code.frame && state->code.frame->base == state->frame) {
      state->code.state = state->code.frame->accuracy == DocumentSyntaxAccuracy::EXACT ? DocumentSyntaxState::READY
                                                                                       : DocumentSyntaxState::PREVIEW;
    } else if (state->code.error) {
      const auto error = state->code.error->source.code;
      state->code.state = error == SourceError::PAGE_TOO_LARGE || error == SourceError::NO_MEMORY
                            ? DocumentSyntaxState::RESOURCE_LIMIT
                          : error == SourceError::UNSUPPORTED ? DocumentSyntaxState::UNSUPPORTED_PROFILE
                          : error == SourceError::WOULD_BLOCK ? DocumentSyntaxState::PENDING
                                                              : DocumentSyntaxState::UNAVAILABLE;
    } else
      state->code.state = DocumentSyntaxState::PENDING;
  }

  SourceCredit credit_;
  Application &app_;
  Node<DocumentView> node_;
  std::weak_ptr<const void> lifetime_;
  std::weak_ptr<DocumentViewState> state_;
  const SourceBudget *observedBudget_{};
  SchedulerConnection<UiDeliveryEnvelope> connection_;
  SchedulerConnection<int> wake_;
  SourceCapacityObserver sourceCapacity_;
  SourceCapacityObserver viewCapacity_;
  BackgroundExecutor *executor_{};
  BackgroundWorkerStorage *storage_{};
  std::unique_ptr<BackgroundLatest> sourceLatest_;
  std::unique_ptr<BackgroundLatest> viewLatest_;
  WorkerStorageLease lease_;
  std::optional<SourceIdentity> identity_;
  std::shared_ptr<const DocumentPreparedFrame> frame_;
  std::shared_ptr<const CodeDelivery> sourceCompletion_;
  std::shared_ptr<const CodeDelivery> viewCompletion_;
  std::optional<CodeSyntaxFailure> sourceFailure_;
  std::optional<CodeSyntaxFailure> viewFailure_;
  DocumentSyntaxPolicy policy_{DocumentSyntaxPolicy::AUTO};
  std::uint64_t sourceGeneration_{};
  std::uint64_t frameGeneration_{};
  std::uint64_t refreshSerial_{};
  std::uint64_t storageEpoch_{};
  std::uint64_t viewStorageEpoch_{};
  std::size_t previewBytes_{};
  std::size_t previewLexerBytes_{};
  std::size_t maxFrameBytes_{};
  bool sourceRunning_{};
  bool sourceReady_{};
  bool sourceAttempted_{};
  bool sourceCapacityBlocked_{};
  bool storageBlocked_{};
  bool viewRunning_{};
  bool viewAttempted_{};
  bool viewCapacityBlocked_{};
  bool viewStorageBlocked_{};
  bool closed_{};
};

static_assert(sizeof(CodeActivity) < ACTIVITY_BYTES / 2);
} // namespace

std::expected<std::shared_ptr<ui::detail::SceneActivity>, ManagedError>
attachDocumentCodeActivity(ManagedScene &scene, Node<DocumentView> node, std::weak_ptr<const void> lifetime,
                           std::weak_ptr<DocumentViewState> weakState) {
  auto state = weakState.lock();
  if (!state || !state->source)
    return std::unexpected(activityFailure(node, SourceError::INVALID_ARGUMENT));
  auto credit = state->source->budget()->reserve({ACTIVITY_BYTES, 0, 0, 1});
  if (!credit)
    return std::unexpected(activityFailure(node, credit.error()));
  try {
    auto activity = std::make_shared<CodeActivity>(scene, node, std::move(lifetime), weakState, std::move(*credit));
    const auto connected = activity->connect(state->source->budget());
    if (!connected)
      return std::unexpected(connected.error());
    const auto admitted = ui::detail::SceneAccess::admitActivity(scene, activity);
    if (!admitted)
      return std::unexpected(admitted.error());
    return std::shared_ptr<ui::detail::SceneActivity>(std::move(activity));
  } catch (const std::bad_alloc &) {
    return std::unexpected(activityFailure(node, SourceError::NO_MEMORY));
  } catch (...) {
    return std::unexpected(activityFailure(node, SourceError::CALLBACK_FAILED));
  }
}
} // namespace portals::detail
