// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/detail/pss_parser.hpp>

#include <new>
#include <stdexcept>

namespace portals::detail {
namespace {
struct TextureRows {
  using RowRange = std::pair<std::size_t, std::size_t>;

  std::string bytes = std::string(0, '\0');
  std::array<std::vector<RowRange>, 2> maps{std::vector<RowRange>(0), std::vector<RowRange>(0)};
};

std::unexpected<PssError> textureFailure(PssLocation location, std::string_view message) {
  return std::unexpected(pssError(PssErrorCode::INVALID_VALUE, location, message));
}

class TextureRowParser {
public:
  TextureRowParser(std::string_view source, PssLocation location) noexcept : source_(source), location_(location) {
  }

  std::expected<void, PssError> parse(TextureRows &rows) {
    const auto unicode = readMap(rows, 0);

    if (!unicode || position_ == source_.size()) {
      return unicode;
    }

    ++position_;

    const auto ascii = readMap(rows, 1);

    if (!ascii) {
      return ascii;
    }

    if (position_ != source_.size()) {
      return textureFailure(location_, "Expected comma, ASCII separator or end of texture");
    }

    return {};
  }

private:
  void skipSpace() noexcept {
    while (position_ < source_.size() && pssSpace(source_[position_])) {
      ++position_;
    }
  }

  std::expected<void, PssError> readRow(std::string &row) {
    skipSpace();

    if (position_ == source_.size() || (source_[position_] != '\'' && source_[position_] != '"')) {
      return textureFailure(location_, "Expected quoted shadow texture row");
    }

    const auto quote = source_[position_++];

    while (position_ < source_.size()) {
      auto character = source_[position_++];

      if (character == quote) {
        return {};
      }

      if (character == '\\') {
        if (position_ == source_.size()) {
          break;
        }

        character = source_[position_++];

        if (character != '\\' && character != '\'' && character != '"') {
          return textureFailure(location_, "Texture rows escape only quotes and backslashes");
        }
      }

      row.push_back(character);
    }

    return textureFailure(location_, "Unterminated shadow texture row");
  }

  std::expected<void, PssError> readMap(TextureRows &rows, std::size_t map) {
    while (true) {
      const auto begin = rows.bytes.size();
      const auto parsed = readRow(rows.bytes);

      if (!parsed) {
        return parsed;
      }

      rows.maps[map].emplace_back(begin, rows.bytes.size() - begin);
      skipSpace();

      if (position_ == source_.size() || source_[position_] == '/') {
        return {};
      }

      if (source_[position_] != ',') {
        return textureFailure(location_, "Expected comma, ASCII separator or end of texture");
      }

      ++position_;
    }
  }

  std::string_view source_;
  PssLocation location_;
  std::size_t position_{};
};

std::expected<ShadowTexture, PssError> builtinTexture(ShadowTexturePattern pattern, std::string_view source,
                                                      PssLocation location) {
  if (!source.empty()) {
    return textureFailure(location, "Unexpected shadow texture row payload");
  }

  switch (pattern) {
  case ShadowTexturePattern::NONE:
    return ShadowTexture{};
  case ShadowTexturePattern::LIGHT:
    return ShadowTexture::light();
  case ShadowTexturePattern::MEDIUM:
    return ShadowTexture::medium();
  case ShadowTexturePattern::DENSE:
    return ShadowTexture::dense();
  case ShadowTexturePattern::DOTS:
    return ShadowTexture::dots();
  case ShadowTexturePattern::CHECKERBOARD:
    return ShadowTexture::checkerboard();
  case ShadowTexturePattern::SLASH:
    return ShadowTexture::slash();
  case ShadowTexturePattern::BACKSLASH:
    return ShadowTexture::backslash();
  case ShadowTexturePattern::CUSTOM:
    break;
  }

  return textureFailure(location, "Invalid shadow texture identity");
}

std::expected<ShadowTexture, PssError> admitTexture(const TextureRows &decoded, PssLocation location) {
  std::array<std::vector<std::string_view>, 2> rows{std::vector<std::string_view>(0), std::vector<std::string_view>(0)};
  const std::string_view bytes = decoded.bytes;

  for (std::size_t index = 0; index < decoded.maps.size(); ++index) {
    rows[index].reserve(decoded.maps[index].size());

    for (const auto [begin, size] : decoded.maps[index]) {
      rows[index].push_back(bytes.substr(begin, size));
    }
  }

  auto texture = ShadowTexture::fromRows(rows[0], rows[1]);

  if (texture) {
    return *texture;
  }

  const auto code =
    texture.error() == ShadowTextureError::ALLOCATION_FAILURE ? PssErrorCode::ALLOCATION : PssErrorCode::INVALID_VALUE;
  auto error = pssError(code, location, "Invalid rectangular one-cell shadow texture");

  if (code == PssErrorCode::ALLOCATION) {
    error.cause = TreeError::NO_MEMORY;
  }

  return std::unexpected(error);
}
} // namespace

std::expected<ShadowTexture, PssError> parsePssShadowTexture(std::int32_t pattern, std::string_view source,
                                                             PssLocation location) {
  if (pattern < 0 || pattern > static_cast<std::int32_t>(ShadowTexturePattern::CUSTOM)) {
    return textureFailure(location, "Invalid shadow texture identity");
  }

  if (pattern != static_cast<std::int32_t>(ShadowTexturePattern::CUSTOM)) {
    return builtinTexture(static_cast<ShadowTexturePattern>(pattern), source, location);
  }

  if (source.size() > MAX_PSS_BYTES) {
    return std::unexpected(pssError(PssErrorCode::INPUT_LIMIT, location, "Shadow texture source exceeds PSS budget"));
  }

  try {
    TextureRows rows;
    TextureRowParser parser(source, location);

    const auto parsed = parser.parse(rows);

    if (!parsed) {
      return std::unexpected(parsed.error());
    }

    return admitTexture(rows, location);
  } catch (const std::bad_alloc &) {
    auto error = pssError(PssErrorCode::ALLOCATION, location, "Shadow texture allocation failed");

    error.cause = TreeError::NO_MEMORY;

    return std::unexpected(error);
  } catch (const std::length_error &) {
    return std::unexpected(
      pssError(PssErrorCode::INPUT_LIMIT, location, "Shadow texture storage cannot be represented"));
  }
}
} // namespace portals::detail
