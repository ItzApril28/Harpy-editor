#pragma once

#include <Geode/Geode.hpp>

#include "../geom/Types.hpp"

namespace dt {

// Flood-fills the empty region around `point` that is enclosed by existing
// level objects. The region is vectorized and baked as new fill objects using
// `colorID`, then selected and added to the undo stack as one step.
// Returns the number of objects created.
geode::Result<int> paintBucketFill(LevelEditorLayer *editorLayer,
                                   Vec2 const &point, int colorID, bool mirror,
                                   double mirrorX);

} // namespace dt
