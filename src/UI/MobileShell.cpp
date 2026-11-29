// ============================================================================
// Axis Mobile 1.1 — Android landscape shell
// ----------------------------------------------------------------------------
// Faithful Cocos2d implementation of the "Axis Mobile UI Prototype" HTML:
//   flat #050506 stage, slim 9-section navigation rail, compact topbar with
//   search / theme / profiles / close, two-column card grid, spring switches,
//   touch sliders, quick-access chips, segmented controls, bottom telemetry
//   bar and slide-over sheets (search, theme, profiles, active modules).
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

namespace {

// ============================================================================
// Design tokens (mirrors the prototype CSS custom properties)
// ============================================================================
cocos2d::ccColor3B const kStage   {5, 5, 6};
cocos2d::ccColor3B const kPanel   {10, 10, 12};
cocos2d::ccColor3B const kRail    {18, 18, 21};
cocos2d::ccColor3B const kCard    {24, 24, 28};
cocos2d::ccColor3B const kSheet   {19, 19, 25};
cocos2d::ccColor3B const kTrack   {39, 39, 49};
cocos2d::ccColor3B const kBorder  {42, 42, 48};
cocos2d::ccColor3B const kText    {232, 232, 237};
cocos2d::ccColor3B const kDim     {139, 139, 150};
cocos2d::ccColor3B const kMuted   {93, 93, 105};
cocos2d::ccColor3B const kSuccess {0, 230, 118};
cocos2d::ccColor3B const kDanger  {255, 59, 92};
cocos2d::ccColor3B const kWarning {255, 171, 0};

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

// 1 = prototype speed, >1 slower (animSpeed config semantics).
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
    auto* spr = cocos2d::CCSprite::create(path);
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
        lbl->limitLabelWidth(maxWidth, scale, std::min(scale, 0.14f));
    } else {
        lbl->setScale(scale);
    }
    lbl->setColor(col);
    return lbl;
}

void addHairline(CCNode* parent, float x, float y, float w, cocos2d::ccColor4B col) {
    if (!parent) return;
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

void applyInt(std::string const& key, int val) {
    auto& cfg = Config::get();
    cfg.setInt(key, val);
    cfg.syncFastCache();
    cfg.markDirty();
}

// ============================================================================
// Spring switch (prototype .switch)
// ============================================================================
class ShellSwitch : public cocos2d::CCNode {
public:
    static ShellSwitch* create() {
        auto* ret = new ShellSwitch();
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
        m_track->setColor(on ? accentCol() : cocos2d::ccColor3B{43, 43, 52});
        m_track->setOpacity(on ? 235 : 255);
        cocos2d::CCPoint target{on ? 14.0f : 6.0f, 5.5f};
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
    cocos2d::CCSprite* m_knob = nullptr;
    bool m_on = false;

    bool initSwitch() {
        if (!cocos2d::CCNode::init()) return false;
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({20.0f, 11.0f});

        m_track = makeBox(20.0f, 11.0f, kTrack);
        m_track->setPosition({10.0f, 5.5f});
        this->addChild(m_track, 1);

        m_knob = cocos2d::CCSprite::create("sliderthumb.png");
        if (!m_knob) m_knob = cocos2d::CCSprite::createWithSpriteFrameName("GJ_button_01.png");
        if (m_knob) {
            auto sz = m_knob->getContentSize();
            float maxDim = std::max(sz.width, sz.height);
            if (maxDim > 0.01f) m_knob->setScale(8.0f / maxDim);
            m_knob->setColor({255, 255, 255});
            this->addChild(m_knob, 2);
        }
        setOn(false, false);
        return true;
    }
};

// ============================================================================
// Touch slider (prototype .slider-control)
// ============================================================================
class ShellSlider : public cocos2d::CCLayer {
public:
    static ShellSlider* create(float width, float minV, float maxV, float value,
                               std::function<void(float)> onChange) {
        auto* ret = new ShellSlider();
        if (ret && ret->initSlider(width, minV, maxV, value, std::move(onChange))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float getValue() const {
        return m_min + (m_max - m_min) * m_t;
    }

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

    bool initSlider(float width, float minV, float maxV, float value, std::function<void(float)> onChange) {
        if (!cocos2d::CCLayer::init()) return false;
        m_w = std::max(30.0f, width);
        m_min = minV;
        m_max = maxV;
        m_onChange = std::move(onChange);

        this->ignoreAnchorPointForPosition(false);
        this->setContentSize({m_w, 12.0f});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-129);

        auto* track = makeBox(m_w, 4.0f, kTrack);
        track->setPosition({m_w * 0.5f, 6.0f});
        this->addChild(track, 1);

        m_fill = makeBox(m_w, 4.0f, accentCol());
        m_fill->setAnchorPoint({0.0f, 0.5f});
        m_fill->setPosition({0.0f, 6.0f});
        this->addChild(m_fill, 2);

        m_knob = makeBox(11.0f, 11.0f, accentCol());
        this->addChild(m_knob, 3);
        auto* core = makeBox(7.0f, 7.0f, {255, 255, 255});
        m_knob->addChildAtPosition(core, Anchor::Center);

        this->setValue(value);
        return true;
    }

    void refresh() {
        if (!m_fill || !m_knob) return;
        float x = m_w * m_t;
        m_fill->setContentSize({std::max(2.0f, x), 4.0f});
        m_fill->setColor(accentCol());
        m_knob->setPosition({x, 6.0f});
    }

    void updateFrom(float localX) {
        m_t = std::clamp(localX / m_w, 0.0f, 1.0f);
        refresh();
        if (m_onChange) m_onChange(getValue());
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch || !this->isVisible() || !this->isTouchEnabled()) return false;
        cocos2d::CCPoint local = this->convertToNodeSpace(touch->getLocation());
        if (local.x < -8.0f || local.x > m_w + 8.0f || local.y < -4.0f || local.y > 16.0f) {
            return false;
        }
        m_drag = true;
        updateFrom(local.x);
        return true;
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag || !touch) return;
        cocos2d::CCPoint local = this->convertToNodeSpace(touch->getLocation());
        updateFrom(local.x);
    }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag || !touch) {
            m_drag = false;
            return;
        }
        m_drag = false;
        cocos2d::CCPoint local = this->convertToNodeSpace(touch->getLocation());
        updateFrom(local.x);
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        m_drag = false;
    }
};

// ============================================================================
// Card (prototype .card) with a top-down row stack
// ============================================================================
class ShellCard : public cocos2d::CCNode {
public:
    static ShellCard* create(float width, std::string const& title, std::string const& pill = "") {
        auto* ret = new ShellCard();
        if (ret && ret->initCard(width, title, pill)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float bodyWidth() const { return m_bodyW; }

    ShellCard* add(CCNode* node, float height, float gap = 3.0f) {
        if (!node) return this;
        node->setAnchorPoint({0.0f, 0.0f});
        if (node->getContentSize().height <= 0.5f) node->setContentSize({m_bodyW, height});
        node->setPosition({0.0f, -(m_cursor + height)});
        m_host->addChild(node);
        m_cursor += height + gap;
        m_lastGap = gap;
        return this;
    }

    void build() {
        constexpr float kPad = 6.0f;
        constexpr float kHeaderH = 12.0f;
        float bodyH = std::max(0.0f, m_cursor - m_lastGap);
        float total = kPad + kHeaderH + 3.0f + bodyH + kPad;
        this->setContentSize({m_w, total});
        m_bg->setContentSize({m_w, total});
        m_bg->setPosition({m_w * 0.5f, total * 0.5f});

        if (auto* children = m_host->getChildren()) {
            for (unsigned int i = 0; i < children->count(); ++i) {
                auto* ch = static_cast<CCNode*>(children->objectAtIndex(i));
                if (ch) ch->setPositionY(ch->getPositionY() + bodyH);
            }
        }
        m_host->setContentSize({m_bodyW, bodyH});
        m_host->setPosition({kPad, kPad});

        if (m_title) m_title->setPosition({kPad, total - kPad - 6.0f});
        if (m_pillBg) {
            m_pillBg->setPosition({m_w - kPad - m_pillW * 0.5f, total - kPad - 6.0f});
        }
        addHairline(this, kPad, total - kPad - kHeaderH, m_w - kPad * 2.0f, {255, 255, 255, 16});
    }

protected:
    float m_w = 100.0f;
    float m_bodyW = 100.0f;
    float m_cursor = 0.0f;
    float m_lastGap = 0.0f;
    float m_pillW = 0.0f;
    NineSlice* m_bg = nullptr;
    NineSlice* m_pillBg = nullptr;
    CCLabelBMFont* m_title = nullptr;
    CCNode* m_host = nullptr;

    bool initCard(float width, std::string const& title, std::string const& pill) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(80.0f, width);
        m_bodyW = m_w - 12.0f;

        m_bg = makeBox(m_w, 40.0f, kCard);
        m_bg->setPosition({m_w * 0.5f, 20.0f});
        this->addChild(m_bg, 0);

        m_title = makeLbl(title, 0.34f, kText, m_w - 50.0f);
        m_title->setAnchorPoint({0.0f, 0.5f});
        this->addChild(m_title, 2);

        if (!pill.empty()) {
            auto* pillLbl = makeLbl(pill, 0.24f, kDim);
            m_pillW = std::max(14.0f, pillLbl->getScaledContentSize().width + 10.0f);
            m_pillBg = makeBox(m_pillW, 9.0f, {255, 255, 255}, 22);
            this->addChild(m_pillBg, 2);
            m_pillBg->addChildAtPosition(pillLbl, Anchor::Center);
        }

        m_host = CCNode::create();
        this->addChild(m_host, 1);
        return true;
    }
};

// ============================================================================
// Two-column responsive grid (prototype .cards)
// ============================================================================
class ShellGrid : public cocos2d::CCNode {
public:
    static ShellGrid* create(float width, float gap = 6.0f) {
        auto* ret = new ShellGrid();
        if (ret && ret->initGrid(width, gap)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float columnWidth() const { return m_colW; }

    ShellCard* makeCard(std::string const& title, std::string const& pill = "") {
        return ShellCard::create(m_colW, title, pill);
    }

    void place(ShellCard* card, bool span2 = false) {
        if (!card) return;
        card->build();
        float h = card->getContentSize().height;
        float y = span2 ? std::max(m_left, m_right) : (m_left <= m_right ? m_left : m_right);
        float x = span2 ? 0.0f : (m_left <= m_right ? 0.0f : m_colW + m_gap);
        card->setAnchorPoint({0.0f, 1.0f});
        card->setPosition({x, -y});
        this->addChild(card);
        if (span2) {
            m_left = y + h + m_gap;
            m_right = m_left;
        } else if (x < 1.0f) {
            m_left = y + h + m_gap;
        } else {
            m_right = y + h + m_gap;
        }
        m_h = std::max(m_left, m_right);
    }

    void finalize() {
        if (auto* children = this->getChildren()) {
            for (unsigned int i = 0; i < children->count(); ++i) {
                auto* ch = static_cast<CCNode*>(children->objectAtIndex(i));
                if (ch) ch->setPositionY(ch->getPositionY() + m_h);
            }
        }
        this->setContentSize({m_w, m_h});
    }

protected:
    float m_w = 100.0f;
    float m_gap = 6.0f;
    float m_colW = 47.0f;
    float m_left = 0.0f;
    float m_right = 0.0f;
    float m_h = 0.0f;

    bool initGrid(float width, float gap) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(80.0f, width);
        m_gap = gap;
        m_colW = (m_w - m_gap) * 0.5f;
        this->setAnchorPoint({0.0f, 1.0f});
        return true;
    }
};

// ============================================================================
// Reusable rows
// ============================================================================
CCNode* rowToggle(float w, std::string const& label, std::string const& key,
                  std::string const& desc = "", bool hasOptions = false, bool modTag = false) {
    float h = desc.empty() ? 16.0f : 22.0f;
    float gearW = hasOptions ? 12.0f : 0.0f;
    float hitW = std::max(24.0f, w - gearW);

    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});

