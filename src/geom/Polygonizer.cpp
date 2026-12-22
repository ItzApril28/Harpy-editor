#include "Polygonizer.hpp"

#include <earcut.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stack>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace dt {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Bounds {
  double minX = std::numeric_limits<double>::max();
  double minY = std::numeric_limits<double>::max();
  double maxX = -std::numeric_limits<double>::max();
  double maxY = -std::numeric_limits<double>::max();

  void add(Vec2 const &p) {
    minX = std::min(minX, p.x);
    minY = std::min(minY, p.y);
    maxX = std::max(maxX, p.x);
    maxY = std::max(maxY, p.y);
  }

  bool contains(Vec2 const &p) const {
    return p.x >= minX && p.x <= maxX && p.y >= minY && p.y <= maxY;
  }
};

Bounds boundsOf(std::vector<Vec2> const &points) {
  Bounds b;
  for (auto const &p : points)
    b.add(p);
  return b;
}

double signedArea(std::vector<Vec2> const &polygon) {
  double sum = 0.0;
  auto n = polygon.size();
  for (size_t i = 0; i < n; ++i) {
    auto const &a = polygon[i];
    auto const &b = polygon[(i + 1) % n];
    sum += a.cross(b);
  }
  return sum * 0.5;
}

bool pointInPolygon(Vec2 const &point, std::vector<Vec2> const &polygon) {
  bool inside = false;
  auto n = polygon.size();
  if (n < 3)
    return false;

  for (size_t i = 0, j = n - 1; i < n; j = i++) {
    auto const &a = polygon[i];
    auto const &b = polygon[j];
    bool const intersects =
        ((a.y > point.y) != (b.y > point.y)) &&
        (point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x);
    if (intersects)
      inside = !inside;
  }
  return inside;
}

double pointSegmentDistance(Vec2 const &point, Vec2 const &a, Vec2 const &b) {
  auto const ab = b - a;
  auto const lengthSq = ab.lengthSq();
  if (lengthSq < 1e-12)
    return point.distanceTo(a);

  double t = (point - a).dot(ab) / lengthSq;
  t = std::clamp(t, 0.0, 1.0);
  return point.distanceTo(a + ab * t);
}

void rdpKeep(std::vector<Vec2> const &points, size_t first, size_t last,
             double epsilon, std::vector<char> &keep) {
  struct Range {
    size_t first;
    size_t last;
  };
  std::stack<Range> stack;
  stack.push({first, last});

  while (!stack.empty()) {
    auto [a, b] = stack.top();
    stack.pop();
    if (b <= a + 1)
      continue;

    double maxDistance = -1.0;
    size_t maxIndex = a;

    for (size_t i = a + 1; i < b; ++i) {
      double const distance =
          pointSegmentDistance(points[i], points[a], points[b]);
      if (distance > maxDistance) {
        maxDistance = distance;
        maxIndex = i;
      }
    }

    if (maxDistance > epsilon) {
      keep[maxIndex] = 1;
      stack.push({a, maxIndex});
      stack.push({maxIndex, b});
    }
  }
}

std::vector<Vec2> simplifyOpen(std::vector<Vec2> const &points,
                               double epsilon) {
  if (points.size() <= 2)
    return points;
  std::vector<char> keep(points.size(), 0);
  keep.front() = 1;
  keep.back() = 1;
  rdpKeep(points, 0, points.size() - 1, epsilon, keep);

  std::vector<Vec2> result;
  result.reserve(points.size());
  for (size_t i = 0; i < points.size(); ++i) {
    if (keep[i])
      result.push_back(points[i]);
  }
  return result;
}

// Chaikin corner cutting rounds the traced ink skeleton into a hand-drawn
// looking curve. Open polylines keep their ends; closed ones wrap around.
std::vector<Vec2> smoothPolyline(std::vector<Vec2> const &points,
                                 int iterations) {
  std::vector<Vec2> current = points;
  for (int iteration = 0; iteration < iterations; ++iteration) {
    if (current.size() < 3)
      break;
    bool const closed =
        current.front().distanceTo(current.back()) < 1.0;
    std::vector<Vec2> next;
    next.reserve(current.size() * 2);
    next.push_back(current.front());
    size_t const n = current.size();
    size_t const limit = closed ? n - 1 : n - 1;
    for (size_t i = 0; i < limit; ++i) {
      Vec2 const &a = current[i];
      Vec2 const &b = current[(i + 1) % n];
      next.push_back(a * 0.75 + b * 0.25);
      next.push_back(a * 0.25 + b * 0.75);
    }
    next.push_back(current.back());
    current = std::move(next);
  }
  return current;
}

std::vector<Vec2> removeCollinear(std::vector<Vec2> points) {
  bool changed = true;
  while (changed && points.size() > 3) {
    changed = false;
    std::vector<Vec2> filtered;
    filtered.reserve(points.size());

    auto const n = points.size();
    for (size_t i = 0; i < n; ++i) {
      auto const &previous = points[(i + n - 1) % n];
      auto const &current = points[i];
      auto const &next = points[(i + 1) % n];

      auto const first = current - previous;
      auto const second = next - current;
      double const cross = first.cross(second);
      double const scale = std::max(1.0, first.length() + second.length());

      if (std::abs(cross) <= 1e-7 * scale && first.dot(second) > 0.0) {
        changed = true;
        continue;
      }
      filtered.push_back(current);
    }

    if (filtered.size() < 3)
      break;
    points = std::move(filtered);
  }
  return points;
}

std::vector<Vec2> simplifyClosed(std::vector<Vec2> points, double epsilon) {
  if (points.size() > 1 && points.front().distanceTo(points.back()) < 1e-6) {
    points.pop_back();
  }
  if (points.size() <= 3)
    return points;

  size_t farthest = 0;
  double farthestDistance = -1.0;
  for (size_t i = 1; i < points.size(); ++i) {
    double const distance = points[i].distanceTo(points[0]);
    if (distance > farthestDistance) {
      farthestDistance = distance;
      farthest = i;
    }
  }

  std::vector<Vec2> rotated;
  rotated.reserve(points.size() + 1);
  for (size_t i = 0; i < points.size(); ++i) {
    rotated.push_back(points[(farthest + i) % points.size()]);
  }
  rotated.push_back(rotated.front());

  std::vector<char> keep(rotated.size(), 0);
  keep.front() = 1;
  keep.back() = 1;
  rdpKeep(rotated, 0, rotated.size() - 1, epsilon, keep);

  std::vector<Vec2> result;
  result.reserve(rotated.size());
  for (size_t i = 0; i + 1 < rotated.size(); ++i) {
    if (keep[i])
      result.push_back(rotated[i]);
  }

  result = removeCollinear(std::move(result));
  return result;
}

struct Mask {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> bits;

  bool at(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height)
      return false;
    return bits[static_cast<size_t>(y) * width + x] != 0;
  }
};

// Perceptual redmean-weighted RGB distance squared (scaled to match standard
// RGB Euclidean squared), with a chroma penalty when comparing a neutral
// background against a chromatic foreground colour (e.g. white vs pale skin).
double backgroundColorDistSq(int r1, int g1, int b1, int r2, int g2, int b2) {
  double const rMean = 0.5 * (r1 + r2);
  double const dr = static_cast<double>(r1 - r2);
  double const dg = static_cast<double>(g1 - g2);
  double const db = static_cast<double>(b1 - b2);
  double distSq = ((2.0 + rMean / 256.0) * dr * dr + 4.0 * dg * dg +
                   (2.0 + (255.0 - rMean) / 256.0) * db * db) /
                  9.0;

  int const chroma1 = std::max({r1, g1, b1}) - std::min({r1, g1, b1});
  int const chroma2 = std::max({r2, g2, b2}) - std::min({r2, g2, b2});
  if ((chroma1 <= 18 && chroma2 >= 24) || (chroma2 <= 18 && chroma1 >= 24)) {
    double const dChroma = static_cast<double>(std::abs(chroma1 - chroma2));
    distSq += dChroma * dChroma * 0.75;
  }
  return distSq;
}

// Grows the background inward from the frame border. Each border pixel is a
// seed with its own colour and the fill only spreads into pixels close to the
// seed's colour (without crossing strong edges or ink outlines), so multi-tone
// scenery (sky, trees, grass) is removed without eating a subject whose
// colours are unrelated or protected by an outline/edge.
void removeBorderBackground(Image const &image, Mask &mask, double tolerance,
                            int alphaThreshold, bool respectInkBarrier) {
  int const width = image.width;
  int const height = image.height;
  size_t const count = static_cast<size_t>(width) * height;
  double const toleranceSq = tolerance * tolerance;
  double const localToleranceSq =
      std::pow(std::clamp(tolerance * 0.55, 10.0, 22.0), 2.0);
  double const driftToleranceSq = std::pow(tolerance * 1.25, 2.0);
  double const strongEdgeSq =
      std::pow(std::max(30.0, tolerance * 1.15), 2.0);

  std::vector<std::uint8_t> background(count, 0);
  std::vector<std::uint8_t> inkBarrier(count, 0);
  std::vector<double> edgeStrength(count, 0.0);

  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      size_t const i = static_cast<size_t>(y) * width + x;
      size_t const pixel = i * 4;
      if (image.rgba[pixel + 3] < alphaThreshold) {
        background[i] = 1;
        continue;
      }
      int const r = image.rgba[pixel + 0];
      int const g = image.rgba[pixel + 1];
      int const b = image.rgba[pixel + 2];
      if (respectInkBarrier) {
        double const luma = 0.299 * r + 0.587 * g + 0.114 * b;
        int const chroma = std::max({r, g, b}) - std::min({r, g, b});
        if (luma < 115.0 && chroma < 45)
          inkBarrier[i] = 1;
      }
      double maxEdge = 0.0;
      auto checkNeighbor = [&](int nx, int ny) {
        if (nx < 0 || ny < 0 || nx >= width || ny >= height)
          return;
        size_t const np = (static_cast<size_t>(ny) * width + nx) * 4;
        if (image.rgba[np + 3] < alphaThreshold)
          return;
        double const d = backgroundColorDistSq(
            r, g, b, image.rgba[np + 0], image.rgba[np + 1], image.rgba[np + 2]);
        if (d > maxEdge)
          maxEdge = d;
      };
      checkNeighbor(x + 1, y);
      checkNeighbor(x - 1, y);
      checkNeighbor(x, y + 1);
      checkNeighbor(x, y - 1);
      edgeStrength[i] = maxEdge;
    }
  }

  // Seal small anti-aliasing gaps in dark ink outlines using morphological
  // closing (dilate then erode) so 2-4px outline breaks cannot leak into a
  // white/light interior without thickening the outline itself.
  if (respectInkBarrier) {
    int const closeRadius = std::max(width, height) >= 240 ? 2 : 1;
    std::vector<std::uint8_t> dilated(count, 0);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        if (!inkBarrier[static_cast<size_t>(y) * width + x])
          continue;
        int const y0 = std::max(0, y - closeRadius);
        int const y1 = std::min(height - 1, y + closeRadius);
        int const x0 = std::max(0, x - closeRadius);
        int const x1 = std::min(width - 1, x + closeRadius);
        for (int ny = y0; ny <= y1; ++ny) {
          for (int nx = x0; nx <= x1; ++nx) {
            dilated[static_cast<size_t>(ny) * width + nx] = 1;
          }
        }
      }
    }
    std::vector<std::uint8_t> closed(count, 0);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        size_t const i = static_cast<size_t>(y) * width + x;
        if (!dilated[i])
          continue;
        bool allSet = true;
        int const y0 = std::max(0, y - closeRadius);
        int const y1 = std::min(height - 1, y + closeRadius);
        int const x0 = std::max(0, x - closeRadius);
        int const x1 = std::min(width - 1, x + closeRadius);
        for (int ny = y0; ny <= y1 && allSet; ++ny) {
          for (int nx = x0; nx <= x1; ++nx) {
            if (!dilated[static_cast<size_t>(ny) * width + nx]) {
              allSet = false;
              break;
            }
          }
        }
        if (allSet)
          closed[i] = 1;
      }
    }
    inkBarrier = std::move(closed);
  }

  std::vector<int> seedIndex(count, -1);
  std::vector<std::array<int, 3>> seeds;
  std::vector<int> queue;
  queue.reserve(count / 4 + 16);

  auto addSeed = [&](int x, int y) {
    size_t const index = static_cast<size_t>(y) * width + x;
    if (background[index] || inkBarrier[index])
      return;
    size_t const pixel = index * 4;
    seeds.push_back({image.rgba[pixel + 0], image.rgba[pixel + 1],
                     image.rgba[pixel + 2]});
    seedIndex[index] = static_cast<int>(seeds.size()) - 1;
    background[index] = 1;
    queue.push_back(static_cast<int>(index));
  };

  auto colorKey = [&](int x, int y) {
    size_t const pixel = (static_cast<size_t>(y) * width + x) * 4;
    return ((static_cast<std::uint32_t>(image.rgba[pixel + 0] >> 3) << 10) |
            (static_cast<std::uint32_t>(image.rgba[pixel + 1] >> 3) << 5) |
            static_cast<std::uint32_t>(image.rgba[pixel + 2] >> 3));
  };

  // Seed top, left, and right borders completely so sky, bushes, and ground
  // along the sides all flood inward.
  std::unordered_set<std::uint32_t> sideEdgeColors;
  for (int x = 0; x < width; ++x) {
    addSeed(x, 0);
    size_t const pixel = static_cast<size_t>(x) * 4;
    if (image.rgba[pixel + 3] >= alphaThreshold)
      sideEdgeColors.insert(colorKey(x, 0));
  }
  for (int y = 1; y + 1 < height; ++y) {
    addSeed(0, y);
    if (image.rgba[(static_cast<size_t>(y) * width) * 4 + 3] >= alphaThreshold)
      sideEdgeColors.insert(colorKey(0, y));
    if (width > 1) {
      addSeed(width - 1, y);
      if (image.rgba[(static_cast<size_t>(y) * width + (width - 1)) * 4 + 3] >=
          alphaThreshold) {
        sideEdgeColors.insert(colorKey(width - 1, y));
      }
    }
  }

  // On the bottom border, seed the outer quarters unconditionally and only
  // seed the center span if its colour also appears on the outer/side borders.
  // This removes a full-width floor/grass hill while avoiding seeding a
  // centered character whose feet touch the bottom edge.
  if (height > 1) {
    int const outerMargin = std::max(2, width / 4);
    for (int x = 0; x < width; ++x) {
      size_t const pixel = (static_cast<size_t>(height - 1) * width + x) * 4;
      if (image.rgba[pixel + 3] < alphaThreshold)
        continue;
      if (x < outerMargin || x >= width - outerMargin ||
          sideEdgeColors.contains(colorKey(x, height - 1))) {
        addSeed(x, height - 1);
      }
    }
  }

  constexpr int dx[4] = {1, -1, 0, 0};
  constexpr int dy[4] = {0, 0, 1, -1};

  auto colorDistanceSq = [&](size_t index, std::array<int, 3> const &reference) {
    size_t const pixel = index * 4;
    return backgroundColorDistSq(image.rgba[pixel + 0], image.rgba[pixel + 1],
                                 image.rgba[pixel + 2], reference[0],
                                 reference[1], reference[2]);
  };
  auto pixelDistanceSq = [&](size_t first, size_t second) {
    size_t const a = first * 4;
    size_t const b = second * 4;
    return backgroundColorDistSq(image.rgba[a + 0], image.rgba[a + 1],
                                 image.rgba[a + 2], image.rgba[b + 0],
                                 image.rgba[b + 1], image.rgba[b + 2]);
  };

  // Do not jump across dark ink outlines when ink barrier protection is active.
  int const maxJump = respectInkBarrier ? 0 : 1;

  for (size_t head = 0; head < queue.size(); ++head) {
    int const index = queue[head];
    int const x = index % width;
    int const y = index / width;
    auto const &seed = seeds[static_cast<size_t>(seedIndex[index])];
    for (int d = 0; d < 4; ++d) {
      int const nx = x + dx[d];
      int const ny = y + dy[d];
      if (nx < 0 || ny < 0 || nx >= width || ny >= height)
        continue;
      size_t const neighbour = static_cast<size_t>(ny) * width + nx;
      if (background[neighbour] || inkBarrier[neighbour])
        continue;

      // Follow gentle background gradients locally, but cap how far the
      // region may drift from its border seed and block drift across strong
      // edges so character boundaries (like pale skin on white) stay intact.
      double const distToSeed = colorDistanceSq(neighbour, seed);
      bool const allowDirect = distToSeed <= toleranceSq;
      bool const allowDrift =
          edgeStrength[neighbour] <= strongEdgeSq &&
          pixelDistanceSq(neighbour, static_cast<size_t>(index)) <=
              localToleranceSq &&
          distToSeed <= driftToleranceSq;
      if (allowDirect || allowDrift) {
        background[neighbour] = 1;
        seedIndex[neighbour] = seedIndex[index];
        queue.push_back(static_cast<int>(neighbour));
        continue;
      }

      int farX = nx;
      int farY = ny;
      size_t far = neighbour;
      bool found = false;
      for (int step = 0; step < maxJump; ++step) {
        farX += dx[d];
        farY += dy[d];
        if (farX < 0 || farY < 0 || farX >= width || farY >= height)
          break;
        far = static_cast<size_t>(farY) * width + farX;
        if (background[far] || inkBarrier[far])
          break;
        if (colorDistanceSq(far, seed) <= toleranceSq ||
            (pixelDistanceSq(far, static_cast<size_t>(index)) <=
                 localToleranceSq &&
             colorDistanceSq(far, seed) <= driftToleranceSq)) {
          found = true;
          break;
        }
      }
      if (!found)
        continue;

      int cx = nx;
      int cy = ny;
      while (true) {
        size_t const current = static_cast<size_t>(cy) * width + cx;
        if (!background[current]) {
          background[current] = 1;
          seedIndex[current] = seedIndex[index];
          queue.push_back(static_cast<int>(current));
        }
        if (cx == farX && cy == farY)
          break;
        cx += dx[d];
        cy += dy[d];
      }
    }
  }

  for (size_t i = 0; i < mask.bits.size(); ++i)
    mask.bits[i] = background[i] ? 0 : 1;
}

