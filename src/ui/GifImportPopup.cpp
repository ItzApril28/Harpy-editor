#include "GifImportPopup.hpp"

#include "../geom/MagicWandPopup.hpp"
#include "../gif/GifImporter.hpp"

#include <Geode/ui/NineSlice.hpp>

#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace dt {

GifImportPopup *GifImportPopup::create(GifData data) {
  auto *popup = new (std::nothrow) GifImportPopup();
  if (popup && popup->init(std::move(data))) {
    popup->autorelease();
    return popup;
  }
  delete popup;
  return nullptr;
}

bool GifImportPopup::init(GifData data) {
  if (!Popup::init(452.0f, 288.0f))
    return false;
  if (data.frames.empty())
    return false;

  this->setTitle("Image / GIF to Polygons");

  m_gif = std::move(data);
  m_animateFrames =
      std::clamp(static_cast<int>(m_gif.frames.size()), 1, 60);
  if (auto *mod = Mod::get()) {
    if (mod->hasSetting("import-color-tolerance")) {
      m_colorTolerance = std::clamp(
          static_cast<int>(mod->getSettingValue<int64_t>("import-color-tolerance")),
          1, 255);
    }
    if (mod->hasSetting("import-max-objects")) {
      m_maxObjects = std::clamp(
          static_cast<int>(mod->getSettingValue<int64_t>("import-max-objects")),
          1000, 24000);
    }
    if (mod->hasSetting("import-width")) {
      m_widthUnits = std::clamp(mod->getSettingValue<double>("import-width"),
                                30.0, 2000.0);
    }
    if (mod->hasSetting("import-smart-optimize")) {
      m_smartOptimize = mod->getSettingValue<bool>("import-smart-optimize");
    }
  }

  auto const size = m_mainLayer->getContentSize();
  float const cx = size.width * 0.5f;
  float const cardsY = 171.0f;
  float const leftColX = cx - 146.0f;
  float const rightColX = cx + 146.0f;

  // --- Left Card: Vectorize & Mask ---
  auto *leftCard = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  leftCard->setColor({28, 18, 12});
  leftCard->setOpacity(115);
  leftCard->setContentSize({126.0f, 142.0f});
  leftCard->setPosition({leftColX, cardsY});
  m_mainLayer->addChild(leftCard);

  auto *leftHeader = CCLabelBMFont::create("Vectorize", "goldFont.fnt");
  leftHeader->setScale(0.38f);
  leftHeader->setPosition({leftColX, 229.0f});
  m_mainLayer->addChild(leftHeader);

  // --- Center Card: Preview Viewport ---
  auto *centerCard = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  centerCard->setColor({28, 18, 12});
  centerCard->setOpacity(115);
  centerCard->setContentSize({146.0f, 142.0f});
  centerCard->setPosition({cx, cardsY});
  m_mainLayer->addChild(centerCard);

  auto *previewBg = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  previewBg->setColor({16, 20, 30});
  previewBg->setOpacity(230);
  previewBg->setContentSize({112.0f, 112.0f});
  previewBg->setPosition({cx, 182.0f});
  m_mainLayer->addChild(previewBg);

  m_previewHolder = CCNode::create();
  m_previewHolder->setContentSize({106.0f, 106.0f});
  m_previewHolder->setAnchorPoint({0.5f, 0.5f});
  m_previewHolder->setPosition({cx, 182.0f});
  m_mainLayer->addChild(m_previewHolder, 2);

  m_frameLabel = CCLabelBMFont::create("Frame 1 / 1", "goldFont.fnt");
  m_frameLabel->setScale(0.40f);
  m_frameLabel->setPosition({cx, 112.0f});
  m_mainLayer->addChild(m_frameLabel);

  // --- Right Card: Output & Info ---
  auto *rightCard = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  rightCard->setColor({28, 18, 12});
  rightCard->setOpacity(115);
  rightCard->setContentSize({126.0f, 142.0f});
  rightCard->setPosition({rightColX, cardsY});
  m_mainLayer->addChild(rightCard);

  auto *rightHeader = CCLabelBMFont::create("Output", "goldFont.fnt");
  rightHeader->setScale(0.38f);
  rightHeader->setPosition({rightColX, 229.0f});
  m_mainLayer->addChild(rightHeader);

  // --- Bottom Animation Bar Card ---
  auto *animCard = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  animCard->setColor({28, 18, 12});
  animCard->setOpacity(115);
  animCard->setContentSize({420.0f, 38.0f});
  animCard->setPosition({cx, 77.0f});
  m_mainLayer->addChild(animCard);

  auto *menu = CCMenu::create();
  menu->setPosition({0.0f, 0.0f});
  m_mainLayer->addChild(menu, 5);

  // Frame navigation arrows inside center card
  auto *previousSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  previousSprite->setScale(0.42f);
  auto *previousButton = CCMenuItemExt::createSpriteExtra(
      previousSprite, [this](CCObject *) { this->onPrevious(nullptr); });
  previousButton->setPosition({cx - 48.0f, 112.0f});
  menu->addChild(previousButton);

  auto *nextSprite = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  nextSprite->setFlipX(true);
  nextSprite->setScale(0.42f);
  auto *nextButton = CCMenuItemExt::createSpriteExtra(
      nextSprite, [this](CCObject *) { this->onNext(nullptr); });
  nextButton->setPosition({cx + 48.0f, 112.0f});
  menu->addChild(nextButton);

  if (m_gif.frames.size() <= 1) {
    previousButton->setEnabled(false);
    previousButton->setOpacity(80);
    nextButton->setEnabled(false);
    nextButton->setOpacity(80);
  }

  // Left card controls
  m_cutoutBtnSprite = ButtonSprite::create("Cutout: Off", 110, true,
                                           "bigFont.fnt", "GJ_button_05.png",
                                           22.0f, 0.32f);
  auto *cutoutButton = CCMenuItemExt::createSpriteExtra(
      m_cutoutBtnSprite, [this](CCObject *) { this->onToggleCutout(nullptr); });
  cutoutButton->setPosition({leftColX, 202.0f});
  menu->addChild(cutoutButton);

  auto *editMaskSprite = ButtonSprite::create("Edit Mask", 110, true,
                                              "bigFont.fnt", "GJ_button_04.png",
                                              22.0f, 0.32f);
  auto *editMaskButton = CCMenuItemExt::createSpriteExtra(
      editMaskSprite, [this](CCObject *) { this->onEditMask(nullptr); });
  editMaskButton->setPosition({leftColX, 176.0f});
  menu->addChild(editMaskButton);

  auto *tolPill = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  tolPill->setColor({18, 12, 8});
  tolPill->setOpacity(145);
  tolPill->setContentSize({110.0f, 22.0f});
  tolPill->setPosition({leftColX, 150.0f});
  m_mainLayer->addChild(tolPill, 1);

  auto *lessTolSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  lessTolSprite->setScale(0.38f);
  auto *lessTolBtn = CCMenuItemExt::createSpriteExtra(
      lessTolSprite, [this](CCObject *) { this->onLessTolerance(nullptr); });
  lessTolBtn->setPosition({leftColX - 42.0f, 150.0f});
  menu->addChild(lessTolBtn);

  m_tolLabel = CCLabelBMFont::create(
      fmt::format("Tol: {}", m_colorTolerance).c_str(), "goldFont.fnt");
  m_tolLabel->setScale(0.36f);
  m_tolLabel->setPosition({leftColX, 150.0f});
  m_mainLayer->addChild(m_tolLabel, 2);

  auto *moreTolSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  moreTolSprite->setFlipX(true);
  moreTolSprite->setScale(0.38f);
  auto *moreTolBtn = CCMenuItemExt::createSpriteExtra(
      moreTolSprite, [this](CCObject *) { this->onMoreTolerance(nullptr); });
  moreTolBtn->setPosition({leftColX + 42.0f, 150.0f});
  menu->addChild(moreTolBtn);

  char const *limitText =
      m_smartOptimize
          ? "Opt: 450-750"
          : (m_maxObjects >= 24000
                 ? "Limit: 24k"
                 : (m_maxObjects >= 12000 ? "Limit: 12k" : "Limit: 5k"));
  m_limitBtnSprite = ButtonSprite::create(limitText, 110, true, "bigFont.fnt",
                                          "GJ_button_05.png", 22.0f, 0.30f);
  auto *limitBtn = CCMenuItemExt::createSpriteExtra(
      m_limitBtnSprite, [this](CCObject *) { this->onCycleLimit(nullptr); });
  limitBtn->setPosition({leftColX, 124.0f});
  menu->addChild(limitBtn);

  // Right card controls
  m_colorBtnSprite = ButtonSprite::create("HSV Color", 110, true,
                                          "bigFont.fnt", "GJ_button_05.png",
                                          22.0f, 0.32f);
  auto *colorButton = CCMenuItemExt::createSpriteExtra(
      m_colorBtnSprite, [this](CCObject *) { this->onToggleColor(nullptr); });
  colorButton->setPosition({rightColX, 202.0f});
  menu->addChild(colorButton);

  auto *widthPill = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  widthPill->setColor({18, 12, 8});
  widthPill->setOpacity(145);
  widthPill->setContentSize({110.0f, 22.0f});
  widthPill->setPosition({rightColX, 176.0f});
  m_mainLayer->addChild(widthPill, 1);

  auto *lessWidthSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  lessWidthSprite->setScale(0.38f);
  auto *lessWidthBtn = CCMenuItemExt::createSpriteExtra(
      lessWidthSprite, [this](CCObject *) { this->onLessWidth(nullptr); });
  lessWidthBtn->setPosition({rightColX - 42.0f, 176.0f});
  menu->addChild(lessWidthBtn);

  m_widthLabel = CCLabelBMFont::create(
      fmt::format("W: {}", static_cast<int>(m_widthUnits)).c_str(),
      "goldFont.fnt");
  m_widthLabel->setScale(0.36f);
  m_widthLabel->setPosition({rightColX, 176.0f});
  m_mainLayer->addChild(m_widthLabel, 2);

  auto *moreWidthSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  moreWidthSprite->setFlipX(true);
  moreWidthSprite->setScale(0.38f);
  auto *moreWidthBtn = CCMenuItemExt::createSpriteExtra(
      moreWidthSprite, [this](CCObject *) { this->onMoreWidth(nullptr); });
  moreWidthBtn->setPosition({rightColX + 42.0f, 176.0f});
  menu->addChild(moreWidthBtn);

  auto *infoBox = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  infoBox->setColor({18, 12, 8});
  infoBox->setOpacity(110);
  infoBox->setContentSize({110.0f, 30.0f});
  infoBox->setPosition({rightColX, 149.0f});
  m_mainLayer->addChild(infoBox, 1);

  m_infoLabel = CCLabelBMFont::create("", "chatFont.fnt");
  m_infoLabel->setScale(0.44f);
  m_infoLabel->setOpacity(235);
  m_infoLabel->setPosition({rightColX, 155.0f});
  m_mainLayer->addChild(m_infoLabel, 2);

  m_dimensionsLabel = CCLabelBMFont::create("", "goldFont.fnt");
  m_dimensionsLabel->setScale(0.30f);
  m_dimensionsLabel->setOpacity(210);
  m_dimensionsLabel->setPosition({rightColX, 142.0f});
  m_mainLayer->addChild(m_dimensionsLabel, 2);

  m_pixelBtnSprite = ButtonSprite::create("Mode: Polygon", 110, true,
                                          "bigFont.fnt", "GJ_button_05.png",
                                          22.0f, 0.28f);
  auto *pixelButton = CCMenuItemExt::createSpriteExtra(
      m_pixelBtnSprite,
      [this](CCObject *) { this->onTogglePixelated(nullptr); });
  pixelButton->setPosition({rightColX, 122.0f});
  menu->addChild(pixelButton);

  // Animation Bar Controls
  m_animateBtnSprite = ButtonSprite::create("Animate: Off", 112, true,
                                            "bigFont.fnt", "GJ_button_05.png",
                                            22.0f, 0.32f);
  auto *animateButton = CCMenuItemExt::createSpriteExtra(
      m_animateBtnSprite,
      [this](CCObject *) { this->onToggleAnimate(nullptr); });
  animateButton->setPosition({cx - 140.0f, 77.0f});
  menu->addChild(animateButton);
  if (m_gif.frames.size() <= 1) {
    animateButton->setEnabled(false);
    animateButton->setOpacity(85);
  }

  m_animFramesLabel = CCLabelBMFont::create("Frames: 12", "goldFont.fnt");
  m_animFramesLabel->setScale(0.36f);
  m_animFramesLabel->setPosition({cx + 68.0f, 85.0f});
  m_mainLayer->addChild(m_animFramesLabel, 2);

  m_animFramesSlider = Slider::create(
      this, menu_selector(GifImportPopup::onAnimFramesSlider), 0.66f);
  m_animFramesSlider->setPosition({cx + 68.0f, 67.0f});
  m_mainLayer->addChild(m_animFramesSlider, 5);

  m_staticHintLabel = CCLabelBMFont::create(
      "Single-frame image (animation disabled)", "chatFont.fnt");
  m_staticHintLabel->setScale(0.50f);
  m_staticHintLabel->setOpacity(165);
  m_staticHintLabel->setPosition({cx + 68.0f, 77.0f});
  m_mainLayer->addChild(m_staticHintLabel, 2);

  // Bottom Action Buttons
  auto *importSprite = ButtonSprite::create("Import", 120, true, "bigFont.fnt",
                                            "GJ_button_01.png", 28.0f, 0.46f);
  auto *importButton = CCMenuItemExt::createSpriteExtra(
      importSprite, [this](CCObject *) { this->onImport(nullptr); });
  importButton->setPosition({cx - 64.0f, 22.0f});
  menu->addChild(importButton);

  auto *cancelSprite = ButtonSprite::create("Cancel", 120, true, "bigFont.fnt",
                                            "GJ_button_06.png", 28.0f, 0.46f);
  auto *cancelButton = CCMenuItemExt::createSpriteExtra(
      cancelSprite, [this](CCObject *) { this->onCancel(nullptr); });
  cancelButton->setPosition({cx + 64.0f, 22.0f});
  menu->addChild(cancelButton);

  this->updateAnimateUI();
  this->refreshPreview();
  return true;
}

