// SPDX-License-Identifier: EPL-2.0
// Copyright (c) EclipseMenu contributors (https://git.eclipse.menu/EclipseMenu/EclipseMenu)
// Derived from EclipseMenu: https://git.eclipse.menu/EclipseMenu/EclipseMenu/src/branch/main/src/hacks/Level/LayoutMode.cpp
// Modifications for Axis: regenerated layout filter and decoration ID sets directly from Geometry Dash's ObjectToolbox metadata.

#pragma once

#include <Geode/Geode.hpp>
#include <Geode/binding/ObjectToolbox.hpp>
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <unordered_set>

namespace axis::hacks::epl {

inline std::unordered_set<int> kLayoutFilterIDs;
inline std::unordered_set<int> kLayoutDecoIDs;

inline std::string toLowerAscii(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

inline bool startsWithAny(std::string_view text, std::initializer_list<std::string_view> prefixes) {
    for (auto p : prefixes) {
        if (text.size() >= p.size() && text.substr(0, p.size()) == p) {
            return true;
        }
    }
    return false;
}

inline bool containsAny(std::string_view text, std::initializer_list<std::string_view> needles) {
    for (auto n : needles) {
        if (text.find(n) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

// Populates kLayoutFilterIDs and kLayoutDecoIDs directly from GD's ObjectToolbox.
inline void rebuildLayoutIDsFromGD() {
    static bool s_initialized = false;
    if (s_initialized) {
        return;
    }

    auto* toolbox = ObjectToolbox::sharedState();
    if (!toolbox || toolbox->m_allKeys.empty()) {
        return;
    }

    s_initialized = true;
    kLayoutFilterIDs.clear();
    kLayoutDecoIDs.clear();

    for (auto const& [id, frameName] : toolbox->m_allKeys) {
        // Never treat core gameplay markers or speed portals as hidden layout clutter
        if (id == 31 || id == 38 || id == 44 || id == 747 || id == 749 ||
            id == 200 || id == 201 || id == 202 || id == 203 || id == 1334) {
            continue;
        }

        std::string low = toLowerAscii(frameName);

        // Visual-only triggers & enter-effect modifiers in GD use edit_ee* / edit_e* editor button frames
        if (startsWithAny(low, {
            "edit_ee",
            "edit_etint",
            "edit_ecol",
            "edit_ebg",
            "edit_egr",
            "edit_emg",
            "edit_eline",
            "edit_eobj",
            "edit_edl",
            "edit_epulse",
            "edit_ealpha",
            "edit_eshake",
            "edit_ebgeff",
            "edit_ephide",
            "edit_epshow",
            "edit_ehidep",
            "edit_eshowp",
            "edit_eshader",
            "edit_egradient",
            "edit_echbg",
            "edit_echg",
            "edit_echmg",
            "edit_eareatint",
            "edit_eareafade",
            "edit_epart"
        })) {
            kLayoutFilterIDs.insert(id);
            continue;
        }

        if (startsWithAny(low, {"edit_"})) {
            continue;
        }

        // Skip gameplay interactive / solid / hazard sprite prefixes
        if (containsAny(low, {"portal", "ring", "bump", "coin", "spike", "saw", "blade", "block", "slope", "pit"})) {
            continue;
        }

        // Decorative sprite categories in GD's object sheets
        if (startsWithAny(low, {
            "d_", "glow", "3dl_", "rod_", "chain_", "bush_", "grass_", "flower_",
            "cloud_", "tree_", "light_", "fire_", "spark", "particle", "deco",
            "arrow_", "pixelart_", "bg_", "mg_"
        })) {
            kLayoutDecoIDs.insert(id);
        }
    }
}

} // namespace axis::hacks::epl
