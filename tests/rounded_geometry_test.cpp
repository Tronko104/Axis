// Proves the outlines the mobile shell hands to CCDrawNode::drawPolygon are
// well-conditioned at every size it actually draws.
//
// The bug this guards against: a fixed eight segments per corner put 36 vertices
// inside a 6 design-unit dot (half a unit apart) and inside the 3 x 32 rail accent
// bar, and those degenerate triangles rasterised as wedges — the "little arrows"
// seen over the chips, the switch knobs, the slider thumb and the status bar.
//
// For every shape the shell builds it checks:
//   * counter-clockwise winding and strict convexity (no reflex, no collinear
//     triple — i.e. no triangle the triangulator can collapse);
//   * neighbouring vertices at least 1.0 design unit apart;
//   * every point inside the (0,0)-(w,h) box the node reports as its size;
//   * the outline area within 2% of the exact rounded-rect / circle area.
//
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Isrc/UI tests/rounded_geometry_test.cpp

#include "RoundedGeometry.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using axis::ui::geom::Pt;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool ok, std::string const& what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}

float distance(Pt a, Pt b) {
    return std::hypot(b.x - a.x, b.y - a.y);
}

// Cross product of (b-a) and (c-b): positive everywhere means the outline turns
// left at every vertex, i.e. counter-clockwise and strictly convex.
float turn(Pt a, Pt b, Pt c) {
    return (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
}

void auditOutline(std::string const& name, std::vector<Pt> const& pts, float w, float h,
                  float exactArea, float areaTolerance, float boxTolerance = 1e-3f) {
    check(pts.size() >= 3, name + ": at least three vertices");
    if (pts.size() < 3) return;

    // Winding.
    check(axis::ui::geom::signedArea(pts) > 0.0f, name + ": counter-clockwise");

    // No vertex pair closer than one unit: this is what "well-conditioned" means.
    float closest = 1e9f;
    for (size_t i = 0; i < pts.size(); ++i) {
        closest = std::min(closest, distance(pts[i], pts[(i + 1) % pts.size()]));
    }
    char buf[256];
    std::snprintf(buf, sizeof buf, "%s: neighbouring vertices >= 1.0 unit apart (got %.3f)",
                  name.c_str(), closest);
    check(closest >= 1.0f, buf);

    // Strict convexity: every turn is clearly positive, so no collinear triple and
    // no reflex corner can reach the triangulator.
    float smallest = 1e9f;
    for (size_t i = 0; i < pts.size(); ++i) {
        Pt const& a = pts[(i + pts.size() - 1) % pts.size()];
        Pt const& b = pts[i];
        Pt const& c = pts[(i + 1) % pts.size()];
        float len = std::max(1e-4f, distance(a, b) * distance(b, c));
        smallest = std::min(smallest, turn(a, b, c) / len);
    }
    std::snprintf(buf, sizeof buf, "%s: every vertex turns left (min sine %.4f)",
                  name.c_str(), smallest);
    check(smallest > 1e-3f, buf);

    // Inside the box the node advertises as its content size.
    bool inside = true;
    for (auto const& p : pts) {
        if (p.x < -boxTolerance || p.y < -boxTolerance ||
            p.x > w + boxTolerance || p.y > h + boxTolerance) inside = false;
    }
    check(inside, name + ": every vertex inside the content box");

    float area = axis::ui::geom::signedArea(pts);
    std::snprintf(buf, sizeof buf, "%s: area %.2f vs exact %.2f", name.c_str(), area, exactArea);
    check(std::fabs(area - exactArea) <= areaTolerance * exactArea, buf);
}

// The outline the shell used to build: fixed eight segments per corner, no dedup.
// Kept here so the defect is measured, not remembered.
struct LegacyOutline {
    std::vector<Pt> pts;
    int zeroLengthEdges = 0;
    float closest = 1e9f;
};

LegacyOutline legacyRoundedRect(float w, float h, float radius) {
    constexpr int kSeg = 8;
    constexpr float kHalfPi = 1.57079633f;
    float r = std::clamp(radius, 0.0f, std::min(w, h) * 0.5f);
    std::vector<Pt> pts;
    if (r < 0.4f) {
        pts = {{0.0f, 0.0f}, {w, 0.0f}, {w, h}, {0.0f, h}};
    } else {
        float cx[4] = {w - r, w - r, r, r};
        float cy[4] = {r, h - r, h - r, r};
        float start[4] = {-kHalfPi, 0.0f, kHalfPi, 3.14159265f};
        for (int c = 0; c < 4; ++c) {
            for (int i = 0; i <= kSeg; ++i) {
                float ang = start[c] + (kHalfPi * static_cast<float>(i)) / static_cast<float>(kSeg);
                pts.push_back({cx[c] + std::cos(ang) * r, cy[c] + std::sin(ang) * r});
            }
        }
    }
    LegacyOutline out;
    out.pts = pts;
    for (size_t i = 0; i < pts.size(); ++i) {
        float d = distance(pts[i], pts[(i + 1) % pts.size()]);
        out.closest = std::min(out.closest, d);
        if (d < 0.05f) ++out.zeroLengthEdges;
    }
    return out;
}

LegacyOutline auditEdges(std::vector<Pt> const& pts) {
    LegacyOutline out;
    out.pts = pts;
    for (size_t i = 0; i < pts.size(); ++i) {
        float d = distance(pts[i], pts[(i + 1) % pts.size()]);
        out.closest = std::min(out.closest, d);
        if (d < 0.05f) ++out.zeroLengthEdges;
    }
    return out;
}

} // namespace

