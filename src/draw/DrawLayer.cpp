#include "DrawLayer.hpp"

#include "MagicSelect.hpp"
#include "PaintBucket.hpp"
#include "../geom/Geometry.hpp"

#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace dt {
namespace {

constexpr double kGridSize = 30.0;

cocos2d::CCPoint toCCPoint(Vec2 const& point) {
    return {static_cast<float>(point.x), static_cast<float>(point.y)};
}

double pointSegmentDistance(Vec2 const& point, Vec2 const& a, Vec2 const& b) {
    auto const ab = b - a;
    double const lengthSq = ab.lengthSq();
    if (lengthSq < 1e-12) return point.distanceTo(a);
    double t = (point - a).dot(ab) / lengthSq;
    t = std::clamp(t, 0.0, 1.0);
    return point.distanceTo(a + ab * t);
}

std::vector<Vec2> simplifyOpen(std::vector<Vec2> const& points, double epsilon) {
    if (points.size() <= 2) return points;

    std::vector<char> keep(points.size(), 0);
    keep.front() = 1;
    keep.back() = 1;

    struct Range { size_t first; size_t last; };
    std::vector<Range> stack;
    stack.push_back({0, points.size() - 1});

    while (!stack.empty()) {
        auto [first, last] = stack.back();
        stack.pop_back();
        if (last <= first + 1) continue;

        double farthest = -1.0;
        size_t farthestIndex = first;
        for (size_t i = first + 1; i < last; ++i) {
            double const distance = pointSegmentDistance(points[i], points[first], points[last]);
            if (distance > farthest) {
                farthest = distance;
                farthestIndex = i;
            }
        }

        if (farthest > epsilon) {
            keep[farthestIndex] = 1;
            stack.push_back({first, farthestIndex});
            stack.push_back({farthestIndex, last});
        }
    }

    std::vector<Vec2> result;
    result.reserve(points.size());
    for (size_t i = 0; i < points.size(); ++i) {
        if (keep[i]) result.push_back(points[i]);
    }
    return result;
}

std::vector<Vec2> sampleCatmullRom(std::vector<Vec2> const& ctrl) {
    if (ctrl.size() <= 2) return ctrl;
    std::vector<Vec2> out;
    constexpr int kSteps = 12;
    out.reserve((ctrl.size() - 1) * kSteps + 1);
    for (size_t i = 0; i + 1 < ctrl.size(); ++i) {
        Vec2 const p0 = (i == 0) ? ctrl[0] : ctrl[i - 1];
        Vec2 const p1 = ctrl[i];
        Vec2 const p2 = ctrl[i + 1];
        Vec2 const p3 = (i + 2 < ctrl.size()) ? ctrl[i + 2] : ctrl.back();
        for (int s = 0; s < kSteps; ++s) {
            double const t = static_cast<double>(s) / kSteps;
            double const t2 = t * t;
            double const t3 = t2 * t;
            Vec2 const pt{
                0.5 * ((2.0 * p1.x) + (-p0.x + p2.x) * t +
                       (2.0 * p0.x - 5.0 * p1.x + 4.0 * p2.x - p3.x) * t2 +
                       (-p0.x + 3.0 * p1.x - 3.0 * p2.x + p3.x) * t3),
                0.5 * ((2.0 * p1.y) + (-p0.y + p2.y) * t +
                       (2.0 * p0.y - 5.0 * p1.y + 4.0 * p2.y - p3.y) * t2 +
                       (-p0.y + 3.0 * p1.y - 3.0 * p2.y + p3.y) * t3),
            };
            out.push_back(pt);
        }
    }
    out.push_back(ctrl.back());
    return out;
}

} // namespace

DrawLayer* DrawLayer::create() {
    auto* result = new (std::nothrow) DrawLayer();
    if (result && result->init()) {
        result->autorelease();
        return result;
    }
    delete result;
    return nullptr;
}

bool DrawLayer::init() {
    if (!CCNode::init()) return false;

    m_preview = CCDrawNode::create();
    if (!m_preview) return false;

    m_preview->setZOrder(1000000);
    this->addChild(m_preview);
    return true;
}

