#include "GifImportPopup.hpp"

#include "../geom/MagicWandPopup.hpp"
#include "../gif/GifImporter.hpp"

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

GifImportPopup::~GifImportPopup() {
  CCTouchDispatcher::get()->unregisterForcePrio(this);
}

void GifImportPopup::registerWithTouchDispatcher() {
  CCTouchDispatcher::get()->addTargetedDelegate(this, -500, true);
}

bool GifImportPopup::init(GifData data) {
  if (!FLAlertLayer::initWithColor({0, 0, 0, 180}))
    return false;
  if (data.frames.empty())
    return false;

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

  auto const winSize = CCDirector::get()->getWinSize();
  this->setAnchorPoint({0.0f, 0.0f});
  this->setContentSize(winSize);
  this->setKeypadEnabled(true);
  CCTouchDispatcher::get()->registerForcePrio(this, 2, false);

  m_mainLayer = CCLayer::create();
  m_mainLayer->setContentSize(winSize);
  m_mainLayer->setPosition({0.0f, 0.0f});
  this->addChild(m_mainLayer);

  CCPoint const center{winSize.width * 0.5f, winSize.height * 0.5f};

  auto *panel = CCScale9Sprite::create("GJ_square01.png");
  panel->setContentSize({460.0f, 336.0f});
  panel->setPosition(center);
  m_mainLayer->addChild(panel);

  auto *title = CCLabelBMFont::create("Image / GIF to Polygons", "bigFont.fnt");
  title->setScale(0.60f);
  title->setPosition({center.x, center.y + 144.0f});
  m_mainLayer->addChild(title);

  auto *previewBg = CCScale9Sprite::create("square02b_001.png");
  previewBg->setColor({18, 22, 32});
  previewBg->setOpacity(210);
  previewBg->setContentSize({156.0f, 156.0f});
  previewBg->setPosition({center.x, center.y + 50.0f});
  m_mainLayer->addChild(previewBg);

  m_previewHolder = CCNode::create();
  m_previewHolder->setContentSize({150.0f, 150.0f});
  m_previewHolder->setAnchorPoint({0.5f, 0.5f});
  m_previewHolder->setPosition({center.x, center.y + 50.0f});
  m_mainLayer->addChild(m_previewHolder);

  m_frameLabel = CCLabelBMFont::create("Frame 1 / 1", "goldFont.fnt");
  m_frameLabel->setScale(0.55f);
  m_frameLabel->setPosition({center.x, center.y - 42.0f});
  m_mainLayer->addChild(m_frameLabel);

  m_infoLabel = CCLabelBMFont::create("", "chatFont.fnt");
  m_infoLabel->setScale(0.60f);
  m_infoLabel->setOpacity(200);
  m_infoLabel->setPosition({center.x, center.y - 60.0f});
  m_mainLayer->addChild(m_infoLabel);

  auto *menu = CCMenu::create();
  menu->setPosition({0.0f, 0.0f});
  m_mainLayer->addChild(menu);

  auto *closeSprite =
      CCSprite::createWithSpriteFrameName("GJ_closeBtn_001.png");
  closeSprite->setScale(0.7f);
  auto *closeButton = CCMenuItemExt::createSpriteExtra(
      closeSprite, [this](CCObject *) { this->onCancel(nullptr); });
  closeButton->setPosition({center.x - 218.0f, center.y + 154.0f});
  menu->addChild(closeButton);

  auto *previousSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  previousSprite->setScale(0.6f);
  auto *previousButton = CCMenuItemExt::createSpriteExtra(
      previousSprite, [this](CCObject *) { this->onPrevious(nullptr); });
  previousButton->setPosition({center.x - 105.0f, center.y - 42.0f});
  menu->addChild(previousButton);

  auto *nextSprite = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  nextSprite->setFlipX(true);
  nextSprite->setScale(0.6f);
  auto *nextButton = CCMenuItemExt::createSpriteExtra(
      nextSprite, [this](CCObject *) { this->onNext(nullptr); });
  nextButton->setPosition({center.x + 105.0f, center.y - 42.0f});
  menu->addChild(nextButton);

  if (m_gif.frames.size() <= 1) {
    previousButton->setEnabled(false);
    previousButton->setOpacity(90);
    nextButton->setEnabled(false);
    nextButton->setOpacity(90);
  }

  m_animateBtnSprite = ButtonSprite::create("Animate: Off", "bigFont.fnt",
                                            "GJ_button_05.png", 0.42f);
  auto *animateButton = CCMenuItemExt::createSpriteExtra(
      m_animateBtnSprite,
      [this](CCObject *) { this->onToggleAnimate(nullptr); });
  animateButton->setPosition({center.x - 110.0f, center.y - 92.0f});
  menu->addChild(animateButton);
  if (m_gif.frames.size() <= 1) {
    animateButton->setEnabled(false);
    animateButton->setOpacity(90);
  }

  m_animFramesLabel = CCLabelBMFont::create("Frames: 12", "goldFont.fnt");
  m_animFramesLabel->setScale(0.45f);
  m_animFramesLabel->setPosition({center.x + 70.0f, center.y - 80.0f});
  m_mainLayer->addChild(m_animFramesLabel);

  m_animFramesSlider = Slider::create(
      this, menu_selector(GifImportPopup::onAnimFramesSlider), 0.72f);
  m_animFramesSlider->setPosition({center.x + 70.0f, center.y - 98.0f});
  m_mainLayer->addChild(m_animFramesSlider, 5);

  m_colorBtnSprite = ButtonSprite::create("HSV Color", "bigFont.fnt",
                                          "GJ_button_05.png", 0.42f);
  auto *colorButton = CCMenuItemExt::createSpriteExtra(
      m_colorBtnSprite, [this](CCObject *) { this->onToggleColor(nullptr); });
  colorButton->setPosition({center.x + 150.0f, center.y + 42.0f});
  menu->addChild(colorButton);

  auto *lessWidthSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  lessWidthSprite->setScale(0.45f);
  auto *lessWidthBtn = CCMenuItemExt::createSpriteExtra(
      lessWidthSprite, [this](CCObject *) { this->onLessWidth(nullptr); });
  lessWidthBtn->setPosition({center.x + 104.0f, center.y + 4.0f});
  menu->addChild(lessWidthBtn);

  m_widthLabel = CCLabelBMFont::create(
      fmt::format("W: {}", static_cast<int>(m_widthUnits)).c_str(),
      "goldFont.fnt");
  m_widthLabel->setScale(0.45f);
  m_widthLabel->setPosition({center.x + 150.0f, center.y + 4.0f});
  m_mainLayer->addChild(m_widthLabel);

  auto *moreWidthSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  moreWidthSprite->setFlipX(true);
  moreWidthSprite->setScale(0.45f);
  auto *moreWidthBtn = CCMenuItemExt::createSpriteExtra(
      moreWidthSprite, [this](CCObject *) { this->onMoreWidth(nullptr); });
  moreWidthBtn->setPosition({center.x + 196.0f, center.y + 4.0f});
  menu->addChild(moreWidthBtn);

  m_cutoutBtnSprite = ButtonSprite::create("Cutout: Off", "bigFont.fnt",
                                           "GJ_button_05.png", 0.42f);
  auto *cutoutButton = CCMenuItemExt::createSpriteExtra(
      m_cutoutBtnSprite, [this](CCObject *) { this->onToggleCutout(nullptr); });
  cutoutButton->setPosition({center.x - 150.0f, center.y + 88.0f});
  menu->addChild(cutoutButton);

  auto *editMaskSprite = ButtonSprite::create("Edit Mask", "bigFont.fnt",
                                              "GJ_button_04.png", 0.42f);
  auto *editMaskButton = CCMenuItemExt::createSpriteExtra(
      editMaskSprite, [this](CCObject *) { this->onEditMask(nullptr); });
  editMaskButton->setPosition({center.x + 150.0f, center.y + 84.0f});
  menu->addChild(editMaskButton);

  auto *lessTolSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  lessTolSprite->setScale(0.45f);
  auto *lessTolBtn = CCMenuItemExt::createSpriteExtra(
      lessTolSprite, [this](CCObject *) { this->onLessTolerance(nullptr); });
  lessTolBtn->setPosition({center.x - 192.0f, center.y + 46.0f});
  menu->addChild(lessTolBtn);

  m_tolLabel = CCLabelBMFont::create(
      fmt::format("Tol: {}", m_colorTolerance).c_str(), "goldFont.fnt");
  m_tolLabel->setScale(0.46f);
  m_tolLabel->setPosition({center.x - 150.0f, center.y + 46.0f});
  m_mainLayer->addChild(m_tolLabel);

  auto *moreTolSprite =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  moreTolSprite->setFlipX(true);
  moreTolSprite->setScale(0.45f);
  auto *moreTolBtn = CCMenuItemExt::createSpriteExtra(
      moreTolSprite, [this](CCObject *) { this->onMoreTolerance(nullptr); });
  moreTolBtn->setPosition({center.x - 108.0f, center.y + 46.0f});
  menu->addChild(moreTolBtn);

  char const *limitText =
      m_smartOptimize
          ? "Opt: 450-750"
          : (m_maxObjects >= 24000
                 ? "Limit: 24k"
                 : (m_maxObjects >= 12000 ? "Limit: 12k" : "Limit: 5k"));
  m_limitBtnSprite = ButtonSprite::create(limitText, "bigFont.fnt",
                                          "GJ_button_05.png", 0.36f);
  auto *limitBtn = CCMenuItemExt::createSpriteExtra(
      m_limitBtnSprite, [this](CCObject *) { this->onCycleLimit(nullptr); });
  limitBtn->setPosition({center.x - 150.0f, center.y + 6.0f});
  menu->addChild(limitBtn);

  auto *importSprite =
      ButtonSprite::create("Import", "bigFont.fnt", "GJ_button_01.png", 0.58f);
  auto *importButton = CCMenuItemExt::createSpriteExtra(
      importSprite, [this](CCObject *) { this->onImport(nullptr); });
  importButton->setPosition({center.x - 62.0f, center.y - 134.0f});
  menu->addChild(importButton);

  auto *cancelSprite =
      ButtonSprite::create("Cancel", "bigFont.fnt", "GJ_button_06.png", 0.58f);
  auto *cancelButton = CCMenuItemExt::createSpriteExtra(
      cancelSprite, [this](CCObject *) { this->onCancel(nullptr); });
  cancelButton->setPosition({center.x + 62.0f, center.y - 134.0f});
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

  if (m_animateBtnSprite) {
    m_animateBtnSprite->setString(m_animate ? "Animate: On" : "Animate: Off");
  }
  if (m_animFramesLabel) {
    m_animFramesLabel->setString(
        fmt::format("Frames: {} / {}", m_animateFrames, maxFrames).c_str());
    m_animFramesLabel->setOpacity((m_animate && maxFrames > 1) ? 255 : 100);
  }
  if (m_animFramesSlider) {
    bool const enableSlider = m_animate && maxFrames > 1;
    m_animFramesSlider->setVisible(enableSlider);
    float const norm =
        (maxFrames > 1)
            ? static_cast<float>(m_animateFrames - 1) /
                  static_cast<float>(maxFrames - 1)
            : 0.f;
    m_animFramesSlider->setValue(norm);
  }
}

