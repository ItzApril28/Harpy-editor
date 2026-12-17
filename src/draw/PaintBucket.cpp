#include "PaintBucket.hpp"

#include "ObjectBounds.hpp"
#include "../geom/Geometry.hpp"
#include "../geom/Polygonizer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <vector>

using namespace geode::prelude;

namespace dt {
namespace {

// The bucket is solved on a square grid around the clicked point. A smaller
// pixel size keeps thin brush outlines crisp; if the fill leaks out of the
// first window we retry with a coarser but wider grid.
constexpr int kGrid = 1024;
// Start at half-unit resolution so the traced fill hugs curves and corners
// closely; larger cells are only fallback windows for bigger enclosed areas.
constexpr double kCellSizes[] = {0.5, 1.0, 2.0, 3.0};
// Largest pixel padding used to bridge tiny cracks in an outline. The padding
// is only applied when the unpadded flood leaks, and the final fill is grown
// back out to the real object boundary afterwards.
constexpr int kMaxCloseRadius = 3;

enum class FillStatus { Ok, Leak, NoSeed, TooSmall };

struct FillOutcome {
  FillStatus status = FillStatus::NoSeed;
  double cell = 1.0;
  std::vector<std::uint8_t> region;
};

bool quadTouchesWindow(ObjectQuad const &quad, double left, double right,
                       double bottom, double top) {
  return quad.max.x >= left && quad.min.x <= right &&
         quad.max.y >= bottom && quad.min.y <= top;
}

FillOutcome floodFillRegion(std::vector<ObjectQuad> const &quads,
                            Vec2 const &point, double cell) {
  FillOutcome outcome;
  outcome.cell = cell;

  double const half = kGrid * cell * 0.5;
  double const left = point.x - half;
  double const right = point.x + half;
  double const bottom = point.y - half;
  double const top = point.y + half;

  size_t const cellCount = static_cast<size_t>(kGrid) * kGrid;
  std::vector<std::uint8_t> blocked(cellCount, 0);

  for (auto const &quad : quads) {
    if (!quadTouchesWindow(quad, left, right, bottom, top))
      continue;

    int const x0 = std::clamp(
        static_cast<int>(std::floor((quad.min.x - left) / cell)), 0, kGrid - 1);
    int const x1 = std::clamp(
        static_cast<int>(std::ceil((quad.max.x - left) / cell)), 0, kGrid - 1);
    int const y0 = std::clamp(
        static_cast<int>(std::floor((top - quad.max.y) / cell)), 0, kGrid - 1);
    int const y1 = std::clamp(
        static_cast<int>(std::ceil((top - quad.min.y) / cell)), 0, kGrid - 1);

    for (int y = y0; y <= y1; ++y) {
      double const worldY = top - (y + 0.5) * cell;
      size_t const row = static_cast<size_t>(y) * kGrid;
      for (int x = x0; x <= x1; ++x) {
        double const worldX = left + (x + 0.5) * cell;
        if (pointInObjectShape({worldX, worldY}, quad))
          blocked[row + x] = 1;
      }
    }
  }

  int const seedX = std::clamp(
      static_cast<int>(std::floor((point.x - left) / cell)), 0, kGrid - 1);
  int const seedY = std::clamp(
      static_cast<int>(std::floor((top - point.y) / cell)), 0, kGrid - 1);

  // First flood with no padding at all. Genuine narrow enclosed gaps must stay
  // open, so padding is only used if that unpadded flood leaks.
  for (int closeRadius = 0; closeRadius <= kMaxCloseRadius; ++closeRadius) {
    std::vector<std::uint8_t> barrier = blocked;
    for (int step = 0; step < closeRadius; ++step) {
      std::vector<std::uint8_t> next = barrier;
      for (int y = 0; y < kGrid; ++y) {
        for (int x = 0; x < kGrid; ++x) {
          if (!barrier[static_cast<size_t>(y) * kGrid + x])
            continue;
          for (int dy = -1; dy <= 1; ++dy) {
            int const ny = y + dy;
            if (ny < 0 || ny >= kGrid)
              continue;
            for (int dx = -1; dx <= 1; ++dx) {
              int const nx = x + dx;
              if (nx < 0 || nx >= kGrid)
                continue;
              next[static_cast<size_t>(ny) * kGrid + nx] = 1;
            }
          }
        }
      }
      barrier.swap(next);
    }

    // The click can be a few pixels inside an outline. Look past the padded
    // barrier for the closest open pixel before giving up.
    int seed = -1;
    int const seedSearchRadius = closeRadius + 3;
    for (int radius = 0; radius <= seedSearchRadius && seed < 0; ++radius) {
      for (int dy = -radius; dy <= radius && seed < 0; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
          if (std::max(std::abs(dx), std::abs(dy)) != radius)
            continue;
          int const x = seedX + dx;
          int const y = seedY + dy;
          if (x < 0 || y < 0 || x >= kGrid || y >= kGrid)
            continue;
          int const index = y * kGrid + x;
          if (!barrier[static_cast<size_t>(index)]) {
            seed = index;
            break;
          }
        }
      }
    }
    if (seed < 0) {
      outcome.status = FillStatus::NoSeed;
      return outcome;
    }

    std::vector<std::uint8_t> region(cellCount, 0);
    std::vector<int> queue;
    queue.reserve(cellCount / 4 + 1024);
    region[static_cast<size_t>(seed)] = 1;
    queue.push_back(seed);

    bool leaked = false;
    constexpr int dx[4] = {1, -1, 0, 0};
    constexpr int dy[4] = {0, 0, 1, -1};

    for (size_t head = 0; head < queue.size(); ++head) {
      int const current = queue[head];
      int const x = current % kGrid;
      int const y = current / kGrid;
      if (x == 0 || y == 0 || x == kGrid - 1 || y == kGrid - 1) {
        leaked = true;
        break;
      }

      for (int d = 0; d < 4; ++d) {
        int const nx = x + dx[d];
        int const ny = y + dy[d];
        size_t const index = static_cast<size_t>(ny) * kGrid + nx;
        if (barrier[index] || region[index])
          continue;
        region[index] = 1;
        queue.push_back(static_cast<int>(index));
      }
    }

    if (leaked) {
      outcome.status = FillStatus::Leak;
      if (closeRadius == kMaxCloseRadius)
        return outcome;
      continue;
    }
    if (queue.size() < 4) {
      outcome.status = FillStatus::TooSmall;
      return outcome;
    }

    // Grow the flood back out through any padding so the baked fill touches
    // the actual outline instead of stopping a few pixels short of it.
    for (int step = 0; step < closeRadius; ++step) {
      std::vector<std::uint8_t> next = region;
      for (int y = 0; y < kGrid; ++y) {
        for (int x = 0; x < kGrid; ++x) {
          if (!region[static_cast<size_t>(y) * kGrid + x])
            continue;
          for (int oy = -1; oy <= 1; ++oy) {
            int const ny = y + oy;
            if (ny < 0 || ny >= kGrid)
              continue;
            for (int ox = -1; ox <= 1; ++ox) {
              int const nx = x + ox;
              if (nx < 0 || nx >= kGrid)
                continue;
              size_t const index = static_cast<size_t>(ny) * kGrid + nx;
              if (!blocked[index])
                next[index] = 1;
            }
          }
        }
      }
      region.swap(next);
    }

    outcome.status = FillStatus::Ok;
    outcome.region = std::move(region);
    return outcome;
  }

