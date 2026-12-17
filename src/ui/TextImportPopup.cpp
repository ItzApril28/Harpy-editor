#include "TextImportPopup.hpp"

#include "../geom/Geometry.hpp"
#include "../geom/Types.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#include <Geode/ui/NineSlice.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>
#include <matjson.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>

using namespace geode::prelude;

namespace dt {
namespace {

std::vector<std::string> const kDefaultPopularFonts = {
    "Roboto",      "Montserrat",       "Bangers",   "Fredoka",
    "Orbitron",    "Press Start 2P",   "Pacifico",  "Lobster",
    "Anton",       "Permanent Marker", "Comfortaa", "Oswald",
};

std::string urlEncode(std::string const &value) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(value.size() * 2);
  for (unsigned char c : value) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(static_cast<char>(c));
    } else if (c == ' ') {
      out.push_back('+');
    } else {
      out.push_back('%');
      out.push_back(kHex[(c >> 4) & 0xF]);
      out.push_back(kHex[c & 0xF]);
    }
  }
  return out;
}

std::string sanitizeFilename(std::string const &name) {
  std::string out;
  out.reserve(name.size());
  for (unsigned char c : name) {
    if (std::isalnum(c) || c == '-' || c == '_') {
      out.push_back(static_cast<char>(c));
    } else if (c == ' ') {
      out.push_back('_');
    }
  }
  return out.empty() ? "font" : out;
}

std::string toLowerCopy(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

std::vector<int> decodeUtf8(std::string const &text) {
  std::vector<int> out;
  for (size_t i = 0; i < text.size();) {
    auto const lead = static_cast<unsigned char>(text[i]);
    int cp = 0xfffd;
    size_t count = 1;
    if (lead < 0x80) cp = lead;
    else if ((lead & 0xe0) == 0xc0 && i + 1 < text.size()) {
      cp = ((lead & 0x1f) << 6) | (static_cast<unsigned char>(text[i + 1]) & 0x3f); count = 2;
    } else if ((lead & 0xf0) == 0xe0 && i + 2 < text.size()) {
      cp = ((lead & 0x0f) << 12) | ((static_cast<unsigned char>(text[i + 1]) & 0x3f) << 6) | (static_cast<unsigned char>(text[i + 2]) & 0x3f); count = 3;
    } else if ((lead & 0xf8) == 0xf0 && i + 3 < text.size()) {
      cp = ((lead & 0x07) << 18) | ((static_cast<unsigned char>(text[i + 1]) & 0x3f) << 12) | ((static_cast<unsigned char>(text[i + 2]) & 0x3f) << 6) | (static_cast<unsigned char>(text[i + 3]) & 0x3f); count = 4;
    }
    if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) cp = 0xfffd;
    out.push_back(cp);
    i += count;
  }
  return out;
}

double ringSignedArea(std::vector<Vec2> const &ring) {
  double sum = 0.0;
  for (size_t i = 0; i < ring.size(); ++i) {
    auto const &a = ring[i];
    auto const &b = ring[(i + 1) % ring.size()];
    sum += a.cross(b);
  }
  return sum * 0.5;
}

bool pointInRing(Vec2 const &pt, std::vector<Vec2> const &ring) {
  bool inside = false;
  for (size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
    auto const &a = ring[i];
    auto const &b = ring[j];
    bool const intersect = ((a.y > pt.y) != (b.y > pt.y)) &&
                           (pt.x < (b.x - a.x) * (pt.y - a.y) /
                                           ((b.y - a.y) + 1e-12) +
                                       a.x);
    if (intersect)
      inside = !inside;
  }
  return inside;
}

double pointToSegmentDist(Vec2 const &p, Vec2 const &a, Vec2 const &b) {
  Vec2 const ab = b - a;
  double const lenSq = ab.lengthSq();
  if (lenSq < 1e-12)
    return p.distanceTo(a);
  double const t = std::clamp((p - a).dot(ab) / lenSq, 0.0, 1.0);
  return p.distanceTo(a + ab * t);
}

void flattenQuadBezier(Vec2 p0, Vec2 c, Vec2 p1, double tol,
                       std::vector<Vec2> &out, int depth = 0) {
  if (depth >= 4 || pointToSegmentDist(c, p0, p1) <= tol) {
    out.push_back(p1);
    return;
  }
  Vec2 const q0 = (p0 + c) * 0.5;
  Vec2 const q1 = (c + p1) * 0.5;
  Vec2 const mid = (q0 + q1) * 0.5;
  flattenQuadBezier(p0, q0, mid, tol, out, depth + 1);
  flattenQuadBezier(mid, q1, p1, tol, out, depth + 1);
}