void DrawLayer::setMode(Mode mode) {
    if (m_mode == mode) return;
    m_mode = mode;
    this->clearState();
    this->updatePreview();
}

void DrawLayer::setMirror(bool enabled, double mirrorX) {
    m_mirror = enabled;
    if (enabled) m_mirrorX = mirrorX;
    this->updatePreview();
}

void DrawLayer::setStabilizer(bool enabled) {
    m_stabilizer = enabled;
    m_hasStabilizedPoint = false;
}

Vec2 DrawLayer::mirrorPoint(Vec2 const& point) const {
    return {2.0 * m_mirrorX - point.x, point.y};
}

Vec2 DrawLayer::applyStabilizer(Vec2 const& point) {
    if (!m_hasStabilizedPoint) {
        m_stabilizedPoint = point;
        m_hasStabilizedPoint = true;
        return point;
    }
    if (!m_stabilizer) {
        m_stabilizedPoint = point;
        return point;
    }

    double strength = 0.65;
    if (auto* mod = Mod::get()) {
        if (mod->hasSetting("brush-stabilizer")) {
            strength = std::clamp(
                mod->getSettingValue<double>("brush-stabilizer"), 0.0, 1.0);
        }
    }
    if (strength <= 0.001) {
        m_stabilizedPoint = point;
        return point;
    }

    // Distance-aware lazy-mouse + exponential smoothing: filters small hand
    // jitter while following fast sweeping strokes smoothly.
    Vec2 const delta = point - m_stabilizedPoint;
    double const dist = delta.length();
    double const deadzone = strength * 3.5;
    if (dist <= deadzone) {
        return m_stabilizedPoint;
    }
    double const speedBoost = std::clamp(dist / 24.0, 0.0, 0.35);
    double const follow = std::clamp((1.0 - 0.88 * strength) + speedBoost, 0.08, 0.95);
    m_stabilizedPoint = m_stabilizedPoint + delta * follow;
    return m_stabilizedPoint;
}

void DrawLayer::clearState() {
    m_points.clear();
    m_dragging = false;
    m_hasStabilizedPoint = false;
    if (m_preview) m_preview->clear();
}

void DrawLayer::cancel() {
    this->clearState();
    this->updatePreview();
}

float DrawLayer::brushWidth() const {
    double value = 5.0;
    if (auto mod = Mod::get()) {
        value = mod->getSettingValue<double>("brush-width");
    }
    return static_cast<float>(std::clamp(value, 0.5, 80.0));
}

double DrawLayer::selectTolerance() const {
    double tolerance = 0.10;
    if (auto* mod = Mod::get()) {
        if (mod->hasSetting("magic-select-tolerance")) {
            tolerance = static_cast<double>(
                mod->getSettingValue<int64_t>("magic-select-tolerance")) / 100.0;
        }
    }
    return std::clamp(tolerance, 0.0, 1.0);
}

cocos2d::ccColor3B DrawLayer::previewColor() const {
    if (auto* editorLayer = LevelEditorLayer::get()) {
        if (editorLayer->m_levelSettings && editorLayer->m_levelSettings->m_effectManager) {
            if (auto* action = editorLayer->m_levelSettings->m_effectManager->getColorAction(m_colorID)) {
                return action->m_fromColor;
            }
        }
    }
    return {255, 255, 255};
}

cocos2d::CCPoint DrawLayer::applySnapping(cocos2d::CCPoint const& point, bool hasPrevious) const {
    cocos2d::CCPoint result = point;
    auto* keyboard = CCKeyboardDispatcher::get();
    if (!keyboard) return result;

    if (keyboard->getAltKeyPressed()) {
        result.x = static_cast<float>(std::round(result.x / kGridSize) * kGridSize);
        result.y = static_cast<float>(std::round(result.y / kGridSize) * kGridSize);
    } else if (hasPrevious && !m_points.empty() && keyboard->getShiftKeyPressed()) {
        auto const& previous = m_points.back();
        double const dx = std::abs(result.x - previous.x);
        double const dy = std::abs(result.y - previous.y);
        if (dx > dy) {
            result.y = static_cast<float>(previous.y);
        } else {
            result.x = static_cast<float>(previous.x);
        }
    }

    return result;
}

