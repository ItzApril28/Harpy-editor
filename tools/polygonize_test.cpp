// Standalone smoke test for the polygonizer. This is not part of the mod; it
// exists so the vectorization code can be checked without launching GD.
//
// Build (from a VS developer prompt):
//   cl /std:c++20 /EHsc /O2 /I third_party tools\polygonize_test.cpp ^
//      src\geom\Polygonizer.cpp /Fe:build\polygonize_test.exe

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include "../src/geom/Polygonizer.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {

std::vector<std::uint8_t> readFile(char const* path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return {};
    stream.seekg(0, std::ios::end);
    auto const size = stream.tellg();
    stream.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    stream.read(reinterpret_cast<char*>(data.data()), size);
    return data;
}

double area(std::vector<dt::Vec2> const& polygon) {
    double sum = 0.0;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        auto const& a = polygon[i];
        auto const& b = polygon[(i + 1) % polygon.size()];
        sum += a.cross(b);
    }
    return std::abs(sum) * 0.5;
}

void writeSvg(
    char const* path,
    dt::Image const& image,
    std::vector<dt::Polygon> const& polygons
) {
    std::ofstream out(path);
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << image.width
        << "\" height=\"" << image.height << "\" viewBox=\"0 0 " << image.width << ' '
        << image.height << "\">\n";
    out << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n";

    for (auto const& polygon : polygons) {
        out << "<path fill=\"black\" fill-rule=\"evenodd\" d=\"";
        auto ring = [&](std::vector<dt::Vec2> const& points) {
            for (std::size_t i = 0; i < points.size(); ++i) {
                out << (i == 0 ? "M" : "L") << points[i].x << ' ' << points[i].y << ' ';
            }
            out << "Z ";
        };

        ring(polygon.outer);
        for (auto const& hole : polygon.holes) ring(hole);
        out << "\"/>\n";
    }

    out << "</svg>\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: polygonize_test <image> [frame] [invert]\n");
        return 2;
    }

    auto const bytes = readFile(argv[1]);
    if (bytes.empty()) {
        std::printf("could not read %s\n", argv[1]);
        return 2;
    }

    int width = 0;
    int height = 0;
    int frames = 1;
    int components = 0;
    std::uint8_t* pixels = nullptr;

    if (std::string(argv[1]).ends_with(".gif")) {
        int* delays = nullptr;
        pixels = stbi_load_gif_from_memory(
            bytes.data(),
            static_cast<int>(bytes.size()),
            &delays,
            &width,
            &height,
            &frames,
            &components,
            4
        );
        if (delays) stbi_image_free(delays);
    } else {
        pixels = stbi_load(argv[1], &width, &height, &components, 4);
    }

    if (!pixels) {
        std::printf("decode failed: %s\n", stbi_failure_reason());
        return 2;
    }

    int frame = 0;
    if (argc >= 3) frame = std::atoi(argv[2]);
    bool const invert = argc >= 4 && std::atoi(argv[3]) != 0;
    if (frame < 0 || frame >= frames) frame = 0;

    dt::Image image;
    image.width = width;
    image.height = height;
    image.rgba.assign(
        pixels + static_cast<std::size_t>(frame) * width * height * 4,
        pixels + static_cast<std::size_t>(frame + 1) * width * height * 4
    );

    dt::VectorizeOptions options;
    options.invert = invert;
    options.simplifyTolerance = 1.25;

    auto result = dt::vectorize(image, options);
    std::printf(
        "image=%dx%d frames=%d frame=%d poly=%zu loops=%d points=%d\n",
        width, height, frames, frame, result.polygons.size(), result.loops, result.points
    );

    if (!result.ok()) {
        std::printf("ERROR: %s\n", result.error.c_str());
        stbi_image_free(pixels);
        return 1;
    }

    int holes = 0;
    double total = 0.0;
    for (auto const& polygon : result.polygons) {
        holes += static_cast<int>(polygon.holes.size());
        total += area(polygon.outer);
        for (auto const& hole : polygon.holes) total -= area(hole);
    }
    std::printf("holes=%d filledArea=%.1f\n", holes, total);

    std::string const svg = std::string(argv[1]) + ".svg";
    writeSvg(svg.c_str(), image, result.polygons);
    std::printf("wrote %s\n", svg.c_str());

    stbi_image_free(pixels);
    return 0;
}
