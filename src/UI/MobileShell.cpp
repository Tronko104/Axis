// ============================================================================
// Axis Mobile 1.1 — Android landscape shell
// ----------------------------------------------------------------------------
// Faithful Cocos2d port of "Axis Mobile UI Prototype.html":
//   flat #050506 stage, 72px navigation rail, 46px topbar, two-column card
//   grid, quick-access chip bar, bottom telemetry, slide-over sheets and the
//   full motion system (spring switches, sliding tab indicator, tab entrance,
//   accordion drawers, sheet slide-in, metronome).
//
// All geometry is expressed in prototype pixels and scaled by one factor, so
// proportions match the HTML exactly instead of being reinterpreted.
// ============================================================================

#include "MobileShell.hpp"
#include "MobileUI.hpp"
#include "../Core/Config.hpp"
#include "../Hacks/Hacks.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/ui/TextInput.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::ui {

namespace {

// ============================================================================
// Design tokens (prototype CSS custom properties)
// ============================================================================
constexpr float kPi = 3.14159265358979f;
constexpr float kDesignW = 840.0f;
constexpr float kDesignH = 430.0f;

float g_s = 0.55f; // prototype px -> cocos units

inline float S(float px) { return px * g_s; }

cocos2d::ccColor3B const kStage{5, 5, 6};
cocos2d::ccColor3B const kPanel{10, 10, 12};
cocos2d::ccColor3B const kRail{18, 18, 21};
cocos2d::ccColor3B const kCard{24, 24, 28};
cocos2d::ccColor3B const kHover{32, 32, 39};
cocos2d::ccColor3B const kSheet{19, 19, 25};
cocos2d::ccColor3B const kInset{18, 18, 23};
cocos2d::ccColor3B const kBorder{42, 42, 48};
cocos2d::ccColor3B const kText{232, 232, 237};
cocos2d::ccColor3B const kDim{139, 139, 150};
cocos2d::ccColor3B const kMuted{93, 93, 105};
cocos2d::ccColor3B const kSuccess{0, 230, 118};
cocos2d::ccColor3B const kDanger{255, 59, 92};
cocos2d::ccColor3B const kWarning{255, 171, 0};

// Live shell hooks (rows notify the shell so every view stays in sync).
std::function<void()> g_syncVisuals;
std::function<void()> g_rebuildTab;

void syncVisuals() {
    if (g_syncVisuals) g_syncVisuals();
}

void rebuildTab() {
    if (g_rebuildTab) g_rebuildTab();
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

cocos2d::ccColor3B blend(cocos2d::ccColor3B a, cocos2d::ccColor3B b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        static_cast<GLubyte>(a.r + (b.r - a.r) * t),
        static_cast<GLubyte>(a.g + (b.g - a.g) * t),
        static_cast<GLubyte>(a.b + (b.b - a.b) * t)
    };
}

cocos2d::ccColor4F rgba(cocos2d::ccColor3B c, GLubyte a = 255) {
    // CCDrawNode blends with premultiplied alpha (GL_ONE, GL_ONE_MINUS_SRC_ALPHA),
    // so a colour whose rgb is not premultiplied draws as an almost opaque wash.
    // That is why every 15/28/38-alpha token came out as a solid neon block on
    // Android (rail pill hiding its own icon, solid green status pills, solid
    // MOD tag, cyan chips). Premultiplying here makes opacity actually translucent.
    float af = static_cast<float>(a) / 255.0f;
    return ccc4f((c.r / 255.0f) * af, (c.g / 255.0f) * af, (c.b / 255.0f) * af, af);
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

// ============================================================================
// Typography — clean modern sans, mixed case, weight hierarchy
// ============================================================================
enum class Weight { Regular, Medium, Bold };

char const* fontName(Weight w) {
#ifdef GEODE_IS_ANDROID
    switch (w) {
        case Weight::Bold:   return "sans-serif-bold";
        case Weight::Medium: return "sans-serif-medium";
        default:             return "sans-serif";
    }
#elif defined(GEODE_IS_IOS)
    switch (w) {
        case Weight::Bold:   return "HelveticaNeue-Bold";
        case Weight::Medium: return "HelveticaNeue-Medium";
        default:             return "HelveticaNeue";
    }
#else
    switch (w) {
        case Weight::Bold:   return "Arial";
        case Weight::Medium: return "Arial";
        default:             return "Arial";
    }
#endif
}

cocos2d::CCLabelTTF* mkLabel(std::string const& text, float px, cocos2d::ccColor3B col,
                             Weight weight = Weight::Regular, float maxW = 0.0f) {
    std::string shown = text.empty() ? " " : text;
    cocos2d::CCLabelTTF* lbl = nullptr;
    char const* families[] = {fontName(weight), "Arial", "Roboto", "DroidSans"};
    for (auto* family : families) {
        lbl = cocos2d::CCLabelTTF::create(shown.c_str(), family, std::max(1.0f, S(px)));
        if (lbl) break;
    }
    if (!lbl) return nullptr;
    lbl->setAnchorPoint({0.0f, 0.5f});
    lbl->setColor(col);
    if (maxW > 0.5f) {
        float w = lbl->getContentSize().width;
        if (w > maxW) lbl->setScale(maxW / w);
    }
    return lbl;
}

float labelW(cocos2d::CCNode* lbl) {
    if (!lbl) return 0.0f;
    return lbl->getContentSize().width * lbl->getScaleX();
}

// ============================================================================
// Rounded surfaces (vector, no texture): cards, pills, chips, switches
// ============================================================================
void drawRoundRect(cocos2d::CCDrawNode* node, float w, float h, float radius,
                   cocos2d::ccColor3B fill, GLubyte fillA,
                   cocos2d::ccColor3B border, GLubyte borderA, float borderW) {
    if (!node) return;
    w = std::max(1.0f, w);
    h = std::max(1.0f, h);
    node->setContentSize({w, h});
    node->clear();

    // Cocos strokes CCDrawNode borders with glLineWidth(), and Android GLES only
    // guarantees a width of 1: anything thicker comes out as stray triangles (the
    // spikes around switches, knobs and swatches). Every border stays hairline.
    borderW = std::clamp(borderW, 0.0f, 1.0f);

    float r = std::clamp(radius, 0.0f, std::min(w, h) * 0.5f);
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(28);
    if (r <= 0.5f) {
        pts = {{0.0f, 0.0f}, {w, 0.0f}, {w, h}, {0.0f, h}};
    } else {
        auto arc = [&pts](float cx, float cy, float rad, float a0, float a1) {
            constexpr int seg = 5;
            for (int i = 0; i <= seg; ++i) {
                float a = a0 + (a1 - a0) * (static_cast<float>(i) / seg);
                pts.push_back({cx + std::cos(a) * rad, cy + std::sin(a) * rad});
            }
        };
        arc(r, r, r, kPi, kPi * 1.5f);
        arc(w - r, r, r, kPi * 1.5f, kPi * 2.0f);
        arc(w - r, h - r, r, 0.0f, kPi * 0.5f);
        arc(r, h - r, r, kPi * 0.5f, kPi);
    }
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
                      rgba(fill, fillA), borderW, rgba(border, borderA));
}

cocos2d::CCDrawNode* rounded(float w, float h, float radius, cocos2d::ccColor3B fill,
                             GLubyte fillAlpha = 255, cocos2d::ccColor3B border = kBorder,
                             float borderW = 1.0f, GLubyte borderAlpha = 255) {
    auto* node = cocos2d::CCDrawNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    drawRoundRect(node, w, h, radius, fill, fillAlpha, border, borderAlpha, borderW);
    return node;
}

// Swaps the painted surface of a container for a brand new CCDrawNode. Repainting
// one node twice in its lifetime is what left half-erased geometry on Android (a
// switch that showed two knobs, a slider that smeared into a funnel): the node
// kept the first polygon. New node, no stale vertices.
constexpr int kSurfaceTag = 0x5F17;

cocos2d::CCDrawNode* mountSurface(cocos2d::CCNode* host, int z, float w, float h, float radius,
                                  cocos2d::ccColor3B fill, GLubyte fillA,
                                  cocos2d::ccColor3B border, GLubyte borderA = 255,
                                  float borderW = 1.0f) {
    if (!host) return nullptr;
    if (auto* old = host->getChildByTag(kSurfaceTag)) old->removeFromParent();
    auto* node = cocos2d::CCDrawNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setTag(kSurfaceTag);
    drawRoundRect(node, w, h, radius, fill, fillA, border, borderA, borderW);
    host->addChild(node, z);
    return node;
}

// A label keeps its own scale, so fitting is reset-then-shrink on every change.
void fitLabel(cocos2d::CCLabelTTF* lbl, float maxW) {
    if (!lbl) return;
    lbl->setScale(1.0f);
    float w = lbl->getContentSize().width;
    if (maxW > 0.5f && w > maxW) lbl->setScale(maxW / w);
}

// CCMenuItemSprite places the node it hosts on the centre of the item's content
// box. A node still anchored at (0, 0) is therefore drawn (and hit-tested) half
// a size off in both axes: that is how a working layout still looks broken, with
// labels under the wrong row, switches outside their pill and taps landing next
// to the button. Every menu entry in the shell goes through here so the node
// anchor and the item anchor always agree.
CCMenuItemSpriteExtra* menuItem(cocos2d::CCNode* visual, std::function<void()> cb) {
    if (!visual) return nullptr;
    visual->setAnchorPoint({0.5f, 0.5f});
    auto* item = CCMenuItemExt::createSpriteExtra(visual, [cb](CCObject*) {
        if (cb) cb();
    });
    if (item) item->m_scaleMultiplier = 1.0f;
    return item;
}

// Every divider/border in the shell is the #2A2A30 token, never white.
cocos2d::CCDrawNode* hairline(float w, GLubyte a = 255,
                             cocos2d::ccColor3B col = kBorder) {
    auto* node = cocos2d::CCDrawNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, 1.0f});
    cocos2d::CCPoint pts[4] = {{0.0f, 0.0f}, {w, 0.0f}, {w, 1.0f}, {0.0f, 1.0f}};
    node->drawPolygon(pts, 4, rgba(col, a), 0.0f, rgba(col, 0));
    return node;
}

cocos2d::CCSprite* makeIcon(std::string const& path, float px, cocos2d::ccColor3B col) {
    if (path.empty()) return nullptr;
    auto* spr = cocos2d::CCSprite::create(path.c_str());
    if (!spr) return nullptr;
    auto sz = spr->getContentSize();
    float maxDim = std::max(sz.width, sz.height);
    if (maxDim > 0.01f) spr->setScale(S(px) / maxDim);
    spr->setColor(col);
    return spr;
}

// ============================================================================
// Config helpers
// ============================================================================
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

// ============================================================================
// Spring switch (prototype .switch — 44x25, 19px knob)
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
        auto acc = accentCol();
        // Fresh surface per state change (see mountSurface): the previous track
        // stayed in the buffer and the whole switch read as a white blob.
        m_track = mountSurface(this, 1, m_w, m_h, m_h * 0.5f,
                               on ? blend(kHover, acc, 0.55f) : cocos2d::ccColor3B{43, 43, 52}, 255,
                               on ? acc : cocos2d::ccColor3B{90, 90, 102}, 255, 1.0f);
        if (!m_knob) return;
        cocos2d::CCPoint target{on ? m_w - m_knobW - m_pad : m_pad, m_pad};
        m_knob->stopAllActions();
        if (animated) {
            m_knob->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCMoveTo::create(0.14f * animScale(), target)));
        } else {
            m_knob->setPosition(target);
        }
    }

    bool isOn() const { return m_on; }

protected:
    cocos2d::CCDrawNode* m_track = nullptr;
    cocos2d::CCDrawNode* m_knob = nullptr;
    float m_w = 1.0f;
    float m_h = 1.0f;
    float m_knobW = 1.0f;
    float m_pad = 1.0f;
    bool m_on = false;

    bool initSwitch() {
        if (!cocos2d::CCNode::init()) return false;
        m_w = S(44.0f);
        m_h = S(25.0f);
        m_knobW = S(19.0f);
        m_pad = S(2.0f);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, m_h});

        m_knob = cocos2d::CCDrawNode::create();
        m_knob->setAnchorPoint({0.0f, 0.0f});
        drawRoundRect(m_knob, m_knobW, m_knobW, m_knobW * 0.5f, {255, 255, 255}, 255, {0, 0, 0}, 0, 0.0f);
        this->addChild(m_knob, 2);
        setOn(false, false);
        return true;
    }
};

// ============================================================================
// Touch slider (prototype .slider-control — 32px hit area, 7px track)
// ============================================================================
class ShellSlider : public cocos2d::CCLayer {
public:
    static ShellSlider* create(float width, float minV, float maxV, float value,
                               std::function<void(float)> onChange, int priority = -129) {
        auto* ret = new ShellSlider();
        if (ret && ret->initSlider(width, minV, maxV, value, std::move(onChange), priority)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void setValue(float v) {
        float span = std::max(0.0001f, m_max - m_min);
        m_t = std::clamp((v - m_min) / span, 0.0f, 1.0f);
        refresh();
    }

    float getValue() const { return m_min + (m_max - m_min) * m_t; }

protected:
    float m_w = 100.0f;
    float m_min = 0.0f;
    float m_max = 1.0f;
    float m_t = 0.0f;
    bool m_drag = false;
    cocos2d::CCDrawNode* m_fill = nullptr;
    cocos2d::CCDrawNode* m_knob = nullptr;
    std::function<void(float)> m_onChange;

    bool initSlider(float width, float minV, float maxV, float value,
                    std::function<void(float)> onChange, int priority) {
        if (!cocos2d::CCLayer::init()) return false;
        m_w = std::max(20.0f, width);
        m_min = minV;
        m_max = maxV;
        m_onChange = std::move(onChange);

        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, S(32.0f)});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(priority);

        auto* track = cocos2d::CCDrawNode::create();
        track->setAnchorPoint({0.0f, 0.0f});
        track->setPosition({0.0f, (S(32.0f) - S(7.0f)) * 0.5f});
        drawRoundRect(track, m_w, S(7.0f), S(3.5f), {39, 39, 49}, 255, {0, 0, 0}, 0, 0.0f);
        this->addChild(track, 1);

        // The fill is painted once at full width and revealed with scaleX: repainting
        // the polygon on every drag frame is what turned the track into a smear.
        m_fill = cocos2d::CCDrawNode::create();
        m_fill->setAnchorPoint({0.0f, 0.0f});
        m_fill->setPosition({S(9.0f), (S(32.0f) - S(7.0f)) * 0.5f});
        drawRoundRect(m_fill, std::max(1.0f, m_w - S(18.0f)), S(7.0f), S(3.5f),
                      accentCol(), 255, accentCol(), 0, 0.0f);
        this->addChild(m_fill, 2);

        m_knob = cocos2d::CCDrawNode::create();
        m_knob->setAnchorPoint({0.0f, 0.0f});
        drawRoundRect(m_knob, S(18.0f), S(18.0f), S(9.0f), {255, 255, 255}, 255,
                      {255, 255, 255}, 0, 0.0f);
        this->addChild(m_knob, 3);

        setValue(value);
        return true;
    }

    void refresh() {
        if (!m_fill || !m_knob) return;
        float half = S(9.0f);
        float usable = std::max(1.0f, m_w - half * 2.0f);
        m_fill->setScaleX(std::max(0.001f, m_t));
        m_knob->setPosition({usable * m_t, (S(32.0f) - S(18.0f)) * 0.5f});
    }

