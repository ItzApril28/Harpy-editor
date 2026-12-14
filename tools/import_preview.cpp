// Offline preview renderer for the GIF import pipeline. Not part of the mod.
//
// It feeds an image through dt::downscale/dt::vectorize, converts the polygons
// into the same primitives the mod bakes into GD objects, and rasterises them
// over the editor's blue background so seams / quantisation artifacts can be
// inspected without launching the game.
//
// Build:
//   clang++ -std=c++20 -O2 -I third_party tools/import_preview.cpp ^
//       src/geom/Polygonizer.cpp -o build/import_preview.exe

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <earcut.hpp>

#include "../src/geom/Polygonizer.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace {

struct Rgb {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
};

Rgb hsvToRgb(dt::HSVColor const &hsv) {
  if (!hsv.enabled)
    return {255, 255, 255};
  // GD routes forceBlack colours through the pure black channel.
  if (hsv.forceBlack)
    return {0, 0, 0};
  double const h = static_cast<double>(hsv.h) * 3.14159265358979 / 180.0;
  double const s = hsv.s;
  double const v = hsv.v;
  double const c = v * s;
  double hue = std::fmod(h, 6.283185307179586);
  if (hue < 0.0)
    hue += 6.283185307179586;
  double const hh = hue / (3.14159265358979 / 3.0);
  double const x = c * (1.0 - std::abs(std::fmod(hh, 2.0) - 1.0));
  double const m = v - c;
  double r = 0, g = 0, b = 0;
  if (hh < 1) { r = c; g = x; }
  else if (hh < 2) { r = x; g = c; }
  else if (hh < 3) { g = c; b = x; }
  else if (hh < 4) { g = x; b = c; }
  else if (hh < 5) { r = x; b = c; }
  else { r = c; b = x; }
  auto to8 = [&](double value) {
    return static_cast<std::uint8_t>(std::clamp(value + m, 0.0, 1.0) * 255.0 + 0.5);
  };
  return {to8(r), to8(g), to8(b)};
}

std::vector<std::uint8_t> readFile(char const *path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream)
    return {};
  stream.seekg(0, std::ios::end);
  auto const size = stream.tellg();
  stream.seekg(0, std::ios::beg);
  std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
  stream.read(reinterpret_cast<char *>(data.data()), size);
  return data;
}

void writePpm(char const *path, int width, int height,
              std::vector<std::uint8_t> const &rgb) {
  std::ofstream out(path, std::ios::binary);
  out << "P6\n" << width << ' ' << height << "\n255\n";
  out.write(reinterpret_cast<char const *>(rgb.data()), rgb.size());
}

struct Options {
  int maxDim = 160;
  int maxColors = 16;
  double simplify = 1.25;
  bool preserveColors = true;
  int alphaThreshold = 128;
  int colorTolerance = 40;
  bool invert = false;
  bool cutout = false;
  bool fitShapes = true;
  bool outlineSubject = false;
  int outWidth = 500;
  double inset = 0.0;
  double inflate = 0.0;
  bool maskPreview = false;
};

struct Circle {
  dt::Vec2 center;
  double radius = 0.0;
  Rgb color;
};