void flattenCubicBezier(Vec2 p0, Vec2 c1, Vec2 c2, Vec2 p1, double tol,
                        std::vector<Vec2> &out, int depth = 0) {
  double const d1 = pointToSegmentDist(c1, p0, p1);
  double const d2 = pointToSegmentDist(c2, p0, p1);
  if (depth >= 4 || std::max(d1, d2) <= tol) {
    out.push_back(p1);
    return;
  }
  Vec2 const q0 = (p0 + c1) * 0.5;
  Vec2 const q1 = (c1 + c2) * 0.5;
  Vec2 const q2 = (c2 + p1) * 0.5;
  Vec2 const r0 = (q0 + q1) * 0.5;
  Vec2 const r1 = (q1 + q2) * 0.5;
  Vec2 const mid = (r0 + r1) * 0.5;
  flattenCubicBezier(p0, q0, r0, mid, tol, out, depth + 1);
  flattenCubicBezier(mid, r1, q2, p1, tol, out, depth + 1);
}

std::vector<Vec2> simplifyRingRDP(std::vector<Vec2> const &ring, double eps) {
  if (ring.size() <= 4)
    return ring;
  std::vector<char> keep(ring.size(), 0);
  keep.front() = 1;
  keep.back() = 1;
  struct Span {
    size_t a, b;
  };
  std::vector<Span> stack{{0, ring.size() - 1}};
  while (!stack.empty()) {
    auto [a, b] = stack.back();
    stack.pop_back();
    if (b <= a + 1)
      continue;
    double best = -1.0;
    size_t bestIdx = a;
    for (size_t i = a + 1; i < b; ++i) {
      double const d = pointToSegmentDist(ring[i], ring[a], ring[b]);
      if (d > best) {
        best = d;
        bestIdx = i;
      }
    }
    if (best > eps) {
      keep[bestIdx] = 1;
      stack.push_back({a, bestIdx});
      stack.push_back({bestIdx, b});
    }
  }
  std::vector<Vec2> out;
  out.reserve(ring.size());
  for (size_t i = 0; i < ring.size(); ++i) {
    if (keep[i])
      out.push_back(ring[i]);
  }
  return out;
}

std::vector<Polygon> glyphToPolygons(stbtt_fontinfo const &font, int codepoint,
                                     double scale, Vec2 offset,
                                     double flatnessTol) {
  stbtt_vertex *vertices = nullptr;
  int const numVerts = stbtt_GetCodepointShape(&font, codepoint, &vertices);
  if (numVerts <= 0 || !vertices)
    return {};

  std::vector<std::vector<Vec2>> rings;
  std::vector<Vec2> current;
  Vec2 curPos{};

  auto pushPoint = [&](Vec2 p) {
    if (current.empty() || current.back().distanceTo(p) > 0.08) {
      current.push_back(p);
    }
  };

  auto flushRing = [&]() {
    if (current.size() >= 3) {
      if (current.front().distanceTo(current.back()) <= 0.08)
        current.pop_back();
      auto simplified = simplifyRingRDP(current, flatnessTol * 0.85);
      if (simplified.size() >= 3)
        rings.push_back(std::move(simplified));
    }
    current.clear();
  };

  for (int i = 0; i < numVerts; ++i) {
    stbtt_vertex const &v = vertices[i];
    Vec2 const p{offset.x + v.x * scale, offset.y + v.y * scale};
    switch (v.type) {
    case STBTT_vmove:
      flushRing();
      curPos = p;
      pushPoint(p);
      break;
    case STBTT_vline:
      curPos = p;
      pushPoint(p);
      break;
    case STBTT_vcurve: {
      Vec2 const c{offset.x + v.cx * scale, offset.y + v.cy * scale};
      std::vector<Vec2> pts;
      flattenQuadBezier(curPos, c, p, flatnessTol, pts);
      for (auto const &pt : pts)
        pushPoint(pt);
      curPos = p;
      break;
    }
    case STBTT_vcubic: {
      Vec2 const c1{offset.x + v.cx * scale, offset.y + v.cy * scale};
      Vec2 const c2{offset.x + v.cx1 * scale, offset.y + v.cy1 * scale};
      std::vector<Vec2> pts;
      flattenCubicBezier(curPos, c1, c2, p, flatnessTol, pts);
      for (auto const &pt : pts)
        pushPoint(pt);
      curPos = p;
      break;
    }
    default:
      break;
    }
  }
  flushRing();
  stbtt_FreeShape(&font, vertices);

  if (rings.empty())
    return {};

  std::vector<double> areas(rings.size(), 0.0);
  for (size_t i = 0; i < rings.size(); ++i)
    areas[i] = ringSignedArea(rings[i]);

  std::vector<Polygon> polygons;
  std::vector<size_t> outerRingIndices;
  for (size_t i = 0; i < rings.size(); ++i) {
    if (areas[i] < 0.0) {
      Polygon poly;
      poly.outer = rings[i];
      polygons.push_back(std::move(poly));
      outerRingIndices.push_back(i);
    }
  }

  if (polygons.empty()) {
    for (auto &ring : rings) {
      Polygon poly;
      poly.outer = std::move(ring);
      polygons.push_back(std::move(poly));
    }
    return polygons;
  }

  for (size_t i = 0; i < rings.size(); ++i) {
    if (areas[i] >= 0.0 && !rings[i].empty()) {
      Vec2 const &sample = rings[i].front();
      size_t bestOuter = polygons.size();
      double bestArea = 1e18;
      for (size_t j = 0; j < polygons.size(); ++j) {
        double const outerAbs = std::abs(areas[outerRingIndices[j]]);
        if (outerAbs < bestArea && pointInRing(sample, polygons[j].outer)) {
          bestArea = outerAbs;
          bestOuter = j;
        }
      }
      if (bestOuter < polygons.size()) {
        polygons[bestOuter].holes.push_back(rings[i]);
      }
    }
  }

  return polygons;
}