void DrawLayer::handleTouchStart(cocos2d::CCPoint const& point) {
    if (m_mode == Mode::None) return;

    auto const snapped = this->applySnapping(point, !m_points.empty());

    if (m_mode == Mode::Eraser) {
        m_eraserPos = Vec2{point.x, point.y};
        m_dragging = true;
        this->eraseAt(m_eraserPos);
        this->updatePreview();
        return;
    }

    if (m_mode == Mode::Eyedropper) {
        this->pickColorAt(Vec2{point.x, point.y});
        return;
    }

    if (m_mode == Mode::PaintBucket) {
        this->paintBucketAt(Vec2{point.x, point.y});
        return;
    }

    if (m_mode == Mode::MagicSelect) {
        m_points.clear();
        m_points.emplace_back(point.x, point.y);
        m_dragging = true;
        this->updatePreview();
        return;
    }

    if (m_mode == Mode::Brush || m_mode == Mode::CustomBrush || m_mode == Mode::Lasso) {
        m_points.clear();
        m_points.emplace_back(snapped.x, snapped.y);
        m_stabilizedPoint = m_points.back();
        m_hasStabilizedPoint = true;
        m_dragging = true;
        this->updatePreview();
        return;
    }

    if (m_mode == Mode::Line || m_mode == Mode::Ellipse) {
        m_points.clear();
        m_points.emplace_back(snapped.x, snapped.y);
        m_points.emplace_back(snapped.x, snapped.y);
        m_dragging = true;
        this->updatePreview();
        return;
    }

    if (m_mode == Mode::Curve) {
        m_points.emplace_back(snapped.x, snapped.y);
        m_dragging = true;
        this->updatePreview();
        return;
    }

    if (m_mode == Mode::Polygon) {
        if (m_points.size() >= 3) {
            Vec2 const first = m_points.front();
            double const dx = snapped.x - first.x;
            double const dy = snapped.y - first.y;
            if (std::sqrt(dx * dx + dy * dy) <= 14.0) {
                this->finishPolygon();
                return;
            }
        }

        m_points.emplace_back(snapped.x, snapped.y);
        m_dragging = true;
        this->updatePreview();
    }
}

void DrawLayer::handleTouchMove(cocos2d::CCPoint const& point) {
    if (m_mode == Mode::None || !m_dragging) return;

    if (m_mode == Mode::Eraser) {
        m_eraserPos = Vec2{point.x, point.y};
        this->eraseAt(m_eraserPos);
        this->updatePreview();
        return;
    }

    if (m_mode == Mode::MagicSelect) {
        Vec2 const next{point.x, point.y};
        if (m_points.empty() || next.distanceTo(m_points.back()) >= 3.0) {
            m_points.push_back(next);
            this->updatePreview();
        }
        return;
    }

    if (m_points.empty()) return;

    auto const snapped = this->applySnapping(point, true);

    if (m_mode == Mode::Brush || m_mode == Mode::CustomBrush || m_mode == Mode::Lasso) {
        Vec2 const next = this->applyStabilizer(Vec2{snapped.x, snapped.y});
        double const minStep = (m_mode == Mode::Lasso) ? 2.5 : (m_mode == Mode::CustomBrush ? 4.0 : 1.0);
        if (next.distanceTo(m_points.back()) >= minStep) {
            m_points.push_back(next);
            this->updatePreview();
        }
        return;
    }

    if (m_mode == Mode::Ellipse && m_points.size() >= 2) {
        auto* kb = CCKeyboardDispatcher::get();
        if (kb && kb->getShiftKeyPressed()) {
            double const d = std::max(std::abs(snapped.x - m_points.front().x),
                                      std::abs(snapped.y - m_points.front().y));
            double const sx = (snapped.x >= m_points.front().x) ? 1.0 : -1.0;
            double const sy = (snapped.y >= m_points.front().y) ? 1.0 : -1.0;
            m_points.back() = Vec2{m_points.front().x + sx * d, m_points.front().y + sy * d};
        } else {
            m_points.back() = Vec2{snapped.x, snapped.y};
        }
        this->updatePreview();
        return;
    }

    m_points.back() = Vec2{snapped.x, snapped.y};
    this->updatePreview();
}

