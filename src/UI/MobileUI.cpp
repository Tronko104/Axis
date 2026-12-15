// Attributions & UI inspirations:
// - EclipseMenu (EPL-2.0, https://git.eclipse.menu/EclipseMenu/EclipseMenu):
//   Floating button concept, vertical label settings list, and on-screen Frame Stepper overlay pattern.
// - QOLMod / GeodeMenu by TheSillyDoggo (https://github.com/TheSillyDoggo/GeodeMenu, All rights reserved - "Dont use my code unless I let you"):
//   2-column mobile toggle grid layout and Android floating ball touch-dispatch pattern.

#include "MobileUI.hpp"
#include "MobileShell.hpp"
#include "ScrollFling.hpp"
#include "MobileShellModel.hpp"
#include "AssetDensity.hpp"
#include "RoundedGeometry.hpp"
#include "TouchModel.hpp"
#include "Menu.hpp"
#include "../Core/Config.hpp"
#include "../Core/Localisation.hpp"
#include "../Hacks/Hacks.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCTouchDispatcher.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/UILayer.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/ui/ColorPickPopup.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/OverlayManager.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/web.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::Localisation;

namespace axis::ui {

namespace {

// ============================================================================
// Theme Helpers (synchronized with Config theme colors)
// ============================================================================
static cocos2d::ccColor3B to3B(std::array<float, 4> const& c) {
    return {
        static_cast<GLubyte>(std::clamp(c[0], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[1], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[2], 0.0f, 1.0f) * 255.0f)
    };
}

static cocos2d::ccColor4B to4B(std::array<float, 4> const& c) {
    return {
        static_cast<GLubyte>(std::clamp(c[0], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[1], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[2], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[3], 0.0f, 1.0f) * 255.0f)
    };
}

// The option popups used the old QOL-derived palette: Catppuccin #1e1e2e panels,
// the QOL violet accent and a purple fallback. They now read the same Aurora tokens
// as the shell, so opening a hack's settings looks like part of the same menu.
static cocos2d::ccColor3B getAccentColor() {
    return aurora::accent();
}

static cocos2d::ccColor3B getPanelBgColor() {
    return aurora::bg();
}

static cocos2d::ccColor3B getSubPanelBgColor() {
    return aurora::drawer();
}

static cocos2d::ccColor3B getCardBgColor(bool active) {
    if (active) return aurora::blend(aurora::card(), aurora::accent(), 0.14f);
    return aurora::drawer();
}

// ----------------------------------------------------------------------------
// Aurora popup kit: the shell's rounded, ink-black, Inter-typeset surfaces, so the
// per-hack options popups stop looking like a second (QOL) mod.
// ----------------------------------------------------------------------------
static cocos2d::CCSprite* makeIconSprite(char const* spritePath, float targetSize,
                                         cocos2d::ccColor3B color);

static void auroraPopupChrome(cocos2d::CCNode* mainLayer, cocos2d::CCSize size,
                              std::string const& title, bool danger,
                              std::function<void()> onClose) {
    if (!mainLayer) return;
    auto acc = danger ? aurora::danger() : aurora::accent();
    // Explicit bottom-left placement: `aurora::box` returns a plain node with a (0,0)
    // anchor, so Anchor::Center put the panel's *origin* at the layer centre and the
    // whole popup drew half its size up and to the right (the info sheet hanging off
    // the top-right of its own dialog).
    if (auto* panel = aurora::box(size.width, size.height, 15.0f, aurora::bg(), 252,
                                  aurora::borderStrong(), 255, 1.0f)) {
        panel->setAnchorPoint({0.0f, 0.0f});
        panel->setPosition({0.0f, 0.0f});
        mainLayer->addChild(panel, 0);
    }
    if (auto* titleLbl = aurora::label(title, 3, 14.5f, aurora::text(), size.width - 78.0f)) {
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        mainLayer->addChildAtPosition(titleLbl, Anchor::TopLeft, {18.0f, -21.0f});
    }
    if (onClose) {
        auto* menu = CCMenu::create();
        // A CCMenu is a CCLayer: it ignores its anchor point when positioning, so the
        // TopRight anchor below only lands the chip where it is meant to be once the
        // layer honours it again.
        menu->ignoreAnchorPointForPosition(false);
        menu->setContentSize({30.0f, 30.0f});
        auto* chip = aurora::box(30.0f, 30.0f, 10.0f, aurora::card(), 255,
                                 aurora::border(), 255, 1.0f);
        if (chip) {
            if (auto* x = makeIconSprite("axis_ic_x.png"_spr, 13.0f, aurora::textDim())) {
                x->setPosition({15.0f, 15.0f});
                chip->addChild(x, 2);
            }
            auto* item = CCMenuItemExt::createSpriteExtra(chip, [onClose](CCObject*) { onClose(); });
            item->m_scaleMultiplier = 0.92f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            menu->addChild(item);
        }
        menu->setPosition({size.width - 48.0f, size.height - 48.0f});
        mainLayer->addChild(menu, 4);
    }
}

// One rounded option row. Two surfaces (accent "on" and neutral "off") are built
// and switched by visibility: a CCDrawNode bakes its vertex colours, so recolouring
// one on a toggle change is not possible without rebuilding it.
static cocos2d::CCNode* auroraRowSurface(float w, float h, bool active) {
    auto acc = aurora::accent();
    // Pill radius (half the height) on every tappable row, so rows, buttons, chips
    // and the position grid all read as one family instead of squarish rows sitting
    // between fully rounded buttons.
    float r = h * 0.5f;
    if (active) {
        return aurora::box(w, h, r,
                           aurora::blend(aurora::card(), acc, 0.14f), 255,
                           aurora::blend(aurora::card(), acc, 0.46f), 255, 1.0f);
    }
    return aurora::box(w, h, r, aurora::drawer(), 240,
                       aurora::border(), 235, 1.0f);
}

static constexpr int kRowOnTag = 9101;
static constexpr int kRowOffTag = 9102;

static void addRowBackgrounds(cocos2d::CCNode* host, float w, float h, bool active) {
    if (!host) return;
    // A row's surfaces span it from its origin. The old code centred them in
    // host->getContentSize(); a CCMenu reports the window size there, which put every
    // highlight a whole row-width to the right (only the accent crescents at the
    // sheet's clip edge survived). The rect comes from the model and is applied with
    // addChild, which never re-derives a position from the host's size or anchor.
    auto at = model::popup::rowSurface(w, h);
    if (auto* on = auroraRowSurface(at.w, at.h, true)) {
        on->setVisible(active);
        on->setTag(kRowOnTag);
        host->addChild(on, 0);
        on->setPosition({at.x, at.y});
    }
    if (auto* off = auroraRowSurface(at.w, at.h, false)) {
        off->setVisible(!active);
        off->setTag(kRowOffTag);
        host->addChild(off, 0);
        off->setPosition({at.x, at.y});
    }
}

static void setRowActive(cocos2d::CCNode* host, bool active) {
    if (!host) return;
    if (auto* on = host->getChildByTag(kRowOnTag)) on->setVisible(active);
    if (auto* off = host->getChildByTag(kRowOffTag)) off->setVisible(!active);
}

// Colour rows used the stock GD ColorChannelSprite, the last piece of GD artwork in
// the option popups. The swatch is now a circular chip drawn with the shell's own
// geometry; repainting rebuilds the polygon, because a CCDrawNode bakes its colours.
static void paintColorChip(cocos2d::CCNode* host, cocos2d::ccColor3B col) {
    if (!host) return;
    host->removeAllChildren();
    if (auto* chip = aurora::box(22.0f, 22.0f, 11.0f, col, 255,
                                 aurora::borderStrong(), 255, 1.0f)) {
        chip->setPosition({0.0f, 0.0f});
        host->addChild(chip, 0);
    }
}

static cocos2d::CCNode* makeColorChip(cocos2d::ccColor3B col) {
    auto* host = cocos2d::CCNode::create();
    if (!host) return nullptr;
    host->setContentSize({22.0f, 22.0f});
    paintColorChip(host, col);
    return host;
}

// Small pill chip (position / alignment / quick badge): a host node holds the pill at
// z=0 and the label above it, so the chip can be repainted on a state change. It used
// to be a NineSlice with the GD bitmap font, the last square buttons in the menu.
static constexpr int kChipBgTag = 9200;

// Redraws the slider fill at its real width. Scaling a full-width pill with setScaleX
// squashes the trailing cap flat, so the drawn fill ended in a square edge.
static void redrawPill(cocos2d::CCDrawNode* node, float w, float h, cocos2d::ccColor3B col) {
    if (!node) return;
    node->clear();
    if (w < 0.05f || h < 0.05f) return;
    auto outline = model::pillOutline(w, h);
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(outline.size());
    for (auto const& p : outline) pts.push_back({p.x, p.y});
    node->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()),
        {col.r / 255.0f, col.g / 255.0f, col.b / 255.0f, 1.0f}, 0.0f,
        {0.0f, 0.0f, 0.0f, 0.0f});
}

// Cocos adapter for the shared ancestor walk in TouchModel.hpp: the walk itself (every
// scroll layer on the chain, no exceptions) is the tested code, this only names the
// Cocos calls it makes.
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

// A slider that is being dragged owns the gesture: its ancestor ScrollLayer must not
// steal the touch (Geode's ScrollLayer claims a drag after 8 px, which used to cancel
// the slider and scroll the page at the same time). Called by every slider.
static void setAncestorScrollsEnabled(cocos2d::CCNode* node, bool enabled) {
    CcScrollAncestors chain{node};
    model::setAncestorScrollsEnabled(chain, enabled);
}

static void paintChipBg(cocos2d::CCNode* host, float w, float h, cocos2d::ccColor3B fill,
                        GLubyte fillAlpha, cocos2d::ccColor3B border, GLubyte borderAlpha) {
    if (!host) return;
    if (auto* old = host->getChildByTag(kChipBgTag)) old->removeFromParent();
    if (auto* pill = aurora::box(w, h, h * 0.5f, fill, fillAlpha, border, borderAlpha, 1.0f)) {
        pill->setPosition({0.0f, 0.0f});
        pill->setTag(kChipBgTag);
        host->addChild(pill, 0);
    }
}

static std::string toLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

static cocos2d::CCSprite* makeIconSprite(char const* spritePath, float targetSize, cocos2d::ccColor3B color = {255, 255, 255}) {
    if (!spritePath || !spritePath[0]) return nullptr;
    // targetSize is in screen pixels here, so the density variant can be picked
    // directly. The shipped file is loaded by absolute path from the mod's resource
    // directory: CCSprite::create() on a name the engine cannot resolve returns GD's magenta
    // "missing texture" placeholder, which has a real texture and a non-zero size,
    // so no check after the fact can reject it. That placeholder was every magenta
    // square in the hack options popup.
    std::string base{spritePath};
    std::string file = base;
    if (auto slash = file.find_last_of('/'); slash != std::string::npos) {
        file = file.substr(slash + 1);
    }
    std::vector<std::string> names;
    auto addName = [&names](std::string name) {
        if (name.empty()) return;
        if (std::find(names.begin(), names.end(), name) == names.end()) {
            names.push_back(std::move(name));
        }
    };
    addName(axis::ui::densityVariant(file, targetSize));
    addName(file);

    auto usableSprite = [](cocos2d::CCSprite* s) {
        if (!s || !s->getTexture()) return false;
        auto sz = s->getContentSize();
        return sz.width >= 1.0f && sz.height >= 1.0f;
    };
    auto finish = [targetSize, color](cocos2d::CCSprite* spr) -> cocos2d::CCSprite* {
        auto sz = spr->getContentSize();
        float maxDim = std::max(sz.width, sz.height);
        if (maxDim > 0.01f) spr->setScale(targetSize / maxDim);
        spr->setColor(color);
        return spr;
    };

    // 1. The shipped files, at the density the caller is about to draw. A packaged
    //    mod flattens its sprite resources into the mod's resource directory (the
    //    same folder the font atlases are read from), while a working tree keeps
    //    them under icons/; try both.
    std::vector<std::string> paths;
    if (auto* mod = Mod::get()) {
        std::filesystem::path root = mod->getResourcesDir().native();
        for (auto const& name : names) {
            std::filesystem::path flat = root / name;
            std::filesystem::path nested = root / "icons" / name;
            std::error_code ec;
            if (std::filesystem::exists(flat, ec)) paths.push_back(flat.string());
            else if (std::filesystem::exists(nested, ec)) paths.push_back(nested.string());
        }
    }
    for (auto const& path : paths) {
        if (auto* spr = cocos2d::CCSprite::create(path.c_str()); usableSprite(spr)) {
            return finish(spr);
        }
    }

    // 2. Engine sprite frames, for art registered under a prefix instead of the
    //    resources/icons folder.
    std::vector<std::string> frameNames;
    for (auto const& name : names) {
        frameNames.push_back(name);
        frameNames.push_back("icons/" + name);
        frameNames.push_back(std::string(GEODE_MOD_ID) + "/" + name);
        frameNames.push_back(std::string(GEODE_MOD_ID) + "/icons/" + name);
    }
    if (auto* cache = cocos2d::CCSpriteFrameCache::sharedSpriteFrameCache()) {
        for (auto const& name : frameNames) {
            if (auto* frame = cache->spriteFrameByName(name.c_str())) {
                if (auto* spr = cocos2d::CCSprite::createWithSpriteFrame(frame); usableSprite(spr)) {
                    return finish(spr);
                }
            }
        }
    }
    return nullptr;
}

static char const* getFloatingLogoSpriteName() {
    return "axis_logo_circle.png"_spr;
}

static std::string getHackDescription(std::string const& key, std::string const& label) {
    static const std::unordered_map<std::string_view, std::string_view> kTipKeyMap = {
        {"bypass.anti_kick", "BYPASS/HACK_ANTI_KICK"},
        {"bypass.challenge", "BYPASS/HACK_CHALLENGE"},
        {"bypass.keymaster", "BYPASS/HACK_KEYMASTER"},
        {"bypass.main_levels", "BYPASS/HACK_MAIN_LEVELS"},
        {"bypass.music_unlocker", "BYPASS/HACK_MUSIC_UNLOCKER"},
        {"bypass.slider_limit", "BYPASS/HACK_SLIDER_LIMIT"},
        {"bypass.text_length", "BYPASS/HACK_TEXT_LENGTH"},
        {"bypass.treasure_room", "BYPASS/HACK_TREASURE_ROOM"},
        {"bypass.unlock_icons", "BYPASS/HACK_UNLOCK_ICONS"},
        {"bypass.unlock_shops", "BYPASS/HACK_UNLOCK_SHOPS"},
        {"bypass.unlock_vaults", "BYPASS/HACK_UNLOCK_VAULTS"},
        {"cheat_safety.auto_safe_mode", "CHEAT_SAFETY/HACK_AUTO_SAFE_MODE"},
        {"cheat_safety.safe_mode", "CHEAT_SAFETY/HACK_SAFE_MODE"},
        {"cheat_safety.safe_mode_popup", "CHEAT_SAFETY/HACK_SAFE_MODE_POPUP"},
        {"cosmetic.accurate_percentage", "COSMETIC/ACCURATE_PERCENTAGE/HACK_ACCURATE_PERCENTAGE"},
        {"cosmetic.accurate_percentage.better_calc", "COSMETIC/ACCURATE_PERCENTAGE/DROPDOWN/BETTER_CALCULATION"},
        {"cosmetic.hide_pause_button", "COSMETIC/HACK_HIDE_PAUSE_BUTTON"},
        {"cosmetic.hide_player", "COSMETIC/HACK_HIDE_PLAYER"},
        {"cosmetic.no_camera_zoom", "COSMETIC/HACK_NO_CAMERA_ZOOM"},
        {"cosmetic.no_dash_fire", "COSMETIC/HACK_NO_DASH_FIRE"},
        {"cosmetic.no_death_effect", "COSMETIC/HACK_NO_DEATH_EFFECT"},
        {"cosmetic.no_ghost_trail", "COSMETIC/HACK_NO_GHOST_TRAIL"},
        {"cosmetic.no_glow", "COSMETIC/HACK_NO_GLOW"},
        {"cosmetic.no_mirror", "COSMETIC/HACK_NO_MIRROR"},
        {"cosmetic.no_new_best_popup", "COSMETIC/HACK_NO_NEW_BEST_POPUP"},
        {"cosmetic.no_orb_ring", "COSMETIC/HACK_NO_ORB_RING"},
        {"cosmetic.no_particles", "COSMETIC/NO_PARTICLES/HACK_NO_PARTICLES"},
        {"cosmetic.no_portal_circle", "COSMETIC/HACK_NO_PORTAL_CIRCLE"},
        {"cosmetic.no_portal_lightning", "COSMETIC/HACK_NO_PORTAL_LIGHTNING"},
        {"cosmetic.no_pulse", "COSMETIC/HACK_NO_PULSE"},
        {"cosmetic.no_respawn_flash", "COSMETIC/HACK_NO_RESPAWN_FLASH"},
        {"cosmetic.no_robot_fire", "COSMETIC/HACK_NO_ROBOT_FIRE"},
        {"cosmetic.no_shaders", "COSMETIC/HACK_NO_SHADERS"},
        {"cosmetic.no_shake", "COSMETIC/HACK_NO_SHAKE"},
        {"cosmetic.no_spider_dash", "COSMETIC/HACK_NO_SPIDER_DASH"},
        {"cosmetic.no_swing_fire", "COSMETIC/HACK_NO_SWING_FIRE"},
        {"cosmetic.no_trail", "COSMETIC/HACK_NO_TRAIL"},
        {"cosmetic.no_trail_behind_wave", "COSMETIC/HACK_NO_WAVE_TRAIL_BEHIND"},
        {"cosmetic.no_wave_pulse", "COSMETIC/HACK_NO_WAVE_PULSE"},
        {"cosmetic.no_wave_trail", "COSMETIC/HACK_NO_WAVE_TRAIL"},
        {"cosmetic.player_1_on_top", "COSMETIC/HACK_PLAYER_1_ON_TOP"},
        {"cosmetic.player_on_top", "COSMETIC/HACK_PLAYER_ON_TOP"},
        {"cosmetic.show_total_attempts", "COSMETIC/HACK_SHOW_TOTAL_ATTEMPTS"},
        {"cosmetic.solid_wave_trail", "COSMETIC/HACK_SOLID_WAVE_TRAIL"},
        {"cosmetic.startpos_reset_camera", "COSMETIC/HACK_STARTPOS_RESET_CAMERA"},
        {"cosmetic.stop_triggers_on_death", "COSMETIC/HACK_STOP_TRIGGERS_ON_DEATH"},
        {"cosmetic.trail_always_on", "COSMETIC/HACK_TRAIL_ALWAYS_ON"},
        {"cosmetic.trail_cutting", "COSMETIC/TRAIL_CUTTING/HACK_TRAIL_CUTTING"},
        {"cosmetic.wave_pulse_size", "COSMETIC/WAVE_PULSE_SIZE/HACK_WAVE_PULSE_SIZE"},
        {"creator.copy_hack", "CREATOR/HACK_COPY_HACK"},
        {"creator.custom_object_bypass", "CREATOR/HACK_CUSTOM_OBJECT_BYPASS"},
        {"creator.default_song_bypass", "CREATOR/HACK_DEFAULT_SONG_BYPASS"},
        {"creator.free_scroll", "CREATOR/HACK_FREE_SCROLL"},
        {"creator.hide_ui", "CREATOR/HACK_HIDE_UI"},
        {"creator.level_edit", "CREATOR/HACK_LEVEL_EDIT"},
        {"creator.no_c_mark", "CREATOR/HACK_NO_C_MARK"},
        {"creator.smooth_editor_trail", "CREATOR/HACK_SMOOTH_EDITOR_TRAIL"},
        {"creator.toolbox_button_bypass", "CREATOR/HACK_TOOLBOX_BUTTON_BYPASS"},
        {"creator.verify_hack", "CREATOR/HACK_VERIFY_HACK"},
        {"level.0_practice_complete", "LEVEL/HACK_0_PRACTICE_COMPLETE"},
        {"level.all_modes_platformer", "LEVEL/HACK_ALL_MODES_PLATFORMER"},
        {"level.allow_pause_buffering", "LEVEL/HACK_ALLOW_PAUSE_BUFFERING"},
        {"level.auto_clicker", "LEVEL/AUTO_CLICKER/HACK_AUTO_CLICKER"},
        {"level.auto_kill", "LEVEL/AUTO_KILL/HACK_AUTO_KILL"},
        {"level.auto_pickup_coins", "LEVEL/AUTO_PICKUP_COINS/HACK_AUTO_PICKUP_COINS"},
        {"level.auto_song_download", "LEVEL/HACK_AUTO_SONG_DOWNLOAD"},
        {"level.cbf", "LEVEL/CBF/HACK_CBF"},
        {"level.cbf.click_on_steps", "LEVEL/CBF/DROPDOWN/CLICK_ON_STEPS"},
        {"level.checkpoint_limit_bypass", "LEVEL/HACK_CHECKPOINT_LIMIT_BYPASS"},
        {"level.collect_coins_practice", "LEVEL/HACK_COLLECT_COINS_IN_PRACTICE"},
        {"level.confirm_exit", "LEVEL/HACK_CONFIRM_EXIT"},
        {"level.confirm_full_reset", "LEVEL/HACK_CONFIRM_FULL_RESET"},
        {"level.confirm_normal", "LEVEL/HACK_CONFIRM_NORMAL"},
        {"level.confirm_practice", "LEVEL/HACK_CONFIRM_PRACTICE"},
        {"level.confirm_reset", "LEVEL/HACK_CONFIRM_RESET"},
        {"level.force_ice", "LEVEL/FORCE_ICE/HACK_FORCE_ICE"},
        {"level.force_platformer", "LEVEL/HACK_FORCE_PLATFORMER"},
        {"level.frame_stepper", "LEVEL/FRAME_STEPPER/HACK_FRAME_STEPPER"},
        {"level.hitbox_multiplier", "LEVEL/HITBOX_MULTIPLIER/HACK_HITBOX_MULTIPLIER"},
        {"level.instant_complete", "LEVEL/HACK_INSTANT_COMPLETE"},
        {"level.jump_hack", "LEVEL/HACK_JUMP_HACK"},
        {"level.noclip", "LEVEL/NOCLIP/HACK_NOCLIP"},
        {"level.noclip_limits", "LEVEL/NOCLIP_LIMITS/HACK_NOCLIP_LIMITS"},
        {"level.pause_during_complete", "LEVEL/HACK_PAUSE_DURING_COMPLETE"},
        {"level.practice_music", "LEVEL/HACK_PRACTICE_MUSIC"},
        {"level.random_seed", "LEVEL/RANDOM_SEED/HACK_RANDOM_SEED"},
        {"level.random_seed.lock_variance", "LEVEL/RANDOM_SEED/DROPDOWN/HACK_LOCK_VARIANCE"},
        {"level.replay_last_checkpoint", "LEVEL/HACK_REPLAY_LAST_CHECKPOINT"},
        {"level.respawn_time", "LEVEL/RESPAWN_TIME/HACK_RESPAWN_TIME"},
        {"level.shipcopter", "LEVEL/HACK_SHIPCOPTER"},
        {"level.show_hitboxes", "LEVEL/SHOW_HITBOXES/HACK_SHOW_HITBOXES"},
        {"level.show_hitboxes_on_death", "LEVEL/SHOW_HITBOXES_ON_DEATH/HACK_SHOW_HITBOXES_ON_DEATH"},
        {"level.show_hitboxes_trail", "LEVEL/SHOW_HITBOXES_TRAIL/HACK_SHOW_HITBOXES_TRAIL"},
        {"level.show_layout", "LEVEL/SHOW_LAYOUT/HACK_SHOW_LAYOUT"},
        {"level.show_trajectory", "LEVEL/SHOW_TRAJECTORY/HACK_SHOW_TRAJECTORY"},
        {"level.show_triggers", "LEVEL/HACK_SHOW_TRIGGERS"},
        {"level.smart_startpos", "LEVEL/SMART_STARTPOS/HACK_SMART_STARTPOS"},
        {"level.startpos_switcher", "LEVEL/STARTPOS_SWITCHER/HACK_STARTPOS_SWITCHER"},
        {"speedhack.audio", "SPEEDHACK/HACK_SPEEDHACK_AUDIO"},
        {"speedhack.classic", "SPEEDHACK/HACK_SPEEDHACK_CLASSIC"},
        {"speedhack.gameplay_only", "SPEEDHACK/HACK_SPEEDHACK_GAMEPLAY_ONLY"},
        {"universal.allow_low_volume", "UNIVERSAL/HACK_ALLOW_LOW_VOLUME"},
        {"universal.compact_lists", "UNIVERSAL/HACK_COMPACT_LISTS"},
        {"universal.fast_chests", "UNIVERSAL/HACK_FAST_CHESTS"},
        {"universal.main_menu_play", "UNIVERSAL/HACK_MAIN_MENU_PLAY"},
        {"universal.no_music_fade_out", "UNIVERSAL/HACK_NO_AUDIO_FADE_OUT"},
        {"universal.no_transition", "UNIVERSAL/HACK_NO_TRANSITION"},
        {"universal.pitch_shifter", "UNIVERSAL/PITCH_SHIFTER/HACK_PITCH_SHIFTER"},
        {"universal.transparent_lists", "UNIVERSAL/HACK_TRANSPARENT_LISTS"},
    };
    if (auto it = kTipKeyMap.find(key); it != kTipKeyMap.end()) {
        std::string tip = Localisation::get().tip(std::string(it->second));
        if (!tip.empty()) return tip;
    }

    static const std::unordered_map<std::string_view, std::string_view> kDirectDescriptions = {
        {"level.input_buffer", "Holds an early tap for the next landing or orb, delays a jump that would die, and keeps a minimum hold in flight. Input assist: runs do not count for leaderboards."},
        {"level.noclip.p1", "Allows Player 1 to pass through hazards without dying."},
        {"level.noclip.p2", "Allows Player 2 in dual mode to pass through hazards without dying."},
        {"level.noclip.complete_on_0_deaths", "Legitimately completes the level if you finish an attempt with 0 Noclip deaths."},
        {"level.noclip.passable_plat", "Prevents colliding with the underside of passable platforms in Noclip."},
        {"level.noclip.tint", "Flashes a colored screen tint whenever the player hits a hazard while using Noclip."},
        {"level.noclip_limits.acc_on", "Automatically kills the player if Noclip accuracy drops below the minimum threshold."},
        {"level.noclip_limits.deaths_on", "Automatically resets the level if Noclip deaths exceed the configured limit."},
        {"level.no_collision", "Disables collision for specific object hitbox categories."},
        {"level.no_collision.hazards", "Disables collision against spikes, saws, and other lethal hazards."},
        {"level.no_collision.slopes", "Disables collision against slope objects."},
        {"level.no_collision.solids", "Disables collision against solid blocks and platforms."},
        {"level.no_collision.specials", "Disables collision against orbs, pads, portals, and triggers."},
        {"level.show_hitboxes.player", "Draws the outer blue/red player bounding hitbox."},
        {"level.show_hitboxes.player_col", "Draws the inner green block-collision hitbox inside the player."},
        {"level.show_hitboxes.fill", "Fills drawn hitboxes with translucent color instead of outlines only."},
        {"level.show_hitboxes.solids", "Draws hitboxes for solid blocks and platforms."},
        {"level.show_hitboxes.hazards", "Draws hitboxes for spikes, saws, and lethal hazards."},
        {"level.show_hitboxes.passable", "Draws hitboxes for orbs, pads, portals, and passable objects."},
        {"level.show_hitboxes.specials", "Draws hitboxes for triggers, slopes, and special objects."},
        {"level.show_hitboxes_on_death.noclip", "Also shows hitboxes when colliding with a hazard while Noclip is active."},
        {"level.show_hitboxes_on_death.death_obj", "Highlights the specific object that killed the player on death."},
        {"level.show_hitboxes_on_death.trail", "Records and draws the player hitbox trail whenever hitboxes appear on death."},
        {"level.show_hitboxes_trail.always_in_editor", "Always shows the Hitbox Trail in the editor (even after death), regardless of Show Hitboxes."},
        {"level.show_hitboxes_trail.require_hitboxes", "Only draws the hitbox trail when Show Hitboxes (or On Death) is active."},
        {"level.show_hitboxes_trail.uncapped_editor", "Keeps the full Hitbox Trail length in the editor instead of trimming old frames."},
        {"level.show_hitboxes_trail.highlight_halfticks", "Highlights intermediate half-tick physics steps in gold along the trail."},
        {"level.show_layout.bg", "Replaces the level background with a solid flat color for better visibility."},
        {"level.show_layout.ground", "Replaces the ground texture with a flat layout color."},
        {"level.show_layout.mg", "Replaces the middle-ground texture with a flat layout color."},
        {"level.show_layout.obj", "Colors level objects cleanly to inspect the raw layout."},
        {"level.show_trajectory.p1", "Simulates Hold and Release physics paths for Player 1."},
        {"level.show_trajectory.p2", "Simulates Hold and Release physics paths for Player 2 in Dual mode."},
        {"level.show_trajectory.hitbox", "Draws the predicted hitbox at the end or lethal impact of each trajectory."},
        {"level.show_trajectory.iterations", "Number of 240Hz physics steps to simulate ahead."},
        {"level.show_trajectory.thickness", "Line thickness multiplier for drawn trajectory paths."},
        {"level.startpos_switcher.classic_ui", "Shows quick left/right StartPos switcher arrows on screen."},
        {"level.startpos_switcher.hide_ui", "Hides the on-screen StartPos switcher overlay while keeping switching enabled."},
        {"level.startpos_switcher.allow_rated", "Allows switching between StartPos objects even inside rated levels."},
        {"level.startpos_switcher.disable_practice", "Disables StartPos switching and hides its on-screen buttons in Practice Mode."},
        {"level.startpos_switcher.switch_after_death", "Waits until after the player respawns to apply a StartPos change."},
        {"level.smart_startpos.gamemode", "Automatically restores the correct gamemode at each StartPos."},
        {"level.smart_startpos.speed", "Automatically restores the correct speed portal state at each StartPos."},
        {"level.smart_startpos.size", "Automatically restores mini or normal player size at each StartPos."},
        {"level.smart_startpos.mirror", "Automatically restores mirror screen state at each StartPos."},
        {"level.auto_pickup_coins.coin_0", "Automatically collects the 1st user coin in the level."},
        {"level.auto_pickup_coins.coin_1", "Automatically collects the 2nd user coin in the level."},
        {"level.auto_pickup_coins.coin_2", "Automatically collects the 3rd user coin in the level."},
        {"level.hitbox_mult.hazards", "Multiplies spike and hazard hitbox size by the chosen scale."},
        {"level.hitbox_mult.saws", "Multiplies sawblade hitbox size by the chosen scale."},
        {"level.hitbox_mult.solids", "Multiplies solid block hitbox size by the chosen scale."},
        {"level.respawn_time.ignore_speedhack", "Keeps respawn delay in real time without scaling it by Speedhack."},
        {"level.force_ice.disable", "Removes all ice physics instead of forcing icy ground."},
        {"speedhack.enabled", "Multiplies overall game, audio, and physics speed by the selected multiplier."},
        {"display.physics_tps", "Overrides the game's fixed physics tick rate (TPS) independently of screen FPS."},
        {"creator.hide_grid", "Hides the grid lines inside the level editor."},
        {"interface.hide_endscreen_cheats", "Hides the Axis cheat indicator dot from the level completion endscreen."},
        {"universal.custom_bg", "Tints all Geometry Dash menu backgrounds with your chosen custom color."},
        {"home.floating_button", "Shows the draggable floating Axis button to open the mod menu anytime."},
        {"home.floating_button.show_in_level", "Keeps the floating menu button visible during active gameplay."},
        {"home.floating_button.show_in_editor", "Keeps the floating menu button visible inside the level editor."},
        {"home.floating_button.allow_drag", "Lets you drag and reposition the floating menu button anywhere on screen."},
        {"home.floating_button.smooth_move", "Smoothly interpolates the floating button position while dragging."},
        {"status.hide", "Hides all Status HUD labels during gameplay without disabling your saved setup."},
        {"status.hide_recording_label", "Hides the small corner 'Recording' text while recording a macro."},
        {"status.cheat_indicator", "Displays a colored dot showing if the attempt is Legit, Safe Mode, or Cheating."},
        {"status.cheat_indicator.hide_legit", "Hides the Cheat Indicator dot whenever you are playing completely legit."},
        {"status.fps", "Displays the current measured frames per second (FPS) on screen."},
        {"status.cps", "Displays clicks per second, optionally with session max CPS and total clicks."},
        {"status.noclip_accuracy", "Displays your percentage of collision-free ticks while playing with Noclip."},
        {"status.noclip_deaths", "Displays how many fatal collisions would have occurred without Noclip."},
        {"status.percentage", "Displays your current progress percentage in the level."},
        {"status.attempts", "Displays the current attempt count for this session."},
        {"status.best_run", "Displays your best run percentage range (and best run in this session)."},
        {"status.session_time", "Displays how long you have been playing the current level session."},
        {"status.clock", "Displays the current device local time (24h or 12h AM/PM)."},
        {"status.testmode", "Displays a 'Testmode' indicator whenever playing from a StartPos."},
        {"status.message", "Displays your own custom text message anywhere on the HUD."},
        {"status.jumps", "Displays total jumps performed in the current attempt."},
        {"status.level_time", "Displays elapsed time in seconds for the current attempt."},
        {"status.frame", "Displays the current physics frame counter of the attempt."},
        {"status.position", "Displays Player 1's live X and Y world coordinates."},
        {"status.velocity", "Displays Player 1's live vertical velocity (Vel Y)."},
        {"status.dead", "Displays a red 'Dead' label whenever the player dies."},
        {"status.replay_state", "Displays current Macro Bot state (Idle, Recording, Playing) and input count."},
    };
    if (auto it = kDirectDescriptions.find(key); it != kDirectDescriptions.end()) {
        return std::string(it->second);
    }
    return fmt::format("Toggles {}.", label);
}

