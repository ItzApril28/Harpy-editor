#include <Geode/Geode.hpp>
#include <Geode/loader/EventExport.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/utils/file.hpp>

#include "../draw/DrawLayer.hpp"
#include "../gif/GifLoader.hpp"
#include "../ui/GifImportPopup.hpp"
#include "../ui/CustomBrushPopup.hpp"
#include "../ui/TextImportPopup.hpp"

#include <string>
#include <utility>

using namespace geode::prelude;

extern "C" {
void *dt_create_editor_tab_node(cocos2d::CCArray *items);
void *dt_register_build_tab(void *node, cocos2d::CCNode *icon, char const *id,
                            void (*visibilityChanged)(void *, bool),
                            void *context);
}

struct EditorUIHook;

static void tabVisibilityTrampoline(void *context, bool visible);

struct EditorUIHook : Modify<EditorUIHook, EditorUI> {
  struct Fields {
    dt::DrawLayer *drawLayer = nullptr;
    CCScale9Sprite *brushBg = nullptr;
    CCScale9Sprite *customBrushBg = nullptr;
    CCScale9Sprite *lineBg = nullptr;
    CCScale9Sprite *curveBg = nullptr;
    CCScale9Sprite *lassoBg = nullptr;
    CCScale9Sprite *polygonBg = nullptr;
    CCScale9Sprite *ellipseBg = nullptr;
    CCScale9Sprite *eraserBg = nullptr;
    CCScale9Sprite *eyedropperBg = nullptr;
    CCScale9Sprite *paintBucketBg = nullptr;
    CCScale9Sprite *magicSelectBg = nullptr;
    CCScale9Sprite *mirrorBg = nullptr;
    CCScale9Sprite *stabilizerBg = nullptr;
    CCMenuItemSpriteExtra *finishButton = nullptr;
    bool drawingTouch = false;
  };

  $override bool init(LevelEditorLayer *editorLayer) {
    if (!EditorUI::init(editorLayer))
      return false;

    if (!editorLayer || !editorLayer->m_objectLayer)
      return true;

    m_fields->drawLayer = dt::DrawLayer::create();
    if (m_fields->drawLayer) {
      m_fields->drawLayer->setID("drawing-tools-layer");
      editorLayer->m_objectLayer->addChild(m_fields->drawLayer, 1000000);
    }

    // Editor Tab API initializes its editor state in its own EditorUI::init
    // hook. Build our tab after the current frame so that hook has run.
    this->scheduleOnce(schedule_selector(EditorUIHook::buildTabDeferred), 0.0f);
    this->refreshColor();
    this->updateToolbar();
    return true;
  }

  void buildTabDeferred(float) {
    this->buildTab();
    this->updateToolbar();
  }