void DrawLayer::handleTouchEnd(cocos2d::CCPoint const& point) {
    if (m_mode == Mode::None || !m_dragging) return;

    if (m_mode == Mode::Eraser) {
        m_dragging = false;
        if (m_preview) m_preview->clear();
        return;
    }

    if (m_mode == Mode::Eyedropper) {
        m_dragging = false;
        return;
    }

    if (m_mode == Mode::MagicSelect) {
        m_dragging = false;
        this->magicSelectLoop(Vec2{point.x, point.y});
        this->clearState();
        this->updatePreview();
        return;
    }

    auto const snapped = this->applySnapping(point, true);
    if (!m_points.empty()) {
        if (m_mode == Mode::Ellipse && m_points.size() >= 2) {
            auto* kb = CCKeyboardDispatcher::get();
            if (kb && kb->getShiftKeyPressed()) {
                double const d = std::max(std::abs(snapped.x - m_points.front().x),
                                          std::abs(snapped.y - m_points.front().y));
                double const sx = (snapped.x >= m_points.front().x) ? 1.0 : -1.0;
                double const sy = (snapped.y >= m_points.front().y) ? 1.0 : -1.0;
                m_points.back() = Vec2{m_points.front().x + sx * d, m_points.front().y + sy * d};
            } else {
                m_points.back() = Vec2{snapped.x, snapped.y};
            }
        } else {
            m_points.back() = Vec2{snapped.x, snapped.y};
        }
    }
    m_dragging = false;

    if (m_mode == Mode::Brush || m_mode == Mode::CustomBrush || m_mode == Mode::Line) {
        if (m_points.size() >= 2 && m_points.front().distanceTo(m_points.back()) >= 0.5) {
            if (m_mode == Mode::CustomBrush) this->bakeCustomBrush();
            else this->bakeBrush();
        } else {
            this->clearState();
            this->updatePreview();
        }
        return;
    }

    if (m_mode == Mode::Lasso) {
        if (m_points.size() >= 3) {
            m_mode = Mode::Polygon;
            this->finishPolygon();
            m_mode = Mode::Lasso;
        } else {
            this->clearState();
            this->updatePreview();
        }
        return;
    }

    if (m_mode == Mode::Ellipse) {
        if (m_points.size() >= 2) {
            this->bakeEllipse();
        } else {
            this->clearState();
            this->updatePreview();
        }
        return;
    }

    this->updatePreview();
}

void DrawLayer::bakeCustomBrush() {
    auto* editorLayer = LevelEditorLayer::get();
    if (!editorLayer) { this->clearState(); return; }
    auto* mod = Mod::get();
    int const objectID = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("custom-brush-object-id")), 1, 100000);
    float const scale = std::clamp(static_cast<float>(mod->getSettingValue<double>("custom-brush-scale")), 0.1f, 5.f);
    double const spacing = std::clamp(mod->getSettingValue<double>("custom-brush-spacing"), 2.0, 120.0);
    bool const followAngle = mod->getSettingValue<bool>("custom-brush-rotate");
    auto const points = simplifyOpen(m_points, std::max(0.5, spacing * 0.15));
    auto* created = CCArray::create();
    auto stampPath = [&](std::vector<Vec2> const& path) {
      auto stamp = [&](Vec2 const& p, Vec2 const& direction) {
        auto* object = editorLayer->createObject(objectID, {static_cast<float>(p.x), static_cast<float>(p.y)}, false);
        if (!object) return;
        object->setScale(scale);
        if (followAngle) object->setRotation(static_cast<float>(std::atan2(direction.y, direction.x) * 180.0 / 3.141592653589793));
        if (object->m_baseColor) object->m_baseColor->m_colorID = m_colorID;
        if (object->m_detailColor) object->m_detailColor->m_colorID = m_colorID;
        if (object->m_baseColor || object->m_detailColor) object->m_updateParents = true;
        created->addObject(object);
      };
      if (path.size() < 2) return;
      Vec2 const firstDirection = path[1] - path[0];
      stamp(path.front(), firstDirection);
      double carry = spacing;
      for (size_t i = 1; i < path.size(); ++i) {
        Vec2 const delta = path[i] - path[i - 1];
        double const len = delta.length();
        if (len < 1e-6) continue;
        for (; carry <= len; carry += spacing) {
          double const t = carry / len;
          Vec2 const p = path[i - 1] + delta * t;
          stamp(p, delta);
        }
        carry -= len;
      }
    };
    stampPath(points);
    if (m_mirror) {
      std::vector<Vec2> mirrored; mirrored.reserve(points.size());
      for (auto const& p : points) mirrored.push_back(this->mirrorPoint(p));
      stampPath(mirrored);
    }
    if (created->count()) finalizeObjects(editorLayer, created);
    this->clearState(); this->updatePreview();
}