Options parseArgs(int argc, char **argv) {
  Options options;
  for (int i = 2; i < argc; ++i) {
    std::string arg = argv[i];
    auto value = [&](char const *key) -> char const * {
      std::string const prefix = std::string("--") + key + "=";
      if (arg.rfind(prefix, 0) == 0)
        return arg.c_str() + prefix.size();
      return nullptr;
    };
    if (auto v = value("max-dim")) options.maxDim = std::atoi(v);
    else if (auto v = value("colors")) options.maxColors = std::atoi(v);
    else if (auto v = value("simplify")) options.simplify = std::atof(v);
    else if (auto v = value("preserve")) options.preserveColors = std::atoi(v) != 0;
    else if (auto v = value("alpha")) options.alphaThreshold = std::atoi(v);
    else if (auto v = value("tol")) options.colorTolerance = std::atoi(v);
    else if (auto v = value("invert")) options.invert = std::atoi(v) != 0;
    else if (auto v = value("cut")) options.cutout = std::atoi(v) != 0;
    else if (auto v = value("fit")) options.fitShapes = std::atoi(v) != 0;
    else if (auto v = value("outline")) options.outlineSubject = std::atoi(v) != 0;
    else if (auto v = value("out-width")) options.outWidth = std::atoi(v);
    else if (auto v = value("inset")) options.inset = std::atof(v);
    else if (auto v = value("inflate")) options.inflate = std::atof(v);
    else if (auto v = value("mask")) options.maskPreview = std::atoi(v) != 0;
  }
  return options;
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 3) {
    std::printf(
        "usage: import_preview <image> <out.ppm> [--max-dim=160] [--colors=16]\n"
        "       [--simplify=1.25] [--preserve=1] [--alpha=128] [--tol=40]\n"
        "       [--invert=0] [--cut=0] [--fit=1] [--out-width=500] [--inset=0]\n"
        "       [--inflate=0]\n");
    return 2;
  }

  Options const options = parseArgs(argc, argv);

  int width = 0, height = 0, components = 0;
  stbi_uc *pixels = stbi_load(argv[1], &width, &height, &components, 4);
  if (!pixels) {
    std::printf("decode failed: %s\n", stbi_failure_reason());
    return 2;
  }

  dt::Image image;
  image.width = width;
  image.height = height;
  image.rgba.assign(pixels, pixels + static_cast<std::size_t>(width) * height * 4);
  stbi_image_free(pixels);

  dt::Image const scaled = dt::downscale(image, options.maxDim);

  dt::VectorizeOptions vectorOptions;
  vectorOptions.alphaThreshold = std::clamp(options.alphaThreshold, 1, 254);
  vectorOptions.colorTolerance = std::clamp(options.colorTolerance, 1, 255);
  vectorOptions.invert = options.invert;
  vectorOptions.preserveColors = options.preserveColors;
  vectorOptions.removeBackground = options.cutout;
  vectorOptions.isolateSubject = options.cutout;
  vectorOptions.fitShapes = options.fitShapes;
  vectorOptions.outlineSubject = options.outlineSubject;
  vectorOptions.maxColors = std::clamp(options.maxColors, 1, 32);
  vectorOptions.simplifyTolerance = options.simplify;
  vectorOptions.maxLoops = 512;
  vectorOptions.maxPoints = 60000;

  auto const started = std::chrono::steady_clock::now();

  if (options.maskPreview) {
    dt::Image const preview = dt::previewImport(scaled, vectorOptions);
    int const outWidth = std::max(16, options.outWidth);
    double const scale = static_cast<double>(outWidth) / scaled.width;
    int const outHeight =
        std::max(1, static_cast<int>(std::lround(scaled.height * scale)));
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(outWidth) * outHeight * 3);
    for (int y = 0; y < outHeight; ++y) {
      for (int x = 0; x < outWidth; ++x) {
        int const sx = std::min(scaled.width - 1, static_cast<int>(x / scale));
        int const sy = std::min(scaled.height - 1, static_cast<int>(y / scale));
        size_t const si = (static_cast<std::size_t>(sy) * scaled.width + sx) * 4;
        size_t const oi = (static_cast<std::size_t>(y) * outWidth + x) * 3;
        if (preview.rgba[si + 3] > 0) {
          rgb[oi + 0] = preview.rgba[si + 0];
          rgb[oi + 1] = preview.rgba[si + 1];
          rgb[oi + 2] = preview.rgba[si + 2];
        } else {
          auto const grid = ((x / 30 + y / 30) % 2) ? Rgb{28, 106, 203} : Rgb{36, 128, 243};
          rgb[oi + 0] = grid.r;
          rgb[oi + 1] = grid.g;
          rgb[oi + 2] = grid.b;
        }
      }
    }
    writePpm(argv[2], outWidth, outHeight, rgb);
    std::printf("preview wrote %s %dx%d\n", argv[2], outWidth, outHeight);
    return 0;
  }

  dt::VectorizeResult result = dt::vectorize(scaled, vectorOptions);
  auto const elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();

  std::printf("source=%dx%d scaled=%dx%d polys=%zu points=%d time=%lldms\n",
              width, height, scaled.width, scaled.height, result.polygons.size(),
              result.points,
              static_cast<long long>(elapsedMs));
  if (!result.ok()) {
    std::printf("ERROR: %s\n", result.error.c_str());
    return 1;
  }

  // ---- turn polygons into the primitives the mod bakes ----
  std::vector<dt::FillPrim> prims;
  std::vector<Rgb> primColors;
  std::vector<Circle> circles;

  auto addPrim = [&](dt::FillPrim const &prim, Rgb color) {
    prims.push_back(prim);
    primColors.push_back(color);
  };

  for (auto const &polygon : result.polygons) {
    Rgb const color = hsvToRgb(polygon.hsv);
    if (polygon.kind == dt::ShapeKind::Circle) {
      circles.push_back({polygon.center, polygon.radius, color});
      continue;
    }
    auto built = dt::buildFillPrimitives(polygon, options.inflate);
    for (auto const &prim : built)
      addPrim(prim, color);
  }

  for (auto const &stroke : result.strokes) {
    Rgb const color = hsvToRgb(stroke.hsv);
    double const half = stroke.width * 0.5;
    for (size_t i = 0; i + 1 < stroke.points.size(); ++i) {
      dt::Vec2 const a = stroke.points[i];
      dt::Vec2 const b = stroke.points[i + 1];
      dt::Vec2 const delta = b - a;
      double const length = delta.length();
      if (length < 1e-9)
        continue;
      dt::Vec2 const normal{-delta.y / length * half, delta.x / length * half};
      dt::FillPrim prim;
      prim.count = 4;
      prim.points[0] = a + normal;
      prim.points[1] = b + normal;
      prim.points[2] = b - normal;
      prim.points[3] = a - normal;
      dt::offsetPrimitive(prim, options.inflate);
      addPrim(prim, color);
    }
    for (size_t i = 1; i + 1 < stroke.points.size(); ++i)
      circles.push_back({stroke.points[i], half, color});
  }

  // ---- rasterise ----
  constexpr int ss = 3;
  int const outWidth = std::max(16, options.outWidth);
  double const scale = static_cast<double>(outWidth) / scaled.width;
  int const outHeight = std::max(1, static_cast<int>(std::lround(scaled.height * scale)));
  int const w = outWidth * ss;
  int const h = outHeight * ss;
  double const bufferScale = scale * ss;

  std::vector<std::uint8_t> buffer(static_cast<std::size_t>(w) * h * 3);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      auto const grid = ((x / 30 + y / 30) % 2) ? Rgb{28, 106, 203} : Rgb{36, 128, 243};
      std::size_t const i = (static_cast<std::size_t>(y) * w + x) * 3;
      buffer[i + 0] = grid.r;
      buffer[i + 1] = grid.g;
      buffer[i + 2] = grid.b;
    }
  }

  // Simulate the anti-aliased border GD sprites carry: erode every primitive
  // by `inset` output pixels. Neighbouring primitives then show the background
  // between them unless their baked overlap is large enough to hide it.
  double const erosion = options.inset / scale;
  for (size_t index = 0; index < prims.size(); ++index) {
    dt::FillPrim prim = prims[index];
    Rgb const color = primColors[index];
    if (erosion > 0.0)
      dt::offsetPrimitive(prim, -erosion);

    double minY = std::numeric_limits<double>::max();
    double maxY = -std::numeric_limits<double>::max();
    for (int i = 0; i < prim.count; ++i) {
      minY = std::min(minY, prim.points[i].y);
      maxY = std::max(maxY, prim.points[i].y);
    }
    int const y0 = std::max(0, static_cast<int>(std::floor(minY * bufferScale)));
    int const y1 = std::min(h - 1, static_cast<int>(std::ceil(maxY * bufferScale)));

    for (int py = y0; py <= y1; ++py) {
      double const sampleY = (py + 0.5) / bufferScale;
      std::vector<double> crossings;
      crossings.reserve(8);
      for (int i = 0; i < prim.count; ++i) {
        auto const &a = prim.points[i];
        auto const &b = prim.points[(i + 1) % prim.count];
        if ((a.y > sampleY) == (b.y > sampleY))
          continue;
        double const t = (sampleY - a.y) / (b.y - a.y);
        crossings.push_back(a.x + (b.x - a.x) * t);
      }
      if (crossings.size() < 2)
        continue;
      std::sort(crossings.begin(), crossings.end());
      for (size_t c = 0; c + 1 < crossings.size(); c += 2) {
        int const px0 = std::max(0, static_cast<int>(std::ceil(crossings[c] * bufferScale - 0.5)));
        int const px1 = std::min(w - 1, static_cast<int>(std::floor(crossings[c + 1] * bufferScale - 0.5)));
        for (int px = px0; px <= px1; ++px) {
          std::size_t const i = (static_cast<std::size_t>(py) * w + px) * 3;
          buffer[i + 0] = color.r;
          buffer[i + 1] = color.g;
          buffer[i + 2] = color.b;
        }
      }
    }
  }

  // Circle objects (round blobs and stroke joints).
  for (auto const &circle : circles) {
    double const radius = circle.radius - erosion;
    if (radius <= 0.0)
      continue;
    double const cx = circle.center.x * bufferScale;
    double const cy = circle.center.y * bufferScale;
    double const r = radius * bufferScale;
    int const x0 = std::max(0, static_cast<int>(std::floor(cx - r)));
    int const x1 = std::min(w - 1, static_cast<int>(std::ceil(cx + r)));
    int const y0 = std::max(0, static_cast<int>(std::floor(cy - r)));
    int const y1 = std::min(h - 1, static_cast<int>(std::ceil(cy + r)));
    double const rSq = r * r;
    for (int py = y0; py <= y1; ++py) {
      double const dy = (py + 0.5) - cy;
      for (int px = x0; px <= x1; ++px) {
        double const dx = (px + 0.5) - cx;
        if (dx * dx + dy * dy > rSq)
          continue;
        std::size_t const i = (static_cast<std::size_t>(py) * w + px) * 3;
        buffer[i + 0] = circle.color.r;
        buffer[i + 1] = circle.color.g;
        buffer[i + 2] = circle.color.b;
      }
    }
  }

  std::vector<std::uint8_t> output(static_cast<std::size_t>(outWidth) * outHeight * 3);
  for (int y = 0; y < outHeight; ++y) {
    for (int x = 0; x < outWidth; ++x) {
      int r = 0, g = 0, b = 0;
      for (int sy = 0; sy < ss; ++sy) {
        for (int sx = 0; sx < ss; ++sx) {
          std::size_t const i =
              (static_cast<std::size_t>(y * ss + sy) * w + (x * ss + sx)) * 3;
          r += buffer[i + 0];
          g += buffer[i + 1];
          b += buffer[i + 2];
        }
      }
      int const n = ss * ss;
      std::size_t const o = (static_cast<std::size_t>(y) * outWidth + x) * 3;
      output[o + 0] = static_cast<std::uint8_t>(r / n);
      output[o + 1] = static_cast<std::uint8_t>(g / n);
      output[o + 2] = static_cast<std::uint8_t>(b / n);
    }
  }

  writePpm(argv[2], outWidth, outHeight, output);
  {
    std::map<std::uint32_t, int> counts;
    for (auto const &color : primColors)
      ++counts[(static_cast<std::uint32_t>(color.r) << 16) |
               (static_cast<std::uint32_t>(color.g) << 8) |
               static_cast<std::uint32_t>(color.b)];
    std::vector<std::pair<int, std::uint32_t>> sorted;
    for (auto const &[key, count] : counts)
      sorted.push_back({count, key});
    std::sort(sorted.rbegin(), sorted.rend());
    std::printf("colours:");
    for (size_t i = 0; i < sorted.size() && i < 12; ++i) {
      auto const key = sorted[i].second;
      std::printf(" #%02x%02x%02x(%d)", (key >> 16) & 0xff, (key >> 8) & 0xff,
                  key & 0xff, sorted[i].first);
    }
    std::printf("  total=%zu\n", sorted.size());
  }
  std::printf("prims=%zu circles=%zu strokes=%zu (max %d) wrote %s %dx%d\n",
              prims.size(), circles.size(), result.strokes.size(), 12000,
              argv[2], outWidth, outHeight);
  return 0;
}
