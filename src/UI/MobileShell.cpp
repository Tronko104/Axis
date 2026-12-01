// ============================================================================
// Axis Mobile — Android shell
// ----------------------------------------------------------------------------
// Rebuilt from scratch around one idea: a phone menu that reads like a modern
// app, not like a debug panel.
//
//   +--------------------------------------------------------------+
//   | rail |  section title / subtitle        [search] [close]     |
//   |  ..  +------------------------------------------------------+
//   |  ..  |  card: Quick Access  ............................... |
//   |  ..  |   Noclip            [====]                          |
//   |  ..  |   Speed             [==========]  1.35x             |
//   |  ..  |  card: ...                                           |
//   |  ..  +------------------------------------------------------+
//   |  ..  |  LIVE  FPS 60  CPS 4                    ACTIVE 3     |
//   +--------------------------------------------------------------+
//
// Layout rules that keep it comfortable on a small landscape phone:
//   * one full-width column, never two cramped columns side by side;
//   * every row is at least 26 px tall with a 26x14 switch on the right;
//   * cards group related modules, so a page is scanned in three or four
//     blocks instead of a wall of switches;
//   * the left rail is icon + caption only, so the content keeps ~88% of the
//     screen width.
//
// Everything outside the shell (floating ball, macro studio, rich option
// popups, frame stepper overlay) still lives in MobileUI.cpp.
// ============================================================================

#include "MobileShell.hpp"
#include "MobileUI.hpp"
#include "../Core/Config.hpp"
#include "../Hacks/Hacks.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/ui/TextInput.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::ui {

// ============================================================================
// Design tokens
// ============================================================================
namespace {

constexpr float kRailW = 40.0f;   // icon rail
constexpr float kTopH = 30.0f;    // title bar
constexpr float kFootH = 18.0f;   // live status bar
constexpr float kGap = 8.0f;      // rail -> content

cocos2d::ccColor3B const kStage   {4, 4, 6};
cocos2d::ccColor3B const kPanel   {9, 9, 12};
cocos2d::ccColor3B const kRail    {14, 14, 18};
cocos2d::ccColor3B const kCard    {19, 19, 24};
cocos2d::ccColor3B const kSheet   {13, 13, 17};
cocos2d::ccColor3B const kTrack   {38, 38, 48};
cocos2d::ccColor3B const kBorder  {38, 38, 46};
cocos2d::ccColor3B const kText    {236, 236, 242};
cocos2d::ccColor3B const kSoft    {178, 178, 190};
cocos2d::ccColor3B const kDim     {124, 124, 136};
cocos2d::ccColor3B const kMuted   {92, 92, 104};
cocos2d::ccColor3B const kSuccess {52, 211, 153};
cocos2d::ccColor3B const kDanger  {255, 69, 96};
cocos2d::ccColor3B const kWarning {250, 176, 5};

// ============================================================================
// Small helpers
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

// Config semantics: 1 = prototype speed, larger = slower.
float animScale() {
    float speed = std::clamp(Config::get().getFloat("home.anim_speed", 1.0f), 0.25f, 2.0f);
    return 1.0f / speed;
}

GLubyte panelAlpha() {
    float op = std::clamp(Config::get().getFloat("interface.panel_opacity", 0.98f), 0.70f, 1.0f);
    return static_cast<GLubyte>(op * 255.0f);
}

cocos2d::CCSprite* makeIcon(std::string const& path, float size, cocos2d::ccColor3B col = {255, 255, 255}) {
    if (path.empty()) return nullptr;
    auto* spr = cocos2d::CCSprite::create(path.c_str());
    if (!spr) return nullptr;
    auto sz = spr->getContentSize();
    float maxDim = std::max(sz.width, sz.height);
    if (maxDim > 0.01f) spr->setScale(size / maxDim);
    spr->setColor(col);
    return spr;
}

NineSlice* makeBox(float w, float h, cocos2d::ccColor3B col, GLubyte opacity = 255) {
    auto* box = NineSlice::create("square02b_001.png");
    box->setContentSize({std::max(2.0f, w), std::max(2.0f, h)});
    box->setColor(col);
    box->setOpacity(opacity);
    return box;
}

CCLabelBMFont* makeLbl(std::string const& text, float scale, cocos2d::ccColor3B col,
                       float maxWidth = 0.0f, char const* font = "bigFont.fnt") {
    auto* lbl = CCLabelBMFont::create(text.c_str(), font);
    if (maxWidth > 4.0f) {
        lbl->limitLabelWidth(maxWidth, scale, std::min(scale, 0.12f));
    } else {
        lbl->setScale(scale);
    }
    lbl->setColor(col);
    return lbl;
}

void addLine(CCNode* parent, float x, float y, float w, cocos2d::ccColor4B col) {
    if (!parent || w < 1.0f) return;
    auto* line = cocos2d::CCLayerColor::create(col, w, 1.0f);
    line->setAnchorPoint({0.0f, 0.0f});
    line->setPosition({x, y});
    parent->addChild(line, 1);
}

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

// Rows mutate config from free functions, so the shell registers here what has
// to be refreshed after a change (rail + status bar, never a full rebuild).
std::function<void()> s_afterChange;

void afterChange() {
    if (s_afterChange) s_afterChange();
}

// Accent changes repaint every widget, so they get their own hook.
std::function<void()> s_afterTheme;

void afterTheme() {
    if (s_afterTheme) s_afterTheme();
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
// Switch — 26 x 14, spring feel on the knob
// ============================================================================
class Switch : public cocos2d::CCNode {
public:
    static Switch* create() {
        auto* ret = new Switch();
        if (ret && ret->initSwitch()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void setOn(bool on, bool animated) {
        m_on = on;
        if (!m_track || !m_knob) return;
        m_track->setColor(on ? accentCol() : kTrack);
        m_track->setOpacity(on ? 240 : 255);
        cocos2d::CCPoint target{on ? 19.0f : 7.0f, 7.0f};
        m_knob->stopAllActions();
        if (animated) {
            m_knob->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCMoveTo::create(0.13f * animScale(), target)));
        } else {
            m_knob->setPosition(target);
        }
    }

    bool isOn() const { return m_on; }

protected:
    NineSlice* m_track = nullptr;
    NineSlice* m_knob = nullptr;
    bool m_on = false;

    bool initSwitch() {
        if (!cocos2d::CCNode::init()) return false;
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({26.0f, 14.0f});

        m_track = makeBox(26.0f, 14.0f, kTrack);
        m_track->setPosition({13.0f, 7.0f});
        this->addChild(m_track, 1);

        m_knob = makeBox(10.0f, 10.0f, {255, 255, 255});
        this->addChild(m_knob, 2);

        setOn(false, false);
        return true;
    }
};

// ============================================================================
// Slider — 18 px tall hit area, 6 px track, round knob
// ============================================================================
class Slider : public cocos2d::CCLayer {
public:
    static Slider* create(float width, float minV, float maxV, float value,
                          std::function<void(float)> onChange) {
        auto* ret = new Slider();
        if (ret && ret->initSlider(width, minV, maxV, value, std::move(onChange))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float getValue() const { return m_min + (m_max - m_min) * m_t; }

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
    bool m_drag = false;
    NineSlice* m_fill = nullptr;
    NineSlice* m_knob = nullptr;
    std::function<void(float)> m_onChange;

    bool initSlider(float width, float minV, float maxV, float value,
                    std::function<void(float)> onChange) {
        if (!cocos2d::CCLayer::init()) return false;
        m_w = std::max(40.0f, width);
        m_min = minV;
        m_max = maxV;
        m_onChange = std::move(onChange);

        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, 18.0f});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-129);

        auto* track = makeBox(m_w, 6.0f, kTrack);
        track->setPosition({m_w * 0.5f, 9.0f});
        this->addChild(track, 1);

        m_fill = makeBox(m_w, 6.0f, accentCol());
        m_fill->setAnchorPoint({0.0f, 0.5f});
        m_fill->setPosition({0.0f, 9.0f});
        this->addChild(m_fill, 2);

        m_knob = makeBox(13.0f, 13.0f, accentCol());
        this->addChild(m_knob, 3);
        auto* core = makeBox(7.0f, 7.0f, {255, 255, 255});
        m_knob->addChildAtPosition(core, Anchor::Center);

        this->setValue(value);
        return true;
    }

    void refresh() {
        if (!m_fill || !m_knob) return;
        float x = m_w * m_t;
        m_fill->setContentSize({std::max(2.0f, x), 6.0f});
        m_fill->setColor(accentCol());
        m_knob->setPosition({x, 9.0f});
    }

    void updateFrom(float localX) {
        m_t = std::clamp(localX / m_w, 0.0f, 1.0f);
        refresh();
        if (m_onChange) m_onChange(getValue());
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch || !this->isVisible() || !this->isTouchEnabled()) return false;
        cocos2d::CCPoint local = this->convertToNodeSpace(touch->getLocation());
        if (local.x < -10.0f || local.x > m_w + 10.0f || local.y < -6.0f || local.y > 24.0f) {
            return false;
        }
        m_drag = true;
        updateFrom(local.x);
        return true;
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag || !touch) return;
        updateFrom(this->convertToNodeSpace(touch->getLocation()).x);
    }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag || !touch) {
            m_drag = false;
            return;
        }
        m_drag = false;
        updateFrom(this->convertToNodeSpace(touch->getLocation()).x);
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        m_drag = false;
    }
};

// ============================================================================
// Column — bottom-up stack, the only layout primitive the pages need
// ============================================================================
class Column : public cocos2d::CCNode {
public:
    static Column* create(float width, float gap = 6.0f) {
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
        if (node->getContentSize().height <= 0.5f) node->setContentSize({m_w, h});
        node->setPosition({0.0f, m_cursor});
        this->addChild(node);
        float useGap = gap >= 0.0f ? gap : m_gap;
        m_cursor += h + useGap;
        m_lastGap = useGap;
        return this;
    }

    void finalize() {
        this->setContentSize({m_w, std::max(0.0f, m_cursor - m_lastGap)});
    }

    float width() const { return m_w; }

protected:
    float m_w = 100.0f;
    float m_gap = 6.0f;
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
// Card — titled group of rows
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

    Card* add(CCNode* node, float height, float gap = 2.0f) {
        if (!node) return this;
        float h = height > 0.0f ? height : node->getContentSize().height;
        node->setAnchorPoint({0.0f, 0.0f});
        if (node->getContentSize().height <= 0.5f) node->setContentSize({m_bodyW, h});
        node->setPosition({0.0f, m_cursor});
        m_host->addChild(node);
        m_cursor += h + gap;
        m_lastGap = gap;
        return this;
    }