void DrawLayer::bakeBrush() {
    if (m_points.size() < 2) {
        this->clearState();
        return;
    }

    auto* editorLayer = LevelEditorLayer::get();
    if (!editorLayer) {
        this->clearState();
        return;
    }

    m_colorID = static_cast<int>(Mod::get()->getSettingValue<int64_t>("brush-color-id"));

    std::vector<Vec2> stroke = m_points;
    if (m_stabilizer && m_mode == Mode::Brush && stroke.size() >= 4) {
        // One moving-average pass + one Chaikin corner-smoothing pass for silky strokes.
        std::vector<Vec2> avg = stroke;
        for (size_t i = 1; i + 1 < stroke.size(); ++i) {
            avg[i] = stroke[i - 1] * 0.2 + stroke[i] * 0.6 + stroke[i + 1] * 0.2;
        }
        std::vector<Vec2> chaikin;
        chaikin.reserve(avg.size() * 2);
        chaikin.push_back(avg.front());
        for (size_t i = 0; i + 1 < avg.size(); ++i) {
            chaikin.push_back(avg[i] * 0.75 + avg[i + 1] * 0.25);
            chaikin.push_back(avg[i] * 0.25 + avg[i + 1] * 0.75);
        }
        chaikin.push_back(avg.back());
        stroke = std::move(chaikin);
    }

    auto const simplified = simplifyOpen(stroke, (m_mode == Mode::Brush) ? 0.35 : 0.6);
    if (simplified.size() < 2) {
        this->clearState();
        return;
    }

    auto* created = CCArray::create();
    auto result = addPolyline(
        editorLayer,
        simplified,
        this->brushWidth(),
        m_colorID,
        created
    );

    if (result && m_mirror) {
        std::vector<Vec2> mirrored;
        mirrored.reserve(simplified.size());
        for (auto const& pt : simplified) mirrored.push_back(this->mirrorPoint(pt));
        (void)addPolyline(editorLayer, mirrored, this->brushWidth(), m_colorID, created);
    }

    if (!result) {
        Notification::create(result.unwrapErr(), NotificationIcon::Error)->show();
    } else {
        finalizeObjects(editorLayer, created);
    }

    this->clearState();
    this->updatePreview();
}

void DrawLayer::bakeEllipse() {
    if (m_points.size() < 2) {
        this->clearState();
        this->updatePreview();
        return;
    }
    auto* editorLayer = LevelEditorLayer::get();
    if (!editorLayer) {
        this->clearState();
        return;
    }

    m_colorID = static_cast<int>(Mod::get()->getSettingValue<int64_t>("brush-color-id"));
    Vec2 const center = m_points.front();
    double const rx = std::abs(m_points.back().x - center.x);
    double const ry = std::abs(m_points.back().y - center.y);
    if (rx < 0.25 || ry < 0.25) {
        this->clearState();
        this->updatePreview();
        return;
    }

    auto* created = CCArray::create();
    auto res = addEllipseObject(editorLayer, center, rx, ry, 0.0, m_colorID);
    if (res) {
        created->addObject(res.unwrap());
        if (m_mirror) {
            if (auto mres = addEllipseObject(editorLayer, this->mirrorPoint(center), rx, ry, 0.0, m_colorID)) {
                created->addObject(mres.unwrap());
            }
        }
        finalizeObjects(editorLayer, created);
    } else {
        Notification::create(res.unwrapErr(), NotificationIcon::Error)->show();
    }

    this->clearState();
    this->updatePreview();
}

