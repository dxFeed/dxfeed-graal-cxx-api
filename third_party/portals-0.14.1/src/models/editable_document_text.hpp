// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/editable_document.hpp>
#include <portals/text_document.hpp>

#include <array>
#include <memory_resource>
#include <utility>
#include <vector>

namespace portals::detail {
// Scalar addressability is independent of segmentation and of knowing the total.
struct TextMappingDomain {
  std::uint64_t first{};
  std::uint64_t last{};
  std::optional<std::uint64_t> exactExtent;
  bool operator==(const TextMappingDomain &) const noexcept = default;
};

class TextMappingCore {
public:
  static bool valid(ModelResource resource, TextMappingDomain domain, TextAnchorOptions options, std::uint64_t revision,
                    std::uint64_t contentState) noexcept;
  static std::expected<std::size_t, SourceError> storageBytes(TextAnchorOptions options) noexcept;
  TextMappingCore(ModelResource resource, TextMappingDomain domain, TextAnchorOptions options, std::uint64_t revision,
                  std::uint64_t contentState, std::pmr::memory_resource *storage = std::pmr::new_delete_resource());
  TextMappingCore(const TextMappingCore &other, std::pmr::memory_resource *storage);
  std::expected<void, SourceError> edit(TextSplice change, std::uint64_t contentState) noexcept;
  std::expected<void, SourceError> edit(std::span<const TextSplice> changes, std::uint64_t contentState) noexcept;
  std::expected<void, SourceError> extendDomain(std::uint64_t last, std::optional<std::uint64_t> extent) noexcept;
  std::expected<void, SourceError> canQualifyContentDomain(std::uint64_t content, std::uint64_t last,
                                                           std::optional<std::uint64_t> extent) const noexcept;
  std::expected<void, SourceError> qualifyContentDomain(std::uint64_t content, std::uint64_t last,
                                                        std::optional<std::uint64_t> extent) noexcept;
  std::optional<TextMappingDomain> contentDomain(std::uint64_t content) const noexcept;
  std::expected<void, SourceError> traverse(std::uint64_t contentState, TextMappingDomain domain) noexcept;
  std::expected<ModelBookmark, SourceError> bookmark(std::uint64_t offset, PositionAffinity affinity) const;
  std::expected<TextMappedPosition, SourceError> map(const ModelBookmark &bookmark, std::stop_token stop) const;
  std::uint64_t revision() const noexcept;
  TextMappingDomain domain() const noexcept;

private:
  struct ChangeNode {
    std::uint64_t state{};
    std::uint64_t parent{};
    TextSplice change;
  };

  struct RevisionState {
    std::uint64_t revision{};
    std::uint64_t state{};
    TextMappingDomain domain;
  };

  const ChangeNode *node(std::uint64_t state) const noexcept;
  bool mapBatch(ModelPosition &position, std::uint64_t state, bool inverse, bool &nearest) const noexcept;
  void publish(std::uint64_t state, TextMappingDomain domain) noexcept;
  ModelResource resource_;
  TextAnchorOptions options_;
  std::pmr::vector<ChangeNode> nodes_;
  std::pmr::vector<RevisionState> revisions_;
  mutable std::pmr::vector<std::uint64_t> forward_;
  std::uint64_t largestState_{};
};

// An exact version change invalidates every checkpoint, including the untouched suffix.
// No bounded halo or scalar-addressability receipt is a segmentation checkpoint.
inline constexpr std::uint32_t EDITABLE_TEXT_POLICY = 19;

struct EditableTextCheckpoint {
  EditableDocumentVersion version;
  std::uint32_t policy{EDITABLE_TEXT_POLICY};
  std::size_t maxClusterBytes{};
  std::uint64_t cursor{};
  std::uint64_t clusterOrigin{};
  std::int32_t previous{};
  std::int32_t state{};
  bool hasPrevious{};
  bool reusable(EditableDocumentVersion target, EditableTextProofOptions options, std::uint64_t first) const noexcept;
};

struct EditableTextScanner {
  enum class Phase {
    SEEK_RESET,
    SCAN,
    READY,
    FAILED
  };
  EditableDocumentVersion version;
  EditableTextProofOptions options;
  std::uint32_t policy{EDITABLE_TEXT_POLICY};
  std::uint64_t first{};
  std::uint64_t last{};
  Phase phase{Phase::SEEK_RESET};
  std::uint64_t searchEnd{};
  std::optional<EditableTextCheckpoint> fallback;
  std::uint64_t searchFloor{};
  std::uint64_t reverseFirst{};
  std::uint64_t reverseEnd{};
  std::uint64_t reverseNext{};
  std::optional<std::uint64_t> resetCandidate;
  bool resetAfterLf{};
  bool reverseLeadingAscii{};
  bool reverseTrailingAscii{};
  bool followingAscii{};
  std::uint64_t cursor{};
  std::uint64_t clusterOrigin{};
  std::uint64_t scalarOrigin{};
  std::uint64_t examined{};
  std::int32_t previous{};
  std::int32_t state{};
  std::array<std::byte, 4> scalar{};
  std::size_t scalarSize{};
  std::size_t scalarLength{};
  bool hasPrevious{};
  bool firstBoundary{};
  bool lastBoundary{};
  bool navigation{};
  bool nearest{};
  std::uint64_t nearestLeft{};
  std::uint64_t nearestRight{};
  std::optional<EditableTextProofError> error;

  EditableTextScanner(EditableDocumentVersion version, std::uint64_t first, std::uint64_t last,
                      EditableTextProofOptions options, const EditableTextCheckpoint *checkpoint) noexcept;
  std::pair<std::uint64_t, std::size_t> reverseWindow(std::size_t capacity) noexcept;
  std::size_t seekReset(std::span<const std::byte> bytes, std::uint64_t offset) noexcept;
  std::size_t consume(std::span<const std::byte> bytes) noexcept;
  void finishEnd() noexcept;
  EditableTextCheckpoint checkpoint() const noexcept;

private:
  void resumeCheckpoint() noexcept;
  bool accountByte() noexcept;
  void fail(TextErrorKind kind, std::uint64_t offset) noexcept;
  void fail(SourceError code, std::uint64_t offset) noexcept;
  void acceptScalar(std::int32_t cp) noexcept;
};
} // namespace portals::detail

namespace portals {
struct EditableTextProof::State {
  // Credits outlive the window and scanner; READY releases only the active-work part.
  SourceCredit credit;
  SourceCredit work;
  detail::EditableTextScanner scanner;
  std::unique_ptr<std::byte[]> window;
  std::size_t capacity{};
  State(SourceCredit credit, SourceCredit work, EditableDocumentVersion version, std::uint64_t first,
        std::uint64_t last, EditableTextProofOptions options, std::size_t capacity,
        const detail::EditableTextCheckpoint *checkpoint);
};
} // namespace portals