    void build() {
        constexpr float padX = 10.0f;
        constexpr float padY = 8.0f;
        constexpr float headH = 16.0f;

        float bodyH = std::max(0.0f, m_cursor - m_lastGap);
        float total = padY + headH + bodyH + padY;
        this->setContentSize({m_w, total});

        auto* bg = makeBox(m_w, total, kCard);
        bg->setPosition({m_w * 0.5f, total * 0.5f});
        this->addChild(bg, 0);

        m_host->setContentSize({m_bodyW, bodyH});
        m_host->setPosition({padX, padY});

        float headY = total - padY - headH * 0.5f;
        if (m_title) m_title->setPosition({padX, headY});
        if (m_badgeBox) m_badgeBox->setPosition({m_w - padX - m_badgeW * 0.5f, headY});
        addLine(this, padX, total - padY - headH, m_w - padX * 2.0f, {255, 255, 255, 16});
    }

protected:
    float m_w = 100.0f;
    float m_bodyW = 100.0f;
    float m_cursor = 0.0f;
    float m_lastGap = 0.0f;
    float m_badgeW = 0.0f;
    NineSlice* m_badgeBox = nullptr;
    CCLabelBMFont* m_title = nullptr;
    CCNode* m_host = nullptr;

    bool initCard(float width, std::string const& title, std::string const& badge) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(80.0f, width);
        m_bodyW = m_w - 20.0f;

        m_title = makeLbl(title, 0.34f, kText, m_w - 70.0f);
        m_title->setAnchorPoint({0.0f, 0.5f});
        this->addChild(m_title, 2);

        if (!badge.empty()) {
            auto* badgeLbl = makeLbl(badge, 0.24f, kDim);
            m_badgeW = std::max(18.0f, badgeLbl->getScaledContentSize().width + 10.0f);
            m_badgeBox = makeBox(m_badgeW, 11.0f, {255, 255, 255}, 20);
            this->addChild(m_badgeBox, 2);
            m_badgeBox->addChildAtPosition(badgeLbl, Anchor::Center);
        }

        m_host = CCNode::create();
        m_host->setAnchorPoint({0.0f, 0.0f});
        this->addChild(m_host, 1);
        return true;
    }
};

// ============================================================================
// Chips — compact quick-access pills that wrap
// ============================================================================
class Chips : public cocos2d::CCNode {
public:
    struct Chip {
        std::string label;
        std::string key;
        std::function<std::string()> meta;
    };

    static Chips* create(float width, std::vector<Chip> chips) {
        auto* ret = new Chips();
        if (ret && ret->initChips(width, std::move(chips))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void refresh() {
        for (auto& entry : m_entries) {
            bool on = Config::get().getBool(entry.key, false);
            if (entry.bg) {
                entry.bg->setColor(on ? blend(kCard, accentCol(), 0.20f) : kRail);
                entry.bg->setOpacity(on ? 245 : 255);
            }
            if (entry.lbl) entry.lbl->setColor(on ? accentCol() : kSoft);
            if (entry.dot) entry.dot->setColor(on ? accentCol() : cocos2d::ccColor3B{64, 64, 78});
            if (entry.meta && entry.metaLbl) entry.metaLbl->setString(entry.meta().c_str());
        }
    }

protected:
    struct Entry {
        std::string key;
        NineSlice* bg = nullptr;
        CCLabelBMFont* lbl = nullptr;
        NineSlice* dot = nullptr;
        CCLabelBMFont* metaLbl = nullptr;
        std::function<std::string()> meta;
    };

    std::vector<Entry> m_entries;
    float m_w = 100.0f;

    bool initChips(float width, std::vector<Chip> chips) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(60.0f, width);
        this->setAnchorPoint({0.0f, 0.0f});

        constexpr float kChipH = 24.0f;
        constexpr float kGapX = 5.0f;
        float x = 0.0f;
        float y = 0.0f;

        for (auto& chip : chips) {
            if (chip.key.empty()) continue;
            auto* label = makeLbl(chip.label, 0.30f, kSoft);
            float labelW = label->getScaledContentSize().width;
            float metaW = chip.meta ? 24.0f : 0.0f;
            float chipW = labelW + metaW + 28.0f;
            if (x > 0.0f && x + chipW > m_w) {
                x = 0.0f;
                y += kChipH + kGapX;
            }

            bool on = Config::get().getBool(chip.key, false);
            auto* bg = makeBox(chipW, kChipH, on ? blend(kCard, accentCol(), 0.20f) : kRail);
            bg->setPosition({x + chipW * 0.5f, y + kChipH * 0.5f});
            this->addChild(bg, 1);

            auto* dot = makeBox(4.0f, 4.0f, on ? accentCol() : cocos2d::ccColor3B{64, 64, 78});
            dot->setPosition({9.0f, kChipH * 0.5f});
            bg->addChild(dot, 1);

            label->setAnchorPoint({0.0f, 0.5f});
            label->setPosition({15.0f, kChipH * 0.5f});
            label->setColor(on ? accentCol() : kSoft);
            bg->addChild(label, 2);

            CCLabelBMFont* metaLbl = nullptr;
            if (chip.meta) {
                metaLbl = makeLbl(chip.meta(), 0.26f, on ? accentCol() : kDim);
                metaLbl->setAnchorPoint({1.0f, 0.5f});
                metaLbl->setPosition({chipW - 8.0f, kChipH * 0.5f});
                bg->addChild(metaLbl, 2);
            }

            Entry entry;
            entry.key = chip.key;
            entry.bg = bg;
            entry.lbl = label;
            entry.dot = dot;
            entry.metaLbl = metaLbl;
            entry.meta = chip.meta;
            m_entries.push_back(entry);

            std::string tapKey = chip.key;
            auto* hit = CCNode::create();
            hit->setContentSize({chipW, kChipH});
            auto* menu = CCMenu::create();
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setContentSize({chipW, kChipH});
            menu->setPosition({x, y});
            auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, tapKey](CCObject*) {
                bool nv = !Config::get().getBool(tapKey, false);
                applyBool(tapKey, nv);
                this->refresh();
                afterChange();
            });
            item->m_scaleMultiplier = 1.0f;
            item->setPosition({chipW * 0.5f, kChipH * 0.5f});
            menu->addChild(item);
            this->addChild(menu, 3);

            x += chipW + kGapX;
        }

        this->setContentSize({m_w, y + kChipH});
        return true;
    }
};

// Puts a built column at the top of a scroll content layer and grows the
// layer so the ScrollLayer knows how far it can travel. Positioning is
// explicit on purpose: the shell does not depend on layout internals.
void placeColumn(CCNode* body, Column* col) {
    if (!body || !col) return;
    float bodyH = std::max(body->getContentSize().height, col->getContentSize().height);
    body->setContentSize({col->width(), bodyH});
    col->setAnchorPoint({0.5f, 1.0f});
    col->setPosition({col->width() * 0.5f, bodyH});
    body->addChild(col);
}

// ============================================================================
// Rows
// ============================================================================

// A module row: accent strip when on, label, optional description, switch and
// an optional gear that opens the rich per-hack popup.
CCNode* toggleRow(float w, std::string const& label, std::string const& key,
                  std::string const& desc = "", bool hasOptions = false, bool modTag = false) {
    constexpr float textX = 10.0f;
    constexpr float swW = 26.0f;
    constexpr float gearW = 18.0f;

    float h = desc.empty() ? 26.0f : 32.0f;
    float tail = swW + 8.0f + (hasOptions ? gearW : 0.0f);
    float textW = std::max(40.0f, w - textX - tail);

    auto* row = CCNode::create();
    row->setAnchorPoint({0.0f, 0.0f});
    row->setContentSize({w, h});

    bool on = Config::get().getBool(key, false);

    auto* strip = makeBox(2.0f, h - 12.0f, accentCol());
    strip->setAnchorPoint({0.0f, 0.5f});
    strip->setPosition({0.0f, h * 0.5f});
    strip->setVisible(on);
    row->addChild(strip, 1);

    auto* nameLbl = makeLbl(label, 0.32f, on ? kText : kSoft, textW);
    nameLbl->setAnchorPoint({0.0f, desc.empty() ? 0.5f : 1.0f});
    nameLbl->setPosition({textX, desc.empty() ? h * 0.5f : h - 4.0f});
    row->addChild(nameLbl, 2);

    if (modTag) {
        float nameW = std::min(textW - 24.0f, nameLbl->getScaledContentSize().width);
        auto* tag = makeBox(17.0f, 8.0f, blend(kCard, kDanger, 0.28f));
        tag->setAnchorPoint({0.0f, 0.5f});
        tag->setPosition({textX + std::max(0.0f, nameW) + 4.0f, nameLbl->getPositionY()});
        row->addChild(tag, 2);
        auto* tagLbl = makeLbl("MOD", 0.20f, kDanger);
        tag->addChildAtPosition(tagLbl, Anchor::Center);
    }

    if (!desc.empty()) {
        auto* descLbl = makeLbl(desc, 0.44f, kDim, textW, "chatFont.fnt");
        descLbl->setAnchorPoint({0.0f, 1.0f});
        descLbl->setPosition({textX, h - 15.0f});
        row->addChild(descLbl, 2);
    }

    float switchX = w - (hasOptions ? gearW : 0.0f) - swW - 2.0f;
    auto* sw = Switch::create();
    if (sw) {
        sw->setPosition({switchX, (h - 14.0f) * 0.5f});
        sw->setOn(on, false);
        row->addChild(sw, 3);
    }

    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});

    float hitW = hasOptions ? w - gearW : w;
    auto* hit = CCNode::create();
    hit->setContentSize({hitW, h});
    auto* item = CCMenuItemExt::createSpriteExtra(hit,
        [key, sw, strip, nameLbl](CCObject*) {
            bool nv = !Config::get().getBool(key, false);
            applyBool(key, nv);
            if (sw) sw->setOn(nv, true);
            if (strip) strip->setVisible(nv);
            if (nameLbl) nameLbl->setColor(nv ? kText : kSoft);
            afterChange();
        });
    item->m_scaleMultiplier = 1.0f;
    item->setPosition({hitW * 0.5f, h * 0.5f});
    menu->addChild(item, 4);

    if (hasOptions) {
        auto* gear = makeIcon("axis_ic_settings.png"_spr, 12.0f, kDim);
        if (gear) {
            auto* gearItem = CCMenuItemExt::createSpriteExtra(gear,
                [key, label](CCObject*) {
                    openHackOptionsPopup(key, label);
                });
            gearItem->setPosition({w - gearW * 0.5f - 1.0f, h * 0.5f});
            menu->addChild(gearItem, 5);
        }
    }

    addLine(row, textX, 0.0f, w - textX, {255, 255, 255, 10});
    return row;
}