std::string extractTtfUrlFromCss(std::string const &css) {
  size_t pos = 0;
  while ((pos = css.find("https://", pos)) != std::string::npos) {
    size_t end = css.find_first_of(")'\"\r\n ", pos);
    if (end == std::string::npos)
      end = css.size();
    std::string candidate = css.substr(pos, end - pos);
    if (candidate.find(".ttf") != std::string::npos ||
        candidate.find(".otf") != std::string::npos) {
      return candidate;
    }
    pos = end;
  }
  return {};
}

} // namespace

TextImportPopup *TextImportPopup::create() {
  auto *ret = new TextImportPopup();
  if (ret && ret->init()) {
    ret->autorelease();
    return ret;
  }
  CC_SAFE_DELETE(ret);
  return nullptr;
}

bool TextImportPopup::init() {
  if (!Popup::init(400.f, 280.f))
    return false;

  this->setTitle("Text to Polygons");

  auto const size = m_mainLayer->getContentSize();
  float const cx = size.width * 0.5f;

  // 1. Primary text input
  m_textInput =
      geode::TextInput::create(344.f, "Enter text to bake...", "bigFont.fnt");
  m_textInput->setString("Hello GD");
  m_textInput->setCallback([this](std::string const &) {
    this->updateFontPreview();
  });
  m_textInput->setPosition({cx, size.height - 46.f});
  m_mainLayer->addChild(m_textInput);

  // 2. Font Browser Card
  auto *browserBg = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  browserBg->setColor({28, 18, 12});
  browserBg->setOpacity(115);
  browserBg->setContentSize({344.f, 112.f});
  browserBg->setPosition({cx, 156.f});
  m_mainLayer->addChild(browserBg);

  m_searchInput =
      geode::TextInput::create(258.f, "Search Google Fonts...", "bigFont.fnt");
  m_searchInput->setCallback([this](std::string const &str) {
    this->onSearchChanged(str);
  });
  m_searchInput->setPosition({cx - 30.f, 194.f});
  m_mainLayer->addChild(m_searchInput, 2);

  auto *menu = CCMenu::create();
  menu->setPosition(CCPointZero);
  m_mainLayer->addChild(menu, 5);

  auto *searchBtnSpr = ButtonSprite::create("Load", 56, true, "bigFont.fnt",
                                            "GJ_button_04.png", 24.f, 0.36f);
  auto *searchBtn = CCMenuItemExt::createSpriteExtra(
      searchBtnSpr, [this](CCObject *) {
        std::string q = m_searchInput ? m_searchInput->getString() : "";
        if (!q.empty())
          this->selectFont(q);
      });
  searchBtn->setPosition({cx + 136.f, 194.f});
  menu->addChild(searchBtn);

  m_fontMenu = CCMenu::create();
  m_fontMenu->setPosition(CCPointZero);
  m_mainLayer->addChild(m_fontMenu, 5);

  auto *prevSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  prevSpr->setScale(0.38f);
  auto *prevBtn = CCMenuItemExt::createSpriteExtra(
      prevSpr, [this](CCObject *s) { this->onPrevPage(s); });
  prevBtn->setPosition({cx - 60.f, 113.f});
  menu->addChild(prevBtn);

  m_pageLabel = CCLabelBMFont::create("Page 1", "goldFont.fnt");
  m_pageLabel->setScale(0.36f);
  m_pageLabel->setPosition({cx, 113.f});
  m_mainLayer->addChild(m_pageLabel, 2);

  auto *nextSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  nextSpr->setFlipX(true);
  nextSpr->setScale(0.38f);
  auto *nextBtn = CCMenuItemExt::createSpriteExtra(
      nextSpr, [this](CCObject *s) { this->onNextPage(s); });
  nextBtn->setPosition({cx + 60.f, 113.f});
  menu->addChild(nextBtn);

  // 3. Live Font Previewer Card + Status Footer
  auto *previewBg = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  previewBg->setColor({16, 20, 30});
  previewBg->setOpacity(225);
  previewBg->setContentSize({344.f, 50.f});
  previewBg->setPosition({cx, 68.f});
  m_mainLayer->addChild(previewBg);

  auto *previewDivider = CCLayerColor::create({255, 255, 255, 22}, 328.f, 1.f);
  previewDivider->setPosition({cx - 164.f, 62.f});
  m_mainLayer->addChild(previewDivider, 1);

  m_previewHolder = CCNode::create();
  m_previewHolder->setContentSize({330.f, 26.f});
  m_previewHolder->setAnchorPoint({0.5f, 0.5f});
  m_previewHolder->setPosition({cx, 78.f});
  m_mainLayer->addChild(m_previewHolder, 2);

  m_statusLabel =
      CCLabelBMFont::create("Pick or search a Google Font", "chatFont.fnt");
  m_statusLabel->setAnchorPoint({0.f, 0.5f});
  m_statusLabel->setScale(0.46f);
  m_statusLabel->setPosition({cx - 164.f, 52.5f});
  m_mainLayer->addChild(m_statusLabel, 2);

  m_defaultFontButtonSprite = ButtonSprite::create(
      "Set Default", 82, true, "bigFont.fnt", "GJ_button_05.png", 18.f, 0.26f);
  m_defaultFontButton = CCMenuItemExt::createSpriteExtra(
      m_defaultFontButtonSprite,
      [this](CCObject *sender) { this->onSetDefaultFont(sender); });
  m_defaultFontButton->setPosition({cx + 120.f, 52.5f});
  m_defaultFontButton->setEnabled(false);
  m_defaultFontButton->setOpacity(100);
  menu->addChild(m_defaultFontButton);

  // 4. Bottom Action Row
  auto *sizePill = geode::NineSlice::create("square02b_001.png", {0, 0, 80, 80});
  sizePill->setColor({28, 18, 12});
  sizePill->setOpacity(125);
  sizePill->setContentSize({112.f, 22.f});
  sizePill->setPosition({cx - 116.f, 22.f});
  m_mainLayer->addChild(sizePill);

  auto *lessSizeSpr =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  lessSizeSpr->setScale(0.36f);
  auto *lessSizeBtn = CCMenuItemExt::createSpriteExtra(
      lessSizeSpr, [this](CCObject *s) { this->onLessSize(s); });
  lessSizeBtn->setPosition({cx - 160.f, 22.f});
  menu->addChild(lessSizeBtn);

  m_sizeLabel = CCLabelBMFont::create("Size: 60", "goldFont.fnt");
  m_sizeLabel->setScale(0.36f);
  m_sizeLabel->setPosition({cx - 116.f, 22.f});
  m_mainLayer->addChild(m_sizeLabel, 2);

  auto *moreSizeSpr =
      CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
  moreSizeSpr->setFlipX(true);
  moreSizeSpr->setScale(0.36f);
  auto *moreSizeBtn = CCMenuItemExt::createSpriteExtra(
      moreSizeSpr, [this](CCObject *s) { this->onMoreSize(s); });
  moreSizeBtn->setPosition({cx - 72.f, 22.f});
  menu->addChild(moreSizeBtn);

  auto *bakeSpr = ButtonSprite::create("Bake Text", 98, true, "bigFont.fnt",
                                       "GJ_button_01.png", 22.f, 0.33f);
  auto *bakeBtn = CCMenuItemExt::createSpriteExtra(
      bakeSpr, [this](CCObject *s) { this->onBake(s); });
  bakeBtn->setPosition({cx + 28.f, 22.f});
  menu->addChild(bakeBtn);

  auto *cancelSpr = ButtonSprite::create("Cancel", 82, true, "bigFont.fnt",
                                         "GJ_button_06.png", 22.f, 0.33f);
  auto *cancelBtn = CCMenuItemExt::createSpriteExtra(
      cancelSpr, [this](CCObject *) { this->onClose(nullptr); });
  cancelBtn->setPosition({cx + 136.f, 22.f});
  menu->addChild(cancelBtn);

  m_allFamilies = kDefaultPopularFonts;
  this->updateFilteredFonts("");
  this->fetchCatalogIfNeeded();
  auto *mod = Mod::get();
  std::string const defaultFont =
      mod->getSavedValue<std::string>("text-default-font", "Roboto");
  this->selectFont(defaultFont.empty() ? "Roboto" : defaultFont);
  return true;
}

