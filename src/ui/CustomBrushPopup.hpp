#pragma once

#include <Geode/Geode.hpp>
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
    if (!Popup::init(330.f, 225.f))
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

    auto *idLabel = cocos2d::CCLabelBMFont::create("Object ID:", "goldFont.fnt");
    idLabel->setScale(0.50f);
    idLabel->setPosition({cx - 72.f, size.height - 58.f});
    m_mainLayer->addChild(idLabel);

    m_idInput = geode::TextInput::create(120.f, "Object ID", "bigFont.fnt");
    m_idInput->setCommonFilter(geode::CommonFilter::Uint);
    m_idInput->setString(fmt::format("{}", m_objectID));
    m_idInput->setPosition({cx + 55.f, size.height - 58.f});
    m_mainLayer->addChild(m_idInput);

    auto *menu = cocos2d::CCMenu::create();
    menu->setPosition(cocos2d::CCPointZero);
    m_mainLayer->addChild(menu, 5);

    auto addStepper = [&](float y, char const *text,
                          cocos2d::CCLabelBMFont **lblOut,
                          std::function<void()> onDec,
                          std::function<void()> onInc) {
      auto *decSpr = cocos2d::CCSprite::createWithSpriteFrameName(
          "GJ_arrow_02_001.png");
      decSpr->setScale(0.45f);
      auto *decBtn =
          CCMenuItemExt::createSpriteExtra(decSpr, [onDec](CCObject *) { onDec(); });
      decBtn->setPosition({cx - 88.f, y});
      menu->addChild(decBtn);

      auto *lbl = cocos2d::CCLabelBMFont::create(text, "goldFont.fnt");
      lbl->setScale(0.46f);
      lbl->setPosition({cx, y});
      m_mainLayer->addChild(lbl);
      *lblOut = lbl;

      auto *incSpr = cocos2d::CCSprite::createWithSpriteFrameName(
          "GJ_arrow_02_001.png");
      incSpr->setFlipX(true);
      incSpr->setScale(0.45f);
      auto *incBtn =
          CCMenuItemExt::createSpriteExtra(incSpr, [onInc](CCObject *) { onInc(); });
      incBtn->setPosition({cx + 88.f, y});
      menu->addChild(incBtn);
    };

    addStepper(
        size.height - 96.f,
        fmt::format("Spacing: {}", static_cast<int>(m_spacing)).c_str(),
        &m_spacingLabel,
        [this]() {
          m_spacing = std::clamp(m_spacing - 3.f, 2.f, 120.f);
          m_spacingLabel->setString(
              fmt::format("Spacing: {}", static_cast<int>(m_spacing)).c_str());
        },
        [this]() {
          m_spacing = std::clamp(m_spacing + 3.f, 2.f, 120.f);
          m_spacingLabel->setString(
              fmt::format("Spacing: {}", static_cast<int>(m_spacing)).c_str());
        });

    addStepper(
        size.height - 128.f,
        fmt::format("Scale: {:.1f}", m_scale).c_str(), &m_scaleLabel,
        [this]() {
          m_scale = std::clamp(m_scale - 0.1f, 0.1f, 5.f);
          m_scaleLabel->setString(fmt::format("Scale: {:.1f}", m_scale).c_str());
        },
        [this]() {
          m_scale = std::clamp(m_scale + 0.1f, 0.1f, 5.f);
          m_scaleLabel->setString(fmt::format("Scale: {:.1f}", m_scale).c_str());
        });

    m_rotateBtnSpr = ButtonSprite::create(
        m_rotate ? "Angle: Follow" : "Angle: Fixed", "bigFont.fnt",
        "GJ_button_05.png", 0.42f);
    auto *rotateBtn = CCMenuItemExt::createSpriteExtra(
        m_rotateBtnSpr, [this](CCObject *) {
          m_rotate = !m_rotate;
          m_rotateBtnSpr->setString(m_rotate ? "Angle: Follow" : "Angle: Fixed");
        });
    rotateBtn->setPosition({cx, size.height - 160.f});
    menu->addChild(rotateBtn);

    auto *useSpr = ButtonSprite::create("Use Brush", "bigFont.fnt",
                                        "GJ_button_01.png", 0.50f);
    auto *useBtn = CCMenuItemExt::createSpriteExtra(
        useSpr, [this](CCObject *) { this->saveAndClose(true); });
    useBtn->setPosition({cx - 60.f, 26.f});
    menu->addChild(useBtn);

    auto *cancelSpr = ButtonSprite::create("Cancel", "bigFont.fnt",
                                           "GJ_button_06.png", 0.50f);
    auto *cancelBtn = CCMenuItemExt::createSpriteExtra(
        cancelSpr, [this](CCObject *) { this->onClose(nullptr); });
    cancelBtn->setPosition({cx + 68.f, 26.f});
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
  cocos2d::CCLabelBMFont *m_spacingLabel = nullptr;
  cocos2d::CCLabelBMFont *m_scaleLabel = nullptr;
  ButtonSprite *m_rotateBtnSpr = nullptr;
  int m_objectID = 1;
  float m_spacing = 15.f;
  float m_scale = 1.f;
  bool m_rotate = true;
};

} // namespace dt