    bool state = Config::get().getBool(key, false);

    auto* nameLbl = makeLbl(label, 0.33f, state ? kText : cocos2d::ccColor3B{200, 200, 210}, hitW - 26.0f);
    nameLbl->setAnchorPoint({0.0f, desc.empty() ? 0.5f : 1.0f});
    nameLbl->setPosition({0.0f, desc.empty() ? h * 0.5f : h - 0.5f});
    menu->addChild(nameLbl, 2);

    if (modTag) {
        float nameW = nameLbl->getScaledContentSize().width;
        auto* tag = makeBox(15.0f, 7.0f, {58, 22, 32});
        tag->setAnchorPoint({0.0f, 0.5f});
        tag->setPosition({nameLbl->getPositionX() + nameW + 3.0f, nameLbl->getPositionY()});
        menu->addChild(tag, 2);
        auto* tagLbl = makeLbl("MOD", 0.19f, kDanger);
        tag->addChildAtPosition(tagLbl, Anchor::Center);
    }

    if (!desc.empty()) {
        auto* descLbl = makeLbl(desc, 0.46f, kDim, hitW - 24.0f, "chatFont.fnt");
        descLbl->setAnchorPoint({0.0f, 1.0f});
        descLbl->setPosition({0.0f, h - 9.0f});
        menu->addChild(descLbl, 2);
    }

    auto* sw = ShellSwitch::create();
    if (sw) {
        sw->setPosition({hitW - 21.0f, desc.empty() ? (h - 11.0f) * 0.5f : 2.0f});
        sw->setOn(state, false);
        menu->addChild(sw, 3);
    }

    auto* tapZone = CCNode::create();
    tapZone->setContentSize({hitW, h});
    auto* tapItem = CCMenuItemExt::createSpriteExtra(tapZone, [key, sw](CCObject*) {
        bool nv = !Config::get().getBool(key, false);
        applyBool(key, nv);
        if (sw) sw->setOn(nv, true);
    });
    tapItem->m_scaleMultiplier = 1.0f;
    tapItem->setPosition({hitW * 0.5f, h * 0.5f});
    menu->addChild(tapItem, 4);

    if (hasOptions) {
        auto* gearSpr = makeIcon("axis_ic_settings.png"_spr, 10.0f, accentCol());
        if (gearSpr) {
            auto* gearBtn = CCMenuItemExt::createSpriteExtra(gearSpr, [key, label](CCObject*) {
                openHackOptionsPopup(key, label);
            });
            gearBtn->setPosition({w - 5.0f, h * 0.5f});
            menu->addChild(gearBtn, 5);
        }
    }

    addHairline(menu, 0.0f, 0.0f, w, {255, 255, 255, 12});
    return menu;
}

CCNode* rowSlider(float w, std::string const& label, std::string const& key,
                  float minV, float maxV, int decimals, std::string const& suffix,
                  float defaultVal, std::function<void(float)> onChange = nullptr) {
    constexpr float h = 29.0f;
    auto* node = CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    auto* nameLbl = makeLbl(label, 0.30f, kDim, w - 54.0f);
    nameLbl->setAnchorPoint({0.0f, 0.5f});
    nameLbl->setPosition({0.0f, h - 5.0f});
    node->addChild(nameLbl, 2);

    float cur = std::clamp(Config::get().getFloat(key, defaultVal), minV, maxV);
    auto fmt = [decimals, suffix](float v) {
        return fmt::format("{:.{}f}{}", v, decimals, suffix);
    };

    auto* valLbl = makeLbl(fmt(cur), 0.30f, accentCol());
    valLbl->setAnchorPoint({1.0f, 0.5f});
    valLbl->setPosition({w, h - 5.0f});
    node->addChild(valLbl, 2);

    auto* slider = ShellSlider::create(w, minV, maxV, cur, [key, fmt, valLbl, onChange](float v) {
        applyFloat(key, v);
        if (valLbl) valLbl->setString(fmt(v).c_str());
        if (onChange) onChange(v);
    });
    if (slider) {
        slider->setPosition({0.0f, 1.0f});
        node->addChild(slider, 1);
    }
    return node;
}

CCNode* rowActions(float w, std::vector<std::pair<std::string, std::function<void()>>> actions) {
    constexpr float h = 19.0f;
    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});
    if (actions.empty()) return menu;

    float gap = 4.0f;
    float btnW = (w - gap * static_cast<float>(actions.size() - 1)) / static_cast<float>(actions.size());

    for (size_t i = 0; i < actions.size(); ++i) {
        auto* bg = makeBox(btnW, h - 2.0f, kRail);
        bg->setColor({28, 28, 35});
        auto* lbl = makeLbl(actions[i].first, 0.28f, kText, btnW - 8.0f);
        bg->addChildAtPosition(lbl, Anchor::Center);
        auto cb = actions[i].second;
        auto* item = CCMenuItemExt::createSpriteExtra(bg, [cb](CCObject*) {
            if (cb) cb();
        });
        item->setPosition({btnW * 0.5f + static_cast<float>(i) * (btnW + gap), h * 0.5f});
        menu->addChild(item, 2);
    }
    return menu;
}

CCNode* rowNote(float w, std::string const& text, float h = 14.0f) {
    auto* node = CCNode::create();
    node->setContentSize({w, h});
    auto* lbl = makeLbl(text, 0.46f, kMuted, w - 4.0f, "chatFont.fnt");
    lbl->setAnchorPoint({0.0f, 0.5f});
    lbl->setPosition({0.0f, h * 0.5f});
    node->addChild(lbl, 1);
    return node;
}

// Quick access chips — wraps into rows and keeps its own active visuals.
class ShellChips : public cocos2d::CCNode {
public:
    struct Chip {
        std::string label;
        std::string key;
        std::function<std::string()> meta;
    };

    static ShellChips* create(float width, std::vector<Chip> chips) {
        auto* ret = new ShellChips();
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
                entry.bg->setColor(on ? blend(kCard, accentCol(), 0.16f) : kCard);
                entry.bg->setOpacity(on ? 235 : 255);
            }
            if (entry.lbl) entry.lbl->setColor(on ? accentCol() : kDim);
            if (entry.dot) entry.dot->setColor(on ? accentCol() : cocos2d::ccColor3B{72, 72, 86});
            if (entry.meta && entry.metaLbl) {
                entry.metaLbl->setString(entry.meta().c_str());
            }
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
    float m_used = 0.0f;

    bool initChips(float width, std::vector<Chip> chips) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(60.0f, width);
        this->setAnchorPoint({0.0f, 0.0f});

        constexpr float kChipH = 18.0f;
        constexpr float kGap = 4.0f;
        float x = 0.0f;
        float y = 0.0f;

        for (auto& chip : chips) {
            if (chip.key.empty()) continue;
            auto* label = makeLbl(chip.label, 0.29f, kDim);
            float labelW = label->getScaledContentSize().width;
            float metaW = chip.meta ? 20.0f : 0.0f;
            float chipW = labelW + metaW + 24.0f;
            if (x > 0.0f && x + chipW > m_w) {
                x = 0.0f;
                y += kChipH + kGap;
            }

            bool on = Config::get().getBool(chip.key, false);
            auto* bg = makeBox(chipW, kChipH, on ? blend(kCard, accentCol(), 0.16f) : kCard);
            bg->setPosition({x + chipW * 0.5f, y + kChipH * 0.5f});
            this->addChild(bg, 1);

            auto* dot = makeBox(4.0f, 4.0f, on ? accentCol() : cocos2d::ccColor3B{72, 72, 86});
            dot->setPosition({7.0f, kChipH * 0.5f});
            bg->addChild(dot, 1);

            label->setAnchorPoint({0.0f, 0.5f});
            label->setPosition({13.0f, kChipH * 0.5f});
            label->setColor(on ? accentCol() : kDim);
            bg->addChild(label, 2);

            CCLabelBMFont* metaLbl = nullptr;
            if (chip.meta) {
                metaLbl = makeLbl(chip.meta(), 0.24f, on ? accentCol() : kDim);
                metaLbl->setAnchorPoint({1.0f, 0.5f});
                metaLbl->setPosition({chipW - 6.0f, kChipH * 0.5f});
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
            auto cb = [this, tapKey](CCObject*) {
                bool nv = !Config::get().getBool(tapKey, false);
                applyBool(tapKey, nv);
                this->refresh();
            };
            auto* hit = CCNode::create();
            hit->setContentSize({chipW, kChipH});
            auto* item = CCMenuItemExt::createSpriteExtra(hit, cb);
            item->m_scaleMultiplier = 1.0f;
            auto* menu = CCMenu::create();
            menu->setContentSize({chipW, kChipH});
            item->setPosition({chipW * 0.5f, kChipH * 0.5f});
            menu->addChild(item);
            menu->setPosition({x, y});
            menu->setAnchorPoint({0.0f, 0.0f});
            this->addChild(menu, 3);

            x += chipW + kGap;
        }

        m_used = y + kChipH;
        this->setContentSize({m_w, m_used});
        return true;
    }
};

