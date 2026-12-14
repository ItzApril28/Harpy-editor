#pragma once

#include <Geode/Geode.hpp>

#include "../geom/Polygonizer.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace dt {

struct GifData {
    int width = 0;
    int height = 0;
    std::vector<Image> frames;
    std::vector<int> frameDelaysMs;
    std::string name;
};

// Decodes a GIF (all frames + delays) or a static image (PNG, JPG, BMP, TGA)
// from a memory buffer as full-size RGBA images.
geode::Result<GifData> decodeGif(std::uint8_t const* data, std::size_t size, std::string name);

} // namespace dt
