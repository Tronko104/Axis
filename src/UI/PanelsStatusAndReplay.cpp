#include "Menu.hpp"
#include "MobileUI.hpp"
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
#include <cctype>
#include <cmath>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;
using axis::core::Localisation;

namespace axis::ui {

// 6. Status HUD
void Menu::drawStatusWindow() {
    Theme::submenuPopup("Field Formatting", "status_fields", [] {
        for (int i = 1; i <= 24; ++i) {
            auto& lineStr = Config::get().refString(fmt::format("status.field.{}", i), "");
            if (ImGui::InputText(fmt::format("Status Line {}", i).c_str(), &lineStr)) {
                Config::get().markDirty();
            }
        }
    });

    static const char* fonts[] = {"Big Font", "Chat Font", "Gold Font"};
    int fIdx = std::clamp(Config::get().getInt("status.font", 0), 0, 2);
    std::string fontLabel = fmt::format("Font: {}", fonts[fIdx]);
    Theme::submenuPopup(fontLabel.c_str(), "status_font", [] {
        int& f = Config::get().refInt("status.font", 0);
        for (int i = 0; i < 3; ++i) {
            if (ImGui::RadioButton(fonts[i], f == i)) { f = i; Config::get().markDirty(); }
        }
    });

    float totalW = ImGui::GetContentRegionAvail().x;
    float halfW = (totalW - 2.0f) * 0.5f;
    Theme::spinnerFloat("##st_scale", "Scale", "x", "status.scale", 0.05f, 0.2f, 3.0f, "%.2f", halfW);
    ImGui::SameLine(0.0f, 2.0f);
    Theme::spinnerFloat("##st_opac", "Opacity", "x", "status.opacity", 0.05f, 0.05f, 1.0f, "%.2f", halfW);

    Theme::toggle("Hide Status", "status.hide");
    Theme::toggle("Hide Recording Label", "status.hide_recording_label");

    auto statusItem = [](const char* label, const std::string& key, std::function<void()> extra = nullptr, bool hasUnits = true) {
        Theme::toggleWithPopup(label, key, "", [key, extra, hasUnits] {
            static const char* positions[] = {
                "Top-left", "Top-right", "Bottom-left", "Bottom-right",
                "Top-centre", "Bottom-centre", "Center-left", "Center-right", "Centre"
            };
            static constexpr int kGridPos[9] = {0, 4, 1, 6, 8, 7, 2, 5, 3};
            static const char* kShort[9] = {"TL", "TC", "TR", "CL", "C", "CR", "BL", "BC", "BR"};
            int& pos = Config::get().refInt(key + ".pos", 0);
            if (pos < 0 || pos > 8) pos = 0;

            ImGui::TextDisabled("Position: %s", positions[pos]);
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    int idx = r * 3 + c;
                    int target = kGridPos[idx];
                    bool active = (pos == target);
                    if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_CheckMark));
                    if (ImGui::Button(fmt::format("{}##{}_{}", kShort[idx], key, target).c_str(), ImVec2(42.0f, 0.0f))) {
                        pos = target;
                        Config::get().markDirty();
                    }
                    if (active) ImGui::PopStyleColor();
                    if (c < 2) ImGui::SameLine(0.0f, 3.0f);
                }
            }

            int& ord = Config::get().refInt(key + ".order", 0);
            if (ImGui::Button(fmt::format("Up##ord_up_{}", key).c_str(), ImVec2(46.0f, 0.0f))) {
                ord = std::clamp(ord - 1, -50, 50);
                Config::get().markDirty();
            }
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::Text("#%d", ord);
            ImGui::SameLine(0.0f, 4.0f);
            if (ImGui::Button(fmt::format("Down##ord_dn_{}", key).c_str(), ImVec2(46.0f, 0.0f))) {
                ord = std::clamp(ord + 1, -50, 50);
                Config::get().markDirty();
            }

            static const char* aligns[] = {"Auto", "Left", "Center", "Right"};
            int& alignMode = Config::get().refInt(key + ".align", 0);
            if (alignMode < 0 || alignMode > 3) alignMode = 0;
            Theme::submenuPopup(fmt::format("Text Align: {}", aligns[alignMode]).c_str(), fmt::format("aln_{}", key).c_str(), [&alignMode] {
                for (int i = 0; i < 4; ++i) {
                    if (ImGui::Selectable(aligns[i], alignMode == i)) {
                        alignMode = i;
                        Config::get().markDirty();
                    }
                }
            });

