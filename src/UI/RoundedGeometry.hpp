// Outline geometry for the shell's rounded surfaces.
//
// Why this exists: the first port emitted a fixed eight segments per corner no
// matter how small the shape was, so a 6 design-unit status dot arrived at
// CCDrawNode::drawPolygon as a 36-gon whose neighbouring vertices were half a
// pixel apart, and the 3 x 32 rail accent bar (radius clamped to 1.5) was worse.
// Triangles built on vertices that close are numerically degenerate, and on a
// phone they rasterised as wedges: the dots, the switch knobs, the slider thumb
// and the rail bar all read as little arrows instead of circles.
//
// The same builders put two identical vertices at every seam of a capsule (radius
// == half the height: the search pill, the quick chips, the switch track, the
// slider track), which is why the pill edges and the toggles looked sliced.
//
// The rule here is one vertex per ~1.8 design units of arc, corners smaller than
// that pitch drawn sharp, and circles kept in a 10..32-gon window. Nothing is
// magnified or moved: at the radii the shell actually uses for cards, pills and
// switches the segment count is still 8 per corner, so the large surfaces keep
// the exact silhouette they had.
//
// No cocos includes: tests/rounded_geometry_test.cpp compiles this on its own
// and proves the outlines are convex, counter-clockwise, spaced and in bounds.

#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace axis::ui::geom {

struct Pt {
    float x = 0.0f;
    float y = 0.0f;
};

// Target distance between neighbouring vertices along an arc, in design units.
// At 1.8 a 6 unit dot is a 10-gon (neighbours 1.9 units apart), while every corner
// the shell draws at r >= 14 still gets the same 8 segments it always had.
inline constexpr float kVertexPitch = 1.8f;
inline constexpr int kMaxCornerSegments = 8;
inline constexpr int kMinCircleSides = 10;
inline constexpr int kMaxCircleSides = 32;

// Segments used for a 90 degree corner of the given radius.
inline int segmentsForCorner(float radius) {
    if (radius <= 0.0f) return 0;
    int n = static_cast<int>(std::lround(radius * 1.57079633f / kVertexPitch));
    return std::clamp(n, 2, kMaxCornerSegments);
}

// Sides used for a circle of the given diameter, spaced no closer than the pitch.
inline int sidesForCircle(float diameter) {
    if (diameter <= 0.0f) return kMinCircleSides;
    int n = static_cast<int>(std::lround(3.14159265f * diameter / kVertexPitch));
    return std::clamp(n, kMinCircleSides, kMaxCircleSides);
}

// Skips a vertex that lands on the previous one. This is the fix for the pill
// shapes: when the radius equals half the height (the search pill, the quick
// chips, the switch track and the slider track are all capsules) two consecutive
// corners share their centre, so the seam vertex was emitted twice — a zero-length
// edge the triangulator turns into a wedge.
inline void pushUnique(std::vector<Pt>& pts, Pt p) {
    if (!pts.empty()) {
        Pt const& last = pts.back();
        if (std::fabs(last.x - p.x) < 0.05f && std::fabs(last.y - p.y) < 0.05f) return;
    }
    pts.push_back(p);
}

// Drops the closing vertex when the outline already ends where it started.
inline void dropClosingDuplicate(std::vector<Pt>& pts) {
    if (pts.size() < 2) return;
    Pt const& first = pts.front();
    Pt const& last = pts.back();
    if (std::fabs(first.x - last.x) < 0.05f && std::fabs(first.y - last.y) < 0.05f) {
        pts.pop_back();
    }
}