void DrawLayer::pickColorAt(Vec2 const& point) {
    auto* editorLayer = LevelEditorLayer::get();
    if (!editorLayer || !editorLayer->m_objects) return;

    GameObject* best = nullptr;
    double bestDistSq = 60.0 * 60.0;
    for (unsigned int i = 0; i < editorLayer->m_objects->count(); ++i) {
        auto* obj = static_cast<GameObject*>(editorLayer->m_objects->objectAtIndex(i));
        if (!obj) continue;
        auto const pos = obj->getPosition();
        double const dx = static_cast<double>(pos.x) - point.x;
        double const dy = static_cast<double>(pos.y) - point.y;
        double const dSq = dx * dx + dy * dy;
        if (dSq < bestDistSq) {
            bestDistSq = dSq;
            best = obj;
        }
    }

    if (!best) {
        Notification::create("No object nearby to pick colour from.", NotificationIcon::Warning)->show();
        return;
    }

    int picked = 0;
    if (best->m_baseColor && best->m_baseColor->m_colorID > 0) {
        picked = best->m_baseColor->m_colorID;
    } else if (best->m_detailColor && best->m_detailColor->m_colorID > 0) {
        picked = best->m_detailColor->m_colorID;
    }
    if (picked > 0) {
        m_colorID = picked;
        if (auto* mod = Mod::get()) {
            mod->setSettingValue<int64_t>("brush-color-id", picked);
        }
        Notification::create(fmt::format("Picked colour channel {}", picked), NotificationIcon::Success)->show();
    }
}

void DrawLayer::paintBucketAt(Vec2 const& point) {
    auto* editorLayer = LevelEditorLayer::get();
    if (!editorLayer) return;

    if (auto* mod = Mod::get()) {
        m_colorID = static_cast<int>(mod->getSettingValue<int64_t>("brush-color-id"));
    }

    auto result = paintBucketFill(editorLayer, point, m_colorID, m_mirror, m_mirrorX);
    if (!result) {
        Notification::create(result.unwrapErr(), NotificationIcon::Error)->show();
        return;
    }
    Notification::create(
        fmt::format("Filled {} objects", result.unwrap()),
        NotificationIcon::Success
    )->show();
}

void DrawLayer::magicSelectAtPoint(Vec2 const& point) {
    auto* editorLayer = LevelEditorLayer::get();
    if (!editorLayer) return;

    auto result = magicSelectAt(editorLayer, point, this->selectTolerance());
    if (!result) {
        Notification::create(result.unwrapErr(), NotificationIcon::Error)->show();
        return;
    }
    int const count = result.unwrap();
    if (count > 0) {
        Notification::create(
            fmt::format("Magic Select: {} objects", count),
            NotificationIcon::Success
        )->show();
    } else {
        Notification::create("Nothing selected.", NotificationIcon::Warning)->show();
    }
}

void DrawLayer::magicSelectLoop(Vec2 const& fallbackPoint) {
    auto* editorLayer = LevelEditorLayer::get();
    if (!editorLayer) return;

    std::vector<Vec2> const loop = m_points;
    Vec2 clickPoint = fallbackPoint;
    if (!loop.empty()) clickPoint = loop.front();

    double twiceArea = 0.0;
    if (loop.size() >= 3) {
        for (size_t i = 0; i < loop.size(); ++i)
            twiceArea += loop[i].cross(loop[(i + 1) % loop.size()]);
    }
    double const area = std::abs(twiceArea) * 0.5;

    // A quick tap is the colour-connected Magic Wand. A deliberate loop is a
    // lasso that selects every object whose centre it surrounds.
    if (loop.size() >= 4 && area >= 64.0) {
        auto result = selectObjectsInPolygon(editorLayer, loop);
        if (!result) {
            Notification::create(result.unwrapErr(), NotificationIcon::Error)->show();
            return;
        }
        int const count = result.unwrap();
        if (count > 0) {
            Notification::create(
                fmt::format("Selected {} objects", count),
                NotificationIcon::Success
            )->show();
        } else {
            Notification::create("No objects inside the loop.", NotificationIcon::Warning)->show();
        }
        return;
    }

    this->magicSelectAtPoint(clickPoint);
}