CCNode* sliderRow(float w, std::string const& label, std::string const& key,
                  float minV, float maxV, int decimals, std::string const& suffix,
                  float defaultVal, std::function<void(float)> onChange = nullptr) {
    constexpr float h = 34.0f;
    constexpr float textX = 10.0f;

    auto* node = CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    auto* nameLbl = makeLbl(label, 0.30f, kSoft, w - 90.0f);
    nameLbl->setAnchorPoint({0.0f, 0.5f});
    nameLbl->setPosition({textX, h - 6.0f});
    node->addChild(nameLbl, 2);

    float cur = std::clamp(Config::get().getFloat(key, defaultVal), minV, maxV);
    auto fmt = [decimals, suffix](float v) {
        return fmt::format("{:.{}f}{}", v, decimals, suffix);
    };

    auto* valLbl = makeLbl(fmt(cur), 0.30f, accentCol());
    valLbl->setAnchorPoint({1.0f, 0.5f});
    valLbl->setPosition({w - 2.0f, h - 6.0f});
    node->addChild(valLbl, 2);

    auto* slider = Slider::create(w - textX * 2.0f, minV, maxV, cur,
        [key, fmt, valLbl, onChange](float v) {
            applyFloat(key, v);
            if (valLbl) valLbl->setString(fmt(v).c_str());
            if (onChange) onChange(v);
        });
    if (slider) {
        slider->setPosition({textX, 0.0f});
        node->addChild(slider, 1);
    }

    addLine(node, textX, 0.0f, w - textX, {255, 255, 255, 10});
    return node;
}

CCNode* actionRow(float w, std::vector<std::pair<std::string, std::function<void()>>> actions) {
    constexpr float h = 26.0f;
    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});
    if (actions.empty()) return menu;

    float gap = 5.0f;
    float btnW = (w - gap * static_cast<float>(actions.size() - 1)) /
                 static_cast<float>(actions.size());

    for (size_t i = 0; i < actions.size(); ++i) {
        auto* bg = makeBox(btnW, 24.0f, kRail);
        auto* lbl = makeLbl(actions[i].first, 0.28f, kText, btnW - 10.0f);
        bg->addChildAtPosition(lbl, Anchor::Center);
        auto cb = actions[i].second;
        auto* item = CCMenuItemExt::createSpriteExtra(bg, [cb](CCObject*) {
            if (cb) cb();
        });
        item->m_scaleMultiplier = 1.0f;
        item->setPosition({btnW * 0.5f + static_cast<float>(i) * (btnW + gap), h * 0.5f});
        menu->addChild(item, 2);
    }
    return menu;
}

CCNode* noteRow(float w, std::string const& text, float h = 18.0f) {
    auto* node = CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});
    auto* lbl = makeLbl(text, 0.44f, kMuted, w - 12.0f, "chatFont.fnt");
    lbl->setAnchorPoint({0.0f, 0.5f});
    lbl->setPosition({10.0f, h * 0.5f});
    node->addChild(lbl, 1);
    return node;
}

// Accent swatches, shared by the Interface page and the theme overlay.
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
    constexpr float h = 30.0f;
    auto* node = CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    auto* lbl = makeLbl("Accent", 0.30f, kSoft);
    lbl->setAnchorPoint({0.0f, 0.5f});
    lbl->setPosition({10.0f, h * 0.5f});
    node->addChild(lbl, 2);

    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});
    node->addChild(menu, 3);

    float step = 22.0f;
    float startX = w - step * 6.0f - 2.0f;
    auto current = accentCol();
    for (size_t i = 0; i < accentOptions().size(); ++i) {
        auto rgb = accentOptions()[i].rgb;
        auto col = toC3B(rgb);
        bool active = col.r == current.r && col.g == current.g && col.b == current.b;

        auto* swatch = makeBox(14.0f, 14.0f, col);
        if (active) {
            auto* ring = makeBox(20.0f, 20.0f, {255, 255, 255}, 40);
            ring->setPosition({0.0f, 0.0f});
            swatch->addChildAtPosition(ring, Anchor::Center);
        }
        auto* item = CCMenuItemExt::createSpriteExtra(swatch, [rgb](CCObject*) {
            setAccent(rgb);
            afterTheme();
        });
        item->m_scaleMultiplier = 1.0f;
        item->setPosition({startX + static_cast<float>(i) * step + step * 0.5f, h * 0.5f});
        menu->addChild(item);
    }
    return node;
}

// ============================================================================
// Sections and searchable catalog
// ============================================================================
struct SectionDef {
    char const* label;
    char const* title;
    char const* sub;
    std::string icon;
};

std::vector<SectionDef> const& sections() {
    static std::vector<SectionDef> const defs = {
        {"Home",   "Home",             "Quick access and session state",  "axis_ic_layout_grid.png"_spr},
        {"Play",   "Gameplay",         "Safety, practice and collisions", "axis_ic_gamepad_2.png"_spr},
        {"Speed",  "Speed",            "Speedhack, tickrate, frames",     "axis_ic_gauge.png"_spr},
        {"Bot",    "Bot & Macros",     "Recording, replay and library",    "axis_ic_bot.png"_spr},
        {"Look",   "Cosmetic",         "Visual cleanup and player style",  "axis_ic_palette.png"_spr},
        {"Edit",   "Creator",          "Editor tools and limits",          "axis_ic_hammer.png"_spr},
        {"Unlock", "Bypass",           "Client unlocks and limits",        "axis_ic_lock_open.png"_spr},
        {"UI",     "Interface",        "Theme, motion and floating ball",  "axis_ic_settings.png"_spr},
        {"Touch",  "Touch & Controls", "Widgets and in-game HUD",          "axis_ic_timer.png"_spr},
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
        {"Click Between Frames", "level.cbf", 1, "Input sub-tick (CBS)"},
        {"Frame Stepper", "level.frame_stepper", 2, "Step one frame at a time"},
        {"StartPos Switcher", "level.startpos_switcher", 1, "Cycle through StartPos"},
        {"Smart StartPos", "level.smart_startpos", 1, "Restores gamemode and speed"},
        {"Practice Music", "level.practice_music", 1, "Original song in Practice"},
        {"Auto Clicker", "level.auto_clicker", 1, "Timed automatic clicks"},
        {"Auto Kill", "level.auto_kill", 1, "Auto reset at a percentage"},
        {"Auto Pickup Coins", "level.auto_pickup_coins", 1, "Collects user coins"},
        {"Coins in Practice", "level.collect_coins_practice", 1, "Collect coins while practising"},
        {"Respawn Time", "level.respawn_time", 1, "Custom respawn delay"},
        {"Random Seed", "level.random_seed", 1, "Locked physics seed"},
        {"No Collision", "level.no_collision", 1, "Disable collision categories"},
        {"Hitbox Multiplier", "level.hitbox_multiplier", 1, "Scales hitboxes"},
        {"Force Platformer", "level.force_platformer", 1, "Force platformer mode"},
        {"Confirm Exit", "level.confirm_exit", 1, "Ask before leaving a level"},
        {"Speedhack", "speedhack.enabled", 2, "Engine speed multiplier"},
        {"Speedhack Audio", "speedhack.audio", 2, "Syncs the FMOD pitch"},
        {"Gameplay Only", "speedhack.gameplay_only", 2, "Only during gameplay"},
        {"Classic Speedhack", "speedhack.classic", 2, "Classic mode without pitch"},
        {"Physics TPS", "display.physics_tps", 2, "Physics tickrate override"},
        {"Lock Delta", "display.lock_delta", 2, "Locks the physics delta"},
        {"Macro Playback", "replay.state", 3, "Macro playback"},
        {"Macro Block Inputs", "replay.block_inputs", 3, "Ignore input during replay"},
        {"Macro Randomness", "replay.allow_randomness", 3, "Allow physics variance"},
        {"Macro Auto Save", "replay.auto_save", 3, "Save when recording ends"},
        {"Solid Wave Trail", "cosmetic.solid_wave_trail", 4, "Solid wave trail"},
        {"No Wave Trail", "cosmetic.no_wave_trail", 4, "Removes the wave trail"},
        {"No Particles", "cosmetic.no_particles", 4, "Removes particles"},
        {"No Glow", "cosmetic.no_glow", 4, "Removes glow"},
        {"No Pulse", "cosmetic.no_pulse", 4, "Disable pulsing"},
        {"No Shaders", "cosmetic.no_shaders", 4, "Disable shaders"},
        {"Hide Player", "cosmetic.hide_player", 4, "Hides the player"},
        {"Accurate Percentage", "cosmetic.accurate_percentage", 4, "Accurate percentage"},
        {"Copy Hack", "creator.copy_hack", 5, "Copy online levels"},
        {"Verify Hack", "creator.verify_hack", 5, "Publish without verifying"},
        {"Level Edit", "creator.level_edit", 5, "Edit online levels"},
        {"Custom Object Bypass", "creator.custom_object_bypass", 5, "No custom object limit"},
        {"Free Scroll", "creator.free_scroll", 5, "Scroll past the canvas"},
        {"Hide Grid", "creator.hide_grid", 5, "Hides the editor grid"},
        {"Smooth Editor Trail", "creator.smooth_editor_trail", 5, "Smooth trail in editor"},
        {"Unlock Icons", "bypass.unlock_icons", 6, "Unlocks icons and colors"},
        {"Main Levels", "bypass.main_levels", 6, "Unlocks official levels"},
        {"Slider Limit", "bypass.slider_limit", 6, "Values past the scale"},
        {"Text Length", "bypass.text_length", 6, "Text past the limit"},
        {"Anti Kick", "bypass.anti_kick", 6, "Avoid automatic kicks"},
        {"Safe Mode", "cheat_safety.safe_mode", 0, "Blocks progress saving"},
        {"Auto Safe Mode", "cheat_safety.auto_safe_mode", 0, "Automatic protection"},
        {"FPS Counter", "status.fps", 0, "Live FPS in the HUD"},
        {"CPS Counter", "status.cps", 0, "Clicks per second and total"},
        {"Best Run", "status.best_run", 0, "Best percentage this session"},
        {"Noclip Accuracy", "status.noclip_accuracy", 0, "Noclip accuracy in the HUD"},
        {"Macro Status", "status.replay_state", 3, "Bot status in the HUD"},
        {"Hide HUD", "status.hide", 8, "Hides all labels"},
        {"StartPos Arrows", "level.startpos_switcher.classic_ui", 8, "On-screen touch arrows"},
        {"Floating Button", "home.floating_button", 7, "Axis floating button"},
        {"FAB In Gameplay", "home.floating_button.show_in_level", 7, "Show the FAB in levels"},
        {"FAB Allow Drag", "home.floating_button.allow_drag", 7, "Move the FAB freely"},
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
        col->add(c, c->getContentSize().height, 8.0f);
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

    NineSlice* m_panel = nullptr;
    CCNode* m_railHost = nullptr;
    NineSlice* m_railMarker = nullptr;
    std::vector<cocos2d::CCSprite*> m_railIcons;
    std::vector<CCLabelBMFont*> m_railLabels;

    NineSlice* m_statusBox = nullptr;
    CCLabelBMFont* m_statusLbl = nullptr;

    CCLabelBMFont* m_title = nullptr;
    CCLabelBMFont* m_subtitle = nullptr;

    CCNode* m_content = nullptr;

    CCLabelBMFont* m_footState = nullptr;
    CCLabelBMFont* m_footStats = nullptr;
    CCLabelBMFont* m_footRight = nullptr;
    float m_tick = 0.0f;

    CCNode* m_overlay = nullptr;
    int m_overlayKind = 0; // 0 none, 1 search, 2 theme, 3 profiles, 4 active
    geode::WeakRef<TextInput> m_searchInput;
    geode::WeakRef<ScrollLayer> m_searchScroll;
    std::string m_query;

    bool initShell();
    void update(float dt) override;
    void buildRail();
    void buildTopbar();
    void buildFooter();
    void selectSection(int idx, bool animate = true);
    void rebuildContent(bool animate = true);
    void refreshRail();
    void refreshFooter();
    void refreshChrome();
    void applyPanelOpacity();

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
};

namespace {

MobileShell* s_shell = nullptr;

float contentX() { return kRailW + kGap; }

float contentW(float stageW) { return stageW - contentX() - kGap; }

} // anonymous namespace

// ============================================================================
// Chrome
// ============================================================================
bool MobileShell::initShell() {
    if (!Popup::init(462.0f, 268.0f)) return false;
    s_shell = this;
    m_bgSprite->setVisible(false);
    if (m_closeBtn) m_closeBtn->setVisible(false);

    float w = m_size.width;
    float h = m_size.height;

    auto* stage = cocos2d::CCLayerColor::create({kStage.r, kStage.g, kStage.b, 255}, w, h);
    stage->setAnchorPoint({0.0f, 0.0f});
    stage->setPosition({0.0f, 0.0f});
    m_mainLayer->addChild(stage, 0);

    m_panel = makeBox(w, h, kPanel, panelAlpha());
    m_panel->setPosition({w * 0.5f, h * 0.5f});
    m_mainLayer->addChild(m_panel, 1);

    buildRail();
    buildTopbar();
    buildFooter();

    float cx = contentX();
    float cw = contentW(w);
    float cy = kFootH + 4.0f;
    float ch = h - kTopH - 4.0f - cy;

    m_content = CCNode::create();
    m_content->setAnchorPoint({0.0f, 0.0f});
    m_content->setContentSize({cw, ch});
    m_content->setPosition({cx, cy});
    m_mainLayer->addChild(m_content, 3);

    s_afterChange = [this]() {
        this->refreshRail();
        this->refreshFooter();
    };
    s_afterTheme = [this]() {
        this->refreshChrome();
    };

    selectSection(0, false);
    this->scheduleUpdate();
    return true;
}

void MobileShell::buildRail() {
    float h = m_size.height;

    auto* railBg = makeBox(kRailW, h, kRail, panelAlpha());
    railBg->setAnchorPoint({0.0f, 0.0f});
    railBg->setPosition({0.0f, 0.0f});
    m_mainLayer->addChild(railBg, 2);

    if (auto* divider = cocos2d::CCLayerColor::create({kBorder.r, kBorder.g, kBorder.b, 255}, 1.0f, h)) {
        divider->setAnchorPoint({0.0f, 0.0f});
        divider->setPosition({kRailW, 0.0f});
        m_mainLayer->addChild(divider, 2);
    }

    m_railHost = CCNode::create();
    m_railHost->setAnchorPoint({0.0f, 0.0f});
    m_railHost->setContentSize({kRailW, h});
    m_railHost->setPosition({0.0f, 0.0f});
    m_mainLayer->addChild(m_railHost, 3);

    // Logo tile
    auto* logo = makeBox(26.0f, 26.0f, {17, 17, 22});
    logo->setPosition({kRailW * 0.5f, h - 17.0f});
    m_railHost->addChild(logo, 1);
    if (auto* logoIcon = makeIcon("axis_ic_logo.png"_spr, 15.0f, accentCol())) {
        logo->addChildAtPosition(logoIcon, Anchor::Center);
    }

    auto const& defs = sections();
    float top = h - 34.0f;
    float bottom = 34.0f;
    float slot = (top - bottom) / static_cast<float>(std::max<size_t>(1, defs.size()));

    m_railIcons.clear();
    m_railLabels.clear();

    m_railMarker = makeBox(3.0f, 12.0f, accentCol());
    m_railMarker->setAnchorPoint({0.0f, 0.0f});
    m_railHost->addChild(m_railMarker, 1);

    for (size_t i = 0; i < defs.size(); ++i) {
        float itemH = std::max(16.0f, slot - 1.0f);
        float y = top - static_cast<float>(i + 1) * slot + (slot - itemH) * 0.5f;

        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({kRailW, itemH});
        menu->setPosition({0.0f, y});

        auto* icon = makeIcon(defs[i].icon, 13.0f, kDim);
        if (icon) {
            icon->setPosition({kRailW * 0.5f, itemH - 6.0f});
            menu->addChild(icon, 2);
        }
        auto* lbl = makeLbl(defs[i].label, 0.20f, kDim, kRailW - 4.0f);
        lbl->setAnchorPoint({0.5f, 0.5f});
        lbl->setPosition({kRailW * 0.5f, 5.0f});
        menu->addChild(lbl, 2);

        auto* hit = CCNode::create();
        hit->setContentSize({kRailW, itemH});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, i](CCObject*) {
            this->selectSection(static_cast<int>(i));
        });
        item->m_scaleMultiplier = 1.0f;
        item->setPosition({kRailW * 0.5f, itemH * 0.5f});
        menu->addChild(item, 3);
        m_railHost->addChild(menu, 2);

        m_railIcons.push_back(icon);
        m_railLabels.push_back(lbl);
    }

    // Live status chip (tap = active modules)
    m_statusBox = makeBox(kRailW - 10.0f, 22.0f, blend(kRail, kSuccess, 0.14f));
    m_statusBox->setPosition({kRailW * 0.5f, 15.0f});
    m_railHost->addChild(m_statusBox, 1);

    m_statusLbl = makeLbl("OK", 0.24f, kSuccess, kRailW - 18.0f);
    m_statusBox->addChildAtPosition(m_statusLbl, Anchor::Center);

    auto* statusMenu = CCMenu::create();
    statusMenu->setAnchorPoint({0.0f, 0.0f});
    statusMenu->setContentSize({kRailW - 10.0f, 22.0f});
    statusMenu->setPosition({5.0f, 4.0f});
    auto* statusHit = CCNode::create();
    statusHit->setContentSize({kRailW - 10.0f, 22.0f});
    auto* statusItem = CCMenuItemExt::createSpriteExtra(statusHit, [this](CCObject*) {
        this->openOverlay(4);
    });
    statusItem->m_scaleMultiplier = 1.0f;
    statusItem->setPosition({(kRailW - 10.0f) * 0.5f, 11.0f});
    statusMenu->addChild(statusItem);
    m_railHost->addChild(statusMenu, 3);

    refreshRail();
}

