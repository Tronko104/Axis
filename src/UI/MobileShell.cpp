// ============================================================================
// Axis Mobile — Android shell (prototype port)
// ----------------------------------------------------------------------------
// The layout is authored in the same design units as the HTML prototype
// (840 x 430) and then uniformly scaled at runtime:
//
//   scale = min(winSize.width / 840, winSize.height / 430)   clamped
//
// so every rail width (72), bar height (46 / 28), row height (44), switch size
// (44 x 25), radius (12) and padding stays proportionally identical on any
// screen density or aspect ratio.
//
//   +--------------------------------------------------------------+
//   | rail |  title / subtitle                     [search] [x]     |
//   |  9   +------------------------------------------------------+
//   | tabs |  card header ........................ pill             |
//   |      |   row ................................ [switch] [>]    |
//   |      |     drawer: sliders, segmented, notes                |
//   |      +------------------------------------------------------+
//   |  ... |  LIVE  FPS 60  CPS 4                  3 ACTIVE        |
//   +--------------------------------------------------------------+
//
// Typography uses bitmap atlases generated from Inter and JetBrains Mono
// (resources/fonts/*.fnt). Shapes are drawn with CCDrawNode so the CSS radii
// match exactly. Game logic is untouched: this file only reads and writes
// existing Config keys and existing hack entry points.
// ============================================================================

#include "MobileShell.hpp"
#include "MobileUI.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"
#include "../Hacks/Hacks.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/TextInput.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;

namespace axis::ui {

namespace {

// ============================================================================
// Design units (identical to the prototype CSS)
// ============================================================================
constexpr float kDesignW = 840.0f;
constexpr float kDesignH = 430.0f;

constexpr float kRailW   = 72.0f;
constexpr float kTopH    = 46.0f;
constexpr float kTeleH   = 28.0f;
constexpr float kPad     = 12.0f;
constexpr float kGap     = 11.0f;
constexpr float kCardPad = 14.0f;
constexpr float kRowH    = 44.0f;
constexpr float kSwW     = 44.0f;
constexpr float kSwH     = 25.0f;
constexpr float kRadius  = 12.0f;
constexpr float kFontPx  = 48.0f;

// Aurora ink palette (shared with the desktop dashboard tokens).
constexpr cocos2d::ccColor3B kStage   {5, 6, 10};
constexpr cocos2d::ccColor3B kPanel   {9, 10, 15};
constexpr cocos2d::ccColor3B kRail    {13, 14, 21};
constexpr cocos2d::ccColor3B kCard    {18, 19, 27};
constexpr cocos2d::ccColor3B kSheet   {12, 13, 19};
constexpr cocos2d::ccColor3B kTrack   {36, 38, 50};
constexpr cocos2d::ccColor3B kBorder  {36, 39, 52};
constexpr cocos2d::ccColor3B kText    {237, 239, 247};
constexpr cocos2d::ccColor3B kSoft    {176, 180, 196};
constexpr cocos2d::ccColor3B kDim     {122, 127, 146};
constexpr cocos2d::ccColor3B kMuted   {90, 94, 110};
constexpr cocos2d::ccColor3B kSuccess {52, 211, 153};
constexpr cocos2d::ccColor3B kDanger  {255, 69, 96};
constexpr cocos2d::ccColor3B kWarning {250, 176, 5};

// ============================================================================
// Colour helpers
// ============================================================================
cocos2d::ccColor3B toC3B(std::array<float, 4> const& c) {
    return {
        static_cast<GLubyte>(std::clamp(c[0], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[1], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[2], 0.0f, 1.0f) * 255.0f)
    };
}

cocos2d::ccColor3B accentCol() {
    return toC3B(Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f}));
}

cocos2d::ccColor3B blend(cocos2d::ccColor3B a, cocos2d::ccColor3B b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        static_cast<GLubyte>(a.r + (b.r - a.r) * t),
        static_cast<GLubyte>(a.g + (b.g - a.g) * t),
        static_cast<GLubyte>(a.b + (b.b - a.b) * t)
    };
}

cocos2d::ccColor4F c4f(cocos2d::ccColor3B col, GLubyte alpha = 255) {
    return {
        static_cast<float>(col.r) / 255.0f,
        static_cast<float>(col.g) / 255.0f,
        static_cast<float>(col.b) / 255.0f,
        static_cast<float>(alpha) / 255.0f
    };
}

// Config semantics: milliseconds, 250 ms = 1x (same as the desktop shell).
float animScale() {
    int ms = std::clamp(Config::get().getInt("home.anim_speed", 250), 1, 2000);
    return static_cast<float>(ms) / 250.0f;
}

// ============================================================================
// Bitmap faces generated from Inter / JetBrains Mono
// ============================================================================
enum FontId : int {
    FReg = 0,
    FMed,
    FSemi,
    FBold,
    FMono,
    FMonoBold
};

char const* kFontNames[6] = {
    "Inter-Regular",
    "Inter-Medium",
    "Inter-SemiBold",
    "Inter-Bold",
    "JetBrainsMono-Medium",
    "JetBrainsMono-Bold"
};

std::string g_fontPath[6];
bool g_fontFallback[6] = {false, false, false, false, false, false};
bool g_fontInit = false;

void initFonts() {
    if (g_fontInit) return;
    g_fontInit = true;
    std::error_code ec;
    std::filesystem::path dir;
    if (auto* mod = Mod::get()) {
        dir = mod->getResourcesDir().native();
    }
    for (int i = 0; i < 6; ++i) {
        std::string file = std::string(kFontNames[i]) + ".fnt";
        // Geode extracts mod resources either flat or keeping the fonts/ folder,
        // so both layouts are probed (same order as the desktop TTF lookup).
        std::filesystem::path candidates[2] = {dir / file, dir / "fonts" / file};
        bool found = false;
        for (auto const& candidate : candidates) {
            if (dir.empty()) break;
            if (std::filesystem::exists(candidate, ec)) {
                g_fontPath[i] = candidate.string();
                found = true;
                break;
            }
        }
        if (!found) g_fontPath[i] = file;
    }
}

CCLabelBMFont* fontLabel(std::string const& text, FontId f) {
    initFonts();
    int idx = static_cast<int>(f);
    if (auto* out = CCLabelBMFont::create(text.c_str(), g_fontPath[idx].c_str())) {
        // A label that loaded but drew nothing means the atlas or its page PNG
        // was not found, so treat it as a miss and keep the shipping face.
        bool blank = !text.empty() && out->getContentSize().width < 0.5f;
        if (!blank) return out;
        out->removeFromParent();
    }
    // Never leave a widget without text: fall back to the shipping GD faces.
    g_fontFallback[idx] = true;
    char const* fallback = (f >= FMono) ? "chatFont.fnt" : "bigFont.fnt";
    return CCLabelBMFont::create(text.c_str(), fallback);
}

CCLabelBMFont* lbl(std::string const& text, FontId f, float px, cocos2d::ccColor3B col,
                   float maxW = 0.0f) {
    auto* label = fontLabel(text, f);
    if (!label) return label;
    float base = g_fontFallback[static_cast<int>(f)] ? 40.0f : kFontPx;
    float sc = px / base;
    label->setScale(sc);
    label->setColor(col);
    if (maxW > 1.0f) {
        float w = label->getContentSize().width * sc;
        if (w > maxW) label->setScale(sc * (maxW / w));
    }
    return label;
}

// Uppercase captions with CSS-like letter-spacing.
CCNode* tracked(std::string const& text, float px, cocos2d::ccColor3B col, float spacing) {
    auto* host = cocos2d::CCNode::create();
    host->setAnchorPoint({0.0f, 0.0f});
    float x = 0.0f;
    for (char ch : text) {
        auto* glyph = lbl(std::string(1, ch), FSemi, px, col);
        if (!glyph) continue;
        glyph->setAnchorPoint({0.0f, 0.5f});
        glyph->setPosition({x, 0.0f});
        host->addChild(glyph);
        x += glyph->getContentSize().width * glyph->getScaleX() + spacing;
    }
    host->setContentSize({std::max(0.0f, x - spacing), px});
    return host;
}

// ============================================================================
// Shapes
// ============================================================================
cocos2d::CCDrawNode* roundBox(float w, float h, float radius, cocos2d::ccColor3B col,
                              GLubyte alpha = 255) {
    auto* node = cocos2d::CCDrawNode::create();
    if (!node) return nullptr;
    w = std::max(1.0f, w);
    h = std::max(1.0f, h);
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    float r = std::clamp(radius, 0.0f, std::min(w, h) * 0.5f);
    std::vector<cocos2d::CCPoint> pts;
    if (r < 0.4f) {
        pts = {{0.0f, 0.0f}, {w, 0.0f}, {w, h}, {0.0f, h}};
    } else {
        constexpr int kSeg = 7;
        constexpr float kHalfPi = 1.57079633f;
        float cx[4] = {w - r, w - r, r, r};
        float cy[4] = {r, h - r, h - r, r};
        float start[4] = {-kHalfPi, 0.0f, kHalfPi, 3.14159265f};
        pts.reserve(4 * (kSeg + 1));
        for (int c = 0; c < 4; ++c) {
            for (int i = 0; i <= kSeg; ++i) {
                float ang = start[c] + (kHalfPi * static_cast<float>(i)) / static_cast<float>(kSeg);
                pts.push_back({cx[c] + std::cos(ang) * r, cy[c] + std::sin(ang) * r});
            }
        }
    }
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
        c4f(col, alpha), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
    return node;
}

cocos2d::CCDrawNode* disc(float diameter, cocos2d::ccColor3B col, GLubyte alpha = 255) {
    return roundBox(diameter, diameter, diameter * 0.5f, col, alpha);
}

CCSprite* icon(std::string const& path, float size, cocos2d::ccColor3B col = {255, 255, 255}) {
    if (path.empty()) return nullptr;
    auto* spr = cocos2d::CCSprite::create(path.c_str());
    if (!spr) return nullptr;
    auto sz = spr->getContentSize();
    float maxDim = std::max(sz.width, sz.height);
    if (maxDim > 0.01f) spr->setScale(size / maxDim);
    spr->setColor(col);
    return spr;
}

// Stacks are built bottom-up (y grows as rows are added) but read top-down on
// screen, so every finished stack is flipped once into reading order.
void flipStack(CCNode* host, float totalH) {
    if (!host) return;
    auto* children = host->getChildren();
    if (!children) return;
    for (unsigned int i = 0; i < children->count(); ++i) {
        auto* child = static_cast<CCNode*>(children->objectAtIndex(i));
        if (!child) continue;
        float h = child->getContentSize().height;
        child->setPositionY(totalH - (child->getPositionY() + h));
    }
}

void hairline(CCNode* parent, float x, float y, float w, GLubyte alpha = 14) {
    if (!parent || w < 1.0f) return;
    auto* line = cocos2d::CCLayerColor::create({255, 255, 255, alpha}, w, 1.0f);
    if (!line) return;
    line->setAnchorPoint({0.0f, 0.0f});
    line->setPosition({x, y});
    parent->addChild(line, 1);
}

// ============================================================================
// Config writers + refresh hooks
// ============================================================================
std::function<void()> s_afterChange;
std::function<void()> s_afterTheme;

void afterChange() { if (s_afterChange) s_afterChange(); }
void afterTheme() { if (s_afterTheme) s_afterTheme(); }

void applyBool(std::string const& key, bool val) {
    auto& cfg = Config::get();
    cfg.setBool(key, val);
    cfg.syncFastCache();
    cfg.markDirty();
}

void applyFloat(std::string const& key, float val) {
    auto& cfg = Config::get();
    cfg.setFloat(key, val);
    cfg.syncFastCache();
    cfg.markDirty();
}

void applyInt(std::string const& key, int val) {
    auto& cfg = Config::get();
    cfg.setInt(key, val);
    cfg.syncFastCache();
    cfg.markDirty();
}

void disableSubtree(CCNode* root) {
    if (!root) return;
    if (auto* input = typeinfo_cast<TextInput*>(root)) {
        input->unfocus();
        input->setCallback(nullptr);
        input->setEnterCallback(nullptr);
    }
    if (auto* menu = typeinfo_cast<CCMenu*>(root)) {
        menu->setEnabled(false);
    }
    if (auto* children = root->getChildren()) {
        for (unsigned int i = 0; i < children->count(); ++i) {
            if (auto* ch = static_cast<CCNode*>(children->objectAtIndex(i))) {
                disableSubtree(ch);
            }
        }
    }
}

// ============================================================================
// Switch — 44 x 25 with a 19 px knob and a spring travel
// ============================================================================
class ToggleSwitch : public cocos2d::CCNode {
public:
    static ToggleSwitch* create() {
        auto* ret = new ToggleSwitch();
        if (ret && ret->initSwitch()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool isOn() const { return m_on; }

    void setOn(bool on, bool animated) {
        m_on = on;
        if (!m_knob) return;
        if (m_track) m_track->removeFromParent();
        m_track = roundBox(kSwW, kSwH, kSwH * 0.5f, on ? accentCol() : kTrack);
        if (m_track) {
            m_track->setPosition({0.0f, 0.0f});
            this->addChild(m_track, 1);
        }
        cocos2d::CCPoint target{on ? (kSwW - 22.0f) : 3.0f, 3.0f};
        m_knob->stopAllActions();
        if (animated) {
            m_knob->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCMoveTo::create(0.16f * animScale(), target)));
        } else {
            m_knob->setPosition(target);
        }
    }

protected:
    cocos2d::CCDrawNode* m_track = nullptr;
    cocos2d::CCDrawNode* m_knob = nullptr;
    bool m_on = false;

    bool initSwitch() {
        if (!cocos2d::CCNode::init()) return false;
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({kSwW, kSwH});

        m_track = roundBox(kSwW, kSwH, kSwH * 0.5f, kTrack);
        if (m_track) this->addChild(m_track, 1);

        m_knob = disc(19.0f, {255, 255, 255});
        if (m_knob) this->addChild(m_knob, 2);

        setOn(false, false);
        return true;
    }
};

// ============================================================================
// Slider — 6 px track, 16 px knob, value bubble, double tap resets to default
// ============================================================================
class SliderBar : public cocos2d::CCLayer {
public:
    static SliderBar* create(float width, float minV, float maxV, float value,
                             float defaultValue, std::function<void(float)> onChange) {
        auto* ret = new SliderBar();
        if (ret && ret->initSlider(width, minV, maxV, value, defaultValue, std::move(onChange))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float value() const { return m_min + (m_max - m_min) * m_t; }

    void setValue(float v) {
        float span = std::max(0.0001f, m_max - m_min);
        m_t = std::clamp((v - m_min) / span, 0.0f, 1.0f);
        refresh();
    }

protected:
    float m_w = 100.0f;
    float m_min = 0.0f;
    float m_max = 1.0f;
    float m_t = 0.0f;
    float m_default = 0.0f;
    bool m_drag = false;
    float m_lastTap = -100.0f;
    cocos2d::CCDrawNode* m_fill = nullptr;
    cocos2d::CCDrawNode* m_knob = nullptr;
    cocos2d::CCDrawNode* m_bubbleBg = nullptr;
    CCLabelBMFont* m_bubble = nullptr;
    std::function<void(float)> m_onChange;

    bool initSlider(float width, float minV, float maxV, float value, float defaultValue,
                    std::function<void(float)> onChange) {
        if (!cocos2d::CCLayer::init()) return false;
        m_w = std::max(60.0f, width);
        m_min = minV;
        m_max = maxV;
        m_default = defaultValue;
        m_onChange = std::move(onChange);

        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, 34.0f});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-130);

