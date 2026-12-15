#pragma once

#include <Geode/Geode.hpp>

#include "../geom/Types.hpp"

#include <vector>

namespace dt {

// Lives inside LevelEditorLayer::m_objectLayer, so all of its coordinates are
// object-layer coordinates and line up with the game objects it creates.
class DrawLayer : public cocos2d::CCNode {
public:
    enum class Mode {
        None,
        Brush,
        CustomBrush,
        Line,
        Curve,
        Lasso,
        Polygon,
        Ellipse,
        Eraser,
        Eyedropper,
    };

    static DrawLayer* create();

    bool init() override;

    void setMode(Mode mode);
    Mode getMode() const { return m_mode; }
    bool isActive() const { return m_mode != Mode::None; }

    void setMirror(bool enabled, double mirrorX = 0.0);
    bool isMirror() const { return m_mirror; }
    double getMirrorX() const { return m_mirrorX; }

    void setColorID(int colorID) { m_colorID = colorID; }
    int getColorID() const { return m_colorID; }

    void handleTouchStart(cocos2d::CCPoint const& point);
    void handleTouchMove(cocos2d::CCPoint const& point);
    void handleTouchEnd(cocos2d::CCPoint const& point);

    bool canFinishPolygon() const {
        return (m_mode == Mode::Polygon && m_points.size() >= 3) ||
               (m_mode == Mode::Curve && m_points.size() >= 2);
    }
    void finishPolygon();
    void cancel();

    int getPointCount() const { return static_cast<int>(m_points.size()); }

private:
    void updatePreview();
    void bakeBrush();
    void bakeCustomBrush();
    void bakeEllipse();
    void pickColorAt(Vec2 const& point);
    void eraseAt(Vec2 const& point);
    void clearState();
    cocos2d::ccColor3B previewColor() const;
    float brushWidth() const;
    cocos2d::CCPoint applySnapping(cocos2d::CCPoint const& point, bool hasPrevious) const;
    Vec2 mirrorPoint(Vec2 const& point) const;

    cocos2d::CCDrawNode* m_preview = nullptr;
    Mode m_mode = Mode::None;
    std::vector<Vec2> m_points;
    Vec2 m_eraserPos{};
    bool m_dragging = false;
    bool m_mirror = false;
    double m_mirrorX = 0.0;
    int m_colorID = 1011;
};

} // namespace dt
