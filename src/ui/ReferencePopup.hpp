#pragma once

#include <Geode/Geode.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>

#include "../gif/GifLoader.hpp"

#include <algorithm>
#include <cmath>

namespace dt {

class ReferencePopup : public geode::Popup {
public:
  static ReferencePopup *create() {
    auto *ret = new ReferencePopup();
    if (ret && ret->init()) {
      ret->autorelease();
      return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
  }

protected:
  static constexpr char const *kReferenceNodeID = "harpy-reference-image";

  cocos2d::CCSprite *findRefSprite() const {
    auto *editorLayer = LevelEditorLayer::get();
    if (!editorLayer || !editorLayer->m_objectLayer)
      return nullptr;
    return typeinfo_cast<cocos2d::CCSprite *>(
        editorLayer->m_objectLayer->getChildByID(kReferenceNodeID));
  }

  bool init() override {
    if (!Popup::init(330.f, 220.f))
      return false;

    this->setTitle("Image Reference");

    if (auto *existing = this->findRefSprite()) {
      m_opacity = static_cast<int>(
          std::lround(existing->getOpacity() / 255.0f * 100.0f));
      m_scale = existing->getScale();
    }

    auto const size = m_mainLayer->getContentSize();
    float const cx = size.width * 0.5f;

    auto *menu = cocos2d::CCMenu::create();
    menu->setPosition(cocos2d::CCPointZero);
    m_mainLayer->addChild(menu, 5);

    auto *loadSpr = ButtonSprite::create("Load Image", "bigFont.fnt",
                                         "GJ_button_01.png", 0.48f);
    auto *loadBtn = CCMenuItemExt::createSpriteExtra(
        loadSpr, [this](CCObject *) { this->onLoadImage(); });
    loadBtn->setPosition({cx, size.height - 56.f});
    menu->addChild(loadBtn);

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
        size.height - 96.f,
        fmt::format("Opacity: {}%", m_opacity).c_str(), &m_opacityLabel,
        [this]() {
          m_opacity = std::clamp(m_opacity - 10, 10, 100);
          m_opacityLabel->setString(
              fmt::format("Opacity: {}%", m_opacity).c_str());
          this->applyToExisting();
        },
        [this]() {
          m_opacity = std::clamp(m_opacity + 10, 10, 100);
          m_opacityLabel->setString(
              fmt::format("Opacity: {}%", m_opacity).c_str());
          this->applyToExisting();
        });

    addStepper(
        size.height - 130.f, fmt::format("Scale: {:.2f}x", m_scale).c_str(),
        &m_scaleLabel,
        [this]() {
          m_scale = std::clamp(m_scale - 0.25f, 0.25f, 5.0f);
          m_scaleLabel->setString(
              fmt::format("Scale: {:.2f}x", m_scale).c_str());
          this->applyToExisting();
        },
        [this]() {
          m_scale = std::clamp(m_scale + 0.25f, 0.25f, 5.0f);
          m_scaleLabel->setString(
              fmt::format("Scale: {:.2f}x", m_scale).c_str());
          this->applyToExisting();
        });

    auto *centerSpr = ButtonSprite::create("Center", "bigFont.fnt",
                                           "GJ_button_04.png", 0.44f);
    auto *centerBtn = CCMenuItemExt::createSpriteExtra(
        centerSpr, [this](CCObject *) { this->onCenter(); });
    centerBtn->setPosition({cx - 86.f, 30.f});
    menu->addChild(centerBtn);

    auto *clearSpr = ButtonSprite::create("Clear", "bigFont.fnt",
                                          "GJ_button_06.png", 0.44f);
    auto *clearBtn = CCMenuItemExt::createSpriteExtra(
        clearSpr, [this](CCObject *) { this->onClear(); });
    clearBtn->setPosition({cx, 30.f});
    menu->addChild(clearBtn);

    auto *doneSpr = ButtonSprite::create("Done", "bigFont.fnt",
                                         "GJ_button_01.png", 0.44f);
    auto *doneBtn = CCMenuItemExt::createSpriteExtra(
        doneSpr, [this](CCObject *) { this->onClose(nullptr); });
    doneBtn->setPosition({cx + 86.f, 30.f});
    menu->addChild(doneBtn);

    return true;
  }

