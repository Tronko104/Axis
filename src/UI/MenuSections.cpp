#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Hacks/FrameCounter.hpp"
#include "../Hacks/Hacks.hpp"

#include <fmt/format.h>
#include <Geode/Geode.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <array>
#include <vector>

namespace axis::ui {

using core::Config;

namespace {

ImU32 bucketColor(int idx) {
    static constexpr ImU32 kCols[9] = {
        IM_COL32(217, 102, 255, 255), // <=12f #D966FF
        IM_COL32(123, 123, 255, 255), // 8-10f #7B7BFF
        IM_COL32( 56, 182, 255, 255), // 6-8f  #38B6FF
        IM_COL32( 64, 240, 255, 255), // 5-6f  #40F0FF
        IM_COL32( 77, 255, 107, 255), // 4-5f  #4DFF6B
        IM_COL32(255, 228,  77, 255), // 3-4f  #FFE44D
        IM_COL32(255, 160,  51, 255), // 2-3f  #FFA033
        IM_COL32(255,  92,  77, 255), // 1-2f  #FF5C4D
        IM_COL32(255,  77, 136, 255), // 0-1f  #FF4D88
    };
    return kCols[std::clamp(idx, 0, 8)];
}

void drawSectionHeading(const char* text, float scale, float alpha) {
    ImFont* font = ImGui::GetFont();
    float sz = std::max(10.5f, ImGui::GetFontSize() * 0.84f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddText(
        font, sz, p, dash::withAlpha(dash::textDimCol(), alpha), text);
    ImGui::Dummy(ImVec2(10.0f, sz + 4.0f * scale));
}

bool quickChipsWrapRow(float maxWidth, float scale, float alpha) {
    struct ChipDef {
        const char* label;
        const char* key;
    };
    static const ChipDef kChips[] = {
        {"Noclip",            "level.noclip"},
        {"Speedhack",         "speedhack.enabled"},
        {"Safe Mode",         "cheat_safety.safe_mode"},
        {"StartPos Switcher", "level.startpos_switcher"},
        {"Hitboxes",          "level.show_hitboxes"},
        {"Practice Music",    "bypass.practice_music"},
        {"Trajectory",        "level.show_trajectory"},
    };

    bool anyClicked = false;
    float x = 0.0f;
    float gap = 8.0f * scale;
    for (int i = 0; i < 7; ++i) {
        float estW = ImGui::CalcTextSize(kChips[i].label).x + 34.0f * scale;
        if (i > 0) {
            if (x + gap + estW <= maxWidth) {
                ImGui::SameLine(0.0f, gap);
                x += gap;
            } else {
                x = 0.0f;
            }
        }
        anyClicked |= dash::quickChip(kChips[i].label, kChips[i].key, scale, alpha);
        x += estW;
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
    float pad = 20.0f * scale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(14.0f * scale, 12.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));

    ImGui::BeginChild("##axis_body", ImVec2(width, height), false,
                      ImGuiWindowFlags_AlwaysUseWindowPadding);

    float innerW = std::max(100.0f, ImGui::GetContentRegionAvail().x);
    float gap = 14.0f * scale;
    float colW = std::max(160.0f, (innerW - gap) * 0.5f);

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
            {16, "##s_fc",         "Frame Counter",     dash::IconPrecision},
        };

        std::vector<SearchPanelMeta> matched;
        for (auto const& sp : kSearchPanels) {
            if (probePanelMatches(sp.index)) {
                matched.push_back(sp);
            }
        }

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
            ImGui::BeginGroup();
            for (size_t i = 0; i < matched.size(); i += 2) {
                auto const& sp = matched[i];
                drawPanelCard(sp.id, sp.title, sp.icon, colW, [this, idx = sp.index] {
                    drawPanelByIndex(idx);
                });
            }
            ImGui::EndGroup();

            ImGui::SameLine(0.0f, gap);

            ImGui::BeginGroup();
            for (size_t i = 1; i < matched.size(); i += 2) {
                auto const& sp = matched[i];
                drawPanelCard(sp.id, sp.title, sp.icon, colW, [this, idx = sp.index] {
                    drawPanelByIndex(idx);
                });
            }
            ImGui::EndGroup();
        }
    } else {
        switch (m_section) {
            case Section::Home: {
                drawSectionHeading("QUICK ACCESS", scale, alpha);
                quickChipsWrapRow(innerW, scale, alpha);

                // Row 1: Noclip & Safety | Speed & Physics (HTML 2x2 grid top)
                ImGui::BeginGroup();
                drawPanelCard("##home_safety", "Noclip & Safety", dash::IconShield, colW, [] {
                    Theme::toggle("Noclip", "level.noclip", "LEVEL/NOCLIP");
                    Theme::toggle("Noclip Accuracy", "status.noclip_accuracy", "STATUS/NOCLIP_ACCURACY");
                    Theme::toggle("Safe Mode", "cheat_safety.safe_mode", "CHEAT_SAFETY/SAFE_MODE");
                    Theme::toggle("Auto Safe Mode", "cheat_safety.auto_safe_mode", "CHEAT_SAFETY/AUTO_SAFE_MODE");
                });
                drawPanelCard("##home_visuals", "Visuals", dash::IconCosmetic, colW, [] {
                    Theme::toggle("Show Hitboxes", "level.show_hitboxes", "LEVEL/SHOW_HITBOXES");
                    Theme::toggle("Hitbox Trail", "level.show_hitboxes_trail", "LEVEL/SHOW_HITBOXES_TRAIL");
                    Theme::toggle("Show Trajectory", "level.show_trajectory", "LEVEL/SHOW_TRAJECTORY");
                    Theme::toggle("Hide Particles", "cosmetic.no_particles", "COSMETIC/NO_PARTICLES");
                });
                ImGui::EndGroup();

                ImGui::SameLine(0.0f, gap);

                ImGui::BeginGroup();
                drawPanelCard("##home_speed", "Speed & Physics", dash::IconSpeed, colW, [] {
                    Theme::spinnerToggleFloat(
                        "Speed", "x", "speedhack.speed",
                        0.05f, 0.0f, 1000.0f, "%.2f",
                        "Speedhack", "speedhack.enabled", "SPEEDHACK/ENABLED");
                    Theme::spinnerToggleInt(
                        "Physics TPS", " TPS", "display.tps",
                        10, 1, 2400,
                        "Physics TPS Bypass", "display.tps.enabled", "BYPASS/PHYSICS_BYPASS");
                    Theme::toggle("Frame Stepper", "level.frame_stepper", "LEVEL/FRAME_STEPPER");
                });
                drawPanelCard("##home_hud", "Status HUD", dash::IconMonitor, colW, [] {
                    Theme::toggle("FPS Counter", "status.fps", "STATUS/FPS");
                    Theme::toggle("CPS Counter", "status.cps", "STATUS/CPS");
                    Theme::toggle("Best Run", "status.best_run", "STATUS/BEST_RUN");
                    Theme::toggle("Cheat Indicator", "status.cheat_indicator", "STATUS/CHEAT_INDICATOR");
                });
                ImGui::EndGroup();

                if (!Config::get().getFavorites().empty()) {
                    drawPanelCard("##home_favs", "Pinned Favorites", dash::IconCosmetic, innerW, [this] {
                        drawFavoritesWindow();
                    });
                }
                break;
            }
            case Section::Gameplay: {
                ImGui::BeginGroup();
                drawPanelCard("##gp_level", "Gameplay & Level", dash::IconPlay, colW, [this] {
                    drawLevelWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##gp_replay", "Replay Bot", dash::IconReplay, colW, [this] {
                    drawReplayWindow();
                });
                drawPanelCard("##gp_safety", "Cheat Safety", dash::IconShield, colW, [this] {
                    drawCheatSafetyWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Speedhack: {
                ImGui::BeginGroup();
                drawPanelCard("##sp_speed", "Speedhack", dash::IconSpeed, colW, [this] {
                    drawSpeedhackWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##sp_disp", "Display & Physics", dash::IconMonitor, colW, [this] {
                    drawDisplayWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Cosmetic: {
                ImGui::BeginGroup();
                drawPanelCard("##cos_main", "Cosmetic", dash::IconCosmetic, colW, [this] {
                    drawCosmeticWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##cos_shot", "Screenshot Tools", dash::IconMonitor, colW, [this] {
                    drawScreenshotWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Creator: {
                ImGui::BeginGroup();
                drawPanelCard("##cr_main", "Creator Tools", dash::IconCreator, colW, [this] {
                    drawCreatorWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##cr_univ", "Universal", dash::IconCosmetic, colW, [this] {
                    drawUniversalWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Bypass: {
                ImGui::BeginGroup();
                drawPanelCard("##bp_main", "Bypass", dash::IconBypass, colW, [this] {
                    drawBypassWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##bp_safety", "Cheat Safety", dash::IconShield, colW, [this] {
                    drawCheatSafetyWindow();
                });
                drawPanelCard("##bp_axis", "Axis Settings", dash::IconGear, colW, [this] {
                    drawAxisWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Interface: {
                ImGui::BeginGroup();
                drawPanelCard("##if_status", "Status HUD", dash::IconMonitor, colW, [this] {
                    drawStatusWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##if_ui", "Interface", dash::IconInterface, colW, [this] {
                    drawInterfaceWindow();
                });
                drawPanelCard("##if_favs", "Favorites", dash::IconCosmetic, colW, [this] {
                    drawFavoritesWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::Keybinds: {
                ImGui::BeginGroup();
                drawPanelCard("##kb_main", "Keybinds", dash::IconKeybind, colW, [this] {
                    drawKeybindsWindow();
                });
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, gap);
                ImGui::BeginGroup();
                drawPanelCard("##kb_util", "Utilities", dash::IconGear, colW, [this] {
                    drawUtilityWindow();
                });
                ImGui::EndGroup();
                break;
            }
            case Section::FrameCounter: {
                drawFrameCounterSection(colW, gap, scale, alpha);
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

void Menu::drawFrameCounterSection(float colW, float gap, float scale, float alpha) {
    auto st = hacks::frame_counter::getStatus();
    if (st.analyzing) {
        hacks::frame_counter::stepAnalysis();
        st = hacks::frame_counter::getStatus();
    }

    static std::string s_selectedMacro;
    static std::string s_saveName;

    ImGui::BeginGroup();
    drawPanelCard("##fc_studio", "Showcase Studio & Macros", dash::IconPrecision, colW, [&] {
        // Status pill row
        bool playing = st.playbackActive && (Config::get().getInt("replay.state", 0) == 2);
        ImVec4 stCol = st.analyzing ? dash::col4(dash::kColWarning)
                     : (playing ? dash::col4(dash::kColSuccess)
                                : (st.playbackActive ? dash::col4(dash::accentCol())
                                                     : dash::col4(dash::textDimCol())));
        const char* stLbl = st.analyzing ? "ANALYZING"
                          : (playing ? "PLAYING"
                                     : (st.playbackActive ? "READY" : "IDLE"));
        ImGui::TextColored(stCol, "[%s]", stLbl);
        ImGui::SameLine();
        ImGui::TextWrapped("%s", st.statusText.empty() ? "Select a saved macro and click Create Showcase." : st.statusText.c_str());
        ImGui::Spacing();

        auto macros = hacks::listReplays();
        if (s_selectedMacro.empty()) {
            std::string cur = Config::get().getString("replay.filename", "");
            if (!cur.empty() && std::find(macros.begin(), macros.end(), cur) != macros.end()) {
                s_selectedMacro = cur;
            } else if (!macros.empty()) {
                s_selectedMacro = macros.front();
            }
        } else if (!macros.empty() && std::find(macros.begin(), macros.end(), s_selectedMacro) == macros.end()) {
            s_selectedMacro = macros.front();
        }

        ImGui::TextColored(dash::col4(dash::textDimCol()), "1. Saved Macros (%zu)", macros.size());
        ImGui::PushStyleColor(ImGuiCol_ChildBg, dash::col4(dash::withAlpha(dash::bgCol(), alpha)));
        ImGui::BeginChild("##fc_macros_list", ImVec2(0.0f, 112.0f * scale), true);
        if (macros.empty()) {
            ImGui::TextDisabled("No saved macros. Record one in Gameplay -> Replay Bot.");
        } else {
            for (auto const& m : macros) {
                bool sel = (m == s_selectedMacro);
                if (ImGui::Selectable(m.c_str(), sel)) {
                    s_selectedMacro = m;
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        if (Theme::actionButton(st.analyzing ? "Cancel Analysis" : "Create Showcase")) {
            if (st.analyzing) {
                hacks::frame_counter::cancelAnalysis();
            } else {
                hacks::frame_counter::analyzeMacroByName(s_selectedMacro);
            }
        }

        Theme::splitButtons(
            playing ? "Stop Counter" : "Play Counter", [&] {
                if (playing) {
                    Config::get().setInt("replay.state", 0);
                    Config::get().markDirty();
                    hacks::frame_counter::stopPlaybackCounter();
                } else if (!st.activePlaybackName.empty()) {
                    hacks::frame_counter::loadPlayback(st.activePlaybackName, true, false);
                } else if (st.ready) {
                    Config::get().setInt("replay.state", 2);
                    Config::get().markDirty();
                } else {
                    hacks::showQuickToast("Create or select a Showcase first", hacks::ToastIcon::Info, 0.8f);
                }
            }, "",
            "Save Showcase...", [&] {
                s_saveName = hacks::frame_counter::getActivePlaybackName();
                if (s_saveName.empty()) s_saveName = s_selectedMacro.empty() ? "showcase" : s_selectedMacro;
                ImGui::OpenPopup("##fc_save_pop");
            }, ""
        );

        if (ImGui::BeginPopup("##fc_save_pop")) {
            ImGui::Text("Save Showcase As:");
            ImGui::SetNextItemWidth(200.0f * scale);
            bool enter = ImGui::InputText("##fc_sname", &s_saveName, ImGuiInputTextFlags_EnterReturnsTrue);
            if (ImGui::Button("Save") || enter) {
                if (!s_saveName.empty()) {
                    hacks::frame_counter::saveCurrentPlayback(s_saveName, true);
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        ImGui::Spacing();
        auto pbs = hacks::frame_counter::listPlaybacks();
        std::string activeName = hacks::frame_counter::getActivePlaybackName();
        ImGui::TextColored(dash::col4(dash::textDimCol()), "2. Showcases (%zu)", pbs.size());
        ImGui::PushStyleColor(ImGuiCol_ChildBg, dash::col4(dash::withAlpha(dash::bgCol(), alpha)));
        ImGui::BeginChild("##fc_pb_list", ImVec2(0.0f, 132.0f * scale), true);
        if (pbs.empty()) {
            ImGui::TextDisabled("No showcases yet. Analyze a macro above.");
        } else {
            for (auto const& pb : pbs) {
                bool isAct = (pb.name == activeName && st.playbackActive);
                std::string rowLbl = fmt::format("{}{}  ({} trk, {:.1f}%)",
                    pb.savedToDisk ? "" : "[Session] ",
                    pb.name, pb.trackedCount, pb.rawPrecision);
                ImGui::PushID(pb.name.c_str());
                float rowW = ImGui::GetContentRegionAvail().x;
                if (ImGui::Selectable(rowLbl.c_str(), isAct, 0, ImVec2(std::max(40.0f, rowW - 36.0f * scale), 0.0f))) {
                    hacks::frame_counter::loadPlayback(pb.name, true, true);
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Del")) {
                    hacks::frame_counter::deletePlayback(pb.name);
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    });
    ImGui::EndGroup();

    ImGui::SameLine(0.0f, gap);

    ImGui::BeginGroup();
    drawPanelCard("##fc_settings", "Counter Settings & Telemetry", dash::IconInterface, colW, [&] {
        Theme::toggle("World Markers", "frame_counter.world_markers");
        if (Theme::toggle("Include Releases", "frame_counter.include_releases")) {
            hacks::frame_counter::onSettingsChanged();
        }
        Theme::toggle("Bell SFX", "frame_counter.sfx_enabled");

        if (Theme::spinnerFloat("##fc_scale", "HUD Scale", "x", "frame_counter.hud_scale", 0.05f, 0.50f, 2.00f, "%.2f")) {
            hacks::frame_counter::onSettingsChanged();
        }
        Theme::spinnerFloat("##fc_opac", "HUD Opacity", "", "frame_counter.hud_opacity", 0.05f, 0.0f, 1.0f, "%.2f");
        Theme::spinnerFloat("##fc_vol", "SFX Volume", "", "frame_counter.sfx_volume", 0.05f, 0.0f, 1.0f, "%.2f");

        Theme::splitButtons(
            "Test 0-1f Bell", [] { hacks::frame_counter::previewBucketSfx(8); }, "",
            "Reload SFX", [] { hacks::frame_counter::reloadSfx(); }, ""
        );
        if (Theme::actionButton("Open SFX Folder")) {
            hacks::frame_counter::openSfxFolder();
        }

        ImGui::Spacing();
        auto stats = st.playbackActive ? hacks::frame_counter::getLiveRunStats()
                                       : hacks::frame_counter::getCachedMacroStats();
        ImGui::TextColored(dash::col4(dash::textDimCol()), "Precision Telemetry (%d tracked)", stats.analyzedCount);
        ImGui::TextColored(dash::col4(dash::accentCol()), "Raw Precision: %.2f%%   |   With Nerves: %.2f%%",
                           stats.rawPrecision, stats.withNerves);

        int maxCount = 1;
        for (int c : stats.bucketCounts) {
            maxCount = std::max(maxCount, c);
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float availW = ImGui::GetContentRegionAvail().x;
        for (int b = hacks::kBucketCount - 1; b >= 0; --b) {
            const char* lbl = hacks::frame_counter::bucketLongLabel(b);
            int cnt = stats.bucketCounts[b];
            ImVec2 rowPos = ImGui::GetCursorScreenPos();
            float rH = 18.0f * scale;
            ImU32 bCol = bucketColor(b);

            dl->AddCircleFilled(ImVec2(rowPos.x + 6.0f * scale, rowPos.y + rH * 0.5f), 4.0f * scale, bCol, 10);
            dl->AddText(ImVec2(rowPos.x + 16.0f * scale, rowPos.y + (rH - ImGui::GetTextLineHeight()) * 0.5f),
                        dash::textCol(), lbl);

            float barX = rowPos.x + 92.0f * scale;
            float barW = std::max(30.0f, availW - 134.0f * scale);
            float barH = 6.0f * scale;
            float barY = rowPos.y + (rH - barH) * 0.5f;
            dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barW, barY + barH), dash::borderCol(), 3.0f);
            if (cnt > 0) {
                float fill = std::clamp(static_cast<float>(cnt) / static_cast<float>(maxCount), 0.04f, 1.0f);
                dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barW * fill, barY + barH), bCol, 3.0f);
            }

            std::string cStr = fmt::format("{}", cnt);
            ImVec2 cSz = ImGui::CalcTextSize(cStr.c_str());
            dl->AddText(ImVec2(rowPos.x + availW - cSz.x, rowPos.y + (rH - ImGui::GetTextLineHeight()) * 0.5f),
                        cnt > 0 ? bCol : dash::textDimCol(), cStr.c_str());
            ImGui::Dummy(ImVec2(availW, rH + 2.0f * scale));
        }
    });
    ImGui::EndGroup();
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
        case 16: {
            Theme::toggle("World Markers", "frame_counter.world_markers");
            if (Theme::toggle("Include Releases", "frame_counter.include_releases")) {
                hacks::frame_counter::onSettingsChanged();
            }
            Theme::toggle("Bell SFX", "frame_counter.sfx_enabled");
            if (Theme::spinnerFloat("##fc_s", "HUD Scale", "x", "frame_counter.hud_scale", 0.05f, 0.50f, 2.00f, "%.2f")) {
                hacks::frame_counter::onSettingsChanged();
            }
            Theme::spinnerFloat("##fc_o", "HUD Opacity", "", "frame_counter.hud_opacity", 0.05f, 0.0f, 1.0f, "%.2f");
            Theme::spinnerFloat("##fc_v", "SFX Volume", "", "frame_counter.sfx_volume", 0.05f, 0.0f, 1.0f, "%.2f");
            break;
        }
        default: break;
    }
}

} // namespace axis::ui
