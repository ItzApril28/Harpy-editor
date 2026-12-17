#pragma once

#include <Geode/Geode.hpp>

#include "../geom/Types.hpp"

#include <vector>

namespace dt {

// Finds the visible object under `point`. When `allowNearby` is true a small
// centre-distance fallback makes thin or tiny objects easier to click.
GameObject *findObjectAtPoint(LevelEditorLayer *editorLayer, Vec2 const &point,
                              bool allowNearby);

// Returns `seed` plus every touching visible object whose colour matches it
// within `tolerance` (0..1).
geode::Result<std::vector<GameObject *>>
findColourClusterFromSeed(LevelEditorLayer *editorLayer, GameObject *seed,
                          double tolerance);

// Selects the seed object under `point` plus every touching object whose
// colour matches within `tolerance` (0..1). Only visible objects are examined.
geode::Result<int> magicSelectAt(LevelEditorLayer *editorLayer,
                                 Vec2 const &point, double tolerance);

// Selects every visible object whose sprite centre lies inside the closed
// polygon `loop`. Returns the number of objects selected.
geode::Result<int> selectObjectsInPolygon(
    LevelEditorLayer *editorLayer, std::vector<Vec2> const &loop);

} // namespace dt