static void disableInteractiveSubtree(CCNode* root) {
    if (!root) return;
    if (auto* ti = typeinfo_cast<TextInput*>(root)) {
        ti->unfocus();
        ti->setCallback(nullptr);
        ti->setEnterCallback(nullptr);
    }
    if (auto* menu = typeinfo_cast<CCMenu*>(root)) {
        menu->setEnabled(false);
        menu->setTouchEnabled(false);
    } else if (auto* layer = typeinfo_cast<CCLayer*>(root)) {
        layer->setTouchEnabled(false);
        layer->setKeypadEnabled(false);
    }
    if (auto* children = root->getChildren()) {
        for (unsigned int i = 0; i < children->count(); ++i) {
            if (auto* ch = static_cast<CCNode*>(children->objectAtIndex(i))) {
                disableInteractiveSubtree(ch);
            }
        }
    }
}

template <typename PopupT>
static void safeClosePopupDeferred(PopupT* pop) {
    if (!pop || pop->isClosing()) return;
    pop->markClosing();
    geode::WeakRef<PopupT> self(pop);
    pop->setVisible(false);
    disableInteractiveSubtree(pop);
    geode::Loader::get()->queueInMainThread([self]() {
        if (auto p = self.lock()) {
            p->onClose(nullptr);
        }
    });
}

template <typename PopupT>
static bool isPopupTypeOpen() {
    auto* scene = CCScene::get();
    if (!scene) return false;
    auto* children = scene->getChildren();
    if (!children) return false;
    for (unsigned int i = 0; i < children->count(); ++i) {
        if (auto* match = typeinfo_cast<PopupT*>(static_cast<CCNode*>(children->objectAtIndex(i)))) {
            if (!match->isClosing()) return true;
        }
    }
    return false;
}

class AxisInfoPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisInfoPopup* create(std::string const& title, std::string const& description) {
        if (isPopupTypeOpen<AxisInfoPopup>()) return nullptr;
        auto* ret = new AxisInfoPopup();
        if (ret && ret->initInfo(title, description)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        disableInteractiveSubtree(this);
        Popup::onClose(sender);
    }

protected:
    bool m_closing = false;
    bool m_closed = false;

    bool initInfo(std::string const& title, std::string const& description) {
        if (!Popup::init(320.0f, 166.0f)) return false;
        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        auto acc = getAccentColor();
        auroraPopupChrome(m_mainLayer, m_size, title, false,
                          [this]() { safeClosePopupDeferred(this); });

        // 74 tall instead of 86: the old card reached y = 130 in a 166 tall panel and
        // the close chip (y 118..148) sat on its top-right corner.
        if (auto* boxBg = aurora::box(292.0f, 74.0f, 12.0f, aurora::drawer(), 245,
                                      aurora::borderSubtle(), 225, 1.0f)) {
            boxBg->setAnchorPoint({0.0f, 0.0f});
            boxBg->setPosition({14.0f, 40.0f});
            m_mainLayer->addChild(boxBg, 2);
            if (auto* descLbl = aurora::labelWrapped(description, 0, 10.8f, aurora::text(), 264.0f)) {
                descLbl->setAnchorPoint({0.5f, 0.5f});
                descLbl->setPosition({146.0f, 37.0f});
                boxBg->addChild(descLbl, 2);
            }
        }

        auto* okMenu = CCMenu::create();
        okMenu->setContentSize({120.0f, 28.0f});
        if (auto* okSpr = aurora::box(100.0f, 27.0f, 13.5f,
                                      aurora::blend(aurora::card(), acc, 0.28f), 255,
                                      aurora::blend(aurora::card(), acc, 0.62f), 255, 1.0f)) {
            if (auto* okLbl = aurora::label("OK", 2, 12.0f, acc)) {
                okLbl->setAnchorPoint({0.5f, 0.5f});
                okLbl->setPosition({50.0f, 13.5f});
                okSpr->addChild(okLbl, 2);
            }
            geode::WeakRef<AxisInfoPopup> self(this);
            auto* okBtn = CCMenuItemExt::createSpriteExtra(okSpr, [self](auto) {
                if (auto p = self.lock()) safeClosePopupDeferred(p.data());
            });
            okMenu->addChildAtPosition(okBtn, Anchor::Center);
        }
        okMenu->setPosition({100.0f, 12.0f});
        m_mainLayer->addChild(okMenu, 2);

        return true;
    }
};

class AxisConfirmPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisConfirmPopup* create(
        std::string const& title,
        std::string const& message,
        std::string const& confirmText,
        std::function<void()> onConfirm
    ) {
        if (isPopupTypeOpen<AxisConfirmPopup>()) return nullptr;
        auto* ret = new AxisConfirmPopup();
        if (ret && ret->initConfirm(title, message, confirmText, std::move(onConfirm))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        disableInteractiveSubtree(this);
        Popup::onClose(sender);
    }

protected:
    bool m_closing = false;
    bool m_closed = false;

    bool initConfirm(
        std::string const& title,
        std::string const& message,
        std::string const& confirmText,
        std::function<void()> onConfirm
    ) {
        // A wide, short banner instead of a tall box with a floating X: the question
        // reads on one or two lines, and the two answers sit under it as a full pair of
        // equally sized buttons. Cancel is the only way out besides tapping outside, so
        // there is no third control competing with them.
        if (!Popup::init(372.0f, 138.0f)) return false;
        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        auroraPopupChrome(m_mainLayer, m_size, title, true, nullptr);

        if (auto* bar = aurora::box(3.0f, 34.0f, 1.5f, aurora::danger(), 255,
                                    aurora::danger(), 0, 0.0f)) {
            bar->setPosition({16.0f, 62.0f});
            m_mainLayer->addChild(bar, 1);
        }
        if (auto* msgLbl = aurora::labelWrapped(message, 0, 11.2f, aurora::text(), 300.0f)) {
            msgLbl->setAnchorPoint({0.0f, 0.5f});
            msgLbl->setPosition({28.0f, 62.0f});
            m_mainLayer->addChild(msgLbl, 2);
        }

        auto* btnMenu = CCMenu::create();
        btnMenu->setContentSize({340.0f, 32.0f});
        // Same explicit placement as the info dialog: a CCMenu ignores its anchor, so
        // Anchor::Bottom put the two buttons half a panel to the right.
        btnMenu->setPosition({16.0f, 16.0f});
        m_mainLayer->addChild(btnMenu, 2);

        geode::WeakRef<AxisConfirmPopup> self(this);
        auto* cancelSpr = aurora::box(164.0f, 32.0f, 16.0f, aurora::card(), 255,
                                      aurora::border(), 255, 1.0f);
        if (cancelSpr) {
            if (auto* cancelLbl = aurora::label("Cancel", 2, 12.2f, aurora::text())) {
                cancelLbl->setAnchorPoint({0.5f, 0.5f});
                cancelLbl->setPosition({82.0f, 16.0f});
                cancelSpr->addChild(cancelLbl, 2);
            }
        }
        auto* cancelBtn = CCMenuItemExt::createSpriteExtra(cancelSpr, [self](auto) {
            if (auto p = self.lock()) safeClosePopupDeferred(p.data());
        });
        // Explicit placement: a CCMenu ignores its anchor and addChildAtPosition
        // measures from a rect the menu does not really have, which is what put
        // "Cancel" half a panel to the left of the dialog.
        cancelBtn->setAnchorPoint({0.0f, 0.0f});
        cancelBtn->setPosition({0.0f, 0.0f});
        btnMenu->addChild(cancelBtn);

        auto* okSpr = aurora::box(164.0f, 32.0f, 16.0f,
                                  aurora::blend(aurora::card(), aurora::danger(), 0.26f), 255,
                                  aurora::blend(aurora::card(), aurora::danger(), 0.58f), 255, 1.0f);
        if (okSpr) {
            if (auto* okLbl = aurora::label(confirmText, 2, 12.2f, cocos2d::ccColor3B{255, 255, 255})) {
                okLbl->setAnchorPoint({0.5f, 0.5f});
                okLbl->setPosition({82.0f, 16.0f});
                okSpr->addChild(okLbl, 2);
            }
        }
        auto* okBtn = CCMenuItemExt::createSpriteExtra(okSpr, [self, onConfirm](auto) {
            auto p = self.lock();
            if (!p || p->isClosing()) return;
            p->markClosing();
            p->setVisible(false);
            disableInteractiveSubtree(p.data());
            auto cb = onConfirm;
            geode::Loader::get()->queueInMainThread([self, cb = std::move(cb)]() mutable {
                if (auto pp = self.lock()) {
                    pp->onClose(nullptr);
                }
                if (cb) {
                    geode::Loader::get()->queueInMainThread([cb = std::move(cb)]() mutable {
                        cb();
                    });
                }
            });
        });
        okBtn->setAnchorPoint({0.0f, 0.0f});
        okBtn->setPosition({176.0f, 0.0f});
        btnMenu->addChild(okBtn);

        return true;
    }
};

class AxisMacroPopup;
static AxisMacroPopup* s_activeMacroPopup = nullptr;

// ============================================================================
// AxisValueEditPopup: Tap any slider's numeric badge to type an exact value
// (Avoids accidental keyboard popups while scrolling the menu!)
// ============================================================================
class AxisValueEditPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisValueEditPopup* create(
        std::string const& title,
        float currentVal,
        float minVal,
        float maxVal,
        bool isInt,
        int decimals,
        std::function<void(float)> onApply
    ) {
        if (isPopupTypeOpen<AxisValueEditPopup>()) return nullptr;
        auto* ret = new AxisValueEditPopup();
        if (ret && ret->initValue(title, currentVal, minVal, maxVal, isInt, decimals, std::move(onApply))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        if (m_input) {
            m_input->unfocus();
            m_input->setCallback(nullptr);
            m_input->setEnterCallback(nullptr);
        }
        disableInteractiveSubtree(this);
        Popup::onClose(sender);
    }

protected:
    TextInput* m_input = nullptr;
    float m_min = 0.0f;
    float m_max = 1.0f;
    bool m_isInt = false;
    bool m_closing = false;
    bool m_closed = false;
    std::function<void(float)> m_onApply;

    bool initValue(
        std::string const& title,
        float currentVal,
        float minVal,
        float maxVal,
        bool isInt,
        int decimals,
        std::function<void(float)> onApply
    ) {
        if (!Popup::init(300.0f, 178.0f)) return false;
        m_min = minVal;
        m_max = maxVal;
        m_isInt = isInt;
        m_onApply = std::move(onApply);

        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        // Draw the whole sheet ourselves at (0,0) instead of using the relative
        // Anchor::Center helper: the old popup positioned its panel from the layer
        // centre, so the title and the value ended up outside their own background.
        if (auto* panel = aurora::box(m_size.width, m_size.height, 16.0f, aurora::bg(), 255,
                                      aurora::borderStrong(), 255, 1.0f)) {
            panel->setAnchorPoint({0.0f, 0.0f});
            panel->setPosition({0.0f, 0.0f});
            m_mainLayer->addChild(panel, 0);
        }

        if (auto* titleLbl = aurora::label(title, 3, 14.5f, aurora::text(), m_size.width - 36.0f)) {
            titleLbl->setAnchorPoint({0.0f, 0.5f});
            titleLbl->setPosition({18.0f, m_size.height - 24.0f});
            m_mainLayer->addChild(titleLbl, 2);
        }
        if (auto* hint = aurora::label(isInt ? "Whole number" : "Decimal value", 0, 10.0f,
                                       aurora::textDim(), m_size.width - 36.0f)) {
            hint->setAnchorPoint({0.0f, 0.5f});
            hint->setPosition({18.0f, m_size.height - 44.0f});
            m_mainLayer->addChild(hint, 2);
        }

        m_input = TextInput::create(220.0f, "Value");
        m_input->setCommonFilter(isInt ? CommonFilter::Int : CommonFilter::Float);
        m_input->setNumericMode(true);
        m_input->setString(isInt
            ? fmt::format("{}", static_cast<int>(std::lround(currentVal)))
            : fmt::format("{:.{}f}", currentVal, decimals));
        m_input->setAnchorPoint({0.5f, 0.5f});
        m_input->setPosition({m_size.width * 0.5f, 92.0f});
        m_mainLayer->addChild(m_input, 2);

        auto* closeMenu = CCMenu::create();
        closeMenu->setContentSize({34.0f, 34.0f});
        if (auto* closeChip = aurora::box(30.0f, 30.0f, 10.0f, aurora::card(), 255,
                                          aurora::border(), 255, 1.0f)) {
            closeChip->setAnchorPoint({0.5f, 0.5f});
            if (auto* x = makeIconSprite("axis_ic_x.png"_spr, 13.0f, aurora::textDim())) {
                x->setPosition({15.0f, 15.0f});
                closeChip->addChild(x, 2);
            }
            auto* closeBtn = CCMenuItemExt::createSpriteExtra(closeChip, [this](CCObject*) {
                safeClosePopupDeferred(this);
            });
            closeMenu->addChildAtPosition(closeBtn, Anchor::Center);
        }
        closeMenu->setPosition({m_size.width - 36.0f, m_size.height - 36.0f});
        m_mainLayer->addChild(closeMenu, 3);

        auto* okMenu = CCMenu::create();
        okMenu->setContentSize({160.0f, 34.0f});
        auto acc = getAccentColor();
        if (auto* okSpr = aurora::box(160.0f, 34.0f, 17.0f,
                                      aurora::blend(aurora::card(), acc, 0.28f), 255,
                                      aurora::blend(aurora::card(), acc, 0.62f), 255, 1.0f)) {
            if (auto* okLbl = aurora::label("Apply", 3, 12.5f, acc)) {
                okLbl->setAnchorPoint({0.5f, 0.5f});
                okLbl->setPosition({80.0f, 17.0f});
                okSpr->addChild(okLbl, 2);
            }
            geode::WeakRef<AxisValueEditPopup> self(this);
            auto* okBtn = CCMenuItemExt::createSpriteExtra(okSpr, [self](auto) {
                if (auto p = self.lock()) p->applyAndClose();
            });
            okMenu->addChildAtPosition(okBtn, Anchor::Center);
        }
        okMenu->setPosition({m_size.width * 0.5f, 32.0f});
        m_mainLayer->addChild(okMenu, 3);
        return true;
    }

    void applyAndClose() {
        if (m_closing) return;
        m_closing = true;
        geode::WeakRef<AxisValueEditPopup> self(this);
        std::string s;
        if (m_input) {
            s = m_input->getString();
            m_input->unfocus();
            m_input->setCallback(nullptr);
            m_input->setEnterCallback(nullptr);
        }
        auto cb = std::move(m_onApply);
        float minV = m_min;
        float maxV = m_max;
        bool isInt = m_isInt;
        this->setVisible(false);
        disableInteractiveSubtree(this);
        geode::Loader::get()->queueInMainThread([self, cb = std::move(cb), s = std::move(s), minV, maxV, isInt]() mutable {
            if (auto p = self.lock()) {
                p->onClose(nullptr);
            }
            if (!s.empty() && s != "-" && s != "." && cb) {
                try {
                    float val = std::clamp(std::stof(s), minV, maxV);
                    if (isInt) val = std::round(val);
                    geode::Loader::get()->queueInMainThread([cb = std::move(cb), val]() mutable {
                        cb(val);
                    });
                } catch (...) {}
            }
        });
    }
};

class AxisTextEditPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisTextEditPopup* create(
        std::string const& title,
        std::string const& initialText,
        std::string const& placeholder,
        std::function<void(std::string const&)> onApply
    ) {
        if (isPopupTypeOpen<AxisTextEditPopup>()) return nullptr;
        auto* ret = new AxisTextEditPopup();
        if (ret && ret->initText(title, initialText, placeholder, std::move(onApply))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        if (m_input) {
            m_input->unfocus();
            m_input->setCallback(nullptr);
            m_input->setEnterCallback(nullptr);
        }
        disableInteractiveSubtree(this);
        Popup::onClose(sender);
    }

protected:
    TextInput* m_input = nullptr;
    bool m_closing = false;
    bool m_closed = false;
    std::function<void(std::string const&)> m_onApply;

    bool initText(
        std::string const& title,
        std::string const& initialText,
        std::string const& placeholder,
        std::function<void(std::string const&)> onApply
    ) {
        if (!Popup::init(260.0f, 132.0f)) return false;
        m_onApply = std::move(onApply);
        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        auto acc = getAccentColor();
        auroraPopupChrome(m_mainLayer, m_size, title, false,
                          [this]() { safeClosePopupDeferred(this); });

        m_input = TextInput::create(205.0f, placeholder);
        m_input->setString(initialText);
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, {0.0f, 4.0f});

        auto* okMenu = CCMenu::create();
        okMenu->setContentSize({180.0f, 30.0f});
        auto* okSpr = aurora::box(108.0f, 28.0f, 14.0f,
                                  aurora::blend(aurora::card(), acc, 0.28f), 255,
                                  aurora::blend(aurora::card(), acc, 0.62f), 255, 1.0f);
        if (okSpr && (true)) {
            if (auto* ic = makeIconSprite("axis_ic_save.png"_spr, 12.0f, acc)) {
                ic->setPosition({22.0f, 14.0f});
                okSpr->addChild(ic, 2);
            }
            if (auto* okLbl = aurora::label("Apply", 2, 12.0f, acc)) {
                okLbl->setAnchorPoint({0.5f, 0.5f});
                okLbl->setPosition({57.0f, 14.0f});
                okSpr->addChild(okLbl, 2);
            }
        }

        geode::WeakRef<AxisTextEditPopup> self(this);
        auto* okBtn = CCMenuItemExt::createSpriteExtra(okSpr, [self](auto) {
            auto p = self.lock();
            if (!p || p->isClosing()) return;
            p->markClosing();
            std::string val;
            if (p->m_input) {
                val = p->m_input->getString();
                p->m_input->unfocus();
                p->m_input->setCallback(nullptr);
                p->m_input->setEnterCallback(nullptr);
            }
            auto cb = std::move(p->m_onApply);
            p->setVisible(false);
            disableInteractiveSubtree(p.data());
            geode::Loader::get()->queueInMainThread([self, cb = std::move(cb), val = std::move(val)]() mutable {
                if (auto pp = self.lock()) {
                    pp->onClose(nullptr);
                }
                if (cb) {
                    geode::Loader::get()->queueInMainThread([cb = std::move(cb), val = std::move(val)]() mutable {
                        cb(val);
                    });
                }
            });
        });
        okMenu->addChildAtPosition(okBtn, Anchor::Center);
        m_mainLayer->addChildAtPosition(okMenu, Anchor::Bottom, {0.0f, 20.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({m_size.width - 16.0f, m_size.height - 16.0f});
            m_closeBtn->setScale(0.65f);
        }
        return true;
    }
};

class AxisPositionPickerPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisPositionPickerPopup* create(
        std::string const& labelTitle,
        std::string const& posKey,
        std::function<void(int)> onPicked = nullptr
    ) {
        if (isPopupTypeOpen<AxisPositionPickerPopup>()) return nullptr;
        auto* ret = new AxisPositionPickerPopup();
        if (ret && ret->initPicker(labelTitle, posKey, std::move(onPicked))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        disableInteractiveSubtree(this);
        Popup::onClose(sender);
    }

protected:
    bool m_closing = false;
    bool m_closed = false;

    bool initPicker(
        std::string const& labelTitle,
        std::string const& posKey,
        std::function<void(int)> onPicked
    ) {
        if (!Popup::init(212.0f, 174.0f)) return false;
        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        auroraPopupChrome(m_mainLayer, m_size, fmt::format("{} Position", labelTitle), false,
                          [this]() { safeClosePopupDeferred(this); });

        static constexpr std::array<char const*, 9> kFullNames = {
            "Top-Left", "Top-Right", "Bottom-Left", "Bottom-Right",
            "Top-Center", "Bottom-Center", "Center-Left", "Center-Right", "Center"
        };
        static constexpr std::array<int, 9> kGridPos = {
            0, 4, 1,
            6, 8, 7,
            2, 5, 3
        };
        static constexpr std::array<char const*, 9> kShort = {
            "TL", "TC", "TR",
            "CL", "C",  "CR",
            "BL", "BC", "BR"
        };

        int curPos = std::clamp(Config::get().getInt(posKey, 0), 0, 8);
        if (auto* subLbl = aurora::label(kFullNames[curPos], 1, 10.2f, aurora::textDim(),
                                         m_size.width - 60.0f)) {
            subLbl->setAnchorPoint({0.5f, 0.5f});
            m_mainLayer->addChildAtPosition(subLbl, Anchor::Top, {0.0f, -33.0f});
        }

        auto* menu = CCMenu::create();
        menu->setContentSize({180.0f, 118.0f});
        m_mainLayer->addChildAtPosition(menu, Anchor::Bottom, {0.0f, 68.0f});

        auto acc = getAccentColor();
        constexpr float cellW = 54.0f;
        constexpr float cellH = 33.0f;
        constexpr float gap = 5.0f;

        geode::WeakRef<AxisPositionPickerPopup> self(this);
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                int cell = r * 3 + c;
                int targetPos = kGridPos[cell];
                bool active = (targetPos == curPos);

                // Aurora chips, like every other control in the menu: the GD
                // NineSlice + bigFont cells were the last square, off-theme buttons
                // left in an options popup (this picker is opened from the position
                // rows). Pill radius = half the cell height.
                auto* spr = aurora::box(cellW, cellH, cellH * 0.5f,
                                        active ? acc : aurora::card(), 255,
                                        active ? acc : aurora::borderSubtle(), 255, 1.0f);
                if (!spr) continue;
                if (auto* cLbl = aurora::label(kShort[cell], 2, 10.0f,
                                              active ? aurora::bg() : aurora::text(),
                                              cellW - 10.0f)) {
                    cLbl->setAnchorPoint({0.5f, 0.5f});
                    cLbl->setPosition({cellW * 0.5f, cellH * 0.5f});
                    spr->addChild(cLbl, 2);
                }

                auto* btn = CCMenuItemExt::createSpriteExtra(spr, [self, posKey, targetPos, onPicked](auto) {
                    auto p = self.lock();
                    if (!p || p->isClosing()) return;
                    Config::get().setInt(posKey, targetPos);
                    Config::get().markDirty();
                    auto cb = onPicked;
                    safeClosePopupDeferred(p.data());
                    if (cb) {
                        geode::Loader::get()->queueInMainThread([cb = std::move(cb), targetPos]() {
                            cb(targetPos);
                        });
                    }
                });
                btn->m_scaleMultiplier = 0.94f;
                float cx = 90.0f + (c - 1) * (cellW + gap);
                float cy = 59.0f + (1 - r) * (cellH + gap);
                btn->setPosition({cx, cy});
                menu->addChild(btn);
            }
        }
        return true;
    }
};

// ============================================================================
// AxisTouchSlider: Smooth, thumb-friendly Mauve slider (never steals scroll!)
// ============================================================================
class AxisTouchSlider : public cocos2d::CCLayer {
public:
    static AxisTouchSlider* create(
        float width,
        float minVal,
        float maxVal,
        float initialVal,
        std::function<void(float)> onSlide,
        std::function<void(float)> onEnd = nullptr
    ) {
        auto* ret = new AxisTouchSlider();
        if (ret && ret->initSlider(width, minVal, maxVal, initialVal, std::move(onSlide), std::move(onEnd))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void setRangedValue(float val) {
        m_t = model::sliderFraction(val, m_min, m_max);
        updateVisuals();
    }

    float getRangedValue() const {
        return model::sliderValueAt(m_t, m_min, m_max);
    }

protected:
    float m_width = 160.0f;
    float m_min = 0.0f;
    float m_max = 1.0f;
    float m_t = 0.0f;
    cocos2d::CCNode* m_track = nullptr;
    cocos2d::CCDrawNode* m_fill = nullptr;
    cocos2d::CCNode* m_thumb = nullptr;
    bool m_dragging = false;
    model::SliderDragLock m_scrollLock;
    std::function<void(float)> m_onSlide;
    std::function<void(float)> m_onEnd;

    bool initSlider(
        float width,
        float minVal,
        float maxVal,
        float initialVal,
        std::function<void(float)> onSlide,
        std::function<void(float)> onEnd
    ) {
        if (!CCLayer::init()) return false;
        m_width = std::max(60.0f, width);
        m_min = minVal;
        m_max = maxVal;
        m_onSlide = std::move(onSlide);
        m_onEnd = std::move(onEnd);

        this->ignoreAnchorPointForPosition(false);
        this->setContentSize({m_width, 22.0f});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-129);

        // Aurora slider: 6 unit capsule track, accent fill, 18 unit thumb with an
        // accent ring. The GD thumb sprite and the square02b NineSlice track made the
        // popup sliders look like a different mod from the shell's own sliders.
        auto acc = getAccentColor();
        // Drawn through the same pill path as the fill: the rounded-box helper put a
        // slightly squarer cap on the left end than the accent bar it sits under, which
        // read as "the start of the slider is cut".
        auto* trackDraw = cocos2d::CCDrawNode::create();
        m_track = trackDraw;
        if (trackDraw) {
            trackDraw->setAnchorPoint({0.0f, 0.0f});
            trackDraw->setContentSize({m_width - 12.0f, 6.0f});
            trackDraw->setPosition({6.0f, 8.0f});
            this->addChild(trackDraw, 1);
            redrawPill(trackDraw, m_width - 12.0f, 6.0f, aurora::borderSubtle());
        }
        m_fill = cocos2d::CCDrawNode::create();
        if (m_fill) {
            m_fill->setAnchorPoint({0.0f, 0.0f});
            m_fill->setContentSize({m_width - 12.0f, 6.0f});
            m_fill->setPosition({6.0f, 8.0f});
            this->addChild(m_fill, 2);
            redrawPill(m_fill, (m_width - 12.0f), 6.0f, acc);
        }
        m_thumb = cocos2d::CCNode::create();
        if (m_thumb) {
            m_thumb->setAnchorPoint({0.5f, 0.5f});
            m_thumb->setContentSize({18.0f, 18.0f});
            if (auto* ring = aurora::circle(18.0f, acc)) {
                m_thumb->addChild(ring, 0);
            }
            if (auto* core = aurora::circle(12.0f, {255, 255, 255})) {
                core->setPosition({3.0f, 3.0f});
                m_thumb->addChild(core, 1);
            }
            this->addChild(m_thumb, 3);
        }

        setRangedValue(initialVal);
        return true;
    }

    void updateVisuals() {
        float usable = std::max(1.0f, m_width - 12.0f);
        float x = 6.0f + usable * m_t;
        if (m_fill) {
            // Redrawn, not scaled: scaling squashed the trailing cap into a square
            // edge. Clearing and rebuilding one polygon per drag step is cheap and
            // keeps both ends round at every value.
            float fillW = model::sliderFillWidth(usable, m_t);
            redrawPill(m_fill, fillW, 6.0f, getAccentColor());
            m_fill->setVisible(model::sliderFillVisible(fillW));
        }
        if (m_thumb) {
            m_thumb->setPosition({x, 11.0f});
        }
    }

    void updateFromTouch(CCTouch* touch) {
        if (!touch || !this->isTouchEnabled()) return;
        CCPoint local = this->convertToNodeSpace(touch->getLocation());
        float usable = std::max(1.0f, m_width - 12.0f);
        m_t = model::sliderFraction(local.x - 6.0f, 0.0f, usable);
        updateVisuals();
        if (m_onSlide) m_onSlide(getRangedValue());
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!touch || !this->isVisible() || !this->isTouchEnabled()) return false;
        // Walk ancestors to make sure parent scroll/popup is visible
        for (CCNode* p = this->getParent(); p; p = p->getParent()) {
            if (!p->isVisible()) return false;
        }
        CCPoint local = this->convertToNodeSpace(touch->getLocation());
        if (local.x < -8.0f || local.x > m_width + 8.0f || local.y < -6.0f || local.y > 28.0f) {
            return false;
        }
        // Only the drawn 18 unit knob starts a drag. The track is inert, so tapping
        // the line scrolls the page instead of jumping the value.
        float usable = std::max(1.0f, m_width - 12.0f);
        float thumbX = 6.0f + usable * m_t;
        constexpr float kThumbHitR = 16.0f;
        float tdx = local.x - thumbX;
        float tdy = local.y - 11.0f;
        if (tdx * tdx + tdy * tdy > kThumbHitR * kThumbHitR) return false;
        m_dragging = true;
        if (m_scrollLock.begin()) setAncestorScrollsEnabled(this, false);
        if (m_thumb) {
            m_thumb->stopAllActions();
            m_thumb->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCScaleTo::create(0.14f * aurora::animMult(), 1.18f)));
        }
        updateFromTouch(touch);
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (!m_dragging || !this->isTouchEnabled()) return;
        updateFromTouch(touch);
    }

    void ccTouchEnded(CCTouch* touch, CCEvent*) override {
        if (!m_dragging) return;
        m_dragging = false;
        if (m_scrollLock.release()) setAncestorScrollsEnabled(this, true);
        if (m_thumb) {
            m_thumb->stopAllActions();
            m_thumb->runAction(cocos2d::CCEaseBackOut::create(
                cocos2d::CCScaleTo::create(0.18f * aurora::animMult(), 1.0f)));
        }
        if (!this->isTouchEnabled()) return;
        updateFromTouch(touch);
        if (m_onEnd) m_onEnd(getRangedValue());
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* ev) override {
        ccTouchEnded(touch, ev);
        // A cancel can arrive without a started drag (the old scroll layer or a popup
        // eating the event); the lock is released anyway, so the page can never be
        // left unscrollable.
        if (m_scrollLock.release()) setAncestorScrollsEnabled(this, true);
    }

    void onExit() override {
        if (m_scrollLock.release()) setAncestorScrollsEnabled(this, true);
        CCLayer::onExit();
    }
};

// ============================================================================
// MobileContentBuilder: QOLMod 2-Column Grid + Full-Row Tap + Touch Sliders
// ============================================================================
class AxisMobileOptionsPopup;
static void refreshLabelsListBadges();
using OptionsBuilderFn = std::function<void(class MobileContentBuilder&)>;
static void openOptionsSubMenu(std::string const& hackKey, std::string const& title,
                               OptionsBuilderFn builder);

class MobileContentBuilder {
public:
    MobileContentBuilder(CCNode* contentLayer, float width, ScrollLayer* scroll = nullptr)
        : m_parent(contentLayer), m_width(std::max(160.0f, width)), m_scroll(scroll) {}

    ~MobileContentBuilder() {
        // Rows added by a builder that never called finalize() (an early return in a
        // hack builder) still get a real position instead of piling up at y = 0.
        // After finalize() the positions must be left alone: laying them out again
        // would cancel the entrance offsets the rows are about to animate from.
        if (!m_finalized) layoutRows();
    }

    void finalize() {
        m_finalized = true;
        layoutRows();
        // One press feel for the whole menu. CCMenuItemSpriteExtra defaults to a 1.1
        // multiplier (the button grows on press) while the shell's own buttons shrink,
        // so the same control read differently in the popup and in the shell. Every
        // item is normalised to the shell's 0.94 factor here, once, instead of at 40
        // call sites.
        normalizePressFeedback(m_parent);
        animateEntrance();
    }

    // Every value this menu can edit, paired with the value it had when the builder
    // first showed it. Cancel replays these restores; Save keeps the live config. The
    // first snapshot of a key wins, so re-entering a sub-menu never overwrites the
    // value Cancel has to go back to.
    struct Snapshot {
        std::string key;
        std::function<void()> restore;
    };
    std::vector<Snapshot> const& snapshots() const { return m_snapshots; }

    // Record a bool in the Cancel snapshot without drawing a toggle for it. Used by
    // rows that no longer expose an on/off switch but still change that bool.
    void snapshotBool(std::string const& key) {
        watchBool(key, Config::get().getBool(key, true));
    }

    static void normalizePressFeedback(cocos2d::CCNode* node) {
        if (!node) return;
        if (auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(node)) {
            item->m_scaleMultiplier = 0.94f;
        }
        if (auto* kids = node->getChildren()) {
            for (unsigned int i = 0; i < kids->count(); ++i) {
                normalizePressFeedback(static_cast<cocos2d::CCNode*>(kids->objectAtIndex(i)));
            }
        }
    }

