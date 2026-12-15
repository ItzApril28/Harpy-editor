#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/TextInput.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace dt {

class TextImportPopup : public geode::Popup {
public:
  static TextImportPopup *create();

protected:
  bool init() override;

private:
  void fetchCatalogIfNeeded();
  void updateFilteredFonts(std::string const &query);
  void refreshFontButtons();
  void selectFont(std::string const &family);
  void loadFontBytes(std::string const &family,
                     std::vector<std::uint8_t> bytes);
  void updateFontPreview();
  void updateDefaultFontButton();
  void onSearchChanged(std::string const &text);
  void onSetDefaultFont(CCObject *);
  void onPrevPage(CCObject *);
  void onNextPage(CCObject *);
  void onLessSize(CCObject *);
  void onMoreSize(CCObject *);
  void onBake(CCObject *);

  geode::TextInput *m_textInput = nullptr;
  geode::TextInput *m_searchInput = nullptr;
  cocos2d::CCMenu *m_fontMenu = nullptr;
  cocos2d::CCNode *m_previewHolder = nullptr;
  cocos2d::CCSprite *m_fontPreview = nullptr;
  cocos2d::CCLabelBMFont *m_statusLabel = nullptr;
  cocos2d::CCLabelBMFont *m_sizeLabel = nullptr;
  cocos2d::CCLabelBMFont *m_pageLabel = nullptr;
  CCMenuItemSpriteExtra *m_defaultFontButton = nullptr;
  ButtonSprite *m_defaultFontButtonSprite = nullptr;

  std::vector<std::string> m_allFamilies;
  std::vector<std::string> m_filteredFamilies;
  int m_page = 0;
  float m_fontHeight = 60.0f;

  std::string m_selectedFamily;
  std::vector<std::uint8_t> m_fontData;
  bool m_catalogLoaded = false;
  bool m_catalogLoading = false;
};

} // namespace dt
