#pragma once

#include <Geode/Geode.hpp>

#include "Types.hpp"

#include <vector>

namespace dt {

// All functions append the created game objects to `created` and strip the
// per-object undo entry that LevelEditorLayer::createObject normally adds.
// Call finalizeObjects() once at the end to add a single undo step.

geode::Result<GameObject *> addSquareObject(LevelEditorLayer *editorLayer,
                                            Vec2 p1, Vec2 p2, Vec2 p3, Vec2 p4,
                                            int colorID,
                                            HSVColor const &hsv = {});

geode::Result<GameObject *> addTriangleObject(LevelEditorLayer *editorLayer,
                                              Vec2 a, Vec2 b, Vec2 c,
                                              int colorID,
                                              HSVColor const &hsv = {});

geode::Result<GameObject *> addCircleObject(LevelEditorLayer *editorLayer,
                                            Vec2 center, double radius,
                                            int colorID,
                                            HSVColor const &hsv = {});

geode::Result<GameObject *> addEllipseObject(LevelEditorLayer *editorLayer,
                                             Vec2 center, double radiusX,
                                             double radiusY, double angleDeg,
                                             int colorID,
                                             HSVColor const &hsv = {});

// A thick stroke represented by rotated square objects, with circles at joints.
geode::Result<> addPolyline(LevelEditorLayer *editorLayer,
                            std::vector<Vec2> const &points, double width,
                            int colorID, cocos2d::CCArray *created,
                            HSVColor const &hsv = {});

// A filled shape. Contours are triangulated into triangle/parallelogram objects;
// polygons marked ShapeKind::Circle become a single circle object. `inflate`
// grows each baked piece so neighbours overlap and hide the anti-aliased sprite
// seam between them.
geode::Result<> addFilledPolygon(LevelEditorLayer *editorLayer,
                                 Polygon const &polygon, int colorID,
                                 cocos2d::CCArray *created,
                                 int maxObjects = 12000,
                                 double inflate = 0.45);

geode::Result<> addFilledPolygons(LevelEditorLayer *editorLayer,
                                  std::vector<Polygon> const &polygons,
                                  int colorID, cocos2d::CCArray *created,
                                  int maxObjects = 12000,
                                  double inflate = 0.45);

// Add the combined undo step and select the newly created objects.
void finalizeObjects(LevelEditorLayer *editorLayer, cocos2d::CCArray *created);

} // namespace dt
