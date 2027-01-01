// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/text_annotation_scan.hpp>

#include <portals/document_encoding.hpp>
#include <portals/document_highlight.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <new>
#include <optional>
#include <string_view>
#include <utility>

namespace portals {
namespace {

constexpr std::string_view BACKEND_ID = "portals.document-highlighter";
constexpr std::string_view BACKEND_VERSION = "1";
constexpr std::string_view DECODING = "utf8-strict-bom";
constexpr std::size_t SCALAR_CAPACITY = 256;
constexpr std::size_t RUN_CAPACITY = 128;
constexpr std::size_t WORK_METADATA_BYTES = 4096;
constexpr std::size_t OPTIONS_CAPACITY = 256;

std::string_view languageName(DocumentLanguage language) noexcept {
  switch (language) {
  case DocumentLanguage::PLAIN:
    return "plain";
  case DocumentLanguage::POSTGRESQL_LEXICAL:
    return "postgresql-lexical";
  case DocumentLanguage::MYSQL_LEXICAL:
    return "mysql-lexical";
  case DocumentLanguage::MARKDOWN_SOURCE:
    return "markdown-source";
  }

  return {};
}

bool validOptions(const TextAnnotationScanOptions &options) noexcept {
  const auto &lexer = options.highlighter;

  return !languageName(lexer.language).empty() && lexer.workLimit && lexer.maxDelimiterLength &&
         lexer.maxDelimiterLength <= 64 && lexer.maxCommentDepth && lexer.mysqlServerVersion &&
         lexer.mysqlServerVersion <= 999999 &&
         (lexer.mysqlMode == DocumentMySqlMode::NORMAL || lexer.mysqlMode == DocumentMySqlMode::NO_BACKSLASH_ESCAPES) &&
         options.inputBytesPerTurn && options.scalarsPerTurn && options.scalarsPerTurn <= SCALAR_CAPACITY &&
         options.runsPerTurn && options.runsPerTurn <= RUN_CAPACITY;
}

struct OptionKey {
  std::array<char, OPTIONS_CAPACITY> bytes{};
  std::size_t length{};

  void append(std::uint64_t number) noexcept {
    if (length) {
      bytes[length++] = ':';
    }

    const auto converted = std::to_chars(bytes.data() + length, bytes.data() + bytes.size(), number);

    length = static_cast<std::size_t>(converted.ptr - bytes.data());
  }

  std::string_view view() const noexcept {
    return {bytes.data(), length};
  }
};

OptionKey optionKey(const TextAnnotationScanOptions &options) noexcept {
  OptionKey key;
  const auto &lexer = options.highlighter;

  key.append(lexer.workLimit);
  key.append(lexer.maxDelimiterLength);
  key.append(lexer.maxCommentDepth);
  key.append(static_cast<std::uint64_t>(lexer.mysqlMode));
  key.append(lexer.mysqlServerVersion);
  key.append(options.inputBytesPerTurn);
  key.append(options.scalarsPerTurn);
  key.append(options.runsPerTurn);

  return key;
}

bool validRepresentation(std::string_view representation) noexcept {
  return representation == "raw-utf8" || representation == "canonical-lf";
}

std::string_view roleName(SemanticRole role) noexcept {
  switch (role) {
  case SemanticRole::NORMAL:
    return "syntax.normal";
  case SemanticRole::KEYWORD:
    return "syntax.keyword";
  case SemanticRole::NUMBER:
    return "syntax.number";
  case SemanticRole::STRING:
    return "syntax.string";
  case SemanticRole::COMMENT:
    return "syntax.comment";
  case SemanticRole::IDENTIFIER:
    return "syntax.identifier";
  case SemanticRole::OPERATOR:
    return "syntax.operator";
  case SemanticRole::HEADING:
    return "syntax.heading";
  case SemanticRole::MARKUP:
    return "syntax.markup";
  }

  return {};
}

std::uint64_t bomBytes(std::string_view source) noexcept {
  return source.starts_with("\xef\xbb\xbf") ? 3 : 0;
}

} // namespace

struct TextAnnotationScan::Impl {
  SourceCredit credit;
  std::shared_ptr<const TextAnnotationSnapshot> snapshot;
  TextAnnotationBuilder builder;
  TextAnnotationScanOptions options;
  DocumentDecoder decoder;
  DocumentHighlighter highlighter;
  std::array<DecodedScalar, SCALAR_CAPACITY> scalars{};
  std::array<TokenRun, RUN_CAPACITY> runs{};
  std::array<std::uint32_t, 9> roleIndices{};
  std::size_t scalarCount{};
  std::size_t scalarOffset{};
  std::size_t inputOffset{};
  bool decoderDone{};
  bool completed{};
  std::optional<SourceError> failure;
  std::shared_ptr<const TextAnnotations> result;