// ============================================================================
// Live speed readout (prototype metronome)
// ============================================================================
class ShellSpeedMeter : public cocos2d::CCNode {
public:
    static ShellSpeedMeter* create(float width) {
        auto* ret = new ShellSpeedMeter();
        if (ret && ret->initMeter(width)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void update(float dt) override {
        float speed = Config::get().getBool("speedhack.enabled", false)
            ? std::clamp(Config::get().getFloat("speedhack.speed", 1.0f), 0.05f, 5.0f)
            : 1.0f;
        if (m_value) {
            m_value->setString(fmt::format("{:.2f}x", speed).c_str());
            m_value->setColor(Config::get().getBool("speedhack.enabled", false) ? accentCol() : kDim);
        }
        m_phase += dt * speed * 2.6f;
        int lit = static_cast<int>(m_phase) % 8;
        for (int i = 0; i < 8; ++i) {
            if (!m_bars[i]) continue;
            bool on = (i == lit);
            m_bars[i]->setColor(on ? accentCol() : cocos2d::ccColor3B{36, 36, 46});
            m_bars[i]->setOpacity(on ? 255 : 255);
        }
    }

protected:
    CCLabelBMFont* m_value = nullptr;
    std::array<NineSlice*, 8> m_bars{};
    float m_phase = 0.0f;

    bool initMeter(float width) {
        if (!cocos2d::CCNode::init()) return false;
        constexpr float h = 43.0f;
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({width, h});

        auto* box = makeBox(width, h - 2.0f, {17, 17, 22});
        box->setPosition({width * 0.5f, (h - 2.0f) * 0.5f});
        this->addChild(box, 0);

        auto* cap = makeLbl("Ritmo simulato", 0.44f, kDim, width - 80.0f, "chatFont.fnt");
        cap->setAnchorPoint({0.0f, 0.5f});
        cap->setPosition({8.0f, h - 10.0f});
        this->addChild(cap, 1);

        m_value = makeLbl("1.00x", 0.56f, accentCol());
        m_value->setAnchorPoint({1.0f, 0.5f});
        m_value->setPosition({width - 8.0f, h - 12.0f});
        this->addChild(m_value, 1);

        float barW = (width - 16.0f - 7.0f * 4.0f) / 8.0f;
        for (int i = 0; i < 8; ++i) {
            m_bars[i] = makeBox(barW, 4.0f, {36, 36, 46});
            m_bars[i]->setPosition({8.0f + static_cast<float>(i) * (barW + 4.0f) + barW * 0.5f, 8.0f});
            this->addChild(m_bars[i], 2);
        }

        this->scheduleUpdate();
        return true;
    }
};

// ============================================================================
// Section definitions (prototype TABS)
// ============================================================================
struct SectionDef {
    char const* label;
    char const* title;
    char const* sub;
    std::string icon;
};

std::vector<SectionDef> const& sections() {
    static std::vector<SectionDef> const defs = {
        {"Home",    "Home",             "Accesso rapido e controlli principali", "axis_ic_layout_grid.png"_spr},
        {"Play",    "Gameplay",         "Sicurezza, Practice e collisioni",      "axis_ic_gamepad_2.png"_spr},
        {"Speed",   "Speedhack",        "Velocita, TPS e Frame Stepper",         "axis_ic_gauge.png"_spr},
        {"Bot",     "Bot & Macros",     "Registrazione, replay e libreria",      "axis_ic_bot.png"_spr},
        {"Look",    "Cosmetic",         "Pulizia visiva e stile player",         "axis_ic_palette.png"_spr},
        {"Edit",    "Creator",          "Strumenti e limiti editor",             "axis_ic_hammer.png"_spr},
        {"Bypass",  "Bypass",           "Sblocchi client e restrizioni",         "axis_ic_lock_open.png"_spr},
        {"UI",      "Interface",        "Tema, animazioni e pulsante FAB",       "axis_ic_settings.png"_spr},
        {"Touch",   "Touch & Controls", "Widget touch e HUD in gioco",           "axis_ic_timer.png"_spr},
    };
    return defs;
}

// Searchable module registry (label / key / section index / description)
struct CatalogEntry {
    char const* label;
    char const* key;
    int section;
    char const* desc;
};

std::vector<CatalogEntry> const& catalog() {
    static std::vector<CatalogEntry> const entries = {
        {"Noclip", "level.noclip", 1, "Ignora le collisioni mortali"},
        {"Noclip Limits", "level.noclip_limits", 1, "Auto-reset su accuratezza o morti"},
        {"Show Hitboxes", "level.show_hitboxes", 1, "Collisioni solidi e hazard"},
        {"Hitboxes on Death", "level.show_hitboxes_on_death", 1, "Hitbox al momento della morte"},
        {"Hitbox Trail", "level.show_hitboxes_trail", 1, "Scia persistente delle hitbox"},
        {"Show Layout", "level.show_layout", 4, "Livello in modalita layout"},
        {"Show Trajectory", "level.show_trajectory", 1, "Traiettoria wave e ship"},
        {"Click Between Frames", "level.cbf", 1, "Input sub-tick (CBS)"},
        {"Frame Stepper", "level.frame_stepper", 2, "Avanza un frame alla volta"},
        {"StartPos Switcher", "level.startpos_switcher", 1, "Scorri gli StartPos"},
        {"Smart StartPos", "level.smart_startpos", 1, "Ripristina gamemode e speed"},
        {"Practice Music", "level.practice_music", 1, "Musica originale in Practice"},
        {"Auto Clicker", "level.auto_clicker", 1, "Click automatico ritmato"},
        {"Auto Kill", "level.auto_kill", 1, "Reset automatico a una percentuale"},
        {"Auto Pickup Coins", "level.auto_pickup_coins", 1, "Raccoglie le monete utente"},
        {"Respawn Time", "level.respawn_time", 1, "Ritardo di respawn personalizzato"},
        {"Random Seed", "level.random_seed", 1, "Seed fisica bloccata"},
        {"No Collision", "level.no_collision", 1, "Disattiva categorie di collisione"},
        {"Hitbox Multiplier", "level.hitbox_multiplier", 1, "Moltiplica le hitbox"},
        {"Force Platformer", "level.force_platformer", 1, "Forza la modalita platformer"},
        {"Confirm Exit", "level.confirm_exit", 1, "Chiedi conferma prima di uscire"},
        {"Speedhack", "speedhack.enabled", 2, "Moltiplicatore velocita motore"},
        {"Speedhack Audio", "speedhack.audio", 2, "Sincronizza il pitch FMOD"},
        {"Gameplay Only", "speedhack.gameplay_only", 2, "Solo durante il gameplay"},
        {"Classic Speedhack", "speedhack.classic", 2, "Modo classico senza pitch"},
        {"Physics TPS", "display.physics_tps", 2, "Tickrate fisico override"},
        {"Lock Delta", "display.lock_delta", 2, "Blocca il delta fisico"},
        {"Macro Playback", "replay.state", 3, "Riproduzione macro"},
        {"Macro Block Inputs", "replay.block_inputs", 3, "Ignora input durante il replay"},
        {"Macro Randomness", "replay.allow_randomness", 3, "Consenti varianza fisica"},
        {"Macro Auto Save", "replay.auto_save", 3, "Salva a fine registrazione"},
        {"Solid Wave Trail", "cosmetic.solid_wave_trail", 4, "Scia wave solida"},
        {"No Wave Trail", "cosmetic.no_wave_trail", 4, "Rimuove la scia wave"},
        {"No Particles", "cosmetic.no_particles", 4, "Rimuove le particelle"},
        {"No Glow", "cosmetic.no_glow", 4, "Rimuove il glow"},
        {"No Pulse", "cosmetic.no_pulse", 4, "Disattiva le pulsazioni"},
        {"No Shaders", "cosmetic.no_shaders", 4, "Disattiva gli shader"},
        {"Hide Player", "cosmetic.hide_player", 4, "Nasconde il player"},
        {"Accurate Percentage", "cosmetic.accurate_percentage", 4, "Percentuale precisa"},
        {"Copy Hack", "creator.copy_hack", 5, "Copia livelli online"},
        {"Verify Hack", "creator.verify_hack", 5, "Pubblica senza verifica"},
        {"Level Edit", "creator.level_edit", 5, "Editor su livelli online"},
        {"Custom Object Bypass", "creator.custom_object_bypass", 5, "Nessun limite Custom Object"},
        {"Free Scroll", "creator.free_scroll", 5, "Scorri oltre la tela"},
        {"Hide Grid", "creator.hide_grid", 5, "Nasconde la griglia editor"},
        {"Smooth Editor Trail", "creator.smooth_editor_trail", 5, "Scia fluida in editor"},
        {"Unlock Icons", "bypass.unlock_icons", 6, "Sblocca icone e colori"},
        {"Main Levels", "bypass.main_levels", 6, "Sblocca i livelli ufficiali"},
        {"Slider Limit", "bypass.slider_limit", 6, "Valori fuori scala"},
        {"Text Length", "bypass.text_length", 6, "Testi oltre il limite"},
        {"Anti Kick", "bypass.anti_kick", 6, "Evita kick automatici"},
        {"Safe Mode", "cheat_safety.safe_mode", 0, "Blocca il salvataggio progressi"},
        {"Auto Safe Mode", "cheat_safety.auto_safe_mode", 0, "Protezione automatica"},
        {"FPS Counter", "status.fps", 0, "FPS live nella HUD"},
        {"CPS Counter", "status.cps", 0, "Click al secondo e totali"},
        {"Best Run", "status.best_run", 0, "Miglior percentuale sessione"},
        {"Noclip Accuracy", "status.noclip_accuracy", 0, "Precisione Noclip nella HUD"},
        {"Macro Status", "status.replay_state", 3, "Stato Bot nella HUD"},
        {"Hide HUD", "status.hide", 8, "Nasconde tutte le etichette"},
        {"StartPos Arrows", "level.startpos_switcher.classic_ui", 8, "Frecce touch su schermo"},
        {"Floating Button", "home.floating_button", 7, "Pulsante flottante Axis"},
        {"FAB In Gameplay", "home.floating_button.show_in_level", 7, "Mostra il FAB in livello"},
        {"FAB Allow Drag", "home.floating_button.allow_drag", 7, "Sposta liberamente il FAB"},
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

// ============================================================================
// Main shell
// ============================================================================
class MobileShell;

} // anonymous namespace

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

    static constexpr float kRailW = 44.0f;
    static constexpr float kTopH = 26.0f;
    static constexpr float kTeleH = 15.0f;

    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }
    void closeNow();
    void onClose(CCObject* sender) override;

protected:
    bool m_closing = false;
    bool m_closed = false;
    int m_tab = 0;

    cocos2d::CCNode* m_railHost = nullptr;
    cocos2d::CCNode* m_railItems = nullptr;
    NineSlice* m_railIndicator = nullptr;
    std::vector<NineSlice*> m_tabBgs;
    std::vector<CCLabelBMFont*> m_tabLabels;
    std::vector<cocos2d::CCSprite*> m_tabIcons;
    NineSlice* m_statusBg = nullptr;
    CCLabelBMFont* m_statusLbl = nullptr;

    CCLabelBMFont* m_titleLbl = nullptr;
    CCLabelBMFont* m_subLbl = nullptr;
    NineSlice* m_panelBg = nullptr;
    cocos2d::CCNode* m_contentHost = nullptr;
    CCLabelBMFont* m_teleLive = nullptr;
    CCLabelBMFont* m_teleStats = nullptr;
    float m_teleAccum = 0.0f;

    cocos2d::CCNode* m_sheetHost = nullptr;
    geode::WeakRef<ScrollLayer> m_searchScroll;
    int m_sheetKind = 0; // 0 none, 1 search, 2 theme, 3 profiles, 4 active
    geode::WeakRef<TextInput> m_searchInput;
    std::string m_searchQuery;

    bool initShell();
    void update(float dt) override;
    void buildRail();
    void buildTopbar();
    void buildTelemetry();
    void selectTab(int idx, bool animate = true);
    void rebuildContent(bool animate = true);
    void refreshRail();
    void refreshTelemetry();
    void refreshChrome();
    void applyPanelOpacity();

    void buildHome(ShellGrid& grid);
    void buildGameplay(ShellGrid& grid);
    void buildSpeed(ShellGrid& grid);
    void buildBot(ShellGrid& grid);
    void buildCosmetic(ShellGrid& grid);
    void buildCreator(ShellGrid& grid);
    void buildBypass(ShellGrid& grid);
    void buildInterface(ShellGrid& grid);
    void buildControls(ShellGrid& grid);

    void openSheet(int kind);
    void closeSheet();
    void fillSearchSheet(cocos2d::CCNode* body, float w);
    void fillThemeSheet(cocos2d::CCNode* body, float w);
    void fillProfilesSheet(cocos2d::CCNode* body, float w);
    void fillActiveSheet(cocos2d::CCNode* body, float w);
    void applyProfile(int idx);
};

namespace {

MobileShell* s_open = nullptr;

float contentX() { return MobileShell::kRailW + 6.0f; }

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

} // anonymous namespace

bool MobileShell::initShell() {
    if (!Popup::init(462.0f, 268.0f)) return false;
    s_open = this;
    m_bgSprite->setVisible(false);
    if (m_closeBtn) m_closeBtn->setVisible(false);

    float w = m_size.width;
    float h = m_size.height;

    // Flat stage background (prototype #050506)
    auto* stage = cocos2d::CCLayerColor::create({5, 5, 6, 248}, w, h);
    stage->setPosition({0.0f, 0.0f});
    stage->setAnchorPoint({0.0f, 0.0f});
    m_mainLayer->addChild(stage, 0);

    m_panelBg = makeBox(w, h, kPanel, panelAlpha());
    m_panelBg->setPosition({w * 0.5f, h * 0.5f});
    m_mainLayer->addChild(m_panelBg, 1);

    buildRail();
    buildTopbar();

    // Content viewport
    float cx = contentX();
    float cw = w - cx - 6.0f;
    float cy = kTeleH + 3.0f;
    float ch = h - kTopH - cy - 3.0f;

    m_contentHost = CCNode::create();
    m_contentHost->setAnchorPoint({0.0f, 0.0f});
    m_contentHost->setContentSize({cw, ch});
    m_contentHost->setPosition({cx, cy});
    m_mainLayer->addChild(m_contentHost, 3);

    buildTelemetry();
    selectTab(0, false);
    this->scheduleUpdate();
    return true;
}

void MobileShell::buildRail() {
    float h = m_size.height;
    auto* railBg = makeBox(kRailW, h, kRail, panelAlpha());
    railBg->setPosition({kRailW * 0.5f, h * 0.5f});
    m_mainLayer->addChild(railBg, 2);
    if (auto* vline = cocos2d::CCLayerColor::create({42, 42, 48, 255}, 1.0f, h)) {
        vline->setAnchorPoint({0.0f, 0.0f});
        vline->setPosition({kRailW, 0.0f});
        m_mainLayer->addChild(vline, 2);
    }

    m_railHost = CCNode::create();
    m_railHost->setAnchorPoint({0.0f, 0.0f});
    m_railHost->setContentSize({kRailW, h});
    m_railHost->setPosition({0.0f, 0.0f});
    m_mainLayer->addChild(m_railHost, 3);

    // Logo tile
    auto* logo = makeBox(30.0f, 26.0f, {13, 13, 17});
    logo->setPosition({kRailW * 0.5f, h - 17.0f});
    m_railHost->addChild(logo, 1);
    if (auto* logoIcon = makeIcon("axis_ic_logo.png"_spr, 16.0f, accentCol())) {
        logo->addChildAtPosition(logoIcon, Anchor::Center);
    }

    auto const& defs = sections();
    float itemsTop = h - 33.0f;
    float statusH = 18.0f;
    float itemsBottom = statusH + 8.0f;
    float slot = (itemsTop - itemsBottom) / static_cast<float>(std::max<size_t>(1, defs.size()));
    float itemH = std::max(15.0f, slot - 1.0f);

    m_railItems = CCNode::create();
    m_railItems->setAnchorPoint({0.0f, 0.0f});
    m_railItems->setContentSize({kRailW, itemsTop - itemsBottom});
    m_railItems->setPosition({0.0f, itemsBottom});
    m_railHost->addChild(m_railItems, 1);

    m_railIndicator = makeBox(kRailW - 8.0f, itemH, blend(kRail, accentCol(), 0.13f), 255);
    m_railIndicator->setAnchorPoint({0.0f, 0.0f});
    m_railItems->addChild(m_railIndicator, 0);

    m_tabBgs.clear();
    m_tabLabels.clear();
    m_tabIcons.clear();

    for (size_t i = 0; i < defs.size(); ++i) {
        float top = static_cast<float>(i) * slot;
        float y = (itemsTop - itemsBottom) - top - itemH;

        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({kRailW, itemH});
        menu->setPosition({0.0f, y});

        auto* hit = CCNode::create();
        hit->setContentSize({kRailW, itemH});

        auto* icon = makeIcon(defs[i].icon, 10.0f, kDim);
        if (icon) {
            icon->setPosition({kRailW * 0.5f, itemH - 5.5f});
            hit->addChild(icon, 2);
        }
        auto* lbl = makeLbl(defs[i].label, 0.22f, kDim, kRailW - 4.0f);
        lbl->setAnchorPoint({0.5f, 0.5f});
        lbl->setPosition({kRailW * 0.5f, 4.5f});
        hit->addChild(lbl, 2);

        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, i](CCObject*) {
            this->selectTab(static_cast<int>(i));
        });
        item->m_scaleMultiplier = 1.0f;
        item->setPosition({kRailW * 0.5f, itemH * 0.5f});
        menu->addChild(item, 2);
        m_railItems->addChild(menu, 2);