    void addHeader(std::string const& title) {
        auto* row = cocos2d::CCNode::create();
        row->setContentSize({m_width, kHeaderH});

        if (auto* cap = aurora::label(title, 3, 11.0f, aurora::textMuted(), m_width - 16.0f)) {
            cap->setAnchorPoint({0.0f, 0.5f});
            row->addChildAtPosition(cap, Anchor::Left, {4.0f, 0.0f});
        }

        if (auto* line = CCLayerColor::create(
                {aurora::border().r, aurora::border().g, aurora::border().b, 210}, m_width - 8.0f, 1.0f)) {
            line->setPosition({4.0f, 1.0f});
            row->addChild(line);
        }

        attachRow(row, kHeaderH);
    }

    void addNote(std::string const& text) {
        auto* row = cocos2d::CCNode::create();
        row->setContentSize({m_width, 30.0f});
        if (auto* note = aurora::labelWrapped(text, 0, 10.8f, aurora::textDim(), m_width - 16.0f)) {
            note->setAnchorPoint({0.0f, 0.5f});
            note->setPosition({6.0f, 15.0f});
            row->addChild(note, 2);
        }
        attachRow(row, 30.0f);
    }

    // ------------------------------------------------------------------
    // One control per row, full width. The old 2-column cards put the label,
    // the info glyph, the star, the gear and the switch inside ~190 units,
    // which is why the menus read as crowded and taps landed on the wrong
    // control. A toggle row is now 42 tall and only its switch toggles.
    // ------------------------------------------------------------------
    void addToggle(
        std::string const& label,
        std::string const& key,
        OptionsBuilderFn optionsFn = nullptr,
        std::function<void(bool)> onChanged = nullptr
    ) {
        bool curVal = Config::get().getBool(key, false);
        watchBool(key, curVal);

        // The switch is drawn on a plain row surface, exactly like the page rows and
        // the favourites list; the menu only carries the hit boxes on top. A switch
        // added straight to the row's CCMenu came up empty on device.
        auto* surface = cocos2d::CCNode::create();
        if (!surface) return;
        surface->setAnchorPoint({0.0f, 0.0f});
        surface->setContentSize({m_width, kToggleRowH});
        addRowBackgrounds(surface, m_width, kToggleRowH, curVal);

        auto* menu = makeRowMenu(kToggleRowH);
        if (!menu) return;
        menu->ignoreAnchorPointForPosition(false);
        menu->setPosition({0.0f, 0.0f});
        surface->addChild(menu, 4);

        // Right side, from the edge inwards: the classic animated switch, settings
        // gear, favourite. The name is not a toggle target: only the switch flips it.
        auto const swRect = model::popup::rowSwitch(m_width, kToggleRowH);
        auto const swHitRect = model::popup::rowSwitchHit(m_width, kToggleRowH);
        float const swX = swRect.x;
        float const swY = swRect.y;
        float gearX = swX - 34.0f;
        float starX = gearX - 30.0f;

        auto* toggle = aurora::Switch::create();
        if (toggle) {
            toggle->setScale(model::popup::kSwitchScale);
            toggle->setPosition({swX, swY});
            toggle->setOn(curVal, false);
            surface->addChild(toggle, 3);
        }

        // Registered cheats get the red pill in every state; the name itself stays
        // in the normal text colour (the old red-name rule only fired when the hack
        // was already on).
        // The red CHEAT pill follows the name instead of leading it: the eye reads
        // "Noclip CHEAT", not a badge that eats the left margin of every row.
        bool isCheat = Config::get().isRegisteredCheatKey(key);
        float labelX = 14.0f;
        // Stops 14 units short of the star's centre so a long name never runs under
        // the star's 28-unit chip (the ink of its 16.5 unit glyph starts at -8).
        float labelW = std::max(40.0f, starX - 14.0f - labelX - (isCheat ? 56.0f : 0.0f));
        float labelRendered = 0.0f;
        if (auto* nameLbl = aurora::label(label, 2, 12.8f, aurora::text(), labelW)) {
            nameLbl->setAnchorPoint({0.0f, 0.5f});
            nameLbl->setPosition({labelX, kToggleRowH * 0.5f});
            surface->addChild(nameLbl, 2);
            labelRendered = nameLbl->getContentSize().width * nameLbl->getScaleX();
        }
        if (isCheat) {
            if (auto* tag = aurora::cheatBadge()) {
                float tagW = tag->getContentSize().width * tag->getScaleX();
                tag->setAnchorPoint({0.0f, 0.5f});
                tag->setPosition({std::min(labelX + labelRendered + 6.0f, starX - 14.0f - tagW),
                                  kToggleRowH * 0.5f});
                surface->addChild(tag, 3);
            }
        }

        // Only the switch toggles: the label/info/star/gear are not a toggle target.
        auto* swHit = CCNode::create();
        swHit->setContentSize({swHitRect.w, swHitRect.h});
        geode::WeakRef<aurora::Switch> weakToggle(toggle);
        geode::WeakRef<cocos2d::CCNode> weakSurface(surface);
        auto* swBtn = CCMenuItemExt::createSpriteExtra(swHit, [key, weakSurface, weakToggle, onChanged](CCObject*) {
            bool newVal = !Config::get().getBool(key, false);
            // Same mutator as the shell rows: Auto Safe Mode warns exactly once per
            // cheat streak no matter which surface enabled the hack.
            applyHackToggle(key, newVal);
            if (auto host = weakSurface.lock()) setRowActive(host, newVal);
            if (auto sw = weakToggle.lock()) sw->setOn(newVal, true);
            if (onChanged) onChanged(newVal);
        });
        swBtn->m_scaleMultiplier = 1.0f;
        swBtn->setAnchorPoint({0.0f, 0.0f});
        swBtn->setPosition({swHitRect.x, swHitRect.y});
        menu->addChild(swBtn, 6);

        addFavouriteButton(menu, key, label, starX - 4.0f);

        if (optionsFn) {
            addGearButton(menu, gearX, [label, optionsFn](CCObject*) {
                openOptionsSubMenu("", label, optionsFn);
            });
        }

        attachRow(surface, kToggleRowH);
    }

    // Full-width row toggle + colour swatch.
    void addToggleWithColor(
        std::string const& label,
        std::string const& toggleKey,
        std::string const& colorKey,
        std::function<void()> onChanged = nullptr
    ) {
        bool curVal = Config::get().getBool(toggleKey, false);
        watchBool(toggleKey, curVal);
        auto curColor = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
        watchColor(colorKey, curColor);

        // Same row split as the plain toggle: decorations and the switch on a plain
        // surface, the hit boxes on the menu above it.
        auto* surface = cocos2d::CCNode::create();
        if (!surface) return;
        surface->setAnchorPoint({0.0f, 0.0f});
        surface->setContentSize({m_width, kToggleRowH});
        addRowBackgrounds(surface, m_width, kToggleRowH, curVal);

        auto* menu = makeRowMenu(kToggleRowH);
        if (!menu) return;
        menu->ignoreAnchorPointForPosition(false);
        menu->setPosition({0.0f, 0.0f});
        surface->addChild(menu, 4);

        auto const swRect = model::popup::rowSwitch(m_width, kToggleRowH);
        auto const swHitRect = model::popup::rowSwitchHit(m_width, kToggleRowH);
        float const swX = swRect.x;
        float const swY = swRect.y;

        auto* toggle = aurora::Switch::create();
        if (toggle) {
            toggle->setScale(model::popup::kSwitchScale);
            toggle->setPosition({swX, swY});
            toggle->setOn(curVal, false);
            surface->addChild(toggle, 3);
        }

        auto* swatch = makeColorChip(to3B(curColor));
        geode::WeakRef<cocos2d::CCNode> weakSwatch(swatch);
        float colX = swX - 34.0f;
        if (swatch) {
            auto* colBtn = CCMenuItemExt::createSpriteExtra(swatch, [colorKey, weakSwatch, onChanged](auto) {
                auto c = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
                auto* picker = ColorPickPopup::create(to4B(c));
                picker->setCallback([colorKey, weakSwatch, onChanged](cocos2d::ccColor4B const& chosen) {
                    Config::get().setColor(colorKey, {
                        chosen.r / 255.0f, chosen.g / 255.0f, chosen.b / 255.0f, chosen.a / 255.0f
                    });
                    Config::get().markDirty();
                    if (auto sw = weakSwatch.lock()) paintColorChip(sw.data(), {chosen.r, chosen.g, chosen.b});
                    if (onChanged) onChanged();
                });
                picker->show();
            });
            colBtn->setAnchorPoint({0.5f, 0.5f});
            menu->addChildAtPosition(colBtn, Anchor::Left, {colX, 0.0f});
        }

        if (auto* nameLbl = aurora::label(label, 2, 12.8f, aurora::text(), colX - 44.0f)) {
            nameLbl->setAnchorPoint({0.0f, 0.5f});
            nameLbl->setPosition({14.0f, kToggleRowH * 0.5f});
            surface->addChild(nameLbl, 2);
        }

        // Switch-only hit area, same rule as the plain toggle rows.
        auto* swHit = CCNode::create();
        swHit->setContentSize({swHitRect.w, swHitRect.h});
        geode::WeakRef<aurora::Switch> weakToggle(toggle);
        geode::WeakRef<cocos2d::CCNode> weakSurface(surface);
        auto* swBtn = CCMenuItemExt::createSpriteExtra(swHit, [toggleKey, weakSurface, weakToggle, onChanged](CCObject*) {
            bool newVal = !Config::get().getBool(toggleKey, false);
            applyHackToggle(toggleKey, newVal);
            if (auto host = weakSurface.lock()) setRowActive(host, newVal);
            if (auto sw = weakToggle.lock()) sw->setOn(newVal, true);
            if (onChanged) onChanged();
        });
        swBtn->m_scaleMultiplier = 1.0f;
        swBtn->setAnchorPoint({0.0f, 0.0f});
        swBtn->setPosition({swHitRect.x, swHitRect.y});
        menu->addChild(swBtn, 6);

        attachRow(surface, kToggleRowH);
    }

    void addColor(
        std::string const& label,
        std::string const& colorKey,
        std::function<void()> onChanged = nullptr
    ) {
        auto* menu = makeRowMenu(kRowH);
        if (!menu) return;
        auto curColor = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
        watchColor(colorKey, curColor);
        addRowBackgrounds(menu, m_width, kRowH, false);

        if (auto* nameLbl = aurora::label(label, 1, 12.2f, aurora::text(), m_width - 90.0f)) {
            nameLbl->setAnchorPoint({0.0f, 0.5f});
            menu->addChildAtPosition(nameLbl, Anchor::Left, {14.0f, 0.0f});
        }

        auto* swatch = makeColorChip(to3B(curColor));
        geode::WeakRef<cocos2d::CCNode> weakSwatch(swatch);
        if (swatch) {
            auto* colBtn = CCMenuItemExt::createSpriteExtra(swatch, [colorKey, weakSwatch, onChanged](auto) {
                auto c = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
                auto* picker = ColorPickPopup::create(to4B(c));
                picker->setCallback([colorKey, weakSwatch, onChanged](cocos2d::ccColor4B const& chosen) {
                    Config::get().setColor(colorKey, {
                        chosen.r / 255.0f, chosen.g / 255.0f, chosen.b / 255.0f, chosen.a / 255.0f
                    });
                    Config::get().markDirty();
                    if (auto sw = weakSwatch.lock()) paintColorChip(sw.data(), {chosen.r, chosen.g, chosen.b});
                    if (onChanged) onChanged();
                });
                picker->show();
            });
            colBtn->setAnchorPoint({0.5f, 0.5f});
            menu->addChildAtPosition(colBtn, Anchor::Left, {m_width - 26.0f, 0.0f});
        }

        attachRow(menu, kRowH);
    }

    // Draggable slider + value pill. Tapping the pill opens the numeric keyboard.
    void addFloatSlider(
        std::string const& label,
        std::string const& key,
        float minVal,
        float maxVal,
        int decimals = 2,
        std::string const& suffix = "",
        std::function<void(float)> onChanged = nullptr
    ) {
        auto* container = CCNode::create();
        container->setContentSize({m_width, kSliderRowH});
        // Slider cards are soft rounded rects, not the full pill the toggle rows use:
        // a 58-unit pill curves across its whole lower half, so the track (drawn near
        // the bottom) left the card at both ends and the Auto Kill sheet read as
        // broken. 14 units keeps every slider inside the outline.
        if (auto* rowBg = aurora::box(m_width, kSliderRowH, 14.0f, aurora::drawer(), 240,
                                      aurora::border(), 235, 1.0f)) {
            rowBg->setAnchorPoint({0.0f, 0.0f});
            rowBg->setPosition({0.0f, 0.0f});
            container->addChild(rowBg, 0);
        }

        if (auto* nameLbl = aurora::label(label, 1, 12.2f, aurora::textDim(), m_width - 130.0f)) {
            nameLbl->setAnchorPoint({0.0f, 0.5f});
            // Absolute top-line placement. addChildAtPosition(Anchor::Left, y) adds
            // the offset to the row centre, so the old (rowH/2 + 9) pushed the label
            // above the row and onto the section header.
            nameLbl->setPosition({14.0f, kSliderRowH - 12.0f});
            container->addChild(nameLbl, 2);
        }

        float storedVal = Config::get().getFloat(key, minVal);
        watchFloat(key, storedVal);
        float initVal = std::clamp(storedVal, minVal, maxVal);
        auto fmtVal = [decimals, suffix](float v) {
            return fmt::format("{:.{}f}{}", v, decimals, suffix);
        };

        auto* valBadgeBg = aurora::box(74.0f, 22.0f, 11.0f,
            aurora::blend(aurora::card(), getAccentColor(), 0.22f), 255,
            aurora::blend(aurora::card(), getAccentColor(), 0.50f), 255, 1.0f);
        auto* valLbl = aurora::label(fmtVal(initVal), 5, 10.6f, getAccentColor(), 68.0f);
        if (valBadgeBg && valLbl) {
            valLbl->setAnchorPoint({0.5f, 0.5f});
            valLbl->setPosition({37.0f, 11.0f});
            valBadgeBg->addChild(valLbl, 2);
        }

        geode::WeakRef<CCLabelBMFont> weakLbl(valLbl);
        AxisTouchSlider* slider = AxisTouchSlider::create(
            m_width - 28.0f, minVal, maxVal, initVal,
            [key, decimals, suffix, weakLbl, onChanged, fmtVal](float val) {
                Config::get().setFloat(key, val);
                Config::get().syncFastCache();
                if (auto l = weakLbl.lock()) {
                    l->setString(fmtVal(val).c_str());
                }
                if (onChanged) onChanged(val);
            },
            [key](float val) {
                Config::get().setFloat(key, val);
                Config::get().markDirty();
            }
        );
        if (slider) {
            slider->setPosition({14.0f, 9.0f});
            container->addChild(slider, 3);
        }

        auto* badgeMenu = CCMenu::create();
        badgeMenu->setAnchorPoint({0.0f, 0.0f});
        badgeMenu->setContentSize({74.0f, 22.0f});
        geode::WeakRef<AxisTouchSlider> weakSlider(slider);
        if (valBadgeBg) {
            auto* valBtn = CCMenuItemExt::createSpriteExtra(valBadgeBg, [label, key, minVal, maxVal, decimals, fmtVal, weakLbl, weakSlider, onChanged](auto) {
                float cur = Config::get().getFloat(key, minVal);
                auto* pop = AxisValueEditPopup::create(label, cur, minVal, maxVal, false, decimals,
                    [key, fmtVal, weakLbl, weakSlider, onChanged](float v) {
                        Config::get().setFloat(key, v);
                        Config::get().markDirty();
                        if (auto l = weakLbl.lock()) {
                            l->setString(fmtVal(v).c_str());
                        }
                        if (auto s = weakSlider.lock()) s->setRangedValue(v);
                        if (onChanged) onChanged(v);
                    });
                if (pop) pop->show();
            });
            valBtn->setAnchorPoint({0.0f, 0.0f});
            valBtn->setPosition({0.0f, 0.0f});
            badgeMenu->addChild(valBtn);
        }
        badgeMenu->setPosition({m_width - 14.0f - 74.0f, kSliderRowH - 24.0f});
        container->addChild(badgeMenu, 2);

        attachRow(container, kSliderRowH);
    }

    void addIntSlider(
        std::string const& label,
        std::string const& key,
        int minVal,
        int maxVal,
        std::string const& suffix = "",
        std::function<void(int)> onChanged = nullptr
    ) {
        auto* container = CCNode::create();
        container->setContentSize({m_width, kSliderRowH});
        // Slider cards are soft rounded rects, not the full pill the toggle rows use:
        // a 58-unit pill curves across its whole lower half, so the track (drawn near
        // the bottom) left the card at both ends and the Auto Kill sheet read as
        // broken. 14 units keeps every slider inside the outline.
        if (auto* rowBg = aurora::box(m_width, kSliderRowH, 14.0f, aurora::drawer(), 240,
                                      aurora::border(), 235, 1.0f)) {
            rowBg->setAnchorPoint({0.0f, 0.0f});
            rowBg->setPosition({0.0f, 0.0f});
            container->addChild(rowBg, 0);
        }

        if (auto* nameLbl = aurora::label(label, 1, 12.2f, aurora::textDim(), m_width - 130.0f)) {
            nameLbl->setAnchorPoint({0.0f, 0.5f});
            // Absolute top-line placement. addChildAtPosition(Anchor::Left, y) adds
            // the offset to the row centre, so the old (rowH/2 + 9) pushed the label
            // above the row and onto the section header.
            nameLbl->setPosition({14.0f, kSliderRowH - 12.0f});
            container->addChild(nameLbl, 2);
        }

        int storedVal = Config::get().getInt(key, minVal);
        watchInt(key, storedVal);
        int initVal = std::clamp(storedVal, minVal, maxVal);
        auto fmtVal = [suffix](int v) {
            return fmt::format("{}{}", v, suffix);
        };

        auto* valBadgeBg = aurora::box(74.0f, 22.0f, 11.0f,
            aurora::blend(aurora::card(), getAccentColor(), 0.22f), 255,
            aurora::blend(aurora::card(), getAccentColor(), 0.50f), 255, 1.0f);
        auto* valLbl = aurora::label(fmtVal(initVal), 5, 10.6f, getAccentColor(), 68.0f);
        if (valBadgeBg && valLbl) {
            valLbl->setAnchorPoint({0.5f, 0.5f});
            valLbl->setPosition({37.0f, 11.0f});
            valBadgeBg->addChild(valLbl, 2);
        }

        geode::WeakRef<CCLabelBMFont> weakLbl(valLbl);
        AxisTouchSlider* slider = AxisTouchSlider::create(
            m_width - 28.0f, static_cast<float>(minVal), static_cast<float>(maxVal), static_cast<float>(initVal),
            [key, minVal, maxVal, weakLbl, onChanged, fmtVal](float val) {
                int iv = std::clamp(static_cast<int>(std::lround(val)), minVal, maxVal);
                Config::get().setInt(key, iv);
                Config::get().syncFastCache();
                if (auto l = weakLbl.lock()) {
                    l->setString(fmtVal(iv).c_str());
                }
                if (onChanged) onChanged(iv);
            },
            [key, minVal, maxVal](float val) {
                int iv = std::clamp(static_cast<int>(std::lround(val)), minVal, maxVal);
                Config::get().setInt(key, iv);
                Config::get().markDirty();
            }
        );
        if (slider) {
            slider->setPosition({14.0f, 9.0f});
            container->addChild(slider, 3);
        }

        auto* badgeMenu = CCMenu::create();
        badgeMenu->setAnchorPoint({0.0f, 0.0f});
        badgeMenu->setContentSize({74.0f, 22.0f});
        geode::WeakRef<AxisTouchSlider> weakSlider(slider);
        if (valBadgeBg) {
            auto* valBtn = CCMenuItemExt::createSpriteExtra(valBadgeBg, [label, key, minVal, maxVal, fmtVal, weakLbl, weakSlider, onChanged](auto) {
                int cur = Config::get().getInt(key, minVal);
                auto* pop = AxisValueEditPopup::create(label, static_cast<float>(cur),
                    static_cast<float>(minVal), static_cast<float>(maxVal), true, 0,
                    [key, minVal, maxVal, fmtVal, weakLbl, weakSlider, onChanged](float v) {
                        int iv = std::clamp(static_cast<int>(std::lround(v)), minVal, maxVal);
                        Config::get().setInt(key, iv);
                        Config::get().markDirty();
                        if (auto l = weakLbl.lock()) {
                            l->setString(fmtVal(iv).c_str());
                        }
                        if (auto s = weakSlider.lock()) s->setRangedValue(static_cast<float>(iv));
                        if (onChanged) onChanged(iv);
                    });
                if (pop) pop->show();
            });
            valBtn->setAnchorPoint({0.0f, 0.0f});
            valBtn->setPosition({0.0f, 0.0f});
            badgeMenu->addChild(valBtn);
        }
        badgeMenu->setPosition({m_width - 14.0f - 74.0f, kSliderRowH - 24.0f});
        container->addChild(badgeMenu, 2);

        attachRow(container, kSliderRowH);
    }

    void addCycle(
        std::string const& label,
        std::string const& key,
        std::vector<std::string> options,
        std::function<void(int)> onChanged = nullptr
    ) {
        if (options.empty()) return;
        auto* menu = makeRowMenu(kRowH);
        if (!menu) return;
        addRowBackgrounds(menu, m_width, kRowH, false);

        if (auto* nameLbl = aurora::label(label, 1, 12.2f, aurora::text(), m_width - 170.0f)) {
            nameLbl->setAnchorPoint({0.0f, 0.5f});
            menu->addChildAtPosition(nameLbl, Anchor::Left, {14.0f, 0.0f});
        }

        int storedCur = Config::get().getInt(key, 0);
        watchInt(key, storedCur);
        int cur = std::clamp(storedCur, 0, static_cast<int>(options.size()) - 1);
        auto* valLbl = aurora::label(options[cur], 2, 11.6f, getAccentColor(), 56.0f);
        if (valLbl) {
            // Right-aligned to the left of both chevrons: centring an 84-wide label at
            // width - 78 let it run under the left arrow, which is why "Auto" came
            // out as "Au" with the arrow drawn over the rest of the word.
            valLbl->setAnchorPoint({1.0f, 0.5f});
            valLbl->setPosition({m_width - 84.0f, kRowH * 0.5f});
            // Without this the row drew only its two arrows: the label was created,
            // positioned and then never parented, so the current value of every cycle
            // (every HUD label's "Text Align" row, Auto Clicker "Target") was invisible
            // and the weak ref the arrows update was already dead.
            menu->addChild(valLbl, 2);
        }

        geode::WeakRef<CCLabelBMFont> weakLbl(valLbl);
        auto makeStep = [key, options, weakLbl, onChanged](int dir) {
            return [key, options, weakLbl, onChanged, dir](CCObject*) {
                int count = static_cast<int>(options.size());
                int idx = (Config::get().getInt(key, 0) + dir + count) % count;
                Config::get().setInt(key, idx);
                Config::get().markDirty();
                if (auto l = weakLbl.lock()) l->setString(options[idx].c_str());
                if (onChanged) onChanged(idx);
            };
        };

        addRoundGlyphButton(menu, "axis_ic_chevron_right.png", 12.0f, aurora::textDim(),
                            m_width - 28.0f, true, makeStep(-1));
        addRoundGlyphButton(menu, "axis_ic_chevron_right.png", 12.0f, aurora::textDim(),
                            m_width - 62.0f, false, makeStep(1));

        attachRow(menu, kRowH);
    }

    void addTextInput(
        std::string const& label,
        std::string const& key,
        std::string const& placeholder,
        std::function<void(std::string const&)> onChanged = nullptr
    ) {
        auto* menu = makeRowMenu(48.0f);
        if (!menu) return;
        watchString(key, Config::get().getString(key, ""));
        addRowBackgrounds(menu, m_width, 48.0f, false);

        if (auto* nameLbl = aurora::label(label, 1, 12.0f, aurora::text(), m_width - 26.0f)) {
            nameLbl->setAnchorPoint({0.0f, 0.5f});
            menu->addChildAtPosition(nameLbl, Anchor::Left, {14.0f, 13.0f});
        }

        auto* input = TextInput::create(m_width - 28.0f, placeholder);
        if (input) {
            input->setScale(0.82f);
            input->setString(Config::get().getString(key, ""));
            input->setCallback([key, onChanged](std::string const& s) {
                Config::get().setString(key, s);
                Config::get().markDirty();
                if (onChanged) onChanged(s);
            });
            input->setPosition({m_width * 0.5f, 12.0f});
            menu->addChild(input, 3);
        }

        attachRow(menu, 48.0f);
    }

    void addButton(
        std::string const& label,
        std::function<void()> onClick,
        bool accent = false,
        char const* iconPath = nullptr
    ) {
        auto* menu = makeRowMenu(kButtonRowH);
        if (!menu) return;

        auto accC = getAccentColor();
        auto* spr = aurora::box(m_width, 32.0f, 16.0f,
            accent ? aurora::blend(aurora::card(), accC, 0.24f) : aurora::card(), 255,
            accent ? aurora::blend(aurora::card(), accC, 0.55f) : aurora::border(), 255, 1.0f);
        if (!spr) return;

        ccColor3B fg = accent ? accC : aurora::text();
        bool hasIcon = false;
        if (auto* ic = makeIconSprite(iconPath, 13.0f, accent ? accC : aurora::textDim())) {
            ic->setPosition({20.0f, 16.0f});
            spr->addChild(ic, 2);
            hasIcon = true;
        }

        if (auto* lbl = aurora::label(label, 2, 12.2f, fg, m_width - (hasIcon ? 60.0f : 24.0f))) {
            lbl->setAnchorPoint({0.5f, 0.5f});
            lbl->setPosition({m_width * 0.5f + (hasIcon ? 8.0f : 0.0f), 16.0f});
            spr->addChild(lbl, 2);
        }

        auto* btn = CCMenuItemExt::createSpriteExtra(spr, [onClick](auto) {
            if (onClick) {
                geode::Loader::get()->queueInMainThread([onClick]() { onClick(); });
            }
        });
        btn->setAnchorPoint({0.5f, 0.5f});
        btn->setPosition({m_width * 0.5f, 16.0f});
        menu->addChild(btn);
        attachRow(menu, kButtonRowH);
    }

    void addSplitButtons(
        std::string const& label1,
        std::function<void()> cb1,
        std::string const& label2,
        std::function<void()> cb2,
        bool accent1 = false,
        bool accent2 = false,
        char const* icon1 = nullptr,
        char const* icon2 = nullptr
    ) {
        auto* menu = makeRowMenu(kButtonRowH);
        if (!menu) return;
        float btnW = (m_width - 10.0f) * 0.5f;

        auto makeBtn = [&](std::string const& label, std::function<void()> cb, bool accent,
                           char const* iconPath, float cx) {
            auto accC = getAccentColor();
            auto* spr = aurora::box(btnW, 32.0f, 16.0f,
                accent ? aurora::blend(aurora::card(), accC, 0.24f) : aurora::card(), 255,
                accent ? aurora::blend(aurora::card(), accC, 0.55f) : aurora::border(), 255, 1.0f);
            if (!spr) return;
            ccColor3B fg = accent ? accC : aurora::text();
            bool hasIcon = false;
            if (auto* ic = makeIconSprite(iconPath, 12.0f, accent ? accC : aurora::textDim())) {
                ic->setPosition({18.0f, 16.0f});
                spr->addChild(ic, 2);
                hasIcon = true;
            }
            if (auto* lbl = aurora::label(label, 2, 11.8f, fg, btnW - (hasIcon ? 44.0f : 16.0f))) {
                lbl->setAnchorPoint({0.5f, 0.5f});
                lbl->setPosition({btnW * 0.5f + (hasIcon ? 7.0f : 0.0f), 16.0f});
                spr->addChild(lbl, 2);
            }
            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
                if (cb) geode::Loader::get()->queueInMainThread([cb]() { cb(); });
            });
            btn->setAnchorPoint({0.5f, 0.5f});
            btn->setPosition({cx, 16.0f});
            menu->addChild(btn);
        };

        makeBtn(label1, std::move(cb1), accent1, icon1, 2.0f + btnW * 0.5f);
        makeBtn(label2, std::move(cb2), accent2, icon2, m_width - 2.0f - btnW * 0.5f);
        attachRow(menu, kButtonRowH);
    }

    void addButtonRow(std::vector<std::pair<std::string, std::function<void()>>> items) {
        if (items.empty()) return;
        auto* menu = makeRowMenu(kButtonRowH);
        if (!menu) return;
        int n = static_cast<int>(items.size());
        float gap = 6.0f;
        float btnW = (m_width - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
        for (int i = 0; i < n; ++i) {
            auto* spr = aurora::box(btnW, 30.0f, 15.0f, aurora::card(), 255,
                                    aurora::border(), 255, 1.0f);
            if (!spr) continue;
            if (auto* lbl = aurora::label(items[i].first, 2, 11.4f, getAccentColor(), btnW - 12.0f)) {
                lbl->setAnchorPoint({0.5f, 0.5f});
                lbl->setPosition({btnW * 0.5f, 15.0f});
                spr->addChild(lbl, 2);
            }
            auto cb = items[i].second;
            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
                if (cb) geode::Loader::get()->queueInMainThread([cb]() { cb(); });
            });
            btn->setAnchorPoint({0.5f, 0.5f});
            btn->setPosition({btnW * 0.5f + static_cast<float>(i) * (btnW + gap), 16.0f});
            menu->addChild(btn);
        }
        attachRow(menu, kButtonRowH);
    }

    void addAlignmentGrid(std::string const& label, std::string const& key) {
        constexpr float gridRowH = 96.0f;
        auto* menu = makeRowMenu(gridRowH);
        if (!menu) return;

        if (auto* card = aurora::box(m_width, gridRowH, aurora::cornerRadiusSm(),
                                     aurora::drawer(), 240, aurora::border(), 220, 1.0f)) {
            card->setPosition({0.0f, 0.0f});
            menu->addChild(card, 0);
        }

        static constexpr std::array<char const*, 9> kNames = {
            "Top-Left", "Top-Right", "Bottom-Left", "Bottom-Right",
            "Top-Center", "Bottom-Center", "Center-Left", "Center-Right", "Center"
        };
        static constexpr std::array<int, 9> kGridPos = {
            0, 4, 1,
            6, 8, 7,
            2, 5, 3
        };
        static constexpr std::array<char const*, 9> kShort = {
            "TL", "TC", "TR",
            "CL", "C",  "CR",
            "BL", "BC", "BR"
        };

        int storedPos = Config::get().getInt(key, 0);
        watchInt(key, storedPos);
        int curPos = std::clamp(storedPos, 0, 8);
        if (auto* titleLbl = aurora::label(label, 2, 12.0f, aurora::text(), 140.0f)) {
            titleLbl->setAnchorPoint({0.0f, 0.5f});
            menu->addChildAtPosition(titleLbl, Anchor::Left, {14.0f, gridRowH * 0.5f + 12.0f});
        }

        auto* subLbl = aurora::label(kNames[curPos], 1, 10.6f, getAccentColor(), 140.0f);
        if (subLbl) {
            subLbl->setAnchorPoint({0.0f, 0.5f});
            menu->addChildAtPosition(subLbl, Anchor::Left, {14.0f, gridRowH * 0.5f - 12.0f});
        }

        struct GridRefs {
            std::array<geode::WeakRef<cocos2d::CCNode>, 9> onBg{};
            std::array<geode::WeakRef<cocos2d::CCNode>, 9> offBg{};
            std::array<geode::WeakRef<CCLabelBMFont>, 9> lbls{};
            geode::WeakRef<CCLabelBMFont> sub;
        };
        auto refs = std::make_shared<GridRefs>();
        refs->sub = subLbl;

        auto refreshGrid = [refs](int selPos) {
            for (int cell = 0; cell < 9; ++cell) {
                bool on = (kGridPos[cell] == selPos);
                if (auto b = refs->onBg[cell].lock()) b->setVisible(on);
                if (auto b = refs->offBg[cell].lock()) b->setVisible(!on);
                if (auto l = refs->lbls[cell].lock()) {
                    l->setColor(on ? aurora::bg() : aurora::textDim());
                }
            }
            if (auto s = refs->sub.lock(); s && selPos >= 0 && selPos < 9) {
                s->setString(kNames[selPos]);
            }
        };

        constexpr float cellW = 38.0f;
        constexpr float cellH = 22.0f;
        constexpr float gapX = 4.0f;
        constexpr float gapY = 4.0f;
        float rightEdge = m_width - 12.0f;
        float gridCenterY = gridRowH * 0.5f;

        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                int cell = r * 3 + c;
                int targetPos = kGridPos[cell];
                auto* spr = cocos2d::CCNode::create();
                spr->setContentSize({cellW, cellH});
                if (auto* on = aurora::box(cellW, cellH, cellH * 0.5f, getAccentColor(), 255)) {
                    on->setPosition({0.0f, 0.0f});
                    on->setVisible(kGridPos[cell] == curPos);
                    spr->addChild(on, 0);
                    refs->onBg[cell] = on;
                }
                if (auto* off = aurora::box(cellW, cellH, cellH * 0.5f, aurora::card(), 255,
                                            aurora::borderSubtle(), 220, 1.0f)) {
                    off->setPosition({0.0f, 0.0f});
                    off->setVisible(kGridPos[cell] != curPos);
                    spr->addChild(off, 0);
                    refs->offBg[cell] = off;
                }
                if (auto* cLbl = aurora::label(kShort[cell], 2, 9.4f,
                        (kGridPos[cell] == curPos) ? aurora::bg() : aurora::textDim())) {
                    cLbl->setAnchorPoint({0.5f, 0.5f});
                    cLbl->setPosition({cellW * 0.5f, cellH * 0.5f});
                    spr->addChild(cLbl, 2);
                    refs->lbls[cell] = cLbl;
                }

                auto* btn = CCMenuItemExt::createSpriteExtra(spr, [key, targetPos, refreshGrid](auto) {
                    Config::get().setInt(key, targetPos);
                    Config::get().markDirty();
                    refreshGrid(targetPos);
                });
                btn->setAnchorPoint({0.5f, 0.5f});
                float cx = rightEdge - (2 - c) * (cellW + gapX) - cellW * 0.5f;
                float cy = gridCenterY + (1 - r) * (cellH + gapY);
                btn->setPosition({cx, cy});
                menu->addChild(btn);
            }
        }
        refreshGrid(curPos);
        attachRow(menu, gridRowH);
    }

    void addCustomNode(CCNode* node) {
        if (node && m_parent) {
            attachRow(node);
        }
    }

    ScrollLayer* scrollLayer() const { return m_scroll; }
    float contentWidth() const { return m_width; }