  void buildTab() {
    auto *items = CCArray::create();

    auto addButton = [&](char const *iconFile, char const *fallbackLabel,
                         char const *id, auto callback,
                         CCScale9Sprite **bgOut = nullptr) {
      auto *bg = CCScale9Sprite::create("GJ_button_01.png");
      bg->setContentSize({34.f, 34.f});
      if (bgOut)
        *bgOut = bg;

      CCNode *icon = CCSprite::create(iconFile);
      if (icon && icon->getContentSize().width > 0.f) {
        float const s =
            22.f / std::max(icon->getContentSize().width,
                            icon->getContentSize().height);
        icon->setScale(s);
        icon->setPosition({17.f, 17.f});
        bg->addChild(icon);
      } else {
        auto *lbl = CCLabelBMFont::create(fallbackLabel, "bigFont.fnt");
        lbl->setScale(0.30f);
        lbl->setPosition({17.f, 17.f});
        bg->addChild(lbl);
      }

      auto *button = CCMenuItemExt::createSpriteExtra(bg, callback);
      button->setID(id);
      items->addObject(button);
      return button;
    };

    addButton(
        "brush.png"_spr, "B", "drawing-tools-brush",
        [this](CCObject *) { this->toggleMode(dt::DrawLayer::Mode::Brush); },
        &m_fields->brushBg);

    addButton("custom_brush.png"_spr, "Obj", "drawing-tools-custom-brush",
              [this](CCObject *) {
                if (auto *popup = dt::CustomBrushPopup::create([this](bool enable) {
                      if (enable && m_fields->drawLayer)
                        m_fields->drawLayer->setMode(dt::DrawLayer::Mode::CustomBrush);
                      this->updateToolbar();
                    })) popup->show();
              }, &m_fields->customBrushBg);

    addButton(
        "line.png"_spr, "L", "drawing-tools-line",
        [this](CCObject *) { this->toggleMode(dt::DrawLayer::Mode::Line); },
        &m_fields->lineBg);

    addButton(
        "curve.png"_spr, "C", "drawing-tools-curve",
        [this](CCObject *) { this->toggleMode(dt::DrawLayer::Mode::Curve); },
        &m_fields->curveBg);

    addButton(
        "lasso.png"_spr, "Las", "drawing-tools-lasso",
        [this](CCObject *) { this->toggleMode(dt::DrawLayer::Mode::Lasso); },
        &m_fields->lassoBg);

    addButton(
        "polygon.png"_spr, "P", "drawing-tools-polygon",
        [this](CCObject *) { this->toggleMode(dt::DrawLayer::Mode::Polygon); },
        &m_fields->polygonBg);

    addButton(
        "ellipse.png"_spr, "O", "drawing-tools-ellipse",
        [this](CCObject *) { this->toggleMode(dt::DrawLayer::Mode::Ellipse); },
        &m_fields->ellipseBg);

    addButton(
        "paint_bucket.png"_spr, "Fill", "drawing-tools-paint-bucket",
        [this](CCObject *) {
          this->toggleMode(dt::DrawLayer::Mode::PaintBucket);
        },
        &m_fields->paintBucketBg);

    addButton(
        "eraser.png"_spr, "E", "drawing-tools-eraser",
        [this](CCObject *) { this->toggleMode(dt::DrawLayer::Mode::Eraser); },
        &m_fields->eraserBg);

    addButton(
        "eyedropper.png"_spr, "Pick", "drawing-tools-eyedropper",
        [this](CCObject *) {
          this->toggleMode(dt::DrawLayer::Mode::Eyedropper);
        },
        &m_fields->eyedropperBg);

    addButton(
        "magic_select.png"_spr, "Magic", "drawing-tools-magic-select",
        [this](CCObject *) {
          this->toggleMode(dt::DrawLayer::Mode::MagicSelect);
        },
        &m_fields->magicSelectBg);

    addButton(
        "mirror.png"_spr, "Mir", "drawing-tools-mirror",
        [this](CCObject *) { this->toggleMirror(); }, &m_fields->mirrorBg);

    addButton(
        "stabilizer.png"_spr, "Stab", "drawing-tools-stabilizer",
        [this](CCObject *) { this->toggleStabilizer(); },
        &m_fields->stabilizerBg);

    m_fields->finishButton =
        addButton("finish.png"_spr, "OK", "drawing-tools-finish",
                  [this](CCObject *) {
                    if (!m_fields->drawLayer ||
                        !m_fields->drawLayer->canFinishPolygon())
                      return;
                    m_fields->drawLayer->finishPolygon();
                    this->updateToolbar();
                  });

    addButton("text.png"_spr, "T", "drawing-tools-text", [this](CCObject *) {
      if (auto *popup = dt::TextImportPopup::create())
        popup->show();
    });

    addButton("image.png"_spr, "Img", "drawing-tools-gif",
              [this](CCObject *) { this->openGifPicker(); });

    addButton("select.png"_spr, "Sel", "drawing-tools-select-frame",
              [this](CCObject *) { this->selectFrameGroup(); });

    addButton("help.png"_spr, "?", "drawing-tools-help",
              [this](CCObject *) { this->showHelp(); });

    addButton("settings.png"_spr, "Set", "drawing-tools-settings",
              [](CCObject *) { geode::openSettingsPopup(Mod::get()); });

    auto *tabNode = dt_create_editor_tab_node(items);
    if (!tabNode) {
      log::error("Could not create the Drawing Tools editor tab. Is Editor Tab "
                 "API installed?");
      return;
    }

    CCNode *icon = CCSprite::createWithSpriteFrameName("GJ_hammerIcon_001.png");
    if (icon) {
      icon->setScale(0.8f);
    } else {
      icon = CCSprite::create("logo.png"_spr);
      if (icon)
        icon->setScale(0.2f);
      else
        icon = CCNode::create();
    }

    if (!dt_register_build_tab(tabNode, icon, "itzapril28.drawing-tools-tab",
                               &tabVisibilityTrampoline, this)) {
      log::error("Could not register the Drawing Tools editor tab.");
      return;
    }
    log::info("Drawing Tools editor tab created");
  }

  void onTabVisibility(bool visible) {
    if (visible || !m_fields->drawLayer)
      return;
    m_fields->drawLayer->setMode(dt::DrawLayer::Mode::None);
    m_fields->drawingTouch = false;
    this->updateToolbar();
  }

