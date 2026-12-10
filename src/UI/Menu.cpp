#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"
#include "../Core/KeybindManager.hpp"

#include <Geode/Geode.hpp>
#include <imgui-cocos.hpp>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cmath>
#include <filesystem>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::KeybindManager;
using namespace axis::ui::dashboard;

namespace axis::ui {

// ===========================================================================
//  Lifecycle
// ===========================================================================
Menu& Menu::get() {
    static Menu instance;
    return instance;
}

void Menu::init() {
    if (m_initialized) return;

    migrateLegacyTheme();

    ImGuiCocos::get()
        .setup([this] {
            auto& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            std::error_code ec;
            auto resDir = std::filesystem::path(Mod::get()->getResourcesDir().native());
            auto fontPath = resDir / "Poppins.ttf";
            if (!std::filesystem::exists(fontPath, ec)) {
                fontPath = resDir / "fonts" / "Poppins.ttf";
            }
            if (std::filesystem::exists(fontPath, ec)) {
                m_sizedFonts.clear();
                // 4 strategic sizes keep atlas compact (<2048px) on Android while staying razor-sharp from 576p to 4K
                static const float kSizes[] = {11.0f, 14.0f, 18.0f, 24.0f};
                for (float sz : kSizes) {
                    ImFontConfig fontCfg;
                    fontCfg.OversampleH = 2;
                    fontCfg.OversampleV = 2;
                    fontCfg.PixelSnapH = true;
                    if (ImFont* f = io.Fonts->AddFontFromFileTTF(fontPath.string().c_str(), sz, &fontCfg)) {
                        m_sizedFonts.emplace_back(sz, f);
                        if (std::abs(sz - 18.0f) < 0.1f) {
                            m_font = f;
                        }
                    }
                }
                if (!m_font && !m_sizedFonts.empty()) {
                    m_font = m_sizedFonts.back().second;
                }
                if (m_font) {
                    io.FontDefault = m_font;
                }

                ImFontConfig wmCfg;
                wmCfg.OversampleH = 1;
                wmCfg.OversampleV = 1;
                wmCfg.PixelSnapH = true;
                m_watermarkFont = io.Fonts->AddFontFromFileTTF(fontPath.string().c_str(), 44.0f, &wmCfg);
            }
        })
        .draw([this] {
            this->draw();
        });

    m_initialized = true;
}

void Menu::toggle() {
    // Escape/Tab closes the top-most slide-over first.
    if (m_isOpen && (m_sheet != 0 || m_sheetNext != 0)) {
        closeSheet();
        return;
    }

    auto now = std::chrono::steady_clock::now();
    if (m_lastToggleTime.time_since_epoch().count() != 0) {
        double elapsedMs = std::chrono::duration<double, std::milli>(now - m_lastToggleTime).count();
        // Prevent mechanical switch chatter / micro double-click on Tab from opening and instantly closing
        if (m_isOpen && elapsedMs < 250.0) {
            return;
        }
        if (!m_isOpen && elapsedMs < 150.0) {
            return;
        }
    }
    m_lastToggleTime = now;

    m_isOpen = !m_isOpen;
    m_justToggled = true;

    // Always clear previous search query and close any slide-over sheet.
    Config::get().setString("home.search", "");
    m_clearSearchInput = true;
    m_searchQuery.clear();
    m_sheet = 0;
    m_sheetNext = 0;
    m_sheetAnim = 0.0f;

    if (m_isOpen) {
        m_contentAnim = 0.0f;
        if (Config::get().getBool("home.auto_select", false)) {
            m_focusSearchNextFrame = true;
        }
    }
    if (!m_isOpen) {
        m_showSettings = false;
        Config::get().save();
    }

#ifdef GEODE_IS_DESKTOP
    if (auto* glv = cocos2d::CCEGLView::sharedOpenGLView()) {
        if (m_isOpen) {
            glv->showCursor(true);
        } else {
            bool canShowInLevel = true;
            if (auto* pl = PlayLayer::get()) {
                canShowInLevel = pl->m_hasCompletedLevel ||
                                 pl->m_isPaused ||
                                 GameManager::sharedState()->getGameVariable("0024");
            }
            glv->showCursor(canShowInLevel);
        }
    }
#endif
}

void Menu::sortInterface() {
    // The dashboard has no floating windows to re-sort; kept for API compatibility.
}

} // namespace axis::ui