void TextImportPopup::fetchCatalogIfNeeded() {
  if (m_catalogLoaded || m_catalogLoading)
    return;
  m_catalogLoading = true;

  Ref<TextImportPopup> self = this;
  geode::async::spawn(
      web::WebRequest()
          .userAgent("curl/8.0")
          .get("https://fonts.google.com/metadata/fonts"),
      [self](web::WebResponse res) {
        self->m_catalogLoading = false;
        if (!res.ok())
          return;
        auto strRes = res.string();
        if (!strRes)
          return;
        std::string raw = strRes.unwrap();
        if (raw.rfind(")]}'", 0) == 0) {
          auto nl = raw.find('\n');
          if (nl != std::string::npos)
            raw = raw.substr(nl + 1);
        }
        auto parsed = matjson::parse(raw);
        if (!parsed)
          return;
        auto &root = parsed.unwrap();
        if (!root.contains("familyMetadataList") ||
            !root["familyMetadataList"].isArray())
          return;

        std::vector<std::string> families;
        for (auto const &item : root["familyMetadataList"].asArray().unwrap()) {
          if (item.contains("family") && item["family"].isString()) {
            families.push_back(item["family"].asString().unwrap());
          }
        }
        if (!families.empty()) {
          self->m_allFamilies = std::move(families);
          self->m_catalogLoaded = true;
          std::string query =
              self->m_searchInput ? self->m_searchInput->getString() : "";
          self->updateFilteredFonts(query);
        }
      });
}