VectorizeOptions GifImportPopup::previewOptions() const {
  auto *mod = Mod::get();
  VectorizeOptions options;
  // Match GifImportOptions defaults so a stale mod.json still previews the way
  // it will import.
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
    if (previewImage.width < 146 && previewImage.height < 146) {
      texture->setAliasTexParameters();
    }
    texture->autorelease();
    m_preview = CCSprite::createWithTexture(texture);
  } else {
    texture->release();
    m_preview = nullptr;
  }

  if (m_preview) {
    auto const contentSize = m_preview->getContentSize();
    float const scale =
        std::min(146.0f / std::max(1.0f, contentSize.width),
                 146.0f / std::max(1.0f, contentSize.height));
    m_preview->setScale(scale);
    m_preview->setPosition({75.0f, 75.0f});
    m_previewHolder->addChild(m_preview);
  }

  if (m_frameLabel) {
    m_frameLabel->setString(
        fmt::format("Frame {} / {}", index + 1, m_gif.frames.size()).c_str());
  }
  if (m_infoLabel) {
    std::string displayName = m_gif.name;
    if (displayName.size() > 26) {
      displayName = displayName.substr(0, 23) + "...";
    }
    m_infoLabel->setString(fmt::format("{}  ({}x{}, {}f)", displayName,
                                       m_gif.width, m_gif.height,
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
  // The settings below were added in v1.2.0. Keep the struct defaults if the
  // installed mod.json is older, rather than importing with 0 detail.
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

  this->removeFromParent();
}

void GifImportPopup::onCancel(CCObject *) { this->removeFromParent(); }

void GifImportPopup::keyBackClicked() { this->removeFromParent(); }

} // namespace dt