        if (auto* track = roundBox(m_w, 6.0f, 3.0f, kTrack)) {
            track->setPosition({0.0f, 6.0f});
            this->addChild(track, 1);
        }

        m_fill = roundBox(m_w, 6.0f, 3.0f, accentCol());
        if (m_fill) {
            m_fill->setPosition({0.0f, 6.0f});
            this->addChild(m_fill, 2);
        }

        m_knob = disc(16.0f, accentCol());
        if (m_knob) {
            m_knob->setAnchorPoint({0.5f, 0.5f});
            this->addChild(m_knob, 3);
        }

        m_bubbleBg = roundBox(46.0f, 18.0f, 9.0f, kTrack, 235);
        if (m_bubbleBg) {
            m_bubbleBg->setAnchorPoint({0.5f, 0.0f});
            this->addChild(m_bubbleBg, 3);
        }
        m_bubble = lbl("", FMonoBold, 11.0f, accentCol());
        if (m_bubble) {
            m_bubble->setAnchorPoint({0.5f, 0.5f});
            this->addChild(m_bubble, 4);
        }

        setValue(value);
        return true;
    }

    void refresh() {
        float x = m_w * m_t;
        if (m_fill) m_fill->setScaleX(std::max(0.001f, m_t));
        if (m_knob) m_knob->setPosition({x, 9.0f});
        if (m_bubbleBg) {
            float half = 23.0f;
            float bx = std::clamp(x, half, std::max(half, m_w - half));
            m_bubbleBg->setPosition({bx, 20.0f});
            if (m_bubble) m_bubble->setPosition({bx, 29.0f});
        }
    }

    void updateFrom(float localX, bool fire) {
        m_t = std::clamp(localX / m_w, 0.0f, 1.0f);
        refresh();
        if (fire && m_onChange) m_onChange(value());
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch || !this->isVisible() || !this->isTouchEnabled()) return false;
        cocos2d::CCPoint local = this->convertToNodeSpace(touch->getLocation());
        if (local.x < -12.0f || local.x > m_w + 12.0f || local.y < -6.0f || local.y > 34.0f) {
            return false;
        }
        // Double tap restores the default value, exactly like the prototype.
        float now = static_cast<float>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count()) / 1000.0f;
        if (now - m_lastTap < 0.32f) {
            m_lastTap = -100.0f;
            setValue(m_default);
            if (m_onChange) m_onChange(value());
            return true;
        }
        m_lastTap = now;
        m_drag = true;
        updateFrom(local.x, true);
        return true;
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag || !touch) return;
        updateFrom(this->convertToNodeSpace(touch->getLocation()).x, true);
    }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag || !touch) {
            m_drag = false;
            return;
        }
        m_drag = false;
        updateFrom(this->convertToNodeSpace(touch->getLocation()).x, true);
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        m_drag = false;
    }
};

// ============================================================================
// Column — bottom-up stack
// ============================================================================
class Column : public cocos2d::CCNode {
public:
    static Column* create(float width, float gap = 10.0f) {
        auto* ret = new Column();
        if (ret && ret->initColumn(width, gap)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    Column* add(CCNode* node, float height, float gap = -1.0f) {
        if (!node) return this;
        float h = height > 0.0f ? height : node->getContentSize().height;
        node->setAnchorPoint({0.0f, 0.0f});
        node->setContentSize({m_w, h});
        node->setPosition({0.0f, m_cursor});
        this->addChild(node);
        float useGap = gap >= 0.0f ? gap : m_gap;
        m_cursor += h + useGap;
        m_lastGap = useGap;
        return this;
    }

    void finalize() {
        float total = std::max(0.0f, m_cursor - m_lastGap);
        this->setContentSize({m_w, total});
        flipStack(this, total);
    }

    float width() const { return m_w; }

protected:
    float m_w = 100.0f;
    float m_gap = 10.0f;
    float m_cursor = 0.0f;
    float m_lastGap = 0.0f;

    bool initColumn(float width, float gap) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(60.0f, width);
        m_gap = gap;
        this->setAnchorPoint({0.0f, 0.0f});
        return true;
    }
};

// ============================================================================
// Card — rounded surface, tracked caption, optional pill
// ============================================================================
class Card : public cocos2d::CCNode {
public:
    static Card* create(float width, std::string const& title, std::string const& badge = "") {
        auto* ret = new Card();
        if (ret && ret->initCard(width, title, badge)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float bodyW() const { return m_bodyW; }

    Card* add(CCNode* node, float height, float gap = 0.0f) {
        if (!node) return this;
        float h = height > 0.0f ? height : node->getContentSize().height;
        node->setAnchorPoint({0.0f, 0.0f});
        node->setContentSize({m_bodyW, h});
        node->setPosition({0.0f, m_cursor});
        m_host->addChild(node);
        m_cursor += h + gap;
        m_lastGap = gap;
        return this;
    }

    void build() {
        constexpr float headH = 22.0f;
        float bodyH = std::max(0.0f, m_cursor - m_lastGap);
        float total = kCardPad + headH + bodyH + kCardPad - 2.0f;
        this->setContentSize({m_w, total});

        if (auto* bg = roundBox(m_w, total, kRadius, kCard)) {
            bg->setPosition({0.0f, 0.0f});
            this->addChild(bg, 0);
        }

        m_host->setContentSize({m_bodyW, bodyH});
        m_host->setPosition({kCardPad, kCardPad - 2.0f});
        flipStack(m_host, bodyH);

        float headY = total - kCardPad - headH * 0.5f + 2.0f;
        if (m_caption) m_caption->setPosition({kCardPad, headY});
        if (m_badgeBox) {
            m_badgeBox->setPosition({m_w - kCardPad - m_badgeW, headY - 9.0f});
            if (m_badgeLbl) {
                m_badgeLbl->setAnchorPoint({0.0f, 0.5f});
                m_badgeLbl->setPosition({6.0f, 9.0f});
            }
        }
        hairline(this, kCardPad, total - kCardPad - headH + 2.0f, m_w - kCardPad * 2.0f, 16);
    }

protected:
    float m_w = 100.0f;
    float m_bodyW = 100.0f;
    float m_cursor = 0.0f;
    float m_lastGap = 0.0f;
    float m_badgeW = 0.0f;
    CCNode* m_caption = nullptr;
    CCNode* m_badgeBox = nullptr;
    CCLabelBMFont* m_badgeLbl = nullptr;
    CCNode* m_host = nullptr;

    bool initCard(float width, std::string const& title, std::string const& badge) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(120.0f, width);
        m_bodyW = m_w - kCardPad * 2.0f;

        std::string upper;
        upper.reserve(title.size());
        for (char ch : title) {
            upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
        }

        m_caption = tracked(upper, 10.5f, kDim, 0.85f);
        if (m_caption) this->addChild(m_caption, 2);

        if (!badge.empty()) {
            m_badgeLbl = lbl(badge, FSemi, 10.0f, kSoft);
            float textW = m_badgeLbl ? m_badgeLbl->getContentSize().width * m_badgeLbl->getScaleX() : 10.0f;
            m_badgeW = textW + 12.0f;
            m_badgeBox = roundBox(m_badgeW, 18.0f, 9.0f, kRail);
            if (m_badgeBox) {
                m_badgeBox->setAnchorPoint({0.0f, 0.0f});
                this->addChild(m_badgeBox, 2);
            }
            if (m_badgeLbl && m_badgeBox) m_badgeBox->addChild(m_badgeLbl, 1);
        }

        m_host = cocos2d::CCNode::create();
        if (!m_host) return false;
        m_host->setAnchorPoint({0.0f, 0.0f});
        this->addChild(m_host, 1);
        return true;
    }
};

// ============================================================================
// Module row with an optional collapsible drawer
// ============================================================================
struct RowSpec {
    std::string label;
    std::string desc;
    std::string key;
    bool hasDrawer = false;
    bool drawerOpen = false;
    bool isMod = false;
    std::function<void()> toggleDrawer;
};

CCNode* moduleRow(float w, RowSpec const& spec) {
    float h = spec.desc.empty() ? kRowH : 54.0f;
    float textX = 4.0f;
    float tail = kSwW + 14.0f + (spec.hasDrawer ? 24.0f : 0.0f);
    float textW = std::max(60.0f, w - textX - tail);

    auto* row = cocos2d::CCNode::create();
    row->setAnchorPoint({0.0f, 0.0f});
    row->setContentSize({w, h});

    bool on = Config::get().getBool(spec.key, false);

    if (on) {
        if (auto* strip = roundBox(3.0f, h - 18.0f, 1.5f, accentCol())) {
            strip->setPosition({0.0f, 9.0f});
            row->addChild(strip, 1);
        }
    }

    auto* nameLbl = lbl(spec.label, FMed, 15.0f, on ? kText : kSoft, textW);
    if (nameLbl) {
        nameLbl->setAnchorPoint({0.0f, spec.desc.empty() ? 0.5f : 1.0f});
        nameLbl->setPosition({textX, spec.desc.empty() ? h * 0.5f : h - 8.0f});
        row->addChild(nameLbl, 2);
    }

    if (spec.isMod) {
        float nameW = nameLbl ? nameLbl->getContentSize().width * nameLbl->getScaleX() : 0.0f;
        auto* tag = roundBox(26.0f, 13.0f, 4.0f, blend(kCard, kDanger, 0.30f));
        if (tag) {
            tag->setPosition({textX + std::min(textW - 28.0f, nameW) + 7.0f,
                              (nameLbl ? nameLbl->getPositionY() : h * 0.5f) - 6.5f});
            row->addChild(tag, 2);
            if (auto* tagLbl = lbl("MOD", FSemi, 8.5f, kDanger)) {
                tagLbl->setAnchorPoint({0.5f, 0.5f});
                tagLbl->setPosition({13.0f, 6.5f});
                tag->addChild(tagLbl, 1);
            }
        }
    }

    if (!spec.desc.empty()) {
        if (auto* descLbl = lbl(spec.desc, FReg, 12.5f, kDim, textW)) {
            descLbl->setAnchorPoint({0.0f, 1.0f});
            descLbl->setPosition({textX, h - 26.0f});
            row->addChild(descLbl, 2);
        }
    }

    auto* sw = ToggleSwitch::create();
    if (sw) {
        sw->setPosition({w - kSwW - (spec.hasDrawer ? 26.0f : 0.0f), (h - kSwH) * 0.5f});
        sw->setOn(on, false);
        row->addChild(sw, 3);
    }

    auto* menu = CCMenu::create();
    if (!menu) return row;
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setPosition({0.0f, 0.0f});
    menu->setContentSize({w, h});

    float hitW = w - (spec.hasDrawer ? 26.0f : 0.0f);
    auto* hit = cocos2d::CCNode::create();
    hit->setContentSize({hitW, h});
    auto* item = CCMenuItemExt::createSpriteExtra(hit,
        [spec, sw](CCObject*) {
            bool nv = !Config::get().getBool(spec.key, false);
            applyBool(spec.key, nv);
            if (sw) sw->setOn(nv, true);
            afterChange();
        });
    if (item) {
        item->m_scaleMultiplier = 1.0f;
        item->setAnchorPoint({0.0f, 0.0f});
        item->setPosition({0.0f, 0.0f});
        menu->addChild(item, 4);
    }

    if (spec.hasDrawer) {
        auto* chevron = icon("axis_ic_chevron_right.png", 13.0f,
                             spec.drawerOpen ? accentCol() : kDim);
        if (chevron) {
            chevron->setPosition({w - 34.0f, h * 0.5f});
            chevron->setRotation(spec.drawerOpen ? 90.0f : 0.0f);
            row->addChild(chevron, 3);
        }
        auto* dHit = cocos2d::CCNode::create();
        dHit->setContentSize({28.0f, h});
        auto cb = spec.toggleDrawer;
        auto* dItem = CCMenuItemExt::createSpriteExtra(dHit, [cb](CCObject*) {
            if (cb) cb();
        });
        if (dItem) {
            dItem->m_scaleMultiplier = 1.0f;
            dItem->setAnchorPoint({0.0f, 0.0f});
            dItem->setPosition({w - 40.0f, 0.0f});
            menu->addChild(dItem, 5);
        }
    }

    hairline(row, textX, 0.0f, w - textX, 10);
    row->addChild(menu, 5);
    return row;
}

// ============================================================================
// Slider rows
// ============================================================================
CCNode* sliderRow(float w, std::string const& label, std::string const& key,
                  float minV, float maxV, int decimals, std::string const& suffix,
                  float defaultValue) {
    constexpr float h = 48.0f;

    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    if (auto* nameLbl = lbl(label, FMed, 14.0f, kSoft, w - 90.0f)) {
        nameLbl->setAnchorPoint({0.0f, 0.5f});
        nameLbl->setPosition({4.0f, h - 12.0f});
        node->addChild(nameLbl, 2);
    }

    float cur = std::clamp(Config::get().getFloat(key, defaultValue), minV, maxV);
    auto fmtVal = [decimals, suffix](float v) {
        return fmt::format("{:.{}f}{}", v, decimals, suffix);
    };

    auto* valLbl = lbl(fmtVal(cur), FMonoBold, 12.0f, accentCol());
    if (valLbl) {
        valLbl->setAnchorPoint({1.0f, 0.5f});
        valLbl->setPosition({w - 4.0f, h - 12.0f});
        node->addChild(valLbl, 2);
    }

    auto* slider = SliderBar::create(w - 8.0f, minV, maxV, cur, defaultValue,
        [key, fmtVal, valLbl](float v) {
            applyFloat(key, v);
            if (valLbl) valLbl->setString(fmtVal(v).c_str());
        });
    if (slider) {
        slider->setPosition({4.0f, 2.0f});
        node->addChild(slider, 1);
    }

    hairline(node, 4.0f, 0.0f, w - 4.0f, 10);
    return node;
}

CCNode* intSliderRow(float w, std::string const& label, std::string const& key,
                     int minV, int maxV, std::string const& suffix, int defaultValue) {
    constexpr float h = 48.0f;

    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    if (auto* nameLbl = lbl(label, FMed, 14.0f, kSoft, w - 90.0f)) {
        nameLbl->setAnchorPoint({0.0f, 0.5f});
        nameLbl->setPosition({4.0f, h - 12.0f});
        node->addChild(nameLbl, 2);
    }

    int cur = std::clamp(Config::get().getInt(key, defaultValue), minV, maxV);
    auto fmtVal = [suffix](int v) { return fmt::format("{}{}", v, suffix); };

    auto* valLbl = lbl(fmtVal(cur), FMonoBold, 12.0f, accentCol());
    if (valLbl) {
        valLbl->setAnchorPoint({1.0f, 0.5f});
        valLbl->setPosition({w - 4.0f, h - 12.0f});
        node->addChild(valLbl, 2);
    }

    auto* slider = SliderBar::create(w - 8.0f, static_cast<float>(minV),
        static_cast<float>(maxV), static_cast<float>(cur), static_cast<float>(defaultValue),
        [key, fmtVal, valLbl](float v) {
            int iv = static_cast<int>(std::lround(v));
            applyInt(key, iv);
            if (valLbl) valLbl->setString(fmtVal(iv).c_str());
        });
    if (slider) {
        slider->setPosition({4.0f, 2.0f});
        node->addChild(slider, 1);
    }

    hairline(node, 4.0f, 0.0f, w - 4.0f, 10);
    return node;
}

// ============================================================================
// Buttons, segmented control, chips, swatches, notes, stat tiles
// ============================================================================
CCNode* button(std::string const& text, float w, float h, cocos2d::ccColor3B bg,
               cocos2d::ccColor3B fg, std::function<void()> onClick) {
    auto* box = roundBox(w, h, 9.0f, bg);
    if (!box) return nullptr;
    if (auto* label = lbl(text, FMed, 13.0f, fg, w - 14.0f)) {
        label->setAnchorPoint({0.5f, 0.5f});
        label->setPosition({w * 0.5f, h * 0.5f});
        box->addChild(label, 1);
    }
    auto* menu = CCMenu::create();
    if (!menu) return box;
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setPosition({0.0f, 0.0f});
    menu->setContentSize({w, h});
    auto* hit = cocos2d::CCNode::create();
    hit->setContentSize({w, h});
    auto cb = std::move(onClick);
    auto* item = CCMenuItemExt::createSpriteExtra(hit, [cb](CCObject*) {
        if (cb) cb();
    });
    if (item) {
        item->m_scaleMultiplier = 0.95f;
        item->setAnchorPoint({0.0f, 0.0f});
        item->setPosition({0.0f, 0.0f});
        menu->addChild(item);
    }
    box->addChild(menu, 3);
    return box;
}

CCNode* actionRow(float w, std::vector<std::pair<std::string, std::function<void()>>> actions) {
    constexpr float h = 40.0f;
    auto* host = cocos2d::CCNode::create();
    host->setAnchorPoint({0.0f, 0.0f});
    host->setContentSize({w, h});
    if (actions.empty()) return host;

    float gap = 8.0f;
    float bw = (w - gap * static_cast<float>(actions.size() - 1)) /
               static_cast<float>(actions.size());
    for (size_t i = 0; i < actions.size(); ++i) {
        auto* btn = button(actions[i].first, bw, h - 6.0f, kRail, kText, actions[i].second);
        if (!btn) continue;
        btn->setPosition({static_cast<float>(i) * (bw + gap), 3.0f});
        host->addChild(btn, 2);
    }
    return host;
}

CCNode* segmentedRow(float w, std::string const& label, std::vector<std::string> const& opts,
                     int selected, std::function<void(int)> onPick) {
    constexpr float h = 56.0f;
    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    if (auto* nameLbl = lbl(label, FMed, 14.0f, kSoft, w - 10.0f)) {
        nameLbl->setAnchorPoint({0.0f, 0.5f});
        nameLbl->setPosition({4.0f, h - 12.0f});
        node->addChild(nameLbl, 2);
    }
    if (opts.empty()) return node;

    float top = 34.0f;
    if (auto* track = roundBox(w - 8.0f, top, 9.0f, kRail)) {
        track->setPosition({4.0f, 0.0f});
        node->addChild(track, 1);
    }

    float bw = (w - 8.0f) / static_cast<float>(opts.size());
    selected = std::clamp(selected, 0, static_cast<int>(opts.size()) - 1);
    if (auto* pill = roundBox(bw - 6.0f, top - 6.0f, 7.0f, blend(kRail, accentCol(), 0.28f))) {
        pill->setPosition({4.0f + static_cast<float>(selected) * bw + 3.0f, 3.0f});
        node->addChild(pill, 2);
    }

    auto* menu = CCMenu::create();
    if (!menu) return node;
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setPosition({0.0f, 0.0f});
    menu->setContentSize({w, top});
    for (size_t i = 0; i < opts.size(); ++i) {
        bool active = static_cast<int>(i) == selected;
        auto* cell = lbl(opts[i], active ? FSemi : FMed, 12.5f,
                         active ? accentCol() : kDim, bw - 8.0f);
        if (cell) {
            cell->setAnchorPoint({0.5f, 0.5f});
            cell->setPosition({4.0f + static_cast<float>(i) * bw + bw * 0.5f, top * 0.5f});
            node->addChild(cell, 2);
        }
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({bw, top});
        int idx = static_cast<int>(i);
        auto cb = onPick;
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [cb, idx](CCObject*) {
            if (cb) cb(idx);
        });
        if (item) {
            item->m_scaleMultiplier = 1.0f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({4.0f + static_cast<float>(i) * bw, 0.0f});
            menu->addChild(item, 2);
        }
    }
    node->addChild(menu, 3);
    return node;
}

struct ChipSpec {
    std::string label;
    std::string key;
    std::function<std::string()> meta;
};

CCNode* chipStrip(float w, std::vector<ChipSpec> const& chips) {
    auto* host = cocos2d::CCNode::create();
    host->setAnchorPoint({0.0f, 0.0f});

    constexpr float chipH = 34.0f;
    constexpr float gapX = 8.0f;
    constexpr float gapY = 8.0f;
    float x = 0.0f;
    float y = 0.0f;
    float maxX = 0.0f;

    for (auto const& chip : chips) {
        if (chip.key.empty()) continue;
        bool on = Config::get().getBool(chip.key, false);
        auto* label = lbl(chip.label, FMed, 13.0f, on ? accentCol() : kSoft);
        float labelW = label ? label->getContentSize().width * label->getScaleX() : 20.0f;
        std::string metaText = chip.meta ? chip.meta() : std::string();
        auto* metaLbl = metaText.empty() ? nullptr
            : lbl(metaText, FMonoBold, 11.0f, on ? accentCol() : kDim);
        float metaW = metaLbl ? metaLbl->getContentSize().width * metaLbl->getScaleX() : 0.0f;

        float chipW = 26.0f + labelW + (metaLbl ? metaW + 8.0f : 0.0f) + 10.0f;
        if (x > 0.0f && x + chipW > w) {
            x = 0.0f;
            y += chipH + gapY;
        }

        auto* bg = roundBox(chipW, chipH, 9.0f, on ? blend(kCard, accentCol(), 0.22f) : kRail);
        if (!bg) continue;
        bg->setPosition({x, y});
        host->addChild(bg, 1);

        if (auto* dot = disc(7.0f, on ? accentCol() : cocos2d::ccColor3B{70, 74, 90})) {
            dot->setPosition({11.0f, (chipH - 7.0f) * 0.5f});
            bg->addChild(dot, 1);
        }
        if (label) {
            label->setAnchorPoint({0.0f, 0.5f});
            label->setPosition({22.0f, chipH * 0.5f});
            bg->addChild(label, 2);
        }
        if (metaLbl) {
            metaLbl->setAnchorPoint({1.0f, 0.5f});
            metaLbl->setPosition({chipW - 10.0f, chipH * 0.5f});
            bg->addChild(metaLbl, 2);
        }

        auto* menu = CCMenu::create();
        if (menu) {
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setPosition({x, y});
            menu->setContentSize({chipW, chipH});
            auto* hit = cocos2d::CCNode::create();
            hit->setContentSize({chipW, chipH});
            std::string key = chip.key;
            auto* item = CCMenuItemExt::createSpriteExtra(hit, [key](CCObject*) {
                applyBool(key, !Config::get().getBool(key, false));
                afterChange();
            });
            if (item) {
                item->m_scaleMultiplier = 0.96f;
                item->setAnchorPoint({0.0f, 0.0f});
                item->setPosition({0.0f, 0.0f});
                menu->addChild(item);
            }
            host->addChild(menu, 3);
        }

        maxX = std::max(maxX, x + chipW);
        x += chipW + gapX;
    }

    host->setContentSize({maxX, y + chipH});
    return host;
}

struct AccentOption {
    char const* name;
    std::array<float, 4> rgb;
};

std::array<AccentOption, 6> const& accentOptions() {
    static std::array<AccentOption, 6> const list = {{
        {"Cyan",    {0.0f, 0.898f, 1.0f, 1.0f}},
        {"Violet",  {0.659f, 0.333f, 0.969f, 1.0f}},
        {"Emerald", {0.0f, 0.902f, 0.463f, 1.0f}},
        {"Amber",   {1.0f, 0.671f, 0.0f, 1.0f}},
        {"Rose",    {1.0f, 0.231f, 0.361f, 1.0f}},
        {"White",   {0.910f, 0.910f, 0.929f, 1.0f}}
    }};
    return list;
}

void setAccent(std::array<float, 4> const& rgb) {
    auto& cfg = Config::get();
    cfg.setColor("home.theme.accent", rgb);
    cfg.setColor("home.theme.title_accent", rgb);
    cfg.markDirty();
    MobileUI::get().refreshFloatingButton();
}

CCNode* accentRow(float w) {
    constexpr float h = 40.0f;
    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    if (auto* label = lbl("Accent", FMed, 14.0f, kSoft)) {
        label->setAnchorPoint({0.0f, 0.5f});
        label->setPosition({4.0f, h * 0.5f});
        node->addChild(label, 2);
    }

    auto* menu = CCMenu::create();
    if (!menu) return node;
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});

    float step = 32.0f;
    float startX = w - step * 6.0f - 2.0f;
    auto current = accentCol();
    for (size_t i = 0; i < accentOptions().size(); ++i) {
        auto rgb = accentOptions()[i].rgb;
        auto col = toC3B(rgb);
        bool active = col.r == current.r && col.g == current.g && col.b == current.b;

        float cx = startX + static_cast<float>(i) * step + step * 0.5f;
        if (active) {
            if (auto* ring = disc(26.0f, blend(kCard, col, 0.45f))) {
                ring->setPosition({cx - 13.0f, h * 0.5f - 13.0f});
                node->addChild(ring, 1);
            }
        }
        auto* swatch = disc(20.0f, col);
        if (!swatch) continue;
        auto* item = CCMenuItemExt::createSpriteExtra(swatch, [rgb](CCObject*) {
            setAccent(rgb);
            afterTheme();
        });
        if (!item) continue;
        item->m_scaleMultiplier = 0.94f;
        item->setPosition({cx, h * 0.5f});
        menu->addChild(item);
    }
    node->addChild(menu, 3);
    return node;
}