  void showHelp() {
    auto *popup =
        createQuickPopup("Drawing Tools",
                         "Brush / Line / Curve / Lasso / Polygon / Ellipse.\n"
                         "Eraser: drag to delete | Eyedropper: pick colour.\n"
                         "Paint Bucket: click inside a closed area to fill it.\n"
                         "Magic Select: click an object, or drag a loop around objects.\n"
                         "Stabilizer: smooths freehand strokes (strength in Settings).\n"
                         "Mirror: flip strokes across view centre.\n"
                         "Text: bake Google Fonts to polygons.\n"
                         "Image: import PNG, JPEG, GIF, or SVG.\n"
                         "Custom Brush: stamp any object ID along a stroke.\n"
                         "Alt = grid snap, Shift = axis/circle snap.",
                         "OK", nullptr, nullptr, false);
    if (popup)
      popup->show();
  }

  void selectFrameGroup() {
    auto *editorLayer = LevelEditorLayer::get();
    auto *editorUI = EditorUI::get();
    if (!editorLayer || !editorLayer->m_objects || !editorUI ||
        !editorUI->m_selectedObjects ||
        editorUI->m_selectedObjects->count() == 0) {
      Notification::create("Select an object in the frame first.",
                           NotificationIcon::Error)
          ->show();
      return;
    }

    auto *selected = static_cast<GameObject *>(
        editorUI->m_selectedObjects->objectAtIndex(0));
    if (!selected || !selected->m_groups || selected->m_groupCount <= 0) {
      Notification::create("The selected object has no group ID.",
                           NotificationIcon::Error)
          ->show();
      return;
    }

    int const groupID = (*selected->m_groups)[0];
    auto *groupObjects = CCArray::create();
    for (unsigned int i = 0; i < editorLayer->m_objects->count(); ++i) {
      auto *object = static_cast<GameObject *>(
          editorLayer->m_objects->objectAtIndex(i));
      if (!object || !object->m_groups)
        continue;
      for (short groupIndex = 0;
           groupIndex < object->m_groupCount && groupIndex < 10;
           ++groupIndex) {
        if ((*object->m_groups)[static_cast<size_t>(groupIndex)] == groupID) {
          groupObjects->addObject(object);
          break;
        }
      }
    }

    if (groupObjects->count() == 0)
      return;
    editorUI->deselectAll();
    editorUI->selectObjects(groupObjects, false);
    Notification::create(fmt::format("Selected frame group {}", groupID),
                         NotificationIcon::Success)
        ->show();
  }

  void refreshColor() {
    if (!m_fields->drawLayer)
      return;
    m_fields->drawLayer->setColorID(static_cast<int>(
        Mod::get()->getSettingValue<int64_t>("brush-color-id")));
  }

  void toggleMode(dt::DrawLayer::Mode mode) {
    if (!m_fields->drawLayer)
      return;
    auto const current = m_fields->drawLayer->getMode();
    m_fields->drawLayer->setMode(current == mode ? dt::DrawLayer::Mode::None
                                                 : mode);
    this->refreshColor();
    this->updateToolbar();
  }

  void toggleMirror() {
    if (!m_fields->drawLayer)
      return;
    auto *editorLayer = LevelEditorLayer::get();
    double mirrorX = 0.0;
    if (editorLayer && editorLayer->m_objectLayer) {
      auto const winSize = CCDirector::get()->getWinSize();
      auto const center = editorLayer->m_objectLayer->convertToNodeSpace(
          {winSize.width * 0.5f, winSize.height * 0.5f});
      mirrorX = center.x;
    }
    m_fields->drawLayer->setMirror(!m_fields->drawLayer->isMirror(), mirrorX);
    this->updateToolbar();
  }

  void toggleStabilizer() {
    if (!m_fields->drawLayer)
      return;
    m_fields->drawLayer->setStabilizer(!m_fields->drawLayer->isStabilizer());
    this->updateToolbar();
  }

  void updateToolbar() {
    if (!m_fields->drawLayer)
      return;

    auto const mode = m_fields->drawLayer->getMode();
    bool const canFinish = m_fields->drawLayer->canFinishPolygon();

    if (m_fields->finishButton) {
      m_fields->finishButton->setEnabled(canFinish);
      m_fields->finishButton->setOpacity(canFinish ? 255 : 100);
    }

    auto setHighlight = [](CCScale9Sprite *bg, bool active,
                           ccColor3B activeColor = ccc3(120, 255, 140)) {
      if (bg)
        bg->setColor(active ? activeColor : ccc3(255, 255, 255));
    };

    setHighlight(m_fields->brushBg, mode == dt::DrawLayer::Mode::Brush);
    setHighlight(m_fields->customBrushBg, mode == dt::DrawLayer::Mode::CustomBrush);
    setHighlight(m_fields->lineBg, mode == dt::DrawLayer::Mode::Line);
    setHighlight(m_fields->curveBg, mode == dt::DrawLayer::Mode::Curve);
    setHighlight(m_fields->lassoBg, mode == dt::DrawLayer::Mode::Lasso);
    setHighlight(m_fields->polygonBg, mode == dt::DrawLayer::Mode::Polygon);
    setHighlight(m_fields->ellipseBg, mode == dt::DrawLayer::Mode::Ellipse);
    setHighlight(m_fields->eraserBg, mode == dt::DrawLayer::Mode::Eraser,
                 ccc3(255, 130, 130));
    setHighlight(m_fields->eyedropperBg,
                 mode == dt::DrawLayer::Mode::Eyedropper,
                 ccc3(255, 230, 110));
    setHighlight(m_fields->paintBucketBg,
                 mode == dt::DrawLayer::Mode::PaintBucket,
                 ccc3(255, 200, 110));
    setHighlight(m_fields->magicSelectBg,
                 mode == dt::DrawLayer::Mode::MagicSelect,
                 ccc3(190, 140, 255));
    setHighlight(m_fields->mirrorBg, m_fields->drawLayer->isMirror(),
                 ccc3(100, 220, 255));
    setHighlight(m_fields->stabilizerBg,
                 m_fields->drawLayer->isStabilizer(),
                 ccc3(100, 220, 255));
  }

