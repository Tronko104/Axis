// ============================================================================
// Axis Mobile v1.3 — Android Landscape Shell (1:1 Prototype Port)
// ----------------------------------------------------------------------------
// Faithfully implements docs/ui/axis-mobile-prototype.html in native Cocos2d-x
// inside 840 x 430 design units scaled uniformly to fit any screen density:
//
//   scale = clamp(min(winW / 840, winH / 430), 0.30, 4.0)
//
// Features:
//   - Translucent tap-outside scrim + rounded 808 x 410 bordered overlay
//   - Slim 72px left navigation rail (brand tile, gliding active indicator,
//     9 sections with Bot live dot, bottom compact status badge)
//   - Compact 46px topbar (title/subtitle, search pill, Theme/Profiles/Close)
//   - 2-column adaptive card grid (with full-width span-2 cards), swipeable
//     7-chip Quick Access bar, MOD tags, rotating gear accordions, spring
//     switches, touch sliders with drag-only value bubbles & double-tap reset,
//     live animated Speedhack metronome, and live Bot transport + macro library
//   - Compact 28px bottom telemetry bar (Live/Safe/Mod, FPS, CPS, Best %)
//   - Directional slide-over sheets (Top Search with filter chips, Right Theme,
//     Right Profiles with custom profiles, Left Active Modules)
//   - Top-center floating toasts & spring morph open/close animation
// ============================================================================

#include "MobileShell.hpp"
#include "ScrollFling.hpp"
#include "MobileUI.hpp"
#include "MobileShellModel.hpp"
#include "AssetDensity.hpp"
#include "RoundedGeometry.hpp"
#include "TouchModel.hpp"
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
#include <sstream>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace {
// Seconds from a monotonic clock, used by the swipe strips to turn the last few
// frames of a drag into a release velocity. ccTime is not available outside a
// scheduled selector, and a wall clock can jump.
inline double axisNowSeconds() {
    return std::chrono::duration<double>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
} // namespace

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;

namespace axis::ui {

namespace {

// ============================================================================
// Design Tokens (1:1 match with Axis_Mobile_UI_Prototype.html CSS variables)
// ============================================================================
constexpr float kDesignW  = 840.0f;
constexpr float kDesignH  = 430.0f;
constexpr float kInsetX   = 16.0f;
constexpr float kInsetY   = 10.0f;
constexpr float kWinW     = kDesignW - kInsetX * 2.0f; // 808
constexpr float kWinH     = kDesignH - kInsetY * 2.0f; // 410

constexpr float kRailW    = 72.0f;
constexpr float kTopH     = 46.0f;
constexpr float kTeleH    = 28.0f;
constexpr float kPadX     = 14.0f;
constexpr float kPadTop   = 12.0f;
constexpr float kPadBot   = 18.0f;
constexpr float kGap      = 11.0f;
constexpr float kCardPadX = 13.0f;
constexpr float kCardPadY = 12.0f;
constexpr float kRowMinH  = 44.0f;
constexpr float kSwW      = 44.0f;
constexpr float kSwH      = 25.0f;

// Prototype exact hex palette
constexpr cocos2d::ccColor3B kStageBg    {5, 5, 6};      // #050506
constexpr cocos2d::ccColor3B kBg         {10, 10, 12};   // #0a0a0c
constexpr cocos2d::ccColor3B kBgElevated {18, 18, 21};   // #121215
constexpr cocos2d::ccColor3B kBgTopbar   {15, 15, 19};   // #0f0f13
constexpr cocos2d::ccColor3B kBgCard     {24, 24, 28};   // #18181c
constexpr cocos2d::ccColor3B kBgHover    {32, 32, 39};   // #202027
constexpr cocos2d::ccColor3B kBgDeep     {17, 17, 22};   // #111116
constexpr cocos2d::ccColor3B kBgDrawer   {18, 18, 23};   // #121217
constexpr cocos2d::ccColor3B kBgSheet    {19, 19, 25};   // #131319
constexpr cocos2d::ccColor3B kBgLogoTile {13, 13, 17};   // #0d0d11
constexpr cocos2d::ccColor3B kBgToast    {22, 22, 30};   // #16161e
constexpr cocos2d::ccColor3B kBorder     {42, 42, 48};   // #2a2a30
constexpr cocos2d::ccColor3B kBorderHi   {50, 50, 64};   // #323240
constexpr cocos2d::ccColor3B kBorderSub  {35, 35, 42};   // subtle divider
constexpr cocos2d::ccColor3B kTrackOff   {43, 43, 52};   // #2b2b34
constexpr cocos2d::ccColor3B kSliderTrk  {39, 39, 49};   // #272731
constexpr cocos2d::ccColor3B kText       {232, 232, 237}; // #e8e8ed
constexpr cocos2d::ccColor3B kTextDim    {139, 139, 150}; // #8b8b96
constexpr cocos2d::ccColor3B kTextMuted  {93, 93, 105};   // #5d5d69
constexpr cocos2d::ccColor3B kSuccess    {0, 230, 118};   // #00e676
constexpr cocos2d::ccColor3B kDanger     {255, 59, 92};   // #ff3b5c
constexpr cocos2d::ccColor3B kWarning    {255, 171, 0};   // #ffab00

// ============================================================================
// Live Theme Getters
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

float panelOpacityF() {
    return std::clamp(Config::get().getFloat("home.theme.panel_opacity", 0.98f), 0.72f, 1.0f);
}

GLubyte panelAlpha() {
    return static_cast<GLubyte>(std::lround(panelOpacityF() * 255.0f));
}

float cornerRadius() {
    return static_cast<float>(std::clamp(Config::get().getInt("home.theme.corner_radius", 12), 4, 20));
}

float cornerRadiusSm() {
    return std::max(5.0f, std::round(cornerRadius() * 0.68f));
}

float cornerRadiusWin() {
    return std::max(8.0f, cornerRadius() + 4.0f);
}

// Config stores ms (250ms = 1.00x). Prototype animSpeed is 0.25x..2.00x where
// animMult = 1.0 / animSpeed = ms / 250.0.
float animMult() {
    int ms = std::clamp(Config::get().getInt("home.anim_speed", 250), 100, 1200);
    return static_cast<float>(ms) / 250.0f;
}

float animSpeedX() {
    return std::clamp(250.0f / static_cast<float>(std::clamp(Config::get().getInt("home.anim_speed", 250), 100, 1200)), 0.25f, 2.0f);
}

// A row rebuild replaces the switch that is still sliding, so a refresh that follows a
// toggle waits for the knob to settle. One pending rebuild per surface, restarted by
// each new change so the last tap always animates.
constexpr int kSwitchRebuildPageTag = 0x4B31;
constexpr int kSwitchRebuildSheetTag = 0x4B32;
constexpr float kSwitchSettleSeconds = 0.34f;

void setAnimSpeedX(float speedX) {
    float s = std::clamp(speedX, 0.25f, 2.0f);
    int ms = std::clamp(static_cast<int>(std::lround(250.0f / s)), 125, 1000);
    auto& cfg = Config::get();
    cfg.setInt("home.anim_speed", ms);
    cfg.markDirty();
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

// CCDrawNode blends with the engine defaults (CC_BLEND_SRC = GL_ONE,
// CC_BLEND_DST = GL_ONE_MINUS_SRC_ALPHA), i.e. it expects *premultiplied* vertex
// colours. A plain c4f(col, 30) keeps the RGB at full intensity and only attenuates
// the destination, so the switch's 12% white rim drew as a solid white ring (the
// prototype's `.switch` border is rgba(255,255,255,0.06)). The feathered layers
// below need alpha to mean coverage, so they premultiply first.
cocos2d::ccColor4F c4fPremult(cocos2d::ccColor3B col, GLubyte alpha = 255) {
    float const a = static_cast<float>(alpha) / 255.0f;
    return {
        static_cast<float>(col.r) / 255.0f * a,
        static_cast<float>(col.g) / 255.0f * a,
        static_cast<float>(col.b) / 255.0f * a,
        a
    };
}

// ============================================================================
// Bitmap Font Engine (Inter & JetBrains Mono, density-independent pixel sizing)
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
float g_fontUnitPx[6] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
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
        if (!found) g_fontPath[i] = std::string(GEODE_MOD_ID "/") + file;
    }
}

CCLabelBMFont* fontLabel(std::string const& text, FontId f) {
    initFonts();
    int idx = static_cast<int>(f);
    if (!g_fontFallback[idx]) {
        if (auto* out = CCLabelBMFont::create(text.c_str(), g_fontPath[idx].c_str())) {
            bool blank = !text.empty() && out->getContentSize().width < 0.5f;
            if (!blank) {
                if (g_fontUnitPx[idx] <= 0.1f) {
                    float h = out->getContentSize().height;
                    if (h > 1.0f) {
                        // Inter/JBMono .fnt uses size=48, lineHeight=59; Cocos divides
                        // pixel metrics by CC_CONTENT_SCALE_FACTOR(), so measuring the
                        // actual rendered height guarantees identical design px on Low/Med/High.
                        g_fontUnitPx[idx] = h * (48.0f / 59.0f);
                    }
                }
                return out;
            }
            out->removeFromParent();
        }
        g_fontFallback[idx] = true;
    }
    char const* fallback = (f >= FMono) ? "chatFont.fnt" : "bigFont.fnt";
    auto* out = CCLabelBMFont::create(text.c_str(), fallback);
    if (out && g_fontUnitPx[idx] <= 0.1f) {
        float h = out->getContentSize().height;
        g_fontUnitPx[idx] = (h > 1.0f) ? (h * 0.88f) : 32.0f;
    }
    return out;
}

float fontScaleFor(FontId f, float px) {
    int idx = static_cast<int>(f);
    if (g_fontUnitPx[idx] <= 0.1f) {
        (void)fontLabel("Ag", f);
    }
    float denom = g_fontUnitPx[idx] > 0.1f ? g_fontUnitPx[idx] : 48.0f;
    return px / denom;
}

CCLabelBMFont* lbl(std::string const& text, FontId f, float px, cocos2d::ccColor3B col,
                   float maxW = 0.0f) {
    auto* label = fontLabel(text, f);
    if (!label) return nullptr;
    float sc = fontScaleFor(f, px);
    label->setScale(sc);
    label->setColor(col);
    if (maxW > 1.0f) {
        float w = label->getContentSize().width * sc;
        if (w > maxW) label->setScale(sc * (maxW / w));
    }
    return label;
}

CCNode* tracked(std::string const& text, float px, cocos2d::ccColor3B col, float spacing = 0.75f) {
    auto* host = cocos2d::CCNode::create();
    host->setAnchorPoint({0.0f, 0.0f});
    float x = 0.0f;
    for (char ch : text) {
        if (ch == ' ') {
            x += px * 0.36f + spacing;
            continue;
        }
        auto* glyph = lbl(std::string(1, ch), FBold, px, col);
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
// Sprite Helper (always resolves GEODE_MOD_ID "/" prefix for Geode sprites!)
// ============================================================================

// Design units -> screen points, the same clamp the shell's stage uses. Icons are
// drawn at 12-24 design units, i.e. 25-60 real pixels; picking the texture density
// that matches that size keeps Cocos from minifying a 192/256 px icon down to a
// couple dozen pixels with a 2x2 bilinear tap, which is what turns the thin Lucide
// strokes into broken, blobby shapes on a phone.
float currentDesignScale() {
    auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
    if (win.width < 20.0f || win.height < 20.0f) return 0.6f;
    return std::clamp(std::min(win.width / kDesignW, win.height / kDesignH), 0.30f, 4.0f);
}

// The icon set ships 64 / 128 / 256 px variants (`-hd`, `-uhd`); pick the smallest
// one that already covers the drawn size so the sprite is never magnified.
std::string iconVariant(char const* spriteName, float size) {
    return axis::ui::densityVariant(std::string{spriteName}, size * currentDesignScale());
}

CCSprite* icon(char const* spriteName, float size, cocos2d::ccColor3B col = {255, 255, 255},
               GLubyte opacity = 255) {
    if (!spriteName || !spriteName[0]) return nullptr;
    std::string variant = iconVariant(spriteName, size);
    auto* spr = cocos2d::CCSprite::create((std::string(GEODE_MOD_ID "/") + variant).c_str());
    if (!spr) spr = cocos2d::CCSprite::create((std::string(GEODE_MOD_ID "/") + spriteName).c_str());
    if (!spr) spr = cocos2d::CCSprite::create(spriteName);
    if (!spr) return nullptr;
    auto sz = spr->getContentSize();
    float maxDim = std::max(sz.width, sz.height);
    if (maxDim > 0.01f) spr->setScale(size / maxDim);
    spr->setColor(col);
    spr->setOpacity(opacity);
    return spr;
}

// ============================================================================
// Rounded Surfaces (spike-free layered border + fill on all mobile GPUs)
// ============================================================================
cocos2d::CCDrawNode* roundPoly(float w, float h, float radius, cocos2d::ccColor3B col,
                               GLubyte alpha = 255) {
    auto* node = cocos2d::CCDrawNode::create();
    if (!node) return nullptr;
    w = std::max(1.0f, w);
    h = std::max(1.0f, h);
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    // Vertex pitch and small-corner handling live in RoundedGeometry.hpp. The fixed
    // 8 segments per corner this used to emit gave a 6 unit dot 36 vertices half a
    // unit apart, and those degenerate triangles rasterised as wedges on a phone.
    auto outline = axis::ui::geom::roundedRect(w, h, radius);
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(outline.size());
    for (auto const& p : outline) pts.push_back({p.x, p.y});
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
        c4f(col, alpha), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
    return node;
}

// Redraws a pill into an existing draw node. The sliders used to build one full-width
// fill and scale it with setScaleX(t): that squashes the trailing cap flat, so the fill
// ended in a square edge while the track was round. Redrawing keeps both caps round at
// every value, and clearing the node is cheap enough for a drag.
void drawPillInto(cocos2d::CCDrawNode* node, float w, float h, cocos2d::ccColor3B col,
                  GLubyte alpha = 255) {
    if (!node) return;
    node->clear();
    if (w < 0.05f || h < 0.05f) return;
    auto outline = model::pillOutline(w, h);
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(outline.size());
    for (auto const& p : outline) pts.push_back({p.x, p.y});
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
        c4f(col, alpha), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
}

// While a slider is being dragged its ScrollLayer must not steal the touch (Geode's
// ScrollLayer claims any drag that travels 8 px, which cancelled the slider 8 px in and
// scrolled the page instead). Every slider calls this on begin/end, so it applies to all
// of them, in the shell and in the popups, not to one hand-picked control.
struct CcScrollAncestors {
    cocos2d::CCNode* self = nullptr;

    struct ScrollRef {
        ScrollLayer* layer = nullptr;
        void setTouchEnabled(bool enabled) { if (layer) layer->setTouchEnabled(enabled); }
    };

    template <class F>
    void forEachScroll(F&& fn) {
        for (auto* p = self ? self->getParent() : nullptr; p; p = p->getParent()) {
            if (auto* scroll = typeinfo_cast<ScrollLayer*>(p)) {
                ScrollRef ref{scroll};
                fn(ref);
            }
        }
    }
};

void setAncestorScrollsEnabled(cocos2d::CCNode* node, bool enabled) {
    CcScrollAncestors chain{node};
    model::setAncestorScrollsEnabled(chain, enabled);
}

cocos2d::CCDrawNode* roundPolySmooth(float w, float h, float radius, cocos2d::ccColor3B col,
                                     GLubyte alpha = 255) {
    auto* node = cocos2d::CCDrawNode::create();
    if (!node) return nullptr;
    w = std::max(1.0f, w);
    h = std::max(1.0f, h);
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});

    auto outline = axis::ui::geom::roundedRectSmooth(w, h, radius);
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(outline.size());
    for (auto const& p : outline) pts.push_back({p.x, p.y});
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
        c4f(col, alpha), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
    return node;
}

cocos2d::CCNode* roundBox(float w, float h, float radius, cocos2d::ccColor3B fillCol,
                          GLubyte fillAlpha = 255,
                          cocos2d::ccColor3B borderCol = kBorder,
                          GLubyte borderAlpha = 0,
                          float borderW = 1.0f) {
    w = std::max(1.0f, w);
    h = std::max(1.0f, h);
    if (borderAlpha == 0 || borderW <= 0.05f) {
        return roundPoly(w, h, radius, fillCol, fillAlpha);
    }
    auto* host = cocos2d::CCNode::create();
    if (!host) return nullptr;
    host->setAnchorPoint({0.0f, 0.0f});
    host->setContentSize({w, h});

    if (auto* outer = roundPoly(w, h, radius, borderCol, borderAlpha)) {
        outer->setPosition({0.0f, 0.0f});
        host->addChild(outer, 0);
    }
    float iw = std::max(1.0f, w - borderW * 2.0f);
    float ih = std::max(1.0f, h - borderW * 2.0f);
    float ir = std::max(0.0f, radius - borderW);
    if (auto* inner = roundPoly(iw, ih, ir, fillCol, fillAlpha)) {
        inner->setPosition({borderW, borderW});
        host->addChild(inner, 1);
    }
    return host;
}

// Same shape as roundBox, built from the high-resolution outline. Used by the 44 x 25
// switch, whose radius-12.5 capsule was the one control where the default 8-segment
// corners read as a slightly pixelated edge on a phone.
cocos2d::CCNode* roundBoxSmooth(float w, float h, float radius, cocos2d::ccColor3B fillCol,
                                GLubyte fillAlpha = 255,
                                cocos2d::ccColor3B borderCol = kBorder,
                                GLubyte borderAlpha = 0,
                                float borderW = 1.0f) {
    w = std::max(1.0f, w);
    h = std::max(1.0f, h);
    if (borderAlpha == 0 || borderW <= 0.05f) {
        return roundPolySmooth(w, h, radius, fillCol, fillAlpha);
    }
    auto* host = cocos2d::CCNode::create();
    if (!host) return nullptr;
    host->setAnchorPoint({0.0f, 0.0f});
    host->setContentSize({w, h});

    if (auto* outer = roundPolySmooth(w, h, radius, borderCol, borderAlpha)) {
        outer->setPosition({0.0f, 0.0f});
        host->addChild(outer, 0);
    }
    float iw = std::max(1.0f, w - borderW * 2.0f);
    float ih = std::max(1.0f, h - borderW * 2.0f);
    float ir = std::max(0.0f, radius - borderW);
    if (auto* inner = roundPolySmooth(iw, ih, ir, fillCol, fillAlpha)) {
        inner->setPosition({borderW, borderW});
        host->addChild(inner, 1);
    }
    return host;
}

// ============================================================================
// Anti-aliased silhouettes
// ============================================================================
// CCDrawNode triangles get no coverage anti-aliasing on Android, and the switch is
// the smallest always-visible control: its 1 unit rim is only 2-4 device pixels, so
// a single hard outline read on a phone as a stair-stepped edge where pixels looked
// missing on the rounded caps. The silhouette is drawn as a short stack of nested
// copies that fade outwards (kAaSteps layers, kAaPad units deep). Composited in
// order they give a ~0.5 coverage slope across the nominal edge — the result MSAA
// would produce — while the geometry, the size and the colours stay untouched.
constexpr int kAaSteps = 5;
constexpr float kAaPad = 0.75f;

GLubyte aaFeather(GLubyte alpha) {
    return std::max<GLubyte>(1, static_cast<GLubyte>(
        std::lround(static_cast<float>(alpha) * 0.145f)));
}

void drawAaRoundedRect(cocos2d::CCDrawNode* node, float w, float h, float radius,
                       cocos2d::ccColor3B col, GLubyte alpha) {
    if (!node) return;
    for (int i = 0; i < kAaSteps; ++i) {
        float const e = kAaPad * static_cast<float>(kAaSteps - i) / static_cast<float>(kAaSteps);
        auto outline = axis::ui::geom::roundedRectSmooth(w + e * 2.0f, h + e * 2.0f, radius + e);
        std::vector<cocos2d::CCPoint> pts;
        pts.reserve(outline.size());
        for (auto const& p : outline) pts.push_back({p.x - e, p.y - e});
        node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
            c4fPremult(col, aaFeather(alpha)), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
    }
    auto outline = axis::ui::geom::roundedRectSmooth(w, h, radius);
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(outline.size());
    for (auto const& p : outline) pts.push_back({p.x, p.y});
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
        c4fPremult(col, alpha), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
}

// Rounded surface with a feathered silhouette. Used by the switch track, where the
// thin border is the part that showed the aliasing; large cards keep roundBox.
cocos2d::CCDrawNode* roundBoxAa(float w, float h, float radius, cocos2d::ccColor3B fillCol,
                                GLubyte fillAlpha = 255,
                                cocos2d::ccColor3B borderCol = kBorder,
                                GLubyte borderAlpha = 0,
                                float borderW = 1.0f) {
    auto* node = cocos2d::CCDrawNode::create();
    if (!node) return nullptr;
    w = std::max(1.0f, w);
    h = std::max(1.0f, h);
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({w, h});
    if (borderAlpha == 0 || borderW <= 0.05f) {
        drawAaRoundedRect(node, w, h, radius, fillCol, fillAlpha);
        return node;
    }
    drawAaRoundedRect(node, w, h, radius, borderCol, borderAlpha);
    float const iw = std::max(1.0f, w - borderW * 2.0f);
    float const ih = std::max(1.0f, h - borderW * 2.0f);
    float const ir = std::max(0.0f, radius - borderW);
    auto inner = axis::ui::geom::roundedRectSmooth(iw, ih, ir);
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(inner.size());
    for (auto const& p : inner) pts.push_back({p.x + borderW, p.y + borderW});
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
        c4fPremult(fillCol, fillAlpha), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
    return node;
}

// Dots, switch knobs and the slider thumb go through geom::circle, which keeps the
// sides at least 1.8 design units apart at every size the shell uses (a 36-gon
// inside 6 units is the shape that came out as an arrow).
cocos2d::CCDrawNode* disc(float diameter, cocos2d::ccColor3B col, GLubyte alpha = 255) {
    auto* node = cocos2d::CCDrawNode::create();
    if (!node) return nullptr;
    float d = std::max(1.0f, diameter);
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({d, d});

    auto outline = axis::ui::geom::circle(d);
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(outline.size());
    for (auto const& p : outline) pts.push_back({p.x, p.y});
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
        c4f(col, alpha), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
    return node;
}

// The switch knob: same feathered silhouette, since a 19 unit white disc on an
// accent track showed the polygon's hard edge just as plainly as the track did.
cocos2d::CCDrawNode* discAa(float diameter, cocos2d::ccColor3B col, GLubyte alpha = 255) {
    auto* node = cocos2d::CCDrawNode::create();
    if (!node) return nullptr;
    float const d = std::max(1.0f, diameter);
    node->setAnchorPoint({0.0f, 0.0f});
    node->setContentSize({d, d});
    for (int i = 0; i < kAaSteps; ++i) {
        float const e = kAaPad * static_cast<float>(kAaSteps - i) / static_cast<float>(kAaSteps);
        auto outline = axis::ui::geom::circle(d + e * 2.0f);
        std::vector<cocos2d::CCPoint> pts;
        pts.reserve(outline.size());
        for (auto const& p : outline) pts.push_back({p.x - e, p.y - e});
        node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
            c4fPremult(col, aaFeather(alpha)), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
    }
    auto outline = axis::ui::geom::circle(d);
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(outline.size());
    for (auto const& p : outline) pts.push_back({p.x, p.y});
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
        c4fPremult(col, alpha), 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
    return node;
}

void hairline(CCNode* parent, float x, float y, float w, GLubyte alpha = 15,
              cocos2d::ccColor3B col = {255, 255, 255}) {
    if (!parent || w < 1.0f) return;
    auto* line = cocos2d::CCLayerColor::create({col.r, col.g, col.b, alpha}, w, 1.0f);
    if (!line) return;
    line->setAnchorPoint({0.0f, 0.0f});
    line->setPosition({x, y});
    parent->addChild(line, 2);
}

void flipStack(CCNode* host, float totalH) {
    if (!host) return;
    auto* children = host->getChildren();
    if (!children) return;
    for (unsigned int i = 0; i < children->count(); ++i) {
        auto* child = static_cast<CCNode*>(children->objectAtIndex(i));
        if (!child) continue;
        float h = child->getContentSize().height;
        child->setPositionY(model::stackedBottomFromTop(totalH, child->getPositionY(), h));
    }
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
    // Sliders, switches and scroll layers are CCLayers with their own touch
    // handlers; disabling only the menus left them live under an open sheet, which
    // is how a tap meant for the sheet flipped a hack behind it.
    if (auto* layer = typeinfo_cast<cocos2d::CCLayer*>(root)) {
        layer->setTouchEnabled(false);
    }
    if (auto* children = root->getChildren()) {
        for (unsigned int i = 0; i < children->count(); ++i) {
            if (auto* ch = static_cast<CCNode*>(children->objectAtIndex(i))) {
                disableSubtree(ch);
            }
        }
    }
}

// Mirror of disableSubtree, used when the sheet closes: the shell is interactive
// again without a full rebuild (so the scroll offset survives).
void enableSubtree(CCNode* root) {
    if (!root) return;
    if (auto* menu = typeinfo_cast<CCMenu*>(root)) {
        menu->setEnabled(true);
    }
    if (auto* layer = typeinfo_cast<cocos2d::CCLayer*>(root)) {
        layer->setTouchEnabled(true);
    }
    if (auto* children = root->getChildren()) {
        for (unsigned int i = 0; i < children->count(); ++i) {
            if (auto* ch = static_cast<CCNode*>(children->objectAtIndex(i))) {
                enableSubtree(ch);
            }
        }
    }
}

// ============================================================================
// Central Config Mutators & Bidirectional Refresh Callbacks
// ============================================================================
std::function<void(bool)> s_afterChange;
std::function<void()> s_afterTheme;
std::function<void(std::string const&, cocos2d::ccColor3B)> s_toastFn;

// Auto Safe Mode has one warning per session: the first flagged hack explains why
// progress is protected, every later toggle must not repeat the same sheet.
bool s_autoSafeWarned = false;

// The search field registers with the touch dispatcher at -500 with swallow enabled, i.e.
// ahead of every CCMenu, and its hit test is written for an unscaled node: while the sheet
// is open it claims the taps that land *outside* its own box, so the switch of a result
// row (and the filter chips) never answered. Both sides are fixed here — the sheet's menus
// are lifted above the field and the field is pushed behind the menus — because GD's popup
// clamps handlers to a forced target and either move alone may be undone.
// Neither can run in the tap that opens the sheet: the dispatcher is locked there, the new
// handlers are still in its add queue and a live setPriority dereferences a null handler
// (the SIGSEGV at +0x40 when tapping Search). Both run on the next frames, after the queue
// is flushed, and only once findHandler confirms the entry exists.
// A search row's only hit box is its switch: the lifted menu cannot own the whole row, or
// the drags that scroll the result list would be swallowed with it.
bool raiseMenusNow(cocos2d::CCNode* root) {
    auto* dispatcher = cocos2d::CCDirector::sharedDirector()->getTouchDispatcher();
    if (!dispatcher || !root) return true;
    bool done = true;
    if (auto* menu = typeinfo_cast<CCMenu*>(root)) {
        // A menu added during the opening tap is only queued in the dispatcher's add
        // list and has no handler yet: touching its priority then dereferences null
        // (the crash that opening the sheet used to produce). Skip it and come back.
        if (dispatcher->findHandler(menu)) {
            dispatcher->setPriority(model::layout::kSheetMenuTouchPriority, menu);
        } else {
            done = false;
        }
    }
    if (auto* children = root->getChildren()) {
        for (unsigned int i = 0; i < children->count(); ++i) {
            if (auto* ch = static_cast<CCNode*>(children->objectAtIndex(i))) {
                if (!raiseMenusNow(ch)) done = false;
            }
        }
    }
    return done;
}

// Runs on the next frame and retries for a few of them: the sheet is built inside the
// Search button's touch dispatch, where the dispatcher is locked and freshly added menus
// are still queued. Safe to call on every rebuild (a keystroke, a filter, a toggle).
void raiseSearchSheetMenus(geode::WeakRef<cocos2d::CCNode> ref, int tries) {
    auto root = ref.lock();
    if (!root) return;
    if (raiseMenusNow(root)) return;
    if (tries <= 1) return;
    geode::Loader::get()->queueInMainThread([ref, tries]() {
        raiseSearchSheetMenus(ref, tries - 1);
    });
}

void lowerSearchFieldBelowMenus(geode::WeakRef<TextInput> ref, int tries) {
    auto input = ref.lock();
    if (!input) return;
    auto* dispatcher = cocos2d::CCDirector::sharedDirector()->getTouchDispatcher();
    if (!dispatcher) return;
    if (dispatcher->findHandler(input)) {
        dispatcher->setPriority(model::layout::kSheetInputTouchPriority, input);
        return;
    }
    if (tries <= 1) return;
    geode::Loader::get()->queueInMainThread([ref, tries]() {
        lowerSearchFieldBelowMenus(ref, tries - 1);
    });
}

// waitForSwitch: only a switch row slides its knob, and the page/sheet rebuild must
// wait for that slide. Every other control (segmented bar, transport buttons, profile
// cards, quick chips, macro rows) has no animation to protect, so it repaints on the
// next tick instead of kSwitchSettleSeconds (~0.5 s) later. That wait is exactly what
// read as a button that ignored the tap.
void afterChange(bool waitForSwitch = true) { if (s_afterChange) s_afterChange(waitForSwitch); }
void afterTheme() {
    if (!s_afterTheme) return;
    // Deferred: every caller is a menu item that is still dispatching, and the theme
    // rebuild replaces the sheet that owns that item. Running it inline freed the item
    // under CCMenu's own event handler, which is why tapping a swatch looked inert.
    auto fn = s_afterTheme;
    geode::Loader::get()->queueInMainThread([fn]() { if (fn) fn(); });
}
void postToast(std::string const& msg, cocos2d::ccColor3B col) {
    // An options popup sits above the shell, so the shell's own toast would be
    // covered by its panel; let the popup draw it instead.
    if (showOptionsToast(msg, col)) return;
    if (s_toastFn) s_toastFn(msg, col);
}

void applyBool(std::string const& key, bool val) {
    auto& cfg = Config::get();
    // The Auto Safe Mode warning is one per cheat streak: it comes back every time
    // the user disables every flagged hack and then enables one again, instead of
    // being spent forever by the first toggle of the session.
    bool startedClean = cfg.getActiveCheatKeys().empty();
    cfg.setBool(key, val);
    // Sync CBF settings immediately when changed
    if (key == "level.cbf" || key == "level.cbf.click_on_steps") {
        axis::hacks::syncCBFSettings();
    }
    // Refresh the fast cache before asking whether the key is a flagged cheat: the
    // speedhack/TPS predicates read the cache, not the raw bool that was just set.
    cfg.syncFastCache();
    // Sync Auto Safe Mode behavior cleanly. Only the first flagged hack explains why
    // progress is protected; the popup used to reappear on every single cheat toggle.
    if (key == "cheat_safety.auto_safe_mode" && !val) {
        s_autoSafeWarned = false;
    }
    if (val && cfg.getBool("cheat_safety.auto_safe_mode", false) && cfg.isKeyFlaggedByRuleset(key)) {
        if (model::shouldWarnAutoSafe(startedClean, s_autoSafeWarned)) {
            postToast("Auto Safe Mode protecting progress", kWarning);
            s_autoSafeWarned = true;
        }
    }
    // Disabling the last flagged hack ends the streak; the next one warns again.
    if (cfg.getActiveCheatKeys().empty()) s_autoSafeWarned = false;
    cfg.markDirty();
    if (key.rfind("home.floating_button", 0) == 0) {
        MobileUI::get().refreshFloatingButton();
    }
}

// ---- Row toggles ----------------------------------------------------------
// One entry point for every row switch in the menu (page rows, search results,
// favourites, Active Modules, the top-bar Safe chip): it applies the value and
// refreshes the chrome, so no surface can drift from the others. The label is kept
// for the toast the caller shows.
void toggleLogged(std::string const& key, bool val, std::string const& label) {
    (void)label;
    applyBool(key, val);
}

// Search history is a '|' separated, newest-first list in home.search.recent; the
// parsing/formatting lives in the model so it is covered by the headless tests.
void rememberSearch(std::string const& query) {
    auto& cfg = Config::get();
    std::string next = model::pushSearchHistory(cfg.getString("home.search.recent", ""), query);
    if (next == cfg.getString("home.search.recent", "")) return;
    cfg.setString("home.search.recent", next);
    cfg.markDirty();
}

void applyFloat(std::string const& key, float val) {
    auto& cfg = Config::get();
    cfg.setFloat(key, val);
    cfg.syncFastCache();
    cfg.markDirty();
    if (key.rfind("home.floating_button", 0) == 0 || key == "home.widgets.opacity") {
        MobileUI::get().refreshFloatingButton();
    }
}

// Every path that changes the multiplier (preset chip, slider, numeric editor) goes
// through here: a preset is only useful if the mode is actually on, and 1.00x stays
// neutral so the ruleset never flags it.
void applySpeedValue(float val) {
    applyFloat("speedhack.speed", val);
    if (std::abs(val - 1.0f) > 0.001f) {
        applyBool("speedhack.enabled", true);
    }
    Config::get().syncFastCache();
}

void applyInt(std::string const& key, int val) {
    auto& cfg = Config::get();
    cfg.setInt(key, val);
    cfg.syncFastCache();
    cfg.markDirty();
}

void setReplayMode(int mode) {
    auto& cfg = Config::get();
    cfg.setInt("replay.state", std::clamp(mode, 0, 2));
    cfg.syncFastCache();
    cfg.markDirty();
    if (mode == 2) postToast("Bot Playback active", accentCol());
    else if (mode == 1) postToast("Bot Recording active", kDanger);
    else postToast("Bot disabled", kTextDim);
    // No switch is animating here: the mode pill and the transport labels can repaint
    // on the next tick, not after the switch settle window.
    afterChange(false);
}

// ============================================================================
// Accent Swatches (EXACT 6 swatches from Axis_Mobile_UI_Prototype.html)
// ============================================================================
struct AccentOption {
    char const* name;
    std::array<float, 4> rgb;
};

std::array<AccentOption, 6> const& accentOptions() {
    static std::array<AccentOption, 6> const list = {{
        {"Cyan",    {0.0f,   0.898f, 1.0f,   1.0f}}, // #00e5ff
        {"Violet",  {0.659f, 0.333f, 0.969f, 1.0f}}, // #a855f7
        {"Emerald", {0.0f,   0.902f, 0.463f, 1.0f}}, // #00e676
        {"Amber",   {1.0f,   0.671f, 0.0f,   1.0f}}, // #ffab00
        {"Rose",    {1.0f,   0.231f, 0.361f, 1.0f}}, // #ff3b5c
        {"White",   {0.910f, 0.910f, 0.929f, 1.0f}}  // #e8e8ed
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

// ============================================================================
// Tactile Spring Switch (.switch: 44 x 25, 19px white knob, accent border)
// Defined as axis::ui::aurora::Switch so the option popups in MobileUI.cpp can
// reuse it; the shell keeps its local name for readability.
// ============================================================================
using ToggleSwitch = aurora::Switch;

// ============================================================================
// Touch Slider (.slider-control: 7px track, 18px white/accent-ring thumb,
// drag-only floating value bubble, double-tap reset to default)
// ============================================================================
class SliderBar : public cocos2d::CCLayer {
public:
    static SliderBar* create(float width, float minV, float maxV, float step,
                             float value, float defaultValue,
                             std::function<std::string(float)> fmtFn,
                             std::function<void(float)> onChange) {
        auto* ret = new SliderBar();
        if (ret && ret->initSlider(width, minV, maxV, step, value, defaultValue,
                                   std::move(fmtFn), std::move(onChange))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float value() const {
        return model::snapSliderValue(model::sliderValueAt(m_t, m_min, m_max),
                                      m_step, m_min, m_max);
    }

    void setValue(float v) {
        float clamped = model::snapSliderValue(v, m_step, m_min, m_max);
        m_t = model::sliderFraction(clamped, m_min, m_max);
        refresh();
    }

protected:
    float m_w = 100.0f;
    float m_min = 0.0f;
    float m_max = 1.0f;
    float m_step = 0.0f;
    float m_t = 0.0f;
    float m_default = 0.0f;
    bool m_drag = false;
    model::SliderDragLock m_scrollLock;
    double m_lastTap = -100.0;
    cocos2d::CCDrawNode* m_fill = nullptr;
    cocos2d::CCNode* m_thumb = nullptr;
    cocos2d::CCNode* m_bubbleHost = nullptr;
    CCLabelBMFont* m_bubbleLbl = nullptr;
    std::function<std::string(float)> m_fmtFn;
    std::function<void(float)> m_onChange;

    bool initSlider(float width, float minV, float maxV, float step, float value, float defaultValue,
                    std::function<std::string(float)> fmtFn,
                    std::function<void(float)> onChange) {
        if (!cocos2d::CCLayer::init()) return false;
        m_w = std::max(60.0f, width);
        m_min = minV;
        m_max = maxV;
        m_step = step;
        m_default = defaultValue;
        m_fmtFn = std::move(fmtFn);
        m_onChange = std::move(onChange);

        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, 32.0f});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-130);

        auto acc = accentCol();

        // 7px track, drawn with the same pill outline as the fill below it: the two
        // ends of the empty track then match the two ends of the accent bar exactly.
        if (auto* track = cocos2d::CCDrawNode::create()) {
            track->setAnchorPoint({0.0f, 0.0f});
            track->setContentSize({m_w, 7.0f});
            track->setPosition({0.0f, 12.5f});
            this->addChild(track, 1);
            drawPillInto(track, m_w, 7.0f, kSliderTrk, 255);
        }

        // Accent fill bar, redrawn at its real width so both caps stay round.
        m_fill = cocos2d::CCDrawNode::create();
        if (m_fill) {
            m_fill->setAnchorPoint({0.0f, 0.0f});
            m_fill->setContentSize({m_w, 7.0f});
            m_fill->setPosition({0.0f, 12.5f});
            this->addChild(m_fill, 2);
            drawPillInto(m_fill, model::sliderFillWidth(m_w, m_t), 7.0f, acc);
        }

        // 18px white thumb with 2.5px accent border ring (exact prototype .slider-thumb)
                    m_thumb = cocos2d::CCNode::create();
            if (m_thumb) {
                m_thumb->setAnchorPoint({0.5f, 0.5f});
                m_thumb->setContentSize({18.0f, 18.0f});
                // Children are laid out from the node's bottom-left corner, never from
                // its anchor point: an 18 unit disc at (0,0) already fills the 18x18
                // box centred on the anchor, and a 13 unit core at (2.5,2.5) centres
                // on the same spot. Offsetting them by -9/-6.5 drew the whole thumb
                // one radius below-left of the track, which is the knob "under the
                // line" seen on device.
                if (auto* ring = disc(18.0f, acc)) {
                    ring->setPosition({0.0f, 0.0f});
                    m_thumb->addChild(ring, 0);
                }
                if (auto* core = disc(13.0f, {255, 255, 255})) {
                    core->setPosition({2.5f, 2.5f});
                    m_thumb->addChild(core, 1);
                }
                this->addChild(m_thumb, 3);
            }

        // Floating drag-only bubble above thumb (.slider-bubble)
        m_bubbleHost = cocos2d::CCNode::create();
        if (m_bubbleHost) {
            m_bubbleHost->setAnchorPoint({0.5f, 0.0f});
            m_bubbleHost->setContentSize({52.0f, 20.0f});
            // Same bottom-left rule as the thumb: the 52 wide bubble starts at the
            // host's own origin (0,0), which is what centres it on the thumb, and the
            // label sits at half its width.
            if (auto* bg = roundBox(52.0f, 20.0f, 6.0f, kBgLogoTile, 245, acc, 160, 1.0f)) {
                bg->setPosition({0.0f, 0.0f});
                m_bubbleHost->addChild(bg, 0);
            }
            m_bubbleLbl = lbl("", FMonoBold, 10.5f, acc, 46.0f);
            if (m_bubbleLbl) {
                m_bubbleLbl->setAnchorPoint({0.5f, 0.5f});
                m_bubbleLbl->setPosition({26.0f, 10.0f});
                m_bubbleHost->addChild(m_bubbleLbl, 1);
            }
            m_bubbleHost->setVisible(false);
            this->addChild(m_bubbleHost, 10);
        }

        setValue(value);
        return true;
    }

    void refresh() {
        float x = m_w * m_t;
        if (m_fill) {
            drawPillInto(m_fill, model::sliderFillWidth(m_w, m_t), 7.0f, accentCol());
            m_fill->setVisible(model::sliderFillVisible(x));
        }
        if (m_thumb) m_thumb->setPosition({x, 16.0f});
        if (m_bubbleHost) {
            float half = 26.0f;
            float bx = std::clamp(x, half, std::max(half, m_w - half));
            m_bubbleHost->setPosition({bx, 28.0f});
            if (m_bubbleLbl && m_fmtFn) {
                m_bubbleLbl->setString(m_fmtFn(value()).c_str());
            }
        }
    }

    void setDraggingVisual(bool dragging) {
        if (m_thumb) {
            m_thumb->stopAllActions();
            m_thumb->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCScaleTo::create(0.14f * animMult(), dragging ? 1.24f : 1.0f)));
        }
        if (m_bubbleHost) {
            m_bubbleHost->setVisible(dragging);
        }
    }

    void updateFrom(float localX, bool fire) {
        float ratio = std::clamp(localX / m_w, 0.0f, 1.0f);
        float v = model::snapSliderValue(model::sliderValueAt(ratio, m_min, m_max),
                                         m_step, m_min, m_max);
        m_t = model::sliderFraction(v, m_min, m_max);
        refresh();
        if (fire && m_onChange) m_onChange(v);
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch || !this->isVisible() || !this->isTouchEnabled()) return false;
        cocos2d::CCPoint local = this->convertToNodeSpace(touch->getLocation());
        if (local.x < -12.0f || local.x > m_w + 12.0f || local.y < -4.0f || local.y > 36.0f) {
            return false;
        }
        // Only the 18 unit knob starts a drag (and the double-tap reset). A tap on
        // the track is left to the page scroll instead of moving the value.
        float thumbX = m_w * m_t;
        constexpr float kThumbHitR = 17.0f;
        float tdx = local.x - thumbX;
        float tdy = local.y - 16.0f;
        if (tdx * tdx + tdy * tdy > kThumbHitR * kThumbHitR) return false;
        double now = std::chrono::duration<double>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        if (now - m_lastTap < 0.28) {
            m_lastTap = -100.0;
            setValue(m_default);
            if (m_onChange) m_onChange(value());
            if (m_fmtFn) postToast(fmt::format("Reset -> {}", m_fmtFn(value())), accentCol());
            return true;
        }
        m_lastTap = now;
        m_drag = true;
        if (m_scrollLock.begin()) setAncestorScrollsEnabled(this, false);
        setDraggingVisual(true);
        updateFrom(local.x, true);
        return true;
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag || !touch) return;
        updateFrom(this->convertToNodeSpace(touch->getLocation()).x, true);
    }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_drag) return;
        m_drag = false;
        if (m_scrollLock.release()) setAncestorScrollsEnabled(this, true);
        setDraggingVisual(false);
        if (touch) updateFrom(this->convertToNodeSpace(touch->getLocation()).x, true);
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        m_drag = false;
        if (m_scrollLock.release()) setAncestorScrollsEnabled(this, true);
        setDraggingVisual(false);
    }

    void onExit() override {
        if (m_scrollLock.release()) setAncestorScrollsEnabled(this, true);
        cocos2d::CCLayer::onExit();
    }
};

