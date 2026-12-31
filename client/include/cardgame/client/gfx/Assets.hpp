#pragma once

#include <cstddef>
#include <string_view>

namespace cardgame::client::assets {

/// Bytes of a file from client/assets, linked into the executable (so the game
/// still ships as one self-contained binary). `data` is null when unknown.
struct Blob {
    const unsigned char* data{nullptr};
    std::size_t size{0};
};

/// `name` is relative to client/assets, e.g. "textures/cards.png".
[[nodiscard]] Blob find(std::string_view name);

} // namespace cardgame::client::assets
