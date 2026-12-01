// ============================================================================
// Axis Mobile 2 — Android shell ("Slate")
// ----------------------------------------------------------------------------
// Rewritten from scratch with a different rendering strategy than 1.x:
//
//   * No CCDrawNode geometry anywhere. Every rounded surface is a geode::NineSlice
//     (a textured sprite), so corners are antialiased by the texture, colours go
//     through the normal sprite path and no node is ever repainted in place. The
//     old vector fills rendered as solid neon blocks and stray triangles because
//     CCDrawNode blends premultiplied and glLineWidth is not honoured on GLES.
//   * No 840x430 "design canvas". Geometry is derived from the real window with a
//     single scale unit (u = winH / 560), so nothing is letterboxed or stretched.
//   * Opaque palette. State is shown with colour (accent vs slate) instead of
//     translucent washes that stacked into mush on screen.
//   * Cards measure themselves from explicit row heights, so the scroll content
//     height is exact and the scrollbar reflects the real list.
//
// Layout (build 1.5, page stack): the shell opens on an index page of nine
// numbered rows; a row pushes a full-width section page over the whole content
// area, with a back chip and the section name in the header. Actions live in a
// square dock on the right edge, the build plaque (version + commit hash) sits
// in the top-right corner of every screen and every modal, and sheets are
// centred modals. No side rail, no bottom tab bar, no gutter column.
// ============================================================================

#include "MobileShell.hpp"
#include "MobileUI.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"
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

// ---------------------------------------------------------------------------
// Metrics — one unit, derived from the real window height
// ---------------------------------------------------------------------------
float g_u = 1.0f;

inline float U(float v) { return v * g_u; }
inline float more(float a, float b) { return a > b ? a : b; }
inline float least(float a, float b) { return a < b ? a : b; }

// ---------------------------------------------------------------------------
// Palette (opaque)
// ---------------------------------------------------------------------------
cocos2d::ccColor3B const kBg{9, 9, 13};
cocos2d::ccColor3B const kRailBg{14, 14, 20};
cocos2d::ccColor3B const kCardBg{23, 23, 30};
cocos2d::ccColor3B const kCardEdge{40, 40, 51};
cocos2d::ccColor3B const kInsetBg{32, 32, 41};
cocos2d::ccColor3B const kLine{33, 33, 42};
cocos2d::ccColor3B const kSheetBg{18, 18, 24};
cocos2d::ccColor3B const kText{240, 240, 246};
cocos2d::ccColor3B const kDim{151, 151, 168};
cocos2d::ccColor3B const kMuted{99, 99, 115};
cocos2d::ccColor3B const kInk{8, 12, 17};
cocos2d::ccColor3B const kTrack{50, 50, 63};
cocos2d::ccColor3B const kSuccess{42, 220, 126};
cocos2d::ccColor3B const kWarn{255, 178, 44};
cocos2d::ccColor3B const kDanger{255, 80, 112};

// Build identity, rendered permanently in the corner plaque and in every sheet
// footer, so a stale .geode with the same file name is obvious at a glance.
// CMake injects AXIS_GIT_HASH from the checked-out commit.
#ifndef AXIS_GIT_HASH
#define AXIS_GIT_HASH "nogit"
#endif
char const* const kBuildVersion = "v1.5.0";
char const* const kBuildHash = AXIS_GIT_HASH;
// One contiguous literal on purpose: the packaged asset is verified in CI with
// `strings`, so the exact stamp must survive compilation as a single run.
char const* const kBuildStamp = "AXIS-UI-BUILD v1.5.0 " AXIS_GIT_HASH;

inline cocos2d::ccColor4B c4(cocos2d::ccColor3B c, GLubyte a = 255) {
    return {c.r, c.g, c.b, a};
}

cocos2d::ccColor3B mix(cocos2d::ccColor3B a, cocos2d::ccColor3B b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        static_cast<GLubyte>(a.r + (b.r - a.r) * t),
        static_cast<GLubyte>(a.g + (b.g - a.g) * t),
        static_cast<GLubyte>(a.b + (b.b - a.b) * t)
    };
}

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

// > 1 when the user slowed animations down (home.anim_speed is a speed factor).
float animScale() {
    float speed = std::clamp(Config::get().getFloat("home.anim_speed", 1.0f), 0.25f, 2.0f);
    return 1.0f / speed;
}

// ---------------------------------------------------------------------------
// Building blocks
// ---------------------------------------------------------------------------
geode::NineSlice* ns(float w, float h, cocos2d::ccColor3B col) {
    // The inset never exceeds ~45% of the shorter side: a corner slice larger than
    // the surface would overlap itself and bow the pill out of shape.
    float c = least(U(9.0f), least(w, h) * 0.45f);
    auto* s = geode::NineSlice::create("square02b_001.png", cocos2d::CCRect{},
                                       geode::NineSlice::Insets{c, c, c, c});
    if (!s) return nullptr;
    s->setAnchorPoint({0.0f, 0.0f});
    s->setContentSize({more(2.0f, w), more(2.0f, h)});
    s->setColor(col);
    return s;
}

// Card body: a fill surface with a one-unit edge, both textured nine-slices.
cocos2d::CCNode* framed(float w, float h, cocos2d::ccColor3B fill, cocos2d::ccColor3B edge) {
    auto* root = cocos2d::CCNode::create();
    root->setContentSize({more(2.0f, w), more(2.0f, h)});
    if (auto* b = ns(w, h, edge)) root->addChild(b, 0);
    float e = U(1.0f);
    if (auto* f = ns(w - e * 2.0f, h - e * 2.0f, fill)) {
        f->setPosition({e, e});
        root->addChild(f, 1);
    }
    return root;
}

cocos2d::CCLayerColor* line(float w, float h, cocos2d::ccColor3B col) {
    auto* l = cocos2d::CCLayerColor::create(c4(col), more(1.0f, w), more(1.0f, h));
    if (l) l->setAnchorPoint({0.0f, 0.0f});
    return l;
}

char const* fontFor(int weight) {
#ifdef GEODE_IS_ANDROID
    if (weight >= 2) return "sans-serif-bold";
    if (weight == 1) return "sans-serif-medium";
    return "sans-serif";
#else
    if (weight >= 1) return "Arial";
    return "Arial";
#endif
}

// CCLabelTTF keeps its own scale, so fitting is reset-then-shrink.
cocos2d::CCLabelTTF* txt(std::string const& text, float px, cocos2d::ccColor3B col,
                         int weight = 0, float maxW = 0.0f) {
    std::string shown = text.empty() ? std::string(" ") : text;
    auto* l = cocos2d::CCLabelTTF::create(shown.c_str(), fontFor(weight), more(1.0f, px));
    if (!l) return nullptr;
    l->setAnchorPoint({0.0f, 0.5f});
    l->setColor(col);
    if (maxW > 0.5f) {
        float w = l->getContentSize().width;
        if (w > maxW) l->setScale(maxW / w);
    }
    return l;
}

float txtW(cocos2d::CCNode* l) {
    if (!l) return 0.0f;
    return l->getContentSize().width * l->getScaleX();
}

void fitLabel(cocos2d::CCLabelTTF* l, float maxW) {
    if (!l) return;
    l->setScale(1.0f);
    float w = l->getContentSize().width;
    if (maxW > 0.5f && w > maxW) l->setScale(maxW / w);
}

cocos2d::CCSprite* ico(std::string const& path, float px, cocos2d::ccColor3B col) {
    if (path.empty()) return nullptr;
    auto* s = cocos2d::CCSprite::create(path.c_str());
    if (!s) return nullptr;
    auto sz = s->getContentSize();
    float d = more(sz.width, sz.height);
    if (d > 0.01f) s->setScale(px / d);
    s->setColor(col);
    return s;
}

// Invisible tap target. The visual lives as a normal child and the item only
// carries the hit box, so menu items never nest the row they sit on.
CCMenuItemSpriteExtra* hitItem(float w, float h, std::function<void()> cb) {
    auto* node = cocos2d::CCNode::create();
    node->setContentSize({more(2.0f, w), more(2.0f, h)});
    auto* item = CCMenuItemExt::createSpriteExtra(node, [cb](CCObject*) {
        if (cb) cb();
    });
    if (item) item->m_scaleMultiplier = 1.0f;
    return item;
}

CCMenu* menuBox(float w, float h, float x, float y) {
    auto* m = CCMenu::create();
    if (!m) return nullptr;
    m->setAnchorPoint({0.0f, 0.0f});
    m->setContentSize({more(2.0f, w), more(2.0f, h)});
    m->setPosition({x, y});
    return m;
}

// ---------------------------------------------------------------------------
// Config helpers
// ---------------------------------------------------------------------------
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

void toast(std::string const& msg, axis::hacks::ToastIcon icon = axis::hacks::ToastIcon::Info) {
    axis::hacks::showQuickToast(msg, icon, 0.9f);
}

// Live hooks: rows notify the shell so the rail badge and read-out keep up.
std::function<void()> g_sync;
std::function<void()> g_rebuild;

void syncVisuals() {
    if (g_sync) g_sync();
}

void rebuildTab() {
    if (g_rebuild) g_rebuild();
}

// ---------------------------------------------------------------------------
// Switch — textured track + textured knob, colour swap instead of a repaint
// ---------------------------------------------------------------------------
class Toggle : public cocos2d::CCNode {
public:
    static Toggle* create() {
        auto* ret = new Toggle();
        if (ret && ret->initToggle()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void setOn(bool on, bool animated) {
        m_on = on;
        if (m_track) m_track->setColor(on ? accentCol() : kTrack);
        if (!m_knob) return;
        cocos2d::CCPoint target{on ? m_w - m_pad - m_knobW : m_pad, m_pad};
        m_knob->stopAllActions();
        if (animated) {
            m_knob->runAction(cocos2d::CCEaseOut::create(
                cocos2d::CCMoveTo::create(0.12f * animScale(), target), 1.8f));
        } else {
            m_knob->setPosition(target);
        }
    }

    bool value() const { return m_on; }
    float boxW() const { return m_w; }
    float boxH() const { return m_h; }

protected:
    geode::NineSlice* m_track = nullptr;
    geode::NineSlice* m_knob = nullptr;
    float m_w = 1.0f;
    float m_h = 1.0f;
    float m_knobW = 1.0f;
    float m_pad = 1.0f;
    bool m_on = false;

    bool initToggle() {
        if (!cocos2d::CCNode::init()) return false;
        m_w = U(46.0f);
        m_h = U(26.0f);
        m_pad = U(3.0f);
        m_knobW = m_h - m_pad * 2.0f;
        this->setContentSize({m_w, m_h});
        m_track = ns(m_w, m_h, kTrack);
        if (m_track) this->addChild(m_track, 1);
        m_knob = ns(m_knobW, m_knobW, {255, 255, 255});
        if (m_knob) this->addChild(m_knob, 2);
        setOn(false, false);
        return true;
    }
};

// ---------------------------------------------------------------------------
// Slider — the fill is painted once and revealed with scaleX, the knob slides;
// nothing is re-tessellated while the finger is down.
// ---------------------------------------------------------------------------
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

    void setValue(float v) {
        float span = more(0.0001f, m_max - m_min);
        m_t = std::clamp((v - m_min) / span, 0.0f, 1.0f);
        refresh();
    }

    float value() const { return m_min + (m_max - m_min) * m_t; }

protected:
    float m_w = 100.0f;
    float m_h = 34.0f;
    float m_min = 0.0f;
    float m_max = 1.0f;
    float m_t = 0.0f;
    bool m_drag = false;
    cocos2d::CCLayerColor* m_fill = nullptr;
    geode::NineSlice* m_knob = nullptr;
    std::function<void(float)> m_onChange;

    bool initSlider(float width, float minV, float maxV, float value,
                    std::function<void(float)> onChange) {
        if (!cocos2d::CCLayer::init()) return false;
        m_w = more(U(40.0f), width);
        m_h = U(34.0f);
        m_min = minV;
        m_max = maxV;
        m_onChange = std::move(onChange);

        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, m_h});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-129);

        float bar = U(7.0f);
        float barY = (m_h - bar) * 0.5f;
        if (auto* track = line(m_w, bar, kTrack)) {
            track->setPosition({0.0f, barY});
            this->addChild(track, 1);
        }
        m_fill = line(m_w, bar, accentCol());
        if (m_fill) {
            m_fill->setPosition({0.0f, barY});
            this->addChild(m_fill, 2);
        }
        float knob = U(18.0f);
        m_knob = ns(knob, knob, {255, 255, 255});
        if (m_knob) this->addChild(m_knob, 3);

        setValue(value);
        return true;
    }

    void refresh() {
        float knob = U(18.0f);
        float usable = more(1.0f, m_w - knob);
        if (m_fill) m_fill->setScaleX(more(0.001f, (usable * m_t + knob * 0.5f) / m_w));
        if (m_knob) m_knob->setPosition({usable * m_t, (m_h - knob) * 0.5f});
    }

    void updateFrom(float localX) {
        m_t = std::clamp(localX / more(1.0f, m_w), 0.0f, 1.0f);
        refresh();
        if (m_onChange) m_onChange(value());
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch || !this->isVisible()) return false;
        cocos2d::CCPoint local = this->convertToNodeSpace(touch->getLocation());
        if (local.x < -U(6.0f) || local.x > m_w + U(6.0f) ||
            local.y < -U(6.0f) || local.y > m_h + U(6.0f)) {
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
        if (m_drag && touch) updateFrom(this->convertToNodeSpace(touch->getLocation()).x);
        m_drag = false;
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override { m_drag = false; }
};
// ---------------------------------------------------------------------------
// Vertical stack — exact height accounting, top-down placement
// ---------------------------------------------------------------------------
class VStack : public cocos2d::CCNode {
public:
    static VStack* create(float width, float padX, float gap) {
        auto* ret = new VStack();
        if (ret && ret->initStack(width, padX, gap)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void push(cocos2d::CCNode* node, float h) {
        if (!node) return;
        if (!m_items.empty()) m_total += m_gap;
        m_items.push_back({node, h});
        m_total += h;
    }

    float total() const { return m_total; }

    void close() {
        this->setContentSize({m_w, more(1.0f, m_total)});
        float y = m_total;
        for (auto& it : m_items) {
            y -= it.h;
            it.node->setPosition({m_pad, y});
            this->addChild(it.node, 1);
            y -= m_gap;
        }
    }

protected:
    struct Item {
        cocos2d::CCNode* node;
        float h;
    };
    std::vector<Item> m_items;
    float m_w = 1.0f;
    float m_pad = 0.0f;
    float m_gap = 0.0f;
    float m_total = 0.0f;

    bool initStack(float width, float padX, float gap) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = width;
        m_pad = padX;
        m_gap = gap;
        return true;
    }
};

struct Btn {
    std::string label;
    std::function<void()> cb;
    int kind = 0; // 0 neutral, 1 accent, 2 danger
};

struct Seg {
    std::string label;
    int value = 0;
};

// ---------------------------------------------------------------------------
// Card — header + rows, measures itself so the stream can be packed exactly
// ---------------------------------------------------------------------------
class Card : public cocos2d::CCNode {
public:
    static Card* create(float width, std::string const& title, std::string const& pill,
                        std::string const& icon);

