#include "MobileUI.hpp"
#include "Menu.hpp"
#include "../Core/Config.hpp"
#include "../Core/Localisation.hpp"
#include "../Hacks/Hacks.hpp"
#include "../Hacks/FrameCounter.hpp"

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
#include <functional>
#include <memory>
#include <string>
#include <string_view>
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

static cocos2d::ccColor3B getAccentColor() {
    return to3B(Config::get().getColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f}));
}

static cocos2d::ccColor3B getPanelBgColor() {
    return to3B(Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f}));
}

static cocos2d::ccColor3B getSubPanelBgColor() {
    auto bg = Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
    return {
        static_cast<GLubyte>(std::clamp(bg[0] * 0.72f, 0.04f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[1] * 0.72f, 0.04f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[2] * 0.72f, 0.04f, 1.0f) * 255.0f)
    };
}

static cocos2d::ccColor3B getCardBgColor(bool active) {
    if (active) {
        auto acc = Config::get().getColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f});
        auto bg = Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
        return {
            static_cast<GLubyte>(std::clamp(bg[0] * 0.72f + acc[0] * 0.28f, 0.0f, 1.0f) * 255.0f),
            static_cast<GLubyte>(std::clamp(bg[1] * 0.72f + acc[1] * 0.28f, 0.0f, 1.0f) * 255.0f),
            static_cast<GLubyte>(std::clamp(bg[2] * 0.72f + acc[2] * 0.28f, 0.0f, 1.0f) * 255.0f)
        };
    }
    auto bg = Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
    return {
        static_cast<GLubyte>(std::clamp(bg[0] + 0.045f, 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[1] + 0.045f, 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[2] + 0.060f, 0.0f, 1.0f) * 255.0f)
    };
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
    auto* spr = CCSprite::create(spritePath);
    if (!spr) return nullptr;
    auto sz = spr->getContentSize();
    float maxDim = std::max(sz.width, sz.height);
    if (maxDim > 0.01f) {
        spr->setScale(targetSize / maxDim);
    }
    spr->setColor(color);
    return spr;
}

static char const* getFloatingLogoSpriteName(int shape = -1) {
    int idx = (shape >= 0) ? shape : Config::get().getInt("home.floating_button.shape", 0);
    switch (std::clamp(idx, 0, 5)) {
        case 0: return "axis_logo_circle.png"_spr;
        case 1: return "axis_logo_squircle.png"_spr;
        case 2: return "axis_logo_rounded.png"_spr;
        case 3: return "axis_logo_square.png"_spr;
        case 4: return "axis_logo_oval.png"_spr;
        case 5: return "axis_logo_cookie.png"_spr;
        default: return "axis_logo_circle.png"_spr;
    }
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
        {"cosmetic.hide_pause_menu", "COSMETIC/HACK_HIDE_PAUSE_MENU"},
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

        auto acc = getAccentColor();
        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{3.0f, 3.0f});
        border->setColor(acc);
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize(m_size);
        bg->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(bg, Anchor::Center);

        if (auto* ic = makeIconSprite("axis_ic_info.png"_spr, 14.0f, acc)) {
            m_mainLayer->addChildAtPosition(ic, Anchor::TopLeft, {18.0f, -18.0f});
        }

        auto* titleLbl = CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        titleLbl->limitLabelWidth(240.0f, 0.44f, 0.2f);
        titleLbl->setColor(acc);
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::TopLeft, {32.0f, -18.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({m_size.width - 16.0f, m_size.height - 16.0f});
            m_closeBtn->setScale(0.65f);
        }

        auto* boxBg = NineSlice::create("square02b_001.png");
        boxBg->setContentSize({292.0f, 84.0f});
        boxBg->setColor(getSubPanelBgColor());
        m_mainLayer->addChildAtPosition(boxBg, Anchor::Center, {0.0f, 4.0f});

        auto* descLbl = CCLabelBMFont::create(description.c_str(), "chatFont.fnt", 300.0f, kCCTextAlignmentCenter);
        if (descLbl) {
            descLbl->setWidth(300.0f);
            auto sz = descLbl->getContentSize();
            float realW = sz.width;
            float realH = sz.height;
            float centerOffX = 0.0f;
            if (auto* children = descLbl->getChildren(); children && children->count() > 0) {
                float minX = 1e9f, maxX = -1e9f;
                float minY = 1e9f, maxY = -1e9f;
                for (unsigned int i = 0; i < children->count(); ++i) {
                    if (auto* ch = static_cast<CCNode*>(children->objectAtIndex(i))) {
                        auto bb = ch->boundingBox();
                        minX = std::min(minX, bb.getMinX());
                        maxX = std::max(maxX, bb.getMaxX());
                        minY = std::min(minY, bb.getMinY());
                        maxY = std::max(maxY, bb.getMaxY());
                    }
                }
                if (maxX > minX) {
                    realW = std::max(realW, maxX - minX);
                    centerOffX = ((minX + maxX) * 0.5f) - (sz.width * 0.5f);
                }
                if (maxY > minY) {
                    realH = std::max(realH, maxY - minY);
                }
            }
            float sc = 0.62f;
            constexpr float kMaxW = 248.0f;
            constexpr float kMaxH = 72.0f;
            if (realW > 1.0f && realW * sc > kMaxW) {
                sc = std::min(sc, kMaxW / realW);
            }
            if (realH > 1.0f && realH * sc > kMaxH) {
                sc = std::min(sc, kMaxH / realH);
            }
            sc = std::max(0.24f, sc);
            descLbl->setScale(sc);
            descLbl->setColor({236, 238, 248});
            boxBg->addChildAtPosition(descLbl, Anchor::Center, {-centerOffX * sc, 0.0f});
        }

        auto* okMenu = CCMenu::create();
        okMenu->setContentSize({120.0f, 28.0f});
        auto* okSpr = NineSlice::create("square02b_001.png");
        okSpr->setContentSize({96.0f, 24.0f});
        okSpr->setColor(acc);
        auto* okLbl = CCLabelBMFont::create("OK", "bigFont.fnt");
        okLbl->setScale(0.40f);
        okLbl->setColor({20, 20, 34});
        okSpr->addChildAtPosition(okLbl, Anchor::Center);
        geode::WeakRef<AxisInfoPopup> self(this);
        auto* okBtn = CCMenuItemExt::createSpriteExtra(okSpr, [self](auto) {
            if (auto p = self.lock()) safeClosePopupDeferred(p.data());
        });
        okMenu->addChildAtPosition(okBtn, Anchor::Center);
        m_mainLayer->addChildAtPosition(okMenu, Anchor::Bottom, {0.0f, 18.0f});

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
        if (!Popup::init(280.0f, 144.0f)) return false;
        m_bgSprite->setVisible(false);

        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{3.0f, 3.0f});
        border->setColor({195, 58, 82});
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize(m_size);
        bg->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(bg, Anchor::Center);

        auto* titleLbl = CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
        titleLbl->limitLabelWidth(220.0f, 0.46f, 0.22f);
        titleLbl->setColor({245, 115, 138});
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::Top, {0.0f, -18.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({m_size.width - 16.0f, m_size.height - 16.0f});
            m_closeBtn->setScale(0.65f);
        }

        auto* msgLbl = CCLabelBMFont::create(message.c_str(), "chatFont.fnt", 320.0f, kCCTextAlignmentCenter);
        if (msgLbl) {
            msgLbl->setScale(0.75f);
            msgLbl->setColor({236, 238, 248});
            m_mainLayer->addChildAtPosition(msgLbl, Anchor::Center, {0.0f, 4.0f});
        }

        auto* btnMenu = CCMenu::create();
        btnMenu->setContentSize({230.0f, 28.0f});
        m_mainLayer->addChildAtPosition(btnMenu, Anchor::Bottom, {0.0f, 20.0f});

        geode::WeakRef<AxisConfirmPopup> self(this);
        auto* cancelSpr = NineSlice::create("square02b_001.png");
        cancelSpr->setContentSize({96.0f, 25.0f});
        cancelSpr->setColor(getCardBgColor(false));
        auto* cancelLbl = CCLabelBMFont::create("Cancel", "bigFont.fnt");
        cancelLbl->setScale(0.37f);
        cancelLbl->setColor({235, 238, 250});
        cancelSpr->addChildAtPosition(cancelLbl, Anchor::Center);
        auto* cancelBtn = CCMenuItemExt::createSpriteExtra(cancelSpr, [self](auto) {
            if (auto p = self.lock()) safeClosePopupDeferred(p.data());
        });
        btnMenu->addChildAtPosition(cancelBtn, Anchor::Left, {52.0f, 0.0f});

        auto* okSpr = NineSlice::create("square02b_001.png");
        okSpr->setContentSize({96.0f, 25.0f});
        okSpr->setColor({185, 52, 76});
        auto* okLbl = CCLabelBMFont::create(confirmText.c_str(), "bigFont.fnt");
        okLbl->setScale(0.37f);
        okLbl->setColor({255, 255, 255});
        okSpr->addChildAtPosition(okLbl, Anchor::Center);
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
        btnMenu->addChildAtPosition(okBtn, Anchor::Right, {-52.0f, 0.0f});

        return true;
    }
};

class AxisMobileMenu;
class AxisMacroPopup;
class AxisPlaybackPopup;
static AxisMobileMenu* s_activeMenu = nullptr;
static AxisMacroPopup* s_activeMacroPopup = nullptr;
static AxisPlaybackPopup* s_activePlaybackPopup = nullptr;
static int s_selectedTabIndex = 1; // 0 = Favorites, 1 = Level (opened by default)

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
        if (!Popup::init(240.0f, 130.0f)) return false;
        m_min = minVal;
        m_max = maxVal;
        m_isInt = isInt;
        m_onApply = std::move(onApply);

        m_bgSprite->setVisible(false);

        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{3.0f, 3.0f});
        border->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize(m_size);
        bg->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(bg, Anchor::Center);

        auto* titleLbl = CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
        titleLbl->limitLabelWidth(180.0f, 0.45f, 0.2f);
        titleLbl->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::Top, {0.0f, -18.0f});

        m_input = TextInput::create(160.0f, "Value");
        m_input->setCommonFilter(isInt ? CommonFilter::Int : CommonFilter::Float);
        m_input->setNumericMode(true);
        m_input->setString(isInt
            ? fmt::format("{}", static_cast<int>(std::lround(currentVal)))
            : fmt::format("{:.{}f}", currentVal, decimals));
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, {0.0f, 4.0f});

        auto* okMenu = CCMenu::create();
        okMenu->setContentSize({180.0f, 30.0f});
        auto* okSpr = NineSlice::create("square02b_001.png");
        okSpr->setContentSize({96.0f, 26.0f});
        okSpr->setColor(getAccentColor());
        auto* okLbl = CCLabelBMFont::create("Apply", "bigFont.fnt");
        okLbl->setScale(0.45f);
        okLbl->setColor({20, 20, 34});
        okSpr->addChildAtPosition(okLbl, Anchor::Center);

        geode::WeakRef<AxisValueEditPopup> self(this);
        auto* okBtn = CCMenuItemExt::createSpriteExtra(okSpr, [self](auto) {
            if (auto p = self.lock()) p->applyAndClose();
        });
        okMenu->addChildAtPosition(okBtn, Anchor::Center);
        m_mainLayer->addChildAtPosition(okMenu, Anchor::Bottom, {0.0f, 20.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({m_size.width - 16.0f, m_size.height - 16.0f});
            m_closeBtn->setScale(0.65f);
        }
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

        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{3.0f, 3.0f});
        border->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize(m_size);
        bg->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(bg, Anchor::Center);

        auto* titleLbl = CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
        titleLbl->limitLabelWidth(200.0f, 0.45f, 0.2f);
        titleLbl->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::Top, {0.0f, -18.0f});

        m_input = TextInput::create(205.0f, placeholder);
        m_input->setString(initialText);
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, {0.0f, 4.0f});

        auto* okMenu = CCMenu::create();
        okMenu->setContentSize({180.0f, 30.0f});
        auto* okSpr = NineSlice::create("square02b_001.png");
        okSpr->setContentSize({104.0f, 26.0f});
        okSpr->setColor(getAccentColor());
        if (auto* ic = makeIconSprite("axis_ic_save.png"_spr, 12.0f, {20, 20, 34})) {
            okSpr->addChildAtPosition(ic, Anchor::Left, {14.0f, 0.0f});
        }
        auto* okLbl = CCLabelBMFont::create("Apply", "bigFont.fnt");
        okLbl->setScale(0.43f);
        okLbl->setColor({20, 20, 34});
        okSpr->addChildAtPosition(okLbl, Anchor::Center, {7.0f, 0.0f});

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

        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{3.0f, 3.0f});
        border->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize(m_size);
        bg->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(bg, Anchor::Center);

        auto* titleLbl = CCLabelBMFont::create(fmt::format("{} Position", labelTitle).c_str(), "bigFont.fnt");
        titleLbl->limitLabelWidth(164.0f, 0.42f, 0.2f);
        titleLbl->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::Top, {0.0f, -16.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({m_size.width - 15.0f, m_size.height - 15.0f});
            m_closeBtn->setScale(0.65f);
        }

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
        auto* subLbl = CCLabelBMFont::create(kFullNames[curPos], "chatFont.fnt");
        subLbl->setScale(0.70f);
        subLbl->setColor({210, 214, 232});
        m_mainLayer->addChildAtPosition(subLbl, Anchor::Top, {0.0f, -33.0f});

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

                auto* spr = NineSlice::create("square02b_001.png");
                spr->setContentSize({cellW, cellH});
                spr->setColor(active ? acc : getCardBgColor(false));
                spr->setOpacity(active ? 245 : 215);

                auto* cLbl = CCLabelBMFont::create(kShort[cell], "bigFont.fnt");
                cLbl->setScale(0.38f);
                cLbl->setColor(active ? ccColor3B{20, 20, 34} : ccColor3B{235, 238, 250});
                spr->addChildAtPosition(cLbl, Anchor::Center);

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
        float span = std::max(0.0001f, m_max - m_min);
        m_t = std::clamp((val - m_min) / span, 0.0f, 1.0f);
        updateVisuals();
    }

    float getRangedValue() const {
        return m_min + (m_max - m_min) * m_t;
    }

protected:
    float m_width = 160.0f;
    float m_min = 0.0f;
    float m_max = 1.0f;
    float m_t = 0.0f;
    NineSlice* m_track = nullptr;
    NineSlice* m_fill = nullptr;
    CCSprite* m_thumb = nullptr;
    bool m_dragging = false;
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

        m_track = NineSlice::create("square02b_001.png");
        m_track->setContentSize({m_width - 12.0f, 5.0f});
        m_track->setColor({28, 28, 42});
        m_track->setPosition({m_width * 0.5f, 11.0f});
        this->addChild(m_track, 1);

        m_fill = NineSlice::create("square02b_001.png");
        m_fill->setAnchorPoint({0.0f, 0.5f});
        m_fill->setPosition({6.0f, 11.0f});
        m_fill->setColor(getAccentColor());
        this->addChild(m_fill, 2);

        m_thumb = CCSprite::create("sliderthumb.png");
        if (!m_thumb) {
            m_thumb = CCSprite::createWithSpriteFrameName("GJ_button_01.png");
        }
        if (m_thumb) {
            m_thumb->setScale(0.62f);
            m_thumb->setColor({245, 240, 255});
            this->addChild(m_thumb, 3);
        }

        setRangedValue(initialVal);
        return true;
    }

    void updateVisuals() {
        float usable = std::max(1.0f, m_width - 12.0f);
        float x = 6.0f + usable * m_t;
        if (m_fill) {
            m_fill->setContentSize({std::max(3.0f, usable * m_t), 5.0f});
            m_fill->setColor(getAccentColor());
        }
        if (m_thumb) {
            m_thumb->setPosition({x, 11.0f});
        }
    }

    void updateFromTouch(CCTouch* touch) {
        if (!touch || !this->isTouchEnabled()) return;
        CCPoint local = this->convertToNodeSpace(touch->getLocation());
        float usable = std::max(1.0f, m_width - 12.0f);
        m_t = std::clamp((local.x - 6.0f) / usable, 0.0f, 1.0f);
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
        m_dragging = true;
        if (m_thumb) m_thumb->setScale(0.74f);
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
        if (m_thumb) m_thumb->setScale(0.62f);
        if (!this->isTouchEnabled()) return;
        updateFromTouch(touch);
        if (m_onEnd) m_onEnd(getRangedValue());
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* ev) override {
        ccTouchEnded(touch, ev);
    }
};

// ============================================================================
// MobileContentBuilder: QOLMod 2-Column Grid + Full-Row Tap + Touch Sliders
// ============================================================================
class AxisMobileOptionsPopup;
static void refreshLabelsListBadges();
using OptionsBuilderFn = std::function<void(class MobileContentBuilder&)>;

