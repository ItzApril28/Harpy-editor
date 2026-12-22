#pragma once

#include <Geode/Geode.hpp>

#include "../geom/Polygonizer.hpp"
#include "GifLoader.hpp"

namespace dt {

struct GifImportOptions {
  // How wide the imported image should be in GD units (blocks are 30 units).
  double widthUnits = 300.0;
  double simplifyTolerance = 0.75;
  int alphaThreshold = 128;
  int colorTolerance = 24;
  bool invert = false;
  bool preserveColors = true;
  // Cut the background away (border flood + colour keying) and keep only the
  // largest subject.
  bool removeBackground = false;
  bool isolateSubject = false;
  // Bake long thin ink as stroked lines and round blobs as circle objects.
  bool fitShapes = false;
  // Trace a bold black outline around the isolated subject. Off by default:
  // it doubles the line weight of an already-inked silhouette.
  bool outlineSubject = false;
  // Automatically tune detail/simplification/colours to fit 450-750 triangles.
  bool smartOptimize = false;
  bool pixelated = false;
  int maxColors = 36;
  // Longest side of the image the contours are traced at, in pixels. Higher
  // keeps more detail but bakes more objects.
  int detail = 384;
  // How far every baked fill piece is grown, in GD units, so neighbouring
  // objects overlap and hide the anti-aliased seam between their sprites.
  double seamOverlap = 0.45;
  // 1011 is the default GD colour channel; imported colours use channel 1011
  // with per-object HSV instead.
  int colorID = 999;
  int maxObjects = 5000;
};

// Vectorizes one frame and creates the resulting objects at `origin`
// (object-layer coordinates). Returns the number of created objects.
geode::Result<int> importGifFrame(Image const &frame,
                                  GifImportOptions const &options,
                                  cocos2d::CCPoint origin);

// Vectorizes `frameCount` (1..24) evenly sampled frames from `gif` at `origin`
// and wires a Toggle + Spawn trigger loop so the animation plays in-game.
geode::Result<int> importAnimatedGif(GifData const &gif,
                                     GifImportOptions const &options,
                                     int frameCount,
                                     cocos2d::CCPoint origin);

} // namespace dt