void TextImportPopup::updateFilteredFonts(std::string const &query) {
  m_filteredFamilies.clear();
  std::string const qLower = toLowerCopy(query);
  for (auto const &f : m_allFamilies) {
    if (qLower.empty() || toLowerCopy(f).find(qLower) != std::string::npos) {
      m_filteredFamilies.push_back(f);
      if (m_filteredFamilies.size() >= 120)
        break;
    }
  }
  m_page = 0;
  this->refreshFontButtons();
}

void TextImportPopup::refreshFontButtons() {
  if (!m_fontMenu)
    return;
  m_fontMenu->removeAllChildren();

  constexpr int kPerPage = 4;
  int const totalPages = std::max(
      1, static_cast<int>((m_filteredFamilies.size() + kPerPage - 1) / kPerPage));
  m_page = std::clamp(m_page, 0, totalPages - 1);

  if (m_pageLabel) {
    m_pageLabel->setString(
        fmt::format("Page {}/{}", m_page + 1, totalPages).c_str());
  }

  auto const size = m_mainLayer->getContentSize();
  float const cx = size.width * 0.5f;
  int const start = m_page * kPerPage;
  for (int i = 0; i < kPerPage; ++i) {
    size_t const idx = static_cast<size_t>(start + i);
    if (idx >= m_filteredFamilies.size())
      break;
    std::string family = m_filteredFamilies[idx];
    std::string label =
        family.size() > 16 ? family.substr(0, 14) + ".." : family;
    bool const selected = (family == m_selectedFamily);
    auto *spr = ButtonSprite::create(
        label.c_str(), 132, true, "bigFont.fnt",
        selected ? "GJ_button_01.png" : "GJ_button_05.png", 24.f, 0.30f);
    auto *btn = CCMenuItemExt::createSpriteExtra(
        spr, [this, family](CCObject *) { this->selectFont(family); });
    int const col = i % 2;
    int const row = i / 2;
    btn->setPosition({cx + (col == 0 ? -70.f : 70.f), 163.f - row * 28.f});
    m_fontMenu->addChild(btn);
  }
}