    void updateFrom(float localX) {
        float half = S(9.0f);
        float usable = std::max(1.0f, m_w - half * 2.0f);
        m_t = std::clamp((localX - half) / usable, 0.0f, 1.0f);
        refresh();
        if (m_onChange) m_onChange(getValue());
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch || !this->isVisible()) return false;
        cocos2d::CCPoint local = this->convertToNodeSpace(touch->getLocation());
        if (local.x < -S(6.0f) || local.x > m_w + S(6.0f) ||
            local.y < -S(4.0f) || local.y > S(36.0f)) {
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

// ============================================================================
// Card (prototype .card): header + stacked body, rounded surfaces
// ============================================================================
class Card : public cocos2d::CCNode {
public:
    static Card* create(float width, std::string const& title, std::string const& pill = "",
                        std::string const& icon = "") {
        auto* ret = new Card();
        if (ret && ret->initCard(width, title, pill, icon)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float bodyW() const { return m_bodyW; }

    Card* add(cocos2d::CCNode* node, float gap = 0.0f) {
        if (node) m_items.push_back({node, gap});
        return this;
    }

    void finish() {
        if (m_done) return;
        m_done = true;

        float bodyH = 0.0f;
        for (auto const& it : m_items) bodyH += it.node->getContentSize().height + it.gap;
        if (!m_items.empty()) bodyH -= m_items.back().gap;
        bodyH = std::max(bodyH, S(4.0f));

        // A card with no title (the Quick Access bar) used to reserve an empty
        // header band, which read as a big blank strip above its content.
        bool const hasHeader = m_title != nullptr || m_icon != nullptr || m_pill != nullptr;
        float headerH = hasHeader ? S(24.0f) : 0.0f;
        float total = S(12.0f) + (hasHeader ? headerH + S(8.0f) : 0.0f) + bodyH + S(12.0f);

        auto* bg = rounded(m_w, total, S(12.0f), kCard, 255, kBorder, 1.0f, 255);
        this->addChild(bg, -2);

        float headerTop = total - S(12.0f);
        if (m_icon) {
            m_icon->setPosition({S(13.0f), headerTop - S(8.0f)});
            this->addChild(m_icon, 2);
        }
        float titleX = S(13.0f) + (m_icon ? S(22.0f) : 0.0f);
        if (m_title) {
            m_title->setPosition({titleX, headerTop - S(8.0f)});
            this->addChild(m_title, 2);
        }

        if (m_pill) {
            float pw = labelW(m_pill) + S(14.0f);
            auto* pillBg = rounded(pw, S(16.0f), S(6.0f), kInset, 255, kBorder, 1.0f, 255);
            pillBg->setPosition({m_w - S(13.0f) - pw, headerTop - S(16.0f)});
            this->addChild(pillBg, 2);
            m_pill->setPosition({m_w - S(13.0f) - pw + S(7.0f), headerTop - S(8.0f)});
            this->addChild(m_pill, 3);
        }

        if (hasHeader) {
            auto* line = hairline(m_w - S(26.0f));
            line->setPosition({S(13.0f), headerTop - headerH + S(2.0f)});
            this->addChild(line, 2);
        }

        float top = total - S(12.0f) - (hasHeader ? headerH + S(8.0f) : 0.0f);
        for (auto const& it : m_items) {
            auto* n = it.node;
            n->setAnchorPoint({0.0f, 0.0f});
            n->setPosition({S(13.0f), top - n->getContentSize().height});
            this->addChild(n, 1);
            top -= n->getContentSize().height + it.gap;
        }

        this->setContentSize({m_w, total});
        this->setAnchorPoint({0.0f, 1.0f});
    }

protected:
    struct Item { cocos2d::CCNode* node; float gap; };

    float m_w = 100.0f;
    float m_bodyW = 80.0f;
    std::vector<Item> m_items;
    cocos2d::CCLabelTTF* m_title = nullptr;
    cocos2d::CCLabelTTF* m_pill = nullptr;
    cocos2d::CCSprite* m_icon = nullptr;
    bool m_done = false;

    bool initCard(float width, std::string const& title, std::string const& pill,
                  std::string const& icon) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(60.0f, width);
        m_bodyW = m_w - S(26.0f);
        this->setAnchorPoint({0.0f, 1.0f});

        if (!title.empty()) {
            m_title = mkLabel(title, 13.0f, kText, Weight::Bold, m_bodyW - S(20.0f));
        }
        if (!icon.empty()) m_icon = makeIcon(icon, 15.0f, accentCol());
        if (!pill.empty()) m_pill = mkLabel(pill, 10.0f, kDim, Weight::Medium);
        return true;
    }
};

// ============================================================================
// Two-column grid with CSS-like rows (no half-empty columns)
// ============================================================================
class Grid : public cocos2d::CCNode {
public:
    static Grid* create(float width, float gap = 11.0f) {
        auto* ret = new Grid();
        if (ret && ret->initGrid(width, gap)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float fullW() const { return m_w; }
    float colW() const { return m_colW; }

    Card* card(std::string const& title, std::string const& pill = "", std::string const& icon = "") {
        return Card::create(m_colW, title, pill, icon);
    }

    void place(Card* c, bool span2 = false) {
        if (!c) return;
        c->finish();
        float h = c->getContentSize().height;
        if (span2) {
            m_openRow = -1;
            m_rows.push_back(Row{{c}, h});
            return;
        }
        if (m_openRow < 0) {
            m_rows.push_back(Row{{c}, h});
            m_openRow = static_cast<int>(m_rows.size()) - 1;
            return;
        }
        auto& row = m_rows[static_cast<size_t>(m_openRow)];
        row.cards.push_back(c);
        row.height = std::max(row.height, h);
        m_openRow = -1;
    }

    // Rows are stacked from the top down, but every card is positioned explicitly
    // once the total height is known: cards keep their (0, 1) anchor so their body
    // hangs from the row's top edge without the grid having to shift them again.
    void finish() {
        if (m_done) return;
        m_done = true;

        float total = 0.0f;
        for (auto const& row : m_rows) total += row.height + S(11.0f);
        if (!m_rows.empty()) total -= S(11.0f);
        total = std::max(total, S(4.0f));

        this->setContentSize({m_w, total});
        this->setAnchorPoint({0.0f, 1.0f});

        float top = 0.0f;
        for (auto const& row : m_rows) {
            for (size_t i = 0; i < row.cards.size(); ++i) {
                auto* c = row.cards[i];
                float x = i == 0 ? 0.0f : m_colW + m_gap;
                c->setPosition({x, total - top});
                this->addChild(c, 1);
            }
            top += row.height + S(11.0f);
        }
    }

protected:
    struct Row {
        std::vector<Card*> cards;
        float height = 0.0f;
    };

    float m_w = 100.0f;
    float m_gap = 6.0f;
    float m_colW = 47.0f;
    int m_openRow = -1;
    bool m_done = false;
    std::vector<Row> m_rows;

    bool initGrid(float width, float gap) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(60.0f, width);
        m_gap = S(gap);
        m_colW = (m_w - m_gap) * 0.5f;
        this->setAnchorPoint({0.0f, 1.0f});
        return true;
    }
};

// ============================================================================
// Row builders
// ============================================================================

// 44px toggle row: label + optional MOD tag + description + gear + switch.
cocos2d::CCNode* rowToggle(float w, std::string const& label, std::string const& key,
                           std::string const& desc = "", bool modTag = false,
                           bool gear = false, std::function<void()> onGear = nullptr,
                           std::function<bool()> getState = nullptr,
                           std::function<void(bool)> setState = nullptr) {
    float h = S(44.0f);
    auto* row = cocos2d::CCNode::create();
    row->setAnchorPoint({0.0f, 0.0f});
    row->setContentSize({w, h});

    float swW = S(44.0f);
    float gearW = gear ? S(32.0f) + S(8.0f) : 0.0f;
    float textW = std::max(S(40.0f), w - swW - gearW - S(10.0f));
    // Non-boolean module states (e.g. replay.state) provide their own accessors.
    bool state = getState ? getState() : Config::get().getBool(key, false);

    auto* name = mkLabel(label, 12.5f, kText, Weight::Medium, textW - (modTag ? S(32.0f) : 0.0f));
    name->setPosition({0.0f, desc.empty() ? h * 0.5f : h - S(15.0f)});
    row->addChild(name, 2);

    if (modTag) {
        float tagX = labelW(name) + S(6.0f);
        auto* tag = rounded(S(30.0f), S(14.0f), S(4.0f), kDanger, 90, kDanger, 1.0f, 160);
        tag->setPosition({tagX, name->getPositionY() - S(7.0f)});
        row->addChild(tag, 2);
        auto* tagLbl = mkLabel("MOD", 9.0f, cocos2d::ccColor3B{255, 255, 255}, Weight::Bold);
        tagLbl->setAnchorPoint({0.5f, 0.5f});
        tagLbl->setPosition({tagX + S(15.0f), name->getPositionY()});
        row->addChild(tagLbl, 3);
    }

    if (!desc.empty()) {
        auto* sub = mkLabel(desc, 10.5f, kDim, Weight::Regular, textW);
        sub->setPosition({0.0f, S(14.0f)});
        row->addChild(sub, 2);
    }

    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});

    auto* hit = cocos2d::CCNode::create();
    hit->setContentSize({textW, h});
    auto* item = menuItem(hit, [key, getState, setState] {
        bool nv = getState ? !getState() : !Config::get().getBool(key, false);
        if (setState) setState(nv); else applyBool(key, nv);
        syncVisuals();
    });
    if (item) item->setPosition({textW * 0.5f, h * 0.5f});
    menu->addChild(item, 1);

    auto* sw = ShellSwitch::create();
    if (sw) {
        sw->setOn(state, false);
        sw->setPosition({w - swW, (h - S(25.0f)) * 0.5f});
        row->addChild(sw, 3);
        auto* swHit = cocos2d::CCNode::create();
        swHit->setContentSize({swW, swW});
        auto* swItem = menuItem(swHit, [key, sw, getState, setState] {
            bool nv = getState ? !getState() : !Config::get().getBool(key, false);
            if (sw) sw->setOn(nv, true);
            if (setState) setState(nv); else applyBool(key, nv);
            syncVisuals();
        });
        if (swItem) swItem->setPosition({w - swW * 0.5f, h * 0.5f});
        menu->addChild(swItem, 2);
    }

    if (gear) {
        auto* gearBg = rounded(S(32.0f), S(32.0f), S(8.0f), kHover, 255, kBorder, 1.0f, 255);
        if (auto* gearIcon = makeIcon("axis_ic_settings.png"_spr, 15.0f, kDim)) {
            gearBg->addChildAtPosition(gearIcon, Anchor::Center);
        }
        auto* gearItem = menuItem(gearBg, onGear);
        if (gearItem) gearItem->setPosition({w - swW - gearW * 0.5f, h * 0.5f});
        menu->addChild(gearItem, 3);
    }

    row->addChild(menu, 4);
    auto* line = hairline(w);
    line->setPosition({0.0f, 0.0f});
    row->addChild(line, 1);
    return row;
}

// 56px slider block: head with label + value pill, 32px control below.
cocos2d::CCNode* rowSlider(float w, std::string const& label, std::string const& key,
                           float minV, float maxV, int decimals, std::string const& suffix,
                           float defaultVal, std::function<void(float)> onChange = nullptr,
                           int touchPriority = -129) {
    float h = S(56.0f);
    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    auto fmt = [decimals, suffix](float v) {
        return fmt::format("{:.{}f}{}", v, decimals, suffix);
    };

    float cur = std::clamp(Config::get().getFloat(key, defaultVal), minV, maxV);

    auto* lbl = mkLabel(label, 12.0f, kDim, Weight::Medium, w - S(56.0f));
    lbl->setPosition({0.0f, h - S(8.0f)});
    node->addChild(lbl, 2);

    auto* valBg = rounded(S(46.0f), S(17.0f), S(5.0f), accentCol(), 28, accentCol(), 0.0f, 0);
    valBg->setPosition({w - S(46.0f), h - S(17.0f)});
    node->addChild(valBg, 1);

    auto* valLbl = mkLabel(fmt(cur), 11.0f, accentCol(), Weight::Bold);
    valLbl->setAnchorPoint({1.0f, 0.5f});
    valLbl->setPosition({w - S(7.0f), h - S(8.5f)});
    node->addChild(valLbl, 2);

    auto* slider = ShellSlider::create(w, minV, maxV, cur, [key, fmt, valLbl, onChange](float v) {
        applyFloat(key, v);
        if (valLbl) valLbl->setString(fmt(v).c_str());
        if (onChange) onChange(v);
        syncVisuals();
    }, touchPriority);
    if (slider) {
        slider->setPosition({0.0f, S(2.0f)});
        node->addChild(slider, 1);
    }
    return node;
}

// 38px preset chip row.
cocos2d::CCNode* rowPresets(float w, std::string const& key,
                            std::vector<std::pair<std::string, float>> presets,
                            std::function<void()> onPick = nullptr) {
    float h = S(38.0f);
    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});
    if (presets.empty()) return menu;

    float gap = S(6.0f);
    float btnW = (w - gap * static_cast<float>(presets.size() - 1)) / static_cast<float>(presets.size());
    float cur = Config::get().getFloat(key, 1.0f);

    for (size_t i = 0; i < presets.size(); ++i) {
        bool active = std::abs(cur - presets[i].second) < 0.005f;
        auto* bg = rounded(btnW, S(30.0f), S(8.0f),
                           active ? accentCol() : cocos2d::ccColor3B{18, 18, 23},
                           active ? 36 : 255,
                           active ? accentCol() : kBorder, 1.0f, active ? 128 : 255);
        auto* lbl = mkLabel(presets[i].first, 11.0f, active ? accentCol() : kDim, Weight::Bold,
                            btnW - S(8.0f));
        lbl->setAnchorPoint({0.5f, 0.5f});
        lbl->setPosition({btnW * 0.5f, S(15.0f)});
        bg->addChild(lbl, 2);

        float val = presets[i].second;
        auto* item = menuItem(bg, [key, val, onPick] {
            applyFloat(key, val);
            if (onPick) onPick();
            rebuildTab();
        });
        if (!item) continue;
        item->setPosition({btnW * 0.5f + static_cast<float>(i) * (btnW + gap), S(19.0f)});
        menu->addChild(item, 2);
    }
    return menu;
}

// 36px button row (neutral / primary / danger), equal widths.
struct BtnSpec {
    std::string label;
    std::function<void()> onClick;
    int kind = 0; // 0 neutral, 1 primary, 2 danger
    std::string icon;
};

cocos2d::CCNode* rowButtons(float w, std::vector<BtnSpec> buttons, float extraTop = 0.0f) {
    float h = S(36.0f) + extraTop;
    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});
    if (buttons.empty()) return menu;

    float gap = S(6.0f);
    float btnW = (w - gap * static_cast<float>(buttons.size() - 1)) / static_cast<float>(buttons.size());

    for (size_t i = 0; i < buttons.size(); ++i) {
        auto& b = buttons[i];
        cocos2d::ccColor3B fill = kHover;
        cocos2d::ccColor3B border = kBorder;
        cocos2d::ccColor3B fg = kText;
        if (b.kind == 1) { fill = accentCol(); border = accentCol(); fg = accentCol(); }
        if (b.kind == 2) { fill = kDanger; border = kDanger; fg = kDanger; }

        auto* bg = rounded(btnW, S(36.0f), S(8.0f), fill, b.kind == 0 ? 255 : 34,
                           border, 1.0f, b.kind == 0 ? 255 : 120);
        auto* lbl = mkLabel(b.label, 12.0f, fg, Weight::Medium,
                            btnW - (b.icon.empty() ? S(10.0f) : S(24.0f)));
        float textW = labelW(lbl);
        float totalW = textW + (b.icon.empty() ? 0.0f : S(16.0f));
        float startX = (btnW - totalW) * 0.5f;
        if (!b.icon.empty()) {
            if (auto* ic = makeIcon(b.icon, 13.0f, fg)) {
                ic->setPosition({startX, S(18.0f)});
                bg->addChild(ic, 2);
            }
        }
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->setPosition({startX + (b.icon.empty() ? 0.0f : S(16.0f)), S(18.0f)});
        bg->addChild(lbl, 2);

        auto* item = menuItem(bg, b.onClick);
        if (!item) continue;
        item->setPosition({btnW * 0.5f + static_cast<float>(i) * (btnW + gap), extraTop + S(18.0f)});
        menu->addChild(item, 2);
    }
    return menu;
}

cocos2d::CCNode* rowNote(float w, std::string const& text, float heightPx = 20.0f) {
    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, S(heightPx)});
    auto* lbl = mkLabel(text, 10.0f, kMuted, Weight::Regular, w);
    lbl->setPosition({0.0f, S(heightPx) * 0.5f});
    node->addChild(lbl, 1);
    return node;
}

// 44px bind row (label + key pill).
cocos2d::CCNode* rowBind(float w, std::string const& label, std::string const& keyName) {
    float h = S(44.0f);
    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    auto* lbl = mkLabel(label, 12.5f, kText, Weight::Medium, w - S(94.0f));
    lbl->setPosition({0.0f, h * 0.5f});
    node->addChild(lbl, 2);

    bool unbound = keyName.empty();
    float pw = S(82.0f);
    auto* pill = rounded(pw, S(32.0f), S(8.0f), cocos2d::ccColor3B{18, 18, 23}, 255,
                         cocos2d::ccColor3B{53, 53, 68}, 1.0f, 255);
    pill->setPosition({w - pw, (h - S(32.0f)) * 0.5f});
    node->addChild(pill, 1);

    auto* keyLbl = mkLabel(unbound ? "Unbound" : keyName, 11.0f,
                           unbound ? kMuted : kText, Weight::Bold, pw - S(10.0f));
    keyLbl->setAnchorPoint({0.5f, 0.5f});
    keyLbl->setPosition({w - pw * 0.5f, h * 0.5f});
    node->addChild(keyLbl, 2);

    auto* line = hairline(w);
    line->setPosition({0.0f, 0.0f});
    node->addChild(line, 1);
    return node;
}

// ============================================================================
// Quick Access: horizontal swipeable pill bar
// ============================================================================
class ChipBar : public cocos2d::CCLayer {
public:
    struct Chip {
        std::string label;
        std::string key;
    };

    static ChipBar* create(float width, std::vector<Chip> chips) {
        auto* ret = new ChipBar();
        if (ret && ret->initBar(width, std::move(chips))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void refresh() {
        for (auto& e : m_entries) {
            bool on = Config::get().getBool(e.key, false);
            auto acc = accentCol();
            // Remounted surface per state (see mountSurface): repainting the same
            // node left the previous pill in the bar.
            e.bg = mountSurface(e.host, 1, e.w, S(36.0f), S(18.0f),
                                on ? blend(kCard, acc, 0.16f) : kCard, 255,
                                on ? acc : kBorder, on ? 200 : 255, 1.0f);
            if (e.lbl) e.lbl->setColor(on ? acc : kDim);
            if (e.dot) {
                e.dot->removeFromParent();
                e.dot = nullptr;
            }
            auto* dot = cocos2d::CCDrawNode::create();
            dot->setAnchorPoint({0.0f, 0.0f});
            dot->setPosition({S(12.0f), S(15.0f)});
            dot->drawDot({S(3.0f), S(3.0f)}, S(3.0f),
                         rgba(on ? acc : cocos2d::ccColor3B{72, 72, 86}));
            e.host->addChild(dot, 2);
            e.dot = dot;
        }
    }

protected:
    struct Entry {
        std::string key;
        cocos2d::CCNode* host = nullptr;
        cocos2d::CCDrawNode* bg = nullptr;
        cocos2d::CCLabelTTF* lbl = nullptr;
        cocos2d::CCDrawNode* dot = nullptr;
        float x = 0.0f;
        float w = 0.0f;
    };

    std::vector<Entry> m_entries;
    cocos2d::CCNode* m_content = nullptr;
    float m_w = 100.0f;
    float m_contentW = 0.0f;
    float m_offset = 0.0f;
    bool m_drag = false;
    bool m_moved = false;
    float m_startX = 0.0f;
    float m_startOffset = 0.0f;

    bool initBar(float width, std::vector<Chip> chips) {
        if (!cocos2d::CCLayer::init()) return false;
        m_w = std::max(60.0f, width);
        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, S(42.0f)});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-130);

