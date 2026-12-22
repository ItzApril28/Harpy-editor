#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/TextInput.hpp>

#include "../geom/Geometry.hpp"

#include <algorithm>
#include <cmath>

namespace dt {

class FillObjectPopup : public geode::Popup {
public:
  static FillObjectPopup *create(cocos2d::CCPoint cornerA,
                                 cocos2d::CCPoint cornerB,
                                 int initialObjectID) {
    auto *ret = new FillObjectPopup();
    if (ret && ret->init(cornerA, cornerB, initialObjectID)) {
      ret->autorelease();
      return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
  }

protected:
  bool init(cocos2d::CCPoint cornerA, cocos2d::CCPoint cornerB,
            int initialObjectID) {
    if (!Popup::init(340.f, 230.f))
      return false;

    this->setTitle("Fill Object Area");

    m_minX = std::min(cornerA.x, cornerB.x);
    m_maxX = std::max(cornerA.x, cornerB.x);
    m_minY = std::min(cornerA.y, cornerB.y);
    m_maxY = std::max(cornerA.y, cornerB.y);
    m_objectID = std::max(1, initialObjectID);

    auto const size = m_mainLayer->getContentSize();
    float const cx = size.width * 0.5f;

    auto *idLabel = cocos2d::CCLabelBMFont::create("Object ID:", "goldFont.fnt");
    idLabel->setScale(0.48f);
    idLabel->setPosition({cx - 72.f, size.height - 56.f});
    m_mainLayer->addChild(idLabel);

    m_idInput = geode::TextInput::create(120.f, "Object ID", "bigFont.fnt");
    m_idInput->setCommonFilter(geode::CommonFilter::Uint);
    m_idInput->setString(fmt::format("{}", m_objectID));
    m_idInput->setPosition({cx + 55.f, size.height - 56.f});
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
      auto *decBtn = CCMenuItemExt::createSpriteExtra(
          decSpr, [onDec](CCObject *) { onDec(); });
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
      auto *incBtn = CCMenuItemExt::createSpriteExtra(
          incSpr, [onInc](CCObject *) { onInc(); });
      incBtn->setPosition({cx + 88.f, y});
      menu->addChild(incBtn);
    };

    addStepper(
        size.height - 94.f, fmt::format("Step X: {}", static_cast<int>(m_stepX)).c_str(),
        &m_stepXLabel,
        [this]() {
          m_stepX = std::clamp(m_stepX - 5.f, 5.f, 120.f);
          m_stepXLabel->setString(
              fmt::format("Step X: {}", static_cast<int>(m_stepX)).c_str());
          this->updateCountLabel();
        },
        [this]() {
          m_stepX = std::clamp(m_stepX + 5.f, 5.f, 120.f);
          m_stepXLabel->setString(
              fmt::format("Step X: {}", static_cast<int>(m_stepX)).c_str());
          this->updateCountLabel();
        });

    addStepper(
        size.height - 126.f, fmt::format("Step Y: {}", static_cast<int>(m_stepY)).c_str(),
        &m_stepYLabel,
        [this]() {
          m_stepY = std::clamp(m_stepY - 5.f, 5.f, 120.f);
          m_stepYLabel->setString(
              fmt::format("Step Y: {}", static_cast<int>(m_stepY)).c_str());
          this->updateCountLabel();
        },
        [this]() {
          m_stepY = std::clamp(m_stepY + 5.f, 5.f, 120.f);
          m_stepYLabel->setString(
              fmt::format("Step Y: {}", static_cast<int>(m_stepY)).c_str());
          this->updateCountLabel();
        });

    m_countLabel = cocos2d::CCLabelBMFont::create("", "chatFont.fnt");
    m_countLabel->setScale(0.62f);
    m_countLabel->setPosition({cx, 62.f});
    m_mainLayer->addChild(m_countLabel);
    this->updateCountLabel();

    auto *fillSpr =
        ButtonSprite::create("Fill", "bigFont.fnt", "GJ_button_01.png", 0.50f);
    auto *fillBtn = CCMenuItemExt::createSpriteExtra(
        fillSpr, [this](CCObject *) { this->onFill(); });
    fillBtn->setPosition({cx - 58.f, 26.f});
    menu->addChild(fillBtn);

    auto *cancelSpr = ButtonSprite::create("Cancel", "bigFont.fnt",
                                           "GJ_button_06.png", 0.50f);
    auto *cancelBtn = CCMenuItemExt::createSpriteExtra(
        cancelSpr, [this](CCObject *) { this->onClose(nullptr); });
    cancelBtn->setPosition({cx + 62.f, 26.f});
    menu->addChild(cancelBtn);

    return true;
  }

