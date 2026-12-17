#pragma once

#include <Geode/Geode.hpp>

#include "../geom/Types.hpp"

#include <algorithm>
#include <cmath>

namespace dt {

// The shape of a sprite inside its content rectangle. Most level objects are
// rectangular sprites, but the primitives this mod bakes use special objects
// whose visible geometry is only half of their square content rectangle
// (object 693 is a triangle) or an inscribed circle (object 725).
enum class ObjectShapeKind {
  Quad,
  Triangle,
  Circle,
};

// The four corners of an object's sprite, in object-layer coordinates.
// GameObject uses Cocos' rotationX/rotationY skew transform, so the sprite's
// content rectangle becomes the same parallelogram the player sees in the
// editor. Everything here works in object-layer space, matching DrawLayer.
struct ObjectQuad {
  Vec2 corners[4];
  Vec2 min;
  Vec2 max;
  ObjectShapeKind shape = ObjectShapeKind::Quad;
};

inline bool computeObjectQuad(GameObject *object, LevelEditorLayer *editorLayer,
                              ObjectQuad &out) {
  if (!object || !editorLayer || !editorLayer->m_objectLayer)
    return false;

  auto const size = object->getContentSize();
  float const width = size.width;
  float const height = size.height;
  if (width <= 0.01f || height <= 0.01f)
    return false;

  auto const transform = object->nodeToWorldTransform();
  float const localX[4] = {0.f, width, width, 0.f};
  float const localY[4] = {0.f, 0.f, height, height};

  // Geometry.cpp bakes fills with these two object IDs. Their content
  // rectangle is square, but the visible sprite is not.
  if (object->m_objectID == 693)
    out.shape = ObjectShapeKind::Triangle;
  else if (object->m_objectID == 725)
    out.shape = ObjectShapeKind::Circle;
  else
    out.shape = ObjectShapeKind::Quad;

  out.min = {1e300, 1e300};
  out.max = {-1e300, -1e300};
  for (int i = 0; i < 4; ++i) {
    auto const world = cocos2d::CCPointApplyAffineTransform(
        cocos2d::CCPoint{localX[i], localY[i]}, transform);
    auto const local = editorLayer->m_objectLayer->convertToNodeSpace(world);
    out.corners[i] = {local.x, local.y};
    out.min.x = std::min(out.min.x, out.corners[i].x);
    out.min.y = std::min(out.min.y, out.corners[i].y);
    out.max.x = std::max(out.max.x, out.corners[i].x);
    out.max.y = std::max(out.max.y, out.corners[i].y);
  }
  return true;
}

// Converts an object-layer point into normalised source-sprite coordinates:
// u runs left->right across the content rectangle and v runs bottom->top.
inline bool objectLocalCoordinates(Vec2 const &point, ObjectQuad const &quad,
                                   double &u, double &v) {
  Vec2 const origin = quad.corners[0];
  Vec2 const axisX = quad.corners[1] - origin;
  Vec2 const axisY = quad.corners[3] - origin;
  double const determinant = axisX.cross(axisY);
  if (std::abs(determinant) < 1e-9)
    return false;

  Vec2 const delta = point - origin;
  u = delta.cross(axisY) / determinant;
  v = axisX.cross(delta) / determinant;
  return true;
}

inline bool pointInObjectShape(Vec2 const &point, ObjectQuad const &quad) {
  double u = 0.0;
  double v = 0.0;
  if (!objectLocalCoordinates(point, quad, u, v))
    return false;

  constexpr double epsilon = 1e-6;
  if (u < -epsilon || u > 1.0 + epsilon || v < -epsilon ||
      v > 1.0 + epsilon)
    return false;

  if (quad.shape == ObjectShapeKind::Triangle) {
    // Object 693 uses lighttriangle_01_02_color: it fills the lower-right half
    // of its 30x30 content square. Local corners (0,0), (1,0), (1,1) are
    // opaque; the top-left corner is transparent.
    return u + epsilon >= v;
  }
  if (quad.shape == ObjectShapeKind::Circle) {
    double const dx = u - 0.5;
    double const dy = v - 0.5;
    return dx * dx + dy * dy <= 0.25 + epsilon;
  }
  return true;
}

inline Vec2 objectQuadCenter(ObjectQuad const &quad) {
  Vec2 center;
  for (auto const &corner : quad.corners)
    center += corner;
  return center / 4.0;
}

inline bool objectQuadsOverlap(ObjectQuad const &a, ObjectQuad const &b,
                               double padding) {
  if (a.max.x + padding < b.min.x || b.max.x + padding < a.min.x ||
      a.max.y + padding < b.min.y || b.max.y + padding < a.min.y)
    return false;

  auto separatedOnAxis = [&](Vec2 const &axis) {
    double const length = axis.length();
    if (length < 1e-9)
      return false;

    double aMin = 1e300, aMax = -1e300;
    double bMin = 1e300, bMax = -1e300;
    for (int i = 0; i < 4; ++i) {
      double const da = a.corners[i].dot(axis);
      double const db = b.corners[i].dot(axis);
      aMin = std::min(aMin, da);
      aMax = std::max(aMax, da);
      bMin = std::min(bMin, db);
      bMax = std::max(bMax, db);
    }

    double const allowance = padding * length;
    return aMax + allowance < bMin || bMax + allowance < aMin;
  };

  for (int i = 0; i < 4; ++i) {
    auto const edgeA = a.corners[(i + 1) % 4] - a.corners[i];
    if (separatedOnAxis({-edgeA.y, edgeA.x}))
      return false;
    auto const edgeB = b.corners[(i + 1) % 4] - b.corners[i];
    if (separatedOnAxis({-edgeB.y, edgeB.x}))
      return false;
  }
  return true;
}

} // namespace dt