  outcome.status = FillStatus::Leak;
  return outcome;
}

void mirrorPolygon(Polygon &polygon, double mirrorX) {
  auto mirror = [mirrorX](Vec2 &point) {
    point.x = 2.0 * mirrorX - point.x;
  };
  for (auto &point : polygon.outer)
    mirror(point);
  for (auto &hole : polygon.holes) {
    for (auto &point : hole)
      mirror(point);
  }
}

} // namespace

geode::Result<int> paintBucketFill(LevelEditorLayer *editorLayer,
                                   Vec2 const &point, int colorID, bool mirror,
                                   double mirrorX) {
  if (!editorLayer || !editorLayer->m_objects)
    return Err("No editor layer");

  double const maximumHalf = kGrid * kCellSizes[std::size(kCellSizes) - 1] * 0.5;
  std::vector<ObjectQuad> quads;
  quads.reserve(editorLayer->m_objects->count());

  for (unsigned int i = 0; i < editorLayer->m_objects->count(); ++i) {
    auto *object =
        static_cast<GameObject *>(editorLayer->m_objects->objectAtIndex(i));
    if (!object || !object->isVisible())
      continue;

    ObjectQuad quad;
    if (!computeObjectQuad(object, editorLayer, quad))
      continue;
    if (quad.max.x < point.x - maximumHalf ||
        quad.min.x > point.x + maximumHalf ||
        quad.max.y < point.y - maximumHalf ||
        quad.min.y > point.y + maximumHalf)
      continue;
    quads.push_back(quad);
  }

  FillOutcome outcome;
  bool found = false;
  FillStatus lastStatus = FillStatus::NoSeed;
  for (double cell : kCellSizes) {
    FillOutcome attempt = floodFillRegion(quads, point, cell);
    lastStatus = attempt.status;
    if (attempt.status == FillStatus::Ok) {
      outcome = std::move(attempt);
      found = true;
      break;
    }
  }
  if (!found) {
    if (lastStatus == FillStatus::NoSeed || lastStatus == FillStatus::TooSmall)
      return Err("That spot is already filled. Click an empty area inside a closed shape.");
    return Err("No closed area found. Enclose the region with strokes first.");
  }

  Image image;
  image.width = kGrid;
  image.height = kGrid;
  size_t const cellCount = static_cast<size_t>(kGrid) * kGrid;
  image.rgba.assign(cellCount * 4, 0);
  for (size_t i = 0; i < cellCount; ++i) {
    if (!outcome.region[i])
      continue;
    size_t const pixel = i * 4;
    image.rgba[pixel + 0] = 255;
    image.rgba[pixel + 1] = 255;
    image.rgba[pixel + 2] = 255;
    image.rgba[pixel + 3] = 255;
  }

  VectorizeOptions options;
  options.alphaThreshold = 128;
  options.preserveColors = false;
  options.simplifyTolerance = 0.35;
  options.simplifyFloor = 0.35;
  options.maxLoops = 4096;
  options.maxPoints = 250000;

  auto const vectorized = vectorize(image, options);
  if (!vectorized.ok())
    return Err(vectorized.error);
  if (vectorized.polygons.empty())
    return Err("Could not trace the filled area.");

  double const half = kGrid * outcome.cell * 0.5;
  double const left = point.x - half;
  double const top = point.y + half;
  auto toWorld = [&](Vec2 const &pixel) {
    return Vec2{left + pixel.x * outcome.cell, top - pixel.y * outcome.cell};
  };

  std::vector<Polygon> polygons;
  polygons.reserve(vectorized.polygons.size());
  for (auto const &source : vectorized.polygons) {
    Polygon polygon;
    polygon.kind = ShapeKind::Contour;
    polygon.hsv = {};
    polygon.outer.reserve(source.outer.size());
    for (auto const &pixel : source.outer)
      polygon.outer.push_back(toWorld(pixel));
    polygon.holes.reserve(source.holes.size());
    for (auto const &sourceHole : source.holes) {
      std::vector<Vec2> hole;
      hole.reserve(sourceHole.size());
      for (auto const &pixel : sourceHole)
        hole.push_back(toWorld(pixel));
      polygon.holes.push_back(std::move(hole));
    }
    if (polygon.outer.size() < 3)
      continue;
    if (mirror)
      mirrorPolygon(polygon, mirrorX);
    polygons.push_back(std::move(polygon));
  }
  if (polygons.empty())
    return Err("Could not trace the filled area.");

  int maxObjects = 12000;
  if (auto *mod = Mod::get()) {
    if (mod->hasSetting("import-max-objects")) {
      maxObjects = std::clamp(
          static_cast<int>(mod->getSettingValue<int64_t>("import-max-objects")),
          1000, 24000);
    }
  }

  // Coarser fallback cells quantise the silhouette more, so grow their baked
  // primitives a little further to cover the remaining hairline gap.
  double const inflate = std::max(0.5, outcome.cell * 1.25);

  auto *created = CCArray::create();
  auto fillResult = addFilledPolygons(editorLayer, polygons, colorID, created,
                                      maxObjects, inflate);
  if (!fillResult)
    return Err(fillResult.unwrapErr());
  finalizeObjects(editorLayer, created);
  return Ok(static_cast<int>(created->count()));
}

} // namespace dt