    float bodyW() const { return m_w - m_pad * 2.0f; }
    float height() const { return m_h; }
    char const* label() const { return m_title.c_str(); }

    void toggle(std::string const& title, std::string const& desc, std::string const& key,
                bool hasOptions = false, std::function<void()> onOptions = nullptr,
                std::function<bool()> getter = nullptr,
                std::function<void(bool)> setter = nullptr);
    void slider(std::string const& title, std::string const& key, float minV, float maxV,
                int decimals, std::string const& unit, float defVal,
                std::function<void(float)> onSlide = nullptr);
    void presets(std::string const& key, std::vector<std::pair<std::string, float>> const& items);
    void buttons(std::vector<Btn> const& items);
    void note(std::string const& text);
    void bind(std::string const& name, std::string const& keyName);
    void chips(std::vector<std::pair<std::string, std::string>> const& items, int perRow = 2);
    void segment(std::vector<Seg> const& items, int current, std::function<void(int)> cb);
    void custom(cocos2d::CCNode* node, float h);

    void finish();
    void sync();

protected:
    struct Slot {
        cocos2d::CCNode* node;
        float h;
        float top;
    };

    bool initCard(float width, std::string const& title, std::string const& pill,
                  std::string const& icon);
    void addSlot(cocos2d::CCNode* node, float h, float gap = -1.0f);

    float m_w = 1.0f;
    float m_pad = 1.0f;
    float m_headH = 0.0f;
    float m_used = 0.0f;
    float m_h = 0.0f;
    bool m_done = false;
    std::string m_title;
    std::string m_pill;
    std::string m_icon;
    std::vector<Slot> m_slots;
    std::vector<std::function<void()>> m_sync;
};

// ---------------------------------------------------------------------------
// Modal gate for the sheets: eats every touch the panel itself did not claim,
// so the sliders and switches under the scrim can never be hit.
// ---------------------------------------------------------------------------
class SheetGate : public cocos2d::CCLayer {
public:
    static SheetGate* create(cocos2d::CCNode* panel, std::function<void()> onDismiss) {
        auto* ret = new SheetGate();
        if (ret && ret->initGate(panel, std::move(onDismiss))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    cocos2d::CCNode* m_panel = nullptr;
    std::function<void()> m_onDismiss;

    bool initGate(cocos2d::CCNode* panel, std::function<void()> onDismiss) {
        if (!cocos2d::CCLayer::init()) return false;
        m_panel = panel;
        m_onDismiss = std::move(onDismiss);
        this->setContentSize(cocos2d::CCDirector::sharedDirector()->getWinSize());
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-1000);
        return true;
    }

    bool ccTouchBegan(cocos2d::CCTouch*, cocos2d::CCEvent*) override { return true; }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch) return;
        auto p = touch->getLocation();
        bool inside = false;
        if (m_panel) {
            auto local = m_panel->convertToNodeSpace(p);
            inside = local.x >= 0.0f && local.y >= 0.0f &&
                     local.x <= m_panel->getContentSize().width &&
                     local.y <= m_panel->getContentSize().height;
        }
        if (!inside && m_onDismiss) m_onDismiss();
    }
};