CCNode* noteRow(float w, std::string const& text, float h = 24.0f) {
    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});
    if (auto* label = lbl(text, FReg, 12.5f, kMuted, w - 12.0f)) {
        label->setAnchorPoint({0.0f, 0.5f});
        label->setPosition({4.0f, h * 0.5f});
        node->addChild(label, 1);
    }
    return node;
}

CCNode* statTile(float w, float h, std::string const& value, std::string const& label,
                 cocos2d::ccColor3B col) {
    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});
    if (auto* bg = roundBox(w, h, 10.0f, kRail)) {
        bg->setPosition({0.0f, 0.0f});
        node->addChild(bg, 0);
    }
    if (auto* val = lbl(value, FMonoBold, 22.0f, col, w - 12.0f)) {
        val->setAnchorPoint({0.5f, 0.5f});
        val->setPosition({w * 0.5f, h * 0.68f});
        node->addChild(val, 1);
    }
    if (auto* cap = tracked(label, 9.0f, kDim, 0.7f)) {
        cap->setAnchorPoint({0.5f, 0.5f});
        cap->setPosition({w * 0.5f, h * 0.26f});
        node->addChild(cap, 1);
    }
    return node;
}

// ============================================================================
// Navigation model
// ============================================================================
struct SectionDef {
    char const* label;
    char const* title;
    char const* sub;
    char const* iconName;
};

std::vector<SectionDef> const& sections() {
    static std::vector<SectionDef> const defs = {
        {"Home",      "Home",            "Everything at a glance",         "axis_ic_home.png"},
        {"Gameplay",  "Gameplay",        "Noclip, hitboxes and practice",  "axis_ic_target.png"},
        {"Speed",     "Speed & Ticks",   "Speedhack, tickrate and frames", "axis_ic_gauge.png"},
        {"Bot",       "Bot & Macros",    "Replays, inputs and library",    "axis_ic_bot.png"},
        {"Cosmetic",  "Cosmetic",        "World clarity, player, effects", "axis_ic_sparkles.png"},
        {"Creator",   "Creator",         "Editor tools and bypasses",      "axis_ic_wrench.png"},
        {"Bypass",    "Bypass",          "Unlocks, limits and clients",    "axis_ic_shield_check.png"},
        {"Interface", "Interface",       "Theme, button and presets",      "axis_ic_sliders_horizontal.png"},
        {"Controls",  "Controls",        "Widgets and keybinds",           "axis_ic_gamepad_2.png"}
    };
    return defs;
}

struct CatalogEntry {
    char const* label;
    char const* key;
    int section;
    char const* desc;
};

std::vector<CatalogEntry> const& catalog() {
    static std::vector<CatalogEntry> const entries = {
        {"Noclip", "level.noclip", 1, "Ignore lethal collisions"},
        {"Noclip Limits", "level.noclip_limits", 1, "Auto reset on accuracy or deaths"},
        {"Show Hitboxes", "level.show_hitboxes", 1, "Solid and hazard collisions"},
        {"Hitboxes on Death", "level.show_hitboxes_on_death", 1, "Hitboxes at the moment of death"},
        {"Hitbox Trail", "level.show_hitboxes_trail", 1, "Persistent hitbox trail"},
        {"Show Layout", "level.show_layout", 4, "Level in layout mode"},
        {"Show Trajectory", "level.show_trajectory", 1, "Wave and ship trajectory"},
        {"Show Triggers", "level.show_triggers", 1, "Highlight trigger objects"},
        {"Click Between Frames", "level.cbf", 1, "Sub-tick input resolution"},
        {"Frame Stepper", "level.frame_stepper", 2, "Step one frame at a time"},
        {"StartPos Switcher", "level.startpos_switcher", 1, "Cycle through StartPos"},
        {"Smart StartPos", "level.smart_startpos", 1, "Restores gamemode and speed"},
        {"Practice Music", "level.practice_music", 1, "Original song in Practice"},
        {"Coins in Practice", "level.collect_coins_practice", 1, "Collect coins while practising"},
        {"Auto Clicker", "level.auto_clicker", 1, "Timed automatic clicks"},
        {"Auto Kill", "level.auto_kill", 1, "Auto reset at a percentage"},
        {"Random Seed", "level.random_seed", 1, "Locked physics seed"},
        {"No Collision", "level.no_collision", 1, "Disable collision categories"},
        {"Force Platformer", "level.force_platformer", 1, "Force platformer mode"},
        {"Confirm Exit", "level.confirm_exit", 1, "Ask before leaving a level"},
        {"Confirm Reset", "level.confirm_reset", 1, "Ask before a reset"},
        {"Confirm Practice", "level.confirm_practice", 1, "Ask before Practice mode"},
        {"Safe Mode", "cheat_safety.safe_mode", 1, "Blocks progress saving"},
        {"Auto Safe Mode", "cheat_safety.auto_safe_mode", 1, "Automatic protection"},
        {"Speedhack", "speedhack.enabled", 2, "Engine speed multiplier"},
        {"Speedhack Audio", "speedhack.audio", 2, "Syncs the FMOD pitch"},
        {"Gameplay Only", "speedhack.gameplay_only", 2, "Only during gameplay"},
        {"Classic Speedhack", "speedhack.classic", 2, "Classic mode without pitch"},
        {"Physics TPS", "display.physics_tps", 2, "Physics tickrate override"},
        {"Lock Delta", "display.lock_delta", 2, "Locks the physics delta"},
        {"Macro Block Inputs", "replay.block_inputs", 3, "Ignore input during replay"},
        {"Macro Randomness", "replay.allow_randomness", 3, "Allow physics variance"},
        {"Macro Auto Save", "replay.auto_save", 3, "Save when recording ends"},
        {"Macro Status", "status.replay_state", 3, "Bot status in the HUD"},
        {"Solid Wave Trail", "cosmetic.solid_wave_trail", 4, "Solid wave trail"},
        {"No Wave Trail", "cosmetic.no_wave_trail", 4, "Removes the wave trail"},
        {"Trail Always On", "cosmetic.trail_always_on", 4, "Keep the trail visible"},
        {"No Particles", "cosmetic.no_particles", 4, "Removes particles"},
        {"No Glow", "cosmetic.no_glow", 4, "Removes glow"},
        {"No Pulse", "cosmetic.no_pulse", 4, "Disable pulsing"},
        {"No Shaders", "cosmetic.no_shaders", 4, "Disable shaders"},
        {"Hide Player", "cosmetic.hide_player", 4, "Hides the player"},
        {"Accurate Percentage", "cosmetic.accurate_percentage", 4, "Accurate percentage"},
        {"No Death Effect", "cosmetic.no_death_effect", 4, "Skips the death effect"},
        {"No Camera Zoom", "cosmetic.no_camera_zoom", 4, "No zoom on death"},
        {"No Shake", "cosmetic.no_shake", 4, "No screen shake"},
        {"Copy Hack", "creator.copy_hack", 5, "Copy online levels"},
        {"Verify Hack", "creator.verify_hack", 5, "Publish without verifying"},
        {"Level Edit", "creator.level_edit", 5, "Edit online levels"},
        {"Custom Object Bypass", "creator.custom_object_bypass", 5, "No custom object limit"},
        {"Free Scroll", "creator.free_scroll", 5, "Scroll past the canvas"},
        {"Hide Grid", "creator.hide_grid", 5, "Hides the editor grid"},
        {"Smooth Editor Trail", "creator.smooth_editor_trail", 5, "Smooth trail in editor"},
        {"Toolbox Bypass", "creator.toolbox_button_bypass", 5, "Unlock the toolbox button"},
        {"Unlock Icons", "bypass.unlock_icons", 6, "Unlocks icons and colours"},
        {"Main Levels", "bypass.main_levels", 6, "Unlocks official levels"},
        {"Music Unlocker", "bypass.music_unlocker", 6, "Unlocks custom song slots"},
        {"Unlock Shops", "bypass.unlock_shops", 6, "Shops unlocked"},
        {"Unlock Vaults", "bypass.unlock_vaults", 6, "Vaults unlocked"},
        {"Slider Limit", "bypass.slider_limit", 6, "Values past the scale"},
        {"Text Length", "bypass.text_length", 6, "Text past the limit"},
        {"Anti Kick", "bypass.anti_kick", 6, "Avoid automatic kicks"},
        {"FPS Counter", "status.fps", 8, "Live FPS in the HUD"},
        {"CPS Counter", "status.cps", 8, "Clicks per second"},
        {"Hide HUD", "status.hide", 8, "Hides all labels"},
        {"StartPos Arrows", "level.startpos_switcher.classic_ui", 8, "On-screen touch arrows"},
        {"Floating Button", "home.floating_button", 7, "Axis floating button"},
        {"FAB In Gameplay", "home.floating_button.show_in_level", 7, "Show it in levels"},
        {"FAB In Editor", "home.floating_button.show_in_editor", 7, "Show it in the editor"},
        {"FAB Allow Drag", "home.floating_button.allow_drag", 7, "Move the ball freely"}
    };
    return entries;
}