void GifImportPopup::onToggleColor(CCObject *) {
  m_preserveColors = !m_preserveColors;
  if (m_colorBtnSprite) {
    m_colorBtnSprite->setString(m_preserveColors ? "HSV Color"
                                                 : "Single Color");
  }
  this->refreshPreview();
}

void GifImportPopup::onTogglePixelated(CCObject *) {
  m_pixelated = !m_pixelated;
  if (m_pixelBtnSprite) {
    m_pixelBtnSprite->setString(m_pixelated ? "Mode: Pixelated"
                                            : "Mode: Polygon");
  }
  this->refreshPreview();
}

void GifImportPopup::onToggleCutout(CCObject *) {
  m_cutout = !m_cutout;
  if (m_cutoutBtnSprite) {
    m_cutoutBtnSprite->setString(m_cutout ? "Cutout: On" : "Cutout: Off");
  }
  this->refreshPreview();
}

void GifImportPopup::onEditMask(CCObject *) {
  if (m_gif.frames.empty())
    return;
  auto const index = std::min(m_frameIndex, m_gif.frames.size() - 1);
  Image source = downscale(m_gif.frames[index], 512);
  if (source.empty())
    return;

  auto *popup = MagicWandPopup::create(
      std::move(source), [this, index](Image const &edited) {
        if (index < m_gif.frames.size()) {
          m_gif.frames[index] = edited;
          this->refreshPreview();
        }
      });
  if (popup)
    popup->show();
}