class MobileContentBuilder {
public:
    MobileContentBuilder(CCNode* contentLayer, float width, ScrollLayer* scroll = nullptr)
        : m_parent(contentLayer), m_width(width), m_scroll(scroll) {}

    ~MobileContentBuilder() {
        flushPendingGrid();
    }

    void finalize() {
        flushPendingGrid();
    }

    void setFavoriteCallback(std::function<void()> cb) {
        m_onFavToggled = std::move(cb);
    }

    void addHeader(std::string const& title) {
        flushPendingGrid();
        auto* row = CCNode::create();
        row->setContentSize({m_width, 19.0f});

        auto* lbl = CCLabelBMFont::create(title.c_str(), "goldFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 12.0f, 0.44f, 0.2f);
        lbl->setColor(getAccentColor());
        row->addChildAtPosition(lbl, Anchor::Left, {4.0f, 0.0f});

        auto* line = CCLayerColor::create({203, 166, 247, 70}, m_width - 8.0f, 1.0f);
        line->setPosition({4.0f, 1.0f});
        row->addChild(line);

        m_parent->addChild(row);
    }

    void addNote(std::string const& text) {
        flushPendingGrid();
        auto* row = CCNode::create();
        row->setContentSize({m_width, 18.0f});
        auto* lbl = CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 14.0f, 0.62f, 0.3f);
        lbl->setColor({185, 190, 210});
        row->addChildAtPosition(lbl, Anchor::Left, {6.0f, 0.0f});
        m_parent->addChild(row);
    }

    // 2-column grid item (QOLMod-style): whole row card + checkbox are tappable!
    void addToggle(
        std::string const& label,
        std::string const& key,
        OptionsBuilderFn optionsFn = nullptr,
        std::function<void(bool)> onChanged = nullptr
    ) {
        float colW = (m_width - 4.0f) * 0.5f;
        auto* card = makeToggleCard(colW, label, key, std::move(optionsFn), std::move(onChanged));
        pushGridItem(card);
    }

    // Full-width row toggle + color swatch (cleanly spaced in popups / Universal)
    void addToggleWithColor(
        std::string const& label,
        std::string const& toggleKey,
        std::string const& colorKey,
        std::function<void()> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 30.0f});

        bool curVal = Config::get().getBool(toggleKey, false);
        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 28.0f});
        bg->setColor(getCardBgColor(curVal));
        bg->setOpacity(curVal ? 215 : 170);
        menu->addChildAtPosition(bg, Anchor::Center);

        geode::WeakRef<NineSlice> weakBg(bg);
        auto* toggler = CCMenuItemExt::createTogglerWithStandardSprites(0.70f, [toggleKey, weakBg, onChanged](CCMenuItemToggler* sender) {
            bool newVal = !sender->isToggled();
            Config::get().setBool(toggleKey, newVal);
            Config::get().markDirty();
            if (auto b = weakBg.lock()) {
                b->setColor(getCardBgColor(newVal));
                b->setOpacity(newVal ? 215 : 170);
            }
            if (onChanged) onChanged();
        });
        toggler->toggle(curVal);
        menu->addChildAtPosition(toggler, Anchor::Left, {16.0f, 0.0f});

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 92.0f, 0.42f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {33.0f, 0.0f});

        // Wide invisible hit area over label so tapping the text also toggles!
        auto* tapHit = CCNode::create();
        tapHit->setContentSize({m_width - 84.0f, 28.0f});
        geode::WeakRef<CCMenuItemToggler> weakTg(toggler);
        auto* tapBtn = CCMenuItemExt::createSpriteExtra(tapHit, [weakTg](auto) {
            if (auto tg = weakTg.lock()) tg->activate();
        });
        tapBtn->m_scaleMultiplier = 1.0f;
        menu->addChildAtPosition(tapBtn, Anchor::Left, {(m_width - 84.0f) * 0.5f + 26.0f, 0.0f});

        if (auto* infoSpr = makeIconSprite("axis_ic_info.png"_spr, 11.0f, {175, 182, 212})) {
            infoSpr->setOpacity(195);
            auto* infoBtn = CCMenuItemExt::createSpriteExtra(infoSpr, [label, toggleKey](auto) {
                if (auto* pop = AxisInfoPopup::create(label, getHackDescription(toggleKey, label))) {
                    pop->show();
                }
            });
            menu->addChildAtPosition(infoBtn, Anchor::Right, {-38.0f, 0.0f});
        }

        auto* swatch = ColorChannelSprite::create();
        swatch->setScale(0.60f);
        swatch->setColor(to3B(Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f})));
        geode::WeakRef<ColorChannelSprite> weakSwatch(swatch);
        auto* colBtn = CCMenuItemExt::createSpriteExtra(swatch, [colorKey, weakSwatch, onChanged](auto) {
            auto c = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
            auto* picker = ColorPickPopup::create(to4B(c));
            picker->setCallback([colorKey, weakSwatch, onChanged](cocos2d::ccColor4B const& chosen) {
                Config::get().setColor(colorKey, {
                    chosen.r / 255.0f, chosen.g / 255.0f, chosen.b / 255.0f, chosen.a / 255.0f
                });
                Config::get().markDirty();
                if (auto sw = weakSwatch.lock()) sw->setColor({chosen.r, chosen.g, chosen.b});
                if (onChanged) onChanged();
            });
            picker->show();
        });
        menu->addChildAtPosition(colBtn, Anchor::Right, {-17.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addColor(
        std::string const& label,
        std::string const& colorKey,
        std::function<void()> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 30.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 28.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 60.0f, 0.42f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {10.0f, 0.0f});

        auto* swatch = ColorChannelSprite::create();
        swatch->setScale(0.60f);
        swatch->setColor(to3B(Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f})));
        geode::WeakRef<ColorChannelSprite> weakSwatch(swatch);
        auto* colBtn = CCMenuItemExt::createSpriteExtra(swatch, [colorKey, weakSwatch, onChanged](auto) {
            auto c = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
            auto* picker = ColorPickPopup::create(to4B(c));
            picker->setCallback([colorKey, weakSwatch, onChanged](cocos2d::ccColor4B const& chosen) {
                Config::get().setColor(colorKey, {
                    chosen.r / 255.0f, chosen.g / 255.0f, chosen.b / 255.0f, chosen.a / 255.0f
                });
                Config::get().markDirty();
                if (auto sw = weakSwatch.lock()) sw->setColor({chosen.r, chosen.g, chosen.b});
                if (onChanged) onChanged();
            });
            picker->show();
        });
        menu->addChildAtPosition(colBtn, Anchor::Right, {-18.0f, 0.0f});

        m_parent->addChild(menu);
    }

    // Smooth draggable touch slider + clickable value badge to enter exact values
    void addFloatSlider(
        std::string const& label,
        std::string const& key,
        float minVal,
        float maxVal,
        int decimals = 2,
        std::string const& suffix = "",
        std::function<void(float)> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* container = CCNode::create();
        container->setContentSize({m_width, 40.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 38.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        container->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 84.0f, 0.38f, 0.18f);
        container->addChildAtPosition(lbl, Anchor::TopLeft, {8.0f, -10.0f});

        float initVal = std::clamp(Config::get().getFloat(key, minVal), minVal, maxVal);
        auto fmtVal = [decimals, suffix](float v) {
            return fmt::format("{:.{}f}{}", v, decimals, suffix);
        };

        auto* valBadgeBg = NineSlice::create("square02b_001.png");
        valBadgeBg->setContentSize({64.0f, 15.0f});
        valBadgeBg->setColor(getAccentColor());
        valBadgeBg->setOpacity(225);
        auto* valLbl = CCLabelBMFont::create(fmtVal(initVal).c_str(), "bigFont.fnt");
        valLbl->limitLabelWidth(58.0f, 0.31f, 0.16f);
        valLbl->setColor({20, 20, 34});
        valBadgeBg->addChildAtPosition(valLbl, Anchor::Center);

        geode::WeakRef<CCLabelBMFont> weakLbl(valLbl);
        AxisTouchSlider* slider = AxisTouchSlider::create(
            m_width - 14.0f, minVal, maxVal, initVal,
            [key, decimals, suffix, weakLbl, onChanged, fmtVal](float val) {
                Config::get().setFloat(key, val);
                Config::get().syncFastCache();
                if (auto l = weakLbl.lock()) {
                    l->setString(fmtVal(val).c_str());
                    l->limitLabelWidth(58.0f, 0.31f, 0.16f);
                }
                if (onChanged) onChanged(val);
            },
            [key](float val) {
                Config::get().setFloat(key, val);
                Config::get().markDirty();
            }
        );
        container->addChildAtPosition(slider, Anchor::Bottom, {0.0f, 12.0f});

        auto* badgeMenu = CCMenu::create();
        badgeMenu->setContentSize({68.0f, 17.0f});
        geode::WeakRef<AxisTouchSlider> weakSlider(slider);
        auto* valBtn = CCMenuItemExt::createSpriteExtra(valBadgeBg, [label, key, minVal, maxVal, decimals, fmtVal, weakLbl, weakSlider, onChanged](auto) {
            float cur = Config::get().getFloat(key, minVal);
            auto* pop = AxisValueEditPopup::create(label, cur, minVal, maxVal, false, decimals,
                [key, fmtVal, weakLbl, weakSlider, onChanged](float v) {
                    Config::get().setFloat(key, v);
                    Config::get().markDirty();
                    if (auto l = weakLbl.lock()) {
                        l->setString(fmtVal(v).c_str());
                        l->limitLabelWidth(58.0f, 0.31f, 0.16f);
                    }
                    if (auto s = weakSlider.lock()) s->setRangedValue(v);
                    if (onChanged) onChanged(v);
                });
            if (pop) pop->show();
        });
        badgeMenu->addChildAtPosition(valBtn, Anchor::Center);
        container->addChildAtPosition(badgeMenu, Anchor::TopRight, {-38.0f, -10.0f});

        m_parent->addChild(container);
    }

    void addIntSlider(
        std::string const& label,
        std::string const& key,
        int minVal,
        int maxVal,
        std::string const& suffix = "",
        std::function<void(int)> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* container = CCNode::create();
        container->setContentSize({m_width, 40.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 38.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        container->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 84.0f, 0.38f, 0.18f);
        container->addChildAtPosition(lbl, Anchor::TopLeft, {8.0f, -10.0f});

        int initVal = std::clamp(Config::get().getInt(key, minVal), minVal, maxVal);
        auto fmtVal = [suffix](int v) {
            return fmt::format("{}{}", v, suffix);
        };

        auto* valBadgeBg = NineSlice::create("square02b_001.png");
        valBadgeBg->setContentSize({64.0f, 15.0f});
        valBadgeBg->setColor(getAccentColor());
        valBadgeBg->setOpacity(225);
        auto* valLbl = CCLabelBMFont::create(fmtVal(initVal).c_str(), "bigFont.fnt");
        valLbl->limitLabelWidth(58.0f, 0.31f, 0.16f);
        valLbl->setColor({20, 20, 34});
        valBadgeBg->addChildAtPosition(valLbl, Anchor::Center);

        geode::WeakRef<CCLabelBMFont> weakLbl(valLbl);
        AxisTouchSlider* slider = AxisTouchSlider::create(
            m_width - 14.0f, static_cast<float>(minVal), static_cast<float>(maxVal), static_cast<float>(initVal),
            [key, minVal, maxVal, weakLbl, onChanged, fmtVal](float val) {
                int iv = std::clamp(static_cast<int>(std::lround(val)), minVal, maxVal);
                Config::get().setInt(key, iv);
                Config::get().syncFastCache();
                if (auto l = weakLbl.lock()) {
                    l->setString(fmtVal(iv).c_str());
                    l->limitLabelWidth(58.0f, 0.31f, 0.16f);
                }
                if (onChanged) onChanged(iv);
            },
            [key, minVal, maxVal](float val) {
                int iv = std::clamp(static_cast<int>(std::lround(val)), minVal, maxVal);
                Config::get().setInt(key, iv);
                Config::get().markDirty();
            }
        );
        container->addChildAtPosition(slider, Anchor::Bottom, {0.0f, 12.0f});

        auto* badgeMenu = CCMenu::create();
        badgeMenu->setContentSize({68.0f, 17.0f});
        geode::WeakRef<AxisTouchSlider> weakSlider(slider);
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
                        l->limitLabelWidth(58.0f, 0.31f, 0.16f);
                    }
                    if (auto s = weakSlider.lock()) s->setRangedValue(static_cast<float>(iv));
                    if (onChanged) onChanged(iv);
                });
            if (pop) pop->show();
        });
        badgeMenu->addChildAtPosition(valBtn, Anchor::Center);
        container->addChildAtPosition(badgeMenu, Anchor::TopRight, {-38.0f, -10.0f});

        m_parent->addChild(container);
    }

    void addCycle(
        std::string const& label,
        std::string const& key,
        std::vector<std::string> options,
        std::function<void(int)> onChanged = nullptr
    ) {
        if (options.empty()) return;
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 30.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 28.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 154.0f, 0.40f, 0.18f);
        menu->addChildAtPosition(lbl, Anchor::Left, {8.0f, 0.0f});

        int cur = std::clamp(Config::get().getInt(key, 0), 0, static_cast<int>(options.size()) - 1);
        auto* valLbl = CCLabelBMFont::create(options[cur].c_str(), "bigFont.fnt");
        valLbl->limitLabelWidth(90.0f, 0.37f, 0.18f);
        valLbl->setColor(getAccentColor());
        menu->addChildAtPosition(valLbl, Anchor::Right, {-68.0f, 0.0f});

        geode::WeakRef<CCLabelBMFont> weakLbl(valLbl);
        auto* leftSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        leftSpr->setScale(0.46f);
        auto* leftBtn = CCMenuItemExt::createSpriteExtra(leftSpr, [key, options, weakLbl, onChanged](auto) {
            int count = static_cast<int>(options.size());
            int idx = (Config::get().getInt(key, 0) - 1 + count) % count;
            Config::get().setInt(key, idx);
            Config::get().markDirty();
            if (auto l = weakLbl.lock()) {
                l->setString(options[idx].c_str());
                l->limitLabelWidth(90.0f, 0.37f, 0.18f);
            }
            if (onChanged) onChanged(idx);
        });
        menu->addChildAtPosition(leftBtn, Anchor::Right, {-124.0f, 0.0f});

        auto* rightSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        rightSpr->setScale(0.46f);
        rightSpr->setFlipX(true);
        auto* rightBtn = CCMenuItemExt::createSpriteExtra(rightSpr, [key, options, weakLbl, onChanged](auto) {
            int count = static_cast<int>(options.size());
            int idx = (Config::get().getInt(key, 0) + 1) % count;
            Config::get().setInt(key, idx);
            Config::get().markDirty();
            if (auto l = weakLbl.lock()) {
                l->setString(options[idx].c_str());
                l->limitLabelWidth(90.0f, 0.37f, 0.18f);
            }
            if (onChanged) onChanged(idx);
        });
        menu->addChildAtPosition(rightBtn, Anchor::Right, {-14.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addTextInput(
        std::string const& label,
        std::string const& key,
        std::string const& placeholder,
        std::function<void(std::string const&)> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 32.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 30.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width * 0.36f, 0.38f, 0.18f);
        menu->addChildAtPosition(lbl, Anchor::Left, {8.0f, 0.0f});

        auto* input = TextInput::create(m_width * 0.54f, placeholder);
        input->setScale(0.76f);
        input->setString(Config::get().getString(key, ""));
        input->setCallback([key, onChanged](std::string const& s) {
            Config::get().setString(key, s);
            Config::get().markDirty();
            if (onChanged) onChanged(s);
        });
        menu->addChildAtPosition(input, Anchor::Right, {-m_width * 0.25f - 8.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addButton(
        std::string const& label,
        std::function<void()> onClick,
        bool accent = false,
        char const* iconPath = nullptr
    ) {
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 30.0f});

        auto* spr = NineSlice::create("square02b_001.png");
        spr->setContentSize({m_width - 4.0f, 26.0f});
        spr->setColor(accent ? getAccentColor() : getCardBgColor(false));
        spr->setOpacity(accent ? 235 : 210);

        ccColor3B fg = accent ? ccColor3B{20, 20, 34} : ccColor3B{245, 246, 252};
        bool hasIcon = false;
        if (auto* ic = makeIconSprite(iconPath, 13.0f, accent ? fg : getAccentColor())) {
            spr->addChildAtPosition(ic, Anchor::Left, {14.0f, 0.0f});
            hasIcon = true;
        }

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->limitLabelWidth(m_width - (hasIcon ? 42.0f : 22.0f), 0.41f, 0.18f);
        if (accent) lbl->setColor(fg);
        spr->addChildAtPosition(lbl, Anchor::Center, {hasIcon ? 7.0f : 0.0f, 0.0f});

        auto* btn = CCMenuItemExt::createSpriteExtra(spr, [onClick](auto) {
            if (onClick) {
                geode::Loader::get()->queueInMainThread([onClick]() { onClick(); });
            }
        });
        menu->addChildAtPosition(btn, Anchor::Center);
        m_parent->addChild(menu);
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
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 29.0f});
        float btnW = (m_width - 8.0f) * 0.5f;

        auto makeBtn = [&](std::string const& label, std::function<void()> cb, bool accent, char const* iconPath, Anchor anchor, float xOff) {
            auto* spr = NineSlice::create("square02b_001.png");
            spr->setContentSize({btnW, 25.0f});
            spr->setColor(accent ? getAccentColor() : getCardBgColor(false));
            spr->setOpacity(accent ? 235 : 210);
            ccColor3B fg = accent ? ccColor3B{20, 20, 34} : ccColor3B{245, 246, 252};
            bool hasIcon = false;
            if (auto* ic = makeIconSprite(iconPath, 12.0f, accent ? fg : getAccentColor())) {
                spr->addChildAtPosition(ic, Anchor::Left, {12.0f, 0.0f});
                hasIcon = true;
            }
            auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
            lbl->limitLabelWidth(btnW - (hasIcon ? 30.0f : 12.0f), 0.38f, 0.17f);
            if (accent) lbl->setColor(fg);
            spr->addChildAtPosition(lbl, Anchor::Center, {hasIcon ? 6.0f : 0.0f, 0.0f});

            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
                if (cb) {
                    geode::Loader::get()->queueInMainThread([cb]() { cb(); });
                }
            });
            menu->addChildAtPosition(btn, anchor, {xOff, 0.0f});
        };

        makeBtn(label1, std::move(cb1), accent1, icon1, Anchor::Left, btnW * 0.5f + 2.0f);
        makeBtn(label2, std::move(cb2), accent2, icon2, Anchor::Right, -(btnW * 0.5f + 2.0f));
        m_parent->addChild(menu);
    }

    void addButtonRow(std::vector<std::pair<std::string, std::function<void()>>> items) {
        if (items.empty()) return;
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 28.0f});
        int n = static_cast<int>(items.size());
        float gap = 4.0f;
        float btnW = (m_width - gap * static_cast<float>(n - 1) - 2.0f) / static_cast<float>(n);
        for (int i = 0; i < n; ++i) {
            auto* spr = NineSlice::create("square02b_001.png");
            spr->setContentSize({btnW, 24.0f});
            spr->setColor(getCardBgColor(false));
            spr->setOpacity(210);
            auto* lbl = CCLabelBMFont::create(items[i].first.c_str(), "bigFont.fnt");
            lbl->limitLabelWidth(btnW - 8.0f, 0.36f, 0.16f);
            lbl->setColor(getAccentColor());
            spr->addChildAtPosition(lbl, Anchor::Center);

            auto cb = items[i].second;
            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
                if (cb) {
                    geode::Loader::get()->queueInMainThread([cb]() { cb(); });
                }
            });
            float cx = 1.0f + btnW * 0.5f + static_cast<float>(i) * (btnW + gap);
            btn->setPosition({cx, 14.0f});
            menu->addChild(btn);
        }
        m_parent->addChild(menu);
    }

    void addAlignmentGrid(std::string const& label, std::string const& key) {
        flushPendingGrid();
        constexpr float kRowH = 74.0f;
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, kRowH});

        auto* card = NineSlice::create("square02b_001.png");
        card->setContentSize({m_width - 2.0f, kRowH - 4.0f});
        card->setColor(getCardBgColor(false));
        card->setOpacity(170);
        menu->addChildAtPosition(card, Anchor::Center);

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

        int curPos = std::clamp(Config::get().getInt(key, 0), 0, 8);
        auto* titleLbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        titleLbl->limitLabelWidth(130.0f, 0.37f, 0.16f);
        titleLbl->setColor({245, 246, 252});
        menu->addChildAtPosition(titleLbl, Anchor::Left, {12.0f, 10.0f});

        auto* subLbl = CCLabelBMFont::create(kNames[curPos], "chatFont.fnt");
        subLbl->setAnchorPoint({0.0f, 0.5f});
        subLbl->setScale(0.66f);
        subLbl->setColor(getAccentColor());
        menu->addChildAtPosition(subLbl, Anchor::Left, {12.0f, -10.0f});

        struct GridRefs {
            std::array<geode::WeakRef<NineSlice>, 9> bgs{};
            std::array<geode::WeakRef<CCLabelBMFont>, 9> lbls{};
            geode::WeakRef<CCLabelBMFont> sub;
        };
        auto refs = std::make_shared<GridRefs>();
        refs->sub = subLbl;

        auto refreshGrid = [refs, key](int selPos) {
            auto acc = getAccentColor();
            for (int cell = 0; cell < 9; ++cell) {
                bool on = (kGridPos[cell] == selPos);
                if (auto b = refs->bgs[cell].lock()) {
                    b->setColor(on ? acc : ccColor3B{34, 35, 52});
                    b->setOpacity(on ? 245 : 210);
                }
                if (auto l = refs->lbls[cell].lock()) {
                    l->setColor(on ? ccColor3B{20, 20, 34} : ccColor3B{215, 218, 236});
                }
            }
            if (auto s = refs->sub.lock(); s && selPos >= 0 && selPos < 9) {
                s->setString(kNames[selPos]);
            }
        };

        constexpr float cellW = 32.0f;
        constexpr float cellH = 18.0f;
        constexpr float gapX = 3.0f;
        constexpr float gapY = 3.0f;
        float rightEdge = m_width - 12.0f;

        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                int cell = r * 3 + c;
                int targetPos = kGridPos[cell];
                auto* spr = NineSlice::create("square02b_001.png");
                spr->setContentSize({cellW, cellH});
                auto* cLbl = CCLabelBMFont::create(kShort[cell], "bigFont.fnt");
                cLbl->setScale(0.28f);
                spr->addChildAtPosition(cLbl, Anchor::Center);
                refs->bgs[cell] = spr;
                refs->lbls[cell] = cLbl;

                auto* btn = CCMenuItemExt::createSpriteExtra(spr, [key, targetPos, refreshGrid](auto) {
                    Config::get().setInt(key, targetPos);
                    Config::get().markDirty();
                    refreshGrid(targetPos);
                });
                float cx = rightEdge - (2 - c) * (cellW + gapX) - cellW * 0.5f;
                float cy = kRowH * 0.5f + (1 - r) * (cellH + gapY);
                btn->setPosition({cx, cy});
                menu->addChild(btn);
            }
        }
        refreshGrid(curPos);
        m_parent->addChild(menu);
    }

    void addCustomNode(CCNode* node) {
        flushPendingGrid();
        if (node && m_parent) {
            m_parent->addChild(node);
        }
    }

    ScrollLayer* scrollLayer() const { return m_scroll; }
    float contentWidth() const { return m_width; }

