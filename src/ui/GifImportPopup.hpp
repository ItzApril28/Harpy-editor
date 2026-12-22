#pragma once

#include <Geode/Geode.hpp>

#include "../geom/Polygonizer.hpp"
#include "../gif/GifLoader.hpp"

namespace dt {

// Shows the decoded GIF and lets the user pick a frame, then bakes that frame
// into fill objects at the centre of the current editor view.
class GifImportPopup : public geode::Popup {
public:
  static GifImportPopup *create(GifData data);

  bool init(GifData data);

private:
  void refreshPreview();
  VectorizeOptions previewOptions() const;
  void onPrevious(CCObject *sender);
  void onNext(CCObject *sender);
  void onToggleColor(CCObject *sender);
  void onTogglePixelated(CCObject *sender);
  void onToggleCutout(CCObject *sender);
  void onEditMask(CCObject *sender);
  void onLessTolerance(CCObject *sender);
  void onMoreTolerance(CCObject *sender);
  void onLessWidth(CCObject *sender);
  void onMoreWidth(CCObject *sender);
  void onCycleLimit(CCObject *sender);
  void onToggleAnimate(CCObject *sender);
  void onAnimFramesSlider(CCObject *sender);
  void updateAnimateUI();
  void onImport(CCObject *sender);
  void onCancel(CCObject *sender);

  GifData m_gif;
  std::size_t m_frameIndex = 0;
  bool m_preserveColors = true;
  bool m_pixelated = false;
  bool m_cutout = false;
  bool m_animate = false;
  int m_animateFrames = 12;
  int m_colorTolerance = 24;
  int m_maxObjects = 5000;
  double m_widthUnits = 300.0;
  bool m_smartOptimize = false;

  cocos2d::CCSprite *m_preview = nullptr;
  cocos2d::CCLabelBMFont *m_frameLabel = nullptr;
  cocos2d::CCLabelBMFont *m_infoLabel = nullptr;
  cocos2d::CCLabelBMFont *m_dimensionsLabel = nullptr;
  cocos2d::CCLabelBMFont *m_animFramesLabel = nullptr;
  cocos2d::CCLabelBMFont *m_staticHintLabel = nullptr;
  cocos2d::CCLabelBMFont *m_tolLabel = nullptr;
  cocos2d::CCLabelBMFont *m_widthLabel = nullptr;
  cocos2d::CCNode *m_previewHolder = nullptr;
  ButtonSprite *m_colorBtnSprite = nullptr;
  ButtonSprite *m_pixelBtnSprite = nullptr;
  ButtonSprite *m_cutoutBtnSprite = nullptr;
  ButtonSprite *m_limitBtnSprite = nullptr;
  ButtonSprite *m_animateBtnSprite = nullptr;
  Slider *m_animFramesSlider = nullptr;
};

} // namespace dt