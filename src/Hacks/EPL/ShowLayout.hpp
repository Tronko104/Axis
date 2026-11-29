// SPDX-License-Identifier: EPL-2.0
// Copyright (c) EclipseMenu contributors (https://git.eclipse.menu/EclipseMenu/EclipseMenu)
// Derived from EclipseMenu: https://git.eclipse.menu/EclipseMenu/EclipseMenu/src/branch/main/src/hacks/Level/LayoutMode.cpp
// Modifications for Axis: exposes Show Layout object filtering, decoration detection, and color stripping hooks cleanly to PlayLayer/GameObject.

#pragma once

class GameObject;

namespace axis::hacks::epl {

bool isSpeedPortalId(int id);
bool isLayoutDecoration(GameObject* obj);
void stripObjectColorForLayout(GameObject* obj);

// Returns true if PlayLayer::addObject should return early (filtered trigger/particle object).
bool applyShowLayoutOnAddObject(GameObject* obj, bool& outLayoutIsDeco);

} // namespace axis::hacks::epl