// Removes background-coloured patches that the border flood cannot reach
// because the subject's outline encloses them (for example a sliver of sky
// trapped between an arm and the face). Only exact-ish border colours are
// keyed out, so a subject that merely has a similar palette is not eaten.
void keyBorderColors(Image const &image, Mask &mask, double tolerance,
                     int alphaThreshold) {
  int const width = image.width;
  int const height = image.height;
  size_t const count = static_cast<size_t>(width) * height;

  double const keyedTolerance = std::min(tolerance, 14.0);
  double const toleranceSq = keyedTolerance * keyedTolerance;

  // Only colours that actually dominate the border are keyed. A small white
  // cloud that happens to touch the edge must not turn the subject's white
  // body or pale skin into "background".
  std::vector<std::array<int, 3>> seeds;
  {
    struct BorderColor {
      std::array<int, 3> color{};
      int count = 0;
    };
    std::unordered_map<std::uint32_t, BorderColor> borderColors;
    int borderPixels = 0;
    auto add = [&](int x, int y) {
      size_t const index = static_cast<size_t>(y) * width + x;
      size_t const pixel = index * 4;
      if (image.rgba[pixel + 3] < alphaThreshold)
        return;
      std::uint32_t const key =
          ((static_cast<std::uint32_t>(image.rgba[pixel + 0]) >> 3) << 10) |
          ((static_cast<std::uint32_t>(image.rgba[pixel + 1]) >> 3) << 5) |
          (static_cast<std::uint32_t>(image.rgba[pixel + 2]) >> 3);
      auto &entry = borderColors[key];
      if (entry.count == 0) {
        entry.color = {image.rgba[pixel + 0], image.rgba[pixel + 1],
                       image.rgba[pixel + 2]};
      }
      entry.count += 1;
      borderPixels += 1;
    };

    // Sample the image centre so colours matching or lying within
    // `keyedTolerance` of a border colour (such as pale skin on a white
    // backdrop) are protected from global keying.
    std::vector<std::array<int, 3>> centerSamples;
    int const centerLeft = width / 3;
    int const centerRight = std::max(centerLeft + 1, width * 2 / 3);
    int const centerTop = height / 3;
    int const centerBottom = std::max(centerTop + 1, height * 2 / 3);
    centerSamples.reserve(static_cast<size_t>(centerRight - centerLeft) *
                          (centerBottom - centerTop));
    for (int y = centerTop; y < centerBottom; ++y) {
      for (int x = centerLeft; x < centerRight; ++x) {
        size_t const pixel = (static_cast<size_t>(y) * width + x) * 4;
        if (image.rgba[pixel + 3] < alphaThreshold)
          continue;
        centerSamples.push_back({image.rgba[pixel + 0], image.rgba[pixel + 1],
                                 image.rgba[pixel + 2]});
      }
    }

    // Sample the full border so two-tone and scenery backgrounds contribute
    // their own dominant colours.
    for (int x = 0; x < width; ++x) {
      add(x, 0);
      if (height > 1)
        add(x, height - 1);
    }
    for (int y = 1; y + 1 < height; ++y) {
      add(0, y);
      if (width > 1)
        add(width - 1, y);
    }

    int const minimum =
        std::max(8, static_cast<int>(borderPixels / 22)); // ~4.5% of the border
    int const centerProtection =
        std::max(8, static_cast<int>(centerSamples.size()) / 25);
    for (auto const &[key, entry] : borderColors) {
      (void)key;
      if (entry.count < minimum)
        continue;
      // Never globally key out near-white / neutral light colours (e.g. fur,
      // eyes, or pale skin on a white sheet) — those belong to the subject.
      int const maxC = std::max({entry.color[0], entry.color[1], entry.color[2]});
      int const minC = std::min({entry.color[0], entry.color[1], entry.color[2]});
      double const luma = 0.299 * entry.color[0] + 0.587 * entry.color[1] +
                          0.114 * entry.color[2];
      if (luma > 185.0 && (maxC - minC) < 28)
        continue;

      int centerMatches = 0;
      for (auto const &sample : centerSamples) {
        int const dr = sample[0] - entry.color[0];
        int const dg = sample[1] - entry.color[1];
        int const db = sample[2] - entry.color[2];
        if (static_cast<double>(dr * dr + dg * dg + db * db) <= toleranceSq) {
          if (++centerMatches >= centerProtection)
            break;
        }
      }
      if (centerMatches < centerProtection)
        seeds.push_back(entry.color);
    }
  }

  if (seeds.empty())
    return;

  // Clear interior foreground pixels matching the dominant border background
  // colours within `keyedTolerance`, but abort if it would eat >30% of the
  // remaining subject (a trapped background sliver is never that large).
  size_t beforeCount = 0;
  for (auto bit : mask.bits)
    beforeCount += bit;
  if (beforeCount == 0)
    return;

  std::vector<std::uint8_t> updated = mask.bits;
  size_t removedCount = 0;
  for (size_t i = 0; i < count; ++i) {
    if (!updated[i])
      continue;
    size_t const pixel = i * 4;
    int const r = image.rgba[pixel + 0];
    int const g = image.rgba[pixel + 1];
    int const b = image.rgba[pixel + 2];
    for (auto const &seed : seeds) {
      int const dr = r - seed[0];
      int const dg = g - seed[1];
      int const db = b - seed[2];
      if (static_cast<double>(dr * dr + dg * dg + db * db) <= toleranceSq) {
        updated[i] = 0;
        ++removedCount;
        break;
      }
    }
  }
  if (removedCount * 100 <= beforeCount * 30) {
    mask.bits = std::move(updated);
  }
}

// Keeps the primary connected subject component and optionally preserves
// significant disconnected islands (such as floating hair locks, eyes, or
// accessories) while discarding stray background debris.
void keepLargestComponent(Mask &mask, bool keepSignificantIslands) {
  int const width = mask.width;
  int const height = mask.height;
  size_t const count = static_cast<size_t>(width) * height;
  if (count == 0)
    return;

  std::vector<int> component(count, -1);
  std::vector<size_t> sizes;
  std::vector<char> touchesBorder;
  std::vector<int> stack;

  constexpr int dx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
  constexpr int dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      size_t const start = static_cast<size_t>(y) * width + x;
      if (!mask.bits[start] || component[start] >= 0)
        continue;

      int const id = static_cast<int>(sizes.size());
      size_t size = 0;
      bool border = false;
      stack.clear();
      stack.push_back(static_cast<int>(start));
      component[start] = id;

      while (!stack.empty()) {
        int const index = stack.back();
        stack.pop_back();
        ++size;
        int const cx = index % width;
        int const cy = index / width;
        if (cx == 0 || cy == 0 || cx == width - 1 || cy == height - 1)
          border = true;

        for (int d = 0; d < 8; ++d) {
          int const nx = cx + dx[d];
          int const ny = cy + dy[d];
          if (nx < 0 || ny < 0 || nx >= width || ny >= height)
            continue;
          size_t const neighbour = static_cast<size_t>(ny) * width + nx;
          if (!mask.bits[neighbour] || component[neighbour] >= 0)
            continue;
          component[neighbour] = id;
          stack.push_back(static_cast<int>(neighbour));
        }
      }

      sizes.push_back(size);
      touchesBorder.push_back(border ? 1 : 0);
    }
  }

  if (sizes.empty())
    return;

  size_t largestId = 0;
  for (size_t i = 1; i < sizes.size(); ++i) {
    if (sizes[i] > sizes[largestId])
      largestId = i;
  }

  size_t const largestSize = sizes[largestId];
  size_t const interiorMinSize = std::max<size_t>(12, largestSize / 60);
  size_t const borderMinSize = std::max<size_t>(32, largestSize / 12);

  std::vector<std::uint8_t> keep(sizes.size(), 0);
  keep[largestId] = 1;
  if (keepSignificantIslands) {
    for (size_t i = 0; i < sizes.size(); ++i) {
      if (i == largestId)
        continue;
      if (!touchesBorder[i] && sizes[i] >= interiorMinSize) {
        keep[i] = 1;
      } else if (sizes[i] >= borderMinSize) {
        keep[i] = 1;
      }
    }
  }

  for (size_t i = 0; i < count; ++i) {
    if (!mask.bits[i])
      continue;
    int const id = component[i];
    if (id < 0 || !keep[static_cast<size_t>(id)])
      mask.bits[i] = 0;
  }
}

// Severs thin bridges (like a wisp connecting a character to a floating cloud)
// via morphological opening + geodesic reconstruction against the input mask,
// keeping the main body's exact fur and outline intact.
void severThinBridges(Mask &mask) {
  int const width = mask.width;
  int const height = mask.height;
  int const radius = 1;
  if (width <= radius * 2 || height <= radius * 2)
    return;

  size_t const count = mask.bits.size();
  Mask core;
  core.width = width;
  core.height = height;
  core.bits.assign(count, 0);

  for (int y = radius; y + radius < height; ++y) {
    for (int x = radius; x + radius < width; ++x) {
      bool allSet = true;
      for (int dy = -radius; dy <= radius && allSet; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
          if (!mask.bits[static_cast<size_t>(y + dy) * width + (x + dx)]) {
            allSet = false;
            break;
          }
        }
      }
      if (allSet)
        core.bits[static_cast<size_t>(y) * width + x] = 1;
    }
  }

  size_t corePixels = 0;
  for (auto bit : core.bits)
    corePixels += bit;
  if (corePixels < 24)
    return;

  keepLargestComponent(core, true);

  std::vector<std::uint8_t> restored(count, 0);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      if (!core.bits[static_cast<size_t>(y) * width + x])
        continue;
      int const y0 = std::max(0, y - radius);
      int const y1 = std::min(height - 1, y + radius);
      int const x0 = std::max(0, x - radius);
      int const x1 = std::min(width - 1, x + radius);
      for (int ny = y0; ny <= y1; ++ny) {
        for (int nx = x0; nx <= x1; ++nx) {
          size_t const idx = static_cast<size_t>(ny) * width + nx;
          if (mask.bits[idx])
            restored[idx] = 1;
        }
      }
    }
  }

  size_t restoredPixels = 0;
  for (auto bit : restored)
    restoredPixels += bit;
  if (restoredPixels >= 24) {
    mask.bits = std::move(restored);
  }
}

double averageBorderLuma(Image const &image) {
  int const width = image.width;
  int const height = image.height;
  double sum = 0.0;
  size_t count = 0;
  auto add = [&](int x, int y) {
    size_t const idx = (static_cast<size_t>(y) * width + x) * 4;
    sum += 0.299 * image.rgba[idx + 0] + 0.587 * image.rgba[idx + 1] +
           0.114 * image.rgba[idx + 2];
    count += 1;
  };
  for (int x = 0; x < width; ++x) {
    add(x, 0);
    if (height > 1)
      add(x, height - 1);
  }
  for (int y = 1; y + 1 < height; ++y) {
    add(0, y);
    if (width > 1)
      add(width - 1, y);
  }
  return count > 0 ? sum / static_cast<double>(count) : 255.0;
}

bool looksLikeInkArt(Image const &image) {
  size_t const total = static_cast<size_t>(image.width) * image.height;
  if (total == 0)
    return false;
  size_t dark = 0;
  for (size_t i = 0; i < total; ++i) {
    size_t const idx = i * 4;
    double const luma = 0.299 * image.rgba[idx + 0] +
                        0.587 * image.rgba[idx + 1] +
                        0.114 * image.rgba[idx + 2];
    if (luma < 110.0)
      ++dark;
  }
  double const ratio = static_cast<double>(dark) / static_cast<double>(total);
  return ratio >= 0.004 && ratio <= 0.18;
}

// Cuts around a dark ink outline: flood the border through everything that is
// not part of a dark line. The subject's interior is enclosed by its outline,
// so it survives while sky, clouds, bushes and other open background areas are
// removed. This is what lets a cartoon character be grabbed on its own even
// when it is sitting on top of painted scenery.
void removeInkBackground(Image const &image, Mask &mask, int darkThreshold) {
  int const width = image.width;
  int const height = image.height;
  size_t const count = static_cast<size_t>(width) * height;

  std::vector<std::uint8_t> barrier(count, 0);
  for (size_t i = 0; i < count; ++i) {
    size_t const idx = i * 4;
    double const luma = 0.299 * image.rgba[idx + 0] +
                        0.587 * image.rgba[idx + 1] +
                        0.114 * image.rgba[idx + 2];
    if (luma < static_cast<double>(darkThreshold))
      barrier[i] = 1;
  }

  // Thicken the barrier one pixel so anti-aliased / broken line pixels cannot
  // let the flood leak into the subject.
  std::vector<std::uint8_t> sealed = barrier;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      size_t const index = static_cast<size_t>(y) * width + x;
      if (!barrier[index])
        continue;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          int const nx = x + dx;
          int const ny = y + dy;
          if (nx < 0 || ny < 0 || nx >= width || ny >= height)
            continue;
          sealed[static_cast<size_t>(ny) * width + nx] = 1;
        }
      }
    }
  }

  std::vector<std::uint8_t> reached(count, 0);
  std::vector<int> queue;
  queue.reserve(count / 4 + 16);

  auto push = [&](int x, int y) {
    size_t const index = static_cast<size_t>(y) * width + x;
    if (sealed[index] || reached[index])
      return;
    reached[index] = 1;
    queue.push_back(static_cast<int>(index));
  };

  for (int x = 0; x < width; ++x) {
    push(x, 0);
    if (height > 1)
      push(x, height - 1);
  }
  for (int y = 1; y + 1 < height; ++y) {
    push(0, y);
    if (width > 1)
      push(width - 1, y);
  }

  constexpr int dx[4] = {1, -1, 0, 0};
  constexpr int dy[4] = {0, 0, 1, -1};
  for (size_t head = 0; head < queue.size(); ++head) {
    int const index = queue[head];
    int const x = index % width;
    int const y = index / width;
    for (int d = 0; d < 4; ++d) {
      int const nx = x + dx[d];
      int const ny = y + dy[d];
      if (nx < 0 || ny < 0 || nx >= width || ny >= height)
        continue;
      push(nx, ny);
    }
  }

  for (size_t i = 0; i < mask.bits.size(); ++i)
    mask.bits[i] = reached[i] ? 0 : 1;
}