bool fuzzyMatch(std::string const& needle, std::string const& hay) {
    if (needle.empty()) return true;
    std::string n, h;
    n.reserve(needle.size());
    h.reserve(hay.size());
    for (unsigned char c : needle) n.push_back(static_cast<char>(std::tolower(c)));
    for (unsigned char c : hay) h.push_back(static_cast<char>(std::tolower(c)));
    if (h.find(n) != std::string::npos) return true;
    size_t j = 0;
    for (size_t i = 0; i < h.size() && j < n.size(); ++i) {
        if (h[i] == n[j]) ++j;
    }
    return j == n.size();
}

} // anonymous namespace
// ============================================================================
// Page builder helper
// ============================================================================
struct ShellPage {
    Column* col = nullptr;
    float w = 100.0f;

    void card(Card* c) const {
        if (!c || !col) return;
        c->build();
        col->add(c, c->getContentSize().height, kGap);
    }
};

// ============================================================================
// The shell
// ============================================================================
class MobileShell : public geode::Popup {
public:
    static MobileShell* create() {
        auto* ret = new MobileShell();
        if (ret && ret->initShell()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool isClosing() const { return m_closing; }
    void closeNow();
    void onClose(CCObject* sender) override;

protected:
    bool m_closing = false;
    bool m_closed = false;
    int m_section = 0;
    float m_scale = 1.0f;
    float m_tick = 0.0f;

    cocos2d::CCLayerColor* m_stage = nullptr;
    cocos2d::CCNode* m_root = nullptr;

    CCNode* m_railHost = nullptr;
    std::vector<cocos2d::CCSprite*> m_railIcons;
    std::vector<CCLabelBMFont*> m_railLabels;
    std::vector<cocos2d::CCDrawNode*> m_railPills;
    std::vector<cocos2d::CCDrawNode*> m_railMarks;
    cocos2d::CCNode* m_railRoot = nullptr;
    cocos2d::CCDrawNode* m_statusPill = nullptr;
    CCLabelBMFont* m_statusLbl = nullptr;
    std::array<int, 3> m_statusCol = {-1, -1, -1};
    std::array<int, 3> m_dotCol = {-1, -1, -1};

    CCLabelBMFont* m_title = nullptr;
    CCLabelBMFont* m_subtitle = nullptr;

    CCNode* m_content = nullptr;
    ScrollLayer* m_scroll = nullptr;

    cocos2d::CCDrawNode* m_teleDot = nullptr;
    CCLabelBMFont* m_teleState = nullptr;
    CCLabelBMFont* m_teleStats = nullptr;
    CCLabelBMFont* m_teleActive = nullptr;

    CCNode* m_overlay = nullptr;
    int m_overlayKind = 0;
    bool m_contentDirty = false;
    geode::WeakRef<TextInput> m_searchInput;
    geode::WeakRef<ScrollLayer> m_searchScroll;
    std::string m_query;

    CCNode* m_toast = nullptr;
    std::set<std::string> m_openDrawers;

    bool initShell();
    void update(float dt) override;

    float computeScale() const;
    void applyScale(float s);

    void buildRail();
    void buildTopbar();
    void buildTelemetry();

    void selectSection(int idx);
    void rebuildContent(bool animate, bool keepScroll);
    void refreshRail();
    void refreshTelemetry();
    void refreshChrome();

    bool isDrawerOpen(std::string const& key) const;
    void toggleDrawer(std::string const& key);
    void addToggle(Card* card, char const* label, char const* key, char const* desc, bool drawer);

    void buildHome(ShellPage& page);
    void buildGameplay(ShellPage& page);
    void buildSpeed(ShellPage& page);
    void buildBot(ShellPage& page);
    void buildCosmetic(ShellPage& page);
    void buildCreator(ShellPage& page);
    void buildBypass(ShellPage& page);
    void buildInterface(ShellPage& page);
    void buildControls(ShellPage& page);

    void openOverlay(int kind);
    void closeOverlay();
    void refreshSearch();
    void fillSearch(CCNode* body, float w);
    void fillTheme(CCNode* body, float w);
    void fillProfiles(CCNode* body, float w);
    void fillActive(CCNode* body, float w);
    void applyProfile(int idx);
    void showToast(std::string const& text, cocos2d::ccColor3B col);
    void toastFinished(cocos2d::CCNode* sender);
};

namespace {

MobileShell* s_shell = nullptr;

float contentX() { return kRailW + kPad; }
float contentW() { return kDesignW - contentX() - kPad; }
float contentY() { return kTeleH + 8.0f; }
float contentH() { return kDesignH - kTopH - contentY(); }

} // anonymous namespace

// ============================================================================
// Scale: design units -> screen points
// ============================================================================
float MobileShell::computeScale() const {
    auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
    if (win.width < 20.0f || win.height < 20.0f) return 0.6f;
    float s = std::min(win.width / kDesignW, win.height / kDesignH);
    return std::clamp(s, 0.30f, 4.0f);
}

void MobileShell::applyScale(float s) {
    m_scale = s;
    if (m_root) m_root->setScale(s);
    if (m_stage) m_stage->setContentSize({kDesignW * s, kDesignH * s});
}

// ============================================================================
// Chrome
// ============================================================================
bool MobileShell::initShell() {
    m_scale = computeScale();
    if (!Popup::init(kDesignW * m_scale, kDesignH * m_scale)) return false;
    s_shell = this;
    if (m_bgSprite) m_bgSprite->setVisible(false);
    if (m_closeBtn) m_closeBtn->setVisible(false);

    m_stage = cocos2d::CCLayerColor::create({kStage.r, kStage.g, kStage.b, 255},
        kDesignW * m_scale, kDesignH * m_scale);
    if (m_stage) {
        m_stage->setAnchorPoint({0.0f, 0.0f});
        m_stage->setPosition({0.0f, 0.0f});
        m_mainLayer->addChild(m_stage, 0);
    }

    m_root = cocos2d::CCNode::create();
    if (!m_root) return false;
    m_root->setAnchorPoint({0.0f, 0.0f});
    m_root->setScale(m_scale);
    m_root->setPosition({0.0f, 0.0f});
    m_mainLayer->addChild(m_root, 1);

    if (auto* panel = roundBox(kDesignW, kDesignH, 16.0f, kPanel)) {
        panel->setPosition({0.0f, 0.0f});
        m_root->addChild(panel, 0);
    }

    buildRail();
    buildTopbar();
    buildTelemetry();

    m_content = cocos2d::CCNode::create();
    if (!m_content) return false;
    m_content->setAnchorPoint({0.0f, 0.0f});
    m_content->setContentSize({contentW(), contentH()});
    m_content->setPosition({contentX(), contentY()});
    m_root->addChild(m_content, 3);

    s_afterChange = [this]() {
        this->refreshRail();
        this->refreshTelemetry();
    };
    s_afterTheme = [this]() {
        this->refreshChrome();
    };

    selectSection(0);
    this->scheduleUpdate();
    return true;
}

void MobileShell::buildRail() {
    float h = kDesignH;

    // The whole rail lives under one node so an accent change can rebuild it
    // without touching the rest of the chrome.
    if (m_railRoot) {
        m_railRoot->removeFromParent();
        m_railRoot = nullptr;
    }
    m_railRoot = cocos2d::CCNode::create();
    if (!m_railRoot) return;
    m_railRoot->setAnchorPoint({0.0f, 0.0f});
    m_railRoot->setContentSize({kRailW, h});
    m_railRoot->setPosition({0.0f, 0.0f});
    m_root->addChild(m_railRoot, 2);

    if (auto* railBg = roundBox(kRailW, h, 16.0f, kRail)) {
        railBg->setPosition({0.0f, 0.0f});
        m_railRoot->addChild(railBg, 1);
    }
    if (auto* divider = cocos2d::CCLayerColor::create({kBorder.r, kBorder.g, kBorder.b, 255}, 1.0f, h)) {
        divider->setAnchorPoint({0.0f, 0.0f});
        divider->setPosition({kRailW, 0.0f});
        m_railRoot->addChild(divider, 1);
    }

    m_railHost = cocos2d::CCNode::create();
    m_railHost->setAnchorPoint({0.0f, 0.0f});
    m_railHost->setContentSize({kRailW, h});
    m_railHost->setPosition({0.0f, 0.0f});
    m_railRoot->addChild(m_railHost, 3);

    // Brand tile
    float brandY = h - 14.0f - 42.0f;
    if (auto* glow = icon("axis_ui_glow.png", 62.0f, accentCol())) {
        glow->setPosition({kRailW * 0.5f, brandY + 21.0f});
        m_railHost->addChild(glow, 0);
    }
    if (auto* tile = roundBox(42.0f, 42.0f, 13.0f, {23, 25, 34})) {
        tile->setPosition({15.0f, brandY});
        m_railHost->addChild(tile, 1);
        if (auto* logo = icon("axis_ic_logo.png", 22.0f, accentCol())) {
            logo->setPosition({21.0f, 21.0f});
            tile->addChild(logo, 1);
        }
    }

    auto const& defs = sections();
    float top = brandY - 12.0f;
    float bottom = 48.0f;
    float region = std::max(1.0f, top - bottom);
    float pitch = region / static_cast<float>(std::max<size_t>(1, defs.size()));
    float tabH = std::clamp(pitch - 2.0f, 26.0f, 38.0f);

    m_railIcons.clear();
    m_railLabels.clear();
    m_railPills.clear();
    m_railMarks.clear();

    for (size_t i = 0; i < defs.size(); ++i) {
        float y = top - static_cast<float>(i + 1) * pitch + (pitch - tabH) * 0.5f;
        bool active = static_cast<int>(i) == m_section;

        auto* pill = roundBox(58.0f, tabH, 11.0f, blend(kRail, accentCol(), 0.18f));
        if (pill) {
            pill->setPosition({7.0f, y});
            pill->setVisible(active);
            m_railHost->addChild(pill, 1);
        }
        m_railPills.push_back(pill);

        auto* mark = roundBox(3.0f, tabH - 14.0f, 1.5f, accentCol());
        if (mark) {
            mark->setPosition({0.0f, y + 7.0f});
            mark->setVisible(active);
            m_railHost->addChild(mark, 2);
        }
        m_railMarks.push_back(mark);

        auto* tabIcon = icon(defs[i].iconName, 19.0f, active ? accentCol() : kDim);
        if (tabIcon) {
            tabIcon->setPosition({kRailW * 0.5f, y + tabH - 13.0f});
            m_railHost->addChild(tabIcon, 2);
        }
        m_railIcons.push_back(tabIcon);

        auto* caption = lbl(defs[i].label, FMed, 8.6f, active ? accentCol() : kDim, 64.0f);
        if (caption) {
            caption->setAnchorPoint({0.5f, 0.5f});
            caption->setPosition({kRailW * 0.5f, y + 8.0f});
            m_railHost->addChild(caption, 2);
        }
        m_railLabels.push_back(caption);

        auto* menu = CCMenu::create();
        if (!menu) continue;
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({kRailW, tabH});
        menu->setPosition({0.0f, y});
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({kRailW, tabH});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, i](CCObject*) {
            this->selectSection(static_cast<int>(i));
        });
        if (item) {
            item->m_scaleMultiplier = 1.0f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            menu->addChild(item);
        }
        m_railHost->addChild(menu, 3);
    }

    // Status chip (tap = active modules)
    m_statusPill = roundBox(58.0f, 26.0f, 13.0f, blend(kRail, kSuccess, 0.16f));
    if (m_statusPill) {
        m_statusPill->setPosition({7.0f, 10.0f});
        m_railHost->addChild(m_statusPill, 1);
    }
    m_statusLbl = lbl("OK", FSemi, 10.5f, kSuccess);
    if (m_statusLbl) {
        m_statusLbl->setAnchorPoint({0.5f, 0.5f});
        m_statusLbl->setPosition({kRailW * 0.5f, 23.0f});
        m_railHost->addChild(m_statusLbl, 2);
    }

    auto* statusMenu = CCMenu::create();
    if (statusMenu) {
        statusMenu->setAnchorPoint({0.0f, 0.0f});
        statusMenu->setContentSize({58.0f, 26.0f});
        statusMenu->setPosition({7.0f, 10.0f});
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({58.0f, 26.0f});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
            this->openOverlay(4);
        });
        if (item) {
            item->m_scaleMultiplier = 1.0f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            statusMenu->addChild(item);
        }
        m_railHost->addChild(statusMenu, 3);
    }

    refreshRail();
}