// ============================================================================
// Column — vertical top-down stack helper
// ============================================================================
class Column : public cocos2d::CCNode {
public:
    static Column* create(float width, float gap = 8.0f) {
        auto* ret = new Column();
        if (ret && ret->initColumn(width, gap)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    Column* add(CCNode* node, float height = -1.0f, float gap = -1.0f) {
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
    float m_gap = 8.0f;
    float m_cursor = 0.0f;
    float m_lastGap = 0.0f;

    bool initColumn(float width, float gap) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(40.0f, width);
        m_gap = gap;
        this->setAnchorPoint({0.0f, 0.0f});
        return true;
    }
};

// ============================================================================
// Prototype Card (.card: #18181c + 1px #2a2a30 border + accent icon + Bold
// Title Case header + right mono .card-pill badge + subtle divider)
// ============================================================================
class Card : public cocos2d::CCNode {
public:
    static Card* create(float width, std::string const& title, char const* iconName = nullptr,
                        std::string const& pill = "") {
        auto* ret = new Card();
        if (ret && ret->initCard(width, title, iconName, pill)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    float bodyW() const { return m_bodyW; }
    CCLabelBMFont* pillLabel() const { return m_pillLbl; }

    Card* add(CCNode* node, float height = -1.0f, float gap = 0.0f) {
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
        constexpr float headH = 26.0f;
        float bodyH = std::max(0.0f, m_cursor - m_lastGap);
        float total = kCardPadY + headH + 6.0f + bodyH + kCardPadY;
        this->setContentSize({m_w, total});

        if (auto* bg = roundBox(m_w, total, cornerRadius(), kBgCard, 255, kBorder, 255, 1.0f)) {
            bg->setPosition({0.0f, 0.0f});
            this->addChild(bg, 0);
        }

        m_host->setContentSize({m_bodyW, bodyH});
        m_host->setPosition({kCardPadX, kCardPadY});
        flipStack(m_host, bodyH);

        float headCenterY = total - kCardPadY - headH * 0.5f + 2.0f;
        float titleX = kCardPadX;
        if (m_icon) {
            m_icon->setPosition({kCardPadX + 7.5f, headCenterY});
            titleX += 22.0f;
        }
        if (m_titleLbl) {
            m_titleLbl->setAnchorPoint({0.0f, 0.5f});
            m_titleLbl->setPosition({titleX, headCenterY});
        }
        if (m_pillBox) {
            m_pillBox->setPosition({m_w - kCardPadX - m_pillW, headCenterY - 9.0f});
        }
        hairline(this, kCardPadX, total - kCardPadY - headH, m_bodyW, 15);
    }

protected:
    float m_w = 100.0f;
    float m_bodyW = 100.0f;
    float m_cursor = 0.0f;
    float m_lastGap = 0.0f;
    float m_pillW = 0.0f;
    CCSprite* m_icon = nullptr;
    CCLabelBMFont* m_titleLbl = nullptr;
    CCNode* m_pillBox = nullptr;
    CCLabelBMFont* m_pillLbl = nullptr;
    CCNode* m_host = nullptr;

    bool initCard(float width, std::string const& title, char const* iconName,
                  std::string const& pill) {
        if (!cocos2d::CCNode::init()) return false;
        m_w = std::max(120.0f, width);
        m_bodyW = m_w - kCardPadX * 2.0f;
        this->setAnchorPoint({0.0f, 0.0f});

        if (iconName && iconName[0]) {
            m_icon = icon(iconName, 15.0f, accentCol());
            if (m_icon) this->addChild(m_icon, 2);
        }

        float maxTitleW = m_bodyW - (m_icon ? 24.0f : 0.0f) - (pill.empty() ? 4.0f : 76.0f);
        m_titleLbl = lbl(title, FBold, 13.0f, kText, std::max(60.0f, maxTitleW));
        if (m_titleLbl) this->addChild(m_titleLbl, 2);

        if (!pill.empty()) {
            m_pillLbl = lbl(pill, FMonoBold, 9.8f, kTextDim);
            float tw = m_pillLbl ? m_pillLbl->getContentSize().width * m_pillLbl->getScaleX() : 20.0f;
            m_pillW = tw + 14.0f;
            m_pillBox = roundBox(m_pillW, 18.0f, 6.0f, {32, 32, 39}, 235, {255, 255, 255}, 16, 1.0f);
            if (m_pillBox) {
                m_pillBox->setAnchorPoint({0.0f, 0.0f});
                this->addChild(m_pillBox, 2);
                if (m_pillLbl) {
                    m_pillLbl->setAnchorPoint({0.5f, 0.5f});
                    m_pillLbl->setPosition({m_pillW * 0.5f, 9.0f});
                    m_pillBox->addChild(m_pillLbl, 2);
                }
            }
        }

        m_host = cocos2d::CCNode::create();
        if (!m_host) return false;
        m_host->setAnchorPoint({0.0f, 0.0f});
        this->addChild(m_host, 2);
        return true;
    }
};

// ============================================================================
// Prototype Drawer Box (.drawer-box: #121217, 2.5px left accent stripe)
// ============================================================================
CCNode* wrapDrawerBox(float w, Column* inner) {
    if (!inner) return nullptr;
    inner->finalize();
    float padX = 11.0f;
    float padY = 9.0f;
    float totalH = inner->getContentSize().height + padY * 2.0f;
    auto* host = cocos2d::CCNode::create();
    host->setAnchorPoint({0.0f, 0.0f});
    host->setContentSize({w, totalH + 6.0f});

    float boxW = std::max(40.0f, w - 4.0f);
    if (auto* bg = roundBox(boxW, totalH, cornerRadiusSm(), kBgDrawer, 255, {255, 255, 255}, 18, 1.0f)) {
        bg->setPosition({2.0f, 4.0f});
        host->addChild(bg, 0);
    }
    // 2.5px solid left accent bar
    inner->setAnchorPoint({0.0f, 0.0f});
    inner->setPosition({2.0f + padX, 4.0f + padY});
    host->addChild(inner, 3);
    return host;
}

// ============================================================================
// Cycle Row (.cycle-row: name + description, tappable value pill)
// ============================================================================
// Page rows are toggles and sliders; the Input Buffer section also needs a value
// choice from a short list (window, strategy). Tapping the pill advances it, so the
// whole setting stays one tap on a phone.
CCNode* cycleRow(float w, char const* label, char const* key,
                 std::vector<std::string> options, char const* desc,
                 std::function<void(int)> onChanged = nullptr) {
    if (!label || !key || options.empty()) return nullptr;
    float const h = (desc && desc[0]) ? 48.0f : 40.0f;
    auto* row = cocos2d::CCNode::create();
    if (!row) return nullptr;
    row->setAnchorPoint({0.0f, 0.0f});
    row->setContentSize({w, h});

    constexpr float kPillW = 96.0f;
    constexpr float kPillH = 28.0f;
    float const textW = std::max(60.0f, w - kPillW - 14.0f);

    if (auto* name = lbl(label, FSemi, 12.2f, kText, textW)) {
        name->setAnchorPoint({0.0f, 0.5f});
        name->setPosition({2.0f, (desc && desc[0]) ? h - 15.0f : h * 0.5f});
        row->addChild(name, 2);
    }
    if (desc && desc[0]) {
        if (auto* sub = lbl(desc, FReg, 10.2f, kTextDim, textW)) {
            sub->setAnchorPoint({0.0f, 0.5f});
            sub->setPosition({2.0f, 14.0f});
            row->addChild(sub, 2);
        }
    }

    auto* pill = roundBox(kPillW, kPillH, 8.0f, kBgDrawer, 255, kBorder, 255, 1.0f);
    if (!pill) return row;
    int const count = static_cast<int>(options.size());
    int const cur = std::clamp(Config::get().getInt(key, 0), 0, count - 1);
    auto* value = lbl(options[cur], FMonoBold, 10.4f, accentCol(), kPillW - 12.0f);
    if (value) {
        value->setAnchorPoint({0.5f, 0.5f});
        value->setPosition({kPillW * 0.5f, kPillH * 0.5f});
        pill->addChild(value, 2);
    }

    auto* menu = CCMenu::create();
    if (!menu) return row;
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setPosition({0.0f, 0.0f});
    menu->setContentSize({w, h});

    geode::WeakRef<CCLabelBMFont> weakValue(value);
    auto* item = CCMenuItemExt::createSpriteExtra(
        pill, [key, options, count, weakValue, onChanged](CCObject*) {
            int const now = std::clamp(Config::get().getInt(key, 0), 0, count - 1);
            int const next = (now + 1) % count;
            Config::get().setInt(key, next);
            Config::get().markDirty();
            Config::get().syncFastCache();
            if (auto v = weakValue.lock()) v->setString(options[next].c_str());
            if (onChanged) onChanged(next);
            afterChange(false);
        });
    if (item) {
        item->m_scaleMultiplier = 0.94f;
        item->setAnchorPoint({0.0f, 0.0f});
        item->setPosition({w - kPillW - 2.0f, (h - kPillH) * 0.5f});
        menu->addChild(item);
    }
    row->addChild(menu, 3);
    return row;
}

// ============================================================================
// Module Row (.toggle-row: name + red MOD tag + desc, rotating 32x32 Gear +
// 44x25 tactile switch)
// ============================================================================
struct RowSpec {
    std::string label;
    std::string desc;
    std::string key;
    bool hasDrawer = false;
    // Main page rows without settings show a star in the chip slot instead of nothing;
    // drawer sub-options keep the plain row.
    bool starFallback = false;
    // Runs after the star tap: save, toast and topbar refresh live on MobileShell.
    std::function<void(std::string const&, std::string const&)> onPin;
    bool drawerOpen = false;
    bool isMod = false;
    bool inverted = false;
    bool showDivider = true;
    std::function<void()> toggleDrawer;
    // Opens the hack's own settings popup above the shell. When empty the gear falls
    // back to expanding the inline drawer.
    std::function<void()> openOptions;
    std::function<void(bool)> onAfterToggle;
};

CCNode* moduleRow(float w, RowSpec const& spec) {
    float h = spec.desc.empty() ? kRowMinH : 48.0f;
    // The info chip only exists for rows that have a settings popup to explain.
    // No info chip any more: the description is printed under the name, so the label
    // gets the whole width between the switch and the text.
    // A page row carries a chip left of the switch: the gear when the hack has
    // settings, the star when it does not. Drawer sub-rows keep the plain layout.
    float rightReserve = kSwW + ((spec.hasDrawer || spec.starFallback) ? 40.0f : 8.0f);
    float textW = std::max(60.0f, w - rightReserve - 6.0f);

    auto* row = cocos2d::CCNode::create();
    row->setAnchorPoint({0.0f, 0.0f});
    row->setContentSize({w, h});

    bool rawOn = Config::get().getBool(spec.key, false);
    bool on = spec.inverted ? !rawOn : rawOn;
    // Registered cheats carry a red CHEAT pill in every state. The old convention
    // coloured the name only while the hack was active, so an off hack that would
    // trip Auto Safe Mode looked completely innocent.
    bool cheat = !spec.key.empty() && Config::get().isRegisteredCheatKey(spec.key);
    float nameY = spec.desc.empty() ? h * 0.5f : h - 15.0f;

    // The CHEAT pill trails the name: the row starts at the text, and the badge is
    // pushed after it (the old left-hand pill indented every flagged hack by 48).
    float nameX = 2.0f;
    float nameMaxW = std::max(40.0f, textW - (cheat ? 50.0f : 0.0f));
    float nameRendered = 0.0f;
    auto* nameLbl = lbl(spec.label, FSemi, 12.2f, kText, nameMaxW);
    if (nameLbl) {
        nameLbl->setAnchorPoint({0.0f, 0.5f});
        nameLbl->setPosition({nameX, nameY});
        row->addChild(nameLbl, 2);
        nameRendered = nameLbl->getContentSize().width * nameLbl->getScaleX();
    }
    if (cheat) {
        if (auto* tag = aurora::cheatBadge()) {
            float tagW = tag->getContentSize().width * tag->getScaleX();
            float tagX = std::min(nameX + nameRendered + 6.0f,
                                  w - rightReserve - tagW - 4.0f);
            tag->setPosition({std::max(nameX, tagX), nameY - 7.0f});
            row->addChild(tag, 2);
        }
    }

    if (!spec.desc.empty()) {
        if (auto* descLbl = lbl(spec.desc, FReg, 10.2f, kTextDim, textW)) {
            descLbl->setAnchorPoint({0.0f, 0.5f});
            descLbl->setPosition({2.0f, 14.0f});
            row->addChild(descLbl, 2);
        }
    }

    auto* sw = ToggleSwitch::create();
    if (sw) {
        sw->setPosition({w - kSwW - 2.0f, (h - kSwH) * 0.5f});
        sw->setOn(on, false);
        row->addChild(sw, 3);
    }

    auto* menu = CCMenu::create();
    if (!menu) return row;
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setPosition({0.0f, 0.0f});
    menu->setContentSize({w, h});

    // Only the switch is a toggle target: the name and the rest of the row are
    // inert, so a tap on a label can never flip a hack by accident.
    float gearX = w - kSwW - 42.0f;

    auto makeToggleHandler = [spec, sw](CCObject*) {
        bool curRaw = Config::get().getBool(spec.key, false);
        bool nextRaw = !curRaw;
        // Every row toggle is undoable (see toggleLogged): a stray tap mid-run is one
        // tap on the Undo chip away from being reverted.
        toggleLogged(spec.key, nextRaw, spec.label);
        bool nextDisplay = spec.inverted ? !nextRaw : nextRaw;
        if (sw) sw->setOn(nextDisplay, true);
        if (spec.onAfterToggle) spec.onAfterToggle(nextDisplay);
        afterChange();
    };

    auto* swHit = cocos2d::CCNode::create();
    swHit->setContentSize({kSwW + 10.0f, kSwH + 10.0f});
    if (auto* swItem = CCMenuItemExt::createSpriteExtra(swHit, makeToggleHandler)) {
        swItem->m_scaleMultiplier = 1.0f;
        swItem->setAnchorPoint({0.0f, 0.0f});
        swItem->setPosition({w - kSwW - 7.0f, (h - (kSwH + 10.0f)) * 0.5f});
        menu->addChild(swItem, 4);
    }

    if (spec.hasDrawer) {
        // Settings affordance, redrawn: a round 30 x 30 chip with a 1-unit border and
        // the gear glyph centred in it. The old bare glyph between the text and the
        // switch had no visible hit area and was easy to miss on a phone.
        auto acc = accentCol();
        auto* gearHost = roundBox(30.0f, 30.0f, 15.0f,
            blend(kBgCard, acc, spec.drawerOpen ? 0.22f : 0.10f), 255,
            blend(kBgCard, acc, spec.drawerOpen ? 0.55f : 0.34f), 255, 1.0f);
        auto* gearHit = cocos2d::CCNode::create();
        gearHit->setContentSize({34.0f, 34.0f});
        if (gearHost) {
            gearHost->setPosition({2.0f, 2.0f});
            gearHit->addChild(gearHost, 0);
        }
        if (auto* gIc = icon("axis_ic_settings.png", 15.0f, spec.drawerOpen ? acc : kTextDim,
                             spec.drawerOpen ? 255 : 235)) {
            gIc->setPosition({17.0f, 17.0f});
            gIc->setRotation(spec.drawerOpen ? 90.0f : 0.0f);
            gearHit->addChild(gIc, 1);
        }
        auto cb = spec.openOptions ? spec.openOptions : spec.toggleDrawer;
        if (cb) {
            if (auto* gItem = CCMenuItemExt::createSpriteExtra(gearHit, [cb](CCObject*) {
                if (cb) cb();
            })) {
                gItem->m_scaleMultiplier = 0.94f;
                gItem->setAnchorPoint({0.5f, 0.5f});
                gItem->setPosition({gearX + 16.0f, h * 0.5f});
                menu->addChild(gItem, 5);
            }
        }
    } else if (spec.starFallback && !spec.key.empty()) {
        // No settings: the same chip holds a star, so every hack can be pinned from the
        // page without opening its popup first. A filled gold star marks a pinned hack.
        auto acc = accentCol();
        bool const fav = Config::get().isFavorite(spec.key);
        auto* starHost = roundBox(30.0f, 30.0f, 15.0f,
            blend(kBgCard, acc, fav ? 0.18f : 0.08f), 255,
            blend(kBgCard, acc, fav ? 0.55f : 0.30f), 255, 1.0f);
        auto* starHit = cocos2d::CCNode::create();
        starHit->setContentSize({34.0f, 34.0f});
        if (starHost) {
            starHost->setPosition({2.0f, 2.0f});
            starHit->addChild(starHost, 0);
        }
        auto* starGlyph = cocos2d::CCNode::create();
        starGlyph->setPosition({17.0f, 17.0f});
        starHit->addChild(starGlyph, 1);
        auto paintStar = [starGlyph](bool on) {
            if (!starGlyph) return;
            starGlyph->removeAllChildren();
            if (auto* ic = icon(on ? "axis_ic_star_fill.png" : "axis_ic_star.png", 15.5f,
                                on ? cocos2d::ccColor3B{255, 212, 68} : kTextDim)) {
                starGlyph->addChild(ic, 1);
            }
        };
        paintStar(fav);
        std::string favKey = spec.key;
        std::string favLabel = spec.label;
        auto onPin = spec.onPin;
        if (auto* item = CCMenuItemExt::createSpriteExtra(starHit,
                [onPin, favKey, favLabel, paintStar](CCObject*) {
                    if (onPin) onPin(favKey, favLabel);
                    paintStar(Config::get().isFavorite(favKey));
                })) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({gearX + 16.0f, h * 0.5f});
            menu->addChild(item, 5);
        }
    }

    if (spec.showDivider) {
        hairline(row, 2.0f, 0.0f, w - 4.0f, 12);
    }
    row->addChild(menu, 5);
    return row;
}

// ============================================================================
// Prototype Slider Block (.slider-block with mono accent value pill)
// ============================================================================
struct SliderRowHandle {
    CCNode* node = nullptr;
    SliderBar* bar = nullptr;
    CCLabelBMFont* valLbl = nullptr;
};

SliderRowHandle makeSliderBlock(float w, std::string const& label,
                                float minV, float maxV, float step,
                                float curVal, float defaultVal,
                                std::function<std::string(float)> fmtFn,
                                std::function<void(float)> onChange,
                                std::function<void()> onValueTap = nullptr) {
    constexpr float h = 52.0f;
    SliderRowHandle out;

    auto* host = cocos2d::CCNode::create();
    host->setAnchorPoint({0.0f, 0.0f});
    host->setContentSize({w, h});
    out.node = host;

    auto acc = accentCol();
    if (auto* nameLbl = lbl(label, FMed, 11.8f, kTextDim, w - 82.0f)) {
        nameLbl->setAnchorPoint({0.0f, 0.5f});
        nameLbl->setPosition({2.0f, h - 11.0f});
        host->addChild(nameLbl, 2);
    }

    std::string initStr = fmtFn ? fmtFn(curVal) : fmt::format("{:.2f}", curVal);
    auto* valLbl = lbl(initStr, FMonoBold, 10.6f, acc);
    float pillW = std::max(52.0f, (valLbl ? valLbl->getContentSize().width * valLbl->getScaleX() : 28.0f) + 18.0f);
    auto* pill = roundBox(pillW, 22.0f, 11.0f, blend(kBgCard, acc, 0.16f), 255,
                          blend(kBgCard, acc, 0.34f), 255, 1.0f);
    if (pill) {
        if (valLbl) {
            valLbl->setAnchorPoint({0.5f, 0.5f});
            valLbl->setPosition({pillW * 0.5f, 11.0f});
            pill->addChild(valLbl, 1);
        }
        // The value pill is the entry point for typing an exact multiplier: the
        // keyboard opens instead of the pill being a read-only badge.
        if (onValueTap) {
            auto* pillMenu = CCMenu::create();
            if (pillMenu) {
                pillMenu->setAnchorPoint({0.0f, 0.0f});
                pillMenu->setContentSize({pillW, 22.0f});
                auto* item = CCMenuItemExt::createSpriteExtra(pill, [onValueTap](CCObject*) {
                    if (onValueTap) onValueTap();
                });
                item->m_scaleMultiplier = 0.94f;
                item->setAnchorPoint({0.0f, 0.0f});
                item->setPosition({0.0f, 0.0f});
                pillMenu->addChild(item);
                pillMenu->setPosition({w - pillW - 2.0f, h - 22.0f});
                host->addChild(pillMenu, 2);
            }
        } else {
            pill->setPosition({w - pillW - 2.0f, h - 22.0f});
            host->addChild(pill, 2);
        }
    }
    out.valLbl = valLbl;

    auto* bar = SliderBar::create(w - 8.0f, minV, maxV, step, curVal, defaultVal, fmtFn,
        [fmtFn, valLbl, onChange](float v) {
            if (valLbl && fmtFn) valLbl->setString(fmtFn(v).c_str());
            if (onChange) onChange(v);
        });
    if (bar) {
        bar->setPosition({4.0f, 0.0f});
        host->addChild(bar, 3);
    }
    out.bar = bar;
    return out;
}

CCNode* floatSliderRow(float w, std::string const& label, std::string const& key,
                       float minV, float maxV, float step, int decimals,
                       std::string const& suffix, float defaultVal,
                       std::function<void(float)> extraCb = nullptr) {
    float cur = std::clamp(Config::get().getFloat(key, defaultVal), minV, maxV);
    auto fmtFn = [decimals, suffix](float v) {
        return fmt::format("{:.{}f}{}", v, decimals, suffix);
    };
    return makeSliderBlock(w, label, minV, maxV, step, cur, defaultVal, fmtFn,
        [key, extraCb](float v) {
            applyFloat(key, v);
            if (extraCb) extraCb(v);
        }).node;
}

CCNode* intSliderRow(float w, std::string const& label, std::string const& key,
                     int minV, int maxV, int step, std::string const& suffix,
                     int defaultVal, std::function<void(int)> extraCb = nullptr,
                     char const* zeroLabel = nullptr,
                     std::function<void()> onValueTap = nullptr) {
    int cur = std::clamp(Config::get().getInt(key, defaultVal), minV, maxV);
    auto fmtFn = [suffix, zeroLabel](float v) {
        int iv = static_cast<int>(std::lround(v));
        if (zeroLabel && iv == 0) return std::string(zeroLabel);
        return fmt::format("{}{}", iv, suffix);
    };
    return makeSliderBlock(w, label, static_cast<float>(minV), static_cast<float>(maxV),
        static_cast<float>(step), static_cast<float>(cur), static_cast<float>(defaultVal), fmtFn,
        [key, extraCb](float v) {
            int iv = static_cast<int>(std::lround(v));
            applyInt(key, iv);
            if (extraCb) extraCb(iv);
        }, std::move(onValueTap)).node;
}

// ============================================================================
// Prototype Buttons (.btn / .btn.primary / .btn.danger) & Preset Chips
// ============================================================================
enum class BtnStyle { Default, Primary, Danger };

CCNode* protoButton(std::string const& text, float w, float h, BtnStyle style,
                    char const* iconName, std::function<void()> onClick) {
    auto acc = accentCol();
    cocos2d::ccColor3B bg = kBgHover;
    cocos2d::ccColor3B border = kBorder;
    cocos2d::ccColor3B fg = kText;
    if (style == BtnStyle::Primary) {
        bg = blend(kBgCard, acc, 0.16f);
        border = blend(kBgCard, acc, 0.50f);
        fg = acc;
    } else if (style == BtnStyle::Danger) {
        bg = blend(kBgCard, kDanger, 0.16f);
        border = blend(kBgCard, kDanger, 0.48f);
        fg = kDanger;
    }

    auto* box = roundBox(w, h, cornerRadiusSm(), bg, 255, border, 255, 1.0f);
    if (!box) return nullptr;

    CCSprite* ic = (iconName && iconName[0]) ? icon(iconName, 13.0f, fg) : nullptr;
    auto* label = lbl(text, FSemi, 11.8f, fg, w - (ic ? 32.0f : 14.0f));
    float lw = label ? label->getContentSize().width * label->getScaleX() : 0.0f;
    float contentW = lw + (ic ? 19.0f : 0.0f);
    float startX = (w - contentW) * 0.5f;

    if (ic) {
        ic->setPosition({startX + 6.5f, h * 0.5f});
        box->addChild(ic, 2);
        startX += 19.0f;
    }
    if (label) {
        label->setAnchorPoint({0.0f, 0.5f});
        label->setPosition({startX, h * 0.5f});
        box->addChild(label, 2);
    }

    auto* menu = CCMenu::create();
    if (menu) {
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setPosition({0.0f, 0.0f});
        menu->setContentSize({w, h});
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({w, h});
        auto cb = std::move(onClick);
        if (auto* item = CCMenuItemExt::createSpriteExtra(hit, [cb](CCObject*) {
            if (cb) cb();
        })) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            menu->addChild(item);
        }
        box->addChild(menu, 4);
    }
    return box;
}

// ============================================================================
// Speed Multiplier presets: user savable, always sorted by value so a new chip
// lands to the left or right of the existing ones instead of at the end.
// ============================================================================
constexpr char const* kSpeedPresetKey = "speedhack.speed.presets";
constexpr char const* kSpeedPresetDefault = "0.25,0.5,0.75,1,1.5,2";
constexpr size_t kSpeedPresetMax = 12;

std::string speedChipText(float v) {
    return model::speedChipLabel(v);
}

std::string speedPresetStore(std::vector<float> const& values) {
    std::string out;
    for (size_t i = 0; i < values.size(); ++i) {
        if (i) out += ',';
        out += fmt::format("{:.2f}", values[i]);
    }
    return out;
}

std::vector<float> loadSpeedPresets() {
    std::vector<float> out;
    auto push = [&out](std::string const& token) {
        try {
            float v = std::round(std::stof(token) * 100.0f) / 100.0f;
            v = std::clamp(v, 0.05f, 5.0f);
            for (float existing : out) {
                if (std::abs(existing - v) < 0.005f) return;
            }
            out.push_back(v);
        } catch (...) {
        }
    };
    auto parse = [&push](std::string const& raw) {
        std::string token;
        for (char c : raw) {
            if (c == ',' || c == ';' || c == ' ' || c == '\t') {
                if (!token.empty()) push(token);
                token.clear();
            } else {
                token += c;
            }
        }
        if (!token.empty()) push(token);
    };
    parse(Config::get().getString(kSpeedPresetKey, kSpeedPresetDefault));
    if (out.empty()) parse(kSpeedPresetDefault);
    std::sort(out.begin(), out.end());
    if (out.size() > kSpeedPresetMax) out.resize(kSpeedPresetMax);
    return out;
}

void saveSpeedPreset(float value) {
    float v = std::clamp(std::round(value * 100.0f) / 100.0f, 0.05f, 5.0f);
    auto list = loadSpeedPresets();
    for (float existing : list) {
        if (std::abs(existing - v) < 0.005f) {
            postToast(fmt::format("{} is already a preset", speedChipText(v)), kTextDim);
            return;
        }
    }
    if (list.size() >= kSpeedPresetMax) {
        postToast("Preset list is full", kWarning);
        return;
    }
    list.push_back(v);
    // Ordering is the whole point: 0.10 saved next to 5.00 belongs left of it.
    std::sort(list.begin(), list.end());
    Config::get().setString(kSpeedPresetKey, speedPresetStore(list));
    Config::get().markDirty();
    postToast(fmt::format("Preset {} saved", speedChipText(v)), kSuccess);
}

// Removes one saved value. The strip keeps at least one chip, so the row can never
// become an empty menu with no way to get back.
void removeSpeedPreset(float value) {
    auto list = loadSpeedPresets();
    if (list.size() <= 1) {
        postToast("Keep at least one preset", kWarning);
        return;
    }
    auto it = std::find_if(list.begin(), list.end(), [value](float v) {
        return std::abs(v - value) < 0.005f;
    });
    if (it == list.end()) return;
    list.erase(it);
    Config::get().setString(kSpeedPresetKey, speedPresetStore(list));
    Config::get().markDirty();
    postToast(fmt::format("Preset {} removed", speedChipText(value)), kTextDim);
}

// ============================================================================
// Speed Multiplier presets: a horizontally scrollable strip
// ----------------------------------------------------------------------------
// 12 saved values do not fit next to each other on a 330 unit card, so the chips
// live in a horizontally scrollable strip, the "+" always sits at the end of the
// strip, and a fixed edit button turns every chip into a delete target (tap one
// to remove it). The strip handles its own touches, so the drawn chip and its hit
// rect are the same rectangle by construction, and a horizontal swipe switches
// off the page's vertical scroll exactly like a slider drag.
// ============================================================================
class SpeedPresetStrip : public cocos2d::CCLayer {
public:
    static SpeedPresetStrip* create(float width, float current,
                                    std::function<void(float)> onPick,
                                    std::function<void(float)> onAdd,
                                    std::function<void(float)> onRemove) {
        auto* ret = new SpeedPresetStrip();
        if (ret && ret->initStrip(width, current, std::move(onPick),
                                  std::move(onAdd), std::move(onRemove))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    float m_w = 300.0f;
    float m_cur = 1.0f;
    bool m_deleteMode = false;
    bool m_tracking = false;
    bool m_dragging = false;
    float m_startX = 0.0f;
    float m_startScroll = 0.0f;
    float m_scroll = 0.0f;
    // Release velocity for the flick: sampled from the strip's own scroll offset, so
    // it works whatever the touch scale is.
    double m_lastSample = 0.0;
    float m_prevScroll = 0.0f;
    float m_vel = 0.0f;

    std::vector<float> m_presets;
    model::SpeedPresetLayout m_layout;
    cocos2d::CCNode* m_strip = nullptr;
    cocos2d::CCNode* m_editHost = nullptr;
    std::function<void(float)> m_onPick;
    std::function<void(float)> m_onAdd;
    std::function<void(float)> m_onRemove;

    bool initStrip(float width, float current,
                   std::function<void(float)> onPick,
                   std::function<void(float)> onAdd,
                   std::function<void(float)> onRemove) {
        if (!cocos2d::CCLayer::init()) return false;
        m_w = std::max(160.0f, width);
        m_cur = current;
        m_onPick = std::move(onPick);
        m_onAdd = std::move(onAdd);
        m_onRemove = std::move(onRemove);

        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, model::kSpeedStripH});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        // Same priority as SliderBar and the Quick Access strip: above the page's
        // ScrollLayer so the horizontal gesture reaches this layer first.
        this->setTouchPriority(-130);

        m_presets = loadSpeedPresets();
        m_layout = model::speedPresetLayout(m_presets.size(), m_w);

        auto* stencil = roundPoly(m_layout.viewW, model::kSpeedStripH, 6.0f, {255, 255, 255});
        if (!stencil) return false;
        auto* clip = CCClippingNode::create(stencil);
        if (!clip) return false;
        clip->setAnchorPoint({0.0f, 0.0f});
        clip->setContentSize({m_layout.viewW, model::kSpeedStripH});
        clip->setPosition({0.0f, 0.0f});
        this->addChild(clip, 1);

        m_strip = cocos2d::CCNode::create();
        if (!m_strip) return false;
        m_strip->setAnchorPoint({0.0f, 0.0f});
        m_strip->setPosition({0.0f, 0.0f});
        clip->addChild(m_strip, 1);

        m_editHost = cocos2d::CCNode::create();
        if (m_editHost) {
            m_editHost->setAnchorPoint({0.0f, 0.0f});
            m_editHost->setContentSize({model::kSpeedStripTailW, model::kSpeedStripH});
            m_editHost->setPosition({m_layout.viewW, 0.0f});
            this->addChild(m_editHost, 3);
        }

        rebuild();
        refreshEditButton();
        return true;
    }

    void rebuild() {
        if (!m_strip) return;
        m_strip->removeAllChildren();
        m_layout = model::speedPresetLayout(m_presets.size(), m_w);
        m_strip->setContentSize({m_layout.contentW, model::kSpeedStripH});

        auto acc = accentCol();
        for (size_t i = 0; i < m_presets.size(); ++i) {
            float v = m_presets[i];
            bool active = std::abs(v - m_cur) < 0.005f;
            auto const& r = m_layout.chips[i];
            cocos2d::ccColor3B border = m_deleteMode ? kDanger
                : (active ? blend(kBgCard, acc, 0.52f) : kBorder);
            cocos2d::ccColor3B fill = m_deleteMode ? blend(kBgCard, kDanger, 0.14f)
                : (active ? blend(kBgCard, acc, 0.16f) : kBgDrawer);
            cocos2d::ccColor3B fg = m_deleteMode ? kDanger : (active ? acc : kTextDim);
            auto* box = roundBox(r.w, r.h, 9.0f, fill, 255, border, 255, 1.0f);
            if (!box) continue;
            box->setPosition({r.x, r.y});
            if (auto* l = lbl(model::speedChipLabel(v), FMonoBold, 10.2f, fg, r.w - 8.0f)) {
                l->setAnchorPoint({0.5f, 0.5f});
                l->setPosition({r.w * 0.5f, r.h * 0.5f});
                box->addChild(l, 2);
            }
            m_strip->addChild(box, 1);
        }

        if (auto* addBox = roundBox(m_layout.add.w, m_layout.add.h, 9.0f,
                                    blend(kBgDrawer, acc, 0.10f), 255,
                                    blend(kBgDrawer, acc, 0.42f), 255, 1.0f)) {
            addBox->setPosition({m_layout.add.x, m_layout.add.y});
            if (auto* pIc = icon("axis_ic_plus.png", 13.0f, acc)) {
                pIc->setPosition({m_layout.add.w * 0.5f, m_layout.add.h * 0.5f});
                addBox->addChild(pIc, 2);
            }
            m_strip->addChild(addBox, 1);
        }

        m_scroll = std::clamp(m_scroll, m_layout.maxScroll(), 0.0f);
        m_strip->setPositionX(m_scroll);
    }

    void refreshEditButton() {
        if (!m_editHost) return;
        m_editHost->removeAllChildren();
        auto const& r = m_layout.deleteBtn;
        auto acc = accentCol();
        cocos2d::ccColor3B border = m_deleteMode ? kDanger : kBorder;
        cocos2d::ccColor3B fill = m_deleteMode ? blend(kBgCard, kDanger, 0.22f) : kBgCard;
        cocos2d::ccColor3B fg = m_deleteMode ? kDanger : kTextDim;
        if (auto* box = roundBox(r.w, r.h, 9.0f, fill, 255, border, 255, 1.0f)) {
            box->setPosition({r.x - m_layout.viewW, r.y});
            // "axis_ic_trash.png" does not exist in resources/ (the family is
            // axis_ic_trash_2), so the button used to draw as an empty accent box.
            if (auto* ic = icon(m_deleteMode ? "axis_ic_check.png" : "axis_ic_trash_2.png", 14.0f, fg)) {
                ic->setPosition({r.w * 0.5f, r.h * 0.5f});
                box->addChild(ic, 2);
            }
            m_editHost->addChild(box, 1);
        }
    }

    void commitScroll(float dx) {
        m_scroll = std::clamp(m_startScroll + dx, m_layout.maxScroll(), 0.0f);
        if (m_strip) m_strip->setPositionX(m_scroll);
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch || !this->isVisible() || !this->isTouchEnabled()) return false;
        if (model::sliderDragActive()) return false;
        auto local = this->convertToNodeSpace(touch->getLocation());
        if (local.y < 0.0f || local.y > model::kSpeedStripH) return false;
        if (local.x < 0.0f || local.x > m_w) return false;

        if (local.x >= m_layout.viewW) {
            // Fixed edit button: switches every chip into a delete target.
            m_deleteMode = !m_deleteMode;
            rebuild();
            refreshEditButton();
            postToast(m_deleteMode ? "Tap a preset to delete it" : "Preset edit mode off",
                      m_deleteMode ? kDanger : kTextDim);
            return true;
        }

        m_tracking = true;
        m_dragging = false;
        m_startX = local.x;
        // A running flick is caught, not fought: read the live offset so the drag
        // starts from where the strip actually is.
        if (m_strip) {
            m_strip->stopAllActions();
            m_scroll = m_strip->getPositionX();
        }
        m_startScroll = m_scroll;
        m_prevScroll = m_scroll;
        m_vel = 0.0f;
        m_lastSample = axisNowSeconds();
        // The swipe owns the gesture: no vertical page scrolling under it.
        setAncestorScrollsEnabled(this, false);
        return true;
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_tracking || !touch) return;
        auto local = this->convertToNodeSpace(touch->getLocation());
        float dx = local.x - m_startX;
        if (std::abs(dx) > 6.0f) m_dragging = true;
        if (!m_dragging) return;
        commitScroll(dx);
        double now = axisNowSeconds();
        double dt = now - m_lastSample;
        if (dt > 0.004) {
            float inst = (m_scroll - m_prevScroll) / static_cast<float>(dt);
            m_vel = m_vel * 0.4f + inst * 0.6f;
            m_prevScroll = m_scroll;
            m_lastSample = now;
        }
    }