        m_tabBgs.push_back(nullptr);
        m_tabLabels.push_back(lbl);
        m_tabIcons.push_back(icon);
    }

    // Bottom status badge
    m_statusBg = makeBox(kRailW - 8.0f, statusH, blend(kRail, kSuccess, 0.12f));
    m_statusBg->setPosition({kRailW * 0.5f, statusH * 0.5f + 5.0f});
    m_railHost->addChild(m_statusBg, 1);

    m_statusLbl = makeLbl("OK", 0.26f, kSuccess);
    m_statusBg->addChildAtPosition(m_statusLbl, Anchor::Center);

    auto* statusMenu = CCMenu::create();
    statusMenu->setContentSize({kRailW - 8.0f, statusH});
    auto* statusHit = CCNode::create();
    statusHit->setContentSize({kRailW - 8.0f, statusH});
    auto* statusItem = CCMenuItemExt::createSpriteExtra(statusHit, [this](CCObject*) {
        this->openSheet(4);
    });
    statusItem->m_scaleMultiplier = 1.0f;
    statusItem->setPosition({(kRailW - 8.0f) * 0.5f, statusH * 0.5f});
    statusMenu->addChild(statusItem);
    statusMenu->setPosition({4.0f, 5.0f});
    statusMenu->setAnchorPoint({0.0f, 0.0f});
    m_railHost->addChild(statusMenu, 3);

    refreshRail();
}

void MobileShell::buildTopbar() {
    float w = m_size.width;
    float h = m_size.height;
    float topY = h - kTopH;

    auto* bar = cocos2d::CCLayerColor::create({15, 15, 19, 200}, w - kRailW, kTopH);
    bar->setAnchorPoint({0.0f, 0.0f});
    bar->setPosition({kRailW, topY});
    m_mainLayer->addChild(bar, 2);
    if (auto* line = cocos2d::CCLayerColor::create({42, 42, 48, 255}, w - kRailW, 1.0f)) {
        line->setAnchorPoint({0.0f, 0.0f});
        line->setPosition({kRailW, topY});
        m_mainLayer->addChild(line, 2);
    }

    m_titleLbl = makeLbl("Home", 0.40f, kText, 150.0f);
    m_titleLbl->setAnchorPoint({0.0f, 0.5f});
    m_titleLbl->setPosition({contentX(), topY + 16.0f});
    m_mainLayer->addChild(m_titleLbl, 3);

    m_subLbl = makeLbl("Accesso rapido e controlli principali", 0.30f, kDim, 190.0f, "chatFont.fnt");
    m_subLbl->setAnchorPoint({0.0f, 0.5f});
    m_subLbl->setPosition({contentX(), topY + 7.0f});
    m_mainLayer->addChild(m_subLbl, 3);

    auto* actions = CCMenu::create();
    actions->setAnchorPoint({0.0f, 0.0f});
    actions->setContentSize({w - kRailW, kTopH});
    actions->setPosition({kRailW, topY});
    m_mainLayer->addChild(actions, 4);

    float right = w - kRailW;
    float btnY = kTopH * 0.5f;
    float iconX = right - 10.0f;

    // Close
    auto* closeBg = makeBox(17.0f, 17.0f, {28, 28, 35});
    if (auto* x = makeIcon("axis_ic_x.png"_spr, 9.0f, kDim)) {
        closeBg->addChildAtPosition(x, Anchor::Center);
    }
    auto* closeItem = CCMenuItemExt::createSpriteExtra(closeBg, [this](CCObject*) {
        this->closeNow();
    });
    closeItem->setPosition({iconX - 8.5f, btnY});
    actions->addChild(closeItem);
    iconX -= 21.0f;

    // Profiles
    auto* profBg = makeBox(17.0f, 17.0f, {28, 28, 35});
    if (auto* p = makeIcon("axis_ic_save.png"_spr, 9.0f, kDim)) {
        profBg->addChildAtPosition(p, Anchor::Center);
    }
    auto* profItem = CCMenuItemExt::createSpriteExtra(profBg, [this](CCObject*) {
        this->openSheet(3);
    });
    profItem->setPosition({iconX - 8.5f, btnY});
    actions->addChild(profItem);
    iconX -= 21.0f;

    // Theme
    auto* themeBg = makeBox(17.0f, 17.0f, {28, 28, 35});
    if (auto* t = makeIcon("axis_ic_palette.png"_spr, 9.0f, kDim)) {
        themeBg->addChildAtPosition(t, Anchor::Center);
    }
    auto* themeItem = CCMenuItemExt::createSpriteExtra(themeBg, [this](CCObject*) {
        this->openSheet(2);
    });
    themeItem->setPosition({iconX - 8.5f, btnY});
    actions->addChild(themeItem);
    iconX -= 21.0f;

    // Search pill
    float pillW = std::min(96.0f, std::max(60.0f, iconX - contentX() - 150.0f));
    auto* pillBg = makeBox(pillW, 16.0f, kCard);
    if (auto* s = makeIcon("axis_ic_search.png"_spr, 8.0f, kDim)) {
        s->setPosition({9.0f, 8.0f});
        pillBg->addChild(s, 1);
    }
    auto* pillLbl = makeLbl("Cerca...", 0.28f, kDim);
    pillLbl->setAnchorPoint({0.0f, 0.5f});
    pillLbl->setPosition({17.0f, 8.0f});
    pillBg->addChild(pillLbl, 1);
    auto* searchItem = CCMenuItemExt::createSpriteExtra(pillBg, [this](CCObject*) {
        this->openSheet(1);
    });
    searchItem->setPosition({iconX - pillW * 0.5f - 2.0f, btnY});
    actions->addChild(searchItem);
}

void MobileShell::buildTelemetry() {
    float w = m_size.width;
    auto* bar = cocos2d::CCLayerColor::create({18, 18, 21, panelAlpha()}, w - kRailW, kTeleH);
    bar->setAnchorPoint({0.0f, 0.0f});
    bar->setPosition({kRailW, 0.0f});
    m_mainLayer->addChild(bar, 2);
    if (auto* line = cocos2d::CCLayerColor::create({42, 42, 48, 255}, w - kRailW, 1.0f)) {
        line->setAnchorPoint({0.0f, 0.0f});
        line->setPosition({kRailW, kTeleH});
        m_mainLayer->addChild(line, 2);
    }

    m_teleLive = makeLbl("Live", 0.42f, kSuccess, 0.0f, "chatFont.fnt");
    m_teleLive->setAnchorPoint({0.0f, 0.5f});
    m_teleLive->setPosition({contentX(), kTeleH * 0.5f});
    m_mainLayer->addChild(m_teleLive, 3);

    m_teleStats = makeLbl("FPS --   CPS --", 0.42f, kDim, 0.0f, "chatFont.fnt");
    m_teleStats->setAnchorPoint({0.0f, 0.5f});
    m_teleStats->setPosition({contentX() + 34.0f, kTeleH * 0.5f});
    m_mainLayer->addChild(m_teleStats, 3);

    auto* right = makeLbl("Axis Mobile v1.1 - Android", 0.42f, kMuted, 0.0f, "chatFont.fnt");
    right->setAnchorPoint({1.0f, 0.5f});
    right->setPosition({w - 8.0f, kTeleH * 0.5f});
    m_mainLayer->addChild(right, 3);

    refreshTelemetry();
}

void MobileShell::selectTab(int idx, bool animate) {
    auto const& defs = sections();
    int count = static_cast<int>(defs.size());
    if (count <= 0) return;
    m_tab = std::clamp(idx, 0, count - 1);

    if (m_titleLbl) m_titleLbl->setString(defs[m_tab].title);
    if (m_subLbl) {
        m_subLbl->setString(defs[m_tab].sub);
        m_subLbl->limitLabelWidth(190.0f, 0.30f, 0.14f);
    }
    refreshRail();
    rebuildContent(animate);
}

