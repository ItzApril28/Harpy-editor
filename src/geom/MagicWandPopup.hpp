#pragma once

#include <Geode/Geode.hpp>

#if __has_include("Polygonizer.hpp")
#include "Polygonizer.hpp"
#elif __has_include("../geom/Polygonizer.hpp")
#include "../geom/Polygonizer.hpp"
#elif __has_include("geom/Polygonizer.hpp")
#include "geom/Polygonizer.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace dt {

// Implemented in Polygonizer.cpp
void magicWandFloodSelect(Image const &image, int seedX, int seedY,
                          int tolerance, bool contiguous,
                          std::vector<std::uint8_t> &outSelection);
void expandSelection(std::vector<std::uint8_t> &selection, int width,
                     int height, int radius);
Image renderMagicWandOverlay(Image const &source,
                             std::vector<std::uint8_t> const &alphaMask,
                             std::vector<std::uint8_t> const &selection,
                             int animPhase);

// Interactive pixel-accurate canvas with pan, zoom, Magic Wand tap-select,
// and freehand selection brush gestures.
class MagicWandCanvas : public cocos2d::CCLayer {
public:
  using PixelTapCallback = std::function<void(int px, int py, bool isDrag)>;

  static MagicWandCanvas *create(cocos2d::CCSize viewSize,
                                 PixelTapCallback onPixelAction) {
    auto *ret = new MagicWandCanvas();
    if (ret && ret->init(viewSize, std::move(onPixelAction))) {
      ret->autorelease();
      return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
  }

  void setImageData(Image const &previewImage) {
    m_imgWidth = previewImage.width;
    m_imgHeight = previewImage.height;
    if (m_imgWidth <= 0 || m_imgHeight <= 0 || previewImage.rgba.empty())
      return;

    auto *tex = new cocos2d::CCTexture2D();
    if (!tex->initWithData(previewImage.rgba.data(),
                           cocos2d::kCCTexture2DPixelFormat_RGBA8888,
                           m_imgWidth, m_imgHeight,
                           cocos2d::CCSizeMake(m_imgWidth, m_imgHeight))) {
      tex->release();
      return;
    }

    // Crisp nearest-neighbor sampling so pixel boundaries stay sharp when zoomed
    cocos2d::ccTexParams params{GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE,
                                GL_CLAMP_TO_EDGE};
    tex->setTexParameters(&params);

    if (!m_sprite) {
      m_sprite = cocos2d::CCSprite::createWithTexture(tex);
      auto *stencil = cocos2d::CCLayerColor::create(
          {255, 255, 255, 255}, this->getContentSize().width,
          this->getContentSize().height);
      stencil->setPosition(cocos2d::CCPointZero);
      auto *clip = cocos2d::CCClippingNode::create(stencil);
      clip->setContentSize(this->getContentSize());
      clip->setPosition(cocos2d::CCPointZero);
      clip->addChild(m_sprite, 1);
      this->addChild(clip, 1);
      fitToView();
    } else {
      m_sprite->setTexture(tex);
      auto const cs = m_sprite->getContentSize();
      m_sprite->setTextureRect(cocos2d::CCRectMake(0.f, 0.f, cs.width, cs.height));
    }
    tex->release();
  }

  void setPanMode(bool panMode) { m_panMode = panMode; }
  bool isPanMode() const { return m_panMode; }

  void fitToView() {
    if (!m_sprite || m_imgWidth <= 0 || m_imgHeight <= 0)
      return;
    auto const size = this->getContentSize();
    auto const cs = m_sprite->getContentSize();
    float const sx = (size.width - 12.f) / std::max(1.f, cs.width);
    float const sy = (size.height - 12.f) / std::max(1.f, cs.height);
    m_baseScale = std::max(0.1f, std::min(sx, sy));
    m_zoom = 1.f;
    m_panOffset = cocos2d::CCPointZero;
    applyCanvasTransform();
  }

  void adjustZoom(float factor) {
    m_zoom = std::clamp(m_zoom * factor, 0.75f, 8.0f);
    applyCanvasTransform();
  }

protected:
  bool init(cocos2d::CCSize viewSize, PixelTapCallback onPixelAction) {
    if (!CCLayer::init())
      return false;
    this->setContentSize(viewSize);
    this->ignoreAnchorPointForPosition(false);
    this->setAnchorPoint({0.5f, 0.5f});
    this->setTouchEnabled(true);
    m_onPixelAction = std::move(onPixelAction);

    // Dark framing border around the interactive preview viewport
    auto *bg = cocos2d::CCLayerColor::create({22, 26, 36, 255}, viewSize.width,
                                             viewSize.height);
    bg->setPosition(cocos2d::CCPointZero);
    this->addChild(bg, 0);

    return true;
  }

  void registerWithTouchDispatcher() override {
    cocos2d::CCDirector::get()->getTouchDispatcher()->addTargetedDelegate(
        this, -504, true);
  }

  bool ccTouchBegan(cocos2d::CCTouch *touch, cocos2d::CCEvent *) override {
    if (!this->isVisible() || !m_sprite)
      return false;
    auto const local = this->convertTouchToNodeSpace(touch);
    auto const size = this->getContentSize();
    if (local.x < 0.f || local.y < 0.f || local.x > size.width ||
        local.y > size.height) {
      return false;
    }

    m_lastTouch = local;
    if (!m_panMode) {
      dispatchPixelAt(local, false);
    }
    return true;
  }

  void ccTouchMoved(cocos2d::CCTouch *touch, cocos2d::CCEvent *) override {
    if (!m_sprite)
      return;
    auto const local = this->convertTouchToNodeSpace(touch);
    if (m_panMode) {
      m_panOffset.x += (local.x - m_lastTouch.x);
      m_panOffset.y += (local.y - m_lastTouch.y);
      applyCanvasTransform();
    } else {
      dispatchPixelAt(local, true);
    }
    m_lastTouch = local;
  }

private:
  void applyCanvasTransform() {
    if (!m_sprite)
      return;
    auto const size = this->getContentSize();
    m_sprite->setScale(m_baseScale * m_zoom);
    m_sprite->setPosition({size.width * 0.5f + m_panOffset.x,
                           size.height * 0.5f + m_panOffset.y});
  }

  void dispatchPixelAt(cocos2d::CCPoint localCanvasPos, bool isDrag) {
    if (!m_sprite || !m_onPixelAction || m_imgWidth <= 0 || m_imgHeight <= 0)
      return;
    auto const worldPos = this->convertToWorldSpace(localCanvasPos);
    auto const spriteLocal = m_sprite->convertToNodeSpace(worldPos);
    auto const cs = m_sprite->getContentSize();
    float const scaleX = static_cast<float>(m_imgWidth) / std::max(1.f, cs.width);
    float const scaleY = static_cast<float>(m_imgHeight) / std::max(1.f, cs.height);
    int const px = static_cast<int>(std::floor(spriteLocal.x * scaleX));
    // Cocos2d texture Y=0 is bottom; Image RGBA Y=0 is top.
    int const py =
        m_imgHeight - 1 - static_cast<int>(std::floor(spriteLocal.y * scaleY));
    if (px >= 0 && py >= 0 && px < m_imgWidth && py < m_imgHeight) {
      m_onPixelAction(px, py, isDrag);
    }
  }

  cocos2d::CCSprite *m_sprite = nullptr;
  PixelTapCallback m_onPixelAction;
  cocos2d::CCPoint m_panOffset = cocos2d::CCPointZero;
  cocos2d::CCPoint m_lastTouch = cocos2d::CCPointZero;
  int m_imgWidth = 0;
  int m_imgHeight = 0;
  float m_baseScale = 1.f;
  float m_zoom = 1.f;
  bool m_panMode = false;
};

// ibisPaint X style Magic Wand Background Editor Popup.
// Lets the user tap/drag to select background pockets with Magic Wand or
// freehand brush, expand/contract the marquee, erase or restore regions,
// and return a cleanly masked Image with updated alpha channel.
class MagicWandPopup : public geode::Popup {
public:
  using ApplyCallback = std::function<void(Image const &editedImage)>;