private:
    CCNode* m_parent = nullptr;
    float m_width = 320.0f;
    ScrollLayer* m_scroll = nullptr;
    CCNode* m_pendingLeftCard = nullptr;
    std::function<void()> m_onFavToggled;

    CCNode* makeToggleCard(
        float colW,
        std::string const& label,
        std::string const& key,
        OptionsBuilderFn optionsFn,
        std::function<void(bool)> onChanged
    );

    void pushGridItem(CCNode* card) {
        if (!m_pendingLeftCard) {
            m_pendingLeftCard = card;
        } else {
            auto* row = CCNode::create();
            row->setContentSize({m_width, 29.0f});
            m_pendingLeftCard->setPosition({0.0f, 0.0f});
            card->setPosition({m_width - card->getContentWidth(), 0.0f});
            row->addChild(m_pendingLeftCard);
            row->addChild(card);
            m_parent->addChild(row);
            m_pendingLeftCard = nullptr;
        }
    }

    void flushPendingGrid() {
        if (m_pendingLeftCard) {
            auto* row = CCNode::create();
            row->setContentSize({m_width, 29.0f});
            m_pendingLeftCard->setPosition({0.0f, 0.0f});
            row->addChild(m_pendingLeftCard);
            m_parent->addChild(row);
            m_pendingLeftCard = nullptr;
        }
    }
};

// ============================================================================
// AxisMobileOptionsPopup: Modal Options Popup (with 2-column grid + Sliders)
// ============================================================================
class AxisMobileOptionsPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisMobileOptionsPopup* create(std::string const& title, OptionsBuilderFn builder) {
        if (isPopupTypeOpen<AxisMobileOptionsPopup>()) return nullptr;
        auto* ret = new AxisMobileOptionsPopup();
        if (ret && ret->initWithBuilder(title, std::move(builder))) {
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
        Config::get().flushSave(true);
        refreshLabelsListBadges();
        Popup::onClose(sender);
    }

protected:
    bool m_closing = false;
    bool m_closed = false;

    bool initWithBuilder(std::string const& title, OptionsBuilderFn builder) {
        if (!Popup::init(370.0f, 236.0f)) return false;

        m_bgSprite->setVisible(false);

        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{3.0f, 3.0f});
        border->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* panel = NineSlice::create("square02b_001.png");
        panel->setContentSize(m_size);
        panel->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(panel, Anchor::Center);

        auto* titleLbl = CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
        titleLbl->limitLabelWidth(290.0f, 0.52f, 0.25f);
        titleLbl->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::Top, {0.0f, -18.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({m_size.width - 18.0f, m_size.height - 18.0f});
            m_closeBtn->setScale(0.75f);
        }

        CCSize listSize{342.0f, 190.0f};
        auto* listBg = NineSlice::create("square02b_001.png");
        listBg->setContentSize(listSize + CCSize{8.0f, 6.0f});
        listBg->setColor(getSubPanelBgColor());
        m_mainLayer->addChildAtPosition(listBg, Anchor::Bottom, {0.0f, listSize.height * 0.5f + 10.0f});

        auto* scroll = ScrollLayer::create(listSize);
        scroll->setAnchorPoint({0.0f, 0.0f});
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(8.0f);
        scroll->setPosition({(m_size.width - listSize.width) * 0.5f - 4.0f, 10.0f});

        {
            MobileContentBuilder contentBuilder(scroll->m_contentLayer, listSize.width - 8.0f);
            if (builder) builder(contentBuilder);
            contentBuilder.finalize();
        }

        scroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
        scroll->scrollToTop();
        m_mainLayer->addChild(scroll, 2);

        auto* scrollbar = Scrollbar::create(scroll);
        scrollbar->setPosition({m_size.width - 10.0f, 10.0f + listSize.height * 0.5f});
        m_mainLayer->addChild(scrollbar, 3);

        return true;
    }
};

CCNode* MobileContentBuilder::makeToggleCard(
    float colW,
    std::string const& label,
    std::string const& key,
    OptionsBuilderFn optionsFn,
    std::function<void(bool)> onChanged
) {
    auto* menu = CCMenu::create();
    menu->setContentSize({colW, 28.0f});
    menu->setAnchorPoint({0.0f, 0.0f});

    bool curVal = Config::get().getBool(key, false);
    auto* bg = NineSlice::create("square02b_001.png");
    bg->setContentSize({colW, 27.0f});
    bg->setColor(getCardBgColor(curVal));
    bg->setOpacity(curVal ? 225 : 170);
    menu->addChildAtPosition(bg, Anchor::Center);

    bool isCheating = Config::get().isKeyFlaggedByRuleset(key);
    auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
    lbl->setAnchorPoint({0.0f, 0.5f});
    float rightReserve = optionsFn ? 50.0f : 34.5f;
    float textMaxW = std::max(40.0f, colW - 26.5f - rightReserve);
    lbl->limitLabelWidth(textMaxW, 0.34f, 0.14f);
    lbl->setColor(isCheating ? ccColor3B{243, 165, 188} : ccColor3B{245, 246, 252});
    menu->addChildAtPosition(lbl, Anchor::Left, {25.0f, 0.0f});

    geode::WeakRef<NineSlice> weakBg(bg);
    auto* toggler = CCMenuItemExt::createTogglerWithStandardSprites(0.62f, [key, weakBg, onChanged](CCMenuItemToggler* sender) {
        bool newVal = !sender->isToggled();
        Config::get().setBool(key, newVal);
        Config::get().markDirty();
        if (auto b = weakBg.lock()) {
            b->setColor(getCardBgColor(newVal));
            b->setOpacity(newVal ? 225 : 170);
        }
        if (onChanged) onChanged(newVal);
    });
    toggler->toggle(curVal);
    menu->addChildAtPosition(toggler, Anchor::Left, {13.5f, 0.0f});

    // Make the label/card area toggle the hack on tap (stopping before ! / star / gear icons)
    float tapW = std::max(40.0f, colW - rightReserve);
    auto* tapZone = CCNode::create();
    tapZone->setContentSize({tapW, 27.0f});
    geode::WeakRef<CCMenuItemToggler> weakTg(toggler);
    auto* rowTapBtn = CCMenuItemExt::createSpriteExtra(tapZone, [weakTg](auto) {
        if (auto tg = weakTg.lock()) tg->activate();
    });
    rowTapBtn->m_scaleMultiplier = 1.0f;
    menu->addChildAtPosition(rowTapBtn, Anchor::Left, {tapW * 0.5f + 1.0f, 0.0f});

    // Info "!" button showing what the hack does
    if (auto* infoSpr = makeIconSprite("axis_ic_info.png"_spr, 10.5f, {175, 182, 212})) {
        infoSpr->setOpacity(195);
        auto* infoBtn = CCMenuItemExt::createSpriteExtra(infoSpr, [label, key](auto) {
            if (auto* pop = AxisInfoPopup::create(label, getHackDescription(key, label))) {
                pop->show();
            }
        });
        float infoX = optionsFn ? -42.0f : -26.5f;
        menu->addChildAtPosition(infoBtn, Anchor::Right, {infoX, 0.0f});
    }

    // Crisp Lucide Star favorite button: gray outline by default, yellow filled when saved
    bool isFav = Config::get().isFavorite(key);
    auto* starOff = makeIconSprite("axis_ic_star.png"_spr, 11.0f, {135, 140, 165});
    auto* starOn = makeIconSprite("axis_ic_star_fill.png"_spr, 11.0f, {255, 212, 68});
    if (starOff && starOn) {
        starOff->setOpacity(115);
        auto onFavCb = m_onFavToggled;
        auto* favToggler = CCMenuItemExt::createToggler(starOn, starOff, [key, label, onFavCb](CCMenuItemToggler*) {
            Config::get().toggleFavorite(key, label);
            if (onFavCb) {
                Loader::get()->queueInMainThread([onFavCb] { onFavCb(); });
            }
        });
        favToggler->toggle(isFav);
        float starX = optionsFn ? -26.5f : -11.0f;
        menu->addChildAtPosition(favToggler, Anchor::Right, {starX, 0.0f});
    }

    if (optionsFn) {
        CCSprite* gearSpr = makeIconSprite("axis_ic_settings.png"_spr, 12.0f, getAccentColor());
        if (!gearSpr) {
            gearSpr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn02_001.png");
            if (gearSpr) gearSpr->setScale(0.46f);
        }
        if (gearSpr) {
            auto* gearBtn = CCMenuItemExt::createSpriteExtra(gearSpr, [label, optionsFn](auto) {
                if (auto* pop = AxisMobileOptionsPopup::create(label, optionsFn)) {
                    pop->show();
                }
            });
            menu->addChildAtPosition(gearBtn, Anchor::Right, {-11.0f, 0.0f});
        }
    }

    return menu;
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
};

