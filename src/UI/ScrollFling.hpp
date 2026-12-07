#pragma once

#include <Geode/Geode.hpp>

namespace axis::ui {

// Inertial scrolling ("throw" a list and let it coast).
//
// Geode's ScrollLayer only follows the finger: lift it and the list stops dead. The
// hook in ScrollFling.cpp measures the content layer's velocity while a listed scroll
// layer is being dragged and, on release, eases it to a stop inside the content — but
// only for the instances that opted in here, so no other mod's (or the game's) scroll
// area changes behaviour.
void armFling(geode::ScrollLayer* scroll);
void disarmFling(geode::ScrollLayer* scroll);

} // namespace axis::ui
