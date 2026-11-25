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

// 4. Cosmetic
void Menu::drawCosmeticWindow() {
    Theme::toggleWithPopup("Accurate Percentage", "cosmetic.accurate_percentage", "COSMETIC/ACCURATE_PERCENTAGE/HACK_ACCURATE_PERCENTAGE", [] {
        Theme::toggle("Better Calculation", "cosmetic.accurate_percentage.better_calc", "COSMETIC/ACCURATE_PERCENTAGE/DROPDOWN/BETTER_CALCULATION");
        Theme::spinnerInt("##acc_dec", "Decimals", "", "cosmetic.accurate_percentage.decimals", 1, 0, 8);
    });
    Theme::toggle("Hide Pause Button", "cosmetic.hide_pause_button", "COSMETIC/HACK_HIDE_PAUSE_BUTTON");
    Theme::toggle("Hide Pause Menu", "cosmetic.hide_pause_menu", "COSMETIC/HACK_HIDE_PAUSE_MENU");
    Theme::toggle("Hide Player", "cosmetic.hide_player", "COSMETIC/HACK_HIDE_PLAYER");
    Theme::toggle("No Camera", "cosmetic.no_camera", "COSMETIC/HACK_NO_CAMERA");
    Theme::toggle("No Camera Zoom", "cosmetic.no_camera_zoom", "COSMETIC/HACK_NO_CAMERA_ZOOM");
    Theme::toggle("No Circle Effect", "cosmetic.no_circle_effect", "COSMETIC/HACK_NO_CIRCLES");
    Theme::toggle("No Dash Fire", "cosmetic.no_dash_fire", "COSMETIC/HACK_NO_DASH_FIRE");
    Theme::toggle("No Death Effect", "cosmetic.no_death_effect", "COSMETIC/HACK_NO_DEATH_EFFECT");
    Theme::toggle("No End Shake", "cosmetic.no_end_shake", "COSMETIC/HACK_NO_END_SHAKE");
    Theme::toggle("No Ghost Trail", "cosmetic.no_ghost_trail", "COSMETIC/HACK_NO_GHOST_TRAIL");
    Theme::toggle("No Glow", "cosmetic.no_glow", "COSMETIC/HACK_NO_GLOW");
    Theme::toggle("No Mirror", "cosmetic.no_mirror", "COSMETIC/HACK_NO_MIRROR");
    Theme::toggle("No New Best Popup", "cosmetic.no_new_best_popup", "COSMETIC/HACK_NO_NEW_BEST_POPUP");
    Theme::toggle("No Orb Ring", "cosmetic.no_orb_ring", "COSMETIC/HACK_NO_ORB_RING");
    Theme::toggle("No Particles", "cosmetic.no_particles", "COSMETIC/NO_PARTICLES/HACK_NO_PARTICLES");
    Theme::toggle("No Particles Classic", "cosmetic.no_particles_classic", "COSMETIC/HACK_NO_PARTICLES_CLASSIC");
    Theme::toggle("No Portal Circle", "cosmetic.no_portal_circle", "COSMETIC/HACK_NO_PORTAL_CIRCLE");
    Theme::toggle("No Portal Lightning", "cosmetic.no_portal_lightning", "COSMETIC/HACK_NO_PORTAL_LIGHTNING");
    Theme::toggle("No Pulse", "cosmetic.no_pulse", "COSMETIC/HACK_NO_PULSE");
    Theme::toggle("No Respawn Flash", "cosmetic.no_respawn_flash", "COSMETIC/HACK_NO_RESPAWN_FLASH");
    Theme::toggle("No Robot Fire", "cosmetic.no_robot_fire", "COSMETIC/HACK_NO_ROBOT_FIRE");
    Theme::toggle("No Shaders", "cosmetic.no_shaders", "COSMETIC/HACK_NO_SHADERS");
    Theme::toggle("No Shake", "cosmetic.no_shake", "COSMETIC/HACK_NO_SHAKE");
    Theme::toggle("No Spider Dash", "cosmetic.no_spider_dash", "COSMETIC/HACK_NO_SPIDER_DASH");
    Theme::toggle("No Swing Fire", "cosmetic.no_swing_fire", "COSMETIC/HACK_NO_SWING_FIRE");
    Theme::toggle("No Trail", "cosmetic.no_trail", "COSMETIC/HACK_NO_TRAIL");
    Theme::toggle("No Wave Pulse", "cosmetic.no_wave_pulse", "COSMETIC/HACK_NO_WAVE_PULSE");
    Theme::toggle("No Wave Trail", "cosmetic.no_wave_trail", "COSMETIC/HACK_NO_WAVE_TRAIL");
    Theme::toggle("No Trail Behind Wave", "cosmetic.no_trail_behind_wave", "COSMETIC/HACK_NO_WAVE_TRAIL_BEHIND");
    Theme::toggle("Player 1 on Top", "cosmetic.player_1_on_top", "COSMETIC/HACK_PLAYER_1_ON_TOP");
    Theme::toggle("Player on Top", "cosmetic.player_on_top", "COSMETIC/HACK_PLAYER_ON_TOP");
    Theme::toggle("Show Total Attempts", "cosmetic.show_total_attempts", "COSMETIC/HACK_SHOW_TOTAL_ATTEMPTS");
    Theme::toggle("Solid Wave Trail", "cosmetic.solid_wave_trail", "COSMETIC/HACK_SOLID_WAVE_TRAIL");
    Theme::toggle("StartPos Reset Camera", "cosmetic.startpos_reset_camera", "COSMETIC/HACK_STARTPOS_RESET_CAMERA");
    Theme::toggle("Stop Triggers on Death", "cosmetic.stop_triggers_on_death", "COSMETIC/HACK_STOP_TRIGGERS_ON_DEATH");
    Theme::toggle("Trail Always On", "cosmetic.trail_always_on", "COSMETIC/HACK_TRAIL_ALWAYS_ON");
    Theme::toggleWithPopup("Trail Cutting", "cosmetic.trail_cutting", "COSMETIC/TRAIL_CUTTING/HACK_TRAIL_CUTTING", [] {
        Theme::spinnerFloat("##tc_rate", "Rate", "x", "cosmetic.trail_cutting.rate", 0.1f, 0.1f, 10.0f, "%.1f");
    });
    Theme::toggleWithPopup("Wave Pulse Size", "cosmetic.wave_pulse_size", "COSMETIC/WAVE_PULSE_SIZE/HACK_WAVE_PULSE_SIZE", [] {
        Theme::spinnerFloat("##wps_mult", "Wave Pulse Multiplier", "x", "cosmetic.wave_pulse_size.mult", 0.1f, 0.0f, 10.0f, "%.1f");
    });
}

} // namespace axis::ui