void raiseSheetInput(cocos2d::CCNode* node) {
    if (!node) return;
    if (auto* layer = typeinfo_cast<cocos2d::CCLayer*>(node)) layer->setTouchPriority(-1100);
    if (auto* children = node->getChildren()) {
        for (unsigned int i = 0; i < children->count(); ++i) {
            raiseSheetInput(static_cast<cocos2d::CCNode*>(children->objectAtIndex(i)));
        }
    }
}
// ---------------------------------------------------------------------------
// Card implementation
// ---------------------------------------------------------------------------
Card* Card::create(float width, std::string const& title, std::string const& pill,
                   std::string const& icon) {
    auto* ret = new Card();
    if (ret && ret->initCard(width, title, pill, icon)) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool Card::initCard(float width, std::string const& title, std::string const& pill,
                    std::string const& icon) {
    if (!cocos2d::CCNode::init()) return false;
    m_w = more(U(150.0f), width);
    m_pad = 0.0f;
    m_title = title;
    m_pill = pill;
    m_icon = icon;
    m_headH = 0.0f;
    this->setContentSize({m_w, U(10.0f)});
    return true;
}

void Card::addSlot(cocos2d::CCNode* node, float h, float gap) {
    if (!node) return;
    if (!m_slots.empty()) m_used += (gap < 0.0f ? 0.0f : gap);
    m_slots.push_back({node, h, m_headH + m_used});
    m_used += h;
}

void Card::finish() {
    if (m_done) return;
    m_done = true;
    m_h = m_headH + m_used;
    this->setContentSize({m_w, m_h});

    // Flat block: rows sit straight on the stage and a single hairline closes each
    // one. No card surface, no header bar, no rounded container.
    float y = m_h;
    for (auto& s : m_slots) {
        y -= s.h;
        s.node->setPosition({m_pad, y});
        this->addChild(s.node, 2);
        if (auto* ln = line(m_w, U(1.0f), kLine)) {
            ln->setPosition({0.0f, y});
            this->addChild(ln, 1);
        }
    }
}

void Card::sync() {
    for (auto& f : m_sync) {
        if (f) f();
    }
}

void Card::toggle(std::string const& title, std::string const& desc, std::string const& key,
                  bool hasOptions, std::function<void()> onOptions,
                  std::function<bool()> getter, std::function<void(bool)> setter) {
    float w = bodyW();
    float h = U(52.0f);
    auto* row = cocos2d::CCNode::create();
    if (!row) return;
    row->setContentSize({w, h});

    auto* sw = Toggle::create();
    float swW = sw ? sw->boxW() : U(46.0f);
    float textW = more(U(40.0f), w - swW - U(16.0f));
    bool state = getter ? getter() : Config::get().getBool(key, false);

    if (auto* t = txt(title, U(15.0f), kText, 2, textW)) {
        t->setPosition({0.0f, desc.empty() ? h * 0.5f : h * 0.5f + U(8.0f)});
        row->addChild(t, 2);
    }
    if (!desc.empty()) {
        if (auto* d = txt(desc, U(11.5f), kDim, 0, textW)) {
            d->setPosition({0.0f, h * 0.5f - U(10.0f)});
            row->addChild(d, 2);
        }
    }
    if (sw) {
        sw->setPosition({w - swW, (h - sw->boxH()) * 0.5f});
        sw->setOn(state, false);
        row->addChild(sw, 3);
    }

    auto* menu = menuBox(w, h, 0.0f, 0.0f);
    if (menu) {
        auto flip = [key, getter, setter, sw]() {
            bool cur = getter ? getter() : Config::get().getBool(key, false);
            bool next = !cur;
            if (setter) setter(next);
            else applyBool(key, next);
            if (sw) sw->setOn(next, true);
            syncVisuals();
        };
        float rowHitW = more(U(30.0f), w - swW - U(8.0f));
        std::function<void()> rowCb = (hasOptions && onOptions) ? onOptions : std::function<void()>(flip);
        if (auto* it = hitItem(rowHitW, h, rowCb)) {
            it->setPosition({rowHitW * 0.5f, h * 0.5f});
            menu->addChild(it, 1);
        }
        if (sw) {
            float swHitW = swW + U(12.0f);
            if (auto* it = hitItem(swHitW, h, flip)) {
                it->setPosition({w - swHitW * 0.5f, h * 0.5f});
                menu->addChild(it, 2);
            }
        }
        row->addChild(menu, 4);
    }

    m_sync.push_back([sw, key, getter]() {
        bool v = getter ? getter() : Config::get().getBool(key, false);
        if (sw) sw->setOn(v, false);
    });

    addSlot(row, h);
}

void Card::slider(std::string const& title, std::string const& key, float minV, float maxV,
                  int decimals, std::string const& unit, float defVal,
                  std::function<void(float)> onSlide) {
    float w = bodyW();
    float h = U(58.0f);
    auto* row = cocos2d::CCNode::create();
    if (!row) return;
    row->setContentSize({w, h});

    float cur = std::clamp(Config::get().getFloat(key, defVal), minV, maxV);
    auto fmtVal = [decimals, unit](float v) {
        return fmt::format("{:.{}f}{}", v, decimals, unit);
    };

    if (auto* name = txt(title, U(14.0f), kText, 0, w - U(92.0f))) {
        name->setPosition({0.0f, h - U(12.0f)});
        row->addChild(name, 2);
    }
    auto* val = txt(fmtVal(cur), U(13.0f), accentCol(), 2);
    if (val) {
        val->setAnchorPoint({1.0f, 0.5f});
        val->setPosition({w, h - U(12.0f)});
        row->addChild(val, 2);
    }

    auto* sld = Slider::create(w, minV, maxV, cur, [key, val, fmtVal, onSlide](float v) {
        applyFloat(key, v);
        if (val) val->setString(fmtVal(v).c_str());
        if (onSlide) onSlide(v);
        syncVisuals();
    });
    if (sld) {
        sld->setPosition({0.0f, U(0.0f)});
        row->addChild(sld, 3);
    }

    m_sync.push_back([sld, val, key, defVal, minV, maxV, fmtVal]() {
        float v = std::clamp(Config::get().getFloat(key, defVal), minV, maxV);
        if (sld) sld->setValue(v);
        if (val) val->setString(fmtVal(v).c_str());
    });

    addSlot(row, h);
}

void Card::presets(std::string const& key, std::vector<std::pair<std::string, float>> const& items) {
    if (items.empty()) return;
    float w = bodyW();
    float h = U(34.0f);
    auto* row = cocos2d::CCNode::create();
    if (!row) return;
    row->setContentSize({w, h});

    int n = static_cast<int>(items.size());
    float gap = U(6.0f);
    float bw = (w - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    float cur = Config::get().getFloat(key, 1.0f);
    auto* menu = menuBox(w, h, 0.0f, 0.0f);

    for (int i = 0; i < n; ++i) {
        float x = static_cast<float>(i) * (bw + gap);
        bool active = std::abs(cur - items[i].second) < 0.005f;
        if (auto* bg = ns(bw, h, active ? accentCol() : kInsetBg)) {
            bg->setPosition({x, 0.0f});
            row->addChild(bg, 1);
        }
        if (auto* l = txt(items[i].first, U(11.5f), active ? kInk : kDim, 2, bw - U(8.0f))) {
            l->setAnchorPoint({0.5f, 0.5f});
            l->setPosition({x + bw * 0.5f, h * 0.5f});
            row->addChild(l, 2);
        }
        float val = items[i].second;
        std::string label = items[i].first;
        if (auto* it = hitItem(bw, h, [key, val, label]() {
                applyFloat(key, val);
                toast(fmt::format("{} set", label), axis::hacks::ToastIcon::Info);
                rebuildTab();
            })) {
            it->setPosition({x + bw * 0.5f, h * 0.5f});
            if (menu) menu->addChild(it, 3);
        }
    }
    if (menu) row->addChild(menu, 4);
    addSlot(row, h);
}

void Card::buttons(std::vector<Btn> const& items) {
    if (items.empty()) return;
    float w = bodyW();
    float h = U(40.0f);
    auto* row = cocos2d::CCNode::create();
    if (!row) return;
    row->setContentSize({w, h});

    int n = static_cast<int>(items.size());
    float gap = U(8.0f);
    float bw = (w - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    auto* menu = menuBox(w, h, 0.0f, 0.0f);

    for (int i = 0; i < n; ++i) {
        float x = static_cast<float>(i) * (bw + gap);
        ccColor3B bgCol = items[i].kind == 1 ? accentCol() : (items[i].kind == 2 ? kDanger : kInsetBg);
        ccColor3B fgCol = items[i].kind == 0 ? kText : kInk;
        if (auto* bg = ns(bw, h, bgCol)) {
            bg->setPosition({x, 0.0f});
            row->addChild(bg, 1);
        }
        if (auto* l = txt(items[i].label, U(12.0f), fgCol, 2, bw - U(14.0f))) {
            l->setAnchorPoint({0.5f, 0.5f});
            l->setPosition({x + bw * 0.5f, h * 0.5f});
            row->addChild(l, 2);
        }
        std::function<void()> cb = items[i].cb;
        if (auto* it = hitItem(bw, h, cb)) {
            it->setPosition({x + bw * 0.5f, h * 0.5f});
            if (menu) menu->addChild(it, 3);
        }
    }
    if (menu) row->addChild(menu, 4);
    addSlot(row, h);
}

void Card::note(std::string const& text) {
    float w = bodyW();
    float h = U(20.0f);
    auto* row = cocos2d::CCNode::create();
    if (!row) return;
    row->setContentSize({w, h});
    if (auto* l = txt(text, U(11.0f), kMuted, 0, w)) {
        l->setPosition({0.0f, h * 0.5f});
        row->addChild(l, 1);
    }
    addSlot(row, h);
}

void Card::bind(std::string const& name, std::string const& keyName) {
    float w = bodyW();
    float h = U(38.0f);
    auto* row = cocos2d::CCNode::create();
    if (!row) return;
    row->setContentSize({w, h});

    float pillW = U(90.0f);
    if (auto* l = txt(name, U(13.0f), kText, 0, more(U(40.0f), w - pillW - U(12.0f)))) {
        l->setPosition({0.0f, h * 0.5f});
        row->addChild(l, 2);
    }
    if (auto* p = ns(pillW, U(24.0f), kInsetBg)) {
        p->setPosition({w - pillW, (h - U(24.0f)) * 0.5f});
        row->addChild(p, 1);
    }
    if (auto* k = txt(keyName.empty() ? "Unbound" : keyName, U(10.0f),
                      keyName.empty() ? kMuted : kDim, 2, pillW - U(10.0f))) {
        k->setAnchorPoint({0.5f, 0.5f});
        k->setPosition({w - pillW * 0.5f, h * 0.5f});
        row->addChild(k, 2);
    }
    addSlot(row, h);
}

void Card::chips(std::vector<std::pair<std::string, std::string>> const& items, int perRow) {
    if (items.empty()) return;
    float w = bodyW();
    float gap = U(8.0f);
    int cols = std::max(1, perRow);
    int n = static_cast<int>(items.size());
    int rows = (n + cols - 1) / cols;
    float chipH = U(38.0f);
    float chipW = (w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    float h = chipH * static_cast<float>(rows) + gap * static_cast<float>(rows - 1);

    auto* node = cocos2d::CCNode::create();
    if (!node) return;
    node->setContentSize({w, h});
    auto* menu = menuBox(w, h, 0.0f, 0.0f);

    for (int i = 0; i < n; ++i) {
        int r = i / cols;
        int c = i % cols;
        float x = static_cast<float>(c) * (chipW + gap);
        float y = h - static_cast<float>(r + 1) * chipH - static_cast<float>(r) * gap;
        std::string key = items[i].second;
        bool on = Config::get().getBool(key, false);

        auto* bg = ns(chipW, chipH, on ? accentCol() : kInsetBg);
        if (bg) {
            bg->setPosition({x, y});
            node->addChild(bg, 1);
        }
        auto* l = txt(items[i].first, U(11.5f), on ? kInk : kDim, 2, chipW - U(12.0f));
        if (l) {
            l->setAnchorPoint({0.5f, 0.5f});
            l->setPosition({x + chipW * 0.5f, y + chipH * 0.5f});
            node->addChild(l, 2);
        }
        if (auto* it = hitItem(chipW, chipH, [bg, l, key]() {
                bool next = !Config::get().getBool(key, false);
                applyBool(key, next);
                if (bg) bg->setColor(next ? accentCol() : kInsetBg);
                if (l) l->setColor(next ? kInk : kDim);
                syncVisuals();
            })) {
            it->setPosition({x + chipW * 0.5f, y + chipH * 0.5f});
            if (menu) menu->addChild(it, 3);
        }
    }
    if (menu) node->addChild(menu, 4);
    addSlot(node, h);
}

void Card::segment(std::vector<Seg> const& items, int current, std::function<void(int)> cb) {
    if (items.empty()) return;
    float w = bodyW();
    float h = U(38.0f);
    auto* row = cocos2d::CCNode::create();
    if (!row) return;
    row->setContentSize({w, h});

    int n = static_cast<int>(items.size());
    float gap = U(6.0f);
    float bw = (w - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    auto* menu = menuBox(w, h, 0.0f, 0.0f);

    for (int i = 0; i < n; ++i) {
        float x = static_cast<float>(i) * (bw + gap);
        bool on = items[i].value == current;
        if (auto* bg = ns(bw, h, on ? accentCol() : kInsetBg)) {
            bg->setPosition({x, 0.0f});
            row->addChild(bg, 1);
        }
        if (auto* l = txt(items[i].label, U(11.5f), on ? kInk : kDim, 2, bw - U(8.0f))) {
            l->setAnchorPoint({0.5f, 0.5f});
            l->setPosition({x + bw * 0.5f, h * 0.5f});
            row->addChild(l, 2);
        }
        int value = items[i].value;
        if (auto* it = hitItem(bw, h, [cb, value]() {
                if (cb) cb(value);
            })) {
            it->setPosition({x + bw * 0.5f, h * 0.5f});
            if (menu) menu->addChild(it, 3);
        }
    }
    if (menu) row->addChild(menu, 4);
    addSlot(row, h);
}

void Card::custom(cocos2d::CCNode* node, float h) {
    addSlot(node, h);
}
// ---------------------------------------------------------------------------
// Sections and searchable catalog
// ---------------------------------------------------------------------------
struct SectionDef {
    std::string label;
    std::string title;
    std::string sub;
    std::string icon;
};

std::vector<SectionDef> const& sections() {
    static std::vector<SectionDef> const defs = {
        {"Home",   "Home",         "Quick access and core controls",      "axis_ic_layout_grid.png"_spr},
        {"Play",   "Gameplay",     "Safety, practice and collisions",      "axis_ic_gamepad_2.png"_spr},
        {"Speed",  "Speedhack",    "Speed, TPS and frame stepper",         "axis_ic_gauge.png"_spr},
        {"Bot",    "Bot & Macros", "Recording, replay and library",        "axis_ic_bot.png"_spr},
        {"Look",   "Cosmetic",     "Visual cleanup and player style",      "axis_ic_palette.png"_spr},
        {"Build",  "Creator",      "Editor tools and limits",              "axis_ic_hammer.png"_spr},
        {"Unlock", "Bypass",       "Client unlocks and restrictions",      "axis_ic_lock_open.png"_spr},
        {"UI",     "Interface",    "Theme, motion and floating button",    "axis_ic_settings.png"_spr},
        {"Touch",  "Controls",     "On-screen widgets and keybinds",       "axis_ic_timer.png"_spr},
    };
    return defs;
}

struct CatalogEntry {
    std::string label;
    std::string key;
    int tab;
    std::string desc;
};

std::vector<CatalogEntry> const& catalog() {
    static std::vector<CatalogEntry> const entries = {
        {"Noclip", "level.noclip", 1, "Ignore lethal collisions"},
        {"Noclip Tint", "level.noclip.tint", 1, "Red tint on contact with hazards"},
        {"Safe Mode", "cheat_safety.safe_mode", 0, "Blocks progress saving"},
        {"Auto Safe Mode", "cheat_safety.auto_safe_mode", 0, "Enables Safe Mode with modifiers"},
        {"Practice Music", "level.practice_music", 1, "Original song in Practice Mode"},
        {"StartPos Switcher", "level.startpos_switcher", 1, "Cycle through StartPos quickly"},
        {"Smart StartPos", "level.smart_startpos", 1, "Restores gamemode, speed and size"},
        {"Show Hitboxes", "level.show_hitboxes", 1, "Draw solid and hazard hitboxes"},
        {"Hitboxes on Death", "level.show_hitboxes_on_death", 1, "Hitboxes at the moment of death"},
        {"Hitbox Trail", "level.show_hitboxes_trail", 1, "Persistent hitbox trail"},
        {"Show Trajectory", "level.show_trajectory", 1, "Predict wave and ship trajectory"},
        {"Show Layout", "level.show_layout", 4, "Layout mode with clean visuals"},
        {"Click Between Frames", "level.cbf", 1, "Sub-tick input resolution"},
        {"Frame Stepper", "level.frame_stepper", 2, "Advance one frame at a time"},
        {"Confirm Exit", "level.confirm_exit", 1, "Ask before leaving a level"},
        {"Coins in Practice", "level.collect_coins_practice", 1, "Collect coins in Practice"},
        {"Auto Clicker", "level.auto_clicker", 1, "Timed automatic clicks"},
        {"Speedhack", "speedhack.enabled", 2, "Engine speed multiplier"},
        {"Speed Multiplier", "speedhack.speed", 2, "Current speed value"},
        {"Audio Pitch Sync", "speedhack.audio", 2, "Sync FMOD pitch to speed"},
        {"Gameplay Only", "speedhack.gameplay_only", 2, "Only speed up during gameplay"},
        {"TPS Bypass", "display.physics_tps", 2, "Unlock the physics tickrate"},
        {"Lock Physics Delta", "display.lock_delta", 2, "Stable physics delta"},
        {"Macro Playback", "replay.state", 3, "Record or play a macro"},
        {"Block Inputs", "replay.block_inputs", 3, "Ignore input during replay"},
        {"Allow Randomness", "replay.allow_randomness", 3, "Keep physics variance"},
        {"Macro Auto-Save", "replay.auto_save", 3, "Save when recording ends"},
        {"Solid Wave Trail", "cosmetic.solid_wave_trail", 4, "Solid wave trail"},
        {"No Wave Trail", "cosmetic.no_wave_trail", 4, "Remove the wave trail"},
        {"No Particles", "cosmetic.no_particles", 4, "Remove particles"},
        {"No Glow", "cosmetic.no_glow", 4, "Remove object glow"},
        {"No Pulse", "cosmetic.no_pulse", 4, "Disable audio pulsing"},
        {"No Shaders", "cosmetic.no_shaders", 4, "Disable shaders"},
        {"Hide Player", "cosmetic.hide_player", 4, "Hide the player"},
        {"Accurate Percentage", "cosmetic.accurate_percentage", 4, "More accurate percentage"},
        {"Trail Always On", "cosmetic.trail_always_on", 4, "Keep the trail visible"},
        {"Copy Hack", "creator.copy_hack", 5, "Copy online levels"},
        {"Verify Hack", "creator.verify_hack", 5, "Publish without verifying"},
        {"Level Edit", "creator.level_edit", 5, "Edit online levels"},
        {"Custom Object Bypass", "creator.custom_object_bypass", 5, "No custom object limit"},
        {"Free Scroll", "creator.free_scroll", 5, "Scroll past the canvas"},
        {"Hide Grid", "creator.hide_grid", 5, "Hide the editor grid"},
        {"Smooth Editor Trail", "creator.smooth_editor_trail", 5, "Smooth playtest trail"},
        {"Unlock Icons", "bypass.unlock_icons", 6, "Unlock icons, trails and colours"},
        {"Main Levels", "bypass.main_levels", 6, "Unlock official levels"},
        {"Slider Limit", "bypass.slider_limit", 6, "Values past the scale"},
        {"Text Length", "bypass.text_length", 6, "Text past the limit"},
        {"Anti Kick", "bypass.anti_kick", 6, "Avoid automatic kicks"},
        {"FPS Counter", "status.fps", 0, "Live FPS in the HUD"},
        {"CPS Counter", "status.cps", 0, "Clicks per second and total"},
        {"Best Run", "status.best_run", 0, "Best percentage this session"},
        {"Noclip Accuracy Label", "status.noclip_accuracy", 0, "Noclip accuracy in the HUD"},
        {"Macro Status Label", "status.replay_state", 0, "Macro state in the HUD"},
        {"Hide HUD", "status.hide", 8, "Hide every HUD label"},
        {"HUD Opacity", "status.opacity", 8, "HUD and widget opacity"},
        {"Floating Button", "home.floating_button", 7, "Axis floating button"},
        {"FAB In Gameplay", "home.floating_button.show_in_level", 7, "Show the FAB in levels"},
        {"FAB Allow Drag", "home.floating_button.allow_drag", 7, "Move the FAB freely"},
        {"Panel Opacity", "interface.panel_opacity", 7, "Menu panel opacity"},
        {"Animation Speed", "home.anim_speed", 7, "Menu animation speed"},
        {"StartPos Arrows", "level.startpos_switcher.classic_ui", 8, "On-screen StartPos arrows"},
        {"HUD In Editor", "status.show_in_editor", 8, "Show HUD in the editor"},
    };
    return entries;
}

bool matches(std::string const& query, std::string const& hay) {
    if (query.empty()) return true;
    std::string q, h;
    for (unsigned char c : query) q.push_back(static_cast<char>(std::tolower(c)));
    for (unsigned char c : hay) h.push_back(static_cast<char>(std::tolower(c)));
    size_t pos = 0;
    while (pos < q.size()) {
        while (pos < q.size() && std::isspace(static_cast<unsigned char>(q[pos]))) ++pos;
        size_t end = pos;
        while (end < q.size() && !std::isspace(static_cast<unsigned char>(q[end]))) ++end;
        if (end > pos) {
            std::string token = q.substr(pos, end - pos);
            if (h.find(token) == std::string::npos) return false;
        }
        pos = end;
    }
    return true;
}

bool botEnabled() {
    return Config::get().getInt("replay.state", 0) != 0;
}

int botMode() {
    return std::clamp(Config::get().getInt("replay.state", 0), 0, 2);
}

// ---------------------------------------------------------------------------
// Shell
// ---------------------------------------------------------------------------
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
    void finishClose();
    void onClose(CCObject* sender) override;

protected:
    bool initShell();
    void buildDock();
    void buildHeader();
    void buildPlaque(cocos2d::CCNode* parent, float rightX, float topY);
    void buildContent();
    void fillIndex(cocos2d::CCNode* layer);
    void openPage(int idx, bool animate);
    void scheduleRebuild();
    void doScheduledRebuild();
    void refreshChrome();

    void openSheet(int kind);
    void closeSheet(bool animate);
    void scheduleSheet(int kind);
    void doScheduledSheet();

    Card* card(std::string const& title, std::string const& pill, std::string const& icon);
    void cardsHome();
    void cardsGameplay();
    void cardsSpeed();
    void cardsBot();
    void cardsCosmetic();
    void cardsCreator();
    void cardsBypass();
    void cardsInterface();
    void cardsControls();

    void fillSearch(cocos2d::CCNode* body, float w);
    void fillTheme(cocos2d::CCNode* body, float w);
    void fillProfiles(cocos2d::CCNode* body, float w);
    void fillActive(cocos2d::CCNode* body, float w);
    void applyAccent(std::array<float, 4> const& rgb);
    void applyProfile(int idx);

    void update(float dt) override;

    float m_winW = 0.0f;
    float m_winH = 0.0f;
    float m_dockW = 0.0f;
    float m_headH = 0.0f;
    float m_contentX = 0.0f;
    float m_contentW = 0.0f;
    float m_contentH = 0.0f;
    float m_gutter = 0.0f;
    float m_colW = 0.0f;

    int m_tab = 0;
    bool m_closing = false;
    bool m_closed = false;
    bool m_pendingRebuild = false;
    bool m_sheetPending = false;
    int m_pendingSheet = 0;
    int m_filter = 0;
    std::string m_query;

    float m_badgeW = 0.0f;
    float m_statAccum = 0.0f;

    geode::WeakRef<TextInput> m_searchInput;
    geode::WeakRef<ScrollLayer> m_searchScroll;

    cocos2d::CCNode* m_contentHost = nullptr;
    geode::ScrollLayer* m_scroll = nullptr;
    cocos2d::CCNode* m_sheetHost = nullptr;
    cocos2d::CCNode* m_sheetPanel = nullptr;
    int m_sheetKind = 0;

    std::vector<Card*> m_cards;
    cocos2d::CCNode* m_headHost = nullptr;

    cocos2d::CCLabelTTF* m_statLbl = nullptr;
    geode::NineSlice* m_statPill = nullptr;
    cocos2d::CCLabelTTF* m_badgeLbl = nullptr;
};

MobileShell* s_open = nullptr;

bool MobileShell::initShell() {
    auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
    if (!Popup::init(win.width, win.height)) return false;
    s_open = this;
    this->setID("axis-mobile-shell"_spr);
    if (m_bgSprite) m_bgSprite->setVisible(false);
    if (m_closeBtn) m_closeBtn->setVisible(false);

    m_winW = win.width;
    m_winH = win.height;
    g_u = std::clamp(least(m_winW / 900.0f, m_winH / 560.0f), 0.8f, 2.4f);

    if (auto* stage = line(m_winW, m_winH, kBg)) {
        stage->setPosition({0.0f, 0.0f});
        m_mainLayer->addChild(stage, 0);
    }

    // Structure of build 1.5: a page stack. The shell opens on an index page of
    // nine numbered rows; a row pushes a full-width section page that replaces the
    // whole content area and offers a back chip in the header. Actions live in a
    // square dock on the right edge. No side rail, no bottom tab bar.
    m_dockW = std::clamp(U(70.0f), U(62.0f), U(96.0f));
    m_headH = U(112.0f);
    m_contentX = U(22.0f);
    m_contentW = more(U(220.0f), m_winW - m_dockW - U(44.0f));
    m_contentH = more(U(120.0f), m_winH - m_headH - U(10.0f));
    m_gutter = 0.0f;
    m_colW = m_contentW;

    buildDock();

    g_sync = [this]() { this->refreshChrome(); };
    g_rebuild = [this]() { this->scheduleRebuild(); };

    openPage(0, false);
    this->scheduleUpdate();
    return true;
}

void MobileShell::buildDock() {
    float dx = m_winW - m_dockW;
    if (auto* bg = line(m_dockW, m_winH, kRailBg)) {
        bg->setPosition({dx, 0.0f});
        m_mainLayer->addChild(bg, 4);
    }
    if (auto* edge = line(U(1.0f), m_winH, kLine)) {
        edge->setPosition({dx, 0.0f});
        m_mainLayer->addChild(edge, 5);
    }
    // Hard accent bar across the top of the dock. This chrome is deliberately
    // square: no pills, no rounded rail, one coloured spine at the edge.
    if (auto* mark = line(m_dockW, U(3.0f), accentCol())) {
        mark->setPosition({dx, m_winH - U(3.0f)});
        m_mainLayer->addChild(mark, 6);
    }

    float b = U(42.0f);
    float bx = dx + (m_dockW - b) * 0.5f;
    float y = m_winH - U(20.0f) - b;
    float pitch = b + U(10.0f);

    struct DockAction {
        char const* icon;
        std::function<void()> cb;
    };
    std::vector<DockAction> acts = {
        {"axis_ic_search.png"_spr, [this]() { this->openSheet(1); }},
        {"axis_ic_palette.png"_spr, [this]() { this->openSheet(2); }},
        {"axis_ic_save.png"_spr, [this]() { this->openSheet(3); }},
        {"axis_ic_shield.png"_spr, [this]() { this->openSheet(4); }},
    };

    for (auto const& a : acts) {
        if (auto* bg = line(b, b, kInsetBg)) {
            bg->setPosition({bx, y});
            m_mainLayer->addChild(bg, 6);
        }
        if (auto* ic = ico(a.icon, U(17.0f), kDim)) {
            ic->setPosition({bx + b * 0.5f, y + b * 0.5f});
            m_mainLayer->addChild(ic, 7);
        }
        if (auto* menu = menuBox(b, b, bx, y)) {
            if (auto* it = hitItem(b, b, a.cb)) {
                it->setPosition({b * 0.5f, b * 0.5f});
                menu->addChild(it, 1);
            }
            m_mainLayer->addChild(menu, 8);
        }
        y -= pitch;
    }

    // Close is anchored at the bottom of the dock, away from the tools.
    float cy = U(18.0f);
    if (auto* bg = line(b, b, kInsetBg)) {
        bg->setPosition({bx, cy});
        m_mainLayer->addChild(bg, 6);
    }
    if (auto* ic = ico("axis_ic_x.png"_spr, U(16.0f), kDanger)) {
        ic->setPosition({bx + b * 0.5f, cy + b * 0.5f});
        m_mainLayer->addChild(ic, 7);
    }
    if (auto* menu = menuBox(b, b, bx, cy)) {
        if (auto* it = hitItem(b, b, [this]() { this->closeNow(); })) {
            it->setPosition({b * 0.5f, b * 0.5f});
            menu->addChild(it, 1);
        }
        m_mainLayer->addChild(menu, 8);
    }
}

void MobileShell::buildPlaque(cocos2d::CCNode* parent, float rightX, float topY) {
    if (!parent) return;
    auto* tag = txt(kBuildStamp, U(9.0f), accentCol(), 2);
    float w = txtW(tag) + U(18.0f);
    float h = U(24.0f);
    float x = rightX - w;
    float y = topY - h;

    if (auto* bg = line(w, h, cocos2d::ccColor3B{0, 0, 0})) {
        bg->setPosition({x, y});
        parent->addChild(bg, 20);
    }
    // Hard one-unit accent border: square corners, no nine-slice rounding.
    float t = U(1.0f);
    if (auto* l1 = line(w, t, accentCol())) { l1->setPosition({x, y}); parent->addChild(l1, 21); }
    if (auto* l2 = line(w, t, accentCol())) { l2->setPosition({x, y + h - t}); parent->addChild(l2, 21); }
    if (auto* l3 = line(t, h, accentCol())) { l3->setPosition({x, y}); parent->addChild(l3, 21); }
    if (auto* l4 = line(t, h, accentCol())) { l4->setPosition({x + w - t, y}); parent->addChild(l4, 21); }
    if (tag) {
        tag->setPosition({x + U(9.0f), y + h * 0.5f});
        parent->addChild(tag, 22);
    }
}

void MobileShell::buildHeader() {
    if (m_headHost) {
        m_headHost->removeFromParent();
        m_headHost = nullptr;
    }
    m_badgeLbl = nullptr;
    m_statLbl = nullptr;
    m_statPill = nullptr;

    float hw = m_winW - m_dockW;
    m_headHost = cocos2d::CCNode::create();
    if (!m_headHost) return;
    m_headHost->setContentSize({hw, m_headH});
    m_headHost->setPosition({0.0f, m_winH - m_headH});
    m_mainLayer->addChild(m_headHost, 5);

    if (auto* bg = line(hw, m_headH, kBg)) {
        bg->setPosition({0.0f, 0.0f});
        m_headHost->addChild(bg, 0);
    }
    if (auto* edge = line(hw, U(1.0f), kLine)) {
        edge->setPosition({0.0f, U(1.0f)});
        m_headHost->addChild(edge, 1);
    }

    float left = U(22.0f);
    if (m_tab == 0) {
        if (auto* spine = line(U(3.0f), U(30.0f), accentCol())) {
            spine->setPosition({left, m_headH - U(58.0f)});
            m_headHost->addChild(spine, 2);
        }
        if (auto* t = txt("Axis console", U(26.0f), kText, 2)) {
            t->setPosition({left + U(13.0f), m_headH - U(43.0f)});
            m_headHost->addChild(t, 3);
        }
        if (auto* s = txt(fmt::format("{} sections - tap a row to open", sections().size()),
                          U(10.0f), kDim, 0, hw - U(240.0f))) {
            s->setPosition({left + U(13.0f), m_headH - U(70.0f)});
            m_headHost->addChild(s, 3);
        }
    } else {
        auto const& defs = sections();
        int i = std::clamp(m_tab - 1, 0, static_cast<int>(defs.size()) - 1);
        float bb = U(32.0f);
        float by = m_headH - U(14.0f) - bb;
        if (auto* bg = line(bb, bb, kInsetBg)) {
            bg->setPosition({left, by});
            m_headHost->addChild(bg, 2);
        }
        if (auto* ch = ico("axis_ic_chevron_left.png"_spr, U(16.0f), kText)) {
            ch->setPosition({left + bb * 0.5f, by + bb * 0.5f});
            m_headHost->addChild(ch, 3);
        }
        if (auto* menu = menuBox(bb, bb, left, by)) {
            if (auto* it = hitItem(bb, bb, [this]() { this->openPage(0, true); })) {
                it->setPosition({bb * 0.5f, bb * 0.5f});
                menu->addChild(it, 1);
            }
            m_headHost->addChild(menu, 4);
        }
        std::string crumb = fmt::format("AXIS / {}", defs[i].title);
        for (auto& c : crumb) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (auto* c = txt(crumb, U(9.0f), kMuted, 2)) {
            c->setPosition({left + bb + U(12.0f), by + bb - U(9.0f)});
            m_headHost->addChild(c, 3);
        }
        if (auto* t = txt(defs[i].title, U(23.0f), kText, 2, hw - U(260.0f))) {
            t->setPosition({left + bb + U(12.0f), by + U(5.0f)});
            m_headHost->addChild(t, 3);
        }
        if (auto* s = txt(defs[i].sub, U(9.5f), kDim, 0, hw - U(260.0f))) {
            s->setPosition({left + bb + U(12.0f), by - U(11.0f)});
            m_headHost->addChild(s, 3);
        }
    }

    // Permanent build plaque: top-right corner, hard border, square corners.
    buildPlaque(m_headHost, hw - U(16.0f), m_headH - U(10.0f));

    float badgeW = U(102.0f);
    float badgeH = U(20.0f);
    float bx = hw - U(16.0f) - badgeW;
    float badY = m_headH - U(46.0f) - badgeH;
    m_badgeW = badgeW;
    if (auto* pill = line(badgeW, badgeH, kInsetBg)) {
        pill->setPosition({bx, badY});
        m_headHost->addChild(pill, 2);
    }
    m_badgeLbl = txt("clean", U(9.5f), kSuccess, 2, badgeW - U(10.0f));
    if (m_badgeLbl) {
        m_badgeLbl->setAnchorPoint({0.5f, 0.5f});
        m_badgeLbl->setPosition({bx + badgeW * 0.5f, badY + badgeH * 0.5f});
        m_headHost->addChild(m_badgeLbl, 3);
    }
    if (auto* menu = menuBox(badgeW, badgeH, bx, badY)) {
        if (auto* it = hitItem(badgeW, badgeH, [this]() { this->openSheet(4); })) {
            it->setPosition({badgeW * 0.5f, badgeH * 0.5f});
            menu->addChild(it, 1);
        }
        m_headHost->addChild(menu, 4);
    }

    m_statLbl = txt("-- FPS", U(9.5f), kDim, 1, badgeW);
    if (m_statLbl) {
        m_statLbl->setAnchorPoint({1.0f, 0.5f});
        m_statLbl->setPosition({bx + badgeW, badY - U(11.0f)});
        m_headHost->addChild(m_statLbl, 3);
    }
}




void MobileShell::openPage(int idx, bool animate) {
    auto const& defs = sections();
    int n = static_cast<int>(defs.size());
    int next = std::clamp(idx, 0, n);
    int dir = (next == 0) ? -1 : 1;
    m_tab = next;

    if (m_sheetKind != 0) this->closeSheet(true);

    buildHeader();
    buildContent();

    if (animate && m_contentHost) {
        cocos2d::CCPoint target = m_contentHost->getPosition();
        m_contentHost->stopAllActions();
        m_contentHost->setPosition({target.x + U(44.0f) * static_cast<float>(dir), target.y});
        m_contentHost->runAction(cocos2d::CCEaseOut::create(
            cocos2d::CCMoveTo::create(0.18f * animScale(), target), 1.9f));
    }
}


Card* MobileShell::card(std::string const& title, std::string const& pill, std::string const& icon) {
    auto* c = Card::create(m_colW, title, pill, icon);
    if (c) m_cards.push_back(c);
    return c;
}

void MobileShell::buildContent() {
    if (m_contentHost) {
        m_contentHost->removeFromParent();
        m_contentHost = nullptr;
    }
    m_cards.clear();
    m_scroll = nullptr;

    m_contentHost = cocos2d::CCNode::create();
    if (!m_contentHost) return;
    m_contentHost->setContentSize({m_contentW, m_contentH});
    m_contentHost->setPosition({m_contentX, U(6.0f)});
    m_mainLayer->addChild(m_contentHost, 6);

    auto* scroll = ScrollLayer::create({m_contentW, m_contentH});
    if (!scroll) return;
    scroll->setAnchorPoint({0.0f, 0.0f});
    scroll->setPosition({0.0f, 0.0f});
    scroll->setStealingTouches(true);
    scroll->setCancelTouchLimit(U(8.0f));
    m_contentHost->addChild(scroll, 1);
    m_scroll = scroll;

    if (m_tab == 0) {
        // Root of the stack: the numbered index of every section.
        fillIndex(scroll->m_contentLayer);
    } else {
        switch (m_tab) {
            case 1: cardsHome(); break;
            case 2: cardsGameplay(); break;
            case 3: cardsSpeed(); break;
            case 4: cardsBot(); break;
            case 5: cardsCosmetic(); break;
            case 6: cardsCreator(); break;
            case 7: cardsBypass(); break;
            case 8: cardsInterface(); break;
            case 9: cardsControls(); break;
            default: cardsHome(); break;
        }
        for (auto* c : m_cards) c->finish();

        auto* layer = scroll->m_contentLayer;
        float headGap = U(30.0f);
        float gapGroup = U(26.0f);
        float cursor = U(4.0f);

        for (auto* c : m_cards) {
            cursor += headGap;
            c->setPosition({0.0f, -(cursor + c->height())});
            layer->addChild(c, 1);
            cursor += c->height() + gapGroup;
        }

        float layerH = more(cursor + U(20.0f), m_contentH);
        layer->setContentSize({m_contentW, layerH});
        for (auto* c : m_cards) c->setPositionY(c->getPositionY() + layerH);

        // Group captions: square accent tick + uppercase caption, above each block.
        for (auto* c : m_cards) {
            float topY = c->getPositionY() + c->height();
            std::string lab = c->label();
            for (auto& ch : lab) {
                ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            }
            if (auto* tick = line(U(3.0f), U(11.0f), accentCol())) {
                tick->setPosition({0.0f, topY + U(8.0f)});
                layer->addChild(tick, 3);
            }
            if (auto* g = txt(lab, U(9.5f), kMuted, 2, m_contentW - U(20.0f))) {
                g->setPosition({U(11.0f), topY + U(13.5f)});
                layer->addChild(g, 3);
            }
        }
    }

    scroll->scrollToTop();

    if (auto* bar = Scrollbar::create(scroll)) {
        bar->setPosition({m_contentW - U(3.0f), m_contentH * 0.5f});
        m_contentHost->addChild(bar, 2);
    }

    refreshChrome();
}

void MobileShell::fillIndex(cocos2d::CCNode* layer) {
    if (!layer) return;
    auto const& defs = sections();
    int n = static_cast<int>(defs.size());
    if (n <= 0) return;

    float rowH = U(74.0f);
    float gap = U(8.0f);
    float total = rowH * static_cast<float>(n) + gap * static_cast<float>(n - 1) + U(24.0f);
    float layerH = more(total, m_contentH);
    layer->setContentSize({m_contentW, layerH});

    float y = layerH - U(4.0f);
    for (int i = 0; i < n; ++i) {
        float ry = y - rowH;

        if (auto* bg = line(m_contentW, rowH, kCardBg)) {
            bg->setPosition({0.0f, ry});
            layer->addChild(bg, 0);
        }
        if (auto* edge = line(m_contentW, U(1.0f), kCardEdge)) {
            edge->setPosition({0.0f, ry});
            layer->addChild(edge, 1);
        }
        if (auto* spine = line(U(3.0f), rowH, accentCol())) {
            spine->setPosition({0.0f, ry});
            layer->addChild(spine, 1);
        }
        if (auto* num = txt(fmt::format("{:02}", i + 1), U(20.0f), kMuted, 2)) {
            num->setPosition({U(16.0f), ry + rowH * 0.5f});
            layer->addChild(num, 2);
        }
        if (auto* t = txt(defs[i].title, U(15.5f), kText, 2)) {
            t->setPosition({U(62.0f), ry + rowH * 0.64f});
            layer->addChild(t, 2);
        }
        if (auto* s = txt(defs[i].sub, U(9.5f), kDim, 0, m_contentW - U(150.0f))) {
            s->setPosition({U(62.0f), ry + rowH * 0.28f});
            layer->addChild(s, 2);
        }
        if (auto* ch = ico("axis_ic_chevron_right.png"_spr, U(15.0f), kMuted)) {
            ch->setPosition({m_contentW - U(20.0f), ry + rowH * 0.5f});
            layer->addChild(ch, 2);
        }
        if (auto* menu = menuBox(m_contentW, rowH, 0.0f, ry)) {
            if (auto* it = hitItem(m_contentW, rowH, [this, i]() { this->openPage(i + 1, true); })) {
                it->setPosition({m_contentW * 0.5f, rowH * 0.5f});
                menu->addChild(it, 1);
            }
            layer->addChild(menu, 3);
        }

        y = ry - gap;
    }
}


void MobileShell::refreshChrome() {
    auto active = Config::get().getActiveCheatNames();
    bool safe = Config::get().isSafeModeActive();

    std::string badge = "clean";
    cocos2d::ccColor3B badgeCol = kSuccess;
    if (!active.empty()) {
        badge = fmt::format("{} active", active.size());
        badgeCol = safe ? kWarn : kDanger;
    } else if (botEnabled()) {
        badge = "bot";
        badgeCol = kDanger;
    } else if (safe) {
        badge = "safe";
        badgeCol = kWarn;
    }
    if (m_badgeLbl) {
        m_badgeLbl->setString(badge.c_str());
        m_badgeLbl->setColor(badgeCol);
        fitLabel(m_badgeLbl, m_badgeW - U(8.0f));
    }
    if (m_statLbl) {
        int fps = static_cast<int>(std::lround(axis::hacks::getMeasuredFPS()));
        int cps = axis::hacks::getCurrentCPS();
        m_statLbl->setString(fmt::format("{} FPS   {} CPS", fps, cps).c_str());
        fitLabel(m_statLbl, m_statPill ? m_statPill->getContentSize().width - U(10.0f) : U(140.0f));
    }
    for (auto* c : m_cards) {
        if (c) c->sync();
    }
}

void MobileShell::scheduleRebuild() {
    if (m_closing || m_pendingRebuild) return;
    m_pendingRebuild = true;
    this->runAction(cocos2d::CCSequence::create(
        cocos2d::CCDelayTime::create(0.03f),
        cocos2d::CCCallFunc::create(this, callfunc_selector(MobileShell::doScheduledRebuild)),
        nullptr));
}

void MobileShell::doScheduledRebuild() {
    m_pendingRebuild = false;
    if (m_closing) return;
    buildContent();
}

void MobileShell::update(float dt) {
    m_statAccum += dt;
    if (m_statAccum < 0.40f) return;
    m_statAccum = 0.0f;
    refreshChrome();
}
// ---------------------------------------------------------------------------
// Tab content
// ---------------------------------------------------------------------------
void MobileShell::cardsHome() {
    if (auto* c = card("Quick Access", "Tap to toggle", "axis_ic_layout_grid.png"_spr)) {
        c->chips({
            {"Noclip", "level.noclip"},
            {"Safe Mode", "cheat_safety.safe_mode"},
            {"Speedhack", "speedhack.enabled"},
            {"Hitboxes", "level.show_hitboxes"},
            {"Layout", "level.show_layout"},
            {"Frame Step", "level.frame_stepper"},
        });
    }
    if (auto* c = card("Noclip & Safety", "Core", "axis_ic_shield.png"_spr)) {
        c->toggle("Noclip", "Ignore lethal collisions", "level.noclip", true,
                  [] { openHackOptionsPopup("level.noclip", "Noclip"); });
        c->toggle("Safe Mode", "Blocks progress saving", "cheat_safety.safe_mode");
        c->toggle("Auto Safe Mode", "On with modifiers", "cheat_safety.auto_safe_mode");
    }
    if (auto* c = card("Speed & Physics", "Engine", "axis_ic_gauge.png"_spr)) {
        c->toggle("Speedhack", "Engine speed multiplier", "speedhack.enabled");
        c->slider("Speed Multiplier", "speedhack.speed", 0.10f, 5.0f, 2, "x", 1.0f);
        c->presets("speedhack.speed", {{"0.5x", 0.5f}, {"0.75x", 0.75f}, {"1.0x", 1.0f}, {"1.5x", 1.5f}});
        c->toggle("TPS Bypass", "Unlock the physics tickrate", "display.physics_tps");
        c->toggle("Click Between Frames", "Sub-tick input resolution", "level.cbf");
    }
    if (auto* c = card("Visuals", "Render", "axis_ic_eye.png"_spr)) {
        c->toggle("Show Hitboxes", "Solid and hazard collisions", "level.show_hitboxes", true,
                  [] { openHackOptionsPopup("level.show_hitboxes", "Show Hitboxes"); });
        c->toggle("Layout Mode", "Hides decorations", "level.show_layout");
        c->toggle("Show Trajectory", "Wave and ship path", "level.show_trajectory", true,
                  [] { openHackOptionsPopup("level.show_trajectory", "Show Trajectory"); });
        c->toggle("Hide Particles", "Removes particles", "cosmetic.no_particles");
    }
    if (auto* c = card("Status HUD", "Overlay", "axis_ic_timer.png"_spr)) {
        c->toggle("FPS Counter", "Frames per second", "status.fps");
        c->toggle("CPS / Clicks", "Clicks per second and total", "status.cps");
        c->toggle("Best Run", "Best percentage this session", "status.best_run");
        c->toggle("Noclip Accuracy", "Accuracy in the HUD", "status.noclip_accuracy");
        c->toggle("Macro Status", "Playback / record state", "status.replay_state");
    }
}

void MobileShell::cardsGameplay() {
    if (auto* c = card("Noclip & Safety", "Protection", "axis_ic_shield.png"_spr)) {
        c->toggle("Noclip", "Ignore lethal collisions", "level.noclip", true,
                  [] { openHackOptionsPopup("level.noclip", "Noclip"); });
        c->toggle("Noclip Tint", "Red tint on hazard contact", "level.noclip.tint");
        c->toggle("Safe Mode", "Prevents progress saving", "cheat_safety.safe_mode");
        c->toggle("Auto Safe Mode", "On with modifiers", "cheat_safety.auto_safe_mode");
    }
    if (auto* c = card("Practice & StartPos", "Practice", "axis_ic_gamepad_2.png"_spr)) {
        c->toggle("Practice Music Sync", "Original song in Practice", "level.practice_music");
        c->toggle("StartPos Switcher", "Cycle StartPos quickly", "level.startpos_switcher", true,
                  [] { openHackOptionsPopup("level.startpos_switcher", "StartPos Switcher"); });
        c->toggle("Smart StartPos", "Restores gamemode and speed", "level.smart_startpos");
        c->toggle("Confirm Exit", "Ask before leaving a level", "level.confirm_exit");
        c->toggle("Coins in Practice", "Collect coins while practising", "level.collect_coins_practice");
    }
    if (auto* c = card("Hitboxes & Collision", "Debug", "axis_ic_eye.png"_spr)) {
        c->toggle("Show Hitboxes", "Draw solids, hazards and player", "level.show_hitboxes", true,
                  [] { openHackOptionsPopup("level.show_hitboxes", "Show Hitboxes"); });
        c->toggle("Hitboxes on Death", "Keep them on screen after dying", "level.show_hitboxes_on_death");
        c->toggle("Hitbox Trail", "Persistent collision trail", "level.show_hitboxes_trail");
        c->toggle("Show Trajectory", "Simulate wave and ship path", "level.show_trajectory", true,
                  [] { openHackOptionsPopup("level.show_trajectory", "Show Trajectory"); });
    }
}

void MobileShell::cardsSpeed() {
    if (auto* c = card("Speed Control", "0.10 - 5.00x", "axis_ic_gauge.png"_spr)) {
        c->toggle("Speedhack", "Enable the multiplier", "speedhack.enabled");
        c->slider("Speed Multiplier", "speedhack.speed", 0.10f, 5.0f, 2, "x", 1.0f);
        c->presets("speedhack.speed", {{"0.25x", 0.25f}, {"0.50x", 0.5f}, {"0.75x", 0.75f},
                                      {"1.00x", 1.0f}, {"1.50x", 1.5f}, {"2.00x", 2.0f}});
        c->toggle("Audio Pitch Sync", "Sync FMOD pitch to speed", "speedhack.audio");
        c->toggle("Gameplay Only", "Idle in menus and the editor", "speedhack.gameplay_only");
    }

    if (auto* c = card("Live Read-out", "Preview", "axis_ic_timer.png"_spr)) {
        float w = c->bodyW();
        float h = U(64.0f);
        auto* box = cocos2d::CCNode::create();
        if (!box) return;
        box->setContentSize({w, h});
        if (auto* bg = ns(w, h, kInsetBg)) {
            bg->setPosition({0.0f, 0.0f});
            box->addChild(bg, 1);
        }
        float speed = Config::get().getFloat("speedhack.speed", 1.0f);
        int tps = Config::get().getInt("display.tps", 240);
        int fps = static_cast<int>(std::lround(axis::hacks::getMeasuredFPS()));
        if (auto* v = txt(fmt::format("{:.2f}x", speed), U(30.0f), accentCol(), 2)) {
            v->setPosition({U(12.0f), h * 0.55f});
            box->addChild(v, 2);
        }
        if (auto* s = txt(fmt::format("target {} TPS   live {} FPS", tps, fps),
                          U(11.0f), kDim, 0, w - U(24.0f))) {
            s->setPosition({U(12.0f), U(14.0f)});
            box->addChild(s, 2);
        }
        c->custom(box, h);
    }

    if (auto* c = card("Tickrate & Stepper", "Physics", "axis_ic_bot.png"_spr)) {
        c->toggle("TPS Bypass", "Unlock the physics tickrate", "display.physics_tps");
        c->slider("Target TPS", "display.tps", 60.0f, 480.0f, 0, " TPS", 240.0f);
        c->toggle("Frame Stepper", "Advance one frame at a time", "level.frame_stepper", true,
                  [] { openHackOptionsPopup("level.frame_stepper", "Frame Stepper"); });
        c->toggle("Click Between Steps", "Sub-tick taps", "level.cbf");
        c->toggle("Lock Physics Delta", "Stable delta for replay", "display.lock_delta");
    }
}

void MobileShell::cardsBot() {
    int mode = botMode();
    auto& runtime = axis::hacks::getRuntimeState();
    size_t cursor = runtime.replayPlaybackCursor;
    size_t total = runtime.replayEvents.size();
    std::string filename = Config::get().getString("replay.filename", "");

    if (auto* c = card("Bot Transport",
                       mode == 2 ? "Playing" : (mode == 1 ? "Recording" : "Idle"),
                       "axis_ic_bot.png"_spr)) {
        c->segment({{"Off", 0}, {"Record", 1}, {"Playback", 2}}, mode, [](int v) {
            if (v != 0 && Config::get().getBool("cheat_safety.auto_safe_mode", true) &&
                !Config::get().getBool("cheat_safety.safe_mode", false)) {
                applyBool("cheat_safety.safe_mode", true);
            }
            applyInt("replay.state", v);
            toast(v == 1 ? "Recording" : (v == 2 ? "Playback started" : "Bot off"),
                  v == 1 ? axis::hacks::ToastIcon::Warning : axis::hacks::ToastIcon::Info);
            rebuildTab();
        });

        float w = c->bodyW();
        float h = U(62.0f);
        auto* box = cocos2d::CCNode::create();
        if (!box) return;
        box->setContentSize({w, h});
        if (auto* bg = ns(w, h, kInsetBg)) {
            bg->setPosition({0.0f, 0.0f});
            box->addChild(bg, 1);
        }
        if (auto* nm = txt(filename.empty() ? "No macro loaded" : filename, U(12.0f), kText, 2,
                           w - U(130.0f))) {
            nm->setPosition({U(12.0f), h - U(18.0f)});
            box->addChild(nm, 2);
        }
        if (auto* fr = txt(fmt::format("{} / {}", cursor, total), U(11.0f), accentCol(), 2)) {
            fr->setAnchorPoint({1.0f, 0.5f});
            fr->setPosition({w - U(12.0f), h - U(18.0f)});
            box->addChild(fr, 2);
        }
        float barW = w - U(24.0f);
        float barY = U(16.0f);
        if (auto* track = line(barW, U(6.0f), kTrack)) {
            track->setPosition({U(12.0f), barY});
            box->addChild(track, 2);
        }
        float ratio = total > 0
            ? std::clamp(static_cast<float>(cursor) / static_cast<float>(total), 0.0f, 1.0f)
            : 0.0f;
        if (auto* fillBar = line(barW, U(6.0f), mode == 1 ? kDanger : accentCol())) {
            fillBar->setPosition({U(12.0f), barY});
            fillBar->setScaleX(more(0.001f, ratio));
            box->addChild(fillBar, 3);
        }
        c->custom(box, h);

        c->buttons({
            {mode == 2 ? "Pause" : "Play",
             [mode]() {
                 applyInt("replay.state", mode == 2 ? 0 : 2);
                 toast(mode == 2 ? "Playback paused" : "Playback started",
                       axis::hacks::ToastIcon::Info);
                 rebuildTab();
             },
             1},
            {"Stop",
             []() {
                 applyInt("replay.state", 0);
                 axis::hacks::getRuntimeState().replayPlaybackCursor = 0;
                 toast("Bot stopped", axis::hacks::ToastIcon::Warning);
                 rebuildTab();
             },
             0},
            {"Restart",
             []() {
                 axis::hacks::getRuntimeState().replayPlaybackCursor = 0;
                 applyInt("replay.state", 2);
                 toast("Restarted from frame 0", axis::hacks::ToastIcon::Info);
                 rebuildTab();
             },
             0},
        });
    }

    auto files = axis::hacks::listReplays();
    if (auto* c = card("Macro Library", fmt::format("{} saved", files.size()),
                       "axis_ic_folder_open.png"_spr)) {
        int shown = 0;
        for (auto const& file : files) {
            if (shown >= 4) break;
            float w = c->bodyW();
            float h = U(46.0f);
            auto* row = cocos2d::CCNode::create();
            if (!row) return;
            row->setContentSize({w, h});
            bool selected = file == filename;
            if (auto* bg = ns(w, h, selected ? mix(kInsetBg, accentCol(), 0.20f) : kInsetBg)) {
                bg->setPosition({0.0f, 0.0f});
                row->addChild(bg, 1);
            }
            if (auto* nm = txt(file, U(12.0f), selected ? accentCol() : kText, 2, w - U(100.0f))) {
                nm->setPosition({U(10.0f), h * 0.5f});
                row->addChild(nm, 2);
            }
            float bs = U(28.0f);
            float playX = w - U(10.0f) - bs * 2.0f - U(6.0f);
            float delX = w - U(10.0f) - bs;
            float by2 = (h - bs) * 0.5f;
            if (auto* bb = ns(bs, bs, kCardBg)) {
                bb->setPosition({playX, by2});
                row->addChild(bb, 2);
            }
            if (auto* ic = ico("axis_ic_play.png"_spr, U(13.0f), accentCol())) {
                ic->setPosition({playX + bs * 0.5f, h * 0.5f});
                row->addChild(ic, 3);
            }
            if (auto* bb = ns(bs, bs, kCardBg)) {
                bb->setPosition({delX, by2});
                row->addChild(bb, 2);
            }
            if (auto* ic = ico("axis_ic_trash_2.png"_spr, U(13.0f), kDanger)) {
                ic->setPosition({delX + bs * 0.5f, h * 0.5f});
                row->addChild(ic, 3);
            }

            auto* menu = menuBox(w, h, 0.0f, 0.0f);
            if (menu) {
                std::string key = file;
                if (auto* it = hitItem(bs, bs, [key]() {
                        if (axis::hacks::loadReplay(key)) {
                            Config::get().setString("replay.filename", key);
                            Config::get().markDirty();
                            toast(fmt::format("Loaded {}", key), axis::hacks::ToastIcon::Success);
                        }
                        rebuildTab();
                    })) {
                    it->setPosition({playX + bs * 0.5f, h * 0.5f});
                    menu->addChild(it, 1);
                }
                std::string key2 = file;
                if (auto* it = hitItem(bs, bs, [key2]() {
                        Config::get().setString("replay.filename", key2);
                        axis::hacks::deleteCurrentReplay();
                        toast(fmt::format("Removed {}", key2), axis::hacks::ToastIcon::Warning);
                        rebuildTab();
                    })) {
                    it->setPosition({delX + bs * 0.5f, h * 0.5f});
                    menu->addChild(it, 2);
                }
                row->addChild(menu, 4);
            }
            c->custom(row, h);
            ++shown;
        }
        if (files.empty()) c->note("No saved macros yet");

        c->buttons({{"New Macro",
                     []() {
                         auto list = axis::hacks::listReplays();
                         int n = static_cast<int>(list.size()) + 1;
                         std::string name = fmt::format("MobileRun_{}.gdr", n);
                         while (std::find(list.begin(), list.end(), name) != list.end()) {
                             ++n;
                             name = fmt::format("MobileRun_{}.gdr", n);
                         }
                         Config::get().setString("replay.filename", name);
                         applyInt("replay.state", 1);
                         toast(fmt::format("Recording {}", name), axis::hacks::ToastIcon::Success);
                         rebuildTab();
                     },
                     1}});
    }

    if (auto* c = card("Replay & Accuracy", "Sync", "axis_ic_shield.png"_spr)) {
        c->toggle("Block Inputs", "Ignore input while the macro plays", "replay.block_inputs");
        c->toggle("Allow Randomness", "Keep physics variance", "replay.allow_randomness");
        c->toggle("Auto-Save Macro", "Save when recording ends", "replay.auto_save");
        c->toggle("Lock Physics Delta", "Stable delta for accurate replay", "display.lock_delta");
    }
}

void MobileShell::cardsCosmetic() {
    if (auto* c = card("World & Clarity", "Visuals", "axis_ic_palette.png"_spr)) {
        c->toggle("Layout Mode", "Hides decorations", "level.show_layout");
        c->toggle("Hide Particles", "Removes particles", "cosmetic.no_particles");
        c->toggle("No Pulse", "Disables audio pulsing", "cosmetic.no_pulse");
        c->toggle("No Glow", "Removes object glow", "cosmetic.no_glow");
        c->toggle("No Shaders", "Disables shaders", "cosmetic.no_shaders");
        c->toggle("No Camera Zoom", "Keeps the camera steady", "cosmetic.no_camera_zoom");
    }
    if (auto* c = card("Player & Trail", "Style", "axis_ic_eye.png"_spr)) {
        c->toggle("Solid Wave Trail", "Solid trail, no blending", "cosmetic.solid_wave_trail");
        c->toggle("No Wave Trail", "Removes the wave trail", "cosmetic.no_wave_trail");
        c->toggle("Trail Always On", "Keep the trail visible", "cosmetic.trail_always_on");
        c->toggle("Hide Player", "Invisible player", "cosmetic.hide_player");
        c->toggle("Accurate Percentage", "More decimals on the percentage", "cosmetic.accurate_percentage");
    }
}

void MobileShell::cardsCreator() {
    if (auto* c = card("Editor Bypasses", "Unlocks", "axis_ic_hammer.png"_spr)) {
        c->toggle("Copy Hack", "Copy online levels without a password", "creator.copy_hack");
        c->toggle("Verify Bypass", "Publish levels without verifying", "creator.verify_hack");
        c->toggle("Level Edit", "Edit online levels", "creator.level_edit");
        c->toggle("Custom Object Bypass", "No limit on custom objects", "creator.custom_object_bypass");
    }
    if (auto* c = card("Editor Workspace", "Tools", "axis_ic_layout_grid.png"_spr)) {
        c->toggle("Smooth Editor Trail", "Smooth trail in editor playtest", "creator.smooth_editor_trail");
        c->toggle("Free Scroll", "Scroll past the canvas edges", "creator.free_scroll");
        c->toggle("Hide Editor Grid", "Hides the editor grid", "creator.hide_grid");
    }
}

void MobileShell::cardsBypass() {
    if (auto* c = card("Client Unlocks", "Content", "axis_ic_lock_open.png"_spr)) {
        c->toggle("Unlock All Icons", "Icons, trails and colours", "bypass.unlock_icons");
        c->toggle("Unlock All Levels", "Official levels unlocked", "bypass.main_levels");
        c->toggle("Slider Limit Bypass", "Values past the normal scale", "bypass.slider_limit");
    }
    if (auto* c = card("Limits & Protection", "Limits", "axis_ic_shield.png"_spr)) {
        c->toggle("Character Filter Bypass", "Special characters in texts", "bypass.text_length");
        c->toggle("Anticheat Bypass", "Prevents automatic kicks", "bypass.anti_kick");
        c->toggle("Practice Music Hack", "Original music in Practice", "level.practice_music");
    }
}

void MobileShell::applyAccent(std::array<float, 4> const& rgb) {
    auto& cfg = Config::get();
    cfg.setColor("home.theme.accent", rgb);
    cfg.setColor("home.theme.title_accent", rgb);
    cfg.markDirty();
    MobileUI::get().refreshFloatingButton();
    rebuildTab();
}

void MobileShell::cardsInterface() {
    struct AccentDef {
        char const* name;
        std::array<float, 4> rgb;
    };
    static AccentDef const accents[] = {
        {"Cyan", {0.0f, 0.898f, 1.0f, 1.0f}},
        {"Violet", {0.659f, 0.333f, 0.969f, 1.0f}},
        {"Emerald", {0.0f, 0.902f, 0.463f, 1.0f}},
        {"Amber", {1.0f, 0.671f, 0.0f, 1.0f}},
        {"Rose", {1.0f, 0.231f, 0.361f, 1.0f}},
        {"White", {0.910f, 0.910f, 0.929f, 1.0f}},
    };

    if (auto* c = card("Theme & Appearance", "Live", "axis_ic_settings.png"_spr)) {
        float w = c->bodyW();
        float h = U(40.0f);
        auto* row = cocos2d::CCNode::create();
        if (!row) return;
        row->setContentSize({w, h});
        if (auto* lbl = txt("Accent", U(13.0f), kDim, 0)) {
            lbl->setPosition({0.0f, h * 0.5f});
            row->addChild(lbl, 2);
        }
        float box = U(28.0f);
        float gap = U(8.0f);
        float totalW = box * 6.0f + gap * 5.0f;
        float startX = more(U(60.0f), w - totalW);
        auto current = Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
        auto* menu = menuBox(w, h, 0.0f, 0.0f);
        for (int i = 0; i < 6; ++i) {
            auto rgb = accents[i].rgb;
            bool active = std::abs(current[0] - rgb[0]) < 0.01f &&
                          std::abs(current[1] - rgb[1]) < 0.01f &&
                          std::abs(current[2] - rgb[2]) < 0.01f;
            float x = startX + static_cast<float>(i) * (box + gap);
            if (auto* sw = ns(box, box, toC3B(rgb))) {
                sw->setPosition({x, (h - box) * 0.5f});
                row->addChild(sw, 2);
            }
            if (active) {
                if (auto* ring = ns(box + U(6.0f), box + U(6.0f), {255, 255, 255})) {
                    ring->setPosition({x - U(3.0f), (h - box) * 0.5f - U(3.0f)});
                    row->addChild(ring, 1);
                }
            }
            if (auto* it = hitItem(box + U(6.0f), box + U(6.0f), [this, rgb]() {
                    this->applyAccent(rgb);
                    toast("Accent updated", axis::hacks::ToastIcon::Success);
                })) {
                it->setPosition({x + box * 0.5f, h * 0.5f});
                if (menu) menu->addChild(it, 3);
            }
        }
        if (menu) row->addChild(menu, 4);
        c->custom(row, h);

        c->slider("Panel Opacity", "interface.panel_opacity", 0.72f, 1.0f, 2, "", 0.98f);
        c->slider("Animation Speed", "home.anim_speed", 0.25f, 2.0f, 2, "x", 1.0f);
        c->buttons({{"Replay animation",
                     [this]() {
                         this->buildContent();
                     },
                     1}});
    }

    if (auto* c = card("Floating Button", "Android", "axis_ic_gamepad_2.png"_spr)) {
        c->slider("FAB Size", "home.floating_button.scale", 0.50f, 1.50f, 2, "x", 1.0f,
                  [](float) { MobileUI::get().refreshFloatingButton(); });
        c->slider("Idle Opacity", "home.floating_button.opacity", 0.25f, 1.0f, 2, "", 1.0f,
                  [](float) { MobileUI::get().refreshFloatingButton(); });
        c->toggle("Snap To Edge", "Magnetic left/right snapping", "home.floating_button.snap_to_edge");
        c->toggle("Lock Position", "Prevents accidental dragging", "home.floating_button.locked");
        c->toggle("Safe-Area Guide", "Shows the Android 20:9 frame", "home.floating_button.safe_area");
    }
}

void MobileShell::cardsControls() {
    if (auto* c = card("On-Screen Widgets", "Overlay", "axis_ic_gamepad_2.png"_spr)) {
        c->toggle("StartPos Arrows", "Cycle StartPos with an on-screen tap",
                  "level.startpos_switcher.classic_ui");
        c->toggle("Floating Frame Stepper", "Advance one frame from the button", "level.frame_stepper");
        c->slider("Widget Opacity", "status.opacity", 0.30f, 1.00f, 2, "", 0.88f);
        c->buttons({{"Close menu and test", [this]() { this->closeNow(); }, 1}});
    }
    if (auto* c = card("Keybinds", "Keyboard / pad", "axis_ic_timer.png"_spr)) {
        auto& binds = axis::core::KeybindManager::get().getAllKeybinds();
        int shown = 0;
        for (auto const& entry : binds) {
            if (shown >= 7) break;
            c->bind(entry.second.displayName,
                    axis::core::KeybindManager::keyToString(entry.second.key));
            ++shown;
        }
        if (shown == 0) {
            c->note("No keybinds registered yet");
        }
    }
}
// ---------------------------------------------------------------------------
// Sheets
// ---------------------------------------------------------------------------
void MobileShell::scheduleSheet(int kind) {
    if (m_closing) return;
    m_pendingSheet = kind;
    if (m_sheetPending) return;
    m_sheetPending = true;
    this->runAction(cocos2d::CCSequence::create(
        cocos2d::CCDelayTime::create(0.03f),
        cocos2d::CCCallFunc::create(this, callfunc_selector(MobileShell::doScheduledSheet)),
        nullptr));
}

void MobileShell::doScheduledSheet() {
    m_sheetPending = false;
    int kind = m_pendingSheet;
    m_pendingSheet = 0;
    if (m_closing) return;
    closeSheet(false);
    if (kind > 0) openSheet(kind);
}

void MobileShell::openSheet(int kind) {
    if (m_sheetKind == kind) {
        closeSheet(true);
        return;
    }
    closeSheet(false);
    m_sheetKind = kind;

    auto* host = cocos2d::CCNode::create();
    if (!host) return;
    host->setContentSize({m_winW, m_winH});
    m_mainLayer->addChild(host, 60);
    m_sheetHost = host;

    if (auto* scrim = cocos2d::CCLayerColor::create({4, 4, 8, 0}, m_winW, m_winH)) {
        scrim->setAnchorPoint({0.0f, 0.0f});
        host->addChild(scrim, 0);
        scrim->runAction(cocos2d::CCFadeTo::create(0.16f * animScale(), 170));
    }

    // The plaque rides on the modal too: whatever is on top, the build is legible.
    buildPlaque(host, m_winW - U(14.0f), m_winH - U(14.0f));

    // Centered modal, not a side drawer: a sheet is an interruption with its own
    // frame, and it repeats the build stamp in the footer.
    float sheetW = least(U(640.0f), m_winW * 0.8f);
    float sheetH = least(U(560.0f), m_winH * 0.86f);
    float sheetX = (m_winW - sheetW) * 0.5f;
    float sheetY = (m_winH - sheetH) * 0.5f;

    auto* panel = framed(sheetW, sheetH, kSheetBg, kCardEdge);
    if (!panel) return;
    panel->setPosition({sheetX, sheetY});
    host->addChild(panel, 2);
    m_sheetPanel = panel;

    if (auto* gate = SheetGate::create(panel, [this]() { this->closeSheet(true); })) {
        host->addChild(gate, 1);
    }
    panel->setScale(0.92f);
    panel->runAction(cocos2d::CCEaseBackOut::create(
        cocos2d::CCScaleTo::create(0.22f * animScale(), 1.0f)));

    float headH = U(54.0f);
    char const* title = kind == 1 ? "Search"
        : (kind == 2 ? "Theme" : (kind == 3 ? "Profiles" : "Active modules"));
    if (auto* t = txt(title, U(17.0f), kText, 2, sheetW - U(80.0f))) {
        t->setPosition({U(16.0f), sheetH - headH * 0.5f});
        panel->addChild(t, 3);
    }

    float cb = U(30.0f);
    float cby = sheetH - headH * 0.5f - cb * 0.5f;
    if (auto* bg = ns(cb, cb, kInsetBg)) {
        bg->setPosition({sheetW - U(14.0f) - cb, cby});
        panel->addChild(bg, 3);
    }
    if (auto* x = ico("axis_ic_x.png"_spr, U(13.0f), kDim)) {
        x->setPosition({sheetW - U(14.0f) - cb * 0.5f, cby + cb * 0.5f});
        panel->addChild(x, 4);
    }
    if (auto* hMenu = menuBox(sheetW, headH, 0.0f, sheetH - headH)) {
        if (auto* it = hitItem(cb + U(12.0f), cb + U(12.0f), [this]() { this->closeSheet(true); })) {
            it->setPosition({sheetW - U(14.0f) - cb * 0.5f, headH * 0.5f});
            hMenu->addChild(it, 1);
        }
        panel->addChild(hMenu, 5);
    }
    if (auto* edge = line(sheetW - U(24.0f), U(1.0f), kLine)) {
        edge->setPosition({U(12.0f), sheetH - headH});
        panel->addChild(edge, 3);
    }

    if (auto* foot = txt(fmt::format("Axis mobile  -  {}", kBuildStamp), U(9.5f),
                         kMuted, 1, sheetW - U(40.0f))) {
        foot->setAnchorPoint({0.5f, 0.5f});
        foot->setPosition({sheetW * 0.5f, U(14.0f)});
        panel->addChild(foot, 4);
    }
    float bodyH = sheetH - headH - U(28.0f);

    if (kind == 1) {
        float barH = U(48.0f);
        float barY = bodyH - barH;
        auto* input = TextInput::create(sheetW - U(100.0f), "Search modules...");
        if (input) {
            input->setAnchorPoint({0.0f, 0.5f});
            input->setPosition({U(14.0f), barY + barH * 0.5f});
            input->setString(m_query);
            panel->addChild(input, 3);
            m_searchInput = geode::WeakRef<TextInput>(input);
            float wCapture = sheetW;
            input->setCallback([this, wCapture](std::string const& text) {
                m_query = text;
                if (auto sc = m_searchScroll.lock()) {
                    this->fillSearch(sc->m_contentLayer, wCapture);
                    sc->scrollToTop();
                }
            });
        }

        float chipH = U(34.0f);
        float chipY = barY - U(8.0f) - chipH;
        static char const* labels[] = {"All", "Active", "Play", "Speed", "Bot", "Look"};
        static int const values[] = {0, 1, 2, 3, 4, 5};
        auto* chips = menuBox(sheetW, chipH, 0.0f, chipY);
        float cx = U(14.0f);
        for (int i = 0; i < 6; ++i) {
            bool on = m_filter == values[i];
            auto* l = txt(labels[i], U(11.0f), on ? kInk : kDim, 1);
            float cw = txtW(l) + U(22.0f);
            if (cx + cw > sheetW - U(10.0f)) break;
            if (auto* bg = ns(cw, chipH, on ? accentCol() : kInsetBg)) {
                bg->setPosition({cx, chipY});
                panel->addChild(bg, 2);
            }
            if (l) {
                l->setAnchorPoint({0.5f, 0.5f});
                l->setPosition({cx + cw * 0.5f, chipY + chipH * 0.5f});
                panel->addChild(l, 3);
            }
            int value = values[i];
            if (chips) {
                if (auto* it = hitItem(cw, chipH, [this, value]() {
                        m_filter = value;
                        this->scheduleSheet(1);
                    })) {
                    it->setPosition({cx + cw * 0.5f, chipH * 0.5f});
                    chips->addChild(it, 1);
                }
            }
            cx += cw + U(6.0f);
        }
        if (chips) panel->addChild(chips, 5);

        float listH = more(U(80.0f), chipY - U(8.0f));
        auto* scroll = ScrollLayer::create({sheetW, listH});
        if (scroll) {
            scroll->setAnchorPoint({0.0f, 0.0f});
            scroll->setPosition({0.0f, 0.0f});
            scroll->setStealingTouches(true);
            scroll->setCancelTouchLimit(U(10.0f));
            panel->addChild(scroll, 2);
            m_searchScroll = geode::WeakRef<ScrollLayer>(scroll);
            fillSearch(scroll->m_contentLayer, sheetW);
            scroll->scrollToTop();
        }
    } else {
        auto* scroll = ScrollLayer::create({sheetW, bodyH});
        if (scroll) {
            scroll->setAnchorPoint({0.0f, 0.0f});
            scroll->setPosition({0.0f, 0.0f});
            scroll->setStealingTouches(true);
            scroll->setCancelTouchLimit(U(10.0f));
            panel->addChild(scroll, 2);
            auto* body = scroll->m_contentLayer;
            if (kind == 2) fillTheme(body, sheetW);
            else if (kind == 3) fillProfiles(body, sheetW);
            else fillActive(body, sheetW);
            scroll->scrollToTop();
        }
    }

    raiseSheetInput(panel);
}

void MobileShell::closeSheet(bool animate) {
    if (auto input = m_searchInput.lock()) {
        input->unfocus();
        input->setCallback(nullptr);
        input->setEnterCallback(nullptr);
    }
    m_searchInput = {};
    m_searchScroll = {};

    if (!m_sheetHost) {
        m_sheetKind = 0;
        return;
    }
    m_sheetKind = 0;

    auto* host = m_sheetHost;
    auto* panel = m_sheetPanel;
    m_sheetHost = nullptr;
    m_sheetPanel = nullptr;
    if (!host) return;

    if (!animate || !panel) {
        host->removeFromParent();
        return;
    }
    panel->stopAllActions();
    panel->runAction(cocos2d::CCEaseIn::create(
        cocos2d::CCScaleTo::create(0.14f * animScale(), 0.9f), 1.5f));
    host->runAction(cocos2d::CCSequence::create(
        cocos2d::CCDelayTime::create(0.16f * animScale()),
        cocos2d::CCRemoveSelf::create(),
        nullptr));
}

void MobileShell::fillSearch(cocos2d::CCNode* body, float w) {
    if (!body) return;
    body->removeAllChildren();

    float pad = U(14.0f);
    float rowW = w - pad * 2.0f;
    float rowH = U(52.0f);
    auto* stack = VStack::create(w, pad, U(2.0f));
    if (!stack) return;

    int shown = 0;
    for (auto const& e : catalog()) {
        if (m_filter == 1 && !Config::get().getBool(e.key, false)) continue;
        if (m_filter >= 2 && e.tab != m_filter - 1) continue;
        if (!matches(m_query, fmt::format("{} {} {}", e.label, e.desc, e.key))) continue;

        auto* row = cocos2d::CCNode::create();
        if (!row) break;
        row->setContentSize({rowW, rowH});
        bool on = Config::get().getBool(e.key, false);

        if (auto* t = txt(e.label, U(13.0f), kText, 2, rowW - U(80.0f))) {
            t->setPosition({0.0f, rowH * 0.5f + U(8.0f)});
            row->addChild(t, 2);
        }
        if (auto* d = txt(e.desc, U(10.5f), kDim, 0, rowW - U(80.0f))) {
            d->setPosition({0.0f, rowH * 0.5f - U(9.0f)});
            row->addChild(d, 2);
        }
        auto* sw = Toggle::create();
        float swW = sw ? sw->boxW() : U(46.0f);
        if (sw) {
            sw->setOn(on, false);
            sw->setPosition({rowW - swW, (rowH - sw->boxH()) * 0.5f});
            row->addChild(sw, 3);
        }
        if (auto* ln = line(rowW, U(1.0f), kLine)) {
            ln->setPosition({0.0f, 0.0f});
            row->addChild(ln, 1);
        }

        auto* menu = menuBox(rowW, rowH, 0.0f, 0.0f);
        if (menu) {
            std::string key = e.key;
            int tab = e.tab;
            float hitW = more(U(40.0f), rowW - swW - U(10.0f));
            if (auto* it = hitItem(hitW, rowH, [this, key, tab]() {
                    this->closeSheet(true);
                    this->openPage(tab + 1, true);
                })) {
                it->setPosition({hitW * 0.5f, rowH * 0.5f});
                menu->addChild(it, 1);
            }
            if (sw) {
                float swHitW = swW + U(12.0f);
                if (auto* it = hitItem(swHitW, rowH, [key, sw]() {
                        bool next = !Config::get().getBool(key, false);
                        applyBool(key, next);
                        if (sw) sw->setOn(next, true);
                    })) {
                    it->setPosition({rowW - swHitW * 0.5f, rowH * 0.5f});
                    menu->addChild(it, 2);
                }
            }
            row->addChild(menu, 4);
        }

        stack->push(row, rowH);
        ++shown;
    }

    if (shown == 0) {
        auto* row = cocos2d::CCNode::create();
        if (row) {
            row->setContentSize({rowW, U(48.0f)});
            if (auto* l = txt("Nothing matches that search", U(12.0f), kMuted, 0, rowW)) {
                l->setAnchorPoint({0.5f, 0.5f});
                l->setPosition({rowW * 0.5f, U(24.0f)});
                row->addChild(l, 1);
            }
            stack->push(row, U(48.0f));
        }
    }

    stack->close();
    float viewH = 0.0f;
    if (auto* sc = typeinfo_cast<ScrollLayer*>(body->getParent())) {
        viewH = sc->getContentSize().height;
    }
    float contentH = more(stack->total() + U(16.0f), viewH);
    body->setContentSize({w, contentH});
    stack->setPosition({0.0f, contentH - stack->total() - U(6.0f)});
    body->addChild(stack, 1);
}

void MobileShell::fillTheme(cocos2d::CCNode* body, float w) {
    if (!body) return;
    struct AccentDef {
        char const* name;
        std::array<float, 4> rgb;
    };
    static AccentDef const accents[] = {
        {"Cyan", {0.0f, 0.898f, 1.0f, 1.0f}},
        {"Violet", {0.659f, 0.333f, 0.969f, 1.0f}},
        {"Emerald", {0.0f, 0.902f, 0.463f, 1.0f}},
        {"Amber", {1.0f, 0.671f, 0.0f, 1.0f}},
        {"Rose", {1.0f, 0.231f, 0.361f, 1.0f}},
        {"White", {0.910f, 0.910f, 0.929f, 1.0f}},
    };

    float pad = U(12.0f);
    float cw = w - pad * 2.0f;
    auto* stack = VStack::create(w, pad, U(10.0f));
    if (!stack) return;

    if (auto* head = cocos2d::CCNode::create()) {
        head->setContentSize({cw, U(18.0f)});
        if (auto* l = txt("ACCENT COLOUR", U(10.0f), kMuted, 1, cw)) {
            l->setPosition({0.0f, U(9.0f)});
            head->addChild(l, 1);
        }
        stack->push(head, U(18.0f));
    }

    if (auto* c = Card::create(cw, "Accent colour", "", "axis_ic_palette.png"_spr)) {
        float rw = c->bodyW();
        float rh = U(40.0f);
        auto* row = cocos2d::CCNode::create();
        if (row) {
            row->setContentSize({rw, rh});
            float box = U(28.0f);
            float gap = U(9.0f);
            float startX = more(0.0f, rw - (box * 6.0f + gap * 5.0f));
            auto current = Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
            auto* menu = menuBox(rw, rh, 0.0f, 0.0f);
            for (int i = 0; i < 6; ++i) {
                auto rgb = accents[i].rgb;
                bool active = std::abs(current[0] - rgb[0]) < 0.01f &&
                              std::abs(current[1] - rgb[1]) < 0.01f &&
                              std::abs(current[2] - rgb[2]) < 0.01f;
                float x = startX + static_cast<float>(i) * (box + gap);
                if (active) {
                    if (auto* ring = ns(box + U(6.0f), box + U(6.0f), {255, 255, 255})) {
                        ring->setPosition({x - U(3.0f), (rh - box) * 0.5f - U(3.0f)});
                        row->addChild(ring, 1);
                    }
                }
                if (auto* sw = ns(box, box, toC3B(rgb))) {
                    sw->setPosition({x, (rh - box) * 0.5f});
                    row->addChild(sw, 2);
                }
                if (menu) {
                    if (auto* it = hitItem(box + U(6.0f), box + U(6.0f), [this, rgb]() {
                            this->applyAccent(rgb);
                            this->scheduleSheet(2);
                        })) {
                        it->setPosition({x + box * 0.5f, rh * 0.5f});
                        menu->addChild(it, 3);
                    }
                }
            }
            if (menu) row->addChild(menu, 4);
            c->custom(row, rh);
        }
        c->slider("Animation Speed", "home.anim_speed", 0.25f, 2.0f, 2, "x", 1.0f);
        c->slider("Panel Opacity", "interface.panel_opacity", 0.72f, 1.0f, 2, "", 0.98f);
        c->slider("FAB Size", "home.floating_button.scale", 0.50f, 1.50f, 2, "x", 1.0f,
                  [](float) { MobileUI::get().refreshFloatingButton(); });
        c->buttons({{"Restore defaults",
                     []() {
                         Config::get().setColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
                         Config::get().setColor("home.theme.title_accent", {0.0f, 0.898f, 1.0f, 1.0f});
                         applyFloat("home.anim_speed", 1.0f);
                         applyFloat("interface.panel_opacity", 0.98f);
                         applyFloat("home.floating_button.scale", 1.0f);
                         applyFloat("home.floating_button.opacity", 1.0f);
                         MobileUI::get().refreshFloatingButton();
                         toast("Theme restored", axis::hacks::ToastIcon::Success);
                         rebuildTab();
                     },
                     0}});
        c->finish();
        stack->push(c, c->height());
    }

    stack->close();
    float viewH = 0.0f;
    if (auto* sc = typeinfo_cast<ScrollLayer*>(body->getParent())) viewH = sc->getContentSize().height;
    float contentH = more(stack->total() + U(16.0f), viewH);
    body->setContentSize({w, contentH});
    stack->setPosition({0.0f, contentH - stack->total() - U(8.0f)});
    body->addChild(stack, 1);
}

void MobileShell::fillProfiles(cocos2d::CCNode* body, float w) {
    if (!body) return;
    struct ProfileDef {
        char const* name;
        char const* desc;
    };
    static ProfileDef const profiles[] = {
        {"Legit / Safe", "Safe Mode, CBS and StartPos only"},
        {"Practice", "Hitbox on death, practice music, 0.75x"},
        {"Bot / Showcase", "Playback, block inputs, solid wave"},
        {"Creator", "Copy hack, object bypass, smooth trail"},
    };

    float pad = U(12.0f);
    float rowW = w - pad * 2.0f;
    float rowH = U(60.0f);
    auto* stack = VStack::create(w, pad, U(8.0f));
    if (!stack) return;

    for (int i = 0; i < 4; ++i) {
        auto* row = cocos2d::CCNode::create();
        if (!row) break;
        row->setContentSize({rowW, rowH});
        bool active = i == 0 && Config::get().getBool("cheat_safety.safe_mode", false);
        if (auto* frame = framed(rowW, rowH,
                                 active ? mix(kCardBg, accentCol(), 0.22f) : kCardBg, kCardEdge)) {
            row->addChild(frame, 1);
        }
        if (auto* nm = txt(profiles[i].name, U(13.5f), active ? accentCol() : kText, 2,
                           rowW - U(26.0f))) {
            nm->setPosition({U(12.0f), rowH * 0.5f + U(10.0f)});
            row->addChild(nm, 2);
        }
        if (auto* ds = txt(profiles[i].desc, U(10.5f), kDim, 0, rowW - U(26.0f))) {
            ds->setPosition({U(12.0f), rowH * 0.5f - U(10.0f)});
            row->addChild(ds, 2);
        }
        if (auto* menu = menuBox(rowW, rowH, 0.0f, 0.0f)) {
            if (auto* it = hitItem(rowW, rowH, [this, i]() { this->applyProfile(i); })) {
                it->setPosition({rowW * 0.5f, rowH * 0.5f});
                menu->addChild(it, 1);
            }
            row->addChild(menu, 3);
        }
        stack->push(row, rowH);
    }

    stack->close();
    float viewH = 0.0f;
    if (auto* sc = typeinfo_cast<ScrollLayer*>(body->getParent())) viewH = sc->getContentSize().height;
    float contentH = more(stack->total() + U(16.0f), viewH);
    body->setContentSize({w, contentH});
    stack->setPosition({0.0f, contentH - stack->total() - U(8.0f)});
    body->addChild(stack, 1);
}

void MobileShell::fillActive(cocos2d::CCNode* body, float w) {
    if (!body) return;
    float pad = U(12.0f);
    float rowW = w - pad * 2.0f;
    auto* stack = VStack::create(w, pad, U(6.0f));
    if (!stack) return;

    int shown = 0;

    if (botEnabled()) {
        if (auto* c = Card::create(rowW, "", "", "")) {
            int mode = botMode();
            c->toggle("Macro Playback", mode == 1 ? "Recording inputs" : "Playing back a macro",
                      "replay.state", false, nullptr,
                      []() { return botEnabled(); },
                      [this](bool on) {
                          if (on) {
                              if (Config::get().getString("replay.filename", "").empty()) {
                                  toast("No macro loaded", axis::hacks::ToastIcon::Warning);
                                  return;
                              }
                              applyInt("replay.state", 2);
                          } else {
                              applyInt("replay.state", 0);
                              toast("Macro stopped", axis::hacks::ToastIcon::Warning);
                          }
                          syncVisuals();
                          this->scheduleRebuild();
                      });
            c->finish();
            stack->push(c, c->height());
            ++shown;
        }
    }

    for (auto const& e : catalog()) {
        if (!Config::get().getBool(e.key, false)) continue;
        auto* c = Card::create(rowW, "", "", "");
        if (!c) continue;
        std::string key = e.key;
        c->toggle(e.label, e.desc, key, false, nullptr, nullptr, [this, key](bool on) {
            applyBool(key, on);
            syncVisuals();
            this->scheduleRebuild();
            if (!on) this->scheduleSheet(4);
        });
        c->finish();
        stack->push(c, c->height());
        ++shown;
    }

    if (shown == 0) {
        auto* row = cocos2d::CCNode::create();
        if (row) {
            row->setContentSize({rowW, U(52.0f)});
            if (auto* frame = framed(rowW, U(52.0f), kInsetBg, kCardEdge)) row->addChild(frame, 1);
            if (auto* l = txt("Nothing active - clean session", U(12.0f), kSuccess, 1,
                              rowW - U(24.0f))) {
                l->setAnchorPoint({0.5f, 0.5f});
                l->setPosition({rowW * 0.5f, U(26.0f)});
                row->addChild(l, 2);
            }
            stack->push(row, U(52.0f));
        }
    }

    if (auto* c = Card::create(rowW, "", "", "")) {
        c->buttons({{"Disable everything",
                     []() {
                         Config::get().disableAllFlaggedCheats();
                         Config::get().markDirty();
                         Config::get().syncFastCache();
                         applyInt("replay.state", 0);
                         toast("All modules disabled", axis::hacks::ToastIcon::Success);
                         if (s_open) {
                             s_open->refreshChrome();
                             s_open->scheduleRebuild();
                             s_open->scheduleSheet(4);
                         }
                     },
                     2}});
        c->finish();
        stack->push(c, c->height());
    }

    stack->close();
    float viewH = 0.0f;
    if (auto* sc = typeinfo_cast<ScrollLayer*>(body->getParent())) viewH = sc->getContentSize().height;
    float contentH = more(stack->total() + U(16.0f), viewH);
    body->setContentSize({w, contentH});
    stack->setPosition({0.0f, contentH - stack->total() - U(8.0f)});
    body->addChild(stack, 1);
}

void MobileShell::applyProfile(int idx) {
    applyBool("cheat_safety.safe_mode", true);
    applyBool("level.noclip", false);
    applyBool("level.show_hitboxes", false);
    applyBool("level.show_layout", false);
    applyBool("level.frame_stepper", false);
    applyBool("display.physics_tps", false);
    applyBool("speedhack.enabled", false);
    applyInt("replay.state", 0);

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
            applyInt("replay.state", 2);
            break;
        case 3:
            applyBool("cheat_safety.safe_mode", false);
            applyBool("creator.copy_hack", true);
            applyBool("creator.custom_object_bypass", true);
            applyBool("creator.smooth_editor_trail", true);
            applyBool("creator.free_scroll", true);
            break;
        default:
            break;
    }

    Config::get().markDirty();
    MobileUI::get().refreshFloatingButton();
    closeSheet(true);
    scheduleRebuild();
    toast("Profile applied", axis::hacks::ToastIcon::Success);
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------
void MobileShell::closeNow() {
    if (m_closing) return;
    m_closing = true;
    closeSheet(false);
    Config::get().flushSave(true);
    if (s_open == this) s_open = nullptr;
    g_sync = nullptr;
    g_rebuild = nullptr;

    cocos2d::CCPoint target = this->getPosition();
    float fabSize = 52.0f;
    cocos2d::CCPoint fab{};
    if (getFloatingButtonFrame(fab, fabSize)) target = fab;

    this->runAction(cocos2d::CCSequence::create(
        cocos2d::CCSpawn::create(
            cocos2d::CCEaseIn::create(cocos2d::CCScaleTo::create(0.20f, 0.16f), 2.0f),
            cocos2d::CCFadeTo::create(0.16f, 0),
            cocos2d::CCMoveTo::create(0.20f, target),
            nullptr),
        cocos2d::CCCallFunc::create(this, callfunc_selector(MobileShell::finishClose)),
        nullptr));
}

void MobileShell::finishClose() {
    if (m_closed) return;
    m_closed = true;
    Popup::onClose(nullptr);
}

void MobileShell::onClose(CCObject* sender) {
    if (m_closed) {
        if (s_open == this) s_open = nullptr;
        return;
    }
    m_closed = true;
    m_closing = true;
    closeSheet(false);
    g_sync = nullptr;
    g_rebuild = nullptr;
    Config::get().flushSave(true);
    if (s_open == this) s_open = nullptr;
    Popup::onClose(sender);
}

} // anonymous namespace

// ---------------------------------------------------------------------------
// Public lifecycle API
// ---------------------------------------------------------------------------
void openMobileShell() {
    if (s_open) return;
    auto* shell = MobileShell::create();
    if (!shell) return;

    cocos2d::CCPoint fab{};
    float fabSize = 52.0f;
    bool hasFab = getFloatingButtonFrame(fab, fabSize);
    shell->show();
    if (hasFab) {
        cocos2d::CCPoint home = shell->getPosition();
        shell->setPosition(fab);
        shell->setScale(0.18f);
        shell->setOpacity(0);
        shell->runAction(cocos2d::CCEaseBackOut::create(cocos2d::CCMoveTo::create(0.28f, home)));
        shell->runAction(cocos2d::CCEaseBackOut::create(cocos2d::CCScaleTo::create(0.28f, 1.0f)));
        shell->runAction(cocos2d::CCFadeTo::create(0.20f, 255));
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