  void applyToExisting() {
    if (auto *spr = this->findRefSprite()) {
      spr->setOpacity(
          static_cast<GLubyte>(std::clamp(m_opacity * 255 / 100, 10, 255)));
      spr->setScale(m_scale);
    }
  }

  void onCenter() {
    auto *editorLayer = LevelEditorLayer::get();
    auto *spr = this->findRefSprite();
    if (!editorLayer || !editorLayer->m_objectLayer || !spr)
      return;
    auto const winSize = cocos2d::CCDirector::get()->getWinSize();
    auto const center = editorLayer->m_objectLayer->convertToNodeSpace(
        {winSize.width * 0.5f, winSize.height * 0.5f});
    spr->setPosition(center);
  }

  void onClear() {
    if (auto *spr = this->findRefSprite()) {
      spr->removeFromParent();
      geode::Notification::create("Reference cleared.",
                                  geode::NotificationIcon::Info)
          ->show();
    }
  }

  void onLoadImage() {
    geode::utils::file::FilePickOptions options;
    options.filters.push_back(
        {"Images & SVG", {"*.png", "*.jpg", "*.jpeg", "*.bmp", "*.gif", "*.svg"}});

    geode::Ref<ReferencePopup> self = this;
    geode::async::spawn(
        geode::utils::file::pick(geode::utils::file::PickMode::OpenFile,
                                 std::move(options)),
        [self](geode::utils::file::PickResult result) {
          if (!result)
            return;
          auto picked = result.unwrap();
          if (!picked)
            return;
          auto bytes = geode::utils::file::readBinary(*picked);
          if (!bytes)
            return;

          std::string name = picked->string();
          if (auto filename = picked->filename())
            name = filename->string();

          auto content = bytes.unwrap();
          auto decoded =
              dt::decodeGif(content.data(), content.size(), std::move(name));
          if (!decoded || decoded.unwrap().frames.empty()) {
            geode::Notification::create("Could not decode reference image.",
                                        geode::NotificationIcon::Error)
                ->show();
            return;
          }

          auto const &img = decoded.unwrap().frames[0];
          auto *tex = new cocos2d::CCTexture2D();
          if (!tex->initWithData(img.rgba.data(),
                                 cocos2d::kCCTexture2DPixelFormat_RGBA8888,
                                 static_cast<unsigned int>(img.width),
                                 static_cast<unsigned int>(img.height),
                                 cocos2d::CCSize(static_cast<float>(img.width),
                                                 static_cast<float>(img.height)))) {
            tex->release();
            return;
          }
          tex->autorelease();

          auto *editorLayer = LevelEditorLayer::get();
          if (!editorLayer || !editorLayer->m_objectLayer)
            return;

          cocos2d::CCPoint pos{};
          if (auto *old = self->findRefSprite()) {
            pos = old->getPosition();
            old->removeFromParent();
          } else {
            auto const winSize = cocos2d::CCDirector::get()->getWinSize();
            pos = editorLayer->m_objectLayer->convertToNodeSpace(
                {winSize.width * 0.5f, winSize.height * 0.5f});
          }

          auto *spr = cocos2d::CCSprite::createWithTexture(tex);
          spr->setID(kReferenceNodeID);
          spr->setPosition(pos);
          spr->setScale(self->m_scale);
          spr->setOpacity(static_cast<GLubyte>(
              std::clamp(self->m_opacity * 255 / 100, 10, 255)));
          editorLayer->m_objectLayer->addChild(spr, -10);

          geode::Notification::create("Reference image placed!",
                                      geode::NotificationIcon::Success)
              ->show();
        });
  }

  cocos2d::CCLabelBMFont *m_opacityLabel = nullptr;
  cocos2d::CCLabelBMFont *m_scaleLabel = nullptr;
  int m_opacity = 50;
  float m_scale = 1.0f;
};

} // namespace dt
