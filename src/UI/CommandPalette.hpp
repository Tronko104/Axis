#pragma once

namespace axis::ui::commands {

// Axis Command Palette (Ctrl+K).
//
// One entry point for the whole mod: fuzzy-search every feature toggle, jump
// to any section, replay the last configuration changes and run a handful of
// shell actions — without hunting through tabs. No other Geometry Dash mod
// menu ships a keyboard-first launcher like this.
void open();
void close();
void toggle();
bool isOpen();

// Draws the palette for the current frame (self-contained overlay, no ImGui
// keyboard widgets so the shell keeps its own input state intact).
void draw(float scale, float alpha);

} // namespace axis::ui::commands
