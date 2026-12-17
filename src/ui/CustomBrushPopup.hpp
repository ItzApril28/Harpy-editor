#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/TextInput.hpp>

#include <algorithm>
#include <cmath>
#include <functional>

namespace dt {

using namespace geode::prelude;

class CustomBrushPopup : public geode::Popup {
public:
  using ApplyCallback = std::function<void(bool enableBrush)>;

  static CustomBrushPopup *create(ApplyCallback onApply) {
    auto *ret = new CustomBrushPopup();
    if (ret && ret->init(std::move(onApply))) {
      ret->autorelease();
      return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
  }

protected:
  bool init(ApplyCallback onApply) {
    if (!Popup::init(320.f, 220.f))
      return false;

    this->setTitle("Custom Object Brush");
    m_onApply = std::move(onApply);

    auto *mod = Mod::get();
    m_objectID = std::clamp(
        static_cast<int>(mod->getSettingValue<int64_t>("custom-brush-object-id")),
        1, 100000);
    m_spacing = std::clamp(
        static_cast<float>(mod->getSettingValue<double>("custom-brush-spacing")),
        2.f, 120.f);
    m_scale = std::clamp(
        static_cast<float>(mod->getSettingValue<double>("custom-brush-scale")),
        0.1f, 5.f);
    m_rotate = mod->getSettingValue<bool>("custom-brush-rotate");

    auto const size = m_mainLayer->getContentSize();
    float const cx = size.width * 0.5f;

    // Recessed container card for brush parameters
    auto *cardBg = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
    cardBg->setColor({28, 18, 12});
    cardBg->setOpacity(115);
    cardBg->setContentSize({280.f, 126.f});
    cardBg->setPosition({cx, 105.f});
    m_mainLayer->addChild(cardBg);

    // Subtle row dividers
    for (float divY : {135.f, 105.f, 75.f}) {
      auto *divider = CCLayerColor::create({255, 255, 255, 18}, 260.f, 1.f);
      divider->setPosition({cx - 130.f, divY});
      m_mainLayer->addChild(divider, 1);
    }

    auto *menu = CCMenu::create();
    menu->setPosition(CCPointZero);
    m_mainLayer->addChild(menu, 5);

    auto addRowLabel = [&](float y, char const *text) {
      auto *lbl = CCLabelBMFont::create(text, "goldFont.fnt");
      lbl->setAnchorPoint({0.f, 0.5f});
      lbl->setScale(0.46f);
      lbl->setPosition({cx - 124.f, y});
      m_mainLayer->addChild(lbl, 2);
    };

    float const controlX = cx + 60.f;
    float const controlW = 124.f;

    // Row 1: Object ID
    addRowLabel(151.f, "Object ID");
    m_idInput = geode::TextInput::create(controlW, "ID", "bigFont.fnt");
    m_idInput->setCommonFilter(geode::CommonFilter::Uint);
    m_idInput->setString(fmt::format("{}", m_objectID));
    m_idInput->setPosition({controlX, 151.f});
    m_mainLayer->addChild(m_idInput, 2);

    auto addStepper = [&](float y, char const *title, std::string const &value,
                          CCLabelBMFont **lblOut, std::function<void()> onDec,
                          std::function<void()> onInc) {
      addRowLabel(y, title);

      auto *pill = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
      pill->setColor({18, 12, 8});
      pill->setOpacity(140);
      pill->setContentSize({controlW, 23.f});
      pill->setPosition({controlX, y});
      m_mainLayer->addChild(pill, 1);

      auto *decSpr =
          CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
      decSpr->setScale(0.40f);
      auto *decBtn = CCMenuItemExt::createSpriteExtra(
          decSpr, [onDec](CCObject *) { onDec(); });
      decBtn->setPosition({controlX - 45.f, y});
      menu->addChild(decBtn);

      auto *lbl = CCLabelBMFont::create(value.c_str(), "bigFont.fnt");
      lbl->setScale(0.38f);
      lbl->setPosition({controlX, y});
      m_mainLayer->addChild(lbl, 2);
      *lblOut = lbl;

      auto *incSpr =
          CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
      incSpr->setFlipX(true);
      incSpr->setScale(0.40f);
      auto *incBtn = CCMenuItemExt::createSpriteExtra(
          incSpr, [onInc](CCObject *) { onInc(); });
      incBtn->setPosition({controlX + 45.f, y});
      menu->addChild(incBtn);
    };

    // Row 2: Spacing
    addStepper(
        120.f, "Spacing", fmt::format("{}", static_cast<int>(m_spacing)),
        &m_spacingLabel,
        [this]() {
          m_spacing = std::clamp(m_spacing - 3.f, 2.f, 120.f);
          m_spacingLabel->setString(
              fmt::format("{}", static_cast<int>(m_spacing)).c_str());
        },
        [this]() {
          m_spacing = std::clamp(m_spacing + 3.f, 2.f, 120.f);
          m_spacingLabel->setString(
              fmt::format("{}", static_cast<int>(m_spacing)).c_str());
        });

    // Row 3: Scale
    addStepper(
        90.f, "Scale", fmt::format("{:.1f}x", m_scale), &m_scaleLabel,
        [this]() {
          m_scale = std::clamp(m_scale - 0.1f, 0.1f, 5.f);
          m_scaleLabel->setString(fmt::format("{:.1f}x", m_scale).c_str());
        },
        [this]() {
          m_scale = std::clamp(m_scale + 0.1f, 0.1f, 5.f);
          m_scaleLabel->setString(fmt::format("{:.1f}x", m_scale).c_str());
        });

    // Row 4: Rotation
    addRowLabel(60.f, "Rotation");
    m_rotateBtnSpr = ButtonSprite::create(
        m_rotate ? "Follow Path" : "Fixed", static_cast<int>(controlW), true,
        "bigFont.fnt", "GJ_button_05.png", 23.f, 0.34f);
    auto *rotateBtn = CCMenuItemExt::createSpriteExtra(
        m_rotateBtnSpr, [this](CCObject *) {
          m_rotate = !m_rotate;
          m_rotateBtnSpr->setString(m_rotate ? "Follow Path" : "Fixed");
        });
    rotateBtn->setPosition({controlX, 60.f});
    menu->addChild(rotateBtn);

    // Bottom Actions
    auto *useSpr = ButtonSprite::create("Use Brush", 112, true, "bigFont.fnt",
                                        "GJ_button_01.png", 28.f, 0.44f);
    auto *useBtn = CCMenuItemExt::createSpriteExtra(
        useSpr, [this](CCObject *) { this->saveAndClose(true); });
    useBtn->setPosition({cx - 64.f, 22.f});
    menu->addChild(useBtn);

    auto *cancelSpr = ButtonSprite::create("Cancel", 112, true, "bigFont.fnt",
                                           "GJ_button_06.png", 28.f, 0.44f);
    auto *cancelBtn = CCMenuItemExt::createSpriteExtra(
        cancelSpr, [this](CCObject *) { this->onClose(nullptr); });
    cancelBtn->setPosition({cx + 64.f, 22.f});
    menu->addChild(cancelBtn);

    return true;
  }

  void saveAndClose(bool enableBrush) {
    if (m_idInput) {
      auto parsed = geode::utils::numFromString<int>(m_idInput->getString());
      if (parsed) {
        m_objectID = std::clamp(parsed.unwrap(), 1, 100000);
      }
    }
    if (auto *mod = Mod::get()) {
      mod->setSettingValue<int64_t>("custom-brush-object-id", m_objectID);
      mod->setSettingValue<double>("custom-brush-spacing", m_spacing);
      mod->setSettingValue<double>("custom-brush-scale", m_scale);
      mod->setSettingValue<bool>("custom-brush-rotate", m_rotate);
    }
    if (m_onApply)
      m_onApply(enableBrush);
    this->onClose(nullptr);
  }

  ApplyCallback m_onApply;
  geode::TextInput *m_idInput = nullptr;
  CCLabelBMFont *m_spacingLabel = nullptr;
  CCLabelBMFont *m_scaleLabel = nullptr;
  ButtonSprite *m_rotateBtnSpr = nullptr;
  int m_objectID = 1;
  float m_spacing = 15.f;
  float m_scale = 1.f;
  bool m_rotate = true;
};

} // namespace dt