void GifImportPopup::onLessTolerance(CCObject *) {
  m_colorTolerance = std::clamp(m_colorTolerance - 4, 1, 255);
  if (m_tolLabel) {
    m_tolLabel->setString(fmt::format("Tol: {}", m_colorTolerance).c_str());
  }
  this->refreshPreview();
}

void GifImportPopup::onMoreTolerance(CCObject *) {
  m_colorTolerance = std::clamp(m_colorTolerance + 4, 1, 255);
  if (m_tolLabel) {
    m_tolLabel->setString(fmt::format("Tol: {}", m_colorTolerance).c_str());
  }
  this->refreshPreview();
}

void GifImportPopup::onLessWidth(CCObject *) {
  m_widthUnits = std::clamp(m_widthUnits - 60.0, 60.0, 2000.0);
  if (m_widthLabel) {
    m_widthLabel->setString(
        fmt::format("W: {}", static_cast<int>(m_widthUnits)).c_str());
  }
}

void GifImportPopup::onMoreWidth(CCObject *) {
  m_widthUnits = std::clamp(m_widthUnits + 60.0, 60.0, 2000.0);
  if (m_widthLabel) {
    m_widthLabel->setString(
        fmt::format("W: {}", static_cast<int>(m_widthUnits)).c_str());
  }
}