int main() {
    using namespace axis::ui::geom;

    struct RectCase {
        char const* name;
        float w, h, r;
    };
    // Every rounded surface the shell draws, at the numbers its call sites use.
    RectCase const rects[] = {
        {"rail accent bar 3x32 r1.5",        3.0f,  32.0f,  1.5f},
        {"rail indicator 60x44 r10",        60.0f,  44.0f, 10.0f},
        {"rail status badge 58x36 r10",      58.0f,  36.0f, 10.0f},
        {"top bar button 34x34 r9",          34.0f,  34.0f,  9.0f},
        {"search pill 196x32 r16",          196.0f,  32.0f, 16.0f},
        {"quick chip 110x36 r18",           110.0f,  36.0f, 18.0f},
        {"switch track 44x25 r12.5",         44.0f,  25.0f, 12.5f},
        {"module gear 32x32 r8",             32.0f,  32.0f,  8.0f},
        {"slider track 300x7 r3.5",         300.0f,   7.0f,  3.5f},
        {"card 402x320 r12",                402.0f, 320.0f, 12.0f},
        {"badge pill 40x18 r6",              40.0f,  18.0f,  6.0f},
        {"value bubble 52x20 r6",            52.0f,  20.0f,  6.0f},
    };
    for (auto const& c : rects) {
        auto pts = roundedRect(c.w, c.h, c.r);
        auditOutline(c.name, pts, std::max(1.0f, c.w), std::max(1.0f, c.h),
                     roundedRectArea(c.w, c.h, c.r), 0.02f);
    }

    // Dots: chips, status badge, telemetry, bot indicator, switch knob, slider thumb.
    float const discs[] = {6.0f, 7.0f, 7.2f, 13.0f, 18.0f, 19.0f};
    for (float d : discs) {
        auto pts = circle(d);
        // The equal-area radius puts the vertices ~3.4% outside the box; the dot's
        // apparent size is what has to be right, so the box check allows that.
        auditOutline("disc " + std::to_string(static_cast<int>(d * 10) / 10) + "u",
                     pts, d, d, circleArea(d), 0.02f, d * 0.05f);
    }

    // A shape smaller than one vertex pitch is drawn sharp rather than with
    // sub-pixel arcs, and keeps exactly four vertices.
    auto tiny = roundedRect(8.0f, 8.0f, 0.9f);
    check(tiny.size() == 4, "corner below the vertex pitch is drawn sharp (4 vertices)");
    auditOutline("tiny 8x8 r0.9", tiny, 8.0f, 8.0f, roundedRectArea(8.0f, 8.0f, 0.9f), 0.02f);

    // The rail accent bar used to arrive as a 36-vertex capsule inside 3 units.
    auto bar = roundedRect(3.0f, 32.0f, 1.5f);
    check(bar.size() == 4, "3 unit rail bar is a clean quad, not a 36-gon");

    // Circles stay in the 10..32 window at both ends of the scale.
    check(sidesForCircle(6.0f) == 10, "a 6 unit dot is a 10-gon");
    check(sidesForCircle(200.0f) == 32, "a large circle is capped at 32 sides");

    // --- Regression proof: the four shapes that came out as wedges -------------
    struct LegacyCase {
        char const* name;
        float w, h, r;
    };
    LegacyCase const capsules[] = {
        {"switch track 44x25 r12.5", 44.0f, 25.0f, 12.5f},
        {"search pill 196x32 r16",  196.0f, 32.0f, 16.0f},
        {"quick chip 110x36 r18",   110.0f, 36.0f, 18.0f},
        {"slider track 300x7 r3.5", 300.0f,  7.0f,  3.5f},
    };
    for (auto const& c : capsules) {
        LegacyOutline old = legacyRoundedRect(c.w, c.h, c.r);
        LegacyOutline now = auditEdges(roundedRect(c.w, c.h, c.r));
        std::printf("REGRESSION %-26s old: %2zu verts, %d zero-length edges, closest %.3f"
                    " | new: %2zu verts, %d edges, closest %.3f\n",
                    c.name, old.pts.size(), old.zeroLengthEdges, old.closest,
                    now.pts.size(), now.zeroLengthEdges, now.closest);
        check(old.zeroLengthEdges >= 2, std::string(c.name) + ": the old outline had duplicate seam vertices");
        check(now.zeroLengthEdges == 0, std::string(c.name) + ": the new outline has none");
    }

    // The old dot: roundPoly(6,6,3) i.e. 36 vertices inside 6 units.
    LegacyOutline oldDot = legacyRoundedRect(6.0f, 6.0f, 3.0f);
    LegacyOutline newDot = auditEdges(circle(6.0f));
    std::printf("REGRESSION %-26s old: %2zu verts, closest %.3f | new: %2zu verts, closest %.3f\n",
                "status dot 6u", oldDot.pts.size(), oldDot.closest,
                newDot.pts.size(), newDot.closest);
    check(oldDot.closest < 0.6f, "the old 6 unit dot had vertices half a unit apart");
    check(newDot.closest >= 1.0f, "the new 6 unit dot keeps them >= 1 unit apart");

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