void MobileShell::refreshRail() {
    auto const& defs = sections();
    auto acc = accentCol();
    float itemH = m_railIndicator ? m_railIndicator->getContentSize().height : 20.0f;
    float slotTop = m_railItems ? m_railItems->getContentSize().height : 0.0f;

    for (size_t i = 0; i < m_tabLabels.size() && i < defs.size(); ++i) {
        bool active = static_cast<int>(i) == m_tab;
        if (m_tabLabels[i]) {
            m_tabLabels[i]->setColor(active ? acc : kDim);
        }
        if (i < m_tabIcons.size() && m_tabIcons[i]) {
            m_tabIcons[i]->setColor(active ? acc : kDim);
        }
    }

    if (m_railIndicator && slotTop > 0.0f) {
        float slot = slotTop / static_cast<float>(std::max<size_t>(1, defs.size()));
        float y = slotTop - static_cast<float>(m_tab) * slot - itemH;
        m_railIndicator->setPosition({4.0f, y});
    }

    // Status badge: legit / safe / flagged
    auto active = Config::get().getActiveCheatNames();
    bool safe = Config::get().isSafeModeActive();
    cocos2d::ccColor3B badgeCol = kSuccess;
    std::string badgeText = "OK";
    if (!active.empty()) {
        badgeCol = safe ? kWarning : kDanger;
        badgeText = fmt::format("{}", std::min<size_t>(99, std::max<size_t>(1, active.size())));
    } else if (safe) {
        badgeCol = kWarning;
        badgeText = "SAFE";
    }
    if (m_statusBg) m_statusBg->setColor(blend(kRail, badgeCol, 0.16f));
    if (m_statusLbl) {
        m_statusLbl->setString(badgeText.c_str());
        m_statusLbl->setColor(badgeCol);
        m_statusLbl->limitLabelWidth(kRailW - 16.0f, 0.26f, 0.14f);
    }
}

void MobileShell::refreshTelemetry() {
    int fps = static_cast<int>(std::lround(axis::hacks::getMeasuredFPS()));
    int cps = axis::hacks::getCurrentCPS();
    if (m_teleStats) {
        m_teleStats->setString(fmt::format("FPS {}   CPS {}", fps, cps).c_str());
    }
    if (m_teleLive) {
        auto active = Config::get().getActiveCheatNames();
        if (active.empty()) {
            m_teleLive->setString("Live");
            m_teleLive->setColor(kSuccess);
        } else if (Config::get().isSafeModeActive()) {
            m_teleLive->setString("Safe");
            m_teleLive->setColor(kWarning);
        } else {
            m_teleLive->setString("Mod");
            m_teleLive->setColor(kDanger);
        }
    }
}

void MobileShell::applyPanelOpacity() {
    if (m_panelBg) m_panelBg->setOpacity(panelAlpha());
}

void MobileShell::refreshChrome() {
    if (m_panelBg) m_panelBg->setColor(kPanel);
    applyPanelOpacity();
    refreshRail();
    rebuildContent(false);
}

void MobileShell::update(float dt) {
    m_teleAccum += dt;
    if (m_teleAccum < 0.35f) return;
    m_teleAccum = 0.0f;
    refreshTelemetry();
    refreshRail();
}

// ============================================================================
// Tab content
// ============================================================================
void MobileShell::rebuildContent(bool animate) {
    if (!m_contentHost) return;
    disableSubtree(m_contentHost);
    m_contentHost->removeAllChildren();

    float cw = m_contentHost->getContentSize().width;
    float ch = m_contentHost->getContentSize().height;

    auto* scroll = ScrollLayer::create({cw, ch});
    if (!scroll) return;
    scroll->setAnchorPoint({0.0f, 0.0f});
    scroll->setStealingTouches(true);
    scroll->setCancelTouchLimit(8.0f);
    scroll->setPosition({0.0f, 0.0f});
    m_contentHost->addChild(scroll, 1);

    if (auto* scrollbar = Scrollbar::create(scroll)) {
        scrollbar->setPosition({cw - 2.0f, ch * 0.5f});
        m_contentHost->addChild(scrollbar, 2);
    }

    auto* grid = ShellGrid::create(cw - 12.0f);
    if (!grid) return;

    switch (m_tab) {
        case 0: buildHome(*grid); break;
        case 1: buildGameplay(*grid); break;
        case 2: buildSpeed(*grid); break;
        case 3: buildBot(*grid); break;
        case 4: buildCosmetic(*grid); break;
        case 5: buildCreator(*grid); break;
        case 6: buildBypass(*grid); break;
        case 7: buildInterface(*grid); break;
        case 8: buildControls(*grid); break;
        default: buildHome(*grid); break;
    }
    grid->finalize();

    scroll->m_contentLayer->addChild(grid);
    scroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(4.0f));
    scroll->scrollToTop();

    if (animate) {
        cocos2d::CCPoint target = grid->getPosition();
        grid->setPositionY(target.y + 5.0f);
        grid->runAction(cocos2d::CCEaseOut::create(
            cocos2d::CCMoveTo::create(0.16f * animScale(), target), 1.4f));
    }
}

void MobileShell::buildHome(ShellGrid& grid) {
    float fullW = grid.getContentSize().width;

    // Quick access chips (full width card-less strip)
    auto* chipsCard = grid.makeCard("Quick Access", "7");
    std::vector<ShellChips::Chip> chips = {
        {"Noclip", "level.noclip", nullptr},
        {"Safe Mode", "cheat_safety.safe_mode", nullptr},
        {"Speedhack", "speedhack.enabled", [] {
            return fmt::format("{:.2f}x", Config::get().getFloat("speedhack.speed", 1.0f));
        }},
        {"Hitboxes", "level.show_hitboxes", nullptr},
        {"Layout", "level.show_layout", nullptr},
        {"Stepper", "level.frame_stepper", nullptr},
    };
    auto* chipStrip = ShellChips::create(chipsCard->bodyWidth(), chips);
    if (chipStrip) chipsCard->add(chipStrip, chipStrip->getContentSize().height, 2.0f);
    grid.place(chipsCard, true);

    // Column 1: Noclip & Safety
    auto* c1 = grid.makeCard("Noclip & Safety", "Core");
    c1->add(rowToggle(c1->bodyWidth(), "Noclip", "level.noclip", "Ignora collisioni mortali", true, true), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Safe Mode", "cheat_safety.safe_mode", "Blocca i progressi", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Auto Safe Mode", "cheat_safety.auto_safe_mode", "Protezione automatica", false, false), 22.0f);
    grid.place(c1);

    // Column 2: Speed & Physics
    auto* c2 = grid.makeCard("Speed & Physics", "Engine");
    c2->add(rowToggle(c2->bodyWidth(), "Speedhack", "speedhack.enabled", "Velocita del motore", false, true), 22.0f);
    c2->add(rowSlider(c2->bodyWidth(), "Speed", "speedhack.speed", 0.10f, 5.0f, 2, "x", 1.0f), 29.0f);
    c2->add(rowActions(c2->bodyWidth(), {
        {"0.5x", [] { applyFloat("speedhack.speed", 0.5f); }},
        {"0.75x", [] { applyFloat("speedhack.speed", 0.75f); }},
        {"1.0x", [] { applyFloat("speedhack.speed", 1.0f); }},
        {"1.5x", [] { applyFloat("speedhack.speed", 1.5f); }}
    }), 19.0f);
    c2->add(rowToggle(c2->bodyWidth(), "TPS Bypass", "display.physics_tps", "Tickrate fisico", false, true), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Click Between Frames", "level.cbf", "Input sub-tick", true, true), 22.0f);
    grid.place(c2);

    // Column 3: Visuals
    auto* c3 = grid.makeCard("Visuals", "Render");
    c3->add(rowToggle(c3->bodyWidth(), "Show Hitboxes", "level.show_hitboxes", "Solidi e hazard", true, true), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Layout Mode", "level.show_layout", "Nasconde decorazioni", true, true), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Trajectory", "level.show_trajectory", "Wave e ship", true, true), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Hide Particles", "cosmetic.no_particles", "Piu FPS stabili", false, false), 22.0f);
    grid.place(c3);

    // Column 4: Status HUD
    auto* c4 = grid.makeCard("Status HUD", "Overlay");
    c4->add(rowToggle(c4->bodyWidth(), "FPS Counter", "status.fps", "Frame per secondo", false, false), 22.0f);
    c4->add(rowToggle(c4->bodyWidth(), "CPS / Clicks", "status.cps", "Click al secondo", false, false), 22.0f);
    c4->add(rowToggle(c4->bodyWidth(), "Best Run", "status.best_run", "Miglior percentuale", false, false), 22.0f);
    c4->add(rowToggle(c4->bodyWidth(), "Noclip Accuracy", "status.noclip_accuracy", "Precisione Noclip", false, false), 22.0f);
    c4->add(rowToggle(c4->bodyWidth(), "Macro Status", "status.replay_state", "Stato Playback/Record", false, false), 22.0f);
    grid.place(c4);
    (void)fullW;
}

void MobileShell::buildGameplay(ShellGrid& grid) {
    auto* c1 = grid.makeCard("Noclip & Safety", "Protection");
    c1->add(rowToggle(c1->bodyWidth(), "Noclip", "level.noclip", "Ignora collisioni mortali", true, true), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Noclip Limits", "level.noclip_limits", "Auto reset su limiti", true, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Safe Mode", "cheat_safety.safe_mode", "Impedisce salvataggio", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Auto Safe Mode", "cheat_safety.auto_safe_mode", "Attiva con moduli attivi", false, false), 22.0f);
    grid.place(c1);

    auto* c2 = grid.makeCard("Practice & StartPos", "Practice");
    c2->add(rowToggle(c2->bodyWidth(), "Practice Music", "level.practice_music", "Musica originale", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "StartPos Switcher", "level.startpos_switcher", "Scorri gli StartPos", true, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Smart StartPos", "level.smart_startpos", "Gamemode e speed", true, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Coins in Practice", "level.collect_coins_practice", "Monete in practice", false, false), 22.0f);
    grid.place(c2);

    auto* c3 = grid.makeCard("Hitboxes & Trajectory", "Collision");
    c3->add(rowToggle(c3->bodyWidth(), "Show Hitboxes", "level.show_hitboxes", "Disegna solide, hazard e player", true, true), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Show on Death", "level.show_hitboxes_on_death", "Hitbox al momento della morte", true, false), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Hitbox Trail", "level.show_hitboxes_trail", "Scia persistente delle hitbox", true, false), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Show Trajectory", "level.show_trajectory", "Simula traiettoria wave e ship", true, true), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Show Triggers", "level.show_triggers", "Evidenzia i trigger", false, false), 22.0f);
    grid.place(c3, true);

    auto* c4 = grid.makeCard("Utility", "Level");
    c4->add(rowToggle(c4->bodyWidth(), "Auto Clicker", "level.auto_clicker", "Click ritmato", true, true), 22.0f);
    c4->add(rowToggle(c4->bodyWidth(), "Auto Kill", "level.auto_kill", "Reset a percentuale", true, false), 22.0f);
    c4->add(rowToggle(c4->bodyWidth(), "Random Seed", "level.random_seed", "Seed fisica", true, false), 22.0f);
    grid.place(c4);

    auto* c5 = grid.makeCard("Confirm Popups", "Safety");
    c5->add(rowToggle(c5->bodyWidth(), "Confirm Exit", "level.confirm_exit", "", false, false), 16.0f);
    c5->add(rowToggle(c5->bodyWidth(), "Confirm Reset", "level.confirm_reset", "", false, false), 16.0f);
    c5->add(rowToggle(c5->bodyWidth(), "Confirm Practice", "level.confirm_practice", "", false, false), 16.0f);
    grid.place(c5);
}