// Keeps only the part of the subject that is enclosed by its own dark ink
// outline. Thin runaways that touch the character (a twig, a grass blade, a
// bush stroke) sit outside that outline, so the flood from the frame border
// reaches them and drops them, while the enclosed body survives.
// Falls back to the input mask if the outline turns out to be broken (the
// flood would then eat the subject).
bool keepEnclosedSubject(Image const &image, Mask &mask, int darkLuma,
                         int sealRadius) {
  int const width = image.width;
  int const height = image.height;
  size_t const count = static_cast<size_t>(width) * height;

  std::vector<std::uint8_t> barrier(count, 0);
  size_t before = 0;
  for (size_t i = 0; i < count; ++i) {
    if (!mask.bits[i])
      continue;
    ++before;
    size_t const idx = i * 4;
    int const r = image.rgba[idx + 0];
    int const g = image.rgba[idx + 1];
    int const b = image.rgba[idx + 2];
    double const luma = 0.299 * r + 0.587 * g + 0.114 * b;
    int const chroma = std::max({r, g, b}) - std::min({r, g, b});
    if (luma < static_cast<double>(darkLuma) && chroma < 45)
      barrier[i] = 1;
  }
  if (before == 0)
    return false;

  // Seal small anti-aliasing gaps in the outline so the flood cannot leak in.
  std::vector<std::uint8_t> sealed = barrier;
  for (int pass = 0; pass < sealRadius; ++pass) {
    std::vector<std::uint8_t> next = sealed;
    for (int y = 1; y + 1 < height; ++y) {
      for (int x = 1; x + 1 < width; ++x) {
        if (!sealed[static_cast<size_t>(y) * width + x])
          continue;
        for (int dy = -1; dy <= 1; ++dy) {
          for (int dx = -1; dx <= 1; ++dx) {
            next[static_cast<size_t>(y + dy) * width + (x + dx)] = 1;
          }
        }
      }
    }
    sealed = std::move(next);
  }

  std::vector<std::uint8_t> reached(count, 0);
  std::vector<int> queue;
  queue.reserve(count / 4 + 16);
  auto push = [&](int x, int y) {
    size_t const index = static_cast<size_t>(y) * width + x;
    if (sealed[index] || reached[index])
      return;
    reached[index] = 1;
    queue.push_back(static_cast<int>(index));
  };

  for (int x = 0; x < width; ++x) {
    push(x, 0);
    if (height > 1)
      push(x, height - 1);
  }
  for (int y = 1; y + 1 < height; ++y) {
    push(0, y);
    if (width > 1)
      push(width - 1, y);
  }

  constexpr int dx[4] = {1, -1, 0, 0};
  constexpr int dy[4] = {0, 0, 1, -1};
  for (size_t head = 0; head < queue.size(); ++head) {
    int const index = queue[head];
    int const x = index % width;
    int const y = index / width;
    for (int d = 0; d < 4; ++d) {
      int const nx = x + dx[d];
      int const ny = y + dy[d];
      if (nx < 0 || ny < 0 || nx >= width || ny >= height)
        continue;
      push(nx, ny);
    }
  }

  size_t after = 0;
  for (size_t i = 0; i < count; ++i) {
    if (mask.bits[i] && !reached[i])
      ++after;
  }

  // A huge drop means the flood leaked through an open or broken outline.
  if (after * 4 < before)
    return false;

  for (size_t i = 0; i < count; ++i) {
    if (mask.bits[i] && reached[i])
      mask.bits[i] = 0;
  }
  return true;
}

bool hasUniformBorder(Image const &image) {
  int const width = image.width;
  int const height = image.height;
  if (width <= 0 || height <= 0)
    return true;
  std::unordered_map<std::uint32_t, int> counts;
  std::vector<std::array<int, 3>> samples;
  samples.reserve(static_cast<size_t>(width + height) * 2);
  auto add = [&](int x, int y) {
    size_t const idx = (static_cast<size_t>(y) * width + x) * 4;
    int const r = image.rgba[idx + 0];
    int const g = image.rgba[idx + 1];
    int const b = image.rgba[idx + 2];
    samples.push_back({r, g, b});
    std::uint32_t const key =
        ((static_cast<std::uint32_t>(r) >> 4) << 8) |
        ((static_cast<std::uint32_t>(g) >> 4) << 4) |
        (static_cast<std::uint32_t>(b) >> 4);
    counts[key] += 1;
  };
  for (int x = 0; x < width; ++x) {
    add(x, 0);
    if (height > 1)
      add(x, height - 1);
  }
  for (int y = 1; y + 1 < height; ++y) {
    add(0, y);
    if (width > 1)
      add(width - 1, y);
  }
  if (samples.empty())
    return true;
  int bestCount = 0;
  for (auto const &[key, c] : counts) {
    (void)key;
    if (c > bestCount)
      bestCount = c;
  }
  return bestCount * 100 >= static_cast<int>(samples.size()) * 72;
}

// Removes background-coloured pixels that sit right on the subject's edge,
// which is where thin remnants (grass, twigs, bush strokes) survive. Interior
// details such as the eyes, cheeks or a yellow forehead star are far from the
// edge and are left alone.
void trimBackgroundFringe(Image const &image, Mask &mask, int maxDistance,
                          double tolerance) {
  int const width = image.width;
  int const height = image.height;
  size_t const count = static_cast<size_t>(width) * height;

  // Distance to the nearest empty pixel (the outside of the cutout).
  std::vector<int> distance(count, -1);
  std::vector<int> queue;
  queue.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    if (!mask.bits[i]) {
      distance[i] = 0;
      queue.push_back(static_cast<int>(i));
    }
  }
  constexpr int dx[4] = {1, -1, 0, 0};
  constexpr int dy[4] = {0, 0, 1, -1};
  for (size_t head = 0; head < queue.size(); ++head) {
    int const index = queue[head];
    int const step = distance[static_cast<size_t>(index)] + 1;
    if (step > maxDistance)
      continue;
    int const x = index % width;
    int const y = index / width;
    for (int d = 0; d < 4; ++d) {
      int const nx = x + dx[d];
      int const ny = y + dy[d];
      if (nx < 0 || ny < 0 || nx >= width || ny >= height)
        continue;
      size_t const neighbour = static_cast<size_t>(ny) * width + nx;
      if (distance[neighbour] >= 0)
        continue;
      distance[neighbour] = step;
      queue.push_back(static_cast<int>(neighbour));
    }
  }

  // Dominant border colours, same idea as keyBorderColors.
  struct BorderColor {
    std::array<int, 3> color{};
    int count = 0;
  };
  std::unordered_map<std::uint32_t, BorderColor> borderColors;
  int borderPixels = 0;
  auto addBorder = [&](int x, int y) {
    size_t const index = static_cast<size_t>(y) * width + x;
    size_t const pixel = index * 4;
    std::uint32_t const key =
        ((static_cast<std::uint32_t>(image.rgba[pixel + 0]) >> 3) << 10) |
        ((static_cast<std::uint32_t>(image.rgba[pixel + 1]) >> 3) << 5) |
        (static_cast<std::uint32_t>(image.rgba[pixel + 2]) >> 3);
    auto &entry = borderColors[key];
    if (entry.count == 0) {
      entry.color = {image.rgba[pixel + 0], image.rgba[pixel + 1],
                     image.rgba[pixel + 2]};
    }
    entry.count += 1;
    ++borderPixels;
  };
  for (int x = 0; x < width; ++x) {
    addBorder(x, 0);
    if (height > 1)
      addBorder(x, height - 1);
  }
  for (int y = 1; y + 1 < height; ++y) {
    addBorder(0, y);
    if (width > 1)
      addBorder(width - 1, y);
  }

  auto hueOf = [](std::array<int, 3> const &color) {
    double const r = color[0] / 255.0;
    double const g = color[1] / 255.0;
    double const b = color[2] / 255.0;
    double const maxC = std::max({r, g, b});
    double const minC = std::min({r, g, b});
    double const delta = maxC - minC;
    if (delta <= 1e-5)
      return 0.0;
    double h = 0.0;
    if (maxC == r)
      h = 60.0 * std::fmod((g - b) / delta, 6.0);
    else if (maxC == g)
      h = 60.0 * (((b - r) / delta) + 2.0);
    else
      h = 60.0 * (((r - g) / delta) + 4.0);
    if (h < 0.0)
      h += 360.0;
    return h;
  };

  int const minimum = std::max(8, borderPixels / 20);
  std::vector<double> seedHues;
  for (auto const &[key, entry] : borderColors) {
    (void)key;
    if (entry.count >= minimum)
      seedHues.push_back(hueOf(entry.color));
  }
  if (seedHues.empty())
    return;

  (void)tolerance;
  for (size_t i = 0; i < count; ++i) {
    if (!mask.bits[i] || distance[i] <= 0 || distance[i] > maxDistance)
      continue;
    size_t const pixel = i * 4;
    int const r = image.rgba[pixel + 0];
    int const g = image.rgba[pixel + 1];
    int const b = image.rgba[pixel + 2];
    double const maxC = std::max({r, g, b}) / 255.0;
    double const minC = std::min({r, g, b}) / 255.0;
    double const saturation = maxC <= 1e-5 ? 0.0 : (maxC - minC) / maxC;
    double const luma = 0.299 * r + 0.587 * g + 0.114 * b;
    // Keep whites, dark/anti-aliased ink, and neutral greys.
    if (luma > 235.0 || luma < 130.0 || saturation < 0.12)
      continue;

    double hue = hueOf({r, g, b});
    for (double seedHue : seedHues) {
      double diff = std::abs(hue - seedHue);
      if (diff > 180.0)
        diff = 360.0 - diff;
      if (diff <= 28.0) {
        mask.bits[i] = 0;
        break;
      }
    }
  }

  // On the 1px outer rim, trim anti-aliased fringe pixels that are closer in
  // colour to an adjacent removed background pixel than to any adjacent
  // interior foreground pixel (excluding dark ink and pure white).
  std::vector<std::uint8_t> trimmed = mask.bits;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      size_t const i = static_cast<size_t>(y) * width + x;
      if (!mask.bits[i] || distance[i] != 1)
        continue;
      size_t const pixel = i * 4;
      int const r = image.rgba[pixel + 0];
      int const g = image.rgba[pixel + 1];
      int const b = image.rgba[pixel + 2];
      double const luma = 0.299 * r + 0.587 * g + 0.114 * b;
      if (luma < 75.0 || luma > 240.0)
        continue;

      double minBgDistSq = std::numeric_limits<double>::max();
      double minFgDistSq = std::numeric_limits<double>::max();
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          if (dx == 0 && dy == 0)
            continue;
          int const nx = x + dx;
          int const ny = y + dy;
          if (nx < 0 || ny < 0 || nx >= width || ny >= height)
            continue;
          size_t const ni = static_cast<size_t>(ny) * width + nx;
          size_t const np = ni * 4;
          double const dSq = backgroundColorDistSq(
              r, g, b, image.rgba[np + 0], image.rgba[np + 1],
              image.rgba[np + 2]);
          if (!mask.bits[ni]) {
            if (dSq < minBgDistSq)
              minBgDistSq = dSq;
          } else if (distance[ni] >= 2) {
            if (dSq < minFgDistSq)
              minFgDistSq = dSq;
          }
        }
      }
      if (minFgDistSq < std::numeric_limits<double>::max() &&
          minBgDistSq * 1.4 < minFgDistSq) {
        trimmed[i] = 0;
      }
    }
  }
  mask.bits = std::move(trimmed);
}

// Fills 1px pinholes and removes 1px staircase spurs along the cutout
// silhouette without eroding thin 2-3px features like hair strands or tails.
void cleanMaskSilhouette(Mask &mask) {
  int const width = mask.width;
  int const height = mask.height;
  if (width < 3 || height < 3)
    return;

  // Fill 1px pinholes (background pixel surrounded by >= 3 foreground 4-neighbors).
  {
    std::vector<std::uint8_t> next = mask.bits;
    for (int y = 1; y + 1 < height; ++y) {
      for (int x = 1; x + 1 < width; ++x) {
        size_t const i = static_cast<size_t>(y) * width + x;
        if (mask.bits[i])
          continue;
        int const n = mask.bits[i - 1] + mask.bits[i + 1] +
                      mask.bits[i - width] + mask.bits[i + width];
        if (n >= 3)
          next[i] = 1;
      }
    }
    mask.bits = std::move(next);
  }

  // Remove 1px spurs (foreground pixel with <= 1 foreground 4-neighbor).
  for (int pass = 0; pass < 2; ++pass) {
    std::vector<std::uint8_t> next = mask.bits;
    for (int y = 1; y + 1 < height; ++y) {
      for (int x = 1; x + 1 < width; ++x) {
        size_t const i = static_cast<size_t>(y) * width + x;
        if (!mask.bits[i])
          continue;
        int const n = mask.bits[i - 1] + mask.bits[i + 1] +
                      mask.bits[i - width] + mask.bits[i + width];
        if (n <= 1)
          next[i] = 0;
      }
    }
    mask.bits = std::move(next);
  }
}

// Snaps anti-aliased 1-2px outer rim pixels that are contaminated by the
// removed background colour (e.g. olive/grey fringes where dark ink met
// green bushes) to the nearest interior foreground pixel's colour.
void decontaminateEdgeColors(Image &image, Mask const &mask) {
  int const width = image.width;
  int const height = image.height;
  size_t const count = static_cast<size_t>(width) * height;
  if (count == 0)
    return;

  std::vector<int> distance(count, -1);
  std::vector<int> queue;
  queue.reserve(count / 2);
  for (size_t i = 0; i < count; ++i) {
    if (!mask.bits[i]) {
      distance[i] = 0;
      queue.push_back(static_cast<int>(i));
    }
  }
  constexpr int dx[4] = {1, -1, 0, 0};
  constexpr int dy[4] = {0, 0, 1, -1};
  for (size_t head = 0; head < queue.size(); ++head) {
    int const idx = queue[head];
    int const step = distance[static_cast<size_t>(idx)] + 1;
    if (step > 3)
      continue;
    int const x = idx % width;
    int const y = idx / width;
    for (int d = 0; d < 4; ++d) {
      int const nx = x + dx[d];
      int const ny = y + dy[d];
      if (nx < 0 || ny < 0 || nx >= width || ny >= height)
        continue;
      size_t const ni = static_cast<size_t>(ny) * width + nx;
      if (distance[ni] >= 0)
        continue;
      distance[ni] = step;
      queue.push_back(static_cast<int>(ni));
    }
  }

  std::vector<std::uint8_t> updated = image.rgba;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      size_t const i = static_cast<size_t>(y) * width + x;
      if (!mask.bits[i] || (distance[i] != 1 && distance[i] != 2))
        continue;
      size_t const pixel = i * 4;
      int const r = image.rgba[pixel + 0];
      int const g = image.rgba[pixel + 1];
      int const b = image.rgba[pixel + 2];
      double const luma = 0.299 * r + 0.587 * g + 0.114 * b;
      int const chroma = std::max({r, g, b}) - std::min({r, g, b});
      // Keep crisp dark ink and crisp neutral white intact.
      if (luma < 85.0 || (luma > 240.0 && chroma < 18))
        continue;

      double bestDistSq = std::numeric_limits<double>::max();
      size_t bestIdx = i;
      int const radius = 2;
      for (int ny = std::max(0, y - radius);
           ny <= std::min(height - 1, y + radius); ++ny) {
        for (int nx = std::max(0, x - radius);
             nx <= std::min(width - 1, x + radius); ++nx) {
          size_t const ni = static_cast<size_t>(ny) * width + nx;
          if (!mask.bits[ni] || (distance[ni] >= 0 && distance[ni] <= distance[i]))
            continue;
          size_t const np = ni * 4;
          double const dSq = backgroundColorDistSq(
              r, g, b, image.rgba[np + 0], image.rgba[np + 1],
              image.rgba[np + 2]);
          if (dSq < bestDistSq) {
            bestDistSq = dSq;
            bestIdx = ni;
          }
        }
      }
      if (bestIdx != i && bestDistSq > 28.0 * 28.0) {
        size_t const bp = bestIdx * 4;
        updated[pixel + 0] = image.rgba[bp + 0];
        updated[pixel + 1] = image.rgba[bp + 1];
        updated[pixel + 2] = image.rgba[bp + 2];
      }
    }
  }
  image.rgba = std::move(updated);
}