void GifImportPopup::onCycleLimit(CCObject *) {
  if (!m_smartOptimize && m_maxObjects < 12000) {
    m_maxObjects = 12000;
  } else if (!m_smartOptimize && m_maxObjects < 24000) {
    m_maxObjects = 24000;
  } else if (!m_smartOptimize) {
    m_smartOptimize = true;
  } else {
    m_smartOptimize = false;
    m_maxObjects = 5000;
  }
  if (m_limitBtnSprite) {
    char const *limitText =
        m_smartOptimize
            ? "Opt: 450-750"
            : (m_maxObjects >= 24000
                   ? "Limit: 24k"
                   : (m_maxObjects >= 12000 ? "Limit: 12k" : "Limit: 5k"));
    m_limitBtnSprite->setString(limitText);
  }
}

void GifImportPopup::onToggleAnimate(CCObject *) {
  if (m_gif.frames.size() <= 1)
    return;
  m_animate = !m_animate;
  this->updateAnimateUI();
}

void GifImportPopup::onAnimFramesSlider(CCObject *) {
  if (!m_animFramesSlider || !m_animate)
    return;
  int const maxFrames =
      std::min(60, std::max(1, static_cast<int>(m_gif.frames.size())));
  if (maxFrames <= 1)
    return;
  float const v = std::clamp(m_animFramesSlider->getValue(), 0.f, 1.f);
  m_animateFrames = std::clamp(
      1 + static_cast<int>(std::lround(v * static_cast<float>(maxFrames - 1))),
      1, maxFrames);
  if (m_animFramesLabel) {
    m_animFramesLabel->setString(
        fmt::format("Frames: {} / {}", m_animateFrames, maxFrames).c_str());
  }
}

