// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include "document_view_code.hpp"
#include "document_view_state.hpp"
#include <algorithm>
#include <limits>

namespace portals::detail {
std::expected<std::size_t, SourceError> documentCodeMapCapacity(CellSize viewport,
                                                                const DocumentViewConfig &config) noexcept {
  const auto projection = documentProjectionViewport(viewport, config);
  if (projection.width <= 0 || projection.height <= 0)
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  const auto width = static_cast<std::size_t>(projection.width);
  const auto height = static_cast<std::size_t>(projection.height);
  const auto maximum = std::numeric_limits<std::size_t>::max();
  if (height == maximum || width > maximum / (height + 1))
    return std::unexpected(SourceError::PAGE_TOO_LARGE);
  return std::min(config.maxFrameCells, width * (height + 1));
}

bool validDocumentCodeSyntax(const std::optional<DocumentCodeSyntaxOptions> &options) noexcept {
  if (!options)
    return true;
  const auto &policy = *options;
  bool known = false;
  for (const auto &profile : codeLanguageProfiles())
    known = known || &profile == policy.language;
  constexpr auto SAFE_CAP = std::numeric_limits<std::size_t>::max() / 1024;
  return known && policy.lexerBytes && policy.lexerBytes <= SAFE_CAP && policy.scratchBytes && policy.previewBytes &&
         policy.previewBytes <= SAFE_CAP && policy.previewLexerBytes && policy.previewLexerBytes <= SAFE_CAP;
}

void mapDocumentCode(DocumentScan &scan, const DocumentPrepareIntent &intent, std::uint64_t rowOffset,
                     std::size_t renderedBegin, std::uint64_t sourceBegin, std::uint64_t sourceEnd) {
  if (intent.config.mode != DocumentViewMode::TEXT || !intent.config.codeSyntax || scan.codeMapsLimited ||
      sourceBegin >= sourceEnd)
    return;
  const auto capacity = documentCodeMapCapacity(intent.viewport, intent.config);
  if (!capacity || scan.codeMaps.size() >= *capacity) {
    scan.codeMaps.clear();
    scan.codeMapsLimited = true;
    return;
  }
  scan.codeMaps.push_back({rowOffset, sourceBegin, sourceEnd, renderedBegin});
}

void trimDocumentCodeMaps(DocumentScan &scan, std::uint64_t firstRetained) {
  std::erase_if(scan.codeMaps, [firstRetained](const DocumentCodeMap &map) {
    return map.rowOffset < firstRetained;
  });
}

void projectDocumentCodeMaps(DocumentPreparedFrame &frame, const DocumentScan &scan) {
  frame.codeEncoding = scan.decoder.encoding();
  frame.codeMapsLimited = scan.codeMapsLimited;
  if (frame.anchors.empty() || scan.codeMapsLimited)
    return;
  frame.codeMaps.reserve(scan.codeMaps.size());
  for (const auto &map : scan.codeMaps)
    if (std::binary_search(frame.anchors.begin(), frame.anchors.end(), map.rowOffset))
      frame.codeMaps.push_back(map);
}
} // namespace portals::detail