    // Ease-out glide from the release velocity, clamped to the strip's own bounds.
    // This is the flick the pages and the sheets get from their ScrollLayer; the
    // strips are hand-rolled layers, so they need it spelled out.
    void startFling() {
        if (!m_strip) return;
        float v = m_vel;
        if (std::abs(v) < 260.0f) return;
        float target = std::clamp(m_scroll + v * 0.24f, m_layout.maxScroll(), 0.0f);
        if (std::abs(target - m_scroll) < 1.5f) return;
        float dist = std::abs(target - m_scroll);
        float dur = std::clamp(dist / std::max(700.0f, std::abs(v)) * 1.8f, 0.18f, 0.55f);
        m_strip->runAction(cocos2d::CCEaseOut::create(
            cocos2d::CCMoveTo::create(dur, {target, 0.0f}), 2.0f));
        m_scroll = target;
    }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_tracking) return;
        bool wasDrag = m_dragging;
        m_tracking = false;
        m_dragging = false;
        setAncestorScrollsEnabled(this, true);
        if (wasDrag) {
            startFling();
            return;
        }
        if (!touch) return;

        auto local = this->convertToNodeSpace(touch->getLocation());
        int idx = model::speedPresetIndexAt(m_layout, {local.x, local.y}, m_scroll);
        if (idx >= 0 && static_cast<size_t>(idx) < m_presets.size()) {
            float v = m_presets[static_cast<size_t>(idx)];
            if (m_deleteMode) {
                if (m_onRemove) m_onRemove(v);
            } else {
                // Paint the pick before telling the shell: the page rebuild waits
                // kSwitchSettleSeconds for the switch animations, and a chip that
                // stays dim for a third of a second reads as a tap that did not land.
                m_cur = v;
                rebuild();
                if (m_onPick) m_onPick(v);
            }
            return;
        }
        if (idx == -1 && m_onAdd) {
            // Read the live multiplier: the slider writes it while dragging.
            m_onAdd(Config::get().getFloat("speedhack.speed", 1.0f));
        }
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        bool wasTracking = m_tracking;
        m_tracking = false;
        m_dragging = false;
        if (wasTracking) setAncestorScrollsEnabled(this, true);
    }
};

CCNode* speedPresetRow(float w, float curSpeed, std::function<void(float)> onPick,
                       std::function<void(float)> onAdd,
                       std::function<void(float)> onRemove) {
    return SpeedPresetStrip::create(w, curSpeed, std::move(onPick),
                                    std::move(onAdd), std::move(onRemove));
}

// ============================================================================
// Prototype Segmented Control (.segmented: #111116 + border + active pill)
// ============================================================================
struct SegOpt {
    std::string label;
    int modeTint = 0; // 0 = accent, 1 = off/neutral, 2 = danger (Record)
};

CCNode* segmentedBar(float w, std::vector<SegOpt> const& opts, int selected,
                     std::function<void(int)> onSelect) {
    constexpr float h = 38.0f;
    auto* host = cocos2d::CCNode::create();
    host->setAnchorPoint({0.0f, 0.0f});
    host->setContentSize({w, h});
    if (opts.empty()) return host;

    if (auto* track = roundBox(w, h, 10.0f, kBgDeep, 255, kBorder, 255, 1.0f)) {
        track->setPosition({0.0f, 0.0f});
        host->addChild(track, 0);
    }

    int count = static_cast<int>(opts.size());
    selected = std::clamp(selected, 0, count - 1);
    float innerW = w - 6.0f;
    float bw = innerW / static_cast<float>(count);
    auto acc = accentCol();

    cocos2d::ccColor3B pillBg = blend(kBgDeep, acc, 0.18f);
    cocos2d::ccColor3B pillBorder = blend(kBgDeep, acc, 0.48f);
    if (opts[selected].modeTint == 2) {
        pillBg = blend(kBgDeep, kDanger, 0.18f);
        pillBorder = blend(kBgDeep, kDanger, 0.50f);
    } else if (opts[selected].modeTint == 1) {
        pillBg = {32, 32, 40};
        pillBorder = {58, 58, 70};
    }

    if (auto* pill = roundBox(bw, h - 6.0f, 7.0f, pillBg, 255, pillBorder, 255, 1.0f)) {
        pill->setPosition({3.0f + static_cast<float>(selected) * bw, 3.0f});
        host->addChild(pill, 2);
    }

    auto* menu = CCMenu::create();
    if (menu) {
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({w, h});
        for (int i = 0; i < count; ++i) {
            bool active = (i == selected);
            cocos2d::ccColor3B col = kTextDim;
            if (active) {
                col = (opts[i].modeTint == 2) ? kDanger : (opts[i].modeTint == 1 ? kText : acc);
            }
            if (auto* l = lbl(opts[i].label, FSemi, 11.5f, col, bw - 8.0f)) {
                l->setAnchorPoint({0.5f, 0.5f});
                l->setPosition({3.0f + static_cast<float>(i) * bw + bw * 0.5f, h * 0.5f});
                host->addChild(l, 3);
            }
            auto* hit = cocos2d::CCNode::create();
            hit->setContentSize({bw, h});
            auto cb = onSelect;
            if (auto* item = CCMenuItemExt::createSpriteExtra(hit, [cb, i](CCObject*) {
                if (cb) cb(i);
            })) {
                item->m_scaleMultiplier = 1.0f;
                item->setAnchorPoint({0.0f, 0.0f});
                item->setPosition({3.0f + static_cast<float>(i) * bw, 0.0f});
                menu->addChild(item);
            }
        }
        host->addChild(menu, 4);
    }
    return host;
}

// ============================================================================
// Quick theme accent row (Quick Theme sheet): six swatches on one line.
// The row hit-tests the finger itself. An invisible menu item sitting on top of a
// drawn circle is the arrangement that made this row look dead on device, and the
// art/inset drift is impossible when the same coordinates draw and hit-test.
// ============================================================================
class AccentSwatchStrip : public cocos2d::CCLayer {
public:
    static AccentSwatchStrip* create(float w, std::string const& labelText) {
        auto* ret = new AccentSwatchStrip();
        if (ret && ret->initStrip(w, labelText)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    static constexpr float kRowH = 36.0f;
    static constexpr float kSw = 27.0f;
    static constexpr float kGap = 8.0f;
    static constexpr int kCount = 6;

    float m_w = 300.0f;
    std::string m_label;
    cocos2d::CCNode* m_art = nullptr;
    int m_pressed = -1;

    float stripStartX() const {
        float total = static_cast<float>(kCount) * kSw + static_cast<float>(kCount - 1) * kGap;
        return m_w - total - 2.0f;
    }
    float swatchX(int i) const { return stripStartX() + static_cast<float>(i) * (kSw + kGap); }
    int indexAt(float x) const {
        for (int i = 0; i < kCount; ++i) {
            float x0 = swatchX(i) - kGap * 0.5f;
            if (x >= x0 && x <= x0 + kSw + kGap) return i;
        }
        return -1;
    }

    bool initStrip(float w, std::string const& labelText) {
        if (!cocos2d::CCLayer::init()) return false;
        m_w = std::max(160.0f, w);
        m_label = labelText;
        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_w, kRowH});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        // Above the sheet's ScrollLayer (-128) so a tap can never be read as a scroll.
        this->setTouchPriority(-131);
        redraw();
        return true;
    }

    void redraw() {
        if (m_art) {
            m_art->removeFromParent();
            m_art = nullptr;
        }
        m_art = cocos2d::CCNode::create();
        if (!m_art) return;
        m_art->setAnchorPoint({0.0f, 0.0f});
        m_art->setContentSize({m_w, kRowH});
        this->addChild(m_art, 1);

        if (auto* l = lbl(m_label, FMed, 11.8f, kTextDim, m_w - 216.0f)) {
            l->setAnchorPoint({0.0f, 0.5f});
            l->setPosition({2.0f, kRowH * 0.5f});
            m_art->addChild(l, 2);
        }

        auto cur = accentCol();
        auto const& list = accentOptions();
        int count = std::min<int>(kCount, static_cast<int>(list.size()));
        for (int i = 0; i < count; ++i) {
            auto col = toC3B(list[static_cast<size_t>(i)].rgb);
            bool active = std::abs(int(col.r) - int(cur.r)) <= 3 &&
                          std::abs(int(col.g) - int(cur.g)) <= 3 &&
                          std::abs(int(col.b) - int(cur.b)) <= 3;
            float x = swatchX(i);
            float y = (kRowH - kSw) * 0.5f;
            auto* art = active
                ? roundBoxSmooth(kSw, kSw, 8.0f, col, 255, {255, 255, 255}, 255, 2.0f)
                : roundBoxSmooth(kSw, kSw, 8.0f, col, 255);
            if (!art) continue;
            art->setPosition({x, y});
            m_art->addChild(art, 2);
            if (active) {
                if (auto* chk = icon("axis_ic_check.png", 12.5f, {16, 16, 20})) {
                    chk->setPosition({x + kSw * 0.5f, y + kSw * 0.5f});
                    m_art->addChild(chk, 3);
                }
            }
        }
    }

    void pick(int idx) {
        auto const& list = accentOptions();
        if (idx < 0 || idx >= static_cast<int>(list.size())) return;
        setAccent(list[static_cast<size_t>(idx)].rgb);
        postToast(fmt::format("Accent: {}", list[static_cast<size_t>(idx)].name),
                  toC3B(list[static_cast<size_t>(idx)].rgb));
        redraw();       // immediate ring, before the deferred rebuild
        afterTheme();   // rebuilds the chrome and the open sheet (deferred)
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch || !this->isVisible() || !this->isTouchEnabled()) return false;
        auto local = this->convertToNodeSpace(touch->getLocation());
        if (local.y < 0.0f || local.y > kRowH) return false;
        m_pressed = indexAt(local.x);
        return m_pressed >= 0;
    }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        int pressed = m_pressed;
        m_pressed = -1;
        if (pressed < 0 || !touch) return;
        auto local = this->convertToNodeSpace(touch->getLocation());
        if (indexAt(local.x) == pressed) pick(pressed);
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override { m_pressed = -1; }
};

CCNode* accentSwatchRow(float w, std::string const& labelText = "Accent Color") {
    return AccentSwatchStrip::create(w, labelText);
}

// ============================================================================
// Prototype Horizontal Swipeable Quick Access Strip (.quick-bar)
// ============================================================================
struct QuickChipDef {
    std::string label;
    std::string key; // empty for Bot Playback special
    bool isBotPlayback = false;
    std::function<std::string()> meta;
};

class HorizontalChipBar : public cocos2d::CCLayer {
public:
    static HorizontalChipBar* create(float viewW, std::vector<QuickChipDef> const& chips) {
        auto* ret = new HorizontalChipBar();
        if (ret && ret->initBar(viewW, chips)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    float m_viewW = 300.0f;
    float m_contentW = 300.0f;
    CCNode* m_strip = nullptr;
    CCClippingNode* m_clip = nullptr;
    bool m_tracking = false;
    bool m_dragging = false;
    float m_startX = 0.0f;
    float m_startStripX = 0.0f;
    double m_lastSample = 0.0;
    float m_prevStripX = 0.0f;
    float m_vel = 0.0f;

    struct ChipHit {
        float x0 = 0.0f;
        float x1 = 0.0f;
        std::function<void()> onTap;
    };
    std::vector<ChipHit> m_hits;
    std::vector<QuickChipDef> m_chips;

    bool initBar(float viewW, std::vector<QuickChipDef> const& chips) {
        if (!cocos2d::CCLayer::init()) return false;
        m_viewW = std::max(80.0f, viewW);
        constexpr float barH = 40.0f;
        constexpr float chipH = 36.0f;
        constexpr float gap = 7.0f;

        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setContentSize({m_viewW, barH});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-129);

        auto* stencil = roundPoly(m_viewW, barH, 4.0f, {255, 255, 255});
        m_clip = CCClippingNode::create(stencil);
        if (!m_clip) return false;
        m_clip->setAnchorPoint({0.0f, 0.0f});
        m_clip->setContentSize({m_viewW, barH});
        m_clip->setPosition({0.0f, 0.0f});
        this->addChild(m_clip, 1);

        m_strip = cocos2d::CCNode::create();
        m_strip->setAnchorPoint({0.0f, 0.0f});
        m_strip->setPosition({0.0f, 0.0f});
        m_clip->addChild(m_strip, 1);

        m_chips = chips;
        rebuild();
        return true;
    }

    // Draws every chip from the live config, and the taps repaint themselves through
    // it. Waiting for the page rebuild (kSwitchSettleSeconds, ~0.5 s) left a tapped
    // chip in its old colour, exactly the dead-button look the speed preset chips had.
    void rebuild() {
        if (!m_strip) return;
        constexpr float chipH = 36.0f;
        constexpr float gap = 7.0f;
        m_strip->removeAllChildren();
        m_hits.clear();
        float const keepX = m_strip->getPositionX();

        auto acc = accentCol();
        float x = 1.0f;
        for (auto const& c : m_chips) {
            bool on = c.isBotPlayback
                ? (Config::get().getInt("replay.state", 0) == 2)
                : Config::get().getBool(c.key, false);

            auto* nameLbl = lbl(c.label, FSemi, 11.8f, on ? acc : kTextDim);
            float nameW = nameLbl ? nameLbl->getContentSize().width * nameLbl->getScaleX() : 40.0f;
            std::string metaTxt = c.meta ? c.meta() : std::string();
            auto* metaLbl = metaTxt.empty() ? nullptr : lbl(metaTxt, FMonoBold, 9.8f, on ? acc : kTextDim);
            float metaW = metaLbl ? (metaLbl->getContentSize().width * metaLbl->getScaleX() + 12.0f) : 0.0f;

            float chipW = 12.0f + 6.0f + 7.0f + nameW + (metaLbl ? (7.0f + metaW) : 0.0f) + 12.0f;

            auto* bg = roundBox(chipW, chipH, chipH * 0.5f,
                on ? blend(kBgCard, acc, 0.14f) : kBgCard, 255,
                on ? blend(kBgCard, acc, 0.50f) : kBorder, 255, 1.0f);
            if (bg) {
                bg->setPosition({x, 2.0f});
                m_strip->addChild(bg, 1);

                float dotD = on ? 7.2f : 6.0f;
                if (auto* dot = disc(dotD, on ? acc : cocos2d::ccColor3B{72, 72, 86})) {
                    dot->setPosition({12.0f, (chipH - dotD) * 0.5f});
                    bg->addChild(dot, 2);
                }
                if (nameLbl) {
                    nameLbl->setAnchorPoint({0.0f, 0.5f});
                    nameLbl->setPosition({25.0f, chipH * 0.5f});
                    bg->addChild(nameLbl, 2);
                }
                if (metaLbl) {
                    if (auto* badge = roundBox(metaW, 18.0f, 9.0f,
                            on ? blend(kBgCard, acc, 0.22f) : cocos2d::ccColor3B{34, 34, 42}, 255)) {
                        badge->setPosition({chipW - metaW - 10.0f, (chipH - 18.0f) * 0.5f});
                        bg->addChild(badge, 2);
                        metaLbl->setAnchorPoint({0.5f, 0.5f});
                        metaLbl->setPosition({metaW * 0.5f, 9.0f});
                        badge->addChild(metaLbl, 1);
                    }
                }
            }

            ChipHit hit;
            hit.x0 = x;
            hit.x1 = x + chipW;
            if (c.isBotPlayback) {
                hit.onTap = [this]() {
                    int cur = Config::get().getInt("replay.state", 0);
                    setReplayMode(cur == 2 ? 0 : 2);
                    rebuild();
                };
            } else {
                std::string k = c.key;
                hit.onTap = [this, k]() {
                    applyBool(k, !Config::get().getBool(k, false));
                    rebuild();
                    afterChange(false);
                };
            }
            m_hits.push_back(std::move(hit));
            x += chipW + gap;
        }
        m_contentW = std::max(m_viewW, x);
        m_strip->setContentSize({m_contentW, 40.0f});
        // A tap must not throw the strip back to its first chip.
        m_strip->setPositionX(std::clamp(keepX, std::min(0.0f, m_viewW - m_contentW), 0.0f));
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!touch || !this->isVisible() || !this->isTouchEnabled()) return false;
        // A slider drag owns the gesture: the quick strip must not start its own
        // horizontal swipe under the same finger. This is the Quick Access half of
        // the slider scroll protection the cards already had.
        if (model::sliderDragActive()) return false;
        auto local = this->convertToNodeSpace(touch->getLocation());
        if (local.x < 0.0f || local.x > m_viewW || local.y < 0.0f || local.y > 40.0f) {
            return false;
        }
        m_tracking = true;
        m_dragging = false;
        m_startX = local.x;
        if (m_strip) m_strip->stopAllActions();
        m_startStripX = m_strip ? m_strip->getPositionX() : 0.0f;
        m_prevStripX = m_startStripX;
        m_vel = 0.0f;
        m_lastSample = axisNowSeconds();
        // The horizontal swipe owns the gesture: the page's vertical ScrollLayer is
        // switched off for its duration, exactly like a slider drag. Without this the
        // 8 px steal limit could start a vertical page scroll under the same finger.
        setAncestorScrollsEnabled(this, false);
        return true;
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_tracking || !touch || !m_strip) return;
        auto local = this->convertToNodeSpace(touch->getLocation());
        float dx = local.x - m_startX;
        if (std::abs(dx) > 6.0f) m_dragging = true;
        if (!m_dragging) return;
        float minX = std::min(0.0f, m_viewW - m_contentW);
        m_strip->setPositionX(std::clamp(m_startStripX + dx, minX, 0.0f));
        double now = axisNowSeconds();
        double dt = now - m_lastSample;
        if (dt > 0.004) {
            float x = m_strip->getPositionX();
            float inst = (x - m_prevStripX) / static_cast<float>(dt);
            m_vel = m_vel * 0.4f + inst * 0.6f;
            m_prevStripX = x;
            m_lastSample = now;
        }
    }

    // Same flick as the speed strip: the Quick Access bar is a hand-rolled layer, so
    // it has to glide to its own clamped target instead of stopping dead.
    void startFling() {
        if (!m_strip) return;
        float v = m_vel;
        if (std::abs(v) < 260.0f) return;
        float minX = std::min(0.0f, m_viewW - m_contentW);
        float target = std::clamp(m_strip->getPositionX() + v * 0.24f, minX, 0.0f);
        if (std::abs(target - m_strip->getPositionX()) < 1.5f) return;
        float dist = std::abs(target - m_strip->getPositionX());
        float dur = std::clamp(dist / std::max(700.0f, std::abs(v)) * 1.8f, 0.18f, 0.55f);
        m_strip->runAction(cocos2d::CCEaseOut::create(
            cocos2d::CCMoveTo::create(dur, {target, m_strip->getPositionY()}), 2.0f));
    }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_tracking) return;
        bool wasDrag = m_dragging;
        m_tracking = false;
        m_dragging = false;
        setAncestorScrollsEnabled(this, true);
        if (wasDrag) {
            startFling();
            return;
        }
        if (touch && m_strip) {
            auto local = this->convertToNodeSpace(touch->getLocation());
            float stripLocalX = local.x - m_strip->getPositionX();
            for (auto const& h : m_hits) {
                if (stripLocalX >= h.x0 && stripLocalX <= h.x1) {
                    // Copy first: the handler repaints the chips, which replaces m_hits
                    // while this loop still holds a reference into it.
                    auto tap = h.onTap;
                    if (tap) tap();
                    break;
                }
            }
        }
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        bool wasTracking = m_tracking;
        m_tracking = false;
        m_dragging = false;
        if (wasTracking) setAncestorScrollsEnabled(this, true);
    }
};

// ============================================================================
// 2-Column Adaptive Card Grid (matches CSS .cards { grid-template-columns: 1fr 1fr })
// ============================================================================
class CardGrid {
public:
    CardGrid(Column* parentCol, float totalW)
        : m_parent(parentCol), m_totalW(totalW), m_halfW((totalW - kGap) * 0.5f) {}

    float halfW() const { return m_halfW; }
    float fullW() const { return m_totalW; }

    void addHalf(Card* c) {
        if (!c) return;
        c->build();
        if (!m_pendingLeft) {
            m_pendingLeft = c;
        } else {
            flushPair(m_pendingLeft, c);
            m_pendingLeft = nullptr;
        }
    }

    void addSpan2(Card* c) {
        if (!c) return;
        flush();
        c->build();
        m_parent->add(c, c->getContentSize().height, kGap);
    }

    void flush() {
        if (m_pendingLeft) {
            auto* row = cocos2d::CCNode::create();
            float h = m_pendingLeft->getContentSize().height;
            row->setAnchorPoint({0.0f, 0.0f});
            row->setContentSize({m_totalW, h});
            m_pendingLeft->setAnchorPoint({0.0f, 0.0f});
            m_pendingLeft->setPosition({0.0f, 0.0f});
            row->addChild(m_pendingLeft);
            m_parent->add(row, h, kGap);
            m_pendingLeft = nullptr;
        }
    }

private:
    void flushPair(Card* left, Card* right) {
        float lh = left->getContentSize().height;
        float rh = right->getContentSize().height;
        float rowH = std::max(lh, rh);
        auto* row = cocos2d::CCNode::create();
        row->setAnchorPoint({0.0f, 0.0f});
        row->setContentSize({m_totalW, rowH});
        // Align both cards to the TOP of the row (CSS align-items: start)
        left->setAnchorPoint({0.0f, 0.0f});
        left->setPosition({0.0f, rowH - lh});
        row->addChild(left);
        right->setAnchorPoint({0.0f, 0.0f});
        right->setPosition({m_halfW + kGap, rowH - rh});
        row->addChild(right);
        m_parent->add(row, rowH, kGap);
    }

    Column* m_parent = nullptr;
    float m_totalW = 700.0f;
    float m_halfW = 344.5f;
    Card* m_pendingLeft = nullptr;
};

// ============================================================================
// 9 Mobile Sections & Complete Module Catalog
// ============================================================================
struct SectionDef {
    char const* id;
    char const* label;
    char const* title;
    char const* sub;
    char const* iconName;
};

std::vector<SectionDef> const& sections() {
    static std::vector<SectionDef> const defs = {
        {"home",      "Home",     "Home",             "Quick access and core controls",       "axis_ic_home.png"},
        {"gameplay",  "Gameplay", "Gameplay",         "Safety, practice and collisions",      "axis_ic_target.png"},
        {"speedhack", "Speed",    "Speedhack",        "Speed, TPS and Frame Stepper",         "axis_ic_gauge.png"},
        {"bot",       "Bot",      "Bot & Macros",     "Recording, replay and library",        "axis_ic_bot.png"},
        // Input sits right after Bot: below the top of the rail, not at its bottom.
        {"input",     "Input",    "Input Buffer",     "Landing buffer, early-click prediction and hold", "axis_ic_input_buffer.png"},
        {"cosmetic",  "Cosmetic", "Cosmetic",         "Visual clarity and player style",      "axis_ic_sparkles.png"},
        {"creator",   "Creator",  "Creator",          "Editor tools and bypasses",            "axis_ic_wrench.png"},
        {"bypass",    "Bypass",   "Bypass",           "Client unlocks and limits",            "axis_ic_shield_check.png"},
        {"labels",    "Labels",   "HUD Labels",       "Show, hide and style every HUD label",  "axis_ic_list.png"},
        {"interface", "UI",       "Interface",        "Theme, animations, widgets and keybinds", "axis_ic_sliders_horizontal.png"}
    };
    return defs;
}

struct CatalogEntry {
    char const* label;
    char const* key;
    int section;
    char const* desc;
    char const* parentKey = nullptr;
};

std::vector<CatalogEntry> const& catalog() {
    static std::vector<CatalogEntry> const entries = {
        // Gameplay
        {"Noclip", "level.noclip", 1, "Ignore lethal collisions"},
        {"Noclip Limits", "level.noclip_limits", 1, "Auto reset on accuracy or deaths"},
        {"Complete on 0 Deaths", "level.noclip.complete_on_0_deaths", 1, "Complete cleanly with 0 noclip hits", "level.noclip"},
        {"Red Tint on Death", "level.noclip.tint", 1, "Red flash when colliding with hazards", "level.noclip"},
        {"Safe Mode", "cheat_safety.safe_mode", 1, "Blocks progress saving"},
        {"Auto Safe Mode", "cheat_safety.auto_safe_mode", 1, "Auto protection with gameplay mods"},
        {"Practice Music Sync", "level.practice_music", 1, "Original song in Practice Mode"},
        {"StartPos Switcher", "level.startpos_switcher", 1, "Cycle StartPos quickly"},
        {"Show Touch Arrows", "level.startpos_switcher.classic_ui", 1, "On-screen < > StartPos arrows", "level.startpos_switcher"},
        {"Smart StartPos", "level.smart_startpos", 1, "Restores gamemode, speed and size", "level.startpos_switcher"},
        {"Reset Camera", "cosmetic.startpos_reset_camera", 1, "Resets camera zoom and offset", "level.startpos_switcher"},
        {"Show Hitboxes", "level.show_hitboxes", 1, "Draw solid, hazard and player boxes"},
        {"Show on Death", "level.show_hitboxes_on_death", 1, "Show hitboxes on death", "level.show_hitboxes"},
        {"Hitbox Trail", "level.show_hitboxes_trail", 1, "Persistent hitbox trail", "level.show_hitboxes"},
        {"Show Trajectory", "level.show_trajectory", 1, "Predict wave and ship path"},
        {"Show Triggers", "level.show_triggers", 1, "Highlight trigger objects"},
        {"Coins in Practice", "level.collect_coins_practice", 1, "Collect coins in Practice"},
        {"0% Practice Complete", "level.0_practice_complete", 1, "Complete from 0% in Practice"},
        {"Confirm Exit", "level.confirm_exit", 1, "Confirm before leaving level"},
        {"Confirm Reset", "level.confirm_reset", 1, "Confirm before restarting"},
        {"Confirm Practice", "level.confirm_practice", 1, "Confirm entering Practice"},
        {"Auto Clicker", "level.auto_clicker", 1, "Timed automatic clicks"},
        {"Auto Kill", "level.auto_kill", 1, "Auto reset at percentage"},
        {"Random Seed", "level.random_seed", 1, "Deterministic physics seed"},
        {"No Collision", "level.no_collision", 1, "Disable collision categories"},
        {"Force Platformer", "level.force_platformer", 1, "Force platformer controls"},
        {"All Modes Platformer", "level.all_modes_platformer", 1, "Unlock wave/swing in platformer"},
        {"Respawn Time", "level.respawn_time", 1, "Custom or instant respawn delay"},
        {"Instant Complete", "level.instant_complete", 1, "Finish the level instantly"},
        {"Jump Hack", "level.jump_hack", 1, "Jump in every gamemode"},
        {"Shipcopter", "level.shipcopter", 1, "Ship and UFO fly like a copter"},
        {"Checkpoint Limit Bypass", "level.checkpoint_limit_bypass", 1, "Unlimited checkpoints in Practice"},
        {"Replay Last Checkpoint", "level.replay_last_checkpoint", 1, "Resume from the last checkpoint"},
        {"Auto Pickup Coins", "level.auto_pickup_coins", 1, "Collect every coin automatically"},
        {"Auto Song Download", "level.auto_song_download", 1, "Download custom songs on load"},
        {"Pause During Complete", "level.pause_during_complete", 1, "Allow pausing on the endscreen"},
        {"Allow Pause Buffering", "level.allow_pause_buffering", 1, "Buffer inputs while paused"},
        {"Confirm Full Reset", "level.confirm_full_reset", 1, "Ask before a full reset"},
        {"Confirm Normal", "level.confirm_normal", 1, "Confirm the normal restart"},

        // Speedhack
        {"Speedhack", "speedhack.enabled", 2, "Modify game engine speed"},
        {"Audio Pitch Sync", "speedhack.audio", 2, "Sync FMOD pitch with speed"},
        {"Gameplay Only", "speedhack.gameplay_only", 2, "Apply speedhack only in levels"},
        {"Classic Mode", "speedhack.classic", 2, "Classic speedhack without pitch"},
        {"TPS Bypass", "display.physics_tps", 2, "Unlock physics tickrate"},
        {"Lock Physics Delta", "display.lock_delta", 2, "Stabilize physics step delta"},
        {"Frame Stepper", "level.frame_stepper", 2, "Advance one frame at a time"},
        {"Floating Step Button", "level.frame_stepper.floating_btn", 2, "On-screen +1f touch button", "level.frame_stepper"},
        {"Hold to Advance", "level.frame_stepper.hold_advance", 2, "Hold +1f to step continuously", "level.frame_stepper"},
        {"Click Between Frames", "level.cbf", 2, "Sub-tick input precision"},

        // Bot
        {"Block Inputs", "replay.block_inputs", 3, "Ignore touch inputs during replay"},
        {"Allow Randomness", "replay.allow_randomness", 3, "Allow physics RNG variance"},
        {"Auto-Save Macro", "replay.auto_save", 3, "Save automatically when recording stops"},
        {"Macro Status Label", "status.replay_state", 3, "Show Bot state in HUD"},

        // Cosmetic
        {"Layout Mode", "level.show_layout", 5, "Hide decorations and background"},
        {"Hide Particles", "cosmetic.no_particles", 5, "Remove particles for cleaner FPS"},
        {"No Pulse", "cosmetic.no_pulse", 5, "Disable audio object pulsing"},
        {"No Glow", "cosmetic.no_glow", 5, "Remove object glow"},
        {"No Shaders", "cosmetic.no_shaders", 5, "Disable camera shaders"},
        {"Hide Attempts", "interface.hide_attempt", 5, "Hide attempt label in game"},
        {"Hide Pause Button", "cosmetic.hide_pause_button", 5, "Hide the pause button"},
        {"Solid Wave Trail", "cosmetic.solid_wave_trail", 5, "Solid wave trail without fading"},
        {"No Wave Trail", "cosmetic.no_wave_trail", 5, "Remove wave trail"},
        {"Trail Always On", "cosmetic.trail_always_on", 5, "Keep regular trail visible"},
        {"Hide Player", "cosmetic.hide_player", 5, "Make the player invisible"},
        {"Accurate Percentage", "cosmetic.accurate_percentage", 5, "Decimal percentage display"},
        {"No Death Effect", "cosmetic.no_death_effect", 5, "Skip death explosion"},
        {"No Camera Zoom", "cosmetic.no_camera_zoom", 5, "Disable camera zoom triggers"},
        {"No Shake", "cosmetic.no_shake", 5, "Disable camera shake"},
        {"No Particles Classic", "cosmetic.no_particles_classic", 5, "Remove classic-mode particles"},
        {"No End Shake", "cosmetic.no_end_shake", 5, "Remove the endscreen shake"},
        {"No Respawn Flash", "cosmetic.no_respawn_flash", 5, "Skip the respawn flash"},
        {"No Circle Effect", "cosmetic.no_circle_effect", 5, "Remove portal circle effects"},
        {"No Orb Ring", "cosmetic.no_orb_ring", 5, "Hide the orb activation ring"},
        {"No Portal Circle", "cosmetic.no_portal_circle", 5, "Hide the portal circle"},
        {"No Portal Lightning", "cosmetic.no_portal_lightning", 5, "Remove portal lightning"},
        {"No Wave Pulse", "cosmetic.no_wave_pulse", 5, "Disable the wave pulse"},
        {"No Trail Behind Wave", "cosmetic.no_trail_behind_wave", 5, "Keep the trail above the wave"},
        {"Stop Triggers on Death", "cosmetic.stop_triggers_on_death", 5, "Stop trigger effects on death"},
        {"No Trail", "cosmetic.no_trail", 5, "Remove the player trail"},
        {"No Ghost Trail", "cosmetic.no_ghost_trail", 5, "Remove the ghost trail"},
        {"No Dash Fire", "cosmetic.no_dash_fire", 5, "Remove dash fire"},
        {"No Robot Fire", "cosmetic.no_robot_fire", 5, "Remove robot fire"},
        {"No Spider Dash", "cosmetic.no_spider_dash", 5, "Remove spider dash effects"},
        {"No Swing Fire", "cosmetic.no_swing_fire", 5, "Remove swing fire"},
        {"Player on Top", "cosmetic.player_on_top", 5, "Draw the player above objects"},
        {"Player 1 on Top", "cosmetic.player_1_on_top", 5, "Draw Player 1 above Player 2"},
        {"Show Total Attempts", "cosmetic.show_total_attempts", 5, "Show total attempts on the endscreen"},
        {"No New Best Popup", "cosmetic.no_new_best_popup", 5, "Skip the new-best popup"},
        {"No Mirror", "cosmetic.no_mirror", 5, "Disable mirror mode"},
        {"Wave Pulse Size", "cosmetic.wave_pulse_size", 5, "Custom wave trail width"},

        // Creator
        {"Copy Hack", "creator.copy_hack", 6, "Copy online levels without password"},
        {"Verify Bypass", "creator.verify_hack", 6, "Publish levels without verifying"},
        {"Level Edit", "creator.level_edit", 6, "Edit any online level"},
        {"Custom Object Bypass", "creator.custom_object_bypass", 6, "No custom object limit"},
        {"Default Song Bypass", "creator.default_song_bypass", 6, "Allow default songs"},
        {"Smooth Editor Trail", "creator.smooth_editor_trail", 6, "Smooth playtest trail in editor"},
        {"Free Scroll", "creator.free_scroll", 6, "Scroll past editor bounds"},
        {"Hide Editor Grid", "creator.hide_grid", 6, "Hide grid in level editor"},
        {"Hide Editor UI", "creator.hide_ui", 6, "Hide editor interface"},
        {"Toolbox Bypass", "creator.toolbox_button_bypass", 6, "Unlock toolbox limits"},
        {"No Copy Mark", "creator.no_c_mark", 6, "Hide the copied-level mark"},

        // Bypass
        {"Unlock All Icons", "bypass.unlock_icons", 7, "Unlock all icons, trails and colors"},
        {"Unlock All Levels", "bypass.main_levels", 7, "Unlock all official levels"},
        {"Music Unlocker", "bypass.music_unlocker", 7, "Unlock custom song slots"},
        {"Unlock Shops", "bypass.unlock_shops", 7, "Unlock all shops"},
        {"Unlock Vaults", "bypass.unlock_vaults", 7, "Unlock all vaults"},
        {"Slider Limit Bypass", "bypass.slider_limit", 7, "Values past slider limits"},
        {"Text Length Bypass", "bypass.text_length", 7, "Bypass text length limits"},
        {"Anticheat Bypass", "bypass.anti_kick", 7, "Prevent automatic level kicks"},
        {"Challenge Bypass", "bypass.challenge", 7, "Unlock Vault Challenge"},
        {"Keymaster Bypass", "bypass.keymaster", 7, "Unlock Keymaster doors"},
        {"Fast Chests", "universal.fast_chests", 7, "Speed up the chest animation"},
        {"Treasure Room", "bypass.treasure_room", 7, "Unlock the Treasure Room"},

        // Interface & Controls / HUD
        {"Floating Button", "home.floating_button", 9, "Show draggable Axis FAB"},
        {"Snap to Edge", "home.floating_button.snap_to_edge", 9, "Magnetic snap to screen sides"},
        {"FAB In Gameplay", "home.floating_button.show_in_level", 9, "Show FAB inside levels"},
        {"FAB In Editor", "home.floating_button.show_in_editor", 9, "Show FAB in level editor"},
        {"Lock FAB Position", "home.floating_button.allow_drag", 9, "Disable FAB dragging"},
        {"Show Bottom Bar", "interface.show_bottom_bar", 9, "Keep the in-level bottom bar visible"},
        {"Hide Endscreen Cheats", "interface.hide_endscreen_cheats", 9, "Hide the cheat dot on the endscreen"},
        {"Hide Endscreen Extras", "interface.hide_endscreen_extras", 9, "Hide extra endscreen elements"},
        {"Hide Menu Snow", "interface.hide_menu_snow", 9, "Remove snow from the main menu"},
        {"Hide Iconic on Pause", "interface.hide_pause_iconic", 9, "Hide the Iconic overlay on pause"},
        {"Hide RobsVault Shortcut", "interface.hide_robsvault", 9, "Hide the RobsVault shortcut"},
        {"Allow Low Volume", "universal.allow_low_volume", 9, "Allow volume below the game minimum"},
        {"Compact Lists", "universal.compact_lists", 9, "Tighter level and comment lists"},
        {"Main Menu Play", "universal.main_menu_play", 9, "Control the main-menu icon"},
        {"No Music Fade Out", "universal.no_music_fade_out", 9, "Keep menu music at full volume"},
        {"No Transition", "universal.no_transition", 9, "Skip scene transitions"},
        {"Transparent Lists", "universal.transparent_lists", 9, "Transparent list backgrounds"},
        {"Safe Mode Popup", "cheat_safety.safe_mode_popup", 9, "Warn when Safe Mode is about to trip"},
        {"Disable in Editor", "keybinds.disable_in_editor", 9, "Ignore keybinds inside the editor"},
        {"FPS Counter", "status.fps", 0, "Show live FPS in HUD"},
        {"CPS / Clicks", "status.cps", 0, "Show clicks per second in HUD"},
        {"Best Run", "status.best_run", 0, "Show session best percentage"},
        {"Noclip Accuracy Label", "status.noclip_accuracy", 0, "Show Noclip accuracy label"},
        {"Hide All Labels", "status.hide", 8, "Hide all HUD labels"},
        {"Percentage", "status.percentage", 8, "Show the level percentage label"},
        {"Attempts", "status.attempts", 8, "Show the attempts label"},
        {"Jumps", "status.jumps", 8, "Show the jumps label"},
        {"Noclip Deaths", "status.noclip_deaths", 8, "Show Noclip deaths"},
        {"Level Time", "status.level_time", 8, "Show the level timer"},
        {"Testmode", "status.testmode", 8, "Show the Testmode label"},
        {"Hide Recording Label", "status.hide_recording_label", 8, "Hide the Recording tag"},

        // Input Buffer (declared input assist)
        {"Input Buffer", "level.input_buffer", 4, "Hold an early tap until it is safe"},
        {"Buffer Window", "level.input_buffer.window_tier", 4, "2, 4, 8, 16 ticks or custom"},
        {"Custom Buffer Window", "level.input_buffer.window", 4, "Window in ticks when set to Custom"},
        {"Ground Strategy", "level.input_buffer.ground", 4, "Off, landing buffer with prediction"},
        {"Flight Strategy", "level.input_buffer.flight", 4, "Off, minimum hold or predictive"}
    };
    return entries;
}