  int estimateCount() const {
    int const cols = std::max(
        1, static_cast<int>(std::floor((m_maxX - m_minX) / m_stepX + 0.01f)) + 1);
    int const rows = std::max(
        1, static_cast<int>(std::floor((m_maxY - m_minY) / m_stepY + 0.01f)) + 1);
    return cols * rows;
  }

  void updateCountLabel() {
    if (!m_countLabel)
      return;
    int const est = this->estimateCount();
    m_countLabel->setString(
        fmt::format("Area: {}x{}  ({} objects)",
                    static_cast<int>(std::round(m_maxX - m_minX)),
                    static_cast<int>(std::round(m_maxY - m_minY)), est)
            .c_str());
  }

  void onFill() {
    auto *editorLayer = LevelEditorLayer::get();
    if (!editorLayer)
      return;

    if (m_idInput) {
      if (auto parsed =
              geode::utils::numFromString<int>(m_idInput->getString())) {
        m_objectID = std::clamp(parsed.unwrap(), 1, 100000);
      }
    }

    int const est = this->estimateCount();
    if (est > 12000) {
      geode::Notification::create("Too many objects (>12,000). Increase Step.",
                                  geode::NotificationIcon::Error)
          ->show();
      return;
    }

    int const colorID = static_cast<int>(
        geode::Mod::get()->getSettingValue<int64_t>("brush-color-id"));
    auto *created = cocos2d::CCArray::create();

    int const cols = std::max(
        1, static_cast<int>(std::floor((m_maxX - m_minX) / m_stepX + 0.01f)) + 1);
    int const rows = std::max(
        1, static_cast<int>(std::floor((m_maxY - m_minY) / m_stepY + 0.01f)) + 1);

    for (int r = 0; r < rows; ++r) {
      float const y = m_minY + static_cast<float>(r) * m_stepY;
      for (int c = 0; c < cols; ++c) {
        float const x = m_minX + static_cast<float>(c) * m_stepX;
        auto *obj = editorLayer->createObject(m_objectID, {x, y}, false);
        if (!obj)
          continue;
        if (obj->m_baseColor)
          obj->m_baseColor->m_colorID = colorID;
        if (obj->m_detailColor)
          obj->m_detailColor->m_colorID = colorID;
        if (obj->m_baseColor || obj->m_detailColor)
          obj->m_updateParents = true;
        if (editorLayer->m_undoObjects &&
            editorLayer->m_undoObjects->count() > 0) {
          editorLayer->m_undoObjects->removeLastObject();
        }
        created->addObject(obj);
      }
    }

    if (created->count() > 0) {
      finalizeObjects(editorLayer, created);
      geode::Notification::create(
          fmt::format("Filled {} objects (ID {})", created->count(), m_objectID),
          geode::NotificationIcon::Success)
          ->show();
    }
    this->onClose(nullptr);
  }

  float m_minX = 0.f, m_maxX = 0.f, m_minY = 0.f, m_maxY = 0.f;
  int m_objectID = 1;
  float m_stepX = 30.f;
  float m_stepY = 30.f;
  geode::TextInput *m_idInput = nullptr;
  cocos2d::CCLabelBMFont *m_stepXLabel = nullptr;
  cocos2d::CCLabelBMFont *m_stepYLabel = nullptr;
  cocos2d::CCLabelBMFont *m_countLabel = nullptr;
};

} // namespace dt
