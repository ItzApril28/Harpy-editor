#pragma once

#include "Types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace dt {

struct Image {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;

  bool empty() const {
    return width <= 0 || height <= 0 ||
           rgba.size() <
               static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
  }
};

struct VectorizeOptions {
  int alphaThreshold = 128;
  int colorTolerance = 24;
  bool invert = false;
  bool preserveColors = true;
  // Remove the background that touches the image border (opaque frames only).
  bool removeBackground = false;
  // After removing the background, keep only the largest connected subject.
  bool isolateSubject = false;
  // Use circle objects for round blobs and stroked lines for thin ink instead
  // of forcing every feature through the contour triangulator.
  bool fitShapes = false;
  // Trace a bold black stroke around the isolated subject's silhouette, the
  // way a hand-drawn cartoon outline looks.
  bool outlineSubject = false;
  bool smartOptimize = false;
  bool pixelated = false;
  int targetShapes = 600;
  int maxColors = 36;
  double simplifyTolerance = 0.75;
  // Minimum simplification epsilon, in pixels, applied to traced loops.
  // Imports keep the default to smooth pixel staircases; the Paint Bucket
  // lowers it so its silhouette follows the fill mask closely.
  double simplifyFloor = 0.85;
  int maxLoops = 2048;
  int maxPoints = 120000;
};

struct VectorizeResult {
  std::vector<Polygon> polygons;
  std::vector<Stroke> strokes;
  int loops = 0;
  int points = 0;
  std::string error;

  bool ok() const { return error.empty(); }
};

// One baked fill primitive: either a triangle (count == 3) or a quadrilateral
// (count == 4), with corners in winding order. Coordinates are in the same
// space as the source polygon.
struct FillPrim {
  int count = 3;
  Vec2 points[4];
};

// Offsets every edge of a convex-ish primitive by `distance` along its normal
// (positive grows, negative shrinks), clamping the miters of sharp corners.
void offsetPrimitive(FillPrim &prim, double distance);

// Triangulates a polygon (outer ring + holes), merges triangle pairs that form
// parallelograms, and grows every resulting piece by `inflate` units. Growing
// is what makes neighbouring baked objects overlap instead of showing the
// editor background through the anti-aliased sprite seam between them.
// Triangles with an area below `minArea` (square units) are dropped.
std::vector<FillPrim> buildFillPrimitives(Polygon const &polygon,
                                          double inflate = 0.0,
                                          double minArea = 0.0);

Image downscale(Image const &image, int maxDimension);
VectorizeResult vectorize(Image const &image, VectorizeOptions const &options);

// Renders what the import pipeline sees: background removal, subject isolation
// and the reduced colour palette, with the removed area left transparent.
// Used by the import popup so cutout settings can be tuned before importing.
Image previewImport(Image const &image, VectorizeOptions const &options);

} // namespace dt