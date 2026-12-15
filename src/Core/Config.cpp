#include "Config.hpp"
#include "../Hacks/Hacks.hpp"
#include <asp/fs/std.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <matjson.hpp>

using namespace geode::prelude;

namespace axis::core {

namespace {
double steadyNow() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
} // namespace

Config& Config::get() {
    static Config instance;
    return instance;
}

void Config::init() {
    if (m_initialized) return;
    applyDefaults();
    load();
    syncFastCache();
    m_initialized = true;
    m_journaling = true;
}

void Config::applyDefaults() {
    m_ints["config.version"] = 15;

    // Home / Axis defaults
    m_strings["home.search"] = "";
    // Remembered navigation state: the shell reopens on the last page and the last
    // scroll offset instead of snapping back to Home/top. Both are consumed by
    // MobileShell (selectSection / rebuildContent / initShell).
    m_ints["home.last_section"] = 0;
    m_floats["home.last_scroll"] = 0.0f;
    // Last few search queries, '|' separated (newest first), shown above the results.
    m_strings["home.search.recent"] = "";
    m_bools["home.auto_select"] = false;
    m_bools["home.auto_update"] = false;
    m_strings["home.language"] = "en-GB";
    m_ints["home.theme"] = 0; // 0 = Axis Cyan (#00e5ff / #0a0a0c)
    m_colors["home.theme.accent"] = {0.0f, 0.898f, 1.0f, 1.0f};         // #00e5ff
    m_colors["home.theme.title_accent"] = {0.0f, 0.898f, 1.0f, 1.0f};   // #00e5ff
    m_colors["home.theme.background"] = {0.039f, 0.039f, 0.047f, 1.0f}; // #0a0a0c
    m_bools["home.theme.dark_text"] = false;
    m_floats["home.theme.panel_opacity"] = 0.98f;
    m_ints["home.theme.corner_radius"] = 12;
    m_floats["home.scale"] = 1.0f;       // Interface Scale 1x
    m_bools["home.auto_scale"] = false;
    m_ints["home.anim_speed"] = 250;     // Animations 250ms
    m_bools["home.indicator_dot"] = false;
    m_strings["home.active_profile"] = "Legit / Safe";
#ifdef GEODE_IS_MOBILE
    m_bools["home.floating_button"] = true;
#else
    m_bools["home.floating_button"] = false;
#endif
    m_floats["home.floating_button.x"] = 32.0f;
    m_floats["home.floating_button.y"] = 180.0f;
    m_bools["home.floating_button.show_in_level"] = false;
    m_bools["home.floating_button.show_in_editor"] = true;
    m_bools["home.floating_button.allow_drag"] = true;
    m_bools["home.floating_button.smooth_move"] = true;
    // Off by default: the ball must stay exactly where it is dropped. Magnetic
    // snapping is an opt-in extra, never a thing that moves the button on its own.
    m_bools["home.floating_button.snap_to_edge"] = false;
    m_ints["home.floating_button.shape"] = 0; // 0=Circle, 1=Squircle, 2=Rounded, 3=Square, 4=Oval, 5=M3 Cookie
    m_floats["home.floating_button.scale"] = 0.85f;
    m_floats["home.floating_button.size"] = 52.0f;
    m_floats["home.floating_button.opacity"] = 1.0f;
    m_floats["home.floating_button.idle_opacity"] = 0.55f;
    m_floats["home.widgets.opacity"] = 0.88f;

    // Screenshot defaults
    m_ints["screenshot.mode"] = 0;       // Mode: Save & copy

    // Speedhack defaults
    m_floats["speedhack.speed"] = 0.4f;  // Speed 0.4x
    m_bools["speedhack.enabled"] = false;
    m_bools["speedhack.audio"] = true;
    m_bools["speedhack.classic"] = false;
    m_bools["speedhack.gameplay_only"] = true;
    // Speed Multiplier preset chips: user savable, rendered sorted by value.
    m_strings["speedhack.speed.presets"] = "0.25,0.5,0.75,1,1.5,2";

    // Creator sub-settings defaults
    m_floats["creator.multiple_trails.opacity"] = 0.65f;

    // Cosmetic sub-settings defaults
    m_bools["cosmetic.accurate_percentage.better_calc"] = true;
    m_ints["cosmetic.accurate_percentage.decimals"] = 2;
    m_bools["cosmetic.icon_randomiser.icons"] = true;
    m_bools["cosmetic.icon_randomiser.colours"] = true;
    m_floats["cosmetic.trail_cutting.rate"] = 1.0f;
    m_floats["cosmetic.wave_pulse_size.mult"] = 2.1f;
    for (int i = 0; i < 22; ++i) {
        m_bools[fmt::format("cosmetic.no_particles.type_{}", i)] = true;
    }

    // Level sub-settings defaults
    m_ints["level.auto_clicker.hold"] = 1;
    m_ints["level.auto_clicker.release"] = 5;
    m_ints["level.auto_clicker.offset"] = 0;
    m_ints["level.auto_clicker.mode"] = 0;

    m_floats["level.auto_deafen.deafen_at"] = 70.0f;
    m_floats["level.auto_deafen.undeafen_at"] = 100.0f;
    m_bools["level.auto_deafen.in_practice"] = false;
    m_bools["level.auto_deafen.with_startpos"] = false;
    m_bools["level.auto_deafen.on_pause"] = true;

    m_floats["level.auto_kill.classic_pct"] = 99.0f;
    m_floats["level.auto_kill.plat_time"] = 60.0f;

    m_ints["level.auto_music_sync.threshold"] = 30;
    m_bools["level.auto_music_sync.no_legacy"] = false;

    m_bools["level.auto_pickup_coins.coin_0"] = true;
    m_bools["level.auto_pickup_coins.coin_1"] = true;
    m_bools["level.auto_pickup_coins.coin_2"] = true;

    m_bools["level.cbf.click_on_steps"] = false;
    m_bools["level.force_ice.disable"] = false;

    // Input Buffer: a declared input assist (see src/Hacks/InputBuffer.cpp). Off by
    // default; when on, ground modes hold a landing and delay a jump that would die,
    // and flight modes keep a minimum hold. The window tiers are the 2/4/8/16 presets,
    // tier 4 uses the custom value.
    m_bools["level.input_buffer"] = false;
    m_ints["level.input_buffer.window_tier"] = 2;
    m_ints["level.input_buffer.window"] = 8;
    m_ints["level.input_buffer.ground"] = 1; // 0=off, 1=landing buffer + early-click prediction
    m_ints["level.input_buffer.flight"] = 1; // 0=off, 1=min hold, 2=predictive

    m_ints["level.frame_stepper.step_key"] = static_cast<int>(cocos2d::KEY_C);
    m_ints["level.frame_stepper.back_key"] = 0;
    m_ints["level.frame_stepper.pause_key"] = 0;
    m_bools["level.frame_stepper.floating_btn"] = true;
    m_bools["level.frame_stepper.hold_advance"] = true;

    m_bools["level.hitbox_mult.hazards"] = true;
    m_floats["level.hitbox_mult.hazards_val"] = 0.5f;
    m_bools["level.hitbox_mult.saws"] = true;
    m_floats["level.hitbox_mult.saws_val"] = 0.5f;
    m_bools["level.hitbox_mult.solids"] = false;
    m_floats["level.hitbox_mult.solids_val"] = 1.0f;

    m_floats["level.jumpscare.pct"] = 50.0f;
    m_floats["level.jumpscare.prob"] = 25.0f;
    m_floats["level.jumpscare.time"] = 5.0f;
    m_bools["level.jumpscare.only_from_0"] = true;

    m_bools["level.noclip.p1"] = true;
    m_bools["level.noclip.p2"] = true;
    m_bools["level.noclip.complete_on_0_deaths"] = true;
    m_bools["level.noclip.tint"] = true;
    m_colors["level.noclip.tint_color"] = {1.0f, 0.0f, 0.0f, 1.0f};
    m_bools["level.noclip.passable_plat"] = false;

    m_bools["level.noclip_limits.acc_on"] = true;
    m_floats["level.noclip_limits.acc_limit"] = 99.0f;
    m_bools["level.noclip_limits.deaths_on"] = false;
    m_ints["level.noclip_limits.deaths_limit"] = 3;

    m_bools["level.no_collision.hazards"] = true;
    m_bools["level.no_collision.slopes"] = false;
    m_bools["level.no_collision.solids"] = false;
    m_bools["level.no_collision.specials"] = false;

    m_ints["level.random_seed.seed"] = 1337;
    m_bools["level.random_seed.lock_variance"] = true;

    m_ints["level.respawn_time.ms"] = 500;
    m_bools["level.respawn_time.ignore_speedhack"] = true;

    m_bools["level.show_hitboxes.player"] = true;
    // Eclipse draws the player hitbox as two axis-aligned rects (outer + 0.25 inner).
    // The extra rotated orange box is a third outline the vanilla/Eclipse view never
    // shows, so it is off by default and can still be enabled from the options sheet.
    m_bools["level.show_hitboxes.player_rot"] = false;
    m_bools["level.show_hitboxes.player_col"] = true;
    m_bools["level.show_hitboxes.solids"] = true;
    m_colors["level.show_hitboxes.solids_color"] = {0.0f, 0.25f, 1.0f, 1.0f};
    m_bools["level.show_hitboxes.hazards"] = true;
    m_colors["level.show_hitboxes.hazards_color"] = {1.0f, 0.0f, 0.0f, 1.0f};
    m_bools["level.show_hitboxes.passable"] = true;
    m_colors["level.show_hitboxes.passable_color"] = {0.0f, 1.0f, 1.0f, 1.0f};
    m_bools["level.show_hitboxes.specials"] = true;
    m_colors["level.show_hitboxes.specials_color"] = {0.0f, 1.0f, 0.0f, 1.0f};
    m_bools["level.show_hitboxes.axis_aligned"] = false;
    m_bools["level.show_hitboxes.fill"] = false;
    m_floats["level.show_hitboxes.opacity"] = 100.0f;
    m_floats["level.show_hitboxes.stroke"] = 0.75f;
    m_bools["level.show_hitboxes.hide_used"] = false;
    m_bools["level.show_hitboxes.active_only"] = false;
    m_bools["level.show_hitboxes.selected_only"] = false;

    m_bools["level.show_hitboxes_on_death.noclip"] = true;
    m_bools["level.show_hitboxes_on_death.death_obj"] = true;
    m_bools["level.show_hitboxes_on_death.trail"] = false;

    m_ints["level.show_hitboxes_trail.max_draw"] = 240;
    m_floats["level.show_hitboxes_trail.opacity"] = 75.0f;
    m_bools["level.show_hitboxes_trail.always_in_editor"] = true;
    m_bools["level.show_hitboxes_trail.require_hitboxes"] = true;
    m_bools["level.show_hitboxes_trail.uncapped_editor"] = false;
    m_bools["level.show_hitboxes_trail.highlight_halfticks"] = false;

    m_bools["level.show_layout.bg"] = true;
    m_colors["level.show_layout.bg_color"] = {0.16f, 0.16f, 0.24f, 1.0f};
    m_bools["level.show_layout.ground"] = true;
    m_colors["level.show_layout.ground_color"] = {0.10f, 0.10f, 0.16f, 1.0f};
    m_bools["level.show_layout.mg"] = true;
    m_colors["level.show_layout.mg_color"] = {0.13f, 0.13f, 0.20f, 1.0f};
    m_bools["level.show_layout.obj"] = true;
    m_colors["level.show_layout.obj_color"] = {1.0f, 1.0f, 1.0f, 1.0f};

    m_ints["level.show_trajectory.iterations"] = 240;
    m_floats["level.show_trajectory.thickness"] = 1.5f;
    m_bools["level.show_trajectory.p1"] = true;
    m_bools["level.show_trajectory.p2"] = true;
    m_bools["level.show_trajectory.hitbox"] = true;
    m_colors["level.show_trajectory.hold_color"] = {0.0f, 1.0f, 0.25f, 1.0f};
    m_colors["level.show_trajectory.release_color"] = {1.0f, 0.2f, 0.2f, 1.0f};

    m_bools["level.smart_startpos.gamemode"] = true;
    m_bools["level.smart_startpos.speed"] = true;
    m_bools["level.smart_startpos.size"] = true;
    m_bools["level.smart_startpos.mirror"] = true;
    m_bools["level.smart_startpos.legacy"] = false;

    m_ints["level.startpos_switcher.left_key"] = static_cast<int>(cocos2d::KEY_Q);
    m_ints["level.startpos_switcher.right_key"] = static_cast<int>(cocos2d::KEY_E);
    m_bools["level.startpos_switcher.classic_ui"] = true;
    m_bools["level.startpos_switcher.hide_ui"] = false;
    m_bools["level.startpos_switcher.allow_rated"] = true;
    m_bools["level.startpos_switcher.disable_practice"] = true;
    m_floats["level.startpos_switcher.ui_scale"] = 1.0f;
    m_bools["level.startpos_switcher.switch_after_death"] = false;
    m_bools["level.startpos_switcher.quick_switch"] = false;

    // Status HUD defaults
    m_ints["status.font"] = 0;           // 0=Big Font, 1=Chat Font, 2=Gold Font
    m_floats["status.scale"] = 1.0f;
    m_floats["status.opacity"] = 1.0f;
    m_bools["status.hide"] = false;
    m_bools["status.cheat_indicator"] = true;
    m_bools["status.cheat_indicator.hide_legit"] = false;
    m_ints["status.cheat_indicator.pos"] = 0;
    m_bools["status.fps"] = true;
    m_bools["status.fps.units"] = true;
    m_ints["status.fps.pos"] = 0;
    m_bools["status.cps"] = true;
    m_bools["status.cps.units"] = true;
    m_bools["status.cps.max"] = false;
    m_bools["status.cps.total"] = false;
    m_ints["status.cps.pos"] = 0;
    m_bools["status.percentage"] = false;
    m_bools["status.percentage.units"] = true;
    m_ints["status.percentage.pos"] = 0;
    m_bools["status.noclip_deaths"] = true;
    m_bools["status.noclip_deaths.noclip_only"] = true;
    m_bools["status.noclip_deaths.units"] = true;
    m_ints["status.noclip_deaths.pos"] = 0;
    m_bools["status.noclip_accuracy"] = true;
    m_bools["status.noclip_accuracy.noclip_only"] = true;
    m_bools["status.noclip_accuracy.prefix"] = false;
    m_bools["status.noclip_accuracy.units"] = true;
    m_ints["status.noclip_accuracy.pos"] = 0;
    m_strings["status.message.text"] = "Axis";
    m_bools["status.best_run.accurate"] = true;
    m_bools["status.best_run.only_current"] = false;
    m_bools["status.best_run.units"] = true;
    m_bools["status.clock.twelve_hour"] = false;
    m_bools["status.level_time.units"] = true;
    m_bools["status.attempts.units"] = true;
    m_bools["status.jumps.units"] = true;
    m_bools["status.frame.units"] = true;
    m_bools["status.show_in_editor"] = true;
    m_bools["status.hide_recording_label"] = false;
    m_bools["interface.show_bottom_bar"] = true;

    // Universal defaults matching screenshot
    m_colors["universal.custom_bg.color"] = {1.0f, 1.0f, 1.0f, 1.0f};
    m_floats["universal.pitch_shifter.semitones"] = 0.0f;
    m_ints["universal.thread_priority.level"] = 2; // Normal
    m_ints["universal.transition_customiser.type"] = 0; // Fade (default)
    m_floats["universal.transition_customiser.duration"] = 0.5f;

    // Cheat Safety defaults matching screenshot
    m_ints["cheat_safety.ruleset"] = 0; // Ruleset: Axis
    m_bools["cheat_safety.auto_safe_mode"] = false;
    m_bools["cheat_safety.safe_mode"] = false;
    m_bools["cheat_safety.safe_mode_popup"] = false;

    // Display defaults
    m_ints["display.fps"] = 120;         // 120 FPS
    m_bools["display.unlock_fps"] = true; // Unlock FPS ON in screenshot
    m_ints["display.tps"] = 240;         // 240 Hz
    m_bools["display.physics_tps"] = false;
    m_bools["display.frame_extrapolation"] = false;
    m_bools["display.vsync"] = false;
    m_bools["display.lock_delta"] = false;
    m_bools["display.real_time"] = false;
    m_bools["display.borderless_classic"] = false;
    m_bools["display.fullscreen"] = true; // Fullscreen ON in screenshot
    m_ints["display.fullscreen_mode"] = 1; // Borderless

    // Keybinds defaults matching screenshot
    m_bools["keybinds.disable_in_editor"] = true; // Disable in Editor ON in screenshot

    // Replay defaults matching screenshot
    m_ints["replay.state"] = 0; // 0 = None, 1 = Record, 2 = Play
    m_strings["replay.filename"] = "";
    m_bools["replay.auto_save"] = true; // Auto-save ON in screenshot
    m_bools["replay.allow_randomness"] = true;
    m_bools["replay.block_inputs"] = true;
    m_ints["replay.convert_format"] = 0; // 0 = .json, 1 = .gdr

    // Register flagged cheat keys. The split follows the user's Axis cheating
    // classification:
    //   registerCheatKey(key, name)        -> a cheat in every ruleset
    //   registerCheatKey(key, name, true)  -> usage-dependent ("conditional"): flagged
    //                                         on the Axis/DemonList rulesets, allowed
    //                                         under Leaderboards
    // Keys that are not registered here never trip Safe Mode, never enter the Active
    // Modules cheat set and never carry the CHEAT tag.
    //
    // Non-cheating by the user's call: Click Between Frames, the whole Bypass tab
    // (except Anti-Kick, which is a real "anticheat bypass" that suppresses GD's own
    // kicks), the editor bypasses (Copy Hack, Verify Hack, Custom Object Bypass,
    // Default Song Bypass, Free Scroll, Level Edit, No Copy Mark, Toolbox Bypass),
    // Auto Kill and everything around StartPos Switcher (StartPos Switcher, Smart
    // StartPos).
    // Cheating by the user's call: Show Hitboxes, Layout Mode, Show Trajectory, 0%
    // Practice Complete, Respawn Time and bot playback (flagged through
    // `m_fast.replayState == 2` in `isFlaggedCheatActive`).
    // `replay.block_inputs` stays out on purpose: it defaults to on, and playback
    // itself is already flagged.

    // -- Cheats in every ruleset -------------------------------------------
    // Anti-Kick is the only bypass that stays flagged: it is real (it suppresses the
    // automatic local kicks) and it changes what the game does.
    registerCheatKey("bypass.anti_kick", "Anti-Kick");
    registerCheatKey("display.physics_tps", "Physics TPS");
    registerCheatKey("level.0_practice_complete", "0% Practice Complete");
    registerCheatKey("level.all_modes_platformer", "All Modes Platformer");
    registerCheatKey("level.auto_clicker", "Auto Clicker");
    registerCheatKey("level.auto_pickup_coins", "Auto Pickup Coins");
    registerCheatKey("level.checkpoint_limit_bypass", "No Checkpoint Limit");
    registerCheatKey("level.force_ice", "Force Ice");
    registerCheatKey("level.force_platformer", "Force Platformer");
    registerCheatKey("level.frame_stepper", "Frame Stepper");
    registerCheatKey("level.hitbox_multiplier", "Hitbox Multiplier");
    // An input assist changes what the player's click does, so it is a cheat and
    // arms Safe Mode like the rest of the gameplay assists.
    registerCheatKey("level.input_buffer", "Input Buffer");
    registerCheatKey("level.instant_complete", "Instant Complete");
    registerCheatKey("level.jump_hack", "Jump Hack");
    registerCheatKey("level.noclip", "Noclip");
    registerCheatKey("level.no_collision", "No Collision");
    registerCheatKey("level.random_seed", "Random Seed");
    registerCheatKey("level.respawn_time", "Respawn Time");
    registerCheatKey("level.show_hitboxes", "Show Hitboxes");
    registerCheatKey("level.show_layout", "Layout Mode");
    registerCheatKey("level.show_trajectory", "Show Trajectory");
    registerCheatKey("level.show_triggers", "Show Triggers");
    registerCheatKey("level.shipcopter", "Shipcopter");
    registerCheatKey("speedhack.enabled", "Speedhack");

    // -- Conditional: flagged on Axis/DemonList, allowed on Leaderboards --
    registerCheatKey("level.allow_pause_buffering", "Allow Pause Buffering", true);
    registerCheatKey("level.collect_coins_practice", "Collect Coins In Practice", true);
    registerCheatKey("level.replay_last_checkpoint", "Replay Last Checkpoint", true);

    // Same for the integer keys the shell, the labels library and the keybind panel
    // write: without a default they had nothing for a reset to restore, so "Reset all
    // settings" left HUD label positions and keybinds where they were. The two
    // non-zero values are the fallbacks their readers already used.
    m_ints["home.shortcut.alt"] = 0;
    m_ints["home.shortcut.iconic"] = 0;
    m_ints["keybinds.chosen_key"] = 0;
    m_ints["level.startpos_switcher.qs_0"] = 0;
    for (auto const* key : {
        "status.attempts.pos", "status.best_run.pos", "status.dead.pos", "status.frame.pos",
        "status.jumps.pos", "status.level_time.pos", "status.message.pos", "status.position.pos",
        "status.session_time.pos", "status.testmode.pos", "status.velocity.pos",
        "utility.p1_click", "utility.p1_left", "utility.p1_right",
        "utility.p2_click", "utility.p2_left", "utility.p2_right",
    }) {
        m_ints[key] = 0;
    }
    m_ints["status.clock.pos"] = 1;
    m_ints["status.replay_state.pos"] = 3;

    // Declared here so hasBool() is true before the first write. A key that only
    // appeared after being toggled once made three surfaces read it wrong: the
    // favourites list refused to draw its switch (a pinned hack could not be turned
    // on at all), a hack's settings sheet skipped its own on/off row, and the
    // per-hack reset had no default to restore. `boolKeys()` (the desktop command
    // palette) reads this same map too. Every read site falls back to `false`, so
    // declaring them `false` keeps the shipped behaviour exactly.
    for (auto const* key : {
        "bypass.challenge", "bypass.keymaster", "bypass.main_levels", "bypass.music_unlocker",
        "bypass.slider_limit", "bypass.text_length", "bypass.treasure_room", "bypass.unlock_icons",
        "bypass.unlock_shops", "bypass.unlock_vaults", "cosmetic.accurate_percentage",
        "cosmetic.force_dont_enter", "cosmetic.force_dont_fade", "cosmetic.hide_endscreen",
        "cosmetic.hide_pause_button", "cosmetic.hide_player", "cosmetic.no_bg_flash",
        "cosmetic.no_camera_shake", "cosmetic.no_camera_zoom", "cosmetic.no_circle_effect",
        "cosmetic.no_dash_fire", "cosmetic.no_death_effect", "cosmetic.no_end_shake",
        "cosmetic.no_ghost_trail", "cosmetic.no_glow", "cosmetic.no_lightning", "cosmetic.no_mirror",
        "cosmetic.no_mirror_portal", "cosmetic.no_new_best", "cosmetic.no_new_best_popup",
        "cosmetic.no_orb_ring", "cosmetic.no_particles", "cosmetic.no_particles_classic",
        "cosmetic.no_portal_circle", "cosmetic.no_portal_lightning", "cosmetic.no_pulse",
        "cosmetic.no_respawn_flash", "cosmetic.no_robot_fire", "cosmetic.no_shaders",
        "cosmetic.no_shake", "cosmetic.no_spider_dash", "cosmetic.no_swing_fire", "cosmetic.no_trail",
        "cosmetic.no_trail_behind_wave", "cosmetic.no_wave_pulse", "cosmetic.no_wave_trail",
        "cosmetic.player_1_on_top", "cosmetic.player_on_top", "cosmetic.show_total_attempts",
        "cosmetic.solid_wave_trail", "cosmetic.startpos_reset_camera",
        "cosmetic.stop_triggers_on_death", "cosmetic.trail_always_on", "cosmetic.trail_cutting",
        "cosmetic.wave_pulse_size", "creator.copy_hack", "creator.custom_object_bypass",
        "creator.default_song_bypass", "creator.free_scroll", "creator.hide_grid", "creator.hide_ui",
        "creator.level_edit", "creator.no_c_mark", "creator.smooth_editor_trail",
        "creator.toolbox_button_bypass", "creator.verify_hack", "interface.hide_attempt",
        "interface.hide_endscreen_cheats", "interface.hide_endscreen_extras",
        "interface.hide_menu_snow", "interface.hide_pause_button", "interface.hide_pause_iconic",
        "interface.hide_practice_buttons", "interface.hide_robsvault", "level.0_practice_complete",
        "level.all_modes_platformer", "level.allow_pause_buffering", "level.auto_clicker",
        "level.auto_kill", "level.auto_pickup_coins", "level.auto_song_download", "level.cbf",
        "level.checkpoint_limit_bypass", "level.collect_coins_practice", "level.confirm_exit",
        "level.confirm_full_reset", "level.confirm_normal", "level.confirm_practice",
        "level.confirm_reset", "level.confirm_restart", "level.force_ice", "level.force_platformer",
        "level.frame_stepper", "level.hitbox_multiplier", "level.instant_complete", "level.jump_hack",
        "level.no_collision", "level.noclip", "level.noclip_limits", "level.pause_during_complete",
        "level.practice_music", "level.random_seed", "level.replay_last_checkpoint",
        "level.respawn_time", "level.shipcopter", "level.show_hitboxes",
        "level.show_hitboxes_on_death", "level.show_hitboxes_trail", "level.show_layout",
        "level.show_trajectory", "level.show_triggers", "level.smart_startpos",
        "level.startpos_switcher", "level.zero_practice_complete", "status.attempts",
        "status.best_run", "status.clock", "status.dead", "status.frame", "status.jumps",
        "status.level_time", "status.message", "status.position", "status.replay_state",
        "status.session_time", "status.testmode", "status.velocity", "universal.allow_low_volume",
        "universal.compact_lists", "universal.custom_bg", "universal.fast_chests",
        "universal.lock_cursor", "universal.main_menu_play", "universal.no_music_fade_out",
        "universal.no_transition", "universal.pitch_shifter", "universal.thread_priority",
        "universal.transition_customiser", "universal.transparent_lists"
    }) {
        m_bools[key] = false;
    }

    // Snapshot of everything above. The UI's "Reset to Default" restores these
    // values, so the defaults exist in exactly one place (this function).
    m_defaultBools = m_bools;
    m_defaultInts = m_ints;
    m_defaultFloats = m_floats;
    m_defaultStrings = m_strings;
    m_defaultColors = m_colors;
}

bool Config::hasDefault(std::string_view key) const {
    std::string k(key);
    return m_defaultBools.contains(k) || m_defaultInts.contains(k) ||
           m_defaultFloats.contains(k) || m_defaultStrings.contains(k) ||
           m_defaultColors.contains(k);
}

bool Config::resetKeyToDefault(std::string_view key) {
    std::string k(key);
    bool any = false;
    if (auto it = m_defaultBools.find(k); it != m_defaultBools.end()) {
        m_bools[k] = it->second;
        any = true;
    }
    if (auto it = m_defaultInts.find(k); it != m_defaultInts.end()) {
        m_ints[k] = it->second;
        any = true;
    }
    if (auto it = m_defaultFloats.find(k); it != m_defaultFloats.end()) {
        m_floats[k] = it->second;
        any = true;
    }
    if (auto it = m_defaultStrings.find(k); it != m_defaultStrings.end()) {
        m_strings[k] = it->second;
        any = true;
    }
    if (auto it = m_defaultColors.find(k); it != m_defaultColors.end()) {
        m_colors[k] = it->second;
        any = true;
    }
    if (any) {
        m_dirty = true;
        syncFastCache();
    }
    return any;
}

std::size_t Config::resetAllToDefaults() {
    std::size_t count = m_bools.size() + m_ints.size() + m_floats.size() +
                        m_strings.size() + m_colors.size();
    m_bools = m_defaultBools;
    m_ints = m_defaultInts;
    m_floats = m_defaultFloats;
    m_strings = m_defaultStrings;
    m_colors = m_defaultColors;
    m_dirty = true;
    m_trippedAttempt = false;
    syncFastCache();
    return count;
}

void Config::syncFastCache() {
    auto& f = m_fast;
    f.speedhackEnabled = getBool("speedhack.enabled", false);
    f.speedhackAudio = getBool("speedhack.audio", true);
    f.speedhackClassic = getBool("speedhack.classic", false);
    f.speedhackGameplayOnly = getBool("speedhack.gameplay_only", true);
    f.speedhackSpeed = std::clamp(getFloat("speedhack.speed", 0.4f), 0.01f, 100.0f);
    f.lockDelta = getBool("display.lock_delta", false);
    f.realTime = getBool("display.real_time", false);
    f.unlockFps = getBool("display.unlock_fps", true);
    f.targetFps = std::clamp(getInt("display.fps", 120), 10, 3600);
    f.physicsTpsEnabled = getBool("display.physics_tps", false);
    // The shell's exact-value editor accepts any tick rate in this range; the
    // practical slider covers the common band, but typing 5 000 or 10 000 works.
    f.physicsTps = std::clamp(getInt("display.tps", 240), 60, 100000);
    f.vsync = getBool("display.vsync", false);

    f.noclip = getBool("level.noclip", false);
    f.noclipP1 = getBool("level.noclip.p1", true);
    f.noclipP2 = getBool("level.noclip.p2", true);
    f.noclipCompleteOn0Deaths = getBool("level.noclip.complete_on_0_deaths", true);
    f.noclipTint = getBool("level.noclip.tint", true);
    f.noclipTintColor = getColor("level.noclip.tint_color", {1.0f, 0.0f, 0.0f, 1.0f});

    f.hitboxMultiplier = getBool("level.hitbox_multiplier", false);
    f.hitboxMultHazards = getBool("level.hitbox_mult.hazards", true);
    f.hitboxMultHazardsVal = getFloat("level.hitbox_mult.hazards_val", 0.5f);
    f.hitboxMultSaws = getBool("level.hitbox_mult.saws", true);
    f.hitboxMultSawsVal = getFloat("level.hitbox_mult.saws_val", 0.5f);
    f.hitboxMultSolids = getBool("level.hitbox_mult.solids", false);
    f.hitboxMultSolidsVal = getFloat("level.hitbox_mult.solids_val", 1.0f);

    f.showHitboxes = getBool("level.show_hitboxes", false);
    f.showHitboxesOnDeath = getBool("level.show_hitboxes_on_death", false);
    f.showHitboxesOnDeathNoclip = getBool("level.show_hitboxes_on_death.noclip", true);
    f.showHitboxesOnDeathTrail = getBool("level.show_hitboxes_on_death.trail", false);
    f.showHitboxesTrail = getBool("level.show_hitboxes_trail", false);
    f.showHitboxesTrailAlwaysEditor = getBool("level.show_hitboxes_trail.always_in_editor", true);
    f.showHitboxesTrailRequireHB = getBool("level.show_hitboxes_trail.require_hitboxes", true);
    f.showHitboxesTrailUncappedEditor = getBool("level.show_hitboxes_trail.uncapped_editor", false);
    f.showHitboxesTrailHighlightHalf = getBool("level.show_hitboxes_trail.highlight_halfticks", false);
    f.showHitboxesTrailOpacity = getFloat("level.show_hitboxes_trail.opacity", 75.0f);
    f.showHitboxesTrailMaxDraw = getInt("level.show_hitboxes_trail.max_draw", 240);
    f.showHitboxesFill = getBool("level.show_hitboxes.fill", false);
    f.showHitboxesOpacity = getFloat("level.show_hitboxes.opacity", 100.0f);
    f.showHitboxesStroke = getFloat("level.show_hitboxes.stroke", 0.75f);
    f.showHitboxesPlayer = getBool("level.show_hitboxes.player", true);
    f.showHitboxesPlayerRot = getBool("level.show_hitboxes.player_rot", true);
    f.showHitboxesPlayerCol = getBool("level.show_hitboxes.player_col", true);
    f.showHitboxesAxisAligned = getBool("level.show_hitboxes.axis_aligned", false);
    f.showHitboxesHideUsed = getBool("level.show_hitboxes.hide_used", false);
    f.showHitboxesActiveOnly = getBool("level.show_hitboxes.active_only", false);
    f.showHitboxesSelectedOnly = getBool("level.show_hitboxes.selected_only", false);
    f.showHitboxesSolids = getBool("level.show_hitboxes.solids", true);
    f.showHitboxesHazards = getBool("level.show_hitboxes.hazards", true);
    f.showHitboxesPassable = getBool("level.show_hitboxes.passable", true);
    f.showHitboxesSpecials = getBool("level.show_hitboxes.specials", true);
    f.showHitboxesSolidsColor = getColor("level.show_hitboxes.solids_color", {0.0f, 0.25f, 1.0f, 1.0f});
    f.showHitboxesHazardsColor = getColor("level.show_hitboxes.hazards_color", {1.0f, 0.0f, 0.0f, 1.0f});
    f.showHitboxesPassableColor = getColor("level.show_hitboxes.passable_color", {0.0f, 1.0f, 1.0f, 1.0f});
    f.showHitboxesSpecialsColor = getColor("level.show_hitboxes.specials_color", {0.0f, 1.0f, 0.0f, 1.0f});

    f.showLayout = getBool("level.show_layout", false);
    f.showTrajectory = getBool("level.show_trajectory", false);
    f.showTrajectoryIterations = std::clamp(getInt("level.show_trajectory.iterations", 240), 10, 1200);
    f.showTrajectoryThickness = std::clamp(getFloat("level.show_trajectory.thickness", 1.5f), 0.25f, 5.0f);
    f.showTrajectoryP1 = getBool("level.show_trajectory.p1", true);
    f.showTrajectoryP2 = getBool("level.show_trajectory.p2", true);
    f.showTrajectoryHitbox = getBool("level.show_trajectory.hitbox", true);
    f.showTrajectoryHoldColor = getColor("level.show_trajectory.hold_color", {0.0f, 1.0f, 0.25f, 1.0f});
    f.showTrajectoryReleaseColor = getColor("level.show_trajectory.release_color", {1.0f, 0.2f, 0.2f, 1.0f});
    f.showTriggers = getBool("level.show_triggers", false);
    f.jumpHack = getBool("level.jump_hack", false);
    f.frameStepper = getBool("level.frame_stepper", false);
    f.autoClicker = getBool("level.auto_clicker", false);
    f.stopTriggersOnDeath = getBool("cosmetic.stop_triggers_on_death", false);
    f.allModesPlatformer = getBool("level.all_modes_platformer", false);
    f.forcePlatformer = getBool("level.force_platformer", false);
    f.forceIce = getBool("level.force_ice", false);
    f.forceIceDisable = getBool("level.force_ice.disable", false);
    f.collectCoinsPractice = getBool("level.collect_coins_practice", false);
    f.replayState = getInt("replay.state", 0);
    f.replayBlockInputs = getBool("replay.block_inputs", true);
    f.inputBuffer = getBool("level.input_buffer", false);
    f.inputBufferWindowTier = std::clamp(getInt("level.input_buffer.window_tier", 2), 0, 4);
    f.inputBufferWindow = std::clamp(getInt("level.input_buffer.window", 8), 2, 32);
    f.inputBufferGround = std::clamp(getInt("level.input_buffer.ground", 1), 0, 1);
    f.inputBufferFlight = std::clamp(getInt("level.input_buffer.flight", 1), 0, 2);

    f.noParticles = getBool("cosmetic.no_particles", false);
    f.noParticlesClassic = getBool("cosmetic.no_particles_classic", false);
    f.noGlow = getBool("cosmetic.no_glow", false);
    f.noShaders = getBool("cosmetic.no_shaders", false);
    f.noPulse = getBool("cosmetic.no_pulse", false);
    f.noWaveTrail = getBool("cosmetic.no_wave_trail", false);
    f.noWavePulse = getBool("cosmetic.no_wave_pulse", false);
    f.wavePulseSize = getBool("cosmetic.wave_pulse_size", false);
    f.wavePulseMult = std::clamp(getFloat("cosmetic.wave_pulse_size.mult", 2.1f), 0.0f, 10.0f);
    f.solidWaveTrail = getBool("cosmetic.solid_wave_trail", false);
    f.noTrail = getBool("cosmetic.no_trail", false);
    f.trailAlwaysOn = getBool("cosmetic.trail_always_on", false);
    f.noTrailBehindWave = getBool("cosmetic.no_trail_behind_wave", false);
    f.hidePlayer = getBool("cosmetic.hide_player", false);
    f.noDashFire = getBool("cosmetic.no_dash_fire", false);
    f.noRobotFire = getBool("cosmetic.no_robot_fire", false);
    f.noSwingFire = getBool("cosmetic.no_swing_fire", false);
    f.accuratePercentage = getBool("cosmetic.accurate_percentage", false);
    f.accuratePercentageBetter = getBool("cosmetic.accurate_percentage.better_calc", true);
    f.accuratePercentageDecimals = std::clamp(getInt("cosmetic.accurate_percentage.decimals", 2), 0, 8);
    f.smoothEditorTrail = getBool("creator.smooth_editor_trail", false);
}

void Config::load() {
    auto path = std::filesystem::path(Mod::get()->getSaveDir().native()) / "axis_config.json";
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return;

    std::ifstream ifs(path);
    if (!ifs.is_open()) return;

    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    auto parsed = matjson::parse(content);
    if (!parsed.isOk()) return;

    auto root = parsed.unwrap();
    if (root.contains("bools") && root["bools"].isObject()) {
        for (auto& [k, v] : root["bools"]) {
            if (v.isBool()) m_bools[k] = v.asBool().unwrapOr(false);
        }
    }
    if (root.contains("ints") && root["ints"].isObject()) {
        for (auto& [k, v] : root["ints"]) {
            if (v.isNumber()) m_ints[k] = static_cast<int>(v.asInt().unwrapOr(0));
        }
    }
    if (root.contains("floats") && root["floats"].isObject()) {
        for (auto& [k, v] : root["floats"]) {
            if (v.isNumber()) m_floats[k] = static_cast<float>(v.asDouble().unwrapOr(0.0));
        }
    }
    if (root.contains("strings") && root["strings"].isObject()) {
        for (auto& [k, v] : root["strings"]) {
            if (v.isString()) m_strings[k] = v.asString().unwrapOr("");
        }
    }
    if (root.contains("colors") && root["colors"].isObject()) {
        for (auto& [k, v] : root["colors"]) {
            if (v.isArray()) {
                auto arr = v.asArray().unwrap();
                if (arr.size() >= 4) {
                    m_colors[k] = {
                        static_cast<float>(arr[0].asDouble().unwrapOr(1.0)),
                        static_cast<float>(arr[1].asDouble().unwrapOr(1.0)),
                        static_cast<float>(arr[2].asDouble().unwrapOr(1.0)),
                        static_cast<float>(arr[3].asDouble().unwrapOr(1.0))
                    };
                }
            }
        }
    }

    // Never keep replay playback or transient search query across restarts
    m_ints["replay.state"] = 0;
    m_strings["home.search"] = "";

    // Migrate old configs cleanly
    int ver = getInt("config.version", 1);
    if (ver < 2) {
        m_ints["home.theme"] = 0;
        m_colors["home.theme.accent"] = {0.796f, 0.651f, 0.969f, 1.0f};
        m_colors["home.theme.title_accent"] = {0.796f, 0.651f, 0.969f, 1.0f};
        m_colors["home.theme.background"] = {0.118f, 0.118f, 0.180f, 1.0f};
        m_floats["home.scale"] = 1.0f;
        m_floats["speedhack.speed"] = 0.4f;
        m_ints["display.fps"] = 120;
        m_ints["display.tps"] = 240;
    }
    if (ver < 3) {
        m_ints["config.version"] = 3;
        // Old v2 configs stored raw ImGuiKey (>= 512) in keybind ints; clear invalid values
        static const char* kKeybindKeys[] = {
            "home.shortcut.alt", "home.shortcut.iconic", "keybinds.chosen_key",
            "utility.p1_click", "utility.p2_click", "utility.p1_left", "utility.p1_right",
            "utility.p2_left", "utility.p2_right", "level.auto_deafen.shortcut",
            "level.frame_stepper.step_key", "level.frame_stepper.back_key", "level.frame_stepper.pause_key",
            "level.startpos_switcher.left_key", "level.startpos_switcher.right_key"
        };
        for (const char* k : kKeybindKeys) {
            auto it = m_ints.find(k);
            if (it != m_ints.end() && it->second >= 512) {
                it->second = 0;
            }
        }
        if (m_ints["level.startpos_switcher.left_key"] == 0) {
            m_ints["level.startpos_switcher.left_key"] = static_cast<int>(cocos2d::KEY_Q);
        }
        if (m_ints["level.startpos_switcher.right_key"] == 0) {
            m_ints["level.startpos_switcher.right_key"] = static_cast<int>(cocos2d::KEY_E);
        }
        if (m_ints["level.frame_stepper.step_key"] == 0) {
            m_ints["level.frame_stepper.step_key"] = static_cast<int>(cocos2d::KEY_C);
        }
        // Fix old status.font=0 which used to mean Chat Font
        if (getInt("status.font", 0) == 0) {
            m_ints["status.font"] = 1;
        }
        m_ints["home.anim_speed"] = 250;
        save();
    }
    if (ver < 4) {
        m_ints["config.version"] = 4;
        m_ints["status.font"] = 0;
        m_floats["status.scale"] = 1.0f;
        m_floats["status.opacity"] = 1.0f;
        m_bools["status.cheat_indicator"] = true;
        m_bools["status.cps.max"] = false;
        m_bools["status.cps.total"] = false;
        m_bools["status.percentage"] = false;
        m_bools["status.noclip_deaths.noclip_only"] = true;
        m_bools["status.noclip_accuracy"] = true;
        m_bools["status.noclip_accuracy.noclip_only"] = true;
        m_bools["status.noclip_accuracy.prefix"] = false;
        m_bools.erase("level.noclip.safe_mode");
        save();
    }
    if (ver < 5) {
        m_ints["config.version"] = 5;
        m_bools["home.floating_button.show_in_level"] = false;
        save();
    }
    if (ver < 6) {
        m_ints["config.version"] = 6;
        m_bools["replay.block_inputs"] = true;
        m_bools["replay.auto_save"] = true;
        for (auto it = m_bools.begin(); it != m_bools.end(); ) {
            if (it->first.starts_with("status.") && it->first.ends_with(".custom_pos")) {
                it = m_bools.erase(it);
            } else {
                ++it;
            }
        }
        save();
    }
    if (ver < 7) {
        m_ints["config.version"] = 7;
        m_ints["home.floating_button.shape"] = 0;
        m_floats["home.floating_button.opacity"] = 1.0f;
        m_bools["level.show_hitboxes_on_death.trail"] = false;
        save();
    }
    if (ver < 8) {
        m_ints["config.version"] = 8;
        m_bools["level.startpos_switcher.disable_practice"] = true;
        save();
    }
    if (ver < 9) {
        m_ints["config.version"] = 9;
        m_bools["level.show_hitboxes_trail.always_in_editor"] = true;
        save();
    }
    if (ver < 10) {
        m_ints["config.version"] = 10;
        m_bools["level.noclip.complete_on_0_deaths"] = true;
        m_bools["level.show_trajectory.p1"] = true;
        m_bools["level.show_trajectory.p2"] = true;
        m_bools["level.show_trajectory.hitbox"] = true;
        save();
    }
    if (ver < 11) {
        m_ints["config.version"] = 11;
        save();
    }
    if (ver < 12) {
        m_ints["config.version"] = 12;
        m_bools["speedhack.gameplay_only"] = true;
        save();
    }
    if (ver < 13) {
        m_ints["config.version"] = 13;
        int t = getInt("home.theme", 0);
        auto ac = getColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f});
        bool wasLegacyMauve = (t == 0 && std::abs(ac[0] - 0.796f) < 0.03f && std::abs(ac[1] - 0.651f) < 0.03f && std::abs(ac[2] - 0.969f) < 0.03f);
        if (wasLegacyMauve) {
            m_ints["home.theme"] = 0;
            m_colors["home.theme.accent"] = {0.0f, 0.898f, 1.0f, 1.0f};
            m_colors["home.theme.title_accent"] = {0.0f, 0.898f, 1.0f, 1.0f};
            m_colors["home.theme.background"] = {0.039f, 0.039f, 0.047f, 1.0f};
        } else {
            m_ints["home.theme"] = std::clamp(t + 1, 1, 6);
        }
        save();
    }
    if (ver < 14) {
        m_ints["config.version"] = 14;
        // Match Eclipse's hitbox look for configs saved before this change: no extra
        // rotated player box and a thinner outline.
        m_bools["level.show_hitboxes.player_rot"] = false;
        if (std::abs(getFloat("level.show_hitboxes.stroke", 1.5f) - 1.5f) < 0.001f) {
            m_floats["level.show_hitboxes.stroke"] = 0.75f;
        }
        save();
    }
    if (ver < 15) {
        m_ints["config.version"] = 15;
        // HUD labels now default to full size and full opacity. Only a value that
        // still sits exactly on the old default is rewritten, so a scale or an
        // opacity the user picked on purpose survives the update.
        if (std::abs(getFloat("status.scale", 1.0f) - 0.85f) < 0.001f) {
            m_floats["status.scale"] = 1.0f;
        }
        if (std::abs(getFloat("status.opacity", 1.0f) - 0.65f) < 0.001f) {
            m_floats["status.opacity"] = 1.0f;
        }
        save();
    }

    // The desktop ruleset selector is a "coming soon" placeholder, so Axis is the only
    // ruleset the UI can put you on. A config saved by an older build (or restored from
    // a backup) can still hold Demon List / Leaderboards / None, and "None" makes
    // isKeyFlaggedByRuleset() report nothing at all: Safe Mode would look enabled while
    // flagging zero hacks, silently. Pin everyone back to Axis on every load; the value
    // is not rewritten to disk, so a future working selector can take over again.
    if (getInt("cheat_safety.ruleset", 0) != static_cast<int>(Ruleset::Axis)) {
        m_ints["cheat_safety.ruleset"] = static_cast<int>(Ruleset::Axis);
        m_dirty = true; // let the next regular flush persist it
    }

    syncFastCache();
}