std::string formatWithCommas(size_t n) {
    std::string s = std::to_string(n);
    int insertPos = static_cast<int>(s.length()) - 3;
    while (insertPos > 0) {
        s.insert(static_cast<size_t>(insertPos), ",");
        insertPos -= 3;
    }
    return s;
}

} // anonymous namespace

// ============================================================================
// MobileShell Popup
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
    void onExit() override;

protected:
    bool m_closing = false;
    bool m_closed = false;
    int m_section = 0;
    int m_tabDir = 1; // +1 down, -1 up
    float m_scale = 1.0f;
    float m_tick = 0.0f;
    float m_metroPhase = 0.0f;

    cocos2d::CCLayerColor* m_scrim = nullptr;
    cocos2d::CCNode* m_stageRoot = nullptr;   // 840x430 scaled node centered in Popup
    cocos2d::CCNode* m_windowRoot = nullptr;  // 808x410 rounded overlay at (16, 10)
    cocos2d::CCNode* m_windowBg = nullptr;

    // Navigation Rail
    CCNode* m_railRoot = nullptr;
    CCNode* m_railScroll = nullptr;
    CCNode* m_railIndicator = nullptr;
    std::vector<float> m_railItemY;
    std::vector<CCSprite*> m_railIcons;
    std::vector<CCLabelBMFont*> m_railLabels;
    CCNode* m_railBotDot = nullptr;
    CCNode* m_statusBtnHost = nullptr;
    CCLabelBMFont* m_statusLbl = nullptr;
    std::array<int, 3> m_statusCol = {-1, -1, -1};
    int m_lastBotDotMode = -1;

    // Topbar
    CCNode* m_topbarRoot = nullptr;
    CCLabelBMFont* m_title = nullptr;
    CCLabelBMFont* m_subtitle = nullptr;
    CCNode* m_themeBtnHost = nullptr;
    CCNode* m_profilesBtnHost = nullptr;
    CCNode* m_safeBtnHost = nullptr;
    CCNode* m_favBtnHost = nullptr;

    // Content
    CCNode* m_content = nullptr;
    ScrollLayer* m_scroll = nullptr;
    // Last page offset, sampled every frame. A ScrollLayer that is still settling can
    // report a positive (overscrolled) position for one frame; remembering the last
    // real offset keeps a rebuild from reading that transient and resetting the page.
    float m_pageScroll = 0.0f;

    // Live Speedhack Metronome refs (valid only on Speedhack tab)
    geode::WeakRef<CCNode> m_metroPulse;
    geode::WeakRef<CCLabelBMFont> m_metroReadout;
    std::array<geode::WeakRef<CCDrawNode>, 8> m_metroLeds;
    float m_metroTrackW = 280.0f;
    int m_lastMetroLed = -1;

    // Live Bot Transport refs (valid only on Bot tab)
    geode::WeakRef<CCLabelBMFont> m_botFrameLbl;
    geode::WeakRef<CCDrawNode> m_botProgressFill;
    float m_botProgressRatio = -1.0f;

    // Telemetry Bar
    CCNode* m_teleRoot = nullptr;
    CCDrawNode* m_teleDot = nullptr;
    CCLabelBMFont* m_teleLiveLbl = nullptr;
    CCLabelBMFont* m_teleFpsLbl = nullptr;
    CCLabelBMFont* m_teleCpsLbl = nullptr;
    CCLabelBMFont* m_teleBestLbl = nullptr;
    std::array<int, 3> m_teleCol = {-1, -1, -1};

    // Slide-over Sheets (1=Search top, 2=Theme right, 3=Profiles right, 4=Status left)
    CCNode* m_sheetRoot = nullptr;
    geode::WeakRef<CCNode> m_sheetPanel;
    geode::WeakRef<CCLayerColor> m_sheetDim;
    cocos2d::CCPoint m_sheetFrom{0.0f, 0.0f};
    int m_sheetKind = 0;
    bool m_sheetRebuildQueued = false;
    bool m_contentDirty = false;
    int m_searchFilter = 0; // 0=All, 1=Active, 2=Gameplay, 3=Speed, 4=Bot, 5=Cosmetic, 6=Creator, 7=Bypass
    std::string m_query;
    geode::WeakRef<TextInput> m_searchInput;
    geode::WeakRef<ScrollLayer> m_searchScroll;
    geode::WeakRef<CCNode> m_searchFiltersHost;

    // Top-center Toast
    CCNode* m_toast = nullptr;

    // Undo chip for the last row toggle (4.5 s), drawn under the toast.

    // Page offset restored once when the shell reopens on the remembered page.
    float m_pendingScroll = 0.0f;
    int m_pendingSection = -1;

    // Open Drawers
    std::set<std::string> m_openDrawers;

    bool initShell();
    void update(float dt) override;

    float computeScale() const;
    void applyShellScale(float s);

    void rebuildWindowBg();
    void buildRail();
    void buildTopbar();
    void buildTelemetry();

    void selectSection(int idx, bool animate = true);
    void rebuildContent(bool animate, bool keepScroll);
    void refreshRail(bool animateIndicator);
    void refreshTopbarStates();
    void refreshTelemetry();
    void refreshChrome();

    bool isDrawerOpen(std::string const& key) const;
    void toggleDrawer(std::string const& key);
    void addToggle(Card* card, char const* label, char const* key, char const* desc,
                   bool hasDrawer = false, bool inverted = false, bool showDivider = true,
                   std::function<void(bool)> onAfter = nullptr);
    void addNoclipDrawer(Card* card, std::string const& drawerId);
    void addHitboxDrawer(Card* card, std::string const& drawerId);

    void buildHome(Column* col, float w);
    void buildGameplay(Column* col, float w);
    void buildSpeed(Column* col, float w);
    void buildBot(Column* col, float w);
    void buildCosmetic(Column* col, float w);
    void buildCreator(Column* col, float w);
    void buildBypass(Column* col, float w);
    void buildInterface(Column* col, float w);
    void buildLabels(Column* col, float w);
    void buildInput(Column* col, float w);

    void openSheet(int kind);
    void closeSheet(bool animate = true);
    void sheetSlideOutFinished(cocos2d::CCNode* sender);
    void refreshSearchFilters();
    void refreshSearchResults();
    void fillSearch(CCNode* body, float w);
    void fillTheme(CCNode* body, float w);
    void fillProfiles(CCNode* body, float w);
    void fillActive(CCNode* body, float w);
    void fillFavourites(CCNode* body, float w);
    void layoutTelemetry();
    void disableAllActiveModules();
    void scheduleActiveSheetRebuild(bool waitForSwitch = true);
    void rebuildSheetAfterSwitch(cocos2d::CCNode* sender);
    void schedulePageRebuildAfterSwitch(bool waitForSwitch = true);
    void rebuildPageAfterSwitch(cocos2d::CCNode* sender);
    void applyBuiltInProfile(int idx);
    void showToast(std::string const& text, cocos2d::ccColor3B col);
    void toastFinished(cocos2d::CCNode* sender);

    // Undo chip: shown by every row toggle, tap reverts the last bool.
};

namespace {

MobileShell* s_shell = nullptr;

float mainAreaX() { return kRailW; }
float mainAreaW() { return kWinW - kRailW; } // 736
float contentX()  { return kRailW + kPadX; }
float contentW()  { return mainAreaW() - kPadX * 2.0f; } // 708
float contentY()  { return kTeleH; }
float contentH()  { return kWinH - kTopH - kTeleH; } // 336

} // anonymous namespace

// ============================================================================
// Scaling (840 x 430 design units -> screen points)
// ============================================================================
float MobileShell::computeScale() const {
    auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
    if (win.width < 20.0f || win.height < 20.0f) return 0.6f;
    float s = std::min(win.width / kDesignW, win.height / kDesignH);
    return std::clamp(s, 0.30f, 4.0f);
}

void MobileShell::applyShellScale(float s) {
    m_scale = s;
    auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
    if (m_scrim) {
        m_scrim->setContentSize(win);
        m_scrim->setPosition({(m_size.width - win.width) * 0.5f, (m_size.height - win.height) * 0.5f});
    }
    if (m_stageRoot) {
        m_stageRoot->setScale(s);
        m_stageRoot->setPosition({(m_size.width - kDesignW * s) * 0.5f,
                                  (m_size.height - kDesignH * s) * 0.5f});
    }
}

// ============================================================================
// Frame pacing: while the shell is open it asks the director for at least 120 Hz
// pacing (a 120 Hz panel then really paints 120 frames a second instead of the
// 60/30 the game happened to be running at). Live gameplay is never touched, and
// the game's own interval is put back on every teardown path.
// ============================================================================
namespace {

template <typename T, typename = void>
struct HasAnimationInterval : std::false_type {};
template <typename T>
struct HasAnimationInterval<T, std::void_t<decltype(std::declval<T&>().getAnimationInterval())>>
    : std::true_type {};

double s_savedAnimInterval = 1.0 / 60.0;
bool s_menuPacing = false;

void raiseMenuFramePacing() {
    if (s_menuPacing) return;
    auto* dir = cocos2d::CCDirector::sharedDirector();
    if (!dir) return;
    // Never re-pace a running attempt: the shell can be opened over live gameplay,
    // and changing the frame interval there would change the run itself.
    if (auto* pl = PlayLayer::get()) {
        if (!pl->m_isPaused && !pl->m_hasCompletedLevel && !pl->getChildByType<EndLevelLayer>(0)) {
            return;
        }
    }
    double current = 1.0 / 60.0;
    if constexpr (HasAnimationInterval<cocos2d::CCDirector>::value) {
        current = static_cast<double>(dir->getAnimationInterval());
    }
    if (!(current > 0.0)) current = 1.0 / 60.0;
    s_savedAnimInterval = current;
    double target = std::min(current, 1.0 / 120.0);
    if (target >= current) return;
    dir->setAnimationInterval(target);
    s_menuPacing = true;
}

void restoreMenuFramePacing() {
    if (!s_menuPacing) return;
    s_menuPacing = false;
    if (auto* dir = cocos2d::CCDirector::sharedDirector()) {
        // Restore the live FPS setting, not just the value captured on open: the FPS
        // bypass only writes the director interval when its own cached values change,
        // so putting back a stale interval after the user picked another rate in the
        // menu would leave the game stuck at the pre-menu cap.
        double restore = s_savedAnimInterval;
        auto const& fast = Config::get().fast();
        if (fast.unlockFps && fast.targetFps > 0) {
            restore = 1.0 / static_cast<double>(fast.targetFps);
        }
        dir->setAnimationInterval(restore);
    }
}

} // anonymous namespace

// ============================================================================
// Shell Init & Chrome
// ============================================================================
bool MobileShell::initShell() {
    auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
    m_scale = computeScale();
    if (!Popup::init(win.width, win.height)) return false;
    s_shell = this;
    // The shell covers the whole window: keep the in-game ball off it.
    MobileUI::get().setFloatingButtonHidden(true);

    // Replace Popup's default opaque box & dim with prototype scrim
    if (m_bgSprite) m_bgSprite->setVisible(false);
    if (m_closeBtn) m_closeBtn->setVisible(false);
    this->setOpacity(0);

    // Tap-outside Scrim (rgba(5, 5, 6, 0.56))
    m_scrim = cocos2d::CCLayerColor::create({kStageBg.r, kStageBg.g, kStageBg.b, 143},
        win.width, win.height);
    if (m_scrim) {
        m_scrim->setAnchorPoint({0.0f, 0.0f});
        m_scrim->setPosition({0.0f, 0.0f});
        m_mainLayer->addChild(m_scrim, 0);
    }

    // Design-space container (840 x 430 centered in screen)
    m_stageRoot = cocos2d::CCNode::create();
    if (!m_stageRoot) return false;
    m_stageRoot->setAnchorPoint({0.0f, 0.0f});
    m_stageRoot->setContentSize({kDesignW, kDesignH});
    m_mainLayer->addChild(m_stageRoot, 2);

    // Tap-outside dismiss zones around the 808 x 410 overlay
    if (auto* scrimMenu = CCMenu::create()) {
        scrimMenu->setAnchorPoint({0.0f, 0.0f});
        scrimMenu->setPosition({0.0f, 0.0f});
        scrimMenu->setContentSize({kDesignW, kDesignH});
        auto addZone = [&](float zx, float zy, float zw, float zh) {
            if (zw <= 0.5f || zh <= 0.5f) return;
            auto* hit = cocos2d::CCNode::create();
            hit->setContentSize({zw, zh});
            if (auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
                if (this->m_sheetKind != 0) this->closeSheet();
                else this->closeNow();
            })) {
                item->m_scaleMultiplier = 1.0f;
                item->setAnchorPoint({0.0f, 0.0f});
                item->setPosition({zx, zy});
                scrimMenu->addChild(item);
            }
        };
        addZone(0.0f, 0.0f, kDesignW, kInsetY);
        addZone(0.0f, kDesignH - kInsetY, kDesignW, kInsetY);
        addZone(0.0f, kInsetY, kInsetX, kWinH);
        addZone(kDesignW - kInsetX, kInsetY, kInsetX, kWinH);
        m_stageRoot->addChild(scrimMenu, 0);
    }

    // Main Overlay Window (808 x 410, centered inside 840 x 430)
    m_windowRoot = cocos2d::CCNode::create();
    if (!m_windowRoot) return false;
    m_windowRoot->setAnchorPoint({0.5f, 0.5f});
    m_windowRoot->setContentSize({kWinW, kWinH});
    m_windowRoot->setPosition({kDesignW * 0.5f, kDesignH * 0.5f});
    m_stageRoot->addChild(m_windowRoot, 2);

    rebuildWindowBg();
    buildRail();
    buildTopbar();
    buildTelemetry();

    m_content = cocos2d::CCNode::create();
    if (!m_content) return false;
    m_content->setAnchorPoint({0.0f, 0.0f});
    m_content->setContentSize({contentW(), contentH()});
    m_content->setPosition({contentX(), contentY()});
    m_windowRoot->addChild(m_content, 4);

    applyShellScale(m_scale);

    // Wire live refresh callbacks
    s_afterChange = [this](bool waitForSwitch) {
        this->refreshRail(false);
        this->refreshTelemetry();
        // Deferred: rebuilding the sheet destroys the menu that is still dispatching
        // this callback, and the rebuild must keep the panel in place.
        this->scheduleActiveSheetRebuild(waitForSwitch);
        if (this->m_section == 0 || this->m_section == 2 || this->m_section == 3 ||
            this->m_section == 4) {
            // Never rebuild the page from inside a CCMenu callback: the row, the switch
            // and the menu item that fired are all freed while cocos is still walking
            // them. A switch row also needs the extra wait so the new row does not
            // replace the knob mid-slide; everything else rebuilds on the next tick.
            this->schedulePageRebuildAfterSwitch(waitForSwitch);
        }
    };
    s_afterTheme = [this]() {
        this->refreshChrome();
    };
    s_toastFn = [this](std::string const& msg, cocos2d::ccColor3B col) {
        this->showToast(msg, col);
    };

    // Reopen on the page (and offset) the user left, not on Home/top.
    int savedSection = std::clamp(Config::get().getInt("home.last_section", 0), 0,
                                  static_cast<int>(sections().size()) - 1);
    m_pendingSection = savedSection;
    m_pendingScroll = std::min(0.0f, Config::get().getFloat("home.last_scroll", 0.0f));
    selectSection(savedSection, false);

    // Spring open animation (prototype: scale 0.86 -> 1.00 with spring ease)
    m_windowRoot->setScale(0.86f);
    m_windowRoot->runAction(cocos2d::CCEaseBackOut::create(
        cocos2d::CCScaleTo::create(0.28f * animMult(), 1.0f)));

    this->scheduleUpdate();
    raiseMenuFramePacing();
    return true;
}

void MobileShell::rebuildWindowBg() {
    if (!m_windowRoot) return;
    if (m_windowBg) {
        m_windowBg->removeFromParent();
        m_windowBg = nullptr;
    }
    m_windowBg = roundBox(kWinW, kWinH, cornerRadiusWin(), kBg, panelAlpha(), kBorder, 255, 1.0f);
    if (m_windowBg) {
        m_windowBg->setPosition({0.0f, 0.0f});
        m_windowRoot->addChild(m_windowBg, 0);
    }
}

void MobileShell::buildRail() {
    if (!m_windowRoot) return;
    if (m_railRoot) {
        m_railRoot->removeFromParent();
        m_railRoot = nullptr;
        m_railScroll = nullptr;
    }
    m_railRoot = cocos2d::CCNode::create();
    if (!m_railRoot) return;
    m_railRoot->setAnchorPoint({0.0f, 0.0f});
    m_railRoot->setContentSize({kRailW, kWinH});
    m_railRoot->setPosition({0.0f, 0.0f});
    m_windowRoot->addChild(m_railRoot, 3);

    float winR = cornerRadiusWin();
    // Rounded left side + squared right seam into main column
    if (auto* railBg = roundPoly(kRailW, kWinH - 2.0f, std::max(0.0f, winR - 1.0f), kBgElevated, panelAlpha())) {
        railBg->setPosition({1.0f, 1.0f});
        m_railRoot->addChild(railBg, 0);
    }
    if (auto* seam = cocos2d::CCLayerColor::create({kBgElevated.r, kBgElevated.g, kBgElevated.b, panelAlpha()},
            winR, kWinH - 2.0f)) {
        seam->setAnchorPoint({0.0f, 0.0f});
        seam->setPosition({kRailW - winR, 1.0f});
        m_railRoot->addChild(seam, 0);
    }
    if (auto* divider = cocos2d::CCLayerColor::create({kBorder.r, kBorder.g, kBorder.b, 255}, 1.0f, kWinH - 2.0f)) {
        divider->setAnchorPoint({0.0f, 0.0f});
        divider->setPosition({kRailW, 1.0f});
        m_railRoot->addChild(divider, 2);
    }

    auto acc = accentCol();

    // Top Brand Tile (.rail-logo: 40 x 36, r=10, #0d0d11, accent border + glow)
    float brandY = kWinH - 10.0f - model::layout::kRailLogoH;
    // Composite rects: the same ones the native layout pass dumps and the tests
    // compare with the prototype measurement.
    auto railRects = model::layoutRail(brandY, static_cast<int>(sections().size()), 0.0f, 0.0f);
    if (auto* glow = icon("axis_ui_glow.png", 58.0f, acc, 110)) {
        glow->setPosition({kRailW * 0.5f, brandY + 18.0f});
        m_railRoot->addChild(glow, 1);
    }
    if (auto* tile = roundBox(model::layout::kRailLogoW, model::layout::kRailLogoH, 10.0f, kBgLogoTile, 255,
                              blend(kBgElevated, acc, 0.42f), 255, 1.0f)) {
        tile->setPosition({railRects.logo.x, railRects.logo.y});
        m_railRoot->addChild(tile, 2);
        if (auto* logo = icon("axis_ic_logo.png", 20.0f, acc)) {
            logo->setPosition({20.0f, 18.0f});
            tile->addChild(logo, 2);
        }
    }

    // 9 Navigation Items in a real scroll view: the prototype rail is 44px per item
    // with a 47px pitch, so 9 x 47 does not fit in the ~309 units between the brand
    // tile and the status badge and the HTML scrolls. The shell now does the same:
    // the list is clipped at the badge and scrolls up/down instead of compressing
    // every item until the captions are unreadable.
    auto const& defs = sections();
    auto railLayout = model::computeRailLayout(brandY, static_cast<int>(defs.size()));
    float viewH = std::max(32.0f, railLayout.regionTop - railLayout.regionBot);
    constexpr float kRailPitch = 47.0f;
    constexpr float kRailItemH = 44.0f;
    float itemH = kRailItemH;
    float contentH = static_cast<float>(defs.size()) * kRailPitch + 6.0f;

    auto* railScroll = ScrollLayer::create({kRailW, viewH});
    armFling(railScroll);
    if (!railScroll) return;
    railScroll->setAnchorPoint({0.0f, 0.0f});
    railScroll->setPosition({0.0f, railLayout.regionBot});
    railScroll->setStealingTouches(true);
    railScroll->setCancelTouchLimit(8.0f);
    m_railRoot->addChild(railScroll, 2);
    m_railScroll = railScroll;
    auto* railContent = railScroll->m_contentLayer;
    railContent->setContentSize({kRailW, contentH});
    railContent->setPosition({0.0f, 0.0f});

    // Gliding active indicator pill, inside the scrolled content so it travels with
    // its section.
    m_railIndicator = cocos2d::CCNode::create();
    m_railIndicator->setAnchorPoint({0.0f, 0.0f});
    m_railIndicator->setContentSize({60.0f, itemH});
    if (auto* indBg = roundBox(60.0f, itemH, 10.0f, blend(kBgElevated, acc, 0.14f), 255,
                               blend(kBgElevated, acc, 0.36f), 255, 1.0f)) {
        indBg->setPosition({0.0f, 0.0f});
        m_railIndicator->addChild(indBg, 0);
    }
    // The active rail item is signalled by the pill, the accent icon and the accent
    // caption only. The 3 x (itemH-12) accent bar the prototype draws on the pill's
    // left edge read as a stray vertical rectangle next to every selected icon on a
    // phone, so it is gone.
    railContent->addChild(m_railIndicator, 2);

    m_railItemY.clear();
    m_railIcons.clear();
    m_railLabels.clear();
    m_railBotDot = nullptr;

    for (size_t i = 0; i < defs.size(); ++i) {
        float y = contentH - 3.0f - static_cast<float>(i + 1) * kRailPitch +
                  (kRailPitch - itemH) * 0.5f;
        m_railItemY.push_back(y);
        bool active = (static_cast<int>(i) == m_section);

        // .rail-item svg is 17 x 17 in the prototype, and the active one is scaled 1.08.
        auto* tabIcon = icon(defs[i].iconName, 17.0f, active ? acc : kTextDim, active ? 255 : 210);
        if (tabIcon) {
            tabIcon->setPosition({kRailW * 0.5f, y + itemH - 11.5f});
            railContent->addChild(tabIcon, 3);
        }
        m_railIcons.push_back(tabIcon);

        auto* cap = lbl(defs[i].label, FSemi, 8.8f, active ? acc : kTextDim, 62.0f);
        if (cap) {
            cap->setAnchorPoint({0.5f, 0.5f});
            cap->setPosition({kRailW * 0.5f, y + 7.5f});
            railContent->addChild(cap, 3);
        }
        m_railLabels.push_back(cap);

        // Bot live indicator dot on tab index 3
        if (i == 3) {
            m_railBotDot = cocos2d::CCNode::create();
            m_railBotDot->setAnchorPoint({0.0f, 0.0f});
            m_railBotDot->setPosition({kRailW - 15.0f, y + itemH - 10.0f});
            railContent->addChild(m_railBotDot, 4);
        }

        auto* menu = CCMenu::create();
        if (menu) {
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setContentSize({kRailW, itemH});
            menu->setPosition({0.0f, y});
            auto* hit = cocos2d::CCNode::create();
            hit->setContentSize({kRailW, itemH});
            if (auto* item = CCMenuItemExt::createSpriteExtra(hit, [this, i](CCObject*) {
                this->selectSection(static_cast<int>(i), true);
            })) {
                item->m_scaleMultiplier = 1.0f;
                item->setAnchorPoint({0.0f, 0.0f});
                item->setPosition({0.0f, 0.0f});
                menu->addChild(item);
            }
            railContent->addChild(menu, 5);
        }
    }
    railScroll->scrollToTop();

    // Bottom Compact Status Badge (.rail-status: 58 x 36, r=10)
    m_statusBtnHost = cocos2d::CCNode::create();
    m_statusBtnHost->setAnchorPoint({0.0f, 0.0f});
    m_statusBtnHost->setContentSize({railRects.badge.w, railRects.badge.h});
    m_statusBtnHost->setPosition({railRects.badge.x, railRects.badge.y});
    m_railRoot->addChild(m_statusBtnHost, 3);

    if (auto* statusMenu = CCMenu::create()) {
        statusMenu->setAnchorPoint({0.0f, 0.0f});
        statusMenu->setContentSize({railRects.badge.w, railRects.badge.h});
        statusMenu->setPosition({railRects.badge.x, railRects.badge.y});
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({railRects.badge.w, railRects.badge.h});
        if (auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
            if (this->m_sheetKind == 4) this->closeSheet();
            else this->openSheet(4);
        })) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            statusMenu->addChild(item);
        }
        m_railRoot->addChild(statusMenu, 5);
    }

    m_statusCol = {-1, -1, -1};
    m_lastBotDotMode = -1;
    refreshRail(false);
}

void MobileShell::buildTopbar() {
    if (!m_windowRoot) return;
    if (m_topbarRoot) {
        m_topbarRoot->removeFromParent();
        m_topbarRoot = nullptr;
    }

    float barY = kWinH - kTopH;
    float barW = mainAreaW() - 1.0f;

    m_topbarRoot = cocos2d::CCNode::create();
    m_topbarRoot->setAnchorPoint({0.0f, 0.0f});
    m_topbarRoot->setContentSize({barW, kTopH});
    m_topbarRoot->setPosition({kRailW + 1.0f, barY});
    m_windowRoot->addChild(m_topbarRoot, 5);

    if (auto* barBg = cocos2d::CCLayerColor::create({kBgTopbar.r, kBgTopbar.g, kBgTopbar.b, 200},
            barW - 1.0f, kTopH - 1.0f)) {
        barBg->setAnchorPoint({0.0f, 0.0f});
        barBg->setPosition({0.0f, 0.0f});
        m_topbarRoot->addChild(barBg, 0);
    }
    hairline(m_topbarRoot, 0.0f, 0.0f, barW, 255, kBorder);

    // Left: Page title (13.5px Bold) + subtitle (10px dim)
    auto const& def = sections()[std::clamp(m_section, 0, static_cast<int>(sections().size()) - 1)];
    m_title = lbl(def.title, FBold, 13.5f, kText, 240.0f);
    if (m_title) {
        m_title->setAnchorPoint({0.0f, 0.5f});
        m_title->setPosition({12.0f, 29.0f});
        m_topbarRoot->addChild(m_title, 2);
    }
    m_subtitle = lbl(def.sub, FReg, 10.0f, kTextDim, 280.0f);
    if (m_subtitle) {
        m_subtitle->setAnchorPoint({0.0f, 0.5f});
        m_subtitle->setPosition({12.0f, 13.5f});
        m_topbarRoot->addChild(m_subtitle, 2);
    }

    auto* menu = CCMenu::create();
    if (!menu) return;
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize({barW, kTopH});
    menu->setPosition({0.0f, 0.0f});
    m_topbarRoot->addChild(menu, 4);

    float midY = kTopH * 0.5f;
    float rightX = barW - 12.0f;

    // 3 Top-Right 34x34 Icon Buttons (.icon-btn): Close, Profiles, Theme
    // 1) Close (X)
    float closeX = rightX - 34.0f;
    if (auto* closeBox = roundBox(34.0f, 34.0f, 17.0f, kBgCard, 255, kBorder, 255, 1.0f)) {
        if (auto* xIc = icon("axis_ic_x.png", 15.0f, kTextDim)) {
            xIc->setPosition({17.0f, 17.0f});
            closeBox->addChild(xIc, 2);
        }
        if (auto* item = CCMenuItemExt::createSpriteExtra(closeBox, [this](CCObject*) {
            this->closeNow();
        })) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({closeX + 17.0f, midY});
            menu->addChild(item);
        }
    }

    // 2) Profiles (user)
    float profX = closeX - 6.0f - 34.0f;
    m_profilesBtnHost = cocos2d::CCNode::create();
    m_profilesBtnHost->setAnchorPoint({0.0f, 0.0f});
    m_profilesBtnHost->setContentSize({34.0f, 34.0f});
    m_profilesBtnHost->setPosition({profX, midY - 17.0f});
    m_topbarRoot->addChild(m_profilesBtnHost, 3);
    {
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({34.0f, 34.0f});
        if (auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
            if (this->m_sheetKind == 3) this->closeSheet();
            else this->openSheet(3);
        })) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({profX + 17.0f, midY});
            menu->addChild(item);
        }
    }

    // 3) Theme (sun)
    float themeX = profX - 6.0f - 34.0f;
    m_themeBtnHost = cocos2d::CCNode::create();
    m_themeBtnHost->setAnchorPoint({0.0f, 0.0f});
    m_themeBtnHost->setContentSize({34.0f, 34.0f});
    m_themeBtnHost->setPosition({themeX, midY - 17.0f});
    m_topbarRoot->addChild(m_themeBtnHost, 3);
    {
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({34.0f, 34.0f});
        if (auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
            if (this->m_sheetKind == 2) this->closeSheet();
            else this->openSheet(2);
        })) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({themeX + 17.0f, midY});
            menu->addChild(item);
        }
    }

    // Favourites (star): one tap from any page, and the sheet lists every pinned
    // hack with its own switch. It sits between the theme and the search pill so it
    // is reachable without opening a page first.
    float favX = themeX - 6.0f - 34.0f;
    m_favBtnHost = cocos2d::CCNode::create();
    m_favBtnHost->setAnchorPoint({0.0f, 0.0f});
    m_favBtnHost->setContentSize({34.0f, 34.0f});
    m_favBtnHost->setPosition({favX, midY - 17.0f});
    m_topbarRoot->addChild(m_favBtnHost, 3);
    {
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({34.0f, 34.0f});
        if (auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
            if (this->m_sheetKind == 5) this->closeSheet();
            else this->openSheet(5);
        })) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({favX + 17.0f, midY});
            menu->addChild(item);
        }
    }

    // Quick Safe / Unsafe switch (.topbar icon-btn): one tap toggles Safe Mode, so
    // protection is reachable from every page without opening the Active Modules
    // sheet. It sits in the gap between the title and the search pill.
    float safeX = favX - 8.0f - 196.0f - 8.0f - 34.0f;
    m_safeBtnHost = cocos2d::CCNode::create();
    m_safeBtnHost->setAnchorPoint({0.0f, 0.0f});
    m_safeBtnHost->setContentSize({34.0f, 34.0f});
    m_safeBtnHost->setPosition({safeX, midY - 17.0f});
    m_topbarRoot->addChild(m_safeBtnHost, 3);
    {
        auto* hit = cocos2d::CCNode::create();
        hit->setContentSize({34.0f, 34.0f});
        if (auto* item = CCMenuItemExt::createSpriteExtra(hit, [this](CCObject*) {
            bool next = !Config::get().getBool("cheat_safety.safe_mode", false);
            toggleLogged("cheat_safety.safe_mode", next, "Safe Mode");
            this->showToast(next ? "Safe Mode on" : "Safe Mode off",
                            next ? kSuccess : kTextDim);
            this->m_contentDirty = true;
            this->refreshRail(false);
            this->refreshTelemetry();
            // The chip's own colour is painted by refreshTopbarStates(): without this
            // call it kept the old state until a sheet opened or closed.
            this->refreshTopbarStates();
            geode::WeakRef<MobileShell> self(this);
            geode::Loader::get()->queueInMainThread([self]() {
                if (auto s = self.lock()) s->rebuildContent(false, true);
            });
        })) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({safeX + 17.0f, midY});
            menu->addChild(item);
        }
    }

    // Search Pill (.search-pill: 196 x 32, full pill r=16)
    constexpr float pillW = 196.0f;
    constexpr float pillH = 32.0f;
    float pillX = favX - 8.0f - pillW;
    if (auto* pill = roundBox(pillW, pillH, pillH * 0.5f, kBgCard, 255, kBorder, 255, 1.0f)) {
        if (auto* sIc = icon("axis_ic_search.png", 14.0f, kTextDim)) {
            sIc->setPosition({17.0f, pillH * 0.5f});
            pill->addChild(sIc, 2);
        }
        if (auto* sLbl = lbl("Search...", FMed, 11.8f, kTextDim, pillW - 40.0f)) {
            sLbl->setAnchorPoint({0.0f, 0.5f});
            sLbl->setPosition({31.0f, pillH * 0.5f});
            pill->addChild(sLbl, 2);
        }
        if (auto* item = CCMenuItemExt::createSpriteExtra(pill, [this](CCObject*) {
            this->openSheet(1);
            // The field takes focus on open so the keyboard comes up without a second
            // tap (the first tap used to be spent on the pill itself).
            if (auto input = m_searchInput.lock()) input->focus();
        })) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({pillX + pillW * 0.5f, midY});
            menu->addChild(item);
        }
    }

    refreshTopbarStates();
}

