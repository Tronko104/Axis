#include "Menu.hpp"
#include "DashboardUI.hpp"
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
#include <cctype>
#include <cmath>
#include <string>

namespace axis::ui {

using core::Config;

namespace {

struct SectionMeta {
    Menu::Section sec;
    const char* rail;
    const char* title;
    const char* sub;
    int icon;
};

static const SectionMeta kSections[] = {
    { Menu::Section::Home,      "Home",     "Home",             "Quick access and core controls",       dash::IconHome },
    { Menu::Section::Gameplay,  "Play",     "Gameplay",         "Safety, practice and collisions",     dash::IconPlay },
    { Menu::Section::Speedhack, "Speed",    "Speedhack",        "Speed, TPS and Frame Stepper",        dash::IconSpeed },
    { Menu::Section::Bot,       "Bot",      "Bot & Macros",     "Recording, replay and library",       dash::IconBot },
    { Menu::Section::Cosmetic,  "Look",     "Cosmetic",         "Visual cleanup and player style",      dash::IconCosmetic },
    { Menu::Section::Creator,   "Edit",     "Creator",          "Editor tools and limits",             dash::IconCreator },
    { Menu::Section::Bypass,    "Bypass",   "Bypass",           "Client unlocks and limits",           dash::IconBypass },
    { Menu::Section::Interface, "UI",       "Interface",        "Theme, animations and HUD",           dash::IconInterface },
    { Menu::Section::Keybinds,  "Controls", "Controls",         "Shortcuts, HUD and overlays",         dash::IconKeybind },
};

constexpr int kSectionCount = static_cast<int>(sizeof(kSections) / sizeof(kSections[0]));

SectionMeta const& sectionMeta(Menu::Section sec) {
    for (auto const& meta : kSections) {
        if (meta.sec == sec) return meta;
    }
    return kSections[0];
}

bool containsNoCase(std::string const& hay, std::string const& needle) {
    if (needle.empty()) return true;
    std::string h;
    std::string n;
    h.reserve(hay.size());
    n.reserve(needle.size());
    for (unsigned char c : hay) h.push_back(static_cast<char>(std::tolower(c)));
    for (unsigned char c : needle) n.push_back(static_cast<char>(std::tolower(c)));
    return h.find(n) != std::string::npos;
}

struct CatalogEntry {
    char const* label;
    char const* key;
    char const* desc;
};

static const CatalogEntry kCatalog[] = {
    {"Noclip", "level.noclip", "Ignore lethal collisions"},
    {"Noclip Limits", "level.noclip_limits", "Automatic reset on limits"},
    {"Show Hitboxes", "level.show_hitboxes", "Solid and hazard collisions"},
    {"Hitboxes on Death", "level.show_hitboxes_on_death", "Hitboxes at the death frame"},
    {"Hitbox Trail", "level.show_hitboxes_trail", "Persistent hitbox trail"},
    {"Show Layout", "level.show_layout", "Level without decorations"},
    {"Show Trajectory", "level.show_trajectory", "Wave and ship trajectory"},
    {"Click Between Frames", "level.cbf", "Input sub-tick"},
    {"Frame Stepper", "level.frame_stepper", "Step one frame at a time"},
    {"StartPos Switcher", "level.startpos_switcher", "Cycle through StartPos"},
    {"Smart StartPos", "level.smart_startpos", "Restore gamemode and speed"},
    {"Practice Music", "level.practice_music", "Original song in Practice"},
    {"Auto Clicker", "level.auto_clicker", "Timed automatic clicks"},
    {"Auto Kill", "level.auto_kill", "Reset at a percentage"},
    {"Speedhack", "speedhack.enabled", "Engine speed multiplier"},
    {"Speedhack Audio", "speedhack.audio", "Sync FMOD pitch"},
    {"Gameplay Only", "speedhack.gameplay_only", "Only during gameplay"},
    {"TPS Bypass", "display.physics_tps", "Physics tickrate override"},
    {"Lock Delta", "display.lock_delta", "Stable physics delta"},
    {"Block Inputs", "replay.block_inputs", "Ignore input during playback"},
    {"Allow Randomness", "replay.allow_randomness", "Allow physics variance"},
    {"Auto-Save Macro", "replay.auto_save", "Save when recording ends"},
    {"Solid Wave Trail", "cosmetic.solid_wave_trail", "Solid wave trail"},
    {"No Wave Trail", "cosmetic.no_wave_trail", "Remove the wave trail"},
    {"No Particles", "cosmetic.no_particles", "Remove particles"},
    {"No Glow", "cosmetic.no_glow", "Remove glow"},
    {"No Pulse", "cosmetic.no_pulse", "Disable pulsing"},
    {"No Shaders", "cosmetic.no_shaders", "Disable shaders"},
    {"Hide Player", "cosmetic.hide_player", "Hide the player"},
    {"Accurate Percentage", "cosmetic.accurate_percentage", "Accurate percentage"},
    {"Copy Hack", "creator.copy_hack", "Copy online levels"},
    {"Verify Hack", "creator.verify_hack", "Publish without verifying"},
    {"Level Edit", "creator.level_edit", "Edit online levels"},
    {"Custom Object Bypass", "creator.custom_object_bypass", "No custom object limit"},
    {"Free Scroll", "creator.free_scroll", "Scroll past the canvas"},
    {"Hide Grid", "creator.hide_grid", "Hide the editor grid"},
    {"Smooth Editor Trail", "creator.smooth_editor_trail", "Smooth trail in editor"},
    {"Unlock Icons", "bypass.unlock_icons", "Unlock icons and colours"},
    {"Main Levels", "bypass.main_levels", "Unlock official levels"},
    {"Slider Limit", "bypass.slider_limit", "Values past the scale"},
    {"Text Length", "bypass.text_length", "Text past the limit"},
    {"Anti Kick", "bypass.anti_kick", "Avoid automatic kicks"},
    {"Safe Mode", "cheat_safety.safe_mode", "Blocks progress saving"},
    {"Auto Safe Mode", "cheat_safety.auto_safe_mode", "Automatic protection"},
    {"Fast Chests", "universal.fast_chests", "Open chests instantly"},
    {"FPS Counter", "status.fps", "Live FPS in the HUD"},
    {"CPS Counter", "status.cps", "Clicks per second and total"},
    {"Best Run", "status.best_run", "Best percentage this session"},
    {"Noclip Accuracy", "status.noclip_accuracy", "Noclip accuracy in the HUD"},
    {"Hide HUD", "status.hide", "Hide all HUD labels"},
};

static void setBoolFast(char const* key, bool value) {
    Config::get().setBool(key, value);
}

static void setFloatFast(char const* key, float value) {
    Config::get().setFloat(key, value);
}

static void applyProfile(int idx) {
    auto& cfg = Config::get();
    setBoolFast("cheat_safety.safe_mode", true);
    setBoolFast("level.noclip", false);
    setBoolFast("level.show_hitboxes", false);
    setBoolFast("level.show_layout", false);
    setBoolFast("level.frame_stepper", false);
    setBoolFast("display.physics_tps", false);
    setBoolFast("speedhack.enabled", false);

    switch (idx) {
        case 0:
            setBoolFast("level.cbf", true);
            setBoolFast("level.startpos_switcher", true);
            break;
        case 1:
            setBoolFast("level.show_hitboxes", true);
            setBoolFast("level.show_hitboxes_on_death", true);
            setBoolFast("level.practice_music", true);
            setBoolFast("level.startpos_switcher", true);
            setBoolFast("level.startpos_switcher.classic_ui", true);
            setBoolFast("speedhack.enabled", true);
            setFloatFast("speedhack.speed", 0.75f);
            break;
        case 2:
            setBoolFast("cosmetic.solid_wave_trail", true);
            setBoolFast("replay.block_inputs", true);
            setFloatFast("home.floating_button.opacity", 0.9f);
            break;
        case 3:
            setBoolFast("creator.copy_hack", true);
            setBoolFast("creator.custom_object_bypass", true);
            setBoolFast("creator.smooth_editor_trail", true);
            setBoolFast("creator.free_scroll", true);
            setBoolFast("cheat_safety.safe_mode", false);
            break;
        default:
            break;
    }

    cfg.syncFastCache();
    cfg.markDirty();
    hacks::showQuickToast("Profile applied", hacks::ToastIcon::Success, 0.8f);
}

} // namespace

void Menu::openSheet(int kind) {
    m_sheetNext = kind;
    if (m_sheet == 0) {
        m_sheet = kind;
        m_sheetAnim = 0.0f;
        m_sheetJustOpened = true;
    }
    if (kind == 1) m_focusSearchNextFrame = true;
    Config::get().setString("home.search", "");
}

void Menu::closeSheet() {
    m_sheetNext = 0;
}

void Menu::drawAndroidSidebar(float width, float height, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImFont* font = ImGui::GetFont();

    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height),
                      dash::withAlpha(dash::sidebarCol(), alpha),
                      16.0f * scale, ImDrawFlags_RoundCornersLeft);
    dl->AddLine(ImVec2(p.x + width - 1.0f, p.y),
                ImVec2(p.x + width - 1.0f, p.y + height),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    float padX = 9.0f * scale;
    float labelSize = std::max(10.5f, ImGui::GetFontSize() * 0.80f);
    float iconSize = 16.0f * scale;
    float tileW = width - padX * 2.0f;
    float tileH = 30.0f * scale;
    // Anchor the logo to the child window itself, not to a cursor that another
    // widget may have moved. It therefore always sits on the rail padding.
    ImVec2 railOrigin = ImGui::GetWindowPos();
    ImVec2 tileMin(railOrigin.x + padX, railOrigin.y + 12.0f * scale);
    ImVec2 tileMax(tileMin.x + tileW, tileMin.y + tileH);
    dl->AddRectFilled(tileMin, tileMax, dash::withAlpha(IM_COL32(13, 13, 17, 255), alpha), 8.0f * scale);
    dl->AddRect(tileMin, tileMax, dash::withAlpha(dash::accentCol(), 0.34f * alpha), 8.0f * scale);
    dash::drawIcon(dl, dash::IconLogo, ImVec2((tileMin.x + tileMax.x) * 0.5f, (tileMin.y + tileMax.y) * 0.5f),
                   18.0f * scale, dash::withAlpha(dash::accentCol(), alpha));

    float navTop = tileMax.y + 14.0f * scale;
    float statusH = 30.0f * scale;
    float statusY = p.y + height - 12.0f * scale - statusH;
    float navBottom = statusY - 10.0f * scale;
    float slot = std::max(1.0f, (navBottom - navTop) / static_cast<float>(kSectionCount));
    float minItemH = std::max(28.0f, iconSize + labelSize + 6.0f * scale);
    float itemH = std::clamp(slot - 2.0f * scale, minItemH,
                             std::max(minItemH, 54.0f * scale));
    float step = itemH + 2.0f * scale;
    float blockH = step * static_cast<float>(kSectionCount) - 2.0f * scale;
    float navStartY = navTop + std::max(0.0f, (navBottom - navTop - blockH) * 0.5f);
    float itemW = width - padX * 2.0f;

    int activeIndex = 0;
    for (int i = 0; i < kSectionCount; ++i) {
        if (kSections[i].sec == m_section) {
            activeIndex = i;
            break;
        }
    }

    static float s_indicatorIndex = -1.0f;
    if (s_indicatorIndex < 0.0f) s_indicatorIndex = static_cast<float>(activeIndex);
    float animDt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    s_indicatorIndex += (static_cast<float>(activeIndex) - s_indicatorIndex) *
                        std::clamp(animDt * 14.0f, 0.0f, 1.0f);
    if (std::abs(s_indicatorIndex - static_cast<float>(activeIndex)) < 0.01f) {
        s_indicatorIndex = static_cast<float>(activeIndex);
    }

    ImVec2 indMin(p.x + padX, navStartY + s_indicatorIndex * step);
    ImVec2 indMax(indMin.x + itemW, indMin.y + itemH);
    dl->AddRectFilled(indMin, indMax, dash::withAlpha(dash::accentCol(), 0.13f * alpha), 8.0f * scale);
    dl->AddRect(indMin, indMax, dash::withAlpha(dash::accentCol(), 0.26f * alpha), 8.0f * scale);
    dl->AddRectFilled(ImVec2(indMin.x - 1.0f * scale, indMin.y + 7.0f * scale),
                      ImVec2(indMin.x + 2.0f * scale, indMax.y - 7.0f * scale),
                      dash::withAlpha(dash::accentCol(), alpha), 2.0f * scale);

    for (int i = 0; i < kSectionCount; ++i) {
        auto const& meta = kSections[i];
        ImVec2 itemPos(p.x + padX, navStartY + static_cast<float>(i) * step);
        ImGui::SetCursorScreenPos(itemPos);
        ImGui::PushID(i);
        bool clicked = ImGui::InvisibleButton("##rail_item", ImVec2(itemW, itemH));
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();

        bool active = (m_section == meta.sec);
        if (hovered && !active) {
            dl->AddRectFilled(itemPos, ImVec2(itemPos.x + itemW, itemPos.y + itemH),
                              dash::withAlpha(IM_COL32(255, 255, 255, 255), 0.04f * alpha), 8.0f * scale);
        }

        ImU32 fg = active ? dash::withAlpha(dash::accentCol(), alpha)
                          : dash::withAlpha(dash::textCol(), (hovered ? 0.95f : 0.62f) * alpha);
        float iconY = itemPos.y + itemH * 0.30f;
        dash::drawIcon(dl, meta.icon, ImVec2(itemPos.x + itemW * 0.5f, iconY),
                       std::min(iconSize, itemH * 0.55f), active ? fg : dash::withAlpha(fg, 0.88f));

        ImVec2 textSz = font->CalcTextSizeA(labelSize, FLT_MAX, 0.0f, meta.rail);
        dl->AddText(font, labelSize,
                    ImVec2(itemPos.x + (itemW - textSz.x) * 0.5f,
                           itemPos.y + itemH - labelSize - 4.0f * scale),
                    fg, meta.rail);

        if (clicked) {
            if (m_section != meta.sec) {
                m_section = meta.sec;
                m_contentAnim = 0.0f;
            }
            closeSheet();
        }
    }

    auto names = Config::get().getActiveCheatNames();
    bool safe = Config::get().isSafeModeActive();
    ImU32 statusCol = dash::kColSuccess;
    std::string statusText = "OK";
    if (!names.empty()) {
        statusCol = safe ? dash::kColWarning : dash::kColDanger;
        statusText = fmt::format("{}", std::min<size_t>(99, std::max<size_t>(1, names.size())));
    } else if (safe) {
        statusCol = dash::kColWarning;
        statusText = "SAFE";
    }

    ImVec2 statusMin(p.x + padX, statusY);
    ImVec2 statusMax(statusMin.x + itemW, statusMin.y + statusH);
    ImGui::SetCursorScreenPos(statusMin);
    ImGui::PushID("##rail_status");
    bool statusClicked = ImGui::InvisibleButton("##status", ImVec2(itemW, statusH));
    bool statusHovered = ImGui::IsItemHovered();
    ImGui::PopID();

    dl->AddRectFilled(statusMin, statusMax,
                      dash::withAlpha(statusCol, (statusHovered ? 0.18f : 0.12f) * alpha), 8.0f * scale);
    dl->AddRect(statusMin, statusMax, dash::withAlpha(statusCol, 0.36f * alpha), 8.0f * scale);
    ImVec2 statusTextSz = font->CalcTextSizeA(labelSize, FLT_MAX, 0.0f, statusText.c_str());
    dl->AddText(font, labelSize,
                ImVec2(statusMin.x + (itemW - statusTextSz.x) * 0.5f,
                       statusMin.y + (statusH - labelSize) * 0.5f),
                dash::withAlpha(statusCol, alpha), statusText.c_str());
    if (statusClicked) openSheet(4);
}