  Impl(SourceCredit reservation, std::shared_ptr<const TextAnnotationSnapshot> source, TextAnnotationBuilder staging,
       TextAnnotationScanOptions policy)
      : credit(std::move(reservation)), snapshot(std::move(source)), builder(std::move(staging)), options(policy),
        decoder({DocumentEncoding::UTF8, DocumentEncoding::UNRESOLVED, DocumentDecodePolicy::STRICT_MODE,
                 options.inputBytesPerTurn}),
        highlighter(options.highlighter, bomBytes(snapshot->text())) {
  }

  std::expected<void, SourceError> addRoles() {
    for (std::size_t index = 0; index < roleIndices.size(); ++index) {
      const auto role = static_cast<SemanticRole>(index);
      const auto interned = builder.internRole(roleName(role), role);

      if (!interned) {
        return std::unexpected(interned.error());
      }

      roleIndices[index] = *interned;
    }

    return {};
  }

  std::expected<TextAnnotationScanProgress, SourceError> fail(SourceError error) noexcept {
    failure = error;

    return std::unexpected(error);
  }

  std::expected<TextAnnotationScanProgress, SourceError> advance(std::stop_token stop) {
    if (failure) {
      return std::unexpected(*failure);
    }

    if (completed) {
      return TextAnnotationScanProgress{DocumentHighlightStatus::DONE, 0, 0, 0};
    }

    if (stop.stop_requested()) {
      return fail(SourceError::CANCELLED);
    }

    TextAnnotationScanProgress progress;

    if (scalarOffset == scalarCount && !decoderDone) {
      const auto source = snapshot->text();
      const auto count = std::min(options.inputBytesPerTurn, source.size() - inputOffset);
      const auto input = std::as_bytes(std::span(source.data() + inputOffset, count));
      const auto decoded = decoder.feed(input, inputOffset, inputOffset + count == source.size(),
                                        std::span(scalars).first(options.scalarsPerTurn));

      if (decoded.status == DocumentDecodeStatus::MALFORMED ||
          decoded.status == DocumentDecodeStatus::ENCODING_UNRESOLVED ||
          decoded.status == DocumentDecodeStatus::INVALID_OFFSET ||
          decoded.status == DocumentDecodeStatus::UNSUPPORTED_POLICY) {
        return fail(SourceError::INVALID_REPLY);
      }

      inputOffset += decoded.inputConsumed;
      scalarOffset = 0;
      scalarCount = decoded.outputProduced;
      decoderDone = decoded.status == DocumentDecodeStatus::DONE;
      progress.inputBytesConsumed = decoded.inputConsumed;
    }

    const auto scanned = highlighter.feed(std::span(scalars).subspan(scalarOffset, scalarCount - scalarOffset),
                                          std::span(runs).first(options.runsPerTurn), decoderDone);

    scalarOffset += scanned.inputConsumed;
    progress.scalarsConsumed = scanned.inputConsumed;
    progress.runsProduced = scanned.outputProduced;
    progress.status = scanned.status;

    if (scanned.status == DocumentHighlightStatus::UNSUPPORTED_PROFILE) {
      return fail(SourceError::UNSUPPORTED);
    }

    if (scanned.status == DocumentHighlightStatus::RESOURCE_LIMIT) {
      return fail(SourceError::PAGE_TOO_LARGE);
    }

    if (scanned.status == DocumentHighlightStatus::INVALID_CONFIGURATION ||
        scanned.status == DocumentHighlightStatus::INVALID_INPUT) {
      return fail(SourceError::INVALID_REPLY);
    }

    for (std::size_t i = 0; i < scanned.outputProduced; ++i) {
      const auto &run = runs[i];
      const auto index = static_cast<std::size_t>(run.role);

      if (index >= roleIndices.size()) {
        return fail(SourceError::INVALID_REPLY);
      }

      const auto appended = builder.append({run.byteOffset, run.byteLength, roleIndices[index]});

      if (!appended) {
        return fail(appended.error());
      }
    }

    if (scanned.status == DocumentHighlightStatus::DONE) {
      const auto frozen = builder.finish({0, snapshot->text().size(), DocumentSyntaxAccuracy::EXACT, true});

      if (!frozen) {
        return fail(frozen.error());
      }

      result = *frozen;
      completed = true;
    }

    return progress;
  }
};

TextAnnotationScan::TextAnnotationScan(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {
}

TextAnnotationScan::~TextAnnotationScan() = default;
TextAnnotationScan::TextAnnotationScan(TextAnnotationScan &&) noexcept = default;
TextAnnotationScan &TextAnnotationScan::operator=(TextAnnotationScan &&) noexcept = default;

std::expected<void, SourceError> TextAnnotationScan::qualify(TextAnnotationKey &key,
                                                             TextAnnotationScanOptions options) {
  if (!validOptions(options) || !validRepresentation(key.representation)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  try {
    const auto serialized = optionKey(options);
    std::pmr::string decoding(DECODING, key.decoding.get_allocator());
    std::pmr::string language(languageName(options.highlighter.language), key.language.get_allocator());
    std::pmr::string settings(serialized.view(), key.options.get_allocator());
    std::pmr::string backend(BACKEND_ID, key.backend.get_allocator());
    std::pmr::string version(BACKEND_VERSION, key.backendVersion.get_allocator());

    key.decoding.swap(decoding);
    key.language.swap(language);
    key.options.swap(settings);
    key.backend.swap(backend);
    key.backendVersion.swap(version);

    return {};
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::expected<TextAnnotationScan, SourceError>
TextAnnotationScan::create(std::shared_ptr<const TextAnnotationSnapshot> snapshot, TextAnnotationScanOptions options) {
  if (!snapshot || !validOptions(options)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  const auto &key = snapshot->key();
  const auto serialized = optionKey(options);

  if (!validRepresentation(key.representation) || key.decoding != DECODING ||
      key.language != languageName(options.highlighter.language) || key.options != serialized.view() ||
      key.backend != BACKEND_ID || key.backendVersion != BACKEND_VERSION ||
      (key.representation == "canonical-lf" && snapshot->text().find('\r') != std::string_view::npos)) {
    return std::unexpected(SourceError::INVALID_ARGUMENT);
  }

  constexpr std::size_t WORK_BYTES = sizeof(Impl) + WORK_METADATA_BYTES;

  if (WORK_BYTES > snapshot->limits().maxWorkBytes) {
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  }

  auto credit = snapshot->capacityRoot()->reserve({WORK_BYTES, 0, 1, 0});

  if (!credit) {
    return std::unexpected(credit.error());
  }

  auto builder = TextAnnotationBuilder::create(snapshot);

  if (!builder) {
    return std::unexpected(builder.error());
  }

  try {
    auto impl = std::make_unique<Impl>(std::move(*credit), std::move(snapshot), std::move(*builder), options);
    const auto roles = impl->addRoles();

    if (!roles) {
      return std::unexpected(roles.error());
    }

    return TextAnnotationScan(std::move(impl));
  } catch (const std::bad_alloc &) {
    return std::unexpected(SourceError::NO_MEMORY);
  }
}

std::expected<TextAnnotationScanProgress, SourceError> TextAnnotationScan::advance(std::stop_token stop) {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  return impl_->advance(stop);
}

std::expected<std::shared_ptr<const TextAnnotations>, SourceError> TextAnnotationScan::result() const {
  if (!impl_) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (impl_->failure) {
    return std::unexpected(*impl_->failure);
  }

  if (!impl_->completed) {
    return std::unexpected(SourceError::WOULD_BLOCK);
  }

  return impl_->result;
}

} // namespace portals