void Config::markDirty() {
    syncFastCache();
    m_dirty = true;
    m_lastDirtyTime = steadyNow();
}

void Config::flushSave(bool force) {
    if (!m_dirty) return;
    if (!force && (steadyNow() - m_lastDirtyTime) < 0.35) return;
    save();
}

void Config::save() {
    syncFastCache();
    m_dirty = false;

    matjson::Value root = matjson::Value::object();
    matjson::Value boolsObj = matjson::Value::object();
    for (auto const& [k, v] : m_bools) boolsObj[k] = v;
    root["bools"] = std::move(boolsObj);

    matjson::Value intsObj = matjson::Value::object();
    for (auto const& [k, v] : m_ints) intsObj[k] = v;
    root["ints"] = std::move(intsObj);

    matjson::Value floatsObj = matjson::Value::object();
    for (auto const& [k, v] : m_floats) floatsObj[k] = static_cast<double>(v);
    root["floats"] = std::move(floatsObj);

    matjson::Value stringsObj = matjson::Value::object();
    for (auto const& [k, v] : m_strings) stringsObj[k] = v;
    root["strings"] = std::move(stringsObj);

    matjson::Value colorsObj = matjson::Value::object();
    for (auto const& [k, v] : m_colors) {
        std::vector<matjson::Value> arr = {
            static_cast<double>(v[0]),
            static_cast<double>(v[1]),
            static_cast<double>(v[2]),
            static_cast<double>(v[3])
        };
        colorsObj[k] = std::move(arr);
    }
    root["colors"] = std::move(colorsObj);

    auto saveDir = std::filesystem::path(Mod::get()->getSaveDir().native());
    std::error_code ec;
    std::filesystem::create_directories(saveDir, ec);
    auto path = saveDir / "axis_config.json";
    auto tmpPath = saveDir / "axis_config.json.tmp";

    std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
    if (ofs.is_open()) {
        std::string dumped = root.dump(2);
        ofs.write(dumped.data(), static_cast<std::streamsize>(dumped.size()));
        ofs.flush();
        ofs.close();

        // A failed or short write must never be published over a good config:
        // drop the temporary file and keep the previous settings on disk.
        if (!ofs.good()) {
            ec.clear();
            std::filesystem::remove(tmpPath, ec);
            return;
        }

        std::filesystem::rename(tmpPath, path, ec);
        if (ec) {
            // Fallback for Android filesystems where cross-rename can fail
            ec.clear();
            std::filesystem::copy_file(tmpPath, path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmpPath, ec);
        }
    }
}