void Menu::drawAndroidTopBar(float width, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImFont* font = ImGui::GetFont();
    float barH = 62.0f * scale;
    float padX = 16.0f * scale;

    dl->AddLine(ImVec2(p.x, p.y + barH - 1.0f), ImVec2(p.x + width, p.y + barH - 1.0f),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    // The icon button helper is 34 px wide: reserve exactly that size, or the
    // last button pokes out of the topbar on the right.
    float btnSz = 34.0f * scale;
    float btnGap = 8.0f * scale;
    float actionsW = btnSz * 3.0f + btnGap * 2.0f;
    float right = p.x + width - padX;
    float btnY = p.y + (barH - btnSz) * 0.5f;

    float searchH = 30.0f * scale;
    float searchGap = 10.0f * scale;
    float searchW = std::clamp(190.0f * scale, 120.0f * scale, 260.0f * scale);
    float searchRoom = right - actionsW - searchGap - (p.x + padX);
    bool showSearch = searchRoom >= 120.0f * scale;
    if (showSearch) searchW = std::min(searchW, searchRoom);
    float searchX = showSearch ? (right - actionsW - searchGap - searchW) : (right - actionsW);

    auto const& meta = sectionMeta(m_section);
    float titleSize = std::clamp(19.0f * scale, 13.0f, 30.0f);
    float subSize = std::clamp(9.5f * scale, 7.5f, 13.0f);
    // Clip the title/subtitle block to the space left of the actions so long
    // text can never slide under the search pill or the buttons.
    dl->PushClipRect(ImVec2(p.x + padX, p.y),
                     ImVec2(std::max(p.x + padX, searchX - 8.0f * scale), p.y + barH), true);
    dl->AddText(font, titleSize, ImVec2(p.x + padX, p.y + 8.0f * scale),
                dash::withAlpha(dash::textCol(), alpha), meta.title);
    dl->AddText(font, subSize, ImVec2(p.x + padX, p.y + 34.0f * scale),
                dash::withAlpha(dash::textDimCol(), alpha), meta.sub);
    dl->PopClipRect();

    if (showSearch) {
        ImVec2 searchMin(searchX, p.y + (barH - searchH) * 0.5f);
        ImVec2 searchMax(searchX + searchW, searchMin.y + searchH);

        ImGui::SetCursorScreenPos(searchMin);
        bool searchClicked = ImGui::InvisibleButton("##axis_search_pill", ImVec2(searchW, searchH));
        bool searchHovered = ImGui::IsItemHovered();
        if (searchClicked) {
            openSheet(1);
            m_focusSearchNextFrame = true;
        }
        if (searchHovered) ImGui::SetTooltip("Search modules and options");

        dl->AddRectFilled(searchMin, searchMax,
                          dash::withAlpha(searchHovered ? dash::cardHoverCol() : dash::cardCol(), alpha),
                          searchH * 0.5f);
        dl->AddRect(searchMin, searchMax,
                    dash::withAlpha(searchHovered ? dash::accentDimCol() : dash::borderCol(), alpha),
                    searchH * 0.5f);
        dl->PushClipRect(searchMin, searchMax, true);
        dash::drawIcon(dl, dash::IconSearch,
                       ImVec2(searchMin.x + 17.0f * scale, searchMin.y + searchH * 0.5f),
                       13.0f * scale, dash::withAlpha(searchHovered ? dash::accentCol() : dash::textDimCol(), alpha));
        if (searchW > 90.0f * scale) {
            dl->AddText(font, ImGui::GetFontSize(),
                        ImVec2(searchMin.x + 30.0f * scale, searchMin.y + (searchH - ImGui::GetTextLineHeight()) * 0.5f),
                        dash::withAlpha(searchHovered ? dash::textCol() : dash::textDimCol(), alpha), "Search...");
        }
        dl->PopClipRect();
    }

    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_K, false)) {
        openSheet(1);
        m_focusSearchNextFrame = true;
    }

    // All three actions are anchored to the same right padding. The close
    // button ends exactly at p.x + width - padX.
    ImGui::SetCursorScreenPos(ImVec2(right - actionsW, btnY));
    if (dash::iconButton("##top_theme", dash::IconSun, scale, alpha, m_sheet == 2)) {
        openSheet(2);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Theme");

    ImGui::SetCursorScreenPos(ImVec2(right - actionsW + btnSz + btnGap, btnY));
    if (dash::iconButton("##top_profiles", dash::IconUser, scale, alpha, m_sheet == 3)) {
        openSheet(3);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Profiles");

    ImGui::SetCursorScreenPos(ImVec2(right - btnSz, btnY));
    if (dash::iconButton("##top_close", dash::IconClose, scale, alpha)) {
        closeSheet();
        if (m_isOpen) m_lastToggleTime = {};
        toggle();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Close (Tab)");

    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + barH));
    ImGui::Dummy(ImVec2(width, 0.0f));
}

