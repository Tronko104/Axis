#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "Theme.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <imgui-cocos.hpp>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;
using axis::core::Config;
using namespace axis::ui::dashboard;

namespace axis::ui {

// A card is an auto-resizing child whose background and border are painted on
// a dedicated draw channel so the rounding stays behind the widgets.
void Menu::drawPanelCard(int panelIndex, const char* id, const char* title, float width, float scale, float alpha) {
    ImGui::PushID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 12.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    ImGui::BeginChild(
        "##card", ImVec2(width, 0.0f),
        ImGuiChildFlags_AutoResizeY,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);

    ImGui::TextColored(col4(kColText), "%s", title);
    ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
    drawPanelByIndex(panelIndex);

    dl->ChannelsSetCurrent(0);
    ImVec2 pmin = ImGui::GetWindowPos();
    ImVec2 size = ImGui::GetWindowSize();
    dl->AddRectFilled(pmin, ImVec2(pmin.x + size.x, pmin.y + size.y), withAlpha(kColCard, alpha), 12.0f * scale);
    dl->AddRect(pmin, ImVec2(pmin.x + size.x, pmin.y + size.y), withAlpha(kColBorder, alpha), 12.0f * scale, 0, 1.0f);
    dl->ChannelsMerge();

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopID();

    ImGui::Dummy(ImVec2(0.0f, 14.0f * scale));
}

} // namespace axis::ui
