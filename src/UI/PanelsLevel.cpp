#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"
#include "../Core/Localisation.hpp"
#include "../Hacks/Hacks.hpp"

#include <Geode/Geode.hpp>
#include <imgui-cocos.hpp>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;
using axis::core::Localisation;

namespace axis::ui {

// 5. Level
void Menu::drawLevelWindow() {
    Theme::toggle("0% Practice Complete", "level.0_practice_complete", "LEVEL/HACK_0_PRACTICE_COMPLETE");
    Theme::toggle("Allow Pause Buffering", "level.allow_pause_buffering", "LEVEL/HACK_ALLOW_PAUSE_BUFFERING");
    Theme::toggle("All Modes Platformer", "level.all_modes_platformer", "LEVEL/HACK_ALL_MODES_PLATFORMER");
    Theme::toggleWithPopup("Auto Clicker", "level.auto_clicker", "LEVEL/AUTO_CLICKER/HACK_AUTO_CLICKER", [] {
        Theme::spinnerInt("##ac_hold", "Hold", " frames", "level.auto_clicker.hold", 1, 1, 1000);
        Theme::spinnerInt("##ac_rel", "Release", " frames", "level.auto_clicker.release", 1, 1, 1000);
        Theme::spinnerInt("##ac_off", "Offset", " frames", "level.auto_clicker.offset", 1, 0, 1000);
        static const char* acModes[] = {"Both Players", "Player 1", "Player 2"};
        int& m = Config::get().refInt("level.auto_clicker.mode", 0);
        for (int i = 0; i < 3; ++i) {
            if (ImGui::RadioButton(acModes[i], m == i)) { m = i; Config::get().markDirty(); }
        }
    });
    Theme::toggleWithPopup("Auto Kill", "level.auto_kill", "LEVEL/AUTO_KILL/HACK_AUTO_KILL", [] {
        Theme::spinnerFloat("##ak_cl", "Classic", "%", "level.auto_kill.classic_pct", 1.0f, 0.0f, 100.0f, "%.1f");
        Theme::spinnerFloat("##ak_pl", "Platformer", "s", "level.auto_kill.plat_time", 1.0f, 0.1f, 3600.0f, "%.1f");
    });
    Theme::toggle("Auto Pickup Coins", "level.auto_pickup_coins", "LEVEL/AUTO_PICKUP_COINS/HACK_AUTO_PICKUP_COINS");
    Theme::toggle("Auto Song Download", "level.auto_song_download", "LEVEL/HACK_AUTO_SONG_DOWNLOAD");
    if (Theme::toggleWithPopup("Click Between Frames", "level.cbf", "LEVEL/CBF/HACK_CBF", [] {
        if (Theme::toggle("Click on Steps", "level.cbf.click_on_steps", "LEVEL/CBF/DROPDOWN/CLICK_ON_STEPS")) {
            hacks::syncCBFSettings();
        }
    })) {
        hacks::syncCBFSettings();
    }
    Theme::toggle("Checkpoint Limit Bypass", "level.checkpoint_limit_bypass", "LEVEL/HACK_CHECKPOINT_LIMIT_BYPASS");
    Theme::toggle("Collect Coins In Practice", "level.collect_coins_practice", "LEVEL/HACK_COLLECT_COINS_IN_PRACTICE");
    Theme::toggle("Confirm Exit", "level.confirm_exit", "LEVEL/HACK_CONFIRM_EXIT");
    Theme::toggle("Confirm Full Reset", "level.confirm_full_reset", "LEVEL/HACK_CONFIRM_FULL_RESET");
    Theme::toggle("Confirm Normal", "level.confirm_normal", "LEVEL/HACK_CONFIRM_NORMAL");
    Theme::toggle("Confirm Practice", "level.confirm_practice", "LEVEL/HACK_CONFIRM_PRACTICE");
    Theme::toggle("Confirm Reset", "level.confirm_reset", "LEVEL/HACK_CONFIRM_RESET");
    Theme::toggleWithPopup("Force Ice", "level.force_ice", "LEVEL/FORCE_ICE/HACK_FORCE_ICE", [] {
        Theme::toggle("Disable Ice", "level.force_ice.disable");
    });
    Theme::toggle("Force Platformer", "level.force_platformer", "LEVEL/HACK_FORCE_PLATFORMER");
    Theme::toggleWithPopup("Frame Stepper", "level.frame_stepper", "LEVEL/FRAME_STEPPER/HACK_FRAME_STEPPER", [] {
        Theme::keybindBox("Step", "level.frame_stepper.step_key");
        Theme::keybindBox("Pause", "level.frame_stepper.pause_key");
    });
    Theme::toggleWithPopup("Hitbox Multiplier", "level.hitbox_multiplier", "LEVEL/HITBOX_MULTIPLIER/HACK_HITBOX_MULTIPLIER", [] {
        Theme::spinnerToggleFloat("Multiplier", "x", "level.hitbox_mult.hazards_val", 0.05f, 0.01f, 10.0f, "%.2f", "Hazards", "level.hitbox_mult.hazards");
        Theme::spinnerToggleFloat("Multiplier", "x", "level.hitbox_mult.saws_val", 0.05f, 0.01f, 10.0f, "%.2f", "Saws", "level.hitbox_mult.saws");
        Theme::spinnerToggleFloat("Multiplier", "x", "level.hitbox_mult.solids_val", 0.05f, 0.01f, 10.0f, "%.2f", "Solids", "level.hitbox_mult.solids");
    });
    Theme::toggle("Instant Complete", "level.instant_complete", "LEVEL/HACK_INSTANT_COMPLETE");
    Theme::toggle("Jump Hack", "level.jump_hack", "LEVEL/HACK_JUMP_HACK");
    Theme::toggleWithPopup("Noclip", "level.noclip", "LEVEL/NOCLIP/HACK_NOCLIP", [] {
        Theme::toggle("Player 1", "level.noclip.p1");
        Theme::toggle("Player 2", "level.noclip.p2");
        Theme::toggle("Complete on 0 Deaths", "level.noclip.complete_on_0_deaths");
        Theme::toggleWithColor("Tint", "level.noclip.tint", "level.noclip.tint_color");
        Theme::toggle("Passable Platformer", "level.noclip.passable_plat", "LEVEL/NOCLIP/DROPDOWN/PLATFORMER_WALLS");
    });
    Theme::toggleWithPopup("Noclip Limits", "level.noclip_limits", "LEVEL/NOCLIP_LIMITS/HACK_NOCLIP_LIMITS", [] {
        Theme::spinnerToggleFloat("", "%", "level.noclip_limits.acc_limit", 0.1f, 1.0f, 100.0f, "%.2f", "Accuracy Limit", "level.noclip_limits.acc_on");
        Theme::spinnerToggleInt("", " Deaths", "level.noclip_limits.deaths_limit", 1, 1, 1000, "Death Limit", "level.noclip_limits.deaths_on");
    });
    Theme::toggleWithPopup("No Collision", "level.no_collision", "LEVEL/NO_COLLISION/HACK_NO_COLLISION", [] {
        Theme::toggle("Hazards", "level.no_collision.hazards");
        Theme::toggle("Slopes", "level.no_collision.slopes");
        Theme::toggle("Solids", "level.no_collision.solids");
        Theme::toggle("Specials", "level.no_collision.specials");
    });
    Theme::toggle("Pause During Complete", "level.pause_during_complete", "LEVEL/HACK_PAUSE_DURING_COMPLETE");
    Theme::toggle("Practice Music", "level.practice_music", "LEVEL/HACK_PRACTICE_MUSIC");
#ifndef GEODE_IS_WINDOWS
    Theme::toggleWithPopup("Random Seed", "level.random_seed", "LEVEL/RANDOM_SEED/HACK_RANDOM_SEED", [] {
        Theme::spinnerInt("##rs_seed", "Seed", "", "level.random_seed.seed", 1, 0, 9999999);
        Theme::toggle("Lock Variance", "level.random_seed.lock_variance", "LEVEL/RANDOM_SEED/DROPDOWN/HACK_LOCK_VARIANCE");
    });
#endif
    Theme::toggle("Replay Last Checkpoint", "level.replay_last_checkpoint", "LEVEL/HACK_REPLAY_LAST_CHECKPOINT");
    Theme::toggleWithPopup("Respawn Time", "level.respawn_time", "LEVEL/RESPAWN_TIME/HACK_RESPAWN_TIME", [] {
        Theme::spinnerInt("##rt_ms", "Time", "ms", "level.respawn_time.ms", 25, 0, 5000);
        Theme::toggle("Ignore Speedhack", "level.respawn_time.ignore_speedhack");
    });
    Theme::toggle("Shipcopter", "level.shipcopter", "LEVEL/HACK_SHIPCOPTER");
    Theme::toggleWithPopup("Show Hitboxes", "level.show_hitboxes", "LEVEL/SHOW_HITBOXES/HACK_SHOW_HITBOXES", [] {
        Theme::toggle("Player", "level.show_hitboxes.player");
        Theme::toggle("Player Rotated", "level.show_hitboxes.player_rot");
        Theme::toggle("Player Collision Block", "level.show_hitboxes.player_col");
        Theme::toggleWithColor("Solids", "level.show_hitboxes.solids", "level.show_hitboxes.solids_color");
        Theme::toggleWithColor("Hazards", "level.show_hitboxes.hazards", "level.show_hitboxes.hazards_color");
        Theme::toggleWithColor("Passable", "level.show_hitboxes.passable", "level.show_hitboxes.passable_color");
        Theme::toggleWithColor("Specials", "level.show_hitboxes.specials", "level.show_hitboxes.specials_color");
        Theme::toggle("Fill Hitboxes", "level.show_hitboxes.fill");
        Theme::toggle("Axis-Aligned Only", "level.show_hitboxes.axis_aligned");
        Theme::toggle("Hide Used Objects", "level.show_hitboxes.hide_used");
        Theme::spinnerFloat("##sh_op", "Opacity", "%", "level.show_hitboxes.opacity", 1.0f, 0.0f, 100.0f, "%.0f");
        Theme::spinnerFloat("##sh_st", "Stroke Size", "", "level.show_hitboxes.stroke", 0.25f, 0.25f, 5.0f, "%.2f");
    });
    Theme::toggleWithPopup("Show Hitboxes on Death", "level.show_hitboxes_on_death", "LEVEL/SHOW_HITBOXES_ON_DEATH/HACK_SHOW_HITBOXES_ON_DEATH", [] {
        Theme::toggle("Show with Noclip", "level.show_hitboxes_on_death.noclip");
        Theme::toggle("Show Death Object", "level.show_hitboxes_on_death.death_obj");
        Theme::toggle("Allow Hitbox Trail", "level.show_hitboxes_on_death.trail");
    });
    Theme::toggleWithPopup("Show Hitboxes Trail", "level.show_hitboxes_trail", "LEVEL/SHOW_HITBOXES_TRAIL/HACK_SHOW_HITBOXES_TRAIL", [] {
        Theme::spinnerInt("##sht_len", "Draw Length", " frames", "level.show_hitboxes_trail.max_draw", 10, 10, 2400);
        Theme::spinnerFloat("##sht_op", "Trail Opacity", "%", "level.show_hitboxes_trail.opacity", 1.0f, 0.0f, 100.0f, "%.0f");
        Theme::toggle("Always Show in Editor", "level.show_hitboxes_trail.always_in_editor");
        Theme::toggle("Require Show Hitboxes", "level.show_hitboxes_trail.require_hitboxes");
        Theme::toggle("Uncapped Editor Length", "level.show_hitboxes_trail.uncapped_editor");
        Theme::toggle("Highlight Half-ticks", "level.show_hitboxes_trail.highlight_halfticks");
    });
    Theme::toggleWithPopup("Show Layout", "level.show_layout", "LEVEL/SHOW_LAYOUT/HACK_SHOW_LAYOUT", [] {
        Theme::toggleWithColor("Background", "level.show_layout.bg", "level.show_layout.bg_color");
        Theme::toggleWithColor("Ground", "level.show_layout.ground", "level.show_layout.ground_color");
        Theme::toggleWithColor("Middle Ground", "level.show_layout.mg", "level.show_layout.mg_color");
        Theme::toggleWithColor("Objects", "level.show_layout.obj", "level.show_layout.obj_color");
    });
    Theme::toggleWithPopup("Show Trajectory", "level.show_trajectory", "LEVEL/SHOW_TRAJECTORY/HACK_SHOW_TRAJECTORY", [] {
        Theme::spinnerInt("##st_iter", "Iterations", "", "level.show_trajectory.iterations", 10, 10, 1200);
        Theme::spinnerFloat("##st_th", "Thickness", "x", "level.show_trajectory.thickness", 0.1f, 0.5f, 5.0f, "%.1f");
        Theme::toggle("Player 1", "level.show_trajectory.p1");
        Theme::toggle("Player 2", "level.show_trajectory.p2");
        Theme::toggle("End Hitbox", "level.show_trajectory.hitbox");
        auto& holdCol = Config::get().refColor("level.show_trajectory.hold_color", {0.0f, 1.0f, 0.25f, 1.0f});
        if (ImGui::ColorEdit3("Hold Color", holdCol.data())) Config::get().markDirty();
        auto& relCol = Config::get().refColor("level.show_trajectory.release_color", {1.0f, 0.2f, 0.2f, 1.0f});
        if (ImGui::ColorEdit3("Release Color", relCol.data())) Config::get().markDirty();
    });
    Theme::toggle("Show Triggers", "level.show_triggers", "LEVEL/HACK_SHOW_TRIGGERS");
    Theme::toggleWithPopup("Smart StartPos", "level.smart_startpos", "LEVEL/SMART_STARTPOS/HACK_SMART_STARTPOS", [] {
        Theme::toggle("Gamemode Portals", "level.smart_startpos.gamemode");
        Theme::toggle("Speed Portals", "level.smart_startpos.speed");
        Theme::toggle("Size Portals", "level.smart_startpos.size");
        Theme::toggle("Mirror Portals", "level.smart_startpos.mirror");
    });
    Theme::toggleWithPopup("StartPos Switcher", "level.startpos_switcher", "LEVEL/STARTPOS_SWITCHER/HACK_STARTPOS_SWITCHER", [] {
        Theme::keybindBox("Left", "level.startpos_switcher.left_key");
        Theme::keybindBox("Right", "level.startpos_switcher.right_key");
        Theme::toggle("Classic Interface", "level.startpos_switcher.classic_ui", "LEVEL/STARTPOS_SWITCHER/DROPDOWN/CLASSIC_INTERFACE");
        Theme::toggle("Hide Classic Interface", "level.startpos_switcher.hide_ui", "LEVEL/STARTPOS_SWITCHER/DROPDOWN/HIDE_INTERFACE");
        Theme::toggle("Allow in Rated Levels", "level.startpos_switcher.allow_rated");
        Theme::toggle("Disable in Practice", "level.startpos_switcher.disable_practice");
        Theme::spinnerFloat("##sps_sc", "Interface Scale", "x", "level.startpos_switcher.ui_scale", 0.05f, 0.25f, 3.0f, "%.2f");
        Theme::toggle("Switch After Death", "level.startpos_switcher.switch_after_death");
        Theme::toggleWithPopup("Quick Switch", "level.startpos_switcher.quick_switch", "", [] {
            Theme::keybindBox("Level Start", "level.startpos_switcher.qs_0");
            static const char* qsLabels[] = {
                "1st StartPos", "2nd StartPos", "3rd StartPos", "4th StartPos", "5th StartPos",
                "6th StartPos", "7th StartPos", "8th StartPos", "9th StartPos", "10th StartPos",
                "11th StartPos", "12th StartPos", "13th StartPos", "14th StartPos", "15th StartPos"
            };
            for (int i = 0; i < 15; ++i) {
                Theme::keybindBox(qsLabels[i], fmt::format("level.startpos_switcher.qs_{}", i + 1));
            }
        });
    });
}

} // namespace axis::ui
