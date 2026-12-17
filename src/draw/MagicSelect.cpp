#include "MagicSelect.hpp"

#include "ObjectBounds.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace dt {
namespace {

constexpr int kMaxSelected = 30000;
constexpr double kSpatialCell = 96.0;
constexpr double kTouchPadding = 2.0;

GJSpriteColor *primaryColor(GameObject *object) {
  if (!object)
    return nullptr;
  if (object->m_baseColor)
    return object->m_baseColor;
  return object->m_detailColor;
}

bool colorsMatch(GameObject *a, GameObject *b, double tolerance) {
  auto *ca = primaryColor(a);
  auto *cb = primaryColor(b);
  if (!ca || !cb)
    return false;
  if (ca->m_usesHSV != cb->m_usesHSV)
    return false;
  if (ca->m_colorID != cb->m_colorID)
    return false;
  if (!ca->m_usesHSV)
    return true;

  double hueDifference = std::abs(static_cast<double>(ca->m_hsv.h) -
                                  static_cast<double>(cb->m_hsv.h));
  hueDifference = std::min(hueDifference, 360.0 - hueDifference);
  double const hueTolerance = tolerance * 180.0;
  double const saturationTolerance = tolerance;
  double const valueTolerance = tolerance;

  return hueDifference <= hueTolerance &&
         std::abs(static_cast<double>(ca->m_hsv.s) -
                  static_cast<double>(cb->m_hsv.s)) <= saturationTolerance &&
         std::abs(static_cast<double>(ca->m_hsv.v) -
                  static_cast<double>(cb->m_hsv.v)) <= valueTolerance;
}

GameObject *findObjectAt(LevelEditorLayer *editorLayer, Vec2 const &point,
                         bool allowNearby) {
  if (!editorLayer || !editorLayer->m_objects)
    return nullptr;
  auto *objects = editorLayer->m_objects;

  float bestDistanceSq = 24.0f * 24.0f;
  GameObject *best = nullptr;

  for (int i = static_cast<int>(objects->count()) - 1; i >= 0; --i) {
    auto *object = static_cast<GameObject *>(objects->objectAtIndex(i));
    if (!object || !object->isVisible())
      continue;
    ObjectQuad quad;
    if (!computeObjectQuad(object, editorLayer, quad))
      continue;
    if (pointInObjectShape(point, quad))
      return object;
    if (!allowNearby)
      continue;

    Vec2 const center = objectQuadCenter(quad);
    double const dx = center.x - point.x;
    double const dy = center.y - point.y;
    float const distanceSq = static_cast<float>(dx * dx + dy * dy);
    if (distanceSq < bestDistanceSq) {
      bestDistanceSq = distanceSq;
      best = object;
    }
  }
  return best;
}

geode::Result<int>
applySelection(LevelEditorLayer *editorLayer, cocos2d::CCArray *objects) {
  if (!objects || objects->count() == 0)
    return Ok(0);
  auto *editorUI = EditorUI::get();
  if (!editorUI)
    return Err("Editor UI is unavailable.");
  (void)editorLayer;
  editorUI->deselectAll();
  editorUI->selectObjects(objects, false);
  return Ok(static_cast<int>(objects->count()));
}

std::int64_t cellKey(int x, int y) {
  return (static_cast<std::int64_t>(x) << 32) |
         static_cast<std::uint32_t>(y);
}

bool pointInPolygon(Vec2 const &point, std::vector<Vec2> const &polygon) {
  if (polygon.size() < 3)
    return false;
  bool inside = false;
  size_t const count = polygon.size();
  for (size_t i = 0, j = count - 1; i < count; j = i++) {
    auto const &a = polygon[i];
    auto const &b = polygon[j];
    bool const crosses = (a.y > point.y) != (b.y > point.y);
    if (!crosses)
      continue;
    double const x =
        (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x;
    if (point.x < x)
      inside = !inside;
  }
  return inside;
}

struct Candidate {
  GameObject *object = nullptr;
  ObjectQuad quad;
};

} // namespace

GameObject *findObjectAtPoint(LevelEditorLayer *editorLayer, Vec2 const &point,
                              bool allowNearby) {
  return findObjectAt(editorLayer, point, allowNearby);
}

geode::Result<std::vector<GameObject *>>
findColourClusterFromSeed(LevelEditorLayer *editorLayer, GameObject *seed,
                          double tolerance) {
  if (!editorLayer || !editorLayer->m_objects)
    return Err("No editor layer");
  if (!seed)
    return Err("Click on an object to magic select it.");
  if (!primaryColor(seed))
    return Err("That object has no colour to match.");
  tolerance = std::clamp(tolerance, 0.0, 1.0);

  std::vector<Candidate> candidates;
  candidates.reserve(64);
  std::unordered_map<std::int64_t, std::vector<int>> cells;
  int seedIndex = -1;

  auto insertIntoGrid = [&](int index, ObjectQuad const &quad) {
    int const x0 = static_cast<int>(std::floor(quad.min.x / kSpatialCell));
    int const x1 = static_cast<int>(std::floor(quad.max.x / kSpatialCell));
    int const y0 = static_cast<int>(std::floor(quad.min.y / kSpatialCell));
    int const y1 = static_cast<int>(std::floor(quad.max.y / kSpatialCell));
    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x)
        cells[cellKey(x, y)].push_back(index);
    }
  };

  for (unsigned int i = 0; i < editorLayer->m_objects->count(); ++i) {
    auto *object = static_cast<GameObject *>(
        editorLayer->m_objects->objectAtIndex(i));
    if (!object || !object->isVisible())
      continue;
    if (object != seed && !colorsMatch(object, seed, tolerance))
      continue;

    ObjectQuad quad;
    if (!computeObjectQuad(object, editorLayer, quad))
      continue;
    int const index = static_cast<int>(candidates.size());
    candidates.push_back({object, quad});
    if (object == seed)
      seedIndex = index;
    insertIntoGrid(index, quad);
  }
  if (seedIndex < 0)
    return Err("Could not read the selected object.");

  std::vector<char> visited(candidates.size(), 0);
  std::vector<int> queue;
  queue.reserve(64);
  visited[seedIndex] = 1;
  queue.push_back(seedIndex);

  for (size_t head = 0; head < queue.size(); ++head) {
    int const current = queue[head];
    ObjectQuad const &quad = candidates[current].quad;

    int const x0 = static_cast<int>(
        std::floor((quad.min.x - kTouchPadding) / kSpatialCell));
    int const x1 = static_cast<int>(
        std::floor((quad.max.x + kTouchPadding) / kSpatialCell));
    int const y0 = static_cast<int>(
        std::floor((quad.min.y - kTouchPadding) / kSpatialCell));
    int const y1 = static_cast<int>(
        std::floor((quad.max.y + kTouchPadding) / kSpatialCell));

    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x) {
        auto it = cells.find(cellKey(x, y));
        if (it == cells.end())
          continue;
        for (int other : it->second) {
          if (visited[other])
            continue;
          if (!objectQuadsOverlap(quad, candidates[other].quad, kTouchPadding))
            continue;
          visited[other] = 1;
          queue.push_back(other);
          if (static_cast<int>(queue.size()) >= kMaxSelected)
            break;
        }
        if (static_cast<int>(queue.size()) >= kMaxSelected)
          break;
      }
      if (static_cast<int>(queue.size()) >= kMaxSelected)
        break;
    }
    if (static_cast<int>(queue.size()) >= kMaxSelected)
      break;
  }

  std::vector<GameObject *> result;
  result.reserve(queue.size());
  for (int index : queue)
    result.push_back(candidates[index].object);
  return Ok(std::move(result));
}