void MobileShell::buildTopbar() {
    float w = m_size.width;
    float h = m_size.height;
    float baseY = h - kTopH;

    addLine(m_mainLayer, kRailW, baseY, w - kRailW, {255, 255, 255, 18});

    // Accent tick before the title
    auto* tick = makeBox(3.0f, 16.0f, accentCol());
    tick->setAnchorPoint({0.0f, 0.5f});
    tick->setPosition({kRailW + 10.0f, baseY + 15.0f});
    m_mainLayer->addChild(tick, 3);

    m_title = makeLbl("Home", 0.42f, kText, 160.0f);
    m_title->setAnchorPoint({0.0f, 0.5f});
    m_title->setPosition({kRailW + 18.0f, baseY + 19.0f});
    m_mainLayer->addChild(m_title, 3);

    m_subtitle = makeLbl("Quick access and session state", 0.30f, kDim, 190.0f, "chatFont.fnt");
    m_subtitle->setAnchorPoint({0.0f, 0.5f});
    m_subtitle->setPosition({kRailW + 18.0f, baseY + 9.0f});
    m_mainLayer->addChild(m_subtitle, 3);

    auto* actions = CCMenu::create();
    actions->setAnchorPoint({0.0f, 0.0f});
    actions->setContentSize({w - kRailW, kTopH});
    actions->setPosition({kRailW, baseY});
    m_mainLayer->addChild(actions, 4);

    float midY = kTopH * 0.5f;

    // Close
    auto* closeBg = makeBox(20.0f, 20.0f, {28, 28, 35});
    if (auto* x = makeIcon("axis_ic_x.png"_spr, 10.0f, kSoft)) {
        closeBg->addChildAtPosition(x, Anchor::Center);
    }
    auto* closeItem = CCMenuItemExt::createSpriteExtra(closeBg, [this](CCObject*) {
        this->closeNow();
    });
    closeItem->setPosition({w - kRailW - 13.0f, midY});
    actions->addChild(closeItem);

    // Search pill
    float pillW = 104.0f;
    float pillX = w - kRailW - 26.0f - pillW;
    auto* pillBg = makeBox(pillW, 20.0f, {26, 26, 33});
    if (auto* s = makeIcon("axis_ic_search.png"_spr, 10.0f, kDim)) {
        s->setPosition({12.0f, 10.0f});
        pillBg->addChild(s, 1);
    }
    auto* pillLbl = makeLbl("Search modules", 0.26f, kDim);
    pillLbl->setAnchorPoint({0.0f, 0.5f});
    pillLbl->setPosition({21.0f, 10.0f});
    pillBg->addChild(pillLbl, 1);
    auto* searchItem = CCMenuItemExt::createSpriteExtra(pillBg, [this](CCObject*) {
        this->openOverlay(1);
    });
    searchItem->setPosition({pillX + pillW * 0.5f, midY});
    actions->addChild(searchItem);
}

void MobileShell::buildFooter() {
    float w = m_size.width;

    auto* bar = cocos2d::CCLayerColor::create({12, 12, 16, panelAlpha()}, w - kRailW, kFootH);
    bar->setAnchorPoint({0.0f, 0.0f});
    bar->setPosition({kRailW, 0.0f});
    m_mainLayer->addChild(bar, 2);

    addLine(m_mainLayer, kRailW, kFootH, w - kRailW, {255, 255, 255, 14});

    m_footState = makeLbl("LIVE", 0.38f, kSuccess, 0.0f, "chatFont.fnt");
    m_footState->setAnchorPoint({0.0f, 0.5f});
    m_footState->setPosition({kRailW + 10.0f, kFootH * 0.5f});
    m_mainLayer->addChild(m_footState, 3);

    m_footStats = makeLbl("FPS --   CPS --", 0.38f, kDim, 0.0f, "chatFont.fnt");
    m_footStats->setAnchorPoint({0.0f, 0.5f});
    m_footStats->setPosition({kRailW + 52.0f, kFootH * 0.5f});
    m_mainLayer->addChild(m_footStats, 3);

    m_footRight = makeLbl("NO MODULES", 0.38f, kMuted, 0.0f, "chatFont.fnt");
    m_footRight->setAnchorPoint({1.0f, 0.5f});
    m_footRight->setPosition({w - 10.0f, kFootH * 0.5f});
    m_mainLayer->addChild(m_footRight, 3);

    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w - kRailW, kFootH});
    menu->setPosition({kRailW, 0.0f});
    auto* hit = CCNode::create();
    hit->setContentSize({w - kRailW, kFootH});
    auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
        this->openOverlay(4);
    });
    item->m_scaleMultiplier = 1.0f;
    item->setPosition({(w - kRailW) * 0.5f, kFootH * 0.5f});
    menu->addChild(item);
    m_mainLayer->addChild(menu, 4);

    refreshFooter();
}