            if (hasUnits) {
                Theme::toggle("Show Units", key + ".units");
            }
            if (extra) {
                extra();
            }
        });
    };

    statusItem("Message", "status.message", [] {
        auto& msg = Config::get().refString("status.message.text", "Axis");
        if (ImGui::InputText("Message", &msg)) {
            Config::get().markDirty();
        }
    }, false);
    statusItem("Testmode", "status.testmode", nullptr, false);
    statusItem("Cheat Indicator", "status.cheat_indicator", [] {
        Theme::toggle("Hide when Legit", "status.cheat_indicator.hide_legit");
    }, false);
    statusItem("FPS Counter", "status.fps");
    statusItem("CPS Counter", "status.cps", [] {
        Theme::toggle("Show Max", "status.cps.max");
        Theme::toggle("Show Total", "status.cps.total");
        ImGui::TextDisabled("Max CPS and Total clicks reset on every attempt.");
    });
    statusItem("Best Run", "status.best_run", [] {
        Theme::toggle("Accurate Percentage", "status.best_run.accurate");
        Theme::toggle("Only from Current %", "status.best_run.only_current");
    });
    statusItem("Noclip Accuracy", "status.noclip_accuracy", [] {
        Theme::toggle("Only in Noclip", "status.noclip_accuracy.noclip_only");
        Theme::toggle("Show prefix", "status.noclip_accuracy.prefix");
    });
    statusItem("Noclip Deaths", "status.noclip_deaths", [] {
        Theme::toggle("Only in Noclip", "status.noclip_deaths.noclip_only");
    });
    statusItem("Attempts", "status.attempts");
    statusItem("Jumps", "status.jumps");
    statusItem("Percentage", "status.percentage");
    statusItem("Level Time", "status.level_time");
    statusItem("Session Time", "status.session_time", nullptr, false);
    statusItem("Clock", "status.clock", [] {
        Theme::toggle("12-hour", "status.clock.twelve_hour");
    }, false);
    statusItem("Frame Counter", "status.frame");
    statusItem("Position", "status.position", nullptr, false);
    statusItem("Velocity", "status.velocity", nullptr, false);
    statusItem("Dead", "status.dead", nullptr, false);
    statusItem("Replay State", "status.replay_state", nullptr, false);
}

