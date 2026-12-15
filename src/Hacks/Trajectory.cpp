// Clean-room Trajectory preview implemented from Geometry Dash / Geode SDK physics APIs.

#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <algorithm>
#include <array>
#include <unordered_map>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::FastConfig;

namespace axis::hacks {

namespace {

bool s_simActive = false;
bool s_simHit = false;
PlayerObject* s_activeSimPlayer = nullptr;

struct TrajectoryLayerData {
    CCDrawNode* drawNode = nullptr;
    PlayerObject* simP1 = nullptr;
    PlayerObject* simP2 = nullptr;
};

std::unordered_map<GJBaseGameLayer*, TrajectoryLayerData> s_trajLayers;

struct ScopedSimGuard {
    bool prevActive;
    bool prevHit;
    PlayerObject* prevPlayer;

    ScopedSimGuard()
        : prevActive(s_simActive), prevHit(s_simHit), prevPlayer(s_activeSimPlayer) {
        s_simActive = true;
        s_simHit = false;
    }

    ~ScopedSimGuard() {
        s_activeSimPlayer = prevPlayer;
        s_simHit = prevHit;
        s_simActive = prevActive;
    }
};

void suppressSimVisuals(PlayerObject* sim) {
    if (!sim) {
        return;
    }
    sim->setVisible(false);
    sim->unscheduleUpdate();
    if (sim->m_regularTrail) sim->m_regularTrail->setVisible(false);
    if (sim->m_shipStreak) sim->m_shipStreak->setVisible(false);
    if (sim->m_waveTrail) sim->m_waveTrail->setVisible(false);
    if (sim->m_dashFireSprite) sim->m_dashFireSprite->setVisible(false);
    if (sim->m_dashParticles) sim->m_dashParticles->setVisible(false);
}

PlayerObject* getOrCreateSimPlayer(GJBaseGameLayer* layer, PlayerObject*& slot) {
    if (slot && slot->getParent()) {
        suppressSimVisuals(slot);
        return slot;
    }
    slot = nullptr;
    if (!layer || !layer->m_objectLayer) {
        return nullptr;
    }
    bool isPlay = (PlayLayer::get() == layer);
    auto* sim = PlayerObject::create(1, 1, layer, layer->m_objectLayer, isPlay);
    if (!sim) {
        return nullptr;
    }
    sim->setID("axis-trajectory-sim-player");
    suppressSimVisuals(sim);
    slot = sim;
    return sim;
}

CCDrawNode* getOrCreateTrajNode(GJBaseGameLayer* layer, TrajectoryLayerData& data) {
    if (data.drawNode && data.drawNode->getParent()) {
        return data.drawNode;
    }
    if (!layer || !layer->m_objectLayer) {
        return nullptr;
    }
    auto* node = CCDrawNode::create();
    node->setID("axis-trajectory-draw");
    layer->m_objectLayer->addChild(node, 1055);
    data.drawNode = node;
    return node;
}

void clonePlayerPhysicsState(PlayerObject* dst, PlayerObject* src) {
    if (!dst || !src) {
        return;
    }
    if (auto* cp = PlayerCheckpoint::create()) {
        src->saveToCheckpoint(cp);
        dst->loadFromCheckpoint(cp);
    }

    dst->m_position = src->m_position;
    dst->setPosition(src->getPosition());
    dst->setRotation(src->getRotation());
    dst->m_yVelocity = src->m_yVelocity;
    dst->m_gravity = src->m_gravity;
    dst->m_gravityMod = src->m_gravityMod;
    dst->m_playerSpeed = src->m_playerSpeed;
    dst->m_vehicleSize = src->m_vehicleSize;
    dst->m_isUpsideDown = src->m_isUpsideDown;
    dst->m_isOnGround = src->m_isOnGround;
    dst->m_touchingGround = src->m_touchingGround;
    dst->m_wasTouchingGround = src->m_wasTouchingGround;
    dst->m_landedSinceFlip = src->m_landedSinceFlip;

    dst->m_isShip = src->m_isShip;
    dst->m_isBird = src->m_isBird;
    dst->m_isBall = src->m_isBall;
    dst->m_isDart = src->m_isDart;
    dst->m_isRobot = src->m_isRobot;
    dst->m_isSpider = src->m_isSpider;
    dst->m_isSwing = src->m_isSwing;
    dst->m_isPlatformer = src->m_isPlatformer;

    dst->m_isDashing = src->m_isDashing;
    dst->m_dashX = src->m_dashX;
    dst->m_dashY = src->m_dashY;
    dst->m_dashAngle = src->m_dashAngle;
    dst->m_dashStartTime = src->m_dashStartTime;

    dst->m_isOnSlope = src->m_isOnSlope;
    dst->m_wasOnSlope = src->m_wasOnSlope;
    dst->m_currentSlope = src->m_currentSlope;
    dst->m_slopeVelocity = src->m_slopeVelocity;
    dst->m_slopeAngle = src->m_slopeAngle;
    dst->m_platformerXVelocity = src->m_platformerXVelocity;
    dst->m_holdingButtons = src->m_holdingButtons;
    dst->m_isDead = false;
    suppressSimVisuals(dst);
}

void drawSimulatedPath(
    GJBaseGameLayer* layer,
    CCDrawNode* drawNode,
    PlayerObject* sim,
    PlayerObject* real,
    bool holdInput,
    int iterations,
    float thickness,
    const ccColor4F& color,
    bool drawEndHitbox
) {
    if (!layer || !drawNode || !sim || !real) {
        return;
    }

    clonePlayerPhysicsState(sim, real);
    s_activeSimPlayer = sim;
    s_simHit = false;

    if (holdInput) {
        sim->pushButton(PlayerButton::Jump);
    } else {
        sim->releaseButton(PlayerButton::Jump);
    }

    constexpr float kStepDt = 1.0f / 240.0f;
    std::vector<CCPoint> points;
    points.reserve(static_cast<size_t>(iterations) + 1);
    points.push_back(sim->getPosition());

    for (int i = 0; i < iterations; ++i) {
        sim->update(kStepDt);
        layer->checkCollisions(sim, kStepDt, false);
        suppressSimVisuals(sim);
        points.push_back(sim->getPosition());
        if (s_simHit || sim->m_isDead) {
            break;
        }
    }

    float segRadius = std::clamp(thickness, 0.5f, 5.0f) * 0.65f;
    for (size_t i = 1; i < points.size(); ++i) {
        drawNode->drawSegment(points[i - 1], points[i], segRadius, color);
    }

    if (drawEndHitbox && !points.empty()) {
        CCRect box = sim->getObjectRect();
        if (box.size.width > 0.0f && box.size.height > 0.0f) {
            std::array<CCPoint, 4> corners = {{
                {box.getMinX(), box.getMinY()},
                {box.getMaxX(), box.getMinY()},
                {box.getMaxX(), box.getMaxY()},
                {box.getMinX(), box.getMaxY()}
            }};
            ccColor4F fill{color.r, color.g, color.b, 0.18f};
            drawNode->drawPolygon(corners.data(), 4, fill, segRadius * 0.8f, color);
        }
    }
}

ccColor4F toTrajColor(const std::array<float, 4>& rgba) {
    return {
        std::clamp(rgba[0], 0.0f, 1.0f),
        std::clamp(rgba[1], 0.0f, 1.0f),
        std::clamp(rgba[2], 0.0f, 1.0f),
        std::clamp(rgba[3], 0.25f, 1.0f)
    };
}

} // namespace

bool isTrajectorySimulating() {
    // The Input Buffer's hidden copy also runs the game's own physics; the mod's
    // simulation guards (no triggers, no effects, plain update path) apply to it too.
    return s_simActive || isInputBufferSimulating();
}

bool isTrajectorySimPlayer(PlayerObject* player) {
    return s_simActive && player && player == s_activeSimPlayer;
}

void markTrajectorySimHit() {
    if (s_simActive) {
        s_simHit = true;
    }
}

void clearTrajectoryState(GJBaseGameLayer* layer) {
    if (!layer) {
        return;
    }
    auto it = s_trajLayers.find(layer);
    if (it == s_trajLayers.end()) {
        return;
    }
    if (it->second.drawNode) {
        it->second.drawNode->clear();
        it->second.drawNode->setVisible(false);
    }
    if (layer != PlayLayer::get() && layer != LevelEditorLayer::get()) {
        s_trajLayers.erase(it);
    } else {
        it->second.simP1 = nullptr;
        it->second.simP2 = nullptr;
        it->second.drawNode = nullptr;
        s_trajLayers.erase(it);
    }
}

void updateTrajectoryPreview(GJBaseGameLayer* layer, bool allowDraw) {
    if (!layer || !layer->m_objectLayer || s_simActive) {
        return;
    }

    auto const& fast = Config::get().fast();
    if (!fast.showTrajectory || !allowDraw || !layer->m_player1) {
        auto it = s_trajLayers.find(layer);
        if (it != s_trajLayers.end() && it->second.drawNode) {
            it->second.drawNode->clear();
            it->second.drawNode->setVisible(false);
        }
        return;
    }

    auto& data = s_trajLayers[layer];
    CCDrawNode* drawNode = getOrCreateTrajNode(layer, data);
    if (!drawNode) {
        return;
    }
    drawNode->clear();
    drawNode->setVisible(true);

    int iterations = std::clamp(fast.showTrajectoryIterations, 10, 1200);
    ccColor4F holdCol = toTrajColor(fast.showTrajectoryHoldColor);
    ccColor4F releaseCol = toTrajColor(fast.showTrajectoryReleaseColor);

    ScopedSimGuard guard;

    if (fast.showTrajectoryP1 && layer->m_player1 && !layer->m_player1->m_isDead) {
        if (auto* sim1 = getOrCreateSimPlayer(layer, data.simP1)) {
            drawSimulatedPath(layer, drawNode, sim1, layer->m_player1, true, iterations, fast.showTrajectoryThickness, holdCol, fast.showTrajectoryHitbox);
            drawSimulatedPath(layer, drawNode, sim1, layer->m_player1, false, iterations, fast.showTrajectoryThickness, releaseCol, fast.showTrajectoryHitbox);
        }
    }

    if (fast.showTrajectoryP2 && layer->m_gameState.m_isDualMode && layer->m_player2 && !layer->m_player2->m_isDead) {
        if (auto* sim2 = getOrCreateSimPlayer(layer, data.simP2)) {
            drawSimulatedPath(layer, drawNode, sim2, layer->m_player2, true, iterations, fast.showTrajectoryThickness, holdCol, fast.showTrajectoryHitbox);
            drawSimulatedPath(layer, drawNode, sim2, layer->m_player2, false, iterations, fast.showTrajectoryThickness, releaseCol, fast.showTrajectoryHitbox);
        }
    }
}

class $modify(AxisTrajectoryPlayerHook, PlayerObject) {
    void stopDashing() {
        PlayerObject::stopDashing();
        if (isTrajectorySimPlayer(this) && m_dashFireSprite) {
            m_dashFireSprite->setVisible(false);
        }
    }
};

class $modify(AxisTrajectoryPlayHook, PlayLayer) {
    void playEndAnimationToPos(cocos2d::CCPoint position) {
        if (isTrajectorySimulating()) {
            markTrajectorySimHit();
            return;
        }
        PlayLayer::playEndAnimationToPos(position);
    }

    void playPlatformerEndAnimationToPos(cocos2d::CCPoint position, bool instant) {
        if (isTrajectorySimulating()) {
            markTrajectorySimHit();
            return;
        }
        PlayLayer::playPlatformerEndAnimationToPos(position, instant);
    }
};

} // namespace axis::hacks