Mask buildMask(Image const &image, VectorizeOptions const &options) {
  Mask mask;
  mask.width = image.width;
  mask.height = image.height;
  mask.bits.assign(static_cast<size_t>(image.width) * image.height, 0);

  bool hasTransparency = false;
  bool borderHasTransparency = false;
  for (int y = 0; y < image.height; ++y) {
    for (int x = 0; x < image.width; ++x) {
      size_t const idx = (static_cast<size_t>(y) * image.width + x) * 4;
      if (image.rgba[idx + 3] < 250) {
        hasTransparency = true;
        if (x == 0 || y == 0 || x == image.width - 1 || y == image.height - 1) {
          borderHasTransparency = true;
        }
      }
    }
  }

  bool const inkArt = looksLikeInkArt(image);

  if (!hasTransparency && options.removeBackground) {
    mask.bits.assign(static_cast<size_t>(image.width) * image.height, 1);
    bool const useInkBarrier = inkArt && averageBorderLuma(image) >= 120.0;
    removeBorderBackground(image, mask,
                           std::clamp(options.colorTolerance, 1, 75),
                           std::clamp(options.alphaThreshold, 1, 254),
                           useInkBarrier);
    keyBorderColors(image, mask, options.colorTolerance,
                    std::clamp(options.alphaThreshold, 1, 254));
  } else if (!hasTransparency && options.preserveColors && !options.invert) {
    std::fill(mask.bits.begin(), mask.bits.end(), 1);
  } else {
    std::array<double, 3> background{0.0, 0.0, 0.0};
    if (!hasTransparency) {
      double count = 0.0;
      auto addPixel = [&](int x, int y) {
        size_t const index = (static_cast<size_t>(y) * image.width + x) * 4;
        if (image.rgba[index + 3] < 8)
          return;
        background[0] += image.rgba[index + 0];
        background[1] += image.rgba[index + 1];
        background[2] += image.rgba[index + 2];
        count += 1.0;
      };

      for (int x = 0; x < image.width; ++x) {
        addPixel(x, 0);
        if (image.height > 1)
          addPixel(x, image.height - 1);
      }
      for (int y = 1; y + 1 < image.height; ++y) {
        addPixel(0, y);
        if (image.width > 1)
          addPixel(image.width - 1, y);
      }

      if (count > 0.0) {
        background[0] /= count;
        background[1] /= count;
        background[2] /= count;
      }
    }

    double const toleranceSq =
        static_cast<double>(options.colorTolerance) * options.colorTolerance;
    int const alphaThreshold = std::clamp(options.alphaThreshold, 1, 254);

    for (int y = 0; y < image.height; ++y) {
      for (int x = 0; x < image.width; ++x) {
        size_t const index = (static_cast<size_t>(y) * image.width + x) * 4;
        auto const r = image.rgba[index + 0];
        auto const g = image.rgba[index + 1];
        auto const b = image.rgba[index + 2];
        auto const a = image.rgba[index + 3];

        bool filled = false;
        if (hasTransparency) {
          filled = a >= alphaThreshold;
        } else {
          double const dr = static_cast<double>(r) - background[0];
          double const dg = static_cast<double>(g) - background[1];
          double const db = static_cast<double>(b) - background[2];
          filled = (dr * dr + dg * dg + db * db) > toleranceSq;
        }

        if (options.invert)
          filled = !filled;
        mask.bits[static_cast<size_t>(y) * image.width + x] = filled ? 1 : 0;
      }
    }
  }

  // A GIF can contain a few transparent pixels while most of its background
  // A GIF can contain a few interior transparent pixels while its entire
  // frame border is still opaque. Only run border-flood removal when the
  // border itself is not already cut out; if the user edited the background
  // with the Magic Wand / eraser, preserve their exact alpha cutout.
  if (hasTransparency && !borderHasTransparency && options.removeBackground &&
      !options.invert) {
    bool const useInkBarrier = inkArt && averageBorderLuma(image) >= 120.0;
    removeBorderBackground(image, mask,
                           std::clamp(options.colorTolerance, 1, 75),
                           std::clamp(options.alphaThreshold, 1, 254),
                           useInkBarrier);
  }

  if (options.invert && options.removeBackground && !hasTransparency) {
    for (auto &bit : mask.bits)
      bit = bit ? 0 : 1;
  }

  // Alpha already identifies the background. Preserve disconnected details
  // such as hair, accessories, and animation fragments in transparent GIFs;
  // the component heuristic is only appropriate for opaque background cuts.
  if (options.isolateSubject && !hasTransparency) {
    keepLargestComponent(mask, true);

    if (options.removeBackground) {
      int const sealRadius =
          std::clamp(std::max(image.width, image.height) / 96, 2, 4);
      bool const sceneryBorder = !hasUniformBorder(image);
      bool const enclosed =
          inkArt && sceneryBorder &&
          keepEnclosedSubject(image, mask, 115, sealRadius);
      if (enclosed) {
        keepLargestComponent(mask, true);
        trimBackgroundFringe(image, mask, 4, 72.0);
        keepLargestComponent(mask, true);
      } else {
        severThinBridges(mask);
        trimBackgroundFringe(image, mask, 3, 72.0);
        keepLargestComponent(mask, true);
      }
      cleanMaskSilhouette(mask);
    }
  }

  return mask;
}

std::uint64_t vertexKey(int x, int y) {
  return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) |
         static_cast<std::uint32_t>(y);
}

struct Edge {
  int x1 = 0;
  int y1 = 0;
  int x2 = 0;
  int y2 = 0;
};

std::vector<std::vector<Vec2>> traceLoops(Mask const &mask,
                                          VectorizeOptions const &options) {
  std::vector<Edge> edges;
  edges.reserve(1024);

  for (int y = 0; y < mask.height; ++y) {
    for (int x = 0; x < mask.width; ++x) {
      if (!mask.at(x, y))
        continue;

      if (!mask.at(x, y - 1))
        edges.push_back({x, y, x + 1, y});
      if (!mask.at(x + 1, y))
        edges.push_back({x + 1, y, x + 1, y + 1});
      if (!mask.at(x, y + 1))
        edges.push_back({x + 1, y + 1, x, y + 1});
      if (!mask.at(x - 1, y))
        edges.push_back({x, y + 1, x, y});
    }
  }

  if (edges.empty())
    return {};

  std::unordered_map<std::uint64_t, std::vector<int>> outgoing;
  outgoing.reserve(edges.size());
  for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
    outgoing[vertexKey(edges[i].x1, edges[i].y1)].push_back(i);
  }

  std::vector<char> used(edges.size(), 0);
  std::vector<std::vector<Vec2>> loops;

  for (int start = 0; start < static_cast<int>(edges.size()); ++start) {
    if (used[start])
      continue;

    std::vector<int> walk;
    std::vector<Vec2> loop;
    int current = start;
    Vec2 const first{static_cast<double>(edges[start].x1),
                     static_cast<double>(edges[start].y1)};
    loop.push_back(first);

    bool closed = false;
    size_t guard = 0;
    while (guard++ <= edges.size() + 1) {
      if (used[current])
        break;
      used[current] = 1;
      walk.push_back(current);

      Edge const &edge = edges[current];
      if (edge.x2 == static_cast<int>(first.x) &&
          edge.y2 == static_cast<int>(first.y)) {
        closed = true;
        break;
      }

      loop.emplace_back(static_cast<double>(edge.x2),
                        static_cast<double>(edge.y2));

      auto const nextIt = outgoing.find(vertexKey(edge.x2, edge.y2));
      if (nextIt == outgoing.end())
        break;

      double const incomingAngle =
          std::atan2(static_cast<double>(edge.y2 - edge.y1),
                     static_cast<double>(edge.x2 - edge.x1));

      int best = -1;
      double bestTurn = -std::numeric_limits<double>::max();
      for (int candidate : nextIt->second) {
        if (used[candidate])
          continue;
        Edge const &next = edges[candidate];
        if (next.x1 == edge.x1 && next.y1 == edge.y1)
          continue;

        double const outgoingAngle =
            std::atan2(static_cast<double>(next.y2 - next.y1),
                       static_cast<double>(next.x2 - next.x1));
        double turn = outgoingAngle - incomingAngle;
        while (turn <= -kPi)
          turn += kPi * 2.0;
        while (turn > kPi)
          turn -= kPi * 2.0;

        if (turn > bestTurn) {
          bestTurn = turn;
          best = candidate;
        }
      }

      if (best < 0)
        break;
      current = best;
    }

    if (closed && loop.size() >= 3) {
      if (static_cast<int>(loops.size()) >= options.maxLoops)
        break;
      loops.push_back(std::move(loop));
    } else {
      for (int index : walk)
        used[index] = 0;
    }
  }

  return loops;
}

HSVColor rgbToGdHsv(std::uint8_t r8, std::uint8_t g8, std::uint8_t b8) {
  float const r = r8 / 255.0f;
  float const g = g8 / 255.0f;
  float const b = b8 / 255.0f;

  float const maxC = std::max({r, g, b});
  float const minC = std::min({r, g, b});
  float const delta = maxC - minC;

  float h = 0.0f;
  if (delta > 1e-5f) {
    if (maxC == r) {
      h = 60.0f * std::fmod(((g - b) / delta), 6.0f);
    } else if (maxC == g) {
      h = 60.0f * (((b - r) / delta) + 2.0f);
    } else {
      h = 60.0f * (((r - g) / delta) + 4.0f);
    }
  }
  if (h < 0.0f)
    h += 360.0f;
  if (h > 180.0f)
    h -= 360.0f;

  float const s = (maxC <= 1e-5f) ? 0.0f : (delta / maxC);
  float const v = maxC;

  return HSVColor{true, h, s, v};
}

// --- colour reduction -------------------------------------------------------

struct ColorCount {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint32_t count = 0;
};

struct Rgb8 {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
};

// Perceptual weighted RGB (redmean) squared distance. Much closer to human
// colour perception than raw Euclidean RGB without the cost of Lab conversions.
double perceptualColorDistSq(int r1, int g1, int b1, int r2, int g2, int b2) {
  double const rmean = 0.5 * (r1 + r2);
  double const dr = static_cast<double>(r1 - r2);
  double const dg = static_cast<double>(g1 - g2);
  double const db = static_cast<double>(b1 - b2);
  return (2.0 + rmean / 256.0) * dr * dr + 4.0 * dg * dg +
         (2.0 + (255.0 - rmean) / 256.0) * db * db;
}

int nearestPalette(std::vector<Rgb8> const &palette, std::uint8_t r,
                   std::uint8_t g, std::uint8_t b);

// Lloyd iterations pull the palette towards the actual cluster centres, which
// noticeably improves skin tones, skies and other gradients.
void lloydRefine(std::vector<Rgb8> &palette,
                 std::vector<ColorCount> const &colors, int iterations) {
  for (int iteration = 0; iteration < iterations && !palette.empty();
       ++iteration) {
    std::vector<double> sums(palette.size() * 3, 0.0);
    std::vector<std::uint64_t> weights(palette.size(), 0);
    for (auto const &color : colors) {
      size_t bestIndex = 0;
      double bestDistance = std::numeric_limits<double>::max();
      for (size_t p = 0; p < palette.size(); ++p) {
        double const distance = perceptualColorDistSq(
            color.r, color.g, color.b, palette[p].r, palette[p].g, palette[p].b);
        if (distance < bestDistance) {
          bestDistance = distance;
          bestIndex = p;
        }
      }
      sums[bestIndex * 3 + 0] += static_cast<double>(color.r) * color.count;
      sums[bestIndex * 3 + 1] += static_cast<double>(color.g) * color.count;
      sums[bestIndex * 3 + 2] += static_cast<double>(color.b) * color.count;
      weights[bestIndex] += color.count;
    }

    bool changed = false;
    for (size_t p = 0; p < palette.size(); ++p) {
      if (weights[p] == 0)
        continue;
      Rgb8 const updated{
          static_cast<std::uint8_t>(
              std::clamp(sums[p * 3 + 0] / weights[p], 0.0, 255.0)),
          static_cast<std::uint8_t>(
              std::clamp(sums[p * 3 + 1] / weights[p], 0.0, 255.0)),
          static_cast<std::uint8_t>(
              std::clamp(sums[p * 3 + 2] / weights[p], 0.0, 255.0))};
      if (updated.r != palette[p].r || updated.g != palette[p].g ||
          updated.b != palette[p].b) {
        palette[p] = updated;
        changed = true;
      }
    }
    if (!changed)
      break;
  }
}

// Median-cut palette generation. Splitting the colour cloud at the weighted
// median of its longest axis (rather than bucketing the top 4 bits of every
// channel) keeps gradients and off-grid colours bounded to `maxColors` entries
// without throwing away whole ramps.
std::vector<Rgb8> buildPalette(std::vector<ColorCount> colors, int maxColors) {
  std::vector<Rgb8> palette;
  if (colors.empty())
    return palette;

  maxColors = std::clamp(maxColors, 1, 64);

  std::uint64_t totalWeight = 0;
  for (auto const &color : colors)
    totalWeight += color.count;

  auto channel = [](ColorCount const &color, int index) -> int {
    return index == 0 ? color.r : (index == 1 ? color.g : color.b);
  };

  struct BoxStats {
    int channel = 0;
    int span = 0;
    std::uint64_t weight = 0;
  };

  auto stats = [&](size_t begin, size_t end) {
    int lo[3] = {255, 255, 255};
    int hi[3] = {0, 0, 0};
    std::uint64_t weight = 0;
    for (size_t i = begin; i < end; ++i) {
      for (int c = 0; c < 3; ++c) {
        lo[c] = std::min(lo[c], channel(colors[i], c));
        hi[c] = std::max(hi[c], channel(colors[i], c));
      }
      weight += colors[i].count;
    }
    BoxStats result;
    result.weight = weight;
    for (int c = 0; c < 3; ++c) {
      if (hi[c] - lo[c] > result.span) {
        result.span = hi[c] - lo[c];
        result.channel = c;
      }
    }
    return result;
  };

  // Keep small but distinct accent colours (eyes, highlights, small details)
  // while still avoiding splitting 1-pixel noise.
  std::uint64_t const minSplitWeight =
      std::max<std::uint64_t>(2, totalWeight / 2500); // ~0.04%
  int const minSpan = 6;

  struct Box {
    size_t begin = 0;
    size_t end = 0;
  };

  std::vector<Box> boxes;
  boxes.push_back({0, colors.size()});

  while (static_cast<int>(boxes.size()) < maxColors) {
    int best = -1;
    double bestScore = -1.0;
    int bestChannel = 0;
    for (size_t i = 0; i < boxes.size(); ++i) {
      if (boxes[i].end - boxes[i].begin < 2)
        continue;
      BoxStats const info = stats(boxes[i].begin, boxes[i].end);
      if (info.span < minSpan || info.weight < minSplitWeight)
        continue;
      double const score =
          static_cast<double>(info.span) *
          std::sqrt(static_cast<double>(info.weight));
      if (score > bestScore) {
        bestScore = score;
        best = static_cast<int>(i);
        bestChannel = info.channel;
      }
    }
    if (best < 0)
      break;

    Box const box = boxes[static_cast<size_t>(best)];
    std::sort(colors.begin() + box.begin, colors.begin() + box.end,
              [&](ColorCount const &a, ColorCount const &b) {
                return channel(a, bestChannel) < channel(b, bestChannel);
              });

    std::uint64_t const total = stats(box.begin, box.end).weight;
    std::uint64_t running = 0;
    size_t split = box.begin;
    for (size_t i = box.begin; i < box.end; ++i) {
      running += colors[i].count;
      if (running * 2 >= total) {
        split = i + 1;
        break;
      }
    }
    if (split <= box.begin)
      split = box.begin + 1;
    if (split >= box.end)
      split = box.end - 1;

    boxes[static_cast<size_t>(best)] = {box.begin, split};
    boxes.push_back({split, box.end});
  }

  palette.reserve(boxes.size());
  for (auto const &box : boxes) {
    double r = 0.0, g = 0.0, b = 0.0;
    std::uint64_t weight = 0;
    for (size_t i = box.begin; i < box.end; ++i) {
      r += static_cast<double>(colors[i].r) * colors[i].count;
      g += static_cast<double>(colors[i].g) * colors[i].count;
      b += static_cast<double>(colors[i].b) * colors[i].count;
      weight += colors[i].count;
    }
    if (weight == 0)
      continue;
    palette.push_back(
        {static_cast<std::uint8_t>(std::clamp(r / weight, 0.0, 255.0)),
         static_cast<std::uint8_t>(std::clamp(g / weight, 0.0, 255.0)),
         static_cast<std::uint8_t>(std::clamp(b / weight, 0.0, 255.0))});
  }

  lloydRefine(palette, colors, 8);

  // Drop palette entries only if they are nearly empty OR tiny AND close in
  // colour to a heavier entry (preserving small high-contrast details).
  if (palette.size() > 1) {
    std::vector<std::uint64_t> weights(palette.size(), 0);
    for (auto const &color : colors) {
      int const index = nearestPalette(palette, color.r, color.g, color.b);
      weights[static_cast<size_t>(index)] += color.count;
    }

    std::uint64_t const minWeight =
        std::max<std::uint64_t>(2, totalWeight / 2500); // ~0.04%
    std::uint64_t const softWeight =
        std::max<std::uint64_t>(4, totalWeight / 500); // ~0.2%
    std::vector<Rgb8> kept;
    kept.reserve(palette.size());
    size_t heaviest = 0;
    for (size_t p = 1; p < palette.size(); ++p) {
      if (weights[p] > weights[heaviest])
        heaviest = p;
    }
    for (size_t p = 0; p < palette.size(); ++p) {
      if (p == heaviest || weights[p] >= softWeight) {
        kept.push_back(palette[p]);
        continue;
      }
      if (weights[p] < minWeight)
        continue;
      double minOtherDistSq = std::numeric_limits<double>::max();
      for (size_t q = 0; q < palette.size(); ++q) {
        if (q == p || weights[q] < softWeight)
          continue;
        minOtherDistSq = std::min(
            minOtherDistSq,
            perceptualColorDistSq(palette[p].r, palette[p].g, palette[p].b,
                                  palette[q].r, palette[q].g, palette[q].b));
      }
      if (minOtherDistSq > 4000.0)
        kept.push_back(palette[p]);
    }
    if (!kept.empty())
      palette = std::move(kept);

    lloydRefine(palette, colors, 4);

    // Merge near-identical palette entries (e.g. slight gradient/JPEG bands
    // that look identical in GD) to avoid fragmenting flat regions into many
    // extra contours and triangles.
    if (palette.size() > 1) {
      std::fill(weights.begin(), weights.end(), 0);
      for (auto const &color : colors) {
        int const index = nearestPalette(palette, color.r, color.g, color.b);
        weights[static_cast<size_t>(index)] += color.count;
      }
      bool mergedAny = true;
      while (mergedAny && palette.size() > 1) {
        mergedAny = false;
        double bestDist = 500.0;
        size_t bestA = 0, bestB = 0;
        for (size_t a = 0; a < palette.size(); ++a) {
          for (size_t b = a + 1; b < palette.size(); ++b) {
            double const d = perceptualColorDistSq(
                palette[a].r, palette[a].g, palette[a].b, palette[b].r,
                palette[b].g, palette[b].b);
            if (d < bestDist) {
              bestDist = d;
              bestA = a;
              bestB = b;
              mergedAny = true;
            }
          }
        }
        if (mergedAny) {
          std::uint64_t const wa = std::max<std::uint64_t>(1, weights[bestA]);
          std::uint64_t const wb = std::max<std::uint64_t>(1, weights[bestB]);
          std::uint64_t const wt = wa + wb;
          palette[bestA] = {
              static_cast<std::uint8_t>(
                  (palette[bestA].r * wa + palette[bestB].r * wb) / wt),
              static_cast<std::uint8_t>(
                  (palette[bestA].g * wa + palette[bestB].g * wb) / wt),
              static_cast<std::uint8_t>(
                  (palette[bestA].b * wa + palette[bestB].b * wb) / wt)};
          weights[bestA] = weights[bestA] + weights[bestB];
          palette.erase(palette.begin() + static_cast<std::ptrdiff_t>(bestB));
          weights.erase(weights.begin() + static_cast<std::ptrdiff_t>(bestB));
        }
      }
    }
  }

  return palette;
}

