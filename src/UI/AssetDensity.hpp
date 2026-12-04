// Texture density selection for the UI art.
//
// The shell draws its art between 10 and 232 real pixels, so one texture per name
// cannot be right everywhere: a 192 px sprite minified to 30 px loses most of its
// stroke to the GPU's 2x2 bilinear tap, and a 64 px sprite magnified to 232 px is
// soft no matter what the filter does. Every Axis texture therefore ships at
// 64 / 128 / 256 px (`-hd`, `-uhd`) and callers ask for the smallest variant that
// already covers the size they are about to draw.
//
// Measured, not assumed: matching the density is what removes the broken strokes
// (tests/raster_compare.py --report scores it against an area-filtered reference),
// while trilinear mipmaps on top of a matched density only soften the 1.5x residual
// minification, so this stays on plain GL_LINEAR.

#pragma once

#include <string>

namespace axis::ui {

// Smallest shipped variant that covers `drawnPx`. Callers fall back to the base
// name when a variant is missing, so an incomplete set degrades instead of failing.
inline std::string densityVariant(std::string const& spriteName, float drawnPx) {
    if (drawnPx <= 64.0f) return spriteName;
    std::string stem = spriteName.size() > 4 ? spriteName.substr(0, spriteName.size() - 4) : spriteName;
    return stem + (drawnPx <= 128.0f ? "-hd.png" : "-uhd.png");
}

} // namespace axis::ui
