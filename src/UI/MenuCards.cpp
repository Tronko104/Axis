#include "Menu.hpp"
#include "DashboardUI.hpp"
#include "../Core/Config.hpp"

#include <imgui.h>
#include <algorithm>
#include <functional>

namespace axis::ui {

using core::Config;

void Menu::drawPanelCard(const char* id, const char* title, int icon, float width,
                         const std::function<void()>& drawFn) {
    float scale = dash::uiScale();
    // Never let a card grow past the cell that contains it. This is the hard
    // guarantee that two columns can never overlap, even while a vertical
    // scrollbar appears or the parent is resized mid-frame.
    float avail = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    float cardWidth = (width > 0.0f) ? std::min(width, avail) : avail;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);

    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale, 14.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild(id, ImVec2(cardWidth, 0.0f),
        ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    dash::drawCardHeader(title, icon, scale, m_animProgress);
    if (drawFn) drawFn();

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    ImVec2 cMin = ImGui::GetItemRectMin();
    ImVec2 cMax = ImGui::GetItemRectMax();

    dl->ChannelsSetCurrent(0);
    dl->AddRectFilled(cMin, cMax, dash::withAlpha(dash::cardCol(), m_animProgress), 12.0f * scale);
    dl->AddRect(cMin, cMax, dash::withAlpha(dash::borderCol(), m_animProgress), 12.0f * scale);
    dl->ChannelsMerge();
}

} // namespace axis::ui