// ============================================================================
// Chrome refresh
// ============================================================================
void MobileShell::selectSection(int idx, bool animate) {
    auto const& defs = sections();
    int count = static_cast<int>(defs.size());
    if (count <= 0) return;
    m_section = std::clamp(idx, 0, count - 1);

    if (m_title) {
        m_title->setString(defs[m_section].title);
        m_title->limitLabelWidth(170.0f, 0.42f, 0.16f);
    }
    if (m_subtitle) {
        m_subtitle->setString(defs[m_section].sub);
        m_subtitle->limitLabelWidth(190.0f, 0.30f, 0.14f);
    }
    refreshRail();
    rebuildContent(animate);
}

void MobileShell::refreshRail() {
    auto const& defs = sections();
    auto acc = accentCol();

    for (size_t i = 0; i < m_railLabels.size() && i < defs.size(); ++i) {
        bool active = static_cast<int>(i) == m_section;
        if (m_railLabels[i]) m_railLabels[i]->setColor(active ? acc : kDim);
        if (i < m_railIcons.size() && m_railIcons[i]) m_railIcons[i]->setColor(active ? acc : kDim);
    }

    if (m_railMarker && m_railHost) {
        float top = m_size.height - 34.0f;
        float bottom = 34.0f;
        float slot = (top - bottom) / static_cast<float>(std::max<size_t>(1, defs.size()));
        float itemH = std::max(16.0f, slot - 1.0f);
        float y = top - static_cast<float>(m_section + 1) * slot + (slot - itemH) * 0.5f;
        m_railMarker->setContentSize({3.0f, std::max(8.0f, itemH - 8.0f)});
        m_railMarker->setPosition({0.0f, y + 4.0f});
        m_railMarker->setColor(acc);
    }

    // Status chip
    auto active = Config::get().getActiveCheatNames();
    bool safe = Config::get().isSafeModeActive();
    cocos2d::ccColor3B col = kSuccess;
    std::string text = "OK";
    if (!active.empty()) {
        col = safe ? kWarning : kDanger;
        text = fmt::format("{}", std::min<size_t>(99, std::max<size_t>(1, active.size())));
    } else if (safe) {
        col = kWarning;
        text = "SAFE";
    }
    if (m_statusBox) m_statusBox->setColor(blend(kRail, col, 0.20f));
    if (m_statusLbl) {
        m_statusLbl->setString(text.c_str());
        m_statusLbl->setColor(col);
        m_statusLbl->limitLabelWidth(kRailW - 16.0f, 0.24f, 0.14f);
    }
}

void MobileShell::refreshFooter() {
    int fps = static_cast<int>(std::lround(axis::hacks::getMeasuredFPS()));
    int cps = axis::hacks::getCurrentCPS();
    auto active = Config::get().getActiveCheatNames();
    bool safe = Config::get().isSafeModeActive();

    if (m_footStats) m_footStats->setString(fmt::format("FPS {}   CPS {}", fps, cps).c_str());

    if (m_footState) {
        if (!active.empty()) {
            m_footState->setString(safe ? "SAFE" : "LIVE");
            m_footState->setColor(safe ? kWarning : kDanger);
        } else if (safe) {
            m_footState->setString("SAFE");
            m_footState->setColor(kWarning);
        } else {
            m_footState->setString("CLEAN");
            m_footState->setColor(kSuccess);
        }
    }

    if (m_footRight) {
        m_footRight->setString(active.empty()
            ? "NO MODULES"
            : fmt::format("{} ACTIVE - TAP", active.size()).c_str());
        m_footRight->setColor(active.empty() ? kMuted : (safe ? kWarning : kSoft));
        m_footRight->limitLabelWidth(190.0f, 0.38f, 0.24f);
    }
}

void MobileShell::applyPanelOpacity() {
    if (m_panel) m_panel->setOpacity(panelAlpha());
}

void MobileShell::refreshChrome() {
    if (m_panel) m_panel->setColor(kPanel);
    applyPanelOpacity();
    refreshRail();
    refreshFooter();
    rebuildContent(false);
}

void MobileShell::update(float dt) {
    m_tick += dt;
    if (m_tick < 0.35f) return;
    m_tick = 0.0f;
    refreshFooter();
    refreshRail();
}

// ============================================================================
// Content
// ============================================================================
void MobileShell::rebuildContent(bool animate) {
    if (!m_content) return;
    disableSubtree(m_content);
    m_content->removeAllChildren();

    float cw = m_content->getContentSize().width;
    float ch = m_content->getContentSize().height;

    auto* scroll = ScrollLayer::create({cw, ch});
    if (!scroll) return;
    scroll->setAnchorPoint({0.0f, 0.0f});
    scroll->setStealingTouches(true);
    scroll->setCancelTouchLimit(8.0f);
    scroll->setPosition({0.0f, 0.0f});
    m_content->addChild(scroll, 1);

    auto* col = Column::create(cw - 8.0f, 6.0f);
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
    float pageH = std::max(ch, col->getContentSize().height);
    layer->setContentSize({cw, pageH});
    col->setAnchorPoint({0.5f, 1.0f});
    col->setPosition({cw * 0.5f, pageH});
    layer->addChild(col);
    scroll->scrollToTop();

    if (auto* scrollbar = Scrollbar::create(scroll)) {
        scrollbar->setPosition({cw - 2.0f, ch * 0.5f});
        m_content->addChild(scrollbar, 2);
    }

    if (animate) {
        float baseY = kFootH + 4.0f;
        m_content->stopAllActions();
        m_content->setPositionY(baseY - 5.0f);
        m_content->runAction(cocos2d::CCEaseOut::create(
            cocos2d::CCMoveTo::create(0.16f * animScale(), {contentX(), baseY}), 1.6f));
    }
}

void MobileShell::buildHome(ShellPage& page) {
    float w = page.w;

    auto* quick = Card::create(w, "Quick Access", "6");
    std::vector<Chips::Chip> chips = {
        {"Noclip", "level.noclip", nullptr},
        {"Safe Mode", "cheat_safety.safe_mode", nullptr},
        {"Speed", "speedhack.enabled", [] {
            return fmt::format("{:.2f}x", Config::get().getFloat("speedhack.speed", 1.0f));
        }},
        {"Hitboxes", "level.show_hitboxes", nullptr},
        {"Layout", "level.show_layout", nullptr},
        {"Stepper", "level.frame_stepper", nullptr},
    };
    auto* strip = Chips::create(quick->bodyW(), chips);
    if (strip) quick->add(strip, strip->getContentSize().height, 2.0f);
    page.card(quick);

    auto* session = Card::create(w, "Session", "Safety");
    session->add(toggleRow(session->bodyW(), "Noclip", "level.noclip",
        "Ignores lethal collisions", true, true), 32.0f);
    session->add(toggleRow(session->bodyW(), "Safe Mode", "cheat_safety.safe_mode",
        "Progress is never saved", false, false), 32.0f);
    session->add(toggleRow(session->bodyW(), "Auto Safe Mode", "cheat_safety.auto_safe_mode",
        "Turns on with flagged modules", false, false), 32.0f);
    session->add(toggleRow(session->bodyW(), "Show Hitboxes", "level.show_hitboxes",
        "Solid, hazard and player boxes", true, true), 32.0f);
    page.card(session);

    auto* speed = Card::create(w, "Speed", "Engine");
    speed->add(toggleRow(speed->bodyW(), "Speedhack", "speedhack.enabled",
        "Multiplies the engine speed", true, true), 32.0f);
    speed->add(sliderRow(speed->bodyW(), "Multiplier", "speedhack.speed",
        0.10f, 5.0f, 2, "x", 1.0f), 34.0f);
    speed->add(actionRow(speed->bodyW(), {
        {"0.5x", [] { applyFloat("speedhack.speed", 0.5f); }},
        {"0.75x", [] { applyFloat("speedhack.speed", 0.75f); }},
        {"1.0x", [] { applyFloat("speedhack.speed", 1.0f); }},
        {"1.5x", [] { applyFloat("speedhack.speed", 1.5f); }}
    }), 26.0f);
    page.card(speed);

    auto* hud = Card::create(w, "Status HUD", "Overlay");
    hud->add(toggleRow(hud->bodyW(), "FPS Counter", "status.fps",
        "Frames per second", false, false), 32.0f);
    hud->add(toggleRow(hud->bodyW(), "CPS Counter", "status.cps",
        "Clicks and click rate", false, false), 32.0f);
    hud->add(toggleRow(hud->bodyW(), "Best Run", "status.best_run",
        "Best percentage this session", false, false), 32.0f);
    hud->add(toggleRow(hud->bodyW(), "Noclip Accuracy", "status.noclip_accuracy",
        "Accuracy over the attempt", false, false), 32.0f);
    page.card(hud);
}

void MobileShell::buildGameplay(ShellPage& page) {
    float w = page.w;

    auto* safety = Card::create(w, "Noclip & Safety", "Protection");
    safety->add(toggleRow(safety->bodyW(), "Noclip", "level.noclip",
        "Ignore lethal collisions", true, true), 32.0f);
    safety->add(toggleRow(safety->bodyW(), "Noclip Limits", "level.noclip_limits",
        "Auto reset on limits", true, false), 32.0f);
    safety->add(toggleRow(safety->bodyW(), "Safe Mode", "cheat_safety.safe_mode",
        "Prevents saving progress", false, false), 32.0f);
    safety->add(toggleRow(safety->bodyW(), "Auto Safe Mode", "cheat_safety.auto_safe_mode",
        "On whenever modules are active", false, false), 32.0f);
    page.card(safety);

    auto* practice = Card::create(w, "Practice & StartPos", "Practice");
    practice->add(toggleRow(practice->bodyW(), "Practice Music", "level.practice_music",
        "Original song in Practice", false, false), 32.0f);
    practice->add(toggleRow(practice->bodyW(), "StartPos Switcher", "level.startpos_switcher",
        "Cycle through StartPos", true, false), 32.0f);
    practice->add(toggleRow(practice->bodyW(), "Smart StartPos", "level.smart_startpos",
        "Restores gamemode and speed", true, false), 32.0f);
    practice->add(toggleRow(practice->bodyW(), "Coins in Practice", "level.collect_coins_practice",
        "Collect user coins while practising", false, false), 32.0f);
    page.card(practice);

    auto* hitbox = Card::create(w, "Hitboxes & Trajectory", "Collision");
    hitbox->add(toggleRow(hitbox->bodyW(), "Show Hitboxes", "level.show_hitboxes",
        "Draw solids, hazards and player", true, true), 32.0f);
    hitbox->add(toggleRow(hitbox->bodyW(), "Hitboxes on Death", "level.show_hitboxes_on_death",
        "Freeze boxes at the moment of death", true, false), 32.0f);
    hitbox->add(toggleRow(hitbox->bodyW(), "Hitbox Trail", "level.show_hitboxes_trail",
        "Keep a persistent trail", true, false), 32.0f);
    hitbox->add(toggleRow(hitbox->bodyW(), "Show Trajectory", "level.show_trajectory",
        "Simulates wave and ship path", true, true), 32.0f);
    hitbox->add(toggleRow(hitbox->bodyW(), "Show Triggers", "level.show_triggers",
        "Highlights trigger objects", false, false), 32.0f);
    page.card(hitbox);

    auto* utility = Card::create(w, "Utility", "Level");
    utility->add(toggleRow(utility->bodyW(), "Auto Clicker", "level.auto_clicker",
        "Timed automatic clicks", true, true), 32.0f);
    utility->add(toggleRow(utility->bodyW(), "Auto Kill", "level.auto_kill",
        "Resets at a percentage", true, false), 32.0f);
    utility->add(toggleRow(utility->bodyW(), "Random Seed", "level.random_seed",
        "Locks the physics seed", true, false), 32.0f);
    page.card(utility);

    auto* confirm = Card::create(w, "Confirmations", "Safety");
    confirm->add(toggleRow(confirm->bodyW(), "Confirm Exit", "level.confirm_exit"), 26.0f);
    confirm->add(toggleRow(confirm->bodyW(), "Confirm Reset", "level.confirm_reset"), 26.0f);
    confirm->add(toggleRow(confirm->bodyW(), "Confirm Practice", "level.confirm_practice"), 26.0f);
    page.card(confirm);
}