void MobileShell::buildTopbar() {
    float barY = kDesignH - kTopH;

    hairline(m_root, kRailW, barY, kDesignW - kRailW, 20);

    if (auto* tick = roundBox(3.0f, 18.0f, 1.5f, accentCol())) {
        tick->setPosition({kRailW + 14.0f, barY + 15.0f});
        m_root->addChild(tick, 3);
    }

    m_title = lbl("Home", FSemi, 17.5f, kText, 300.0f);
    if (m_title) {
        m_title->setAnchorPoint({0.0f, 0.5f});
        m_title->setPosition({kRailW + 24.0f, barY + 27.0f});
        m_root->addChild(m_title, 3);
    }

    m_subtitle = lbl("Everything at a glance", FReg, 11.5f, kDim, 320.0f);
    if (m_subtitle) {
        m_subtitle->setAnchorPoint({0.0f, 0.5f});
        m_subtitle->setPosition({kRailW + 24.0f, barY + 13.0f});
        m_root->addChild(m_subtitle, 3);
    }

    auto* actions = CCMenu::create();
    if (!actions) return;
    actions->setAnchorPoint({0.0f, 0.0f});
    actions->setContentSize({kDesignW - kRailW, kTopH});
    actions->setPosition({kRailW, barY});
    m_root->addChild(actions, 4);

    float midY = kTopH * 0.5f;

    auto* closeBox = roundBox(28.0f, 28.0f, 14.0f, {30, 32, 42});
    if (closeBox) {
        if (auto* x = icon("axis_ic_x.png", 13.0f, kSoft)) {
            x->setPosition({14.0f, 14.0f});
            closeBox->addChild(x, 1);
        }
        auto* item = CCMenuItemExt::createSpriteExtra(closeBox, [this](CCObject*) {
            this->closeNow();
        });
        if (item) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({kDesignW - kRailW - 14.0f - 28.0f, midY - 14.0f});
            actions->addChild(item);
        }
    }

    float pillW = 150.0f;
    float pillX = kDesignW - kRailW - 14.0f - 28.0f - 8.0f - pillW;
    auto* pill = roundBox(pillW, 28.0f, 14.0f, {26, 28, 37});
    if (pill) {
        if (auto* searchIcon = icon("axis_ic_search.png", 14.0f, kDim)) {
            searchIcon->setPosition({17.0f, 14.0f});
            pill->addChild(searchIcon, 1);
        }
        if (auto* text = lbl("Search modules", FReg, 12.0f, kDim, pillW - 40.0f)) {
            text->setAnchorPoint({0.0f, 0.5f});
            text->setPosition({30.0f, 14.0f});
            pill->addChild(text, 1);
        }
        auto* item = CCMenuItemExt::createSpriteExtra(pill, [this](CCObject*) {
            this->openOverlay(1);
        });
        if (item) {
            item->m_scaleMultiplier = 0.97f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({pillX, midY - 14.0f});
            actions->addChild(item);
        }
    }
}

void MobileShell::buildTelemetry() {
    // The strip starts where the rail ends: the rail keeps its own bottom chip.
    if (auto* bar = cocos2d::CCLayerColor::create({kRail.r, kRail.g, kRail.b, 255},
            kDesignW - kRailW, kTeleH)) {
        bar->setAnchorPoint({0.0f, 0.0f});
        bar->setPosition({kRailW, 0.0f});
        m_root->addChild(bar, 2);
    }
    hairline(m_root, kRailW, kTeleH, kDesignW - kRailW, 16);

    m_teleDot = disc(8.0f, kSuccess);
    if (m_teleDot) {
        m_teleDot->setPosition({kRailW + 16.0f, 10.0f});
        m_root->addChild(m_teleDot, 3);
    }

    m_teleState = lbl("CLEAN", FSemi, 10.5f, kSuccess);
    if (m_teleState) {
        m_teleState->setAnchorPoint({0.0f, 0.5f});
        m_teleState->setPosition({kRailW + 30.0f, kTeleH * 0.5f});
        m_root->addChild(m_teleState, 3);
    }

    m_teleStats = lbl("FPS --   CPS --", FMono, 11.0f, kDim);
    if (m_teleStats) {
        m_teleStats->setAnchorPoint({0.0f, 0.5f});
        m_teleStats->setPosition({kRailW + 96.0f, kTeleH * 0.5f});
        m_root->addChild(m_teleStats, 3);
    }

    m_teleActive = lbl("NO MODULES", FSemi, 10.5f, kMuted);
    if (m_teleActive) {
        m_teleActive->setAnchorPoint({1.0f, 0.5f});
        m_teleActive->setPosition({kDesignW - 16.0f, kTeleH * 0.5f});
        m_root->addChild(m_teleActive, 3);
    }

    auto* menu = CCMenu::create();
    if (menu) {
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({kDesignW - kRailW, kTeleH});
        menu->setPosition({kRailW, 0.0f});
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({kDesignW - kRailW, kTeleH});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
            this->openOverlay(4);
        });
        if (item) {
            item->m_scaleMultiplier = 1.0f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            menu->addChild(item);
        }
        m_root->addChild(menu, 4);
    }

    refreshTelemetry();
}

void MobileShell::refreshRail() {
    auto const& defs = sections();
    auto acc = accentCol();

    for (size_t i = 0; i < m_railLabels.size() && i < defs.size(); ++i) {
        bool active = static_cast<int>(i) == m_section;
        if (m_railLabels[i]) m_railLabels[i]->setColor(active ? acc : kDim);
        if (i < m_railIcons.size() && m_railIcons[i]) m_railIcons[i]->setColor(active ? acc : kDim);
        if (i < m_railPills.size() && m_railPills[i]) m_railPills[i]->setVisible(active);
        if (i < m_railMarks.size() && m_railMarks[i]) m_railMarks[i]->setVisible(active);
    }

    auto active = Config::get().getActiveCheatNames();
    bool safe = Config::get().isSafeModeActive();
    cocos2d::ccColor3B col = kSuccess;
    std::string text = "OK";
    if (!active.empty()) {
        col = safe ? kWarning : kDanger;
        text = fmt::format("{}", std::min<size_t>(99, active.size()));
    } else if (safe) {
        col = kWarning;
        text = "SAFE";
    }
    // CCDrawNode bakes its vertex colours, so a state change repaints the pill.
    if (m_statusCol[0] != col.r || m_statusCol[1] != col.g || m_statusCol[2] != col.b) {
        m_statusCol = {col.r, col.g, col.b};
        if (m_statusPill) {
            m_statusPill->removeFromParent();
            m_statusPill = nullptr;
        }
        if (m_railHost) {
            m_statusPill = roundBox(58.0f, 26.0f, 13.0f, blend(kRail, col, 0.18f));
            if (m_statusPill) {
                m_statusPill->setPosition({7.0f, 10.0f});
                m_railHost->addChild(m_statusPill, 1);
            }
        }
    }
    if (m_statusLbl) {
        m_statusLbl->setString(text.c_str());
        m_statusLbl->setColor(col);
    }
}

void MobileShell::refreshTelemetry() {
    int fps = static_cast<int>(std::lround(axis::hacks::getMeasuredFPS()));
    int cps = axis::hacks::getCurrentCPS();
    auto active = Config::get().getActiveCheatNames();
    bool safe = Config::get().isSafeModeActive();

    if (m_teleStats) {
        m_teleStats->setString(fmt::format("FPS {}   CPS {}", fps, cps).c_str());
    }

    char const* state = "CLEAN";
    cocos2d::ccColor3B col = kSuccess;
    if (!active.empty()) {
        state = safe ? "SAFE" : "LIVE";
        col = safe ? kWarning : kDanger;
    } else if (safe) {
        state = "SAFE";
        col = kWarning;
    }

    if (m_teleState) {
        m_teleState->setString(state);
        m_teleState->setColor(col);
    }
    if (m_dotCol[0] != col.r || m_dotCol[1] != col.g || m_dotCol[2] != col.b) {
        m_dotCol = {col.r, col.g, col.b};
        if (m_teleDot) {
            m_teleDot->removeFromParent();
            m_teleDot = nullptr;
        }
        m_teleDot = disc(8.0f, col);
        if (m_teleDot && m_root) {
            m_teleDot->setPosition({kRailW + 16.0f, 10.0f});
            m_root->addChild(m_teleDot, 3);
        }
    }

    if (m_teleActive) {
        m_teleActive->setString(active.empty()
            ? "NO MODULES"
            : fmt::format("{} ACTIVE \xC2\xB7 TAP", active.size()).c_str());
        m_teleActive->setColor(active.empty() ? kMuted : (safe ? kWarning : kSoft));
    }
}

void MobileShell::refreshChrome() {
    // The accent is baked into the drawn rail, so rebuild it from scratch.
    m_statusPill = nullptr;
    m_statusCol = {-1, -1, -1};
    buildRail();
    refreshTelemetry();
    rebuildContent(false, true);
}

void MobileShell::update(float dt) {
    float s = computeScale();
    if (std::abs(s - m_scale) > 0.002f) applyScale(s);

    m_tick += dt;
    if (m_tick < 0.35f) return;
    m_tick = 0.0f;
    refreshTelemetry();
    refreshRail();
}

// ============================================================================
// Navigation
// ============================================================================
void MobileShell::selectSection(int idx) {
    auto const& defs = sections();
    int count = static_cast<int>(defs.size());
    if (count <= 0) return;
    m_section = std::clamp(idx, 0, count - 1);

    if (m_title) {
        m_title->setString(defs[m_section].title);
        float s = 17.5f / (g_fontFallback[FSemi] ? 40.0f : kFontPx);
        m_title->setScale(s);
        float w = m_title->getContentSize().width * s;
        if (w > 300.0f) m_title->setScale(s * 300.0f / w);
    }
    if (m_subtitle) {
        m_subtitle->setString(defs[m_section].sub);
        float s = 11.5f / (g_fontFallback[FReg] ? 40.0f : kFontPx);
        m_subtitle->setScale(s);
        float w = m_subtitle->getContentSize().width * s;
        if (w > 320.0f) m_subtitle->setScale(s * 320.0f / w);
    }

    refreshRail();
    rebuildContent(true, false);
}

bool MobileShell::isDrawerOpen(std::string const& key) const {
    return m_openDrawers.find(key) != m_openDrawers.end();
}

void MobileShell::toggleDrawer(std::string const& key) {
    if (isDrawerOpen(key)) {
        m_openDrawers.erase(key);
    } else {
        m_openDrawers.insert(key);
    }
    rebuildContent(true, true);
}

void MobileShell::addToggle(Card* card, char const* label, char const* key, char const* desc,
                            bool drawer) {
    if (!card || !key) return;
    RowSpec spec;
    spec.label = label ? label : "";
    spec.key = key;
    spec.desc = desc ? desc : "";
    spec.hasDrawer = drawer;
    spec.drawerOpen = drawer && isDrawerOpen(key);
    std::string k = key;
    spec.toggleDrawer = [this, k]() { this->toggleDrawer(k); };
    card->add(moduleRow(card->bodyW(), spec),
              spec.desc.empty() ? kRowH : 54.0f, 0.0f);
}

void MobileShell::rebuildContent(bool animate, bool keepScroll) {
    if (!m_content) return;

    float offset = 0.0f;
    if (keepScroll && m_scroll && m_scroll->m_contentLayer) {
        offset = m_scroll->m_contentLayer->getPositionY();
    }

    disableSubtree(m_content);
    m_content->removeAllChildren();
    m_scroll = nullptr;

    float cw = m_content->getContentSize().width;
    float ch = m_content->getContentSize().height;

    auto* scroll = ScrollLayer::create({cw, ch});
    if (!scroll) return;
    scroll->setAnchorPoint({0.0f, 0.0f});
    scroll->setStealingTouches(true);
    scroll->setCancelTouchLimit(8.0f);
    scroll->setPosition({0.0f, 0.0f});
    m_content->addChild(scroll, 1);
    m_scroll = scroll;

    auto* col = Column::create(cw, kGap);
    if (!col) return;

    ShellPage page;
    page.col = col;
    page.w = col->width();

    switch (m_section) {
        case 0: buildHome(page); break;
        case 1: buildGameplay(page); break;
        case 2: buildSpeed(page); break;
        case 3: buildBot(page); break;
        case 4: buildCosmetic(page); break;
        case 5: buildCreator(page); break;
        case 6: buildBypass(page); break;
        case 7: buildInterface(page); break;
        case 8: buildControls(page); break;
        default: buildHome(page); break;
    }
    col->finalize();

    auto* layer = scroll->m_contentLayer;
    if (!layer) return;
    float pageH = std::max(ch, col->getContentSize().height + 12.0f);
    layer->setContentSize({cw, pageH});
    col->setAnchorPoint({0.5f, 1.0f});
    col->setPosition({cw * 0.5f, pageH});
    layer->addChild(col);

    if (keepScroll && offset < 0.0f) {
        layer->setPositionY(std::clamp(offset, std::min(0.0f, ch - pageH), 0.0f));
    } else {
        scroll->scrollToTop();
    }

    if (animate) {
        // CCLayer is not an RGBA protocol, so the page slides instead of fading.
        col->stopAllActions();
        col->setPositionY(pageH - 6.0f);
        col->runAction(cocos2d::CCEaseOut::create(
            cocos2d::CCMoveTo::create(0.16f * animScale(), {cw * 0.5f, pageH}), 1.6f));
    }
}

// ============================================================================
// Pages
// ============================================================================
void MobileShell::buildHome(ShellPage& page) {
    float w = page.w;

    auto* quick = Card::create(w, "Quick Access", "Tap to toggle");
    if (quick) {
        std::vector<ChipSpec> chips = {
            {"Noclip", "level.noclip", nullptr},
            {"Safe Mode", "cheat_safety.safe_mode", nullptr},
            {"Speed", "speedhack.enabled", []() {
                return fmt::format("{:.2f}x", Config::get().getFloat("speedhack.speed", 1.0f));
            }},
            {"Hitboxes", "level.show_hitboxes", nullptr},
            {"Layout", "level.show_layout", nullptr},
            {"Frames", "level.frame_stepper", nullptr}
        };
        if (auto* strip = chipStrip(quick->bodyW(), chips)) {
            quick->add(strip, strip->getContentSize().height, 8.0f);
        }
        page.card(quick);
    }

    auto* session = Card::create(w, "Session", "Live");
    if (session) {
        float bw = (session->bodyW() - 16.0f) / 3.0f;
        int fps = static_cast<int>(std::lround(axis::hacks::getMeasuredFPS()));
        int cps = axis::hacks::getCurrentCPS();
        auto active = Config::get().getActiveCheatNames();

        auto* host = cocos2d::CCNode::create();
        host->setAnchorPoint({0.0f, 0.0f});
        host->setContentSize({session->bodyW(), 58.0f});
        constexpr float tileH = 58.0f;
        if (auto* t = statTile(bw, tileH, fmt::format("{}", fps), "FPS", kText)) {
            t->setPosition({0.0f, 0.0f});
            host->addChild(t);
        }
        if (auto* t = statTile(bw, tileH, fmt::format("{}", cps), "CPS", kText)) {
            t->setPosition({bw + 8.0f, 0.0f});
            host->addChild(t);
        }
        if (auto* t = statTile(bw, tileH, fmt::format("{}", active.size()), "ACTIVE",
                               active.empty() ? kSuccess : kDanger)) {
            t->setPosition({(bw + 8.0f) * 2.0f, 0.0f});
            host->addChild(t);
        }
        session->add(host, tileH, 10.0f);
        session->add(actionRow(session->bodyW(), {
            {"View active modules", [this]() { this->openOverlay(4); }}
        }), 40.0f);
        page.card(session);
    }

    auto* bot = Card::create(w, "Bot",
        Config::get().getInt("replay.state", 0) == 1 ? "REC"
            : Config::get().getInt("replay.state", 0) == 2 ? "PLAY" : "IDLE");
    if (bot) {
        std::string file = Config::get().getString("replay.filename", "");
        if (file.empty()) file = "No macro loaded";
        size_t inputs = axis::hacks::getRuntimeState().replayEvents.size();
        bot->add(noteRow(bot->bodyW(), fmt::format("{}  \xC2\xB7  {} inputs", file, inputs)), 26.0f);
        bot->add(actionRow(bot->bodyW(), {
            {"Macro Studio", []() { MobileUI::get().openXdBotPopup(); }},
            {"Bot page", [this]() { this->selectSection(3); }}
        }), 40.0f);
        page.card(bot);
    }

    auto* presets = Card::create(w, "Presets", "Quick");
    if (presets) {
        presets->add(actionRow(presets->bodyW(), {
            {"Legit", [this]() { this->applyProfile(0); }},
            {"Practice", [this]() { this->applyProfile(1); }},
            {"Showcase", [this]() { this->applyProfile(2); }}
        }), 40.0f, 8.0f);
        presets->add(actionRow(presets->bodyW(), {
            {"Creator", [this]() { this->applyProfile(3); }},
            {"More profiles", [this]() { this->openOverlay(3); }}
        }), 40.0f);
        page.card(presets);
    }
}