  enum class ToolMode { Wand, BrushAdd, BrushSub, Pan };
  enum class CombineMode { Replace, Add, Subtract };

  static MagicWandPopup *create(Image sourceImage, ApplyCallback onApply) {
    auto *ret = new MagicWandPopup();
    if (ret && ret->init(std::move(sourceImage), std::move(onApply))) {
      ret->autorelease();
      return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
  }

protected:
  bool init(Image sourceImage, ApplyCallback onApply) {
    if (!Popup::init(455.f, 305.f))
      return false;

    this->setTitle("Magic Wand Background Editor");
    m_source = std::move(sourceImage);
    m_onApply = std::move(onApply);

    size_t const count =
        static_cast<size_t>(m_source.width) * m_source.height;
    m_alphaMask.resize(count, 255);
    for (size_t i = 0; i < count; ++i) {
      m_alphaMask[i] = m_source.rgba[i * 4 + 3];
    }
    m_selection.assign(count, 0);

    auto const winSize = m_mainLayer->getContentSize();

    // --- Interactive Canvas Viewport (left/center) ---
    m_canvas = MagicWandCanvas::create(
        {248.f, 206.f},
        [this](int px, int py, bool isDrag) { onCanvasPixel(px, py, isDrag); });
    m_canvas->setPosition({142.f, 152.f});
    m_mainLayer->addChild(m_canvas, 2);

    // --- Right Control Panel: Tool Modes, Wand Settings & Actions ---
    auto *menu = cocos2d::CCMenu::create();
    menu->setPosition(cocos2d::CCPointZero);
    m_mainLayer->addChild(menu, 5);

    auto makePillBtn = [&](char const *text, float scale, float x, float y,
                           cocos2d::SEL_MenuHandler selector,
                           char const *bgTex = "GJ_button_04.png") {
      auto *spr = ButtonSprite::create(text, "bigFont.fnt", bgTex, scale);
      spr->setScale(0.56f);
      auto *btn = CCMenuItemSpriteExtra::create(spr, this, selector);
      btn->setPosition({x, y});
      menu->addChild(btn);
      return btn;
    };

    // Row 1: Tool selector (Wand / +Brush / -Brush / Pan)
    m_toolLabel = cocos2d::CCLabelBMFont::create("Tool: Magic Wand", "goldFont.fnt");
    m_toolLabel->setScale(0.42f);
    m_toolLabel->setPosition({358.f, 254.f});
    m_mainLayer->addChild(m_toolLabel);

    makePillBtn("Wand", 0.8f, 294.f, 236.f, menu_selector(MagicWandPopup::onSelectWand),
                "GJ_button_01.png");
    makePillBtn("+Brush", 0.8f, 338.f, 236.f,
                menu_selector(MagicWandPopup::onSelectBrushAdd));
    makePillBtn("-Brush", 0.8f, 384.f, 236.f,
                menu_selector(MagicWandPopup::onSelectBrushSub));
    makePillBtn("Pan", 0.8f, 424.f, 236.f, menu_selector(MagicWandPopup::onSelectPan));

    // Row 2: Selection combine mode (New / +Add / -Sub) & Contiguous toggle
    m_modeLabel =
        cocos2d::CCLabelBMFont::create("Mode: New | Contiguous: ON", "chatFont.fnt");
    m_modeLabel->setScale(0.62f);
    m_modeLabel->setPosition({358.f, 214.f});
    m_mainLayer->addChild(m_modeLabel);

    makePillBtn("New", 0.8f, 292.f, 196.f, menu_selector(MagicWandPopup::onCombineReplace));
    makePillBtn("+Add", 0.8f, 332.f, 196.f, menu_selector(MagicWandPopup::onCombineAdd));
    makePillBtn("-Sub", 0.8f, 372.f, 196.f, menu_selector(MagicWandPopup::onCombineSub));
    makePillBtn("Contig", 0.8f, 418.f, 196.f,
                menu_selector(MagicWandPopup::onToggleContiguous));

    // Row 3: Tolerance Slider (ibisPaint Magic Wand Tolerance)
    m_tolLabel =
        cocos2d::CCLabelBMFont::create("Tolerance: 22", "bigFont.fnt");
    m_tolLabel->setScale(0.36f);
    m_tolLabel->setPosition({358.f, 174.f});
    m_mainLayer->addChild(m_tolLabel);

    m_tolSlider = Slider::create(this, menu_selector(MagicWandPopup::onToleranceChanged), 0.62f);
    m_tolSlider->setPosition({358.f, 158.f});
    m_tolSlider->setValue(22.f / 100.f);
    m_mainLayer->addChild(m_tolSlider, 5);

    // Row 4: Expansion Slider (ibisPaint Magic Wand Expansion -3..+4 px)
    m_expandLabel =
        cocos2d::CCLabelBMFont::create("Expand: +1 px", "bigFont.fnt");
    m_expandLabel->setScale(0.36f);
    m_expandLabel->setPosition({358.f, 138.f});
    m_mainLayer->addChild(m_expandLabel);

    m_expandSlider =
        Slider::create(this, menu_selector(MagicWandPopup::onExpandChanged), 0.62f);
    m_expandSlider->setPosition({358.f, 122.f});
    m_expandSlider->setValue((1.f + 3.f) / 7.f);
    m_mainLayer->addChild(m_expandSlider, 5);

    // Row 5: Selection Cut/Restore Actions (ibisPaint Edit Layer actions)
    makePillBtn("Erase Sel", 0.85f, 314.f, 94.f,
                menu_selector(MagicWandPopup::onEraseSelected), "GJ_button_06.png");
    makePillBtn("Restore", 0.85f, 398.f, 94.f,
                menu_selector(MagicWandPopup::onRestoreSelected), "GJ_button_01.png");

    makePillBtn("Keep Only", 0.8f, 304.f, 68.f,
                menu_selector(MagicWandPopup::onKeepOnlySelected));
    makePillBtn("Invert", 0.8f, 362.f, 68.f,
                menu_selector(MagicWandPopup::onInvertSelection));
    makePillBtn("Auto BG", 0.8f, 414.f, 68.f,
                menu_selector(MagicWandPopup::onAutoSelectBorderBg));

    // Bottom Canvas Bar: Zoom, Deselect, Undo, Reset, Apply
    makePillBtn("Zoom-", 0.75f, 46.f, 28.f, menu_selector(MagicWandPopup::onZoomOut));
    makePillBtn("Fit", 0.75f, 92.f, 28.f, menu_selector(MagicWandPopup::onZoomFit));
    makePillBtn("Zoom+", 0.75f, 138.f, 28.f, menu_selector(MagicWandPopup::onZoomIn));
    makePillBtn("Clear Sel", 0.75f, 200.f, 28.f,
                menu_selector(MagicWandPopup::onClearSelection));

    makePillBtn("Undo", 0.85f, 274.f, 28.f, menu_selector(MagicWandPopup::onUndo));
    makePillBtn("Reset", 0.85f, 330.f, 28.f, menu_selector(MagicWandPopup::onReset),
                "GJ_button_06.png");

    auto *applySpr =
        ButtonSprite::create("Apply", "goldFont.fnt", "GJ_button_01.png", 0.85f);
    applySpr->setScale(0.72f);
    auto *applyBtn = CCMenuItemSpriteExtra::create(
        applySpr, this, menu_selector(MagicWandPopup::onApplyClicked));
    applyBtn->setPosition({402.f, 28.f});
    menu->addChild(applyBtn);

    refreshPreview();
    this->schedule(schedule_selector(MagicWandPopup::onAnimateMarquee), 0.1f);
    return true;
  }

private:
  struct HistoryState {
    std::vector<std::uint8_t> alphaMask;
    std::vector<std::uint8_t> selection;
  };

  void pushUndo() {
    if (m_undoStack.size() >= 24)
      m_undoStack.pop_front();
    m_undoStack.push_back({m_alphaMask, m_selection});
  }

  void refreshPreview() {
    auto preview = renderMagicWandOverlay(m_source, m_alphaMask, m_selection,
                                          m_animPhase);
    m_canvas->setImageData(preview);
  }

  void updateStatusLabels() {
    char const *toolName = "Magic Wand";
    if (m_tool == ToolMode::BrushAdd)
      toolName = "+Select Brush";
    else if (m_tool == ToolMode::BrushSub)
      toolName = "-Erase Brush";
    else if (m_tool == ToolMode::Pan)
      toolName = "Pan / Move";
    m_toolLabel->setString(fmt::format("Tool: {}", toolName).c_str());

    char const *combineName = "New";
    if (m_combine == CombineMode::Add)
      combineName = "+Add";
    else if (m_combine == CombineMode::Subtract)
      combineName = "-Sub";
    m_modeLabel->setString(
        fmt::format("Mode: {} | Contiguous: {}", combineName,
                    m_contiguous ? "ON" : "OFF")
            .c_str());
  }

  void onCanvasPixel(int px, int py, bool isDrag) {
    if (m_tool == ToolMode::Pan)
      return;

    if (m_tool == ToolMode::Wand) {
      // Trigger Magic Wand on initial tap (avoid re-flooding every drag frame)
      if (isDrag)
        return;

      pushUndo();
      std::vector<std::uint8_t> wandMask;
      magicWandFloodSelect(m_source, px, py, m_tolerance, m_contiguous, wandMask);
      expandSelection(wandMask, m_source.width, m_source.height, m_expandRadius);

      size_t const count = m_selection.size();
      if (m_combine == CombineMode::Replace) {
        m_selection = std::move(wandMask);
      } else if (m_combine == CombineMode::Add) {
        for (size_t i = 0; i < count; ++i) {
          if (wandMask[i])
            m_selection[i] = 1;
        }
      } else {
        for (size_t i = 0; i < count; ++i) {
          if (wandMask[i])
            m_selection[i] = 0;
        }
      }
      refreshPreview();
      return;
    }

    // Freehand selection brush (+/-) for fine touchups
    if (!isDrag)
      pushUndo();
    int const brushRadius = std::max(1, std::min(m_source.width, m_source.height) / 48);
    std::uint8_t const val = (m_tool == ToolMode::BrushAdd) ? 1 : 0;
    for (int dy = -brushRadius; dy <= brushRadius; ++dy) {
      for (int dx = -brushRadius; dx <= brushRadius; ++dx) {
        if (dx * dx + dy * dy > brushRadius * brushRadius)
          continue;
        int const nx = px + dx;
        int const ny = py + dy;
        if (nx >= 0 && ny >= 0 && nx < m_source.width && ny < m_source.height) {
          m_selection[static_cast<size_t>(ny) * m_source.width + nx] = val;
        }
      }
    }
    refreshPreview();
  }

  void onAnimateMarquee(float) {
    for (auto bit : m_selection) {
      if (bit) {
        m_animPhase = (m_animPhase + 1) % 24;
        refreshPreview();
        return;
      }
    }
  }

  void onSelectWand(CCObject *) {
    m_tool = ToolMode::Wand;
    m_canvas->setPanMode(false);
    updateStatusLabels();
  }
  void onSelectBrushAdd(CCObject *) {
    m_tool = ToolMode::BrushAdd;
    m_canvas->setPanMode(false);
    updateStatusLabels();
  }
  void onSelectBrushSub(CCObject *) {
    m_tool = ToolMode::BrushSub;
    m_canvas->setPanMode(false);
    updateStatusLabels();
  }
  void onSelectPan(CCObject *) {
    m_tool = ToolMode::Pan;
    m_canvas->setPanMode(true);
    updateStatusLabels();
  }

  void onCombineReplace(CCObject *) {
    m_combine = CombineMode::Replace;
    updateStatusLabels();
  }
  void onCombineAdd(CCObject *) {
    m_combine = CombineMode::Add;
    updateStatusLabels();
  }
  void onCombineSub(CCObject *) {
    m_combine = CombineMode::Subtract;
    updateStatusLabels();
  }
  void onToggleContiguous(CCObject *) {
    m_contiguous = !m_contiguous;
    updateStatusLabels();
  }

  void onToleranceChanged(CCObject *) {
    m_tolerance =
        std::clamp(static_cast<int>(std::lround(m_tolSlider->getValue() * 100.f)),
                   1, 100);
    m_tolLabel->setString(fmt::format("Tolerance: {}", m_tolerance).c_str());
  }

  void onExpandChanged(CCObject *) {
    m_expandRadius = std::clamp(
        static_cast<int>(std::lround(m_expandSlider->getValue() * 7.f)) - 3, -3,
        4);
    m_expandLabel->setString(
        fmt::format("Expand: {:+} px", m_expandRadius).c_str());
  }

  void onEraseSelected(CCObject *) {
    pushUndo();
    for (size_t i = 0; i < m_selection.size(); ++i) {
      if (m_selection[i])
        m_alphaMask[i] = 0;
    }
    std::fill(m_selection.begin(), m_selection.end(), 0);
    refreshPreview();
  }

  void onRestoreSelected(CCObject *) {
    pushUndo();
    for (size_t i = 0; i < m_selection.size(); ++i) {
      if (m_selection[i])
        m_alphaMask[i] = 255;
    }
    std::fill(m_selection.begin(), m_selection.end(), 0);
    refreshPreview();
  }

  void onKeepOnlySelected(CCObject *) {
    pushUndo();
    for (size_t i = 0; i < m_selection.size(); ++i) {
      m_alphaMask[i] = m_selection[i] ? 255 : 0;
    }
    std::fill(m_selection.begin(), m_selection.end(), 0);
    refreshPreview();
  }

  void onInvertSelection(CCObject *) {
    pushUndo();
    for (auto &bit : m_selection)
      bit = bit ? 0 : 1;
    refreshPreview();
  }

  void onClearSelection(CCObject *) {
    pushUndo();
    std::fill(m_selection.begin(), m_selection.end(), 0);
    refreshPreview();
  }

  void onAutoSelectBorderBg(CCObject *) {
    pushUndo();
    std::fill(m_selection.begin(), m_selection.end(), 0);
    int const w = m_source.width;
    int const h = m_source.height;
    std::vector<std::uint8_t> wandMask;

    auto samplePoint = [&](int x, int y) {
      size_t const idx = static_cast<size_t>(y) * w + x;
      if (m_selection[idx])
        return;
      magicWandFloodSelect(m_source, x, y, m_tolerance, true, wandMask);
      for (size_t i = 0; i < m_selection.size(); ++i) {
        if (wandMask[i])
          m_selection[i] = 1;
      }
    };

    for (int x = 0; x < w; x += std::max(1, w / 16)) {
      samplePoint(x, 0);
      if (h > 1)
        samplePoint(x, h - 1);
    }
    for (int y = 0; y < h; y += std::max(1, h / 16)) {
      samplePoint(0, y);
      if (w > 1)
        samplePoint(w - 1, y);
    }

    expandSelection(m_selection, w, h, m_expandRadius);
    refreshPreview();
  }

  void onUndo(CCObject *) {
    if (m_undoStack.empty())
      return;
    auto prev = std::move(m_undoStack.back());
    m_undoStack.pop_back();
    m_alphaMask = std::move(prev.alphaMask);
    m_selection = std::move(prev.selection);
    refreshPreview();
  }

  void onReset(CCObject *) {
    pushUndo();
    for (size_t i = 0; i < m_alphaMask.size(); ++i) {
      m_alphaMask[i] = m_source.rgba[i * 4 + 3];
    }
    std::fill(m_selection.begin(), m_selection.end(), 0);
    refreshPreview();
  }

  void onZoomIn(CCObject *) { m_canvas->adjustZoom(1.35f); }
  void onZoomOut(CCObject *) { m_canvas->adjustZoom(1.f / 1.35f); }
  void onZoomFit(CCObject *) { m_canvas->fitToView(); }

  void onApplyClicked(CCObject *) {
    Image edited = m_source;
    for (size_t i = 0; i < m_alphaMask.size(); ++i) {
      edited.rgba[i * 4 + 3] = m_alphaMask[i];
    }
    if (m_onApply)
      m_onApply(edited);
    this->onClose(nullptr);
  }

  Image m_source;
  ApplyCallback m_onApply;
  std::vector<std::uint8_t> m_alphaMask;
  std::vector<std::uint8_t> m_selection;
  std::deque<HistoryState> m_undoStack;

  MagicWandCanvas *m_canvas = nullptr;
  cocos2d::CCLabelBMFont *m_toolLabel = nullptr;
  cocos2d::CCLabelBMFont *m_modeLabel = nullptr;
  cocos2d::CCLabelBMFont *m_tolLabel = nullptr;
  cocos2d::CCLabelBMFont *m_expandLabel = nullptr;
  Slider *m_tolSlider = nullptr;
  Slider *m_expandSlider = nullptr;

  ToolMode m_tool = ToolMode::Wand;
  CombineMode m_combine = CombineMode::Replace;
  bool m_contiguous = true;
  int m_tolerance = 22;
  int m_expandRadius = 1;
  int m_animPhase = 0;
};

} // namespace dt