void Menu::drawAndroidBottomBar(float width, float scale, float alpha) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float barH = 34.0f * scale;
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImFont* font = ImGui::GetFont();

    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + barH),
                      dash::withAlpha(dash::sidebarCol(), alpha),
                      16.0f * scale, ImDrawFlags_RoundCornersBottomRight);
    dl->AddLine(ImVec2(p.x, p.y), ImVec2(p.x + width, p.y),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    float smallSz = std::max(9.5f, ImGui::GetFontSize() * 0.78f);
    float midY = p.y + (barH - smallSz) * 0.5f;
    float curX = p.x + 14.0f * scale;

    auto& cfg = Config::get();
    auto names = cfg.getActiveCheatNames();
    bool safe = cfg.isSafeModeActive();
    ImU32 statusCol = dash::kColSuccess;
    const char* statusText = "Live";
    if (!names.empty()) {
        statusCol = safe ? dash::kColWarning : dash::kColDanger;
        statusText = "Mod";
    } else if (safe) {
        statusCol = dash::kColWarning;
        statusText = "Safe";
    }

    dl->AddCircleFilled(ImVec2(curX + 3.0f * scale, p.y + barH * 0.5f), 3.0f * scale,
                        dash::withAlpha(statusCol, alpha), 10);
    curX += 11.0f * scale;
    dl->AddText(font, smallSz, ImVec2(curX, midY), dash::withAlpha(statusCol, alpha), statusText);
    curX += font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, statusText).x + 16.0f * scale;

    float fps = hacks::getMeasuredFPS();
    if (fps < 1.0f) fps = ImGui::GetIO().Framerate;
    int cps = hacks::getCurrentCPS();
    std::string stats = fmt::format("FPS {:.0f}   CPS {}", fps, cps);
    dl->AddText(font, smallSz, ImVec2(curX, midY),
                dash::withAlpha(dash::textDimCol(), alpha), stats.c_str());

    std::string verNum = geode::Mod::get()->getVersion().toVString();
    std::string right = fmt::format("Axis {} - Windows", verNum);
    float rightW = font->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, right.c_str()).x;
    dl->AddText(font, smallSz, ImVec2(p.x + width - 14.0f * scale - rightW, midY),
                dash::withAlpha(dash::textDimCol(), alpha), right.c_str());

    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + barH));
    ImGui::Dummy(ImVec2(width, 0.0f));
}

