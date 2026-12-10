#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "MobileUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Hacks/Hacks.hpp"

#include <fmt/format.h>
#include <Geode/Geode.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace axis::ui {

using core::Config;

namespace {

void drawSectionHeading(const char* text, float scale, float alpha) {
    ImFont* font = ImGui::GetFont();
    float sz = std::max(10.5f, ImGui::GetFontSize() * 0.84f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddText(
        font, sz, p, dash::withAlpha(dash::textDimCol(), alpha), text);
    ImGui::Dummy(ImVec2(10.0f, sz + 4.0f * scale));
}

void drawPresetRow(const char* configKey, const std::vector<float>& values,
                   const char* suffix, float scale) {
    float avail = ImGui::GetContentRegionAvail().x;
    float x = 0.0f;
    float current = Config::get().getFloat(configKey, 1.0f);
    for (size_t i = 0; i < values.size(); ++i) {
        std::string label = fmt::format("{:.2f}{}", values[i], suffix);
        float w = ImGui::CalcTextSize(label.c_str()).x + 18.0f * scale;
        if (i > 0) {
            if (x + w + 6.0f * scale <= avail) {
                ImGui::SameLine(0.0f, 6.0f * scale);
                x += 6.0f * scale;
            } else {
                x = 0.0f;
            }
        }
        bool active = std::abs(values[i] - current) < 0.001f;
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, dash::col4(dash::withAlpha(dash::accentCol(), 0.15f)));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, dash::col4(dash::withAlpha(dash::accentCol(), 0.22f)));
            ImGui::PushStyleColor(ImGuiCol_Text, dash::col4(dash::accentCol()));
        }
        if (ImGui::Button(label.c_str(), ImVec2(w, 24.0f * scale))) {
            Config::get().setFloat(configKey, values[i]);
            Config::get().markDirty();
        }
        if (active) {
            ImGui::PopStyleColor(3);
        }
        x += w;
    }
}

void drawMetronomePreview(float scale, float alpha) {
    auto& cfg = Config::get();
    float speed = std::clamp(cfg.getFloat("speedhack.speed", 1.0f), 0.01f, 10.0f);
    bool enabled = cfg.getBool("speedhack.enabled", false);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    float h = 108.0f * scale;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), dash::withAlpha(IM_COL32(17, 17, 22, 255), alpha), 10.0f * scale);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), dash::withAlpha(dash::borderCol(), alpha), 10.0f * scale);

    ImFont* font = ImGui::GetFont();
    std::string speedTxt = fmt::format("{:.2f}x", speed);
    dl->AddText(font, std::clamp(28.0f * scale, 14.0f, 40.0f),
                ImVec2(p.x + 14.0f * scale, p.y + 10.0f * scale),
                dash::withAlpha(enabled ? dash::accentCol() : dash::textDimCol(), alpha), speedTxt.c_str());
    const char* stateTxt = enabled ? "Speedhack running" : "Speedhack idle";
    dl->AddText(font, std::max(10.0f, ImGui::GetFontSize() * 0.78f),
                ImVec2(p.x + 14.0f * scale, p.y + 46.0f * scale),
                dash::withAlpha(dash::textDimCol(), alpha), stateTxt);

    float trackX = p.x + 14.0f * scale;
    float trackW = w - 28.0f * scale;
    float trackY = p.y + 70.0f * scale;
    float trackH = 10.0f * scale;
    dl->AddRectFilled(ImVec2(trackX, trackY), ImVec2(trackX + trackW, trackY + trackH),
                      dash::withAlpha(IM_COL32(31, 31, 39, 255), alpha), trackH * 0.5f);
    dl->AddRect(ImVec2(trackX, trackY), ImVec2(trackX + trackW, trackY + trackH),
                dash::withAlpha(IM_COL32(255, 255, 255, 18), alpha), trackH * 0.5f);

    float t = static_cast<float>(ImGui::GetTime()) * (enabled ? speed : 0.35f);
    float phase = t - std::floor(t);
    float pulseW = trackW * 0.24f;
    float pulseX = trackX + phase * (trackW - pulseW);
    dl->AddRectFilled(ImVec2(pulseX, trackY + 1.0f * scale),
                      ImVec2(pulseX + pulseW, trackY + trackH - 1.0f * scale),
                      dash::withAlpha(dash::accentCol(), (enabled ? 0.85f : 0.35f) * alpha),
                      trackH * 0.5f);

    float ledY = p.y + 92.0f * scale;
    int lit = static_cast<int>(phase * 8.0f) % 8;
    float ledGap = 6.0f * scale;
    float ledW = (trackW - ledGap * 7.0f) / 8.0f;
    for (int i = 0; i < 8; ++i) {
        float lx = trackX + static_cast<float>(i) * (ledW + ledGap);
        bool on = enabled && i == lit;
        dl->AddRectFilled(ImVec2(lx, ledY), ImVec2(lx + ledW, ledY + 4.0f * scale),
                          dash::withAlpha(on ? dash::accentCol() : IM_COL32(36, 36, 46, 255), alpha),
                          2.0f * scale);
    }

    ImGui::Dummy(ImVec2(w, h + 6.0f * scale));
}