private:
    static constexpr float kToggleRowH = model::popup::kToggleRowH;
    static constexpr float kSliderRowH = 58.0f;
    static constexpr float kRowH = 38.0f;
    static constexpr float kButtonRowH = 38.0f;
    static constexpr float kHeaderH = 24.0f;
    static constexpr float kSwitchW = model::layout::kSwitchW;
    static constexpr float kSwitchH = model::layout::kSwitchH;

    CCNode* m_parent = nullptr;
    float m_width = 320.0f;
    ScrollLayer* m_scroll = nullptr;
    // Rows in the order they were added, top to bottom. Positions come from the real
    // heights in layoutRows(), so two rows can never be laid out one below the other
    // from a half-height anchor.
    std::vector<std::pair<cocos2d::CCNode*, float>> m_rows;
    std::vector<Snapshot> m_snapshots;
    bool m_finalized = false;
    float m_rowGap = 5.0f;

    CCMenu* makeRowMenu(float h) {
        auto* menu = CCMenu::create();
        if (!menu) return nullptr;
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setPosition({0.0f, 0.0f});
        menu->setContentSize({m_width, h});
        return menu;
    }

    // Small glyph target inside a row (info / star). The glyph is centred in a
    // 28 x 28 box, and the box is the menu item, so the tap area is the visible one.
    void addGlyphButton(CCMenu* menu, char const* icon, float size, ccColor3B col,
                        float centreX, std::function<void(CCObject*)> onClick) {
        if (!menu || !icon || !icon[0]) return;
        auto* host = cocos2d::CCNode::create();
        host->setContentSize({28.0f, 28.0f});
        if (auto* spr = makeIconSprite(icon, size, col)) {
            spr->setPosition({14.0f, 14.0f});
            host->addChild(spr, 1);
        }
        if (auto* item = CCMenuItemExt::createSpriteExtra(host, std::move(onClick))) {
            item->m_scaleMultiplier = 0.92f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({centreX, kToggleRowH * 0.5f});
            menu->addChild(item, 5);
        }
    }

    // The filled star art is drawn with a 3 px inset at 64 px (its ink is 58/64 of
    // the outline's), so drawing both at the same box size made the star visibly
    // shrink the moment it turned gold. The filled glyph is drawn one step larger so
    // the silhouette stays the same size in both states.
    static constexpr float kStarOutlinePx = 15.0f;
    static constexpr float kStarFillPx = 16.5f;

    // Favourite star. The glyph is swapped in place, so tapping it never rebuilds the
    // menu that is currently dispatching the tap.
    void addFavouriteButton(CCMenu* menu, std::string const& key, std::string const& label,
                            float centreX) {
        if (!menu) return;
        bool fav = Config::get().isFavorite(key);
        auto* host = cocos2d::CCNode::create();
        host->setContentSize({28.0f, 28.0f});
        auto* star = makeIconSprite(fav ? "axis_ic_star_fill.png"_spr : "axis_ic_star.png"_spr,
                                    fav ? kStarFillPx : kStarOutlinePx,
                                    fav ? ccColor3B{255, 212, 68} : ccColor3B{158, 164, 189});
        if (star) {
            star->setPosition({14.0f, 14.0f});
            host->addChild(star, 1);
        }
        if (auto* item = CCMenuItemExt::createSpriteExtra(host, [key, label, host](CCObject*) {
            Config::get().toggleFavorite(key, label);
            bool nowFav = Config::get().isFavorite(key);
            host->removeAllChildren();
            if (auto* next = makeIconSprite(nowFav ? "axis_ic_star_fill.png"_spr : "axis_ic_star.png"_spr,
                                            nowFav ? kStarFillPx : kStarOutlinePx,
                                            nowFav ? ccColor3B{255, 212, 68} : ccColor3B{158, 164, 189})) {
                next->setPosition({14.0f, 14.0f});
                host->addChild(next, 1);
            }
        })) {
            item->m_scaleMultiplier = 0.92f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({centreX, kToggleRowH * 0.5f});
            menu->addChild(item, 5);
        }
    }

    // The redrawn settings affordance: a round 30 x 30 accent-bordered chip with a
    // crisp gear glyph, not a bare icon floating between the text and the switch.
    void addGearButton(CCMenu* menu, float centreX, std::function<void(CCObject*)> onClick) {
        if (!menu) return;
        auto acc = getAccentColor();
        auto* host = aurora::box(30.0f, 30.0f, 15.0f,
            aurora::blend(aurora::card(), acc, 0.20f), 255,
            aurora::blend(aurora::card(), acc, 0.52f), 255, 1.0f);
        if (!host) return;
        if (auto* g = makeIconSprite("axis_ic_settings.png", 15.0f, acc)) {
            g->setPosition({15.0f, 15.0f});
            host->addChild(g, 2);
        }
        if (auto* item = CCMenuItemExt::createSpriteExtra(host, std::move(onClick))) {
            item->m_scaleMultiplier = 0.94f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({centreX, kToggleRowH * 0.5f});
            menu->addChild(item, 5);
        }
    }

    // 30 x 30 round step button used by the cycle rows.
    void addRoundGlyphButton(CCMenu* menu, char const* icon, float size, ccColor3B col,
                             float centreX, bool flip, std::function<void(CCObject*)> onClick) {
        if (!menu) return;
        auto* host = aurora::box(30.0f, 30.0f, 15.0f, aurora::card(), 255,
                                 aurora::border(), 255, 1.0f);
        if (!host) return;
        if (auto* spr = makeIconSprite(icon, size, col)) {
            if (flip) spr->setFlipX(true);
            spr->setPosition({15.0f, 15.0f});
            host->addChild(spr, 2);
        }
        if (auto* item = CCMenuItemExt::createSpriteExtra(host, std::move(onClick))) {
            item->m_scaleMultiplier = 0.92f;
            item->setAnchorPoint({0.5f, 0.5f});
            item->setPosition({centreX, kRowH * 0.5f});
            menu->addChild(item, 5);
        }
    }

    // Records the value a control had when the menu first showed it. The first
    // snapshot of a key wins; Cancel replays them, Save ignores them.
    void watch(std::string const& key, std::function<void()> restore) {
        if (key.empty()) return;
        for (auto const& s : m_snapshots) {
            if (s.key == key) return;
        }
        m_snapshots.push_back({key, std::move(restore)});
    }

    void watchBool(std::string const& key, bool value) {
        watch(key, [key, value]() { Config::get().setBool(key, value); });
    }

    void watchInt(std::string const& key, int value) {
        watch(key, [key, value]() { Config::get().setInt(key, value); });
    }

    void watchFloat(std::string const& key, float value) {
        watch(key, [key, value]() { Config::get().setFloat(key, value); });
    }

    void watchString(std::string const& key, std::string value) {
        watch(key, [key, value = std::move(value)]() { Config::get().setString(key, value); });
    }

    void watchColor(std::string const& key, std::array<float, 4> value) {
        watch(key, [key, value]() { Config::get().setColor(key, value); });
    }

    void attachRow(cocos2d::CCNode* node, float height = 0.0f) {
        if (!node) return;
        float h = height > 0.0f ? height : node->getContentHeight();
        if (h < 1.0f) h = 34.0f;
        node->setAnchorPoint({0.0f, 0.0f});
        node->setContentSize({m_width, h});
        if (m_parent) m_parent->addChild(node);
        m_rows.emplace_back(node, h);
    }

    // The sheet sits on top of everything, so its rows settle into place instead of
    // popping: a 10 unit slide with a short, capped stagger. Only the first rows get
    // a delay, so a long list never takes longer than the screenful the user sees.
    void animateEntrance() {
        if (!m_parent || m_rows.empty()) return;
        float m = aurora::animMult();
        int i = 0;
        for (auto const& [node, h] : m_rows) {
            (void)h;
            if (node) {
                float y = node->getPositionY();
                node->setPositionY(y - 10.0f);
                node->runAction(cocos2d::CCSequence::create(
                    cocos2d::CCDelayTime::create(static_cast<float>(std::min(i, 10)) * 0.02f * m),
                    cocos2d::CCEaseSineOut::create(
                        cocos2d::CCMoveBy::create(0.20f * m, {0.0f, 10.0f})),
                    nullptr));
            }
            ++i;
        }
    }

    void layoutRows() {
        float total = 0.0f;
        for (auto const& [node, h] : m_rows) total += h + m_rowGap;
        if (!m_rows.empty()) total -= m_rowGap;
        if (total < 1.0f) total = 1.0f;
        float y = total;
        for (auto const& [node, h] : m_rows) {
            y -= h;
            node->setPosition({0.0f, y});
            y -= m_rowGap;
        }
        if (m_parent) {
            m_parent->setAnchorPoint({0.0f, 0.0f});
            m_parent->ignoreAnchorPointForPosition(false);
            m_parent->setContentSize({m_width, total});
        }
    }
};

// ============================================================================
// AxisMobileOptionsPopup — one large scrollable sheet for every hack's settings.
// ----------------------------------------------------------------------------
// Two behaviours used to make these menus unusable:
//   * it was a 430 x 320 box, which on a 1280 x 720 phone is a third of the
//     surface with 11 px text;
//   * opening a sub-menu (the gear on a row) created a *second* popup, which the
//     single-popup guard refused, so the gear did nothing at all.
// The sheet now takes ~82% of the window and keeps a menu stack: a sub-menu
// replaces the body in place and the header grows a back button.
// ============================================================================