void DrawLayer::eraseAt(Vec2 const& point) {
    auto* editorLayer = LevelEditorLayer::get();
    if (!editorLayer || !editorLayer->m_objects) return;

    double const radius = std::max(10.0, static_cast<double>(this->brushWidth()) * 1.5);
    double const radiusSq = radius * radius;
    std::vector<GameObject*> toRemove;

    for (unsigned int i = 0; i < editorLayer->m_objects->count(); ++i) {
        auto* obj = static_cast<GameObject*>(editorLayer->m_objects->objectAtIndex(i));
        if (!obj) continue;
        auto const pos = obj->getPosition();
        double const dx = static_cast<double>(pos.x) - point.x;
        double const dy = static_cast<double>(pos.y) - point.y;
        if (dx * dx + dy * dy <= radiusSq) {
            toRemove.push_back(obj);
        }
    }

    for (auto* obj : toRemove) {
        editorLayer->removeObject(obj, false);
    }
}

void DrawLayer::finishPolygon() {
    if (m_points.size() < 2) {
        this->clearState();
        this->updatePreview();
        return;
    }

    auto* editorLayer = LevelEditorLayer::get();
    if (!editorLayer) {
        this->clearState();
        return;
    }

    m_colorID = static_cast<int>(Mod::get()->getSettingValue<int64_t>("brush-color-id"));

    auto* created = CCArray::create();
    geode::Result<> result = Ok();
    if (m_mode == Mode::Curve) {
        auto const sampled = sampleCatmullRom(m_points);
        auto const simplified = simplifyOpen(sampled, 0.35);
        result = addPolyline(editorLayer, simplified, this->brushWidth(), m_colorID, created);
        if (result && m_mirror) {
            std::vector<Vec2> mirrored;
            mirrored.reserve(simplified.size());
            for (auto const& pt : simplified) mirrored.push_back(this->mirrorPoint(pt));
            (void)addPolyline(editorLayer, mirrored, this->brushWidth(), m_colorID, created);
        }
    } else {
        auto const pts = (m_points.size() > 24) ? simplifyOpen(m_points, 0.8) : m_points;
        if (pts.size() < 3) {
            this->clearState();
            this->updatePreview();
            return;
        }
        Polygon polygon;
        polygon.outer = pts;
        result = addFilledPolygon(editorLayer, polygon, m_colorID, created, 12000);
        if (result && m_mirror) {
            Polygon mirroredPoly;
            mirroredPoly.outer.reserve(pts.size());
            for (auto const& pt : pts) mirroredPoly.outer.push_back(this->mirrorPoint(pt));
            (void)addFilledPolygon(editorLayer, mirroredPoly, m_colorID, created, 12000);
        }
    }

    if (!result) {
        Notification::create(result.unwrapErr(), NotificationIcon::Error)->show();
    } else {
        finalizeObjects(editorLayer, created);
    }

    this->clearState();
    this->updatePreview();
}

