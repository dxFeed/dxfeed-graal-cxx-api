// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <portals/code_syntax.hpp>
#include <portals/document_view.hpp>
#include <string_view>
#include <vector>

namespace portals::detail {
struct DocumentScan;
struct DocumentPrepareIntent;
struct DocumentPreparedFrame;

// One displayed grapheme's original-byte interval and rendered row location.
struct DocumentCodeMap {
  std::uint64_t rowOffset{};
  std::uint64_t sourceBegin{};
  std::uint64_t sourceEnd{};
  std::size_t renderedBegin{};
};

// Finite immutable UI overlay; base pins only the bounded accepted frame.
struct DocumentCodeRun {
  std::int32_t column{};
  std::size_t first{};
  std::size_t count{};
  std::string_view role;
};

struct DocumentCodeFrame {
  SourceCredit credit;
  std::shared_ptr<const DocumentPreparedFrame> base;
  std::vector<std::vector<DocumentCodeRun>> rows;
  DocumentSyntaxAccuracy accuracy{DocumentSyntaxAccuracy::NONE};
};

struct DocumentCodeStatus {
  std::shared_ptr<const DocumentCodeFrame> frame;
  std::optional<CodeSyntaxFailure> error;
  DocumentSyntaxState state{DocumentSyntaxState::PENDING};
  DocumentEncoding encoding{DocumentEncoding::UNRESOLVED};
  bool refining{};
};

inline constexpr std::size_t DOCUMENT_CODE_MAP_STAGING_FACTOR = 3;
std::expected<std::size_t, SourceError> documentCodeMapCapacity(CellSize viewport,
                                                                const DocumentViewConfig &config) noexcept;
bool validDocumentCodeSyntax(const std::optional<DocumentCodeSyntaxOptions> &options) noexcept;
void mapDocumentCode(DocumentScan &scan, const DocumentPrepareIntent &intent, std::uint64_t rowOffset,
                     std::size_t renderedBegin, std::uint64_t sourceBegin, std::uint64_t sourceEnd);
void trimDocumentCodeMaps(DocumentScan &scan, std::uint64_t firstRetained);
void projectDocumentCodeMaps(DocumentPreparedFrame &frame, const DocumentScan &scan);
} // namespace portals::detail