void GifImportPopup::updateAnimateUI() {
  int const maxFrames =
      std::min(60, std::max(1, static_cast<int>(m_gif.frames.size())));
  m_animateFrames = std::clamp(m_animateFrames, 1, maxFrames);
  bool const isMultiFrame = maxFrames > 1;

  if (m_animateBtnSprite) {
    m_animateBtnSprite->setString(m_animate ? "Animate: On" : "Animate: Off");
  }
  if (m_animFramesLabel) {
    m_animFramesLabel->setVisible(isMultiFrame);
    m_animFramesLabel->setString(
        fmt::format("Frames: {} / {}", m_animateFrames, maxFrames).c_str());
    m_animFramesLabel->setOpacity(m_animate ? 255 : 115);
  }
  if (m_animFramesSlider) {
    bool const enableSlider = m_animate && isMultiFrame;
    m_animFramesSlider->setVisible(enableSlider);
    float const sliderX = m_mainLayer->getContentSize().width * 0.5f + 68.0f;
    m_animFramesSlider->setPosition({sliderX, enableSlider ? 67.0f : -1000.0f});
    float const norm =
        isMultiFrame
            ? static_cast<float>(m_animateFrames - 1) /
                  static_cast<float>(maxFrames - 1)
            : 0.f;
    m_animFramesSlider->setValue(norm);
  }
  if (m_staticHintLabel) {
    m_staticHintLabel->setVisible(!isMultiFrame);
  }
}