// Full-window tap catcher: it only reacts to a touch that lands outside the sheet,
// so the sheet's own controls keep their events. Templated so it can be declared
// before the popup it points at.
template <class Owner>
class AxisDismissGate : public cocos2d::CCLayer {
public:
    static AxisDismissGate* create(Owner* owner) {
        auto* ret = new AxisDismissGate();
        if (ret && ret->initGate(owner)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    Owner* m_owner = nullptr;

    bool initGate(Owner* owner) {
        if (!cocos2d::CCLayer::init()) return false;
        m_owner = owner;
        auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
        this->setContentSize(win);
        this->setTouchEnabled(true);
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchPriority(-1000);
        return true;
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override {
        if (!m_owner || !touch) return false;
        if (m_owner->sheetContains(touch)) return false;
        m_owner->dismiss();
        return true;
    }
};

class AxisMobileOptionsPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisMobileOptionsPopup* getActive() { return s_active; }

    static AxisMobileOptionsPopup* create(std::string const& hackKey, std::string const& title,
                                          OptionsBuilderFn builder) {
        if (auto* active = getActive(); active && !active->m_closing) {
            active->pushMenu(title, std::move(builder));
            return active;
        }
        auto* ret = new AxisMobileOptionsPopup();
        if (ret && ret->initWithBuilder(hackKey, title, std::move(builder))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        if (s_active == this) s_active = nullptr;
        disableInteractiveSubtree(this);
        Config::get().flushSave(true);
        refreshLabelsListBadges();
        // One refresh for the whole editing session: it covers toggles (through
        // applyHackToggle) as well as sliders and cycles that write config directly,
        // and it avoids rebuilding the page behind the popup on every single toggle.
        refreshAfterOptionsPopup();
        Popup::onClose(sender);
    }

    ~AxisMobileOptionsPopup() override {
        if (s_active == this) s_active = nullptr;
    }

    // Same top-centre pill as the shell's toast, drawn inside this popup because a
    // popup sits above the shell and would otherwise cover the shell's own toast.
    void showToast(std::string const& text, cocos2d::ccColor3B col) {
        if (!m_stage) return;
        if (m_toast) {
            m_toast->removeFromParent();
            m_toast = nullptr;
        }
        auto* toast = aurora::toast(text, col);
        if (!toast) return;

        float targetY = kDesignH - 27.0f;
        toast->setPosition({kDesignW * 0.5f, targetY + 14.0f});
        toast->setScale(0.92f);
        m_stage->addChild(toast, 60);
        m_toast = toast;

        float m = aurora::animMult();
        toast->runAction(cocos2d::CCSpawn::create(
            cocos2d::CCEaseBackOut::create(cocos2d::CCMoveTo::create(0.24f * m, {kDesignW * 0.5f, targetY})),
            cocos2d::CCEaseBackOut::create(cocos2d::CCScaleTo::create(0.24f * m, 1.0f)),
            nullptr));
        toast->runAction(cocos2d::CCSequence::create(
            cocos2d::CCDelayTime::create(2.1f * m),
            cocos2d::CCEaseIn::create(cocos2d::CCMoveBy::create(0.18f * m, {0.0f, 12.0f}), 1.6f),
            cocos2d::CCCallFuncN::create(this, callfuncN_selector(AxisMobileOptionsPopup::toastFinished)),
            nullptr));
    }

    void toastFinished(cocos2d::CCNode* sender) {
        if (!sender) return;
        if (m_toast == sender) m_toast = nullptr;
        sender->removeFromParent();
    }

    void pushMenu(std::string const& title, OptionsBuilderFn builder) {
        m_title = title;
        m_builder = std::move(builder);
        m_stack.push_back({title, m_builder});
        updateHeader();
        if (m_scroll) buildList(m_scroll);
    }

    void popMenu() {
        if (m_stack.size() <= 1) return;
        m_stack.pop_back();
        m_title = m_stack.back().first;
        m_builder = m_stack.back().second;
        updateHeader();
        if (m_scroll) buildList(m_scroll);
    }

    // Sheet-local point of a touch, in design units, so the dismiss gate and the
    // scroll both work through the stage transform instead of guessing pixels.
    cocos2d::CCPoint sheetPoint(cocos2d::CCTouch* touch) const {
        if (!m_sheet || !touch) return {0.0f, 0.0f};
        return m_sheet->convertToNodeSpace(touch->getLocation());
    }

    bool sheetContains(cocos2d::CCTouch* touch) const {
        auto p = sheetPoint(touch);
        return p.x >= 0.0f && p.y >= 0.0f && p.x <= kSheetW && p.y <= kSheetH;
    }

    // A tap outside, or any other dismissal that is not the footer's Save, is a
    // Cancel: the footer is the only way to keep the edits.
    void dismiss() {
        if (!m_closing) cancelAndClose();
    }

    void cancelAndClose() {
        if (!m_closing) {
            restoreSnapshots();
            safeClosePopupDeferred(this);
        }
    }

    void saveAndClose() {
        if (!m_closing) {
            Config::get().flushSave(true);
            safeClosePopupDeferred(this);
        }
    }

    void restoreSnapshots() {
        for (auto it = m_snapshots.rbegin(); it != m_snapshots.rend(); ++it) {
            if (it->restore) it->restore();
        }
        resyncHackSideEffects();
        Config::get().markDirty();
        Config::get().flushSave(true);
    }

protected:
    // The whole sheet lives in the shell's design space (840 x 430) inside one scaled
    // stage. The old popup mixed its screen-pixel size with the builder's design-unit
    // rows: on a phone every label, switch and glyph came out 2-3x too big, ran over
    // the next row and pushed the switches off the sheet.
    static constexpr float kDesignW = model::kDesignW;
    static constexpr float kDesignH = model::kDesignH;
    static constexpr float kSheetW = model::popup::kSheetW;
    static constexpr float kSheetH = model::popup::kSheetH;
    static constexpr float kBodyH = model::popup::kBodyH;
    static constexpr float kBodyW = model::popup::kBodyW;
    static constexpr float kBodyBottom = model::popup::kBodyBottom;
    static constexpr float kHeadH = model::popup::kHeadH;

    static inline AxisMobileOptionsPopup* s_active = nullptr;

    bool m_closing = false;
    bool m_closed = false;
    OptionsBuilderFn m_builder;
    std::string m_title;
    std::string m_hackKey;
    std::string m_hackLabel;
    std::vector<std::pair<std::string, OptionsBuilderFn>> m_stack;
    cocos2d::CCNode* m_stage = nullptr;
    cocos2d::CCNode* m_sheet = nullptr;
    ScrollLayer* m_scroll = nullptr;
    CCLabelBMFont* m_titleLbl = nullptr;
    cocos2d::CCNode* m_backHost = nullptr;
    cocos2d::CCNode* m_starHost = nullptr;
    cocos2d::CCNode* m_resetHost = nullptr;
    cocos2d::CCNode* m_toast = nullptr;
    std::vector<MobileContentBuilder::Snapshot> m_snapshots;
    std::vector<std::string> m_snapshotKeys;

    bool initWithBuilder(std::string const& hackKey, std::string const& title, OptionsBuilderFn builder) {
        auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
        if (!Popup::init(win.width, win.height)) return false;
        s_active = this;
        m_builder = std::move(builder);
        m_title = title;
        m_hackKey = hackKey;
        m_hackLabel = title;
        m_stack.push_back({m_title, m_builder});

        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        if (auto* scrim = cocos2d::CCLayerColor::create({0, 0, 0, 205}, win.width, win.height)) {
            scrim->setPosition({0.0f, 0.0f});
            m_mainLayer->addChild(scrim, 0);
        }

        float ds = model::designScaleFor(win.width, win.height);
        m_stage = cocos2d::CCNode::create();
        if (!m_stage) return false;
        m_stage->setContentSize({kDesignW, kDesignH});
        m_stage->setAnchorPoint({0.5f, 0.5f});
        m_stage->setScale(ds);
        m_stage->setPosition({win.width * 0.5f, win.height * 0.5f});
        m_mainLayer->addChild(m_stage, 1);

        // The options sheet is its own opaque surface: the shell behind is already
        // dimmed, and letting the page text bleed through the panel made the two
        // layers read as one broken screen on a phone.
        if (auto* panel = aurora::box(kSheetW, kSheetH, 14.0f, aurora::bg(), 255,
                                      aurora::borderStrong(), 255, 1.0f)) {
            panel->setPosition({(kDesignW - kSheetW) * 0.5f, (kDesignH - kSheetH) * 0.5f});
            m_stage->addChild(panel, 1);
        }

        m_sheet = cocos2d::CCNode::create();
        if (!m_sheet) return false;
        m_sheet->setContentSize({kSheetW, kSheetH});
        m_sheet->setAnchorPoint({0.0f, 0.0f});
        m_sheet->setPosition({(kDesignW - kSheetW) * 0.5f, (kDesignH - kSheetH) * 0.5f});
        m_stage->addChild(m_sheet, 2);

        // Back chip, shown only when a sub-menu is open.
        m_backHost = cocos2d::CCNode::create();
        if (m_backHost) {
            m_backHost->setContentSize({30.0f, 30.0f});
            m_backHost->setAnchorPoint({0.0f, 0.0f});
            m_backHost->setPosition({14.0f, kSheetH - kHeadH + 7.0f});
            m_backHost->setVisible(false);
            auto* menu = CCMenu::create();
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setContentSize({30.0f, 30.0f});
            if (auto* chip = aurora::box(30.0f, 30.0f, 10.0f, aurora::card(), 255,
                                         aurora::border(), 255, 1.0f)) {
                if (auto* c = makeIconSprite("axis_ic_chevron_right.png"_spr, 13.0f, aurora::text())) {
                    c->setFlipX(true);
                    c->setPosition({15.0f, 15.0f});
                    chip->addChild(c, 2);
                }
                auto* item = CCMenuItemExt::createSpriteExtra(chip, [this](CCObject*) { this->popMenu(); });
                item->m_scaleMultiplier = 0.92f;
                item->setAnchorPoint({0.0f, 0.0f});
                item->setPosition({0.0f, 0.0f});
                menu->addChild(item);
            }
            m_backHost->addChild(menu, 1);
            m_sheet->addChild(m_backHost, 4);
        }

        m_titleLbl = aurora::label(title, 3, 15.0f, aurora::text(), kSheetW - 110.0f);
        if (m_titleLbl) {
            m_titleLbl->setAnchorPoint({0.0f, 0.5f});
            m_titleLbl->setPosition({16.0f, kSheetH - kHeadH * 0.5f - 2.0f});
            m_sheet->addChild(m_titleLbl, 3);
        }

        // Header action: the star pins the hack itself. It sits where the X used to
        // be, but it is its own CCMenu placed by the model's exact rect, above the
        // scrolling body; CCMenu is a CCLayer and CCLayer ignores its anchor point
        // when positioning, so the anchor has to be re-enabled for the rect to mean
        // a rect.
        buildHeaderStar();
        buildHeaderChips();

        auto* scroll = ScrollLayer::create({kBodyW, kBodyH});
        armFling(scroll);
        if (!scroll) return false;
        scroll->setAnchorPoint({0.0f, 0.0f});
        scroll->setPosition({(kSheetW - kBodyW) * 0.5f, kBodyBottom});
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(8.0f);
        if (auto* layer = scroll->m_contentLayer) {
            layer->setAnchorPoint({0.0f, 0.0f});
            layer->ignoreAnchorPointForPosition(false);
        }
        m_scroll = scroll;
        buildList(scroll);
        m_sheet->addChild(scroll, 2);
        buildFooter();

        updateHeader();

        // No tap-outside dismissal any more: the footer now owns both exits (Cancel
        // and Save), and a tap on the dimmed page must never close the sheet with the
        // edits still live.
        return true;
    }

    // The header star, drawn in place so tapping it never rebuilds the sheet that is
    // currently dispatching the tap.
    void paintHeaderStar() {
        if (!m_starHost) return;
        m_starHost->removeAllChildren();
        auto rect = model::popup::headerChip();
        if (auto* bg = aurora::box(rect.w, rect.h, 10.0f, aurora::card(), 255,
                                   aurora::border(), 255, 1.0f)) {
            bg->setPosition({0.0f, 0.0f});
            m_starHost->addChild(bg, 0);
        }
        bool fav = !m_hackKey.empty() && Config::get().isFavorite(m_hackKey);
        if (auto* star = makeIconSprite(fav ? "axis_ic_star_fill.png"_spr : "axis_ic_star.png"_spr,
                                        fav ? 17.6f : 16.0f,
                                        fav ? ccColor3B{255, 212, 68} : aurora::textDim())) {
            star->setPosition({rect.w * 0.5f, rect.h * 0.5f});
            m_starHost->addChild(star, 2);
        }
    }

    // Small 26 x 26 header chips: the reset for this hack's settings (with its own
    // confirmation) and the info that explains the hack. Both are menus placed on
    // exact rects, like the star.
    void buildHeaderChip(cocos2d::CCNode** out, char const* iconName, cocos2d::CCPoint pos,
                         std::function<void(CCObject*)> onClick) {
        constexpr float kChip = 26.0f;
        auto* menu = CCMenu::create();
        if (!menu) return;
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({kChip, kChip});
        menu->setPosition(pos);

        auto* host = cocos2d::CCNode::create();
        if (!host) return;
        host->setAnchorPoint({0.0f, 0.0f});
        host->setContentSize({kChip, kChip});
        if (auto* bg = aurora::box(kChip, kChip, 8.0f, aurora::card(), 255,
                                   aurora::border(), 255, 1.0f)) {
            bg->setAnchorPoint({0.0f, 0.0f});
            host->addChild(bg, 0);
        }
        if (auto* ic = makeIconSprite(iconName, kChip * 0.5f, aurora::textDim())) {
            ic->setPosition({kChip * 0.5f, kChip * 0.5f});
            host->addChild(ic, 1);
        }
        if (auto* item = CCMenuItemExt::createSpriteExtra(host, std::move(onClick))) {
            item->m_scaleMultiplier = 0.92f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            menu->addChild(item);
        }
        m_sheet->addChild(menu, 6);
        if (out) *out = menu;
    }

    void buildHeaderChips() {
        if (m_hackKey.empty()) return;
        auto star = model::popup::headerChip();
        constexpr float kChip = 26.0f;
        float chipY = star.y + (star.h - kChip) * 0.5f;
        float resetX = star.x - 8.0f - kChip;

        geode::WeakRef<AxisMobileOptionsPopup> self(this);
        buildHeaderChip(&m_resetHost, "axis_ic_restart.png", {resetX, chipY},
            [self](CCObject*) {
                auto p = self.lock();
                if (!p) return;
                if (auto* confirm = AxisConfirmPopup::create(
                        "Reset settings",
                        fmt::format("Restore every {} setting to its default?", p->m_hackLabel),
                        "Reset",
                        [self]() {
                            if (auto q = self.lock()) q->resetHackSettings();
                        })) {
                    confirm->show();
                }
            });
        updateHeader();
    }

    // "Reset this hack": every key the open sheet (and its sub-menus) exposes goes
    // back to the value in Config's default snapshot. The confirmation lives in
    // AxisConfirmPopup, so a mistap can never wipe the settings silently.
    void resetHackSettings() {
        auto& cfg = Config::get();
        bool any = false;
        for (auto const& key : m_snapshotKeys) {
            // The hack's own switch is not one of "its settings": resetting the options
            // of Noclip must not turn Noclip off under the user's finger. Cancel still
            // undoes it, because Cancel is an undo and not a reset.
            if (key == m_hackKey) continue;
            any = cfg.resetKeyToDefault(key) || any;
        }
        resyncHackSideEffects();
        cfg.markDirty();
        cfg.flushSave(true);
        if (m_scroll) buildList(m_scroll);
        updateHeader();
        showToast(any ? "Settings reset to defaults" : "Nothing to reset", aurora::accent());
    }

    void buildHeaderStar() {
        if (m_hackKey.empty()) return;
        auto rect = model::popup::headerChip();
        auto* menu = CCMenu::create();
        if (!menu) return;
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({rect.w, rect.h});
        menu->setPosition({rect.x, rect.y});

        auto* host = cocos2d::CCNode::create();
        if (!host) return;
        host->setAnchorPoint({0.0f, 0.0f});
        host->setContentSize({rect.w, rect.h});
        m_starHost = host;
        paintHeaderStar();

        if (auto* item = CCMenuItemExt::createSpriteExtra(host, [this](CCObject*) {
                Config::get().toggleFavorite(m_hackKey, m_hackLabel);
                Config::get().flushSave(true);
                paintHeaderStar();
            })) {
            item->m_scaleMultiplier = 0.92f;
            item->setAnchorPoint({0.0f, 0.0f});
            item->setPosition({0.0f, 0.0f});
            menu->addChild(item);
        }
        m_sheet->addChild(menu, 6);
    }

    // Pinned footer: Cancel discards every edit the sheet made, Save keeps it. The old
    // full-width Reset row is gone; it cost the height of both actions and put the
    // sheet's only exit at the bottom of the scroll.
    void buildFooter() {
        auto strip = model::popup::footer();
        auto* menu = CCMenu::create();
        if (!menu) return;
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setContentSize({strip.w, strip.h});
        menu->setPosition({strip.x, strip.y});
        addFooterButton(menu, strip, 0, "Cancel", false);
        addFooterButton(menu, strip, 1, "Save", true);
        m_sheet->addChild(menu, 4);
    }

    void addFooterButton(CCMenu* menu, model::Rect const& strip, int index,
                         std::string const& text, bool primary) {
        auto r = model::popup::footerButton(index);
        auto acc = aurora::accent();
        auto* spr = aurora::box(r.w, r.h, r.h * 0.5f,
            primary ? aurora::blend(aurora::card(), acc, 0.24f) : aurora::card(), 255,
            primary ? aurora::blend(aurora::card(), acc, 0.55f) : aurora::border(), 255, 1.0f);
        if (!spr) return;
        if (auto* lbl = aurora::label(text, 2, 12.2f, primary ? acc : aurora::text(), r.w - 16.0f)) {
            lbl->setAnchorPoint({0.5f, 0.5f});
            lbl->setPosition({r.w * 0.5f, r.h * 0.5f});
            spr->addChild(lbl, 2);
        }
        auto* item = CCMenuItemExt::createSpriteExtra(spr, [this, primary](CCObject*) {
            if (primary) this->saveAndClose();
            else this->cancelAndClose();
        });
        item->m_scaleMultiplier = 0.94f;
        item->setAnchorPoint({0.0f, 0.0f});
        item->setPosition({r.x - strip.x, 0.0f});
        menu->addChild(item);
    }

    void updateHeader() {
        float titleX = m_stack.size() > 1 ? 52.0f : 16.0f;
        if (m_titleLbl) {
            m_titleLbl->setString(m_title.c_str());
            m_titleLbl->setPosition({titleX, kSheetH - kHeadH * 0.5f - 2.0f});
        }
        if (m_backHost) m_backHost->setVisible(m_stack.size() > 1);
    }

    void buildList(ScrollLayer* scroll) {
        if (!scroll) return;
        auto* content = scroll->m_contentLayer;
        if (!content) return;
        content->removeAllChildren();
        MobileContentBuilder contentBuilder(content, kBodyW, scroll);
        // Same reading order as the page: name, what the hack does, then its controls.
        // It replaces the header info chip that used to hide this text.
        if (!m_hackKey.empty() && m_stack.size() <= 1) {
            auto desc = getHackDescription(m_hackKey, m_hackLabel);
            if (!desc.empty()) contentBuilder.addNote(desc);
        }
        // The hack's own switch leads the controls. It used to be excluded on purpose
        // (the page row owned it), but the settings of a hack were then the one place
        // where it could not be turned on at all.
        if (!m_hackKey.empty() && m_stack.size() <= 1 && Config::get().hasBool(m_hackKey)) {
            contentBuilder.addToggle("Enabled", m_hackKey);
        }
        if (m_builder) m_builder(contentBuilder);
        contentBuilder.finalize();
        // The first snapshot of a key is the one Cancel must go back to, so a sub-menu
        // entered a second time never replaces it with an edited value.
        for (auto const& snap : contentBuilder.snapshots()) {
            if (std::find(m_snapshotKeys.begin(), m_snapshotKeys.end(), snap.key) != m_snapshotKeys.end()) {
                continue;
            }
            m_snapshotKeys.push_back(snap.key);
            m_snapshots.push_back(snap);
        }
        scroll->scrollToTop();
    }
};

static void openOptionsSubMenu(std::string const& hackKey, std::string const& title,
                               OptionsBuilderFn builder) {
    if (auto* pop = AxisMobileOptionsPopup::create(hackKey, title, std::move(builder))) {
        if (!pop->getParent()) pop->show();
    }
}

// ============================================================================
// Options Builders & Search Registry (Android-Relevant Working Hacks Only!)
// ============================================================================
struct SearchableHack {
    std::string category;
    std::string label;
    std::string key;
    OptionsBuilderFn optionsFn;
    std::function<void(bool)> onChanged;
};

static int getDefaultStatusOrder(std::string const& key) {
    static constexpr std::array<char const*, 20> kKeys = {
        "status.cheat_indicator", "status.fps", "status.cps", "status.noclip_accuracy",
        "status.noclip_deaths", "status.percentage", "status.attempts", "status.best_run",
        "status.session_time", "status.clock", "status.testmode", "status.message",
        "status.jumps", "status.level_time", "status.frame", "status.position",
        "status.velocity", "status.dead", "status.replay_state", "status.custom_fields"
    };
    for (int i = 0; i < static_cast<int>(kKeys.size()); ++i) {
        if (key == kKeys[i]) return i;
    }
    return 0;
}

static char const* getShortPosCode(int pos) {
    static constexpr std::array<char const*, 9> kPosCodes = {
        "TL", "TR", "BL", "BR", "TC", "BC", "CL", "CR", "C"
    };
    return kPosCodes[std::clamp(pos, 0, 8)];
}

static char const* getShortAlignName(int align) {
    static constexpr std::array<char const*, 4> kAlignNames = {
        "Auto", "Left", "Cntr", "Rght"
    };
    return kAlignNames[std::clamp(align, 0, 3)];
}

static void addStatusItemOptions(
    MobileContentBuilder& b,
    std::string const& key,
    bool hasUnits,
    std::function<void(MobileContentBuilder&)> extra = nullptr
) {
    b.addAlignmentGrid("Position", key + ".pos");
    b.addCycle("Text Align", key + ".align", {"Auto", "Left", "Center", "Right"});
    if (hasUnits) {
        b.addToggle("Show Units", key + ".units");
    }
    if (extra) extra(b);
}

enum class StatusQuickKind {
    None,
    Units,
    CheatHideLegit,
    Clock12h,
    MessageText
};

struct StatusLabelSpec {
    std::string label;
    std::string key;
    bool hasUnits = false;
    StatusQuickKind quick = StatusQuickKind::None;
    OptionsBuilderFn extraOptions;
    // True when the label has real per-label options (units, clock format, text...).
    // Rows without any do not get a gear that would open an empty popup.
    bool hasOptions = false;
};

static std::vector<StatusLabelSpec> getAllStatusLabelSpecs() {
    auto mk = [](std::string label, std::string key, bool hasUnits, StatusQuickKind quick, std::function<void(MobileContentBuilder&)> extra = nullptr) -> StatusLabelSpec {
        OptionsBuilderFn fn = [key, hasUnits, extra](MobileContentBuilder& b) {
            addStatusItemOptions(b, key, hasUnits, extra);
        };
        return {std::move(label), std::move(key), hasUnits, quick, std::move(fn),
                hasUnits || static_cast<bool>(extra)};
    };

    return {
        mk("Cheat Indicator", "status.cheat_indicator", false, StatusQuickKind::CheatHideLegit, [](MobileContentBuilder& x) {
            x.addToggle("Hide when Legit", "status.cheat_indicator.hide_legit");
        }),
        mk("FPS Counter", "status.fps", true, StatusQuickKind::Units),
        mk("CPS Counter", "status.cps", true, StatusQuickKind::Units, [](MobileContentBuilder& x) {
            x.addToggle("Show Max", "status.cps.max");
            x.addToggle("Show Total", "status.cps.total");
        }),
        mk("Noclip Accuracy", "status.noclip_accuracy", true, StatusQuickKind::Units, [](MobileContentBuilder& x) {
            x.addToggle("Only in Noclip", "status.noclip_accuracy.noclip_only");
            x.addToggle("Show Prefix", "status.noclip_accuracy.prefix");
        }),
        mk("Noclip Deaths", "status.noclip_deaths", true, StatusQuickKind::Units, [](MobileContentBuilder& x) {
            x.addToggle("Only in Noclip", "status.noclip_deaths.noclip_only");
        }),
        mk("Percentage", "status.percentage", true, StatusQuickKind::Units),
        mk("Attempts", "status.attempts", true, StatusQuickKind::Units),
        mk("Best Run", "status.best_run", true, StatusQuickKind::Units, [](MobileContentBuilder& x) {
            x.addToggle("Accurate %", "status.best_run.accurate");
            x.addToggle("Only Current %", "status.best_run.only_current");
        }),
        mk("Session Time", "status.session_time", false, StatusQuickKind::None),
        mk("Clock", "status.clock", false, StatusQuickKind::Clock12h, [](MobileContentBuilder& x) {
            x.addToggle("12-hour", "status.clock.twelve_hour");
        }),
        mk("Testmode", "status.testmode", false, StatusQuickKind::None),
        mk("Custom Message", "status.message", false, StatusQuickKind::MessageText, [](MobileContentBuilder& x) {
            x.addTextInput("Text", "status.message.text", "Axis");
        }),
        mk("Jumps", "status.jumps", true, StatusQuickKind::Units),
        mk("Level Time", "status.level_time", true, StatusQuickKind::Units),
        mk("Frame Counter", "status.frame", true, StatusQuickKind::Units),
        mk("Position", "status.position", false, StatusQuickKind::None),
        mk("Velocity", "status.velocity", false, StatusQuickKind::None),
        mk("Dead", "status.dead", false, StatusQuickKind::None),
        mk("Replay State", "status.replay_state", false, StatusQuickKind::None),
    };
}

// Dedicated HUD Labels menu: every status label is one toggle and each keeps its own
// gear for per-label options. This is the dedicated menu for labels, so it is the one
// place where a label's own on/off switch belongs.
static void labelsOptionsBuilder(MobileContentBuilder& b) {
    b.addNote("Toggle the labels shown in game. The gear on a row opens that label's own options.");
    b.addToggle("Hide All Labels", "status.hide");
    for (auto const& sp : getAllStatusLabelSpecs()) {
        b.addToggle(sp.label, sp.key, sp.extraOptions);
    }
    b.addHeader("Appearance");
    b.addFloatSlider("Label Scale", "status.scale", 0.20f, 3.00f, 2, "x");
    b.addFloatSlider("Label Opacity", "status.opacity", 0.05f, 1.00f, 2);
}

class AxisLabelsReorderList : public cocos2d::CCNode {
public:
    static constexpr float kRowH = 31.0f;
    static constexpr float kRowGap = 3.0f;
    static constexpr float kRowPitch = kRowH + kRowGap;

    static AxisLabelsReorderList* getActive() {
        return s_activeList;
    }

    static void refreshActiveRows() {
        if (s_activeList) {
            s_activeList->refreshAllBadges();
        }
    }

    static AxisLabelsReorderList* create(float width, ScrollLayer* scroll) {
        auto* ret = new AxisLabelsReorderList();
        if (ret && ret->initList(width, scroll)) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    ~AxisLabelsReorderList() override {
        if (s_activeList == this) {
            s_activeList = nullptr;
        }
    }

    bool handleTouchBegan(CCTouch* touch) {
        if (!touch || !isEffectivelyVisible() || !isMainMenuTopModal()) return false;
        if (m_dragIdx != -1 || m_rows.empty()) return false;

        CCPoint worldPt = touch->getLocation();
        if (m_scroll) {
            CCPoint inScroll = m_scroll->convertToNodeSpace(worldPt);
            auto scrollSz = m_scroll->getContentSize();
            if (inScroll.x < 0.0f || inScroll.x > scrollSz.width ||
                inScroll.y < 0.0f || inScroll.y > scrollSz.height) {
                return false;
            }
        }

        CCPoint localPt = this->convertToNodeSpace(worldPt);
        // Far-left grip zone ("tre righe orizzontali che formano un quadrato")
        if (localPt.x < -4.0f || localPt.x > 26.0f) return false;

        float totalH = this->getContentSize().height;
        if (localPt.y < -2.0f || localPt.y > totalH + 2.0f) return false;

        for (int i = 0; i < static_cast<int>(m_rows.size()); ++i) {
            float ry = slotBottomY(i);
            if (localPt.y >= ry - 1.5f && localPt.y <= ry + kRowH + 1.5f) {
                m_dragIdx = i;
                m_dragTouchId = touch->getID();
                m_lastTouchWorld = worldPt;
                m_dragOffsetY = m_rows[i].rowNode->getPositionY() - localPt.y;
                if (m_rows[i].rowNode) {
                    m_rows[i].rowNode->stopAllActions();
                    m_rows[i].rowNode->setZOrder(100);
                }
                setRowDragHighlight(m_rows[i], true);
                return true;
            }
        }
        return false;
    }

    bool handleTouchMoved(CCTouch* touch) {
        if (m_dragIdx == -1 || !touch || touch->getID() != m_dragTouchId) return false;
        m_lastTouchWorld = touch->getLocation();
        updateDragAtWorldPos(m_lastTouchWorld);
        return true;
    }

    bool handleTouchEnded(CCTouch* touch) {
        if (m_dragIdx == -1 || !touch || touch->getID() != m_dragTouchId) return false;
        int idx = m_dragIdx;
        m_dragIdx = -1;
        m_dragTouchId = -1;

        if (idx >= 0 && idx < static_cast<int>(m_rows.size())) {
            auto& row = m_rows[idx];
            if (row.rowNode) {
                row.rowNode->stopAllActions();
                row.rowNode->setZOrder(1);
                row.rowNode->runAction(CCEaseSineOut::create(CCMoveTo::create(0.09f, {0.0f, slotBottomY(idx)})));
            }
            setRowDragHighlight(row, false);
        }

        saveOrderToConfig();
        Config::get().flushSave(true);
        return true;
    }

protected:
    struct RowEntry {
        StatusLabelSpec spec;
        CCMenu* rowNode = nullptr;
        NineSlice* cardBg = nullptr;
        std::array<CCLayerColor*, 3> gripBars{};
        CCMenuItemToggler* checkbox = nullptr;
        cocos2d::CCNode* quickBg = nullptr;
        CCLabelBMFont* quickLbl = nullptr;
        cocos2d::CCNode* alignBg = nullptr;
        CCLabelBMFont* alignLbl = nullptr;
        cocos2d::CCNode* posBg = nullptr;
        CCLabelBMFont* posLbl = nullptr;
    };

    static inline AxisLabelsReorderList* s_activeList = nullptr;
    ScrollLayer* m_scroll = nullptr;
    float m_width = 334.0f;
    std::vector<RowEntry> m_rows;
    int m_dragIdx = -1;
    int m_dragTouchId = -1;
    float m_dragOffsetY = 0.0f;
    CCPoint m_lastTouchWorld{};

    static bool isMainMenuTopModal() {
        auto* menuNode = mobileShellNode();
        if (!menuNode || !menuNode->isVisible()) return false;
        auto* scene = CCScene::get();
        if (!scene) return false;
        auto* children = scene->getChildren();
        if (!children) return false;
        FLAlertLayer* topAlert = nullptr;
        int topZ = -2147483647;
        for (unsigned int i = 0; i < children->count(); ++i) {
            auto* n = static_cast<CCNode*>(children->objectAtIndex(i));
            if (!n || !n->isVisible()) continue;
            if (auto* alert = typeinfo_cast<FLAlertLayer*>(n)) {
                if (alert->getZOrder() >= topZ) {
                    topZ = alert->getZOrder();
                    topAlert = alert;
                }
            }
        }
        return static_cast<CCNode*>(topAlert) == menuNode;
    }

    bool isEffectivelyVisible() {
        for (CCNode* p = this; p != nullptr; p = p->getParent()) {
            if (!p->isVisible()) return false;
        }
        return true;
    }

    float slotBottomY(int idx) const {
        float totalH = this->getContentSize().height;
        return totalH - static_cast<float>(idx + 1) * kRowH - static_cast<float>(idx) * kRowGap;
    }

    void setRowDragHighlight(RowEntry& r, bool dragging) {
        auto acc = getAccentColor();
        bool enabled = Config::get().getBool(r.spec.key, false);
        if (r.cardBg) {
            r.cardBg->setColor(dragging ? acc : getCardBgColor(enabled));
            r.cardBg->setOpacity(dragging ? 235 : (enabled ? 225 : 175));
        }
        ccColor3B barCol = dragging ? ccColor3B{20, 20, 34} : ccColor3B{175, 180, 205};
        for (auto* bar : r.gripBars) {
            if (bar) bar->setColor(barCol);
        }
    }

    void saveOrderToConfig() {
        auto& cfg = Config::get();
        for (int i = 0; i < static_cast<int>(m_rows.size()); ++i) {
            cfg.setInt(m_rows[i].spec.key + ".order", i);
        }
        cfg.markDirty();
    }

    void updateRowBadges(RowEntry& r) {
        auto& cfg = Config::get();
        auto acc = getAccentColor();
        bool enabled = cfg.getBool(r.spec.key, false);

        if (r.cardBg && (m_dragIdx < 0 || &m_rows[m_dragIdx] != &r)) {
            r.cardBg->setColor(getCardBgColor(enabled));
            r.cardBg->setOpacity(enabled ? 225 : 175);
        }

        if (r.posLbl) {
            int p = cfg.getInt(r.spec.key + ".pos", 0);
            r.posLbl->setString(getShortPosCode(p));
            r.posLbl->setColor(acc);
        }

        if (r.alignLbl) {
            int al = cfg.getInt(r.spec.key + ".align", 0);
            r.alignLbl->setString(getShortAlignName(al));
        }

        if (r.quickBg && r.quickLbl) {
            bool on = false;
            switch (r.spec.quick) {
                case StatusQuickKind::Units:
                    on = cfg.getBool(r.spec.key + ".units", true);
                    r.quickLbl->setString("Units");
                    break;
                case StatusQuickKind::CheatHideLegit:
                    on = cfg.getBool("status.cheat_indicator.hide_legit", false);
                    r.quickLbl->setString("Legit");
                    break;
                case StatusQuickKind::Clock12h:
                    on = cfg.getBool("status.clock.twelve_hour", false);
                    r.quickLbl->setString("12h");
                    break;
                case StatusQuickKind::MessageText:
                    on = true;
                    r.quickLbl->setString("Text");
                    break;
                default:
                    break;
            }
            paintChipBg(r.quickBg, 42.0f, 19.0f,
                        on ? aurora::blend(aurora::card(), acc, 0.22f) : ccColor3B{36, 38, 56},
                        on ? 235 : 210,
                        on ? acc : aurora::borderSubtle(), 210);
            r.quickLbl->setColor(on ? aurora::bg() : aurora::text());
        }
    }

    void refreshAllBadges() {
        for (auto& r : m_rows) {
            updateRowBadges(r);
        }
    }

    void updateDragAtWorldPos(CCPoint worldPt) {
        if (m_dragIdx < 0 || m_dragIdx >= static_cast<int>(m_rows.size())) return;
        CCPoint localPt = this->convertToNodeSpace(worldPt);
        float totalH = this->getContentSize().height;
        float maxBottom = std::max(0.0f, totalH - kRowH);
        float newBottomY = std::clamp(localPt.y + m_dragOffsetY, 0.0f, maxBottom);

        if (m_rows[m_dragIdx].rowNode) {
            m_rows[m_dragIdx].rowNode->setPositionY(newBottomY);
        }

        float dragCenterY = newBottomY + kRowH * 0.5f;
        int n = static_cast<int>(m_rows.size());
        int targetIdx = std::clamp(static_cast<int>(std::floor((totalH - dragCenterY) / kRowPitch)), 0, n - 1);

        if (targetIdx != m_dragIdx) {
            int step = (targetIdx > m_dragIdx) ? 1 : -1;
            while (m_dragIdx != targetIdx) {
                int nextIdx = m_dragIdx + step;
                std::swap(m_rows[m_dragIdx], m_rows[nextIdx]);
                auto& displaced = m_rows[m_dragIdx];
                if (displaced.rowNode) {
                    displaced.rowNode->stopAllActions();
                    displaced.rowNode->runAction(CCEaseSineOut::create(
                        CCMoveTo::create(0.09f, {0.0f, slotBottomY(m_dragIdx)})
                    ));
                }
                m_dragIdx = nextIdx;
            }
            saveOrderToConfig();
        }
    }

    void update(float dt) override {
        if (m_dragIdx == -1 || !m_scroll || !m_scroll->m_contentLayer) return;
        if (!isEffectivelyVisible() || !isMainMenuTopModal()) {
            m_dragIdx = -1;
            m_dragTouchId = -1;
            return;
        }

        CCPoint inScroll = m_scroll->convertToNodeSpace(m_lastTouchWorld);
        float viewH = m_scroll->getContentSize().height;
        float contentH = m_scroll->m_contentLayer->getContentSize().height;
        if (contentH <= viewH + 1.0f) return;

        float scrollDelta = 0.0f;
        constexpr float kEdgeZone = 22.0f;
        constexpr float kScrollSpeed = 165.0f;

        if (inScroll.y > viewH - kEdgeZone) {
            float factor = std::clamp((inScroll.y - (viewH - kEdgeZone)) / kEdgeZone, 0.25f, 1.0f);
            scrollDelta = -kScrollSpeed * factor * dt; // move contentLayer down to reveal higher items
        } else if (inScroll.y < kEdgeZone) {
            float factor = std::clamp((kEdgeZone - inScroll.y) / kEdgeZone, 0.25f, 1.0f);
            scrollDelta = kScrollSpeed * factor * dt; // move contentLayer up to reveal lower items
        }

        if (std::abs(scrollDelta) > 0.001f) {
            float curY = m_scroll->m_contentLayer->getPositionY();
            float minY = std::min(0.0f, viewH - contentH);
            float clampedY = std::clamp(curY + scrollDelta, minY, 0.0f);
            if (std::abs(clampedY - curY) > 0.001f) {
                m_scroll->m_contentLayer->setPositionY(clampedY);
                updateDragAtWorldPos(m_lastTouchWorld);
            }
        }
    }

    bool initList(float width, ScrollLayer* scroll) {
        if (!CCNode::init()) return false;
        m_width = width;
        m_scroll = scroll;
        s_activeList = this;

        auto specs = getAllStatusLabelSpecs();
        auto& cfg = Config::get();

        // Sort strictly according to saved .order (fallback to default index)
        std::vector<std::pair<int, StatusLabelSpec>> ordered;
        ordered.reserve(specs.size());
        for (auto& sp : specs) {
            int ord = cfg.getInt(sp.key + ".order", getDefaultStatusOrder(sp.key));
            ordered.emplace_back(ord, std::move(sp));
        }
        std::stable_sort(ordered.begin(), ordered.end(), [](auto const& a, auto const& b) {
            return a.first < b.first;
        });

        int n = static_cast<int>(ordered.size());
        float totalH = static_cast<float>(n) * kRowH + static_cast<float>(std::max(0, n - 1)) * kRowGap;
        this->setContentSize({width, totalH});
        this->setAnchorPoint({0.5f, 0.5f});

        m_rows.clear();
        m_rows.resize(n);

        for (int i = 0; i < n; ++i) {
            RowEntry& row = m_rows[i];
            row.spec = std::move(ordered[i].second);
            std::string const key = row.spec.key;
            std::string const label = row.spec.label;

            auto* menu = CCMenu::create();
            menu->setContentSize({width, kRowH});
            menu->ignoreAnchorPointForPosition(false);
            menu->setAnchorPoint({0.0f, 0.0f});
            menu->setPosition({0.0f, slotBottomY(i)});
            this->addChild(menu, 1);
            row.rowNode = menu;

            bool curVal = cfg.getBool(key, false);
            auto* bg = NineSlice::create("square02b_001.png");
            bg->setContentSize({width - 2.0f, kRowH - 2.0f});
            bg->setColor(getCardBgColor(curVal));
            bg->setOpacity(curVal ? 225 : 175);
            menu->addChildAtPosition(bg, Anchor::Center);
            row.cardBg = bg;

            // Far left: three horizontal lines forming a 12x12 square (≡ drag handle)
            auto* gripContainer = CCNode::create();
            gripContainer->setContentSize({12.0f, 12.0f});
            gripContainer->setAnchorPoint({0.5f, 0.5f});
            gripContainer->setPosition({13.0f, kRowH * 0.5f});
            for (int bIdx = 0; bIdx < 3; ++bIdx) {
                auto* bar = CCLayerColor::create({175, 180, 205, 235}, 12.0f, 2.0f);
                bar->setPosition({0.0f, static_cast<float>(bIdx) * 5.0f});
                gripContainer->addChild(bar);
                row.gripBars[bIdx] = bar;
            }
            menu->addChild(gripContainer, 2);

            // Square checkbox on left
            geode::WeakRef<AxisLabelsReorderList> self(this);
            auto* toggler = CCMenuItemExt::createTogglerWithStandardSprites(0.58f, [self, key](CCMenuItemToggler* sender) {
                bool newVal = !sender->isToggled();
                Config::get().setBool(key, newVal);
                Config::get().markDirty();
                if (auto list = self.lock()) {
                    for (auto& r : list->m_rows) {
                        if (r.spec.key == key) {
                            list->updateRowBadges(r);
                            break;
                        }
                    }
                }
            });
            toggler->toggle(curVal);
            toggler->setPosition({33.0f, kRowH * 0.5f});
            menu->addChild(toggler, 2);
            row.checkbox = toggler;

            // Label name
            if (auto* lbl = aurora::label(label, 2, 11.0f, aurora::text(), 104.0f)) {
                lbl->setAnchorPoint({0.0f, 0.5f});
                lbl->setPosition({45.0f, kRowH * 0.5f});
                menu->addChild(lbl, 2);
            }

            // Tap zone over label name toggles checkbox cleanly
            auto* tapZone = CCNode::create();
            tapZone->setContentSize({108.0f, kRowH - 4.0f});
            geode::WeakRef<CCMenuItemToggler> weakTg(toggler);
            auto* tapBtn = CCMenuItemExt::createSpriteExtra(tapZone, [weakTg](auto) {
                if (auto t = weakTg.lock()) t->activate();
            });
            tapBtn->m_scaleMultiplier = 1.0f;
            tapBtn->setPosition({98.0f, kRowH * 0.5f});
            menu->addChild(tapBtn, 1);

            // ---- Right side: all options for this label ----
            // 1. Gear (Full options popup) at far right (x = width - 12)
            CCSprite* gearSpr = makeIconSprite("axis_ic_settings.png"_spr, 12.0f, getAccentColor());
            if (!gearSpr) {
                gearSpr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn02_001.png");
                if (gearSpr) gearSpr->setScale(0.46f);
            }
            if (gearSpr) {
                auto optsFn = row.spec.extraOptions;
                auto* gearBtn = CCMenuItemExt::createSpriteExtra(gearSpr, [label, optsFn](auto) {
                    openOptionsSubMenu("", label, optsFn);
                });
                gearBtn->setPosition({width - 12.0f, kRowH * 0.5f});
                menu->addChild(gearBtn, 2);
            }

            // 2. Favorite Star (x = width - 27)
            auto* starOff = makeIconSprite("axis_ic_star.png"_spr, 10.5f, {135, 140, 165});
            auto* starOn = makeIconSprite("axis_ic_star_fill.png"_spr, 10.5f, {255, 212, 68});
            if (starOff && starOn) {
                starOff->setOpacity(115);
                auto* favBtn = CCMenuItemExt::createToggler(starOn, starOff, [key, label](CCMenuItemToggler*) {
                    Config::get().toggleFavorite(key, label);
                });
                favBtn->toggle(Config::get().isFavorite(key));
                favBtn->setPosition({width - 27.0f, kRowH * 0.5f});
                menu->addChild(favBtn, 2);
            }

            // 3. Info "!" badge (x = width - 42)
            if (auto* infoSpr = makeIconSprite("axis_ic_info.png"_spr, 10.5f, {175, 182, 212})) {
                infoSpr->setOpacity(200);
                auto* infoBtn = CCMenuItemExt::createSpriteExtra(infoSpr, [label, key](auto) {
                    if (auto* pop = AxisInfoPopup::create(label, getHackDescription(key, label))) {
                        pop->show();
                    }
                });
                infoBtn->setPosition({width - 42.0f, kRowH * 0.5f});
                menu->addChild(infoBtn, 2);
            }

            // 4. Position Pill [TL] (x = width - 65, w = 28) -> 1-tap 3x3 picker
            auto* posBg = cocos2d::CCNode::create();
            posBg->setContentSize({28.0f, 19.0f});
            paintChipBg(posBg, 28.0f, 19.0f, {36, 38, 56}, 220, aurora::borderSubtle(), 210);
            auto* posLbl = aurora::label("TL", 2, 8.2f, aurora::text(), 24.0f);
            if (posLbl) {
                posLbl->setAnchorPoint({0.5f, 0.5f});
                posLbl->setPosition({14.0f, 9.5f});
                posBg->addChild(posLbl, 2);
            }
            row.posBg = posBg;
            row.posLbl = posLbl;
            auto* posBtn = CCMenuItemExt::createSpriteExtra(posBg, [self, label, key](auto) {
                if (auto* pop = AxisPositionPickerPopup::create(label, key + ".pos", [self](int) {
                    if (auto list = self.lock()) list->refreshAllBadges();
                })) {
                    pop->show();
                }
            });
            posBtn->setPosition({width - 65.0f, kRowH * 0.5f});
            menu->addChild(posBtn, 2);

            // 5. Text Align Pill [Auto] (x = width - 99, w = 35) -> 1-tap cycle
            auto* alignBg = cocos2d::CCNode::create();
            alignBg->setContentSize({35.0f, 19.0f});
            paintChipBg(alignBg, 35.0f, 19.0f, {36, 38, 56}, 215, aurora::borderSubtle(), 210);
            auto* alignLbl = aurora::label("Auto", 2, 8.0f, aurora::textDim(), 31.0f);
            if (alignLbl) {
                alignLbl->setAnchorPoint({0.5f, 0.5f});
                alignLbl->setPosition({17.5f, 9.5f});
                alignBg->addChild(alignLbl, 2);
            }
            row.alignBg = alignBg;
            row.alignLbl = alignLbl;
            auto* alignBtn = CCMenuItemExt::createSpriteExtra(alignBg, [self, key](auto) {
                int nextAl = (Config::get().getInt(key + ".align", 0) + 1) % 4;
                Config::get().setInt(key + ".align", nextAl);
                Config::get().markDirty();
                if (auto list = self.lock()) list->refreshAllBadges();
            });
            alignBtn->setPosition({width - 99.0f, kRowH * 0.5f});
            menu->addChild(alignBtn, 2);

            // 6. Quick Label-Specific Pill (x = width - 140, w = 42)
            if (row.spec.quick != StatusQuickKind::None) {
                auto* qBg = cocos2d::CCNode::create();
                qBg->setContentSize({42.0f, 19.0f});
                paintChipBg(qBg, 42.0f, 19.0f, {36, 38, 56}, 210, aurora::borderSubtle(), 210);
                auto* qLbl = aurora::label("", 2, 8.0f, aurora::text(), 38.0f);
                if (qLbl) {
                    qLbl->setAnchorPoint({0.5f, 0.5f});
                    qLbl->setPosition({21.0f, 9.5f});
                    qBg->addChild(qLbl, 2);
                }
                row.quickBg = qBg;
                row.quickLbl = qLbl;

                StatusQuickKind qKind = row.spec.quick;
                auto* qBtn = CCMenuItemExt::createSpriteExtra(qBg, [self, key, qKind](auto) {
                    auto& c = Config::get();
                    if (qKind == StatusQuickKind::Units) {
                        bool nv = !c.getBool(key + ".units", true);
                        c.setBool(key + ".units", nv);
                        c.markDirty();
                        if (auto list = self.lock()) list->refreshAllBadges();
                    } else if (qKind == StatusQuickKind::CheatHideLegit) {
                        bool nv = !c.getBool("status.cheat_indicator.hide_legit", false);
                        c.setBool("status.cheat_indicator.hide_legit", nv);
                        c.markDirty();
                        if (auto list = self.lock()) list->refreshAllBadges();
                    } else if (qKind == StatusQuickKind::Clock12h) {
                        bool nv = !c.getBool("status.clock.twelve_hour", false);
                        c.setBool("status.clock.twelve_hour", nv);
                        c.markDirty();
                        if (auto list = self.lock()) list->refreshAllBadges();
                    } else if (qKind == StatusQuickKind::MessageText) {
                        std::string cur = c.getString("status.message.text", "Axis");
                        if (auto* pop = AxisTextEditPopup::create("Message Text", cur, "Axis", [self](std::string const& txt) {
                            Config::get().setString("status.message.text", txt);
                            Config::get().markDirty();
                            if (auto list = self.lock()) list->refreshAllBadges();
                        })) {
                            pop->show();
                        }
                    }
                });
                qBtn->setPosition({width - 140.0f, kRowH * 0.5f});
                menu->addChild(qBtn, 2);
            }

            updateRowBadges(row);
        }

        this->scheduleUpdate();
        return true;
    }
};

static void refreshLabelsListBadges() {
    AxisLabelsReorderList::refreshActiveRows();
}

static OptionsBuilderFn makeNoclipOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Player 1", "level.noclip.p1");
        b.addToggle("Player 2", "level.noclip.p2");
        b.addToggle("Complete on 0 Deaths", "level.noclip.complete_on_0_deaths");
        b.addToggle("Passable Plat", "level.noclip.passable_plat");
        b.addToggleWithColor("Noclip Tint", "level.noclip.tint", "level.noclip.tint_color");
    };
}

static OptionsBuilderFn makeNoclipLimitsOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Accuracy Limit", "level.noclip_limits.acc_on");
        b.addFloatSlider("Min Accuracy", "level.noclip_limits.acc_limit", 50.0f, 100.0f, 1, "%");
        b.addToggle("Death Limit", "level.noclip_limits.deaths_on");
        b.addIntSlider("Max Deaths", "level.noclip_limits.deaths_limit", 1, 100, "");
    };
}

static OptionsBuilderFn makeNoCollisionOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Hazards", "level.no_collision.hazards");
        b.addToggle("Slopes", "level.no_collision.slopes");
        b.addToggle("Solids", "level.no_collision.solids");
        b.addToggle("Specials", "level.no_collision.specials");
    };
}

static OptionsBuilderFn makeShowHitboxesOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Player Box", "level.show_hitboxes.player");
        b.addToggle("Player Rotated", "level.show_hitboxes.player_rot");
        b.addToggle("Inner Box", "level.show_hitboxes.player_col");
        b.addToggle("Fill Hitboxes", "level.show_hitboxes.fill");
        b.addToggle("Axis-Aligned Only", "level.show_hitboxes.axis_aligned");
        b.addToggle("Hide Used Objects", "level.show_hitboxes.hide_used");
        b.addToggleWithColor("Solids", "level.show_hitboxes.solids", "level.show_hitboxes.solids_color");
        b.addToggleWithColor("Hazards", "level.show_hitboxes.hazards", "level.show_hitboxes.hazards_color");
        b.addToggleWithColor("Passable", "level.show_hitboxes.passable", "level.show_hitboxes.passable_color");
        b.addToggleWithColor("Specials", "level.show_hitboxes.specials", "level.show_hitboxes.specials_color");
        b.addFloatSlider("Opacity", "level.show_hitboxes.opacity", 5.0f, 100.0f, 0, "%");
        b.addFloatSlider("Stroke Size", "level.show_hitboxes.stroke", 0.25f, 5.0f, 2, "");
    };
}

static OptionsBuilderFn makeShowHitboxesOnDeathOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Show with Noclip", "level.show_hitboxes_on_death.noclip");
        b.addToggle("Show Death Object", "level.show_hitboxes_on_death.death_obj");
        b.addToggle("Allow Hitbox Trail", "level.show_hitboxes_on_death.trail");
    };
}

static OptionsBuilderFn makeShowHitboxesTrailOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Always in Editor", "level.show_hitboxes_trail.always_in_editor");
        b.addToggle("Require Hitboxes", "level.show_hitboxes_trail.require_hitboxes");
        b.addToggle("Uncapped Editor", "level.show_hitboxes_trail.uncapped_editor");
        b.addToggle("Highlight Half-Ticks", "level.show_hitboxes_trail.highlight_halfticks");
        b.addIntSlider("Trail Length", "level.show_hitboxes_trail.max_draw", 10, 1200, "");
        b.addFloatSlider("Trail Opacity", "level.show_hitboxes_trail.opacity", 5.0f, 100.0f, 0, "%");
    };
}

static OptionsBuilderFn makeShowLayoutOptions() {
    return [](MobileContentBuilder& b) {
        // Colour only: a layout mode is about the colour of each layer, not about
        // switching the layer off. The per-layer booleans keep their default (on) and
        // are raised again when a colour is picked, so a layer hidden from an older
        // build comes back with its colour instead of leaving a dead swatch.
        b.snapshotBool("level.show_layout.bg");
        b.snapshotBool("level.show_layout.ground");
        b.snapshotBool("level.show_layout.mg");
        b.snapshotBool("level.show_layout.obj");
        b.addColor("Background", "level.show_layout.bg_color",
                   [] { applyHackToggle("level.show_layout.bg", true); });
        b.addColor("Ground", "level.show_layout.ground_color",
                   [] { applyHackToggle("level.show_layout.ground", true); });
        b.addColor("Middle Ground", "level.show_layout.mg_color",
                   [] { applyHackToggle("level.show_layout.mg", true); });
        b.addColor("Objects", "level.show_layout.obj_color",
                   [] { applyHackToggle("level.show_layout.obj", true); });
    };
}

static OptionsBuilderFn makeShowTrajectoryOptions() {
    return [](MobileContentBuilder& b) {
        b.addIntSlider("Iterations", "level.show_trajectory.iterations", 10, 1200, "");
        b.addFloatSlider("Thickness", "level.show_trajectory.thickness", 0.5f, 5.0f, 1, "x");
        b.addToggle("Player 1", "level.show_trajectory.p1");
        b.addToggle("Player 2", "level.show_trajectory.p2");
        b.addToggle("End Hitbox", "level.show_trajectory.hitbox");
        b.addColor("Hold Color", "level.show_trajectory.hold_color");
        b.addColor("Release Color", "level.show_trajectory.release_color");
    };
}

static OptionsBuilderFn makeStartPosOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("On-Screen Arrows", "level.startpos_switcher.classic_ui");
        b.addToggle("Hide HUD", "level.startpos_switcher.hide_ui");
        b.addToggle("Allow in Rated", "level.startpos_switcher.allow_rated");
        b.addToggle("Disable in Practice", "level.startpos_switcher.disable_practice");
        b.addToggle("Switch on Death", "level.startpos_switcher.switch_after_death");
        b.addFloatSlider("Switcher Scale", "level.startpos_switcher.ui_scale", 0.4f, 2.5f, 2, "x");
        b.addSplitButtons(
            "Prev StartPos", [] { hacks::switchStartPosDelta(-1); },
            "Next StartPos", [] { hacks::switchStartPosDelta(1); }
        );
    };
}