        m_content = cocos2d::CCNode::create();
        m_content->setAnchorPoint({0.0f, 0.0f});
        this->addChild(m_content, 1);

        float x = 0.0f;
        float h = S(36.0f);
        for (auto& chip : chips) {
            if (chip.key.empty()) continue;
            bool on = Config::get().getBool(chip.key, false);

            auto* lbl = mkLabel(chip.label, 12.0f, on ? accentCol() : kDim, Weight::Medium);
            float chipW = lbl->getContentSize().width * lbl->getScaleX() + S(30.0f);

            // One container per chip: its state surface is remounted into it (see
            // mountSurface), so a chip never keeps its previous pill.
            auto* holder = cocos2d::CCNode::create();
            holder->setAnchorPoint({0.0f, 0.0f});
            holder->setContentSize({chipW, h});
            holder->setPosition({x, 0.0f});
            m_content->addChild(holder, 1);

            lbl->setPosition({S(20.0f), h * 0.5f});
            holder->addChild(lbl, 2);

            Entry e;
            e.key = chip.key;
            e.host = holder;
            e.lbl = lbl;
            e.x = x;
            e.w = chipW;
            m_entries.push_back(e);

            x += chipW + S(7.0f);
        }
        m_contentW = std::max(0.0f, x - S(7.0f));
        m_content->setContentSize({m_contentW, h});
        refresh();
        return true;
    }

    void setOffset(float off) {
        float minOff = std::min(0.0f, m_w - m_contentW);
        m_offset = std::clamp(off, minOff, 0.0f);
        m_content->setPosition({m_offset, 0.0f});
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch) return false;
        auto local = this->convertToNodeSpace(touch->getLocation());
        if (local.y < 0.0f || local.y > S(40.0f)) return false;
        m_drag = true;
        m_moved = false;
        m_startX = touch->getLocation().x;
        m_startOffset = m_offset;
        return true;
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag || !touch) return;
        float dx = touch->getLocation().x - m_startX;
        if (std::abs(dx) > S(5.0f)) m_moved = true;
        if (m_moved) setOffset(m_startOffset + dx);
    }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag) return;
        m_drag = false;
        if (m_moved || !touch) return;
        auto local = this->convertToNodeSpace(touch->getLocation());
        float contentX = local.x - m_offset;
        for (auto const& e : m_entries) {
            if (contentX >= e.x && contentX <= e.x + e.w) {
                applyBool(e.key, !Config::get().getBool(e.key, false));
                refresh();
                syncVisuals();
                return;
            }
        }
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override { m_drag = false; }
};

// ============================================================================
// TopStack: vertical list that is filled top-down but laid out bottom-up
// ----------------------------------------------------------------------------
// Cocos2d shifts a node's children by -anchor * contentSize. A container that
// stacked children at negative y while being anchored (0, 1) was therefore moved
// a full container height too low (home appeared empty, bypass started halfway
// down, search results fell past the clip). On top of that a container without a
// content size is culled by geode::ScrollLayer because its computed top/bottom
// collapse. This helper records rows as offsets from the top, then places every
// row once the real height is known, with explicit bottom-up coordinates.
// ============================================================================
class TopStack : public cocos2d::CCNode {
public:
    static TopStack* create(float width, float padX = 0.0f) {
        auto* ret = new TopStack();
        if (ret && ret->initStack(width, padX)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    // top = distance of the row's top edge from the top of the list.
    void push(cocos2d::CCNode* node, float top, float height) {
        if (!node) return;
        m_items.push_back({node, top, height});
        m_used = std::max(m_used, top + height);
    }

    // Returns the height of the laid-out list (never smaller than minHeight).
    float finish(float minHeight = 0.0f) {
        if (m_done) return m_h;
        m_done = true;
        m_h = std::max(m_used, minHeight);
        this->setAnchorPoint({0.0f, 1.0f});
        this->setContentSize({m_w, m_h});
        for (auto const& it : m_items) {
            it.node->setAnchorPoint({0.0f, 0.0f});
            it.node->setPosition({m_padX, m_h - it.top - it.height});
            this->addChild(it.node, 1);
        }
        return m_h;
    }

protected:
    struct Item {
        cocos2d::CCNode* node;
        float top;
        float height;
    };

    float m_w = 100.0f;
    float m_h = 0.0f;
    float m_used = 0.0f;
    float m_padX = 0.0f;
    bool m_done = false;
    std::vector<Item> m_items;

    bool initStack(float width, float padX) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(40.0f, width);
        m_padX = padX;
        return true;
    }
};

// ============================================================================
// Segmented control with a sliding pill (prototype .segmented)
// ============================================================================
class Segment : public cocos2d::CCNode {
public:
    struct Option {
        std::string value;
        std::string label;
        int colorKind = 0; // 0 neutral, 1 danger, 2 accent
    };

    static Segment* create(float width, std::vector<Option> options, std::string value,
                           std::function<void(std::string const&)> onSelect) {
        auto* ret = new Segment();
        if (ret && ret->initSeg(width, std::move(options), std::move(value), std::move(onSelect))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    float m_w = 100.0f;
    float m_h = 20.0f;
    float m_btnW = 30.0f;
    cocos2d::CCDrawNode* m_pill = nullptr;
    std::vector<cocos2d::CCLabelTTF*> m_labels;
    std::vector<std::string> m_values;
    std::vector<int> m_kinds;
    int m_active = 0;
    std::function<void(std::string const&)> m_onSelect;

    bool initSeg(float width, std::vector<Option> options, std::string value,
                 std::function<void(std::string const&)> onSelect) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(80.0f, width);
        m_h = S(38.0f);
        m_onSelect = std::move(onSelect);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, m_h});

        auto* bg = rounded(m_w, m_h, S(10.0f), cocos2d::ccColor3B{17, 17, 22}, 255, kBorder, 1.0f, 255);
        this->addChild(bg, 1);

        m_pill = cocos2d::CCDrawNode::create();
        m_pill->setAnchorPoint({0.0f, 0.0f});
        this->addChild(m_pill, 2);

        float innerW = m_w - S(6.0f);
        m_btnW = innerW / static_cast<float>(std::max<size_t>(1, options.size()));

        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({m_w, m_h});
        this->addChild(menu, 4);

        for (size_t i = 0; i < options.size(); ++i) {
            m_values.push_back(options[i].value);
            m_kinds.push_back(options[i].colorKind);
            auto* lbl = mkLabel(options[i].label, 12.0f, kDim, Weight::Medium, m_btnW - S(6.0f));
            lbl->setAnchorPoint({0.5f, 0.5f});
            lbl->setPosition({S(3.0f) + m_btnW * (static_cast<float>(i) + 0.5f), m_h * 0.5f});
            this->addChild(lbl, 3);
            m_labels.push_back(lbl);

            if (options[i].value == value) m_active = static_cast<int>(i);

            auto* hit = cocos2d::CCNode::create();
            hit->setContentSize({m_btnW, m_h - S(6.0f)});
            std::string v = options[i].value;
            auto* item = menuItem(hit, [this, v] {
                if (m_onSelect) m_onSelect(v);
            });
            if (!item) continue;
            item->setPosition({S(3.0f) + m_btnW * (static_cast<float>(i) + 0.5f), m_h * 0.5f});
            menu->addChild(item, 1);
        }

        applyActive(false);
        return true;
    }

    void applyActive(bool animated) {
        if (m_values.empty()) return;
        m_active = std::clamp(m_active, 0, static_cast<int>(m_values.size()) - 1);
        int kind = m_kinds[m_active];
        cocos2d::ccColor3B col = kind == 1 ? kDanger : (kind == 2 ? accentCol() : kText);

        float pw = m_btnW;
        float ph = m_h - S(6.0f);
        // Selection pill sits at z 2, under the labels (z 3): it never covers text.
        drawRoundRect(m_pill, pw, ph, S(7.0f),
                      kind == 0 ? kHover : (kind == 1 ? kDanger : accentCol()),
                      kind == 0 ? 255 : 44,
                      kind == 0 ? kBorder : (kind == 1 ? kDanger : accentCol()),
                      kind == 0 ? 255 : 130, 1.0f);

        cocos2d::CCPoint target{S(3.0f) + m_btnW * static_cast<float>(m_active), S(3.0f)};
        m_pill->stopAllActions();
        if (animated) {
            m_pill->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCMoveTo::create(0.16f * animScale(), target)));
        } else {
            m_pill->setPosition(target);
        }

        for (size_t i = 0; i < m_labels.size(); ++i) {
            bool active = static_cast<int>(i) == m_active;
            int labelKind = m_kinds[i];
            cocos2d::ccColor3B c = active
                ? (labelKind == 1 ? kDanger : (labelKind == 2 ? accentCol() : kText))
                : kDim;
            m_labels[i]->setColor(c);
        }
        (void)col;
    }
};

// ============================================================================
// Speedhack metronome (prototype .metro-box)
// ============================================================================
class Metro : public cocos2d::CCNode {
public:
    static Metro* create(float width) {
        auto* ret = new Metro();
        if (ret && ret->initMetro(width)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void update(float dt) override {
        bool on = Config::get().getBool("speedhack.enabled", false);
        float speed = on ? std::clamp(Config::get().getFloat("speedhack.speed", 1.0f), 0.1f, 5.0f) : 1.0f;
        auto acc = accentCol();
        if (m_value) {
            m_value->setString(fmt::format("{:.2f}x", speed).c_str());
            m_value->setColor(on ? acc : kDim);
        }
        m_phase += dt * 0.85f * speed;
        if (m_phase > 1.0f) m_phase -= std::floor(m_phase);

        float pp = m_phase < 0.5f ? (m_phase * 2.0f) : ((1.0f - m_phase) * 2.0f);
        if (m_pulse) {
            float travel = m_w - S(24.0f) - S(24.0f);
            m_pulse->setPosition({S(12.0f) + travel * pp, m_pulseY});
        }
        int lit = std::min(7, static_cast<int>(pp * 8.0f));
        for (int i = 0; i < 8; ++i) {
            if (!m_leds[i]) continue;
            bool isLit = i == lit;
            drawRoundRect(m_leds[i], m_ledW, S(5.0f), S(2.5f),
                          isLit ? acc : cocos2d::ccColor3B{36, 36, 46}, 255,
                          isLit ? acc : cocos2d::ccColor3B{36, 36, 46}, 0, 0.0f);
        }
    }

protected:
    float m_w = 100.0f;
    float m_ledW = 6.0f;
    float m_phase = 0.0f;
    float m_pulseY = 0.0f;
    cocos2d::CCLabelTTF* m_value = nullptr;
    cocos2d::CCDrawNode* m_pulse = nullptr;
    std::array<cocos2d::CCDrawNode*, 8> m_leds{};

    bool initMetro(float width) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(80.0f, width);
        float h = S(104.0f);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, h});

        auto* box = rounded(m_w, h, S(10.0f), cocos2d::ccColor3B{17, 17, 22}, 255, kBorder, 1.0f, 255);
        this->addChild(box, 1);

        auto* cap = mkLabel("Simulated tempo", 11.5f, kDim, Weight::Medium, m_w - S(80.0f));
        cap->setPosition({S(12.0f), h - S(18.0f)});
        this->addChild(cap, 2);

        auto* sub = mkLabel("Enable Speedhack to see the change", 9.5f, kMuted, Weight::Regular,
                            m_w - S(80.0f));
        sub->setPosition({S(12.0f), h - S(31.0f)});
        this->addChild(sub, 2);

        m_value = mkLabel("1.00x", 24.0f, accentCol(), Weight::Bold);
        m_value->setAnchorPoint({1.0f, 0.5f});
        m_value->setPosition({m_w - S(12.0f), h - S(22.0f)});
        this->addChild(m_value, 2);

        auto* track = rounded(m_w - S(24.0f), S(11.0f), S(5.5f), cocos2d::ccColor3B{31, 31, 39}, 255,
                              {255, 255, 255}, 0.0f, 0);
        track->setPosition({S(12.0f), h - S(58.0f)});
        this->addChild(track, 2);

        m_pulseY = h - S(57.0f);
        m_pulse = rounded(S(24.0f), S(9.0f), S(4.5f), accentCol(), 210, accentCol(), 0.0f, 0);
        m_pulse->setPosition({S(12.0f), m_pulseY});
        this->addChild(m_pulse, 3);