  cocos2d::CCPoint layerPosition(CCTouch *touch) {
    auto *objectLayer = LevelEditorLayer::get()->m_objectLayer;
    auto const glPoint =
        CCDirector::get()->convertToGL(touch->getLocationInView());
    return objectLayer->convertToNodeSpace(this->convertToWorldSpace(glPoint));
  }

  $override bool ccTouchBegan(CCTouch *touch, CCEvent *event) {
    if (m_fields->drawLayer && m_fields->drawLayer->isActive()) {
      m_fields->drawingTouch = true;
      m_fields->drawLayer->handleTouchStart(this->layerPosition(touch));
      this->updateToolbar();
      return true;
    }

    return EditorUI::ccTouchBegan(touch, event);
  }

  $override void ccTouchMoved(CCTouch *touch, CCEvent *event) {
    if (m_fields->drawingTouch && m_fields->drawLayer) {
      m_fields->drawLayer->handleTouchMove(this->layerPosition(touch));
      return;
    }
    EditorUI::ccTouchMoved(touch, event);
  }

  $override void ccTouchEnded(CCTouch *touch, CCEvent *event) {
    if (m_fields->drawingTouch && m_fields->drawLayer) {
      m_fields->drawLayer->handleTouchEnd(this->layerPosition(touch));
      m_fields->drawingTouch = false;
      this->updateToolbar();
      return;
    }
    EditorUI::ccTouchEnded(touch, event);
  }

  $override void keyDown(cocos2d::enumKeyCodes key, double timestamp) {
    if (m_fields->drawLayer && m_fields->drawLayer->isActive()) {
      if (key == KEY_Enter) {
        if (m_fields->drawLayer->canFinishPolygon()) {
          m_fields->drawLayer->finishPolygon();
          this->updateToolbar();
        }
        return;
      }
      if (key == KEY_Escape) {
        m_fields->drawLayer->cancel();
        m_fields->drawingTouch = false;
        this->updateToolbar();
        return;
      }
    }

    EditorUI::keyDown(key, timestamp);
  }

  void openGifPicker() {
    utils::file::FilePickOptions options;
    options.filters.push_back(
        {"Image files", {"*.png", "*.jpg", "*.jpeg", "*.gif", "*.bmp", "*.svg"}});
    options.filters.push_back({"PNG images", {"*.png"}});
    options.filters.push_back({"JPEG images", {"*.jpg", "*.jpeg"}});
    options.filters.push_back({"GIF animations", {"*.gif"}});
    options.filters.push_back({"SVG images", {"*.svg"}});

    geode::async::spawn(
        utils::file::pick(utils::file::PickMode::OpenFile, std::move(options)),
        [](utils::file::PickResult result) {
          if (!result) {
            Notification::create("Could not open the file picker.",
                                 NotificationIcon::Error)
                ->show();
            return;
          }

          auto picked = result.unwrap();
          if (!picked)
            return;

          auto bytes = utils::file::readBinary(*picked);
          if (!bytes) {
            Notification::create(bytes.unwrapErr().toString(),
                                 NotificationIcon::Error)
                ->show();
            return;
          }

          std::string name = picked->string();
          if (auto filename = picked->filename()) {
            name = filename->string();
          }

          auto content = bytes.unwrap();
          auto gif =
              dt::decodeGif(content.data(), content.size(), std::move(name));
          if (!gif) {
            Notification::create(gif.unwrapErr(), NotificationIcon::Error)
                ->show();
            return;
          }

          if (auto *popup = dt::GifImportPopup::create(gif.unwrap())) {
            popup->show();
          }
        });
  }
};

static void tabVisibilityTrampoline(void *context, bool visible) {
  if (auto *self = static_cast<EditorUIHook *>(context)) {
    self->onTabVisibility(visible);
  }
}