static std::vector<StatusLabelSpec> getAllStatusLabelSpecs() {
    auto mk = [](std::string label, std::string key, bool hasUnits, StatusQuickKind quick, std::function<void(MobileContentBuilder&)> extra = nullptr) -> StatusLabelSpec {
        OptionsBuilderFn fn = [key, hasUnits, extra](MobileContentBuilder& b) {
            addStatusItemOptions(b, key, hasUnits, extra);
        };
        return {std::move(label), std::move(key), hasUnits, quick, std::move(fn)};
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
        NineSlice* quickBg = nullptr;
        CCLabelBMFont* quickLbl = nullptr;
        NineSlice* alignBg = nullptr;
        CCLabelBMFont* alignLbl = nullptr;
        NineSlice* posBg = nullptr;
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
        auto* menuNode = reinterpret_cast<CCNode*>(s_activeMenu);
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
            r.alignLbl->limitLabelWidth(34.0f, 0.27f, 0.14f);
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
            r.quickLbl->limitLabelWidth(40.0f, 0.27f, 0.14f);
            r.quickBg->setColor(on ? acc : ccColor3B{36, 38, 56});
            r.quickBg->setOpacity(on ? 225 : 210);
            r.quickLbl->setColor(on ? ccColor3B{20, 20, 34} : ccColor3B{210, 214, 232});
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
            auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
            lbl->setAnchorPoint({0.0f, 0.5f});
            lbl->limitLabelWidth(104.0f, 0.34f, 0.15f);
            lbl->setColor({245, 246, 252});
            lbl->setPosition({45.0f, kRowH * 0.5f});
            menu->addChild(lbl, 2);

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
                    if (auto* pop = AxisMobileOptionsPopup::create(label, optsFn)) {
                        pop->show();
                    }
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
            auto* posBg = NineSlice::create("square02b_001.png");
            posBg->setContentSize({28.0f, 19.0f});
            posBg->setColor({36, 38, 56});
            posBg->setOpacity(220);
            auto* posLbl = CCLabelBMFont::create("TL", "bigFont.fnt");
            posLbl->setScale(0.27f);
            posBg->addChildAtPosition(posLbl, Anchor::Center);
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
            auto* alignBg = NineSlice::create("square02b_001.png");
            alignBg->setContentSize({35.0f, 19.0f});
            alignBg->setColor({36, 38, 56});
            alignBg->setOpacity(215);
            auto* alignLbl = CCLabelBMFont::create("Auto", "bigFont.fnt");
            alignLbl->setScale(0.26f);
            alignLbl->setColor({220, 224, 240});
            alignBg->addChildAtPosition(alignLbl, Anchor::Center);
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
                auto* qBg = NineSlice::create("square02b_001.png");
                qBg->setContentSize({42.0f, 19.0f});
                auto* qLbl = CCLabelBMFont::create("", "bigFont.fnt");
                qLbl->setScale(0.26f);
                qBg->addChildAtPosition(qLbl, Anchor::Center);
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
        b.addToggleWithColor("Background", "level.show_layout.bg", "level.show_layout.bg_color");
        b.addToggleWithColor("Ground", "level.show_layout.ground", "level.show_layout.ground_color");
        b.addToggleWithColor("Middle Ground", "level.show_layout.mg", "level.show_layout.mg_color");
        b.addToggleWithColor("Objects", "level.show_layout.obj", "level.show_layout.obj_color");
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

static std::vector<SearchableHack> getAllSearchableHacks() {
    std::vector<SearchableHack> hacks = {
        // Level (working Android gameplay features only)
        {"Level", "Noclip", "level.noclip", makeNoclipOptions()},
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
        {"Level", "Frame Stepper", "level.frame_stepper", nullptr},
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
        {"Cosmetic", "Hide Pause Menu", "cosmetic.hide_pause_menu", nullptr},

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
// AxisMobileMenu: Streamlined QOLMod × Eclipse 480x280 Popup (Zero Sidebar Scroll!)
// ============================================================================
class AxisMobileMenu : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisMobileMenu* create() {
        auto* ret = new AxisMobileMenu();
        if (ret && ret->initMobile()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void closeNow() {
        if (m_closing) return;
        if (auto inp = m_searchInput.lock()) {
            inp->unfocus();
            inp->setCallback(nullptr);
            inp->setEnterCallback(nullptr);
        }
        m_searchInput = {};
        if (s_activeMenu == this) s_activeMenu = nullptr;
        safeClosePopupDeferred(this);
    }

protected:
    struct TabDef {
        std::string name;
        char const* icon;
        std::function<void(MobileContentBuilder&)> draw;
    };

    std::vector<TabDef> m_tabs;
    std::vector<NineSlice*> m_tabBgs;
    std::vector<CCLabelBMFont*> m_tabLabels;
    std::vector<CCSprite*> m_tabIcons;
    CCNode* m_contentHost = nullptr;
    CCLabelBMFont* m_headerSubtitle = nullptr;
    CCLabelBMFont* m_statusBadgeLbl = nullptr;
    NineSlice* m_statusBadgeBg = nullptr;
    NineSlice* m_borderBg = nullptr;
    NineSlice* m_panelBg = nullptr;
    NineSlice* m_sidebarBg = nullptr;
    NineSlice* m_contentBg = nullptr;
    bool m_searchMode = false;
    bool m_closing = false;
    bool m_closed = false;
    std::string m_searchQuery;
    geode::WeakRef<TextInput> m_searchInput;

    ~AxisMobileMenu() override {
        if (s_activeMenu == this) {
            s_activeMenu = nullptr;
        }
    }

    void applyThemePreset(int preset) {
        Config::get().setInt("home.theme", preset);
        switch (preset) {
            case 0: // Axis Mauve (Default)
                Config::get().setColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.796f, 0.651f, 0.969f, 1.0f});
                Config::get().setColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
                break;
            case 1: // Axis Rose
                Config::get().setColor("home.theme.accent", {0.910f, 0.220f, 0.400f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.910f, 0.220f, 0.400f, 1.0f});
                Config::get().setColor("home.theme.background", {0.165f, 0.165f, 0.165f, 1.0f});
                break;
            case 2: // Axis Teal
                Config::get().setColor("home.theme.accent", {0.302f, 0.749f, 0.612f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.302f, 0.749f, 0.612f, 1.0f});
                Config::get().setColor("home.theme.background", {0.161f, 0.161f, 0.161f, 1.0f});
                break;
            case 3: // Classic Dark
                Config::get().setColor("home.theme.accent", {0.85f, 0.85f, 0.85f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.22f, 0.22f, 0.22f, 1.0f});
                Config::get().setColor("home.theme.background", {0.12f, 0.12f, 0.12f, 1.0f});
                break;
            case 4: // Crimson
                Config::get().setColor("home.theme.accent", {0.92f, 0.18f, 0.22f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.92f, 0.18f, 0.22f, 1.0f});
                Config::get().setColor("home.theme.background", {0.15f, 0.14f, 0.14f, 1.0f});
                break;
            case 5: // Royal Blue
                Config::get().setColor("home.theme.accent", {0.25f, 0.56f, 0.96f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.25f, 0.56f, 0.96f, 1.0f});
                Config::get().setColor("home.theme.background", {0.14f, 0.15f, 0.18f, 1.0f});
                break;
        }
        Config::get().markDirty();
        refreshChromeColors();
        MobileUI::get().refreshFloatingButton();
        selectTab(s_selectedTabIndex);
    }

    void refreshChromeColors() {
        auto acc = getAccentColor();
        auto bg = getPanelBgColor();
        auto sub = getSubPanelBgColor();
        if (m_borderBg) m_borderBg->setColor(acc);
        if (m_panelBg) m_panelBg->setColor(bg);
        if (m_sidebarBg) m_sidebarBg->setColor(sub);
        if (m_contentBg) m_contentBg->setColor(sub);
        if (m_headerSubtitle) m_headerSubtitle->setColor(acc);
        updateTabHighlights();
        updateStatusBadge();
    }

    void updateStatusBadge() {
        if (!m_statusBadgeLbl || !m_statusBadgeBg) return;
        auto& cfg = Config::get();
        bool cheating = cfg.isFlaggedCheatActive();
        bool safe = cfg.isSafeModeActive();
        if (cheating) {
            m_statusBadgeLbl->setString("Cheating");
            m_statusBadgeBg->setColor({180, 50, 75});
        } else if (safe) {
            m_statusBadgeLbl->setString("Safe Mode");
            m_statusBadgeBg->setColor({195, 115, 45});
        } else {
            m_statusBadgeLbl->setString("Legit");
            m_statusBadgeBg->setColor({55, 145, 85});
        }
    }

    void updateTabHighlights() {
        auto acc = getAccentColor();
        auto rowBg = getCardBgColor(false);
        for (size_t i = 0; i < m_tabBgs.size(); ++i) {
            bool active = (!m_searchMode && static_cast<int>(i) == s_selectedTabIndex);
            if (m_tabBgs[i]) {
                m_tabBgs[i]->setColor(active ? acc : rowBg);
                m_tabBgs[i]->setOpacity(active ? 245 : 140);
            }
            if (m_tabLabels[i]) {
                m_tabLabels[i]->setColor(active ? ccColor3B{20, 20, 34} : ccColor3B{235, 238, 250});
            }
            if (i < m_tabIcons.size() && m_tabIcons[i]) {
                m_tabIcons[i]->setColor(active ? ccColor3B{20, 20, 34} : acc);
            }
        }
    }

    void registerTabs() {
        m_tabs.clear();

        // 0. Favorites (pinned hacks with 1-tap star on any card)
        m_tabs.push_back({"Favorites", "axis_ic_star_fill.png"_spr, [this](MobileContentBuilder& b) {
            geode::WeakRef<AxisMobileMenu> self(this);
            b.setFavoriteCallback([self] {
                geode::Loader::get()->queueInMainThread([self] {
                    if (auto p = self.lock(); p && !p->m_searchMode && s_selectedTabIndex == 0) {
                        p->selectTab(0);
                    }
                });
            });
            b.addHeader("Saved Favorites");
            auto favs = Config::get().getFavorites();
            if (favs.empty()) {
                b.addNote("Tap the star icon on any hack to save it here.");
                return;
            }
            auto catalog = getAllSearchableHacks();
            for (auto const& fav : favs) {
                SearchableHack const* match = nullptr;
                for (auto const& h : catalog) {
                    if (h.key == fav.key) {
                        match = &h;
                        break;
                    }
                }
                if (match) {
                    auto onChg = match->onChanged;
                    b.addToggle(match->label, match->key, match->optionsFn, [self, onChg](bool v) {
                        if (onChg) onChg(v);
                        if (auto p = self.lock()) p->updateStatusBadge();
                    });
                } else {
                    b.addToggle(fav.label, fav.key, nullptr, [self](bool) {
                        if (auto p = self.lock()) p->updateStatusBadge();
                    });
                }
            }
        }});

        // 1. Level (most used on Android — opened by default in 2-column QOLMod grid!)
        m_tabs.push_back({"Level", "axis_ic_gamepad_2.png"_spr, [this](MobileContentBuilder& b) {
            geode::WeakRef<AxisMobileMenu> self(this);
            b.addHeader("Gameplay");
            b.addToggle("Noclip", "level.noclip", makeNoclipOptions(), [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Show Hitboxes", "level.show_hitboxes", makeShowHitboxesOptions(), [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Noclip Limits", "level.noclip_limits", makeNoclipLimitsOptions());
            b.addToggle("Hitboxes on Death", "level.show_hitboxes_on_death", makeShowHitboxesOnDeathOptions());
            b.addToggle("Show Hitbox Trail", "level.show_hitboxes_trail", makeShowHitboxesTrailOptions());
            b.addToggle("No Collision", "level.no_collision", makeNoCollisionOptions());
            b.addToggle("Click Between Frames", "level.cbf", makeCbfOptions(), [self](bool) {
                hacks::syncCBFSettings();
                if (!Config::get().getBool("level.cbf", false)) {
                    geode::Loader::get()->queueInMainThread([self] {
                        if (auto p = self.lock()) p->selectTab(s_selectedTabIndex);
                    });
                }
                if (auto p = self.lock()) p->updateStatusBadge();
            });
            b.addToggle("StartPos Switcher", "level.startpos_switcher", makeStartPosOptions());
            b.addToggle("Smart StartPos", "level.smart_startpos", makeSmartStartPosOptions());
            b.addToggle("Jump Hack", "level.jump_hack", nullptr, [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Instant Complete", "level.instant_complete", nullptr, [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Hitbox Multiplier", "level.hitbox_multiplier", makeHitboxMultOptions(), [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Frame Stepper", "level.frame_stepper", nullptr, [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Auto Clicker", "level.auto_clicker", makeAutoClickerOptions(), [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Auto Kill", "level.auto_kill", makeAutoKillOptions());
            b.addToggle("Auto Pickup Coins", "level.auto_pickup_coins", makeAutoCoinsOptions());
            b.addToggle("Auto Song Download", "level.auto_song_download");

            b.addHeader("Practice & Utility");
            b.addToggle("Practice Music", "level.practice_music");
            b.addToggle("0% Practice Complete", "level.0_practice_complete");
            b.addToggle("Collect Coins in Practice", "level.collect_coins_practice");
            b.addToggle("No Checkpoint Limit", "level.checkpoint_limit_bypass");
            b.addToggle("All Modes Platformer", "level.all_modes_platformer");
            b.addToggle("Force Platformer", "level.force_platformer");
            b.addToggle("Show Layout", "level.show_layout", makeShowLayoutOptions());
            b.addToggle("Show Trajectory", "level.show_trajectory", makeShowTrajectoryOptions(), [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Show Triggers", "level.show_triggers");
            b.addToggle("Respawn Time", "level.respawn_time", makeRespawnTimeOptions());
            b.addToggle("Random Seed", "level.random_seed", makeRandomSeedOptions());
            b.addToggle("Force Ice", "level.force_ice", [](MobileContentBuilder& sb) {
                sb.addToggle("Disable Ice", "level.force_ice.disable");
            });
            b.addToggle("Shipcopter", "level.shipcopter");
            b.addToggle("Pause During Complete", "level.pause_during_complete");
            b.addToggle("Allow Pause Buffering", "level.allow_pause_buffering");
            b.addToggle("Replay Last Checkpoint", "level.replay_last_checkpoint");

            b.addHeader("Confirm Popups");
            b.addToggle("Confirm Exit", "level.confirm_exit");
            b.addToggle("Confirm Reset", "level.confirm_reset");
            b.addToggle("Confirm Full Reset", "level.confirm_full_reset");
            b.addToggle("Confirm Practice", "level.confirm_practice");
            b.addToggle("Confirm Normal", "level.confirm_normal");
        }});

        // 2. Cosmetic (no Hide Pause Menu softlock, no stubs)
        m_tabs.push_back({"Cosmetic", "axis_ic_palette.png"_spr, [](MobileContentBuilder& b) {
            b.addHeader("Wave & Trails");
            b.addToggle("Solid Wave Trail", "cosmetic.solid_wave_trail");
            b.addToggle("Wave Pulse Size", "cosmetic.wave_pulse_size", makeWavePulseOptions());
            b.addToggle("No Wave Pulse", "cosmetic.no_wave_pulse");
            b.addToggle("No Wave Trail", "cosmetic.no_wave_trail");
            b.addToggle("No Trail Behind Wave", "cosmetic.no_trail_behind_wave");
            b.addToggle("No Trail", "cosmetic.no_trail");
            b.addToggle("Trail Always On", "cosmetic.trail_always_on");
            b.addToggle("Trail Cutting", "cosmetic.trail_cutting", makeTrailCuttingOptions());

            b.addHeader("Effects & HUD");
            b.addToggle("Accurate Percentage", "cosmetic.accurate_percentage", makeAccuratePctOptions());
            b.addToggle("Show Total Attempts", "cosmetic.show_total_attempts");
            b.addToggle("No Particles", "cosmetic.no_particles");
            b.addToggle("No Glow", "cosmetic.no_glow");
            b.addToggle("No Shaders", "cosmetic.no_shaders");
            b.addToggle("No Pulse", "cosmetic.no_pulse");
            b.addToggle("No Shake", "cosmetic.no_shake");
            b.addToggle("No Mirror", "cosmetic.no_mirror");
            b.addToggle("No Camera Zoom", "cosmetic.no_camera_zoom");
            b.addToggle("No Death Effect", "cosmetic.no_death_effect");
            b.addToggle("No Respawn Flash", "cosmetic.no_respawn_flash");
            b.addToggle("No Spider Dash", "cosmetic.no_spider_dash");
            b.addToggle("No Ghost Trail", "cosmetic.no_ghost_trail");
            b.addToggle("No Orb Ring", "cosmetic.no_orb_ring");
            b.addToggle("No Portal Circle", "cosmetic.no_portal_circle");
            b.addToggle("No Portal Lightning", "cosmetic.no_portal_lightning");
            b.addToggle("No Dash Fire", "cosmetic.no_dash_fire");
            b.addToggle("No Robot Fire", "cosmetic.no_robot_fire");
            b.addToggle("No Swing Fire", "cosmetic.no_swing_fire");
            b.addToggle("No New Best Popup", "cosmetic.no_new_best_popup");
            b.addToggle("Hide Player", "cosmetic.hide_player");
            b.addToggle("Player on Top", "cosmetic.player_on_top");
            b.addToggle("Player 1 on Top", "cosmetic.player_1_on_top");
            b.addToggle("StartPos Reset Camera", "cosmetic.startpos_reset_camera");
            b.addToggle("Stop Triggers on Death", "cosmetic.stop_triggers_on_death");
            b.addToggle("Hide Pause Button", "cosmetic.hide_pause_button");
            b.addToggle("Hide Pause Menu", "cosmetic.hide_pause_menu");
        }});

        // 3. Speed / TPS (Speedhack + Physics TPS, no desktop-only FPS unlocker on mobile)
        m_tabs.push_back({"Speed / TPS", "axis_ic_gauge.png"_spr, [this](MobileContentBuilder& b) {
            geode::WeakRef<AxisMobileMenu> self(this);
            b.addHeader("Speedhack");
            b.addToggle("Speedhack", "speedhack.enabled", nullptr, [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Gameplay Only", "speedhack.gameplay_only");
            b.addToggle("Speedhack Audio", "speedhack.audio");
            b.addToggle("Classic Mode", "speedhack.classic");
            b.addFloatSlider("Speed Multiplier", "speedhack.speed", 0.05f, 3.0f, 2, "x");
            b.addButtonRow({
                {"0.25x", [self] { Config::get().setFloat("speedhack.speed", 0.25f); Config::get().markDirty(); if (auto p = self.lock()) p->selectTab(s_selectedTabIndex); }},
                {"0.5x",  [self] { Config::get().setFloat("speedhack.speed", 0.50f); Config::get().markDirty(); if (auto p = self.lock()) p->selectTab(s_selectedTabIndex); }},
                {"0.75x", [self] { Config::get().setFloat("speedhack.speed", 0.75f); Config::get().markDirty(); if (auto p = self.lock()) p->selectTab(s_selectedTabIndex); }},
                {"1.0x",  [self] { Config::get().setFloat("speedhack.speed", 1.00f); Config::get().markDirty(); if (auto p = self.lock()) p->selectTab(s_selectedTabIndex); }},
                {"1.5x",  [self] { Config::get().setFloat("speedhack.speed", 1.50f); Config::get().markDirty(); if (auto p = self.lock()) p->selectTab(s_selectedTabIndex); }}
            });

            b.addHeader("Physics");
            b.addToggle("Physics TPS", "display.physics_tps", nullptr, [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addIntSlider("Physics TPS", "display.tps", 60, 480, " Hz");
        }});

        // 4. Bypass
        m_tabs.push_back({"Bypass", "axis_ic_lock_open.png"_spr, [](MobileContentBuilder& b) {
            b.addHeader("Unlocks & Limits");
            b.addToggle("Unlock Icons", "bypass.unlock_icons");
            b.addToggle("Main Levels", "bypass.main_levels");
            b.addToggle("Music Customiser", "bypass.music_unlocker");
            b.addToggle("Slider Limit", "bypass.slider_limit");
            b.addToggle("Text Length", "bypass.text_length");
            b.addToggle("Challenge Level", "bypass.challenge");
            b.addToggle("Keymaster", "bypass.keymaster");
            b.addToggle("Treasure Room", "bypass.treasure_room");
            b.addToggle("Unlock Shops", "bypass.unlock_shops");
            b.addToggle("Unlock Vaults", "bypass.unlock_vaults");
        }});

        // 5. Creator
        m_tabs.push_back({"Creator", "axis_ic_hammer.png"_spr, [](MobileContentBuilder& b) {
            b.addHeader("Level & Editor");
            b.addToggle("Copy Hack", "creator.copy_hack");
            b.addToggle("Verify Hack", "creator.verify_hack");
            b.addToggle("Level Edit", "creator.level_edit");
            b.addToggle("No Copy Mark", "creator.no_c_mark");
            b.addToggle("Custom Object Bypass", "creator.custom_object_bypass");
            b.addToggle("Default Song Bypass", "creator.default_song_bypass");
            b.addToggle("Free Scroll", "creator.free_scroll");
            b.addToggle("Hide Editor UI", "creator.hide_ui");
            b.addToggle("Hide Grid", "creator.hide_grid");
            b.addToggle("Smooth Editor Trail", "creator.smooth_editor_trail");
            b.addToggle("Toolbox Button Bypass", "creator.toolbox_button_bypass");
        }});

        // 6. Labels (Vertical stacked Eclipse-style list: hold ≡ on far left to drag-reorder, checkbox on left, options on right)
        m_tabs.push_back({"Labels", "axis_ic_tag.png"_spr, [](MobileContentBuilder& b) {
            b.addHeader("Appearance & Visibility");
            b.addToggle("Hide All Labels", "status.hide");
            b.addToggle("Hide Rec Label", "status.hide_recording_label");
            b.addCycle("Font", "status.font", {"Big Font", "Chat Font", "Gold Font"});
            b.addFloatSlider("Label Scale", "status.scale", 0.3f, 2.0f, 2, "x");
            b.addFloatSlider("Label Opacity", "status.opacity", 0.1f, 1.0f, 2, "");

            b.addHeader("Status Labels (Hold = to Reorder)");
            if (auto* list = AxisLabelsReorderList::create(b.contentWidth(), b.scrollLayer())) {
                b.addCustomNode(list);
            }
        }});

        // 7. Settings (Cheat Safety + Universal Audio/Visual + Floating Ball + Theme + Quick Actions)
        m_tabs.push_back({"Settings", "axis_ic_settings.png"_spr, [this](MobileContentBuilder& b) {
            geode::WeakRef<AxisMobileMenu> self(this);
            b.addHeader("Cheat Safety");
            b.addToggle("Safe Mode", "cheat_safety.safe_mode", nullptr, [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Auto Safe Mode", "cheat_safety.auto_safe_mode", nullptr, [self](bool) { if (auto p = self.lock()) p->updateStatusBadge(); });
            b.addToggle("Safe Mode Popup", "cheat_safety.safe_mode_popup");
            b.addToggle("Hide Endscreen Cheats", "interface.hide_endscreen_cheats");
            b.addCycle("Ruleset", "cheat_safety.ruleset", {"Axis", "Demon List", "Leaderboards", "None"}, [self](int) {
                if (auto p = self.lock()) p->updateStatusBadge();
            });
            b.addButton("Disable All Flagged Cheats", [self] {
                Config::get().disableAllFlaggedCheats();
                if (auto p = self.lock()) p->updateStatusBadge();
                hacks::showQuickToast("Disabled all flagged cheats", hacks::ToastIcon::Success, 0.75f);
            }, true, "axis_ic_shield.png"_spr);

            b.addHeader("Quick Actions");
            b.addButtonRow({
                {"Restart", [self] { if (auto p = self.lock()) p->closeNow(); hacks::restartCurrentLevel(); }},
                {"Practice", [self] { if (auto p = self.lock()) p->closeNow(); hacks::togglePracticeMode(); }},
                {"Screenshot", [self] {
                    Config::get().setInt("screenshot.mode", 2);
                    if (auto p = self.lock()) p->closeNow();
                    Loader::get()->queueInMainThread([] { hacks::takeScreenshot(); });
                }}
            });
            b.addSplitButtons(
                "Uncomplete Level", [] { hacks::uncompleteCurrentLevel(); },
                "GD Settings", [self] { if (auto p = self.lock()) p->closeNow(); hacks::openGameSettings(); },
                false, false,
                "axis_ic_trash_2.png"_spr, "axis_ic_settings.png"_spr
            );

            b.addHeader("Universal & Audio");
            b.addToggle("Fast Chests", "universal.fast_chests");
            b.addToggle("Compact Lists", "universal.compact_lists");
            b.addToggle("Transparent Lists", "universal.transparent_lists");
            b.addToggle("Main Menu Play", "universal.main_menu_play");
            b.addToggle("No Music Fade Out", "universal.no_music_fade_out");
            b.addToggle("No Transition", "universal.no_transition");
            b.addToggle("Allow Low Volume", "universal.allow_low_volume");
            b.addToggle("Pitch Shifter", "universal.pitch_shifter", [](MobileContentBuilder& sb) {
                sb.addFloatSlider("Semitones", "universal.pitch_shifter.semitones", -12.0f, 12.0f, 1, "");
            });
            b.addToggleWithColor("Custom Background", "universal.custom_bg", "universal.custom_bg.color");

            b.addHeader("Floating Button");
            b.addToggle("Show Button", "home.floating_button", nullptr, [](bool) { MobileUI::get().refreshFloatingButton(); });
            b.addToggle("Show in Gameplay", "home.floating_button.show_in_level", nullptr, [](bool) { MobileUI::get().refreshFloatingButton(); });
            b.addToggle("Show in Editor", "home.floating_button.show_in_editor", nullptr, [](bool) { MobileUI::get().refreshFloatingButton(); });
            b.addToggle("Allow Dragging", "home.floating_button.allow_drag");
            b.addToggle("Smooth Move", "home.floating_button.smooth_move");
            b.addCycle("Button Shape", "home.floating_button.shape", {
                "Circle", "Squircle", "Rounded", "Square", "Oval", "M3 Cookie"
            }, [](int) { MobileUI::get().refreshFloatingButton(); });
            b.addFloatSlider("Button Scale", "home.floating_button.scale", 0.5f, 1.5f, 2, "x", [](float) {
                MobileUI::get().refreshFloatingButton();
            });
            b.addFloatSlider("Button Opacity", "home.floating_button.opacity", 0.10f, 1.0f, 2, "", [](float) {
                MobileUI::get().refreshFloatingButton();
            });
            b.addButton("Reset Ball Position", [] {
                auto ws = CCDirector::sharedDirector()->getWinSize();
                Config::get().setFloat("home.floating_button.x", 32.0f);
                Config::get().setFloat("home.floating_button.y", ws.height * 0.5f);
                Config::get().markDirty();
                MobileUI::get().refreshFloatingButton();
            }, false, "axis_ic_layout_grid.png"_spr);

            b.addHeader("Theme");
            b.addCycle("Preset", "home.theme", {
                "Mauve v9", "Pink", "Teal v8", "Classic Dark", "Crimson", "Royal Blue"
            }, [self](int preset) { if (auto p = self.lock()) p->applyThemePreset(preset); });
            b.addColor("Accent Color", "home.theme.accent", [self] {
                if (auto p = self.lock()) p->refreshChromeColors();
                MobileUI::get().refreshFloatingButton();
            });
            b.addColor("Background", "home.theme.background", [self] {
                if (auto p = self.lock()) p->refreshChromeColors();
            });
        }});
    }

    void openSearchView() {
        if (m_closing) return;
        m_searchMode = true;
        updateTabHighlights();
        if (m_headerSubtitle) m_headerSubtitle->setString("Search");
        if (!m_contentHost) return;
        if (auto oldInp = m_searchInput.lock()) {
            oldInp->unfocus();
            oldInp->setCallback(nullptr);
            oldInp->setEnterCallback(nullptr);
        }
        m_searchInput = {};
        disableInteractiveSubtree(m_contentHost);
        m_contentHost->removeAllChildren();

        CCSize hostSize = m_contentHost->getContentSize();
        auto* searchInput = TextInput::create(hostSize.width - 14.0f, "Type to search hacks...");
        searchInput->setScale(0.86f);
        searchInput->setString(m_searchQuery);
        searchInput->setPosition({hostSize.width * 0.5f, hostSize.height - 17.0f});
        m_contentHost->addChild(searchInput, 4);
        m_searchInput = geode::WeakRef<TextInput>(searchInput);

        CCSize listSize{hostSize.width - 10.0f, hostSize.height - 38.0f};
        auto* scroll = ScrollLayer::create(listSize);
        scroll->setAnchorPoint({0.0f, 0.0f});
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(8.0f);
        scroll->setPosition({2.0f, 2.0f});
        m_contentHost->addChild(scroll, 2);

        auto* scrollbar = Scrollbar::create(scroll);
        scrollbar->setPosition({hostSize.width - 4.0f, 2.0f + listSize.height * 0.5f});
        m_contentHost->addChild(scrollbar, 3);

        geode::WeakRef<AxisMobileMenu> self(this);
        geode::WeakRef<ScrollLayer> weakScroll(scroll);
        auto populateResults = [self, weakScroll, listSize](std::string const& query) {
            auto p = self.lock();
            auto sc = weakScroll.lock();
            if (!p || p->isClosing() || !p->m_searchMode || !sc || !sc->m_contentLayer) return;
            disableInteractiveSubtree(sc->m_contentLayer);
            sc->m_contentLayer->removeAllChildren();
            {
                MobileContentBuilder builder(sc->m_contentLayer, listSize.width - 6.0f);
                std::string needle = toLowerAscii(query);

                int shown = 0;
                for (auto const& h : getAllSearchableHacks()) {
                    if (!needle.empty()) {
                        std::string hay = toLowerAscii(h.label + " " + h.category);
                        if (hay.find(needle) == std::string::npos) continue;
                    }
                    auto onChg = h.onChanged;
                    builder.addToggle(h.label, h.key, h.optionsFn, [self, onChg](bool v) {
                        if (onChg) onChg(v);
                        if (auto menuPtr = self.lock(); menuPtr && !menuPtr->isClosing()) menuPtr->updateStatusBadge();
                    });
                    shown++;
                    if (needle.empty() && shown >= 24) break;
                }
                if (shown == 0) {
                    builder.addNote("No matching hacks found.");
                }
                builder.finalize();
            }
            sc->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
            sc->scrollToTop();
        };

        populateResults(m_searchQuery);

        searchInput->setCallback([self, populateResults](std::string const& text) {
            auto p = self.lock();
            if (!p || p->isClosing()) return;
            p->m_searchQuery = text;
            populateResults(text);
        });
    }

    void selectTab(int idx) {
        if (m_closing || m_tabs.empty()) return;
        m_searchMode = false;
        idx = std::clamp(idx, 0, static_cast<int>(m_tabs.size()) - 1);
        s_selectedTabIndex = idx;
        updateTabHighlights();
        updateStatusBadge();

        if (m_headerSubtitle) {
            m_headerSubtitle->setString(m_tabs[idx].name.c_str());
        }
        if (!m_contentHost) return;

        if (auto oldInp = m_searchInput.lock()) {
            oldInp->unfocus();
            oldInp->setCallback(nullptr);
            oldInp->setEnterCallback(nullptr);
        }
        m_searchInput = {};
        disableInteractiveSubtree(m_contentHost);
        m_contentHost->removeAllChildren();
        CCSize hostSize = m_contentHost->getContentSize();
        CCSize listSize{hostSize.width - 10.0f, hostSize.height - 6.0f};

        auto* scroll = ScrollLayer::create(listSize);
        scroll->setAnchorPoint({0.0f, 0.0f});
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(8.0f);
        scroll->setPosition({2.0f, 3.0f});

        {
            MobileContentBuilder builder(scroll->m_contentLayer, listSize.width - 6.0f, scroll);
            m_tabs[idx].draw(builder);
            builder.finalize();
        }

        scroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
        scroll->scrollToTop();
        m_contentHost->addChild(scroll, 2);

        auto* scrollbar = Scrollbar::create(scroll);
        scrollbar->setPosition({hostSize.width - 4.0f, 3.0f + listSize.height * 0.5f});
        m_contentHost->addChild(scrollbar, 3);
    }

    bool initMobile() {
        if (!Popup::init(480.0f, 280.0f)) return false;
        s_activeMenu = this;

        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        registerTabs();

        // Outer Accent Border + Main Panel (Axis Mauve Dark)
        m_borderBg = NineSlice::create("square02b_001.png");
        m_borderBg->setContentSize(m_size + CCSize{3.0f, 3.0f});
        m_borderBg->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(m_borderBg, Anchor::Center);

        m_panelBg = NineSlice::create("square02b_001.png");
        m_panelBg->setContentSize(m_size);
        m_panelBg->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(m_panelBg, Anchor::Center);

        // Top Header Bar: Title + Subtitle + 1-Tap Search + Safety Pill + Close Button
        auto* headerMenu = CCMenu::create();
        headerMenu->setContentSize({m_size.width, 30.0f});
        m_mainLayer->addChildAtPosition(headerMenu, Anchor::Top, {0.0f, -15.0f});

        auto* titleLbl = CCLabelBMFont::create("Axis", "bigFont.fnt");
        titleLbl->setScale(0.56f);
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        headerMenu->addChildAtPosition(titleLbl, Anchor::Left, {12.0f, 0.0f});

        m_headerSubtitle = CCLabelBMFont::create("Level", "bigFont.fnt");
        m_headerSubtitle->setScale(0.42f);
        m_headerSubtitle->setAnchorPoint({0.0f, 0.5f});
        m_headerSubtitle->setColor(getAccentColor());
        headerMenu->addChildAtPosition(m_headerSubtitle, Anchor::Left, {56.0f, -1.0f});

        // 1-Tap Search pill button with crisp Lucide icon
        auto* searchBg = NineSlice::create("square02b_001.png");
        searchBg->setContentSize({72.0f, 19.0f});
        searchBg->setColor(getCardBgColor(false));
        if (auto* searchIcon = makeIconSprite("axis_ic_search.png"_spr, 11.0f, getAccentColor())) {
            searchBg->addChildAtPosition(searchIcon, Anchor::Left, {11.0f, 0.0f});
        }
        auto* searchLbl = CCLabelBMFont::create("Search", "bigFont.fnt");
        searchLbl->setScale(0.32f);
        searchBg->addChildAtPosition(searchLbl, Anchor::Center, {7.0f, 0.0f});
        geode::WeakRef<AxisMobileMenu> self(this);
        auto* searchBtn = CCMenuItemExt::createSpriteExtra(searchBg, [self](auto) {
            geode::Loader::get()->queueInMainThread([self] {
                if (auto p = self.lock()) p->openSearchView();
            });
        });
        headerMenu->addChildAtPosition(searchBtn, Anchor::Right, {-150.0f, 0.0f});

        // Clickable Cheat Safety status pill with crisp shield icon
        m_statusBadgeBg = NineSlice::create("square02b_001.png");
        m_statusBadgeBg->setContentSize({74.0f, 19.0f});
        if (auto* shieldIcon = makeIconSprite("axis_ic_shield.png"_spr, 10.5f, {255, 255, 255})) {
            m_statusBadgeBg->addChildAtPosition(shieldIcon, Anchor::Left, {10.0f, 0.0f});
        }
        m_statusBadgeLbl = CCLabelBMFont::create("Legit", "bigFont.fnt");
        m_statusBadgeLbl->setScale(0.29f);
        m_statusBadgeBg->addChildAtPosition(m_statusBadgeLbl, Anchor::Center, {6.0f, 0.0f});
        auto* badgeBtn = CCMenuItemExt::createSpriteExtra(m_statusBadgeBg, [self](auto) {
            geode::Loader::get()->queueInMainThread([self] {
                if (auto p = self.lock()) p->selectTab(7); // Settings / Safety tab
            });
        });
        headerMenu->addChildAtPosition(badgeBtn, Anchor::Right, {-69.0f, 0.0f});

        // Sleek easy-to-tap Close button on top-right with crisp Lucide X logo
        auto* closeBg = NineSlice::create("square02b_001.png");
        closeBg->setContentSize({20.0f, 20.0f});
        closeBg->setColor({175, 50, 75});
        if (auto* xIcon = makeIconSprite("axis_ic_x.png"_spr, 12.0f, {255, 255, 255})) {
            closeBg->addChildAtPosition(xIcon, Anchor::Center);
        }
        auto* closeBtn = CCMenuItemExt::createSpriteExtra(closeBg, [self](auto) {
            if (auto p = self.lock()) p->closeNow();
        });
        headerMenu->addChildAtPosition(closeBtn, Anchor::Right, {-14.0f, 0.0f});

        // Left Sidebar: All 8 compact categories with crisp icons fit on screen WITHOUT scrolling!
        CCSize sideSize{108.0f, 236.0f};
        m_sidebarBg = NineSlice::create("square02b_001.png");
        m_sidebarBg->setContentSize(sideSize);
        m_sidebarBg->setColor(getSubPanelBgColor());
        m_mainLayer->addChildAtPosition(m_sidebarBg, Anchor::BottomLeft, {sideSize.width * 0.5f + 8.0f, sideSize.height * 0.5f + 10.0f});

        auto* tabMenu = CCMenu::create();
        tabMenu->setContentSize(sideSize);
        tabMenu->setPosition({8.0f, 10.0f});
        tabMenu->setAnchorPoint({0.0f, 0.0f});
        m_mainLayer->addChild(tabMenu, 2);

        m_tabBgs.clear();
        m_tabLabels.clear();
        m_tabIcons.clear();
        int count = static_cast<int>(m_tabs.size());
        float slotH = (sideSize.height - 12.0f) / static_cast<float>(std::max(1, count));
        for (int i = 0; i < count; ++i) {
            auto* tBg = NineSlice::create("square02b_001.png");
            tBg->setContentSize({sideSize.width - 10.0f, std::min(25.0f, slotH - 3.0f)});

            CCSprite* tIcon = makeIconSprite(m_tabs[i].icon, 11.5f, getAccentColor());
            if (tIcon) {
                tBg->addChildAtPosition(tIcon, Anchor::Left, {11.0f, 0.0f});
            }

            auto* tLbl = CCLabelBMFont::create(m_tabs[i].name.c_str(), "bigFont.fnt");
            tLbl->setAnchorPoint({0.0f, 0.5f});
            tLbl->limitLabelWidth(sideSize.width - 34.0f, 0.34f, 0.17f);
            tBg->addChildAtPosition(tLbl, Anchor::Left, {22.0f, 0.0f});

            m_tabBgs.push_back(tBg);
            m_tabLabels.push_back(tLbl);
            m_tabIcons.push_back(tIcon);

            auto* btn = CCMenuItemExt::createSpriteExtra(tBg, [self, i](auto) {
                geode::Loader::get()->queueInMainThread([self, i] {
                    if (auto p = self.lock()) p->selectTab(i);
                });
            });
            btn->m_scaleMultiplier = 1.04f;
            float cy = sideSize.height - 6.0f - (static_cast<float>(i) + 0.5f) * slotH;
            btn->setPosition({sideSize.width * 0.5f, cy});
            tabMenu->addChild(btn);
        }

        // Right Content Area
        CCSize contentSize{350.0f, 236.0f};
        m_contentBg = NineSlice::create("square02b_001.png");
        m_contentBg->setContentSize(contentSize);
        m_contentBg->setColor(getSubPanelBgColor());
        m_mainLayer->addChildAtPosition(m_contentBg, Anchor::BottomRight, {-(contentSize.width * 0.5f + 8.0f), contentSize.height * 0.5f + 10.0f});

        m_contentHost = CCNode::create();
        m_contentHost->setContentSize(contentSize);
        m_contentHost->setPosition({m_size.width - contentSize.width - 8.0f, 10.0f});
        m_mainLayer->addChild(m_contentHost, 2);

        selectTab(s_selectedTabIndex);
        return true;
    }

public:
    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        if (auto inp = m_searchInput.lock()) {
            inp->unfocus();
            inp->setCallback(nullptr);
            inp->setEnterCallback(nullptr);
        }
        m_searchInput = {};
        disableInteractiveSubtree(this);
        Config::get().flushSave(true);
        if (s_activeMenu == this) {
            s_activeMenu = nullptr;
        }
        Popup::onClose(sender);
    }
};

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
        auto* showBtn = makeFlatBtn(86.0f, 20.0f, "Showcases", "axis_ic_timer.png"_spr, getCardBgColor(false), {242, 244, 252}, acc, [self] {
            auto p = self.lock();
            if (!p || p->isClosing()) return;
            if (s_activeMacroPopup == p.data()) s_activeMacroPopup = nullptr;
            safeClosePopupDeferred(p.data());
            geode::Loader::get()->queueInMainThread([] {
                MobileUI::get().openPlaybackPopup();
            });
        });
        topMenu->addChildAtPosition(showBtn, Anchor::Right, {-74.0f, 0.0f});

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
// AxisPlaybackPopup: Dedicated Playback & Frame Counter Studio
// Select saved macro -> Analyze 240 TPS -> Ready Playback (Save / Load / Rename / Delete)
// ============================================================================
class AxisPlaybackPopup : public geode::Popup {
public:
    bool isClosing() const { return m_closing; }
    void markClosing() { m_closing = true; }

    static AxisPlaybackPopup* create() {
        auto* ret = new AxisPlaybackPopup();
        if (ret && ret->initStudio()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    ~AxisPlaybackPopup() override {
        if (s_activePlaybackPopup == this) {
            s_activePlaybackPopup = nullptr;
        }
    }

private:
    NineSlice* m_statusBg = nullptr;
    CCLabelBMFont* m_statusLbl = nullptr;
    CCLabelBMFont* m_progressLbl = nullptr;
    CCLabelBMFont* m_analyzeBtnLbl = nullptr;
    NineSlice* m_analyzeBtnBg = nullptr;
    CCLabelBMFont* m_playToggleLbl = nullptr;
    NineSlice* m_playToggleBg = nullptr;

    CCLabelBMFont* m_macroHeaderLbl = nullptr;
    ScrollLayer* m_macroScroll = nullptr;
    CCLabelBMFont* m_pbHeaderLbl = nullptr;
    ScrollLayer* m_pbScroll = nullptr;

    std::string m_selectedMacro;
    bool m_wasAnalyzing = false;
    bool m_closing = false;
    bool m_closed = false;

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
        auto* tg = CCMenuItemExt::createTogglerWithStandardSprites(0.50f, [key, weakBg](CCMenuItemToggler* s) {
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
        lbl->limitLabelWidth(w - 26.0f, 0.28f, 0.14f);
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

    void refreshHeaderAndControls() {
        auto st = hacks::frame_counter::getStatus();
        auto acc = getAccentColor();

        if (m_statusBg && m_statusLbl) {
            if (st.analyzing) {
                m_statusBg->setColor({220, 150, 45});
                m_statusLbl->setString("ANALYZE");
                m_statusLbl->setColor({20, 20, 32});
            } else if (st.playbackActive) {
                bool playing = (Config::get().getInt("replay.state", 0) == 2);
                m_statusBg->setColor(playing ? ccColor3B{72, 200, 115} : acc);
                m_statusLbl->setString(playing ? "PLAYING" : "READY");
                m_statusLbl->setColor({20, 20, 32});
            } else {
                m_statusBg->setColor({55, 57, 82});
                m_statusLbl->setString("IDLE");
                m_statusLbl->setColor({210, 214, 232});
            }
        }

        if (m_progressLbl) {
            m_progressLbl->setString(st.statusText.c_str());
            m_progressLbl->limitLabelWidth(182.0f, 0.54f, 0.25f);
        }

        if (m_analyzeBtnBg && m_analyzeBtnLbl) {
            m_analyzeBtnBg->setColor(st.analyzing ? ccColor3B{175, 50, 75} : acc);
            m_analyzeBtnLbl->setString(st.analyzing ? "Cancel" : "Analyze Macro");
            m_analyzeBtnLbl->setColor(st.analyzing ? ccColor3B{255, 255, 255} : ccColor3B{20, 20, 34});
        }

        if (m_playToggleBg && m_playToggleLbl) {
            bool isPlaying = (Config::get().getInt("replay.state", 0) == 2) && st.playbackActive;
            m_playToggleBg->setColor(isPlaying ? ccColor3B{72, 200, 115} : getCardBgColor(false));
            m_playToggleLbl->setString(isPlaying ? "Stop" : "Play");
            m_playToggleLbl->setColor(isPlaying ? ccColor3B{20, 20, 34} : ccColor3B{242, 244, 252});
        }
    }

    void rebuildMacroSelector() {
        if (m_closing || !m_macroScroll) return;
        disableInteractiveSubtree(m_macroScroll->m_contentLayer);
        m_macroScroll->m_contentLayer->removeAllChildren();

        auto macros = hacks::listReplays();
        if (m_selectedMacro.empty()) {
            std::string cur = Config::get().getString("replay.filename", "");
            if (!cur.empty() && std::find(macros.begin(), macros.end(), cur) != macros.end()) {
                m_selectedMacro = cur;
            } else if (!macros.empty()) {
                m_selectedMacro = macros.front();
            }
        } else if (!macros.empty() && std::find(macros.begin(), macros.end(), m_selectedMacro) == macros.end()) {
            m_selectedMacro = macros.front();
        }

        if (m_macroHeaderLbl) {
            m_macroHeaderLbl->setString(fmt::format("1. Saved Macros ({})", macros.size()).c_str());
        }

        float rowW = m_macroScroll->getContentWidth() - 4.0f;
        if (macros.empty()) {
            auto* row = CCNode::create();
            row->setContentSize({rowW, 42.0f});
            auto* lbl = CCLabelBMFont::create("No saved macros.\nRecord one in Bot menu.", "chatFont.fnt");
            lbl->setAlignment(CCTextAlignment::kCCTextAlignmentCenter);
            lbl->setScale(0.60f);
            lbl->setColor({170, 175, 198});
            row->addChildAtPosition(lbl, Anchor::Center);
            m_macroScroll->m_contentLayer->addChild(row);
        } else {
            auto acc = getAccentColor();
            geode::WeakRef<AxisPlaybackPopup> self(this);
            for (auto const& m : macros) {
                bool sel = (m == m_selectedMacro);
                auto* menu = CCMenu::create();
                menu->setContentSize({rowW, 24.0f});

                auto* bg = NineSlice::create("square02b_001.png");
                bg->setContentSize({rowW, 22.0f});
                bg->setColor(sel ? acc : getCardBgColor(false));
                bg->setOpacity(sel ? 235 : 165);

                auto* lbl = CCLabelBMFont::create(m.c_str(), "bigFont.fnt");
                lbl->setAnchorPoint({0.0f, 0.5f});
                lbl->limitLabelWidth(rowW - 16.0f, 0.30f, 0.14f);
                lbl->setColor(sel ? ccColor3B{20, 20, 34} : ccColor3B{240, 242, 252});
                bg->addChildAtPosition(lbl, Anchor::Left, {8.0f, 0.0f});

                std::string macroName = m;
                auto* btn = CCMenuItemExt::createSpriteExtra(bg, [self, macroName](auto) {
                    geode::Loader::get()->queueInMainThread([self, macroName]() {
                        if (auto p = self.lock(); p && !p->isClosing()) {
                            p->m_selectedMacro = macroName;
                            p->rebuildMacroSelector();
                        }
                    });
                });
                btn->m_scaleMultiplier = 1.02f;
                menu->addChildAtPosition(btn, Anchor::Center);
                m_macroScroll->m_contentLayer->addChild(menu);
            }
        }
        m_macroScroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(2.5f));
        m_macroScroll->scrollToTop();
    }

    void rebuildPlaybacksList() {
        if (m_closing || !m_pbScroll) return;
        disableInteractiveSubtree(m_pbScroll->m_contentLayer);
        m_pbScroll->m_contentLayer->removeAllChildren();

        auto pbs = hacks::frame_counter::listPlaybacks();
        std::string activeName = hacks::frame_counter::getActivePlaybackName();
        bool activeOn = hacks::frame_counter::isPlaybackCounterActive();

        if (m_pbHeaderLbl) {
            m_pbHeaderLbl->setString(fmt::format("2. Showcases ({})", pbs.size()).c_str());
        }

        float rowW = m_pbScroll->getContentWidth() - 4.0f;
        if (pbs.empty()) {
            auto* row = CCNode::create();
            row->setContentSize({rowW, 64.0f});
            auto* lbl = CCLabelBMFont::create(
                "No showcases yet.\nSelect a macro on the left\nand tap Create Showcase!",
                "chatFont.fnt"
            );
            lbl->setAlignment(CCTextAlignment::kCCTextAlignmentCenter);
            lbl->setScale(0.60f);
            lbl->setColor({170, 175, 198});
            row->addChildAtPosition(lbl, Anchor::Center);
            m_pbScroll->m_contentLayer->addChild(row);
        } else {
            auto acc = getAccentColor();
            for (auto const& pb : pbs) {
                bool sel = activeOn && (pb.name == activeName);
                auto* menu = CCMenu::create();
                menu->setContentSize({rowW, 34.0f});

                auto* bg = NineSlice::create("square02b_001.png");
                bg->setContentSize({rowW, 32.0f});
                bg->setColor(getCardBgColor(sel));
                bg->setOpacity(sel ? 230 : 170);
                menu->addChildAtPosition(bg, Anchor::Center);

                float rightReserve = pb.savedToDisk ? 96.0f : 116.0f;
                std::string dispTitle = pb.savedToDisk ? pb.name : fmt::format("* {}", pb.name);
                auto* nameLbl = CCLabelBMFont::create(dispTitle.c_str(), "bigFont.fnt");
                nameLbl->setAnchorPoint({0.0f, 0.5f});
                nameLbl->limitLabelWidth(rowW - rightReserve, 0.30f, 0.14f);
                nameLbl->setColor(sel ? acc : (pb.savedToDisk ? ccColor3B{242, 244, 252} : ccColor3B{255, 210, 120}));
                menu->addChildAtPosition(nameLbl, Anchor::TopLeft, {8.0f, -9.5f});

                auto* metaLbl = CCLabelBMFont::create(
                    fmt::format("{}  |  {} tim  |  {}x 0-1f",
                        pb.savedToDisk ? "Saved" : "Unsaved",
                        pb.trackedCount,
                        pb.oneFrameCount).c_str(),
                    "chatFont.fnt"
                );
                metaLbl->setAnchorPoint({0.0f, 0.5f});
                metaLbl->limitLabelWidth(rowW - rightReserve, 0.52f, 0.24f);
                metaLbl->setColor(pb.savedToDisk ? ccColor3B{165, 175, 200} : ccColor3B{235, 185, 105});
                menu->addChildAtPosition(metaLbl, Anchor::BottomLeft, {8.0f, 9.0f});

                auto* loadBg = NineSlice::create("square02b_001.png");
                loadBg->setContentSize({pb.savedToDisk ? 38.0f : 34.0f, 20.0f});
                loadBg->setColor(sel ? acc : ccColor3B{48, 49, 72});
                auto* loadLbl = CCLabelBMFont::create(sel ? "On" : "Play", "bigFont.fnt");
                loadLbl->setScale(0.26f);
                loadLbl->setColor(sel ? ccColor3B{20, 20, 34} : ccColor3B{240, 242, 252});
                loadBg->addChildAtPosition(loadLbl, Anchor::Center);
                geode::WeakRef<AxisPlaybackPopup> self(this);
                std::string pbName = pb.name;
                auto* loadBtn = CCMenuItemExt::createSpriteExtra(loadBg, [self, pbName](auto) {
                    geode::Loader::get()->queueInMainThread([self, pbName]() {
                        auto p = self.lock();
                        if (!p || p->isClosing()) return;
                        hacks::frame_counter::loadPlayback(pbName, true, true);
                        p->refreshAll();
                    });
                });
                menu->addChildAtPosition(loadBtn, Anchor::Right, {pb.savedToDisk ? -66.0f : -84.0f, 0.0f});

                if (!pb.savedToDisk) {
                    auto* saveBg = NineSlice::create("square02b_001.png");
                    saveBg->setContentSize({20.0f, 20.0f});
                    saveBg->setColor({55, 145, 92});
                    if (auto* sIc = makeIconSprite("axis_ic_save.png"_spr, 10.0f, {255, 255, 255})) {
                        saveBg->addChildAtPosition(sIc, Anchor::Center);
                    }
                    auto* saveBtn = CCMenuItemExt::createSpriteExtra(saveBg, [self, pbName](auto) {
                        auto p = self.lock();
                        if (!p || p->isClosing()) return;
                        if (auto* pop = AxisTextEditPopup::create(
                            "Save Showcase",
                            pbName,
                            pbName,
                            [self, pbName](std::string const& saveName) {
                                hacks::frame_counter::saveShowcaseByName(pbName, saveName, true);
                                if (auto pp = self.lock(); pp && !pp->isClosing()) pp->refreshAll();
                            }
                        )) {
                            pop->show();
                        }
                    });
                    menu->addChildAtPosition(saveBtn, Anchor::Right, {-56.0f, 0.0f});
                }

                auto* renBg = NineSlice::create("square02b_001.png");
                renBg->setContentSize({20.0f, 20.0f});
                renBg->setColor({55, 58, 88});
                if (auto* pIc = makeIconSprite("axis_ic_pencil.png"_spr, 10.0f, acc)) {
                    renBg->addChildAtPosition(pIc, Anchor::Center);
                }
                auto* renBtn = CCMenuItemExt::createSpriteExtra(renBg, [self, pbName](auto) {
                    auto p = self.lock();
                    if (!p || p->isClosing()) return;
                    if (auto* pop = AxisTextEditPopup::create(
                        "Rename Showcase",
                        pbName,
                        pbName,
                        [self, pbName](std::string const& newName) {
                            hacks::frame_counter::renamePlayback(pbName, newName);
                            if (auto pp = self.lock(); pp && !pp->isClosing()) pp->refreshAll();
                        }
                    )) {
                        pop->show();
                    }
                });
                menu->addChildAtPosition(renBtn, Anchor::Right, {pb.savedToDisk ? -36.0f : -34.0f, 0.0f});

                auto* delBg = NineSlice::create("square02b_001.png");
                delBg->setContentSize({20.0f, 20.0f});
                delBg->setColor({165, 50, 72});
                if (auto* tIc = makeIconSprite("axis_ic_trash_2.png"_spr, 10.5f, {255, 255, 255})) {
                    delBg->addChildAtPosition(tIc, Anchor::Center);
                }
                auto* delBtn = CCMenuItemExt::createSpriteExtra(delBg, [self, pbName](auto) {
                    auto p = self.lock();
                    if (!p || p->isClosing()) return;
                    if (auto* pop = AxisConfirmPopup::create(
                        "Delete Showcase",
                        fmt::format("Are you sure you want to delete showcase \"{}\"?", pbName),
                        "Delete",
                        [self, pbName] {
                            hacks::frame_counter::deletePlayback(pbName);
                            if (auto pp = self.lock(); pp && !pp->isClosing()) pp->refreshAll();
                        }
                    )) {
                        pop->show();
                    }
                });
                menu->addChildAtPosition(delBtn, Anchor::Right, {pb.savedToDisk ? -13.0f : -12.0f, 0.0f});

                m_pbScroll->m_contentLayer->addChild(menu);
            }
        }
        m_pbScroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
        m_pbScroll->scrollToTop();
    }

    void openShowcaseSettings() {
        if (m_closing) return;
        geode::WeakRef<AxisPlaybackPopup> self(this);
        auto* pop = AxisMobileOptionsPopup::create("Frame Window Settings", [self](MobileContentBuilder& b) {
            b.addHeader("Analysis & Counter");
            b.addToggle("Include Releases", "frame_counter.include_releases", nullptr, [self](bool) {
                hacks::frame_counter::onSettingsChanged();
                if (auto p = self.lock(); p && !p->isClosing()) p->refreshAll();
            });
            b.addToggle("Sub-Frame (CBF)", "frame_counter.subframe_cbf");
            b.addToggle("World Markers", "frame_counter.world_markers");

            b.addHeader("HUD Appearance");
            b.addFloatSlider("HUD Scale", "frame_counter.hud_scale", 0.50f, 2.00f, 2, "x", [](float) {
                hacks::frame_counter::onSettingsChanged();
            });

            b.addHeader("Procedural Bell SFX");
            b.addToggle("Bell SFX", "frame_counter.sfx_enabled");
            b.addFloatSlider("SFX Volume", "frame_counter.sfx_volume", 0.00f, 1.00f, 2, "");
            b.addSplitButtons(
                "Test 0-1f Bell", [] { hacks::frame_counter::previewBucketSfx(8); },
                "Reload SFX", [] { hacks::frame_counter::reloadSfx(); },
                true, false, "axis_ic_play.png"_spr, "axis_ic_settings.png"_spr
            );
            b.addButton("Open SFX Folder", [] {
                hacks::frame_counter::openSfxFolder();
            }, false, "axis_ic_folder_open.png"_spr);
        });
        if (pop) pop->show();
    }

    void refreshAll() {
        refreshHeaderAndControls();
        rebuildMacroSelector();
        rebuildPlaybacksList();
    }

    bool initStudio() {
        if (!Popup::init(464.0f, 268.0f)) return false;
        s_activePlaybackPopup = this;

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

        if (auto* tIc = makeIconSprite("axis_ic_timer.png"_spr, 15.0f, acc)) {
            topMenu->addChildAtPosition(tIc, Anchor::Left, {18.0f, 0.0f});
        }
        auto* titleLbl = CCLabelBMFont::create("Frame Window Showcase", "bigFont.fnt");
        titleLbl->setScale(0.44f);
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        titleLbl->setColor({245, 246, 252});
        topMenu->addChildAtPosition(titleLbl, Anchor::Left, {32.0f, 0.0f});

        m_statusBg = NineSlice::create("square02b_001.png");
        m_statusBg->setContentSize({54.0f, 16.0f});
        m_statusLbl = CCLabelBMFont::create("IDLE", "bigFont.fnt");
        m_statusLbl->setScale(0.26f);
        m_statusBg->addChildAtPosition(m_statusLbl, Anchor::Center);
        topMenu->addChildAtPosition(m_statusBg, Anchor::Left, {246.0f, 0.0f});

        auto* cfgBg = NineSlice::create("square02b_001.png");
        cfgBg->setContentSize({20.0f, 20.0f});
        cfgBg->setColor(getCardBgColor(false));
        if (auto* sIc = makeIconSprite("axis_ic_settings.png"_spr, 12.0f, acc)) {
            cfgBg->addChildAtPosition(sIc, Anchor::Center);
        }
        geode::WeakRef<AxisPlaybackPopup> self(this);
        auto* cfgBtn = CCMenuItemExt::createSpriteExtra(cfgBg, [self](auto) {
            if (auto p = self.lock(); p && !p->isClosing()) p->openShowcaseSettings();
        });
        topMenu->addChildAtPosition(cfgBtn, Anchor::Right, {-40.0f, 0.0f});

        auto* closeBg = NineSlice::create("square02b_001.png");
        closeBg->setContentSize({20.0f, 20.0f});
        closeBg->setColor({175, 50, 75});
        if (auto* xIc = makeIconSprite("axis_ic_x.png"_spr, 12.0f, {255, 255, 255})) {
            closeBg->addChildAtPosition(xIc, Anchor::Center);
        }
        auto* closeBtn = CCMenuItemExt::createSpriteExtra(closeBg, [self](auto) {
            auto p = self.lock();
            if (!p || p->isClosing()) return;
            p->unscheduleUpdate();
            if (s_activePlaybackPopup == p.data()) s_activePlaybackPopup = nullptr;
            safeClosePopupDeferred(p.data());
        });
        topMenu->addChildAtPosition(closeBtn, Anchor::Right, {-14.0f, 0.0f});

        // LEFT COLUMN: Bot Macro Selector + Analyze + Save/Play Controls
        constexpr float kLeftW = 198.0f;
        constexpr float kBodyH = 220.0f;
        auto* leftBg = NineSlice::create("square02b_001.png");
        leftBg->setContentSize({kLeftW, kBodyH});
        leftBg->setColor(subCol);
        leftBg->setPosition({10.0f + kLeftW * 0.5f, 10.0f + kBodyH * 0.5f});
        m_mainLayer->addChild(leftBg, 1);

        m_macroHeaderLbl = CCLabelBMFont::create("1. Bot Macros (0)", "bigFont.fnt");
        m_macroHeaderLbl->setAnchorPoint({0.0f, 0.5f});
        m_macroHeaderLbl->setScale(0.32f);
        m_macroHeaderLbl->setColor(acc);
        leftBg->addChildAtPosition(m_macroHeaderLbl, Anchor::TopLeft, {8.0f, -12.0f});

        CCSize macroListSz{kLeftW - 14.0f, 90.0f};
        m_macroScroll = ScrollLayer::create(macroListSz);
        m_macroScroll->setAnchorPoint({0.0f, 0.0f});
        m_macroScroll->setStealingTouches(true);
        m_macroScroll->setCancelTouchLimit(8.0f);
        m_macroScroll->setPosition({5.0f, kBodyH - 22.0f - macroListSz.height});
        leftBg->addChild(m_macroScroll, 2);

        m_progressLbl = CCLabelBMFont::create("Select a macro to create Showcase", "chatFont.fnt");
        m_progressLbl->setAnchorPoint({0.5f, 0.5f});
        m_progressLbl->limitLabelWidth(kLeftW - 16.0f, 0.54f, 0.25f);
        m_progressLbl->setColor({185, 192, 215});
        m_progressLbl->setPosition({kLeftW * 0.5f, kBodyH - 124.0f});
        leftBg->addChild(m_progressLbl, 2);

        auto* leftMenu = CCMenu::create();
        leftMenu->setContentSize({kLeftW, kBodyH});
        leftMenu->setPosition({0.0f, 0.0f});
        leftBg->addChild(leftMenu, 3);

        // Create Showcase / Cancel primary button
        m_analyzeBtnBg = NineSlice::create("square02b_001.png");
        m_analyzeBtnBg->setContentSize({kLeftW - 14.0f, 25.0f});
        m_analyzeBtnBg->setColor(acc);
        m_analyzeBtnLbl = CCLabelBMFont::create("Create Showcase", "bigFont.fnt");
        m_analyzeBtnLbl->setScale(0.32f);
        m_analyzeBtnLbl->setColor({20, 20, 34});
        m_analyzeBtnBg->addChildAtPosition(m_analyzeBtnLbl, Anchor::Center);
        auto* analyzeBtn = CCMenuItemExt::createSpriteExtra(m_analyzeBtnBg, [self](auto) {
            geode::Loader::get()->queueInMainThread([self] {
                auto p = self.lock();
                if (!p || p->isClosing()) return;
                if (hacks::frame_counter::getStatus().analyzing) {
                    hacks::frame_counter::cancelAnalysis();
                } else {
                    hacks::frame_counter::analyzeMacroByName(p->m_selectedMacro);
                }
                p->refreshHeaderAndControls();
            });
        });
        analyzeBtn->setPosition({kLeftW * 0.5f, kBodyH - 148.0f});
        leftMenu->addChild(analyzeBtn);

        // Save As | Play/Stop row
        float halfW = (kLeftW - 18.0f) * 0.5f;
        auto* saveAsBtn = makeFlatBtn(halfW, 24.0f, "Save...", "axis_ic_save.png"_spr, getCardBgColor(false), {242, 244, 252}, acc, [self] {
            auto p = self.lock();
            if (!p || p->isClosing()) return;
            std::string defName = hacks::frame_counter::getActivePlaybackName();
            if (defName.empty()) defName = p->m_selectedMacro.empty() ? "showcase" : p->m_selectedMacro;
            if (auto* pop = AxisTextEditPopup::create("Save Showcase", defName, defName, [self](std::string const& nn) {
                hacks::frame_counter::saveCurrentPlayback(nn, true);
                if (auto pp = self.lock(); pp && !pp->isClosing()) pp->refreshAll();
            })) {
                pop->show();
            }
        });
        saveAsBtn->setPosition({kLeftW * 0.5f - halfW * 0.5f - 2.0f, kBodyH - 178.0f});
        leftMenu->addChild(saveAsBtn);

        m_playToggleBg = NineSlice::create("square02b_001.png");
        m_playToggleBg->setContentSize({halfW, 24.0f});
        m_playToggleBg->setColor(getCardBgColor(false));
        m_playToggleLbl = CCLabelBMFont::create("Play", "bigFont.fnt");
        m_playToggleLbl->setScale(0.32f);
        m_playToggleLbl->setColor({242, 244, 252});
        m_playToggleBg->addChildAtPosition(m_playToggleLbl, Anchor::Center);
        auto* playBtn = CCMenuItemExt::createSpriteExtra(m_playToggleBg, [self](auto) {
            geode::Loader::get()->queueInMainThread([self] {
                auto p = self.lock();
                if (!p || p->isClosing()) return;
                auto st = hacks::frame_counter::getStatus();
                int curState = Config::get().getInt("replay.state", 0);
                if (st.playbackActive && curState == 2) {
                    Config::get().setInt("replay.state", 0);
                    Config::get().markDirty();
                    hacks::frame_counter::stopPlaybackCounter();
                } else if (st.ready || !st.activePlaybackName.empty()) {
                    if (!st.activePlaybackName.empty()) {
                        hacks::frame_counter::loadPlayback(st.activePlaybackName, true, false);
                    } else {
                        Config::get().setInt("replay.state", 2);
                        Config::get().markDirty();
                    }
                } else {
                    hacks::showQuickToast("Create or Play a Showcase first", hacks::ToastIcon::Info, 0.8f);
                }
                p->refreshAll();
            });
        });
        playBtn->setPosition({kLeftW * 0.5f + halfW * 0.5f + 2.0f, kBodyH - 178.0f});
        leftMenu->addChild(playBtn);

        // Quick Toggles Strip (Markers | SFX)
        addCompactToggleChip(leftMenu, kLeftW * 0.5f - halfW * 0.5f - 2.0f, kBodyH - 206.0f, halfW, 22.0f, "Markers", "frame_counter.world_markers");
        addCompactToggleChip(leftMenu, kLeftW * 0.5f + halfW * 0.5f + 2.0f, kBodyH - 206.0f, halfW, 22.0f, "Bell SFX", "frame_counter.sfx_enabled");

        // RIGHT COLUMN: Session (Unsaved) + Saved Showcases Library
        constexpr float kRightW = 240.0f;
        auto* rightBg = NineSlice::create("square02b_001.png");
        rightBg->setContentSize({kRightW, kBodyH});
        rightBg->setColor(subCol);
        rightBg->setPosition({m_size.width - 10.0f - kRightW * 0.5f, 10.0f + kBodyH * 0.5f});
        m_mainLayer->addChild(rightBg, 1);

        if (auto* pbIc = makeIconSprite("axis_ic_play_fill.png"_spr, 11.0f, acc)) {
            rightBg->addChildAtPosition(pbIc, Anchor::TopLeft, {14.0f, -14.0f});
        }
        m_pbHeaderLbl = CCLabelBMFont::create("2. Showcases (0)", "bigFont.fnt");
        m_pbHeaderLbl->setAnchorPoint({0.0f, 0.5f});
        m_pbHeaderLbl->setScale(0.32f);
        m_pbHeaderLbl->setColor(acc);
        rightBg->addChildAtPosition(m_pbHeaderLbl, Anchor::TopLeft, {25.0f, -14.0f});

        CCSize pbListSz{kRightW - 16.0f, kBodyH - 32.0f};
        m_pbScroll = ScrollLayer::create(pbListSz);
        m_pbScroll->setAnchorPoint({0.0f, 0.0f});
        m_pbScroll->setStealingTouches(true);
        m_pbScroll->setCancelTouchLimit(8.0f);
        m_pbScroll->setPosition({4.0f, 5.0f});
        rightBg->addChild(m_pbScroll, 2);

        auto* pbSb = Scrollbar::create(m_pbScroll);
        pbSb->setPosition({kRightW - 6.0f, 5.0f + pbListSz.height * 0.5f});
        rightBg->addChild(pbSb, 3);

        refreshAll();
        this->scheduleUpdate();
        return true;
    }

    void update(float dt) override {
        (void)dt;
        if (m_closing) return;
        auto st = hacks::frame_counter::getStatus();
        if (st.analyzing) {
            m_wasAnalyzing = true;
            refreshHeaderAndControls();
        } else if (m_wasAnalyzing) {
            m_wasAnalyzing = false;
            refreshAll();
        }
    }

public:
    void onClose(CCObject* sender) override {
        if (m_closed) return;
        m_closed = true;
        m_closing = true;
        this->unscheduleUpdate();
        disableInteractiveSubtree(this);
        Config::get().flushSave(true);
        if (s_activePlaybackPopup == this) {
            s_activePlaybackPopup = nullptr;
        }
        Popup::onClose(sender);
    }
};

// ============================================================================
// AxisFloatingBall: QOLMod AndroidBall + Eclipse FloatingButton architecture
// ============================================================================
class AxisFloatingBall : public cocos2d::CCNodeRGBA {
public:
    static AxisFloatingBall* get() {
        return s_instance;
    }

    static AxisFloatingBall* create() {
        auto* ret = new AxisFloatingBall();
        if (ret && ret->init()) {
            ret->autorelease();
            s_instance = ret;
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    ~AxisFloatingBall() override {
        if (s_instance == this) {
            s_instance = nullptr;
        }
    }

    static bool isAnyMenuOpen() {
        if (s_activeMacroPopup != nullptr || s_activePlaybackPopup != nullptr) return true;
#ifdef GEODE_IS_MOBILE
        return MobileUI::get().isOpen();
#else
        return Menu::get().isOpen() || MobileUI::get().isOpen();
#endif
    }

    static void toggleAnyMenu() {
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

        if (!rebuildSprite()) return false;

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float sx = std::clamp(Config::get().getFloat("home.floating_button.x", 32.0f), 18.0f, std::max(24.0f, winSize.width - 18.0f));
        float sy = std::clamp(Config::get().getFloat("home.floating_button.y", winSize.height * 0.5f), 18.0f, std::max(24.0f, winSize.height - 18.0f));
        m_targetPos = CCPoint{sx, sy};
        this->setPosition(m_targetPos);

        refreshStyle();
        this->scheduleUpdate();
        return true;
    }

    bool rebuildSprite() {
        int wantShape = std::clamp(Config::get().getInt("home.floating_button.shape", 0), 0, 5);
        if (m_sprite && m_loadedShape == wantShape) return true;

        if (m_sprite) {
            m_sprite->removeFromParent();
            m_sprite = nullptr;
        }
        m_loadedShape = wantShape;

        m_sprite = CCSprite::create(getFloatingLogoSpriteName(wantShape));
        if (m_sprite) {
            auto sz = m_sprite->getContentSize();
            float maxDim = std::max(sz.width, sz.height);
            m_baseScale = (maxDim > 0.01f) ? (40.0f / maxDim) : 1.0f;
        } else {
            auto* lbl = CCLabelBMFont::create("A", "bigFont.fnt");
            m_sprite = CircleButtonSprite::create(lbl, CircleBaseColor::Pink, CircleBaseSize::Medium);
            m_baseScale = 1.0f;
        }
        if (!m_sprite) return false;
        m_sprite->setID("axis-floating-ball-sprite");
        this->addChild(m_sprite);
        return true;
    }

    void refreshStyle() {
        rebuildSprite();
        auto& cfg = Config::get();
        m_scale = std::clamp(cfg.getFloat("home.floating_button.scale", 0.85f), 0.5f, 1.5f);
        m_idleOpacity = std::clamp(cfg.getFloat("home.floating_button.opacity", 1.0f), 0.10f, 1.0f);

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        m_targetPos.x = std::clamp(cfg.getFloat("home.floating_button.x", m_targetPos.x), 18.0f, std::max(24.0f, winSize.width - 18.0f));
        m_targetPos.y = std::clamp(cfg.getFloat("home.floating_button.y", m_targetPos.y), 18.0f, std::max(24.0f, winSize.height - 18.0f));

        if (m_sprite) {
            m_sprite->setScale(m_baseScale * m_scale);
            if (!m_isTouching) {
                m_sprite->setOpacity(static_cast<GLubyte>(m_idleOpacity * 255.0f));
            }
        }
    }

    bool shouldShow() const {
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

    void update(float) override {
        bool vis = shouldShow() && !isAnyMenuOpen();
        this->setVisible(vis);
        if (!vis || !m_sprite) return;

        float dt = std::clamp(CCDirector::sharedDirector()->getActualDeltaTime(), 0.0f, 0.1f);
        bool smooth = Config::get().getBool("home.floating_button.smooth_move", true);

        if (smooth) {
            float t = std::clamp(12.0f * dt, 0.0f, 1.0f);
            CCPoint cur = this->getPosition();
            this->setPosition({
                cur.x + (m_targetPos.x - cur.x) * t,
                cur.y + (m_targetPos.y - cur.y) * t
            });
        } else {
            this->setPosition(m_targetPos);
        }

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        CCPoint p = this->getPosition();
        this->setPosition({
            std::clamp(p.x, 16.0f, std::max(20.0f, winSize.width - 16.0f)),
            std::clamp(p.y, 16.0f, std::max(20.0f, winSize.height - 16.0f))
        });
    }

    bool handleTouchBegan(CCTouch* touch) {
        if (!touch || !shouldShow() || isAnyMenuOpen() || !m_sprite) return false;
        CCPoint loc = touch->getLocation();
        float radius = 26.0f * m_scale;
        if (ccpDistance(loc, this->getPosition()) > radius) {
            return false;
        }

        m_isTouching = true;
        m_isDragging = false;
        m_touchStart = loc;

        m_sprite->stopAllActions();
        m_sprite->runAction(CCScaleTo::create(0.08f, m_baseScale * m_scale * 0.88f));
        m_sprite->runAction(CCFadeTo::create(0.10f, 255));
        return true;
    }

    bool handleTouchMoved(CCTouch* touch) {
        if (!m_isTouching || !touch) return false;
        CCPoint loc = touch->getLocation();
        bool allowDrag = Config::get().getBool("home.floating_button.allow_drag", true);

        if (!m_isDragging && allowDrag && ccpDistance(loc, m_touchStart) > 8.0f) {
            m_isDragging = true;
        }

        if (m_isDragging) {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            m_targetPos.x = std::clamp(loc.x, 16.0f, std::max(20.0f, winSize.width - 16.0f));
            m_targetPos.y = std::clamp(loc.y, 16.0f, std::max(20.0f, winSize.height - 16.0f));
            return true;
        }
        return true;
    }

    bool handleTouchEnded(CCTouch*) {
        if (!m_isTouching) return false;
        bool wasDrag = m_isDragging;
        m_isTouching = false;
        m_isDragging = false;

        if (m_sprite) {
            m_sprite->stopAllActions();
            m_sprite->runAction(CCEaseBackOut::create(CCScaleTo::create(0.28f, m_baseScale * m_scale)));
            m_sprite->runAction(CCFadeTo::create(0.25f, static_cast<GLubyte>(m_idleOpacity * 255.0f)));
        }

        if (wasDrag) {
            Config::get().setFloat("home.floating_button.x", m_targetPos.x);
            Config::get().setFloat("home.floating_button.y", m_targetPos.y);
            Config::get().markDirty();
        } else {
            toggleAnyMenu();
        }
        return true;
    }

private:
    static inline AxisFloatingBall* s_instance = nullptr;
    CCSprite* m_sprite = nullptr;
    CCPoint m_targetPos{32.0f, 160.0f};
    CCPoint m_touchStart{};
    int m_loadedShape = -1;
    float m_baseScale = 1.0f;
    float m_scale = 0.85f;
    float m_idleOpacity = 1.0f;
    bool m_isTouching = false;
    bool m_isDragging = false;
};

#ifdef GEODE_IS_MOBILE
// ============================================================================
// Mobile On-Screen Frame Stepper Controls (EclipseMenu style)
// ============================================================================
class AxisMobileFrameStepperUI : public cocos2d::CCMenu {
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
        if (!CCMenu::init()) return false;
        this->setID("axis-mobile-frame-stepper"_spr);
        this->setPosition({0.0f, 0.0f});

        auto winSize = CCDirector::sharedDirector()->getWinSize();

        auto* stepSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        if (!stepSpr) return false;
        stepSpr->setFlipX(true);
        stepSpr->setScale(0.85f);
        auto* stepBtn = CCMenuItemExt::createSpriteExtra(stepSpr, [](auto) {
            hacks::getRuntimeState().stepNextFrame = true;
        });
        stepBtn->setPosition({winSize.width - 38.0f, winSize.height * 0.52f});
        stepBtn->setOpacity(190);
        this->addChild(stepBtn);

        auto* pauseLbl = CCLabelBMFont::create("||", "bigFont.fnt");
        auto* pauseSpr = CircleButtonSprite::create(pauseLbl, CircleBaseColor::DarkPurple, CircleBaseSize::Small);
        if (pauseSpr) {
            pauseSpr->setScale(0.75f);
            auto* pauseBtn = CCMenuItemExt::createSpriteExtra(pauseSpr, [](auto) {
                auto& rt = hacks::getRuntimeState();
                rt.frameStepperPaused = !rt.frameStepperPaused;
                hacks::showQuickToast(
                    rt.frameStepperPaused ? "Frame Stepper: Paused" : "Frame Stepper: Running",
                    hacks::ToastIcon::Info,
                    0.70f
                );
            });
            pauseBtn->setPosition({winSize.width - 38.0f, winSize.height * 0.52f - 44.0f});
            pauseBtn->setOpacity(190);
            this->addChild(pauseBtn);
        }

        this->scheduleUpdate();
        return true;
    }

    void update(float) override {
        auto* pl = PlayLayer::get();
        bool vis = Config::get().fast().frameStepper && pl && !pl->m_isPaused && !pl->m_hasCompletedLevel;
        this->setVisible(vis);
    }
};
#endif

} // namespace

// ============================================================================
// High-priority Touch Interception for Floating Ball (QOLMod BallTouchDispatcher)
// ============================================================================
class $modify(AxisBallTouchHook, cocos2d::CCTouchDispatcher) {
    static void onModify(auto& self) {
        (void)self.setHookPriorityPre("cocos2d::CCTouchDispatcher::touches", -8008135);
    }

    void touches(cocos2d::CCSet* pTouches, cocos2d::CCEvent* pEvent, unsigned int uIndex) {
        if (pTouches) {
            if (auto* touch = static_cast<CCTouch*>(pTouches->anyObject())) {
                if (auto* list = AxisLabelsReorderList::getActive()) {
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
                if (auto* ball = AxisFloatingBall::get(); ball && ball->shouldShow() && !AxisFloatingBall::isAnyMenuOpen()) {
                    switch (uIndex) {
                        case ccTouchType::CCTOUCHBEGAN:
                            if (ball->handleTouchBegan(touch)) return;
                            break;
                        case ccTouchType::CCTOUCHMOVED:
                            if (ball->handleTouchMoved(touch)) return;
                            break;
                        case ccTouchType::CCTOUCHENDED:
                        case ccTouchType::CCTOUCHCANCELLED:
                            if (ball->handleTouchEnded(touch)) return;
                            break;
                        default:
                            break;
                    }
                }
            }
        }
        CCTouchDispatcher::touches(pTouches, pEvent, uIndex);
    }
};

// ============================================================================
// PauseLayer Right-Side Dedicated Macro Button (All Platforms) + Mobile Fallback
// ============================================================================
class $modify(AxisMacroPauseHook, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        // Dedicated PauseLayer dock menu for compact Bot button + Showcase / Frame Window button directly below
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        bool hasRightMenu = this->getChildByID("right-button-menu") != nullptr;
        auto* dockMenu = CCMenu::create();
        dockMenu->setID("axis-pause-dock-menu"_spr);
        dockMenu->setPosition({hasRightMenu ? winSize.width - 74.0f : winSize.width - 34.0f, winSize.height * 0.5f});
        this->addChild(dockMenu, 10);

        CCSprite* btnSpr = nullptr;
        if (auto* botIcon = makeIconSprite("axis_ic_bot.png"_spr, 18.0f, {255, 255, 255})) {
            btnSpr = CircleButtonSprite::create(botIcon, CircleBaseColor::DarkPurple, CircleBaseSize::Small);
        }
        if (!btnSpr) {
            btnSpr = CCSprite::createWithSpriteFrameName("GJ_playBtn2_001.png");
            if (btnSpr) btnSpr->setScale(0.28f);
        } else {
            btnSpr->setScale(0.76f);
        }
        if (btnSpr) {
            auto* macroBtn = CCMenuItemExt::createSpriteExtra(btnSpr, [](auto) {
                geode::Loader::get()->queueInMainThread([] {
                    MobileUI::get().openXdBotPopup();
                });
            });
            macroBtn->setID("axis-macro-pause-button"_spr);
            macroBtn->setPosition({0.0f, 18.0f});
            dockMenu->addChild(macroBtn);
        }

        CCSprite* pbSpr = nullptr;
        if (auto* pbIcon = makeIconSprite("axis_ic_timer.png"_spr, 18.0f, {255, 255, 255})) {
            pbSpr = CircleButtonSprite::create(pbIcon, CircleBaseColor::DarkAqua, CircleBaseSize::Small);
        }
        if (!pbSpr) {
            pbSpr = CCSprite::createWithSpriteFrameName("GJ_playBtn2_001.png");
            if (pbSpr) pbSpr->setScale(0.28f);
        } else {
            pbSpr->setScale(0.76f);
        }
        if (pbSpr) {
            auto* playbackBtn = CCMenuItemExt::createSpriteExtra(pbSpr, [](auto) {
                geode::Loader::get()->queueInMainThread([] {
                    MobileUI::get().openPlaybackPopup();
                });
            });
            playbackBtn->setID("axis-playback-pause-button"_spr);
            playbackBtn->setPosition({0.0f, -18.0f});
            dockMenu->addChild(playbackBtn);
        }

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
    if (AxisFloatingBall::get()) return;
    if (auto* overlay = OverlayManager::get()) {
        if (auto* ball = AxisFloatingBall::create()) {
            overlay->addChild(ball, 10000);
        }
    }
}

void MobileUI::open() {
    if (s_activeMenu || isPopupTypeOpen<AxisMobileMenu>()) return;
    if (auto* pop = AxisMobileMenu::create()) {
        pop->show();
    }
}

void MobileUI::close() {
    if (s_activeMenu) {
        s_activeMenu->closeNow();
    }
}

void MobileUI::toggle() {
    if (isOpen()) {
        close();
    } else {
        open();
    }
}

bool MobileUI::isOpen() const {
    return s_activeMenu != nullptr;
}

void MobileUI::openXdBotPopup() {
    if (s_activeMacroPopup || s_activePlaybackPopup ||
        isPopupTypeOpen<AxisMacroPopup>() || isPopupTypeOpen<AxisPlaybackPopup>()) {
        return;
    }
    if (auto* pop = AxisMacroPopup::create()) {
        pop->show();
    }
}

void MobileUI::openPlaybackPopup() {
    if (s_activePlaybackPopup || s_activeMacroPopup ||
        isPopupTypeOpen<AxisPlaybackPopup>() || isPopupTypeOpen<AxisMacroPopup>()) {
        return;
    }
    if (auto* pop = AxisPlaybackPopup::create()) {
        pop->show();
    }
}

void MobileUI::refreshFloatingButton() {
    if (auto* ball = AxisFloatingBall::get()) {
        ball->refreshStyle();
    }
}

} // namespace axis::ui