void Menu::drawSearchSheet(float width, float scale) {
    if (m_focusSearchNextFrame) {
        ImGui::SetKeyboardFocusHere();
        m_focusSearchNextFrame = false;
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##axis_sheet_search", "Search modules, options...", &m_searchQuery);
    ImGui::Spacing();

    ImGui::BeginChild("##axis_sheet_search_list", ImVec2(0.0f, 0.0f), false);
    int shown = 0;
    for (auto const& entry : kCatalog) {
        if (!containsNoCase(entry.label, m_searchQuery) &&
            !containsNoCase(entry.desc, m_searchQuery) &&
            !containsNoCase(entry.key, m_searchQuery)) {
            continue;
        }
        if (shown >= 48) break;
        Theme::compactToggle(entry.label, entry.key, entry.desc);
        ++shown;
    }
    if (shown == 0) {
        ImGui::TextDisabled("No modules found.");
    }
    ImGui::EndChild();
    (void)width;
}

void Menu::drawThemeSheet(float width, float scale) {
    struct Accent { char const* name; std::array<float, 4> rgb; };
    static Accent const accents[] = {
        {"Cyan",    {0.0f, 0.898f, 1.0f, 1.0f}},
        {"Violet",  {0.659f, 0.333f, 0.969f, 1.0f}},
        {"Emerald", {0.0f, 0.902f, 0.463f, 1.0f}},
        {"Amber",   {1.0f, 0.671f, 0.0f, 1.0f}},
        {"Rose",    {1.0f, 0.231f, 0.361f, 1.0f}},
        {"White",   {0.910f, 0.910f, 0.929f, 1.0f}},
    };

    auto cur = Config::get().getColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
    ImGui::TextDisabled("Accent");
    ImGui::Spacing();
    for (int i = 0; i < 6; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 8.0f * scale);
        ImVec2 sp = ImGui::GetCursorScreenPos();
        bool clicked = ImGui::InvisibleButton(fmt::format("##sheet_sw{}", i).c_str(),
                                              ImVec2(26.0f * scale, 26.0f * scale));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImU32 col = ImGui::ColorConvertFloat4ToU32(ImVec4(accents[i].rgb[0], accents[i].rgb[1],
                                                          accents[i].rgb[2], 1.0f));
        bool selected = std::abs(cur[0] - accents[i].rgb[0]) < 0.03f &&
                        std::abs(cur[1] - accents[i].rgb[1]) < 0.03f &&
                        std::abs(cur[2] - accents[i].rgb[2]) < 0.03f;
        dl->AddRectFilled(sp, ImVec2(sp.x + 24.0f * scale, sp.y + 24.0f * scale),
                          col, 7.0f * scale);
        dl->AddRect(ImVec2(sp.x - 1.0f, sp.y - 1.0f),
                    ImVec2(sp.x + 25.0f * scale, sp.y + 25.0f * scale),
                    selected ? IM_COL32(255, 255, 255, 255) : dash::borderCol(),
                    7.0f * scale, 0, selected ? 2.0f : 1.0f);
        if (clicked) {
            Config::get().setColor("home.theme.accent", accents[i].rgb);
            Config::get().setColor("home.theme.title_accent", accents[i].rgb);
            Config::get().markDirty();
        }
    }

    ImGui::Spacing();
    Theme::spinnerInt("##sheet_anim", "Animation Speed", " ms", "home.anim_speed", 10, 0, 2000);
    Theme::spinnerFloat("##sheet_opacity", "Panel Opacity", "x", "interface.panel_opacity",
                        0.05f, 0.70f, 1.0f, "%.2f");
    Theme::compactToggle("Dark Text", "home.theme.dark_text");
    ImGui::Spacing();
    if (Theme::actionButton("Restore Defaults")) {
        Config::get().setColor("home.theme.accent", {0.0f, 0.898f, 1.0f, 1.0f});
        Config::get().setColor("home.theme.title_accent", {0.0f, 0.898f, 1.0f, 1.0f});
        Config::get().setColor("home.theme.background", {0.039f, 0.039f, 0.047f, 1.0f});
        Config::get().setBool("home.theme.dark_text", false);
        Config::get().setInt("home.anim_speed", 250);
        Config::get().setFloat("interface.panel_opacity", 0.98f);
        Config::get().markDirty();
        hacks::showQuickToast("Theme reset", hacks::ToastIcon::Success, 0.8f);
    }
    (void)width;
}

