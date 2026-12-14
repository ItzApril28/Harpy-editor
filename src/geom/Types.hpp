#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

namespace dt {

// A 2D point / vector. Kept independent of cocos2d so the polygonizer can be
// unit-tested without the game.
struct Vec2 {
  double x = 0.0;
  double y = 0.0;

  Vec2() = default;
  Vec2(double x, double y) : x(x), y(y) {}

  Vec2 operator+(Vec2 const &other) const { return {x + other.x, y + other.y}; }
  Vec2 operator-(Vec2 const &other) const { return {x - other.x, y - other.y}; }
  Vec2 operator*(double scalar) const { return {x * scalar, y * scalar}; }
  Vec2 operator/(double scalar) const { return {x / scalar, y / scalar}; }
  Vec2 &operator+=(Vec2 const &other) {
    x += other.x;
    y += other.y;
    return *this;
  }

  double dot(Vec2 const &other) const { return x * other.x + y * other.y; }
  double cross(Vec2 const &other) const { return x * other.y - y * other.x; }
  double lengthSq() const { return x * x + y * y; }
  double length() const { return std::sqrt(this->lengthSq()); }

  Vec2 normalized() const {
    auto len = this->length();
    if (len < 1e-9)
      return {0.0, 0.0};
    return {x / len, y / len};
  }

  double distanceTo(Vec2 const &other) const {
    return (*this - other).length();
  }
};

struct HSVColor {
  bool enabled = false;
  float h = 0.0f; // [-180, 180] in GD (0 = Red)
  float s = 1.0f; // [0, 1] when sChecked = true
  float v = 1.0f; // [0, 1] when vChecked = true
  // Line-art ink: bake through the pure black colour channel instead of a
  // dark HSV so the outline reads as a black line.
  bool forceBlack = false;
};

enum class ShapeKind {
  // Ordinary contour fill: triangulated into triangle objects.
  Contour,
  // A round blob that is better baked as a single scaled circle object.
  Circle,
  // A rotated ellipse baked as a non-uniformly scaled circle object.
  Ellipse,
};

// A filled shape. The outer contour is stored first, holes after it. Holes are
// clockwise / counter-clockwise agnostic; the triangulator normalizes them.
struct Polygon {
  std::vector<Vec2> outer;
  std::vector<std::vector<Vec2>> holes;
  HSVColor hsv;
  ShapeKind kind = ShapeKind::Contour;
  Vec2 center;
  double radius = 0.0;
  double radiusY = 0.0;
  double angle = 0.0; // degrees, clockwise in image/GD space
};

// A thin feature (inked outline, whisker, sun ray, ...) baked as a stroked
// polyline instead of a fill contour. Points are the skeleton centreline.
struct Stroke {
  std::vector<Vec2> points;
  double width = 1.0;
  HSVColor hsv;
};

} // namespace dt