int nearestPalette(std::vector<Rgb8> const &palette, std::uint8_t r,
                   std::uint8_t g, std::uint8_t b) {
  int bestIndex = 0;
  double bestDistance = std::numeric_limits<double>::max();
  for (size_t p = 0; p < palette.size(); ++p) {
    double const distance = perceptualColorDistSq(
        r, g, b, palette[p].r, palette[p].g, palette[p].b);
    if (distance < bestDistance) {
      bestDistance = distance;
      bestIndex = static_cast<int>(p);
    }
  }
  return bestIndex;
}

// Reassigns tiny low-contrast islands (JPEG noise, anti-aliasing crumbs) to
// the dominant neighbouring colour while preserving high-contrast small details.
void removeSpeckles(std::vector<int> &labels, std::vector<Rgb8> const &palette,
                    int width, int height, int labelCount, int minArea) {
  std::vector<int> component(static_cast<size_t>(width) * height, -1);
  std::vector<int> stack;
  std::vector<int> pixels;
  std::vector<int> neighbourCounts(static_cast<size_t>(std::max(labelCount, 1)),
                                   0);

  int nextComponent = 0;
  constexpr int dx[4] = {1, -1, 0, 0};
  constexpr int dy[4] = {0, 0, 1, -1};
  constexpr int ndx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
  constexpr int ndy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      size_t const start = static_cast<size_t>(y) * width + x;
      if (labels[start] < 0 || component[start] >= 0)
        continue;

      int const label = labels[start];
      pixels.clear();
      stack.clear();
      stack.push_back(static_cast<int>(start));
      component[start] = nextComponent;

      while (!stack.empty()) {
        int const index = stack.back();
        stack.pop_back();
        pixels.push_back(index);
        int const cx = index % width;
        int const cy = index / width;
        for (int d = 0; d < 4; ++d) {
          int const nx = cx + dx[d];
          int const ny = cy + dy[d];
          if (nx < 0 || ny < 0 || nx >= width || ny >= height)
            continue;
          size_t const n = static_cast<size_t>(ny) * width + nx;
          if (labels[n] != label || component[n] >= 0)
            continue;
          component[n] = nextComponent;
          stack.push_back(static_cast<int>(n));
        }
      }

      if (static_cast<int>(pixels.size()) < minArea) {
        std::fill(neighbourCounts.begin(), neighbourCounts.end(), 0);
        for (int index : pixels) {
          int const cx = index % width;
          int const cy = index / width;
          for (int d = 0; d < 8; ++d) {
            int const nx = cx + ndx[d];
            int const ny = cy + ndy[d];
            if (nx < 0 || ny < 0 || nx >= width || ny >= height)
              continue;
            size_t const n = static_cast<size_t>(ny) * width + nx;
            if (labels[n] >= 0 && labels[n] != label)
              ++neighbourCounts[static_cast<size_t>(labels[n])];
          }
        }
        int bestLabel = -1;
        int bestCount = 0;
        for (size_t p = 0; p < neighbourCounts.size(); ++p) {
          if (neighbourCounts[p] > bestCount) {
            bestCount = neighbourCounts[p];
            bestLabel = static_cast<int>(p);
          }
        }
        if (bestLabel >= 0) {
          bool merge = false;
          if (label < static_cast<int>(palette.size()) &&
              bestLabel < static_cast<int>(palette.size())) {
            auto const &c1 = palette[static_cast<size_t>(label)];
            auto const &c2 = palette[static_cast<size_t>(bestLabel)];
            double const distSq =
                perceptualColorDistSq(c1.r, c1.g, c1.b, c2.r, c2.g, c2.b);
            double const maxDistSq = (pixels.size() <= 3) ? 32000.0 : 6000.0;
            if (distSq < maxDistSq) {
              merge = true;
            }
          }
          if (merge) {
            for (int index : pixels)
              labels[static_cast<size_t>(index)] = bestLabel;
          }
        }
      }

      ++nextComponent;
    }
  }
}


// ---------------------------------------------------------------------------
// Component analysis: lets round blobs become circle objects and thin ink
// become stroked polylines instead of forcing everything through the contour
// triangulator.
// ---------------------------------------------------------------------------

struct ComponentStats {
  std::vector<int> pixels;
  std::vector<int> boundary;
  int minX = 0;
  int minY = 0;
  int maxX = 0;
  int maxY = 0;
  double area = 0.0;
  double perimeter = 0.0;
  double centerX = 0.0;
  double centerY = 0.0;
  double varX = 0.0;
  double varY = 0.0;
  double covXY = 0.0;
  double thickness = 0.0;
};

std::vector<ComponentStats> analyzeComponents(Mask const &mask) {
  int const width = mask.width;
  int const height = mask.height;
  std::vector<char> seen(static_cast<size_t>(width) * height, 0);
  std::vector<int> stack;
  std::vector<ComponentStats> components;

  constexpr int dx[4] = {1, -1, 0, 0};
  constexpr int dy[4] = {0, 0, 1, -1};

  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      size_t const start = static_cast<size_t>(y) * width + x;
      if (!mask.bits[start] || seen[start])
        continue;

      ComponentStats comp;
      comp.minX = comp.maxX = x;
      comp.minY = comp.maxY = y;
      stack.clear();
      stack.push_back(static_cast<int>(start));
      seen[start] = 1;

      while (!stack.empty()) {
        int const index = stack.back();
        stack.pop_back();
        comp.pixels.push_back(index);

        int const px = index % width;
        int const py = index / width;
        comp.minX = std::min(comp.minX, px);
        comp.maxX = std::max(comp.maxX, px);
        comp.minY = std::min(comp.minY, py);
        comp.maxY = std::max(comp.maxY, py);

        bool onBoundary = false;
        for (int d = 0; d < 4; ++d) {
          int const nx = px + dx[d];
          int const ny = py + dy[d];
          if (nx < 0 || ny < 0 || nx >= width || ny >= height) {
            comp.perimeter += 1.0;
            onBoundary = true;
            continue;
          }
          size_t const neighbour = static_cast<size_t>(ny) * width + nx;
          if (!mask.bits[neighbour]) {
            comp.perimeter += 1.0;
            onBoundary = true;
            continue;
          }
          if (!seen[neighbour]) {
            seen[neighbour] = 1;
            stack.push_back(static_cast<int>(neighbour));
          }
        }
        if (onBoundary)
          comp.boundary.push_back(index);
      }

      comp.area = static_cast<double>(comp.pixels.size());
      double sumX = 0.0;
      double sumY = 0.0;
      for (int index : comp.pixels) {
        sumX += static_cast<double>(index % width) + 0.5;
        sumY += static_cast<double>(index / width) + 0.5;
      }
      comp.centerX = sumX / comp.area;
      comp.centerY = sumY / comp.area;

      double varX = 0.0;
      double varY = 0.0;
      double covXY = 0.0;
      for (int index : comp.pixels) {
        double const dx2 = static_cast<double>(index % width) + 0.5 - comp.centerX;
        double const dy2 = static_cast<double>(index / width) + 0.5 - comp.centerY;
        varX += dx2 * dx2;
        varY += dy2 * dy2;
        covXY += dx2 * dy2;
      }
      comp.varX = varX / comp.area;
      comp.varY = varY / comp.area;
      comp.covXY = covXY / comp.area;
      comp.thickness =
          comp.perimeter > 0.0 ? 2.0 * comp.area / comp.perimeter : 0.0;

      components.push_back(std::move(comp));
    }
  }

  return components;
}

bool isThinComponent(ComponentStats const &comp, double maxThickness) {
  int const boxWidth = comp.maxX - comp.minX + 1;
  int const boxHeight = comp.maxY - comp.minY + 1;
  // Only genuine thin lines (not large porous regions like hair) become
  // stroked polylines.
  return comp.area >= 20.0 && comp.area <= 250.0 && comp.thickness > 0.0 &&
         comp.thickness <= maxThickness && std::max(boxWidth, boxHeight) >= 14;
}

// A component is "round" when its boundary follows the ellipse described by
// its own second moments. A square's corners make its boundary radius swing by
// ~1.4x, an ellipse stays close to 1.
bool isRoundComponent(ComponentStats const &comp, int width, double &outRadius) {
  if (comp.area < 16.0 || comp.boundary.size() < 8)
    return false;

  double const trace = comp.varX + comp.varY;
  double const discriminant = std::sqrt(std::max(
      0.0, (comp.varX - comp.varY) * (comp.varX - comp.varY) +
               4.0 * comp.covXY * comp.covXY));
  double const major = (trace + discriminant) * 0.5;
  double const minor = (trace - discriminant) * 0.5;
  if (major <= 1e-6 || minor <= 1e-6)
    return false;

  double const a = 2.0 * std::sqrt(major);
  double const b = 2.0 * std::sqrt(minor);
  if (a / b > 1.12)
    return false;

  double const ellipseArea = kPi * a * b;
  if (std::abs(ellipseArea - comp.area) > 0.14 * ellipseArea)
    return false;

  double const angle = 0.5 * std::atan2(2.0 * comp.covXY, comp.varX - comp.varY);
  double const cosine = std::cos(angle);
  double const sine = std::sin(angle);

  double minRadius = 1e9;
  double maxRadius = 0.0;
  for (int index : comp.boundary) {
    double const dx = static_cast<double>(index % width) + 0.5 - comp.centerX;
    double const dy = static_cast<double>(index / width) + 0.5 - comp.centerY;
    double const u = (dx * cosine + dy * sine) / a;
    double const v = (-dx * sine + dy * cosine) / b;
    double const radius = std::sqrt(u * u + v * v);
    minRadius = std::min(minRadius, radius);
    maxRadius = std::max(maxRadius, radius);
  }

  if (minRadius <= 1e-6 || maxRadius / minRadius > 1.12)
    return false;

  outRadius = std::sqrt(comp.area / kPi) + 0.25;
  return true;
}

// Zhang-Suen skeletonization: reduces a thin inked line to a 1-pixel centreline
// so it can be baked as a smooth stroked polyline.
Mask thinSkeleton(Mask const &input) {
  Mask skel = input;
  int const w = skel.width;
  int const h = skel.height;
  if (w < 3 || h < 3)
    return skel;

  std::vector<std::uint8_t> marker(static_cast<size_t>(w) * h, 0);
  bool changed = true;
  int maxIters = 12;

  while (changed && maxIters-- > 0) {
    changed = false;
    for (int step = 0; step < 2; ++step) {
      std::fill(marker.begin(), marker.end(), 0);
      for (int y = 1; y < h - 1; ++y) {
        for (int x = 1; x < w - 1; ++x) {
          size_t const idx = static_cast<size_t>(y) * w + x;
          if (!skel.bits[idx])
            continue;

          int const p2 = skel.at(x, y - 1);
          int const p3 = skel.at(x + 1, y - 1);
          int const p4 = skel.at(x + 1, y);
          int const p5 = skel.at(x + 1, y + 1);
          int const p6 = skel.at(x, y + 1);
          int const p7 = skel.at(x - 1, y + 1);
          int const p8 = skel.at(x - 1, y);
          int const p9 = skel.at(x - 1, y - 1);

          int const B = p2 + p3 + p4 + p5 + p6 + p7 + p8 + p9;
          if (B < 2 || B > 6)
            continue;

          int const A = (p2 == 0 && p3 == 1) + (p3 == 0 && p4 == 1) +
                        (p4 == 0 && p5 == 1) + (p5 == 0 && p6 == 1) +
                        (p6 == 0 && p7 == 1) + (p7 == 0 && p8 == 1) +
                        (p8 == 0 && p9 == 1) + (p9 == 0 && p2 == 1);
          if (A != 1)
            continue;

          if (step == 0) {
            if (p2 * p4 * p6 != 0)
              continue;
            if (p4 * p6 * p8 != 0)
              continue;
          } else {
            if (p2 * p4 * p8 != 0)
              continue;
            if (p2 * p6 * p8 != 0)
              continue;
          }

          marker[idx] = 1;
          changed = true;
        }
      }
      for (size_t i = 0; i < marker.size(); ++i) {
        if (marker[i])
          skel.bits[i] = 0;
      }
    }
  }

  return skel;
}