void MobileShell::refreshTopbarStates() {
    auto acc = accentCol();
    auto paintBtn = [&](CCNode* host, char const* icName, bool active) {
        if (!host) return;
        host->removeAllChildren();
        auto* bg = active
            ? roundBox(34.0f, 34.0f, 17.0f, blend(kBgCard, acc, 0.16f), 255, blend(kBgCard, acc, 0.48f), 255, 1.0f)
            : roundBox(34.0f, 34.0f, 17.0f, kBgCard, 255, kBorder, 255, 1.0f);
        if (bg) {
            bg->setPosition({0.0f, 0.0f});
            host->addChild(bg, 0);
        }
        if (auto* ic = icon(icName, 15.5f, active ? acc : kTextDim)) {
            ic->setPosition({17.0f, 17.0f});
            host->addChild(ic, 2);
        }
    };
    paintBtn(m_themeBtnHost, "axis_ic_sun.png", m_sheetKind == 2);
    paintBtn(m_profilesBtnHost, "axis_ic_user.png", m_sheetKind == 3);

    // Safe Mode chip: green when protection is on, neutral otherwise. Painted here so
    // it follows the live value instead of only the state at build time.
    if (m_safeBtnHost) {
        m_safeBtnHost->removeAllChildren();
        bool const safeOn = Config::get().getBool("cheat_safety.safe_mode", false);
        auto* bg = safeOn
            ? roundBox(34.0f, 34.0f, 17.0f, blend(kBgCard, kSuccess, 0.18f), 255,
                       blend(kBgCard, kSuccess, 0.55f), 255, 1.0f)
            : roundBox(34.0f, 34.0f, 17.0f, kBgCard, 255, kBorder, 255, 1.0f);
        if (bg) {
            bg->setPosition({0.0f, 0.0f});
            m_safeBtnHost->addChild(bg, 0);
        }
        if (auto* ic = icon("axis_ic_shield_check.png", 15.5f, safeOn ? kSuccess : kTextDim)) {
            ic->setPosition({17.0f, 17.0f});
            m_safeBtnHost->addChild(ic, 2);
        }
    }

    // The star turns gold as soon as a hack is pinned, so the entry point itself says
    // whether the sheet has anything in it without opening it.
    if (m_favBtnHost) {
        m_favBtnHost->removeAllChildren();
        bool open = (m_sheetKind == 5);
        bool hasFavs = !Config::get().getFavorites().empty();
        auto* bg = open
            ? roundBox(34.0f, 34.0f, 17.0f, blend(kBgCard, acc, 0.16f), 255, blend(kBgCard, acc, 0.48f), 255, 1.0f)
            : roundBox(34.0f, 34.0f, 17.0f, kBgCard, 255, kBorder, 255, 1.0f);
        if (bg) {
            bg->setPosition({0.0f, 0.0f});
            m_favBtnHost->addChild(bg, 0);
        }
        ccColor3B tint = open ? acc : (hasFavs ? ccColor3B{255, 212, 68} : kTextDim);
        if (auto* ic = icon(hasFavs ? "axis_ic_star_fill.png" : "axis_ic_star.png",
                            hasFavs ? 17.6f : 16.0f, tint)) {
            ic->setPosition({17.0f, 17.0f});
            m_favBtnHost->addChild(ic, 2);
        }
    }
}

void MobileShell::buildTelemetry() {
    if (!m_windowRoot) return;
    if (m_teleRoot) {
        m_teleRoot->removeFromParent();
        m_teleRoot = nullptr;
    }
    float barW = mainAreaW() - 1.0f;
    m_teleRoot = cocos2d::CCNode::create();
    m_teleRoot->setAnchorPoint({0.0f, 0.0f});
    m_teleRoot->setContentSize({barW, kTeleH});
    m_teleRoot->setPosition({kRailW + 1.0f, 1.0f});
    m_windowRoot->addChild(m_teleRoot, 5);

    if (auto* bg = cocos2d::CCLayerColor::create({kBgElevated.r, kBgElevated.g, kBgElevated.b, panelAlpha()},
            barW - 1.0f, kTeleH)) {
        bg->setAnchorPoint({0.0f, 0.0f});
        bg->setPosition({0.0f, 0.0f});
        m_teleRoot->addChild(bg, 0);
    }
    hairline(m_teleRoot, 0.0f, kTeleH - 1.0f, barW, 255, kBorder);

    m_teleDot = disc(6.0f, kSuccess);
    if (m_teleDot) {
        m_teleDot->setPosition({12.0f, (kTeleH - 6.0f) * 0.5f});
        m_teleRoot->addChild(m_teleDot, 2);
    }

    // Items are placed by layoutTelemetry() from their real text widths, exactly
    // like the prototype's flex row: 12 padding, dot 6, 5 gap, then 12 between items.
    auto addTeleItem = [&](cocos2d::CCLabelBMFont** slot, char const* text, FontId font,
                           cocos2d::ccColor3B col) {
        auto* l = lbl(text, font, 10.2f, col);
        if (!l) return;
        l->setAnchorPoint({0.0f, 0.5f});
        l->setPosition({model::layout::kTelemetryLead, kTeleH * 0.5f});
        m_teleRoot->addChild(l, 2);
        *slot = l;
    };
    addTeleItem(&m_teleLiveLbl, "Live", FMonoBold, kSuccess);
    addTeleItem(&m_teleFpsLbl, "FPS 0", FMono, kTextDim);
    addTeleItem(&m_teleCpsLbl, "CPS 0", FMono, kTextDim);
    addTeleItem(&m_teleBestLbl, "Best 0.0%", FMono, kTextDim);
    layoutTelemetry();



    if (auto* rightLbl = lbl("Axis Mobile v1.3  -  Android", FMono, 10.0f, kTextMuted)) {
        rightLbl->setAnchorPoint({1.0f, 0.5f});
        rightLbl->setPosition({barW - 12.0f, kTeleH * 0.5f});
        m_teleRoot->addChild(rightLbl, 2);
    }

    // The prototype opens Active Modules from the rail status badge only, so the
    // telemetry strip stays read-only: taps on FPS/CPS/Best must not open a sheet.

    m_teleCol = {-1, -1, -1};
    refreshTelemetry();
}

void MobileShell::refreshRail(bool animateIndicator) {
    auto acc = accentCol();
    for (size_t i = 0; i < m_railLabels.size(); ++i) {
        bool active = (static_cast<int>(i) == m_section);
        if (m_railLabels[i]) m_railLabels[i]->setColor(active ? acc : kTextDim);
        if (i < m_railIcons.size() && m_railIcons[i]) {
            m_railIcons[i]->setColor(active ? acc : kTextDim);
            m_railIcons[i]->setOpacity(active ? 255 : 205);
        }
    }

    if (m_railIndicator && m_section >= 0 && m_section < static_cast<int>(m_railItemY.size())) {
        cocos2d::CCPoint target{6.0f, m_railItemY[m_section]};
        m_railIndicator->stopAllActions();
        if (animateIndicator) {
            m_railIndicator->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCMoveTo::create(0.24f * animMult(), target)));
        } else {
            m_railIndicator->setPosition(target);
        }
    }

    // Live Bot status dot on Bot rail icon
    int botMode = Config::get().getInt("replay.state", 0);
    if (m_railBotDot && botMode != m_lastBotDotMode) {
        m_lastBotDotMode = botMode;
        m_railBotDot->removeAllChildren();
        if (botMode == 1 || botMode == 2) {
            if (auto* d = disc(6.0f, botMode == 1 ? kDanger : acc)) {
                m_railBotDot->addChild(d);
            }
        }
    }

    // Compact status badge at bottom of rail. Count, word and colour all come from
    // one model call shared with the telemetry strip, so the badge can never count
    // something the Active Modules sheet does not list (or the other way round).
    bool safe = Config::get().isSafeModeActive();
    auto status = model::computeActiveStatus(
        Config::get().getActiveCheatKeys().size(), botMode != 0, safe);
    cocos2d::ccColor3B col = status.role == model::StatusRole::Success ? kSuccess
                           : status.role == model::StatusRole::Warning ? kWarning
                                                                      : kDanger;
    std::string text = model::railBadgeText(status);

    if (m_statusBtnHost && (m_statusCol[0] != col.r || m_statusCol[1] != col.g || m_statusCol[2] != col.b)) {
        m_statusCol = {col.r, col.g, col.b};
        m_statusBtnHost->removeAllChildren();
        if (auto* bg = roundBox(58.0f, 36.0f, 10.0f, blend(kBgElevated, col, 0.14f), 255,
                                blend(kBgElevated, col, 0.42f), 255, 1.0f)) {
            bg->setPosition({0.0f, 0.0f});
            m_statusBtnHost->addChild(bg, 0);
        }
        if (auto* dot = disc(7.0f, col)) {
            dot->setPosition({11.0f, 14.5f});
            m_statusBtnHost->addChild(dot, 2);
        }
        m_statusLbl = lbl(text, FMonoBold, 11.0f, col, 32.0f);
        if (m_statusLbl) {
            m_statusLbl->setAnchorPoint({0.0f, 0.5f});
            m_statusLbl->setPosition({23.0f, 18.0f});
            m_statusBtnHost->addChild(m_statusLbl, 2);
        }
    } else if (m_statusLbl) {
        m_statusLbl->setString(text.c_str());
    }
}

void MobileShell::layoutTelemetry() {
    auto widthOf = [](auto* l) -> float {
        if (!l) return 0.0f;
        return l->getContentSize().width * l->getScaleX();
    };
    std::vector<float> widths{
        widthOf(m_teleLiveLbl), widthOf(m_teleFpsLbl),
        widthOf(m_teleCpsLbl), widthOf(m_teleBestLbl),
    };
    float barW = m_teleRoot ? m_teleRoot->getContentSize().width : 0.0f;
    auto rects = model::layoutTelemetry(0.0f, 0.0f, barW, widths);
    if (rects.items.size() != 4) return;
    if (m_teleLiveLbl) m_teleLiveLbl->setPositionX(rects.items[0].x);
    if (m_teleFpsLbl) m_teleFpsLbl->setPositionX(rects.items[1].x);
    if (m_teleCpsLbl) m_teleCpsLbl->setPositionX(rects.items[2].x);
    if (m_teleBestLbl) m_teleBestLbl->setPositionX(rects.items[3].x);
}

void MobileShell::refreshTelemetry() {
    auto const& rt = axis::hacks::getRuntimeState();
    int fps = static_cast<int>(std::lround(axis::hacks::getMeasuredFPS()));
    int cps = axis::hacks::getCurrentCPS();
    bool safe = Config::get().isSafeModeActive();
    int botMode = Config::get().getInt("replay.state", 0);
    auto status = model::computeActiveStatus(
        Config::get().getActiveCheatKeys().size(), botMode != 0, safe);

    if (m_teleFpsLbl) m_teleFpsLbl->setString(fmt::format("FPS {}", fps).c_str());
    if (m_teleCpsLbl) m_teleCpsLbl->setString(fmt::format("CPS {}", cps).c_str());
    if (m_teleBestLbl) m_teleBestLbl->setString(fmt::format("Best {:.1f}%", rt.bestRunEnd).c_str());

    char const* liveText = model::telemetryText(status);
    cocos2d::ccColor3B col = status.role == model::StatusRole::Success ? kSuccess
                           : status.role == model::StatusRole::Warning ? kWarning
                                                                      : kDanger;

    if (m_teleLiveLbl) {
        m_teleLiveLbl->setString(liveText);
        m_teleLiveLbl->setColor(col);
    }
    // Text widths change with the numbers (FPS 9 -> FPS 117), so the row is
    // re-flowed every refresh to keep the measured 12-unit gap instead of drifting.
    layoutTelemetry();
    if (m_teleCol[0] != col.r || m_teleCol[1] != col.g || m_teleCol[2] != col.b) {
        m_teleCol = {col.r, col.g, col.b};
        if (m_teleDot) {
            m_teleDot->removeFromParent();
            m_teleDot = nullptr;
        }
        if (m_teleRoot) {
            m_teleDot = disc(6.0f, col);
            if (m_teleDot) {
                m_teleDot->setPosition({12.0f, (kTeleH - 6.0f) * 0.5f});
                m_teleRoot->addChild(m_teleDot, 2);
            }
        }
    }
}

void MobileShell::refreshChrome() {
    rebuildWindowBg();
    buildRail();
    buildTopbar();
    buildTelemetry();
    rebuildContent(false, true);
    if (m_sheetKind == 2) openSheet(2);
    else if (m_sheetKind == 3) openSheet(3);
    else if (m_sheetKind == 4) openSheet(4);
}