static OptionsBuilderFn makeSmartStartPosOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Gamemode", "level.smart_startpos.gamemode");
        b.addToggle("Speed", "level.smart_startpos.speed");
        b.addToggle("Size", "level.smart_startpos.size");
        b.addToggle("Mirror", "level.smart_startpos.mirror");
    };
}

static OptionsBuilderFn makeAutoClickerOptions() {
    return [](MobileContentBuilder& b) {
        b.addIntSlider("Hold Frames", "level.auto_clicker.hold", 1, 60);
        b.addIntSlider("Release Frames", "level.auto_clicker.release", 1, 60);
        b.addIntSlider("Offset Frames", "level.auto_clicker.offset", 0, 120);
        b.addCycle("Target", "level.auto_clicker.mode", {"Both", "Player 1", "Player 2"});
    };
}

static OptionsBuilderFn makeAutoKillOptions() {
    return [](MobileContentBuilder& b) {
        b.addFloatSlider("Classic %", "level.auto_kill.classic_pct", 1.0f, 100.0f, 1, "%");
        b.addFloatSlider("Platformer (s)", "level.auto_kill.plat_time", 1.0f, 300.0f, 1, "s");
    };
}

static OptionsBuilderFn makeAutoCoinsOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Coin 1", "level.auto_pickup_coins.coin_0");
        b.addToggle("Coin 2", "level.auto_pickup_coins.coin_1");
        b.addToggle("Coin 3", "level.auto_pickup_coins.coin_2");
    };
}

static OptionsBuilderFn makeHitboxMultOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Scale Hazards", "level.hitbox_mult.hazards");
        b.addFloatSlider("Hazards Mult", "level.hitbox_mult.hazards_val", 0.1f, 3.0f, 2, "x");
        b.addToggle("Scale Saws", "level.hitbox_mult.saws");
        b.addFloatSlider("Saws Mult", "level.hitbox_mult.saws_val", 0.1f, 3.0f, 2, "x");
        b.addToggle("Scale Solids", "level.hitbox_mult.solids");
        b.addFloatSlider("Solids Mult", "level.hitbox_mult.solids_val", 0.1f, 3.0f, 2, "x");
    };
}

static OptionsBuilderFn makeRespawnTimeOptions() {
    return [](MobileContentBuilder& b) {
        b.addIntSlider("Delay (ms)", "level.respawn_time.ms", 0, 3000, "ms");
        b.addToggle("Ignore Speedhack", "level.respawn_time.ignore_speedhack");
    };
}

static OptionsBuilderFn makeRandomSeedOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Lock Variance", "level.random_seed.lock_variance");
        b.addIntSlider("Seed", "level.random_seed.seed", 1, 99999);
    };
}

static OptionsBuilderFn makeAccuratePctOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Fix 0% / Precision", "cosmetic.accurate_percentage.better_calc");
        b.addIntSlider("Decimals", "cosmetic.accurate_percentage.decimals", 0, 6);
    };
}

static OptionsBuilderFn makeWavePulseOptions() {
    return [](MobileContentBuilder& b) {
        b.addFloatSlider("Pulse Size", "cosmetic.wave_pulse_size.mult", 0.0f, 5.0f, 2, "x");
    };
}

static OptionsBuilderFn makeTrailCuttingOptions() {
    return [](MobileContentBuilder& b) {
        b.addFloatSlider("Cut Rate", "cosmetic.trail_cutting.rate", 0.1f, 5.0f, 2, "x");
    };
}

static OptionsBuilderFn makeCbfOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Click on Steps", "level.cbf.click_on_steps", nullptr, [](bool) {
            hacks::syncCBFSettings();
        });
    };
}

static OptionsBuilderFn makeFrameStepperOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Floating Step Button", "level.frame_stepper.floating_btn");
        b.addToggle("Hold to Advance", "level.frame_stepper.hold_advance");
    };
}

static OptionsBuilderFn makeInputBufferOptions() {
    return [](MobileContentBuilder& b) {
        b.addCycle("Window", "level.input_buffer.window_tier",
                   {"2 ticks", "4 ticks", "8 ticks", "16 ticks", "Custom"},
                   [](int idx) {
                       static constexpr int kTicks[] = {2, 4, 8, 16};
                       if (idx >= 0 && idx < 4) {
                           Config::get().setInt("level.input_buffer.window", kTicks[idx]);
                           Config::get().markDirty();
                           Config::get().syncFastCache();
                       }
                   });
        b.addIntSlider("Custom Ticks", "level.input_buffer.window", 2, 32, "t");
        b.addCycle("On Ground", "level.input_buffer.ground", {"Off", "Landing + Predict"});
        b.addCycle("In Flight", "level.input_buffer.flight", {"Off", "Min Hold", "Predictive"});
        b.addNote("Input assist: runs made with this on do not count for leaderboards.");
    };
}

static std::vector<SearchableHack> getAllSearchableHacks() {
    std::vector<SearchableHack> hacks = {
        // Level (working Android gameplay features only)
        {"Level", "Noclip", "level.noclip", makeNoclipOptions()},
        {"Level", "Input Buffer", "level.input_buffer", makeInputBufferOptions()},
        {"Level", "Show Hitboxes", "level.show_hitboxes", makeShowHitboxesOptions()},
        {"Level", "Noclip Limits", "level.noclip_limits", makeNoclipLimitsOptions()},
        {"Level", "Hitboxes on Death", "level.show_hitboxes_on_death", makeShowHitboxesOnDeathOptions()},
        {"Level", "Show Hitbox Trail", "level.show_hitboxes_trail", makeShowHitboxesTrailOptions()},
        {"Level", "No Collision", "level.no_collision", makeNoCollisionOptions()},
        {"Level", "Click Between Frames", "level.cbf", makeCbfOptions(), [](bool) { hacks::syncCBFSettings(); }},
        {"Level", "StartPos Switcher", "level.startpos_switcher", makeStartPosOptions()},
        {"Level", "Smart StartPos", "level.smart_startpos", makeSmartStartPosOptions()},
        {"Level", "Jump Hack", "level.jump_hack", nullptr},
        {"Level", "Instant Complete", "level.instant_complete", nullptr},
        {"Level", "Practice Music", "level.practice_music", nullptr},
        {"Level", "0% Practice Complete", "level.0_practice_complete", nullptr},
        {"Level", "Collect Coins in Practice", "level.collect_coins_practice", nullptr},
        {"Level", "No Checkpoint Limit", "level.checkpoint_limit_bypass", nullptr},
        {"Level", "All Modes Platformer", "level.all_modes_platformer", nullptr},
        {"Level", "Force Platformer", "level.force_platformer", nullptr},
        {"Level", "Auto Song Download", "level.auto_song_download", nullptr},
        {"Level", "Auto Pickup Coins", "level.auto_pickup_coins", makeAutoCoinsOptions()},
        {"Level", "Show Layout", "level.show_layout", makeShowLayoutOptions()},
        {"Level", "Show Trajectory", "level.show_trajectory", makeShowTrajectoryOptions()},
        {"Level", "Show Triggers", "level.show_triggers", nullptr},
        {"Level", "Hitbox Multiplier", "level.hitbox_multiplier", makeHitboxMultOptions()},
        {"Level", "Frame Stepper", "level.frame_stepper", makeFrameStepperOptions()},
        {"Level", "Auto Clicker", "level.auto_clicker", makeAutoClickerOptions()},
        {"Level", "Auto Kill", "level.auto_kill", makeAutoKillOptions()},
        {"Level", "Respawn Time", "level.respawn_time", makeRespawnTimeOptions()},
        {"Level", "Random Seed", "level.random_seed", makeRandomSeedOptions()},
        {"Level", "Force Ice", "level.force_ice", [](MobileContentBuilder& b) { b.addToggle("Disable Ice", "level.force_ice.disable"); }},
        {"Level", "Shipcopter", "level.shipcopter", nullptr},
        {"Level", "Pause During Complete", "level.pause_during_complete", nullptr},
        {"Level", "Allow Pause Buffering", "level.allow_pause_buffering", nullptr},
        {"Level", "Replay Last Checkpoint", "level.replay_last_checkpoint", nullptr},
        {"Level", "Confirm Exit", "level.confirm_exit", nullptr},
        {"Level", "Confirm Reset", "level.confirm_reset", nullptr},
        {"Level", "Confirm Full Reset", "level.confirm_full_reset", nullptr},
        {"Level", "Confirm Practice", "level.confirm_practice", nullptr},
        {"Level", "Confirm Normal", "level.confirm_normal", nullptr},

        // Cosmetic
        {"Cosmetic", "Accurate Percentage", "cosmetic.accurate_percentage", makeAccuratePctOptions()},
        {"Cosmetic", "Show Total Attempts", "cosmetic.show_total_attempts", nullptr},
        {"Cosmetic", "Solid Wave Trail", "cosmetic.solid_wave_trail", nullptr},
        {"Cosmetic", "Wave Pulse Size", "cosmetic.wave_pulse_size", makeWavePulseOptions()},
        {"Cosmetic", "No Wave Pulse", "cosmetic.no_wave_pulse", nullptr},
        {"Cosmetic", "No Wave Trail", "cosmetic.no_wave_trail", nullptr},
        {"Cosmetic", "No Trail Behind Wave", "cosmetic.no_trail_behind_wave", nullptr},
        {"Cosmetic", "No Trail", "cosmetic.no_trail", nullptr},
        {"Cosmetic", "Trail Always On", "cosmetic.trail_always_on", nullptr},
        {"Cosmetic", "Trail Cutting", "cosmetic.trail_cutting", makeTrailCuttingOptions()},
        {"Cosmetic", "No Particles", "cosmetic.no_particles", nullptr},
        {"Cosmetic", "No Glow", "cosmetic.no_glow", nullptr},
        {"Cosmetic", "No Shaders", "cosmetic.no_shaders", nullptr},
        {"Cosmetic", "No Pulse", "cosmetic.no_pulse", nullptr},
        {"Cosmetic", "No Shake", "cosmetic.no_shake", nullptr},
        {"Cosmetic", "No Mirror", "cosmetic.no_mirror", nullptr},
        {"Cosmetic", "No Camera Zoom", "cosmetic.no_camera_zoom", nullptr},
        {"Cosmetic", "No Death Effect", "cosmetic.no_death_effect", nullptr},
        {"Cosmetic", "No Respawn Flash", "cosmetic.no_respawn_flash", nullptr},
        {"Cosmetic", "No Spider Dash", "cosmetic.no_spider_dash", nullptr},
        {"Cosmetic", "No Ghost Trail", "cosmetic.no_ghost_trail", nullptr},
        {"Cosmetic", "No Orb Ring", "cosmetic.no_orb_ring", nullptr},
        {"Cosmetic", "No Portal Circle", "cosmetic.no_portal_circle", nullptr},
        {"Cosmetic", "No Portal Lightning", "cosmetic.no_portal_lightning", nullptr},
        {"Cosmetic", "No Dash Fire", "cosmetic.no_dash_fire", nullptr},
        {"Cosmetic", "No Robot Fire", "cosmetic.no_robot_fire", nullptr},
        {"Cosmetic", "No Swing Fire", "cosmetic.no_swing_fire", nullptr},
        {"Cosmetic", "No New Best Popup", "cosmetic.no_new_best_popup", nullptr},
        {"Cosmetic", "Hide Player", "cosmetic.hide_player", nullptr},
        {"Cosmetic", "Player on Top", "cosmetic.player_on_top", nullptr},
        {"Cosmetic", "Player 1 on Top", "cosmetic.player_1_on_top", nullptr},
        {"Cosmetic", "StartPos Reset Camera", "cosmetic.startpos_reset_camera", nullptr},
        {"Cosmetic", "Stop Triggers on Death", "cosmetic.stop_triggers_on_death", nullptr},
        {"Cosmetic", "Hide Pause Button", "cosmetic.hide_pause_button", nullptr},

        // Speed / TPS
        {"Speed/TPS", "Speedhack", "speedhack.enabled", nullptr},
        {"Speed/TPS", "Gameplay Only", "speedhack.gameplay_only", nullptr},
        {"Speed/TPS", "Speedhack Audio", "speedhack.audio", nullptr},
        {"Speed/TPS", "Classic Mode", "speedhack.classic", nullptr},
        {"Speed/TPS", "Physics TPS", "display.physics_tps", nullptr},

        // Bypass
        {"Bypass", "Unlock Icons", "bypass.unlock_icons", nullptr},
        {"Bypass", "Main Levels", "bypass.main_levels", nullptr},
        {"Bypass", "Music Customiser", "bypass.music_unlocker", nullptr},
        {"Bypass", "Slider Limit", "bypass.slider_limit", nullptr},
        {"Bypass", "Text Length", "bypass.text_length", nullptr},
        {"Bypass", "Challenge Level", "bypass.challenge", nullptr},
        {"Bypass", "Keymaster", "bypass.keymaster", nullptr},
        {"Bypass", "Treasure Room", "bypass.treasure_room", nullptr},
        {"Bypass", "Unlock Shops", "bypass.unlock_shops", nullptr},
        {"Bypass", "Unlock Vaults", "bypass.unlock_vaults", nullptr},

        // Creator
        {"Creator", "Copy Hack", "creator.copy_hack", nullptr},
        {"Creator", "Verify Hack", "creator.verify_hack", nullptr},
        {"Creator", "Level Edit", "creator.level_edit", nullptr},
        {"Creator", "No Copy Mark", "creator.no_c_mark", nullptr},
        {"Creator", "Custom Object Bypass", "creator.custom_object_bypass", nullptr},
        {"Creator", "Default Song Bypass", "creator.default_song_bypass", nullptr},
        {"Creator", "Free Scroll", "creator.free_scroll", nullptr},
        {"Creator", "Hide Editor UI", "creator.hide_ui", nullptr},
        {"Creator", "Hide Grid", "creator.hide_grid", nullptr},
        {"Creator", "Smooth Editor Trail", "creator.smooth_editor_trail", nullptr},
        {"Creator", "Toolbox Button Bypass", "creator.toolbox_button_bypass", nullptr},

        // Labels + Settings
        {"Labels", "Hide Labels", "status.hide", nullptr},
        {"Labels", "Hide Rec Label", "status.hide_recording_label", nullptr},

        // Universal & Settings
        {"Settings", "Safe Mode", "cheat_safety.safe_mode", nullptr},
        {"Settings", "Auto Safe Mode", "cheat_safety.auto_safe_mode", nullptr},
        {"Settings", "Safe Mode Popup", "cheat_safety.safe_mode_popup", nullptr},
        {"Settings", "Allow Low Volume", "universal.allow_low_volume", nullptr},
        {"Settings", "Compact Lists", "universal.compact_lists", nullptr},
        {"Settings", "Fast Chests", "universal.fast_chests", nullptr},
        {"Settings", "Main Menu Play", "universal.main_menu_play", nullptr},
        {"Settings", "No Music Fade Out", "universal.no_music_fade_out", nullptr},
        {"Settings", "No Transition", "universal.no_transition", nullptr},
        {"Settings", "Transparent Lists", "universal.transparent_lists", nullptr},
    };
    for (auto const& sp : getAllStatusLabelSpecs()) {
        hacks.push_back({"Labels", sp.label, sp.key, sp.extraOptions, nullptr});
    }
    return hacks;
}

// ============================================================================
// Rich option popup bridge (used by the new MobileShell.cpp shell)
// ============================================================================
static OptionsBuilderFn hackOptionsBuilder(std::string const& key) {
    OptionsBuilderFn builder = nullptr;
    if (key == "level.noclip") builder = makeNoclipOptions();
    else if (key == "level.input_buffer") builder = makeInputBufferOptions();
    else if (key == "level.noclip_limits") builder = makeNoclipLimitsOptions();
    else if (key == "level.no_collision") builder = makeNoCollisionOptions();
    else if (key == "level.show_hitboxes") builder = makeShowHitboxesOptions();
    else if (key == "level.show_hitboxes_on_death") builder = makeShowHitboxesOnDeathOptions();
    else if (key == "level.show_hitboxes_trail") builder = makeShowHitboxesTrailOptions();
    else if (key == "level.show_layout") builder = makeShowLayoutOptions();
    else if (key == "level.show_trajectory") builder = makeShowTrajectoryOptions();
    else if (key == "level.startpos_switcher") builder = makeStartPosOptions();
    else if (key == "level.smart_startpos") builder = makeSmartStartPosOptions();
    else if (key == "level.auto_clicker") builder = makeAutoClickerOptions();
    else if (key == "level.auto_kill") builder = makeAutoKillOptions();
    else if (key == "level.auto_pickup_coins") builder = makeAutoCoinsOptions();
    else if (key == "level.hitbox_multiplier") builder = makeHitboxMultOptions();
    else if (key == "level.respawn_time") builder = makeRespawnTimeOptions();
    else if (key == "level.random_seed") builder = makeRandomSeedOptions();
    else if (key == "level.cbf") builder = makeCbfOptions();
    else if (key == "level.frame_stepper") builder = makeFrameStepperOptions();
    else if (key == "cosmetic.accurate_percentage") builder = makeAccuratePctOptions();
    else if (key == "cosmetic.wave_pulse_size") builder = makeWavePulseOptions();
    else if (key == "cosmetic.trail_cutting") builder = makeTrailCuttingOptions();
    else if (key == "level.force_ice") {
        builder = [](MobileContentBuilder& b) {
            b.addToggle("Disable Ice", "level.force_ice.disable");
        };
    }
    else if (key == "status.labels") builder = labelsOptionsBuilder;
    else {
        // Every HUD label with real per-label options opens its own sheet from the
        // shell's Labels section through the same registry.
        for (auto const& sp : getAllStatusLabelSpecs()) {
            if (sp.key == key && sp.hasOptions) {
                builder = sp.extraOptions;
                break;
            }
        }
    }

    return builder;
}

void openHackOptionsPopupImpl(std::string const& key, std::string const& title) {
    auto builder = hackOptionsBuilder(key);
    if (!builder) {
        hacks::showQuickToast("No extra options for this module", hacks::ToastIcon::Info, 0.8f);
        return;
    }
    openOptionsSubMenu(key, title, builder);
}

// ============================================================================
// AxisDetectMacrosPopup: Interactive Picker for External Bot Macros
// ============================================================================
class AxisDetectMacrosPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisDetectMacrosPopup* create(std::function<void()> onImported) {
        if (isPopupTypeOpen<AxisDetectMacrosPopup>()) return nullptr;
        auto* ret = new AxisDetectMacrosPopup();
        if (ret && ret->initDetect(std::move(onImported))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        disableInteractiveSubtree(this);
        Popup::onClose(sender);
    }

protected:
    ScrollLayer* m_scroll = nullptr;
    CCLabelBMFont* m_countLbl = nullptr;
    std::function<void()> m_onImported;
    bool m_closing = false;
    bool m_closed = false;

    static CCMenuItemSpriteExtra* makeBtn(
        float w,
        float h,
        std::string const& text,
        ccColor3B bgCol,
        ccColor3B fgCol,
        std::function<void()> cb
    ) {
        auto* spr = NineSlice::create("square02b_001.png");
        spr->setContentSize({w, h});
        spr->setColor(bgCol);
        spr->setOpacity(235);
        auto* lbl = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        lbl->limitLabelWidth(w - 10.0f, 0.31f, 0.14f);
        lbl->setColor(fgCol);
        spr->addChildAtPosition(lbl, Anchor::Center);
        return CCMenuItemExt::createSpriteExtra(spr, [cb = std::move(cb)](auto) {
            geode::Loader::get()->queueInMainThread([cb]() {
                if (cb) cb();
            });
        });
    }

    void rebuildList() {
        if (m_closing || !m_scroll) return;
        disableInteractiveSubtree(m_scroll->m_contentLayer);
        m_scroll->m_contentLayer->removeAllChildren();

        auto entries = hacks::detectAllGameMacros();
        if (m_countLbl) {
            m_countLbl->setString(fmt::format("({} found)", entries.size()).c_str());
        }

        float rowW = m_scroll->getContentWidth() - 4.0f;
        if (entries.empty()) {
            auto* emptyRow = CCNode::create();
            emptyRow->setContentSize({rowW, 86.0f});
            auto* lbl = CCLabelBMFont::create(
                "No compatible external macros found.\n(Supports .cml, .gdr, .gdr2, .slc, .pf, .json, .txt)",
                "chatFont.fnt"
            );
            lbl->setAlignment(CCTextAlignment::kCCTextAlignmentCenter);
            lbl->setScale(0.62f);
            lbl->setColor({175, 180, 205});
            emptyRow->addChildAtPosition(lbl, Anchor::Center);
            m_scroll->m_contentLayer->addChild(emptyRow);
        } else {
            auto acc = getAccentColor();
            geode::WeakRef<AxisDetectMacrosPopup> self(this);
            for (auto const& entry : entries) {
                auto* menu = CCMenu::create();
                menu->setContentSize({rowW, 38.0f});

                auto* bg = NineSlice::create("square02b_001.png");
                bg->setContentSize({rowW, 36.0f});
                bg->setColor(getCardBgColor(entry.alreadyImported));
                bg->setOpacity(entry.alreadyImported ? 220 : 175);
                menu->addChildAtPosition(bg, Anchor::Center);

                std::string badgeTxt = fmt::format("[{}]", entry.botTag);
                if (entry.isAutosave) badgeTxt += " [Auto]";
                auto* tagLbl = CCLabelBMFont::create(badgeTxt.c_str(), "bigFont.fnt");
                tagLbl->setAnchorPoint({0.0f, 0.5f});
                tagLbl->setScale(0.24f);
                tagLbl->setColor(acc);
                bg->addChildAtPosition(tagLbl, Anchor::TopLeft, {8.0f, -10.5f});

                float tagW = tagLbl->getContentSize().width * tagLbl->getScaleX();
                float titleMaxW = std::max(70.0f, rowW - 88.0f - tagW - 18.0f);
                std::string titleTxt = entry.displayName;
                if (entry.alreadyImported) titleTxt += " (Saved)";
                auto* titleLbl = CCLabelBMFont::create(titleTxt.c_str(), "bigFont.fnt");
                titleLbl->setAnchorPoint({0.0f, 0.5f});
                titleLbl->limitLabelWidth(titleMaxW, 0.30f, 0.14f);
                titleLbl->setColor({244, 245, 252});
                bg->addChildAtPosition(titleLbl, Anchor::TopLeft, {8.0f + tagW + 5.0f, -10.5f});

                std::string subTxt = fmt::format("{} inputs", entry.inputCount);
                if (!entry.levelName.empty()) {
                    subTxt += " | " + entry.levelName;
                }
                if (!entry.fileName.empty() && entry.fileName != entry.displayName) {
                    subTxt += " | " + entry.fileName;
                }
                auto* subLbl = CCLabelBMFont::create(subTxt.c_str(), "chatFont.fnt");
                subLbl->setAnchorPoint({0.0f, 0.5f});
                subLbl->limitLabelWidth(rowW - 94.0f, 0.58f, 0.25f);
                subLbl->setColor({178, 184, 206});
                bg->addChildAtPosition(subLbl, Anchor::BottomLeft, {8.0f, 9.5f});

                std::string btnTxt = entry.alreadyImported ? "Load" : "Import";
                ccColor3B btnBg = entry.alreadyImported ? ccColor3B{54, 140, 96} : acc;
                ccColor3B btnFg = entry.alreadyImported ? ccColor3B{255, 255, 255} : ccColor3B{20, 20, 34};
                auto* impBtn = makeBtn(64.0f, 22.0f, btnTxt, btnBg, btnFg, [self, entry] {
                    auto p = self.lock();
                    if (!p || p->isClosing()) return;
                    if (hacks::importDetectedMacro(entry, "", true, true)) {
                        if (p->m_onImported) p->m_onImported();
                        p->rebuildList();
                    }
                });
                menu->addChildAtPosition(impBtn, Anchor::Right, {-38.0f, 0.0f});

                m_scroll->m_contentLayer->addChild(menu);
            }
        }

        m_scroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
        m_scroll->scrollToTop();
    }

    bool initDetect(std::function<void()> onImported) {
        if (!Popup::init(420.0f, 272.0f)) return false;
        m_onImported = std::move(onImported);

        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        auto acc = getAccentColor();
        auto bgCol = getPanelBgColor();
        auto subCol = getSubPanelBgColor();

        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{2.5f, 2.5f});
        border->setColor(acc);
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* panel = NineSlice::create("square02b_001.png");
        panel->setContentSize(m_size);
        panel->setColor(bgCol);
        m_mainLayer->addChildAtPosition(panel, Anchor::Center);

        auto* topMenu = CCMenu::create();
        topMenu->setContentSize({m_size.width, 32.0f});
        m_mainLayer->addChildAtPosition(topMenu, Anchor::Top, {0.0f, -16.0f});

        if (auto* srchIc = makeIconSprite("axis_ic_search.png"_spr, 14.0f, acc)) {
            topMenu->addChildAtPosition(srchIc, Anchor::Left, {18.0f, 0.0f});
        }
        auto* titleLbl = CCLabelBMFont::create("Detected Macros", "bigFont.fnt");
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        titleLbl->setScale(0.44f);
        titleLbl->setColor({245, 246, 252});
        topMenu->addChildAtPosition(titleLbl, Anchor::Left, {32.0f, 0.0f});

        m_countLbl = CCLabelBMFont::create("(0 found)", "chatFont.fnt");
        m_countLbl->setAnchorPoint({0.0f, 0.5f});
        m_countLbl->setScale(0.62f);
        m_countLbl->setColor({180, 185, 208});
        topMenu->addChildAtPosition(m_countLbl, Anchor::Left, {178.0f, 0.0f});

        geode::WeakRef<AxisDetectMacrosPopup> self(this);
        auto* refreshBtn = makeBtn(62.0f, 20.0f, "Refresh", getCardBgColor(false), {242, 244, 252}, [self] {
            if (auto p = self.lock(); p && !p->isClosing()) p->rebuildList();
        });
        topMenu->addChildAtPosition(refreshBtn, Anchor::Right, {-62.0f, 0.0f});

        auto* closeBg = NineSlice::create("square02b_001.png");
        closeBg->setContentSize({20.0f, 20.0f});
        closeBg->setColor({175, 50, 75});
        if (auto* xIc = makeIconSprite("axis_ic_x.png"_spr, 12.0f, {255, 255, 255})) {
            closeBg->addChildAtPosition(xIc, Anchor::Center);
        }
        auto* closeBtn = CCMenuItemExt::createSpriteExtra(closeBg, [self](auto) {
            if (auto p = self.lock(); p && !p->isClosing()) {
                safeClosePopupDeferred(p.data());
            }
        });
        topMenu->addChildAtPosition(closeBtn, Anchor::Right, {-14.0f, 0.0f});

        auto* hintLbl = CCLabelBMFont::create(
            "Choose a macro to import & load into Axis (.cml, .gdr, .gdr2, .slc, .pf, .json, .txt)",
            "chatFont.fnt"
        );
        hintLbl->setScale(0.55f);
        hintLbl->setColor({175, 182, 205});
        m_mainLayer->addChildAtPosition(hintLbl, Anchor::Top, {0.0f, -35.0f});

        constexpr float kListW = 400.0f;
        constexpr float kListH = 216.0f;
        auto* listBg = NineSlice::create("square02b_001.png");
        listBg->setContentSize({kListW, kListH});
        listBg->setColor(subCol);
        listBg->setPosition({m_size.width * 0.5f, 10.0f + kListH * 0.5f});
        m_mainLayer->addChild(listBg, 1);

        CCSize scrollSz{kListW - 16.0f, kListH - 8.0f};
        m_scroll = ScrollLayer::create(scrollSz);
        m_scroll->setAnchorPoint({0.0f, 0.0f});
        m_scroll->setStealingTouches(true);
        m_scroll->setCancelTouchLimit(8.0f);
        m_scroll->setPosition({4.0f, 4.0f});
        listBg->addChild(m_scroll, 2);

        auto* sb = Scrollbar::create(m_scroll);
        sb->setPosition({kListW - 6.0f, 4.0f + scrollSz.height * 0.5f});
        listBg->addChild(sb, 3);

        rebuildList();
        return true;
    }
};