void MobileShell::buildSpeed(ShellPage& page) {
    float w = page.w;

    auto* speed = Card::create(w, "Speedhack", "0.10 - 5.00x");
    speed->add(toggleRow(speed->bodyW(), "Enable Speedhack", "speedhack.enabled",
        "Engine speed multiplier", true, true), 32.0f);
    speed->add(sliderRow(speed->bodyW(), "Speed", "speedhack.speed",
        0.10f, 5.0f, 2, "x", 1.0f), 34.0f);
    speed->add(actionRow(speed->bodyW(), {
        {"0.25x", [] { applyFloat("speedhack.speed", 0.25f); }},
        {"0.50x", [] { applyFloat("speedhack.speed", 0.5f); }},
        {"0.75x", [] { applyFloat("speedhack.speed", 0.75f); }},
        {"1.00x", [] { applyFloat("speedhack.speed", 1.0f); }}
    }), 26.0f);
    speed->add(toggleRow(speed->bodyW(), "Audio Pitch Sync", "speedhack.audio",
        "Pitch follows the speed", false, false), 32.0f);
    speed->add(toggleRow(speed->bodyW(), "Gameplay Only", "speedhack.gameplay_only",
        "Only inside a level", false, false), 32.0f);
    page.card(speed);

    auto* tick = Card::create(w, "Tickrate", "Physics");
    tick->add(toggleRow(tick->bodyW(), "TPS Bypass", "display.physics_tps",
        "Unlocks the physics tickrate", true, true), 32.0f);
    tick->add(sliderRow(tick->bodyW(), "Target TPS", "display.tps",
        60.0f, 480.0f, 0, " TPS", 240.0f), 34.0f);
    tick->add(toggleRow(tick->bodyW(), "Lock Physics Delta", "display.lock_delta",
        "Stable physics delta", false, false), 32.0f);
    page.card(tick);

    auto* frames = Card::create(w, "Frames", "Input");
    frames->add(toggleRow(frames->bodyW(), "Frame Stepper", "level.frame_stepper",
        "Step one frame at a time", true, true), 32.0f);
    frames->add(toggleRow(frames->bodyW(), "Click Between Frames", "level.cbf",
        "Sub-tick input resolution", true, true), 32.0f);
    frames->add(noteRow(frames->bodyW(), "Frame Stepper adds an on-screen +1 button in game."), 18.0f);
    page.card(frames);
}

void MobileShell::buildBot(ShellPage& page) {
    float w = page.w;
    auto& cfg = Config::get();
    int state = cfg.getInt("replay.state", 0);
    std::string fileName = cfg.getString("replay.filename", "");
    if (fileName.empty()) fileName = "No active macro";
    size_t inputs = axis::hacks::getRuntimeState().replayEvents.size();

    auto* transport = Card::create(w, "Transport",
        state == 1 ? "REC" : state == 2 ? "PLAY" : "Idle");
    transport->add(noteRow(transport->bodyW(), fileName, 20.0f), 20.0f);
    transport->add(noteRow(transport->bodyW(), fmt::format("{} inputs loaded", inputs), 18.0f), 18.0f);
    transport->add(actionRow(transport->bodyW(), {
        {"Open Macro Studio", [] { MobileUI::get().openXdBotPopup(); }}
    }), 26.0f);
    page.card(transport);

    auto* library = Card::create(w, "Macro Library", "GDR");
    auto files = axis::hacks::listReplays();
    if (files.empty()) {
        library->add(noteRow(library->bodyW(), "No saved macros yet", 20.0f), 20.0f);
    } else {
        int shown = 0;
        for (auto const& file : files) {
            if (shown >= 6) break;
            bool selected = (file == fileName);

            auto* menu = CCMenu::create();
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setContentSize({library->bodyW(), 26.0f});

            auto* bg = makeBox(library->bodyW(), 24.0f,
                selected ? blend(kCard, accentCol(), 0.20f) : kRail);
            bg->setPosition({library->bodyW() * 0.5f, 13.0f});
            menu->addChild(bg, 0);

            auto* lbl = makeLbl(file, 0.30f, selected ? accentCol() : kSoft,
                library->bodyW() - 34.0f);
            lbl->setAnchorPoint({0.0f, 0.5f});
            lbl->setPosition({12.0f, 13.0f});
            menu->addChild(lbl, 1);

            if (auto* play = makeIcon("axis_ic_play.png"_spr, 10.0f,
                    selected ? accentCol() : kDim)) {
                play->setPosition({library->bodyW() - 14.0f, 13.0f});
                menu->addChild(play, 2);
            }

            std::string key = file;
            auto* hit = CCNode::create();
            hit->setContentSize({library->bodyW(), 26.0f});
            auto* item = CCMenuItemExt::createSpriteExtra(hit, [key](CCObject*) {
                if (axis::hacks::loadReplay(key)) {
                    Config::get().setString("replay.filename", key);
                    Config::get().markDirty();
                    axis::hacks::showQuickToast(fmt::format("Loaded: {}", key),
                        axis::hacks::ToastIcon::Success, 0.9f);
                    afterChange();
                }
            });
            item->m_scaleMultiplier = 1.0f;
            item->setPosition({library->bodyW() * 0.5f, 13.0f});
            menu->addChild(item, 3);

            library->add(menu, 26.0f, 3.0f);
            ++shown;
        }
    }
    page.card(library);

    auto* options = Card::create(w, "Playback", "Options");
    options->add(toggleRow(options->bodyW(), "Block Inputs", "replay.block_inputs",
        "Ignore input while replaying", false, false), 32.0f);
    options->add(toggleRow(options->bodyW(), "Allow Randomness", "replay.allow_randomness",
        "Keep physics variance", false, false), 32.0f);
    options->add(toggleRow(options->bodyW(), "Auto-Save", "replay.auto_save",
        "Save when recording ends", false, false), 32.0f);
    options->add(toggleRow(options->bodyW(), "Macro Status Label", "status.replay_state",
        "Bot state in the HUD", false, false), 32.0f);
    page.card(options);
}

void MobileShell::buildCosmetic(ShellPage& page) {
    float w = page.w;

    auto* clarity = Card::create(w, "Clarity", "World");
    clarity->add(toggleRow(clarity->bodyW(), "Layout Mode", "level.show_layout",
        "Maximum visual cleanup", true, true), 32.0f);
    clarity->add(toggleRow(clarity->bodyW(), "Hide Particles", "cosmetic.no_particles",
        "Fewer draw calls, steadier FPS", false, false), 32.0f);
    clarity->add(toggleRow(clarity->bodyW(), "No Pulse", "cosmetic.no_pulse",
        "Disables object pulsing", false, false), 32.0f);
    clarity->add(toggleRow(clarity->bodyW(), "No Glow", "cosmetic.no_glow",
        "Removes the glow pass", false, false), 32.0f);
    clarity->add(toggleRow(clarity->bodyW(), "No Shaders", "cosmetic.no_shaders",
        "Disables shader effects", false, false), 32.0f);
    page.card(clarity);

    auto* player = Card::create(w, "Player & Trail", "Style");
    player->add(toggleRow(player->bodyW(), "Solid Wave Trail", "cosmetic.solid_wave_trail",
        "Solid instead of fading trail", false, false), 32.0f);
    player->add(toggleRow(player->bodyW(), "No Wave Trail", "cosmetic.no_wave_trail",
        "Removes the wave trail", false, false), 32.0f);
    player->add(toggleRow(player->bodyW(), "Trail Always On", "cosmetic.trail_always_on",
        "Keeps the trail visible", false, false), 32.0f);
    player->add(toggleRow(player->bodyW(), "Hide Player", "cosmetic.hide_player",
        "Makes the player invisible", false, false), 32.0f);
    player->add(toggleRow(player->bodyW(), "Accurate Percentage", "cosmetic.accurate_percentage",
        "Shows decimals in the percentage", true, false), 32.0f);
    page.card(player);

    auto* fx = Card::create(w, "Effects", "Extra");
    fx->add(toggleRow(fx->bodyW(), "No Death Effect", "cosmetic.no_death_effect"), 26.0f);
    fx->add(toggleRow(fx->bodyW(), "No Camera Zoom", "cosmetic.no_camera_zoom"), 26.0f);
    fx->add(toggleRow(fx->bodyW(), "No Shake", "cosmetic.no_shake"), 26.0f);
    fx->add(toggleRow(fx->bodyW(), "No Orb Ring", "cosmetic.no_orb_ring"), 26.0f);
    page.card(fx);
}

void MobileShell::buildCreator(ShellPage& page) {
    float w = page.w;

    auto* bypass = Card::create(w, "Editor Bypasses", "Unlocks");
    bypass->add(toggleRow(bypass->bodyW(), "Copy Hack", "creator.copy_hack",
        "Copy online levels", false, false), 32.0f);
    bypass->add(toggleRow(bypass->bodyW(), "Verify Hack", "creator.verify_hack",
        "Publish without verifying", false, true), 32.0f);
    bypass->add(toggleRow(bypass->bodyW(), "Level Edit", "creator.level_edit",
        "Edit online levels", false, false), 32.0f);
    bypass->add(toggleRow(bypass->bodyW(), "Custom Object Bypass", "creator.custom_object_bypass",
        "Lifts the object limit", false, false), 32.0f);
    bypass->add(toggleRow(bypass->bodyW(), "Default Song Bypass", "creator.default_song_bypass",
        "Allows the default song", false, false), 32.0f);
    page.card(bypass);

    auto* workspace = Card::create(w, "Workspace", "Tools");
    workspace->add(toggleRow(workspace->bodyW(), "Smooth Editor Trail", "creator.smooth_editor_trail",
        "Smoother trail in the editor", false, false), 32.0f);
    workspace->add(toggleRow(workspace->bodyW(), "Free Scroll", "creator.free_scroll",
        "Scroll past the canvas", false, false), 32.0f);
    workspace->add(toggleRow(workspace->bodyW(), "Hide Grid", "creator.hide_grid",
        "Hides the editor grid", false, false), 32.0f);
    workspace->add(toggleRow(workspace->bodyW(), "Hide Editor UI", "creator.hide_ui",
        "Hides the editor interface", false, false), 32.0f);
    workspace->add(toggleRow(workspace->bodyW(), "Toolbox Bypass", "creator.toolbox_button_bypass",
        "Unlocks the toolbox button", false, false), 32.0f);
    page.card(workspace);
}