void MobileShell::update(float dt) {
    if (m_scroll && m_scroll->m_contentLayer) {
        m_pageScroll = m_scroll->m_contentLayer->getPositionY();
    }
    float s = computeScale();
    if (std::abs(s - m_scale) > 0.002f) applyShellScale(s);

    // Live Speedhack Metronome animation (runs every frame on Speedhack tab!)
    if (auto pulse = m_metroPulse.lock()) {
        auto const& fast = Config::get().fast();
        float effSpeed = fast.speedhackEnabled ? std::clamp(fast.speedhackSpeed, 0.05f, 5.0f) : 1.0f;
        m_metroPhase = std::fmod(m_metroPhase + dt * 0.85f * effSpeed, 1.0f);
        float pp = (m_metroPhase < 0.5f) ? (m_metroPhase * 2.0f) : ((1.0f - m_metroPhase) * 2.0f);
        float barW = pulse->getContentSize().width;
        pulse->setPositionX(pp * std::max(0.0f, m_metroTrackW - barW));

        if (auto ro = m_metroReadout.lock()) {
            ro->setString(fmt::format("{:.2f}x", effSpeed).c_str());
            ro->setOpacity(fast.speedhackEnabled ? 255 : 115);
        }

        int litIdx = std::clamp(static_cast<int>(pp * 8.0f), 0, 7);
        if (litIdx != m_lastMetroLed) {
            m_lastMetroLed = litIdx;
            auto acc = accentCol();
            for (int i = 0; i < 8; ++i) {
                if (auto led = m_metroLeds[i].lock()) {
                    led->clear();
                    float lw = led->getContentSize().width;
                    float lh = led->getContentSize().height;
                    cocos2d::CCPoint pts[4] = {{0.0f, 0.0f}, {lw, 0.0f}, {lw, lh}, {0.0f, lh}};
                    led->drawPolygon(pts, 4, c4f(i == litIdx ? acc : cocos2d::ccColor3B{36, 36, 46}),
                                     0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
                }
            }
        }
    }

    // Live Bot transport readout
    if (auto fLbl = m_botFrameLbl.lock()) {
        auto const& rt = axis::hacks::getRuntimeState();
        size_t total = rt.replayEvents.empty() ? 0 : static_cast<size_t>(rt.replayEvents.back().frame);
        size_t cur = static_cast<size_t>(std::max(0, rt.totalFrames));
        fLbl->setString(fmt::format("Frame {} / {}", formatWithCommas(cur), formatWithCommas(total)).c_str());
        if (auto fill = m_botProgressFill.lock()) {
            float ratio = (total > 0) ? std::clamp(static_cast<float>(cur) / static_cast<float>(total), 0.0f, 1.0f) : 0.0f;
            // Redrawn at its real width, never squashed with setScaleX: scaling a pill
            // flattens its trailing cap into a square edge (the same defect the sliders
            // had) and a 0.001 scale still left a sliver of ink on an empty bar.
            if (std::abs(ratio - m_botProgressRatio) > 0.0005f) {
                m_botProgressRatio = ratio;
                auto* track = fill->getParent();
                float const trackW = track ? track->getContentSize().width : 0.0f;
                float const fillW = trackW * ratio;
                drawPillInto(fill, fillW, 6.0f,
                    Config::get().getInt("replay.state", 0) == 1 ? kDanger : accentCol());
                fill->setVisible(model::sliderFillVisible(fillW));
            }
        }
    }

    m_tick += dt;
    if (m_tick < 0.35f) return;
    m_tick = 0.0f;
    refreshTelemetry();
    refreshRail(false);
}

// ============================================================================
// Navigation & Drawer Helpers
// ============================================================================
void MobileShell::selectSection(int idx, bool animate) {
    auto const& defs = sections();
    int count = static_cast<int>(defs.size());
    if (count <= 0) return;
    int clamped = std::clamp(idx, 0, count - 1);
    m_tabDir = (clamped >= m_section) ? 1 : -1;
    m_section = clamped;
    // Remembered so the next open lands on this page instead of Home.
    Config::get().setInt("home.last_section", clamped);
    Config::get().markDirty();

    if (m_title) {
        m_title->setString(defs[m_section].title);
        float sc = fontScaleFor(FBold, 13.5f);
        m_title->setScale(sc);
        float w = m_title->getContentSize().width * sc;
        if (w > 240.0f) m_title->setScale(sc * (240.0f / w));
    }
    if (m_subtitle) {
        m_subtitle->setString(defs[m_section].sub);
        float sc = fontScaleFor(FReg, 10.0f);
        m_subtitle->setScale(sc);
        float w = m_subtitle->getContentSize().width * sc;
        if (w > 280.0f) m_subtitle->setScale(sc * (280.0f / w));
    }

    refreshRail(animate);
    rebuildContent(animate, false);
}

bool MobileShell::isDrawerOpen(std::string const& key) const {
    return m_openDrawers.find(key) != m_openDrawers.end();
}

void MobileShell::toggleDrawer(std::string const& key) {
    if (isDrawerOpen(key)) m_openDrawers.erase(key);
    else m_openDrawers.insert(key);
    // The drawer grows out of the row it belongs to: a short, soft scale keeps the
    // eye on it instead of the page snapping to a new height.
    rebuildContent(true, true);
}

void MobileShell::addToggle(Card* card, char const* label, char const* key, char const* desc,
                            bool hasDrawer, bool inverted, bool showDivider,
                            std::function<void(bool)> onAfter) {
    if (!card || !key) return;
    RowSpec spec;
    spec.label = label ? label : "";
    spec.key = key;
    spec.desc = desc ? desc : "";
    spec.hasDrawer = hasDrawer;
    spec.starFallback = !hasDrawer;
    spec.onPin = [this](std::string const& k, std::string const& l) {
        Config::get().toggleFavorite(k, l);
        Config::get().flushSave(true);
        bool const now = Config::get().isFavorite(k);
        this->showToast(now ? "Added to favourites" : "Removed from favourites",
                        now ? kSuccess : kTextDim);
        this->refreshTopbarStates();
    };
    spec.drawerOpen = hasDrawer && isDrawerOpen(key);
    spec.inverted = inverted;
    spec.showDivider = showDivider;
    spec.onAfterToggle = std::move(onAfter);
    std::string k = key;
    std::string rowLabel = label ? label : "";
    spec.toggleDrawer = [this, k]() { this->toggleDrawer(k); };
    if (hasDrawer && hasHackOptionsPopup(k)) {
        spec.openOptions = [k, rowLabel]() { openHackOptionsPopup(k, rowLabel); };
    }
    card->add(moduleRow(card->bodyW(), spec), spec.desc.empty() ? kRowMinH : 48.0f, 0.0f);
}

void MobileShell::addNoclipDrawer(Card* card, std::string const& drawerId) {
    if (!isDrawerOpen(drawerId)) return;
    float dw = card->bodyW() - 26.0f;
    auto* inner = Column::create(dw, 4.0f);
    if (!inner) return;

    auto addSub = [&](char const* l, char const* k, char const* d) {
        RowSpec sp;
        sp.label = l;
        sp.key = k;
        sp.desc = d;
        inner->add(moduleRow(dw, sp), 44.0f);
    };
    addSub("Complete on 0 Deaths", "level.noclip.complete_on_0_deaths", "Legit completion with 0 hits");
    addSub("Red Tint on Death", "level.noclip.tint", "Red flash on hazard contact");
    inner->add(intSliderRow(dw, "Max Deaths Limit", "level.noclip_limits.deaths_limit",
        0, 50, 1, " hits", 3, [](int iv) {
            applyBool("level.noclip_limits.deaths_on", iv > 0);
            if (iv > 0) applyBool("level.noclip_limits", true);
        }, "Off"), 52.0f);
    inner->add(protoButton("Advanced Noclip Options", dw, 32.0f, BtnStyle::Primary, "axis_ic_settings.png",
        []() { openHackOptionsPopup("level.noclip", "Noclip"); }), 32.0f);

    if (auto* box = wrapDrawerBox(card->bodyW(), inner)) {
        card->add(box, box->getContentSize().height, 2.0f);
    }
}

void MobileShell::addHitboxDrawer(Card* card, std::string const& drawerId) {
    if (!isDrawerOpen(drawerId)) return;
    float dw = card->bodyW() - 26.0f;
    auto* inner = Column::create(dw, 4.0f);
    if (!inner) return;

    auto addSub = [&](char const* l, char const* k, char const* d) {
        RowSpec sp;
        sp.label = l;
        sp.key = k;
        sp.desc = d;
        inner->add(moduleRow(dw, sp), 44.0f);
    };
    addSub("Fill Hitboxes", "level.show_hitboxes.fill", "Translucent hitbox fill");
    inner->add(floatSliderRow(dw, "Opacity", "level.show_hitboxes.opacity",
        10.0f, 100.0f, 5.0f, 0, "%", 100.0f), 52.0f);
    inner->add(protoButton("Advanced Hitbox Options", dw, 32.0f, BtnStyle::Primary, "axis_ic_settings.png",
        []() { openHackOptionsPopup("level.show_hitboxes", "Show Hitboxes"); }), 32.0f);

    if (auto* box = wrapDrawerBox(card->bodyW(), inner)) {
        card->add(box, box->getContentSize().height, 2.0f);
    }
}

void MobileShell::rebuildContent(bool animate, bool keepScroll) {
    if (!m_content) return;

    float offset = 0.0f;
    if (keepScroll) {
        if (m_scroll && m_scroll->m_contentLayer) {
            m_pageScroll = m_scroll->m_contentLayer->getPositionY();
        }
        // Never let an overscroll frame (position > 0) count as "at the top": that is
        // what made toggling a hack at the bottom of a section jump the page back.
        offset = std::min(0.0f, m_pageScroll);
    } else if (m_pendingSection == m_section && m_pendingScroll < 0.0f) {
        // Reopening the shell: land on the offset the user left, once.
        offset = m_pendingScroll;
        m_pendingScroll = 0.0f;
        m_pendingSection = -1;
    }

    disableSubtree(m_content);
    m_content->removeAllChildren();
    m_scroll = nullptr;
    m_metroPulse = {};
    m_metroReadout = {};
    for (auto& l : m_metroLeds) l = {};
    m_lastMetroLed = -1;
    m_botFrameLbl = {};
    m_botProgressFill = {};
    m_botProgressRatio = -1.0f;

    float cw = m_content->getContentSize().width;
    float ch = m_content->getContentSize().height;

    auto* scroll = ScrollLayer::create({cw, ch});
    armFling(scroll);
    if (!scroll) return;
    scroll->setAnchorPoint({0.0f, 0.0f});
    scroll->setStealingTouches(true);
    scroll->setCancelTouchLimit(8.0f);
    scroll->setPosition({0.0f, 0.0f});
    m_content->addChild(scroll, 1);
    m_scroll = scroll;

    auto* col = Column::create(cw, kGap);
    if (!col) return;

    switch (m_section) {
        case 0: buildHome(col, cw); break;
        case 1: buildGameplay(col, cw); break;
        case 2: buildSpeed(col, cw); break;
        case 3: buildBot(col, cw); break;
        case 4: buildInput(col, cw); break;
        case 5: buildCosmetic(col, cw); break;
        case 6: buildCreator(col, cw); break;
        case 7: buildBypass(col, cw); break;
        case 8: buildLabels(col, cw); break;
        case 9: buildInterface(col, cw); break;
        default: buildHome(col, cw); break;
    }
    col->finalize();

    auto* layer = scroll->m_contentLayer;
    if (!layer) return;
    float pageH = std::max(ch, col->getContentSize().height + kPadTop + kPadBot);
    layer->setContentSize({cw, pageH});
    col->setAnchorPoint({0.5f, 1.0f});
    col->setPosition({cw * 0.5f, pageH - kPadTop});
    layer->addChild(col);

    if (keepScroll || offset < 0.0f) {
        float clamped = std::clamp(offset, std::min(0.0f, ch - pageH), 0.0f);
        layer->setPositionY(clamped);
        m_pageScroll = clamped;
    } else {
        scroll->scrollToTop();
        m_pageScroll = 0.0f;
    }
    // Remember where this page was left, so reopening the shell resumes here.
    if (m_section >= 0) {
        Config::get().setFloat("home.last_scroll", layer->getPositionY());
        Config::get().markDirty();
    }

    if (animate) {
        col->stopAllActions();
        float m = animMult();
        if (keepScroll) {
            // Drawer open/close: expand from the top edge without moving the rows the
            // user is currently looking at.
            col->setScaleY(0.985f);
            col->runAction(cocos2d::CCEaseSineOut::create(
                cocos2d::CCScaleTo::create(0.18f * m, 1.0f)));
        } else {
            // Tab change: a 10 unit slide with a soft sine ease. The old quadratic
            // ease-out front-loaded almost all of the motion and read as a snap.
            float dy = (m_tabDir >= 0) ? -10.0f : 10.0f;
            col->setPositionY(pageH - kPadTop + dy);
            col->runAction(cocos2d::CCSpawn::create(
                cocos2d::CCEaseSineOut::create(cocos2d::CCMoveTo::create(
                    0.24f * m, {cw * 0.5f, pageH - kPadTop})),
                cocos2d::CCEaseSineOut::create(cocos2d::CCScaleTo::create(0.24f * m, 1.0f)),
                nullptr));
        }
    }
}

// ============================================================================
// 9 Mobile Tabs (EXACT prototype structure & 2-column grid!)
// ============================================================================

// --- 1. HOME ---
void MobileShell::buildHome(Column* col, float w) {
    // Section Kicker: QUICK ACCESS + Swipe horizontally
    auto* kicker = cocos2d::CCNode::create();
    kicker->setAnchorPoint({0.0f, 0.0f});
    kicker->setContentSize({w, 16.0f});
    if (auto* left = tracked("QUICK ACCESS", 10.0f, kTextDim, 0.75f)) {
        left->setPosition({2.0f, 8.0f});
        kicker->addChild(left, 1);
    }
    if (auto* right = lbl("Swipe horizontally", FReg, 10.0f, kTextMuted)) {
        right->setAnchorPoint({1.0f, 0.5f});
        right->setPosition({w - 2.0f, 8.0f});
        kicker->addChild(right, 1);
    }
    col->add(kicker, 16.0f, 5.0f);

    // 7 Swipeable Quick Access Chips
    std::vector<QuickChipDef> chips = {
        {"Noclip", "level.noclip", false, nullptr},
        {"Safe Mode", "cheat_safety.safe_mode", false, nullptr},
        {"Speedhack", "speedhack.enabled", false, []() {
            return fmt::format("{:.2f}x", Config::get().getFloat("speedhack.speed", 1.0f));
        }},
        {"Show Hitboxes", "level.show_hitboxes", false, nullptr},
        {"Layout Mode", "level.show_layout", false, nullptr},
        {"Frame Stepper", "level.frame_stepper", false, nullptr},
        {"Bot Playback", "", true, []() {
            return Config::get().getInt("replay.state", 0) == 2 ? "Playing" : "Idle";
        }}
    };
    if (auto* bar = HorizontalChipBar::create(w, chips)) {
        col->add(bar, 40.0f, kGap);
    }

    // 2x2 Cards Grid
    CardGrid grid(col, w);

    // Card 1: Noclip & Safety
    if (auto* c1 = Card::create(grid.halfW(), "Noclip & Safety", "axis_ic_shield.png", "Core")) {
        addToggle(c1, "Noclip", "level.noclip", "Ignore lethal collisions", true);
        addNoclipDrawer(c1, "level.noclip");
        addToggle(c1, "Safe Mode", "cheat_safety.safe_mode", "Blocks progress saving");
        addToggle(c1, "Auto Safe Mode", "cheat_safety.auto_safe_mode", "Automatic protection active", false, false, false);
        grid.addHalf(c1);
    }

    // Card 2: Speed & Physics
    if (auto* c2 = Card::create(grid.halfW(), "Speed & Physics", "axis_ic_gauge.png", "Engine")) {
        addToggle(c2, "Speedhack", "speedhack.enabled", "Modify engine speed");
        float curSpd = Config::get().getFloat("speedhack.speed", 1.0f);
        auto spdSlider = makeSliderBlock(c2->bodyW(), "Speed Multiplier", 0.10f, 5.00f, 0.05f, curSpd, 1.00f,
            [](float v) { return fmt::format("{:.2f}x", v); },
            [](float v) { applySpeedValue(v); },
            [this]() {
                openSpeedValueEditor([this](float v) {
                    applySpeedValue(v);
                    afterChange();
                });
            });
        c2->add(spdSlider.node, 52.0f, 4.0f);
        c2->add(speedPresetRow(c2->bodyW(), curSpd, [this](float v) {
            applySpeedValue(v);
            afterChange();
        }, [this](float v) {
            saveSpeedPreset(v);
            afterChange();
        }, [this](float v) {
            removeSpeedPreset(v);
            afterChange();
        }), 38.0f, 4.0f);
        addToggle(c2, "TPS Bypass", "display.physics_tps", "Unlock physics tickrate");
        addToggle(c2, "Click Between Frames", "level.cbf", "Sub-tick input precision", false, false, false);
        grid.addHalf(c2);
    }

    // Card 3: Visuals
    if (auto* c3 = Card::create(grid.halfW(), "Visuals", "axis_ic_eye.png", "Render")) {
        addToggle(c3, "Show Hitboxes", "level.show_hitboxes", "Solid and hazard collisions", true);
        addHitboxDrawer(c3, "level.show_hitboxes");
        addToggle(c3, "Layout Mode", "level.show_layout", "Hide level decorations");
        addToggle(c3, "Show Trajectory", "level.show_trajectory", "Wave and ship trajectory");
        addToggle(c3, "Hide Particles", "cosmetic.no_particles", "Remove extra particles", false, false, false);
        grid.addHalf(c3);
    }

    // Card 4: Status HUD
    if (auto* c4 = Card::create(grid.halfW(), "Status HUD", "axis_ic_monitor.png", "Overlay")) {
        addToggle(c4, "FPS Counter", "status.fps", "Live frames per second");
        addToggle(c4, "CPS / Clicks", "status.cps", "Clicks per second & total");
        addToggle(c4, "Best Run", "status.best_run", "Session best percentage");
        addToggle(c4, "Noclip Accuracy Label", "status.noclip_accuracy", "Show Noclip accuracy %");
        addToggle(c4, "Macro Status Label", "status.replay_state", "Show Playback / Record state", false, false, false);
        grid.addHalf(c4);
    }

    grid.flush();
}

// --- 2. GAMEPLAY ---
void MobileShell::buildGameplay(Column* col, float w) {
    CardGrid grid(col, w);

    // Card 1: Noclip & Safety
    if (auto* c1 = Card::create(grid.halfW(), "Noclip & Safety", "axis_ic_shield.png", "Protection")) {
        addToggle(c1, "Noclip", "level.noclip", "Ignore lethal collisions", true);
        addNoclipDrawer(c1, "level.noclip");
        addToggle(c1, "Noclip Limits", "level.noclip_limits", "Auto reset on accuracy or deaths", true);
        if (isDrawerOpen("level.noclip_limits")) {
            float dw = c1->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            inner->add(floatSliderRow(dw, "Min Accuracy", "level.noclip_limits.acc_limit",
                50.0f, 100.0f, 1.0f, 1, "%", 99.0f), 52.0f);
            inner->add(intSliderRow(dw, "Max Deaths", "level.noclip_limits.deaths_limit",
                1, 100, 1, "", 3), 52.0f);
            inner->add(protoButton("Limits Options", dw, 32.0f, BtnStyle::Primary, "axis_ic_settings.png",
                []() { openHackOptionsPopup("level.noclip_limits", "Noclip Limits"); }), 32.0f);
            if (auto* box = wrapDrawerBox(c1->bodyW(), inner)) c1->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c1, "Safe Mode", "cheat_safety.safe_mode", "Prevent progress saving");
        addToggle(c1, "Auto Safe Mode", "cheat_safety.auto_safe_mode", "Enable Safe Mode with cheats", false, false, false);
        grid.addHalf(c1);
    }

    // Card 2: Practice & StartPos
    if (auto* c2 = Card::create(grid.halfW(), "Practice & StartPos", "axis_ic_target.png", "Practice")) {
        addToggle(c2, "Practice Music Sync", "level.practice_music", "Original song in Practice");
        addToggle(c2, "StartPos Switcher", "level.startpos_switcher", "Cycle StartPos on the fly", true);
        if (isDrawerOpen("level.startpos_switcher")) {
            float dw = c2->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            RowSpec sp1{"Show Touch Arrows", "On-screen < > StartPos arrows", "level.startpos_switcher.classic_ui"};
            inner->add(moduleRow(dw, sp1), 44.0f);
            inner->add(floatSliderRow(dw, "Widget Scale", "level.startpos_switcher.ui_scale",
                0.5f, 1.5f, 0.05f, 2, "x", 1.0f), 52.0f);
            inner->add(protoButton("StartPos Options", dw, 32.0f, BtnStyle::Primary, "axis_ic_settings.png",
                []() { openHackOptionsPopup("level.startpos_switcher", "StartPos Switcher"); }), 32.0f);
            if (auto* box = wrapDrawerBox(c2->bodyW(), inner)) c2->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c2, "Coins in Practice", "level.collect_coins_practice", "Collect coins while practising");
        addToggle(c2, "0% Practice Complete", "level.0_practice_complete", "Complete from 0% in Practice");
        addToggle(c2, "Respawn Time", "level.respawn_time", "Instant or custom respawn delay", true);
        if (isDrawerOpen("level.respawn_time")) {
            float dw = c2->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            inner->add(intSliderRow(dw, "Delay (ms)", "level.respawn_time.ms", 0, 2000, 50, " ms", 500), 52.0f);
            RowSpec sp{"Ignore Speedhack", "Keep constant real-time delay", "level.respawn_time.ignore_speedhack"};
            inner->add(moduleRow(dw, sp), 44.0f);
            if (auto* box = wrapDrawerBox(c2->bodyW(), inner)) c2->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c2, "Confirm Exit", "level.confirm_exit", "Ask before leaving a level", false, false, false);
        grid.addHalf(c2);
    }

    // Card 3 (span-2): Hitboxes, Trajectory & Timing
    if (auto* c3 = Card::create(grid.fullW(), "Hitboxes & Trajectory", "axis_ic_eye.png", "Collision")) {
        addToggle(c3, "Show Hitboxes", "level.show_hitboxes", "Draw solid, hazard and player collisions", true);
        addHitboxDrawer(c3, "level.show_hitboxes");
        addToggle(c3, "Show Trajectory", "level.show_trajectory", "Simulate wave and ship trajectory", true);
        if (isDrawerOpen("level.show_trajectory")) {
            float dw = c3->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            inner->add(intSliderRow(dw, "Iterations", "level.show_trajectory.iterations", 20, 800, 20, "", 240), 52.0f);
            inner->add(floatSliderRow(dw, "Thickness", "level.show_trajectory.thickness", 0.5f, 4.0f, 0.25f, 2, "x", 1.5f), 52.0f);
            inner->add(protoButton("Trajectory Options", dw, 32.0f, BtnStyle::Primary, "axis_ic_settings.png",
                []() { openHackOptionsPopup("level.show_trajectory", "Show Trajectory"); }), 32.0f);
            if (auto* box = wrapDrawerBox(c3->bodyW(), inner)) c3->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c3, "Show Triggers", "level.show_triggers", "Highlight trigger boxes");
        addToggle(c3, "Auto Clicker", "level.auto_clicker", "Timed automatic clicks", true);
        if (isDrawerOpen("level.auto_clicker")) {
            float dw = c3->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            inner->add(protoButton("Auto Clicker Options", dw, 32.0f, BtnStyle::Primary, "axis_ic_settings.png",
                []() { openHackOptionsPopup("level.auto_clicker", "Auto Clicker"); }), 32.0f);
            if (auto* box = wrapDrawerBox(c3->bodyW(), inner)) c3->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c3, "Auto Kill", "level.auto_kill", "Auto reset at percentage", true);
        if (isDrawerOpen("level.auto_kill")) {
            float dw = c3->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            inner->add(floatSliderRow(dw, "Classic %", "level.auto_kill.classic_pct", 1.0f, 100.0f, 1.0f, 1, "%", 99.0f), 52.0f);
            if (auto* box = wrapDrawerBox(c3->bodyW(), inner)) c3->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c3, "Random Seed", "level.random_seed", "Deterministic physics seed");
        addToggle(c3, "No Collision", "level.no_collision", "Disable specific collision types", true);
        if (isDrawerOpen("level.no_collision")) {
            float dw = c3->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            inner->add(protoButton("No Collision Options", dw, 32.0f, BtnStyle::Primary, "axis_ic_settings.png",
                []() { openHackOptionsPopup("level.no_collision", "No Collision"); }), 32.0f);
            if (auto* box = wrapDrawerBox(c3->bodyW(), inner)) c3->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c3, "All Modes Platformer", "level.all_modes_platformer", "Enable wave and swing in platformer");
        addToggle(c3, "Force Platformer", "level.force_platformer", "Force platformer controls in classic", false, false, false);
        grid.addSpan2(c3);
    }

    // Card 4: Level Tools — the desktop menu's remaining level hacks. They were
    // missing from the shell, so neither the page nor search could reach them.
    if (auto* c4 = Card::create(grid.halfW(), "Level Tools", "axis_ic_target.png", "Instants")) {
        addToggle(c4, "Instant Complete", "level.instant_complete", "Finish the level instantly");
        addToggle(c4, "Jump Hack", "level.jump_hack", "Jump in every gamemode");
        addToggle(c4, "Shipcopter", "level.shipcopter", "Ship and UFO fly like a copter");
        addToggle(c4, "Checkpoint Limit Bypass", "level.checkpoint_limit_bypass", "Unlimited checkpoints in Practice");
        addToggle(c4, "Replay Last Checkpoint", "level.replay_last_checkpoint", "Resume from the last checkpoint");
        addToggle(c4, "Auto Pickup Coins", "level.auto_pickup_coins", "Collect every coin automatically");
        addToggle(c4, "Auto Song Download", "level.auto_song_download", "Download custom songs on load", false, false, false);
        grid.addHalf(c4);
    }

    // Card 5: Timing & Confirms
    if (auto* c5 = Card::create(grid.halfW(), "Timing & Confirms", "axis_ic_settings.png", "Flow")) {
        addToggle(c5, "Pause During Complete", "level.pause_during_complete", "Allow pausing on the endscreen");
        addToggle(c5, "Allow Pause Buffering", "level.allow_pause_buffering", "Buffer inputs while paused");
        addToggle(c5, "Confirm Full Reset", "level.confirm_full_reset", "Ask before a full reset");
        addToggle(c5, "Confirm Normal", "level.confirm_normal", "Confirm the normal restart", false, false, false);
        grid.addHalf(c5);
    }

    grid.flush();
}

// --- 3. SPEEDHACK (with Real-Time Metronome Preview!) ---
void MobileShell::buildSpeed(Column* col, float w) {
    CardGrid grid(col, w);
    float curSpd = Config::get().getFloat("speedhack.speed", 1.0f);

    // Card 1: Speed Control
    if (auto* c1 = Card::create(grid.halfW(), "Speed Control", "axis_ic_gauge.png", "0.10x - 5.00x")) {
        addToggle(c1, "Speedhack", "speedhack.enabled", "Enable speed multiplier");
        auto spd = makeSliderBlock(c1->bodyW(), "Speed Multiplier", 0.10f, 5.00f, 0.05f, curSpd, 1.00f,
            [](float v) { return fmt::format("{:.2f}x", v); },
            [](float v) { applySpeedValue(v); },
            [this]() {
                openSpeedValueEditor([this](float v) {
                    applySpeedValue(v);
                    afterChange();
                });
            });
        c1->add(spd.node, 52.0f, 4.0f);
        c1->add(speedPresetRow(c1->bodyW(), curSpd, [this](float v) {
            applySpeedValue(v);
            afterChange();
        }, [this](float v) {
            saveSpeedPreset(v);
            afterChange();
        }, [this](float v) {
            removeSpeedPreset(v);
            afterChange();
        }), 38.0f, 4.0f);
        // Typing the exact multiplier: the value pill is not a keypad, so the card
        // gets an explicit entry point that opens a numeric editor above the shell.
        c1->add(protoButton("Type exact value", c1->bodyW(), 30.0f, BtnStyle::Default,
            "axis_ic_pencil.png", [this]() {
                openSpeedValueEditor([this](float v) {
                    applySpeedValue(v);
                    afterChange();
                });
            }), 30.0f, 4.0f);
        addToggle(c1, "Audio Pitch Sync", "speedhack.audio", "Sync FMOD pitch with speed");
        addToggle(c1, "Gameplay Only", "speedhack.gameplay_only", "Only apply inside levels");
        addToggle(c1, "Classic Mode", "speedhack.classic", "No pitch adjustment", false, false, false);
        grid.addHalf(c1);
    }

    // Card 2: Real-Time Metronome Preview (.metro-box)
    if (auto* c2 = Card::create(grid.halfW(), "Real-Time Preview", "axis_ic_gauge.png", "Metronome")) {
        float bw = c2->bodyW();
        constexpr float boxH = 114.0f;
        auto* box = roundBox(bw, boxH, 10.0f, kBgDeep, 255, kBorder, 255, 1.0f);
        if (box) {
            auto acc = accentCol();
            if (auto* t1 = lbl("Simulated Rhythm", FSemi, 11.5f, kTextDim)) {
                t1->setAnchorPoint({0.0f, 0.5f});
                t1->setPosition({12.0f, boxH - 22.0f});
                box->addChild(t1, 2);
            }
            if (auto* t2 = lbl("Enable Speedhack to feel the speed", FReg, 9.8f, kTextMuted, bw - 110.0f)) {
                t2->setAnchorPoint({0.0f, 0.5f});
                t2->setPosition({12.0f, boxH - 36.0f});
                box->addChild(t2, 2);
            }

            bool on = Config::get().fast().speedhackEnabled;
            float eff = on ? curSpd : 1.0f;
            auto* spdLbl = lbl(fmt::format("{:.2f}x", eff), FMonoBold, 22.0f, acc);
            if (spdLbl) {
                spdLbl->setAnchorPoint({1.0f, 0.5f});
                spdLbl->setPosition({bw - 12.0f, boxH - 28.0f});
                spdLbl->setOpacity(on ? 255 : 115);
                box->addChild(spdLbl, 2);
                m_metroReadout = geode::WeakRef<CCLabelBMFont>(spdLbl);
            }

            // Metronome Track + Gliding Pulse Bar
            float trackW = bw - 24.0f;
            m_metroTrackW = trackW;
            if (auto* trk = roundPoly(trackW, 11.0f, 5.5f, {31, 31, 39})) {
                trk->setPosition({12.0f, 36.0f});
                box->addChild(trk, 1);

                float pulseW = trackW * 0.24f;
                if (auto* pulse = roundPoly(pulseW, 9.0f, 4.5f, acc)) {
                    pulse->setPosition({0.0f, 1.0f});
                    trk->addChild(pulse, 2);
                    m_metroPulse = geode::WeakRef<CCNode>(pulse);
                }
            }

            // 8 LED bars
            float ledGap = 5.0f;
            float ledW = (trackW - ledGap * 7.0f) / 8.0f;
            for (int i = 0; i < 8; ++i) {
                if (auto* led = roundPoly(ledW, 5.0f, 2.5f, {36, 36, 46})) {
                    led->setPosition({12.0f + static_cast<float>(i) * (ledW + ledGap), 16.0f});
                    box->addChild(led, 2);
                    m_metroLeds[i] = geode::WeakRef<CCDrawNode>(led);
                }
            }
            c2->add(box, boxH, 0.0f);
        }
        grid.addHalf(c2);
    }

    // Card 3 (span-2): Tickrate & Frame Stepper
    if (auto* c3 = Card::create(grid.fullW(), "Tickrate & Frame Stepper", "axis_ic_cpu.png", "Physics")) {
        addToggle(c3, "TPS Bypass", "display.physics_tps", "Unlock physics engine tickrate");
        auto openTpsEditor = [this]() {
            openTpsValueEditor([this](int v) {
                applyInt("display.tps", v);
                afterChange();
            });
        };
        c3->add(intSliderRow(c3->bodyW(), "Target TPS", "display.tps", 60, 100000, 10, " TPS", 240,
            nullptr, nullptr, openTpsEditor), 52.0f, 2.0f);
        c3->add(protoButton("Type exact TPS", c3->bodyW(), 30.0f, BtnStyle::Default,
            "axis_ic_pencil.png", openTpsEditor), 30.0f, 4.0f);
        addToggle(c3, "Lock Physics Delta", "display.lock_delta", "Stable physics step delta");
        addToggle(c3, "Frame Stepper", "level.frame_stepper", "Advance one frame at a time", true);
        if (isDrawerOpen("level.frame_stepper")) {
            float dw = c3->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            RowSpec sp1{"Floating Step Button", "Show on-screen +1f touch button", "level.frame_stepper.floating_btn"};
            RowSpec sp2{"Hold to Advance", "Hold +1f to step continuously", "level.frame_stepper.hold_advance"};
            inner->add(moduleRow(dw, sp1), 44.0f);
            inner->add(moduleRow(dw, sp2), 44.0f);
            if (auto* box = wrapDrawerBox(c3->bodyW(), inner)) c3->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c3, "Click Between Frames (CBF)", "level.cbf", "Sub-tick input precision", true, false, false);
        if (isDrawerOpen("level.cbf")) {
            float dw = c3->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            RowSpec sp{"Click on Steps (COS)", "Snap inputs to physics steps", "level.cbf.click_on_steps"};
            inner->add(moduleRow(dw, sp), 44.0f);
            if (auto* box = wrapDrawerBox(c3->bodyW(), inner)) c3->add(box, box->getContentSize().height, 2.0f);
        }
        grid.addSpan2(c3);
    }

    grid.flush();
}

// --- 4. BOT & MACROS ---
void MobileShell::buildBot(Column* col, float w) {
    CardGrid grid(col, w);
    auto& cfg = Config::get();
    int botMode = std::clamp(cfg.getInt("replay.state", 0), 0, 2);
    std::string activeFile = cfg.getString("replay.filename", "");
    if (activeFile.empty()) activeFile = "No macro loaded";
    auto const& rt = axis::hacks::getRuntimeState();
    size_t totalF = rt.replayEvents.empty() ? 0 : static_cast<size_t>(rt.replayEvents.back().frame);
    size_t curF = static_cast<size_t>(std::max(0, rt.totalFrames));

    char const* statusStr = (botMode == 1) ? "Recording" : (botMode == 2 ? "Playing" : "Idle");

    // Card 1: Bot Mode & Transport
    if (auto* c1 = Card::create(grid.halfW(), "Bot Mode & Transport", "axis_ic_bot.png", statusStr)) {
        c1->add(segmentedBar(c1->bodyW(), {
            {"Disabled", 1},
            {"Record",   2},
            {"Playback", 0}
        }, botMode, [](int idx) {
            setReplayMode(idx);
        }), 38.0f, 9.0f);

        // Transport Box (.transport-box)
        float bw = c1->bodyW();
        constexpr float tH = 92.0f;
        auto acc = accentCol();
        cocos2d::ccColor3B tBg = (botMode == 2) ? blend(kBgDrawer, acc, 0.06f)
                               : (botMode == 1 ? blend(kBgDrawer, kDanger, 0.07f) : kBgDrawer);
        cocos2d::ccColor3B tBorder = (botMode == 2) ? blend(kBgDrawer, acc, 0.45f)
                                   : (botMode == 1 ? blend(kBgDrawer, kDanger, 0.48f) : kBorder);

        if (auto* tBox = roundBox(bw, tH, 10.0f, tBg, 255, tBorder, 255, 1.0f)) {
            if (auto* nameLbl = lbl(activeFile, FMonoBold, 11.2f, kText, bw * 0.50f)) {
                nameLbl->setAnchorPoint({0.0f, 0.5f});
                nameLbl->setPosition({10.0f, tH - 17.0f});
                tBox->addChild(nameLbl, 2);
            }
            auto* fLbl = lbl(fmt::format("Frame {} / {}", formatWithCommas(curF), formatWithCommas(totalF)),
                             FMonoBold, 10.2f, botMode == 1 ? kDanger : acc, bw * 0.46f);
            if (fLbl) {
                fLbl->setAnchorPoint({1.0f, 0.5f});
                fLbl->setPosition({bw - 10.0f, tH - 17.0f});
                tBox->addChild(fLbl, 2);
                m_botFrameLbl = geode::WeakRef<CCLabelBMFont>(fLbl);
            }

            // Progress bar
            float pW = bw - 20.0f;
            if (auto* pTrk = roundPoly(pW, 6.0f, 3.0f, {35, 35, 44})) {
                pTrk->setPosition({10.0f, tH - 35.0f});
                tBox->addChild(pTrk, 1);
                float ratio = (totalF > 0) ? std::clamp(static_cast<float>(curF) / static_cast<float>(totalF), 0.0f, 1.0f) : 0.0f;
                if (auto* pFill = roundPoly(pW, 6.0f, 3.0f, botMode == 1 ? kDanger : acc)) {
                    float const fillW = pW * ratio;
                    drawPillInto(pFill, fillW, 6.0f, botMode == 1 ? kDanger : acc);
                    pFill->setVisible(model::sliderFillVisible(fillW));
                    pTrk->addChild(pFill, 2);
                    m_botProgressFill = geode::WeakRef<CCDrawNode>(pFill);
                    m_botProgressRatio = ratio;
                }
            }

            // 3 Transport buttons: Play/Pause, Stop, Studio
            float btnGap = 6.0f;
            float btnW = (pW - btnGap * 2.0f) / 3.0f;
            if (auto* b1 = protoButton(botMode == 2 ? "Pause" : "Play", btnW, 34.0f, BtnStyle::Primary,
                    botMode == 2 ? "axis_ic_pause.png" : "axis_ic_play.png", [botMode]() {
                        setReplayMode(botMode == 2 ? 0 : 2);
                    })) {
                b1->setPosition({10.0f, 10.0f});
                tBox->addChild(b1, 3);
            }
            if (auto* b2 = protoButton("Stop", btnW, 34.0f, BtnStyle::Danger, "axis_ic_square_fill.png",
                    []() {
                        setReplayMode(0);
                    })) {
                b2->setPosition({10.0f + btnW + btnGap, 10.0f});
                tBox->addChild(b2, 3);
            }
            if (auto* b3 = protoButton("Studio", btnW, 34.0f, BtnStyle::Default, "axis_ic_restart.png",
                    []() {
                        MobileUI::get().openXdBotPopup();
                    })) {
                b3->setPosition({10.0f + (btnW + btnGap) * 2.0f, 10.0f});
                tBox->addChild(b3, 3);
            }

            c1->add(tBox, tH, 0.0f);
        }
        grid.addHalf(c1);
    }

    // Card 2: Macro Library
    auto files = axis::hacks::listReplays();
    if (auto* c2 = Card::create(grid.halfW(), "Macro Library", "axis_ic_list.png",
                                fmt::format("{} macros", files.size()))) {
        float bw = c2->bodyW();
        auto acc = accentCol();
        if (files.empty()) {
            if (auto* empty = lbl("No saved macros yet", FReg, 11.2f, kTextMuted)) {
                auto* holder = cocos2d::CCNode::create();
                holder->setContentSize({bw, 36.0f});
                empty->setAnchorPoint({0.5f, 0.5f});
                empty->setPosition({bw * 0.5f, 18.0f});
                holder->addChild(empty);
                c2->add(holder, 36.0f, 8.0f);
            }
        } else {
            int shown = 0;
            for (auto const& file : files) {
                if (shown >= 4) break;
                bool selected = (file == activeFile);
                constexpr float rH = 40.0f;
                auto* row = roundBox(bw, rH, 9.0f,
                    selected ? blend(kBgDrawer, acc, 0.11f) : kBgDrawer, 255,
                    selected ? blend(kBgDrawer, acc, 0.45f) : cocos2d::ccColor3B{36, 36, 44}, 255, 1.0f);
                if (!row) continue;

                if (auto* nLbl = lbl(file, FMonoBold, 11.0f, selected ? acc : kText, bw - 78.0f)) {
                    nLbl->setAnchorPoint({0.0f, 0.5f});
                    nLbl->setPosition({10.0f, rH * 0.5f + 5.0f});
                    row->addChild(nLbl, 2);
                }
                if (auto* sub = lbl(selected ? "Active macro" : "Saved replay", FMono, 9.5f, kTextDim, bw - 78.0f)) {
                    sub->setAnchorPoint({0.0f, 0.5f});
                    sub->setPosition({10.0f, 11.0f});
                    row->addChild(sub, 2);
                }

                // Mini action buttons: Load (play) + Delete (trash)
                auto* m = CCMenu::create();
                if (m) {
                    m->setAnchorPoint({0.0f, 0.0f});
                    m->setContentSize({bw, rH});
                    std::string fName = file;

                    if (auto* loadBox = roundBox(28.0f, 28.0f, 14.0f, kBgHover, 255)) {
                        if (auto* ic = icon("axis_ic_play.png", 12.0f, selected ? acc : kTextDim)) {
                            ic->setPosition({14.0f, 14.0f});
                            loadBox->addChild(ic, 2);
                        }
                        if (auto* it = CCMenuItemExt::createSpriteExtra(loadBox, [fName](CCObject*) {
                            if (axis::hacks::loadReplay(fName)) {
                                Config::get().setString("replay.filename", fName);
                                Config::get().markDirty();
                                postToast(fmt::format("Loaded: {}", fName), kSuccess);
                                afterChange(false);
                            }
                        })) {
                            it->m_scaleMultiplier = 0.94f;
                            it->setPosition({bw - 48.0f, rH * 0.5f});
                            m->addChild(it);
                        }
                    }

                    if (auto* delBox = roundBox(28.0f, 28.0f, 14.0f, kBgHover, 255)) {
                        if (auto* ic = icon("axis_ic_trash_2.png", 12.0f, kDanger)) {
                            ic->setPosition({14.0f, 14.0f});
                            delBox->addChild(ic, 2);
                        }
                        if (auto* it = CCMenuItemExt::createSpriteExtra(delBox, [fName](CCObject*) {
                            Config::get().setString("replay.filename", fName);
                            axis::hacks::deleteCurrentReplay();
                            postToast(fmt::format("Deleted: {}", fName), kWarning);
                            afterChange(false);
                        })) {
                            it->m_scaleMultiplier = 0.94f;
                            it->setPosition({bw - 18.0f, rH * 0.5f});
                            m->addChild(it);
                        }
                    }
                    row->addChild(m, 3);
                }

                c2->add(row, rH, 6.0f);
                ++shown;
            }
        }
        c2->add(protoButton("Save Current Macro", bw, 34.0f, BtnStyle::Primary, "axis_ic_plus.png",
            []() {
                axis::hacks::saveCurrentReplay(false);
                postToast("Macro saved", kSuccess);
                // The new macro row is not a switch: it can appear on the next tick.
                afterChange(false);
            }), 34.0f, 0.0f);
        grid.addHalf(c2);
    }

    // Card 3 (span-2): Accuracy & Replay
    if (auto* c3 = Card::create(grid.fullW(), "Accuracy & Replay", "axis_ic_shield.png", "Sync")) {
        addToggle(c3, "Block Inputs", "replay.block_inputs", "Ignore touch input during replay");
        addToggle(c3, "Allow Randomness", "replay.allow_randomness", "Allow physics RNG variance");
        addToggle(c3, "Lock Physics Delta", "display.lock_delta", "Stabilize physics delta on Android");
        addToggle(c3, "Auto-Save Macro", "replay.auto_save", "Save automatically when recording stops");
        addToggle(c3, "Macro Status Label", "status.replay_state", "Show Bot state in HUD", false, false, false);
        grid.addSpan2(c3);
    }

    grid.flush();
}

// --- 5. COSMETIC ---
void MobileShell::buildCosmetic(Column* col, float w) {
    CardGrid grid(col, w);

    if (auto* c1 = Card::create(grid.halfW(), "World & Clarity", "axis_ic_sparkles.png", "Visuals")) {
        addToggle(c1, "Layout Mode", "level.show_layout", "Hide decorations for clarity", true);
        if (isDrawerOpen("level.show_layout")) {
            float dw = c1->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            inner->add(protoButton("Layout Color Options", dw, 32.0f, BtnStyle::Primary, "axis_ic_settings.png",
                []() { openHackOptionsPopup("level.show_layout", "Show Layout"); }), 32.0f);
            if (auto* box = wrapDrawerBox(c1->bodyW(), inner)) c1->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c1, "Hide Particles", "cosmetic.no_particles", "Remove particles for stable FPS");
        addToggle(c1, "No Pulse", "cosmetic.no_pulse", "Disable audio object pulsing");
        addToggle(c1, "No Glow", "cosmetic.no_glow", "Remove object glow");
        addToggle(c1, "No Shaders", "cosmetic.no_shaders", "Disable camera shaders");
        addToggle(c1, "Hide Attempts", "interface.hide_attempt", "Hide attempt text in level");
        addToggle(c1, "Hide Pause Button", "cosmetic.hide_pause_button", "Hide in-game pause button", false, false, false);
        grid.addHalf(c1);
    }

    if (auto* c2 = Card::create(grid.halfW(), "Player & Trail", "axis_ic_eye.png", "Style")) {
        addToggle(c2, "Solid Wave Trail", "cosmetic.solid_wave_trail", "Solid trail without blending");
        addToggle(c2, "Wave Pulse Size", "cosmetic.wave_pulse_size", "Custom wave trail width", true);
        if (isDrawerOpen("cosmetic.wave_pulse_size")) {
            float dw = c2->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            inner->add(floatSliderRow(dw, "Pulse Size", "cosmetic.wave_pulse_size.mult",
                0.0f, 5.0f, 0.1f, 1, "x", 2.1f), 52.0f);
            if (auto* box = wrapDrawerBox(c2->bodyW(), inner)) c2->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c2, "No Wave Trail", "cosmetic.no_wave_trail", "Remove wave trail");
        addToggle(c2, "Trail Always On", "cosmetic.trail_always_on", "Keep player trail visible");
        addToggle(c2, "Hide Player", "cosmetic.hide_player", "Make the player invisible");
        addToggle(c2, "Accurate Percentage", "cosmetic.accurate_percentage", "Decimal level percentage", true);
        if (isDrawerOpen("cosmetic.accurate_percentage")) {
            float dw = c2->bodyW() - 26.0f;
            auto* inner = Column::create(dw, 4.0f);
            inner->add(intSliderRow(dw, "Decimals", "cosmetic.accurate_percentage.decimals", 0, 6, 1, "", 2), 52.0f);
            if (auto* box = wrapDrawerBox(c2->bodyW(), inner)) c2->add(box, box->getContentSize().height, 2.0f);
        }
        addToggle(c2, "No Death Effect", "cosmetic.no_death_effect", "Skip death animation");
        addToggle(c2, "No Camera Zoom", "cosmetic.no_camera_zoom", "Disable zoom triggers");
        addToggle(c2, "No Shake", "cosmetic.no_shake", "Disable screen shake", false, false, false);
        grid.addHalf(c2);
    }

    // Card 3: Effects & Portals — every desktop cosmetic toggle that the shell did
    // not draw (and search therefore could not find).
    if (auto* c3 = Card::create(grid.halfW(), "Effects & Portals", "axis_ic_sparkles.png", "Effects")) {
        addToggle(c3, "No Particles Classic", "cosmetic.no_particles_classic", "Remove classic-mode particles");
        addToggle(c3, "No End Shake", "cosmetic.no_end_shake", "Remove the endscreen shake");
        addToggle(c3, "No Respawn Flash", "cosmetic.no_respawn_flash", "Skip the respawn flash");
        addToggle(c3, "No Circle Effect", "cosmetic.no_circle_effect", "Remove portal circle effects");
        addToggle(c3, "No Orb Ring", "cosmetic.no_orb_ring", "Hide the orb activation ring");
        addToggle(c3, "No Portal Circle", "cosmetic.no_portal_circle", "Hide the portal circle");
        addToggle(c3, "No Portal Lightning", "cosmetic.no_portal_lightning", "Remove portal lightning");
        addToggle(c3, "No Wave Pulse", "cosmetic.no_wave_pulse", "Disable the wave pulse");
        addToggle(c3, "No Trail Behind Wave", "cosmetic.no_trail_behind_wave", "Keep the trail above the wave");
        addToggle(c3, "Stop Triggers on Death", "cosmetic.stop_triggers_on_death", "Stop trigger effects on death", false, false, false);
        grid.addHalf(c3);
    }

    // Card 4: Trails & Player
    if (auto* c4 = Card::create(grid.halfW(), "Trails & Player", "axis_ic_eye.png", "Style")) {
        addToggle(c4, "No Trail", "cosmetic.no_trail", "Remove the player trail");
        addToggle(c4, "No Ghost Trail", "cosmetic.no_ghost_trail", "Remove the ghost trail");
        addToggle(c4, "No Dash Fire", "cosmetic.no_dash_fire", "Remove dash fire");
        addToggle(c4, "No Robot Fire", "cosmetic.no_robot_fire", "Remove robot fire");
        addToggle(c4, "No Spider Dash", "cosmetic.no_spider_dash", "Remove spider dash effects");
        addToggle(c4, "No Swing Fire", "cosmetic.no_swing_fire", "Remove swing fire");
        addToggle(c4, "Player on Top", "cosmetic.player_on_top", "Draw the player above objects");
        addToggle(c4, "Player 1 on Top", "cosmetic.player_1_on_top", "Draw Player 1 above Player 2", false, false, false);
        grid.addHalf(c4);
    }

    // Card 5: Endscreens & Mirror
    if (auto* c5 = Card::create(grid.halfW(), "Endscreens & Mirror", "axis_ic_monitor.png", "Display")) {
        addToggle(c5, "Show Total Attempts", "cosmetic.show_total_attempts", "Show total attempts on the endscreen");
        addToggle(c5, "No New Best Popup", "cosmetic.no_new_best_popup", "Skip the new-best popup");
        addToggle(c5, "No Mirror", "cosmetic.no_mirror", "Disable mirror mode", false, false, false);
        grid.addHalf(c5);
    }

    grid.flush();
}

// --- 6. CREATOR ---
void MobileShell::buildCreator(Column* col, float w) {
    CardGrid grid(col, w);

    if (auto* c1 = Card::create(grid.halfW(), "Editor Bypasses", "axis_ic_wrench.png", "Unlocks")) {
        addToggle(c1, "Copy Hack", "creator.copy_hack", "Copy online levels without password");
        addToggle(c1, "Verify Bypass", "creator.verify_hack", "Publish levels without verifying");
        addToggle(c1, "Level Edit", "creator.level_edit", "Edit any online level");
        addToggle(c1, "Custom Object Bypass", "creator.custom_object_bypass", "Remove custom object limit");
        addToggle(c1, "No Copy Mark", "creator.no_c_mark", "Hide the copied-level mark");
        addToggle(c1, "Default Song Bypass", "creator.default_song_bypass", "Allow default songs", false, false, false);
        grid.addHalf(c1);
    }

    if (auto* c2 = Card::create(grid.halfW(), "Editor Workspace", "axis_ic_sliders_horizontal.png", "Tools")) {
        addToggle(c2, "Smooth Editor Trail", "creator.smooth_editor_trail", "Smooth playtest trail in editor");
        addToggle(c2, "Free Scroll", "creator.free_scroll", "Scroll past editor canvas limits");
        addToggle(c2, "Hide Editor Grid", "creator.hide_grid", "Hide grid lines in editor");
        addToggle(c2, "Hide Editor UI", "creator.hide_ui", "Hide editor interface");
        addToggle(c2, "Toolbox Bypass", "creator.toolbox_button_bypass", "Unlock toolbox limits", false, false, false);
        grid.addHalf(c2);
    }

    grid.flush();
}

// --- 7. BYPASS ---
void MobileShell::buildBypass(Column* col, float w) {
    CardGrid grid(col, w);

    if (auto* c1 = Card::create(grid.halfW(), "Client Unlocks", "axis_ic_shield_check.png", "Content")) {
        addToggle(c1, "Unlock All Icons", "bypass.unlock_icons", "Unlock all icons, trails and colors");
        addToggle(c1, "Unlock All Levels", "bypass.main_levels", "Unlock all official main levels");
        addToggle(c1, "Music Unlocker", "bypass.music_unlocker", "Unlock custom song slots");
        addToggle(c1, "Unlock Shops", "bypass.unlock_shops", "Unlock all in-game shops");
        addToggle(c1, "Unlock Vaults", "bypass.unlock_vaults", "Unlock all secret vaults");
        addToggle(c1, "Treasure Room", "bypass.treasure_room", "Unlock the Treasure Room", false, false, false);
        addToggle(c1, "Fast Chests", "universal.fast_chests", "Speed up the chest animation", false, false, false);
        grid.addHalf(c1);
    }

    if (auto* c2 = Card::create(grid.halfW(), "Limits & Protection", "axis_ic_shield.png", "Limits")) {
        addToggle(c2, "Slider Limit Bypass", "bypass.slider_limit", "Allow values past slider limits");
        addToggle(c2, "Text Length Bypass", "bypass.text_length", "Bypass text input length limits");
        addToggle(c2, "Anticheat Bypass", "bypass.anti_kick", "Prevent automatic local kicks");
        addToggle(c2, "Challenge Bypass", "bypass.challenge", "Unlock Vault Challenge level");
        addToggle(c2, "Keymaster Bypass", "bypass.keymaster", "Unlock Keymaster doors", false, false, false);
        grid.addHalf(c2);
    }

    grid.flush();
}

// --- 8. INTERFACE ---
void MobileShell::buildInterface(Column* col, float w) {
    CardGrid grid(col, w);

    // Card 1: Theme & Appearance
    if (auto* c1 = Card::create(grid.halfW(), "Theme & Appearance", "axis_ic_sliders_horizontal.png", "Live")) {
        c1->add(accentSwatchRow(c1->bodyW(), "Accent Color"), 36.0f, 4.0f);
        auto opSlider = makeSliderBlock(c1->bodyW(), "Panel Opacity", 0.72f, 1.00f, 0.01f,
            panelOpacityF(), 0.98f,
            [](float v) { return fmt::format("{:.0f}%", v * 100.0f); },
            [this](float v) {
                applyFloat("home.theme.panel_opacity", v);
                this->rebuildWindowBg();
                this->buildRail();
                this->buildTelemetry();
            });
        c1->add(opSlider.node, 52.0f, 2.0f);
        c1->add(intSliderRow(c1->bodyW(), "Corner Radius", "home.theme.corner_radius",
            4, 20, 1, "px", 12, [this](int) {
                this->refreshChrome();
            }), 52.0f, 2.0f);
        auto animSlider = makeSliderBlock(c1->bodyW(), "Animation Speed", 0.25f, 2.00f, 0.05f,
            animSpeedX(), 1.00f,
            [](float v) { return fmt::format("{:.2f}x", v); },
            [](float v) { setAnimSpeedX(v); });
        c1->add(animSlider.node, 52.0f, 6.0f);
        c1->add(protoButton("Replay Tab Animation", c1->bodyW(), 34.0f, BtnStyle::Primary, "axis_ic_play.png",
            [this]() { this->rebuildContent(true, false); }), 34.0f, 0.0f);
        grid.addHalf(c1);
    }

    // Card 2: Floating Button (FAB)
    if (auto* c2 = Card::create(grid.halfW(), "Floating Button (FAB)", "axis_ic_gamepad_2.png", "Android")) {
        auto sizeSlider = makeSliderBlock(c2->bodyW(), "FAB Size", 40.0f, 68.0f, 2.0f,
            Config::get().getFloat("home.floating_button.size", 52.0f), 52.0f,
            [](float v) { return fmt::format("{:.0f}px", v); },
            [](float v) { applyFloat("home.floating_button.size", v); });
        c2->add(sizeSlider.node, 52.0f, 2.0f);

        auto opSlider = makeSliderBlock(c2->bodyW(), "Idle Opacity", 0.25f, 1.00f, 0.05f,
            Config::get().getFloat("home.floating_button.idle_opacity", 0.55f), 0.55f,
            [](float v) { return fmt::format("{:.0f}%", v * 100.0f); },
            [](float v) { applyFloat("home.floating_button.idle_opacity", v); });
        c2->add(opSlider.node, 52.0f, 2.0f);

        addToggle(c2, "Show Floating Button", "home.floating_button", "Draggable Axis FAB overlay");
        addToggle(c2, "Snap to Edge", "home.floating_button.snap_to_edge", "Magnetic snap to left/right edge");
        addToggle(c2, "Lock FAB Position", "home.floating_button.allow_drag", "Prevent accidental FAB dragging", false, true);
        addToggle(c2, "Show in Gameplay", "home.floating_button.show_in_level", "Keep FAB visible in levels", false, false, false);
        grid.addHalf(c2);
    }

    // Card 3: On-Screen Touch Widgets — moved here from the retired Controls tab:
    // these are settings, not a day-to-day screen.
    if (auto* c3 = Card::create(grid.halfW(), "On-Screen Touch Widgets", "axis_ic_gamepad_2.png", "Overlay")) {
        addToggle(c3, "Floating StartPos Arrows (< >)", "level.startpos_switcher.classic_ui",
                  "Cycle StartPos with a tap on screen");
        addToggle(c3, "Floating Frame Stepper Button", "level.frame_stepper.floating_btn",
                  "Step +1 frame from floating button");
        auto wOp = makeSliderBlock(c3->bodyW(), "Widget Opacity", 0.30f, 1.00f, 0.05f,
            Config::get().getFloat("home.widgets.opacity", 0.88f), 0.88f,
            [](float v) { return fmt::format("{:.0f}%", v * 100.0f); },
            [](float v) { applyFloat("home.widgets.opacity", v); });
        c3->add(wOp.node, 52.0f, 6.0f);
        c3->add(protoButton("Close Menu & Test Widgets", c3->bodyW(), 34.0f, BtnStyle::Primary, "axis_ic_eye.png",
            [this]() { this->closeNow(); }), 34.0f, 0.0f);
        grid.addHalf(c3);
    }

    // Card 4: External Keyboard / Controller — same move: bindings belong in Settings.
    if (auto* c4 = Card::create(grid.halfW(), "External Keyboard / Controller", "axis_ic_cpu.png", "BT / USB")) {
        struct QuickBind { char const* id; char const* label; };
        static QuickBind const kDefaults[] = {
            {"level.noclip", "Noclip"},
            {"speedhack.enabled", "Speedhack"},
            {"level.show_hitboxes", "Show Hitboxes"},
            {"level.frame_stepper", "Frame Stepper"},
            {"status.hide", "Hide HUD"}
        };

        auto& kb = KeybindManager::get();
        float bw = c4->bodyW();
        for (size_t i = 0; i < std::size(kDefaults); ++i) {
            auto const& b = kDefaults[i];
            auto code = kb.getKeybindForHack(b.id);
            std::string keyTxt = (code != cocos2d::KEY_None) ? KeybindManager::keyToString(code) : "";
            bool unbound = keyTxt.empty();

            auto* row = cocos2d::CCNode::create();
            row->setAnchorPoint({0.0f, 0.0f});
            row->setContentSize({bw, 42.0f});

            if (auto* l = lbl(b.label, FSemi, 12.0f, kText, bw - 104.0f)) {
                l->setAnchorPoint({0.0f, 0.5f});
                l->setPosition({2.0f, 21.0f});
                row->addChild(l, 2);
            }

            constexpr float pillW = 86.0f;
            constexpr float pillH = 30.0f;
            auto* pill = roundBox(pillW, pillH, 8.0f, kBgDrawer, 255,
                                  unbound ? kBorder : cocos2d::ccColor3B{53, 53, 68}, 255, 1.0f);
            if (pill) {
                if (auto* kl = lbl(unbound ? "Unbound" : keyTxt, FMonoBold, 10.5f,
                                   unbound ? kTextMuted : kText, pillW - 10.0f)) {
                    kl->setAnchorPoint({0.5f, 0.5f});
                    kl->setPosition({pillW * 0.5f, pillH * 0.5f});
                    pill->addChild(kl, 2);
                }
                auto* m = CCMenu::create();
                if (m) {
                    m->setAnchorPoint({0.0f, 0.0f});
                    m->setContentSize({bw, 42.0f});
                    std::string id = b.id;
                    std::string name = b.label;
                    if (auto* it = CCMenuItemExt::createSpriteExtra(pill, [this, id, name, unbound](CCObject*) {
                        auto& km = KeybindManager::get();
                        if (!unbound) {
                            km.removeKeybind(id);
                            this->showToast(fmt::format("{} bind cleared", name), kWarning);
                            this->rebuildContent(false, true);
                        } else {
                            km.setBindMode(axis::core::BindMode::SetHack);
                            km.handleHackClick(id, name);
                            this->showToast(fmt::format("Press a key for {}", name), accentCol());
                        }
                    })) {
                        it->m_scaleMultiplier = 0.94f;
                        it->setPosition({bw - pillW * 0.5f - 2.0f, 21.0f});
                        m->addChild(it);
                    }
                    row->addChild(m, 3);
                }
            }
            if (i + 1 < std::size(kDefaults)) hairline(row, 2.0f, 0.0f, bw - 4.0f, 12);
            c4->add(row, 42.0f, 0.0f);
        }
        grid.addHalf(c4);
    }

    // Card 5: Game UI — the desktop Interface toggles that hide or keep pieces of
    // the game's own HUD and menu chrome. Missing here meant they did not exist on
    // Android at all, not even in search.
    if (auto* c5 = Card::create(grid.halfW(), "Game UI", "axis_ic_eye.png", "Overlays")) {
        addToggle(c5, "Show Bottom Bar", "interface.show_bottom_bar", "Keep the in-level bottom bar visible");
        addToggle(c5, "Hide Endscreen Cheats", "interface.hide_endscreen_cheats", "Hide the cheat dot on the endscreen");
        addToggle(c5, "Hide Endscreen Extras", "interface.hide_endscreen_extras", "Hide extra endscreen elements");
        addToggle(c5, "Hide Menu Snow", "interface.hide_menu_snow", "Remove snow from the main menu");
        addToggle(c5, "Hide Iconic on Pause", "interface.hide_pause_iconic", "Hide the Iconic overlay on pause");
        addToggle(c5, "Hide RobsVault Shortcut", "interface.hide_robsvault", "Hide the RobsVault shortcut");
        addToggle(c5, "Safe Mode Popup", "cheat_safety.safe_mode_popup", "Warn when Safe Mode is about to trip", false, false, false);
        grid.addHalf(c5);
    }

    // Card 6: Universal — the client-wide tweaks from the desktop menu.
    if (auto* c6 = Card::create(grid.halfW(), "Universal", "axis_ic_settings.png", "Client")) {
        addToggle(c6, "Allow Low Volume", "universal.allow_low_volume", "Allow volume below the game minimum");
        addToggle(c6, "Compact Lists", "universal.compact_lists", "Tighter level and comment lists");
        addToggle(c6, "Main Menu Play", "universal.main_menu_play", "Control the main-menu icon");
        addToggle(c6, "No Music Fade Out", "universal.no_music_fade_out", "Keep menu music at full volume");
        addToggle(c6, "No Transition", "universal.no_transition", "Skip scene transitions");
        addToggle(c6, "Transparent Lists", "universal.transparent_lists", "Transparent list backgrounds");
        addToggle(c6, "Disable in Editor", "keybinds.disable_in_editor", "Ignore keybinds inside the editor", false, false, false);
        grid.addHalf(c6);
    }

    // Card 7 (span-2): Reset — the global counterpart of the Reset row every hack
    // menu carries. Deferred to the next frame because it rebuilds the page it is
    // called from.
    if (auto* c3 = Card::create(grid.fullW(), "Reset", "axis_ic_eraser.png", "Defaults")) {
        c3->add(protoButton("Reset all settings to default", c3->bodyW(), 36.0f, BtnStyle::Danger, nullptr,
            [this]() {
                // Every other destructive action in the menu asks first; this one used
                // to wipe the whole config on a single tap.
                geode::WeakRef<MobileShell> self(this);
                openConfirmPopup("Reset all settings",
                    "Restore every Axis setting, on both platforms, to its default value?",
                    "Reset", [self]() {
                        if (auto shell = self.lock()) {
                            Config::get().resetAllToDefaults();
                            Config::get().flushSave(true);
                            // Turning every hack off must also stop its hooks: the
                            // reset only rewrites the config.
                            resyncHackSideEffects();
                            shell->rebuildWindowBg();
                            shell->buildRail();
                            shell->buildTelemetry();
                            shell->rebuildContent(false, false);
                            shell->showToast("All settings reset to default", kWarning);
                        }
                    });
            }), 36.0f, 0.0f);
        grid.addSpan2(c3);
    }

    grid.flush();
}

// --- 10. INPUT BUFFER ---
void MobileShell::buildInput(Column* col, float w) {
    CardGrid grid(col, w);

    if (auto* c1 = Card::create(grid.fullW(), "Input Buffer", "axis_ic_input_buffer.png", "Assist")) {
        addToggle(c1, "Input Buffer", "level.input_buffer",
                  "Hold an early tap for the landing/orb, or delay a jump that would die", true);

        auto setPreset = [](int idx) {
            static constexpr int kTicks[] = {2, 4, 8, 16};
            if (idx >= 0 && idx < 4) {
                Config::get().setInt("level.input_buffer.window", kTicks[idx]);
                Config::get().markDirty();
                Config::get().syncFastCache();
            }
        };
        if (auto* row = cycleRow(c1->bodyW(), "Window", "level.input_buffer.window_tier",
                                 {"2 ticks", "4 ticks", "8 ticks", "16 ticks", "Custom"},
                                 "How far a click may move forward", setPreset)) {
            c1->add(row, 48.0f, 0.0f);
        }
        if (auto* row = cycleRow(c1->bodyW(), "On Ground", "level.input_buffer.ground",
                                 {"Off", "Landing + Predict"},
                                 "Cube, ball, robot and spider: an early tap waits, a fatal jump moves later",
                                 nullptr)) {
            c1->add(row, 48.0f, 0.0f);
        }
        if (auto* row = cycleRow(c1->bodyW(), "In Flight", "level.input_buffer.flight",
                                 {"Off", "Min Hold", "Predictive"},
                                 "Ship, UFO, wave and swing keep a minimum hold",
                                 nullptr)) {
            c1->add(row, 48.0f, 0.0f);
        }
        grid.addSpan2(c1);
    }

    // Live counters. A quiet buffer and a buffer that never sees a click look the same
    // from the outside, so the page shows what the hook received and what it moved.
    if (auto* c3 = Card::create(grid.fullW(), "Buffer Activity", "axis_ic_cpu.png", "Live")) {
        auto const stats = axis::hacks::inputBufferStats();
        if (auto* row = cocos2d::CCNode::create()) {
            row->setAnchorPoint({0.0f, 0.0f});
            row->setContentSize({c3->bodyW(), 52.0f});
            auto* text = aurora::labelWrapped(
                fmt::format("Hook events {}  -  Clicks seen {}  -  Held back {}  -  Sent {}  -  Expired {}",
                            stats.hookEvents, stats.received, stats.held, stats.fired, stats.expired),
                0, 11.0f, kText, c3->bodyW() - 4.0f);
            if (text) {
                text->setAnchorPoint({0.0f, 0.5f});
                text->setPosition({2.0f, 32.0f});
                row->addChild(text, 2);
            }
            std::string note = axis::hacks::isInputBufferOtherModActive()
                ? std::string("Another input buffer mod (basu.input-buffer) is on: prediction is off, landing buffer still works. Reopen this page to refresh.")
                : std::string("Reopen this page to refresh. The same numbers go to the Geode log.");
            if (auto* hint = aurora::labelWrapped(
                    note, 0, 10.2f, kTextDim, c3->bodyW() - 4.0f)) {
                hint->setAnchorPoint({0.0f, 0.5f});
                hint->setPosition({2.0f, 12.0f});
                row->addChild(hint, 2);
            }
            c3->add(row, 52.0f, 0.0f);
        }
        grid.addSpan2(c3);
    }

    if (auto* c2 = Card::create(grid.fullW(), "Fair Play", "axis_ic_info.png", "Note")) {
        auto* row = cocos2d::CCNode::create();
        if (row) {
            row->setAnchorPoint({0.0f, 0.0f});
            row->setContentSize({c2->bodyW(), 34.0f});
            if (auto* text = aurora::labelWrapped(
                    "Input assist: runs made with this on do not count for leaderboards.",
                    0, 10.4f, kTextDim, c2->bodyW() - 4.0f)) {
                text->setAnchorPoint({0.0f, 0.5f});
                text->setPosition({2.0f, 17.0f});
                row->addChild(text, 2);
            }
            c2->add(row, 34.0f, 0.0f);
        }
        grid.addSpan2(c2);
    }

    grid.flush();
}

// --- 9. HUD LABELS ---
void MobileShell::buildLabels(Column* col, float w) {
    CardGrid grid(col, w);
    auto& cfg = Config::get();
    auto entries = hudLabelEntries();

    int shown = 0;
    for (auto const& e : entries) {
        if (cfg.getBool(e.second, false)) ++shown;
    }

    // Appearance first: the two global knobs in one place, then the full list.
    if (auto* c1 = Card::create(grid.fullW(), "Appearance", "axis_ic_sliders_horizontal.png",
                                fmt::format("{} of {} shown", shown, entries.size()))) {
        addToggle(c1, "Hide All Labels", "status.hide", "Hide every HUD label at once");
        addToggle(c1, "Hide Recording Label", "status.hide_recording_label", "Hide the corner Recording tag");
        auto scale = makeSliderBlock(c1->bodyW(), "Label Scale", 0.20f, 3.00f, 0.01f,
            cfg.getFloat("status.scale", 1.0f), 1.0f,
            [](float v) { return fmt::format("{:.2f}x", v); },
            [](float v) { applyFloat("status.scale", v); });
        c1->add(scale.node, 52.0f, 2.0f);
        auto opacity = makeSliderBlock(c1->bodyW(), "Label Opacity", 0.05f, 1.00f, 0.01f,
            cfg.getFloat("status.opacity", 1.0f), 1.0f,
            [](float v) { return fmt::format("{:.0f}%", v * 100.0f); },
            [](float v) { applyFloat("status.opacity", v); });
        c1->add(opacity.node, 52.0f, 2.0f);
        c1->add(protoButton("Reset Appearance", c1->bodyW(), 32.0f, BtnStyle::Default, "axis_ic_restart.png",
            [this]() {
                applyFloat("status.scale", 1.0f);
                applyFloat("status.opacity", 1.0f);
                this->rebuildContent(false, true);
                this->showToast("Label appearance reset", kSuccess);
            }), 32.0f, 0.0f);
        grid.addSpan2(c1);
    }

    // One row per label, with the gear opening that label's own options. The old
    // Controls tab buried these behind a second "Manage Labels" popup; here they are
    // the page itself, so showing or hiding a label is one tap.
    if (auto* c2 = Card::create(grid.fullW(), "Visible Labels", "axis_ic_list.png",
                                fmt::format("{} labels", entries.size()))) {
        for (auto const& e : entries) {
            bool hasOptions = hasHackOptionsPopup(e.second);
            addToggle(c2, e.first.c_str(), e.second.c_str(), "", hasOptions, false, true);
        }
        grid.addSpan2(c2);
    }

    grid.flush();
}

// ============================================================================
// Top-Center Floating Toasts (.toast-stack)
// ============================================================================
void MobileShell::showToast(std::string const& text, cocos2d::ccColor3B col) {
    if (!m_stageRoot) return;
    if (m_toast) {
        m_toast->removeFromParent();
        m_toast = nullptr;
    }

    auto* toast = aurora::toast(text, col);
    if (!toast) return;

    float targetY = kDesignH - 27.0f;
    toast->setPosition({kDesignW * 0.5f, targetY + 14.0f});
    toast->setScale(0.92f);
    m_stageRoot->addChild(toast, 90);
    m_toast = toast;

    float m = animMult();
    toast->runAction(cocos2d::CCSpawn::create(
        cocos2d::CCEaseBackOut::create(cocos2d::CCMoveTo::create(0.24f * m, {kDesignW * 0.5f, targetY})),
        cocos2d::CCEaseBackOut::create(cocos2d::CCScaleTo::create(0.24f * m, 1.0f)),
        nullptr));
    toast->runAction(cocos2d::CCSequence::create(
        cocos2d::CCDelayTime::create(2.1f * m),
        cocos2d::CCEaseIn::create(cocos2d::CCMoveBy::create(0.18f * m, {0.0f, 12.0f}), 1.6f),
        cocos2d::CCCallFuncN::create(this, callfuncN_selector(MobileShell::toastFinished)),
        nullptr));
}

void MobileShell::toastFinished(cocos2d::CCNode* sender) {
    if (!sender) return;
    if (m_toast == sender) m_toast = nullptr;
    sender->removeFromParent();
}

// ============================================================================
// Directional Slide-Over Sheets (1=Search Top, 2=Theme Right, 3=Profiles Right,
// 4=Active Modules Left)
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

// Axis-aligned world rectangle of a local rect inside `node` (rotation is zero
// everywhere in the shell, so two converted corners carry the whole transform).
cocos2d::CCRect worldRect(cocos2d::CCNode* node, cocos2d::CCRect local) {
    if (!node) return cocos2d::CCRect(0.0f, 0.0f, 0.0f, 0.0f);
    auto a = node->convertToWorldSpace({local.origin.x, local.origin.y});
    auto b = node->convertToWorldSpace({local.origin.x + local.size.width,
                                        local.origin.y + local.size.height});
    return cocos2d::CCRect(std::min(a.x, b.x), std::min(a.y, b.y),
                           std::fabs(b.x - a.x), std::fabs(b.y - a.y));
}

// The sheet's modality gate. Every tap outside the panel closes the sheet, and the
// tap is swallowed so nothing behind the sheet can act on it. The previous version
// tiled four rectangles around the panel, which left the bands outside the stage
// and the 10-unit strips above and below the panel dead, so in practice only the
// wide side of the panel dismissed. A single catcher that treats the panel as a
// hole has no gaps, and it runs ahead of the menus (priority -1000 vs -128) so a
// scrim or a menu can never eat the tap first; taps inside the panel return false
// and are handled normally, which is why the sheet's own controls still work.
class SheetDismissGate : public cocos2d::CCLayer {
public:
    static SheetDismissGate* create(cocos2d::CCRect panelWorld, std::function<void()> onDismiss) {
        auto* ret = new SheetDismissGate();
        if (ret && ret->initGate(panelWorld, std::move(onDismiss))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_onDismiss || !touch) return false;
        if (m_panel.containsPoint(touch->getLocation())) return false;
        m_armed = true;
        return true;
    }

    void ccTouchMoved(cocos2d::CCTouch*, cocos2d::CCEvent*) override {}

    void ccTouchEnded(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        bool fire = m_armed;
        m_armed = false;
        if (fire && m_onDismiss) m_onDismiss();
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override { m_armed = false; }

protected:
    bool initGate(cocos2d::CCRect panelWorld, std::function<void()> cb) {
        if (!cocos2d::CCLayer::init()) return false;
        m_panel = panelWorld;
        m_onDismiss = std::move(cb);
        this->setTouchEnabled(true);
        this->setTouchPriority(model::layout::kSheetDismissTouchPriority);
        this->setTouchMode(cocos2d::kCCTouchesOneByOne);
        return true;
    }

    cocos2d::CCRect m_panel;
    std::function<void()> m_onDismiss;
    bool m_armed = false;
};

// The result switches of the search sheet answer here, not through the result CCMenu.
// On device the sheet's handlers were not reliable: GD's popup forces its own priority on
// the touch handlers inside it, the text field is registered at -500, and the result
// ScrollLayer sits in the same band, so a tap on a switch could be claimed by a handler
// that has nothing to do with it. This layer is added inside the scroll's content, so its
// rects follow the scroll, and it registers ahead of every other handler in the sheet.
// It returns false outside the switch rects, so the field, the chips and the list keep
// their own taps and drags. The action runs on release, like a menu item, and a drag that
// leaves the switch cancels it so a scroll gesture never flips a hack.
class SheetHitLayer : public cocos2d::CCLayer {
public:
    struct Hit {
        cocos2d::CCRect rect;
        std::function<void()> action;
    };

    static SheetHitLayer* create(std::vector<Hit> hits) {
        auto* ret = new SheetHitLayer();
        if (ret && ret->initHits(std::move(hits))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        m_active = -1;
        if (!touch) return false;
        auto const p = this->convertToNodeSpace(touch->getLocation());
        for (std::size_t i = 0; i < m_hits.size(); ++i) {
            if (m_hits[i].rect.containsPoint(p)) {
                m_active = static_cast<int>(i);
                return true;
            }
        }
        return false;
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (m_active < 0 || !touch) return;
        auto const p = this->convertToNodeSpace(touch->getLocation());
        if (!m_hits[static_cast<std::size_t>(m_active)].rect.containsPoint(p)) {
            m_active = -1;
        }
    }

    void ccTouchEnded(cocos2d::CCTouch*, cocos2d::CCEvent*) override {
        int const idx = m_active;
        m_active = -1;
        if (idx < 0 || static_cast<std::size_t>(idx) >= m_hits.size()) return;
        if (auto action = m_hits[static_cast<std::size_t>(idx)].action) action();
    }

    void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override { m_active = -1; }

protected:
    bool initHits(std::vector<Hit> hits) {
        if (!cocos2d::CCLayer::init()) return false;
        m_hits = std::move(hits);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setTouchEnabled(true);
        this->setTouchPriority(model::layout::kSheetHitTouchPriority);
        this->setTouchMode(cocos2d::kCCTouchesOneByOne);
        return true;
    }

    std::vector<Hit> m_hits;
    int m_active = -1;
};

} // anonymous namespace

void MobileShell::closeSheet(bool animate) {
    m_sheetKind = 0;
    bool refreshPage = m_contentDirty && !m_closing;
    m_contentDirty = false;
    if (auto input = m_searchInput.lock()) {
        input->unfocus();
        input->setCallback(nullptr);
        input->setEnterCallback(nullptr);
    }
    m_searchInput = {};
    m_searchScroll = {};
    m_searchFiltersHost = {};
    auto panel = m_sheetPanel.lock();
    auto dim = m_sheetDim.lock();
    m_sheetPanel = {};
    m_sheetDim = {};
    if (m_sheetRoot) {
        auto* old = m_sheetRoot;
        m_sheetRoot = nullptr;
        disableSubtree(old);
        // Dismissal slides the panel back out and fades the scrim, mirroring the
        // slide-in. Re-opening the sheet (openSheet) and teardown pass animate=false:
        // one panel leaves at a time and closing the menu never waits on an action.
        if (animate && panel && !m_closing) {
            float m = animMult();
            if (dim) {
                dim->runAction(cocos2d::CCEaseSineIn::create(
                    cocos2d::CCFadeTo::create(0.16f * m, 0)));
            }
            panel->stopAllActions();
            panel->runAction(cocos2d::CCSequence::create(
                cocos2d::CCEaseSineIn::create(
                    cocos2d::CCMoveTo::create(0.18f * m, m_sheetFrom)),
                cocos2d::CCCallFuncN::create(
                    this, callfuncN_selector(MobileShell::sheetSlideOutFinished)),
                nullptr));
        } else {
            old->setVisible(false);
            geode::WeakRef<cocos2d::CCNode> ref(old);
            geode::Loader::get()->queueInMainThread([ref]() {
                if (auto node = ref.lock()) node->removeFromParent();
            });
        }
    }
    refreshTopbarStates();
    enableSubtree(m_windowRoot);
    if (refreshPage) rebuildContent(false, true);
}

void MobileShell::sheetSlideOutFinished(cocos2d::CCNode* sender) {
    if (!sender) return;
    if (auto* root = sender->getParent()) root->removeFromParent();
}

void MobileShell::openSheet(int kind) {
    // Rebuilding the open sheet (a toggle flipped inside it) must not replay the
    // slide-in: the panel stays where it is and only its rows change.
    bool reopening = (m_sheetKind == kind);
    // Re-opening replaces the panel in place: the old one must not slide out under
    // the new one, so only a user dismissal animates (closeSheet's default).
    closeSheet(false);
    m_sheetKind = kind;
    refreshTopbarStates();

    // The sheet is modal: every control under it stops responding, so a tap that
    // misses a sheet control can never flip a hack on the page behind it.
    disableSubtree(m_windowRoot);

    m_sheetRoot = cocos2d::CCNode::create();
    if (!m_sheetRoot) return;
    m_sheetRoot->setAnchorPoint({0.0f, 0.0f});
    m_sheetRoot->setContentSize({kDesignW, kDesignH});
    m_sheetRoot->setPosition({0.0f, 0.0f});
    m_stageRoot->addChild(m_sheetRoot, 60);

    // Sheet Backdrop: heavy enough that the page behind reads as background rather
    // than as something still clickable (it is dark, but no longer ambiguous).
    if (auto* dim = cocos2d::CCLayerColor::create({5, 5, 8, 204}, kDesignW, kDesignH)) {
        dim->setAnchorPoint({0.0f, 0.0f});
        dim->setPosition({0.0f, 0.0f});
        m_sheetRoot->addChild(dim, 0);
        m_sheetDim = geode::WeakRef<CCLayerColor>(dim);
    }

    // Exact directional geometry matching prototype CSS (.sheet-top / .sheet-right / .sheet-left)
    float panelW = 300.0f;
    float panelH = kDesignH - 20.0f;
    float panelX = 0.0f;
    float panelY = 10.0f;
    cocos2d::CCPoint slideFrom{0.0f, 0.0f};

    if (kind == 1) { // Top Slide-Down Search Sheet
        panelW = 560.0f;
        panelH = 340.0f;
        panelX = (kDesignW - panelW) * 0.5f;
        panelY = kDesignH - 10.0f - panelH;
        slideFrom = cocos2d::CCPoint{panelX, panelY + 24.0f};
    } else if (kind == 2 || kind == 3 || kind == 5) { // Right Slide-In Theme / Profiles / Favourites
        panelW = 300.0f;
        panelH = kDesignH - 20.0f;
        panelX = kDesignW - 10.0f - panelW;
        panelY = 10.0f;
        slideFrom = cocos2d::CCPoint{panelX + 180.0f, panelY};
    } else { // Left Slide-In Active Modules
        panelW = model::layout::kPanelW;
        panelH = model::layout::kPanelH;
        panelX = model::layout::kPanelX;
        panelY = model::layout::kPanelY;
        slideFrom = cocos2d::CCPoint{panelX - 180.0f, panelY};
    }

    // The Active Modules sheet pins its "Disable All" action to the panel bottom
    // (.btn danger + margin-top:auto in the prototype) and only while it has rows to
    // disable. One composite layout drives every control's rect, and the native
    // layout pass in tests/ dumps the same rects for comparison with the prototype.
    bool hasActiveRows = !Config::get().getActiveCheatKeys().empty() ||
                         Config::get().getInt("replay.state", 0) != 0;
    auto sheetRects = model::layoutSheet(kind, 0, hasActiveRows, panelW, panelH, panelX, panelY);

    // Tap anywhere outside the panel to dismiss, the panel itself excepted.
    if (auto* gate = SheetDismissGate::create(
            worldRect(m_sheetRoot, {panelX, panelY, panelW, panelH}),
            [this]() { this->closeSheet(); })) {
        m_sheetRoot->addChild(gate, 1);
    }

    auto* sheet = roundBox(panelW, panelH, 14.0f, kBgSheet, 255, kBorderHi, 255, 1.0f);
    if (!sheet) return;
    sheet->setPosition(slideFrom);
    m_sheetRoot->addChild(sheet, 2);
    m_sheetPanel = geode::WeakRef<CCNode>(sheet);
    m_sheetFrom = slideFrom;

    if (reopening) {
        sheet->setPosition({panelX, panelY});
    } else {
        // Clean slide-in: a full-height panel with a back-out overshoot wobbles the
        // whole menu, so panels use a sine ease and only the small controls spring.
        sheet->runAction(cocos2d::CCEaseSineOut::create(
            cocos2d::CCMoveTo::create(0.24f * animMult(), {panelX, panelY})));
    }

    if (kind == 1) {
        // Search Sheet Header: search icon + input + close X + filter chips
        if (auto* sIc = icon("axis_ic_search.png", 15.0f, accentCol())) {
            sIc->setPosition({22.0f, panelH - 25.0f});
            sheet->addChild(sIc, 3);
        }
        auto* input = TextInput::create(panelW - 88.0f, "Search module or category...");
        if (input) {
            input->setPosition({36.0f + (panelW - 88.0f) * 0.5f, panelH - 25.0f});
            input->setString(m_query);
            sheet->addChild(input, 3);
            m_searchInput = geode::WeakRef<TextInput>(input);
            input->setCallback([this](std::string const& text) {
                m_query = text;
                this->refreshSearchResults();
            });
            // Enter commits the query and drops the keyboard: the list is the point of
            // the query, and the IME covers its lower half.
            input->setEnterCallback([this](std::string const& text) {
                rememberSearch(text);
                if (auto in = this->m_searchInput.lock()) in->unfocus();
                this->refreshSearchResults();
            });
            // The sheet is built inside the tap that opened it, so the dispatcher is
            // locked and the field's handler is still queued: lower it on the next frame
            // (see lowerSearchFieldBelowMenus).
            geode::WeakRef<TextInput> field(input);
            geode::Loader::get()->queueInMainThread([field]() {
                lowerSearchFieldBelowMenus(field, 3);
            });
        }
        if (auto* cm = CCMenu::create()) {
            cm->setAnchorPoint({0.0f, 0.0f});
            cm->setContentSize({panelW, panelH});
            if (auto* xb = roundBox(28.0f, 28.0f, 14.0f, kBgCard, 255, kBorder, 255, 1.0f)) {
                if (auto* xIc = icon("axis_ic_x.png", 13.0f, kTextDim)) {
                    xIc->setPosition({14.0f, 14.0f});
                    xb->addChild(xIc, 2);
                }
                if (auto* it = CCMenuItemExt::createSpriteExtra(xb, [this](CCObject*) {
                    this->closeSheet();
                })) {
                    it->m_scaleMultiplier = 0.94f;
                    it->setPosition({panelW - 24.0f, panelH - 25.0f});
                    cm->addChild(it);
                }
            }
            sheet->addChild(cm, 4);
        }
        hairline(sheet, 0.0f, panelH - 48.0f, panelW, 255, kBorder);

        // Filter Chips row
        auto* filtersHost = cocos2d::CCNode::create();
        filtersHost->setAnchorPoint({0.0f, 0.0f});
        filtersHost->setContentSize({panelW - 24.0f, 34.0f});
        filtersHost->setPosition({12.0f, panelH - 86.0f});
        sheet->addChild(filtersHost, 3);
        m_searchFiltersHost = geode::WeakRef<CCNode>(filtersHost);
        refreshSearchFilters();

        hairline(sheet, 0.0f, panelH - 90.0f, panelW, 18);

        float bodyW = panelW - 16.0f;
        float bodyH = panelH - 102.0f;
        auto* scroll = ScrollLayer::create({bodyW, bodyH});
        armFling(scroll);
        if (scroll) {
            scroll->setAnchorPoint({0.0f, 0.0f});
            scroll->setStealingTouches(true);
            scroll->setCancelTouchLimit(8.0f);
            scroll->setPosition({8.0f, 8.0f});
            sheet->addChild(scroll, 2);
            m_searchScroll = geode::WeakRef<ScrollLayer>(scroll);
            fillSearch(scroll->m_contentLayer, bodyW);
            scroll->scrollToTop();
        }
        // The sheet's controls outrank the search field (see raiseSearchSheetMenus).
        geode::WeakRef<cocos2d::CCNode> sheetRef(m_sheetRoot);
        geode::Loader::get()->queueInMainThread([sheetRef]() {
            raiseSearchSheetMenus(sheetRef, 4);
        });
        return;
    }

    // Standard Sheet Header (46px): title + 28x28 close button + border
    char const* title = (kind == 2) ? "Quick Theme"
                        : (kind == 3 ? "Profiles"
                                     : (kind == 5 ? "Favourites" : "Active Modules"));
    if (auto* tLbl = lbl(title, FBold, 13.0f, kText, panelW - 60.0f)) {
        tLbl->setAnchorPoint({0.0f, 0.5f});
        tLbl->setPosition({14.0f, panelH - 23.0f});
        sheet->addChild(tLbl, 3);
    }
    if (auto* cm = CCMenu::create()) {
        cm->setAnchorPoint({0.0f, 0.0f});
        cm->setContentSize({panelW, panelH});
        if (auto* xb = roundBox(model::layout::kSheetCloseSize, model::layout::kSheetCloseSize, 8.0f,
                                kBgCard, 255, kBorder, 255, 1.0f)) {
            if (auto* xIc = icon("axis_ic_x.png", 13.0f, kTextDim)) {
                xIc->setPosition({model::layout::kSheetCloseSize * 0.5f, model::layout::kSheetCloseSize * 0.5f});
                xb->addChild(xIc, 2);
            }
            if (auto* it = CCMenuItemExt::createSpriteExtra(xb, [this](CCObject*) {
                this->closeSheet();
            })) {
                it->m_scaleMultiplier = 0.94f;
                it->setPosition({sheetRects.close.x + sheetRects.close.w * 0.5f - panelX,
                                 sheetRects.close.y + sheetRects.close.h * 0.5f - panelY});
                cm->addChild(it);
            }
        }
        sheet->addChild(cm, 4);
    }
    hairline(sheet, 0.0f, sheetRects.head.y - panelY, panelW, 255, kBorder);

    // bodyW/bodyH come from the composite layout computed above.
    float bodyW = sheetRects.content.w;
    float bodyH = sheetRects.content.h;
    auto* scroll = ScrollLayer::create({bodyW, bodyH});
    armFling(scroll);
    if (!scroll) return;
    scroll->setAnchorPoint({0.0f, 0.0f});
    scroll->setStealingTouches(true);
    scroll->setCancelTouchLimit(8.0f);
    scroll->setPosition({sheetRects.content.x - panelX, sheetRects.content.y - panelY});
    sheet->addChild(scroll, 2);

    if (kind == 2) fillTheme(scroll->m_contentLayer, bodyW);
    else if (kind == 3) fillProfiles(scroll->m_contentLayer, bodyW);
    else if (kind == 5) fillFavourites(scroll->m_contentLayer, bodyW);
    else fillActive(scroll->m_contentLayer, bodyW);
    scroll->scrollToTop();

    if (sheetRects.hasAction) {
        if (auto* btn = protoButton("Disable All", sheetRects.action.w, sheetRects.action.h,
                                    BtnStyle::Danger, nullptr,
                                    [this]() { this->disableAllActiveModules(); })) {
            btn->setPosition({sheetRects.action.x - panelX, sheetRects.action.y - panelY});
            sheet->addChild(btn, 3);
        }
    }
}

void MobileShell::refreshSearchFilters() {
    auto host = m_searchFiltersHost.lock();
    if (!host) return;
    disableSubtree(host);
    host->removeAllChildren();

    struct FilterChip { int id; char const* label; };
    static FilterChip const kFilters[] = {
        {0, "All"}, {1, "Active"}, {2, "Gameplay"}, {3, "Speed"}, {4, "Bot"}, {5, "Cosmetic"}, {6, "Creator"}, {7, "Bypass"}
    };
    auto acc = accentCol();
    auto* menu = CCMenu::create();
    if (!menu) return;
    menu->setAnchorPoint({0.0f, 0.0f});
    menu->setContentSize(host->getContentSize());
    host->addChild(menu, 2);

    float x = 0.0f;
    for (auto const& f : kFilters) {
        bool active = (m_searchFilter == f.id);
        auto* l = lbl(f.label, FSemi, 10.5f, active ? acc : kTextDim);
        float lw = l ? l->getContentSize().width * l->getScaleX() : 28.0f;
        float cw = lw + 18.0f;
        auto* box = roundBox(cw, 26.0f, 13.0f,
            active ? blend(kBgCard, acc, 0.16f) : kBgCard, 255,
            active ? blend(kBgCard, acc, 0.48f) : kBorder, 255, 1.0f);
        if (box && l) {
            l->setAnchorPoint({0.5f, 0.5f});
            l->setPosition({cw * 0.5f, 13.0f});
            box->addChild(l, 2);
        }
        int fid = f.id;
        if (box) {
            if (auto* it = CCMenuItemExt::createSpriteExtra(box, [this, fid](CCObject*) {
                this->m_searchFilter = fid;
                // Rebuilding the chip row from inside its own CCMenu callback frees the
                // item that is still dispatching (the trap the page rebuilds avoid).
                geode::WeakRef<MobileShell> self(this);
                geode::Loader::get()->queueInMainThread([self]() {
                    if (auto shell = self.lock()) {
                        shell->refreshSearchFilters();
                        shell->refreshSearchResults();
                    }
                });
            })) {
                it->m_scaleMultiplier = 0.94f;
                it->setAnchorPoint({0.0f, 0.5f});
                it->setPosition({x, 17.0f});
                menu->addChild(it);
            }
        }
        x += cw + 6.0f;
    }
    // The chips were just rebuilt, so their menus are new dispatcher entries.
    geode::WeakRef<cocos2d::CCNode> sheetRef(m_sheetRoot);
    geode::Loader::get()->queueInMainThread([sheetRef]() {
        raiseSearchSheetMenus(sheetRef, 3);
    });
}

void MobileShell::refreshSearchResults() {
    auto scroll = m_searchScroll.lock();
    if (!scroll || !scroll->m_contentLayer) return;
    scroll->m_contentLayer->setContentSize(scroll->getContentSize());
    fillSearch(scroll->m_contentLayer, scroll->getContentSize().width);
    scroll->scrollToTop();
}

void MobileShell::fillSearch(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 3.0f);
    if (!col) return;
    auto acc = accentCol();
    auto const& secs = sections();

    // Recent searches: only while the field is empty and no tab filter is on, so they
    // never push real results down. A query is remembered once it actually flips a hack.
    std::string const recentRaw = Config::get().getString("home.search.recent", "");
    if (m_query.empty() && m_searchFilter == 0 && !recentRaw.empty()) {
        auto recent = model::parseSearchHistory(recentRaw);
        if (!recent.empty()) {
            auto* headHost = cocos2d::CCNode::create();
            if (headHost) {
                headHost->setAnchorPoint({0.0f, 0.0f});
                headHost->setContentSize({w, 16.0f});
                if (auto* head = tracked("RECENT", 9.5f, kTextDim, 0.9f)) {
                    head->setPosition({10.0f, 8.0f});
                    headHost->addChild(head, 1);
                }
                col->add(headHost, 16.0f, 2.0f);
            }
            for (auto const& q : recent) {
                float const pillW = std::min(w - 20.0f, 48.0f + 6.6f * static_cast<float>(q.size()));
                auto* pill = roundBox(pillW, 22.0f, 11.0f, kBgCard, 255, kBorder, 255, 1.0f);
                if (!pill) continue;
                if (auto* l = lbl(q, FMed, 10.5f, kText, pillW - 16.0f)) {
                    l->setAnchorPoint({0.0f, 0.5f});
                    l->setPosition({8.0f, 11.0f});
                    pill->addChild(l, 2);
                }
                auto* menu = CCMenu::create();
                if (!menu) continue;
                menu->setAnchorPoint({0.0f, 0.0f});
                menu->setContentSize({w, 26.0f});
                menu->setPosition({0.0f, 0.0f});
                std::string query = q;
                if (auto* item = CCMenuItemExt::createSpriteExtra(pill, [this, query](CCObject*) {
                        this->m_query = query;
                        if (auto input = this->m_searchInput.lock()) input->setString(query);
                        this->refreshSearchResults();
                    })) {
                    item->m_scaleMultiplier = 0.96f;
                    item->setAnchorPoint({0.0f, 0.0f});
                    item->setPosition({10.0f, 2.0f});
                    menu->addChild(item);
                }
                auto* host = cocos2d::CCNode::create();
                if (!host) continue;
                host->setAnchorPoint({0.0f, 0.0f});
                host->setContentSize({w, 26.0f});
                host->addChild(menu);
                col->add(host, 26.0f, 0.0f);
            }
        }
    }

    // Rank every match before drawing. The old scan stopped at 22 rows in catalogue
    // order after a permissive subsequence match, so a query filled the list with
    // unrelated modules and the hack being looked for never appeared. The matcher is
    // strict per token and scores the label first, so the exact hit is at the top.
    auto const& cat = catalog();
    std::vector<std::pair<int, std::size_t>> hits;
    hits.reserve(cat.size());
    for (std::size_t i = 0; i < cat.size(); ++i) {
        auto const& entry = cat[i];
        bool const isOn = Config::get().getBool(entry.key, false);
        if (m_searchFilter == 1 && !isOn) continue;
        if (m_searchFilter >= 2) {
            int const wantSec = m_searchFilter - 1; // 2->1(Gameplay)..7->6(Bypass)
            if (entry.section != wantSec) continue;
        }
        char const* secName = (entry.section >= 0 && entry.section < static_cast<int>(secs.size()))
            ? secs[entry.section].id : "home";
        int const score = model::searchRank(m_query, entry.label, entry.desc, secName, entry.key);
        if (score <= 0) continue;
        hits.emplace_back(score, i);
    }
    std::stable_sort(hits.begin(), hits.end(),
        [](auto const& a, auto const& b) { return a.first > b.first; });

    struct PendingHit {
        cocos2d::CCNode* row = nullptr;
        cocos2d::CCRect rect;
        std::function<void()> action;
    };
    std::vector<PendingHit> pendingHits;

    int shown = 0;
    constexpr int kMaxResults = 40;
    for (auto const& hit : hits) {
        if (shown >= kMaxResults) break;
        auto const& entry = cat[hit.second];
        bool const isOn = Config::get().getBool(entry.key, false);
        char const* secName = (entry.section >= 0 && entry.section < static_cast<int>(secs.size()))
            ? secs[entry.section].id : "home";

        constexpr float rH = 44.0f;
        auto* row = cocos2d::CCNode::create();
        row->setAnchorPoint({0.0f, 0.0f});
        row->setContentSize({w, rH});

        bool cheat = Config::get().isRegisteredCheatKey(entry.key);
        float nameX = 10.0f;
        auto* nameLbl = lbl(entry.label, FSemi, 12.2f, kText,
                            w - 150.0f - (cheat ? 46.0f : 0.0f));
        float nw = 0.0f;
        if (nameLbl) {
            nameLbl->setAnchorPoint({0.0f, 0.5f});
            nameLbl->setPosition({nameX, 30.0f});
            row->addChild(nameLbl, 2);
            nw = nameLbl->getContentSize().width * nameLbl->getScaleX();
        }
        // The red pill and the cyan section pill both follow the name, on the same
        // baseline: a badge drawn at the row's left overlapped the first letters (the
        // "CHEAT above the name" in the search sheet).
        float afterNameX = nameX + nw + 6.0f;
        if (cheat) {
            if (auto* tag = aurora::cheatBadge()) {
                float tagW = tag->getContentSize().width * tag->getScaleX();
                tag->setPosition({afterNameX, 23.0f});
                row->addChild(tag, 2);
                afterNameX += tagW + 6.0f;
            }
        }
        // Cyan tab pill badge (.search-tab-pill)
        auto* tabLbl = lbl(secName, FMonoBold, 9.0f, acc);
        float tw = tabLbl ? (tabLbl->getContentSize().width * tabLbl->getScaleX() + 10.0f) : 34.0f;
        if (auto* pill = roundBox(tw, 15.0f, 4.0f, {32, 32, 40}, 255)) {
            pill->setPosition({afterNameX, 22.5f});
            row->addChild(pill, 2);
            if (tabLbl) {
                tabLbl->setAnchorPoint({0.5f, 0.5f});
                tabLbl->setPosition({tw * 0.5f, 7.5f});
                pill->addChild(tabLbl, 1);
            }
        }

        if (auto* dLbl = lbl(entry.desc, FReg, 10.2f, kTextDim, w - 80.0f)) {
            dLbl->setAnchorPoint({0.0f, 0.5f});
            dLbl->setPosition({10.0f, 13.0f});
            row->addChild(dLbl, 2);
        }

        ToggleSwitch* sw = ToggleSwitch::create();
        if (sw) {
            sw->setPosition({w - kSwW - 10.0f, (rH - kSwH) * 0.5f});
            sw->setOn(isOn, false);
            row->addChild(sw, 3);
        }

        std::string key = entry.key;
        std::string rowLabel = entry.label;

        // One path for every hit box (the menu item below and the explicit layer above
        // them). It flips the key, paints the switch, remembers the query that found the
        // hack and drops the keyboard, because the IME covers the lower half of this list.
        auto toggle = [this, key, rowLabel, sw]() {
            bool const nv = !Config::get().getBool(key, false);
            toggleLogged(key, nv, rowLabel);
            if (sw) sw->setOn(nv, true);
            if (!this->m_query.empty()) rememberSearch(this->m_query);
            this->m_contentDirty = true;
            afterChange();
            // The keyboard goes away on the next frame: dropping it inside a menu
            // callback can rebuild the field's handler under the touch that is still
            // dispatching, and the switch must be free to play its animation.
            geode::WeakRef<MobileShell> self(this);
            geode::Loader::get()->queueInMainThread([self]() {
                if (auto shell = self.lock()) {
                    if (auto input = shell->m_searchInput.lock()) input->unfocus();
                }
            });
        };

        if (auto* menu = CCMenu::create()) {
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setContentSize({w, rH});
            // Fallback hit box: a menu item that covers the same switch rect. The
            // explicit layer above normally claims the tap first, but keeping the item
            // means the switch still answers if the layer is not in the scene yet.
            auto* swHit = cocos2d::CCNode::create();
            swHit->setContentSize({kSwW + 20.0f, rH});
            if (auto* it = CCMenuItemExt::createSpriteExtra(swHit, [toggle](CCObject*) {
                toggle();
            })) {
                it->m_scaleMultiplier = 1.0f;
                it->setAnchorPoint({0.0f, 0.0f});
                it->setPosition({w - kSwW - 20.0f, 0.0f});
                menu->addChild(it);
            }
            row->addChild(menu, 4);
        }

        pendingHits.push_back({row, cocos2d::CCRect(w - kSwW - 20.0f, 0.0f,
                                                   kSwW + 20.0f, rH), toggle});

        hairline(row, 10.0f, 0.0f, w - 20.0f, 10);
        col->add(row, rH, 2.0f);
        ++shown;
    }

    if (shown == 0) {
        auto* empty = cocos2d::CCNode::create();
        empty->setContentSize({w, 40.0f});
        if (auto* l = lbl("No modules found", FReg, 12.0f, kTextMuted)) {
            l->setAnchorPoint({0.5f, 0.5f});
            l->setPosition({w * 0.5f, 20.0f});
            empty->addChild(l);
        }
        col->add(empty, 40.0f);
    }

    col->finalize();
    placeColumn(body, col);

    // Give each result switch its own hit rect, in the scroll content's coordinates (the
    // layer is a child of that content, so the rects follow the scroll). The switch is the
    // only target; the name and the row stay inert so the list can still be dragged.
    if (!pendingHits.empty()) {
        std::vector<SheetHitLayer::Hit> layerHits;
        layerHits.reserve(pendingHits.size());
        for (auto const& ph : pendingHits) {
            if (!ph.row) continue;
            auto a = ph.row->convertToWorldSpace({ph.rect.origin.x, ph.rect.origin.y});
            auto b = ph.row->convertToWorldSpace({ph.rect.origin.x + ph.rect.size.width,
                                                  ph.rect.origin.y + ph.rect.size.height});
            auto la = body->convertToNodeSpace(a);
            auto lb = body->convertToNodeSpace(b);
            layerHits.push_back({cocos2d::CCRect(std::min(la.x, lb.x), std::min(la.y, lb.y),
                                                 std::fabs(lb.x - la.x), std::fabs(lb.y - la.y)),
                                 ph.action});
        }
        if (auto* hitLayer = SheetHitLayer::create(std::move(layerHits))) {
            hitLayer->setContentSize(body->getContentSize());
            body->addChild(hitLayer, 60);
        }
    }

    // Rebuilt rows are fresh dispatcher entries: lift them above the search field again.
    geode::WeakRef<cocos2d::CCNode> sheetRef(m_sheetRoot);
    geode::Loader::get()->queueInMainThread([sheetRef]() {
        raiseSearchSheetMenus(sheetRef, 3);
    });
}

void MobileShell::fillTheme(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 8.0f);
    if (!col) return;

    col->add(accentSwatchRow(w, "Accent"), 36.0f);

    auto animSlider = makeSliderBlock(w, "Animation Speed", 0.25f, 2.00f, 0.05f, animSpeedX(), 1.00f,
        [](float v) { return fmt::format("{:.2f}x", v); },
        [](float v) { setAnimSpeedX(v); });
    col->add(animSlider.node, 52.0f);

    auto opSlider = makeSliderBlock(w, "Panel Opacity", 0.72f, 1.00f, 0.01f, panelOpacityF(), 0.98f,
        [](float v) { return fmt::format("{:.0f}%", v * 100.0f); },
        [this](float v) {
            applyFloat("home.theme.panel_opacity", v);
            this->rebuildWindowBg();
            this->buildRail();
            this->buildTelemetry();
        });
    col->add(opSlider.node, 52.0f);

    col->add(intSliderRow(w, "Corner Radius", "home.theme.corner_radius", 4, 20, 1, "px", 12,
        [this](int) { this->refreshChrome(); }), 52.0f);

    auto fabSlider = makeSliderBlock(w, "FAB Size", 40.0f, 68.0f, 2.0f,
        Config::get().getFloat("home.floating_button.size", 52.0f), 52.0f,
        [](float v) { return fmt::format("{:.0f}px", v); },
        [](float v) { applyFloat("home.floating_button.size", v); });
    col->add(fabSlider.node, 52.0f, 12.0f);

    col->add(protoButton("Restore Defaults", w, 36.0f, BtnStyle::Default, nullptr, [this]() {
        setAccent({0.0f, 0.898f, 1.0f, 1.0f});
        applyFloat("home.theme.panel_opacity", 0.98f);
        applyInt("home.theme.corner_radius", 12);
        applyInt("home.anim_speed", 250);
        applyFloat("home.floating_button.size", 52.0f);
        applyFloat("home.floating_button.idle_opacity", 0.55f);
        this->showToast("Theme restored", kSuccess);
        this->refreshChrome();
        // The sheet's own swatch ring and sliders read the config when they are built:
        // without this rebuild they kept the pre-reset values until the sheet was reopened.
        afterChange(false);
    }), 36.0f);

    col->finalize();
    placeColumn(body, col);
}