geode::Result<int> magicSelectAt(LevelEditorLayer *editorLayer,
                                 Vec2 const &point, double tolerance) {
  if (!editorLayer || !editorLayer->m_objects)
    return Err("No editor layer");

  tolerance = std::clamp(tolerance, 0.0, 1.0);
  auto *seed = findObjectAtPoint(editorLayer, point, true);
  if (!seed)
    return Err("Click on an object to magic select it.");

  auto cluster = findColourClusterFromSeed(editorLayer, seed, tolerance);
  if (!cluster)
    return Err(cluster.unwrapErr());

  auto *selection = CCArray::create();
  for (auto *object : cluster.unwrap())
    selection->addObject(object);
  return applySelection(editorLayer, selection);
}

geode::Result<int> selectObjectsInPolygon(
    LevelEditorLayer *editorLayer, std::vector<Vec2> const &loop) {
  if (!editorLayer || !editorLayer->m_objects)
    return Err("No editor layer");
  if (loop.size() < 3)
    return Ok(0);

  std::vector<char> selected(static_cast<size_t>(editorLayer->m_objects->count()), 0);
  for (unsigned int i = 0; i < editorLayer->m_objects->count(); ++i) {
    auto *object =
        static_cast<GameObject *>(editorLayer->m_objects->objectAtIndex(i));
    if (!object || !object->isVisible())
      continue;
    ObjectQuad quad;
    if (!computeObjectQuad(object, editorLayer, quad))
      continue;
    if (pointInPolygon(objectQuadCenter(quad), loop))
      selected[i] = 1;
  }

  auto *selection = CCArray::create();
  for (unsigned int i = 0; i < editorLayer->m_objects->count(); ++i) {
    if (selected[i])
      selection->addObject(editorLayer->m_objects->objectAtIndex(i));
  }
  return applySelection(editorLayer, selection);
}

} // namespace dt