void MobileShell::buildBypass(ShellPage& page) {
    float w = page.w;

    auto* content = Card::create(w, "Client Unlocks", "Content");
    content->add(toggleRow(content->bodyW(), "Unlock Icons", "bypass.unlock_icons",
        "Icons, trails and colours", false, false), 32.0f);
    content->add(toggleRow(content->bodyW(), "Main Levels", "bypass.main_levels",
        "Unlocks official levels", false, false), 32.0f);
    content->add(toggleRow(content->bodyW(), "Music Unlocker", "bypass.music_unlocker",
        "Unlocks custom song slots", false, false), 32.0f);
    content->add(toggleRow(content->bodyW(), "Unlock Shops", "bypass.unlock_shops",
        "Shops unlocked", false, false), 32.0f);
    content->add(toggleRow(content->bodyW(), "Unlock Vaults", "bypass.unlock_vaults",
        "Vaults unlocked", false, false), 32.0f);
    page.card(content);

    auto* limits = Card::create(w, "Limits & Protection", "Limits");
    limits->add(toggleRow(limits->bodyW(), "Slider Limit", "bypass.slider_limit",
        "Values past the scale", false, false), 32.0f);
    limits->add(toggleRow(limits->bodyW(), "Text Length", "bypass.text_length",
        "Longer text than allowed", false, false), 32.0f);
    limits->add(toggleRow(limits->bodyW(), "Anti Kick", "bypass.anti_kick",
        "Avoids automatic kicks", false, true), 32.0f);
    limits->add(toggleRow(limits->bodyW(), "Challenge Level", "bypass.challenge",
        "Challenge bypass", false, false), 32.0f);
    limits->add(toggleRow(limits->bodyW(), "Keymaster", "bypass.keymaster",
        "Keymaster bypass", false, false), 32.0f);
    page.card(limits);
}

void MobileShell::buildInterface(ShellPage& page) {
    float w = page.w;

    auto* theme = Card::create(w, "Appearance", "Live");
    theme->add(accentRow(theme->bodyW()), 30.0f);
    theme->add(sliderRow(theme->bodyW(), "Panel Opacity", "interface.panel_opacity",
        0.70f, 1.0f, 2, "", 0.98f,
        [this](float) { this->applyPanelOpacity(); }), 34.0f);
    theme->add(sliderRow(theme->bodyW(), "Animation Speed", "home.anim_speed",
        0.25f, 2.0f, 2, "x", 1.0f), 34.0f);
    page.card(theme);

    auto* fab = Card::create(w, "Floating Button", "Android");
    fab->add(sliderRow(fab->bodyW(), "Scale", "home.floating_button.scale",
        0.50f, 1.50f, 2, "x", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }), 34.0f);
    fab->add(sliderRow(fab->bodyW(), "Idle Opacity", "home.floating_button.opacity",
        0.10f, 1.0f, 2, "", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }), 34.0f);
    fab->add(toggleRow(fab->bodyW(), "Show Button", "home.floating_button",
        "The floating Axis ball", false, false), 32.0f);
    fab->add(toggleRow(fab->bodyW(), "In Gameplay", "home.floating_button.show_in_level",
        "Visible inside a level", false, false), 32.0f);
    fab->add(toggleRow(fab->bodyW(), "In Editor", "home.floating_button.show_in_editor",
        "Visible inside the editor", false, false), 32.0f);
    fab->add(toggleRow(fab->bodyW(), "Allow Drag", "home.floating_button.allow_drag",
        "Move the ball freely", false, false), 32.0f);
    page.card(fab);

    auto* presets = Card::create(w, "Presets", "Quick");
    presets->add(actionRow(presets->bodyW(), {
        {"Profiles", [this] { this->openOverlay(3); }},
        {"Theme", [this] { this->openOverlay(2); }}
    }), 26.0f);
    presets->add(actionRow(presets->bodyW(), {
        {"Reset theme", [] {
            setAccent({0.0f, 0.898f, 1.0f, 1.0f});
            applyFloat("home.anim_speed", 1.0f);
            applyFloat("interface.panel_opacity", 0.98f);
            afterChange();
            axis::hacks::showQuickToast("Theme reset",
                axis::hacks::ToastIcon::Success, 0.8f);
        }}
    }), 26.0f);
    page.card(presets);
}

void MobileShell::buildControls(ShellPage& page) {
    float w = page.w;

    auto* widgets = Card::create(w, "On-Screen Widgets", "Overlay");
    widgets->add(toggleRow(widgets->bodyW(), "StartPos Arrows", "level.startpos_switcher.classic_ui",
        "On-screen arrows in game", false, false), 32.0f);
    widgets->add(sliderRow(widgets->bodyW(), "Widget Scale", "level.startpos_switcher.ui_scale",
        0.50f, 1.50f, 2, "x", 1.0f), 34.0f);
    widgets->add(toggleRow(widgets->bodyW(), "Frame Stepper", "level.frame_stepper",
        "Adds the +1 frame button", true, true), 32.0f);
    widgets->add(toggleRow(widgets->bodyW(), "Widgets in Editor", "status.show_in_editor",
        "HUD visible in the editor", false, false), 32.0f);
    page.card(widgets);

    auto* labels = Card::create(w, "HUD Labels", "HUD");
    labels->add(toggleRow(labels->bodyW(), "Hide All Labels", "status.hide",
        "Hides every HUD element", false, false), 32.0f);
    labels->add(toggleRow(labels->bodyW(), "FPS", "status.fps"), 26.0f);
    labels->add(toggleRow(labels->bodyW(), "CPS", "status.cps"), 26.0f);
    labels->add(toggleRow(labels->bodyW(), "Percentage", "status.percentage"), 26.0f);
    labels->add(toggleRow(labels->bodyW(), "Noclip Deaths", "status.noclip_deaths"), 26.0f);
    labels->add(toggleRow(labels->bodyW(), "Macro Status", "status.replay_state"), 26.0f);
    page.card(labels);

    auto* size = Card::create(w, "HUD Size", "Layout");
    size->add(sliderRow(size->bodyW(), "Scale", "status.scale",
        0.30f, 2.0f, 2, "x", 1.0f), 34.0f);
    size->add(sliderRow(size->bodyW(), "Opacity", "status.opacity",
        0.10f, 1.0f, 2, "", 1.0f), 34.0f);
    page.card(size);
}

// ============================================================================
// Overlays (search, theme, profiles, active modules)
// ============================================================================
void MobileShell::closeOverlay() {
    m_overlayKind = 0;
    if (auto input = m_searchInput.lock()) {
        input->unfocus();
        input->setCallback(nullptr);
        input->setEnterCallback(nullptr);
    }
    m_searchInput = {};
    m_searchScroll = {};
    if (m_overlay) {
        // Hide right away, free later: the call can come from a menu item that
        // is itself inside the overlay.
        auto* overlay = m_overlay;
        m_overlay = nullptr;
        disableSubtree(overlay);
        overlay->setVisible(false);
        geode::WeakRef<cocos2d::CCNode> ref(overlay);
        geode::Loader::get()->queueInMainThread([ref]() {
            if (auto node = ref.lock()) node->removeFromParent();
        });
    }
}

