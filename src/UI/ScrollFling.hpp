#pragma once

#include <Geode/Geode.hpp>

namespace axis::ui {

// Inertial scrolling ("throw" a list and let it coast).
//
// Geode's ScrollLayer only follows the finger: lift it and the list stops dead, and it
// cannot be $modify-ed (it is not a GD class, so it has no modify/ header). The mod
// already hooks CCTouchDispatcher for the floating ball, so the fling rides along on
// that same hook: noteTouch() is called for every touch, and only the scroll layers
// that opted in through armFling() get the coasting.
void armFling(geode::ScrollLayer* scroll);
void disarmFling(geode::ScrollLayer* scroll);

// Called from the existing CCTouchDispatcher hook with the raw touch phase
// (ccTouchType::CCTOUCHBEGAN / MOVED / ENDED / CANCELLED).
void noteTouch(int phase, cocos2d::CCTouch* touch);

} // namespace axis::ui