void MobileShell::buildGameplay(ShellPage& page) {
    float w = page.w;

    auto* collisions = Card::create(w, "Collisions", "World");
    if (collisions) {
        addToggle(collisions, "Noclip", "level.noclip", "Ignore lethal collisions", true);
        if (isDrawerOpen("level.noclip")) {
            collisions->add(actionRow(collisions->bodyW(), {
                {"Noclip options", []() { openHackOptionsPopup("level.noclip", "Noclip"); }}
            }), 40.0f);
        }
        addToggle(collisions, "Noclip Limits", "level.noclip_limits",
                  "Auto reset on accuracy or deaths", false);
        addToggle(collisions, "Show Hitboxes", "level.show_hitboxes",
                  "Solid, hazard and player boxes", true);
        if (isDrawerOpen("level.show_hitboxes")) {
            addToggle(collisions, "Hitboxes on Death", "level.show_hitboxes_on_death",
                      "Frozen at the moment of death", false);
            addToggle(collisions, "Hitbox Trail", "level.show_hitboxes_trail",
                      "Keeps a persistent trail", false);
            collisions->add(sliderRow(collisions->bodyW(), "Hitbox Multiplier",
                "level.hitbox_multiplier", 0.5f, 4.0f, 1, "x", 1.0f), 48.0f);
            collisions->add(actionRow(collisions->bodyW(), {
                {"Hitbox options", []() { openHackOptionsPopup("level.show_hitboxes", "Show Hitboxes"); }}
            }), 40.0f);
        }
        addToggle(collisions, "Show Trajectory", "level.show_trajectory",
                  "Wave and ship path preview", false);
        addToggle(collisions, "Show Triggers", "level.show_triggers",
                  "Highlights trigger objects", false);
        addToggle(collisions, "Show Layout", "level.show_layout",
                  "Level drawn in layout mode", false);
        page.card(collisions);
    }

    auto* startpos = Card::create(w, "StartPos", "Practice");
    if (startpos) {
        addToggle(startpos, "StartPos Switcher", "level.startpos_switcher",
                  "Cycle through StartPos", true);
        if (isDrawerOpen("level.startpos_switcher")) {
            addToggle(startpos, "On-screen Arrows", "level.startpos_switcher.classic_ui",
                      "Touch arrows while playing", false);
            addToggle(startpos, "Smart StartPos", "level.smart_startpos",
                      "Restores gamemode and speed", false);
            startpos->add(sliderRow(startpos->bodyW(), "Widget Scale",
                "level.startpos_switcher.ui_scale", 0.5f, 1.5f, 2, "x", 1.0f), 48.0f);
            startpos->add(actionRow(startpos->bodyW(), {
                {"StartPos options", []() { openHackOptionsPopup("level.startpos_switcher", "StartPos Switcher"); }}
            }), 40.0f);
        }
        addToggle(startpos, "Practice Music", "level.practice_music",
                  "Original song in Practice", false);
        addToggle(startpos, "Coins in Practice", "level.collect_coins_practice",
                  "Collect user coins while practising", false);
        page.card(startpos);
    }

    auto* input = Card::create(w, "Input", "Timing");
    if (input) {
        addToggle(input, "Click Between Frames", "level.cbf",
                  "Sub-tick input resolution", false);
        addToggle(input, "Auto Clicker", "level.auto_clicker",
                  "Timed automatic clicks", true);
        if (isDrawerOpen("level.auto_clicker")) {
            input->add(actionRow(input->bodyW(), {
                {"Clicker options", []() { openHackOptionsPopup("level.auto_clicker", "Auto Clicker"); }}
            }), 40.0f);
        }
        addToggle(input, "Auto Kill", "level.auto_kill",
                  "Resets at a percentage", false);
        addToggle(input, "Random Seed", "level.random_seed",
                  "Locks the physics seed", false);
        page.card(input);
    }

    auto* safety = Card::create(w, "Safety", "Protection");
    if (safety) {
        addToggle(safety, "Safe Mode", "cheat_safety.safe_mode",
                  "Progress is never saved", false);
        addToggle(safety, "Auto Safe Mode", "cheat_safety.auto_safe_mode",
                  "On whenever modules are active", false);
        addToggle(safety, "Confirm Exit", "level.confirm_exit",
                  "Ask before leaving a level", false);
        addToggle(safety, "Confirm Reset", "level.confirm_reset",
                  "Ask before a reset", false);
        addToggle(safety, "Confirm Practice", "level.confirm_practice",
                  "Ask before entering Practice", false);
        page.card(safety);
    }
}

void MobileShell::buildSpeed(ShellPage& page) {
    float w = page.w;

    float speed = Config::get().getFloat("speedhack.speed", 1.0f);
    auto* sh = Card::create(w, "Speedhack", fmt::format("{:.2f}x", speed));
    if (sh) {
        addToggle(sh, "Enable Speedhack", "speedhack.enabled",
                  "Engine speed multiplier", true);
        if (isDrawerOpen("speedhack.enabled")) {
            sh->add(sliderRow(sh->bodyW(), "Speed", "speedhack.speed",
                0.10f, 5.0f, 2, "x", 1.0f), 48.0f);

            static std::array<float, 5> const presets = {0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
            int sel = 2;
            float best = 1e9f;
            for (int i = 0; i < 5; ++i) {
                float d = std::abs(presets[i] - speed);
                if (d < best) { best = d; sel = i; }
            }
            sh->add(segmentedRow(sh->bodyW(), "Presets", {"0.5x", "0.75x", "1x", "1.5x", "2x"},
                sel, [](int i) {
                    float v = presets[i];
                    applyFloat("speedhack.speed", v);
                    afterChange();
                }), 56.0f);
            addToggle(sh, "Audio Pitch Sync", "speedhack.audio",
                      "Pitch follows the speed", false);
            addToggle(sh, "Gameplay Only", "speedhack.gameplay_only",
                      "Only inside a level", false);
            addToggle(sh, "Classic Mode", "speedhack.classic",
                      "No pitch change at all", false);
            sh->add(actionRow(sh->bodyW(), {
                {"Speedhack options", []() { openHackOptionsPopup("speedhack.enabled", "Speedhack"); }}
            }), 40.0f);
        }
        page.card(sh);
    }

    auto* ticks = Card::create(w, "Tickrate", "Physics");
    if (ticks) {
        addToggle(ticks, "TPS Bypass", "display.physics_tps",
                  "Unlocks the physics tickrate", true);
        if (isDrawerOpen("display.physics_tps")) {
            ticks->add(intSliderRow(ticks->bodyW(), "Target TPS", "display.tps",
                60, 480, " TPS", 240), 48.0f);
            addToggle(ticks, "Lock Physics Delta", "display.lock_delta",
                      "Stable physics delta", false);
            ticks->add(actionRow(ticks->bodyW(), {
                {"Tickrate options", []() { openHackOptionsPopup("display.physics_tps", "TPS Bypass"); }}
            }), 40.0f);
        }
        page.card(ticks);
    }

    auto* frames = Card::create(w, "Frames", "Input");
    if (frames) {
        addToggle(frames, "Frame Stepper", "level.frame_stepper",
                  "Step one frame at a time", true);
        if (isDrawerOpen("level.frame_stepper")) {
            frames->add(actionRow(frames->bodyW(), {
                {"Stepper options", []() { openHackOptionsPopup("level.frame_stepper", "Frame Stepper"); }}
            }), 40.0f);
        }
        frames->add(noteRow(frames->bodyW(),
            "Frame Stepper adds a +1 button on screen while playing."), 26.0f);
        page.card(frames);
    }
}

void MobileShell::buildBot(ShellPage& page) {
    float w = page.w;
    auto& cfg = Config::get();
    int state = cfg.getInt("replay.state", 0);
    std::string fileName = cfg.getString("replay.filename", "");
    if (fileName.empty()) fileName = "No macro loaded";
    size_t inputs = axis::hacks::getRuntimeState().replayEvents.size();

    auto* transport = Card::create(w, "Transport",
        state == 1 ? "REC" : state == 2 ? "PLAY" : "IDLE");
    if (transport) {
        transport->add(noteRow(transport->bodyW(), fileName), 24.0f);
        transport->add(noteRow(transport->bodyW(),
            fmt::format("{} inputs loaded", inputs)), 22.0f, 4.0f);
        transport->add(actionRow(transport->bodyW(), {
            {"Open Macro Studio", []() { MobileUI::get().openXdBotPopup(); }}
        }), 40.0f, 8.0f);
        page.card(transport);
    }

    auto* library = Card::create(w, "Macro Library", "GDR");
    if (library) {
        auto files = axis::hacks::listReplays();
        if (files.empty()) {
            library->add(noteRow(library->bodyW(), "No saved macros yet"), 26.0f);
        } else {
            int shown = 0;
            for (auto const& file : files) {
                if (shown >= 6) break;
                bool selected = (file == fileName);

                auto* row = cocos2d::CCNode::create();
                row->setAnchorPoint({0.0f, 0.0f});
                row->setContentSize({library->bodyW(), 36.0f});

                if (auto* bg = roundBox(library->bodyW(), 34.0f, 9.0f,
                        selected ? blend(kCard, accentCol(), 0.20f) : kRail)) {
                    bg->setPosition({0.0f, 0.0f});
                    row->addChild(bg, 0);
                }
                if (auto* label = lbl(file, FMed, 12.5f,
                        selected ? accentCol() : kSoft, library->bodyW() - 40.0f)) {
                    label->setAnchorPoint({0.0f, 0.5f});
                    label->setPosition({12.0f, 17.0f});
                    row->addChild(label, 1);
                }
                if (auto* play = icon("axis_ic_play.png", 12.0f,
                        selected ? accentCol() : kDim)) {
                    play->setPosition({library->bodyW() - 16.0f, 17.0f});
                    row->addChild(play, 2);
                }

                std::string key = file;
                auto* menu = CCMenu::create();
                if (menu) {
                    menu->setAnchorPoint({0.0f, 0.0f});
                    menu->setContentSize({library->bodyW(), 34.0f});
                    auto* hit = cocos2d::CCNode::create();
                    hit->setContentSize({library->bodyW(), 34.0f});
                    auto* item = CCMenuItemExt::createSpriteExtra(hit, [key](CCObject*) {
                        if (axis::hacks::loadReplay(key)) {
                            Config::get().setString("replay.filename", key);
                            Config::get().markDirty();
                            axis::hacks::showQuickToast(fmt::format("Loaded: {}", key),
                                axis::hacks::ToastIcon::Success, 0.9f);
                            afterChange();
                        }
                    });
                    if (item) {
                        item->m_scaleMultiplier = 1.0f;
                        item->setAnchorPoint({0.0f, 0.0f});
                        item->setPosition({0.0f, 0.0f});
                        menu->addChild(item);
                    }
                    row->addChild(menu, 3);
                }

                library->add(row, 36.0f, 4.0f);
                ++shown;
            }
        }
        page.card(library);
    }

    auto* options = Card::create(w, "Playback", "Options");
    if (options) {
        addToggle(options, "Block Inputs", "replay.block_inputs",
                  "Ignore input while replaying", false);
        addToggle(options, "Allow Randomness", "replay.allow_randomness",
                  "Keep physics variance", false);
        addToggle(options, "Auto-Save", "replay.auto_save",
                  "Save when recording ends", false);
        addToggle(options, "Macro Status Label", "status.replay_state",
                  "Bot state in the HUD", false);
        page.card(options);
    }
}

void MobileShell::buildCosmetic(ShellPage& page) {
    float w = page.w;

    auto* clarity = Card::create(w, "Clarity", "World");
    if (clarity) {
        addToggle(clarity, "Layout Mode", "level.show_layout",
                  "Maximum visual cleanup", false);
        addToggle(clarity, "Hide Particles", "cosmetic.no_particles",
                  "Fewer draw calls, steadier FPS", false);
        addToggle(clarity, "No Pulse", "cosmetic.no_pulse",
                  "Disables object pulsing", false);
        addToggle(clarity, "No Glow", "cosmetic.no_glow",
                  "Removes the glow pass", false);
        addToggle(clarity, "No Shaders", "cosmetic.no_shaders",
                  "Disables shader effects", false);
        page.card(clarity);
    }

    auto* player = Card::create(w, "Player", "Style");
    if (player) {
        addToggle(player, "Solid Wave Trail", "cosmetic.solid_wave_trail",
                  "Solid instead of fading trail", false);
        addToggle(player, "No Wave Trail", "cosmetic.no_wave_trail",
                  "Removes the wave trail", false);
        addToggle(player, "Trail Always On", "cosmetic.trail_always_on",
                  "Keeps the trail visible", false);
        addToggle(player, "Hide Player", "cosmetic.hide_player",
                  "Makes the player invisible", false);
        addToggle(player, "Accurate Percentage", "cosmetic.accurate_percentage",
                  "Shows decimals in the percentage", false);
        page.card(player);
    }

    auto* fx = Card::create(w, "Effects", "Extra");
    if (fx) {
        addToggle(fx, "No Death Effect", "cosmetic.no_death_effect",
                  "Skips the death animation", false);
        addToggle(fx, "No Camera Zoom", "cosmetic.no_camera_zoom",
                  "No zoom on death", false);
        addToggle(fx, "No Shake", "cosmetic.no_shake",
                  "No screen shake", false);
        addToggle(fx, "No Orb Ring", "cosmetic.no_orb_ring",
                  "Removes the orb pulse ring", false);
        page.card(fx);
    }
}

void MobileShell::buildCreator(ShellPage& page) {
    float w = page.w;

    auto* editor = Card::create(w, "Editor Bypasses", "Creator");
    if (editor) {
        addToggle(editor, "Copy Hack", "creator.copy_hack",
                  "Copy online levels", false);
        addToggle(editor, "Verify Hack", "creator.verify_hack",
                  "Publish without verifying", false);
        addToggle(editor, "Level Edit", "creator.level_edit",
                  "Edit online levels", false);
        addToggle(editor, "Custom Object Bypass", "creator.custom_object_bypass",
                  "Lifts the object limit", false);
        addToggle(editor, "Default Song Bypass", "creator.default_song_bypass",
                  "Allows the default song", false);
        page.card(editor);
    }

    auto* workspace = Card::create(w, "Workspace", "Tools");
    if (workspace) {
        addToggle(workspace, "Smooth Editor Trail", "creator.smooth_editor_trail",
                  "Smoother trail in the editor", false);
        addToggle(workspace, "Free Scroll", "creator.free_scroll",
                  "Scroll past the canvas", false);
        addToggle(workspace, "Hide Grid", "creator.hide_grid",
                  "Hides the editor grid", false);
        addToggle(workspace, "Hide Editor UI", "creator.hide_ui",
                  "Hides the editor interface", false);
        addToggle(workspace, "Toolbox Bypass", "creator.toolbox_button_bypass",
                  "Unlocks the toolbox button", false);
        page.card(workspace);
    }
}

void MobileShell::buildBypass(ShellPage& page) {
    float w = page.w;

    auto* content = Card::create(w, "Client Unlocks", "Content");
    if (content) {
        addToggle(content, "Unlock Icons", "bypass.unlock_icons",
                  "Icons, trails and colours", false);
        addToggle(content, "Main Levels", "bypass.main_levels",
                  "Unlocks official levels", false);
        addToggle(content, "Music Unlocker", "bypass.music_unlocker",
                  "Unlocks custom song slots", false);
        addToggle(content, "Unlock Shops", "bypass.unlock_shops",
                  "Shops unlocked", false);
        addToggle(content, "Unlock Vaults", "bypass.unlock_vaults",
                  "Vaults unlocked", false);
        page.card(content);
    }

    auto* limits = Card::create(w, "Limits", "Restrictions");
    if (limits) {
        addToggle(limits, "Slider Limit", "bypass.slider_limit",
                  "Values past the scale", false);
        addToggle(limits, "Text Length", "bypass.text_length",
                  "Longer text than allowed", false);
        addToggle(limits, "Anti Kick", "bypass.anti_kick",
                  "Avoids automatic kicks", false);
        addToggle(limits, "Challenge Level", "bypass.challenge",
                  "Challenge bypass", false);
        addToggle(limits, "Keymaster", "bypass.keymaster",
                  "Keymaster bypass", false);
        page.card(limits);
    }
}

void MobileShell::buildInterface(ShellPage& page) {
    float w = page.w;

    auto* appearance = Card::create(w, "Appearance", "Live");
    if (appearance) {
        appearance->add(accentRow(appearance->bodyW()), 40.0f, 6.0f);
        appearance->add(intSliderRow(appearance->bodyW(), "Animation Speed",
            "home.anim_speed", 50, 1000, " ms", 250), 48.0f);
        page.card(appearance);
    }

    auto* fab = Card::create(w, "Floating Button", "Android");
    if (fab) {
        addToggle(fab, "Show Button", "home.floating_button",
                  "The round Axis button, drag it anywhere", false);
        addToggle(fab, "In Gameplay", "home.floating_button.show_in_level",
                  "Visible inside a level", false);
        addToggle(fab, "In Editor", "home.floating_button.show_in_editor",
                  "Visible inside the editor", false);
        addToggle(fab, "Allow Drag", "home.floating_button.allow_drag",
                  "Move the ball freely", false);
        page.card(fab);
    }

    auto* presets = Card::create(w, "Presets", "Quick");
    if (presets) {
        presets->add(actionRow(presets->bodyW(), {
            {"Profiles", [this]() { this->openOverlay(3); }},
            {"Theme", [this]() { this->openOverlay(2); }}
        }), 40.0f, 8.0f);
        presets->add(actionRow(presets->bodyW(), {
            {"Restore defaults", [this]() {
                setAccent({0.0f, 0.898f, 1.0f, 1.0f});
                applyInt("home.anim_speed", 250);
                afterChange();
                afterTheme();
                this->showToast("Theme restored", kSuccess);
            }}
        }), 40.0f);
        page.card(presets);
    }
}

void MobileShell::buildControls(ShellPage& page) {
    float w = page.w;

    auto* widgets = Card::create(w, "Widgets", "On screen");
    if (widgets) {
        addToggle(widgets, "StartPos Arrows", "level.startpos_switcher.classic_ui",
                  "Touch arrows in game", false);
        widgets->add(sliderRow(widgets->bodyW(), "Widget Scale",
            "level.startpos_switcher.ui_scale", 0.5f, 1.5f, 2, "x", 1.0f), 48.0f);
        addToggle(widgets, "Frame Stepper Button", "level.frame_stepper",
                  "Adds the +1 frame button", false);
        page.card(widgets);
    }

    auto* binds = Card::create(w, "Keybinds", "Axis");
    if (binds) {
        auto const& all = KeybindManager::get().getAllKeybinds();
        if (all.empty()) {
            binds->add(noteRow(binds->bodyW(),
                "No keybinds yet. Bind one below, then press a key."), 26.0f);
        } else {
            int shown = 0;
            for (auto const& [id, bound] : all) {
                if (shown >= 6) break;
                std::string label = bound.displayName.empty() ? id : bound.displayName;
                std::string keyText = KeybindManager::keyToString(bound.key);
                if (keyText.empty()) keyText = "None";

                auto* row = cocos2d::CCNode::create();
                row->setAnchorPoint({0.0f, 0.0f});
                row->setContentSize({binds->bodyW(), 38.0f});

                if (auto* nameLbl = lbl(label, FMed, 13.5f, kSoft, binds->bodyW() - 120.0f)) {
                    nameLbl->setAnchorPoint({0.0f, 0.5f});
                    nameLbl->setPosition({4.0f, 19.0f});
                    row->addChild(nameLbl, 1);
                }
                if (auto* keyLbl = lbl(keyText, FMonoBold, 12.0f, accentCol(), 90.0f)) {
                    keyLbl->setAnchorPoint({1.0f, 0.5f});
                    keyLbl->setPosition({binds->bodyW() - 8.0f, 19.0f});
                    row->addChild(keyLbl, 1);
                }
                std::string bindId = id;
                auto* menu = CCMenu::create();
                if (menu) {
                    menu->setAnchorPoint({0.0f, 0.0f});
                    menu->setContentSize({binds->bodyW(), 38.0f});
                    auto* hit = cocos2d::CCNode::create();
                    hit->setContentSize({binds->bodyW(), 38.0f});
                    auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, bindId](CCObject*) {
                        KeybindManager::get().removeKeybind(bindId);
                        this->showToast("Keybind cleared", kWarning);
                        this->rebuildContent(false, true);
                    });
                    if (item) {
                        item->m_scaleMultiplier = 1.0f;
                        item->setAnchorPoint({0.0f, 0.0f});
                        item->setPosition({0.0f, 0.0f});
                        menu->addChild(item);
                    }
                    row->addChild(menu, 3);
                }
                binds->add(row, 38.0f, 0.0f);
                ++shown;
            }
        }

        binds->add(actionRow(binds->bodyW(), {
            {"Bind Noclip", [this]() {
                auto& kb = KeybindManager::get();
                kb.setBindMode(axis::core::BindMode::SetHack);
                kb.handleHackClick("level.noclip", "Noclip");
                this->showToast("Press a key on a connected keyboard", kWarning);
            }},
            {"Bind HUD", [this]() {
                auto& kb = KeybindManager::get();
                kb.setBindMode(axis::core::BindMode::SetHack);
                kb.handleHackClick("status.hide", "Hide HUD");
                this->showToast("Press a key on a connected keyboard", kWarning);
            }}
        }), 40.0f, 10.0f);
        binds->add(noteRow(binds->bodyW(),
            "Tap a row to remove its key. Android needs a Bluetooth or USB keyboard."), 30.0f);
        page.card(binds);
    }

    auto* hud = Card::create(w, "HUD", "Labels");
    if (hud) {
        addToggle(hud, "Hide All Labels", "status.hide",
                  "Hides every HUD element", false);
        addToggle(hud, "FPS Counter", "status.fps", nullptr, false);
        addToggle(hud, "CPS Counter", "status.cps", nullptr, false);
        addToggle(hud, "Best Run", "status.best_run", nullptr, false);
        addToggle(hud, "Noclip Accuracy", "status.noclip_accuracy", nullptr, false);
        addToggle(hud, "Macro Status", "status.replay_state", nullptr, false);
        page.card(hud);
    }
}
// ============================================================================
// Overlays (search / theme / profiles / active modules)
// ============================================================================
namespace {

void placeColumn(CCNode* body, Column* col) {
    if (!body || !col) return;
    float bodyH = std::max(body->getContentSize().height, col->getContentSize().height);
    body->setContentSize({col->width(), bodyH});
    col->setAnchorPoint({0.5f, 1.0f});
    col->setPosition({col->width() * 0.5f, bodyH});
    body->addChild(col);
}

} // anonymous namespace