void MobileShell::openOverlay(int kind) {
    closeOverlay();
    m_overlayKind = kind;

    float w = m_size.width;
    float h = m_size.height;

    m_overlay = CCNode::create();
    m_overlay->setAnchorPoint({0.0f, 0.0f});
    m_overlay->setContentSize({w, h});
    m_overlay->setPosition({0.0f, 0.0f});
    m_mainLayer->addChild(m_overlay, 60);

    auto* dim = cocos2d::CCLayerColor::create({3, 3, 5, 170}, w, h);
    dim->setAnchorPoint({0.0f, 0.0f});
    dim->setPosition({0.0f, 0.0f});
    m_overlay->addChild(dim, 0);

    auto* dimMenu = CCMenu::create();
    dimMenu->setAnchorPoint({0.0f, 0.0f});
    dimMenu->setContentSize({w, h});
    m_overlay->addChild(dimMenu, 1);

    float panelW = std::min(408.0f, w - 24.0f);
    float panelH = std::min(216.0f, h - 24.0f);
    float panelX = (w - panelW) * 0.5f;
    float panelY = (h - panelH) * 0.5f;

    auto* panel = makeBox(panelW, panelH, kSheet, 255);
    panel->setAnchorPoint({0.0f, 0.0f});
    panel->setPosition({panelX, panelY});
    m_overlay->addChild(panel, 2);

    // Tapping the dimmed area outside the panel dismisses it; tapping the panel
    // itself must never fall through to that dismisser.
    auto addDismissZone = [&](float zx, float zy, float zw, float zh) {
        if (zw <= 0.5f || zh <= 0.5f) return;
        auto* hit = CCNode::create();
        hit->setContentSize({zw, zh});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
            this->closeOverlay();
        });
        item->m_scaleMultiplier = 1.0f;
        item->setPosition({zx + zw * 0.5f, zy + zh * 0.5f});
        dimMenu->addChild(item);
    };
    addDismissZone(0.0f, 0.0f, w, panelY);
    addDismissZone(0.0f, panelY + panelH, w, h - panelY - panelH);
    addDismissZone(0.0f, panelY, panelX, panelH);
    addDismissZone(panelX + panelW, panelY, w - panelX - panelW, panelH);

    char const* title = kind == 1 ? "Search" : kind == 2 ? "Theme" : kind == 3 ? "Profiles" : "Active Modules";
    char const* hint = kind == 1 ? "Tap to toggle - arrow jumps to the page"
                   : kind == 2 ? "Applies live to the whole menu"
                   : kind == 3 ? "Replaces the current module set"
                   : "Everything currently enabled";

    auto* titleLbl = makeLbl(title, 0.38f, kText, panelW - 60.0f);
    titleLbl->setAnchorPoint({0.0f, 0.5f});
    titleLbl->setPosition({14.0f, panelH - 17.0f});
    panel->addChild(titleLbl, 3);

    auto* hintLbl = makeLbl(hint, 0.38f, kMuted, panelW - 70.0f, "chatFont.fnt");
    hintLbl->setAnchorPoint({0.0f, 0.5f});
    hintLbl->setPosition({14.0f, panelH - 28.0f});
    panel->addChild(hintLbl, 3);

    auto* closeMenu = CCMenu::create();
    closeMenu->setAnchorPoint({0.0f, 0.0f});
    closeMenu->setContentSize({panelW, panelH});
    auto* closeBg = makeBox(20.0f, 20.0f, {28, 28, 35});
    if (auto* x = makeIcon("axis_ic_x.png"_spr, 9.0f, kSoft)) {
        closeBg->addChildAtPosition(x, Anchor::Center);
    }
    auto* closeItem = CCMenuItemExt::createSpriteExtra(closeBg, [this](CCObject*) {
        this->closeOverlay();
    });
    closeItem->setPosition({panelW - 22.0f, panelH - 20.0f});
    closeMenu->addChild(closeItem);
    panel->addChild(closeMenu, 4);

    addLine(panel, 12.0f, panelH - 40.0f, panelW - 24.0f, {255, 255, 255, 22});

    bool search = (kind == 1);
    float bodyTop = search ? 84.0f : 52.0f;
    float bodyW = panelW - 24.0f;
    float bodyH = std::max(40.0f, panelH - bodyTop - 10.0f);

    if (search) {
        float scale = 0.8f;
        auto* input = TextInput::create((bodyW + 6.0f) / scale, "Search modules...");
        if (input) {
            input->setScale(scale);
            input->setPosition({panelW * 0.5f, panelH - 56.0f});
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
    scroll->setPosition({12.0f, 10.0f});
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

        auto* row = CCNode::create();
        row->setAnchorPoint({0.0f, 0.0f});
        row->setContentSize({w, 32.0f});

        auto* nameLbl = makeLbl(entry.label, 0.31f, kText, w - 66.0f);
        nameLbl->setAnchorPoint({0.0f, 1.0f});
        nameLbl->setPosition({8.0f, 30.0f});
        row->addChild(nameLbl, 1);

        auto* descLbl = makeLbl(entry.desc, 0.36f, kDim, w - 70.0f, "chatFont.fnt");
        descLbl->setAnchorPoint({0.0f, 1.0f});
        descLbl->setPosition({8.0f, 20.0f});
        row->addChild(descLbl, 1);

        auto* sw = Switch::create();
        if (sw) {
            sw->setPosition({w - 40.0f, 9.0f});
            sw->setOn(Config::get().getBool(entry.key, false), false);
            row->addChild(sw, 2);
        }

        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({w, 32.0f});
        row->addChild(menu, 3);

        std::string key = entry.key;
        auto* hit = CCNode::create();
        hit->setContentSize({w - 44.0f, 32.0f});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, key, sw](CCObject*) {
            bool nv = !Config::get().getBool(key, false);
            applyBool(key, nv);
            if (sw) sw->setOn(nv, true);
            afterChange();
        });
        item->m_scaleMultiplier = 1.0f;
        item->setPosition({(w - 44.0f) * 0.5f, 16.0f});
        menu->addChild(item);

        int section = entry.section;
        auto* jump = CCNode::create();
        jump->setContentSize({24.0f, 32.0f});
        auto* arrow = makeIcon("axis_ic_chevron_right.png"_spr, 10.0f, kDim);
        if (arrow) {
            arrow->setPosition({10.0f, 16.0f});
            jump->addChild(arrow, 2);
        }
        auto* jumpItem = CCMenuItemExt::createSpriteExtra(jump, [this, section](CCObject*) {
            this->closeOverlay();
            this->selectSection(section);
        });
        jumpItem->m_scaleMultiplier = 1.0f;
        jumpItem->setPosition({w - 13.0f, 16.0f});
        menu->addChild(jumpItem);

        addLine(row, 8.0f, 0.0f, w - 16.0f, {255, 255, 255, 10});
        col->add(row, 32.0f, 2.0f);
        ++shown;
    }

    if (shown == 0) {
        col->add(noteRow(w, "No modules match that search.", 22.0f), 22.0f);
    }

    col->finalize();
    placeColumn(body, col);
}

void MobileShell::fillTheme(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 4.0f);
    if (!col) return;

    col->add(accentRow(w), 30.0f);
    col->add(sliderRow(w, "Panel Opacity", "interface.panel_opacity",
        0.70f, 1.0f, 2, "", 0.98f,
        [this](float) { this->applyPanelOpacity(); }), 34.0f);
    col->add(sliderRow(w, "Animation Speed", "home.anim_speed",
        0.25f, 2.0f, 2, "x", 1.0f), 34.0f);
    col->add(sliderRow(w, "FAB Scale", "home.floating_button.scale",
        0.50f, 1.50f, 2, "x", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }), 34.0f);
    col->add(sliderRow(w, "FAB Opacity", "home.floating_button.opacity",
        0.10f, 1.0f, 2, "", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }), 34.0f);
    col->add(actionRow(w, {
        {"Restore defaults", [this] {
            setAccent({0.0f, 0.898f, 1.0f, 1.0f});
            applyFloat("home.anim_speed", 1.0f);
            applyFloat("interface.panel_opacity", 0.98f);
            applyFloat("home.floating_button.scale", 1.0f);
            applyFloat("home.floating_button.opacity", 1.0f);
            axis::hacks::showQuickToast("Theme reset",
                axis::hacks::ToastIcon::Success, 0.8f);
            this->refreshChrome();
        }}
    }), 28.0f);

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
            applyFloat("home.floating_button.opacity", 0.9f);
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
    axis::hacks::showQuickToast("Profile applied", axis::hacks::ToastIcon::Success, 0.8f);
}

void MobileShell::fillProfiles(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 4.0f);
    if (!col) return;

    struct Profile { char const* name; char const* desc; };
    static Profile const profiles[] = {
        {"Legit / Safe",     "Safe Mode, CBS and StartPos - nothing flagged"},
        {"Practice",         "Hitbox on death, practice music, 0.75x speed"},
        {"Bot / Showcase",   "Block inputs, solid wave trail, visible ball"},
        {"Creator",          "Copy hack, object bypass, smooth editor trail"},
    };

    for (int i = 0; i < 4; ++i) {
        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({w, 40.0f});

        auto* bg = makeBox(w, 38.0f, kCard);
        bg->setPosition({w * 0.5f, 20.0f});
        menu->addChild(bg, 0);

        auto* nameLbl = makeLbl(profiles[i].name, 0.32f, kText, w - 60.0f);
        nameLbl->setAnchorPoint({0.0f, 1.0f});
        nameLbl->setPosition({12.0f, 36.0f});
        menu->addChild(nameLbl, 1);

        auto* descLbl = makeLbl(profiles[i].desc, 0.38f, kDim, w - 60.0f, "chatFont.fnt");
        descLbl->setAnchorPoint({0.0f, 1.0f});
        descLbl->setPosition({12.0f, 22.0f});
        menu->addChild(descLbl, 1);

        if (auto* arrow = makeIcon("axis_ic_chevron_right.png"_spr, 10.0f, kDim)) {
            arrow->setPosition({w - 16.0f, 20.0f});
            menu->addChild(arrow, 2);
        }

        auto* hit = CCNode::create();
        hit->setContentSize({w, 40.0f});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, i](CCObject*) {
            this->applyProfile(i);
        });
        item->m_scaleMultiplier = 1.0f;
        item->setPosition({w * 0.5f, 20.0f});
        menu->addChild(item, 3);

        col->add(menu, 40.0f, 4.0f);
    }

    col->finalize();
    placeColumn(body, col);
}

void MobileShell::fillActive(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 3.0f);
    if (!col) return;

    // Safe Mode stays pinned at the top: it is the one switch people look for.
    auto* safeRow = CCNode::create();
    safeRow->setAnchorPoint({0.0f, 0.0f});
    safeRow->setContentSize({w, 30.0f});

    auto* safeBg = makeBox(w, 28.0f, blend(kCard, kWarning, 0.10f));
    safeBg->setPosition({w * 0.5f, 15.0f});
    safeRow->addChild(safeBg, 0);

    auto* safeLbl = makeLbl("Safe Mode", 0.31f, kText);
    safeLbl->setAnchorPoint({0.0f, 0.5f});
    safeLbl->setPosition({12.0f, 15.0f});
    safeRow->addChild(safeLbl, 1);

    auto* safeSw = Switch::create();
    if (safeSw) {
        safeSw->setPosition({w - 36.0f, 8.0f});
        safeSw->setOn(Config::get().getBool("cheat_safety.safe_mode", false), false);
        safeRow->addChild(safeSw, 2);
    }

    auto* safeMenu = CCMenu::create();
    safeMenu->setAnchorPoint({0.0f, 0.0f});
    safeMenu->setContentSize({w, 30.0f});
    auto* safeHit = CCNode::create();
    safeHit->setContentSize({w - 44.0f, 30.0f});
    auto* safeItem = CCMenuItemExt::createSpriteExtra(safeHit, [this, safeSw](CCObject*) {
        bool nv = !Config::get().getBool("cheat_safety.safe_mode", false);
        applyBool("cheat_safety.safe_mode", nv);
        if (safeSw) safeSw->setOn(nv, true);
        afterChange();
    });
    safeItem->m_scaleMultiplier = 1.0f;
    safeItem->setPosition({(w - 44.0f) * 0.5f, 15.0f});
    safeMenu->addChild(safeItem);
    safeRow->addChild(safeMenu, 3);
    col->add(safeRow, 30.0f, 6.0f);

    auto active = Config::get().getActiveCheatNames();
    if (active.empty()) {
        auto* empty = CCNode::create();
        empty->setAnchorPoint({0.0f, 0.0f});
        empty->setContentSize({w, 30.0f});
        auto* bg = makeBox(w, 30.0f, blend(kCard, kSuccess, 0.12f));
        bg->setPosition({w * 0.5f, 15.0f});
        empty->addChild(bg, 0);
        auto* lbl = makeLbl("Nothing active - the mod is idle", 0.40f, kSuccess, w - 20.0f, "chatFont.fnt");
        empty->addChildAtPosition(lbl, Anchor::Center);
        col->add(empty, 30.0f, 4.0f);
    } else {
        int shown = 0;
        for (auto const& name : active) {
            if (shown >= 14) break;
            auto* row = CCNode::create();
            row->setAnchorPoint({0.0f, 0.0f});
            row->setContentSize({w, 24.0f});

            auto* bg = makeBox(w, 24.0f, kCard);
            bg->setPosition({w * 0.5f, 12.0f});
            row->addChild(bg, 0);

            auto* dot = makeBox(5.0f, 5.0f, kSuccess);
            dot->setPosition({12.0f, 12.0f});
            row->addChild(dot, 1);

            auto* lbl = makeLbl(name, 0.30f, kText, w - 40.0f);
            lbl->setAnchorPoint({0.0f, 0.5f});
            lbl->setPosition({22.0f, 12.0f});
            row->addChild(lbl, 1);

            col->add(row, 24.0f, 2.0f);
            ++shown;
        }
        if (active.size() > 14) {
            col->add(noteRow(w, fmt::format("+{} more", active.size() - 14), 18.0f), 18.0f);
        }
    }

    col->add(actionRow(w, {
        {"Disable all", [this] {
            Config::get().disableAllFlaggedCheats();
            Config::get().markDirty();
            afterChange();
            axis::hacks::showQuickToast("Flagged modules disabled",
                axis::hacks::ToastIcon::Success, 0.9f);
            this->openOverlay(4);
        }}
    }), 26.0f, 6.0f);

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