void TextImportPopup::selectFont(std::string const &family) {
  m_selectedFamily = family;
  m_fontData.clear();
  this->updateDefaultFontButton();
  this->refreshFontButtons();

  auto const fontsDir = Mod::get()->getSaveDir() / "fonts";
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(fontsDir.native()),
                                      ec);
  auto const cachedPath = fontsDir / (sanitizeFilename(family) + ".ttf");

  if (std::filesystem::exists(std::filesystem::path(cachedPath.native()), ec)) {
    if (auto bytes = utils::file::readBinary(cachedPath)) {
      this->loadFontBytes(family, bytes.unwrap());
      return;
    }
  }

  if (m_statusLabel) {
    m_statusLabel->setString(fmt::format("Downloading {}...", family).c_str());
  }

  std::string const cssUrl =
      "https://fonts.googleapis.com/css2?family=" + urlEncode(family);
  Ref<TextImportPopup> self = this;
  geode::async::spawn(
      web::WebRequest().userAgent("curl/8.0").get(cssUrl),
      [self, family, cachedPath](web::WebResponse res) {
        if (!res.ok()) {
          if (self->m_statusLabel)
            self->m_statusLabel->setString(
                fmt::format("Font '{}' not found on Google Fonts", family)
                    .c_str());
          return;
        }
        auto cssRes = res.string();
        if (!cssRes)
          return;
        std::string const ttfUrl = extractTtfUrlFromCss(cssRes.unwrap());
        if (ttfUrl.empty()) {
          if (self->m_statusLabel)
            self->m_statusLabel->setString("No TTF URL found for font.");
          return;
        }
        geode::async::spawn(
            web::WebRequest().userAgent("curl/8.0").get(ttfUrl),
            [self, family, cachedPath](web::WebResponse fontRes) {
              if (!fontRes.ok()) {
                if (self->m_statusLabel)
                  self->m_statusLabel->setString("Failed to download TTF.");
                return;
              }
              auto bytes = fontRes.data();
              (void)utils::file::writeBinary(cachedPath, bytes);
              self->loadFontBytes(family, std::move(bytes));
            });
      });
}

void TextImportPopup::loadFontBytes(std::string const &family,
                                    std::vector<std::uint8_t> bytes) {
  if (bytes.empty() || family != m_selectedFamily)
    return;
  stbtt_fontinfo info;
  if (!stbtt_InitFont(&info, bytes.data(),
                      stbtt_GetFontOffsetForIndex(bytes.data(), 0))) {
    if (m_statusLabel)
      m_statusLabel->setString("Invalid TTF font file.");
    return;
  }
  m_fontData = std::move(bytes);
  if (m_statusLabel) {
    m_statusLabel->setString(fmt::format("Font: {} (Ready)", family).c_str());
  }
  this->updateDefaultFontButton();
  this->updateFontPreview();
}

void TextImportPopup::updateDefaultFontButton() {
  if (!m_defaultFontButton || !m_defaultFontButtonSprite)
    return;
  bool const ready = !m_selectedFamily.empty() && !m_fontData.empty();
  auto *mod = Mod::get();
  std::string const defaultFont =
      mod->getSavedValue<std::string>("text-default-font", "Roboto");
  bool const isDefault = m_selectedFamily == defaultFont;
  m_defaultFontButtonSprite->setString(isDefault ? "Default" : "Set Default");
  m_defaultFontButton->setEnabled(ready && !isDefault);
  m_defaultFontButton->setOpacity((ready && !isDefault) ? 255 : 120);
}

void TextImportPopup::onSetDefaultFont(CCObject *) {
  if (m_selectedFamily.empty() || m_fontData.empty())
    return;
  Mod::get()->setSavedValue<std::string>("text-default-font", m_selectedFamily);
  this->updateDefaultFontButton();
  Notification::create(
      fmt::format("{} is now your default font", m_selectedFamily),
      NotificationIcon::Success)
      ->show();
}