void DrawLayer::updatePreview() {
    if (!m_preview) return;
    m_preview->clear();

    if (m_mirror && m_mode != Mode::None && m_mode != Mode::Eraser &&
        m_mode != Mode::Eyedropper && m_mode != Mode::MagicSelect) {
        m_preview->drawSegment(
            {static_cast<float>(m_mirrorX), -4000.f},
            {static_cast<float>(m_mirrorX), 4000.f},
            0.8f,
            ccc4f(0.35f, 0.85f, 1.0f, 0.45f)
        );
    }

    if (m_mode == Mode::Eraser) {
        if (!m_dragging) return;
        float const radius = std::max(10.0f, this->brushWidth() * 1.5f);
        m_preview->drawCircle(toCCPoint(m_eraserPos), radius, ccc4f(1.0f, 0.25f, 0.25f, 0.25f), 1.5f, ccc4f(1.0f, 0.35f, 0.35f, 0.9f), 24);
        return;
    }

    if (m_mode == Mode::MagicSelect) {
        if (m_points.empty()) return;
        ccColor4F const selectColor = ccc4f(0.45f, 0.90f, 1.0f, 0.92f);
        for (size_t i = 0; i + 1 < m_points.size(); ++i) {
            m_preview->drawSegment(toCCPoint(m_points[i]), toCCPoint(m_points[i + 1]), 1.2f, selectColor);
        }
        for (auto const& pt : m_points) {
            m_preview->drawDot(toCCPoint(pt), 2.5f, selectColor);
        }
        return;
    }

    if (m_points.empty()) return;

    auto color = ccc4FFromccc3B(this->previewColor());
    color.a = 0.95f;

    auto drawMirroredSegments = [&](std::vector<Vec2> const& pts, float radius, ccColor4F col, bool closed) {
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            m_preview->drawSegment(toCCPoint(pts[i]), toCCPoint(pts[i + 1]), radius, col);
            if (m_mirror) {
                m_preview->drawSegment(toCCPoint(this->mirrorPoint(pts[i])), toCCPoint(this->mirrorPoint(pts[i + 1])), radius, col);
            }
        }
        if (closed && pts.size() >= 3) {
            m_preview->drawSegment(toCCPoint(pts.back()), toCCPoint(pts.front()), radius, col);
            if (m_mirror) {
                m_preview->drawSegment(toCCPoint(this->mirrorPoint(pts.back())), toCCPoint(this->mirrorPoint(pts.front())), radius, col);
            }
        }
    };

    if (m_mode == Mode::Brush || m_mode == Mode::CustomBrush || m_mode == Mode::Line) {
        float const radius = this->brushWidth() * 0.5f;
        drawMirroredSegments(m_points, radius, color, false);
        if (m_points.size() == 1) {
            m_preview->drawDot(toCCPoint(m_points.front()), radius, color);
        }
        return;
    }

    if (m_mode == Mode::Lasso) {
        drawMirroredSegments(m_points, 1.2f, color, true);
        return;
    }

    if (m_mode == Mode::Ellipse && m_points.size() >= 2) {
        Vec2 const c = m_points.front();
        double const rx = std::abs(m_points.back().x - c.x);
        double const ry = std::abs(m_points.back().y - c.y);
        std::vector<Vec2> ring;
        ring.reserve(32);
        for (int i = 0; i < 32; ++i) {
            double const a = i * (2.0 * 3.14159265358979 / 32.0);
            ring.push_back({c.x + rx * std::cos(a), c.y + ry * std::sin(a)});
        }
        drawMirroredSegments(ring, 1.2f, color, true);
        return;
    }

    if (m_mode == Mode::Curve) {
        float const radius = this->brushWidth() * 0.5f;
        auto const sampled = sampleCatmullRom(m_points);
        drawMirroredSegments(sampled, radius, color, false);
        for (size_t i = 0; i < m_points.size(); ++i) {
            m_preview->drawDot(toCCPoint(m_points[i]), 3.5f, ccc4FFromccc3B(ccc3(120, 220, 255)));
        }
        return;
    }

    if (m_mode == Mode::Polygon) {
        drawMirroredSegments(m_points, 1.2f, color, m_points.size() >= 3);
        for (size_t i = 0; i < m_points.size(); ++i) {
            bool const first = i == 0;
            float const radius = first ? 6.0f : 3.5f;
            auto dotColor = first ? ccc4FFromccc3B(ccc3(120, 255, 150)) : color;
            m_preview->drawDot(toCCPoint(m_points[i]), radius, dotColor);
        }
    }
}

} // namespace dt