// ============================================================================
// AxisMacroPopup: Original Split-Pane Macro Studio (Transport + Inline Library)
// Zero duplicated mod-menu hacks, zero xdBot 3-box clone clutter
// ============================================================================
class AxisMacroPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisMacroPopup* create() {
        auto* ret = new AxisMacroPopup();
        if (ret && ret->initStudio()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    CCLabelBMFont* m_statusLbl = nullptr;
    NineSlice* m_statusBg = nullptr;
    CCLabelBMFont* m_actionsLbl = nullptr;
    CCLabelBMFont* m_fileLbl = nullptr;
    CCLabelBMFont* m_libHeaderLbl = nullptr;
    ScrollLayer* m_libScroll = nullptr;
    bool m_closing = false;
    bool m_closed = false;

    NineSlice* m_segBg[3] = {nullptr, nullptr, nullptr}; // 0=Stop, 1=Rec, 2=Play
    CCLabelBMFont* m_segLbl[3] = {nullptr, nullptr, nullptr};
    CCSprite* m_segIcon[3] = {nullptr, nullptr, nullptr};

    ~AxisMacroPopup() override {
        if (s_activeMacroPopup == this) {
            s_activeMacroPopup = nullptr;
        }
    }

    CCMenuItemSpriteExtra* makeFlatBtn(
        float w,
        float h,
        std::string const& text,
        char const* iconPath,
        ccColor3B bgCol,
        ccColor3B fgCol,
        ccColor3B iconCol,
        std::function<void()> cb
    ) {
        auto* spr = NineSlice::create("square02b_001.png");
        spr->setContentSize({w, h});
        spr->setColor(bgCol);
        spr->setOpacity(235);

        bool hasIcon = false;
        if (auto* ic = makeIconSprite(iconPath, 10.5f, iconCol)) {
            spr->addChildAtPosition(ic, Anchor::Left, {11.0f, 0.0f});
            hasIcon = true;
        }
        auto* lbl = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        lbl->limitLabelWidth(w - (hasIcon ? 26.0f : 10.0f), 0.32f, 0.15f);
        lbl->setColor(fgCol);
        spr->addChildAtPosition(lbl, Anchor::Center, {hasIcon ? 6.0f : 0.0f, 0.0f});

        return CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
            geode::Loader::get()->queueInMainThread([cb]() {
                if (cb) cb();
            });
        });
    }

    void addCompactToggleChip(CCNode* parentMenu, float cx, float cy, float w, float h, std::string const& label, std::string const& key) {
        bool cur = Config::get().getBool(key, false);
        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({w, h});
        bg->setColor(getCardBgColor(cur));
        bg->setOpacity(cur ? 225 : 165);
        bg->setPosition({cx, cy});
        parentMenu->addChild(bg, -1);

        geode::WeakRef<NineSlice> weakBg(bg);
        auto* tg = CCMenuItemExt::createTogglerWithStandardSprites(0.52f, [key, weakBg](CCMenuItemToggler* s) {
            bool nv = !s->isToggled();
            Config::get().setBool(key, nv);
            Config::get().markDirty();
            if (auto b = weakBg.lock()) {
                b->setColor(getCardBgColor(nv));
                b->setOpacity(nv ? 225 : 165);
            }
        });
        tg->toggle(cur);
        tg->setPosition({cx - w * 0.5f + 12.0f, cy});
        parentMenu->addChild(tg, 1);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(w - 26.0f, 0.29f, 0.14f);
        lbl->setColor({236, 238, 248});
        lbl->setPosition({cx - w * 0.5f + 22.0f, cy});
        parentMenu->addChild(lbl, 1);

        auto* hit = CCNode::create();
        hit->setContentSize({w - 4.0f, h});
        geode::WeakRef<CCMenuItemToggler> weakTg(tg);
        auto* tap = CCMenuItemExt::createSpriteExtra(hit, [weakTg](auto) {
            if (auto t = weakTg.lock()) t->activate();
        });
        tap->m_scaleMultiplier = 1.0f;
        tap->setPosition({cx, cy});
        parentMenu->addChild(tap, 0);
    }

    void setReplayMode(int newState) {
        auto& rt = hacks::getRuntimeState();
        rt.continueAfterPlayback = false;
        if (newState == 2) {
            if (rt.replayEvents.empty()) {
                std::string fn = Config::get().getString("replay.filename", "");
                if (!fn.empty()) hacks::loadReplay(fn);
            }
            auto* pl = PlayLayer::get();
            int curF = (pl && pl->m_started && !pl->m_hasCompletedLevel) ? rt.totalFrames : 0;
            rt.replayPlaybackCursor = 0;
            while (rt.replayPlaybackCursor < rt.replayEvents.size() &&
                   rt.replayEvents[rt.replayPlaybackCursor].frame < curF) {
                rt.replayPlaybackCursor++;
            }
        }
        Config::get().setInt("replay.state", newState);
        Config::get().markDirty();
        refreshAll();
    }

    void refreshTransportAndHeader() {
        int st = Config::get().getInt("replay.state", 0); // 0=Idle, 1=Record, 2=Play
        bool isCont = (st == 2 && hacks::getRuntimeState().continueAfterPlayback);
        auto acc = getAccentColor();

        // Top live pill + action count
        if (m_statusLbl && m_statusBg) {
            if (st == 1) {
                m_statusLbl->setString("REC");
                m_statusBg->setColor({190, 52, 76});
            } else if (isCont) {
                m_statusLbl->setString("CONT");
                m_statusBg->setColor({210, 145, 48});
            } else if (st == 2) {
                m_statusLbl->setString("PLAY");
                m_statusBg->setColor({52, 155, 98});
            } else {
                m_statusLbl->setString("IDLE");
                m_statusBg->setColor({58, 60, 82});
            }
        }
        if (m_actionsLbl) {
            size_t count = hacks::getRuntimeState().replayEvents.size();
            if (hacks::isCbfActive()) {
                m_actionsLbl->setString(fmt::format("CBF | {} inputs", count).c_str());
                m_actionsLbl->setColor({140, 235, 195});
            } else {
                m_actionsLbl->setString(fmt::format("{} inputs", count).c_str());
                m_actionsLbl->setColor({180, 185, 208});
            }
        }

        // Segmented bar styling
        for (int i = 0; i < 3; ++i) {
            bool active = (st == i);
            ccColor3B activeBg = acc;
            ccColor3B activeFg{20, 20, 34};
            ccColor3B inactiveIcon = acc;
            if (i == 1) {
                activeBg = {190, 52, 76};
                activeFg = {255, 255, 255};
                inactiveIcon = {235, 95, 115};
            } else if (i == 2) {
                activeBg = {52, 155, 98};
                activeFg = {255, 255, 255};
                inactiveIcon = {110, 230, 155};
            }

            if (m_segBg[i]) {
                m_segBg[i]->setColor(active ? activeBg : ccColor3B{30, 30, 46});
                m_segBg[i]->setOpacity(active ? 245 : 175);
            }
            if (m_segLbl[i]) {
                m_segLbl[i]->setColor(active ? activeFg : ccColor3B{215, 218, 235});
            }
            if (m_segIcon[i]) {
                m_segIcon[i]->setColor(active ? activeFg : inactiveIcon);
            }
        }

        if (m_fileLbl) {
            std::string fn = Config::get().getString("replay.filename", "");
            if (fn.empty()) fn = "axis_replay";
            m_fileLbl->setString(fn.c_str());
            m_fileLbl->limitLabelWidth(148.0f, 0.33f, 0.15f);
        }
    }

    void rebuildLibrary() {
        if (m_closing || !m_libScroll) return;
        disableInteractiveSubtree(m_libScroll->m_contentLayer);
        m_libScroll->m_contentLayer->removeAllChildren();

        auto files = hacks::listReplays();
        std::string cur = Config::get().getString("replay.filename", "");
        if (m_libHeaderLbl) {
            m_libHeaderLbl->setString(fmt::format("Saved Macros ({})", files.size()).c_str());
        }

        float rowW = m_libScroll->getContentWidth() - 4.0f;
        if (files.empty()) {
            auto* emptyRow = CCNode::create();
            emptyRow->setContentSize({rowW, 48.0f});
            auto* lbl = CCLabelBMFont::create("No saved macros yet.\nRecord and tap Save.", "chatFont.fnt");
            lbl->setAlignment(CCTextAlignment::kCCTextAlignmentCenter);
            lbl->setScale(0.66f);
            lbl->setColor({170, 175, 198});
            emptyRow->addChildAtPosition(lbl, Anchor::Center);
            m_libScroll->m_contentLayer->addChild(emptyRow);
        } else {
            auto acc = getAccentColor();
            geode::WeakRef<AxisMacroPopup> self(this);
            for (auto const& f : files) {
                bool sel = (f == cur);
                auto* menu = CCMenu::create();
                menu->setContentSize({rowW, 29.0f});

                auto* bg = NineSlice::create("square02b_001.png");
                bg->setContentSize({rowW, 27.0f});
                bg->setColor(getCardBgColor(sel));
                bg->setOpacity(sel ? 225 : 165);
                menu->addChildAtPosition(bg, Anchor::Center);

                auto* nameLbl = CCLabelBMFont::create(f.c_str(), "bigFont.fnt");
                nameLbl->setAnchorPoint({0.0f, 0.5f});
                nameLbl->limitLabelWidth(rowW - 102.0f, 0.33f, 0.14f);
                nameLbl->setColor(sel ? acc : ccColor3B{242, 244, 252});
                menu->addChildAtPosition(nameLbl, Anchor::Left, {8.0f, 0.0f});

                auto* loadBg = NineSlice::create("square02b_001.png");
                loadBg->setContentSize({38.0f, 20.0f});
                loadBg->setColor(sel ? acc : ccColor3B{48, 49, 72});
                auto* loadLbl = CCLabelBMFont::create("Load", "bigFont.fnt");
                loadLbl->setScale(0.28f);
                loadLbl->setColor(sel ? ccColor3B{20, 20, 34} : ccColor3B{240, 242, 252});
                loadBg->addChildAtPosition(loadLbl, Anchor::Center);
                std::string fname = f;
                auto* loadBtn = CCMenuItemExt::createSpriteExtra(loadBg, [self, fname](auto) {
                    geode::Loader::get()->queueInMainThread([self, fname]() {
                        auto p = self.lock();
                        if (!p || p->isClosing()) return;
                        Config::get().setString("replay.filename", fname);
                        Config::get().markDirty();
                        hacks::loadReplay(fname);
                        p->refreshAll();
                    });
                });
                menu->addChildAtPosition(loadBtn, Anchor::Right, {-66.0f, 0.0f});

                auto* renBg = NineSlice::create("square02b_001.png");
                renBg->setContentSize({20.0f, 20.0f});
                renBg->setColor({55, 58, 88});
                if (auto* pIc = makeIconSprite("axis_ic_pencil.png"_spr, 10.0f, acc)) {
                    renBg->addChildAtPosition(pIc, Anchor::Center);
                }
                auto* renBtn = CCMenuItemExt::createSpriteExtra(renBg, [self, fname](auto) {
                    auto p = self.lock();
                    if (!p || p->isClosing()) return;
                    if (auto* pop = AxisTextEditPopup::create(
                        "Rename Macro",
                        fname,
                        fname,
                        [self, fname](std::string const& newName) {
                            hacks::renameReplay(fname, newName);
                            if (auto pp = self.lock(); pp && !pp->isClosing()) pp->refreshAll();
                        }
                    )) {
                        pop->show();
                    }
                });
                menu->addChildAtPosition(renBtn, Anchor::Right, {-36.0f, 0.0f});

                auto* delBg = NineSlice::create("square02b_001.png");
                delBg->setContentSize({20.0f, 20.0f});
                delBg->setColor({165, 50, 72});
                if (auto* tIc = makeIconSprite("axis_ic_trash_2.png"_spr, 10.5f, {255, 255, 255})) {
                    delBg->addChildAtPosition(tIc, Anchor::Center);
                }
                auto* delBtn = CCMenuItemExt::createSpriteExtra(delBg, [self, fname](auto) {
                    auto p = self.lock();
                    if (!p || p->isClosing()) return;
                    if (auto* pop = AxisConfirmPopup::create(
                        "Delete Macro",
                        fmt::format("Are you sure you want to delete \"{}\"?", fname),
                        "Delete",
                        [self, fname] {
                            Config::get().setString("replay.filename", fname);
                            hacks::deleteCurrentReplay();
                            if (auto pp = self.lock(); pp && !pp->isClosing()) pp->refreshAll();
                        }
                    )) {
                        pop->show();
                    }
                });
                menu->addChildAtPosition(delBtn, Anchor::Right, {-13.0f, 0.0f});

                m_libScroll->m_contentLayer->addChild(menu);
            }
        }

        m_libScroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
        m_libScroll->scrollToTop();
    }

    void refreshAll() {
        if (m_closing) return;
        refreshTransportAndHeader();
        rebuildLibrary();
    }

    bool initStudio() {
        if (!Popup::init(458.0f, 266.0f)) return false;
        s_activeMacroPopup = this;

        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        auto acc = getAccentColor();
        auto bgCol = getPanelBgColor();
        auto subCol = getSubPanelBgColor();

        // Outer frame + main surface (matching Axis dark Mauve aesthetic)
        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{2.5f, 2.5f});
        border->setColor(acc);
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* panel = NineSlice::create("square02b_001.png");
        panel->setContentSize(m_size);
        panel->setColor(bgCol);
        m_mainLayer->addChildAtPosition(panel, Anchor::Center);

        // Top Bar: Logo + Title + Live Mode Pill + Inputs Counter + Close X
        auto* topMenu = CCMenu::create();
        topMenu->setContentSize({m_size.width, 32.0f});
        m_mainLayer->addChildAtPosition(topMenu, Anchor::Top, {0.0f, -16.0f});

        if (auto* botIc = makeIconSprite("axis_ic_bot.png"_spr, 15.0f, acc)) {
            topMenu->addChildAtPosition(botIc, Anchor::Left, {18.0f, 0.0f});
        }
        auto* titleLbl = CCLabelBMFont::create("Macros", "bigFont.fnt");
        titleLbl->setScale(0.50f);
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        titleLbl->setColor({245, 246, 252});
        topMenu->addChildAtPosition(titleLbl, Anchor::Left, {32.0f, 0.0f});

        m_statusBg = NineSlice::create("square02b_001.png");
        m_statusBg->setContentSize({44.0f, 16.0f});
        m_statusLbl = CCLabelBMFont::create("IDLE", "bigFont.fnt");
        m_statusLbl->setScale(0.28f);
        m_statusBg->addChildAtPosition(m_statusLbl, Anchor::Center);
        topMenu->addChildAtPosition(m_statusBg, Anchor::Left, {132.0f, 0.0f});

        m_actionsLbl = CCLabelBMFont::create("0 inputs", "chatFont.fnt");
        m_actionsLbl->setAnchorPoint({0.0f, 0.5f});
        m_actionsLbl->setScale(0.65f);
        m_actionsLbl->setColor({180, 185, 208});
        topMenu->addChildAtPosition(m_actionsLbl, Anchor::Left, {162.0f, 0.0f});

        geode::WeakRef<AxisMacroPopup> self(this);
        auto* closeBg = NineSlice::create("square02b_001.png");
        closeBg->setContentSize({20.0f, 20.0f});
        closeBg->setColor({175, 50, 75});
        if (auto* xIc = makeIconSprite("axis_ic_x.png"_spr, 12.0f, {255, 255, 255})) {
            closeBg->addChildAtPosition(xIc, Anchor::Center);
        }
        auto* closeBtn = CCMenuItemExt::createSpriteExtra(closeBg, [self](auto) {
            auto p = self.lock();
            if (!p || p->isClosing()) return;
            if (s_activeMacroPopup == p.data()) s_activeMacroPopup = nullptr;
            safeClosePopupDeferred(p.data());
        });
        topMenu->addChildAtPosition(closeBtn, Anchor::Right, {-14.0f, 0.0f});

        // ====================================================================
        // LEFT COLUMN: Transport Bar + Active File + Replay Options & Export
        // ====================================================================
        constexpr float kLeftW = 190.0f;
        constexpr float kBodyH = 218.0f;
        auto* leftBg = NineSlice::create("square02b_001.png");
        leftBg->setContentSize({kLeftW, kBodyH});
        leftBg->setColor(subCol);
        leftBg->setPosition({10.0f + kLeftW * 0.5f, 10.0f + kBodyH * 0.5f});
        m_mainLayer->addChild(leftBg, 1);

        auto* leftMenu = CCMenu::create();
        leftMenu->setContentSize({kLeftW, kBodyH});
        leftMenu->setPosition({0.0f, 0.0f});
        leftBg->addChild(leftMenu, 2);

        // 1) Unified 3-Way Segmented Transport (Rec | Stop | Play)
        auto* track = NineSlice::create("square02b_001.png");
        track->setContentSize({kLeftW - 12.0f, 34.0f});
        track->setColor({18, 18, 30});
        track->setPosition({kLeftW * 0.5f, kBodyH - 23.0f});
        leftBg->addChild(track, 1);

        struct SegInfo { int state; char const* label; char const* icon; };
        SegInfo segs[3] = {
            {1, "Rec",  "axis_ic_circle_dot_fill.png"_spr},
            {0, "Stop", "axis_ic_square_fill.png"_spr},
            {2, "Play", "axis_ic_play_fill.png"_spr}
        };
        float segW = 55.0f;
        for (int idx = 0; idx < 3; ++idx) {
            int stVal = segs[idx].state;
            auto* sBg = NineSlice::create("square02b_001.png");
            sBg->setContentSize({segW, 27.0f});
            auto* sIc = makeIconSprite(segs[idx].icon, 10.0f, {255, 255, 255});
            if (sIc) sBg->addChildAtPosition(sIc, Anchor::Left, {10.0f, 0.0f});
            auto* sLbl = CCLabelBMFont::create(segs[idx].label, "bigFont.fnt");
            sLbl->setScale(0.31f);
            sBg->addChildAtPosition(sLbl, Anchor::Center, {6.0f, 0.0f});

            m_segBg[stVal] = sBg;
            m_segIcon[stVal] = sIc;
            m_segLbl[stVal] = sLbl;

            auto* btn = CCMenuItemExt::createSpriteExtra(sBg, [self, stVal](auto) {
                if (auto p = self.lock()) p->setReplayMode(stVal);
            });
            float cx = kLeftW * 0.5f + static_cast<float>(idx - 1) * (segW + 3.0f);
            btn->setPosition({cx, kBodyH - 23.0f});
            leftMenu->addChild(btn);
        }

        // 2) Tappable Filename Pill
        auto* fnBg = NineSlice::create("square02b_001.png");
        fnBg->setContentSize({kLeftW - 12.0f, 26.0f});
        fnBg->setColor(getCardBgColor(false));
        if (auto* penIc = makeIconSprite("axis_ic_pencil.png"_spr, 11.0f, acc)) {
            fnBg->addChildAtPosition(penIc, Anchor::Left, {12.0f, 0.0f});
        }
        m_fileLbl = CCLabelBMFont::create("axis_replay", "bigFont.fnt");
        m_fileLbl->setAnchorPoint({0.0f, 0.5f});
        m_fileLbl->limitLabelWidth(148.0f, 0.33f, 0.15f);
        fnBg->addChildAtPosition(m_fileLbl, Anchor::Left, {24.0f, 0.0f});

        auto* fnBtn = CCMenuItemExt::createSpriteExtra(fnBg, [self](auto) {
            std::string cur = Config::get().getString("replay.filename", "axis_replay");
            if (auto* pop = AxisTextEditPopup::create("Macro Name", cur, "axis_replay", [self](std::string const& s) {
                Config::get().setString("replay.filename", s);
                Config::get().markDirty();
                if (auto p = self.lock()) p->refreshAll();
            })) {
                pop->show();
            }
        });
        fnBtn->setPosition({kLeftW * 0.5f, kBodyH - 61.0f});
        leftMenu->addChild(fnBtn);

        // 3) Save | Continue | Clear Primary Row
        float triW = (kLeftW - 20.0f) / 3.0f;
        auto* saveBtn = makeFlatBtn(triW, 25.0f, "Save", "axis_ic_save.png"_spr, acc, {20, 20, 34}, {20, 20, 34}, [self] {
            if (Config::get().getString("replay.filename", "").empty()) {
                if (auto* pl = PlayLayer::get(); pl && pl->m_level) {
                    Config::get().setString("replay.filename", pl->m_level->m_levelName);
                } else {
                    Config::get().setString("replay.filename", "axis_replay");
                }
            }
            hacks::saveCurrentReplay();
            if (auto p = self.lock()) p->refreshAll();
        });
        saveBtn->setPosition({kLeftW * 0.5f - triW - 4.0f, kBodyH - 94.0f});
        leftMenu->addChild(saveBtn);

        auto* contBtn = makeFlatBtn(triW, 25.0f, "Cont.", "axis_ic_play.png"_spr, getCardBgColor(false), {242, 244, 252}, {235, 165, 58}, [self] {
            hacks::continueSavedReplay();
            if (auto p = self.lock()) p->refreshAll();
        });
        contBtn->setPosition({kLeftW * 0.5f, kBodyH - 94.0f});
        leftMenu->addChild(contBtn);

        auto* clearBtn = makeFlatBtn(triW, 25.0f, "Clear", "axis_ic_eraser.png"_spr, getCardBgColor(false), {242, 244, 252}, acc, [self] {
            hacks::clearCurrentReplay();
            if (auto p = self.lock()) p->refreshAll();
        });
        clearBtn->setPosition({kLeftW * 0.5f + triW + 4.0f, kBodyH - 94.0f});
        leftMenu->addChild(clearBtn);

        // 4) Replay Options (Ignore Inputs + Randomness — no Auto-Save clutter on mobile)
        float halfW = (kLeftW - 16.0f) * 0.5f;
        addCompactToggleChip(leftMenu, kLeftW * 0.5f - halfW * 0.5f - 2.0f, kBodyH - 130.0f, halfW, 25.0f, "Ignore Inputs", "replay.block_inputs");
        addCompactToggleChip(leftMenu, kLeftW * 0.5f + halfW * 0.5f + 2.0f, kBodyH - 130.0f, halfW, 25.0f, "Randomness", "replay.allow_randomness");

        // 5) Export Strip (.json | .gdr)
        auto* jsonBtn = makeFlatBtn(halfW, 25.0f, "Export .json", "axis_ic_file_down.png"_spr, getCardBgColor(false), {242, 244, 252}, acc, [] {
            hacks::convertCurrentReplay(true);
        });
        jsonBtn->setPosition({kLeftW * 0.5f - halfW * 0.5f - 2.0f, kBodyH - 166.0f});
        leftMenu->addChild(jsonBtn);

        auto* gdrBtn = makeFlatBtn(halfW, 25.0f, "Export .gdr", "axis_ic_file_down.png"_spr, getCardBgColor(false), {242, 244, 252}, acc, [] {
            hacks::convertCurrentReplay(false);
        });
        gdrBtn->setPosition({kLeftW * 0.5f + halfW * 0.5f + 2.0f, kBodyH - 166.0f});
        leftMenu->addChild(gdrBtn);

        auto* contHint = CCLabelBMFont::create("Cont.: plays saved macro then records", "chatFont.fnt");
        contHint->setScale(0.54f);
        contHint->setColor({158, 164, 188});
        contHint->setPosition({kLeftW * 0.5f, kBodyH - 196.0f});
        leftBg->addChild(contHint, 2);

        // ====================================================================
        // RIGHT COLUMN: Inline Scrollable Saved Macros Library
        // ====================================================================
        constexpr float kRightW = 240.0f;
        auto* rightBg = NineSlice::create("square02b_001.png");
        rightBg->setContentSize({kRightW, kBodyH});
        rightBg->setColor(subCol);
        rightBg->setPosition({m_size.width - 10.0f - kRightW * 0.5f, 10.0f + kBodyH * 0.5f});
        m_mainLayer->addChild(rightBg, 1);

        if (auto* libIc = makeIconSprite("axis_ic_folder_open.png"_spr, 11.5f, acc)) {
            rightBg->addChildAtPosition(libIc, Anchor::TopLeft, {14.0f, -14.0f});
        }
        m_libHeaderLbl = CCLabelBMFont::create("Saved Macros (0)", "bigFont.fnt");
        m_libHeaderLbl->setAnchorPoint({0.0f, 0.5f});
        m_libHeaderLbl->setScale(0.35f);
        m_libHeaderLbl->setColor(acc);
        rightBg->addChildAtPosition(m_libHeaderLbl, Anchor::TopLeft, {25.0f, -14.0f});

        auto* rightTopMenu = CCMenu::create();
        rightTopMenu->setContentSize({kRightW, 28.0f});
        rightTopMenu->setPosition({kRightW * 0.5f, kBodyH - 14.0f});
        rightBg->addChild(rightTopMenu, 4);

        auto* detectBtn = makeFlatBtn(64.0f, 18.0f, "Detect", "axis_ic_search.png"_spr, getCardBgColor(false), {242, 244, 252}, acc, [self] {
            if (auto* pop = AxisDetectMacrosPopup::create([self] {
                if (auto p = self.lock(); p && !p->isClosing()) p->refreshAll();
            })) {
                pop->show();
            }
        });
        rightTopMenu->addChildAtPosition(detectBtn, Anchor::Right, {-38.0f, 0.0f});

        CCSize listSz{kRightW - 16.0f, kBodyH - 32.0f};
        m_libScroll = ScrollLayer::create(listSz);
        armFling(m_libScroll);
        m_libScroll->setAnchorPoint({0.0f, 0.0f});
        m_libScroll->setStealingTouches(true);
        m_libScroll->setCancelTouchLimit(8.0f);
        m_libScroll->setPosition({4.0f, 5.0f});
        rightBg->addChild(m_libScroll, 2);

        auto* libSb = Scrollbar::create(m_libScroll);
        libSb->setPosition({kRightW - 6.0f, 5.0f + listSz.height * 0.5f});
        rightBg->addChild(libSb, 3);

        refreshAll();
        return true;
    }

public:
    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        disableInteractiveSubtree(this);
        Config::get().flushSave(true);
        if (s_activeMacroPopup == this) {
            s_activeMacroPopup = nullptr;
        }
        Popup::onClose(sender);
    }
};


// ============================================================================
// Prototype Visual Primitives for FAB & On-Screen Touch Widgets
// ============================================================================
static cocos2d::ccColor3B protoAccentCol() {
    return to3B(Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f}));
}

static float protoDesignScale() {
    auto win = CCDirector::sharedDirector()->getWinSize();
    return model::designScaleFor(win.width, win.height);
}

static cocos2d::ccColor3B protoBlend(cocos2d::ccColor3B a, cocos2d::ccColor3B b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        static_cast<GLubyte>(std::clamp(a.r + (b.r - a.r) * t, 0.0f, 255.0f)),
        static_cast<GLubyte>(std::clamp(a.g + (b.g - a.g) * t, 0.0f, 255.0f)),
        static_cast<GLubyte>(std::clamp(a.b + (b.b - a.b) * t, 0.0f, 255.0f))
    };
}

static void protoDrawRoundRect(cocos2d::CCDrawNode* dn, float x, float y, float w, float h, float r,
                               cocos2d::ccColor4F const& col) {
    if (!dn || w <= 0.5f || h <= 0.5f) return;
    r = std::clamp(r, 0.0f, std::min(w, h) * 0.5f);
    if (r < 0.5f) {
        cocos2d::CCPoint pts[4] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
        dn->drawPolygon(pts, 4, col, 0.0f, {0, 0, 0, 0});
        return;
    }
    constexpr int kSeg = 8;
    constexpr float kHalfPi = 1.5707963268f;
    std::vector<cocos2d::CCPoint> pts;
    pts.reserve(static_cast<size_t>(kSeg + 1) * 4);
    auto arc = [&](float cx, float cy, float a0, float a1) {
        for (int i = 0; i <= kSeg; ++i) {
            float a = a0 + (a1 - a0) * (static_cast<float>(i) / kSeg);
            pts.push_back({cx + std::cos(a) * r, cy + std::sin(a) * r});
        }
    };
    arc(x + w - r, y + h - r, 0.0f, kHalfPi);
    arc(x + r,     y + h - r, kHalfPi, kHalfPi * 2.0f);
    arc(x + r,     y + r,     kHalfPi * 2.0f, kHalfPi * 3.0f);
    arc(x + w - r, y + r,     kHalfPi * 3.0f, kHalfPi * 4.0f);
    dn->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()), col, 0.0f, {0, 0, 0, 0});
}

static void protoDrawDisc(cocos2d::CCDrawNode* dn, float cx, float cy, float radius,
                          cocos2d::ccColor4F const& col) {
    if (!dn || radius <= 0.2f) return;
    // 48 sides: the floating button's ring is drawn at 52 design units, i.e. 100-230
    // real pixels, and a 20-gon there has ~0.8 px facets on every edge — the "not
    // really round" look. At 48 the sagitta is under 0.05 px at any phone density.
    constexpr int kSeg = 48;
    cocos2d::CCPoint pts[kSeg];
    for (int i = 0; i < kSeg; ++i) {
        float a = 6.2831853072f * (static_cast<float>(i) / kSeg);
        pts[i] = cocos2d::CCPoint{cx + std::cos(a) * radius, cy + std::sin(a) * radius};
    }
    dn->drawPolygon(pts, kSeg, col, 0.0f, {0, 0, 0, 0});
}

static cocos2d::CCNode* protoRoundBox(float w, float h, float r,
                                      cocos2d::ccColor3B fill, GLubyte fillA,
                                      cocos2d::ccColor3B border = {255, 255, 255}, GLubyte borderA = 0,
                                      float borderW = 1.0f) {
    auto* host = cocos2d::CCNode::create();
    if (!host) return nullptr;
    host->setAnchorPoint({0.0f, 0.0f});
    host->setContentSize({w, h});
    auto* dn = cocos2d::CCDrawNode::create();
    if (!dn) return host;
    dn->setPosition({0.0f, 0.0f});
    if (borderA > 0 && borderW > 0.0f) {
        protoDrawRoundRect(dn, 0.0f, 0.0f, w, h, r, {
            border.r / 255.0f, border.g / 255.0f, border.b / 255.0f, borderA / 255.0f
        });
        float bw = std::min({borderW, w * 0.25f, h * 0.25f});
        protoDrawRoundRect(dn, bw, bw, w - bw * 2.0f, h - bw * 2.0f, std::max(0.0f, r - bw), {
            fill.r / 255.0f, fill.g / 255.0f, fill.b / 255.0f, fillA / 255.0f
        });
    } else {
        protoDrawRoundRect(dn, 0.0f, 0.0f, w, h, r, {
            fill.r / 255.0f, fill.g / 255.0f, fill.b / 255.0f, fillA / 255.0f
        });
    }
    host->addChild(dn, 0);
    return host;
}

static cocos2d::CCLabelBMFont* protoMonoLabel(std::string const& text, float px,
                                              cocos2d::ccColor3B col) {
    static std::string s_monoFnt;
    static float s_monoBaseH = 0.0f;
    static bool s_probed = false;
    if (!s_probed) {
        s_probed = true;
        std::error_code ec;
        std::filesystem::path dir;
        if (auto* mod = Mod::get()) {
            dir = mod->getResourcesDir().native();
        }
        std::string resolved = std::string(GEODE_MOD_ID "/JetBrainsMono-Bold.fnt");
        if (!dir.empty()) {
            std::filesystem::path c1 = dir / "JetBrainsMono-Bold.fnt";
            std::filesystem::path c2 = dir / "fonts" / "JetBrainsMono-Bold.fnt";
            if (std::filesystem::exists(c1, ec)) resolved = c1.string();
            else if (std::filesystem::exists(c2, ec)) resolved = c2.string();
        }
        auto* probe = CCLabelBMFont::create("Ag", resolved.c_str());
        if (probe && probe->getContentSize().height > 1.0f && probe->getContentSize().width > 0.5f) {
            s_monoFnt = resolved;
            s_monoBaseH = probe->getContentSize().height * (48.0f / 59.0f);
        } else {
            s_monoFnt = "chatFont.fnt";
            auto* fb = CCLabelBMFont::create("Ag", "chatFont.fnt");
            s_monoBaseH = (fb && fb->getContentSize().height > 1.0f) ? fb->getContentSize().height : 16.0f;
        }
    }
    auto* l = CCLabelBMFont::create(text.c_str(), s_monoFnt.c_str());
    if (!l) return nullptr;
    l->setScale(px / std::max(1.0f, s_monoBaseH));
    l->setColor(col);
    return l;
}

// ============================================================================
// AxisOverlayButton: Prototype .axis-fab squircle (idle fade, edge snap,
// live status dot, locked shake, accent glow)
// ============================================================================
class AxisOverlayButton : public cocos2d::CCNodeRGBA {
public:
    using GesturePhase = model::FabPhase;

    static constexpr float kTouchSlop = model::kFabTouchSlop;

    // Direct touch target. The ball used to rely only on the global
    // CCTouchDispatcher hook, so when that path did not deliver a move the button
    // could not be dragged at all. It now also owns a CCLayer over its own square:
    // whatever the hook does, a press inside the circle reaches handleTouch().
    class TouchProxy : public cocos2d::CCLayer {
    public:
        static TouchProxy* create(AxisOverlayButton* owner) {
            auto* ret = new TouchProxy();
            if (!ret) return nullptr;
            ret->m_owner = owner;
            if (ret->init()) {
                ret->autorelease();
                return ret;
            }
            CC_SAFE_DELETE(ret);
            return nullptr;
        }

        bool init() override {
            if (!CCLayer::init()) return false;
            this->ignoreAnchorPointForPosition(false);
            this->setAnchorPoint({0.5f, 0.5f});
            this->setTouchMode(kCCTouchesOneByOne);
            this->setTouchPriority(-300);
            this->setTouchEnabled(true);
            return true;
        }

        bool ccTouchBegan(cocos2d::CCTouch* t, cocos2d::CCEvent*) override {
            return m_owner && m_owner->handleTouch(t, ccTouchType::CCTOUCHBEGAN);
        }
        void ccTouchMoved(cocos2d::CCTouch* t, cocos2d::CCEvent*) override {
            if (m_owner) m_owner->handleTouch(t, ccTouchType::CCTOUCHMOVED);
        }
        void ccTouchEnded(cocos2d::CCTouch* t, cocos2d::CCEvent*) override {
            if (m_owner) m_owner->handleTouch(t, ccTouchType::CCTOUCHENDED);
        }
        void ccTouchCancelled(cocos2d::CCTouch* t, cocos2d::CCEvent*) override {
            if (m_owner) m_owner->handleTouch(t, ccTouchType::CCTOUCHCANCELLED);
        }

    protected:
        AxisOverlayButton* m_owner = nullptr;
    };

    static AxisOverlayButton* active() {
        return s_instance;
    }

    // Hard override used by the mobile shell: the Popup covers the whole screen, so the
    // ball must not sit on top of it even for the frames before update() runs. The flag
    // is static because the ball can be created *while* the shell is open (menu init
    // racing the popup), and it must then start hidden instead of flashing on top.
    void setHiddenByShell(bool hidden) {
        s_shellHidden = hidden;
        if (hidden) this->setVisible(false);
    }

    static AxisOverlayButton* create() {
        auto* node = new AxisOverlayButton();
        if (node && node->init()) {
            node->autorelease();
            s_instance = node;
            return node;
        }
        CC_SAFE_DELETE(node);
        return nullptr;
    }

    ~AxisOverlayButton() override {
        if (s_instance == this) {
            s_instance = nullptr;
        }
    }

    static bool hasActivePopup() {
        if (s_activeMacroPopup != nullptr) return true;
#ifdef GEODE_IS_MOBILE
        return MobileUI::get().isOpen();
#else
        return Menu::get().isOpen() || MobileUI::get().isOpen();
#endif
    }

    static void triggerMenuToggle() {
#ifdef GEODE_IS_MOBILE
        MobileUI::get().toggle();
#else
        Menu::get().toggle();
#endif
    }

    bool init() override {
        if (!CCNodeRGBA::init()) return false;
        this->setID("axis-floating-ball"_spr);
        this->setZOrder(10000);

        m_visual = cocos2d::CCNode::create();
        if (!m_visual) return false;
        m_visual->setAnchorPoint({0.5f, 0.5f});
        m_visual->setPosition({0.0f, 0.0f});
        this->addChild(m_visual, 1);

        if (auto* proxy = TouchProxy::create(this)) {
            float hitSide = model::fabHitRect({{0.0f, 0.0f}, m_pxSize * 0.5f, kTouchSlop}).w;
            proxy->setContentSize({hitSide, hitSide});
            proxy->setPosition({0.0f, 0.0f});
            this->addChild(proxy, 2);
            m_touchProxy = proxy;
        }

        m_lastWin = CCDirector::sharedDirector()->getWinSize();
        rebuildVisuals(1.0f);

        auto winSize = m_lastWin;
        // Prototype default (16 from the left, 180 from the top in design units), then
        // composed at the runtime scale by the shared layout code, so the centre below
        // is already in screen pixels.
        auto fab = model::layoutFabScreen(
            winSize.width, winSize.height,
            Config::get().getFloat("home.floating_button.size", model::kFabSize),
            Config::get().getFloat("home.floating_button.x", -1.0f),
            Config::get().getFloat("home.floating_button.y", -1.0f));
        // Assign the components: CCPoint also has operator=(CCSize), so a braced
        // assignment here is ambiguous for clang.
        m_world.x = fab.center.x;
        m_world.y = fab.center.y;
        applyPosition();
        this->scheduleUpdate();
        return true;
    }

    void onEnter() override {
        CCNodeRGBA::onEnter();
        applyPosition();
    }

