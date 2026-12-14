// Isolates the Editor Tab API headers from the rest of the mod. Some newer
// MSVC versions hit an internal compiler error while compiling those headers;
// clang-cl (or an older MSVC) handles them fine, and this file can be built
// separately if needed.
#include <Geode/Geode.hpp>
#include <alphalaneous.editortab_api/API.hpp>

using namespace geode::prelude;

extern "C" {

void *dt_create_editor_tab_node(cocos2d::CCArray *items) {
  return alpha::editor_tabs::EditorTab::create(items);
}

void *dt_register_build_tab(void *node, cocos2d::CCNode *icon, char const *id,
                            void (*visibilityChanged)(void *, bool),
                            void *context) {
  if (!node)
    return nullptr;

  auto *editorTab = static_cast<alpha::editor_tabs::EditorTab *>(node);
  auto *mode = alpha::editor_tabs::getMode(alpha::editor_tabs::Build);
  if (!mode)
    return nullptr;

  auto *tab = mode->createTab(id, editorTab, icon, 10);
  if (!tab)
    return nullptr;

  if (visibilityChanged) {
    editorTab->addEventListener(alpha::editor_tabs::Tab::SwitchTabEvent(tab),
                                [visibilityChanged, context](bool visible) {
                                  visibilityChanged(context, visible);
                                });
  }

  return tab;
}

} // extern "C"