// SPDX-License-Identifier: EPL-2.0
// Copyright (c) EclipseMenu contributors (https://git.eclipse.menu/EclipseMenu/EclipseMenu)
// Adapted from EclipseMenu: https://git.eclipse.menu/EclipseMenu/EclipseMenu/src/branch/main/src/hacks/Level/LayoutMode.cpp
// Modifications for Axis: added speed/portal/checkpoint exemptions, GD ObjectToolbox classification (LayoutModeData.hpp), color channel clearing, and flat ground hook.

#include "ShowLayout.hpp"
#include "LayoutModeData.hpp"
#include "../../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/GJGroundLayer.hpp>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks::epl {

bool isSpeedPortalId(int id) {
    return id == 200 || id == 201 || id == 202 || id == 203 || id == 1334;
}

static bool isNonGameplayHitboxType(GameObjectType type) {
    return type != GameObjectType::Solid &&
           type != GameObjectType::Breakable &&
           type != GameObjectType::Slope &&
           type != GameObjectType::Hazard &&
           type != GameObjectType::AnimatedHazard &&
           type != GameObjectType::CollisionObject;
}

bool isLayoutDecoration(GameObject* obj) {
    if (!obj) return false;
    rebuildLayoutIDsFromGD();

    int id = obj->m_objectID;
    // Never hide checkpoints (44), startpos (31), special/coin (38), teleport portals (747, 749), or speed portals
    if (id == 44 || id == 31 || id == 38 || id == 747 || id == 749 || isSpeedPortalId(id)) {
        return false;
    }
    if (obj->m_objectType == GameObjectType::Modifier) {
        return false;
    }
#ifndef GEODE_IS_MACOS
    if (typeinfo_cast<ParticleGameObject*>(obj)) {
        return true;
    }
#else
    if (obj->m_objectID == 2065) {
        return true;
    }
#endif
    if (typeinfo_cast<TextGameObject*>(obj) || typeinfo_cast<LabelGameObject*>(obj)) {
        return true;
    }
    if (obj->m_objectType == GameObjectType::Decoration ||
        obj->m_isDecoration ||
        obj->m_isDecoration2 ||
        obj->m_isNoTouch ||
        (isNonGameplayHitboxType(obj->m_objectType) && kLayoutDecoIDs.contains(id))) {
        return true;
    }
    return false;
}

void stripObjectColorForLayout(GameObject* obj) {
    if (!obj) return;
    obj->m_hasNoGlow = true;
    obj->m_activeMainColorID = -1;
    obj->m_activeDetailColorID = -1;
    obj->m_detailUsesHSV = false;
    obj->m_baseUsesHSV = false;
    obj->m_isDontEnter = true;
    obj->m_isDontFade = true;
    obj->m_ignoreEnter = true;
    obj->m_ignoreFade = true;
    obj->m_hasParticles = false;
    if (obj->m_baseColor) {
        obj->m_baseColor->m_colorID = 0;
        obj->m_baseColor->m_defaultColorID = 0;
        obj->m_baseColor->m_opacity = 1.0f;
        obj->m_baseColor->m_baseOpacity = 1.0f;
        obj->m_baseColor->m_usesHSV = false;
    }
    if (obj->m_detailColor) {
        obj->m_detailColor->m_colorID = 0;
        obj->m_detailColor->m_defaultColorID = 0;
        obj->m_detailColor->m_opacity = 1.0f;
        obj->m_detailColor->m_baseOpacity = 1.0f;
        obj->m_detailColor->m_usesHSV = false;
    }
}

bool applyShowLayoutOnAddObject(GameObject* obj, bool& outLayoutIsDeco) {
    outLayoutIsDeco = false;
    if (!obj || !Config::get().fast().showLayout) {
        return false;
    }
    rebuildLayoutIDsFromGD();

    if (kLayoutFilterIDs.contains(obj->m_objectID) ||
        obj->m_objectType == GameObjectType::EnterEffectObject ||
        typeinfo_cast<EnterEffectObject*>(obj) != nullptr) {
        obj->m_isHide = true;
        return true;
    }
    outLayoutIsDeco = isLayoutDecoration(obj);
    stripObjectColorForLayout(obj);
    obj->m_isHide = outLayoutIsDeco;
    if (!outLayoutIsDeco) {
        obj->m_isInvisible = false;
        obj->setOpacity(255);
    }
    return false;
}

class $modify(AxisLayoutGroundHook, GJGroundLayer) {
    static GJGroundLayer* create(int groundID, int lineType) {
        auto& cfg = Config::get();
        if (PlayLayer::get() && cfg.fast().showLayout && cfg.getBool("level.show_layout.ground", true)) {
            groundID = 1;
            lineType = 1;
        }
        return GJGroundLayer::create(groundID, lineType);
    }
};

} // namespace axis::hacks::epl