// 7. Replay
void Menu::drawReplayWindow() {
    int& state = Config::get().refInt("replay.state", 0);
    Theme::splitRadioDots(
        "Record", state == 1, [&state] { state = (state == 1) ? 0 : 1; Config::get().markDirty(); },
        "Play",   state == 2, [&state] { state = (state == 2) ? 0 : 2; Config::get().markDirty(); }
    );

    auto& fname = Config::get().refString("replay.filename", "");
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::InputTextWithHint("##rep_fn", "Filename", &fname)) {
        Config::get().markDirty();
    }
    ImGui::PopItemWidth();

    Theme::submenuPopup("Load Saved", "rep_load", [] {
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

    Theme::splitToggleButton("Auto-save", "replay.auto_save", "Save", [] {
        hacks::saveCurrentReplay(true);
    });
    Theme::toggle("Ignore Inputs", "replay.block_inputs");
    Theme::splitButtons(
        "Continue", [] { hacks::continueSavedReplay(); }, "",
        "Clear",    [] { hacks::clearCurrentReplay(); }, ""
    );
    Theme::splitButtons(
        "Delete",   [] { hacks::deleteCurrentReplay(); }, "",
        "Folder",   [] { hacks::openReplaysFolder(); }, ""
    );
    if (Theme::actionButton("Detect Macros", "Scan Geometry Dash & Geode folders and choose which macro to import")) {
        m_detectedMacros = hacks::detectAllGameMacros();
        m_detectSearch.clear();
        m_openDetectPopup = true;
    }
    if (Theme::actionButton("Macro Studio", "Open the dedicated Macro Studio popup")) {
        toggle();
        MobileUI::get().openXdBotPopup();
    }
}

void Menu::drawDetectMacrosPopup(float effectiveScale) {
    if (m_openDetectPopup) {
        ImGui::OpenPopup("Detected Macros##detect_macros_popup");
        m_openDetectPopup = false;
    }

    auto& io = ImGui::GetIO();
    ImVec2 center(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    float modalW = std::clamp(580.0f * effectiveScale, 360.0f, std::max(380.0f, io.DisplaySize.x * 0.88f));
    float modalH = std::clamp(440.0f * effectiveScale, 280.0f, std::max(300.0f, io.DisplaySize.y * 0.82f));
    ImGui::SetNextWindowSize(ImVec2(modalW, modalH), ImGuiCond_Appearing);

    auto cTitle = Config::get().getColor("home.theme.title_accent", {0.0f, 0.898f, 1.0f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, ImVec4(cTitle[0] * 0.85f, cTitle[1] * 0.85f, cTitle[2] * 0.85f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.06f, 0.06f, 0.08f, 0.98f));

    bool open = true;
    if (ImGui::BeginPopupModal("Detected Macros##detect_macros_popup", &open, ImGuiWindowFlags_NoSavedSettings)) {
        float refreshW = 78.0f * effectiveScale;
        float searchW = std::max(120.0f, ImGui::GetContentRegionAvail().x - refreshW - ImGui::GetStyle().ItemSpacing.x);
        ImGui::PushItemWidth(searchW);
        ImGui::InputTextWithHint("##detect_search", "Filter by macro name, bot, or level...", &m_detectSearch);
        ImGui::PopItemWidth();
        ImGui::SameLine();
        if (ImGui::Button("Refresh", ImVec2(refreshW, 0.0f))) {
            m_detectedMacros = hacks::detectAllGameMacros();
        }

        ImGui::TextDisabled("Select a macro to import into Axis (.cml, .gdr, .gdr2, .slc, .pf, .json, .txt)");
        ImGui::Separator();

        auto icContains = [](std::string const& hay, std::string const& needle) -> bool {
            if (needle.empty()) return true;
            auto it = std::search(
                hay.begin(), hay.end(),
                needle.begin(), needle.end(),
                [](unsigned char a, unsigned char b) {
                    return std::tolower(a) == std::tolower(b);
                }
            );
            return it != hay.end();
        };

        float footerH = ImGui::GetFrameHeightWithSpacing() + 8.0f * effectiveScale;
        if (ImGui::BeginChild("##detect_list", ImVec2(0.0f, -footerH), ImGuiChildFlags_None, ImGuiWindowFlags_None)) {
            int shown = 0;
            for (size_t i = 0; i < m_detectedMacros.size(); ++i) {
                auto const& entry = m_detectedMacros[i];
                if (!m_detectSearch.empty() &&
                    !icContains(entry.displayName, m_detectSearch) &&
                    !icContains(entry.botTag, m_detectSearch) &&
                    !icContains(entry.levelName, m_detectSearch) &&
                    !icContains(entry.fileName, m_detectSearch)) {
                    continue;
                }
                shown++;
                ImGui::PushID(static_cast<int>(i));

                float btnW = 104.0f * effectiveScale;
                float rowAvail = ImGui::GetContentRegionAvail().x;
                float textMaxW = std::max(100.0f, rowAvail - btnW - 12.0f * effectiveScale);

                std::string badges;
                if (entry.isAutosave) badges += " [Autosave]";
                if (entry.alreadyImported) badges += " [In Library]";

                ImGui::BeginGroup();
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textMaxW);
                ImGui::TextColored(ImVec4(cTitle[0], cTitle[1], cTitle[2], 1.0f), "[%s]", entry.botTag.c_str());
                ImGui::SameLine();
                ImGui::TextUnformatted((entry.displayName + badges).c_str());

                std::string sub = fmt::format("{} inputs", entry.inputCount);
                if (!entry.levelName.empty()) {
                    sub += fmt::format("  |  {}", entry.levelName);
                }
                if (!entry.fileName.empty() && entry.fileName != entry.displayName) {
                    sub += fmt::format("  |  {}", entry.fileName);
                }
                ImGui::TextDisabled("%s", sub.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndGroup();

                ImGui::SameLine(std::max(0.0f, rowAvail - btnW));
                const char* btnLabel = entry.alreadyImported ? "Load / Re-import" : "Import & Load";
                if (ImGui::Button(btnLabel, ImVec2(btnW, 30.0f * effectiveScale))) {
                    if (hacks::importDetectedMacro(entry, "", true, true)) {
                        m_detectedMacros = hacks::detectAllGameMacros();
                    }
                }
                if (ImGui::IsItemHovered() && !entry.filePath.empty()) {
                    ImGui::SetTooltip("%s", entry.filePath.c_str());
                }

                ImGui::Separator();
                ImGui::PopID();
            }

            if (m_detectedMacros.empty()) {
                ImGui::Spacing();
                ImGui::TextDisabled("No external macros found in Geometry Dash / Geode folders.");
                ImGui::TextDisabled("Supported: .cml, .gdr, .gdr2, .gdr.json, .slc, .pf, .mhr, .echo, .ybot, .txt");
            } else if (shown == 0) {
                ImGui::Spacing();
                ImGui::TextDisabled("No macros match the current filter.");
            }
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::TextDisabled("Found %zu macro(s)", m_detectedMacros.size());
        float closeW = 86.0f * effectiveScale;
        ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionAvail().x - closeW + ImGui::GetCursorPosX()));
        if (ImGui::Button("Close", ImVec2(closeW, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::PopStyleColor(2);
}

// 8. Favorites (right-click any toggle to pin/unpin)
void Menu::drawFavoritesWindow() {
    auto favs = Config::get().getFavorites(); // copy so unpinning inside loop is safe
    if (favs.empty()) {
        ImGui::TextDisabled("Right-click any hack");
        ImGui::TextDisabled("to save it here.");
        return;
    }
    for (auto const& fav : favs) {
        Theme::toggle(fav.label.c_str(), fav.key);
    }
}

} // namespace axis::ui
