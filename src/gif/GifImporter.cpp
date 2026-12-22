#include "GifImporter.hpp"

#include "../geom/Geometry.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

using namespace geode::prelude;

namespace dt {
namespace {

Vec2 toGameSpace(Vec2 const &point, int width, int height, double scale,
                 CCPoint origin) {
  return {
      origin.x + (point.x - width * 0.5) * scale,
      origin.y + (height * 0.5 - point.y) * scale,
  };
}

std::vector<Polygon> toGamePolygons(VectorizeResult const &vectorized,
                                    int width, int height, double scale,
                                    CCPoint origin) {
  std::vector<Polygon> polygons;
  polygons.reserve(vectorized.polygons.size());
  for (auto const &source : vectorized.polygons) {
    Polygon polygon;
    polygon.hsv = source.hsv;
    polygon.kind = source.kind;

    if (source.kind == ShapeKind::Circle) {
      polygon.center = toGameSpace(source.center, width, height, scale, origin);
      polygon.radius = source.radius * scale;
      polygons.push_back(std::move(polygon));
      continue;
    }

    if (source.kind == ShapeKind::Ellipse) {
      polygon.center = toGameSpace(source.center, width, height, scale, origin);
      polygon.radius = source.radius * scale;
      polygon.radiusY = source.radiusY * scale;
      polygon.angle = source.angle;
      polygons.push_back(std::move(polygon));
      continue;
    }

    polygon.outer.reserve(source.outer.size());
    for (auto const &point : source.outer) {
      polygon.outer.push_back(toGameSpace(point, width, height, scale, origin));
    }
    polygon.holes.reserve(source.holes.size());
    for (auto const &sourceHole : source.holes) {
      std::vector<Vec2> hole;
      hole.reserve(sourceHole.size());
      for (auto const &point : sourceHole) {
        hole.push_back(toGameSpace(point, width, height, scale, origin));
      }
      polygon.holes.push_back(std::move(hole));
    }
    polygons.push_back(std::move(polygon));
  }
  return polygons;
}

std::vector<Stroke> toGameStrokes(VectorizeResult const &vectorized, int width,
                                  int height, double scale, CCPoint origin) {
  std::vector<Stroke> strokes;
  strokes.reserve(vectorized.strokes.size());
  for (auto const &source : vectorized.strokes) {
    Stroke stroke;
    stroke.hsv = source.hsv;
    stroke.width = std::max(0.5, source.width * scale);
    stroke.points.reserve(source.points.size());
    for (auto const &point : source.points) {
      stroke.points.push_back(toGameSpace(point, width, height, scale, origin));
    }
    if (stroke.points.size() >= 2)
      strokes.push_back(std::move(stroke));
  }
  return strokes;
}

size_t countFillPrimitives(std::vector<Polygon> const &polygons,
                           std::vector<Stroke> const &strokes,
                           double inflate) {
  size_t total = 0;
  for (auto const &polygon : polygons) {
    if (polygon.kind == ShapeKind::Circle ||
        polygon.kind == ShapeKind::Ellipse) {
      ++total;
      continue;
    }
    total += buildFillPrimitives(polygon, inflate, 0.25).size();
    if (total > 1000000)
      return total;
  }
  for (auto const &stroke : strokes) {
    total += stroke.points.size() - 1;
    if (stroke.width * 0.5 >= 0.5 && stroke.points.size() > 2)
      total += stroke.points.size() - 2;
    if (total > 1000000)
      return total;
  }
  return total;
}

void dropTriggerUndo(LevelEditorLayer *editorLayer) {
  if (editorLayer && editorLayer->m_undoObjects &&
      editorLayer->m_undoObjects->count() > 0) {
    editorLayer->m_undoObjects->removeLastObject();
  }
}

GameObject *createToggleTrigger(LevelEditorLayer *editorLayer, CCPoint pos,
                                int targetGroup, bool activate,
                                bool spawnTriggered, bool multiTriggered,
                                int assignGroup, CCArray *created) {
  constexpr int kToggleTriggerID = 1049;
  auto *obj = editorLayer->createObject(kToggleTriggerID, pos, false);
  if (!obj)
    return nullptr;
  if (auto *eff = typeinfo_cast<EffectGameObject *>(obj)) {
    eff->m_targetGroupID = targetGroup;
    eff->m_activateGroup = activate;
    eff->m_isSpawnTriggered = spawnTriggered;
    eff->m_isMultiTriggered = multiTriggered;
    eff->updateSpecialColor();
  }
  LevelEditorLayer::updateObjectLabel(obj);
  if (assignGroup > 0 && obj->addToGroup(assignGroup) == 1)
    editorLayer->addToGroup(obj, assignGroup, false);
  dropTriggerUndo(editorLayer);
  if (created)
    created->addObject(obj);
  return obj;
}

GameObject *createSpawnTrigger(LevelEditorLayer *editorLayer, CCPoint pos,
                               int targetGroup, float delay,
                               bool spawnTriggered, bool multiTriggered,
                               int assignGroup, CCArray *created) {
  constexpr int kSpawnTriggerID = 1268;
  auto *obj = editorLayer->createObject(kSpawnTriggerID, pos, false);
  if (!obj)
    return nullptr;
  if (auto *spawn = typeinfo_cast<SpawnTriggerGameObject *>(obj)) {
    spawn->m_targetGroupID = targetGroup;
    spawn->m_spawnDelay = delay;
    spawn->m_isSpawnTriggered = spawnTriggered;
    spawn->m_isMultiTriggered = multiTriggered;
    spawn->updateSpecialColor();
  }
  LevelEditorLayer::updateObjectLabel(obj);
  if (assignGroup > 0 && obj->addToGroup(assignGroup) == 1)
    editorLayer->addToGroup(obj, assignGroup, false);
  dropTriggerUndo(editorLayer);
  if (created)
    created->addObject(obj);
  return obj;
}

geode::Result<> bakeFrameObjects(LevelEditorLayer *editorLayer,
                                 Image const &frame,
                                 GifImportOptions const &options,
                                 CCPoint origin, int maxObjects,
                                 CCArray *outCreated) {
  double const widthUnits = std::clamp(options.widthUnits, 30.0, 4000.0);
  double const seamOverlap =
      options.pixelated ? std::min(std::clamp(options.seamOverlap, 0.0, 6.0), 0.06)
                        : std::clamp(options.seamOverlap, 0.0, 6.0);

  VectorizeOptions vectorOptions;
  vectorOptions.alphaThreshold = std::clamp(options.alphaThreshold, 1, 254);
  vectorOptions.colorTolerance = std::clamp(options.colorTolerance, 1, 255);
  vectorOptions.invert = options.invert;
  vectorOptions.preserveColors = options.preserveColors;
  vectorOptions.removeBackground = options.removeBackground;
  vectorOptions.isolateSubject = options.isolateSubject;
  vectorOptions.fitShapes = options.fitShapes;
  vectorOptions.outlineSubject = options.outlineSubject;
  vectorOptions.pixelated = options.pixelated;
  vectorOptions.maxColors = std::clamp(options.maxColors, 2, 64);
  vectorOptions.simplifyTolerance =
      std::clamp(options.simplifyTolerance, 0.0, 20.0);
  vectorOptions.maxLoops = 2048;
  vectorOptions.maxPoints = 120000;

  int detail = std::clamp(options.detail, 64, 768);
  if (options.pixelated) {
    detail = std::min(detail, 96);
  }
  int const effectiveMaxObjects =
      options.smartOptimize ? std::min(maxObjects, 750) : maxObjects;
  if (options.smartOptimize) {
    vectorOptions.maxColors = std::min(vectorOptions.maxColors, 20);
    vectorOptions.simplifyTolerance =
        std::max(vectorOptions.simplifyTolerance, 1.0);
    detail = std::min(detail, 256);
  }

  std::vector<Polygon> polygons;
  std::vector<Stroke> strokes;

  int const maxAttempts = options.smartOptimize ? 8 : 5;
  for (int attempt = 0; attempt < maxAttempts; ++attempt) {
    Image const scaled = downscale(frame, detail);
    if (scaled.empty())
      return Err("The selected frame could not be prepared.");

    auto vectorized = vectorize(scaled, vectorOptions);
    if (!vectorized.ok()) {
      if (attempt + 1 < maxAttempts) {
        detail = std::max(48, detail * 3 / 4);
        continue;
      }
      return Err(vectorized.error);
    }
    if (vectorized.polygons.empty() && vectorized.strokes.empty())
      return Err("No polygons were found in that frame.");

    double const polygonScale = widthUnits / scaled.width;
    polygons = toGamePolygons(vectorized, scaled.width, scaled.height,
                              polygonScale, origin);
    strokes = toGameStrokes(vectorized, scaled.width, scaled.height,
                            polygonScale, origin);

    size_t const primitives =
        countFillPrimitives(polygons, strokes, seamOverlap);
    if (primitives <= static_cast<size_t>(effectiveMaxObjects)) {
      if (options.smartOptimize && attempt == 0 && primitives < 450 &&
          (detail < 320 || vectorOptions.simplifyTolerance > 0.7)) {
        VectorizeOptions finerOpts = vectorOptions;
        finerOpts.simplifyTolerance =
            std::max(0.5, vectorOptions.simplifyTolerance * 0.72);
        int const finerDetail = std::min(320, detail * 5 / 4);
        Image const finerScaled = downscale(frame, finerDetail);
        auto finerVec = vectorize(finerScaled, finerOpts);
        if (finerVec.ok() &&
            (!finerVec.polygons.empty() || !finerVec.strokes.empty())) {
          double const finerScale = widthUnits / finerScaled.width;
          auto fp = toGamePolygons(finerVec, finerScaled.width,
                                   finerScaled.height, finerScale, origin);
          auto fs = toGameStrokes(finerVec, finerScaled.width,
                                  finerScaled.height, finerScale, origin);
          size_t const finerPrims = countFillPrimitives(fp, fs, seamOverlap);
          if (finerPrims <= 750 && finerPrims > primitives) {
            polygons = std::move(fp);
            strokes = std::move(fs);
          }
        }
      }
      break;
    }

    if (attempt + 1 >= maxAttempts) {
      if (options.smartOptimize)
        break;
      return Err("This image is too detailed to import. Lower Import Detail "
                 "or raise Simplify.");
    }

    double const targetPrims =
        options.smartOptimize ? 600.0 : static_cast<double>(effectiveMaxObjects);
    double const factor =
        std::sqrt(targetPrims / static_cast<double>(primitives)) * 0.92;
    int const minStepDetail = (attempt < 3) ? 128 : 64;
    int const nextDetail =
        static_cast<int>(std::lround(static_cast<double>(detail) * factor));
    detail = std::max(minStepDetail, std::min(nextDetail, detail - 8));
    vectorOptions.simplifyTolerance =
        std::min(5.0, vectorOptions.simplifyTolerance + 0.25);
    if (attempt >= 1) {
      vectorOptions.maxColors = std::max(8, vectorOptions.maxColors * 4 / 5);
    }
  }

  if (polygons.empty() && strokes.empty())
    return Err("The selected frame could not be prepared.");

  int targetColorID = options.colorID;
  if (options.preserveColors) {
    targetColorID = 999;
    if (editorLayer->m_levelSettings &&
        editorLayer->m_levelSettings->m_effectManager) {
      auto *effectMgr = editorLayer->m_levelSettings->m_effectManager;
      if (auto *redAction = effectMgr->getColorAction(999)) {
        redAction->m_fromColor = cocos2d::ccColor3B{255, 0, 0};
        redAction->m_toColor = cocos2d::ccColor3B{255, 0, 0};
        redAction->m_fromOpacity = 1.0f;
        redAction->m_toOpacity = 1.0f;
      }
    }
  }

  if (!polygons.empty()) {
    auto result = addFilledPolygons(editorLayer, polygons, targetColorID,
                                    outCreated, effectiveMaxObjects, seamOverlap);
    if (!result && outCreated->count() == 0)
      return Err(result.unwrapErr());
  }

  for (auto const &stroke : strokes) {
    if (outCreated->count() >= static_cast<unsigned int>(effectiveMaxObjects))
      break;
    (void)addPolyline(editorLayer, stroke.points, stroke.width, targetColorID,
                      outCreated, stroke.hsv);
  }

  if (outCreated->count() == 0)
    return Err("Could not create any fill or stroke objects.");

  return Ok();
}

} // namespace

geode::Result<int> importGifFrame(Image const &frame,
                                  GifImportOptions const &options,
                                  CCPoint origin) {
  if (frame.empty())
    return Err("The selected frame is empty.");

  auto *editorLayer = LevelEditorLayer::get();
  if (!editorLayer)
    return Err("Open the level editor first.");

  int const maxObjects = std::clamp(options.maxObjects, 32, 30000);
  auto *created = CCArray::create();
  auto res = bakeFrameObjects(editorLayer, frame, options, origin, maxObjects,
                              created);
  if (!res)
    return Err(res.unwrapErr());

  // A manually imported frame is still one logical image. Group its pieces so
  // the user can select and manipulate the whole frame together.
  int const frameGroup = editorLayer->getNextFreeGroupID({});
  for (unsigned int i = 0; i < created->count(); ++i) {
    if (auto *obj = static_cast<GameObject *>(created->objectAtIndex(i))) {
      if (obj->addToGroup(frameGroup) == 1)
        editorLayer->addToGroup(obj, frameGroup, false);
    }
  }

  finalizeObjects(editorLayer, created);
  return Ok(static_cast<int>(created->count()));
}

geode::Result<int> importAnimatedGif(GifData const &gif,
                                     GifImportOptions const &options,
                                     int frameCount, CCPoint origin) {
  if (gif.frames.empty())
    return Err("The selected file has no frames.");

  auto *editorLayer = LevelEditorLayer::get();
  if (!editorLayer)
    return Err("Open the level editor first.");

  int const totalFrames = static_cast<int>(gif.frames.size());
  int const count = std::clamp(frameCount, 1, std::min(60, totalFrames));
  if (count <= 1) {
    return importGifFrame(gif.frames[0], options, origin);
  }

  // Keep high colour and contour detail for animated frames; unused object
  // budget from simpler frames is redistributed to more detailed frames below.
  GifImportOptions animOptions = options;
  if (count >= 30) {
    animOptions.detail = std::min(options.detail, 288);
    animOptions.maxColors = std::min(options.maxColors, 28);
    animOptions.simplifyTolerance = std::max(options.simplifyTolerance, 0.90);
  } else if (count >= 12) {
    animOptions.detail = std::min(options.detail, 384);
    animOptions.maxColors = std::min(options.maxColors, 36);
    animOptions.simplifyTolerance = std::max(options.simplifyTolerance, 0.75);
  } else if (count >= 6) {
    animOptions.detail = std::min(options.detail, 448);
    animOptions.maxColors = std::min(options.maxColors, 40);
    animOptions.simplifyTolerance = std::max(options.simplifyTolerance, 0.70);
  } else {
    animOptions.detail = std::min(options.detail, 512);
    animOptions.maxColors = std::min(options.maxColors, 44);
    animOptions.simplifyTolerance = std::max(options.simplifyTolerance, 0.65);
  }

  int const totalBudget = std::clamp(options.maxObjects, 256, 24000);
  int remainingBudget = totalBudget;

  std::unordered_set<int> usedGroups;
  short maxEditorLayer = 0;
  if (editorLayer->m_objects) {
    for (unsigned int i = 0; i < editorLayer->m_objects->count(); ++i) {
      auto *obj =
          static_cast<GameObject *>(editorLayer->m_objects->objectAtIndex(i));
      if (!obj)
        continue;
      maxEditorLayer = std::max(maxEditorLayer, obj->m_editorLayer);
      if (obj->m_groups) {
        for (short g = 0; g < obj->m_groupCount && g < 10; ++g) {
          int const gid = (*obj->m_groups)[static_cast<size_t>(g)];
          if (gid > 0)
            usedGroups.insert(gid);
        }
      }
      if (auto *eff = typeinfo_cast<EffectGameObject *>(obj)) {
        if (eff->m_targetGroupID > 0)
          usedGroups.insert(eff->m_targetGroupID);
      }
    }
  }
  short const baseEditorLayer = static_cast<short>(maxEditorLayer + 1);
  int nextFreeGroup = 1;
  auto allocGroup = [&]() -> int {
    while (usedGroups.contains(nextFreeGroup))
      ++nextFreeGroup;
    usedGroups.insert(nextFreeGroup);
    return nextFreeGroup++;
  };

  std::vector<int> frameGroups(static_cast<size_t>(count));
  std::vector<int> stepGroups(static_cast<size_t>(count));
  for (int k = 0; k < count; ++k)
    frameGroups[static_cast<size_t>(k)] = allocGroup();
  for (int k = 0; k < count; ++k)
    stepGroups[static_cast<size_t>(k)] = allocGroup();

  auto *allCreated = CCArray::create();
  std::vector<float> frameDelays(static_cast<size_t>(count), 0.1f);

  for (int k = 0; k < count; ++k) {
    int const startIdx = k * totalFrames / count;
    int const endIdx = std::max(startIdx + 1, (k + 1) * totalFrames / count);
    int delayMs = 0;
    for (int f = startIdx; f < endIdx && f < totalFrames; ++f) {
      int const d = (static_cast<size_t>(f) < gif.frameDelaysMs.size() &&
                     gif.frameDelaysMs[static_cast<size_t>(f)] > 0)
                        ? gif.frameDelaysMs[static_cast<size_t>(f)]
                        : 100;
      delayMs += d;
    }
    frameDelays[static_cast<size_t>(k)] =
        std::clamp(static_cast<float>(delayMs) / 1000.0f, 0.03f, 5.0f);

    int const framesLeft = std::max(1, count - k);
    int const perFrameBudget =
        options.smartOptimize
            ? 750
            : std::clamp(remainingBudget / framesLeft, 64,
                         std::max(128, (totalBudget * 2) / count));

    auto *frameObjects = CCArray::create();
    auto res = bakeFrameObjects(editorLayer,
                                gif.frames[static_cast<size_t>(startIdx)],
                                animOptions, origin, perFrameBudget,
                                frameObjects);
    if (!res)
      return Err(res.unwrapErr());

    remainingBudget =
        std::max(0, remainingBudget - static_cast<int>(frameObjects->count()));

    int const fg = frameGroups[static_cast<size_t>(k)];
    short const frameLayer = static_cast<short>(baseEditorLayer + k);
    for (unsigned int i = 0; i < frameObjects->count(); ++i) {
      if (auto *obj = static_cast<GameObject *>(frameObjects->objectAtIndex(i))) {
        obj->m_editorLayer = frameLayer;
        if (obj->addToGroup(fg) == 1)
          editorLayer->addToGroup(obj, fg, false);
        allCreated->addObject(obj);
      }
    }
  }

  // Place the Toggle + Spawn loop triggers neatly below the imported image.
  float const trigX =
      origin.x - static_cast<float>(count - 1) * 15.0f;
  float const trigY =
      origin.y - static_cast<float>(std::clamp(options.widthUnits, 30.0, 4000.0) * 0.5) - 150.0f;

  // Left column: initial visibility (Frame 0 ON, Frames 1..N-1 OFF).
  for (int k = 0; k < count; ++k) {
    createToggleTrigger(editorLayer,
                        {trigX - 60.0f, trigY + static_cast<float>(k) * 30.0f},
                        frameGroups[static_cast<size_t>(k)], k == 0, false,
                        false, 0, allCreated);
  }

  // Loop columns: each step activates Frame k, deactivates previous frame,
  // and spawns the next step after frameDelays[k].
  for (int k = 0; k < count; ++k) {
    float const cx = trigX + static_cast<float>(k) * 30.0f;
    int const prevFrame = (k + count - 1) % count;
    int const nextStep = (k + 1) % count;
    int const stepGroup = stepGroups[static_cast<size_t>(k)];

    createToggleTrigger(editorLayer, {cx, trigY},
                        frameGroups[static_cast<size_t>(k)], true, true, true,
                        stepGroup, allCreated);
    createToggleTrigger(editorLayer, {cx, trigY + 30.0f},
                        frameGroups[static_cast<size_t>(prevFrame)], false,
                        true, true, stepGroup, allCreated);
    createSpawnTrigger(editorLayer, {cx, trigY + 90.0f},
                       stepGroups[static_cast<size_t>(nextStep)],
                       frameDelays[static_cast<size_t>(k)], true, true,
                       stepGroup, allCreated);
  }

  // Starter Spawn trigger above column 0 to kick off the loop.
  createSpawnTrigger(editorLayer, {trigX, trigY + 120.0f}, stepGroups[0], 0.0f,
                     false, false, 0, allCreated);

  editorLayer->dirtifyTriggers();

  if (allCreated->count() == 0)
    return Err("Could not create any animated objects.");

  finalizeObjects(editorLayer, allCreated);
  return Ok(static_cast<int>(allCreated->count()));
}

} // namespace dt