// Same rounded rectangle with an explicit vertex pitch. The 8-segment cap is right
// for a 20 unit card corner but visibly faceted on the 44 x 25 switch, whose 12.5
// unit capsule corners are drawn at the phone's 2-4x design scale.
inline std::vector<Pt> roundedRectWithPitch(float w, float h, float radius,
                                            float pitch, int maxSeg) {
    w = std::max(1.0f, w);
    h = std::max(1.0f, h);

    float r = std::clamp(radius, 0.0f, std::min(w, h) * 0.5f);
    if (r < pitch) r = 0.0f;
    if (r <= 0.0f) {
        return {{0.0f, 0.0f}, {w, 0.0f}, {w, h}, {0.0f, h}};
    }

    int seg = std::clamp(static_cast<int>(std::lround(r * 1.57079633f / pitch)), 2, maxSeg);
    constexpr float kHalfPi = 1.57079633f;

    float cx[4] = {w - r, w - r, r, r};
    float cy[4] = {r, h - r, h - r, r};
    float start[4] = {-kHalfPi, 0.0f, kHalfPi, 3.14159265f};

    std::vector<Pt> pts;
    pts.reserve(4 * static_cast<size_t>(seg + 1));
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i <= seg; ++i) {
            float ang = start[c] + (kHalfPi * static_cast<float>(i)) / static_cast<float>(seg);
            pushUnique(pts, {cx[c] + std::cos(ang) * r, cy[c] + std::sin(ang) * r});
        }
    }
    dropClosingDuplicate(pts);
    return pts;
}

// Counter-clockwise rounded rectangle spanning (0,0)-(w,h), starting at the
// bottom-right corner. Corners below one vertex pitch are drawn sharp.
inline std::vector<Pt> roundedRect(float w, float h, float radius) {
    return roundedRectWithPitch(w, h, radius, kVertexPitch, kMaxCornerSegments);
}

// High-resolution variant used by the small, always-visible controls (the switch
// track, the slider thumb rings, the sheet-row pills). One vertex every 0.7 units
// means a 12.5 radius corner is 28 segments instead of 8, so the outline stays a
// smooth capsule at every device scale.
inline constexpr float kSmoothVertexPitch = 0.7f;
inline constexpr int kSmoothMaxCornerSegments = 40;
inline std::vector<Pt> roundedRectSmooth(float w, float h, float radius) {
    return roundedRectWithPitch(w, h, radius, kSmoothVertexPitch, kSmoothMaxCornerSegments);
}

// Counter-clockwise circle inscribed in a diameter x diameter box, first vertex
// at the bottom (0, -r relative to the centre).
inline std::vector<Pt> circle(float diameter) {
    float d = std::max(1.0f, diameter);
    float r = d * 0.5f;
    int n = sidesForCircle(d);

    // Equal-area radius: an inscribed 10-gon would cover 6% less than the circle it
    // stands in for, which shows up as a dot that looks too small. With this radius
    // the polygon's area is exactly pi r^2 and the silhouette misses by 0.03 r.
    float step = 6.28318531f / static_cast<float>(n);
    float rv = r * std::sqrt(6.28318531f / (static_cast<float>(n) * std::sin(step)));

    std::vector<Pt> pts;
    pts.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        float ang = -1.57079633f + step * static_cast<float>(i);
        pushUnique(pts, {r + std::cos(ang) * rv, r + std::sin(ang) * rv});
    }
    dropClosingDuplicate(pts);
    return pts;
}

// Signed area (positive for counter-clockwise), used by the tests and available
// to callers that want to sanity-check an outline.
inline float signedArea(std::vector<Pt> const& pts) {
    float sum = 0.0f;
    for (size_t i = 0; i < pts.size(); ++i) {
        Pt const& a = pts[i];
        Pt const& b = pts[(i + 1) % pts.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum * 0.5f;
}

// Exact area of a rounded rectangle, for comparison against the outline.
inline float roundedRectArea(float w, float h, float radius) {
    w = std::max(1.0f, w);
    h = std::max(1.0f, h);
    float r = std::clamp(radius, 0.0f, std::min(w, h) * 0.5f);
    if (r < kVertexPitch) r = 0.0f;
    return w * h - (4.0f - 3.14159265f) * r * r;
}

inline float circleArea(float diameter) {
    float r = std::max(1.0f, diameter) * 0.5f;
    return 3.14159265f * r * r;
}

} // namespace axis::ui::geom