void MobileShell::showToast(std::string const& text, cocos2d::ccColor3B col) {
    if (!m_root) return;
    if (m_toast) {
        m_toast->removeFromParent();
        m_toast = nullptr;
    }

    auto* toast = cocos2d::CCNode::create();
    if (!toast) return;
    toast->setAnchorPoint({0.0f, 0.0f});

    auto* label = lbl(text, FMed, 12.5f, kText, 460.0f);
    float textW = label ? label->getContentSize().width * label->getScaleX() : 120.0f;
    float boxW = textW + 44.0f;
    float boxH = 32.0f;

    toast->setContentSize({boxW, boxH});
    if (auto* bg = roundBox(boxW, boxH, 16.0f, blend(kCard, col, 0.18f), 245)) {
        bg->setPosition({0.0f, 0.0f});
        toast->addChild(bg, 0);
    }
    if (auto* dot = disc(8.0f, col)) {
        dot->setPosition({14.0f, 12.0f});
        toast->addChild(dot, 1);
    }
    if (label) {
        label->setAnchorPoint({0.0f, 0.5f});
        label->setPosition({28.0f, boxH * 0.5f});
        toast->addChild(label, 1);
    }

    toast->setPosition({(kDesignW - boxW) * 0.5f, 40.0f});
    toast->setScale(0.92f);
    m_root->addChild(toast, 80);
    m_toast = toast;

    // CCNode is not an RGBA protocol: the toast pops in and lifts away instead.
    float a = animScale();
    toast->runAction(cocos2d::CCEaseBackOut::create(
        cocos2d::CCScaleTo::create(0.16f * a, 1.0f)));
    toast->runAction(cocos2d::CCSequence::create(
        cocos2d::CCDelayTime::create(1.1f * a),
        cocos2d::CCEaseIn::create(
            cocos2d::CCMoveBy::create(0.16f * a, {0.0f, 10.0f}), 1.6f),
        cocos2d::CCCallFuncN::create(this, callfuncN_selector(MobileShell::toastFinished)),
        nullptr));
}

void MobileShell::toastFinished(cocos2d::CCNode* sender) {
    if (!sender) return;
    if (m_toast == sender) m_toast = nullptr;
    sender->removeFromParent();
}

void MobileShell::closeOverlay() {
    m_overlayKind = 0;
    bool refreshPage = m_contentDirty && !m_closing;
    m_contentDirty = false;
    if (auto input = m_searchInput.lock()) {
        input->unfocus();
        input->setCallback(nullptr);
        input->setEnterCallback(nullptr);
    }
    m_searchInput = {};
    m_searchScroll = {};
    if (m_overlay) {
        auto* overlay = m_overlay;
        m_overlay = nullptr;
        disableSubtree(overlay);
        overlay->setVisible(false);
        geode::WeakRef<cocos2d::CCNode> ref(overlay);
        geode::Loader::get()->queueInMainThread([ref]() {
            if (auto node = ref.lock()) node->removeFromParent();
        });
    }
    if (refreshPage) rebuildContent(false, true);
}

void MobileShell::openOverlay(int kind) {
    closeOverlay();
    m_overlayKind = kind;

    m_overlay = cocos2d::CCNode::create();
    if (!m_overlay) return;
    m_overlay->setAnchorPoint({0.0f, 0.0f});
    m_overlay->setContentSize({kDesignW, kDesignH});
    m_overlay->setPosition({0.0f, 0.0f});
    m_root->addChild(m_overlay, 60);

    auto* dim = cocos2d::CCLayerColor::create({3, 3, 5, 190}, kDesignW, kDesignH);
    if (dim) {
        dim->setAnchorPoint({0.0f, 0.0f});
        dim->setPosition({0.0f, 0.0f});
        m_overlay->addChild(dim, 0);
    }

    auto* dimMenu = CCMenu::create();
    if (dimMenu) {
        dimMenu->setAnchorPoint({0.0f, 0.0f});
        dimMenu->setPosition({0.0f, 0.0f});
        dimMenu->setContentSize({kDesignW, kDesignH});
        m_overlay->addChild(dimMenu, 1);
    }

    float panelW = std::min(620.0f, kDesignW - 40.0f);
    float panelH = std::min(376.0f, kDesignH - 40.0f);
    float panelX = (kDesignW - panelW) * 0.5f;
    float panelY = (kDesignH - panelH) * 0.5f;

    auto* panel = roundBox(panelW, panelH, 16.0f, kSheet, 255);
    if (!panel) return;
    panel->setPosition({panelX, panelY});
    m_overlay->addChild(panel, 2);

    auto addDismissZone = [&](float zx, float zy, float zw, float zh) {
        if (zw <= 0.5f || zh <= 0.5f || !dimMenu) return;
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({zw, zh});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
            this->closeOverlay();
        });
        if (!item) return;
        item->m_scaleMultiplier = 1.0f;
        item->setAnchorPoint({0.0f, 0.0f});
        item->setPosition({zx, zy});
        dimMenu->addChild(item);
    };
    addDismissZone(0.0f, 0.0f, kDesignW, panelY);
    addDismissZone(0.0f, panelY + panelH, kDesignW, kDesignH - panelY - panelH);
    addDismissZone(0.0f, panelY, panelX, panelH);
    addDismissZone(panelX + panelW, panelY, kDesignW - panelX - panelW, panelH);

    char const* title = kind == 1 ? "Search" : kind == 2 ? "Theme" : kind == 3 ? "Profiles" : "Active Modules";
    char const* hint = kind == 1 ? "Tap a row to toggle, arrow to jump to its page"
                   : kind == 2 ? "Applies live to the whole menu"
                   : kind == 3 ? "Replaces the current module set"
                   : "Everything currently enabled";

    if (auto* titleLbl = lbl(title, FSemi, 19.0f, kText, panelW - 90.0f)) {
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        titleLbl->setPosition({kCardPad + 2.0f, panelH - 28.0f});
        panel->addChild(titleLbl, 3);
    }
    if (auto* hintLbl = lbl(hint, FReg, 11.5f, kMuted, panelW - 110.0f)) {
        hintLbl->setAnchorPoint({0.0f, 0.5f});
        hintLbl->setPosition({kCardPad + 2.0f, panelH - 46.0f});
        panel->addChild(hintLbl, 3);
    }

    auto* closeMenu = CCMenu::create();
    if (closeMenu) {
        closeMenu->setAnchorPoint({0.0f, 0.0f});
        closeMenu->setPosition({0.0f, 0.0f});
        closeMenu->setContentSize({panelW, panelH});
        auto* closeBox = roundBox(28.0f, 28.0f, 14.0f, {30, 32, 42});
        if (closeBox) {
            if (auto* x = icon("axis_ic_x.png", 12.0f, kSoft)) {
                x->setPosition({14.0f, 14.0f});
                closeBox->addChild(x, 1);
            }
            auto* item = CCMenuItemExt::createSpriteExtra(closeBox, [this](CCObject*) {
                this->closeOverlay();
            });
            if (item) {
                item->m_scaleMultiplier = 0.94f;
                item->setAnchorPoint({0.0f, 0.0f});
                item->setPosition({panelW - kCardPad - 28.0f, panelH - 44.0f});
                closeMenu->addChild(item);
            }
        }
        panel->addChild(closeMenu, 4);
    }

    hairline(panel, kCardPad, panelH - 60.0f, panelW - kCardPad * 2.0f, 24);

    bool search = (kind == 1);
    float bodyTop = search ? 108.0f : 78.0f;
    float bodyW = panelW - kCardPad * 2.0f;
    float bodyH = std::max(40.0f, panelH - bodyTop - 14.0f);

    if (search) {
        auto* input = TextInput::create(bodyW - 4.0f, "Search modules...");
        if (input) {
            input->setPosition({panelW * 0.5f, panelH - 80.0f});
            input->setString(m_query);
            panel->addChild(input, 3);
            m_searchInput = geode::WeakRef<TextInput>(input);
            input->setCallback([this](std::string const& text) {
                m_query = text;
                this->refreshSearch();
            });
        }
    }

    auto* scroll = ScrollLayer::create({bodyW, bodyH});
    if (!scroll) return;
    scroll->setAnchorPoint({0.0f, 0.0f});
    scroll->setStealingTouches(true);
    scroll->setCancelTouchLimit(8.0f);
    scroll->setPosition({kCardPad, 14.0f});
    panel->addChild(scroll, 2);

    if (search) {
        m_searchScroll = geode::WeakRef<ScrollLayer>(scroll);
        fillSearch(scroll->m_contentLayer, bodyW);
    } else if (kind == 2) {
        fillTheme(scroll->m_contentLayer, bodyW);
    } else if (kind == 3) {
        fillProfiles(scroll->m_contentLayer, bodyW);
    } else {
        fillActive(scroll->m_contentLayer, bodyW);
    }
    scroll->scrollToTop();
}