void Menu::drawProfilesSheet(float width, float scale) {
    struct ProfileDef { char const* name; char const* desc; int icon; };
    static ProfileDef const profiles[] = {
        {"Legit / Safe",   "Safe Mode, CBS and StartPos",        dash::IconShield},
        {"Practice",       "Hitboxes, Practice Music and 0.75x", dash::IconPlay},
        {"Bot / Showcase", "Block Inputs and solid wave trail",   dash::IconBot},
        {"Creator",        "Copy Hack, object bypass and trail",  dash::IconCreator},
    };

    for (int i = 0; i < 4; ++i) {
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = 58.0f * scale;
        bool clicked = ImGui::InvisibleButton("##profile_card", ImVec2(width, h));
        bool hovered = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h),
                          dash::withAlpha(hovered ? dash::cardHoverCol() : dash::cardCol(), 1.0f),
                          10.0f * scale);
        dl->AddRect(p, ImVec2(p.x + width, p.y + h),
                    dash::withAlpha(hovered ? dash::accentDimCol() : dash::borderCol(), 1.0f),
                    10.0f * scale);
        dash::drawIcon(dl, profiles[i].icon,
                       ImVec2(p.x + 22.0f * scale, p.y + h * 0.5f),
                       16.0f * scale, dash::withAlpha(dash::accentCol(), 1.0f));
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                    ImVec2(p.x + 40.0f * scale, p.y + 12.0f * scale),
                    dash::textCol(), profiles[i].name);
        dl->AddText(ImGui::GetFont(), std::max(9.0f, ImGui::GetFontSize() * 0.78f),
                    ImVec2(p.x + 40.0f * scale, p.y + 33.0f * scale),
                    dash::textDimCol(), profiles[i].desc);
        if (clicked) {
            applyProfile(i);
            closeSheet();
        }
        ImGui::PopID();
        ImGui::Spacing();
    }
}