    void refreshStyle() {
        m_idleTimer = 0.0f;
        m_snapping = false;
        rebuildVisuals(m_curAlpha);
        m_world = clampToScreen({
            Config::get().getFloat("home.floating_button.x", m_world.x),
            Config::get().getFloat("home.floating_button.y", m_world.y)
        });
        applyPosition();
    }

    bool isVisibleInContext() const {
        auto& cfg = Config::get();
        if (!cfg.getBool("home.floating_button", false)) return false;

        if (auto* scene = CCScene::get()) {
            if (scene->getChildByType<LoadingLayer>(0)) return false;
        }

        if (auto* pl = PlayLayer::get()) {
            if (pl->m_isPaused || pl->m_hasCompletedLevel || pl->getChildByType<EndLevelLayer>(0)) {
                return true;
            }
            return cfg.getBool("home.floating_button.show_in_level", true);
        }

        if (auto* lel = LevelEditorLayer::get()) {
            if (lel->getChildByType<EditorPauseLayer>(0)) return true;
            if (lel->m_playbackMode == PlaybackMode::Playing) {
                return cfg.getBool("home.floating_button.show_in_level", true);
            }
            return cfg.getBool("home.floating_button.show_in_editor", true);
        }

        return true;
    }

    void update(float dt) override {
        bool popupOpen = hasActivePopup();
        bool vis = model::floatingBallVisible(isVisibleInContext(), popupOpen, s_shellHidden);
        if (m_wasPopupOpen && !popupOpen) {
            // Reset idle fade timer when returning from menu overlay
            m_idleTimer = 0.0f;
            m_curAlpha = 1.0f;
            applyAlpha(1.0f);
        }
        m_wasPopupOpen = popupOpen;
        this->setVisible(vis);
        if (m_touchProxy) m_touchProxy->setTouchEnabled(vis);

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        if (winSize.width != m_lastWin.width || winSize.height != m_lastWin.height) {
            m_lastWin = winSize;
            rebuildVisuals(m_curAlpha);
            m_world = clampToScreen(m_world);
            applyPosition();
        }

        if (!vis) return;

        // Magnetic edge snap animation
        if (m_snapping) {
            m_snapElapsed += dt;
            float dur = 0.28f;
            float t = std::clamp(m_snapElapsed / dur, 0.0f, 1.0f);
            // Smooth spring-like ease-out (back-out subtle overshoot)
            float u = 1.0f - t;
            float ease = 1.0f - u * u * u;
            m_world = cocos2d::CCPoint{
                m_snapFrom.x + (m_snapTarget.x - m_snapFrom.x) * ease,
                m_snapFrom.y + (m_snapTarget.y - m_snapFrom.y) * ease
            };
            applyPosition();
            if (t >= 1.0f) {
                m_snapping = false;
                m_world = m_snapTarget;
                applyPosition();
            }
        }

        // Idle opacity fade (2.0s timeout, matching prototype resetFabIdleTimer)
        float idleTarget = std::clamp(Config::get().getFloat("home.floating_button.idle_opacity", 0.55f), 0.25f, 1.0f);
        if (m_drag.phase() == GesturePhase::Idle && !m_snapping) {
            m_idleTimer += dt;
        } else {
            m_idleTimer = 0.0f;
        }
        float targetAlpha = (m_idleTimer >= 2.0f && m_drag.phase() == GesturePhase::Idle) ? idleTarget : 1.0f;
        if (std::abs(m_curAlpha - targetAlpha) > 0.005f) {
            float rate = std::min(1.0f, dt * 8.0f);
            m_curAlpha += (targetAlpha - m_curAlpha) * rate;
            if (std::abs(m_curAlpha - targetAlpha) < 0.01f) m_curAlpha = targetAlpha;
            applyAlpha(m_curAlpha);
        }

        // Live status dot + accent check every 0.25s
        m_statusPoll += dt;
        if (m_statusPoll >= 0.25f) {
            m_statusPoll = 0.0f;
            int st = computeStatusState();
            auto acc = protoAccentCol();
            float designSz = model::fabDesignSize(
                Config::get().getFloat("home.floating_button.size", model::kFabSize));
            if (st != m_cachedStatus || acc.r != m_cachedAccent.r || acc.g != m_cachedAccent.g ||
                acc.b != m_cachedAccent.b || std::abs(designSz - m_cachedDesignSize) > 0.25f) {
                rebuildVisuals(m_curAlpha);
                m_world = clampToScreen(m_world);
                applyPosition();
            }
        }
    }

    bool handleTouch(CCTouch* touch, unsigned int touchEventType) {
        if (!touch || !m_visual || !isVisibleInContext() || hasActivePopup()) return false;
        CCPoint world = touch->getLocation();
        int touchId = touch->getID();

        auto winSize = cocos2d::CCDirector::sharedDirector()->getWinSize();

        if (touchEventType == ccTouchType::CCTOUCHBEGAN) {
            if (m_drag.phase() != GesturePhase::Idle) return false;
            CCPoint center = worldCenter();
            // The hit shape the test drives: the drawn disc plus the slop, never the
            // node's box (whose corner anchor left the top half of the ball dead).
            model::FabHit hit{{center.x, center.y}, m_pxSize * 0.5f, kTouchSlop};
            if (!model::fabHitTest(hit, {world.x, world.y})) return false;

            m_drag.begin(touchId, {world.x, world.y}, {center.x, center.y});
            m_snapping = false;
            m_idleTimer = 0.0f;
            m_curAlpha = 1.0f;
            applyAlpha(1.0f);
            m_visual->stopAllActions();
            m_visual->runAction(cocos2d::CCScaleTo::create(0.08f, 0.94f));
            return true;
        }

        if (m_drag.phase() == GesturePhase::Idle || touchId != m_drag.activeTouch()) {
            return false;
        }

        if (touchEventType == ccTouchType::CCTOUCHMOVED) {
            auto mv = m_drag.move({world.x, world.y}, winSize.width, winSize.height,
                                  m_cachedDesignSize, dragAllowed());
            if (mv.blocked) {
                if (!m_drag.blockedNotified()) {
                    m_drag.markBlockedNotified();
                    float ds = protoDesignScale();
                    m_visual->stopAllActions();
                    m_visual->setPosition({0.0f, 0.0f});
                    m_visual->setScale(1.0f);
                    m_visual->runAction(cocos2d::CCSequence::create(
                        cocos2d::CCMoveTo::create(0.06f, {-4.0f * ds, 0.0f}),
                        cocos2d::CCMoveTo::create(0.11f, {4.0f * ds, 0.0f}),
                        cocos2d::CCMoveTo::create(0.07f, {0.0f, 0.0f}),
                        nullptr));
                    hacks::showQuickToast("FAB position locked", hacks::ToastIcon::Warning, 0.85f);
                }
                return true;
            }
            if (mv.startedDrag) {
                m_visual->stopAllActions();
                m_visual->runAction(cocos2d::CCScaleTo::create(0.12f, 1.08f));
                if (m_glow) m_glow->setOpacity(110);
            }
            if (m_drag.phase() == GesturePhase::Dragging) {
                // CCPoint also takes operator=(CCSize), so a braced assignment here
                // is ambiguous for clang; assign the components instead.
                m_world.x = m_drag.position().x;
                m_world.y = m_drag.position().y;
                applyPosition();
            }
            return true;
        }

        if (touchEventType == ccTouchType::CCTOUCHENDED || touchEventType == ccTouchType::CCTOUCHCANCELLED) {
            bool cancelled = (touchEventType == ccTouchType::CCTOUCHCANCELLED);
            auto end = m_drag.end({world.x, world.y}, winSize.width, winSize.height,
                                  m_cachedDesignSize, dragAllowed(), cancelled);
            bool moved = end.dragged;
            m_world.x = end.position.x;
            m_world.y = end.position.y;
            m_idleTimer = 0.0f;
            m_visual->stopAllActions();
            m_visual->setPosition({0.0f, 0.0f});
            m_visual->runAction(cocos2d::CCEaseBackOut::create(cocos2d::CCScaleTo::create(0.20f, 1.0f)));
            applyAlpha(1.0f);

            if (moved) {
                applyPosition();
                // The magnet only engages when the ball is dropped near an edge: it
                // used to snap from anywhere on the screen, so the button could never
                // stay where it was put. Dropped away from both edges it now stays
                // exactly there.
                bool snapped = false;
                if (Config::get().getBool("home.floating_button.snap_to_edge", false)) {
                    auto fab = model::layoutFabScreen(winSize.width, winSize.height,
                                                      m_cachedDesignSize, m_world.x, m_world.y);
                    float targetX = (m_world.x < winSize.width * 0.5f)
                        ? fab.snapLeftCenterX
                        : fab.snapRightCenterX;
                    float threshold = 30.0f * protoDesignScale();
                    if (std::abs(m_world.x - targetX) <= threshold) {
                        m_snapFrom = m_world;
                        m_snapTarget = clampToScreen({targetX, m_world.y});
                        m_snapElapsed = 0.0f;
                        m_snapping = true;
                        savePosition(m_snapTarget);
                        snapped = true;
                    }
                }
                if (!snapped) savePosition(m_world);
            } else if (end.tap) {
                // Deferred: opening the shell registers a new modal popup and its touch
                // delegates while the dispatcher is still walking this touch set, which
                // is why a tap on the ball sometimes did nothing at all. One main-thread
                // tick later the dispatcher is idle and the popup opens every time.
                geode::Loader::get()->queueInMainThread([]() {
                    triggerMenuToggle();
                });
            }
            return true;
        }

        return false;
    }

private:
    static bool dragAllowed() {
        return Config::get().getBool("home.floating_button.allow_drag", true);
    }

    static int computeStatusState() {
        auto& cfg = Config::get();
        // A flagged hack turns the ball yellow from the moment it is on; red is kept
        // for a live bot/replay, which is the only state worth an alarm.
        if (cfg.getInt("replay.state", 0) != 0) return 2;
        bool anyCheat = cfg.isFlaggedCheatActive();
        if (!anyCheat) return 0; // Legit
        return 1; // 1 = a cheat hack is active (amber)
    }

    static cocos2d::ccColor3B statusColor(int st) {
        if (st == 1) return {255, 171, 0};   // #ffab00
        if (st == 2) return {255, 59, 92};   // #ff3b5c
        return {0, 230, 118};                // #00e676
    }

    void drawVectorLayers(float alpha) {
        if (!m_bgDraw) return;
        m_bgDraw->clear();
                float half = m_pxSize * 0.5f;
        // A real circle, built from two concentric discs: the body was drawn through
        // the rounded-rect path with radius == half, which is *meant* to be a circle
        // but leaves four corner seams and a slightly squarer silhouette at large
        // sizes. A ring drawn as an outer disc plus an inset dark disc has one
        // continuous edge at every size.
        float ring = std::max(1.5f, 1.7f * protoDesignScale());
        auto acc = m_cachedAccent;

        // The body and its ring are drawn at full strength whatever the idle fade
        // does: the fade is a 0.55 multiplier, and tinting a 98%-opaque body with it
        // let the accent halo behind show straight through the button, which is why
        // it read as blue until a touch reset the fade to 1.0 and turned it black.
        // Only the glyph (and the glow, if it ever comes back) follows the fade.
        (void)alpha;
        // Outer accent ring (solid, so the silhouette is one clean colour) and the
        // near-black body inset by exactly the ring width.
        protoDrawDisc(m_bgDraw, 0.0f, 0.0f, half, {
            acc.r / 255.0f, acc.g / 255.0f, acc.b / 255.0f, 0.90f
        });
        protoDrawDisc(m_bgDraw, 0.0f, 0.0f, std::max(1.0f, half - ring), {
            6.0f / 255.0f, 6.0f / 255.0f, 8.0f / 255.0f, 1.0f
        });

        // Top-right status dot: measured 11 x 11 box (radius 5.5) whose centre sits 4
        // design units inside the top-right corner, ring drawn inside that box. The
        // screen-pixel offsets come from the same composed layout as the squircle.
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto dotPx = model::layoutFabScreen(winSize.width, winSize.height, m_cachedDesignSize);
        float dotX = dotPx.dotOffset.x;
        float dotY = dotPx.dotOffset.y;
        float ringR = dotPx.dotRadius;
        float dotR = dotPx.dotRadius - dotPx.dotRing;
        // The dot's measured spot is the squircle's top-right corner; on a circle that
        // corner is empty space outside the rim, so pull the dot in along its own
        // direction until it sits on the edge instead of floating next to the button.
        float len = std::sqrt(dotX * dotX + dotY * dotY);
        // Keep the dot fully inside the rim (plus a 1 unit breathing gap) so it reads
        // as a status light on the button instead of a bump stuck to its edge.
        float maxLen = std::max(0.0f, half - ringR - 1.0f * protoDesignScale());
        if (len > maxLen && len > 0.001f) {
            float k = maxLen / len;
            dotX *= k;
            dotY *= k;
        }
        auto sc = statusColor(m_cachedStatus);
        protoDrawDisc(m_bgDraw, dotX, dotY, ringR, {
            10.0f / 255.0f, 10.0f / 255.0f, 12.0f / 255.0f, alpha
        });
        protoDrawDisc(m_bgDraw, dotX, dotY, dotR, {
            sc.r / 255.0f, sc.g / 255.0f, sc.b / 255.0f, alpha
        });
        m_drawnAlpha = alpha;
    }

    void applyAlpha(float alpha) {
        alpha = std::clamp(alpha, 0.0f, 1.0f);
        if (m_icon) m_icon->setOpacity(static_cast<GLubyte>(alpha * 255.0f));
        if (m_glow) {
            float gBase = (m_drag.phase() == GesturePhase::Dragging) ? 110.0f : 56.0f;
            m_glow->setOpacity(static_cast<GLubyte>(alpha * gBase));
        }
        if (std::abs(m_drawnAlpha - alpha) > 0.02f) {
            drawVectorLayers(alpha);
        }
    }

    void rebuildVisuals(float alpha) {
        if (!m_visual) return;
        m_visual->removeAllChildren();
        m_glow = nullptr;
        m_bgDraw = nullptr;
        m_icon = nullptr;

        float ds = protoDesignScale();
        m_cachedDesignSize = model::fabDesignSize(
            Config::get().getFloat("home.floating_button.size", model::kFabSize));
        m_pxSize = m_cachedDesignSize * ds;
        m_cachedAccent = protoAccentCol();
        m_cachedStatus = computeStatusState();
        this->setContentSize({m_pxSize, m_pxSize});
        if (m_visual) m_visual->setContentSize({m_pxSize, m_pxSize});
        if (m_touchProxy) {
            float hitSide = model::fabHitRect({{0.0f, 0.0f}, m_pxSize * 0.5f, kTouchSlop}).w;
            m_touchProxy->setContentSize({hitSide, hitSide});
        }

        // No accent halo: a 1.75x sprite of the theme colour behind a 52px button
        // is what produced the coloured rim and the "orange glow on one side" the
        // button kept showing. The accent ring drawn in drawVectorLayers is the only
        // colour left, so the button is the same black in every state.

        // Vector squircle + status dot
        m_bgDraw = cocos2d::CCDrawNode::create();
        if (m_bgDraw) {
            m_visual->addChild(m_bgDraw, 1);
            drawVectorLayers(alpha);
        }

        // Centered accent Axis logo (52% of FAB size, matching .axis-fab svg)
        m_icon = makeIconSprite("axis_ic_logo.png"_spr, m_pxSize * 0.52f, m_cachedAccent);
        if (!m_icon) {
            m_icon = makeIconSprite(getFloatingLogoSpriteName(), m_pxSize * 0.68f, {255, 255, 255});
        }
        if (m_icon) {
            m_icon->setID("axis-floating-ball-sprite");
            m_icon->setOpacity(static_cast<GLubyte>(alpha * 255.0f));
            m_visual->addChild(m_icon, 2);
        }
    }

    CCPoint clampToScreen(CCPoint pt) const {
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto fab = model::layoutFabScreen(winSize.width, winSize.height,
                                          m_cachedDesignSize, pt.x, pt.y);
        return {fab.center.x, fab.center.y};
    }

    CCPoint worldCenter() {
        auto* parent = this->getParent();
        return parent ? parent->convertToWorldSpace(this->getPosition()) : this->getPosition();
    }

    void applyPosition() {
        auto* parent = this->getParent();
        this->setPosition(parent ? parent->convertToNodeSpace(m_world) : m_world);
    }

    void savePosition(CCPoint pt) {
        auto& cfg = Config::get();
        cfg.setFloat("home.floating_button.x", pt.x);
        cfg.setFloat("home.floating_button.y", pt.y);
        cfg.markDirty();
        cfg.flushSave(true);
    }

    static inline AxisOverlayButton* s_instance = nullptr;
    static inline bool s_shellHidden = false;
    CCNode* m_visual = nullptr;
    cocos2d::CCLayer* m_touchProxy = nullptr;
    CCSprite* m_glow = nullptr;
    cocos2d::CCDrawNode* m_bgDraw = nullptr;
    CCSprite* m_icon = nullptr;
    CCPoint m_world{32.0f, 160.0f};
    cocos2d::CCSize m_lastWin{};
    CCPoint m_snapFrom{};
    CCPoint m_snapTarget{};
    float m_pxSize = 36.0f;
    float m_cachedDesignSize = 52.0f;
    cocos2d::ccColor3B m_cachedAccent{0, 229, 255};
    int m_cachedStatus = 0;
    float m_idleTimer = 0.0f;
    float m_curAlpha = 1.0f;
    float m_drawnAlpha = -1.0f;
    float m_statusPoll = 0.0f;
    float m_snapElapsed = 0.0f;
    bool m_snapping = false;
    bool m_wasPopupOpen = false;
    model::FabDrag m_drag;
};

#ifdef GEODE_IS_MOBILE
// ============================================================================
// Mobile On-Screen Frame Stepper Touch Widget (.touch-widget prototype match)
// ============================================================================
class AxisMobileFrameStepperUI : public cocos2d::CCNode {
public:
    static AxisMobileFrameStepperUI* create() {
        auto* ret = new AxisMobileFrameStepperUI();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool init() override {
        if (!CCNode::init()) return false;
        this->setID("axis-mobile-frame-stepper"_spr);
        this->setAnchorPoint({0.0f, 0.0f});
        this->setPosition({0.0f, 0.0f});
        rebuild();
        this->scheduleUpdate();
        return true;
    }

    void update(float dt) override {
        auto* pl = PlayLayer::get();
        auto& cfg = Config::get();
        bool vis = cfg.fast().frameStepper &&
                   cfg.getBool("level.frame_stepper.floating_btn", true) &&
                   pl && !pl->m_isPaused && !pl->m_hasCompletedLevel &&
                   !MobileUI::get().isOpen();
        this->setVisible(vis);
        if (!vis) {
            m_holdElapsed = 0.0f;
            m_holdAccum = 0.0f;
            m_holdStepped = false;
            return;
        }

        auto acc = protoAccentCol();
        float wOp = std::clamp(cfg.getFloat("home.widgets.opacity", 0.88f), 0.30f, 1.0f);
        bool paused = hacks::getRuntimeState().frameStepperPaused;
        if (acc.r != m_accent.r || acc.g != m_accent.g || acc.b != m_accent.b ||
            std::abs(wOp - m_opacity) > 0.02f || paused != m_pausedState) {
            rebuild();
        }

        // Hold-to-advance (prototype: repeat every 85ms while held)
        if (m_stepBtn && m_stepBtn->isSelected() && cfg.getBool("level.frame_stepper.hold_advance", true)) {
            m_holdElapsed += dt;
            if (m_holdElapsed >= 0.25f) {
                m_holdAccum += dt;
                if (m_holdAccum >= 0.085f) {
                    m_holdAccum = 0.0f;
                    m_holdStepped = true;
                    stepOnce();
                }
            }
        } else {
            m_holdElapsed = 0.0f;
            m_holdAccum = 0.0f;
        }
    }

private:
    void stepOnce() {
        hacks::getRuntimeState().stepNextFrame = true;
        ++m_stepCount;
        if (m_countLbl) {
            m_countLbl->setString(fmt::format("{}", m_stepCount).c_str());
        }
    }

    void rebuild() {
        this->removeAllChildren();
        m_stepBtn = nullptr;
        m_countLbl = nullptr;

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float ds = protoDesignScale();
        m_accent = protoAccentCol();
        m_opacity = std::clamp(Config::get().getFloat("home.widgets.opacity", 0.88f), 0.30f, 1.0f);
        m_pausedState = hacks::getRuntimeState().frameStepperPaused;

        float pad = 6.0f * ds;
        float btnH = 36.0f * ds;
        float stepW = 64.0f * ds;
        float cntW = 30.0f * ds;
        float pauseW = 36.0f * ds;
        float gap = 5.0f * ds;
        float totalW = pad * 2.0f + stepW + gap + cntW + gap + pauseW;
        float totalH = pad * 2.0f + btnH;

        float px = winSize.width - totalW - 12.0f * ds;
        float py = winSize.height * 0.50f - totalH * 0.5f;

        GLubyte bgA = static_cast<GLubyte>(0.92f * m_opacity * 255.0f);
        GLubyte bdA = static_cast<GLubyte>(0.16f * m_opacity * 255.0f);
        auto* pill = protoRoundBox(totalW, totalH, 12.0f * ds, {18, 18, 22}, bgA, {255, 255, 255}, bdA, std::max(1.0f, ds));
        if (!pill) return;
        pill->setPosition({px, py});
        this->addChild(pill, 1);

        auto* menu = CCMenu::create();
        menu->setAnchorPoint({0.0f, 0.0f});
        menu->setPosition({0.0f, 0.0f});
        menu->setContentSize({totalW, totalH});
        pill->addChild(menu, 2);

        // Accent +1f button (.tw-btn.accent)
        auto stepBgCol = protoBlend({24, 24, 28}, m_accent, 0.16f);
        auto stepBdCol = protoBlend({24, 24, 28}, m_accent, 0.48f);
        auto* stepBox = protoRoundBox(stepW, btnH, 9.0f * ds, stepBgCol, static_cast<GLubyte>(m_opacity * 255.0f),
                                      stepBdCol, static_cast<GLubyte>(m_opacity * 255.0f), std::max(1.0f, ds));
        if (stepBox) {
            if (auto* ic = makeIconSprite("axis_ic_step.png"_spr, 13.0f * ds, m_accent)) {
                ic->setPosition({16.0f * ds, btnH * 0.5f});
                ic->setOpacity(static_cast<GLubyte>(m_opacity * 255.0f));
                stepBox->addChild(ic, 2);
            }
            if (auto* l = protoMonoLabel("+1f", 12.0f * ds, m_accent)) {
                l->setAnchorPoint({0.0f, 0.5f});
                l->setPosition({27.0f * ds, btnH * 0.5f});
                l->setOpacity(static_cast<GLubyte>(m_opacity * 255.0f));
                stepBox->addChild(l, 2);
            }
            m_stepBtn = CCMenuItemExt::createSpriteExtra(stepBox, [this](CCObject*) {
                if (m_holdStepped) {
                    m_holdStepped = false;
                    return;
                }
                this->stepOnce();
            });
            if (m_stepBtn) {
                m_stepBtn->m_scaleMultiplier = 0.93f;
                m_stepBtn->setPosition({pad + stepW * 0.5f, pad + btnH * 0.5f});
                menu->addChild(m_stepBtn);
            }
        }

        // Step counter readout (.tw-label)
        m_countLbl = protoMonoLabel(fmt::format("{}", m_stepCount), 11.0f * ds, {139, 139, 150});
        if (m_countLbl) {
            m_countLbl->setAnchorPoint({0.5f, 0.5f});
            m_countLbl->setPosition({pad + stepW + gap + cntW * 0.5f, totalH * 0.5f});
            m_countLbl->setOpacity(static_cast<GLubyte>(m_opacity * 255.0f));
            pill->addChild(m_countLbl, 2);
        }

        // Compact Pause / Resume button
        auto* pauseBox = protoRoundBox(pauseW, btnH, 9.0f * ds, {24, 24, 28}, static_cast<GLubyte>(m_opacity * 255.0f),
                                       {42, 42, 48}, static_cast<GLubyte>(m_opacity * 255.0f), std::max(1.0f, ds));
        if (pauseBox) {
            char const* icName = m_pausedState ? "axis_ic_play.png"_spr : "axis_ic_pause.png"_spr;
            if (auto* ic = makeIconSprite(icName, 14.0f * ds, m_pausedState ? m_accent : cocos2d::ccColor3B{232, 232, 237})) {
                ic->setPosition({pauseW * 0.5f, btnH * 0.5f});
                ic->setOpacity(static_cast<GLubyte>(m_opacity * 255.0f));
                pauseBox->addChild(ic, 2);
            }
            if (auto* pBtn = CCMenuItemExt::createSpriteExtra(pauseBox, [this](CCObject*) {
                auto& rt = hacks::getRuntimeState();
                rt.frameStepperPaused = !rt.frameStepperPaused;
                hacks::showQuickToast(
                    rt.frameStepperPaused ? "Frame Stepper: Paused" : "Frame Stepper: Running",
                    hacks::ToastIcon::Info,
                    0.70f
                );
                this->rebuild();
            })) {
                pBtn->m_scaleMultiplier = 0.93f;
                pBtn->setPosition({pad + stepW + gap + cntW + gap + pauseW * 0.5f, pad + btnH * 0.5f});
                menu->addChild(pBtn);
            }
        }
    }

    CCMenuItemSpriteExtra* m_stepBtn = nullptr;
    CCLabelBMFont* m_countLbl = nullptr;
    cocos2d::ccColor3B m_accent{0, 229, 255};
    float m_opacity = 0.88f;
    float m_holdElapsed = 0.0f;
    float m_holdAccum = 0.0f;
    int m_stepCount = 0;
    bool m_holdStepped = false;
    bool m_pausedState = true;
};

#endif

} // namespace

bool hasHackOptionsPopup(std::string const& key) {
    return hackOptionsBuilder(key) != nullptr;
}

std::vector<std::pair<std::string, std::string>> hudLabelEntries() {
    std::vector<std::pair<std::string, std::string>> out;
    for (auto const& sp : getAllStatusLabelSpecs()) {
        out.emplace_back(sp.label, sp.key);
    }
    return out;
}

void openSpeedValueEditor(std::function<void(float)> onApply) {
    float cur = Config::get().getFloat("speedhack.speed", 1.0f);
    // The slider covers the common 0.10x-5.00x band; typing the exact number is
    // deliberately wider, matching the range the speedhack cache accepts, so a very
    // low or very high multiplier can be entered here and not only nudged to 5x.
    auto* pop = AxisValueEditPopup::create("Speed Multiplier", cur, 0.01f, 100.0f, false, 2,
        [onApply = std::move(onApply)](float v) {
            Config::get().setFloat("speedhack.speed", v);
            Config::get().syncFastCache();
            Config::get().markDirty();
            if (onApply) onApply(v);
        });
    if (pop) pop->show();
}

void openTpsValueEditor(std::function<void(int)> onApply) {
    int cur = Config::get().getInt("display.tps", 240);
    auto* pop = AxisValueEditPopup::create("Target TPS", static_cast<float>(cur), 60.0f, 100000.0f,
        true, 0, [onApply = std::move(onApply)](float v) {
            int iv = static_cast<int>(std::lround(v));
            if (onApply) onApply(iv);
        });
    if (pop) pop->show();
}

void openHackOptionsPopup(std::string const& key, std::string const& title) {
    openHackOptionsPopupImpl(key, title);
}

std::string hackDescription(std::string const& key, std::string const& label) {
    return getHackDescription(key, label);
}

bool openConfirmPopup(std::string const& title, std::string const& message,
                      std::string const& confirmText, std::function<void()> onConfirm) {
    if (auto* pop = AxisConfirmPopup::create(title, message, confirmText, std::move(onConfirm))) {
        pop->show();
        return true;
    }
    return false;
}

void openHackInfoPopup(std::string const& key, std::string const& title) {
    if (auto* pop = AxisInfoPopup::create(title, getHackDescription(key, title))) {
        pop->show();
    }
}

bool showOptionsToast(std::string const& text, cocos2d::ccColor3B color) {
    auto* popup = AxisMobileOptionsPopup::getActive();
    if (!popup || popup->isClosing()) return false;
    popup->showToast(text, color);
    return true;
}

// ============================================================================
// Touch Interception for Axis Overlay Controls & Labels Reorder List
// ============================================================================
class $modify(AxisOverlayTouchHook, cocos2d::CCTouchDispatcher) {
    static void onModify(auto& self) {
        (void)self.setHookPriorityPre("cocos2d::CCTouchDispatcher::touches", -256);
    }

    void touches(cocos2d::CCSet* pTouches, cocos2d::CCEvent* pEvent, unsigned int uIndex) {
        // Inertial scrolling sees every touch first: the list coasts after the finger
        // lifts even though the touch itself was consumed by the ScrollLayer.
        if (pTouches) {
            for (CCSetIterator it = pTouches->begin(); it != pTouches->end(); ++it) {
                if (auto* t = static_cast<CCTouch*>(*it)) {
                    noteTouch(static_cast<int>(uIndex), t);
                }
            }
        }
        if (pTouches) {
            auto* list = AxisLabelsReorderList::getActive();
            auto* overlayBtn = AxisOverlayButton::active();
            if (list || (overlayBtn && overlayBtn->isVisibleInContext() && !AxisOverlayButton::hasActivePopup())) {
                for (CCSetIterator it = pTouches->begin(); it != pTouches->end(); ++it) {
                    auto* touch = static_cast<CCTouch*>(*it);
                    if (!touch) continue;
                    if (list) {
                        switch (uIndex) {
                            case ccTouchType::CCTOUCHBEGAN:
                                if (list->handleTouchBegan(touch)) return;
                                break;
                            case ccTouchType::CCTOUCHMOVED:
                                if (list->handleTouchMoved(touch)) return;
                                break;
                            case ccTouchType::CCTOUCHENDED:
                            case ccTouchType::CCTOUCHCANCELLED:
                                if (list->handleTouchEnded(touch)) return;
                                break;
                            default:
                                break;
                        }
                    }
                    if (overlayBtn && overlayBtn->handleTouch(touch, uIndex)) {
                        return;
                    }
                }
            }
        }
        CCTouchDispatcher::touches(pTouches, pEvent, uIndex);
    }
};

// ============================================================================
// PauseLayer: mobile fallback menu shortcut when the floating ball is disabled.
// The old dedicated Bot button is gone: the Bot tab lives in the shell.
// ============================================================================
class $modify(AxisMacroPauseHook, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

#ifdef GEODE_IS_MOBILE
        // Only show left-side fallback menu shortcut if the user disabled the floating ball
        // (Fixes duplicate Axis menu button appearing on PauseLayer!)
        if (!Config::get().getBool("home.floating_button", true)) {
            if (auto* leftMenu = this->getChildByID("left-button-menu")) {
                CCSprite* spr = makeIconSprite(getFloatingLogoSpriteName(), 32.0f);
                if (!spr) {
                    auto* lbl = CCLabelBMFont::create("A", "bigFont.fnt");
                    spr = CircleButtonSprite::create(lbl, CircleBaseColor::Pink, CircleBaseSize::Small);
                }
                if (spr) {
                    auto* btn = CCMenuItemExt::createSpriteExtra(spr, [](auto) {
                        geode::Loader::get()->queueInMainThread([] {
                            MobileUI::get().toggle();
                        });
                    });
                    btn->setID("axis-pause-button"_spr);
                    leftMenu->addChild(btn);
                    leftMenu->updateLayout();
                }
            }
        }
#endif
    }
};

#ifdef GEODE_IS_MOBILE
class $modify(AxisMobileUILayerHook, UILayer) {
    bool init(GJBaseGameLayer* bgl) {
        if (!UILayer::init(bgl)) return false;
        if (auto* fs = AxisMobileFrameStepperUI::create()) {
            this->addChild(fs, 950);
        }
        return true;
    }
};
#endif

// ============================================================================
// MobileUI Public Singleton API
// ============================================================================
MobileUI& MobileUI::get() {
    static MobileUI instance;
    return instance;
}

void MobileUI::ensureFloatingButton() {
    if (AxisOverlayButton::active()) return;
    if (auto* overlay = OverlayManager::get()) {
        if (auto* btn = AxisOverlayButton::create()) {
            overlay->addChild(btn, 10000);
        }
    }
}

void MobileUI::open() {
    openMobileShell();
}

void MobileUI::close() {
    closeMobileShell();
}

void MobileUI::toggle() {
    if (isOpen()) {
        close();
    } else {
        open();
    }
}

bool MobileUI::isOpen() const {
    return isMobileShellOpen();
}

void MobileUI::openXdBotPopup() {
    if (s_activeMacroPopup || isPopupTypeOpen<AxisMacroPopup>()) {
        return;
    }
    if (auto* pop = AxisMacroPopup::create()) {
        pop->show();
    }
}

void MobileUI::refreshFloatingButton() {
    if (auto* btn = AxisOverlayButton::active()) {
        btn->refreshStyle();
    }
}

void MobileUI::setFloatingButtonHidden(bool hidden) {
    if (auto* btn = AxisOverlayButton::active()) {
        btn->setHiddenByShell(hidden);
    }
}

} // namespace axis::ui