        float totalGap = S(5.0f) * 7.0f;
        m_ledW = std::max(S(4.0f), (m_w - S(24.0f) - totalGap) / 8.0f);
        for (int i = 0; i < 8; ++i) {
            m_leds[i] = cocos2d::CCDrawNode::create();
            m_leds[i]->setAnchorPoint({0.0f, 0.0f});
            m_leds[i]->setPosition({S(12.0f) + static_cast<float>(i) * (m_ledW + S(5.0f)), h - S(78.0f)});
            drawRoundRect(m_leds[i], m_ledW, S(5.0f), S(2.5f), {36, 36, 46}, 255, {36, 36, 46}, 0, 0.0f);
            this->addChild(m_leds[i], 2);
        }
        this->scheduleUpdate();
        return true;
    }
};

} // anonymous namespace
} // namespace axis::ui
namespace axis::ui {

namespace {

// Rounded rectangle with per-corner radii (keeps the window silhouette round
// while the rail/topbar/telemetry stay flush against the panel edges).
cocos2d::CCDrawNode* chromePanel(float w, float h, float rTL, float rTR, float rBR, float rBL,
                                 cocos2d::ccColor3B fill, GLubyte alpha) {
    auto* node = cocos2d::CCDrawNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    auto clampR = [&](float r) { return std::clamp(r, 0.0f, std::min(w, h) * 0.5f); };
    rTL = clampR(rTL); rTR = clampR(rTR); rBR = clampR(rBR); rBL = clampR(rBL);

    std::vector<cocos2d::CCPoint> pts;
    auto arc = [&pts](float cx, float cy, float rad, float a0, float a1) {
        constexpr int seg = 5;
        for (int i = 0; i <= seg; ++i) {
            float a = a0 + (a1 - a0) * (static_cast<float>(i) / seg);
            pts.push_back({cx + std::cos(a) * rad, cy + std::sin(a) * rad});
        }
    };
    if (rBL > 0.5f) arc(rBL, rBL, rBL, kPi, kPi * 1.5f);
    else pts.push_back({0.0f, 0.0f});
    if (rBR > 0.5f) arc(w - rBR, rBR, rBR, kPi * 1.5f, kPi * 2.0f);
    else pts.push_back({w, 0.0f});
    if (rTR > 0.5f) arc(w - rTR, h - rTR, rTR, 0.0f, kPi * 0.5f);
    else pts.push_back({w, h});
    if (rTL > 0.5f) arc(rTL, h - rTL, rTL, kPi * 0.5f, kPi);
    else pts.push_back({0.0f, h});

    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
                      rgba(fill, alpha), 0.0f, rgba(fill, alpha));
    return node;
}

struct SectionDef {
    std::string label;
    std::string title;
    std::string sub;
    std::string icon;
};

std::vector<SectionDef> const& sections() {
    static std::vector<SectionDef> const defs = {
        {"Home",     "Home",             "Quick access and core controls",              "axis_ic_layout_grid.png"_spr},
        {"Gameplay", "Gameplay",         "Safety, Practice and collisions",             "axis_ic_gamepad_2.png"_spr},
        {"Speed",    "Speedhack",        "Speed, TPS and Frame Stepper",                "axis_ic_gauge.png"_spr},
        {"Bot",      "Bot & Macros",     "Recording, replay and macro library",         "axis_ic_bot.png"_spr},
        {"Cosmetic", "Cosmetic",         "Visual cleanup and player style",             "axis_ic_palette.png"_spr},
        {"Creator",  "Creator",          "Editor tools and limits",                     "axis_ic_hammer.png"_spr},
        {"Bypass",   "Bypass",           "Client unlocks and restrictions",             "axis_ic_lock_open.png"_spr},
        {"UI",       "Interface",        "Theme, animations and floating button",       "axis_ic_settings.png"_spr},
        {"Controls", "Touch & Controls", "On-screen widgets, keyboard and controller",  "axis_ic_timer.png"_spr},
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
    // Strict and predictable: every whitespace-separated token must appear.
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

} // anonymous namespace

// ============================================================================
// Shell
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
    void finishCloseAnim();
    void onClose(CCObject* sender) override;
    void openSheet(int kind);

protected:
    bool m_closing = false;
    bool m_closed = false;
    int m_tab = 0;
    bool m_pendingRebuild = false;
    bool m_sheetScheduled = false;
    int m_pendingSheet = 0;

    float m_panelX = 0.0f;
    float m_panelY = 0.0f;
    float m_panelW = 0.0f;
    float m_panelH = 0.0f;
    float m_railW = 0.0f;
    float m_topH = 0.0f;
    float m_teleH = 0.0f;

    cocos2d::CCNode* m_railHost = nullptr;
    cocos2d::CCDrawNode* m_railIndicator = nullptr;
    float m_railAreaTop = 0.0f;
    float m_railAreaBottom = 0.0f;
    float m_railSlot = 0.0f;
    float m_railItemH = 0.0f;
    std::vector<cocos2d::CCLabelTTF*> m_railLabels;
    std::vector<cocos2d::CCSprite*> m_railIcons;

    cocos2d::CCLabelTTF* m_statusLbl = nullptr;
    cocos2d::CCDrawNode* m_statusBg = nullptr;

    cocos2d::CCLabelTTF* m_titleLbl = nullptr;
    cocos2d::CCLabelTTF* m_subLbl = nullptr;
    float m_headW = 0.0f;

    cocos2d::CCDrawNode* m_panelBg = nullptr;
    cocos2d::CCNode* m_contentHost = nullptr;
    cocos2d::CCNode* m_scrollHost = nullptr;
    ChipBar* m_chips = nullptr;

    cocos2d::CCLabelTTF* m_teleLive = nullptr;
    cocos2d::CCLabelTTF* m_teleStats = nullptr;
    float m_teleAccum = 0.0f;

    cocos2d::CCNode* m_sheetHost = nullptr;
    cocos2d::CCNode* m_sheetPanel = nullptr;
    int m_sheetKind = 0;
    int m_filter = 0;
    std::string m_query;
    geode::WeakRef<TextInput> m_searchInput;
    geode::WeakRef<ScrollLayer> m_searchScroll;
    std::map<std::string, cocos2d::CCNode*> m_rows;

    bool initShell();
    void buildRail();
    void buildTopbar();
    void buildTelemetry();
    void selectTab(int idx, bool animate, std::string const& flashKey = "");
    void rebuildContent(bool animate);
    void scheduleRebuild();
    void doScheduledRebuild();
    void scheduleSheet(int kind);
    void doScheduledSheet();
    void refreshRail(bool animate);
    void refreshStatusPill();
    void refreshTelemetry();
    void refreshChipsAndRail();

    void buildHome(Grid& grid);
    void buildGameplay(Grid& grid);
    void buildSpeed(Grid& grid);
    void buildBot(Grid& grid);
    void buildCosmetic(Grid& grid);
    void buildCreator(Grid& grid);
    void buildBypass(Grid& grid);
    void buildInterface(Grid& grid);
    void buildTouch(Grid& grid);

    void buildSheet(int kind);
    void closeSheet(bool animated);
    void fillSearch(cocos2d::CCNode* body, float w);
    void fillTheme(cocos2d::CCNode* body, float w);
    void fillProfiles(cocos2d::CCNode* body, float w);
    void fillActive(cocos2d::CCNode* body, float w);
    void applyProfile(int idx);
    void applyAccent(std::array<float, 4> const& rgb);

    void update(float dt) override;
};

namespace {
MobileShell* s_open = nullptr;
}

bool MobileShell::initShell() {
    // Full-screen shell: the prototype is a complete landscape app, not a small
    // centred dialog. Sizing the popup to the real window keeps the rail on the
    // left edge and the topbar on the top edge like the HTML instead of showing
    // a 462 x 268 card floating in the middle of the level.
    auto shellWin = cocos2d::CCDirector::sharedDirector()->getWinSize();
    if (!Popup::init(shellWin.width, shellWin.height)) return false;
    s_open = this;
    this->setID("axis-mobile-shell"_spr);
    if (m_bgSprite) m_bgSprite->setVisible(false);
    if (m_closeBtn) m_closeBtn->setVisible(false);

    float winW = m_size.width;
    float winH = m_size.height;
    g_s = std::min(winW / kDesignW, winH / kDesignH);

    // Fill the window width: the design is 840x430, so on a 20:9 phone the panel
    // only covered the middle of the screen and read as a floating window with
    // black gutters on both sides. The grid is width-driven, so it just uses the
    // extra room instead of being letterboxed.
    float stageW = std::max(kDesignW * g_s, winW);
    float stageH = std::min(kDesignH * g_s, winH);
    float stageX = (winW - stageW) * 0.5f;
    float stageY = (winH - stageH) * 0.5f;

    auto* stage = cocos2d::CCLayerColor::create({5, 5, 6, 255}, winW, winH);
    stage->setAnchorPoint({0.0f, 0.0f});
    stage->setPosition({0.0f, 0.0f});
    m_mainLayer->addChild(stage, 0);

    m_railW = S(72.0f);
    m_topH = S(46.0f);
    m_teleH = S(28.0f);
    m_panelX = stageX + S(16.0f);
    m_panelY = stageY + S(10.0f);
    m_panelW = stageW - S(32.0f);
    m_panelH = stageH - S(20.0f);

    auto* panel = rounded(m_panelW, m_panelH, S(16.0f), kPanel, panelAlpha(), kBorder, 1.0f, 255);
    panel->setID("axis-shell-panel");
    panel->setPosition({m_panelX, m_panelY});
    m_panelBg = panel;
    m_mainLayer->addChild(panel, 1);

    m_railHost = cocos2d::CCNode::create();
    m_railHost->setAnchorPoint({0.0f, 0.0f});
    m_railHost->setContentSize({m_railW, m_panelH});
    m_railHost->setPosition({m_panelX, m_panelY});
    m_mainLayer->addChild(m_railHost, 3);

    buildRail();
    buildTopbar();

    float contentX = m_panelX + m_railW;
    float contentY = m_panelY + m_teleH;
    float contentW = m_panelW - m_railW;
    float contentH = m_panelH - m_topH - m_teleH;

    m_contentHost = cocos2d::CCNode::create();
    m_contentHost->setAnchorPoint({0.0f, 0.0f});
    m_contentHost->setContentSize({contentW, contentH});
    m_contentHost->setPosition({contentX, contentY});
    m_mainLayer->addChild(m_contentHost, 3);

    buildTelemetry();

    g_syncVisuals = [this]() { this->refreshChipsAndRail(); this->refreshTelemetry(); };
    g_rebuildTab = [this]() { this->scheduleRebuild(); };

    selectTab(0, false);
    this->scheduleUpdate();
    return true;
}

void MobileShell::buildRail() {
    auto* railBg = chromePanel(m_railW + S(6.0f), m_panelH, S(16.0f), 0.0f, 0.0f, S(16.0f),
                               kRail, panelAlpha());
    m_railHost->addChild(railBg, 0);

    // Logo tile
    float logoW = S(40.0f);
    float logoH = S(36.0f);
    auto* logo = rounded(logoW, logoH, S(10.0f), {13, 13, 17}, 255, accentCol(), 1.0f, 92);
    logo->setPosition({(m_railW - logoW) * 0.5f, m_panelH - S(9.0f) - logoH});
    m_railHost->addChild(logo, 2);
    if (auto* icon = makeIcon("axis_ic_logo.png"_spr, 20.0f, accentCol())) {
        icon->setPosition({logoW * 0.5f, logoH * 0.5f + S(2.0f)});
        logo->addChild(icon, 2);
    }

    m_railAreaTop = m_panelH - S(9.0f) - logoH - S(8.0f);
    m_railAreaBottom = S(8.0f) + S(36.0f) + S(8.0f);
    float areaH = std::max(S(40.0f), m_railAreaTop - m_railAreaBottom);
    auto const& defs = sections();
    m_railSlot = areaH / static_cast<float>(defs.size());
    m_railItemH = std::max(S(16.0f), m_railSlot - S(2.0f));

    m_railIndicator = cocos2d::CCDrawNode::create();
    m_railIndicator->setAnchorPoint({0.0f, 0.0f});
    // Selected rail pill: translucent accent wash, always below icon + label.
    drawRoundRect(m_railIndicator, m_railW - S(8.0f), m_railItemH, S(10.0f),
                  accentCol(), 38, accentCol(), 96, 1.0f);
    m_railIndicator->setPosition({S(4.0f), m_railAreaTop - m_railItemH});
    m_railHost->addChild(m_railIndicator, 1);

    auto* accentLine = cocos2d::CCDrawNode::create();
    accentLine->setAnchorPoint({0.0f, 0.0f});
    accentLine->setPosition({S(3.0f), S(5.0f)});
    drawRoundRect(accentLine, S(3.0f), std::max(S(6.0f), m_railItemH - S(10.0f)), S(1.5f),
                  accentCol(), 255, accentCol(), 0, 0.0f);
    m_railHost->addChild(accentLine, 2);
    m_railIndicator->setUserData(accentLine);

    m_railLabels.clear();
    m_railIcons.clear();

    for (size_t i = 0; i < defs.size(); ++i) {
        float top = m_railAreaTop - m_railSlot * static_cast<float>(i);
        float bottom = top - m_railSlot;

        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({m_railW, m_railItemH});
        menu->setPosition({0.0f, bottom});

        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({m_railW, m_railItemH});

        auto* icon = makeIcon(defs[i].icon, 17.0f, kDim);
        if (icon) {
            icon->setPosition({m_railW * 0.5f, m_railItemH - S(10.0f)});
            hit->addChild(icon, 2);
        }
        auto* lbl = mkLabel(defs[i].label, 9.0f, kDim, Weight::Medium, m_railW - S(4.0f));
        lbl->setAnchorPoint({0.5f, 0.5f});
        lbl->setPosition({m_railW * 0.5f, S(6.0f)});
        hit->addChild(lbl, 2);

        auto* item = menuItem(hit, [this, i] {
            this->selectTab(static_cast<int>(i), true);
        });
        if (!item) continue;
        item->setPosition({m_railW * 0.5f, m_railItemH * 0.5f});
        menu->addChild(item, 2);
        m_railHost->addChild(menu, 3);

        m_railLabels.push_back(lbl);
        m_railIcons.push_back(icon);
    }

    // Bottom status pill (pinned above the bottom edge, never clipped)
    float statusW = S(58.0f);
    float statusH = S(36.0f);
    m_statusBg = cocos2d::CCDrawNode::create();
    m_statusBg->setAnchorPoint({0.0f, 0.0f});
    m_statusBg->setPosition({(m_railW - statusW) * 0.5f, S(8.0f)});
    m_statusBg->setContentSize({statusW, statusH});
    m_railHost->addChild(m_statusBg, 2);

    m_statusLbl = mkLabel("OK", 11.0f, kSuccess, Weight::Bold);
    m_statusLbl->setAnchorPoint({0.5f, 0.5f});
    m_statusLbl->setPosition({statusW * 0.5f, statusH * 0.5f});
    m_statusBg->addChild(m_statusLbl, 3);

    auto* statusMenu = CCMenu::create();
    statusMenu->setAnchorPoint({0.0f, 0.0f});
    statusMenu->setContentSize({statusW, statusH});
    statusMenu->setPosition({(m_railW - statusW) * 0.5f, S(8.0f)});
    auto* statusHit = cocos2d::CCNode::create();
    statusHit->setContentSize({statusW, statusH});
    auto* statusItem = menuItem(statusHit, [this] {
        this->openSheet(4);
    });
    if (statusItem) statusItem->setPosition({statusW * 0.5f, statusH * 0.5f});
    statusMenu->addChild(statusItem);
    m_railHost->addChild(statusMenu, 4);

    refreshRail(false);
}

void MobileShell::buildTopbar() {
    float topY = m_panelY + m_panelH - m_topH;
    auto* bar = chromePanel(m_panelW, m_topH, 0.0f, S(16.0f), 0.0f, 0.0f,
                            {15, 15, 19}, 188);
    bar->setPosition({m_panelX, topY});
    m_mainLayer->addChild(bar, 2);

    auto* line = hairline(m_panelW - S(1.0f), 255, kBorder);
    line->setPosition({m_panelX, topY});
    m_mainLayer->addChild(line, 3);

    float textX = m_panelX + m_railW + S(12.0f);
    float barCenter = topY + m_topH * 0.5f;

    m_titleLbl = mkLabel("Home", 13.5f, kText, Weight::Bold, S(160.0f));
    m_titleLbl->setPosition({textX, barCenter + S(5.0f)});
    m_mainLayer->addChild(m_titleLbl, 4);

    m_subLbl = mkLabel("Quick access and core controls", 10.0f, kDim, Weight::Regular, S(190.0f));
    m_subLbl->setPosition({textX, barCenter - S(5.0f)});
    m_mainLayer->addChild(m_subLbl, 4);

    float btn = S(34.0f);
    float gap = S(6.0f);
    float actionsW = btn * 3.0f + gap * 2.0f;
    float right = m_panelX + m_panelW - S(12.0f);
    float actionsX = right - actionsW;

    // Search pill
    float headingW = S(150.0f);
    float pillX = textX + headingW + S(8.0f);
    float pillW = std::clamp(actionsX - S(8.0f) - pillX, S(56.0f), S(240.0f));
    float pillH = S(32.0f);

    // The heading column stops before the search pill: the subtitle used to run
    // underneath the field and looked severed.
    m_headW = std::max(S(56.0f), pillX - textX - S(10.0f));
    fitLabel(m_titleLbl, m_headW);
    fitLabel(m_subLbl, m_headW);

    auto* pill = rounded(pillW, pillH, pillH * 0.5f, kCard, 255, kBorder, 1.0f, 255);
    pill->setPosition({pillX, barCenter - pillH * 0.5f});
    m_mainLayer->addChild(pill, 4);
    if (auto* s = makeIcon("axis_ic_search.png"_spr, 14.0f, kDim)) {
        s->setPosition({S(11.0f), pillH * 0.5f});
        pill->addChild(s, 2);
    }
    auto* pillLbl = mkLabel("Search...", 12.0f, kDim, Weight::Medium, pillW - S(30.0f));
    pillLbl->setPosition({S(21.0f), pillH * 0.5f});
    pill->addChild(pillLbl, 2);

    auto* pillMenu = CCMenu::create();
    pillMenu->setAnchorPoint({0.0f, 0.0f});
    pillMenu->setContentSize({pillW, pillH});
    pillMenu->setPosition({pillX, barCenter - pillH * 0.5f});
    auto* pillHit = cocos2d::CCNode::create();
    pillHit->setContentSize({pillW, pillH});
    auto* pillItem = menuItem(pillHit, [this] {
        this->openSheet(1);
    });
    if (pillItem) pillItem->setPosition({pillW * 0.5f, pillH * 0.5f});
    pillMenu->addChild(pillItem);
    m_mainLayer->addChild(pillMenu, 5);

    auto makeAction = [&](int index, std::string const& iconPath, std::function<void()> cb) {
        float x = actionsX + static_cast<float>(index) * (btn + gap);
        auto* bg = rounded(btn, btn, S(9.0f), kCard, 255, kBorder, 1.0f, 255);
        bg->setPosition({x, barCenter - btn * 0.5f});
        m_mainLayer->addChild(bg, 4);
        if (auto* ic = makeIcon(iconPath, 16.0f, kDim)) {
            ic->setPosition({btn * 0.5f, btn * 0.5f});
            bg->addChild(ic, 2);
        }
        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({btn, btn});
        menu->setPosition({x, barCenter - btn * 0.5f});
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({btn, btn});
        auto* item = menuItem(hit, cb);
        if (!item) return;
        item->setPosition({btn * 0.5f, btn * 0.5f});
        menu->addChild(item);
        m_mainLayer->addChild(menu, 5);
    };

    makeAction(0, "axis_ic_palette.png"_spr, [this] { this->openSheet(2); });
    makeAction(1, "axis_ic_save.png"_spr, [this] { this->openSheet(3); });
    makeAction(2, "axis_ic_x.png"_spr, [this] { this->closeNow(); });
}

void MobileShell::buildTelemetry() {
    float teleY = m_panelY;
    auto* bar = chromePanel(m_panelW, m_teleH, 0.0f, 0.0f, S(16.0f), 0.0f, kRail, panelAlpha());
    bar->setPosition({m_panelX, teleY});
    m_mainLayer->addChild(bar, 2);

    auto* line = hairline(m_panelW - S(1.0f), 255, kBorder);
    line->setPosition({m_panelX, teleY + m_teleH - 1.0f});
    m_mainLayer->addChild(line, 3);

    float x = m_panelX + m_railW + S(12.0f);
    auto* dot = cocos2d::CCDrawNode::create();
    dot->setAnchorPoint({0.0f, 0.0f});
    dot->setPosition({x, teleY + m_teleH * 0.5f - S(3.0f)});
    dot->drawDot({S(3.0f), S(3.0f)}, S(3.0f), rgba(kSuccess));
    m_mainLayer->addChild(dot, 4);

    m_teleLive = mkLabel("Live", 10.5f, kSuccess, Weight::Bold);
    m_teleLive->setPosition({x + S(11.0f), teleY + m_teleH * 0.5f});
    m_mainLayer->addChild(m_teleLive, 4);

    m_teleStats = mkLabel("FPS --", 10.5f, kDim, Weight::Medium);
    m_teleStats->setPosition({x + S(70.0f), teleY + m_teleH * 0.5f});
    m_mainLayer->addChild(m_teleStats, 4);

    auto* cps = mkLabel("CPS --", 10.5f, kDim, Weight::Medium);
    cps->setPosition({x + S(126.0f), teleY + m_teleH * 0.5f});
    cps->setID("axis-tele-cps");
    m_mainLayer->addChild(cps, 4);

    auto* right = mkLabel("Axis Mobile v1.1  |  Android", 10.0f, kMuted, Weight::Medium);
    right->setAnchorPoint({1.0f, 0.5f});
    right->setPosition({m_panelX + m_panelW - S(12.0f), teleY + m_teleH * 0.5f});
    m_mainLayer->addChild(right, 4);

    refreshTelemetry();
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
    rebuildContent(false);
}

void MobileShell::scheduleSheet(int kind) {
    if (m_closing) return;
    m_pendingSheet = kind;
    if (m_sheetScheduled) return;
    m_sheetScheduled = true;
    this->runAction(cocos2d::CCSequence::create(
        cocos2d::CCDelayTime::create(0.03f),
        cocos2d::CCCallFunc::create(this, callfunc_selector(MobileShell::doScheduledSheet)),
        nullptr));
}

void MobileShell::doScheduledSheet() {
    m_sheetScheduled = false;
    int kind = m_pendingSheet;
    m_pendingSheet = 0;
    if (m_closing) return;
    closeSheet(false);
    if (kind > 0) openSheet(kind);
}

void MobileShell::refreshRail(bool animate) {
    auto const& defs = sections();
    auto acc = accentCol();
    int count = static_cast<int>(defs.size());

    for (int i = 0; i < count; ++i) {
        if (i < static_cast<int>(m_railLabels.size()) && m_railLabels[i]) {
            bool active = i == m_tab;
            m_railLabels[i]->setColor(active ? acc : kDim);
            if (i < static_cast<int>(m_railIcons.size()) && m_railIcons[i]) {
                m_railIcons[i]->setColor(active ? acc : kDim);
            }
        }
    }

    if (m_railIndicator) {
        float y = m_railAreaTop - m_railSlot * static_cast<float>(m_tab + 1) +
                  (m_railSlot - m_railItemH) * 0.5f;
        m_railIndicator->stopAllActions();
        if (animate) {
            m_railIndicator->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCMoveTo::create(0.20f * animScale(), {S(4.0f), y})));
        } else {
            m_railIndicator->setPosition({S(4.0f), y});
        }
        if (auto* accentLine = static_cast<cocos2d::CCNode*>(m_railIndicator->getUserData())) {
            accentLine->stopAllActions();
            if (animate) {
                accentLine->runAction(cocos2d::CCEaseBackOut::create(
                    cocos2d::CCMoveTo::create(0.20f * animScale(), {S(3.0f), y + S(5.0f)})));
            } else {
                accentLine->setPosition({S(3.0f), y + S(5.0f)});
            }
        }
    }

    refreshStatusPill();
}

