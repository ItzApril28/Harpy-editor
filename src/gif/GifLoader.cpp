#include "GifLoader.hpp"

#include <stb_image.h>

#include <cstring>
#include <utility>

using namespace geode::prelude;

namespace dt {

geode::Result<GifData> decodeGif(std::uint8_t const* data, std::size_t size, std::string name) {
    if (!data || size == 0) return Err("The selected file is empty.");
    if (size > 256ull * 1024ull * 1024ull) return Err("The image is too large (over 256 MB).");

    int width = 0;
    int height = 0;
    int frameCount = 1;
    int components = 0;
    int* delays = nullptr;
    stbi_uc* pixels = nullptr;

    bool const isGif = size >= 6 &&
        (std::memcmp(data, "GIF87a", 6) == 0 || std::memcmp(data, "GIF89a", 6) == 0);

    if (isGif) {
        pixels = stbi_load_gif_from_memory(
            data,
            static_cast<int>(size),
            &delays,
            &width,
            &height,
            &frameCount,
            &components,
            4
        );
    } else {
        pixels = stbi_load_from_memory(
            data,
            static_cast<int>(size),
            &width,
            &height,
            &components,
            4
        );
        frameCount = 1;
    }

    struct DelayGuard {
        int* pointer;
        ~DelayGuard() {
            if (pointer) stbi_image_free(pointer);
        }
    } delayGuard{delays};

    if (!pixels) {
        std::string reason = stbi_failure_reason() ? stbi_failure_reason() : "unknown error";
        return Err("Could not decode the image: " + reason);
    }

    struct Guard {
        stbi_uc* pointer;
        ~Guard() { stbi_image_free(pointer); }
    } guard{pixels};

    if (width <= 0 || height <= 0 || frameCount <= 0) {
        return Err("The image has no decodable frames.");
    }
    if (width > 4096 || height > 4096) {
        return Err("The image is too large (max 4096x4096).");
    }
    if (frameCount > 512) {
        return Err("The GIF has too many frames (max 512).");
    }

    std::size_t const frameBytes = static_cast<std::size_t>(width) * height * 4;
    if (frameBytes > 64ull * 1024ull * 1024ull) {
        return Err("A single GIF frame is too large (max 64 MB).");
    }
    if (frameBytes * static_cast<std::size_t>(frameCount) > 256ull * 1024ull * 1024ull) {
        return Err("The GIF has too many pixels across all frames (max 256 MB).");
    }

    GifData result;
    result.width = width;
    result.height = height;
    result.name = std::move(name);
    result.frames.reserve(static_cast<std::size_t>(frameCount));
    result.frameDelaysMs.reserve(static_cast<std::size_t>(frameCount));

    for (int frame = 0; frame < frameCount; ++frame) {
        Image image;
        image.width = width;
        image.height = height;
        image.rgba.resize(frameBytes);
        std::memcpy(image.rgba.data(), pixels + frameBytes * frame, frameBytes);
        result.frames.push_back(std::move(image));
        int delayMs = (delays && delays[frame] > 0) ? delays[frame] : 100;
        result.frameDelaysMs.push_back(delayMs);
    }

    return Ok(std::move(result));
}

} // namespace dt