void MobileShell::buildSpeed(ShellGrid& grid) {
    auto* c1 = grid.makeCard("Speed Control", "0.10 - 5.00x");
    c1->add(rowToggle(c1->bodyWidth(), "Speedhack", "speedhack.enabled", "Moltiplicatore velocita", false, true), 22.0f);
    c1->add(rowSlider(c1->bodyWidth(), "Speed Multiplier", "speedhack.speed", 0.10f, 5.0f, 2, "x", 1.0f), 29.0f);
    c1->add(rowActions(c1->bodyWidth(), {
        {"0.25x", [] { applyFloat("speedhack.speed", 0.25f); }},
        {"0.50x", [] { applyFloat("speedhack.speed", 0.5f); }},
        {"0.75x", [] { applyFloat("speedhack.speed", 0.75f); }},
        {"1.00x", [] { applyFloat("speedhack.speed", 1.0f); }}
    }), 19.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Audio Pitch Sync", "speedhack.audio", "Pitch FMOD", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Gameplay Only", "speedhack.gameplay_only", "Solo in livello", false, false), 22.0f);
    grid.place(c1);

    auto* c2 = grid.makeCard("Live Readout", "Metronomo");
    auto* meter = ShellSpeedMeter::create(c2->bodyWidth());
    if (meter) c2->add(meter, 43.0f);
    c2->add(rowNote(c2->bodyWidth(), "Attiva Speedhack per vedere la variazione", 12.0f), 12.0f);
    grid.place(c2);

    auto* c3 = grid.makeCard("Tickrate & Frame Stepper", "Physics");
    c3->add(rowToggle(c3->bodyWidth(), "TPS Bypass", "display.physics_tps", "Sblocca il tickrate fisico", false, true), 22.0f);
    c3->add(rowSlider(c3->bodyWidth(), "Target TPS", "display.tps", 60.0f, 480.0f, 0, " TPS", 240.0f), 29.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Frame Stepper", "level.frame_stepper", "Avanza un frame alla volta", false, true), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Click Between Frames", "level.cbf", "Risoluzione sub-tick", true, true), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Lock Physics Delta", "display.lock_delta", "Delta fisico stabile", false, false), 22.0f);
    grid.place(c3, true);
}

void MobileShell::buildBot(ShellGrid& grid) {
    auto& cfg = Config::get();
    int state = cfg.getInt("replay.state", 0);
    std::string fileName = cfg.getString("replay.filename", "");
    if (fileName.empty()) fileName = "Nessuna macro attiva";
    size_t inputs = axis::hacks::getRuntimeState().replayEvents.size();

    auto* c1 = grid.makeCard("Bot & Transport",
        state == 1 ? "REC" : state == 2 ? "PLAY" : "Idle");
    c1->add(rowNote(c1->bodyWidth(), fileName, 13.0f), 13.0f);
    c1->add(rowNote(c1->bodyWidth(), fmt::format("{} input registrati", inputs), 12.0f), 12.0f);
    c1->add(rowActions(c1->bodyWidth(), {
        {"Macro Studio", [] { MobileUI::get().openXdBotPopup(); }},
        {"Libreria", [] { MobileUI::get().openXdBotPopup(); }}
    }), 19.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Block Inputs", "replay.block_inputs", "Ignora input nel replay", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Randomness", "replay.allow_randomness", "Varianza fisica", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Auto-Save", "replay.auto_save", "Salva a fine recording", false, false), 22.0f);
    grid.place(c1);

    auto* c2 = grid.makeCard("Macro Library", "GDR");
    auto files = axis::hacks::listReplays();
    if (files.empty()) {
        c2->add(rowNote(c2->bodyWidth(), "Nessuna macro salvata", 14.0f), 14.0f);
    } else {
        int shown = 0;
        for (auto const& file : files) {
            if (shown >= 8) break;
            bool sel = (file == fileName);
            std::string name = file;
            std::string key = file;
            auto* menu = CCMenu::create();
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setContentSize({c2->bodyWidth(), 16.0f});
            auto* bg = makeBox(c2->bodyWidth(), 15.0f, sel ? blend(kCard, accentCol(), 0.18f) : kRail);
            bg->setPosition({c2->bodyWidth() * 0.5f, 7.5f});
            menu->addChild(bg, 0);
            auto* lbl = makeLbl(name, 0.28f, sel ? accentCol() : kText, c2->bodyWidth() - 14.0f);
            lbl->setAnchorPoint({0.0f, 0.5f});
            lbl->setPosition({7.0f, 7.5f});
            menu->addChild(lbl, 1);
            auto* hit = CCNode::create();
            hit->setContentSize({c2->bodyWidth(), 15.0f});
            auto* item = CCMenuItemExt::createSpriteExtra(hit, [key](CCObject*) {
                if (axis::hacks::loadReplay(key)) {
                    Config::get().setString("replay.filename", key);
                    Config::get().markDirty();
                    axis::hacks::showQuickToast(fmt::format("Caricata: {}", key),
                        axis::hacks::ToastIcon::Success, 0.9f);
                }
            });
            item->m_scaleMultiplier = 1.0f;
            item->setPosition({c2->bodyWidth() * 0.5f, 7.5f});
            menu->addChild(item, 2);
            c2->add(menu, 16.0f, 2.0f);
            ++shown;
        }
    }
    c2->add(rowActions(c2->bodyWidth(), {
        {"Apri Studio", [] { MobileUI::get().openXdBotPopup(); }}
    }), 19.0f);
    grid.place(c2);

    auto* c3 = grid.makeCard("Accuracy & Replay", "Sync");
    c3->add(rowToggle(c3->bodyWidth(), "Macro Status Label", "status.replay_state", "Stato Bot nella HUD", false, false), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Noclip Accuracy Label", "status.noclip_accuracy", "Precisione nella HUD", false, false), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "Best Run Label", "status.best_run", "Miglior run sessione", false, false), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "FPS Label", "status.fps", "FPS nella HUD", false, false), 22.0f);
    grid.place(c3, true);
}

void MobileShell::buildCosmetic(ShellGrid& grid) {
    auto* c1 = grid.makeCard("World & Clarity", "Visuals");
    c1->add(rowToggle(c1->bodyWidth(), "Layout Mode", "level.show_layout", "Massima pulizia", true, true), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Hide Particles", "cosmetic.no_particles", "FPS stabili", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "No Pulse", "cosmetic.no_pulse", "Nessuna pulsazione", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "No Glow", "cosmetic.no_glow", "Nessun glow", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "No Shaders", "cosmetic.no_shaders", "Shader off", false, false), 22.0f);
    grid.place(c1);

    auto* c2 = grid.makeCard("Player & Trail", "Style");
    c2->add(rowToggle(c2->bodyWidth(), "Solid Wave Trail", "cosmetic.solid_wave_trail", "Scia solida", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "No Wave Trail", "cosmetic.no_wave_trail", "Rimuove la scia", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Trail Always On", "cosmetic.trail_always_on", "Scia sempre attiva", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Hide Player", "cosmetic.hide_player", "Player invisibile", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Accurate Percentage", "cosmetic.accurate_percentage", "Percentuale precisa", true, false), 22.0f);
    grid.place(c2);

    auto* c3 = grid.makeCard("Effects", "Extra");
    c3->add(rowToggle(c3->bodyWidth(), "No Death Effect", "cosmetic.no_death_effect", "Nessun effetto morte", false, false), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "No Camera Zoom", "cosmetic.no_camera_zoom", "Zoom camera off", false, false), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "No Shake", "cosmetic.no_shake", "Nessuno shake", false, false), 22.0f);
    c3->add(rowToggle(c3->bodyWidth(), "No Orb Ring", "cosmetic.no_orb_ring", "Nessun anello orb", false, false), 22.0f);
    grid.place(c3);
}

void MobileShell::buildCreator(ShellGrid& grid) {
    auto* c1 = grid.makeCard("Editor Bypasses", "Unlocks");
    c1->add(rowToggle(c1->bodyWidth(), "Copy Hack", "creator.copy_hack", "Copia livelli online", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Verify Hack", "creator.verify_hack", "Pubblica senza verifica", false, true), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Level Edit", "creator.level_edit", "Editor su livelli online", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Custom Object Bypass", "creator.custom_object_bypass", "Nessun limite", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Default Song Bypass", "creator.default_song_bypass", "Canzone di default", false, false), 22.0f);
    grid.place(c1);

    auto* c2 = grid.makeCard("Editor Workspace", "Tools");
    c2->add(rowToggle(c2->bodyWidth(), "Smooth Editor Trail", "creator.smooth_editor_trail", "Scia fluida", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Free Scroll", "creator.free_scroll", "Oltre la tela", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Hide Grid", "creator.hide_grid", "Nasconde la griglia", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Hide UI", "creator.hide_ui", "Nasconde la UI editor", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Toolbox Bypass", "creator.toolbox_button_bypass", "Pulsante toolbox", false, false), 22.0f);
    grid.place(c2);
}

void MobileShell::buildBypass(ShellGrid& grid) {
    auto* c1 = grid.makeCard("Client Unlocks", "Content");
    c1->add(rowToggle(c1->bodyWidth(), "Unlock Icons", "bypass.unlock_icons", "Icone, scie e colori", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Main Levels", "bypass.main_levels", "Livelli ufficiali", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Music Unlocker", "bypass.music_unlocker", "Musica personalizzata", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Unlock Shops", "bypass.unlock_shops", "Negozi sbloccati", false, false), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Unlock Vaults", "bypass.unlock_vaults", "Vault sbloccati", false, false), 22.0f);
    grid.place(c1);

    auto* c2 = grid.makeCard("Limits & Protection", "Limits");
    c2->add(rowToggle(c2->bodyWidth(), "Slider Limit", "bypass.slider_limit", "Valori fuori scala", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Text Length", "bypass.text_length", "Testi lunghi", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Anti Kick", "bypass.anti_kick", "Nessun kick locale", false, true), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Challenge Level", "bypass.challenge", "Challenge bypass", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Keymaster", "bypass.keymaster", "Keymaster bypass", false, false), 22.0f);
    grid.place(c2);
}

void MobileShell::buildInterface(ShellGrid& grid) {
    auto acc = accentCol();
    struct Accent { char const* name; std::array<float, 4> rgb; };
    static Accent const accents[] = {
        {"Cyan",    {0.0f, 0.898f, 1.0f, 1.0f}},
        {"Violet",  {0.659f, 0.333f, 0.969f, 1.0f}},
        {"Emerald", {0.0f, 0.902f, 0.463f, 1.0f}},
        {"Amber",   {1.0f, 0.671f, 0.0f, 1.0f}},
        {"Rose",    {1.0f, 0.231f, 0.361f, 1.0f}},
        {"White",   {0.910f, 0.910f, 0.929f, 1.0f}},
    };

    auto* c1 = grid.makeCard("Theme & Appearance", "Live");
    auto* swatchRow = CCNode::create();
    swatchRow->setContentSize({c1->bodyWidth(), 20.0f});
    auto* swLbl = makeLbl("Accento", 0.30f, kDim);
    swLbl->setAnchorPoint({0.0f, 0.5f});
    swLbl->setPosition({0.0f, 10.0f});
    swatchRow->addChild(swLbl, 1);
    auto* swMenu = CCMenu::create();
    swMenu->setAnchorPoint({0.0f, 0.0f});
    swMenu->setContentSize({c1->bodyWidth(), 20.0f});
    float swX = c1->bodyWidth() - 6.0f * 14.0f;
    for (int i = 0; i < 6; ++i) {
        auto col = toC3B(accents[i].rgb);
        auto* sw = makeBox(11.0f, 11.0f, col);
        auto rgb = accents[i].rgb;
        auto* item = CCMenuItemExt::createSpriteExtra(sw, [this, rgb](CCObject*) {
            Config::get().setColor("home.theme.accent", rgb);
            Config::get().setColor("home.theme.title_accent", rgb);
            Config::get().markDirty();
            MobileUI::get().refreshFloatingButton();
            this->refreshChrome();
        });
        item->setPosition({swX + static_cast<float>(i) * 14.0f + 5.5f, 10.0f});
        swMenu->addChild(item);
    }
    swatchRow->addChild(swMenu, 2);
    c1->add(swatchRow, 20.0f);

    c1->add(rowSlider(c1->bodyWidth(), "Panel Opacity", "interface.panel_opacity", 0.70f, 1.0f, 2, "", 0.98f,
        [this](float) { this->applyPanelOpacity(); }), 29.0f);
    c1->add(rowSlider(c1->bodyWidth(), "Animation Speed", "home.anim_speed", 0.25f, 2.0f, 2, "x", 1.0f), 29.0f);
    (void)acc;
    grid.place(c1);

    auto* c2 = grid.makeCard("Floating Button", "Android");
    c2->add(rowSlider(c2->bodyWidth(), "FAB Scale", "home.floating_button.scale", 0.50f, 1.50f, 2, "x", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }), 29.0f);
    c2->add(rowSlider(c2->bodyWidth(), "Idle Opacity", "home.floating_button.opacity", 0.10f, 1.0f, 2, "", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }), 29.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Show Button", "home.floating_button", "Pulsante flottante", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "In Gameplay", "home.floating_button.show_in_level", "Visibile in livello", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "In Editor", "home.floating_button.show_in_editor", "Visibile in editor", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Allow Drag", "home.floating_button.allow_drag", "Sposta il pulsante", false, false), 22.0f);
    grid.place(c2);

    auto* c3 = grid.makeCard("Panel", "Reset");
    c3->add(rowActions(c3->bodyWidth(), {
        {"Ripristina tema", [] {
            Config::get().setColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
            Config::get().setColor("home.theme.title_accent", {0.0f, 0.898f, 1.0f, 1.0f});
            applyFloat("home.anim_speed", 1.0f);
            applyFloat("interface.panel_opacity", 0.98f);
            Config::get().markDirty();
            MobileUI::get().refreshFloatingButton();
            axis::hacks::showQuickToast("Tema ripristinato", axis::hacks::ToastIcon::Success, 0.8f);
        }}
    }), 19.0f);
    grid.place(c3, true);
}

