// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "code_source_input.hpp"

#include <algorithm>
#include <new>
#include <utility>

namespace portals::detail {
namespace {
constexpr std::uint64_t SOURCE_READ_GENERATION = 1;

DocumentError inputError(SourceError code) {
  return {code, {}, {}};
}
} // namespace

CodeSourceBinding::CodeSourceBinding(CodeSourceInput &input) noexcept : input_(&input) {
}

CodeSourceBinding::~CodeSourceBinding() {
  if (input_) {
    input_->releaseBinding();
  }
}

CodeSourceBinding::CodeSourceBinding(CodeSourceBinding &&other) noexcept
    : input_(std::exchange(other.input_, nullptr)) {
}

CodeSourceBinding &CodeSourceBinding::operator=(CodeSourceBinding &&other) noexcept {
  if (this != &other) {
    if (input_) {
      input_->releaseBinding();
    }

    input_ = std::exchange(other.input_, nullptr);
  }

  return *this;
}

CodeSourceInput::CodeSourceInput(SourceCredit credit, std::shared_ptr<ByteDocumentSource> source,
                                 DocumentMetadata snapshot) noexcept
    : credit_(std::move(credit)), source_(std::move(source)), snapshot_(snapshot) {
}

CodeSourceInput::~CodeSourceInput() = default;

std::expected<std::unique_ptr<CodeSourceInput>, DocumentError>
CodeSourceInput::create(std::shared_ptr<ByteDocumentSource> source, DocumentMetadata snapshot) {
  if (!source || snapshot.revision.dataRevision == 0) {
    return std::unexpected(inputError(SourceError::INVALID_ARGUMENT));
  }

  if (snapshot.revision.source != source->stamp()) {
    return std::unexpected(inputError(SourceError::STALE_SOURCE));
  }

  const auto capabilities = source->capabilities();

  if (!snapshot.byteExtent || !capabilities.seekable || !capabilities.readSessions || !snapshot.capabilities.seekable ||
      !snapshot.capabilities.readSessions) {
    return std::unexpected(inputError(SourceError::UNSUPPORTED));
  }

  const SourceBudgetUsage amount{sizeof(CodeSourceInput) + 4096, 0, 0, 0};
  auto credit = source->budget()->reserve(amount);

  if (!credit) {
    auto error = inputError(credit.error());

    error.budgetDemand = amount;

    return std::unexpected(error);
  }

  try {
    return std::unique_ptr<CodeSourceInput>(new CodeSourceInput(std::move(*credit), std::move(source), snapshot));
  } catch (const std::bad_alloc &) {
    return std::unexpected(inputError(SourceError::NO_MEMORY));
  }
}

std::expected<CodeSourceBinding, DocumentError> CodeSourceInput::bind(DocumentReadBatch &batch) {
  if (batch_) {
    return std::unexpected(inputError(SourceError::CONTEXT_ERROR));
  }

  const auto &metadata = batch.metadata();

  if (metadata.revision.source != snapshot_.revision.source) {
    return std::unexpected(inputError(SourceError::STALE_SOURCE));
  }

  if (metadata.revision != snapshot_.revision || metadata.byteExtent != snapshot_.byteExtent) {
    return std::unexpected(inputError(SourceError::REVISION_CHANGED));
  }

  page_.reset();
  failure_.reset();
  worker_ = std::this_thread::get_id();
  batch_ = &batch;

  return CodeSourceBinding(*this);
}

std::uint64_t CodeSourceInput::size() const noexcept {
  return *snapshot_.byteExtent;
}

std::size_t CodeSourceInput::workspaceBytes() const noexcept {
  return credit_.usage().bytes;
}

std::optional<DocumentError> CodeSourceInput::failure() const {
  return failure_;
}

void CodeSourceInput::releaseBinding() noexcept {
  page_.reset();
  batch_ = nullptr;
  worker_ = {};
}

SourceError CodeSourceInput::fail(DocumentError error) {
  if (!failure_) {
    failure_ = std::move(error);
  }

  return failure_->code;
}

std::expected<void, SourceError> CodeSourceInput::read(std::uint64_t offset, std::span<std::byte> destination,
                                                       std::stop_token stop) {
  if (!batch_) {
    return std::unexpected(SourceError::CLOSED);
  }

  if (std::this_thread::get_id() != worker_) {
    return std::unexpected(SourceError::WRONG_THREAD);
  }

  if (failure_) {
    return std::unexpected(failure_->code);
  }

  if (offset > size() || destination.size() > size() - offset) {
    return std::unexpected(fail(inputError(SourceError::INVALID_ARGUMENT)));
  }

  if (stop.stop_requested()) {
    return std::unexpected(fail(inputError(SourceError::CANCELLED)));
  }

  while (!destination.empty()) {
    if (stop.stop_requested()) {
      return std::unexpected(fail(inputError(SourceError::CANCELLED)));
    }

    if (!page_ || offset < page_->offset() || offset - page_->offset() >= page_->bytes().size()) {
      // Drop the previous pin before admitting the next page, avoiding overlap.
      page_.reset();

      const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(source_->maxPageBytes(), size() - offset));
      auto page = batch_->read({snapshot_.revision, offset, count, SOURCE_READ_GENERATION}, stop);

      if (!page) {
        return std::unexpected(fail(page.error()));
      }

      if (stop.stop_requested()) {
        return std::unexpected(fail(inputError(SourceError::CANCELLED)));
      }

      if (page->bytes().empty()) {
        return std::unexpected(
          fail(inputError(page->finalEnd() ? SourceError::INVALID_REPLY : SourceError::NO_PROGRESS)));
      }

      page_ = std::move(*page);
    }

    const auto inPage = static_cast<std::size_t>(offset - page_->offset());
    const auto count = std::min(destination.size(), page_->bytes().size() - inPage);

    std::copy_n(page_->bytes().begin() + inPage, count, destination.begin());
    offset += count;
    destination = destination.subspan(count);
  }

  if (stop.stop_requested()) {
    return std::unexpected(fail(inputError(SourceError::CANCELLED)));
  }

  return {};
}

} // namespace portals::detail
