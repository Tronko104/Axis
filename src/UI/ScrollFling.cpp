#include "ScrollFling.hpp"

#include "MobileShellModel.hpp"

#include <Geode/modify/ScrollLayer.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace axis::ui {

namespace {

// The fling action is tagged so a new touch can cancel it without touching anything
// ScrollLayer itself runs on the content layer.
constexpr int kFlingTag = 7710;

struct Track {
    float lastY = 0.0f;
    double lastT = 0.0;
    float velocity = 0.0f; // points per second, content-layer space
};

std::unordered_set<geode::ScrollLayer*>& armed() {
    static std::unordered_set<geode::ScrollLayer*> set;
    return set;
}

std::unordered_map<geode::ScrollLayer*, Track>& tracks() {
    static std::unordered_map<geode::ScrollLayer*, Track> map;
    return map;
}

double nowSeconds() {
    using clock = std::chrono::steady_clock;
    static auto const start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

float contentY(geode::ScrollLayer* scroll) {
    return scroll && scroll->m_contentLayer ? scroll->m_contentLayer->getPositionY() : 0.0f;
}

// A ScrollLayer's content hangs from y = 0 and can be pulled to viewH - contentH.
void bounds(geode::ScrollLayer* scroll, float& minY, float& maxY) {
    minY = 0.0f;
    maxY = 0.0f;
    if (!scroll || !scroll->m_contentLayer) return;
    float const viewH = scroll->getContentSize().height;
    float const contentH = scroll->m_contentLayer->getContentSize().height;
    minY = std::min(0.0f, viewH - contentH);
    maxY = 0.0f;
}

} // namespace

void armFling(geode::ScrollLayer* scroll) {
    if (scroll) armed().insert(scroll);
}

void disarmFling(geode::ScrollLayer* scroll) {
    if (!scroll) return;
    armed().erase(scroll);
    tracks().erase(scroll);
}

} // namespace axis::ui

using namespace axis::ui;

class $modify(AxisScrollFling, geode::ScrollLayer) {
    void stopFling() {
        if (m_contentLayer) m_contentLayer->stopActionByTag(kFlingTag);
    }

    bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent* event) override {
        if (armed().count(this)) stopFling();
        if (armed().count(this)) {
            auto& tr = tracks()[this];
            tr.lastY = contentY(this);
            tr.lastT = nowSeconds();
            tr.velocity = 0.0f;
        }
        return geode::ScrollLayer::ccTouchBegan(touch, event);
    }

    void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent* event) override {
        geode::ScrollLayer::ccTouchMoved(touch, event);
        if (!armed().count(this)) return;
        auto& tr = tracks()[this];
        double const now = nowSeconds();
        float const dt = static_cast<float>(std::clamp(now - tr.lastT, 1.0 / 240.0, 0.15));
        float const y = contentY(this);
        float const v = (y - tr.lastY) / dt;
        // Exponential average: one stray frame with a huge delta cannot throw the list
        // across the screen, and a long slow drag ends with a small velocity.
        tr.velocity = tr.velocity * 0.65f + v * 0.35f;
        tr.lastY = y;
        tr.lastT = now;
    }

    void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent* event) override {
        geode::ScrollLayer::ccTouchEnded(touch, event);
        if (!armed().count(this) || !m_contentLayer) return;
        float const v = tracks()[this].velocity;
        tracks()[this].velocity = 0.0f;
        if (!model::flingWorthIt(v)) return;

        float minY = 0.0f;
        float maxY = 0.0f;
        bounds(this, minY, maxY);
        float const from = contentY(this);
        float const to = model::flingTarget(from, v, minY, maxY);
        if (std::abs(to - from) < 1.0f) return;

        m_contentLayer->stopActionByTag(kFlingTag);
        auto* move = cocos2d::CCEaseExponentialOut::create(
            cocos2d::CCMoveTo::create(model::flingDuration(v), {m_contentLayer->getPositionX(), to}));
        move->setTag(kFlingTag);
        m_contentLayer->runAction(move);
    }

    void ccTouchCancelled(cocos2d::CCTouch* touch, cocos2d::CCEvent* event) override {
        geode::ScrollLayer::ccTouchCancelled(touch, event);
        if (armed().count(this)) tracks()[this].velocity = 0.0f;
    }

    void onExit() override {
        if (m_contentLayer) m_contentLayer->stopActionByTag(kFlingTag);
        disarmFling(this);
        geode::ScrollLayer::onExit();
    }
};
