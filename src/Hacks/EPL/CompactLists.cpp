// SPDX-License-Identifier: EPL-2.0
// Copyright (c) EclipseMenu contributors (https://git.eclipse.menu/EclipseMenu/EclipseMenu)
// Adapted from EclipseMenu: https://git.eclipse.menu/EclipseMenu/EclipseMenu/src/branch/main/src/hacks/Global/CompactViews.cpp
// Original CustomListView / LevelCell compact view override concept by Cvolton (https://github.com/Cvolton/betterinfo-geode).
// Modifications for Axis: merged editor-level and profile-comment toggles under "universal.compact_lists" and added local LevelCell click/label width adjustments.

#include "../Hacks.hpp"
#include "../../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CustomListView.hpp>
#include <Geode/modify/LevelCell.hpp>

#include <string_view>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks::epl {

class $modify(AxisCompactListViewHook, CustomListView) {
    static CustomListView* create(
        cocos2d::CCArray* entries, TableViewCellDelegate* delegate,
        float height, float width, int page, BoomListType type, float y
    ) {
        if (Config::get().getBool("universal.compact_lists", false)) {
            if (type == BoomListType::Level2) {
                type = BoomListType::Level4;
            } else if (type == BoomListType::Comment4) {
                type = BoomListType::Comment2;
            }
        }
        return CustomListView::create(entries, delegate, height, width, page, type, y);
    }
};

class $modify(AxisCompactLevelCellHook, LevelCell) {
    void onClick(CCObject* sender) {
        if (Config::get().getBool("universal.compact_lists", false) &&
            m_level && m_level->m_levelType == GJLevelType::Editor) {
            CCDirector::sharedDirector()->replaceScene(
                CCTransitionFade::create(0.5f, EditLevelLayer::scene(m_level))
            );
            return;
        }
        LevelCell::onClick(sender);
    }

    void loadLocalLevelCell() {
        LevelCell::loadLocalLevelCell();
        if (Config::get().getBool("universal.compact_lists", false) && m_mainLayer && m_level) {
            m_mainLayer->setPositionY(-3.5f);
            if (auto* lbl = m_mainLayer->getChildByType<cocos2d::CCLabelBMFont>(0)) {
                if (std::string_view(lbl->getString()) == std::string_view(m_level->m_levelName)) {
                    lbl->limitLabelWidth(200.0f, 0.6f, 0.01f);
                }
            }
        }
    }
};

} // namespace axis::hacks::epl