std::vector<std::vector<Vec2>>
traceSkeletonPolylines(Mask const &rawMask, double simplifyTolerance) {
  Mask const mask = thinSkeleton(rawMask);
  int const w = mask.width;
  int const h = mask.height;
  std::vector<std::uint8_t> visited(static_cast<size_t>(w) * h, 0);
  std::vector<std::vector<Vec2>> polylines;

  constexpr int dx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
  constexpr int dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

  auto degree = [&](int x, int y) {
    int count = 0;
    for (int d = 0; d < 8; ++d) {
      if (mask.at(x + dx[d], y + dy[d]))
        ++count;
    }
    return count;
  };

  auto traceFrom = [&](int startX, int startY) {
    std::vector<Vec2> chain;
    int cx = startX;
    int cy = startY;
    int prevDir = -1;

    while (true) {
      size_t const idx = static_cast<size_t>(cy) * w + cx;
      visited[idx] = 1;
      chain.push_back({cx + 0.5, cy + 0.5});

      int bestDir = -1;
      int bestScore = -1000;
      for (int d = 0; d < 8; ++d) {
        int const nx = cx + dx[d];
        int const ny = cy + dy[d];
        if (!mask.at(nx, ny))
          continue;
        size_t const nIdx = static_cast<size_t>(ny) * w + nx;
        if (visited[nIdx])
          continue;

        int score = (d % 2 == 0) ? 10 : 6;
        if (prevDir >= 0) {
          int diff = std::abs(d - prevDir);
          if (diff > 4)
            diff = 8 - diff;
          score -= diff * 7;
        }
        if (score > bestScore) {
          bestScore = score;
          bestDir = d;
        }
      }

      if (bestDir < 0) {
        if (chain.size() >= 4 &&
            chain.front().distanceTo(chain.back()) <= 1.8) {
          chain.push_back(chain.front());
        }
        break;
      }

      cx += dx[bestDir];
      cy += dy[bestDir];
      prevDir = bestDir;
    }

    if (chain.size() >= 3) {
      auto simplified =
          simplifyOpen(chain, std::max(1.0, simplifyTolerance * 0.9));
      if (simplified.size() >= 2)
        polylines.push_back(std::move(simplified));
    }
  };

  for (int pass = 0; pass < 2; ++pass) {
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        size_t const idx = static_cast<size_t>(y) * w + x;
        if (!mask.bits[idx] || visited[idx])
          continue;
        if (pass == 0) {
          int const deg = degree(x, y);
          if (deg != 1 && deg < 3)
            continue;
        }
        traceFrom(x, y);
      }
    }
  }

  return polylines;
}


struct QuantizedImage {
  Mask foreground;
  std::vector<Rgb8> palette;
  std::vector<int> labels;
  bool hasForeground = false;
};

bool quantizeImage(Image const &image, VectorizeOptions const &options,
                   QuantizedImage &out, std::string &error) {
  out.foreground = buildMask(image, options);
  for (auto bit : out.foreground.bits) {
    if (bit) {
      out.hasForeground = true;
      break;
    }
  }
  if (!out.hasForeground)
    return true;
  if (!options.preserveColors)
    return true;

  size_t const pixelCount = static_cast<size_t>(image.width) * image.height;
  Image workingStorage;
  Image const *source = &image;
  if (options.removeBackground) {
    workingStorage = image;
    decontaminateEdgeColors(workingStorage, out.foreground);
    source = &workingStorage;
  }

  std::unordered_map<std::uint32_t, ColorCount> histogram;
  histogram.reserve(pixelCount / 4 + 1);
  for (size_t i = 0; i < pixelCount; ++i) {
    if (!out.foreground.bits[i])
      continue;
    size_t const idx = i * 4;
    std::uint32_t const key =
        (static_cast<std::uint32_t>(source->rgba[idx + 0]) << 16) |
        (static_cast<std::uint32_t>(source->rgba[idx + 1]) << 8) |
        static_cast<std::uint32_t>(source->rgba[idx + 2]);
    auto &entry = histogram[key];
    entry.r = source->rgba[idx + 0];
    entry.g = source->rgba[idx + 1];
    entry.b = source->rgba[idx + 2];
    entry.count += 1;
  }

  std::vector<ColorCount> colors;
  colors.reserve(histogram.size());
  for (auto const &[key, entry] : histogram) {
    (void)key;
    colors.push_back(entry);
  }

  out.palette =
      buildPalette(std::move(colors), std::clamp(options.maxColors, 1, 64));
  if (out.palette.empty()) {
    error = "No usable colours were found in that frame.";
    return false;
  }

  out.labels.assign(pixelCount, -1);
  for (size_t i = 0; i < pixelCount; ++i) {
    if (!out.foreground.bits[i])
      continue;
    size_t const idx = i * 4;
    out.labels[i] = nearestPalette(out.palette, source->rgba[idx + 0],
                                   source->rgba[idx + 1], source->rgba[idx + 2]);
  }

  int const minSpeckle = std::max(6, static_cast<int>(pixelCount / 8000));
  removeSpeckles(out.labels, out.palette, image.width, image.height,
                 static_cast<int>(out.palette.size()), minSpeckle);
  return true;
}

Vec2 interiorPointOf(std::vector<Vec2> const &poly) {
  if (poly.size() < 3)
    return poly.empty() ? Vec2{} : poly.front();
  double const sa = signedArea(poly);
  double const orient = sa >= 0.0 ? 1.0 : -1.0;
  size_t const n = poly.size();
  // Try edges from longest to shortest, nudging the midpoint slightly inward
  // so shared corner vertices between touching loops never confuse
  // pointInPolygon.
  size_t bestEdge = 0;
  double bestLenSq = -1.0;
  for (size_t i = 0; i < n; ++i) {
    double const lenSq = (poly[(i + 1) % n] - poly[i]).lengthSq();
    if (lenSq > bestLenSq) {
      bestLenSq = lenSq;
      bestEdge = i;
    }
  }
  for (size_t offset = 0; offset < n; ++offset) {
    size_t const i = (bestEdge + offset) % n;
    Vec2 const &a = poly[i];
    Vec2 const &b = poly[(i + 1) % n];
    Vec2 const edge = b - a;
    double const len = edge.length();
    if (len < 1e-6)
      continue;
    Vec2 const inward{-edge.y / len * orient, edge.x / len * orient};
    double const step = std::min(0.05, len * 0.1);
    Vec2 const candidate = (a + b) * 0.5 + inward * step;
    if (pointInPolygon(candidate, poly))
      return candidate;
  }
  return poly.front();
}

struct EmptyGrid {
  int width = 0;
  int height = 0;
  std::vector<int> prefix;

  static EmptyGrid build(std::vector<int> const &labels, int w, int h) {
    EmptyGrid g;
    g.width = w;
    g.height = h;
    g.prefix.assign(static_cast<size_t>(w + 1) * (h + 1), 0);
    for (int y = 0; y < h; ++y) {
      int rowSum = 0;
      for (int x = 0; x < w; ++x) {
        if (labels[static_cast<size_t>(y) * w + x] < 0)
          ++rowSum;
        g.prefix[static_cast<size_t>(y + 1) * (w + 1) + (x + 1)] =
            g.prefix[static_cast<size_t>(y) * (w + 1) + (x + 1)] + rowSum;
      }
    }
    return g;
  }

  bool hasEmptyInBounds(Bounds const &b) const {
    if (prefix.empty())
      return true;
    int const x0 = std::clamp(static_cast<int>(std::floor(b.minX)), 0, width);
    int const y0 = std::clamp(static_cast<int>(std::floor(b.minY)), 0, height);
    int const x1 = std::clamp(static_cast<int>(std::ceil(b.maxX)), 0, width);
    int const y1 = std::clamp(static_cast<int>(std::ceil(b.maxY)), 0, height);
    if (x1 <= x0 || y1 <= y0)
      return false;
    int const sum =
        prefix[static_cast<size_t>(y1) * (width + 1) + x1] -
        prefix[static_cast<size_t>(y0) * (width + 1) + x1] -
        prefix[static_cast<size_t>(y1) * (width + 1) + x0] +
        prefix[static_cast<size_t>(y0) * (width + 1) + x0];
    return sum > 0;
  }
};

bool loopsToPolygons(std::vector<std::vector<Vec2>> rawLoops,
                     VectorizeOptions const &options, HSVColor const &hsv,
                     bool alreadySimplified, int &totalPoints,
                     std::vector<Polygon> &outPolygons,
                     EmptyGrid const *emptyGrid = nullptr) {
  if (rawLoops.empty())
    return true;

  struct Loop {
    std::vector<Vec2> points;
    Vec2 probe;
    Bounds bounds;
    double area = 0.0;
    int depth = 0;
  };

  std::vector<Loop> loops;
  loops.reserve(rawLoops.size());

  for (auto &raw : rawLoops) {
    Bounds const rawBounds = boundsOf(raw);
    double const rawSpan = std::hypot(rawBounds.maxX - rawBounds.minX,
                                      rawBounds.maxY - rawBounds.minY);
    double const baseEps = std::max(options.simplifyTolerance, options.simplifyFloor);
    double const localEps = std::min(baseEps, rawSpan * 0.22);
    auto simplified =
        alreadySimplified
            ? removeCollinear(std::move(raw))
            : simplifyClosed(std::move(raw), localEps);
    if (simplified.size() < 3)
      continue;

    double const area = std::abs(signedArea(simplified));
    if (area < 0.15)
      continue;

    totalPoints += static_cast<int>(simplified.size());
    if (totalPoints > options.maxPoints) {
      return false;
    }

    Loop loop;
    loop.bounds = boundsOf(simplified);
    loop.probe = interiorPointOf(simplified);
    loop.points = std::move(simplified);
    loop.area = area;
    loops.push_back(std::move(loop));
  }

  if (loops.empty())
    return true;

  for (size_t i = 0; i < loops.size(); ++i) {
    int depth = 0;
    for (size_t j = 0; j < loops.size(); ++j) {
      if (i == j || loops[j].area <= loops[i].area)
        continue;
      if (loops[j].bounds.contains(loops[i].probe) &&
          pointInPolygon(loops[i].probe, loops[j].points)) {
        ++depth;
      }
    }
    loops[i].depth = depth;
  }

  size_t const baseIndex = outPolygons.size();
  std::vector<int> outerForLoop(loops.size(), -1);
  for (size_t i = 0; i < loops.size(); ++i) {
    if (loops[i].depth % 2 != 0)
      continue;
    Polygon polygon;
    polygon.outer = loops[i].points;
    polygon.hsv = hsv;
    outerForLoop[i] = static_cast<int>(outPolygons.size());
    outPolygons.push_back(std::move(polygon));
  }

  for (size_t i = 0; i < loops.size(); ++i) {
    if (loops[i].depth % 2 == 0)
      continue;

    int bestOuter = -1;
    double bestArea = std::numeric_limits<double>::max();
    for (size_t j = 0; j < loops.size(); ++j) {
      if (loops[j].depth % 2 != 0 || outerForLoop[j] < 0)
        continue;
      if (loops[j].area <= loops[i].area)
        continue;
      if (!loops[j].bounds.contains(loops[i].probe))
        continue;
      if (!pointInPolygon(loops[i].probe, loops[j].points))
        continue;

      if (loops[j].area < bestArea) {
        bestArea = loops[j].area;
        bestOuter = outerForLoop[j];
      }
    }

    if (bestOuter >= 0 && static_cast<size_t>(bestOuter) >= baseIndex) {
      // If the hole's bounding box contains no empty/transparent pixels,
      // smaller foreground polygons drawn after this outer polygon will
      // completely cover it, so omitting the hole saves many bridge triangles.
      if (!emptyGrid || emptyGrid->hasEmptyInBounds(loops[i].bounds)) {
        outPolygons[bestOuter].holes.push_back(loops[i].points);
      }
    }
  }

  return true;
}

bool maskToPolygons(Mask const &mask, VectorizeOptions const &options,
                    HSVColor const &hsv, int &totalPoints,
                    std::vector<Polygon> &outPolygons) {
  return loopsToPolygons(traceLoops(mask, options), options, hsv, false,
                         totalPoints, outPolygons);
}