// Draws two cards in real table columns. A table row is exactly as tall as
// its tallest cell, so the next row always starts below both cards. This
// replaces the old SetCursorScreenPos() row helper, which extended the body
// child boundaries and triggered the Dear ImGui assert.
void twoColumnRow(char const* id, float gap,
                  const std::function<void()>& left, const std::function<void()>& right) {
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(gap * 0.5f, 0.0f));
    if (ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableSetupColumn("##left", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##right", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        left();
        if (right) {
            ImGui::TableSetColumnIndex(1);
            right();
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
}

bool quickChipsWrapRow(float maxWidth, float scale, float alpha) {
    struct ChipDef {
        const char* label;
        const char* key;
    };
    static const ChipDef kChips[] = {
        {"Noclip",            "level.noclip"},
        {"Safe Mode",         "cheat_safety.safe_mode"},
        {"Speedhack",         "speedhack.enabled"},
        {"Show Hitboxes",     "level.show_hitboxes"},
        {"Layout Mode",       "level.show_layout"},
        {"Frame Stepper",     "level.frame_stepper"},
    };

    bool anyClicked = false;
    float x = 0.0f;
    float gap = 8.0f * scale;
    // Keep a small safety margin so the last chip never touches the card edge.
    float wrapWidth = std::max(1.0f, maxWidth - 2.0f * scale);
    std::string speedMeta = fmt::format("{:.2f}x", Config::get().getFloat("speedhack.speed", 1.0f));

    auto placeChip = [&](int index, const char* label, const char* meta, bool active) -> bool {
        float estW = ImGui::CalcTextSize(label).x + 34.0f * scale;
        if (meta && *meta) {
            estW += ImGui::CalcTextSize(meta).x + 17.0f * scale;
        }
        if (index > 0) {
            if (x + gap + estW <= wrapWidth) {
                ImGui::SameLine(0.0f, gap);
                x += gap;
            } else {
                x = 0.0f;
            }
        }
        bool clicked = dash::quickChipEx(label, meta, active, scale, alpha);
        x += estW;
        return clicked;
    };

    for (int i = 0; i < 6; ++i) {
        bool active = Config::get().getBool(kChips[i].key, false);
        const char* meta = (std::string_view(kChips[i].label) == "Speedhack") ? speedMeta.c_str() : nullptr;
        if (placeChip(i, kChips[i].label, meta, active)) {
            Config::get().setBool(kChips[i].key, !active);
            Config::get().markDirty();
            anyClicked = true;
        }
    }

    // Bot playback chip (not a plain bool, driven by replay.state)
    int& replayState = Config::get().refInt("replay.state", 0);
    bool botActive = (replayState == 2);
    if (placeChip(6, "Bot Playback", botActive ? "Playing" : "Idle", botActive)) {
        replayState = botActive ? 0 : 2;
        Config::get().markDirty();
        anyClicked = true;
    }
    return anyClicked;
}

} // namespace

bool Menu::probePanelMatches(int panelIndex) {
    Theme::setSearchProbe(true);
    drawPanelByIndex(panelIndex);
    int matches = Theme::probeMatchCount();
    Theme::setSearchProbe(false);
    return matches > 0;
}

void Menu::drawSectionBody(float width, float height, float scale, float alpha) {
    (void)width;
    float pad = 20.0f * scale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(14.0f * scale, 12.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));

    // Width 0 means "fill the remaining main pane". An explicit height keeps
    // the card list scrollable inside the body instead of clipping it at the
    // bottom of the window.
    ImGui::BeginChild("##axis_body", ImVec2(0.0f, std::max(60.0f, height)),
                      ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_None);

    // Small Android-style slide/fade when a new tab is selected.
    float bodyOffset = (1.0f - std::clamp(m_contentAnim, 0.0f, 1.0f)) * 7.0f * scale;
    if (bodyOffset > 0.01f) {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + bodyOffset);
    }

    float innerW = std::max(100.0f, ImGui::GetContentRegionAvail().x);
    float gap = 14.0f * scale;
    float colW = std::max(160.0f, (innerW - gap) * 0.5f);

    // Stable per-row table ids make the column widths persist across frames
    // without relying on pointer values.
    int rowIndex = 0;
    auto row = [&](const std::function<void()>& left, const std::function<void()>& right) {
        ImGui::PushID(rowIndex++);
        twoColumnRow("##axis_row", gap, left, right);
        ImGui::PopID();
    };

    std::string searchQuery = Config::get().getString("home.search", "");
    if (!searchQuery.empty()) {
        drawSectionHeading("SEARCH RESULTS", scale, alpha);

        struct SearchPanelMeta {
            int index;
            const char* id;
            const char* title;
            int icon;
        };
        static const SearchPanelMeta kSearchPanels[] = {
            { 4, "##s_level",      "Gameplay & Level",  dash::IconPlay},
            { 3, "##s_speed",      "Speedhack",         dash::IconSpeed},
            { 2, "##s_bypass",     "Bypass",            dash::IconBypass},
            { 6, "##s_cosmetic",   "Cosmetic",          dash::IconCosmetic},
            {12, "##s_status",     "Status HUD",        dash::IconMonitor},
            {16, "##s_bot",        "Bot & Replay",      dash::IconBot},
            {13, "##s_replay",     "Replay Bot",        dash::IconReplay},
            { 8, "##s_safety",     "Cheat Safety",      dash::IconShield},
            { 5, "##s_universal",  "Universal",         dash::IconCosmetic},
            { 9, "##s_creator",    "Creator Tools",     dash::IconCreator},
            {10, "##s_interface",  "Interface",         dash::IconInterface},
            {11, "##s_display",    "Display & Physics", dash::IconMonitor},
            {14, "##s_keybinds",   "Keybinds",          dash::IconKeybind},
            {15, "##s_utility",    "Utilities",         dash::IconGear},
            { 1, "##s_screenshot", "Screenshot",        dash::IconCosmetic},
            { 0, "##s_axis",       "Axis Settings",     dash::IconGear},
        };

        std::vector<SearchPanelMeta> matched;

        // The probe calls the real panel draw functions so Theme widgets can
        // count matches. Run it in an offscreen window: otherwise those panels
        // draw their cards into the live body and overlap the search results.
        ImVec2 resultsCursor = ImGui::GetCursorPos();
        ImGui::SetNextWindowPos(ImVec2(-10000.0f, -10000.0f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(1.0f, 1.0f), ImGuiCond_Always);
        ImGuiWindowFlags probeFlags = ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
            ImGuiWindowFlags_NoFocusOnAppearing;
        if (ImGui::Begin("##axis_search_probe", nullptr, probeFlags)) {
            for (auto const& sp : kSearchPanels) {
                if (probePanelMatches(sp.index)) {
                    matched.push_back(sp);
                }
            }
        }
        ImGui::End();
        ImGui::SetCursorPos(resultsCursor);

        if (matched.empty()) {
            drawPanelCard("##search_empty", "No Matches", dash::IconSearch, innerW, [&] {
                ImGui::TextColored(dash::col4(dash::textDimCol()),
                                   "No modules or options matched \"%s\".", searchQuery.c_str());
                if (Theme::actionButton("Clear Search")) {
                    Config::get().setString("home.search", "");
                    ImGui::ClearActiveID();
                }
            });
        } else {
            for (size_t i = 0; i < matched.size(); i += 2) {
                auto const& left = matched[i];
                auto drawLeft = [this, &left, colW] {
                    drawPanelCard(left.id, left.title, left.icon, colW, [this, idx = left.index] {
                        drawPanelByIndex(idx);
                    });
                };
                if (i + 1 < matched.size()) {
                    auto const& right = matched[i + 1];
                    auto drawRight = [this, &right, colW] {
                        drawPanelCard(right.id, right.title, right.icon, colW, [this, idx = right.index] {
                            drawPanelByIndex(idx);
                        });
                    };
                    row(drawLeft, drawRight);
                } else {
                    row(drawLeft, {});
                }
            }
        }
    } else {
        switch (m_section) {
            case Section::Home: {
                drawPanelCard("##home_quick", "Quick Access", dash::IconHome, innerW, [&] {
                    quickChipsWrapRow(ImGui::GetContentRegionAvail().x, scale, alpha);
                });

                row([&] {
                    drawPanelCard("##home_safety", "Noclip & Safety", dash::IconShield, colW, [] {
                        Theme::toggleWithPopup("Noclip", "level.noclip", "LEVEL/NOCLIP/HACK_NOCLIP", [] {
                            Theme::toggle("Player 1", "level.noclip.p1");
                            Theme::toggle("Player 2", "level.noclip.p2");
                            Theme::toggle("Complete on 0 Deaths", "level.noclip.complete_on_0_deaths");
                            Theme::toggleWithColor("Red Tint", "level.noclip.tint", "level.noclip.tint_color");
                            Theme::toggle("Passable Platformer", "level.noclip.passable_plat");
                        });
                        Theme::toggle("Safe Mode", "cheat_safety.safe_mode", "CHEAT_SAFETY/HACK_SAFE_MODE");
                        Theme::toggle("Auto Safe Mode", "cheat_safety.auto_safe_mode", "CHEAT_SAFETY/HACK_AUTO_SAFE_MODE");
                        Theme::toggle("Instant Complete", "level.instant_complete", "LEVEL/HACK_INSTANT_COMPLETE");
                    });
                }, [&] {
                    drawPanelCard("##home_speed", "Speed & Physics", dash::IconSpeed, colW, [] {
                        Theme::spinnerToggleFloat(
                            "Speed", "x", "speedhack.speed",
                            0.05f, 0.01f, 100.0f, "%.2f",
                            "Speedhack", "speedhack.enabled", "SPEEDHACK/LAYOUT/HACK_SPEEDHACK");
                        Theme::spinnerToggleInt(
                            "", " TPS", "display.tps", 10, 60, 3600,
                            "Physics TPS", "display.physics_tps", "DISPLAY/PHYSICS_BYPASS/HACK_PHYSICS_BYPASS");
                        Theme::toggleWithPopup("Frame Stepper", "level.frame_stepper", "LEVEL/FRAME_STEPPER/HACK_FRAME_STEPPER", [] {
                            Theme::keybindBox("Step", "level.frame_stepper.step_key");
                            Theme::keybindBox("Pause", "level.frame_stepper.pause_key");
                        });
                    });
                });

                row([&] {
                    drawPanelCard("##home_visuals", "Visuals", dash::IconEye, colW, [] {
                        Theme::toggleWithPopup("Show Hitboxes", "level.show_hitboxes", "LEVEL/SHOW_HITBOXES/HACK_SHOW_HITBOXES", [] {
                            Theme::toggle("Player", "level.show_hitboxes.player");
                            Theme::toggle("Fill Hitboxes", "level.show_hitboxes.fill");
                            Theme::toggle("Axis-Aligned Only", "level.show_hitboxes.axis_aligned");
                            Theme::toggleWithColor("Hazards", "level.show_hitboxes.hazards", "level.show_hitboxes.hazards_color");
                            Theme::toggleWithColor("Solids", "level.show_hitboxes.solids", "level.show_hitboxes.solids_color");
                        });
                        Theme::toggle("Show Hitboxes on Death", "level.show_hitboxes_on_death", "LEVEL/SHOW_HITBOXES_ON_DEATH/HACK_SHOW_HITBOXES_ON_DEATH");
                        Theme::toggle("Show Trajectory", "level.show_trajectory", "LEVEL/SHOW_TRAJECTORY/HACK_SHOW_TRAJECTORY");
                        Theme::toggle("Show Layout", "level.show_layout", "LEVEL/SHOW_LAYOUT/HACK_SHOW_LAYOUT");
                        Theme::toggle("Hide Particles", "cosmetic.no_particles", "COSMETIC/NO_PARTICLES/HACK_NO_PARTICLES");
                    });
                }, [&] {
                    drawPanelCard("##home_hud", "Status HUD", dash::IconMonitor, colW, [] {
                        Theme::toggle("FPS Counter", "status.fps", "STATUS/FPS");
                        Theme::toggleWithPopup("CPS Counter", "status.cps", "STATUS/CPS", [] {
                            Theme::toggle("Show Max", "status.cps.max");
                            Theme::toggle("Show Total", "status.cps.total");
                            ImGui::TextDisabled("Max CPS and Total clicks reset on every attempt.");
                        });
                        Theme::toggleWithPopup("Best Run", "status.best_run", "STATUS/BEST_RUN", [] {
                            Theme::toggle("Accurate Percentage", "status.best_run.accurate");
                            Theme::toggle("Only from Current %", "status.best_run.only_current");
                        });
                        Theme::toggleWithPopup("Cheat Indicator", "status.cheat_indicator", "STATUS/CHEAT_INDICATOR", [] {
                            Theme::toggle("Hide when Legit", "status.cheat_indicator.hide_legit");
                        });
                    });
                });

                if (!Config::get().getFavorites().empty()) {
                    drawPanelCard("##home_favs", "Pinned Favorites", dash::IconCosmetic, innerW, [this] {
                        drawFavoritesWindow();
                    });
                }
                break;
            }
            case Section::Gameplay: {
                row([&] {
                    drawPanelCard("##gp_survival", "Survival & Collisions", dash::IconShield, colW, [] {
                        Theme::toggleWithPopup("Noclip", "level.noclip", "LEVEL/NOCLIP/HACK_NOCLIP", [] {
                            Theme::toggle("Player 1", "level.noclip.p1");
                            Theme::toggle("Player 2", "level.noclip.p2");
                            Theme::toggle("Complete on 0 Deaths", "level.noclip.complete_on_0_deaths");
                            Theme::toggleWithColor("Red Tint", "level.noclip.tint", "level.noclip.tint_color");
                            Theme::toggle("Passable Platformer", "level.noclip.passable_plat");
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
                        Theme::toggleWithPopup("Hitbox Multiplier", "level.hitbox_multiplier", "LEVEL/HITBOX_MULTIPLIER/HACK_HITBOX_MULTIPLIER", [] {
                            Theme::spinnerToggleFloat("Multiplier", "x", "level.hitbox_mult.hazards_val", 0.05f, 0.01f, 10.0f, "%.2f", "Hazards", "level.hitbox_mult.hazards");
                            Theme::spinnerToggleFloat("Multiplier", "x", "level.hitbox_mult.saws_val", 0.05f, 0.01f, 10.0f, "%.2f", "Saws", "level.hitbox_mult.saws");
                            Theme::spinnerToggleFloat("Multiplier", "x", "level.hitbox_mult.solids_val", 0.05f, 0.01f, 10.0f, "%.2f", "Solids", "level.hitbox_mult.solids");
                        });
                        Theme::toggleWithPopup("Auto Kill", "level.auto_kill", "LEVEL/AUTO_KILL/HACK_AUTO_KILL", [] {
                            Theme::spinnerFloat("##ak_cl", "Classic", "%", "level.auto_kill.classic_pct", 1.0f, 0.0f, 100.0f, "%.1f");
                            Theme::spinnerFloat("##ak_pl", "Platformer", "s", "level.auto_kill.plat_time", 1.0f, 0.1f, 3600.0f, "%.1f");
                        });
                        Theme::toggle("Force Platformer", "level.force_platformer", "LEVEL/HACK_FORCE_PLATFORMER");
                        Theme::toggle("All Modes Platformer", "level.all_modes_platformer", "LEVEL/HACK_ALL_MODES_PLATFORMER");
                        Theme::toggle("Jump Hack", "level.jump_hack", "LEVEL/HACK_JUMP_HACK");
                        Theme::toggle("Shipcopter", "level.shipcopter", "LEVEL/HACK_SHIPCOPTER");
                        Theme::toggleWithPopup("Force Ice", "level.force_ice", "LEVEL/FORCE_ICE/HACK_FORCE_ICE", [] {
                            Theme::toggle("Disable Ice", "level.force_ice.disable");
                        });
                        Theme::toggle("0% Practice Complete", "level.0_practice_complete", "LEVEL/HACK_0_PRACTICE_COMPLETE");
                    });
                }, [&] {
                    drawPanelCard("##gp_practice", "Practice & StartPos", dash::IconPlay, colW, [] {
                        Theme::toggleWithPopup("StartPos Switcher", "level.startpos_switcher", "LEVEL/STARTPOS_SWITCHER/HACK_STARTPOS_SWITCHER", [] {
                            Theme::keybindBox("Left", "level.startpos_switcher.left_key");
                            Theme::keybindBox("Right", "level.startpos_switcher.right_key");
                            Theme::toggle("Classic Interface", "level.startpos_switcher.classic_ui");
                            Theme::toggle("Hide Classic Interface", "level.startpos_switcher.hide_ui");
                            Theme::toggle("Allow in Rated Levels", "level.startpos_switcher.allow_rated");
                            Theme::toggle("Disable in Practice", "level.startpos_switcher.disable_practice");
                            Theme::toggle("Switch After Death", "level.startpos_switcher.switch_after_death");
                            Theme::spinnerFloat("##sps_sc", "Interface Scale", "x", "level.startpos_switcher.ui_scale", 0.05f, 0.25f, 3.0f, "%.2f");
                        });
                        Theme::toggleWithPopup("Smart StartPos", "level.smart_startpos", "LEVEL/SMART_STARTPOS/HACK_SMART_STARTPOS", [] {
                            Theme::toggle("Gamemode Portals", "level.smart_startpos.gamemode");
                            Theme::toggle("Speed Portals", "level.smart_startpos.speed");
                            Theme::toggle("Size Portals", "level.smart_startpos.size");
                            Theme::toggle("Mirror Portals", "level.smart_startpos.mirror");
                        });
                        Theme::toggleWithPopup("Respawn Time", "level.respawn_time", "LEVEL/RESPAWN_TIME/HACK_RESPAWN_TIME", [] {
                            Theme::spinnerInt("##rt_ms", "Time", "ms", "level.respawn_time.ms", 25, 0, 5000);
                            Theme::toggle("Ignore Speedhack", "level.respawn_time.ignore_speedhack");
                        });
                        Theme::toggle("Practice Music", "level.practice_music", "LEVEL/HACK_PRACTICE_MUSIC");
                        Theme::toggle("Collect Coins in Practice", "level.collect_coins_practice", "LEVEL/HACK_COLLECT_COINS_IN_PRACTICE");
                        Theme::toggle("Checkpoint Limit Bypass", "level.checkpoint_limit_bypass", "LEVEL/HACK_CHECKPOINT_LIMIT_BYPASS");
                        Theme::toggle("Replay Last Checkpoint", "level.replay_last_checkpoint", "LEVEL/HACK_REPLAY_LAST_CHECKPOINT");
                        Theme::toggle("Auto Pickup Coins", "level.auto_pickup_coins", "LEVEL/AUTO_PICKUP_COINS/HACK_AUTO_PICKUP_COINS");
                        Theme::toggle("Auto Song Download", "level.auto_song_download", "LEVEL/HACK_AUTO_SONG_DOWNLOAD");
                    });
                });

                row([&] {
                    drawPanelCard("##gp_physics", "Physics & Input", dash::IconCpu, colW, [] {
                        if (Theme::toggleWithPopup("Click Between Frames", "level.cbf", "LEVEL/CBF/HACK_CBF", [] {
                            if (Theme::toggle("Click on Steps", "level.cbf.click_on_steps", "LEVEL/CBF/DROPDOWN/CLICK_ON_STEPS")) {
                                hacks::syncCBFSettings();
                            }
                        })) {
                            hacks::syncCBFSettings();
                        }
                        Theme::toggleWithPopup("Frame Stepper", "level.frame_stepper", "LEVEL/FRAME_STEPPER/HACK_FRAME_STEPPER", [] {
                            Theme::keybindBox("Step", "level.frame_stepper.step_key");
                            Theme::keybindBox("Pause", "level.frame_stepper.pause_key");
                        });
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
                        Theme::toggle("Pause During Complete", "level.pause_during_complete", "LEVEL/HACK_PAUSE_DURING_COMPLETE");
                        Theme::toggle("Allow Pause Buffering", "level.allow_pause_buffering", "LEVEL/HACK_ALLOW_PAUSE_BUFFERING");
                        Theme::toggle("Show Triggers", "level.show_triggers", "LEVEL/HACK_SHOW_TRIGGERS");
                    });
                }, [&] {
                    drawPanelCard("##gp_util", "Level Utilities", dash::IconInterface, colW, [] {
                        Theme::toggle("Confirm Exit", "level.confirm_exit", "LEVEL/HACK_CONFIRM_EXIT");
                        Theme::toggle("Confirm Full Reset", "level.confirm_full_reset", "LEVEL/HACK_CONFIRM_FULL_RESET");
                        Theme::toggle("Confirm Normal", "level.confirm_normal", "LEVEL/HACK_CONFIRM_NORMAL");
                        Theme::toggle("Confirm Practice", "level.confirm_practice", "LEVEL/HACK_CONFIRM_PRACTICE");
                        Theme::toggle("Confirm Reset", "level.confirm_reset", "LEVEL/HACK_CONFIRM_RESET");
#ifndef GEODE_IS_WINDOWS
                        Theme::toggleWithPopup("Random Seed", "level.random_seed", "LEVEL/RANDOM_SEED/HACK_RANDOM_SEED", [] {
                            Theme::spinnerInt("##rs_seed", "Seed", "", "level.random_seed.seed", 1, 0, 9999999);
                            Theme::toggle("Lock Variance", "level.random_seed.lock_variance");
                        });
#endif
                        ImGui::Spacing();
                        ImGui::TextDisabled("Visual options live in Cosmetic > Hitboxes & Trajectories.");
                    });
                });
                break;
            }
            case Section::Speedhack: {
                row([&] {
                    drawPanelCard("##sp_control", "Speed Control", dash::IconSpeed, colW, [] {
                        Theme::spinnerToggleFloat(
                            "Speed", "x", "speedhack.speed", 0.05f, 0.01f, 100.0f, "%.2f",
                            "Speedhack Master", "speedhack.enabled", "SPEEDHACK/LAYOUT/HACK_SPEEDHACK");
                        drawPresetRow("speedhack.speed", {0.25f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, "x", 1.0f);
                    });
                }, [&] {
                    drawPanelCard("##sp_audio", "Audio & Timing", dash::IconVolume, colW, [] {
                        Theme::toggle("Speedhack Audio", "speedhack.audio", "SPEEDHACK/HACK_SPEEDHACK_AUDIO");
                        Theme::toggle("Gameplay Only", "speedhack.gameplay_only", "SPEEDHACK/HACK_SPEEDHACK_GAMEPLAY_ONLY");
                        Theme::toggle("Classic Mode", "speedhack.classic", "SPEEDHACK/HACK_SPEEDHACK_CLASSIC/HACK_SPEEDHACK");
                    });
                });

                row([&] {
                    drawPanelCard("##sp_tps", "Tickrate & Physics", dash::IconCpu, colW, [] {
                        Theme::spinnerToggleInt(
                            "", " TPS", "display.tps", 10, 60, 3600,
                            "Physics TPS Bypass", "display.physics_tps", "DISPLAY/PHYSICS_BYPASS/HACK_PHYSICS_BYPASS");
                        Theme::splitToggles(
                            "Lock Delta", "display.lock_delta", "DISPLAY/DELTA/HACK_LOCK_DELTA",
                            "Real Time", "display.real_time", "DISPLAY/DELTA/HACK_REAL_TIME");
                        Theme::spinnerToggleInt(
                            "", " FPS", "display.fps", 10, 30, 3600,
                            "Unlock FPS", "display.unlock_fps", "DISPLAY/FPS/HACK_FPS");
                    });
                }, [&] {
                    drawPanelCard("##sp_metro", "Real-Time Preview", dash::IconSpeed, colW, [scale, alpha] {
                        drawMetronomePreview(scale, alpha);
                    });
                });
                break;
            }
            case Section::Bot: {
                drawBotWindow();
                break;
            }
            case Section::Cosmetic: {
                row([&] {
                    drawPanelCard("##cos_hitboxes", "Hitboxes & Trajectories", dash::IconEye, colW, [] {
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
                    });
                }, [&] {
                    drawPanelCard("##cos_visibility", "Visibility & Cleanliness", dash::IconCosmetic, colW, [] {
                        Theme::toggle("No Particles", "cosmetic.no_particles", "COSMETIC/NO_PARTICLES/HACK_NO_PARTICLES");
                        Theme::toggle("No Particles Classic", "cosmetic.no_particles_classic", "COSMETIC/HACK_NO_PARTICLES_CLASSIC");
                        Theme::toggle("No Glow", "cosmetic.no_glow", "COSMETIC/HACK_NO_GLOW");
                        Theme::toggle("No Shaders", "cosmetic.no_shaders", "COSMETIC/HACK_NO_SHADERS");
                        Theme::toggle("No Pulse", "cosmetic.no_pulse", "COSMETIC/HACK_NO_PULSE");
                        Theme::toggle("No Camera", "cosmetic.no_camera", "COSMETIC/HACK_NO_CAMERA");
                        Theme::toggle("No Camera Zoom", "cosmetic.no_camera_zoom", "COSMETIC/HACK_NO_CAMERA_ZOOM");
                        Theme::toggle("No Shake", "cosmetic.no_shake", "COSMETIC/HACK_NO_SHAKE");
                        Theme::toggle("No End Shake", "cosmetic.no_end_shake", "COSMETIC/HACK_NO_END_SHAKE");
                        Theme::toggle("No Death Effect", "cosmetic.no_death_effect", "COSMETIC/HACK_NO_DEATH_EFFECT");
                        Theme::toggle("No Respawn Flash", "cosmetic.no_respawn_flash", "COSMETIC/HACK_NO_RESPAWN_FLASH");
                        Theme::toggle("No Circle Effect", "cosmetic.no_circle_effect", "COSMETIC/HACK_NO_CIRCLES");
                        Theme::toggle("No Orb Ring", "cosmetic.no_orb_ring", "COSMETIC/HACK_NO_ORB_RING");
                        Theme::toggle("No Portal Circle", "cosmetic.no_portal_circle", "COSMETIC/HACK_NO_PORTAL_CIRCLE");
                        Theme::toggle("No Portal Lightning", "cosmetic.no_portal_lightning", "COSMETIC/HACK_NO_PORTAL_LIGHTNING");
                        Theme::toggle("No Wave Pulse", "cosmetic.no_wave_pulse", "COSMETIC/HACK_NO_WAVE_PULSE");
                        Theme::toggle("No Wave Trail", "cosmetic.no_wave_trail", "COSMETIC/HACK_NO_WAVE_TRAIL");
                        Theme::toggle("No Trail Behind Wave", "cosmetic.no_trail_behind_wave", "COSMETIC/HACK_NO_WAVE_TRAIL_BEHIND");
                        Theme::toggle("Stop Triggers on Death", "cosmetic.stop_triggers_on_death", "COSMETIC/HACK_STOP_TRIGGERS_ON_DEATH");
                        Theme::toggle("Hide Player", "cosmetic.hide_player", "COSMETIC/HACK_HIDE_PLAYER");
                        Theme::toggle("Hide Pause Button", "cosmetic.hide_pause_button", "COSMETIC/HACK_HIDE_PAUSE_BUTTON");
                    });
                });

                row([&] {
                    drawPanelCard("##cos_player", "Player & Trail", dash::IconPlay, colW, [] {
                        Theme::toggle("Trail Always On", "cosmetic.trail_always_on", "COSMETIC/HACK_TRAIL_ALWAYS_ON");
                        Theme::toggle("No Trail", "cosmetic.no_trail", "COSMETIC/HACK_NO_TRAIL");
                        Theme::toggle("Solid Wave Trail", "cosmetic.solid_wave_trail", "COSMETIC/HACK_SOLID_WAVE_TRAIL");
                        Theme::toggleWithPopup("Trail Cutting", "cosmetic.trail_cutting", "COSMETIC/TRAIL_CUTTING/HACK_TRAIL_CUTTING", [] {
                            Theme::spinnerFloat("##tc_rate", "Rate", "x", "cosmetic.trail_cutting.rate", 0.1f, 0.1f, 10.0f, "%.1f");
                        });
                        Theme::toggleWithPopup("Wave Pulse Size", "cosmetic.wave_pulse_size", "COSMETIC/WAVE_PULSE_SIZE/HACK_WAVE_PULSE_SIZE", [] {
                            Theme::spinnerFloat("##wps_mult", "Wave Pulse Multiplier", "x", "cosmetic.wave_pulse_size.mult", 0.1f, 0.0f, 10.0f, "%.1f");
                        });
                        Theme::toggle("No Ghost Trail", "cosmetic.no_ghost_trail", "COSMETIC/HACK_NO_GHOST_TRAIL");
                        Theme::toggle("No Dash Fire", "cosmetic.no_dash_fire", "COSMETIC/HACK_NO_DASH_FIRE");
                        Theme::toggle("No Robot Fire", "cosmetic.no_robot_fire", "COSMETIC/HACK_NO_ROBOT_FIRE");
                        Theme::toggle("No Spider Dash", "cosmetic.no_spider_dash", "COSMETIC/HACK_NO_SPIDER_DASH");
                        Theme::toggle("No Swing Fire", "cosmetic.no_swing_fire", "COSMETIC/HACK_NO_SWING_FIRE");
                        Theme::toggle("Player on Top", "cosmetic.player_on_top", "COSMETIC/HACK_PLAYER_ON_TOP");
                        Theme::toggle("Player 1 on Top", "cosmetic.player_1_on_top", "COSMETIC/HACK_PLAYER_1_ON_TOP");
                        Theme::toggle("StartPos Reset Camera", "cosmetic.startpos_reset_camera", "COSMETIC/HACK_STARTPOS_RESET_CAMERA");
                    });
                }, [&] {
                    drawPanelCard("##cos_hud", "HUD Labels", dash::IconMonitor, colW, [] {
                        Theme::toggle("FPS", "status.fps", "STATUS/FPS");
                        Theme::toggleWithPopup("CPS", "status.cps", "STATUS/CPS", [] {
                            Theme::toggle("Show Max", "status.cps.max");
                            Theme::toggle("Show Total", "status.cps.total");
                            ImGui::TextDisabled("Max CPS and Total clicks reset on every attempt.");
                        });
                        Theme::toggle("Percentage", "status.percentage", "STATUS/PERCENTAGE");
                        Theme::toggle("Attempts", "status.attempts", "STATUS/ATTEMPTS");
                        Theme::toggle("Jumps", "status.jumps", "STATUS/JUMPS");
                        Theme::toggle("Noclip Accuracy", "status.noclip_accuracy", "STATUS/NOCLIP_ACCURACY");
                        Theme::toggle("Noclip Deaths", "status.noclip_deaths", "STATUS/NOCLIP_DEATHS");
                        Theme::toggle("Best Run", "status.best_run", "STATUS/BEST_RUN");
                        Theme::toggle("Level Time", "status.level_time", "STATUS/LEVEL_TIME");
                        Theme::toggle("Testmode", "status.testmode", "STATUS/TESTMODE");
                        Theme::toggle("Hide Recording Label", "status.hide_recording_label");
                        Theme::toggle("Hide Status", "status.hide");
                        Theme::spinnerFloat("##cos_st_scale", "Status Scale", "x", "status.scale", 0.05f, 0.2f, 3.0f, "%.2f");
                        Theme::spinnerFloat("##cos_st_op", "Status Opacity", "x", "status.opacity", 0.05f, 0.05f, 1.0f, "%.2f");
                        Theme::toggleWithPopup("Accurate Percentage", "cosmetic.accurate_percentage", "COSMETIC/ACCURATE_PERCENTAGE/HACK_ACCURATE_PERCENTAGE", [] {
                            Theme::toggle("Better Calculation", "cosmetic.accurate_percentage.better_calc");
                            Theme::spinnerInt("##acc_dec", "Decimals", "", "cosmetic.accurate_percentage.decimals", 1, 0, 8);
                        });
                        Theme::toggle("Show Total Attempts", "cosmetic.show_total_attempts", "COSMETIC/HACK_SHOW_TOTAL_ATTEMPTS");
                        Theme::toggle("No New Best Popup", "cosmetic.no_new_best_popup", "COSMETIC/HACK_NO_NEW_BEST_POPUP");
                        Theme::toggle("No Mirror", "cosmetic.no_mirror", "COSMETIC/HACK_NO_MIRROR");
                    });
                });
                break;
            }
            case Section::Creator: {
                row([&] {
                    drawPanelCard("##cr_bypass", "Editor Bypasses", dash::IconCreator, colW, [] {
                        Theme::toggle("Copy Hack", "creator.copy_hack", "CREATOR/HACK_COPY_HACK");
                        Theme::toggle("Custom Object Bypass", "creator.custom_object_bypass", "CREATOR/HACK_CUSTOM_OBJECT_BYPASS");
                        Theme::toggle("Default Song Bypass", "creator.default_song_bypass", "CREATOR/HACK_DEFAULT_SONG_BYPASS");
                        Theme::toggle("No Copy Mark", "creator.no_c_mark", "CREATOR/HACK_NO_C_MARK");
                        Theme::toggle("Verify Hack", "creator.verify_hack", "CREATOR/HACK_VERIFY_HACK");
                        Theme::toggle("Toolbox Button Bypass", "creator.toolbox_button_bypass", "CREATOR/HACK_TOOLBOX_BUTTON_BYPASS");
                    });
                }, [&] {
                    drawPanelCard("##cr_tools", "Editor Tools", dash::IconInterface, colW, [] {
                        Theme::toggle("Level Edit", "creator.level_edit", "CREATOR/HACK_LEVEL_EDIT");
                        Theme::toggle("Free Scroll", "creator.free_scroll", "CREATOR/HACK_FREE_SCROLL");
                        Theme::toggle("Hide Grid", "creator.hide_grid", "CREATOR/HACK_HIDE_GRID");
                        Theme::toggle("Hide UI", "creator.hide_ui", "CREATOR/HACK_HIDE_UI");
                        Theme::toggle("Smooth Editor Trail", "creator.smooth_editor_trail", "CREATOR/HACK_SMOOTH_EDITOR_TRAIL");
                    });
                });

                row([&] {
                    drawPanelCard("##cr_universal", "Universal", dash::IconCosmetic, colW, [this] {
                        drawUniversalWindow();
                    });
                }, [&] {
                    drawPanelCard("##cr_screenshot", "Screenshot", dash::IconMonitor, colW, [this] {
                        drawScreenshotWindow();
                    });
                });
                break;
            }
            case Section::Bypass: {
                row([&] {
                    drawPanelCard("##bp_unlocks", "Unlocks & Restrictions", dash::IconBypass, colW, [] {
                        Theme::toggle("Unlock Icons", "bypass.unlock_icons", "BYPASS/HACK_UNLOCK_ICONS");
                        Theme::toggle("Unlock Shops", "bypass.unlock_shops", "BYPASS/HACK_UNLOCK_SHOPS");
                        Theme::toggle("Unlock Vaults", "bypass.unlock_vaults", "BYPASS/HACK_UNLOCK_VAULTS");
                        Theme::toggle("Treasure Room", "bypass.treasure_room", "BYPASS/HACK_TREASURE_ROOM");
                        Theme::toggle("Main Levels", "bypass.main_levels", "BYPASS/HACK_MAIN_LEVELS");
                        Theme::toggle("Challenge Level", "bypass.challenge", "BYPASS/HACK_CHALLENGE");
                        Theme::toggle("Keymaster", "bypass.keymaster", "BYPASS/HACK_KEYMASTER");
                    });
                }, [&] {
                    drawPanelCard("##bp_text", "Text & Limits", dash::IconShield, colW, [] {
                        Theme::toggle("Slider Limit", "bypass.slider_limit", "BYPASS/HACK_SLIDER_LIMIT");
                        Theme::toggle("Text Length", "bypass.text_length", "BYPASS/HACK_TEXT_LENGTH");
                        Theme::toggle("Music Customiser", "bypass.music_unlocker", "BYPASS/HACK_MUSIC_UNLOCKER");
                    });
                });

                row([&] {
                    drawPanelCard("##bp_safety", "Cheat Safety", dash::IconShield, colW, [this] {
                        drawCheatSafetyWindow();
                    });
                }, [&] {
                    drawPanelCard("##bp_axis", "Axis Settings", dash::IconGear, colW, [this] {
                        drawAxisWindow();
                    });
                });
                break;
            }
            case Section::Interface: {
                row([&] {
                    drawPanelCard("##if_appearance", "Appearance", dash::IconInterface, colW, [] {
                        ImGui::TextDisabled("Accent Color");
                        struct Swatch { const char* name; ImU32 col; };
                        static const Swatch kSwatches[] = {
                            {"Cyan",    IM_COL32(0, 229, 255, 255)},
                            {"Violet",  IM_COL32(168, 85, 247, 255)},
                            {"Emerald", IM_COL32(0, 230, 118, 255)},
                            {"Rose",    IM_COL32(255, 59, 92, 255)},
                            {"Amber",   IM_COL32(255, 171, 0, 255)},
                            {"White",   IM_COL32(232, 232, 237, 255)},
                        };
                        auto curAcc = Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
                        for (int i = 0; i < 6; ++i) {
                            if (i > 0) ImGui::SameLine(0.0f, 7.0f);
                            ImVec2 sp = ImGui::GetCursorScreenPos();
                            bool clicked = ImGui::InvisibleButton(fmt::format("##sw{}", i).c_str(), ImVec2(24.0f, 24.0f));
                            ImDrawList* sdl = ImGui::GetWindowDrawList();
                            ImVec4 c = ImGui::ColorConvertU32ToFloat4(kSwatches[i].col);
                            bool selected = std::abs(c.x - curAcc[0]) < 0.03f &&
                                            std::abs(c.y - curAcc[1]) < 0.03f &&
                                            std::abs(c.z - curAcc[2]) < 0.03f;
                            sdl->AddRectFilled(sp, ImVec2(sp.x + 22.0f, sp.y + 22.0f), kSwatches[i].col, 7.0f);
                            if (selected) {
                                sdl->AddRect(ImVec2(sp.x - 1.0f, sp.y - 1.0f),
                                             ImVec2(sp.x + 23.0f, sp.y + 23.0f), IM_COL32(255, 255, 255, 255), 7.0f);
                            }
                            if (clicked) {
                                Config::get().setColor("home.theme.accent", {c.x, c.y, c.z, 1.0f});
                                Config::get().setColor("home.theme.title_accent", {c.x, c.y, c.z, 1.0f});
                                Config::get().markDirty();
                            }
                        }
                        ImGui::Spacing();
                        auto& acc = Config::get().refColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
                        if (ImGui::ColorEdit3("Accent", acc.data())) Config::get().markDirty();
                        auto& bg = Config::get().refColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
                        if (ImGui::ColorEdit3("Background", bg.data())) Config::get().markDirty();
                        Theme::toggle("Dark Text", "home.theme.dark_text");
                    });
                }, [&] {
                    drawPanelCard("##if_motion", "Motion & Feedback", dash::IconCosmetic, colW, [] {
                        Theme::spinnerInt("##if_anim", "Animation Speed", "ms", "home.anim_speed", 10, 0, 2000);
                        Theme::spinnerFloat("##if_scale", "Interface Scale", "x", "home.scale", 0.05f, 0.5f, 2.5f, "%.2f");
                        Theme::toggle("Auto Scale", "home.auto_scale", "HOME/SCALE/AUTO");
                    });
                });

                row([&] {
                    drawPanelCard("##if_window", "Window & Layout", dash::IconMonitor, colW, [] {
                        Theme::toggle("Show Bottom Bar", "interface.show_bottom_bar");
                        Theme::toggle("Indicator Dot", "home.indicator_dot", "HOME/DOT");
                        Theme::toggle("Floating Button", "home.floating_button");
                        Theme::toggle("Hide Endscreen Cheats", "interface.hide_endscreen_cheats", "INTERFACE/HACK_HIDE_ENDSCREEN_CHEATS");
                        Theme::toggle("Hide Endscreen Extras", "interface.hide_endscreen_extras", "INTERFACE/HACK_HIDE_ENDSCREEN_EXTRAS");
                        Theme::toggle("Hide Menu Snow", "interface.hide_menu_snow", "INTERFACE/HACK_HIDE_MENU_SNOW");
                        Theme::toggle("Hide Iconic on Pause", "interface.hide_pause_iconic", "INTERFACE/HACK_HIDE_PAUSE_ICONIC");
                        Theme::toggle("Hide RobsVault Shortcut", "interface.hide_robsvault", "INTERFACE/HACK_HIDE_ROBSVAULT");
                    });
                }, [&] {
                    drawPanelCard("##if_status", "Status HUD", dash::IconMonitor, colW, [this] {
                        drawStatusWindow();
                    });
                });

                if (!Config::get().getFavorites().empty()) {
                    drawPanelCard("##if_favs", "Favorites", dash::IconCosmetic, innerW, [this] {
                        drawFavoritesWindow();
                    });
                }
                break;
            }
            case Section::Keybinds: {
                drawPanelCard("##kb_global", "Global Shortcuts", dash::IconKeybind, innerW, [this, scale] {
                    float totalW = ImGui::GetContentRegionAvail().x;
                    float halfW = (totalW - 6.0f * scale) * 0.5f;
                    Theme::keybindBox("Alt Hotkey", "home.shortcut.alt", halfW);
                    ImGui::SameLine(0.0f, 6.0f * scale);
                    Theme::keybindBox("Icon Hotkey", "home.shortcut.iconic", halfW);
                    drawKeybindsWindow();
                });

                row([&] {
                    drawPanelCard("##kb_util", "Utilities", dash::IconGear, colW, [this] {
                        drawUtilityWindow();
                    });
                }, [&] {
                    drawPanelCard("##kb_axis", "Axis Settings", dash::IconGear, colW, [this] {
                        drawAxisWindow();
                    });
                });
                break;
            }
            default:
                break;
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void Menu::drawBotWindow() {
    float scale = dash::uiScale();
    float innerW = std::max(100.0f, ImGui::GetContentRegionAvail().x);
    float gap = 14.0f * scale;
    float colW = std::max(160.0f, (innerW - gap) * 0.5f);

    int& state = Config::get().refInt("replay.state", 0);
    auto& rt = hacks::getRuntimeState();

    std::function<void()> botTransport = [&] {
        drawPanelCard("##bot_transport", "Bot Mode & Transport", dash::IconBot, colW, [&] {
        Theme::splitRadioDots(
            "Record", state == 1, [&state] { state = (state == 1) ? 0 : 1; Config::get().markDirty(); },
            "Play", state == 2, [&state] { state = (state == 2) ? 0 : 2; Config::get().markDirty(); });

        auto& fname = Config::get().refString("replay.filename", "");
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x);
        if (ImGui::InputTextWithHint("##rep_fn", "Macro filename", &fname)) {
            Config::get().markDirty();
        }
        ImGui::PopItemWidth();

        Theme::submenuPopup("Load Saved", "rep_load_bot", [] {
            auto files = hacks::listReplays();
            if (files.empty()) {
                ImGui::TextDisabled("No saved macros");
            } else {
                for (auto const& f : files) {
                    if (ImGui::Selectable(f.c_str(), Config::get().getString("replay.filename", "") == f)) {
                        Config::get().setString("replay.filename", f);
                        hacks::loadReplay(f);
                        Config::get().markDirty();
                    }
                }
            }
        });

            ImGui::Spacing();
            const char* stateName = (state == 1) ? "Recording" : (state == 2 ? "Playing" : "Idle");
            ImGui::TextDisabled("State: %s  |  Inputs: %zu", stateName, rt.replayEvents.size());
        });
    };

    std::function<void()> botLibrary = [&] {
        drawPanelCard("##bot_library", "Macro Library", dash::IconList, colW, [this] {
        auto files = hacks::listReplays();
        ImGui::TextDisabled("%zu macro file%s", files.size(), files.size() == 1 ? "" : "s");
        Theme::submenuPopup("Saved Macros", "rep_library_bot", [] {
            auto all = hacks::listReplays();
            if (all.empty()) {
                ImGui::TextDisabled("No saved macros");
            } else {
                for (auto const& f : all) {
                    if (ImGui::Selectable(f.c_str(), Config::get().getString("replay.filename", "") == f)) {
                        Config::get().setString("replay.filename", f);
                        hacks::loadReplay(f);
                        Config::get().markDirty();
                    }
                }
            }
        });
        if (Theme::actionButton("Detect Macros", "Scan Geometry Dash and Geode folders for macros")) {
            m_detectedMacros = hacks::detectAllGameMacros();
            m_detectSearch.clear();
            m_openDetectPopup = true;
        }
        if (Theme::actionButton("Macro Studio", "Open the dedicated Macro Studio")) {
            toggle();
            MobileUI::get().openXdBotPopup();
        }
            Theme::splitButtons(
                "Delete", [] { hacks::deleteCurrentReplay(); }, "",
                "Folder", [] { hacks::openReplaysFolder(); }, "");
        });
    };

    ImGui::PushID("##bot_columns");
    twoColumnRow("##axis_bot_row", gap, botTransport, botLibrary);
    ImGui::PopID();

    drawPanelCard("##bot_accuracy", "Accuracy & Replay", dash::IconShield, innerW, [] {
        Theme::splitToggleButton("Auto-save", "replay.auto_save", "Save", [] {
            hacks::saveCurrentReplay(true);
        });
        Theme::toggle("Ignore Inputs", "replay.block_inputs");
        Theme::splitButtons(
            "Continue", [] { hacks::continueSavedReplay(); }, "",
            "Clear", [] { hacks::clearCurrentReplay(); }, "");
        Theme::toggleWithPopup("Accurate Percentage", "cosmetic.accurate_percentage", "COSMETIC/ACCURATE_PERCENTAGE/HACK_ACCURATE_PERCENTAGE", [] {
            Theme::toggle("Better Calculation", "cosmetic.accurate_percentage.better_calc");
            Theme::spinnerInt("##bot_acc_dec", "Decimals", "", "cosmetic.accurate_percentage.decimals", 1, 0, 8);
        });
        ImGui::TextDisabled("Playback restarts reload the current checkpoint set before resuming inputs.");
    });
}

void Menu::drawPanelByIndex(int panelIndex) {
    switch (panelIndex) {
        case 0:  drawAxisWindow(); break;
        case 1:  drawScreenshotWindow(); break;
        case 2:  drawBypassWindow(); break;
        case 3:  drawSpeedhackWindow(); break;
        case 4:  drawLevelWindow(); break;
        case 5:  drawUniversalWindow(); break;
        case 6:  drawCosmeticWindow(); break;
        case 7:  drawFavoritesWindow(); break;
        case 8:  drawCheatSafetyWindow(); break;
        case 9:  drawCreatorWindow(); break;
        case 10: drawInterfaceWindow(); break;
        case 11: drawDisplayWindow(); break;
        case 12: drawStatusWindow(); break;
        case 13: drawReplayWindow(); break;
        case 14: drawKeybindsWindow(); break;
        case 15: drawUtilityWindow(); break;
        case 16: drawBotWindow(); break;
        default: break;
    }
}

} // namespace axis::ui