void MobileShell::applyBuiltInProfile(int idx) {
    static char const* kNames[4] = {"Legit / Safe", "Practice", "Bot / Showcase", "Creator"};

    applyBool("cheat_safety.safe_mode", true);
    applyBool("level.noclip", false);
    applyBool("level.show_hitboxes", false);
    applyBool("level.show_layout", false);
    applyBool("level.frame_stepper", false);
    applyBool("display.physics_tps", false);
    applyBool("speedhack.enabled", false);
    applyInt("replay.state", 0);

    switch (idx) {
        case 0: // Legit / Safe
            applyBool("cheat_safety.auto_safe_mode", true);
            applyBool("level.cbf", true);
            applyBool("level.startpos_switcher", true);
            break;
        case 1: // Practice
            applyBool("level.show_hitboxes", true);
            applyBool("level.show_hitboxes_on_death", true);
            applyBool("level.practice_music", true);
            applyBool("level.startpos_switcher", true);
            applyBool("level.startpos_switcher.classic_ui", true);
            applyBool("speedhack.enabled", true);
            applyFloat("speedhack.speed", 0.75f);
            break;
        case 2: // Bot / Showcase
            applyBool("interface.hide_attempt", true);
            applyBool("cosmetic.solid_wave_trail", true);
            applyBool("replay.block_inputs", true);
            applyInt("replay.state", 2);
            break;
        case 3: // Creator
            applyBool("creator.copy_hack", true);
            applyBool("creator.custom_object_bypass", true);
            applyBool("creator.smooth_editor_trail", true);
            applyBool("creator.free_scroll", true);
            break;
        default:
            break;
    }

    std::string pName = (idx >= 0 && idx < 4) ? kNames[idx] : "Legit / Safe";
    Config::get().setString("home.active_profile", pName);
    Config::get().markDirty();
    // Persist before the rebuild reads the profile back.
    Config::get().flushSave(true);
    this->m_contentDirty = true;
    MobileUI::get().refreshFloatingButton();
    showToast(fmt::format("Profile \"{}\" applied", pName), kSuccess);
    // Never rebuild from inside the row's own CCMenu callback: refreshChrome() frees
    // the menu item that is still dispatching, which is why picking a profile looked
    // inert. The rebuild runs on the next tick (no switch animates on this card), so
    // the check mark and the accent border follow the tap instead of the settle wait.
    afterChange(false);
}