void MobileShell::buildControls(ShellGrid& grid) {
    auto* c1 = grid.makeCard("On-Screen Widgets", "Overlay");
    c1->add(rowToggle(c1->bodyWidth(), "StartPos Arrows", "level.startpos_switcher.classic_ui", "Frecce < > su schermo", false, false), 22.0f);
    c1->add(rowSlider(c1->bodyWidth(), "Widget Scale", "level.startpos_switcher.ui_scale", 0.50f, 1.50f, 2, "x", 1.0f), 29.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Frame Stepper", "level.frame_stepper", "Pulsante +1 frame", false, true), 22.0f);
    c1->add(rowToggle(c1->bodyWidth(), "Widgets in Editor", "status.show_in_editor", "HUD visibile in editor", false, false), 22.0f);
    grid.place(c1);

    auto* c2 = grid.makeCard("Status HUD Labels", "HUD");
    c2->add(rowToggle(c2->bodyWidth(), "Hide All Labels", "status.hide", "Nasconde tutto", false, false), 22.0f);
    c2->add(rowToggle(c2->bodyWidth(), "FPS", "status.fps", "", false, false), 16.0f);
    c2->add(rowToggle(c2->bodyWidth(), "CPS", "status.cps", "", false, false), 16.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Percentage", "status.percentage", "", false, false), 16.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Noclip Deaths", "status.noclip_deaths", "", false, false), 16.0f);
    c2->add(rowToggle(c2->bodyWidth(), "Macro Status", "status.replay_state", "", false, false), 16.0f);
    grid.place(c2);

    auto* c3 = grid.makeCard("HUD Size", "Layout");
    c3->add(rowSlider(c3->bodyWidth(), "Scale", "status.scale", 0.30f, 2.0f, 2, "x", 1.0f), 29.0f);
    c3->add(rowSlider(c3->bodyWidth(), "Opacity", "status.opacity", 0.10f, 1.0f, 2, "", 1.0f), 29.0f);
    c3->add(rowActions(c3->bodyWidth(), {
        {"Apri Macro Studio", [] { MobileUI::get().openXdBotPopup(); }}
    }), 19.0f);
    grid.place(c3, true);
}

// ============================================================================
// Slide-over sheets
// ============================================================================
namespace {

// Vertical stack helper for slide-over sheets (top-down, grows downward).
class ShellStack : public cocos2d::CCNode {
public:
    static ShellStack* create(float width) {
        auto* ret = new ShellStack();
        if (ret && ret->initStack(width)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void add(CCNode* node, float h, float gap = 4.0f) {
        if (!node) return;
        node->setAnchorPoint({0.0f, 0.0f});
        if (node->getContentSize().height <= 0.5f) node->setContentSize({m_w, h});
        node->setPosition({0.0f, -(m_used + h)});
        this->addChild(node);
        m_used += h + gap;
        m_lastGap = gap;
    }

    void finalize() {
        float total = std::max(0.0f, m_used - m_lastGap);
        if (auto* children = this->getChildren()) {
            for (unsigned int i = 0; i < children->count(); ++i) {
                auto* ch = static_cast<CCNode*>(children->objectAtIndex(i));
                if (ch) ch->setPositionY(ch->getPositionY() + total);
            }
        }
        this->setContentSize({m_w, total});
    }

protected:
    float m_w = 100.0f;
    float m_used = 0.0f;
    float m_lastGap = 0.0f;

    bool initStack(float width) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(40.0f, width);
        this->setAnchorPoint({0.0f, 0.0f});
        return true;
    }
};

} // anonymous namespace

void MobileShell::closeSheet() {
    m_sheetKind = 0;
    if (auto input = m_searchInput.lock()) {
        input->unfocus();
        input->setCallback(nullptr);
        input->setEnterCallback(nullptr);
    }
    m_searchInput = {};
    m_searchScroll = {};
    if (m_sheetHost) {
        disableSubtree(m_sheetHost);
        m_sheetHost->removeFromParent();
        m_sheetHost = nullptr;
    }
}

void MobileShell::openSheet(int kind) {
    closeSheet();
    m_sheetKind = kind;
    float w = m_size.width;
    float h = m_size.height;

    m_sheetHost = CCNode::create();
    m_sheetHost->setAnchorPoint({0.0f, 0.0f});
    m_sheetHost->setContentSize({w, h});
    m_sheetHost->setPosition({0.0f, 0.0f});
    m_mainLayer->addChild(m_sheetHost, 40);

    auto* backdrop = cocos2d::CCLayerColor::create({5, 5, 8, 170}, w, h);
    backdrop->setAnchorPoint({0.0f, 0.0f});
    backdrop->setPosition({0.0f, 0.0f});
    m_sheetHost->addChild(backdrop, 0);

    auto* backdropMenu = CCMenu::create();
    backdropMenu->setAnchorPoint({0.0f, 0.0f});
    backdropMenu->setContentSize({w, h});
    auto* backdropHit = CCNode::create();
    backdropHit->setContentSize({w, h});
    auto* backdropItem = CCMenuItemExt::createSpriteExtra(backdropHit, [this](CCObject*) {
        this->closeSheet();
    });
    backdropItem->m_scaleMultiplier = 1.0f;
    backdropItem->setPosition({w * 0.5f, h * 0.5f});
    backdropMenu->addChild(backdropItem);
    m_sheetHost->addChild(backdropMenu, 1);

    bool search = (kind == 1);
    float panelW = search ? 320.0f : 214.0f;
    float panelH = search ? 188.0f : h - 20.0f;
    float panelX = search ? (w - panelW) * 0.5f : w - panelW - 8.0f;
    float panelY = search ? h - panelH - 8.0f : 10.0f;

    auto* panel = makeBox(panelW, panelH, kSheet, 252);
    panel->setAnchorPoint({0.0f, 0.0f});
    panel->setPosition({panelX, panelY});
    m_sheetHost->addChild(panel, 2);

    auto* head = cocos2d::CCLayerColor::create({40, 40, 50, 255}, panelW, 1.0f);
    head->setAnchorPoint({0.0f, 0.0f});
    head->setPosition({0.0f, panelH - 22.0f});
    panel->addChild(head, 2);

    char const* title = kind == 1 ? "Cerca" : kind == 2 ? "Tema Rapido" : kind == 3 ? "Profili" : "Moduli Attivi";
    auto* titleLbl = makeLbl(title, 0.36f, kText, panelW - 40.0f);
    titleLbl->setAnchorPoint({0.0f, 0.5f});
    titleLbl->setPosition({10.0f, panelH - 11.0f});
    panel->addChild(titleLbl, 3);

    auto* closeMenu = CCMenu::create();
    closeMenu->setAnchorPoint({0.0f, 0.0f});
    closeMenu->setContentSize({panelW, panelH});
    auto* closeBg = makeBox(15.0f, 15.0f, {32, 32, 40});
    if (auto* x = makeIcon("axis_ic_x.png"_spr, 8.0f, kDim)) {
        closeBg->addChildAtPosition(x, Anchor::Center);
    }
    auto* closeItem = CCMenuItemExt::createSpriteExtra(closeBg, [this](CCObject*) {
        this->closeSheet();
    });
    closeItem->setPosition({panelW - 14.0f, panelH - 11.0f});
    closeMenu->addChild(closeItem);
    panel->addChild(closeMenu, 4);

    float bodyW = panelW - 16.0f;
    float topReserve = search ? 30.0f : 26.0f;
    float bodyH = panelH - topReserve - 8.0f;

    if (search) {
        auto* input = TextInput::create(bodyW, "Cerca modulo...");
        if (input) {
            input->setScale(0.66f);
            input->setPosition({bodyW * 0.5f + 8.0f, panelH - topReserve + 8.0f});
            input->setString(m_searchQuery);
            panel->addChild(input, 3);
            m_searchInput = geode::WeakRef<TextInput>(input);
            input->setCallback([this, bodyW](std::string const& text) {
                m_searchQuery = text;
                if (auto sc = m_searchScroll.lock()) {
                    fillSearchSheet(sc->m_contentLayer, bodyW);
                    sc->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
                    sc->scrollToTop();
                }
            });
        }
    }

    auto* scroll = ScrollLayer::create({bodyW, bodyH});
    scroll->setAnchorPoint({0.0f, 0.0f});
    scroll->setStealingTouches(true);
    scroll->setCancelTouchLimit(8.0f);
    scroll->setPosition({8.0f, 8.0f});
    panel->addChild(scroll, 2);

    if (search) {
        m_searchScroll = geode::WeakRef<ScrollLayer>(scroll);
        fillSearchSheet(scroll->m_contentLayer, bodyW);
    } else if (kind == 2) {
        fillThemeSheet(scroll->m_contentLayer, bodyW);
    } else if (kind == 3) {
        fillProfilesSheet(scroll->m_contentLayer, bodyW);
    } else {
        fillActiveSheet(scroll->m_contentLayer, bodyW);
    }
    scroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
    scroll->scrollToTop();
}

void MobileShell::fillSearchSheet(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* stack = ShellStack::create(w);
    if (!stack) return;

    int shown = 0;
    for (auto const& entry : catalog()) {
        if (shown >= 16) break;
        std::string hay = fmt::format("{} {} {}", entry.label, entry.desc, entry.key);
        if (!fuzzyMatch(m_searchQuery, hay)) continue;

        auto* row = CCNode::create();
        row->setAnchorPoint({0.0f, 0.0f});
        row->setContentSize({w, 21.0f});

        auto* nameLbl = makeLbl(entry.label, 0.30f, kText, w - 30.0f);
        nameLbl->setAnchorPoint({0.0f, 1.0f});
        nameLbl->setPosition({2.0f, 20.0f});
        row->addChild(nameLbl, 1);

        auto* descLbl = makeLbl(entry.desc, 0.42f, kDim, w - 26.0f, "chatFont.fnt");
        descLbl->setAnchorPoint({0.0f, 1.0f});
        descLbl->setPosition({2.0f, 10.0f});
        row->addChild(descLbl, 1);

        auto* sw = ShellSwitch::create();
        if (sw) {
            sw->setPosition({w - 23.0f, 5.0f});
            sw->setOn(Config::get().getBool(entry.key, false), false);
            row->addChild(sw, 2);
        }

        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({w, 21.0f});

        std::string key = entry.key;
        auto* hit = CCNode::create();
        hit->setContentSize({w - 24.0f, 21.0f});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, key, sw](CCObject*) {
            bool nv = !Config::get().getBool(key, false);
            applyBool(key, nv);
            if (sw) sw->setOn(nv, true);
            this->refreshRail();
        });
        item->m_scaleMultiplier = 1.0f;
        item->setPosition({(w - 24.0f) * 0.5f, 10.5f});
        menu->addChild(item);