// Topologically consistent multi-label vectorization.
// Every shared boundary arc between two labels (A, B) is simplified once and
// reused in opposite directions by both A and B, guaranteeing watertight
// polygons with zero geometric gaps or overlaps between adjacent colours.
bool labelsToPolygons(std::vector<int> const &labels, int width, int height,
                      std::vector<HSVColor> const &paletteHsv,
                      VectorizeOptions const &options, int &totalPoints,
                      std::vector<Polygon> &outPolygons) {
  auto labelAt = [&](int x, int y) -> int {
    if (x < 0 || y < 0 || x >= width || y >= height)
      return -1;
    return labels[static_cast<size_t>(y) * width + x];
  };

  struct UnitEdge {
    int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    int rightLabel = -1;
    int leftLabel = -1;
    std::uint64_t u = 0, v = 0;
    int dir = 0; // 0: +x, 1: +y, 2: -x, 3: -y
  };

  std::vector<UnitEdge> edges;
  edges.reserve(static_cast<size_t>(width) * height / 2);

  for (int y = 0; y <= height; ++y) {
    for (int x = 0; x < width; ++x) {
      int const up = labelAt(x, y - 1);
      int const down = labelAt(x, y);
      if (up == down)
        continue;
      UnitEdge e;
      if (down > up) {
        e = {x, y, x + 1, y, down, up, vertexKey(x, y), vertexKey(x + 1, y), 0};
      } else {
        e = {x + 1, y, x, y, up, down, vertexKey(x + 1, y), vertexKey(x, y), 2};
      }
      edges.push_back(e);
    }
  }

  for (int y = 0; y < height; ++y) {
    for (int x = 0; x <= width; ++x) {
      int const left = labelAt(x - 1, y);
      int const right = labelAt(x, y);
      if (left == right)
        continue;
      UnitEdge e;
      if (left > right) {
        e = {x, y, x, y + 1, left, right, vertexKey(x, y), vertexKey(x, y + 1), 1};
      } else {
        e = {x, y + 1, x, y, right, left, vertexKey(x, y + 1), vertexKey(x, y), 3};
      }
      edges.push_back(e);
    }
  }

  if (edges.empty())
    return true;

  std::unordered_map<std::uint64_t, std::vector<int>> adj;
  adj.reserve(edges.size());
  for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
    adj[edges[i].u].push_back(i);
    adj[edges[i].v].push_back(i);
  }

  struct Arc {
    int rightLabel = -1;
    int leftLabel = -1;
    std::uint64_t startV = 0;
    std::uint64_t endV = 0;
    int startDir = 0;
    int endDir = 0;
    bool closed = false;
    std::vector<Vec2> points;
  };

  std::vector<char> usedEdge(edges.size(), 0);
  std::vector<Arc> arcs;
  arcs.reserve(edges.size() / 4 + 16);

  auto walkArc = [&](std::uint64_t startV, int firstEdge, bool closedPass) {
    Arc arc;
    arc.startV = startV;

    auto const &fe = edges[firstEdge];
    bool forward = (fe.u == startV);
    arc.rightLabel = forward ? fe.rightLabel : fe.leftLabel;
    arc.leftLabel = forward ? fe.leftLabel : fe.rightLabel;
    arc.startDir = forward ? fe.dir : ((fe.dir + 2) & 3);

    int x0 = forward ? fe.x1 : fe.x2;
    int y0 = forward ? fe.y1 : fe.y2;
    arc.points.emplace_back(static_cast<double>(x0), static_cast<double>(y0));

    int curEdge = firstEdge;
    std::uint64_t curV = startV;

    while (true) {
      usedEdge[curEdge] = 1;
      auto const &e = edges[curEdge];
      bool const fwd = (e.u == curV);
      int const nx = fwd ? e.x2 : e.x1;
      int const ny = fwd ? e.y2 : e.y1;
      int const ndir = fwd ? e.dir : ((e.dir + 2) & 3);
      std::uint64_t const nextV = fwd ? e.v : e.u;

      arc.endDir = ndir;
      arc.endV = nextV;

      if (nextV == startV) {
        if (closedPass)
          arc.closed = true;
        else
          arc.points.emplace_back(static_cast<double>(nx),
                                  static_cast<double>(ny));
        break;
      }

      arc.points.emplace_back(static_cast<double>(nx), static_cast<double>(ny));

      auto const &inc = adj[nextV];
      if (inc.size() != 2)
        break;

      int const otherEdge = (inc[0] == curEdge) ? inc[1] : inc[0];
      if (usedEdge[otherEdge])
        break;

      curEdge = otherEdge;
      curV = nextV;
    }

    double const eps = std::max(options.simplifyTolerance, options.simplifyFloor);
    Bounds const arcBounds = boundsOf(arc.points);
    double const arcSpan = std::hypot(arcBounds.maxX - arcBounds.minX,
                                      arcBounds.maxY - arcBounds.minY);
    double const localEps = std::min(eps, arcSpan * 0.22);
    if (arc.closed) {
      arc.points = simplifyClosed(std::move(arc.points), localEps);
    } else {
      arc.points = simplifyOpen(arc.points, localEps);
    }
    arcs.push_back(std::move(arc));
  };

  for (auto const &[v, inc] : adj) {
    if (inc.size() == 2)
      continue;
    for (int edgeIdx : inc) {
      if (!usedEdge[edgeIdx])
        walkArc(v, edgeIdx, false);
    }
  }

  for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
    if (!usedEdge[i])
      walkArc(edges[i].u, i, true);
  }

  struct HalfArc {
    std::uint64_t from = 0;
    std::uint64_t to = 0;
    int outDir = 0;
    int inDir = 0;
    std::vector<Vec2> const *points = nullptr;
    bool reversed = false;
  };

  constexpr double dirAngle[4] = {0.0, kPi * 0.5, kPi, -kPi * 0.5};

  size_t const numLabels = paletteHsv.size();
  std::vector<std::vector<HalfArc>> labelHalfArcs(numLabels);
  std::vector<std::vector<std::vector<Vec2>>> labelClosedLoops(numLabels);

  for (auto const &arc : arcs) {
    if (arc.closed) {
      if (arc.points.size() < 3)
        continue;
      if (arc.rightLabel >= 0 &&
          arc.rightLabel < static_cast<int>(numLabels)) {
        labelClosedLoops[static_cast<size_t>(arc.rightLabel)].push_back(
            arc.points);
      }
      if (arc.leftLabel >= 0 && arc.leftLabel < static_cast<int>(numLabels)) {
        std::vector<Vec2> rev(arc.points.rbegin(), arc.points.rend());
        labelClosedLoops[static_cast<size_t>(arc.leftLabel)].push_back(
            std::move(rev));
      }
      continue;
    }

    if (arc.points.size() < 2)
      continue;
    if (arc.rightLabel >= 0 && arc.rightLabel < static_cast<int>(numLabels)) {
      labelHalfArcs[static_cast<size_t>(arc.rightLabel)].push_back(
          {arc.startV, arc.endV, arc.startDir, arc.endDir, &arc.points, false});
    }
    if (arc.leftLabel >= 0 && arc.leftLabel < static_cast<int>(numLabels)) {
      labelHalfArcs[static_cast<size_t>(arc.leftLabel)].push_back(
          {arc.endV, arc.startV, (arc.endDir + 2) & 3, (arc.startDir + 2) & 3,
           &arc.points, true});
    }
  }

  EmptyGrid const emptyGrid = EmptyGrid::build(labels, width, height);

  for (size_t p = 0; p < numLabels; ++p) {
    auto &rawLoops = labelClosedLoops[p];
    auto const &halfArcs = labelHalfArcs[p];
    if (!halfArcs.empty()) {
      std::unordered_map<std::uint64_t, std::vector<int>> outgoing;
      outgoing.reserve(halfArcs.size());
      for (int i = 0; i < static_cast<int>(halfArcs.size()); ++i)
        outgoing[halfArcs[i].from].push_back(i);

      std::vector<char> used(halfArcs.size(), 0);
      for (int start = 0; start < static_cast<int>(halfArcs.size()); ++start) {
        if (used[start])
          continue;

        std::vector<Vec2> loop;
        std::vector<int> walk;
        int cur = start;
        std::uint64_t const startV = halfArcs[start].from;
        bool closed = false;
        size_t guard = 0;

        while (guard++ <= halfArcs.size() + 1) {
          if (used[cur])
            break;
          used[cur] = 1;
          walk.push_back(cur);

          auto const &ha = halfArcs[cur];
          auto const &pts = *ha.points;
          if (!ha.reversed) {
            for (size_t k = 0; k + 1 < pts.size(); ++k)
              loop.push_back(pts[k]);
          } else {
            for (size_t k = pts.size() - 1; k > 0; --k)
              loop.push_back(pts[k]);
          }

          if (ha.to == startV) {
            closed = true;
            break;
          }

          auto it = outgoing.find(ha.to);
          if (it == outgoing.end())
            break;

          double const inAng = dirAngle[ha.inDir];
          int best = -1;
          double bestTurn = -std::numeric_limits<double>::max();
          for (int cand : it->second) {
            if (used[cand])
              continue;
            double turn = dirAngle[halfArcs[cand].outDir] - inAng;
            while (turn <= -kPi)
              turn += kPi * 2.0;
            while (turn > kPi)
              turn -= kPi * 2.0;
            if (turn > bestTurn) {
              bestTurn = turn;
              best = cand;
            }
          }
          if (best < 0)
            break;
          cur = best;
        }

        if (closed && loop.size() >= 3) {
          if (static_cast<int>(rawLoops.size()) < options.maxLoops)
            rawLoops.push_back(std::move(loop));
        } else {
          for (int idx : walk)
            used[idx] = 0;
        }
      }
    }

    if (!rawLoops.empty()) {
      if (!loopsToPolygons(std::move(rawLoops), options, paletteHsv[p], true,
                           totalPoints, outPolygons, &emptyGrid)) {
        return false;
      }
    }
  }

  return true;
}

} // namespace


// ---------------------------------------------------------------------------
// Baking primitives
// ---------------------------------------------------------------------------

void offsetPrimitive(FillPrim &prim, double distance) {
  if (std::abs(distance) < 1e-12 || prim.count < 3)
    return;

  int const n = prim.count;

  double area2 = 0.0;
  for (int i = 0; i < n; ++i)
    area2 += prim.points[i].cross(prim.points[(i + 1) % n]);
  // Do not reorder the corners: the triangle baker is sensitive to their order.
  // Flip the outward normal for clockwise primitives instead.
  double const orientation = area2 < 0.0 ? -1.0 : 1.0;

  // Offset every edge along its own normal. Moving the corners radially away
  // from the centroid barely widens long thin triangles, so their shared edges
  // would still let the editor background through the sprite seam.
  Vec2 offsets[4];
  Vec2 directions[4];
  for (int i = 0; i < n; ++i) {
    Vec2 const edge = prim.points[(i + 1) % n] - prim.points[i];
    double const length = edge.length();
    if (length < 1e-9) {
      offsets[i] = {0.0, 0.0};
      directions[i] = {0.0, 0.0};
      continue;
    }
    Vec2 const normal{edge.y / length * orientation,
                      -edge.x / length * orientation};
    offsets[i] = normal * distance;
    directions[i] = edge;
  }

  Vec2 grown[4];
  for (int i = 0; i < n; ++i) {
    int const previous = (i + n - 1) % n;
    Vec2 const a0 = prim.points[previous] + offsets[previous];
    Vec2 const b0 = prim.points[i] + offsets[i];

    double const denominator = directions[previous].cross(directions[i]);
    Vec2 candidate;
    if (std::abs(denominator) < 1e-9) {
      candidate = prim.points[i] + offsets[i];
    } else {
      double const t = (b0 - a0).cross(directions[i]) / denominator;
      candidate = a0 + directions[previous] * t;
    }

    // Clamp miters on sharp corners so a sliver cannot shoot a spike across the
    // image while still covering acute corners cleanly.
    Vec2 const delta = candidate - prim.points[i];
    double const length = delta.length();
    double const maxMiter = std::abs(distance) * 6.0;
    if (length > maxMiter)
      candidate = prim.points[i] + delta * (maxMiter / length);

    grown[i] = candidate;
  }

  for (int i = 0; i < n; ++i)
    prim.points[i] = grown[i];
}

std::vector<FillPrim> buildFillPrimitives(Polygon const &polygon,
                                          double inflate, double minArea) {
  std::vector<FillPrim> primitives;
  if (polygon.outer.size() < 3)
    return primitives;

  using EarcutPoint = std::array<double, 2>;
  std::vector<std::vector<EarcutPoint>> rings;
  rings.reserve(1 + polygon.holes.size());

  auto toEarcut = [](std::vector<Vec2> const &ring) {
    std::vector<EarcutPoint> converted;
    converted.reserve(ring.size());
    for (auto const &point : ring)
      converted.push_back({point.x, point.y});
    return converted;
  };

  rings.push_back(toEarcut(polygon.outer));
  for (auto const &hole : polygon.holes) {
    if (hole.size() >= 3)
      rings.push_back(toEarcut(hole));
  }

  auto const indices = mapbox::earcut<std::uint32_t>(rings);
  if (indices.size() < 3)
    return primitives;

  std::vector<EarcutPoint> flat;
  flat.reserve(polygon.outer.size() + 64);
  for (auto const &ring : rings)
    flat.insert(flat.end(), ring.begin(), ring.end());

  struct Tri {
    std::uint32_t i0, i1, i2;
  };
  double const effectiveMinArea = std::max(minArea, 0.18);
  std::vector<Tri> tris;
  tris.reserve(indices.size() / 3);
  for (size_t i = 0; i + 2 < indices.size(); i += 3) {
    Vec2 const a{flat[indices[i + 0]][0], flat[indices[i + 0]][1]};
    Vec2 const b{flat[indices[i + 1]][0], flat[indices[i + 1]][1]};
    Vec2 const c{flat[indices[i + 2]][0], flat[indices[i + 2]][1]};
    double const area = std::abs((b - a).cross(c - a)) * 0.5;
    if (area >= effectiveMinArea)
      tris.push_back({indices[i + 0], indices[i + 1], indices[i + 2]});
  }

  // Only bisect genuinely oversized triangles so normal interior regions stay
  // large and use minimal GD objects.
  constexpr double kMaxTriangleEdge = 120.0;
  std::unordered_map<std::uint64_t, std::uint32_t> midpointCache;
  auto getMidpoint = [&](std::uint32_t u, std::uint32_t v) -> std::uint32_t {
    std::uint64_t const a = std::min(u, v);
    std::uint64_t const b = std::max(u, v);
    std::uint64_t const key = (a << 32) | b;
    auto it = midpointCache.find(key);
    if (it != midpointCache.end())
      return it->second;
    std::uint32_t const idx = static_cast<std::uint32_t>(flat.size());
    flat.push_back({0.5 * (flat[u][0] + flat[v][0]),
                    0.5 * (flat[u][1] + flat[v][1])});
    midpointCache.emplace(key, idx);
    return idx;
  };

  for (int pass = 0; pass < 10; ++pass) {
    bool splitAny = false;
    std::vector<Tri> nextTris;
    nextTris.reserve(tris.size() * 2);

    for (auto const &t : tris) {
      Vec2 const p0{flat[t.i0][0], flat[t.i0][1]};
      Vec2 const p1{flat[t.i1][0], flat[t.i1][1]};
      Vec2 const p2{flat[t.i2][0], flat[t.i2][1]};

      double const d01 = p0.distanceTo(p1);
      double const d12 = p1.distanceTo(p2);
      double const d20 = p2.distanceTo(p0);
      double const maxLen = std::max({d01, d12, d20});

      if (maxLen <= kMaxTriangleEdge) {
        nextTris.push_back(t);
        continue;
      }

      splitAny = true;
      if (d01 >= d12 && d01 >= d20) {
        std::uint32_t const m = getMidpoint(t.i0, t.i1);
        nextTris.push_back({t.i0, m, t.i2});
        nextTris.push_back({m, t.i1, t.i2});
      } else if (d12 >= d01 && d12 >= d20) {
        std::uint32_t const m = getMidpoint(t.i1, t.i2);
        nextTris.push_back({t.i1, m, t.i0});
        nextTris.push_back({m, t.i2, t.i0});
      } else {
        std::uint32_t const m = getMidpoint(t.i2, t.i0);
        nextTris.push_back({t.i2, m, t.i1});
        nextTris.push_back({m, t.i0, t.i1});
      }
    }

    tris = std::move(nextTris);
    if (!splitAny)
      break;
  }

  // Emit every fill piece as a triangle (no square/parallelogram merging),
  // expanded by `effectiveInflate` so neighbouring pieces overlap and hide seams.
  double const effectiveInflate = std::max(inflate, 0.14);
  primitives.reserve(tris.size());
  for (size_t i = 0; i < tris.size(); ++i) {
    FillPrim prim;
    prim.count = 3;
    prim.points[0] = {flat[tris[i].i0][0], flat[tris[i].i0][1]};
    prim.points[1] = {flat[tris[i].i1][0], flat[tris[i].i1][1]};
    prim.points[2] = {flat[tris[i].i2][0], flat[tris[i].i2][1]};
    offsetPrimitive(prim, effectiveInflate);
    primitives.push_back(prim);
  }

  return primitives;
}

Image downscale(Image const &image, int maxDimension) {
  if (image.empty() || maxDimension <= 0)
    return image;

  int const largest = std::max(image.width, image.height);
  if (largest <= maxDimension)
    return image;

  double const factor = static_cast<double>(maxDimension) / largest;
  int const newWidth =
      std::max(1, static_cast<int>(std::lround(image.width * factor)));
  int const newHeight =
      std::max(1, static_cast<int>(std::lround(image.height * factor)));

  Image result;
  result.width = newWidth;
  result.height = newHeight;
  result.rgba.resize(static_cast<size_t>(newWidth) * newHeight * 4);

  for (int y = 0; y < newHeight; ++y) {
    int const y0 =
        static_cast<int>(static_cast<long long>(y) * image.height / newHeight);
    int const y1 =
        std::max(y0 + 1, static_cast<int>(static_cast<long long>(y + 1) *
                                          image.height / newHeight));
    for (int x = 0; x < newWidth; ++x) {
      int const x0 =
          static_cast<int>(static_cast<long long>(x) * image.width / newWidth);
      int const x1 =
          std::max(x0 + 1, static_cast<int>(static_cast<long long>(x + 1) *
                                            image.width / newWidth));

      std::uint64_t alphaSum = 0;
      std::uint64_t redSum = 0;
      std::uint64_t greenSum = 0;
      std::uint64_t blueSum = 0;
      std::uint64_t count = 0;

      for (int sy = y0; sy < y1; ++sy) {
        for (int sx = x0; sx < x1; ++sx) {
          size_t const index = (static_cast<size_t>(sy) * image.width + sx) * 4;
          auto const a = image.rgba[index + 3];
          alphaSum += a;
          redSum += static_cast<std::uint64_t>(image.rgba[index + 0]) * a;
          greenSum += static_cast<std::uint64_t>(image.rgba[index + 1]) * a;
          blueSum += static_cast<std::uint64_t>(image.rgba[index + 2]) * a;
          count += 1;
        }
      }

      size_t const out = (static_cast<size_t>(y) * newWidth + x) * 4;
      if (count == 0 || alphaSum == 0) {
        result.rgba[out + 0] = 0;
        result.rgba[out + 1] = 0;
        result.rgba[out + 2] = 0;
        result.rgba[out + 3] = 0;
      } else {
        result.rgba[out + 0] = static_cast<std::uint8_t>(redSum / alphaSum);
        result.rgba[out + 1] = static_cast<std::uint8_t>(greenSum / alphaSum);
        result.rgba[out + 2] = static_cast<std::uint8_t>(blueSum / alphaSum);
        result.rgba[out + 3] = static_cast<std::uint8_t>(alphaSum / count);
      }
    }
  }

  return result;
}