bool Config::getBool(std::string_view key, bool defaultVal) const {
    auto it = m_bools.find(key);
    return it != m_bools.end() ? it->second : defaultVal;
}

bool Config::hasBool(std::string_view key) const {
    return m_bools.find(key) != m_bools.end();
}

void Config::setBool(const std::string& key, bool val) {
    auto it = m_bools.find(key);
    bool before = (it != m_bools.end()) ? it->second : false;
    m_bools[key] = val;
    // Journal only real flips of feature toggles: never the dashboard's own
    // transient state ("home.*") and never the undo that is being replayed.
    if (m_journaling && !m_undoing && before != val && key.rfind("home.", 0) != 0) {
        m_journal.push_back({ key, before, val });
        if (m_journal.size() > 24) {
            m_journal.erase(m_journal.begin());
        }
    }
    syncFastCache();
}

std::vector<std::string> Config::boolKeys() const {
    std::vector<std::string> keys;
    keys.reserve(m_bools.size());
    for (auto const& [key, _] : m_bools) {
        keys.push_back(key);
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

bool Config::undoLastChange() {
    if (m_journal.empty()) return false;
    return revertChange(m_journal.size() - 1);
}

bool Config::revertChange(size_t index) {
    if (index >= m_journal.size()) return false;
    ChangeRecord rec = m_journal[index];
    m_journal.erase(m_journal.begin() + static_cast<std::vector<ChangeRecord>::difference_type>(index));
    // A stale entry means the key moved on afterwards; the newer entry owns it.
    if (getBool(rec.key, rec.after) != rec.after) return true;
    m_undoing = true;
    setBool(rec.key, rec.before);
    m_undoing = false;
    markDirty();
    return true;
}

bool& Config::refBool(const std::string& key, bool defaultVal) {
    auto [it, inserted] = m_bools.try_emplace(key, defaultVal);
    return it->second;
}

int Config::getInt(std::string_view key, int defaultVal) const {
    auto it = m_ints.find(key);
    return it != m_ints.end() ? it->second : defaultVal;
}

void Config::setInt(const std::string& key, int val) {
    m_ints[key] = val;
    syncFastCache();
}

int& Config::refInt(const std::string& key, int defaultVal) {
    auto [it, inserted] = m_ints.try_emplace(key, defaultVal);
    return it->second;
}

float Config::getFloat(std::string_view key, float defaultVal) const {
    auto it = m_floats.find(key);
    return it != m_floats.end() ? it->second : defaultVal;
}

void Config::setFloat(const std::string& key, float val) {
    m_floats[key] = val;
    syncFastCache();
}

float& Config::refFloat(const std::string& key, float defaultVal) {
    auto [it, inserted] = m_floats.try_emplace(key, defaultVal);
    return it->second;
}

std::string Config::getString(std::string_view key, const std::string& defaultVal) const {
    auto it = m_strings.find(key);
    return it != m_strings.end() ? it->second : defaultVal;
}

void Config::setString(const std::string& key, const std::string& val) {
    m_strings[key] = val;
}

std::string& Config::refString(const std::string& key, const std::string& defaultVal) {
    auto [it, inserted] = m_strings.try_emplace(key, defaultVal);
    return it->second;
}

std::array<float, 4> Config::getColor(std::string_view key, std::array<float, 4> defaultVal) const {
    auto it = m_colors.find(key);
    return it != m_colors.end() ? it->second : defaultVal;
}

void Config::setColor(const std::string& key, std::array<float, 4> val) {
    m_colors[key] = val;
    syncFastCache();
}

std::array<float, 4>& Config::refColor(const std::string& key, std::array<float, 4> defaultVal) {
    auto [it, inserted] = m_colors.try_emplace(key, defaultVal);
    return it->second;
}

void Config::registerCheatKey(const std::string& key, const std::string& displayName, bool demonListOnly) {
    m_cheatKeys[key] = CheatEntry{displayName, demonListOnly};
}

bool Config::isRegisteredCheatKey(std::string_view key) const {
    return m_cheatKeys.find(std::string(key)) != m_cheatKeys.end();
}

bool Config::isKeyFlaggedByRuleset(std::string_view key) const {
    auto ruleset = static_cast<Ruleset>(std::clamp(getInt("cheat_safety.ruleset", 0), 0, 3));
    if (ruleset == Ruleset::None) return false;

    auto it = m_cheatKeys.find(key);
    if (it == m_cheatKeys.end()) return false;

    if (ruleset == Ruleset::Leaderboards && it->second.demonListOnly) {
        return false;
    }

    if (key == "level.noclip") {
        // Noclip is a cheat whenever it is on. The old "completed with 0 noclip
        // deaths" exception removed it from the Active Modules sheet, the rail badge
        // and the cheat indicator, so the mod could run Noclip while every surface
        // said the session was clean (and the user could not find it to turn it off).
        // The 0-deaths completion option still governs that completion; it no longer
        // reclassifies the hack.
        return m_fast.noclip;
    }
    if (key == "speedhack.enabled") {
        return m_fast.speedhackEnabled && std::abs(m_fast.speedhackSpeed - 1.0f) > 0.001f;
    }
    if (key == "display.physics_tps") {
        return m_fast.physicsTpsEnabled && m_fast.physicsTps != 240;
    }
    return getBool(key, false);
}

bool Config::isFlaggedCheatActive() const {
    auto ruleset = static_cast<Ruleset>(std::clamp(getInt("cheat_safety.ruleset", 0), 0, 3));
    if (ruleset == Ruleset::None) return false;

    for (auto const& [key, entry] : m_cheatKeys) {
        if (isKeyFlaggedByRuleset(key)) {
            return true;
        }
    }
    if (m_fast.replayState == 2) return true; // Playing macro
    return false;
}

bool Config::isSafeModeActive() const {
    if (getBool("cheat_safety.safe_mode", false)) return true;
    if (getBool("cheat_safety.auto_safe_mode", false) && (isFlaggedCheatActive() || m_trippedAttempt)) {
        return true;
    }
    return false;
}

void Config::markAttemptCheated() {
    if (isFlaggedCheatActive()) {
        m_trippedAttempt = true;
    }
}

void Config::resetAttemptCheated() {
    m_trippedAttempt = isFlaggedCheatActive();
}

void Config::disableAllFlaggedCheats() {
    for (auto const& [key, entry] : m_cheatKeys) {
        // Not every registered cheat is a boolean: Respawn Time is a float, Hitbox
        // Multiplier and Physics TPS are numbers. Writing a bool for those left a
        // second, wrong-typed entry behind, so the key then answered hasBool() and the
        // favourites row tried to switch a value that is not a switch.
        if (!m_bools.contains(key)) continue;
        m_bools[key] = false;
    }
    if (getInt("replay.state", 0) == 2) {
        m_ints["replay.state"] = 0;
    }
    m_trippedAttempt = false;
    save();
}

std::vector<std::pair<std::string, std::string>> Config::getActiveCheatKeys() const {
    std::vector<std::pair<std::string, std::string>> res;
    for (auto const& [key, entry] : m_cheatKeys) {
        if (isKeyFlaggedByRuleset(key)) {
            res.emplace_back(key, entry.displayName);
        }
    }
    std::sort(res.begin(), res.end(),
        [](auto const& a, auto const& b) { return a.second < b.second; });
    return res;
}

std::vector<std::string> Config::getActiveCheatNames() const {
    std::vector<std::string> res;
    for (auto const& [key, entry] : m_cheatKeys) {
        if (isKeyFlaggedByRuleset(key)) {
            res.push_back(entry.displayName);
        }
    }
    if (m_fast.replayState == 2) {
        res.push_back("Replay Play");
    }
    std::sort(res.begin(), res.end());
    return res;
}

std::vector<Config::FavoriteEntry> const& Config::getFavorites() const {
    auto it = m_strings.find("home.favorites");
    std::string const& src = (it != m_strings.end()) ? it->second : std::string();
    if (src == m_favCacheSrc) return m_favCache;

    m_favCacheSrc = src;
    m_favCache.clear();
    size_t start = 0;
    while (start < src.size()) {
        size_t end = src.find(';', start);
        if (end == std::string::npos) end = src.size();
        std::string item = src.substr(start, end - start);
        if (!item.empty()) {
            size_t bar = item.find('|');
            FavoriteEntry e;
            e.key = item.substr(0, bar);
            e.label = (bar == std::string::npos) ? e.key : item.substr(bar + 1);
            if (!e.key.empty()) m_favCache.push_back(std::move(e));
        }
        start = end + 1;
    }
    return m_favCache;
}

bool Config::isFavorite(std::string_view key) const {
    for (auto const& e : getFavorites()) {
        if (e.key == key) return true;
    }
    return false;
}

void Config::toggleFavorite(const std::string& key, const std::string& label) {
    if (key.empty()) return;
    auto list = getFavorites(); // copy
    auto found = std::find_if(list.begin(), list.end(), [&](FavoriteEntry const& e) { return e.key == key; });
    if (found != list.end()) {
        list.erase(found);
    } else {
        std::string clean = label;
        clean.erase(std::remove_if(clean.begin(), clean.end(), [](char c) { return c == ';' || c == '|'; }), clean.end());
        list.push_back({key, clean.empty() ? key : clean});
    }
    std::string out;
    for (auto const& e : list) {
        if (!out.empty()) out += ';';
        out += e.key + "|" + e.label;
    }
    m_strings["home.favorites"] = out;
    markDirty();
}

} // namespace axis::core