        int section = entry.section;
        auto* jump = CCNode::create();
        jump->setContentSize({24.0f, 21.0f});
        auto* jumpItem = CCMenuItemExt::createSpriteExtra(jump, [this, section](CCObject*) {
            this->closeSheet();
            this->selectTab(section);
        });
        jumpItem->m_scaleMultiplier = 1.0f;
        jumpItem->setPosition({w - 12.0f, 10.5f});
        menu->addChild(jumpItem);

        row->addChild(menu, 3);
        addHairline(row, 0.0f, 0.0f, w, {255, 255, 255, 12});
        stack->add(row, 21.0f, 2.0f);
        ++shown;
    }

    if (shown == 0) {
        stack->add(rowNote(w, "Nessun modulo trovato", 16.0f), 16.0f);
    }

    stack->finalize();
    body->addChild(stack);
}

void MobileShell::fillThemeSheet(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* stack = ShellStack::create(w);
    if (!stack) return;

    struct Accent { char const* name; std::array<float, 4> rgb; };
    static Accent const accents[] = {
        {"Cyan",    {0.0f, 0.898f, 1.0f, 1.0f}},
        {"Violet",  {0.659f, 0.333f, 0.969f, 1.0f}},
        {"Emerald", {0.0f, 0.902f, 0.463f, 1.0f}},
        {"Amber",   {1.0f, 0.671f, 0.0f, 1.0f}},
        {"Rose",    {1.0f, 0.231f, 0.361f, 1.0f}},
        {"White",   {0.910f, 0.910f, 0.929f, 1.0f}},
    };

    auto* swRow = CCNode::create();
    swRow->setAnchorPoint({0.0f, 0.0f});
    swRow->setContentSize({w, 22.0f});
    auto* lbl = makeLbl("Accento", 0.30f, kDim);
    lbl->setAnchorPoint({0.0f, 0.5f});
    lbl->setPosition({0.0f, 11.0f});
    swRow->addChild(lbl, 1);
    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, 22.0f});
    for (int i = 0; i < 6; ++i) {
        auto rgb = accents[i].rgb;
        auto* sw = makeBox(12.0f, 12.0f, toC3B(rgb));
        auto* item = CCMenuItemExt::createSpriteExtra(sw, [this, rgb](CCObject*) {
            Config::get().setColor("home.theme.accent", rgb);
            Config::get().setColor("home.theme.title_accent", rgb);
            Config::get().markDirty();
            MobileUI::get().refreshFloatingButton();
            this->refreshChrome();
        });
        item->setPosition({w - 6.0f * 15.0f + static_cast<float>(i) * 15.0f + 6.0f, 11.0f});
        menu->addChild(item);
    }
    swRow->addChild(menu, 2);
    stack->add(swRow, 22.0f);

    stack->add(rowSlider(w, "Panel Opacity", "interface.panel_opacity", 0.70f, 1.0f, 2, "", 0.98f,
        [this](float) { this->applyPanelOpacity(); }), 29.0f);
    stack->add(rowSlider(w, "Animation Speed", "home.anim_speed", 0.25f, 2.0f, 2, "x", 1.0f), 29.0f);
    stack->add(rowSlider(w, "FAB Scale", "home.floating_button.scale", 0.50f, 1.50f, 2, "x", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }), 29.0f);
    stack->add(rowSlider(w, "FAB Opacity", "home.floating_button.opacity", 0.10f, 1.0f, 2, "", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }), 29.0f);
    stack->add(rowActions(w, {
        {"Ripristina predefiniti", [] {
            Config::get().setColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
            Config::get().setColor("home.theme.title_accent", {0.0f, 0.898f, 1.0f, 1.0f});
            applyFloat("home.anim_speed", 1.0f);
            applyFloat("interface.panel_opacity", 0.98f);
            applyFloat("home.floating_button.scale", 1.0f);
            applyFloat("home.floating_button.opacity", 1.0f);
            Config::get().markDirty();
            MobileUI::get().refreshFloatingButton();
            axis::hacks::showQuickToast("Tema ripristinato", axis::hacks::ToastIcon::Success, 0.8f);
        }}
    }), 19.0f);

    stack->finalize();
    body->addChild(stack);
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
    this->closeSheet();
    this->refreshChrome();
    axis::hacks::showQuickToast("Profilo applicato", axis::hacks::ToastIcon::Success, 0.8f);
}

void MobileShell::fillProfilesSheet(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* stack = ShellStack::create(w);
    if (!stack) return;

    struct Profile { char const* name; char const* desc; };
    static Profile const profiles[] = {
        {"Legit / Safe",   "Nessun cheat - Safe Mode, CBS, StartPos"},
        {"Practice",       "Hitbox on Death, Practice Music, 0.75x"},
        {"Bot / Showcase", "Block Inputs, Solid Wave, FAB visibile"},
        {"Creator",        "Copy Hack, Object Bypass, Smooth Trail"},
    };

    for (int i = 0; i < 4; ++i) {
        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({w, 30.0f});

        auto* bg = makeBox(w, 28.0f, kCard);
        bg->setPosition({w * 0.5f, 15.0f});
        menu->addChild(bg, 0);
        auto* nameLbl = makeLbl(profiles[i].name, 0.30f, kText, w - 16.0f);
        nameLbl->setAnchorPoint({0.0f, 1.0f});
        nameLbl->setPosition({7.0f, 27.0f});
        menu->addChild(nameLbl, 1);
        auto* descLbl = makeLbl(profiles[i].desc, 0.40f, kDim, w - 14.0f, "chatFont.fnt");
        descLbl->setAnchorPoint({0.0f, 1.0f});
        descLbl->setPosition({7.0f, 17.0f});
        menu->addChild(descLbl, 1);

        auto* hit = CCNode::create();
        hit->setContentSize({w, 28.0f});
        auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, i](CCObject*) {
            this->applyProfile(i);
        });
        item->m_scaleMultiplier = 1.0f;
        item->setPosition({w * 0.5f, 15.0f});
        menu->addChild(item, 2);

        stack->add(menu, 30.0f, 3.0f);
    }

    stack->finalize();
    body->addChild(stack);
}

void MobileShell::fillActiveSheet(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* stack = ShellStack::create(w);
    if (!stack) return;

    // Safe Mode row
    auto* safeRow = CCMenu::create();
    safeRow->setAnchorPoint({0.0f, 0.0f});
    safeRow->setContentSize({w, 20.0f});
    auto* safeBg = makeBox(w, 19.0f, kCard);
    safeBg->setPosition({w * 0.5f, 10.0f});
    safeRow->addChild(safeBg, 0);
    auto* safeLbl = makeLbl("Safe Mode", 0.30f, kText);
    safeLbl->setAnchorPoint({0.0f, 0.5f});
    safeLbl->setPosition({7.0f, 10.0f});
    safeRow->addChild(safeLbl, 1);
    auto* safeSw = ShellSwitch::create();
    if (safeSw) {
        safeSw->setPosition({w - 26.0f, 4.0f});
        safeSw->setOn(Config::get().getBool("cheat_safety.safe_mode", false), false);
        safeRow->addChild(safeSw, 2);
    }
    auto* safeHit = CCNode::create();
    safeHit->setContentSize({w, 19.0f});
    auto* safeItem = CCMenuItemExt::createSpriteExtra(safeHit, [this, safeSw](CCObject*) {
        bool nv = !Config::get().getBool("cheat_safety.safe_mode", false);
        applyBool("cheat_safety.safe_mode", nv);
        if (safeSw) safeSw->setOn(nv, true);
        this->refreshRail();
    });
    safeItem->m_scaleMultiplier = 1.0f;
    safeItem->setPosition({w * 0.5f, 10.0f});
    safeRow->addChild(safeItem, 3);
    stack->add(safeRow, 20.0f, 5.0f);

    auto active = Config::get().getActiveCheatNames();
    if (active.empty()) {
        auto* ok = CCNode::create();
        ok->setContentSize({w, 26.0f});
        auto* okBg = makeBox(w, 26.0f, blend(kCard, kSuccess, 0.12f));
        okBg->setPosition({w * 0.5f, 13.0f});
        ok->addChild(okBg, 0);
        auto* okLbl = makeLbl("Nessun modificatore attivo", 0.28f, kSuccess, w - 12.0f);
        ok->addChildAtPosition(okLbl, Anchor::Center);
        stack->add(ok, 26.0f, 4.0f);
    } else {
        for (auto const& name : active) {
            auto* row = CCNode::create();
            row->setContentSize({w, 18.0f});
            auto* bg = makeBox(w, 18.0f, kCard);
            bg->setPosition({w * 0.5f, 9.0f});
            row->addChild(bg, 0);
            auto* lbl = makeLbl(name, 0.28f, kText, w - 12.0f);
            lbl->setAnchorPoint({0.0f, 0.5f});
            lbl->setPosition({7.0f, 9.0f});
            row->addChild(lbl, 1);
            stack->add(row, 18.0f, 2.0f);
        }
    }

    stack->add(rowActions(w, {
        {"Disattiva tutti", [] {
            Config::get().disableAllFlaggedCheats();
            Config::get().markDirty();
            axis::hacks::showQuickToast("Cheat disattivati", axis::hacks::ToastIcon::Success, 0.8f);
        }}
    }), 19.0f, 4.0f);

    stack->finalize();
    body->addChild(stack);
}

void MobileShell::closeNow() {
    if (m_closing) return;
    m_closing = true;
    closeSheet();
    Config::get().flushSave(true);
    if (s_open == this) s_open = nullptr;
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
    closeSheet();
    disableSubtree(this);
    Config::get().flushSave(true);
    if (s_open == this) s_open = nullptr;
    Popup::onClose(sender);
}

} // namespace axis::ui

// ============================================================================
// Public lifecycle API
// ============================================================================
namespace axis::ui {

void openMobileShell() {
    if (s_open) return;
    if (auto* shell = MobileShell::create()) {
        shell->show();
    }
}

void closeMobileShell() {
    if (s_open) s_open->closeNow();
}

bool isMobileShellOpen() {
    return s_open != nullptr;
}

cocos2d::CCNode* mobileShellNode() {
    return reinterpret_cast<cocos2d::CCNode*>(s_open);
}

} // namespace axis::ui
