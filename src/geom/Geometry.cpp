#include "Geometry.hpp"

#include "Polygonizer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <tuple>
#include <vector>

using namespace geode::prelude;

namespace dt {
namespace {

constexpr int kSquareObjectID = 211;
constexpr int kTriangleObjectID = 693;
constexpr int kCircleObjectID = 725;
constexpr float kSquareUnit = 30.0f;
constexpr float kTriangleUnit = 30.0f;
constexpr float kCircleUnit = 9.0f;

struct Mat2 {
  Vec2 first;
  Vec2 second;

  Vec2 operator*(Vec2 const &vector) const {
    return {
        first.x * vector.x + second.x * vector.y,
        first.y * vector.x + second.y * vector.y,
    };
  }

  Mat2 operator*(Mat2 const &other) const {
    return {
        (*this) * other.first,
        (*this) * other.second,
    };
  }

  static Mat2 fromAngle(double angle) {
    double const cosine = std::cos(angle);
    double const sine = std::sin(angle);
    return {Vec2{cosine, sine}, Vec2{-sine, cosine}};
  }
};

double signedAngleTo(Vec2 const &from, Vec2 const &to) {
  return std::atan2(from.cross(to), from.dot(to));
}

void applyColor(GameObject *object, int colorID, HSVColor const &hsv = {}) {
  if (!object)
    return;

  // Force GD's built-in Black channel (1010) for explicit ink outlines or
  // near-black colours; darker hues still render accurately via channel 999.
  bool const isBlack = hsv.enabled && (hsv.forceBlack || hsv.v <= 0.04f);
  int const resolvedID = isBlack ? 1010 : colorID;

  auto applyToChannel = [&](GJSpriteColor *channel) {
    if (!channel)
      return;
    channel->m_colorID = resolvedID;
    if (hsv.enabled && !isBlack) {
      channel->m_hsv.h = std::clamp(hsv.h, -180.0f, 180.0f);
      channel->m_hsv.s = std::clamp(hsv.s, 0.0f, 1.0f);
      channel->m_hsv.absoluteSaturation = false;
      channel->m_hsv.v = std::clamp(hsv.v - 1.0f, -1.0f, 0.0f);
      channel->m_hsv.absoluteBrightness = true;
      channel->m_usesHSV = true;
    }
    object->m_updateParents = true;
  };

  applyToChannel(object->m_baseColor);
  applyToChannel(object->m_detailColor);
}

void dropLastUndo(LevelEditorLayer *editorLayer) {
  if (!editorLayer || !editorLayer->m_undoObjects)
    return;
  if (editorLayer->m_undoObjects->count() > 0) {
    editorLayer->m_undoObjects->removeLastObject();
  }
}

void append(cocos2d::CCArray *created, GameObject *object) {
  if (created && object)
    created->addObject(object);
}

geode::Result<GameObject *>
addParallelogramObject(LevelEditorLayer *editorLayer, Vec2 p1, Vec2 p2, Vec2 p4,
                       int colorID, HSVColor const &hsv) {
  if (!editorLayer)
    return Err("No editor layer");

  auto const a = p1 / kSquareUnit;
  auto const b = p2 / kSquareUnit;
  auto const c = p4 / kSquareUnit;

  auto const position = (c + b) * 0.5;
  auto const matrix =
      Mat2{b - a, c - a} * Mat2::fromAngle(-std::numbers::pi * 0.5);
  Vec2 const axisX = matrix.first;
  Vec2 const axisY = matrix.second;

  double const angleX = signedAngleTo(axisY, {0.0, 1.0});
  double const angleY = signedAngleTo(axisX, {1.0, 0.0});
  double const lengthX = axisX.length();
  double const lengthY = axisY.length();

  if (lengthX < 0.001 || lengthY < 0.001) {
    return Err("Shape is too small");
  }

  auto object = editorLayer->createObject(
      kSquareObjectID,
      cocos2d::CCPoint{static_cast<float>(position.x * kSquareUnit),
                       static_cast<float>(position.y * kSquareUnit)},
      false);
  if (!object)
    return Err("Could not create square object");

  object->setRotationX(
      std::fmod(angleX * 180.0 / std::numbers::pi + 360.0, 360.0));
  object->setRotationY(
      std::fmod(angleY * 180.0 / std::numbers::pi + 360.0, 360.0));
  object->updateCustomScaleX(static_cast<float>(lengthX));
  object->updateCustomScaleY(static_cast<float>(lengthY));
  applyColor(object, colorID, hsv);
  dropLastUndo(editorLayer);

  return Ok(object);
}

} // namespace

geode::Result<GameObject *> addSquareObject(LevelEditorLayer *editorLayer,
                                            Vec2 p1, Vec2 p2, Vec2 p3, Vec2 p4,
                                            int colorID, HSVColor const &hsv) {
  (void)p3;
  return addParallelogramObject(editorLayer, p1, p2, p4, colorID, hsv);
}

geode::Result<GameObject *> addTriangleObject(LevelEditorLayer *editorLayer,
                                              Vec2 a, Vec2 b, Vec2 c,
                                              int colorID,
                                              HSVColor const &hsv) {
  if (!editorLayer)
    return Err("No editor layer");

  auto const p1 = a / kTriangleUnit;
  auto const p2 = b / kTriangleUnit;
  auto const p3 = c / kTriangleUnit;

  auto const position = (p3 + p2) * 0.5;
  auto const matrix =
      Mat2{p2 - p1, p3 - p1} * Mat2::fromAngle(-std::numbers::pi * 0.5);
  Vec2 const axisX = matrix.first;
  Vec2 const axisY = matrix.second;

  double const angleX = signedAngleTo(axisY, {0.0, 1.0});
  double const angleY = signedAngleTo(axisX, {1.0, 0.0});
  double const lengthX = axisX.length();
  double const lengthY = axisY.length();

  if (lengthX < 0.001 || lengthY < 0.001) {
    return Err("Shape is too small");
  }

  auto object = editorLayer->createObject(
      kTriangleObjectID,
      cocos2d::CCPoint{static_cast<float>(position.x * kTriangleUnit),
                       static_cast<float>(position.y * kTriangleUnit)},
      false);
  if (!object)
    return Err("Could not create triangle object");

  object->setRotationX(
      std::fmod(angleX * 180.0 / std::numbers::pi + 360.0, 360.0));
  object->setRotationY(
      std::fmod(angleY * 180.0 / std::numbers::pi + 360.0, 360.0));
  object->updateCustomScaleX(static_cast<float>(lengthX));
  object->updateCustomScaleY(static_cast<float>(lengthY));
  applyColor(object, colorID, hsv);
  dropLastUndo(editorLayer);

  return Ok(object);
}

geode::Result<GameObject *> addCircleObject(LevelEditorLayer *editorLayer,
                                            Vec2 center, double radius,
                                            int colorID, HSVColor const &hsv) {
  if (!editorLayer)
    return Err("No editor layer");
  if (radius < 0.05)
    return Err("Circle is too small");

  auto object =
      editorLayer->createObject(kCircleObjectID,
                                cocos2d::CCPoint{static_cast<float>(center.x),
                                                 static_cast<float>(center.y)},
                                false);
  if (!object)
    return Err("Could not create circle object");

  double const scale = radius * 2.0 / kCircleUnit;
  object->updateCustomScaleX(static_cast<float>(scale));
  object->updateCustomScaleY(static_cast<float>(scale));
  applyColor(object, colorID, hsv);
  dropLastUndo(editorLayer);

  return Ok(object);
}

geode::Result<GameObject *> addEllipseObject(LevelEditorLayer *editorLayer,
                                             Vec2 center, double radiusX,
                                             double radiusY, double angleDeg,
                                             int colorID, HSVColor const &hsv) {
  if (!editorLayer)
    return Err("No editor layer");
  if (radiusX < 0.05 || radiusY < 0.05)
    return Err("Ellipse is too small");

  auto object =
      editorLayer->createObject(kCircleObjectID,
                                cocos2d::CCPoint{static_cast<float>(center.x),
                                                 static_cast<float>(center.y)},
                                false);
  if (!object)
    return Err("Could not create ellipse object");

  object->updateCustomScaleX(
      static_cast<float>(radiusX * 2.0 / kCircleUnit));
  object->updateCustomScaleY(
      static_cast<float>(radiusY * 2.0 / kCircleUnit));
  object->setRotation(static_cast<float>(angleDeg));
  applyColor(object, colorID, hsv);
  dropLastUndo(editorLayer);

  return Ok(object);
}

geode::Result<> addPolyline(LevelEditorLayer *editorLayer,
                            std::vector<Vec2> const &input, double width,
                            int colorID, cocos2d::CCArray *created,
                            HSVColor const &hsv) {
  if (!editorLayer || !created)
    return Err("Invalid editor state");
  if (input.size() < 2)
    return Err("Not enough points");

  std::vector<Vec2> points;
  points.reserve(input.size());
  for (auto const &point : input) {
    if (points.empty() || points.back().distanceTo(point) > 0.25) {
      points.push_back(point);
    }
  }
  if (points.size() < 2)
    return Err("Not enough points");

  double const halfWidth = std::clamp(width, 0.5, 80.0) * 0.5;
  int createdCount = 0;

  for (size_t i = 0; i + 1 < points.size(); ++i) {
    if (created->count() >= 30000) {
      return Err("Stroke is too long. Draw it in shorter strokes.");
    }

    auto const delta = points[i + 1] - points[i];
    double const length = delta.length();
    if (length < 0.01)
      continue;

    auto const normal = Vec2{-delta.y, delta.x} / length * halfWidth;
    auto const p1 = points[i] + normal;
    auto const p2 = points[i + 1] + normal;
    auto const p3 = points[i + 1] - normal;
    auto const p4 = points[i] - normal;

    if (auto result = addSquareObject(editorLayer, p1, p2, p3, p4, colorID, hsv)) {
      append(created, result.unwrap());
      ++createdCount;
    }
  }

  if (halfWidth >= 0.5) {
    for (size_t i = 1; i + 1 < points.size(); ++i) {
      if (auto result = addCircleObject(editorLayer, points[i], halfWidth,
                                        colorID, hsv)) {
        append(created, result.unwrap());
        ++createdCount;
      }
    }
  }

  if (createdCount == 0)
    return Err("Could not create any stroke objects");
  return Ok();
}

geode::Result<> addFilledPolygon(LevelEditorLayer *editorLayer,
                                 Polygon const &polygon, int colorID,
                                 cocos2d::CCArray *created, int maxObjects,
                                 double inflate) {
  if (!editorLayer || !created)
    return Err("Invalid editor state");

  if (polygon.kind == ShapeKind::Circle) {
    if (created->count() >= static_cast<unsigned int>(maxObjects)) {
      return Err("Too many objects; increase Simplify or reduce Import Width");
    }
    auto result = addCircleObject(editorLayer, polygon.center,
                                  polygon.radius + inflate * 0.5, colorID,
                                  polygon.hsv);
    if (!result)
      return Err(result.unwrapErr());
    append(created, result.unwrap());
    return Ok();
  }

  if (polygon.kind == ShapeKind::Ellipse) {
    if (created->count() >= static_cast<unsigned int>(maxObjects)) {
      return Err("Too many objects; increase Simplify or reduce Import Width");
    }
    auto result = addEllipseObject(
        editorLayer, polygon.center, polygon.radius + inflate * 0.35,
        polygon.radiusY + inflate * 0.35, polygon.angle, colorID, polygon.hsv);
    if (!result)
      return Err(result.unwrapErr());
    append(created, result.unwrap());
    return Ok();
  }

  if (polygon.outer.size() < 3)
    return Err("Polygon has too few points");

  // Grow every primitive a little so the anti-aliased border of each scaled
  // sprite is covered by its neighbour instead of leaving a gap. Without this
  // an imported image is covered in hairline cracks of editor background.
  auto const primitives = buildFillPrimitives(polygon, inflate, 0.25);
  if (primitives.empty())
    return Err("Triangulation produced no triangles");

  int createdCount = 0;
  for (auto const &primitive : primitives) {
    if (created->count() >= static_cast<unsigned int>(maxObjects)) {
      return Err("Too many objects; increase Simplify or reduce Import Width");
    }

    if (primitive.count == 4) {
      if (auto result = addParallelogramObject(
              editorLayer, primitive.points[0], primitive.points[1],
              primitive.points[3], colorID, polygon.hsv)) {
        append(created, result.unwrap());
        ++createdCount;
      }
    } else {
      if (auto result = addTriangleObject(
              editorLayer, primitive.points[0], primitive.points[1],
              primitive.points[2], colorID, polygon.hsv)) {
        append(created, result.unwrap());
        ++createdCount;
      }
    }
  }

  if (createdCount == 0)
    return Err("Could not create any fill objects");
  return Ok();
}

geode::Result<> addFilledPolygons(LevelEditorLayer *editorLayer,
                                  std::vector<Polygon> const &polygons,
                                  int colorID, cocos2d::CCArray *created,
                                  int maxObjects, double inflate) {
  if (!editorLayer || !created)
    return Err("Invalid editor state");

  for (auto const &polygon : polygons) {
    if (created->count() >= static_cast<unsigned int>(maxObjects)) {
      return Err("Too many objects; increase Simplify or reduce Import Width");
    }
    auto result = addFilledPolygon(editorLayer, polygon, colorID, created,
                                   maxObjects, inflate);
    if (!result && created->count() == 0) {
      return result;
    }
  }

  if (created->count() == 0)
    return Err("Could not create any fill objects");
  return Ok();
}

void finalizeObjects(LevelEditorLayer *editorLayer, cocos2d::CCArray *created) {
  if (!editorLayer || !created || created->count() == 0)
    return;

  if (editorLayer->m_undoObjects) {
    if (auto undo = UndoObject::createWithArray(created, UndoCommand::Paste)) {
      editorLayer->m_undoObjects->addObject(undo);
    }
  }

  if (auto editorUI = EditorUI::get()) {
    editorUI->deselectAll();
    editorUI->selectObjects(created, false);
  }
}

} // namespace dt