void MobileShell::refreshStatusPill() {
    auto active = Config::get().getActiveCheatNames();
    bool safe = Config::get().isSafeModeActive();
    cocos2d::ccColor3B badge = kSuccess;
    std::string text = "OK";
    if (!active.empty() || botEnabled()) {
        badge = safe ? kWarning : kDanger;
        text = fmt::format("{}", std::max<size_t>(1, active.size()));
    } else if (safe) {
        badge = kWarning;
        text = "SAFE";
    }
    if (m_statusBg) {
        // Fresh pill per state (see mountSurface) instead of repainting the node.
        mountSurface(m_statusBg, 1, S(58.0f), S(36.0f), S(10.0f), badge, 38, badge, 200, 1.0f);
    }
    if (m_statusLbl) {
        m_statusLbl->setString(text.c_str());
        m_statusLbl->setColor(badge);
        m_statusLbl->setScale(1.0f);
        float maxW = S(48.0f);
        if (m_statusLbl->getContentSize().width > maxW) {
            m_statusLbl->setScale(maxW / m_statusLbl->getContentSize().width);
        }
    }
}

void MobileShell::refreshTelemetry() {
    if (m_teleStats) {
        m_teleStats->setString(fmt::format("FPS {}", static_cast<int>(std::lround(axis::hacks::getMeasuredFPS()))).c_str());
    }
    if (auto* cps = static_cast<cocos2d::CCLabelTTF*>(m_mainLayer->getChildByID("axis-tele-cps"))) {
        cps->setString(fmt::format("CPS {}", axis::hacks::getCurrentCPS()).c_str());
    }
    if (m_teleLive) {
        auto active = Config::get().getActiveCheatNames();
        if (active.empty() && !botEnabled()) {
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

void MobileShell::refreshChipsAndRail() {
    if (m_chips) m_chips->refresh();
    refreshRail(false);
}

void MobileShell::selectTab(int idx, bool animate, std::string const& flashKey) {
    auto const& defs = sections();
    m_tab = std::clamp(idx, 0, static_cast<int>(defs.size()) - 1);

    if (m_titleLbl) {
        m_titleLbl->setString(defs[m_tab].title.c_str());
        fitLabel(m_titleLbl, m_headW);
    }
    if (m_subLbl) {
        m_subLbl->setString(defs[m_tab].sub.c_str());
        fitLabel(m_subLbl, m_headW);
    }

    refreshRail(animate);
    rebuildContent(animate);

    if (!flashKey.empty()) {
        auto it = m_rows.find(flashKey);
        if (it != m_rows.end() && it->second) {
            auto* row = it->second;
            auto* glow = rounded(row->getContentSize().width, row->getContentSize().height, S(8.0f),
                                 accentCol(), 70, accentCol(), 160, 1.0f);
            glow->setPosition({0.0f, 0.0f});
            row->addChild(glow, -1);
            glow->runAction(cocos2d::CCSequence::create(
                cocos2d::CCDelayTime::create(1.2f * animScale()),
                cocos2d::CCRemoveSelf::create(),
                nullptr));
        }
    }
}

void MobileShell::rebuildContent(bool animate) {
    if (!m_contentHost) return;
    m_rows.clear();
    m_chips = nullptr;
    m_contentHost->removeAllChildren();

    float cw = m_contentHost->getContentSize().width;
    float ch = m_contentHost->getContentSize().height;

    auto* scroll = ScrollLayer::create({cw, ch});
    if (!scroll) return;
    scroll->setAnchorPoint({0.0f, 0.0f});
    scroll->setPosition({0.0f, 0.0f});
    scroll->setStealingTouches(true);
    scroll->setCancelTouchLimit(S(8.0f));
    m_contentHost->addChild(scroll, 1);
    m_scrollHost = scroll;

    float padX = S(14.0f);
    float gridW = cw - padX * 2.0f;
    auto* grid = Grid::create(gridW);

    switch (m_tab) {
        case 0: buildHome(*grid); break;
        case 1: buildGameplay(*grid); break;
        case 2: buildSpeed(*grid); break;
        case 3: buildBot(*grid); break;
        case 4: buildCosmetic(*grid); break;
        case 5: buildCreator(*grid); break;
        case 6: buildBypass(*grid); break;
        case 7: buildInterface(*grid); break;
        case 8: buildTouch(*grid); break;
        default: buildHome(*grid); break;
    }
    grid->finish();

    // Content layer coordinates: origin bottom-left, y grows upwards. The grid
    // hangs down from its top-left corner, so it sits exactly topPad under the
    // content top. The content layer is sized once here and then handed to
    // ScrollLayer::scrollToTop(): never position m_contentLayer by hand, Geode
    // already top-aligns short lists and keeps track of the scroll offset.
    float gridH = grid->getContentSize().height;
    float topPad = S(10.0f);
    float bottomPad = S(16.0f);
    float contentH = std::max(gridH + topPad + bottomPad, ch);

    auto* layer = scroll->m_contentLayer;
    layer->setContentSize({cw, contentH});
    grid->setPosition({padX, contentH - topPad});
    layer->addChild(grid, 1);
    scroll->scrollToTop();

    // Built after the content height is final so the thumb reflects the real list.
    if (auto* bar = Scrollbar::create(scroll)) {
        bar->setPosition({cw - S(6.0f), ch * 0.5f});
        m_contentHost->addChild(bar, 2);
    }

    if (animate) {
        cocos2d::CCPoint target = grid->getPosition();
        grid->setPositionY(target.y + S(10.0f));
        grid->runAction(cocos2d::CCEaseOut::create(
            cocos2d::CCMoveTo::create(0.23f * animScale(), target), 1.6f));
    }
}

// ============================================================================
// Tab builders
// ============================================================================
void MobileShell::buildHome(Grid& grid) {
    float fullW = grid.fullW();
    // Card bodies are inset by 13px on each side; sizing the chip bar to fullW
    // made it stick out of its own card.
    float chipsW = fullW - S(26.0f);

    // Kicker + swipeable chip bar (single horizontal row, like the HTML)
    auto* kicker = cocos2d::CCNode::create();
    kicker->setAnchorPoint({0.0f, 0.0f});
    kicker->setContentSize({chipsW, S(18.0f)});
    auto* kLabel = mkLabel("QUICK ACCESS", 10.5f, kDim, Weight::Bold);
    kLabel->setPosition({0.0f, S(9.0f)});
    kicker->addChild(kLabel, 1);
    auto* kHint = mkLabel("Swipe horizontally", 10.5f, kMuted, Weight::Regular);
    kHint->setAnchorPoint({1.0f, 0.5f});
    kHint->setPosition({chipsW, S(9.0f)});
    kicker->addChild(kHint, 1);

    m_chips = ChipBar::create(chipsW, {
        {"Noclip", "level.noclip"},
        {"Safe Mode", "cheat_safety.safe_mode"},
        {"Speedhack", "speedhack.enabled"},
        {"Show Hitboxes", "level.show_hitboxes"},
        {"Layout Mode", "level.show_layout"},
        {"Frame Stepper", "level.frame_stepper"},
        {"Auto Save", "replay.auto_save"},
    });

    auto* chipsCard = Card::create(fullW, "", "", "");
    chipsCard->add(kicker, S(4.0f));
    if (m_chips) chipsCard->add(m_chips, S(4.0f));
    grid.place(chipsCard, true);

    auto* c1 = grid.card("Noclip & Safety", "Core", "axis_ic_shield.png"_spr);
    auto* c1n = rowToggle(c1->bodyW(), "Noclip", "level.noclip", "Ignore lethal collisions", true, true,
        [] { openHackOptionsPopup("level.noclip", "Noclip"); });
    c1->add(c1n, S(0.0f));
    c1->add(rowToggle(c1->bodyW(), "Safe Mode", "cheat_safety.safe_mode", "Blocks progress saving"));
    c1->add(rowToggle(c1->bodyW(), "Auto Safe Mode", "cheat_safety.auto_safe_mode",
                      "Enables Safe Mode with modifiers"));
    m_rows["level.noclip"] = c1n;
    grid.place(c1);

    auto* c2 = grid.card("Speed & Physics", "Engine", "axis_ic_gauge.png"_spr);
    c2->add(rowToggle(c2->bodyW(), "Speedhack", "speedhack.enabled", "Engine speed multiplier"));
    c2->add(rowSlider(c2->bodyW(), "Speed Multiplier", "speedhack.speed", 0.10f, 5.0f, 2, "x", 1.0f));
    c2->add(rowPresets(c2->bodyW(), "speedhack.speed",
        {{"0.5x", 0.5f}, {"0.75x", 0.75f}, {"1.0x", 1.0f}, {"1.5x", 1.5f}}), S(2.0f));
    c2->add(rowToggle(c2->bodyW(), "TPS Bypass", "display.physics_tps", "Unlock the physics tickrate"));
    c2->add(rowToggle(c2->bodyW(), "Click Between Frames", "level.cbf", "Input sub-tick (CBS)"));
    grid.place(c2);

    auto* c3 = grid.card("Visuals", "Render", "axis_ic_eye.png"_spr);
    c3->add(rowToggle(c3->bodyW(), "Show Hitboxes", "level.show_hitboxes", "Solid and hazard collisions",
                      true, true, [] { openHackOptionsPopup("level.show_hitboxes", "Show Hitboxes"); }));
    c3->add(rowToggle(c3->bodyW(), "Layout Mode", "level.show_layout", "Hides decorations"));
    c3->add(rowToggle(c3->bodyW(), "Show Trajectory", "level.show_trajectory", "Wave and ship path"));
    c3->add(rowToggle(c3->bodyW(), "Hide Particles", "cosmetic.no_particles", "Removes particles"));
    grid.place(c3);

    auto* c4 = grid.card("Status HUD", "Overlay", "axis_ic_timer.png"_spr);
    c4->add(rowToggle(c4->bodyW(), "FPS Counter", "status.fps", "Frames per second"));
    c4->add(rowToggle(c4->bodyW(), "CPS / Clicks", "status.cps", "Clicks per second and total"));
    c4->add(rowToggle(c4->bodyW(), "Best Run", "status.best_run", "Best percentage this session"));
    c4->add(rowToggle(c4->bodyW(), "Noclip Accuracy", "status.noclip_accuracy", "Accuracy in the HUD"));
    c4->add(rowToggle(c4->bodyW(), "Macro Status", "status.replay_state", "Playback / Record state"));
    grid.place(c4);
}

void MobileShell::buildGameplay(Grid& grid) {
    auto* c1 = grid.card("Noclip & Safety", "Protection", "axis_ic_shield.png"_spr);
    auto* c1n = rowToggle(c1->bodyW(), "Noclip", "level.noclip", "Ignore lethal collisions", true, true,
        [] { openHackOptionsPopup("level.noclip", "Noclip"); });
    c1->add(c1n);
    c1->add(rowToggle(c1->bodyW(), "Noclip Tint", "level.noclip.tint", "Red tint on hazard contact"));
    c1->add(rowToggle(c1->bodyW(), "Safe Mode", "cheat_safety.safe_mode", "Prevents progress saving"));
    c1->add(rowToggle(c1->bodyW(), "Auto Safe Mode", "cheat_safety.auto_safe_mode", "On with modifiers"));
    m_rows["level.noclip"] = c1n;
    grid.place(c1);

    auto* c2 = grid.card("Practice & StartPos", "Practice", "axis_ic_gamepad_2.png"_spr);
    c2->add(rowToggle(c2->bodyW(), "Practice Music Sync", "level.practice_music", "Original song in Practice"));
    auto* c2n = rowToggle(c2->bodyW(), "StartPos Switcher", "level.startpos_switcher", "Cycle StartPos quickly",
                          false, true, [] { openHackOptionsPopup("level.startpos_switcher", "StartPos Switcher"); });
    c2->add(c2n);
    c2->add(rowToggle(c2->bodyW(), "Smart StartPos", "level.smart_startpos", "Restores gamemode and speed"));
    c2->add(rowToggle(c2->bodyW(), "Confirm Exit", "level.confirm_exit", "Ask before leaving a level"));
    m_rows["level.startpos_switcher"] = c2n;
    grid.place(c2);

    auto* c3 = Card::create(grid.fullW(), "Hitboxes & Trajectory", "Collision", "axis_ic_eye.png"_spr);
    auto* c3a = rowToggle(c3->bodyW(), "Show Hitboxes", "level.show_hitboxes",
                          "Draw solids, hazards and player", true, true,
                          [] { openHackOptionsPopup("level.show_hitboxes", "Show Hitboxes"); });
    c3->add(c3a);
    c3->add(rowToggle(c3->bodyW(), "Show Trajectory", "level.show_trajectory",
                      "Simulate wave and ship trajectory", true, true,
                      [] { openHackOptionsPopup("level.show_trajectory", "Show Trajectory"); }));
    m_rows["level.show_hitboxes"] = c3a;
    grid.place(c3, true);
}

void MobileShell::buildSpeed(Grid& grid) {
    auto* c1 = grid.card("Speed Control", "0.10 - 5.00x", "axis_ic_gauge.png"_spr);
    c1->add(rowToggle(c1->bodyW(), "Speedhack", "speedhack.enabled", "Enable speed multiplier", true));
    c1->add(rowSlider(c1->bodyW(), "Speed Multiplier", "speedhack.speed", 0.10f, 5.0f, 2, "x", 1.0f));
    c1->add(rowPresets(c1->bodyW(), "speedhack.speed",
        {{"0.25x", 0.25f}, {"0.50x", 0.5f}, {"0.75x", 0.75f}, {"1.00x", 1.0f}, {"1.50x", 1.5f}, {"2.00x", 2.0f}}),
        S(2.0f));
    c1->add(rowToggle(c1->bodyW(), "Audio Pitch Sync", "speedhack.audio", "Sync FMOD pitch to speed"));
    grid.place(c1);

    auto* c2 = grid.card("Real-Time Preview", "Metronome", "axis_ic_gauge.png"_spr);
    if (auto* metro = Metro::create(c2->bodyW())) c2->add(metro);
    grid.place(c2);

    auto* c3 = Card::create(grid.fullW(), "Tickrate & Frame Stepper", "Physics", "axis_ic_bot.png"_spr);
    c3->add(rowToggle(c3->bodyW(), "TPS Bypass", "display.physics_tps", "Unlock the physics tickrate", true));
    c3->add(rowSlider(c3->bodyW(), "Target TPS", "display.tps", 60.0f, 480.0f, 0, " TPS", 240.0f));
    auto* c3n = rowToggle(c3->bodyW(), "Frame Stepper", "level.frame_stepper",
                          "Advance one frame at a time", false, true,
                          [] { openHackOptionsPopup("level.frame_stepper", "Frame Stepper"); });
    c3->add(c3n);
    c3->add(rowToggle(c3->bodyW(), "Click Between Steps (CBS)", "level.cbf", "Sub-tick resolution for fast taps"));
    m_rows["level.frame_stepper"] = c3n;
    grid.place(c3, true);
}

} // namespace axis::ui
namespace axis::ui {
namespace {

// Full-screen modal gate. Sits *below* the sheet controls in touch priority
// (-1000 vs -1100), so every touch that is not claimed by the sheet itself is
// consumed here and can never reach the sliders/toggles under the scrim.
class SheetGate : public cocos2d::CCLayer {
public:
    static SheetGate* create(cocos2d::CCNode* sheet, std::function<void()> onDismiss) {
        auto* ret = new SheetGate();
        if (ret && ret->initGate(sheet, std::move(onDismiss))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    cocos2d::CCNode* m_sheet = nullptr;
    std::function<void()> m_onDismiss;

    bool initGate(cocos2d::CCNode* sheet, std::function<void()> onDismiss) {
        if (!cocos2d::CCLayer::init()) return false;
        m_sheet = sheet;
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
        if (m_sheet) {
            auto local = m_sheet->convertToNodeSpace(p);
            inside = local.x >= 0.0f && local.y >= 0.0f &&
                     local.x <= m_sheet->getContentSize().width &&
                     local.y <= m_sheet->getContentSize().height;
        }
        if (!inside && m_onDismiss) m_onDismiss();
    }
};

void raiseSheetInput(cocos2d::CCNode* node) {
    if (!node) return;
    if (auto* layer = typeinfo_cast<cocos2d::CCLayer*>(node)) {
        layer->setTouchPriority(-1100);
    }
    if (auto* children = node->getChildren()) {
        for (unsigned int i = 0; i < children->count(); ++i) {
            raiseSheetInput(static_cast<cocos2d::CCNode*>(children->objectAtIndex(i)));
        }
    }
}

cocos2d::CCNode* sheetHeader(float w, std::string const& title, std::function<void()> onClose) {
    float h = S(46.0f);
    auto* node = cocos2d::CCNode::create();
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    auto* lbl = mkLabel(title, 13.0f, kText, Weight::Bold, w - S(60.0f));
    lbl->setPosition({S(14.0f), h * 0.5f});
    node->addChild(lbl, 2);

    float btn = S(28.0f);
    auto* closeBg = rounded(btn, btn, S(7.0f), kCard, 255, kBorder, 1.0f, 255);
    closeBg->setPosition({w - S(10.0f) - btn, (h - btn) * 0.5f});
    if (auto* x = makeIcon("axis_ic_x.png"_spr, 14.0f, kDim)) {
        x->setPosition({btn * 0.5f, btn * 0.5f});
        closeBg->addChild(x, 2);
    }
    node->addChild(closeBg, 2);

    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({w, h});
    auto* hit = cocos2d::CCNode::create();
    hit->setContentSize({btn + S(8.0f), btn + S(8.0f)});
    auto* item = menuItem(hit, onClose);
    if (!item) return node;
    item->setPosition({w - S(10.0f) - btn * 0.5f, h * 0.5f});
    menu->addChild(item, 1);
    node->addChild(menu, 3);

    auto* line = hairline(w, 255, kBorder);
    line->setPosition({0.0f, 0.0f});
    node->addChild(line, 1);
    return node;
}

} // anonymous namespace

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
    refreshRail(false);
    scheduleRebuild();
    toast("Profile applied", axis::hacks::ToastIcon::Success);
}

void MobileShell::openSheet(int kind) {
    if (m_sheetKind == kind) {
        closeSheet(true);
        return;
    }
    closeSheet(false);
    m_sheetKind = kind;
    float winW = m_size.width;
    float winH = m_size.height;
    float panelInset = S(10.0f);

    auto* host = cocos2d::CCNode::create();
    host->setAnchorPoint({0.0f, 0.0f});
    host->setContentSize({winW, winH});
    m_mainLayer->addChild(host, 60);
    m_sheetHost = host;

    auto* scrim = cocos2d::CCLayerColor::create({5, 5, 8, 0}, winW, winH);
    scrim->setAnchorPoint({0.0f, 0.0f});
    host->addChild(scrim, 0);
    scrim->runAction(cocos2d::CCFadeTo::create(0.18f * animScale(), 166));

    // Every sheet is a right-hand slide-over, exactly like the prototype: never a
    // centred modal and never a left drawer that covers the navigation rail.
    float sheetW = std::min(S(300.0f), m_panelW - S(20.0f));
    float sheetH = m_panelH - panelInset * 2.0f;
    float sheetX = m_panelX + m_panelW - sheetW - panelInset;
    float sheetY = m_panelY + panelInset;

    auto* sheet = rounded(sheetW, sheetH, S(14.0f), kSheet, 255, kBorder, 1.0f, 255);
    sheet->setPosition({sheetX, sheetY});
    host->addChild(sheet, 2);
    m_sheetPanel = sheet;

    auto* gate = SheetGate::create(sheet, [this] { this->closeSheet(true); });
    host->addChild(gate, 1);

    sheet->setPosition({sheetX + sheetW + S(20.0f), sheetY});
    sheet->runAction(cocos2d::CCEaseBackOut::create(
        cocos2d::CCMoveTo::create(0.26f * animScale(), {sheetX, sheetY})));

    float bodyW = sheetW - S(24.0f);
    if (kind == 1) {
        // ---- Search: header + input bar + filter chips + results ------------
        auto* header = sheetHeader(sheetW, "Search", [this] { this->closeSheet(true); });
        header->setPosition({0.0f, sheetH - S(46.0f)});
        sheet->addChild(header, 3);
        float topY = sheetH - S(46.0f);

        float barH = S(46.0f);
        auto* bar = cocos2d::CCNode::create();
        bar->setAnchorPoint({0.0f, 0.0f});
        bar->setContentSize({sheetW, barH});
        bar->setPosition({0.0f, topY - barH});
        sheet->addChild(bar, 2);

        if (auto* glass = makeIcon("axis_ic_search.png"_spr, 16.0f, accentCol())) {
            glass->setPosition({S(14.0f), barH * 0.5f});
            bar->addChild(glass, 2);
        }

        auto* input = TextInput::create(sheetW - S(90.0f), "Search modules, options...");
        if (input) {
            input->setAnchorPoint({0.0f, 0.5f});
            input->setPosition({S(28.0f), barH * 0.5f});
            input->setString(m_query);
            bar->addChild(input, 2);
            m_searchInput = geode::WeakRef<TextInput>(input);

            float bodyWCapture = sheetW - S(24.0f);
            input->setCallback([this, bodyWCapture](std::string const& text) {
                m_query = text;
                if (auto scroll = m_searchScroll.lock()) {
                    fillSearch(scroll->m_contentLayer, bodyWCapture);
                    scroll->scrollToTop();
                }
            });
        }

        float clearSize = S(28.0f);
        // Same treatment as the topbar close button: #18181C surface, #2A2A30 border.
        auto* clearBg = rounded(clearSize, clearSize, S(9.0f), kCard, 255, kBorder, 1.0f, 255);
        clearBg->setPosition({sheetW - S(10.0f) - clearSize, (barH - clearSize) * 0.5f});
        if (auto* x = makeIcon("axis_ic_x.png"_spr, 13.0f, kDim)) {
            x->setPosition({clearSize * 0.5f, clearSize * 0.5f});
            clearBg->addChild(x, 2);
        }
        bar->addChild(clearBg, 2);

        auto* clearMenu = CCMenu::create();
        clearMenu->setAnchorPoint({0.0f, 0.0f});
        clearMenu->setContentSize({sheetW, barH});
        auto* clearHit = cocos2d::CCNode::create();
        clearHit->setContentSize({clearSize + S(6.0f), clearSize + S(6.0f)});
        auto* clearItem = menuItem(clearHit, [this] {
            m_query.clear();
            if (auto inputRef = m_searchInput.lock()) inputRef->setString("");
            if (auto scroll = m_searchScroll.lock()) {
                fillSearch(scroll->m_contentLayer, scroll->getContentSize().width);
                scroll->scrollToTop();
            }
        });
        if (!clearItem) return;
        clearItem->setPosition({sheetW - S(10.0f) - clearSize * 0.5f, barH * 0.5f});
        clearMenu->addChild(clearItem);
        bar->addChild(clearMenu, 3);

        auto* barLine = hairline(sheetW, 255, kBorder);
        barLine->setPosition({0.0f, 0.0f});
        bar->addChild(barLine, 1);

        // Filter chips
        float chipsH = S(40.0f);
        auto* chips = CCMenu::create();
        chips->setAnchorPoint({0.0f, 0.0f});
        chips->setContentSize({sheetW, chipsH});
        chips->setPosition({0.0f, topY - barH - chipsH});
        sheet->addChild(chips, 2);

        struct FilterDef { char const* label; int value; };
        static FilterDef const filters[] = {
            {"All", 0}, {"Active", 1}, {"Gameplay", 2}, {"Speedhack", 3}, {"Bot", 4}, {"Cosmetic", 5}
        };
        float cx = S(12.0f);
        for (auto const& f : filters) {
            auto* lbl = mkLabel(f.label, 11.0f, kDim, Weight::Medium);
            float chipW = labelW(lbl) + S(20.0f);
            if (cx + chipW > sheetW - S(8.0f)) break;
            bool active = m_filter == f.value;
            auto* bg = rounded(chipW, S(28.0f), S(14.0f),
                               active ? blend(kCard, accentCol(), 0.18f) : kCard, 255,
                               active ? accentCol() : kBorder, 1.0f, 255);
            bg->setPosition({cx, (chipsH - S(28.0f)) * 0.5f});
            lbl->setPosition({S(10.0f), S(14.0f)});
            lbl->setColor(active ? accentCol() : kDim);
            bg->addChild(lbl, 2);
            chips->addChild(bg, 1);

            int value = f.value;
            auto* hit = cocos2d::CCNode::create();
            hit->setContentSize({chipW, S(28.0f)});
            // Reopening the sheet from inside the chip's own callback deleted the
            // chip (and this function's state) mid-dispatch. The rebuild is queued
            // for the next frame instead.
            auto* item = menuItem(hit, [this, value] {
                m_filter = value;
                this->scheduleSheet(1);
            });
            if (!item) continue;
            item->setPosition({cx + chipW * 0.5f, chipsH * 0.5f});
            chips->addChild(item, 2);
            cx += chipW + S(6.0f);
        }

        // Results
        float bodyH = topY - barH - chipsH;
        auto* scroll = ScrollLayer::create({sheetW, bodyH});
        scroll->setAnchorPoint({0.0f, 0.0f});
        scroll->setPosition({0.0f, 0.0f});
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(S(8.0f));
        sheet->addChild(scroll, 2);
        m_searchScroll = geode::WeakRef<ScrollLayer>(scroll);
        fillSearch(scroll->m_contentLayer, bodyW);
        scroll->scrollToTop();
    } else {
        char const* title = kind == 2 ? "Quick Theme" : kind == 3 ? "Profiles" : "Active Modules";
        auto* header = sheetHeader(sheetW, title, [this] { this->closeSheet(true); });
        header->setPosition({0.0f, sheetH - S(46.0f)});
        sheet->addChild(header, 3);

        float bodyH = sheetH - S(46.0f);
        auto* scroll = ScrollLayer::create({sheetW, bodyH});
        scroll->setAnchorPoint({0.0f, 0.0f});
        scroll->setPosition({0.0f, 0.0f});
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(S(10.0f));
        sheet->addChild(scroll, 2);

        auto* body = scroll->m_contentLayer;
        if (kind == 2) fillTheme(body, bodyW);
        else if (kind == 3) fillProfiles(body, bodyW);
        else fillActive(body, bodyW);
        scroll->scrollToTop();
    }

    raiseSheetInput(sheet);
}

void MobileShell::closeSheet(bool animated) {
    if (!m_sheetHost) {
        m_sheetKind = 0;
        return;
    }
    if (auto input = m_searchInput.lock()) {
        input->unfocus();
        input->setCallback(nullptr);
        input->setEnterCallback(nullptr);
    }
    m_searchInput = {};
    m_searchScroll = {};
    m_sheetKind = 0;

    auto* host = m_sheetHost;
    auto* panel = m_sheetPanel;
    m_sheetHost = nullptr;
    m_sheetPanel = nullptr;
    if (!animated) {
        host->removeFromParent();
        return;
    }
    // Slide the sheet back out to the right, then drop the whole overlay.
    if (panel) {
        panel->stopAllActions();
        panel->runAction(cocos2d::CCEaseIn::create(
            cocos2d::CCMoveTo::create(0.18f * animScale(),
                {panel->getPositionX() + panel->getContentSize().width + S(20.0f),
                 panel->getPositionY()}), 1.5f));
    }
    host->runAction(cocos2d::CCSequence::create(
        cocos2d::CCDelayTime::create(0.14f * animScale()),
        cocos2d::CCFadeTo::create(0.06f * animScale(), 0),
        cocos2d::CCRemoveSelf::create(),
        nullptr));
}

void MobileShell::fillSearch(cocos2d::CCNode* body, float w) {
    if (!body) return;
    body->removeAllChildren();

    float pad = S(10.0f);
    float topPad = S(6.0f);
    auto* stack = TopStack::create(w, pad);
    float y = 0.0f;
    float rowW = w - pad * 2.0f;
    float rowH = S(46.0f);

    int shown = 0;
    for (auto const& entry : catalog()) {
        if (m_filter == 1 && !Config::get().getBool(entry.key, false)) continue;
        if (m_filter >= 2) {
            int tab = m_filter - 1;
            if (entry.tab != tab) continue;
        }
        std::string hay = fmt::format("{} {} {}", entry.label, entry.desc, entry.key);
        if (!matches(m_query, hay)) continue;

        auto* row = cocos2d::CCNode::create();
        row->setAnchorPoint({0.0f, 0.0f});
        row->setContentSize({rowW, rowH});

        auto* bg = rounded(rowW, rowH, S(9.0f), {255, 255, 255}, 0, {255, 255, 255}, 0.0f, 0);
        bg->setPosition({0.0f, 0.0f});
        row->addChild(bg, 0);

        auto* name = mkLabel(entry.label, 12.5f, kText, Weight::Medium, rowW - S(70.0f));
        name->setPosition({S(10.0f), rowH - S(16.0f)});
        row->addChild(name, 2);

        float pillW = S(42.0f);
        auto* tabPill = rounded(pillW, S(15.0f), S(4.0f), accentCol(), 32, accentCol(), 96, 1.0f);
        tabPill->setPosition({S(10.0f) + labelW(name) + S(6.0f), rowH - S(23.0f)});
        row->addChild(tabPill, 1);
        auto const& defs = sections();
        std::string tabName = defs[std::clamp(entry.tab, 0, static_cast<int>(defs.size()) - 1)].label;
        auto* tabLbl = mkLabel(tabName, 9.0f, accentCol(), Weight::Bold);
        tabLbl->setAnchorPoint({0.5f, 0.5f});
        tabLbl->setPosition({S(10.0f) + labelW(name) + S(6.0f) + pillW * 0.5f, rowH - S(16.0f)});
        row->addChild(tabLbl, 2);

        auto* desc = mkLabel(entry.desc, 10.5f, kDim, Weight::Regular, rowW - S(70.0f));
        desc->setPosition({S(10.0f), S(13.0f)});
        row->addChild(desc, 2);

        auto* sw = ShellSwitch::create();
        if (sw) {
            sw->setPosition({rowW - S(55.0f), (rowH - S(25.0f)) * 0.5f});
            sw->setOn(Config::get().getBool(entry.key, false), false);
            row->addChild(sw, 2);
        }

        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({rowW, rowH});

        std::string key = entry.key;
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({rowW - S(60.0f), rowH});
        int tab = entry.tab;
        auto* item = menuItem(hit, [this, key, tab] {
            this->closeSheet(true);
            this->selectTab(tab, true, key);
        });
        if (!item) continue;
        item->setPosition({(rowW - S(60.0f)) * 0.5f, rowH * 0.5f});
        menu->addChild(item, 1);

        if (sw) {
            auto* swHit = cocos2d::CCNode::create();
            swHit->setContentSize({S(50.0f), rowH});
            auto* swItem = menuItem(swHit, [this, key, sw] {
                bool nv = !Config::get().getBool(key, false);
                applyBool(key, nv);
                if (sw) sw->setOn(nv, true);
                this->refreshChipsAndRail();
            });
            if (!swItem) continue;
            swItem->setPosition({rowW - S(30.0f), rowH * 0.5f});
            menu->addChild(swItem, 2);
        }

        row->addChild(menu, 3);
        auto* line = hairline(rowW);
        line->setPosition({0.0f, 0.0f});
        row->addChild(line, 1);

        stack->push(row, topPad + y, rowH);
        y += rowH + S(2.0f);
        ++shown;
    }

    if (shown == 0) {
        auto* emptyRow = cocos2d::CCNode::create();
        emptyRow->setContentSize({rowW, S(52.0f)});
        auto* empty = mkLabel("No modules found", 12.0f, kMuted, Weight::Medium);
        empty->setAnchorPoint({0.5f, 0.5f});
        empty->setPosition({rowW * 0.5f, S(26.0f)});
        emptyRow->addChild(empty, 1);
        stack->push(emptyRow, topPad, S(52.0f));
    }

    float viewH = 0.0f;
    if (auto* scroll = typeinfo_cast<ScrollLayer*>(body->getParent())) {
        viewH = scroll->getContentSize().height;
    }
    // The stack places its rows top-down inside a real content size; pin it to the
    // top of the content layer so the first result starts right under the chips.
    float listH = stack->finish();
    float layerH = std::max(listH + S(14.0f), viewH);
    body->setContentSize({w, layerH});
    stack->setPosition({0.0f, layerH});
    body->addChild(stack, 1);
}

void MobileShell::fillTheme(cocos2d::CCNode* body, float w) {
    if (!body) return;
    struct AccentDef { char const* name; std::array<float, 4> rgb; };
    static AccentDef const accents[] = {
        {"Cyan",    {0.0f, 0.898f, 1.0f, 1.0f}},
        {"Violet",  {0.659f, 0.333f, 0.969f, 1.0f}},
        {"Emerald", {0.0f, 0.902f, 0.463f, 1.0f}},
        {"Amber",   {1.0f, 0.671f, 0.0f, 1.0f}},
        {"Rose",    {1.0f, 0.231f, 0.361f, 1.0f}},
        {"White",   {0.910f, 0.910f, 0.929f, 1.0f}},
    };

    float y = 0.0f;
    float padX = S(12.0f);
    float bw = w - padX * 2.0f;
    auto* stack = TopStack::create(w, padX);

    auto current = Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
    float rowH = S(44.0f);
    auto* swatchRow = cocos2d::CCNode::create();
    swatchRow->setAnchorPoint({0.0f, 0.0f});
    swatchRow->setContentSize({bw, rowH});
    auto* lbl = mkLabel("Accent", 12.0f, kDim, Weight::Medium);
    lbl->setPosition({0.0f, rowH * 0.5f});
    swatchRow->addChild(lbl, 2);

    float box = S(26.0f);
    float gap = S(8.0f);
    float totalW = box * 6.0f + gap * 5.0f;
    float startX = std::max(labelW(lbl) + S(8.0f), bw - totalW);
    auto* swMenu = CCMenu::create();
    swMenu->setAnchorPoint({0.0f, 0.0f});
    swMenu->setContentSize({bw, rowH});
    for (int i = 0; i < 6; ++i) {
        auto rgb = accents[i].rgb;
        bool active = std::abs(current[0] - rgb[0]) < 0.01f &&
                      std::abs(current[1] - rgb[1]) < 0.01f &&
                      std::abs(current[2] - rgb[2]) < 0.01f;
        float cx = startX + static_cast<float>(i) * (box + gap) + box * 0.5f;
        auto* sw = rounded(box, box, S(7.0f), toC3B(rgb), 255,
                           active ? cocos2d::ccColor3B{255, 255, 255} : kBorder, 1.0f, 255);
        sw->setPosition({cx - box * 0.5f, rowH * 0.5f - box * 0.5f});
        swatchRow->addChild(sw, 2);

        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({box, box});
        auto* item = menuItem(hit, [this, rgb] {
            this->applyAccent(rgb);
            toast("Accent updated", axis::hacks::ToastIcon::Success);
        });
        if (!item) continue;
        item->setPosition({cx, rowH * 0.5f});
        swMenu->addChild(item, 1);
    }
    swatchRow->addChild(swMenu, 3);
    stack->push(swatchRow, y, rowH);
    y += rowH + S(6.0f);

    auto addRow = [&](cocos2d::CCNode* node, float h, float gapY) {
        if (!node) return;
        stack->push(node, y, h);
        y += h + gapY;
    };

    addRow(rowSlider(bw, "Animation Speed", "home.anim_speed", 0.25f, 2.0f, 2, "x", 1.0f,
                     nullptr, -1100), S(56.0f), S(6.0f));
    addRow(rowSlider(bw, "Panel Opacity", "interface.panel_opacity", 0.72f, 1.0f, 2, "", 0.98f,
        [this](float) {
            if (m_panelBg) {
                drawRoundRect(m_panelBg, m_panelW, m_panelH, S(16.0f), kPanel, panelAlpha(), kBorder, 255, 1.0f);
            }
        }, -1100), S(56.0f), S(6.0f));
    addRow(rowSlider(bw, "FAB Size", "home.floating_button.scale", 0.50f, 1.50f, 2, "x", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }, -1100), S(56.0f), S(6.0f));
    addRow(rowButtons(bw, {{
        "Restore defaults", [] {
            Config::get().setColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
            Config::get().setColor("home.theme.title_accent", {0.0f, 0.898f, 1.0f, 1.0f});
            applyFloat("home.anim_speed", 1.0f);
            applyFloat("interface.panel_opacity", 0.98f);
            applyFloat("home.floating_button.scale", 1.0f);
            applyFloat("home.floating_button.opacity", 1.0f);
            MobileUI::get().refreshFloatingButton();
            toast("Theme restored", axis::hacks::ToastIcon::Success);
            if (auto* shell = s_open) shell->scheduleRebuild();
        }, 0
    }}, S(8.0f)), S(44.0f), S(0.0f));

    float viewH = 0.0f;
    if (auto* scroll = typeinfo_cast<ScrollLayer*>(body->getParent())) {
        viewH = scroll->getContentSize().height;
    }
    float listH = stack->finish();
    float layerH = std::max(listH + S(12.0f), viewH);
    body->setContentSize({w, layerH});
    stack->setPosition({0.0f, layerH});
    body->addChild(stack, 1);
}

void MobileShell::fillProfiles(cocos2d::CCNode* body, float w) {
    if (!body) return;
    struct ProfileDef { char const* name; char const* desc; };
    static ProfileDef const profiles[] = {
        {"Legit / Safe",   "No cheats - Safe Mode, CBS, StartPos"},
        {"Practice",       "Hitbox on Death, Practice Music, 0.75x"},
        {"Bot / Showcase", "Playback, Block Inputs, Solid Wave"},
        {"Creator",        "Copy Hack, Object Bypass, Smooth Trail"},
    };

    float y = 0.0f;
    float padX = S(12.0f);
    float bw = w - padX * 2.0f;
    auto* stack = TopStack::create(w, padX);
    float rowH = S(48.0f);

    for (int i = 0; i < 4; ++i) {
        auto* row = cocos2d::CCNode::create();
        row->setAnchorPoint({0.0f, 0.0f});
        row->setContentSize({bw, rowH});

        bool active = Config::get().getBool("cheat_safety.safe_mode", false) && i == 0;
        auto* bg = rounded(bw, rowH, S(10.0f),
                           active ? accentCol() : kCard, active ? 28 : 255,
                           active ? accentCol() : kBorder,
                           1.0f, active ? 112 : 255);
        row->addChild(bg, 1);

        auto* name = mkLabel(profiles[i].name, 12.5f, active ? accentCol() : kText, Weight::Bold,
                             bw - S(50.0f));
        name->setPosition({S(11.0f), rowH - S(17.0f)});
        row->addChild(name, 2);

        auto* desc = mkLabel(profiles[i].desc, 10.5f, kDim, Weight::Regular, bw - S(50.0f));
        desc->setPosition({S(11.0f), S(15.0f)});
        row->addChild(desc, 2);

        if (i == 0) {
            if (auto* check = makeIcon("axis_ic_play.png"_spr, 14.0f, accentCol())) {
                check->setPosition({bw - S(22.0f), rowH * 0.5f});
                row->addChild(check, 2);
            }
        }

        // The row used to be handed to CCMenuItemSpriteExtra while the menu that
        // hosted the item was added as a child of that same row: row -> menu ->
        // item -> row. That cycle made visit() recurse until the game froze as
        // soon as the Profiles sheet opened. A transparent hit node has no such
        // problem and keeps the row as a normal, single-parent node.
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({bw, rowH});
        auto* item = menuItem(hit, [this, i] {
            this->applyProfile(i);
        });
        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({bw, rowH});
        if (item) {
            item->setPosition({bw * 0.5f, rowH * 0.5f});
            menu->addChild(item);
        }
        row->addChild(menu, 4);

        stack->push(row, y, rowH);
        y += rowH + S(6.0f);
    }

    auto* note = rowNote(bw, "Profiles apply real module toggles", 22.0f);
    note->setAnchorPoint({0.0f, 0.0f});
    stack->push(note, y, S(22.0f));
    y += S(30.0f);

    float viewH = 0.0f;
    if (auto* scroll = typeinfo_cast<ScrollLayer*>(body->getParent())) {
        viewH = scroll->getContentSize().height;
    }
    float listH = stack->finish();
    float layerH = std::max(listH + S(12.0f), viewH);
    body->setContentSize({w, layerH});
    stack->setPosition({0.0f, layerH});
    body->addChild(stack, 1);
}

void MobileShell::fillActive(cocos2d::CCNode* body, float w) {
    if (!body) return;
    float y = 0.0f;
    float padX = S(12.0f);
    float bw = w - padX * 2.0f;
    auto* stack = TopStack::create(w, padX);

    auto addRow = [&](cocos2d::CCNode* node, float h) {
        if (!node) return;
        stack->push(node, y, h);
        y += h + S(2.0f);
    };

    // Every module that is actually on right now, with a live switch on each row.
    // Turning a row off applies the toggle immediately and rebuilds the sheet on
    // the next frame, so the module really disappears from the list instead of
    // sitting there switched off.
    auto activeRow = [&](std::string const& label, std::string const& key,
                         std::string const& desc) {
        return rowToggle(bw, label, key, desc, false, false, nullptr,
            [key] { return Config::get().getBool(key, false); },
            [this, key](bool on) {
                applyBool(key, on);
                this->refreshChipsAndRail();
                this->scheduleRebuild();
                if (!on) this->scheduleSheet(4);
            });
    };

    int shown = 0;

    // replay.state is an int module, so the boolean catalog below never reports it.
    if (botEnabled()) {
        int mode = botMode();
        addRow(rowToggle(bw, "Macro Playback", "replay.state",
                         mode == 1 ? "Recording inputs" : "Playing back a macro",
                         false, false, nullptr,
                         [] { return botEnabled(); },
                         [this](bool on) {
                             if (!on) {
                                 applyInt("replay.state", 0);
                                 toast("Macro stopped", axis::hacks::ToastIcon::Warning);
                             } else if (Config::get().getString("replay.filename", "").empty()) {
                                 toast("No macro loaded", axis::hacks::ToastIcon::Warning);
                                 return;
                             } else {
                                 applyInt("replay.state", 2);
                                 toast("Macro playback", axis::hacks::ToastIcon::Info);
                             }
                             this->refreshChipsAndRail();
                             this->scheduleRebuild();
                         }), S(44.0f));
        ++shown;
    }

    std::vector<std::string> listed;
    for (auto const& entry : catalog()) {
        if (!Config::get().getBool(entry.key, false)) continue;
        addRow(activeRow(entry.label, entry.key, entry.desc), S(44.0f));
        listed.push_back(entry.key);
        ++shown;
    }

    // Registered modules outside the curated catalog must still be listed and
    // switchable, otherwise Active Modules would silently hide live hacks.
    for (auto const& extra : Config::get().getActiveModuleKeys()) {
        if (std::find(listed.begin(), listed.end(), extra.key) != listed.end()) continue;
        addRow(activeRow(extra.displayName, extra.key, "Active module"), S(44.0f));
        listed.push_back(extra.key);
        ++shown;
    }

    if (shown == 0) {
        auto* clean = rounded(bw, S(44.0f), S(10.0f), kSuccess, 26, kSuccess, 74, 1.0f);
        auto* lbl = mkLabel("No active modifiers - clean session", 11.5f, kSuccess, Weight::Medium,
                            bw - S(16.0f));
        lbl->setAnchorPoint({0.5f, 0.5f});
        lbl->setPosition({bw * 0.5f, S(22.0f)});
        clean->addChild(lbl, 2);
        addRow(clean, S(44.0f));
    }

    auto* offAll = rowButtons(bw, {{
        "Disable All", [] {
            Config::get().disableAllFlaggedCheats();
            Config::get().markDirty();
            Config::get().syncFastCache();
            applyInt("replay.state", 0);
            toast("All modules disabled", axis::hacks::ToastIcon::Success);
            if (auto* shell = s_open) {
                shell->refreshChipsAndRail();
                shell->scheduleRebuild();
                shell->scheduleSheet(4);
            }
        }, 2
    }}, S(10.0f));
    addRow(offAll, S(46.0f));

    float viewH = 0.0f;
    if (auto* scroll = typeinfo_cast<ScrollLayer*>(body->getParent())) {
        viewH = scroll->getContentSize().height;
    }
    float listH = stack->finish();
    float layerH = std::max(listH + S(12.0f), viewH);
    body->setContentSize({w, layerH});
    stack->setPosition({0.0f, layerH});
    body->addChild(stack, 1);
}

// ============================================================================
// Lifecycle
// ============================================================================
void MobileShell::update(float dt) {
    m_teleAccum += dt;
    if (m_teleAccum < 0.40f) return;
    m_teleAccum = 0.0f;
    refreshTelemetry();
    // Only the badge is refreshed on the timer: calling refreshRail here also
    // snapped the selection pill back to its target every 0.4 s, killing the
    // slide animation while it was still running.
    refreshStatusPill();
}

void MobileShell::closeNow() {
    if (m_closing) return;
    m_closing = true;
    closeSheet(false);
    Config::get().flushSave(true);
    if (s_open == this) s_open = nullptr;
    g_syncVisuals = nullptr;
    g_rebuildTab = nullptr;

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
        cocos2d::CCCallFunc::create(this, callfunc_selector(MobileShell::finishCloseAnim)),
        nullptr));
}

void MobileShell::finishCloseAnim() {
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
    g_syncVisuals = nullptr;
    g_rebuildTab = nullptr;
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
        cocos2d::CCPoint fab{};
        float fabSize = 52.0f;
        bool hasFab = getFloatingButtonFrame(fab, fabSize);
        shell->show();
        if (hasFab) {
            cocos2d::CCPoint home = shell->getPosition();
            shell->setPosition(fab);
            shell->setScale(0.18f);
            shell->setOpacity(0);
            shell->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCMoveTo::create(0.28f, home)));
            shell->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCScaleTo::create(0.28f, 1.0f)));
            shell->runAction(cocos2d::CCFadeTo::create(0.20f, 255));
        }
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
#include "../Core/KeybindManager.hpp"