VectorizeOptions GifImportPopup::previewOptions() const {
  auto *mod = Mod::get();
  VectorizeOptions options;
  options.maxColors = 36;
  options.simplifyTolerance = 0.75;
  options.fitShapes = false;
  options.outlineSubject = false;

  if (mod->hasSetting("import-alpha-threshold")) {
    options.alphaThreshold = static_cast<int>(
        mod->getSettingValue<int64_t>("import-alpha-threshold"));
  }
  options.colorTolerance = m_colorTolerance;
  if (mod->hasSetting("import-invert")) {
    options.invert = mod->getSettingValue<bool>("import-invert");
  }
  if (mod->hasSetting("import-colors")) {
    options.maxColors =
        static_cast<int>(mod->getSettingValue<int64_t>("import-colors"));
  }
  if (mod->hasSetting("import-simplify")) {
    options.simplifyTolerance =
        mod->getSettingValue<double>("import-simplify");
  }
  if (mod->hasSetting("import-shapes")) {
    options.fitShapes = mod->getSettingValue<bool>("import-shapes");
  }
  if (mod->hasSetting("import-outline")) {
    options.outlineSubject = mod->getSettingValue<bool>("import-outline");
  }

  options.preserveColors = m_preserveColors;
  options.pixelated = m_pixelated;
  options.removeBackground = m_cutout;
  options.isolateSubject = m_cutout;
  options.maxLoops = 2048;
  options.maxPoints = 120000;
  return options;
}

void GifImportPopup::refreshPreview() {
  if (m_preview) {
    m_preview->removeFromParent();
    m_preview = nullptr;
  }
  if (m_gif.frames.empty())
    return;

  auto const index = std::min(m_frameIndex, m_gif.frames.size() - 1);
  int previewDetail = 384;
  if (auto *mod = Mod::get(); mod->hasSetting("import-detail")) {
    previewDetail = std::clamp(
        static_cast<int>(mod->getSettingValue<int64_t>("import-detail")), 64,
        512);
  }
  if (m_pixelated) {
    previewDetail = std::min(previewDetail, 96);
  }
  Image const base = downscale(m_gif.frames[index], previewDetail);
  Image const previewImage = previewImport(base, this->previewOptions());

  auto *texture = new CCTexture2D();
  bool const initialized = texture->initWithData(
      previewImage.rgba.data(), kCCTexture2DPixelFormat_RGBA8888,
      static_cast<unsigned int>(previewImage.width),
      static_cast<unsigned int>(previewImage.height),
      CCSize(static_cast<float>(previewImage.width),
             static_cast<float>(previewImage.height)));

  if (initialized) {
    if (m_pixelated || (previewImage.width < 138 && previewImage.height < 138)) {
      texture->setAliasTexParameters();
    }
    texture->autorelease();
    m_preview = CCSprite::createWithTexture(texture);
  } else {
    texture->release();
    m_preview = nullptr;
  }

  if (m_preview) {
    auto const holderSize = m_previewHolder
                                ? m_previewHolder->getContentSize()
                                : CCSize{106.0f, 106.0f};
    auto const contentSize = m_preview->getContentSize();
    float const scale =
        std::min((holderSize.width - 2.0f) / std::max(1.0f, contentSize.width),
                 (holderSize.height - 2.0f) / std::max(1.0f, contentSize.height));
    m_preview->setScale(scale);
    m_preview->setPosition(
        {holderSize.width * 0.5f, holderSize.height * 0.5f});
    m_previewHolder->addChild(m_preview);
  }

  if (m_frameLabel) {
    m_frameLabel->setString(
        fmt::format("Frame {} / {}", index + 1, m_gif.frames.size()).c_str());
  }
  if (m_infoLabel) {
    std::string displayName = m_gif.name;
    if (displayName.size() > 16) {
      displayName = displayName.substr(0, 14) + "..";
    }
    m_infoLabel->setString(displayName.c_str());
  }
  if (m_dimensionsLabel) {
    m_dimensionsLabel->setString(
        fmt::format("{}x{} ({}f)", m_gif.width, m_gif.height,
                    m_gif.frames.size())
            .c_str());
  }
}

