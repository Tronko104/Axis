#include "Config.hpp"
#include <fstream>
#include <matjson.hpp>

using namespace geode::prelude;

namespace axis::core {

Config& Config::get() {
    static Config instance;
    return instance;
}

void Config::init() {
    if (m_initialized) return;
    applyDefaults();
    load();
    m_initialized = true;
}

void Config::applyDefaults() {
    m_ints["config.version"] = 2;

    // Axis (Home) defaults matching Mega Hack v9.1.3 screenshot
    m_strings["home.search"] = "";
    m_bools["home.auto_select"] = false;
    m_bools["home.auto_update"] = false;
    m_strings["home.language"] = "en-GB";
    m_ints["home.theme"] = 0; // 0 = Mega Hack v9.1.3 Mauve (#cba6f7 / #1e1e2e)
    m_colors["home.theme.accent"] = {0.796f, 0.651f, 0.969f, 1.0f};       // #cba6f7
    m_colors["home.theme.title_accent"] = {0.796f, 0.651f, 0.969f, 1.0f}; // #cba6f7
    m_colors["home.theme.background"] = {0.118f, 0.118f, 0.180f, 1.0f};   // #1e1e2e
    m_bools["home.theme.dark_text"] = false;
    m_floats["home.scale"] = 1.0f;       // Interface Scale 1x
    m_bools["home.auto_scale"] = false;
    m_ints["home.anim_speed"] = 200;     // Animations 200ms (Mega Hack v9.1.3)
    m_bools["home.indicator_dot"] = false;

    // Screenshot defaults
    m_ints["screenshot.mode"] = 0;       // Mode: Save & copy

    // Speedhack defaults matching Mega Hack v9.1.3 screenshot
    m_floats["speedhack.speed"] = 0.4f;  // Speed 0.4x
    m_bools["speedhack.enabled"] = false;
    m_bools["speedhack.audio"] = true;   // Speedhack Audio ON in screenshot
    m_bools["speedhack.classic"] = false;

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
    m_bools["level.noclip.safe_mode"] = true;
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
    m_bools["level.show_hitboxes.player_rot"] = true;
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
    m_floats["level.show_hitboxes.stroke"] = 1.5f;
    m_bools["level.show_hitboxes.hide_used"] = false;
    m_bools["level.show_hitboxes.active_only"] = false;
    m_bools["level.show_hitboxes.selected_only"] = false;

    m_bools["level.show_hitboxes_on_death.noclip"] = true;
    m_bools["level.show_hitboxes_on_death.death_obj"] = true;

    m_ints["level.show_hitboxes_trail.max_draw"] = 240;
    m_floats["level.show_hitboxes_trail.opacity"] = 75.0f;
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

    m_bools["level.smart_startpos.gamemode"] = true;
    m_bools["level.smart_startpos.speed"] = true;
    m_bools["level.smart_startpos.size"] = true;
    m_bools["level.smart_startpos.mirror"] = true;
    m_bools["level.smart_startpos.legacy"] = false;

    m_bools["level.startpos_switcher.classic_ui"] = true;
    m_bools["level.startpos_switcher.hide_ui"] = false;
    m_bools["level.startpos_switcher.allow_rated"] = true;
    m_bools["level.startpos_switcher.disable_practice"] = false;
    m_floats["level.startpos_switcher.ui_scale"] = 1.0f;
    m_bools["level.startpos_switcher.switch_after_death"] = false;
    m_bools["level.startpos_switcher.quick_switch"] = false;

    // Status defaults matching Mega Hack v9.1.3 showcase overlay
    m_ints["status.font"] = 0;           // Clean sans-serif font
    m_floats["status.scale"] = 1.0f;     // Scale 1x
    m_floats["status.opacity"] = 1.0f;   // Opacity 1x
    m_bools["status.hide"] = false;
    m_bools["status.fps"] = true;        // 120 FPS
    m_bools["status.cps"] = true;        // 0/0/0 CPS
    m_bools["status.cps.triple"] = true;
    m_bools["status.percentage"] = true; // 100.00%
    m_ints["status.percentage.pos"] = 0; // Top-left
    m_bools["status.noclip_deaths"] = true; // 0 DEATHS
    m_ints["status.noclip_deaths.pos"] = 0; // Top-left
    m_strings["status.message.text"] = "Axis";
    m_bools["status.cheat_indicator.hide_legit"] = false;
    m_bools["status.cps.max"] = true;
    m_bools["status.cps.total"] = true;
    m_bools["status.best_run.accurate"] = true;
    m_bools["status.best_run.only_current"] = false;
    m_bools["status.noclip_accuracy.prefix"] = true;
    m_bools["status.clock.twelve_hour"] = false;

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

    // Display defaults matching Mega Hack v9.1.3 screenshot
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

    // Register flagged cheat keys
    registerCheatKey("bypass.anti_kick", "Anti-Kick");
    registerCheatKey("creator.level_edit", "Level Edit");
    registerCheatKey("cosmetic.no_camera", "No Camera");
    registerCheatKey("cosmetic.no_camera_zoom", "No Camera Zoom");
    registerCheatKey("cosmetic.no_mirror", "No Mirror");
    registerCheatKey("cosmetic.no_shaders", "No Shaders");
    registerCheatKey("cosmetic.player_on_top", "Player on Top");
    registerCheatKey("level.0_practice_complete", "0% Practice Complete");
    registerCheatKey("level.allow_pause_buffering", "Allow Pause Buffering");
    registerCheatKey("level.all_modes_platformer", "All Modes Platformer");
    registerCheatKey("level.auto_clicker", "Auto Clicker");
    registerCheatKey("level.auto_pickup_coins", "Auto Pickup Coins");
    registerCheatKey("level.collect_coins_practice", "Collect Coins In Practice");
    registerCheatKey("level.force_ice", "Force Ice");
    registerCheatKey("level.force_platformer", "Force Platformer");
    registerCheatKey("level.frame_stepper", "Frame Stepper");
    registerCheatKey("level.hitbox_multiplier", "Hitbox Multiplier");
    registerCheatKey("level.instant_complete", "Instant Complete");
    registerCheatKey("level.jump_hack", "Jump Hack");
    registerCheatKey("level.noclip", "Noclip");
    registerCheatKey("level.no_collision", "No Collision");
    registerCheatKey("level.random_seed", "Random Seed");
    registerCheatKey("level.shipcopter", "Shipcopter");
    registerCheatKey("level.show_hitboxes", "Show Hitboxes");
    registerCheatKey("level.show_layout", "Show Layout");
    registerCheatKey("level.show_trajectory", "Show Trajectory");
    registerCheatKey("level.show_triggers", "Show Triggers");
    registerCheatKey("speedhack.enabled", "Speedhack");
    registerCheatKey("display.physics_tps", "Physics TPS");
}

void Config::load() {
    auto path = Mod::get()->getSaveDir() / "axis_config.json";
    if (!std::filesystem::exists(path)) return;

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

    // Migrate old v1 config to Mega Hack v9.1.3 Mauve theme & 1x scale
    if (getInt("config.version", 1) < 2) {
        m_ints["config.version"] = 2;
        m_ints["home.theme"] = 0;
        m_colors["home.theme.accent"] = {0.796f, 0.651f, 0.969f, 1.0f};       // #cba6f7
        m_colors["home.theme.title_accent"] = {0.796f, 0.651f, 0.969f, 1.0f}; // #cba6f7
        m_colors["home.theme.background"] = {0.118f, 0.118f, 0.180f, 1.0f};   // #1e1e2e
        m_floats["home.scale"] = 1.0f;
        m_floats["speedhack.speed"] = 0.4f;
        m_ints["display.fps"] = 120;
        m_ints["display.tps"] = 240;
        save();
    }
}

void Config::save() {
    matjson::Value root = matjson::Value::object();
    matjson::Value boolsObj = matjson::Value::object();
    for (auto const& [k, v] : m_bools) boolsObj[k] = v;
    root["bools"] = boolsObj;

    matjson::Value intsObj = matjson::Value::object();
    for (auto const& [k, v] : m_ints) intsObj[k] = v;
    root["ints"] = intsObj;

    matjson::Value floatsObj = matjson::Value::object();
    for (auto const& [k, v] : m_floats) floatsObj[k] = static_cast<double>(v);
    root["floats"] = floatsObj;

    matjson::Value stringsObj = matjson::Value::object();
    for (auto const& [k, v] : m_strings) stringsObj[k] = v;
    root["strings"] = stringsObj;

    matjson::Value colorsObj = matjson::Value::object();
    for (auto const& [k, v] : m_colors) {
        std::vector<matjson::Value> arr = {
            static_cast<double>(v[0]),
            static_cast<double>(v[1]),
            static_cast<double>(v[2]),
            static_cast<double>(v[3])
        };
        colorsObj[k] = arr;
    }
    root["colors"] = colorsObj;

    auto path = Mod::get()->getSaveDir() / "axis_config.json";
    std::ofstream ofs(path);
    if (ofs.is_open()) {
        ofs << root.dump(2);
    }
}

bool Config::getBool(const std::string& key, bool defaultVal) const {
    auto it = m_bools.find(key);
    return it != m_bools.end() ? it->second : defaultVal;
}

void Config::setBool(const std::string& key, bool val) {
    m_bools[key] = val;
}

bool& Config::refBool(const std::string& key, bool defaultVal) {
    auto [it, inserted] = m_bools.try_emplace(key, defaultVal);
    return it->second;
}

int Config::getInt(const std::string& key, int defaultVal) const {
    auto it = m_ints.find(key);
    return it != m_ints.end() ? it->second : defaultVal;
}

void Config::setInt(const std::string& key, int val) {
    m_ints[key] = val;
}

int& Config::refInt(const std::string& key, int defaultVal) {
    auto [it, inserted] = m_ints.try_emplace(key, defaultVal);
    return it->second;
}

float Config::getFloat(const std::string& key, float defaultVal) const {
    auto it = m_floats.find(key);
    return it != m_floats.end() ? it->second : defaultVal;
}

void Config::setFloat(const std::string& key, float val) {
    m_floats[key] = val;
}

float& Config::refFloat(const std::string& key, float defaultVal) {
    auto [it, inserted] = m_floats.try_emplace(key, defaultVal);
    return it->second;
}

std::string Config::getString(const std::string& key, const std::string& defaultVal) const {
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

std::array<float, 4> Config::getColor(const std::string& key, std::array<float, 4> defaultVal) const {
    auto it = m_colors.find(key);
    return it != m_colors.end() ? it->second : defaultVal;
}

void Config::setColor(const std::string& key, std::array<float, 4> val) {
    m_colors[key] = val;
}

std::array<float, 4>& Config::refColor(const std::string& key, std::array<float, 4> defaultVal) {
    auto [it, inserted] = m_colors.try_emplace(key, defaultVal);
    return it->second;
}

void Config::registerCheatKey(const std::string& key, const std::string& displayName) {
    m_cheatKeys[key] = displayName;
}

bool Config::isFlaggedCheatActive() const {
    for (auto const& [key, name] : m_cheatKeys) {
        if (key == "speedhack.enabled") {
            if (getBool(key, false) && std::abs(getFloat("speedhack.speed", 1.0f) - 1.0f) > 0.001f) {
                return true;
            }
            continue;
        }
        if (key == "display.physics_tps") {
            if (getBool(key, false) && getInt("display.tps", 240) != 240) {
                return true;
            }
            continue;
        }
        if (getBool(key, false)) return true;
    }
    if (getInt("replay.state", 0) == 2) return true; // Playing macro
    return false;
}

bool Config::isSafeModeActive() const {
    if (getBool("cheat_safety.safe_mode", false)) return true;
    if (getBool("cheat_safety.auto_safe_mode", false) && (isFlaggedCheatActive() || m_trippedAttempt)) {
        return true;
    }
    if (getBool("level.noclip", false) && getBool("level.noclip.safe_mode", true)) {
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
    for (auto const& [key, name] : m_cheatKeys) {
        setBool(key, false);
    }
    if (getInt("replay.state", 0) == 2) {
        setInt("replay.state", 0);
    }
    save();
}

std::vector<std::string> Config::getActiveCheatNames() const {
    std::vector<std::string> res;
    for (auto const& [key, name] : m_cheatKeys) {
        if (getBool(key, false)) {
            res.push_back(name);
        }
    }
    if (getInt("replay.state", 0) == 2) {
        res.push_back("Replay Play");
    }
    return res;
}

} // namespace axis::core