namespace axis::ui {
namespace {

// Small square icon button used inside macro rows.
cocos2d::CCNode* miniButton(std::string const& icon, std::function<void()> cb,
                            cocos2d::ccColor3B tint = kDim) {
    float size = S(30.0f);
    auto* bg = rounded(size, size, S(7.0f), kCard, 255, kBorder, 1.0f, 255);
    if (auto* ic = makeIcon(icon, 13.0f, tint)) {
        ic->setPosition({size * 0.5f, size * 0.5f});
        bg->addChild(ic, 2);
    }
    auto* item = menuItem(bg, cb);
    auto* menu = CCMenu::create();
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({size, size});
    if (item) {
        item->setPosition({size * 0.5f, size * 0.5f});
        menu->addChild(item);
    }
    return menu;
}

// Rounded inset container (prototype .transport-box / .metro-box).
cocos2d::CCDrawNode* insetBox(float w, float h) {
    auto* box = rounded(w, h, S(10.0f), kInset, 255, kBorder, 1.0f, 255);
    return box;
}

} // anonymous namespace

// ============================================================================
// Bot & Macros
// ============================================================================
void MobileShell::buildBot(Grid& grid) {
    auto& cfg = Config::get();
    int mode = botMode();
    std::string filename = cfg.getString("replay.filename", "");
    auto& runtime = axis::hacks::getRuntimeState();
    size_t cursor = runtime.replayPlaybackCursor;
    size_t total = runtime.replayEvents.size();

    std::string statusPill = mode == 2 ? "Playing" : mode == 1 ? "Recording" : "Idle";
    auto* c1 = grid.card("Bot Mode & Transport", statusPill, "axis_ic_bot.png"_spr);

    auto* seg = Segment::create(c1->bodyW(),
        {{"disabled", "Disabled", 0}, {"record", "Record", 1}, {"playback", "Playback", 2}},
        mode == 2 ? "playback" : mode == 1 ? "record" : "disabled",
        [](std::string const& val) {
            int next = val == "record" ? 1 : val == "playback" ? 2 : 0;
            if (next != 0 && Config::get().getBool("cheat_safety.auto_safe_mode", true) &&
                !Config::get().getBool("cheat_safety.safe_mode", false)) {
                applyBool("cheat_safety.safe_mode", true);
            }
            applyInt("replay.state", next);
            toast(next == 1 ? "Bot recording" : next == 2 ? "Bot playback" : "Bot disabled",
                  next == 1 ? axis::hacks::ToastIcon::Warning : axis::hacks::ToastIcon::Info);
            rebuildTab();
        });
    if (seg) c1->add(seg, S(9.0f));

    float boxW = c1->bodyW();
    float boxH = S(96.0f);
    auto* box = insetBox(boxW, boxH);
    if (mode == 2) {
        box->clear();
        drawRoundRect(box, boxW, boxH, S(10.0f), accentCol(), 14, accentCol(), 112, 1.0f);
    } else if (mode == 1) {
        box->clear();
        drawRoundRect(box, boxW, boxH, S(10.0f), kDanger, 16, kDanger, 118, 1.0f);
    }

    auto* name = mkLabel(filename.empty() ? "No active macro" : filename, 11.5f, kText,
                         Weight::Bold, boxW - S(120.0f));
    name->setPosition({S(12.0f), boxH - S(17.0f)});
    box->addChild(name, 2);

    auto* frame = mkLabel(fmt::format("Frame {} / {}", cursor, total), 11.0f,
                          mode == 1 ? kDanger : accentCol(), Weight::Bold);
    frame->setAnchorPoint({1.0f, 0.5f});
    frame->setPosition({boxW - S(12.0f), boxH - S(17.0f)});
    box->addChild(frame, 3);

    float trackW = boxW - S(24.0f);
    auto* track = rounded(trackW, S(6.0f), S(3.0f), {35, 35, 44}, 255, {255, 255, 255}, 0.0f, 0);
    track->setPosition({S(12.0f), boxH - S(34.0f)});
    box->addChild(track, 2);

    float ratio = total > 0 ? std::clamp(static_cast<float>(cursor) / static_cast<float>(total), 0.0f, 1.0f) : 0.0f;
    auto* fill = rounded(std::max(S(2.0f), trackW * ratio), S(6.0f), S(3.0f),
                         mode == 1 ? kDanger : accentCol(), 255,
                         mode == 1 ? kDanger : accentCol(), 0, 0.0f);
    fill->setPosition({S(12.0f), boxH - S(34.0f)});
    box->addChild(fill, 3);

    float btnH = S(36.0f);
    float btnW = (boxW - S(24.0f) - S(12.0f)) / 3.0f;
    auto* btns = CCMenu::create();
    btns->setAnchorPoint({0.0f, 0.0f});
    btns->setContentSize({boxW, btnH});
    btns->setPosition({0.0f, S(10.0f)});
    box->addChild(btns, 3);

    auto addTransport = [&](int index, std::string const& label, std::string const& icon,
                            int kind, std::function<void()> cb) {
        float x = S(12.0f) + static_cast<float>(index) * (btnW + S(6.0f));
        auto* bg = rounded(btnW, btnH, S(8.0f),
                           kind == 1 ? accentCol() : (kind == 2 ? kDanger : kHover),
                           kind == 0 ? 255 : 34,
                           kind == 1 ? accentCol() : (kind == 2 ? kDanger : kBorder),
                           1.0f, kind == 0 ? 255 : 120);
        auto* lbl = mkLabel(label, 11.5f,
                            kind == 1 ? accentCol() : (kind == 2 ? kDanger : kText),
                            Weight::Medium, btnW - S(24.0f));
        float textW = labelW(lbl);
        float startX = (btnW - textW - S(15.0f)) * 0.5f;
        if (auto* ic = makeIcon(icon, 12.0f, kind == 1 ? accentCol() : (kind == 2 ? kDanger : kText))) {
            ic->setPosition({startX, btnH * 0.5f});
            bg->addChild(ic, 2);
        }
        lbl->setPosition({startX + S(15.0f), btnH * 0.5f});
        bg->addChild(lbl, 2);
        auto* item = menuItem(bg, cb);
        if (item) item->setPosition({x + btnW * 0.5f, btnH * 0.5f});
        btns->addChild(item, 1);
    };

    addTransport(0, mode == 2 ? "Pause" : "Play", mode == 2 ? "axis_ic_play.png"_spr : "axis_ic_play.png"_spr,
                 1, [mode] {
        applyInt("replay.state", mode == 2 ? 0 : 2);
        toast(mode == 2 ? "Playback stopped" : "Playback started",
              mode == 2 ? axis::hacks::ToastIcon::Info : axis::hacks::ToastIcon::Success);
        rebuildTab();
    });
    addTransport(1, "Stop", "axis_ic_square.png"_spr, 2, [] {
        applyInt("replay.state", 0);
        axis::hacks::getRuntimeState().replayPlaybackCursor = 0;
        toast("Bot stopped", axis::hacks::ToastIcon::Warning);
        rebuildTab();
    });
    addTransport(2, "Restart", "axis_ic_chevron_right.png"_spr, 0, [] {
        axis::hacks::getRuntimeState().replayPlaybackCursor = 0;
        applyInt("replay.state", 2);
        toast("Macro restarted from frame 0", axis::hacks::ToastIcon::Info);
        rebuildTab();
    });

    c1->add(box, S(9.0f));
    grid.place(c1);

    // ---- Macro Library -----------------------------------------------------
    auto files = axis::hacks::listReplays();
    std::string countPill = fmt::format("{} macro{}", files.size(), files.size() == 1 ? "" : "s");
    auto* c2 = grid.card("Macro Library", countPill, "axis_ic_folder_open.png"_spr);

    if (files.empty()) {
        c2->add(rowNote(c2->bodyW(), "No saved macros", 22.0f));
    } else {
        int shown = 0;
        for (auto const& file : files) {
            if (shown >= 5) break;
            float rowW = c2->bodyW();
            float rowH = S(46.0f);
            bool selected = file == filename;

            auto* row = cocos2d::CCNode::create();
            row->setAnchorPoint({0.0f, 0.0f});
            row->setContentSize({rowW, rowH});

            auto* bg = rounded(rowW, rowH - S(4.0f), S(9.0f),
                               selected ? blend(kCard, accentCol(), 0.09f) : cocos2d::ccColor3B{18, 18, 23},
                               255, selected ? accentCol() : kBorder,
                               1.0f, selected ? 108 : 255);
            bg->setPosition({0.0f, S(2.0f)});
            row->addChild(bg, 1);

            auto* name = mkLabel(file, 11.5f, selected ? accentCol() : kText, Weight::Bold,
                                 rowW - S(86.0f));
            name->setPosition({S(9.0f), rowH - S(17.0f)});
            row->addChild(name, 2);

            auto* sub = mkLabel(selected ? "Loaded  |  GDR" : "Saved macro", 9.5f, kDim, Weight::Regular,
                                rowW - S(86.0f));
            sub->setPosition({S(9.0f), S(13.0f)});
            row->addChild(sub, 2);

            std::string key = file;
            auto* play = miniButton("axis_ic_play.png"_spr, [key] {
                if (axis::hacks::loadReplay(key)) {
                    Config::get().setString("replay.filename", key);
                    Config::get().markDirty();
                    toast(fmt::format("Loaded: {}", key), axis::hacks::ToastIcon::Success);
                }
                rebuildTab();
            }, accentCol());
            play->setPosition({rowW - S(66.0f), S(10.0f)});
            row->addChild(play, 3);

            auto* trash = miniButton("axis_ic_trash_2.png"_spr, [key] {
                Config::get().setString("replay.filename", key);
                axis::hacks::deleteCurrentReplay();
                toast(fmt::format("Removed: {}", key), axis::hacks::ToastIcon::Warning);
                rebuildTab();
            }, kDanger);
            trash->setPosition({rowW - S(34.0f), S(10.0f)});
            row->addChild(trash, 3);

            c2->add(row, S(2.0f));
            ++shown;
        }
    }

    c2->add(rowButtons(c2->bodyW(), {{
        "New Macro", [] {
            auto list = axis::hacks::listReplays();
            int n = static_cast<int>(list.size()) + 1;
            std::string name = fmt::format("MobileRun_{}.gdr", n);
            while (std::find(list.begin(), list.end(), name) != list.end()) {
                ++n;
                name = fmt::format("MobileRun_{}.gdr", n);
            }
            Config::get().setString("replay.filename", name);
            applyInt("replay.state", 1);
            toast(fmt::format("Recording: {}", name), axis::hacks::ToastIcon::Success);
            rebuildTab();
        }, 1, "axis_ic_play.png"_spr
    }}, S(4.0f)), S(4.0f));
    grid.place(c2);

    // ---- Accuracy & Replay -------------------------------------------------
    auto* c3 = Card::create(grid.fullW(), "Accuracy & Replay", "Sync", "axis_ic_shield.png"_spr);
    c3->add(rowToggle(c3->bodyW(), "Block Inputs", "replay.block_inputs",
                      "Ignore input while the macro plays back"));
    c3->add(rowToggle(c3->bodyW(), "Allow Randomness", "replay.allow_randomness",
                      "Keep physics variance between attempts"));
    c3->add(rowToggle(c3->bodyW(), "Auto-Save Macro", "replay.auto_save",
                      "Save the macro when recording ends"));
    c3->add(rowToggle(c3->bodyW(), "Lock Physics Delta", "display.lock_delta",
                      "Stable physics delta for accurate replay"));
    grid.place(c3, true);
}

// ============================================================================
// Cosmetic
// ============================================================================
void MobileShell::buildCosmetic(Grid& grid) {
    auto* c1 = grid.card("World & Clarity", "Visuals", "axis_ic_palette.png"_spr);
    c1->add(rowToggle(c1->bodyW(), "Layout Mode", "level.show_layout", "Hides decorations for clean play"));
    c1->add(rowToggle(c1->bodyW(), "Hide Particles", "cosmetic.no_particles", "Removes particles for stable FPS"));
    c1->add(rowToggle(c1->bodyW(), "No Pulse", "cosmetic.no_pulse", "Disables audio pulsing on objects"));
    c1->add(rowToggle(c1->bodyW(), "No Glow", "cosmetic.no_glow", "Removes object glow"));
    c1->add(rowToggle(c1->bodyW(), "No Shaders", "cosmetic.no_shaders", "Disables shaders"));
    c1->add(rowToggle(c1->bodyW(), "No Camera Zoom", "cosmetic.no_camera_zoom", "Keeps the camera steady"));
    grid.place(c1);

    auto* c2 = grid.card("Player & Trail", "Style", "axis_ic_eye.png"_spr);
    c2->add(rowToggle(c2->bodyW(), "Solid Wave Trail", "cosmetic.solid_wave_trail", "Solid trail without blending"));
    c2->add(rowToggle(c2->bodyW(), "No Wave Trail", "cosmetic.no_wave_trail", "Removes the wave trail"));
    c2->add(rowToggle(c2->bodyW(), "Trail Always On", "cosmetic.trail_always_on", "Keeps the trail visible"));
    c2->add(rowToggle(c2->bodyW(), "Hide Player", "cosmetic.hide_player", "Invisible player"));
    c2->add(rowToggle(c2->bodyW(), "Accurate Percentage", "cosmetic.accurate_percentage",
                      "More decimals on the percentage"));
    grid.place(c2);
}

// ============================================================================
// Creator
// ============================================================================
void MobileShell::buildCreator(Grid& grid) {
    auto* c1 = grid.card("Editor Bypasses", "Unlocks", "axis_ic_hammer.png"_spr);
    c1->add(rowToggle(c1->bodyW(), "Copy Hack", "creator.copy_hack", "Copy online levels without a password"));
    c1->add(rowToggle(c1->bodyW(), "Verify Bypass", "creator.verify_hack", "Publish levels without verifying", true));
    c1->add(rowToggle(c1->bodyW(), "Level Edit", "creator.level_edit", "Edit online levels"));
    c1->add(rowToggle(c1->bodyW(), "Custom Object Bypass", "creator.custom_object_bypass",
                      "No limit on custom objects"));
    grid.place(c1);

    auto* c2 = grid.card("Editor Workspace", "Tools", "axis_ic_layout_grid.png"_spr);
    c2->add(rowToggle(c2->bodyW(), "Smooth Editor Trail", "creator.smooth_editor_trail",
                      "Smooth trail in editor playtest"));
    c2->add(rowToggle(c2->bodyW(), "Free Scroll", "creator.free_scroll", "Scroll past the canvas edges"));
    c2->add(rowToggle(c2->bodyW(), "Hide Editor Grid", "creator.hide_grid", "Hides the editor grid"));
    grid.place(c2);
}

// ============================================================================
// Bypass
// ============================================================================
void MobileShell::buildBypass(Grid& grid) {
    auto* c1 = grid.card("Client Unlocks", "Content", "axis_ic_lock_open.png"_spr);
    c1->add(rowToggle(c1->bodyW(), "Unlock All Icons", "bypass.unlock_icons", "Icons, trails and colours"));
    c1->add(rowToggle(c1->bodyW(), "Unlock All Levels", "bypass.main_levels", "Official levels unlocked"));
    c1->add(rowToggle(c1->bodyW(), "Slider Limit Bypass", "bypass.slider_limit", "Values past the normal scale"));
    grid.place(c1);

    auto* c2 = grid.card("Limits & Protection", "Limits", "axis_ic_shield.png"_spr);
    c2->add(rowToggle(c2->bodyW(), "Character Filter Bypass", "bypass.text_length", "Special characters in texts"));
    c2->add(rowToggle(c2->bodyW(), "Anticheat Bypass", "bypass.anti_kick", "Prevents automatic kicks", true));
    c2->add(rowToggle(c2->bodyW(), "Practice Music Hack", "level.practice_music", "Original music in Practice"));
    grid.place(c2);
}

// ============================================================================
// Interface
// ============================================================================
void MobileShell::applyAccent(std::array<float, 4> const& rgb) {
    auto& cfg = Config::get();
    cfg.setColor("home.theme.accent", rgb);
    cfg.setColor("home.theme.title_accent", rgb);
    cfg.markDirty();
    MobileUI::get().refreshFloatingButton();
    refreshRail(false);
    scheduleRebuild();
}

void MobileShell::buildInterface(Grid& grid) {
    struct AccentDef { char const* name; std::array<float, 4> rgb; };
    static AccentDef const accents[] = {
        {"Cyan",    {0.0f, 0.898f, 1.0f, 1.0f}},
        {"Violet",  {0.659f, 0.333f, 0.969f, 1.0f}},
        {"Emerald", {0.0f, 0.902f, 0.463f, 1.0f}},
        {"Amber",   {1.0f, 0.671f, 0.0f, 1.0f}},
        {"Rose",    {1.0f, 0.231f, 0.361f, 1.0f}},
        {"White",   {0.910f, 0.910f, 0.929f, 1.0f}},
    };

    auto* c1 = grid.card("Theme & Appearance", "Live", "axis_ic_settings.png"_spr);

    // Accent swatches (inside the card, aligned to the header line)
    float swatchW = c1->bodyW();
    float swatchH = S(40.0f);
    auto* swatchRow = cocos2d::CCNode::create();
    swatchRow->setAnchorPoint({0.0f, 0.0f});
    swatchRow->setContentSize({swatchW, swatchH});

    auto* label = mkLabel("Accent", 12.0f, kDim, Weight::Medium);
    label->setPosition({0.0f, swatchH * 0.5f});
    swatchRow->addChild(label, 2);

    float box = S(26.0f);
    float gap = S(8.0f);
    float totalW = box * 6.0f + gap * 5.0f;
    float startX = std::max(labelW(label) + S(8.0f), swatchW - totalW);
    auto current = Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
    auto* swMenu = CCMenu::create();
    swMenu->setAnchorPoint({0.0f, 0.0f});
    swMenu->setContentSize({swatchW, swatchH});
    for (int i = 0; i < 6; ++i) {
        auto rgb = accents[i].rgb;
        bool active = std::abs(current[0] - rgb[0]) < 0.01f &&
                      std::abs(current[1] - rgb[1]) < 0.01f &&
                      std::abs(current[2] - rgb[2]) < 0.01f;
        float cx = startX + static_cast<float>(i) * (box + gap) + box * 0.5f;
        // Painted as a plain child with an invisible hit node on top: hosting the
        // swatch inside the menu item left the whole row blank.
        auto* sw = rounded(box, box, S(7.0f), toC3B(rgb), 255,
                           active ? cocos2d::ccColor3B{255, 255, 255} : kBorder, 1.0f, 255);
        sw->setPosition({cx - box * 0.5f, swatchH * 0.5f - box * 0.5f});
        swatchRow->addChild(sw, 2);

        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({box, box});
        auto* item = menuItem(hit, [this, rgb] {
            this->applyAccent(rgb);
            toast("Accent updated", axis::hacks::ToastIcon::Success);
        });
        if (!item) continue;
        item->setPosition({cx, swatchH * 0.5f});
        swMenu->addChild(item, 1);
    }
    swatchRow->addChild(swMenu, 3);
    c1->add(swatchRow, S(2.0f));

    c1->add(rowSlider(c1->bodyW(), "Panel Opacity", "interface.panel_opacity", 0.72f, 1.0f, 2, "", 0.98f,
        [this](float) {
            if (m_panelBg) {
                drawRoundRect(m_panelBg, m_panelW, m_panelH, S(16.0f), kPanel, panelAlpha(), kBorder, 255, 1.0f);
            }
        }));
    c1->add(rowSlider(c1->bodyW(), "Animation Speed", "home.anim_speed", 0.25f, 2.0f, 2, "x", 1.0f));
    c1->add(rowButtons(c1->bodyW(), {{
        "Replay tab animation", [this] { this->scheduleRebuild(); }, 1, "axis_ic_play.png"_spr
    }}, S(2.0f)));
    grid.place(c1);

    auto* c2 = grid.card("Floating Button (FAB)", "Android", "axis_ic_gamepad_2.png"_spr);
    c2->add(rowSlider(c2->bodyW(), "FAB Size", "home.floating_button.scale", 0.50f, 1.50f, 2, "x", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }));
    c2->add(rowSlider(c2->bodyW(), "Idle Opacity", "home.floating_button.opacity", 0.25f, 1.0f, 2, "", 1.0f,
        [](float) { MobileUI::get().refreshFloatingButton(); }));
    c2->add(rowToggle(c2->bodyW(), "Snap to Edge", "home.floating_button.snap_to_edge",
                      "Magnetic left/right edge snapping"));
    c2->add(rowToggle(c2->bodyW(), "Lock FAB Position", "home.floating_button.locked",
                      "Prevents accidental dragging"));
    c2->add(rowToggle(c2->bodyW(), "Show Safe-Area Frame", "home.floating_button.safe_area",
                      "Shows the Android 20:9 guide"));
    grid.place(c2);
}

