#include "ScrollFling.hpp"

#include "MobileShellModel.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

namespace axis::ui {

namespace {

// The fling action is tagged so a new touch can cancel it without touching anything
// ScrollLayer itself runs on the content layer.
constexpr int kFlingTag = 7710;

struct Track {
    float lastY = 0.0f;
    double lastT = 0.0;
    float velocity = 0.0f; // content-layer points per second
};

struct Active {
    geode::WeakRef<geode::ScrollLayer> scroll;
    Track track;
};

// Weak, so a sheet that is dismissed between two touches can never leave a dangling
// pointer behind in the armed list.
std::vector<geode::WeakRef<geode::ScrollLayer>>& armed() {
    static std::vector<geode::WeakRef<geode::ScrollLayer>> list;
    return list;
}

void prune() {
    auto& list = armed();
    list.erase(std::remove_if(list.begin(), list.end(),
        [](geode::WeakRef<geode::ScrollLayer> const& w) { return !w.lock(); }), list.end());
}

Active& active() {
    static Active state;
    return state;
}

double nowSeconds() {
    using clock = std::chrono::steady_clock;
    static auto const start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

float contentY(geode::ScrollLayer* scroll) {
    return scroll && scroll->m_contentLayer ? scroll->m_contentLayer->getPositionY() : 0.0f;
}

void stopFling(geode::ScrollLayer* scroll) {
    if (scroll && scroll->m_contentLayer) scroll->m_contentLayer->stopActionByTag(kFlingTag);
}

// A ScrollLayer's content hangs from y = 0 and can be pulled up to viewH - contentH.
void bounds(geode::ScrollLayer* scroll, float& minY, float& maxY) {
    minY = 0.0f;
    maxY = 0.0f;
    if (!scroll || !scroll->m_contentLayer) return;
    float const viewH = scroll->getContentSize().height;
    float const contentH = scroll->m_contentLayer->getContentSize().height;
    minY = std::min(0.0f, viewH - contentH);
}

bool insideScroll(geode::ScrollLayer* scroll, cocos2d::CCPoint const& world) {
    if (!scroll || !scroll->getParent()) return false;
    cocos2d::CCSize const size = scroll->getContentSize();
    cocos2d::CCPoint const anchor = scroll->getAnchorPoint();
    cocos2d::CCPoint origin = scroll->getParent()->convertToWorldSpace(scroll->getPosition());
    float const w = size.width * scroll->getScaleX();
    float const h = size.height * scroll->getScaleY();
    origin.x -= w * anchor.x;
    origin.y -= h * anchor.y;
    return world.x >= origin.x && world.x <= origin.x + w
        && world.y >= origin.y && world.y <= origin.y + h;
}

void startFling(geode::ScrollLayer* scroll, float velocity) {
    if (!scroll || !scroll->m_contentLayer) return;
    float minY = 0.0f;
    float maxY = 0.0f;
    bounds(scroll, minY, maxY);
    float const from = contentY(scroll);
    float const to = model::flingTarget(from, velocity, minY, maxY);
    if (std::abs(to - from) < 1.0f) return;
    stopFling(scroll);
    auto* move = cocos2d::CCEaseExponentialOut::create(
        cocos2d::CCMoveTo::create(model::flingDuration(velocity),
                                  {scroll->m_contentLayer->getPositionX(), to}));
    move->setTag(kFlingTag);
    scroll->m_contentLayer->runAction(move);
}

} // namespace

void armFling(geode::ScrollLayer* scroll) {
    if (!scroll) return;
    prune();
    for (auto const& w : armed()) {
        if (w.lock().data() == scroll) return;
    }
    armed().push_back(geode::WeakRef<geode::ScrollLayer>(scroll));
}

void disarmFling(geode::ScrollLayer* scroll) {
    if (!scroll) return;
    auto& list = armed();
    list.erase(std::remove_if(list.begin(), list.end(),
        [scroll](geode::WeakRef<geode::ScrollLayer> const& w) {
            auto s = w.lock();
            return !s || s.data() == scroll;
        }), list.end());
    if (active().scroll.lock().data() == scroll) active().scroll = geode::WeakRef<geode::ScrollLayer>();
}

void noteTouch(int phase, cocos2d::CCTouch* touch) {
    if (!touch) return;
    auto& state = active();

    if (phase == cocos2d::ccTouchType::CCTOUCHBEGAN) {
        state.scroll = geode::WeakRef<geode::ScrollLayer>();
        prune();
        cocos2d::CCPoint const world = touch->getLocation();
        for (auto const& w : armed()) {
            auto scroll = w.lock();
            if (!scroll || !insideScroll(scroll.data(), world)) continue;
            state.scroll = w;
            break;
        }
        auto scroll = state.scroll.lock();
        if (!scroll) return;
        stopFling(scroll.data());
        state.track.lastY = contentY(scroll.data());
        state.track.lastT = nowSeconds();
        state.track.velocity = 0.0f;
        return;
    }

    auto scroll = state.scroll.lock();
    if (!scroll) return;

    if (phase == cocos2d::ccTouchType::CCTOUCHMOVED) {
        double const now = nowSeconds();
        float const dt = static_cast<float>(std::clamp(now - state.track.lastT, 1.0 / 240.0, 0.15));
        float const y = contentY(scroll.data());
        float const v = (y - state.track.lastY) / dt;
        // Exponential average: one stray frame with a huge delta cannot throw the list
        // across the screen, and a long slow drag ends with a small velocity.
        state.track.velocity = state.track.velocity * 0.65f + v * 0.35f;
        state.track.lastY = y;
        state.track.lastT = now;
        return;
    }

    // ENDED or CANCELLED. A cancel never coasts: the gesture was taken away from us.
    float const v = state.track.velocity;
    state.scroll = geode::WeakRef<geode::ScrollLayer>();
    state.track.velocity = 0.0f;
    if (phase == cocos2d::ccTouchType::CCTOUCHENDED && model::flingWorthIt(v)) {
        startFling(scroll.data(), v);
    }
}

} // namespace axis::ui