void GifImportPopup::onPrevious(CCObject *) {
  if (m_gif.frames.empty())
    return;
  m_frameIndex = (m_frameIndex + m_gif.frames.size() - 1) % m_gif.frames.size();
  this->refreshPreview();
}

void GifImportPopup::onNext(CCObject *) {
  if (m_gif.frames.empty())
    return;
  m_frameIndex = (m_frameIndex + 1) % m_gif.frames.size();
  this->refreshPreview();
}

void GifImportPopup::onImport(CCObject *) {
  if (m_gif.frames.empty())
    return;

  auto *mod = Mod::get();
  auto *editorLayer = LevelEditorLayer::get();
  if (!editorLayer || !editorLayer->m_objectLayer) {
    Notification::create("Open the level editor first.",
                         NotificationIcon::Error)
        ->show();
    return;
  }

  GifImportOptions options;
  options.widthUnits = m_widthUnits;
  options.simplifyTolerance = mod->getSettingValue<double>("import-simplify");
  options.alphaThreshold =
      static_cast<int>(mod->getSettingValue<int64_t>("import-alpha-threshold"));
  options.colorTolerance = m_colorTolerance;
  options.invert = mod->getSettingValue<bool>("import-invert");
  options.preserveColors = m_preserveColors;
  if (mod->hasSetting("import-colors")) {
    options.maxColors =
        static_cast<int>(mod->getSettingValue<int64_t>("import-colors"));
  }
  if (mod->hasSetting("import-detail")) {
    options.detail =
        static_cast<int>(mod->getSettingValue<int64_t>("import-detail"));
  }
  if (mod->hasSetting("import-overlap")) {
    options.seamOverlap = mod->getSettingValue<double>("import-overlap");
  }
  options.removeBackground = m_cutout;
  options.isolateSubject = m_cutout;
  options.smartOptimize = m_smartOptimize;
  options.pixelated = m_pixelated;
  if (mod->hasSetting("import-shapes")) {
    options.fitShapes = mod->getSettingValue<bool>("import-shapes");
  }
  if (mod->hasSetting("import-outline")) {
    options.outlineSubject = mod->getSettingValue<bool>("import-outline");
  }
  options.colorID =
      m_preserveColors
          ? 999
          : static_cast<int>(mod->getSettingValue<int64_t>("brush-color-id"));
  options.maxObjects = m_maxObjects;

  auto winSize = CCDirector::get()->getWinSize();
  auto origin = editorLayer->m_objectLayer->convertToNodeSpace(
      {winSize.width * 0.5f, winSize.height * 0.5f});

  auto const index = std::min(m_frameIndex, m_gif.frames.size() - 1);
  auto result = (m_animate && m_gif.frames.size() > 1)
                    ? importAnimatedGif(m_gif, options, m_animateFrames, origin)
                    : importGifFrame(m_gif.frames[index], options, origin);
  if (!result) {
    Notification::create(result.unwrapErr(), NotificationIcon::Error)->show();
    return;
  }

  int const count = result.unwrap();
  Notification::create(fmt::format("Imported {} objects", count),
                       NotificationIcon::Success)
      ->show();

  this->onClose(nullptr);
}

void GifImportPopup::onCancel(CCObject *) { this->onClose(nullptr); }

} // namespace dt