void TextImportPopup::updateFontPreview() {
  if (m_fontPreview) {
    m_fontPreview->removeFromParent();
    m_fontPreview = nullptr;
  }
  if (!m_previewHolder || m_fontData.empty())
    return;

  std::string const text = m_textInput ? m_textInput->getString() : "";
  if (text.empty())
    return;
  auto const codepoints = decodeUtf8(text);

  stbtt_fontinfo font;
  if (!stbtt_InitFont(&font, m_fontData.data(),
                      stbtt_GetFontOffsetForIndex(m_fontData.data(), 0))) {
    return;
  }

  constexpr int kW = 360;
  constexpr int kH = 34;
  float const scale = stbtt_ScaleForPixelHeight(&font, 26.0f);
  int ascent = 0, descent = 0, lineGap = 0;
  stbtt_GetFontVMetrics(&font, &ascent, &descent, &lineGap);
  int const baseline = static_cast<int>(std::lround(ascent * scale)) + 4;

  float totalW = 0.0f;
  for (size_t i = 0; i < codepoints.size(); ++i) {
    if (codepoints[i] == '\n' || codepoints[i] == '\r') continue;
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(&font, codepoints[i], &adv,
                               &lsb);
    totalW += adv * scale;
    if (i + 1 < codepoints.size()) {
      totalW += stbtt_GetCodepointKernAdvance(
                    &font, codepoints[i], codepoints[i + 1]) *
                scale;
    }
  }

  std::vector<std::uint8_t> rgba(static_cast<size_t>(kW) * kH * 4, 0);
  float cursorX = std::max(4.0f, (kW - totalW) * 0.5f);
  for (size_t i = 0; i < codepoints.size(); ++i) {
    int const cp = codepoints[i];
    if (cp == '\n' || cp == '\r') continue;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetCodepointBitmapBox(&font, cp, scale, scale, &x0, &y0, &x1, &y1);
    int const gw = x1 - x0;
    int const gh = y1 - y0;
    if (gw > 0 && gh > 0) {
      std::vector<std::uint8_t> bmp(static_cast<size_t>(gw) * gh, 0);
      stbtt_MakeCodepointBitmap(&font, bmp.data(), gw, gh, gw, scale, scale,
                                cp);
      int const startX = static_cast<int>(std::lround(cursorX)) + x0;
      int const startY = baseline + y0;
      for (int py = 0; py < gh; ++py) {
        int const dy = startY + py;
        if (dy < 0 || dy >= kH)
          continue;
        for (int px = 0; px < gw; ++px) {
          int const dx = startX + px;
          if (dx < 0 || dx >= kW)
            continue;
          std::uint8_t const a = bmp[static_cast<size_t>(py) * gw + px];
          if (a > 0) {
            size_t const outIdx = (static_cast<size_t>(dy) * kW + dx) * 4;
            rgba[outIdx + 0] = 255;
            rgba[outIdx + 1] = 255;
            rgba[outIdx + 2] = 255;
            rgba[outIdx + 3] = std::max(rgba[outIdx + 3], a);
          }
        }
      }
    }
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(&font, cp, &adv, &lsb);
    cursorX += adv * scale;
    if (i + 1 < codepoints.size()) {
      cursorX += stbtt_GetCodepointKernAdvance(
                     &font, cp, codepoints[i + 1]) *
                 scale;
    }
  }

  auto *tex = new CCTexture2D();
  if (tex->initWithData(rgba.data(), kCCTexture2DPixelFormat_RGBA8888, kW, kH,
                        CCSize(kW, kH))) {
    tex->autorelease();
    m_fontPreview = CCSprite::createWithTexture(tex);
    auto const cs = m_fontPreview->getContentSize();
    auto const holderSize = m_previewHolder->getContentSize();
    float const fit = std::min(holderSize.width / std::max(1.f, cs.width),
                               holderSize.height / std::max(1.f, cs.height));
    m_fontPreview->setScale(fit);
    m_fontPreview->setPosition(
        {holderSize.width * 0.5f, holderSize.height * 0.5f});
    m_previewHolder->addChild(m_fontPreview);
  } else {
    tex->release();
  }
}

void TextImportPopup::onSearchChanged(std::string const &text) {
  this->updateFilteredFonts(text);
}

void TextImportPopup::onPrevPage(CCObject *) {
  if (m_page > 0) {
    --m_page;
    this->refreshFontButtons();
  }
}

void TextImportPopup::onNextPage(CCObject *) {
  ++m_page;
  this->refreshFontButtons();
}