void Menu::drawActiveSheet(float width, float scale) {
    Theme::compactToggle("Safe Mode", "cheat_safety.safe_mode", "Block progress saving");
    ImGui::Spacing();

    auto names = Config::get().getActiveCheatNames();
    if (names.empty()) {
        ImGui::TextColored(dash::col4(dash::kColSuccess), "No active modifiers");
    } else {
        ImGui::TextColored(dash::col4(dash::textDimCol()), "%d active modifier%s",
                           static_cast<int>(names.size()), names.size() == 1 ? "" : "s");
        ImGui::Spacing();
        for (auto const& name : names) {
            ImVec2 p = ImGui::GetCursorScreenPos();
            float h = 26.0f * scale;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h),
                              dash::withAlpha(dash::cardCol(), 1.0f), 7.0f * scale);
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                        ImVec2(p.x + 9.0f * scale, p.y + (h - ImGui::GetFontSize()) * 0.5f),
                        dash::textCol(), name.c_str());
            ImGui::Dummy(ImVec2(width, h + 4.0f * scale));
        }
    }

    ImGui::Spacing();
    if (Theme::actionButton("Disable All Cheats")) {
        Config::get().disableAllFlaggedCheats();
        Config::get().markDirty();
        hacks::showQuickToast("Cheats disabled", hacks::ToastIcon::Success, 0.8f);
    }
}