VectorizeResult vectorize(Image const &image, VectorizeOptions const &options) {
  VectorizeResult result;
  if (image.empty()) {
    result.error = "The frame is empty or could not be decoded.";
    return result;
  }
  if (options.maxLoops <= 0 || options.maxPoints <= 0) {
    result.error = "Invalid polygonizer limits.";
    return result;
  }

  QuantizedImage quantized;
  if (!quantizeImage(image, options, quantized, result.error))
    return result;

  if (!quantized.hasForeground) {
    result.error = "Nothing to trace. Try enabling Invert or lowering the "
                   "alpha threshold.";
    return result;
  }

  int totalPoints = 0;

  if (options.pixelated) {
    int const w = image.width;
    int const h = image.height;
    size_t const pixelCount = static_cast<size_t>(w) * h;
    std::vector<int> grid(pixelCount, -1);
    std::vector<HSVColor> paletteHsv;
    if (options.preserveColors) {
      paletteHsv.resize(quantized.palette.size());
      for (size_t p = 0; p < quantized.palette.size(); ++p) {
        paletteHsv[p] = rgbToGdHsv(quantized.palette[p].r,
                                   quantized.palette[p].g,
                                   quantized.palette[p].b);
      }
      grid = quantized.labels;
    } else {
      paletteHsv.push_back(HSVColor{});
      for (size_t i = 0; i < pixelCount; ++i) {
        if (quantized.foreground.bits[i])
          grid[i] = 0;
      }
    }

    // Greedy 2D rectangle merging keeps every pixel edge crisp while reducing
    // object count significantly compared to individual 1x1 pixel squares.
    std::vector<char> visited(pixelCount, 0);
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        size_t const startIdx = static_cast<size_t>(y) * w + x;
        if (visited[startIdx] || grid[startIdx] < 0)
          continue;
        int const label = grid[startIdx];

        int rw = 1;
        while (x + rw < w) {
          size_t const idx = static_cast<size_t>(y) * w + (x + rw);
          if (visited[idx] || grid[idx] != label)
            break;
          ++rw;
        }

        int rh = 1;
        while (y + rh < h) {
          bool rowMatch = true;
          for (int dx = 0; dx < rw; ++dx) {
            size_t const idx = static_cast<size_t>(y + rh) * w + (x + dx);
            if (visited[idx] || grid[idx] != label) {
              rowMatch = false;
              break;
            }
          }
          if (!rowMatch)
            break;
          ++rh;
        }

        for (int dy = 0; dy < rh; ++dy) {
          for (int dx = 0; dx < rw; ++dx) {
            visited[static_cast<size_t>(y + dy) * w + (x + dx)] = 1;
          }
        }

        Polygon rect;
        rect.hsv = paletteHsv[static_cast<size_t>(label)];
        rect.outer = {
            {static_cast<double>(x), static_cast<double>(y)},
            {static_cast<double>(x + rw), static_cast<double>(y)},
            {static_cast<double>(x + rw), static_cast<double>(y + rh)},
            {static_cast<double>(x), static_cast<double>(y + rh)},
        };
        result.polygons.push_back(std::move(rect));
        totalPoints += 4;
      }
    }
  } else if (!options.preserveColors) {
    if (!maskToPolygons(quantized.foreground, options, HSVColor{}, totalPoints,
                        result.polygons)) {
      result.error = "The frame is too detailed. Increase Simplify or import a "
                     "smaller GIF.";
      return result;
    }
  } else {
    size_t const pixelCount = static_cast<size_t>(image.width) * image.height;
    std::vector<HSVColor> paletteHsv(quantized.palette.size());
    for (size_t p = 0; p < quantized.palette.size(); ++p) {
      paletteHsv[p] = rgbToGdHsv(quantized.palette[p].r,
                                 quantized.palette[p].g,
                                 quantized.palette[p].b);
    }

    std::vector<int> fillLabels = quantized.labels;

    if (!labelsToPolygons(fillLabels, image.width, image.height, paletteHsv,
                          options, totalPoints, result.polygons)) {
      result.error = "The frame is too detailed. Increase Simplify or import "
                     "a smaller image.";
      return result;
    }
  }

  // A hand-drawn style outline around the isolated subject. The silhouette
  // loops are simplified, closed and smoothed so the result reads as one bold
  // black line rather than a pixel staircase.
  if (options.preserveColors && options.outlineSubject &&
      options.isolateSubject) {
    // Morphological opening trims thin protrusions (leftover background twigs
    // and wisps). Closing back up keeps the body's size, so the outline wraps
    // the subject rather than every stray sliver.
    Mask cleaned = quantized.foreground;
    {
      constexpr int kRadius = 2;
      Mask eroded = cleaned;
      for (int y = kRadius; y + kRadius < image.height; ++y) {
        for (int x = kRadius; x + kRadius < image.width; ++x) {
          size_t const index = static_cast<size_t>(y) * image.width + x;
          bool all = true;
          for (int dy = -kRadius; dy <= kRadius && all; ++dy) {
            for (int dx = -kRadius; dx <= kRadius; ++dx) {
              if (!cleaned.bits[static_cast<size_t>(y + dy) * image.width +
                                 (x + dx)]) {
                all = false;
                break;
              }
            }
          }
          eroded.bits[index] = all ? 1 : 0;
        }
      }
      cleaned = eroded;
      for (int y = kRadius; y + kRadius < image.height; ++y) {
        for (int x = kRadius; x + kRadius < image.width; ++x) {
          if (!eroded.bits[static_cast<size_t>(y) * image.width + x])
            continue;
          for (int dy = -kRadius; dy <= kRadius; ++dy) {
            for (int dx = -kRadius; dx <= kRadius; ++dx) {
              cleaned.bits[static_cast<size_t>(y + dy) * image.width + (x + dx)] =
                  1;
            }
          }
        }
      }
    }

    auto const outlines = traceLoops(cleaned, options);
    double const outlineWidth =
        std::clamp(0.006 * std::max(image.width, image.height) + 0.3, 1.5, 5.0);

    // Only the dominant outer loop is outlined. Holes and small loops are left
    // to the fill's own line art, so the outline stays a single clean border
    // instead of a set of thick black rings.
    double largestLoop = 0.0;
    size_t largestIndex = 0;
    for (size_t i = 0; i < outlines.size(); ++i) {
      double const area = std::abs(signedArea(outlines[i]));
      if (area > largestLoop) {
        largestLoop = area;
        largestIndex = i;
      }
    }

    if (!outlines.empty() && largestLoop > 40.0) {
      // A coarse simplification is intentional: it flattens small background
      // bumps (twigs, grass crumbs) that stuck to the cutout silhouette.
      auto simplified = simplifyClosed(
          outlines[largestIndex],
          std::max(2.5, options.simplifyTolerance * 2.5));
      if (simplified.size() >= 3) {
        simplified.push_back(simplified.front());
        Stroke stroke;
        stroke.points = smoothPolyline(simplified, 2);
        stroke.width = outlineWidth;
        stroke.hsv = HSVColor{true, 0.0f, 0.0f, 0.0f};
        result.strokes.push_back(std::move(stroke));
      }
    }
  }

  // Objects are created in this order, so paint larger outer regions first
  // and smaller details last. Sorting by outer area guarantees any covered
  // hole omitted from an outer polygon is completely painted over by the
  // smaller polygons inside it.
  std::stable_sort(result.polygons.begin(), result.polygons.end(),
                   [](Polygon const &a, Polygon const &b) {
                     auto area = [](Polygon const &polygon) {
                       if (polygon.kind == ShapeKind::Circle)
                         return kPi * polygon.radius * polygon.radius;
                       if (polygon.kind == ShapeKind::Ellipse)
                         return kPi * polygon.radius * polygon.radiusY;
                       return std::abs(signedArea(polygon.outer));
                     };
                     return area(a) > area(b);
                   });

  result.loops = static_cast<int>(result.polygons.size());
  result.points = totalPoints;
  if (result.polygons.empty() && result.strokes.empty()) {
    result.error =
        "No usable contours were found. Try lowering Simplify or Invert.";
  }
  return result;
}

Image previewImport(Image const &image, VectorizeOptions const &options) {
  Image out;
  out.width = image.width;
  out.height = image.height;
  out.rgba.assign(static_cast<size_t>(image.width) * image.height * 4, 0);

  QuantizedImage quantized;
  std::string error;
  if (!quantizeImage(image, options, quantized, error))
    return out;

  size_t const pixelCount = static_cast<size_t>(image.width) * image.height;
  if (!options.preserveColors) {
    for (size_t i = 0; i < pixelCount; ++i) {
      if (!quantized.foreground.bits[i])
        continue;
      size_t const idx = i * 4;
      out.rgba[idx + 0] = 255;
      out.rgba[idx + 1] = 255;
      out.rgba[idx + 2] = 255;
      out.rgba[idx + 3] = 255;
    }
    return out;
  }

  for (size_t i = 0; i < pixelCount; ++i) {
    int const label = quantized.labels[i];
    if (label < 0 || label >= static_cast<int>(quantized.palette.size()))
      continue;
    size_t const idx = i * 4;
    auto const &color = quantized.palette[static_cast<size_t>(label)];
    out.rgba[idx + 0] = color.r;
    out.rgba[idx + 1] = color.g;
    out.rgba[idx + 2] = color.b;
    out.rgba[idx + 3] = 255;
  }

  // Indicate the bold silhouette outline in the preview too, so what the popup
  // shows matches what Import will bake.
  if (options.outlineSubject && options.isolateSubject) {
    Mask const &foreground = quantized.foreground;
    for (int y = 0; y < image.height; ++y) {
      for (int x = 0; x < image.width; ++x) {
        size_t const index = static_cast<size_t>(y) * image.width + x;
        if (!foreground.bits[index])
          continue;
        bool edge = false;
        constexpr int dx[4] = {1, -1, 0, 0};
        constexpr int dy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4 && !edge; ++d) {
          int const nx = x + dx[d];
          int const ny = y + dy[d];
          if (nx < 0 || ny < 0 || nx >= image.width || ny >= image.height ||
              !foreground.bits[static_cast<size_t>(ny) * image.width + nx]) {
            edge = true;
          }
        }
        if (!edge)
          continue;
        size_t const idx = index * 4;
        out.rgba[idx + 0] = 0;
        out.rgba[idx + 1] = 0;
        out.rgba[idx + 2] = 0;
        out.rgba[idx + 3] = 255;
      }
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// ibisPaint-style Magic Wand selection & interactive editor preview helpers
// ---------------------------------------------------------------------------

void magicWandFloodSelect(Image const &image, int seedX, int seedY,
                          int tolerance, bool contiguous,
                          std::vector<std::uint8_t> &outSelection) {
  int const width = image.width;
  int const height = image.height;
  size_t const count = static_cast<size_t>(width) * height;
  outSelection.assign(count, 0);

  if (width <= 0 || height <= 0 || seedX < 0 || seedY < 0 || seedX >= width ||
      seedY >= height) {
    return;
  }

  size_t const seedIdx = static_cast<size_t>(seedY) * width + seedX;
  size_t const seedPx = seedIdx * 4;
  int const sr = image.rgba[seedPx + 0];
  int const sg = image.rgba[seedPx + 1];
  int const sb = image.rgba[seedPx + 2];
  int const sa = image.rgba[seedPx + 3];

  double const tol = static_cast<double>(std::clamp(tolerance, 1, 150));
  // Scale tolerance into perceptual redmean squared distance space.
  double const maxDistSq = (tol * 2.15) * (tol * 2.15);
  int const maxAlphaDiff = std::clamp(tolerance * 2 + 12, 16, 255);

  auto matchesSeed = [&](size_t idx) -> bool {
    size_t const px = idx * 4;
    int const a = image.rgba[px + 3];
    if (sa < 16) {
      return a < 32;
    }
    if (std::abs(a - sa) > maxAlphaDiff)
      return false;
    return perceptualColorDistSq(image.rgba[px + 0], image.rgba[px + 1],
                                 image.rgba[px + 2], sr, sg, sb) <= maxDistSq;
  };

  if (!contiguous) {
    for (size_t i = 0; i < count; ++i) {
      if (matchesSeed(i))
        outSelection[i] = 1;
    }
    return;
  }

  std::vector<int> queue;
  queue.reserve(count / 4 + 32);
  outSelection[seedIdx] = 1;
  queue.push_back(static_cast<int>(seedIdx));

  constexpr int dx[4] = {1, -1, 0, 0};
  constexpr int dy[4] = {0, 0, 1, -1};

  for (size_t head = 0; head < queue.size(); ++head) {
    int const cur = queue[head];
    int const cx = cur % width;
    int const cy = cur / width;
    for (int d = 0; d < 4; ++d) {
      int const nx = cx + dx[d];
      int const ny = cy + dy[d];
      if (nx < 0 || ny < 0 || nx >= width || ny >= height)
        continue;
      size_t const nIdx = static_cast<size_t>(ny) * width + nx;
      if (outSelection[nIdx])
        continue;
      if (matchesSeed(nIdx)) {
        outSelection[nIdx] = 1;
        queue.push_back(static_cast<int>(nIdx));
      }
    }
  }
}

void expandSelection(std::vector<std::uint8_t> &selection, int width,
                     int height, int radius) {
  if (radius == 0 || width <= 0 || height <= 0)
    return;
  size_t const count = static_cast<size_t>(width) * height;
  if (selection.size() != count)
    return;

  int const steps = std::clamp(std::abs(radius), 1, 8);
  bool const dilate = radius > 0;
  constexpr int dx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
  constexpr int dy[8] = {0, 0, 1, -1, 1, -1, 1, -1};

  for (int step = 0; step < steps; ++step) {
    std::vector<std::uint8_t> next = selection;
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        size_t const idx = static_cast<size_t>(y) * width + x;
        if (dilate) {
          if (selection[idx])
            continue;
          for (int d = 0; d < 8; ++d) {
            int const nx = x + dx[d];
            int const ny = y + dy[d];
            if (nx >= 0 && ny >= 0 && nx < width && ny < height &&
                selection[static_cast<size_t>(ny) * width + nx]) {
              next[idx] = 1;
              break;
            }
          }
        } else {
          if (!selection[idx])
            continue;
          for (int d = 0; d < 4; ++d) {
            int const nx = x + dx[d];
            int const ny = y + dy[d];
            if (nx < 0 || ny < 0 || nx >= width || ny >= height ||
                !selection[static_cast<size_t>(ny) * width + nx]) {
              next[idx] = 0;
              break;
            }
          }
        }
      }
    }
    selection = std::move(next);
  }
}

Image renderMagicWandOverlay(Image const &source,
                             std::vector<std::uint8_t> const &alphaMask,
                             std::vector<std::uint8_t> const &selection,
                             int animPhase) {
  Image out;
  out.width = source.width;
  out.height = source.height;
  size_t const count = static_cast<size_t>(source.width) * source.height;
  out.rgba.assign(count * 4, 255);

  if (count == 0)
    return out;

  int const w = source.width;
  int const h = source.height;
  int const tile = std::max(4, std::min(w, h) / 28);

  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      size_t const idx = static_cast<size_t>(y) * w + x;
      size_t const px = idx * 4;

      // ibisPaint transparency checkerboard background
      bool const darkTile = (((x / tile) + (y / tile)) & 1) != 0;
      double bgR = darkTile ? 194.0 : 238.0;
      double bgG = darkTile ? 198.0 : 241.0;
      double bgB = darkTile ? 206.0 : 246.0;

      double alpha = (idx < alphaMask.size())
                         ? (alphaMask[idx] / 255.0)
                         : (source.rgba[px + 3] / 255.0);
      double r = source.rgba[px + 0] * alpha + bgR * (1.0 - alpha);
      double g = source.rgba[px + 1] * alpha + bgG * (1.0 - alpha);
      double b = source.rgba[px + 2] * alpha + bgB * (1.0 - alpha);

      bool const selected = (idx < selection.size()) && (selection[idx] != 0);
      if (selected) {
        // Translucent ibisPaint selection tint
        r = r * 0.64 + 45.0 * 0.36;
        g = g * 0.64 + 145.0 * 0.36;
        b = b * 0.64 + 255.0 * 0.36;

        bool onEdge = false;
        constexpr int dx[4] = {1, -1, 0, 0};
        constexpr int dy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; ++d) {
          int const nx = x + dx[d];
          int const ny = y + dy[d];
          if (nx < 0 || ny < 0 || nx >= w || ny >= h ||
              selection[static_cast<size_t>(ny) * w + nx] == 0) {
            onEdge = true;
            break;
          }
        }

        // Animated marching-ants selection contour
        if (onEdge) {
          bool const whiteDash = (((x + y + animPhase) / 3) & 1) == 0;
          if (whiteDash) {
            r = 255.0;
            g = 255.0;
            b = 255.0;
          } else {
            r = 18.0;
            g = 38.0;
            b = 88.0;
          }
        }
      }

      out.rgba[px + 0] = static_cast<std::uint8_t>(std::clamp(r, 0.0, 255.0));
      out.rgba[px + 1] = static_cast<std::uint8_t>(std::clamp(g, 0.0, 255.0));
      out.rgba[px + 2] = static_cast<std::uint8_t>(std::clamp(b, 0.0, 255.0));
      out.rgba[px + 3] = 255;
    }
  }

  return out;
}

} // namespace dt