void MobileShell::fillProfiles(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 8.0f);
    if (!col) return;

    struct ProfileDef { char const* name; char const* desc; };
    static ProfileDef const kProfiles[] = {
        {"Legit / Safe",   "No cheats - Safe Mode, CBF, StartPos"},
        {"Practice",       "Hitbox on Death, Practice Music, 0.75x"},
        {"Bot / Showcase", "Bot Playback, Hide Attempts, Solid Wave"},
        {"Creator",        "Copy Hack, Object Bypass, Smooth Trail"}
    };

    std::string activeName = Config::get().getString("home.active_profile", "Legit / Safe");
    auto acc = accentCol();

    for (int i = 0; i < 4; ++i) {
        bool active = (activeName == kProfiles[i].name);
        constexpr float cH = 56.0f;
        auto* card = roundBox(w, cH, 10.0f,
            active ? blend(kBgCard, acc, 0.12f) : kBgCard, 255,
            active ? blend(kBgCard, acc, 0.48f) : kBorderSub, 255, 1.0f);
        if (!card) continue;

        if (auto* nLbl = lbl(kProfiles[i].name, FBold, 12.2f, active ? acc : kText, w - 42.0f)) {
            nLbl->setAnchorPoint({0.0f, 0.5f});
            nLbl->setPosition({11.0f, cH - 18.0f});
            card->addChild(nLbl, 2);
        }
        if (auto* dLbl = lbl(kProfiles[i].desc, FReg, 10.0f, kTextDim, w - 42.0f)) {
            dLbl->setAnchorPoint({0.0f, 0.5f});
            dLbl->setPosition({11.0f, 16.0f});
            card->addChild(dLbl, 2);
        }
        if (active) {
            if (auto* chk = icon("axis_ic_check.png", 14.0f, acc)) {
                chk->setPosition({w - 19.0f, cH * 0.5f});
                card->addChild(chk, 2);
            }
        }
        // The card itself is the menu item, so the drawn row and the tappable row are
        // one rectangle. The old row put an empty hit node inside the card's menu.
        auto* menu = CCMenu::create();
        if (menu) {
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setContentSize({w, cH});
            if (auto* it = CCMenuItemExt::createSpriteExtra(card, [this, i](CCObject*) {
                this->applyBuiltInProfile(i);
            })) {
                it->m_scaleMultiplier = 0.96f;
                it->setAnchorPoint({0.0f, 0.0f});
                it->setPosition({0.0f, 0.0f});
                menu->addChild(it);
            }
            col->add(menu, cH, 8.0f);
        } else {
            col->add(card, cH, 8.0f);
        }
    }

    col->finalize();
    placeColumn(body, col);
}

void MobileShell::fillActive(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 8.0f);
    if (!col) return;

    // Prototype rows start 12 design units below the body's top edge; the spacer
    // keeps the Column's stacking equal to model::layoutSheet().rows.
    if (auto* pad = cocos2d::CCNode::create()) {
        pad->setContentSize({w, model::kSheetBodyPadTop});
        col->add(pad, model::kSheetBodyPadTop, 0.0f);
    }

    constexpr float rowH = model::layout::kSheetRowH;
    constexpr float rowGap = model::layout::kSheetRowGap;

    // One row = one menu item whose content *is* the drawn surface. The old rows drew
    // the surface in the column and put an invisible hit node in a menu on top; those
    // items did not receive the tap on device, which is why only the pinned
    // "Disable All" button (whose art is the item) worked.
    auto addRow = [&](std::string const& label, ccColor3B labelCol, bool on,
                      float rh, std::function<void()> onTap, bool cheat = false) {
        auto* wrap = cocos2d::CCNode::create();
        if (!wrap) return;
        wrap->setAnchorPoint({0.0f, 0.0f});
        wrap->setContentSize({w, rh});

        auto* surface = roundBox(w, rh, 9.0f, kBgCard, 255, kBorderSub, 255, 1.0f);
        if (!surface) return;
        surface->setAnchorPoint({0.0f, 0.0f});
        surface->setContentSize({w, rh});

        float labelX = model::layout::kSheetRowLabelInset;
        float labelRendered = 0.0f;
        if (auto* l = lbl(label, FSemi, 12.0f, labelCol,
                          w - kSwW - 34.0f - (cheat ? 46.0f : 0.0f))) {
            l->setAnchorPoint({0.0f, 0.5f});
            l->setPosition({labelX, rh * 0.5f});
            surface->addChild(l, 2);
            labelRendered = l->getContentSize().width * l->getScaleX();
        }
        if (cheat) {
            if (auto* tag = aurora::cheatBadge()) {
                float tagW = tag->getContentSize().width * tag->getScaleX();
                tag->setPosition({std::min(labelX + labelRendered + 6.0f,
                                           w - kSwW - 28.0f - tagW),
                                  rh * 0.5f - 7.0f});
                surface->addChild(tag, 2);
            }
        }
        // The classic switch, drawn on the row like the page rows (the pill is only
        // used in the hack-settings sheet). The menu's hit box sits on top of it.
        float const swX = w - kSwW - model::layout::kSheetRowSwitchRight;
        ToggleSwitch* sw = ToggleSwitch::create();
        if (sw) {
            sw->setOn(on, false);
            sw->setPosition({swX, (rh - kSwH) * 0.5f});
            surface->addChild(sw, 3);
        }

        if (!onTap) {
            wrap->addChild(surface);
            col->add(wrap, rh, rowGap);
            return;
        }

        auto* menu = CCMenu::create();
        if (!menu) {
            wrap->addChild(surface);
            col->add(wrap, rh, rowGap);
            return;
        }
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setPosition({0.0f, 0.0f});
        menu->setContentSize({w, rh});
        // The row's content (background, label, pill) is drawn on `surface`, and the
        // menu only carries the invisible hit box. Without this line every Active
        // Modules row was built, laid out and tappable but never attached: the sheet
        // showed a section header over an empty list.
        wrap->addChild(surface);

        // Only the switch flips the hack; tapping the row or its name does nothing. The
        // switch paints its own new state with its slide animation; the sheet rebuild that
        // follows is delayed until the knob has settled (see scheduleActiveSheetRebuild).
        auto cb = std::move(onTap);
        auto* swHit = cocos2d::CCNode::create();
        if (swHit) swHit->setContentSize({kSwW + 14.0f, rh});
        if (swHit) {
            if (auto* item = CCMenuItemExt::createSpriteExtra(swHit, [cb, sw](CCObject*) {
                    if (sw) sw->setOn(!sw->isOn(), true);
                    if (cb) cb();
                })) {
                item->m_scaleMultiplier = 1.0f;
                item->setAnchorPoint({0.0f, 0.0f});
                item->setPosition({swX - 7.0f, 0.0f});
                menu->addChild(item);
            }
        }
        wrap->addChild(menu);
        col->add(wrap, rh, rowGap);
    };

    // Pinned Safe Mode row (.active-row)
    bool safeOn = Config::get().getBool("cheat_safety.safe_mode", false);
    addRow("Safe Mode", safeOn ? kSuccess : kTextDim, safeOn, rowH, [this]() {
        toggleLogged("cheat_safety.safe_mode",
                     !Config::get().getBool("cheat_safety.safe_mode", false), "Safe Mode");
        this->m_contentDirty = true;
        // A row button, not a switch: its colour and check mark can follow the tap.
        afterChange(false);
    });

    // Active modules list: same source as the rail badge and the telemetry strip,
    // resolved by the model so the three can never disagree. The catalogue only
    // supplies the prettier label, and a key it does not know still gets a row.
    std::vector<std::pair<std::string, std::string>> catalogPairs;
    for (auto const& e : catalog()) catalogPairs.emplace_back(e.key, e.label);
    auto activeList = model::resolveActiveModules(Config::get().getActiveCheatKeys(), catalogPairs);
    int botMode = Config::get().getInt("replay.state", 0);

    if (activeList.empty() && botMode == 0) {
        if (auto* clean = roundBox(w, 46.0f, 10.0f, blend(kBgSheet, kSuccess, 0.10f), 255,
                                   blend(kBgSheet, kSuccess, 0.30f), 255, 1.0f)) {
            if (auto* l = lbl("No active modifiers - Clean session", FSemi, 11.2f, kSuccess, w - 20.0f)) {
                l->setAnchorPoint({0.5f, 0.5f});
                l->setPosition({w * 0.5f, 23.0f});
                clean->addChild(l, 2);
            }
            col->add(clean, 46.0f);
        }
    } else {
        // Group the active hacks under their rail section, in rail order: a flat list
        // made "what is on right now" unreadable once more than a handful were active,
        // and it is the same order the user built them in.
        std::vector<int> sectionOf(activeList.size(), static_cast<int>(sections().size()) - 1);
        for (size_t i = 0; i < activeList.size(); ++i) {
            for (auto const& entry : catalog()) {
                if (activeList[i].key == entry.key) {
                    sectionOf[i] = entry.section;
                    break;
                }
            }
        }
        auto const& defs = sections();
        for (int sec = 0; sec < static_cast<int>(defs.size()); ++sec) {
            bool any = false;
            for (int s : sectionOf) {
                if (s == sec) { any = true; break; }
            }
            if (!any) continue;

            if (auto* head = tracked(defs[sec].label, 9.5f, kTextDim, 0.9f)) {
                auto* host = cocos2d::CCNode::create();
                if (!host) continue;
                host->setAnchorPoint({0.0f, 0.0f});
                host->setContentSize({w, 18.0f});
                head->setPosition({model::layout::kSheetRowLabelInset, 9.0f});
                host->addChild(head, 1);
                col->add(host, 18.0f, 2.0f);
            }

            for (size_t i = 0; i < activeList.size(); ++i) {
                if (sectionOf[i] != sec) continue;
                auto const& mod = activeList[i];
                // Same red CHEAT pill as the page, and a plain-coloured name: the tag
                // carries the warning so it survives every state.
                bool flagged = Config::get().isRegisteredCheatKey(mod.key);
                std::string k = mod.key;
                std::string nm = mod.label;
                addRow(mod.label, kText, true, rowH, [this, k, nm]() {
                    toggleLogged(k, false, nm);
                    this->m_contentDirty = true;
                    this->showToast(fmt::format("{} disabled", nm), accentCol());
                    // The row is removed, not switched: no knob to wait for.
                    afterChange(false);
                }, flagged);
            }
        }

        if (botMode != 0) {
            std::string botLabel = botMode == 1 ? "Bot Recording" : "Bot Playback";
            addRow(botLabel, botMode == 1 ? kDanger : accentCol(), true, rowH, [this]() {
                setReplayMode(0);
                this->m_contentDirty = true;
            });
        }
    }

    col->finalize();
    placeColumn(body, col);
}

// Pinned hacks, in the order they were starred. One row per favourite: the filled
// star unpins it, the switch is the hack's only on/off surface outside its own row.
void MobileShell::fillFavourites(CCNode* body, float w) {
    if (!body) return;
    disableSubtree(body);
    body->removeAllChildren();

    auto* col = Column::create(w, 8.0f);
    if (!col) return;

    auto favs = Config::get().getFavorites(); // copy: unpinning inside the loop is safe
    if (favs.empty()) {
        auto* empty = cocos2d::CCNode::create();
        empty->setContentSize({w, 118.0f});
        if (auto* star = icon("axis_ic_star.png", 28.0f, kTextMuted)) {
            star->setPosition({w * 0.5f, 84.0f});
            empty->addChild(star, 2);
        }
        if (auto* l = lbl("No favourites yet", FSemi, 12.4f, kText, w - 20.0f)) {
            l->setAnchorPoint({0.5f, 0.5f});
            l->setPosition({w * 0.5f, 54.0f});
            empty->addChild(l, 2);
        }
        if (auto* hint = aurora::labelWrapped(
                "Tap the star in a hack's settings, or on any row of its options, to pin it here.",
                0, 10.2f, kTextDim, w - 40.0f)) {
            hint->setAnchorPoint({0.5f, 1.0f});
            hint->setPosition({w * 0.5f, 42.0f});
            empty->addChild(hint, 2);
        }
        col->add(empty, 118.0f);
        col->finalize();
        placeColumn(body, col);
        return;
    }

    constexpr float rowH = 50.0f;
    constexpr float kInfoChip = 28.0f;
    for (auto const& fav : favs) {
        auto* wrap = cocos2d::CCNode::create();
        if (!wrap) continue;
        wrap->setAnchorPoint({0.0f, 0.0f});
        wrap->setContentSize({w, rowH});

        auto* surface = roundBox(w, rowH, 9.0f, kBgCard, 255, kBorderSub, 255, 1.0f);
        if (!surface) continue;
        surface->setAnchorPoint({0.0f, 0.0f});
        surface->setContentSize({w, rowH});
        wrap->addChild(surface, 0);

        bool const isBool = Config::get().hasBool(fav.key);
        bool const cheat = Config::get().isRegisteredCheatKey(fav.key);
        std::string const label = fav.label.empty() ? fav.key : fav.label;

        // The star is the unpin control and its art is the item, so the tap area is
        // exactly the glyph the user sees.
        auto* starHost = cocos2d::CCNode::create();
        if (starHost) starHost->setContentSize({30.0f, 30.0f});
        if (auto* star = icon("axis_ic_star_fill.png", 17.6f, {255, 212, 68})) {
            star->setPosition({15.0f, 15.0f});
            starHost->addChild(star, 2);
        }

        // Right side, from the edge inwards: the classic 44 x 25 switch, the info chip.
        // The switch is drawn on the row (like the page rows) and the menu carries its
        // hit box on top; the CHEAT pill trails the name, like the main rows.
        float const swX = w - kSwW - model::layout::kSheetRowSwitchRight;
        bool const favOn = Config::get().getBool(fav.key, false);
        float infoX = swX - 6.0f - kInfoChip * 0.5f;
        float labelW = std::max(40.0f, infoX - kInfoChip * 0.5f - 8.0f - 32.0f - (cheat ? 50.0f : 0.0f));
        float labelRendered = 0.0f;
        if (auto* l = lbl(label, FSemi, 11.8f, kText, labelW)) {
            l->setAnchorPoint({0.0f, 0.5f});
            l->setPosition({32.0f, rowH * 0.5f});
            surface->addChild(l, 2);
            labelRendered = l->getContentSize().width * l->getScaleX();
        }
        if (cheat) {
            if (auto* tag = aurora::cheatBadge()) {
                float tagW = tag->getContentSize().width * tag->getScaleX();
                tag->setPosition({std::min(32.0f + labelRendered + 6.0f,
                                           infoX - kInfoChip * 0.5f - 8.0f - tagW),
                                  rowH * 0.5f - 7.0f});
                surface->addChild(tag, 2);
            }
        }

        ToggleSwitch* favSwitch = nullptr;
        if (isBool) {
            favSwitch = ToggleSwitch::create();
            if (favSwitch) {
                favSwitch->setOn(favOn, false);
                favSwitch->setPosition({swX, (rowH - kSwH) * 0.5f});
                surface->addChild(favSwitch, 3);
            }
        }

        auto* menu = CCMenu::create();
        if (menu) {
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setContentSize({w, rowH});
            std::string key = fav.key;
            std::string favLabel = fav.label;
            std::string shownLabel = label;

            // Whole-row toggle behind the three controls. The star, the info chip and
            // the switch are added after it, so CCMenu dispatches their taps to them;
            // every other tap on the row flips the hack. Rows used to have a switch
            // that never fired because the scroll layer owned the gesture, and this
            // menu item restores the obvious tap target on top of it.
            menu->ignoreAnchorPointForPosition(false);
            menu->setPosition({0.0f, 0.0f});
            if (isBool) {
                auto* rowHit = cocos2d::CCNode::create();
                if (rowHit) rowHit->setContentSize({swX - 8.0f, rowH});
                if (rowHit) {
                    if (auto* it = CCMenuItemExt::createSpriteExtra(rowHit, [this, key, shownLabel, favSwitch](CCObject*) {
                            bool nv = !Config::get().getBool(key, false);
                            toggleLogged(key, nv, shownLabel);
                            if (favSwitch) favSwitch->setOn(nv, true);
                            this->m_contentDirty = true;
                            // Rebuild the open list so the pill flips and the value
                            // survives the rebuild: a row that only painted itself
                            // could look toggled while the config said otherwise. The
                            // rebuild waits for the knob to settle.
                            afterChange();
                        })) {
                        it->m_scaleMultiplier = 1.0f;
                        it->setAnchorPoint({0.0f, 0.0f});
                        it->setPosition({0.0f, 0.0f});
                        menu->addChild(it);
                    }
                }
            }

            if (starHost) {
                if (auto* it = CCMenuItemExt::createSpriteExtra(starHost, [this, key, favLabel](CCObject*) {
                        Config::get().toggleFavorite(key, favLabel);
                        Config::get().flushSave(true);
                        this->m_contentDirty = true;
                        this->refreshTopbarStates();
                        // No switch to wait for: the row leaves the list on the next tick.
                        this->scheduleActiveSheetRebuild(false);
                    })) {
                    it->m_scaleMultiplier = 0.92f;
                    it->setAnchorPoint({0.0f, 0.0f});
                    it->setPosition({2.0f, (rowH - 30.0f) * 0.5f});
                    menu->addChild(it);
                }
            }

            if (isBool) {
                auto* swHit = cocos2d::CCNode::create();
                if (swHit) swHit->setContentSize({kSwW + 14.0f, rowH});
                if (swHit) {
                    if (auto* it = CCMenuItemExt::createSpriteExtra(swHit, [this, key, shownLabel, favSwitch](CCObject*) {
                            bool nv = !Config::get().getBool(key, false);
                            toggleLogged(key, nv, shownLabel);
                            if (favSwitch) favSwitch->setOn(nv, true);
                            this->m_contentDirty = true;
                            afterChange();
                        })) {
                        it->m_scaleMultiplier = 1.0f;
                        it->setAnchorPoint({0.0f, 0.0f});
                        it->setPosition({swX - 7.0f, 0.0f});
                        menu->addChild(it);
                    }
                }
            }

            if (auto* infoHost = cocos2d::CCNode::create()) {
                infoHost->setContentSize({kInfoChip, kInfoChip});
                if (auto* ic = icon("axis_ic_info.png", 13.0f, kTextDim)) {
                    ic->setPosition({kInfoChip * 0.5f, kInfoChip * 0.5f});
                    infoHost->addChild(ic, 1);
                }
                if (auto* it = CCMenuItemExt::createSpriteExtra(infoHost, [key, shownLabel](CCObject*) {
                        openHackInfoPopup(key, shownLabel);
                    })) {
                    it->m_scaleMultiplier = 0.92f;
                    it->setAnchorPoint({0.0f, 0.0f});
                    it->setPosition({infoX - kInfoChip * 0.5f, (rowH - kInfoChip) * 0.5f});
                    menu->addChild(it);
                }
            }
            wrap->addChild(menu, 5);
            // Rows are created after disableSubtree(body) ran, but be explicit: a row
            // that arrives disabled is a switch that never answers.
            enableSubtree(menu);
        }
        col->add(wrap, rowH, 6.0f);
    }

    col->finalize();
    placeColumn(body, col);
}

void MobileShell::scheduleActiveSheetRebuild(bool waitForSwitch) {
    // Every sheet rebuilds, not just Active Modules: a theme or profile change has to
    // move the ring/check marks inside the open sheet, otherwise the tap looks dead
    // even though the config changed.
    if (m_sheetKind < 2 || m_sheetKind > 5) return;
    // The row switch paints itself and slides its knob; rebuilding the sheet on the
    // next frame replaced that knob before the animation ran. Wait for it to settle,
    // and restart the wait on each new change so the last tap always animates.
    m_sheetRebuildQueued = true;
    this->stopActionByTag(kSwitchRebuildSheetTag);
    // Zero delay still runs from a scheduler tick, so the menu that fired the tap is
    // no longer dispatching; it just does not sit out the switch animation.
    float const delay = waitForSwitch ? kSwitchSettleSeconds * animMult() : 0.0f;
    auto* wait = cocos2d::CCSequence::create(
        cocos2d::CCDelayTime::create(delay),
        cocos2d::CCCallFuncN::create(this, callfuncN_selector(MobileShell::rebuildSheetAfterSwitch)),
        nullptr);
    if (!wait) return;
    wait->setTag(kSwitchRebuildSheetTag);
    this->runAction(wait);
}

void MobileShell::rebuildSheetAfterSwitch(cocos2d::CCNode*) {
    m_sheetRebuildQueued = false;
    int const kind = m_sheetKind;
    if (kind >= 2 && kind <= 5) openSheet(kind);
}

void MobileShell::schedulePageRebuildAfterSwitch(bool waitForSwitch) {
    if (m_closing) return;
    this->stopActionByTag(kSwitchRebuildPageTag);
    float const delay = waitForSwitch ? kSwitchSettleSeconds * animMult() : 0.0f;
    auto* wait = cocos2d::CCSequence::create(
        cocos2d::CCDelayTime::create(delay),
        cocos2d::CCCallFuncN::create(this, callfuncN_selector(MobileShell::rebuildPageAfterSwitch)),
        nullptr);
    if (!wait) return;
    wait->setTag(kSwitchRebuildPageTag);
    this->runAction(wait);
}

void MobileShell::rebuildPageAfterSwitch(cocos2d::CCNode*) {
    if (!m_closing) rebuildContent(false, true);
}

void MobileShell::disableAllActiveModules() {
    Config::get().disableAllFlaggedCheats();
    s_autoSafeWarned = false;
    Config::get().setInt("replay.state", 0);
    Config::get().syncFastCache();
    Config::get().markDirty();
    this->m_contentDirty = true;
    this->showToast("All active modules disabled", kSuccess);
    // afterChange() re-derives the badge, the strip and the sheet rows from the new
    // state, and the queued rebuild removes the rows that were just disabled. No
    // switch slides here (the rows are removed), so it need not wait for a knob.
    afterChange(false);
}

// ============================================================================
// Lifecycle
// ============================================================================
void MobileShell::closeNow() {
    if (m_closing) return;
    m_closing = true;
    s_afterChange = nullptr;
    s_afterTheme = nullptr;
    s_toastFn = nullptr;
    closeSheet();
    Config::get().flushSave(true);
    MobileUI::get().setFloatingButtonHidden(false);
    restoreMenuFramePacing();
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
    s_toastFn = nullptr;
    closeSheet();
    disableSubtree(this);
    Config::get().flushSave(true);
    MobileUI::get().setFloatingButtonHidden(false);
    restoreMenuFramePacing();
    if (s_shell == this) s_shell = nullptr;
    Popup::onClose(sender);
}

void MobileShell::onExit() {
    // Last resort: a scene change or a destroyed popup must still hand the floating
    // ball back, even when onClose()/closeNow() were skipped or interleaved.
    MobileUI::get().setFloatingButtonHidden(false);
    restoreMenuFramePacing();
    if (s_shell == this) s_shell = nullptr;
    Popup::onExit();
}

// ============================================================================
// Aurora primitives shared with the option popups (MobileUI.cpp). They read the
// same live config as the shell, so the popups inherit the accent, corner radius
// and animation speed the user picked instead of a second, fixed palette.
// ============================================================================
namespace aurora {

cocos2d::ccColor3B accent() { return accentCol(); }
cocos2d::ccColor3B text() { return kText; }
cocos2d::ccColor3B textDim() { return kTextDim; }
cocos2d::ccColor3B textMuted() { return kTextMuted; }
cocos2d::ccColor3B border() { return kBorder; }
cocos2d::ccColor3B borderStrong() { return kBorderHi; }
cocos2d::ccColor3B borderSubtle() { return kBorderSub; }
cocos2d::ccColor3B bg() { return kBg; }
cocos2d::ccColor3B bgElevated() { return kBgElevated; }
cocos2d::ccColor3B card() { return kBgCard; }
cocos2d::ccColor3B drawer() { return kBgDrawer; }
cocos2d::ccColor3B sheet() { return kBgSheet; }
cocos2d::ccColor3B success() { return kSuccess; }
cocos2d::ccColor3B danger() { return kDanger; }
cocos2d::ccColor3B warning() { return kWarning; }

cocos2d::ccColor3B blend(cocos2d::ccColor3B a, cocos2d::ccColor3B b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        static_cast<GLubyte>(a.r + (b.r - a.r) * t),
        static_cast<GLubyte>(a.g + (b.g - a.g) * t),
        static_cast<GLubyte>(a.b + (b.b - a.b) * t)
    };
}

float cornerRadius() {
    return static_cast<float>(std::clamp(Config::get().getInt("home.theme.corner_radius", 12), 4, 20));
}

float cornerRadiusSm() {
    return std::max(5.0f, std::round(cornerRadius() * 0.68f));
}

float animMult() {
    int ms = std::clamp(Config::get().getInt("home.anim_speed", 250), 100, 1200);
    return static_cast<float>(ms) / 250.0f;
}

float designScale() { return currentDesignScale(); }

cocos2d::CCNode* cheatBadge() {
    auto* host = cocos2d::CCNode::create();
    if (!host) return nullptr;
    host->setAnchorPoint({0.0f, 0.0f});
    host->setContentSize({42.0f, 14.0f});
    if (auto* bg = roundBox(42.0f, 14.0f, 7.0f, blend(kBgCard, danger(), 0.24f), 255,
                            blend(kBgCard, danger(), 0.68f), 255, 1.0f)) {
        bg->setPosition({0.0f, 0.0f});
        host->addChild(bg, 0);
    }
    if (auto* txt = label("CHEAT", 5, 8.0f, danger(), 38.0f)) {
        txt->setAnchorPoint({0.5f, 0.5f});
        txt->setPosition({21.0f, 7.0f});
        host->addChild(txt, 1);
    }
    return host;
}

static FontId fontIdForWeight(int weight) {
    switch (weight) {
        case 1: return FMed;
        case 2: return FSemi;
        case 3: return FBold;
        case 4: return FMono;
        case 5: return FMonoBold;
        default: return FReg;
    }
}

CCLabelBMFont* label(std::string const& text, int weight, float px,
                     cocos2d::ccColor3B col, float maxWidth) {
    return lbl(text, fontIdForWeight(weight), px, col, maxWidth);
}

CCLabelBMFont* labelWrapped(std::string const& text, int weight, float px,
                            cocos2d::ccColor3B col, float width) {
    initFonts();
    FontId f = fontIdForWeight(weight);
    int idx = static_cast<int>(f);
    CCLabelBMFont* out = nullptr;
    if (!g_fontFallback[idx]) {
        out = CCLabelBMFont::create(text.c_str(), g_fontPath[idx].c_str(), width, kCCTextAlignmentLeft);
    }
    if (!out) {
        out = CCLabelBMFont::create(text.c_str(), (f >= FMono) ? "chatFont.fnt" : "bigFont.fnt",
                                    width, kCCTextAlignmentLeft);
    }
    if (!out) return nullptr;
    out->setScale(fontScaleFor(f, px));
    out->setColor(col);
    return out;
}

cocos2d::CCNode* box(float w, float h, float radius, cocos2d::ccColor3B fill,
                     GLubyte fillAlpha, cocos2d::ccColor3B borderCol,
                     GLubyte borderAlpha, float borderW) {
    return roundBox(w, h, radius, fill, fillAlpha, borderCol, borderAlpha, borderW);
}

cocos2d::CCDrawNode* circle(float diameter, cocos2d::ccColor3B col, GLubyte alpha) {
    return disc(diameter, col, alpha);
}

cocos2d::CCNode* toast(std::string const& text, cocos2d::ccColor3B dotColor, float maxTextWidth) {
    auto* host = cocos2d::CCNode::create();
    if (!host) return nullptr;
    host->setAnchorPoint({0.5f, 0.5f});

    auto* label = lbl(text, FSemi, 11.5f, kText, maxTextWidth);
    float textW = label ? label->getContentSize().width * label->getScaleX() : 100.0f;
    float boxW = std::max(160.0f, textW + 42.0f);
    constexpr float boxH = 30.0f;
    host->setContentSize({boxW, boxH});

    if (auto* bg = roundBox(boxW, boxH, boxH * 0.5f, kBgToast, 248, {53, 53, 69}, 255, 1.0f)) {
        bg->setPosition({0.0f, 0.0f});
        host->addChild(bg, 0);
    }
    if (auto* dot = disc(7.0f, dotColor)) {
        dot->setPosition({14.0f, (boxH - 7.0f) * 0.5f});
        host->addChild(dot, 2);
    }
    if (label) {
        label->setAnchorPoint({0.0f, 0.5f});
        label->setPosition({27.0f, boxH * 0.5f});
        host->addChild(label, 2);
    }
    return host;
}

Switch* Switch::create() {
    auto* ret = new Switch();
    if (ret && ret->initSwitch()) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool Switch::initSwitch() {
    if (!cocos2d::CCNode::init()) return false;
    this->setAnchorPoint({0.0f, 0.0f});
    this->setContentSize({kSwW, kSwH});
    m_knob = discAa(19.0f, {255, 255, 255});
    if (m_knob) this->addChild(m_knob, 2);
    setOn(false, false);
    return true;
}

void Switch::setOn(bool on, bool animated) {
    m_on = on;
    if (!m_knob) return;
    if (m_track) {
        m_track->removeFromParent();
        m_track = nullptr;
    }
    auto acc = accentCol();
    // Smooth capsule: the switch is the smallest always-visible control and its
    // radius-12.5 corners showed the 8-segment chord on device.
    if (on) {
        m_track = roundBoxAa(kSwW, kSwH, kSwH * 0.5f, blend(kBgCard, acc, 0.80f), 255, acc, 255, 1.0f);
    } else {
        m_track = roundBoxAa(kSwW, kSwH, kSwH * 0.5f, kTrackOff, 255, {255, 255, 255}, 30, 1.0f);
    }
    if (m_track) {
        m_track->setPosition({0.0f, 0.0f});
        this->addChild(m_track, 1);
    }
    // Prototype: 19px knob, 2px inset, 19px travel (left 2 -> left 21 of 44)
    cocos2d::CCPoint target{on ? 21.0f : 2.0f, 3.0f};
    m_knob->stopAllActions();
    if (animated) {
        float m = animMult();
        // The knob stretches along the travel and settles back: the 19 unit disc is
        // the only part of the switch that moves, so the squash is what sells the
        // press at a glance.
        m_knob->runAction(cocos2d::CCSpawn::create(
            cocos2d::CCEaseBackOut::create(cocos2d::CCMoveTo::create(0.24f * m, target)),
            cocos2d::CCSequence::create(
                cocos2d::CCScaleTo::create(0.07f * m, 1.12f, 0.90f),
                cocos2d::CCEaseBackOut::create(cocos2d::CCScaleTo::create(0.19f * m, 1.0f)),
                nullptr),
            nullptr));
    } else {
        m_knob->setPosition(target);
        m_knob->setScale(1.0f);
    }
}

} // namespace aurora

// ============================================================================
// Public Lifecycle API
// ============================================================================
void applyHackToggle(std::string const& key, bool value) {
    // The popup toggles use the shell's own mutator, so the Auto Safe warning follows
    // the same one-per-streak rule as the shell rows. The page behind the popup is
    // refreshed once on close, not on every toggle (see refreshAfterOptionsPopup).
    applyBool(key, value);
}

void refreshAfterOptionsPopup() {
    // One pass covers every kind of popup edit, including sliders and cycles that
    // write config directly and never go through applyHackToggle. The page behind is
    // already visible while the popup closes, and no page switch is animating, so it
    // repaints on the next tick instead of waiting out the settle window.
    afterChange(false);
}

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

namespace axis::ui {

// Re-applies the side effects of a bulk config change (Cancel, a per-hack reset, the
// global reset): the fast cache, the CBF hook settings and the floating button's
// visibility. Defined here, outside the file's anonymous helper namespace, because the
// header declares it in `axis::ui` and a same-named helper inside the anonymous one
// made every call ambiguous.
void resyncHackSideEffects() {
    Config::get().syncFastCache();
    axis::hacks::syncCBFSettings();
    MobileUI::get().refreshFloatingButton();
}

} // namespace axis::ui