void MobileShell::refreshSearch() {
    auto scroll = m_searchScroll.lock();
    if (!scroll) return;
    auto* body = scroll->m_contentLayer;
    if (!body) return;
    body->setContentSize(scroll->getContentSize());
    fillSearch(body, scroll->getContentSize().width);
    scroll->scrollToTop();
}

void MobileShell::fillSearch(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 2.0f);
    if (!col) return;

    int shown = 0;
    for (auto const& entry : catalog()) {
        if (shown >= 18) break;
        std::string hay = fmt::format("{} {} {}", entry.label, entry.desc, entry.key);
        if (!fuzzyMatch(m_query, hay)) continue;

        auto* row = cocos2d::CCNode::create();
        row->setAnchorPoint({0.0f, 0.0f});
        row->setContentSize({w, 44.0f});

        if (auto* nameLbl = lbl(entry.label, FMed, 13.5f, kText, w - 90.0f)) {
            nameLbl->setAnchorPoint({0.0f, 1.0f});
            nameLbl->setPosition({10.0f, 40.0f});
            row->addChild(nameLbl, 1);
        }
        if (auto* descLbl = lbl(entry.desc, FReg, 11.5f, kDim, w - 96.0f)) {
            descLbl->setAnchorPoint({0.0f, 1.0f});
            descLbl->setPosition({10.0f, 22.0f});
            row->addChild(descLbl, 1);
        }

        auto* sw = ToggleSwitch::create();
        if (sw) {
            sw->setPosition({w - kSwW - 34.0f, 9.5f});
            sw->setOn(Config::get().getBool(entry.key, false), false);
            row->addChild(sw, 2);
        }

        auto* menu = CCMenu::create();
        if (!menu) continue;
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setPosition({0.0f, 0.0f});
        menu->setContentSize({w, 44.0f});
        row->addChild(menu, 3);

        std::string key = entry.key;
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({w - 78.0f, 44.0f});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, key, sw](CCObject*) {
            bool nv = !Config::get().getBool(key, false);
            applyBool(key, nv);
            if (sw) sw->setOn(nv, true);
            this->m_contentDirty = true;
            afterChange();
        });
        if (item) {
            item->m_scaleMultiplier = 1.0f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            menu->addChild(item);
        }

        int section = entry.section;
        auto* jump = cocos2d::CCNode::create();
        jump->setContentSize({34.0f, 44.0f});
        if (auto* arrow = icon("axis_ic_chevron_right.png", 12.0f, kDim)) {
            arrow->setPosition({17.0f, 22.0f});
            jump->addChild(arrow, 2);
        }
        auto* jumpItem = CCMenuItemExt::createSpriteExtra(jump, [this, section](CCObject*) {
            this->closeOverlay();
            this->selectSection(section);
        });
        if (jumpItem) {
            jumpItem->m_scaleMultiplier = 1.0f;
            jumpItem->setAnchorPoint({0.0f, 0.0f});
            jumpItem->setPosition({w - 40.0f, 0.0f});
            menu->addChild(jumpItem);
        }

        hairline(row, 10.0f, 0.0f, w - 20.0f, 10);
        col->add(row, 44.0f, 2.0f);
        ++shown;
    }

    if (shown == 0) {
        col->add(noteRow(w, "No modules match that search.", 28.0f), 28.0f);
    }

    col->finalize();
    placeColumn(body, col);
}

void MobileShell::fillTheme(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 8.0f);
    if (!col) return;

    col->add(accentRow(w), 40.0f);
    col->add(intSliderRow(w, "Animation Speed", "home.anim_speed",
        50, 1000, " ms", 250), 48.0f);
    col->add(actionRow(w, {
        {"Restore defaults", [this]() {
            setAccent({0.0f, 0.898f, 1.0f, 1.0f});
            applyInt("home.anim_speed", 250);
            this->showToast("Theme restored", kSuccess);
            this->refreshChrome();
        }}
    }), 40.0f);

    col->finalize();
    placeColumn(body, col);
}

void MobileShell::applyProfile(int idx) {
    applyBool("cheat_safety.safe_mode", true);
    applyBool("level.noclip", false);
    applyBool("level.show_hitboxes", false);
    applyBool("level.show_layout", false);
    applyBool("level.frame_stepper", false);
    applyBool("display.physics_tps", false);
    applyBool("speedhack.enabled", false);

    switch (idx) {
        case 0:
            applyBool("level.cbf", true);
            applyBool("level.startpos_switcher", true);
            break;
        case 1:
            applyBool("level.show_hitboxes", true);
            applyBool("level.show_hitboxes_on_death", true);
            applyBool("level.practice_music", true);
            applyBool("level.startpos_switcher", true);
            applyBool("level.startpos_switcher.classic_ui", true);
            applyBool("speedhack.enabled", true);
            applyFloat("speedhack.speed", 0.75f);
            break;
        case 2:
            applyBool("cosmetic.solid_wave_trail", true);
            applyBool("replay.block_inputs", true);
            break;
        case 3:
            applyBool("creator.copy_hack", true);
            applyBool("creator.custom_object_bypass", true);
            applyBool("creator.smooth_editor_trail", true);
            applyBool("creator.free_scroll", true);
            applyBool("cheat_safety.safe_mode", false);
            break;
        default:
            break;
    }

    Config::get().markDirty();
    MobileUI::get().refreshFloatingButton();
    closeOverlay();
    refreshChrome();
    showToast("Profile applied", kSuccess);
}

void MobileShell::fillProfiles(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 8.0f);
    if (!col) return;

    struct Profile { char const* name; char const* desc; };
    static Profile const profiles[] = {
        {"Legit / Safe",   "Safe Mode, CBS and StartPos - nothing flagged"},
        {"Practice",       "Hitbox on death, practice music, 0.75x speed"},
        {"Bot / Showcase", "Block inputs, solid wave trail, visible ball"},
        {"Creator",        "Copy hack, object bypass, smooth editor trail"}
    };

    for (int i = 0; i < 4; ++i) {
        auto* row = cocos2d::CCNode::create();
        row->setAnchorPoint({0.0f, 0.0f});
        row->setContentSize({w, 58.0f});

        if (auto* bg = roundBox(w, 56.0f, 12.0f, kCard)) {
            bg->setPosition({0.0f, 0.0f});
            row->addChild(bg, 0);
        }
        if (auto* nameLbl = lbl(profiles[i].name, FSemi, 14.0f, kText, w - 60.0f)) {
            nameLbl->setAnchorPoint({0.0f, 1.0f});
            nameLbl->setPosition({14.0f, 52.0f});
            row->addChild(nameLbl, 1);
        }
        if (auto* descLbl = lbl(profiles[i].desc, FReg, 11.5f, kDim, w - 60.0f)) {
            descLbl->setAnchorPoint({0.0f, 1.0f});
            descLbl->setPosition({14.0f, 32.0f});
            row->addChild(descLbl, 1);
        }
        if (auto* arrow = icon("axis_ic_chevron_right.png", 12.0f, kDim)) {
            arrow->setPosition({w - 22.0f, 28.0f});
            row->addChild(arrow, 2);
        }

        auto* menu = CCMenu::create();
        if (menu) {
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setPosition({0.0f, 0.0f});
            menu->setContentSize({w, 56.0f});
            auto* hit = cocos2d::CCNode::create();
            hit->setContentSize({w, 56.0f});
            auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, i](CCObject*) {
                this->applyProfile(i);
            });
            if (item) {
                item->m_scaleMultiplier = 0.98f;
                item->setAnchorPoint({0.0f, 0.0f});
                item->setPosition({0.0f, 0.0f});
                menu->addChild(item);
            }
            row->addChild(menu, 3);
        }

        col->add(row, 58.0f, 8.0f);
    }

    col->finalize();
    placeColumn(body, col);
}

void MobileShell::fillActive(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 6.0f);
    if (!col) return;

    // Safe Mode stays pinned at the top: it is the one switch people look for.
    auto* safeRow = cocos2d::CCNode::create();
    safeRow->setAnchorPoint({0.0f, 0.0f});
    safeRow->setContentSize({w, 46.0f});

    if (auto* bg = roundBox(w, 44.0f, 12.0f, blend(kCard, kWarning, 0.12f))) {
        bg->setPosition({0.0f, 0.0f});
        safeRow->addChild(bg, 0);
    }
    if (auto* safeLbl = lbl("Safe Mode", FMed, 14.5f, kText)) {
        safeLbl->setAnchorPoint({0.0f, 0.5f});
        safeLbl->setPosition({14.0f, 22.0f});
        safeRow->addChild(safeLbl, 1);
    }
    auto* safeSw = ToggleSwitch::create();
    if (safeSw) {
        safeSw->setPosition({w - kSwW - 14.0f, 9.5f});
        safeSw->setOn(Config::get().getBool("cheat_safety.safe_mode", false), false);
        safeRow->addChild(safeSw, 2);
    }
    auto* safeMenu = CCMenu::create();
    if (safeMenu) {
        safeMenu->setAnchorPoint({0.0f, 0.0f});
        safeMenu->setPosition({0.0f, 0.0f});
        safeMenu->setContentSize({w, 44.0f});
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({w - 70.0f, 44.0f});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, safeSw](CCObject*) {
            bool nv = !Config::get().getBool("cheat_safety.safe_mode", false);
            applyBool("cheat_safety.safe_mode", nv);
            if (safeSw) safeSw->setOn(nv, true);
            this->m_contentDirty = true;
            afterChange();
        });
        if (item) {
            item->m_scaleMultiplier = 1.0f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            safeMenu->addChild(item);
        }
        safeRow->addChild(safeMenu, 3);
    }
    col->add(safeRow, 46.0f, 8.0f);

    auto active = Config::get().getActiveCheatNames();
    if (active.empty()) {
        auto* empty = cocos2d::CCNode::create();
        empty->setAnchorPoint({0.0f, 0.0f});
        empty->setContentSize({w, 44.0f});
        if (auto* bg = roundBox(w, 44.0f, 12.0f, blend(kCard, kSuccess, 0.12f))) {
            bg->setPosition({0.0f, 0.0f});
            empty->addChild(bg, 0);
        }
        if (auto* label = lbl("Nothing active - the mod is idle", FReg, 12.5f, kSuccess, w - 24.0f)) {
            label->setAnchorPoint({0.5f, 0.5f});
            label->setPosition({w * 0.5f, 22.0f});
            empty->addChild(label, 1);
        }
        col->add(empty, 44.0f, 6.0f);
    } else {
        int shown = 0;
        for (auto const& name : active) {
            if (shown >= 14) break;
            auto* row = cocos2d::CCNode::create();
            row->setAnchorPoint({0.0f, 0.0f});
            row->setContentSize({w, 34.0f});

            if (auto* bg = roundBox(w, 34.0f, 9.0f, kCard)) {
                bg->setPosition({0.0f, 0.0f});
                row->addChild(bg, 0);
            }
            if (auto* dot = disc(8.0f, kSuccess)) {
                dot->setPosition({12.0f, 13.0f});
                row->addChild(dot, 1);
            }
            if (auto* label = lbl(name, FMed, 12.5f, kText, w - 40.0f)) {
                label->setAnchorPoint({0.0f, 0.5f});
                label->setPosition({26.0f, 17.0f});
                row->addChild(label, 1);
            }

            col->add(row, 34.0f, 4.0f);
            ++shown;
        }
        if (active.size() > 14) {
            col->add(noteRow(w, fmt::format("+{} more", active.size() - 14), 22.0f), 22.0f);
        }
    }

    col->add(actionRow(w, {
        {"Disable all", [this]() {
            Config::get().disableAllFlaggedCheats();
            Config::get().markDirty();
            this->m_contentDirty = true;
            afterChange();
            this->showToast("Flagged modules disabled", kSuccess);
            this->openOverlay(4);
        }}
    }), 40.0f, 10.0f);

    col->finalize();
    placeColumn(body, col);
}

// ============================================================================
// Lifecycle
// ============================================================================
void MobileShell::closeNow() {
    if (m_closing) return;
    m_closing = true;
    s_afterChange = nullptr;
    s_afterTheme = nullptr;
    closeOverlay();
    Config::get().flushSave(true);
    if (s_shell == this) s_shell = nullptr;
    disableSubtree(this);
    this->setVisible(false);
    geode::WeakRef<MobileShell> self(this);
    geode::Loader::get()->queueInMainThread([self]() {
        if (auto pop = self.lock()) pop->onClose(nullptr);
    });
}

void MobileShell::onClose(CCObject* sender) {
    if (m_closed) return;
    m_closed = true;
    m_closing = true;
    s_afterChange = nullptr;
    s_afterTheme = nullptr;
    closeOverlay();
    disableSubtree(this);
    Config::get().flushSave(true);
    if (s_shell == this) s_shell = nullptr;
    Popup::onClose(sender);
}

} // namespace axis::ui

// ============================================================================
// Public lifecycle API
// ============================================================================
namespace axis::ui {

void openMobileShell() {
    if (s_shell) return;
    if (auto* shell = MobileShell::create()) {
        shell->show();
    }
}

void closeMobileShell() {
    if (s_shell) s_shell->closeNow();
}

bool isMobileShellOpen() {
    return s_shell != nullptr;
}

cocos2d::CCNode* mobileShellNode() {
    return static_cast<cocos2d::CCNode*>(s_shell);
}

} // namespace axis::ui