void Menu::drawSheet(ImVec2 shellPos, ImVec2 shellSize, float scale, float alpha) {
    if (m_sheet == 0) return;

    float anim = std::clamp(m_sheetAnim, 0.0f, 1.0f);
    bool search = (m_sheet == 1);
    float panelW = search
        ? std::clamp(shellSize.x * 0.58f, 460.0f * scale, 720.0f * scale)
        : std::clamp(shellSize.x * 0.34f, 300.0f * scale, 430.0f * scale);
    float panelH = search
        ? std::clamp(shellSize.y * 0.76f, 400.0f * scale, shellSize.y - 30.0f * scale)
        : shellSize.y;
    float panelX = search ? shellPos.x + (shellSize.x - panelW) * 0.5f
                          : shellPos.x + shellSize.x - panelW * anim;
    float panelY = search ? shellPos.y + (shellSize.y - panelH) * 0.5f - (1.0f - anim) * 12.0f * scale
                          : shellPos.y;

    ImGui::SetNextWindowPos(shellPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(shellSize, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg,
                          dash::col4(dash::withAlpha(IM_COL32(5, 5, 8, 255), 0.72f * anim)));

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoBackground;

    bool open = ImGui::BeginPopupModal("##axis_sheet_modal", nullptr, flags);
    if (!open) {
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
        if (m_sheetNext == 0) {
            m_sheet = 0;
            m_sheetAnim = 0.0f;
        }
        return;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(panelX - 5.0f * scale, panelY + 5.0f * scale),
                      ImVec2(panelX + panelW + 7.0f * scale, panelY + panelH + 9.0f * scale),
                      dash::withAlpha(IM_COL32(0, 0, 0, 255), 0.42f * anim), 14.0f * scale);
    dl->AddRectFilled(ImVec2(panelX, panelY), ImVec2(panelX + panelW, panelY + panelH),
                      dash::withAlpha(IM_COL32(19, 19, 25, 255), 0.98f * alpha), 12.0f * scale);
    dl->AddRect(ImVec2(panelX, panelY), ImVec2(panelX + panelW, panelY + panelH),
                dash::withAlpha(IM_COL32(45, 45, 55, 255), alpha), 12.0f * scale);

    if (m_sheetJustOpened) {
        m_sheetJustOpened = false;
    } else if (ImGui::IsMouseClicked(0) &&
        !ImGui::IsMouseHoveringRect(ImVec2(panelX, panelY), ImVec2(panelX + panelW, panelY + panelH))) {
        closeSheet();
    }

    ImGui::SetCursorScreenPos(ImVec2(panelX, panelY));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 12.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::BeginChild("##axis_sheet_panel", ImVec2(panelW, panelH),
                      ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    ImVec2 hp = ImGui::GetCursorScreenPos();
    float innerW = ImGui::GetContentRegionAvail().x;
    float headerH = 34.0f * scale;
    const char* title = m_sheet == 1 ? "Search" :
                        m_sheet == 2 ? "Quick Theme" :
                        m_sheet == 3 ? "Profiles" : "Active Modules";
    dl->AddText(ImGui::GetFont(), std::clamp(17.0f * scale, 12.0f, 24.0f),
                ImVec2(hp.x, hp.y + 3.0f * scale), dash::textCol(), title);
    dl->AddLine(ImVec2(hp.x, hp.y + headerH), ImVec2(hp.x + innerW, hp.y + headerH),
                dash::withAlpha(dash::borderCol(), alpha), 1.0f);

    ImGui::SetCursorScreenPos(ImVec2(hp.x + innerW - 28.0f * scale, hp.y + 1.0f * scale));
    bool closeClicked = ImGui::InvisibleButton("##axis_sheet_close", ImVec2(26.0f * scale, 26.0f * scale));
    bool closeHovered = ImGui::IsItemHovered();
    if (closeClicked) closeSheet();
    dl->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                      dash::withAlpha(closeHovered ? dash::cardHoverCol() : dash::cardCol(), alpha),
                      7.0f * scale);
    dash::drawIcon(dl, dash::IconClose,
                   ImVec2(hp.x + innerW - 15.0f * scale, hp.y + 14.0f * scale),
                   10.0f * scale, dash::withAlpha(closeHovered ? dash::textCol() : dash::textDimCol(), alpha));

    ImGui::SetCursorScreenPos(ImVec2(hp.x, hp.y + headerH + 8.0f * scale));
    ImGui::BeginChild("##axis_sheet_content", ImVec2(0.0f, 0.0f), false);
    switch (m_sheet) {
        case 1: drawSearchSheet(innerW, scale); break;
        case 2: drawThemeSheet(innerW, scale); break;
        case 3: drawProfilesSheet(innerW, scale); break;
        case 4: drawActiveSheet(innerW, scale); break;
        default: break;
    }
    ImGui::EndChild();

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();

    bool finished = (m_sheetNext == 0 && anim <= 0.001f);
    if (finished) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);

    if (finished) {
        m_sheet = 0;
        m_sheetAnim = 0.0f;
    }
}

} // namespace axis::ui