void TextImportPopup::onLessSize(CCObject *) {
  m_fontHeight = std::clamp(m_fontHeight - 10.f, 15.f, 240.f);
  if (m_sizeLabel) {
    m_sizeLabel->setString(
        fmt::format("Size: {}", static_cast<int>(m_fontHeight)).c_str());
  }
}

void TextImportPopup::onMoreSize(CCObject *) {
  m_fontHeight = std::clamp(m_fontHeight + 10.f, 15.f, 240.f);
  if (m_sizeLabel) {
    m_sizeLabel->setString(
        fmt::format("Size: {}", static_cast<int>(m_fontHeight)).c_str());
  }
}

void TextImportPopup::onBake(CCObject *) {
  auto *editorLayer = LevelEditorLayer::get();
  if (!editorLayer || !editorLayer->m_objectLayer) {
    Notification::create("Open the level editor first.", NotificationIcon::Error)
        ->show();
    return;
  }
  if (m_fontData.empty()) {
    Notification::create("Wait for the font to finish downloading.",
                         NotificationIcon::Warning)
        ->show();
    return;
  }
  std::string const text = m_textInput ? m_textInput->getString() : "";
  if (text.empty()) {
    Notification::create("Enter some text first.", NotificationIcon::Warning)
        ->show();
    return;
  }
  auto const codepoints = decodeUtf8(text);

  stbtt_fontinfo font;
  if (!stbtt_InitFont(&font, m_fontData.data(),
                      stbtt_GetFontOffsetForIndex(m_fontData.data(), 0))) {
    Notification::create("Could not read font data.", NotificationIcon::Error)
        ->show();
    return;
  }

  int ascent = 0, descent = 0, lineGap = 0;
  stbtt_GetFontVMetrics(&font, &ascent, &descent, &lineGap);
  double const denom = std::max(1, ascent - descent);
  double const scale = static_cast<double>(m_fontHeight) / denom;

  double totalWidth = 0.0;
  for (size_t i = 0; i < codepoints.size(); ++i) {
    if (codepoints[i] == '\n' || codepoints[i] == '\r') continue;
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(&font, codepoints[i], &adv,
                               &lsb);
    totalWidth += adv * scale;
    if (i + 1 < codepoints.size()) {
      totalWidth +=
          stbtt_GetCodepointKernAdvance(&font, codepoints[i], codepoints[i + 1]) *
          scale;
    }
  }

  auto const winSize = CCDirector::get()->getWinSize();
  auto const origin = editorLayer->m_objectLayer->convertToNodeSpace(
      {winSize.width * 0.5f, winSize.height * 0.5f});

  int const colorID =
      static_cast<int>(Mod::get()->getSettingValue<int64_t>("brush-color-id"));
  auto *created = CCArray::create();

  double cursorX = origin.x - totalWidth * 0.5;
  double const baselineY = origin.y - (ascent + descent) * 0.5 * scale;

  double const flatnessTol = std::clamp(static_cast<double>(m_fontHeight) * 0.005, 0.2, 0.75);
  for (size_t i = 0; i < codepoints.size(); ++i) {
    int const cp = codepoints[i];
    if (cp == '\n' || cp == '\r') continue;
    auto polys =
        glyphToPolygons(font, cp, scale, {cursorX, baselineY}, flatnessTol);
    for (auto const &poly : polys) {
      if (created->count() >= 12000)
        break;
      (void)addFilledPolygon(editorLayer, poly, colorID, created, 12000, 0.14);
    }
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(&font, cp, &adv, &lsb);
    cursorX += adv * scale;
    if (i + 1 < codepoints.size()) {
      cursorX += stbtt_GetCodepointKernAdvance(
                     &font, cp, codepoints[i + 1]) *
                 scale;
    }
  }

  if (created->count() == 0) {
    Notification::create("No glyph polygons were generated.",
                         NotificationIcon::Warning)
        ->show();
    return;
  }

  int const textGroup = editorLayer->getNextFreeGroupID({});
  for (unsigned int i = 0; i < created->count(); ++i) {
    if (auto *obj = static_cast<GameObject *>(created->objectAtIndex(i))) {
      if (obj->addToGroup(textGroup) == 1)
        editorLayer->addToGroup(obj, textGroup, false);
    }
  }
  finalizeObjects(editorLayer, created);

  Notification::create(
      fmt::format("Baked {} objects ({})", created->count(), m_selectedFamily),
      NotificationIcon::Success)
      ->show();
  this->onClose(nullptr);
}

} // namespace dt