// ============================================================================
// Touch & Controls
// ============================================================================
void MobileShell::buildTouch(Grid& grid) {
    auto* c1 = grid.card("On-Screen Touch Widgets", "Overlay", "axis_ic_gamepad_2.png"_spr);
    c1->add(rowToggle(c1->bodyW(), "Floating StartPos Arrows (< >)", "level.startpos_switcher.classic_ui",
                      "Cycle StartPos with an on-screen tap"));
    c1->add(rowToggle(c1->bodyW(), "Floating Frame Stepper", "level.frame_stepper",
                      "Advance +1 frame from the floating button"));
    c1->add(rowSlider(c1->bodyW(), "Widget Opacity", "status.opacity", 0.30f, 1.00f, 2, "", 0.88f));
    c1->add(rowButtons(c1->bodyW(), {{
        "Close menu and test widgets", [this] { this->closeNow(); }, 1, "axis_ic_eye.png"_spr
    }}, S(2.0f)));
    grid.place(c1);

    auto* c2 = grid.card("External Keyboard / Controller", "BT / USB", "axis_ic_gamepad_2.png"_spr);
    auto& binds = axis::core::KeybindManager::get().getAllKeybinds();
    int shown = 0;
    for (auto const& entry : binds) {
        if (shown >= 7) break;
        c2->add(rowBind(c2->bodyW(), entry.second.displayName,
                        axis::core::KeybindManager::keyToString(entry.second.key)));
        ++shown;
    }
    if (shown == 0) {
        static char const* fallback[] = {
            "Toggle Menu", "Noclip", "Speedhack", "Show Hitboxes", "Frame Step +1", "Bot Play/Stop"
        };
        for (auto const* label : fallback) {
            c2->add(rowBind(c2->bodyW(), label, ""));
        }
    }
    grid.place(c2);
}

} // namespace axis::ui
