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

// Same ownership rule as the hitboxes overlay: never keep a raw node or player
// pointer past the layer it belongs to. WeakRefs make a freed pointer impossible to
// lock, and the owner WeakRef drops an entry when a layer address is reused.
struct TrajectoryLayerData {
    geode::WeakRef<GJBaseGameLayer> owner;
    geode::WeakRef<CCDrawNode> drawNode;
    geode::Ref<cocos2d::CCLayer> simRoot;
    geode::WeakRef<PlayerObject> simP1;
    geode::WeakRef<PlayerObject> simP2;
};

std::unordered_map<GJBaseGameLayer*, TrajectoryLayerData> s_trajLayers;

TrajectoryLayerData* findTrajectoryLayer(GJBaseGameLayer* layer) {
    if (!layer) {
        return nullptr;
    }
    auto it = s_trajLayers.find(layer);
    if (it == s_trajLayers.end()) {
        return nullptr;
    }
    auto owner = it->second.owner.lock();
    if (owner && owner.data() == layer) {
        return &it->second;
    }
    s_trajLayers.erase(it);
    return nullptr;
}

TrajectoryLayerData& trajectoryLayerFor(GJBaseGameLayer* layer) {
    if (auto* existing = findTrajectoryLayer(layer)) {
        return *existing;
    }
    auto& data = s_trajLayers[layer];
    data.owner = geode::WeakRef<GJBaseGameLayer>(layer);
    return data;
}

void purgeDeadTrajectoryLayers() {
    for (auto it = s_trajLayers.begin(); it != s_trajLayers.end();) {
        auto owner = it->second.owner.lock();
        if (owner) {
            ++it;
        } else {
            it = s_trajLayers.erase(it);
        }
    }
}

CCDrawNode* liveTrajectoryNode(TrajectoryLayerData& data) {
    if (auto ref = data.drawNode.lock()) {
        return ref.data();
    }
    return nullptr;
}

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

PlayerObject* getOrCreateSimPlayer(GJBaseGameLayer* layer, geode::Ref<cocos2d::CCLayer>& root,
                                   geode::WeakRef<PlayerObject>& slot) {
    if (auto ref = slot.lock()) {
        PlayerObject* sim = ref.data();
        if (sim && sim->getParent()) {
            suppressSimVisuals(sim);
            return sim;
        }
    }
    if (!layer) {
        return nullptr;
    }
    if (!root || root->getParent() != static_cast<CCNode*>(layer)) {
        if (root && root->getParent()) {
            root->removeFromParent();
        }
        root = cocos2d::CCLayer::create();
        if (!root) {
            return nullptr;
        }
        root->setID("axis-trajectory-sim-root");
        root->setVisible(false);
        layer->addChild(root);
    }
    // PlayerObject::create does not parent the player, and the fifth argument is false
    // so the preview copy never counts as a real play-layer player.
    auto* sim = PlayerObject::create(1, 1, layer, root, false);
    if (!sim) {
        return nullptr;
    }
    sim->setID("axis-trajectory-sim-player");
    root->addChild(sim);
    suppressSimVisuals(sim);
    slot = geode::WeakRef<PlayerObject>(sim);
    return sim;
}

CCDrawNode* getOrCreateTrajNode(GJBaseGameLayer* layer, TrajectoryLayerData& data) {
    if (!layer || !layer->m_objectLayer) {
        return nullptr;
    }
    if (CCDrawNode* existing = liveTrajectoryNode(data)) {
        if (existing->getParent() == layer->m_objectLayer) {
            return existing;
        }
        if (existing->getParent()) {
            existing->removeFromParent();
        }
    }
    auto* node = CCDrawNode::create();
    if (!node) {
        return nullptr;
    }
    node->setID("axis-trajectory-draw");
    layer->m_objectLayer->addChild(node, 1055);
    data.drawNode = geode::WeakRef<CCDrawNode>(node);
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
        // ignoreDamage=true: a hazard returns 1 without running destroyPlayer.
        int const hit = layer->checkCollisions(sim, kStepDt, true);
        suppressSimVisuals(sim);
        points.push_back(sim->getPosition());
        if (hit != 0 || s_simHit || sim->m_isDead) {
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
    auto owner = it->second.owner.lock();
    if (owner && owner.data() == layer) {
        if (CCDrawNode* node = liveTrajectoryNode(it->second)) {
            node->clear();
            node->setVisible(false);
        }
    }
    // Stale entry (owner gone, address reused) is dropped without touching its node.
    s_trajLayers.erase(it);
}

void updateTrajectoryPreview(GJBaseGameLayer* layer, bool allowDraw) {
    if (!layer || !layer->m_objectLayer || s_simActive) {
        return;
    }

    auto const& fast = Config::get().fast();
    if (!fast.showTrajectory || !allowDraw || !layer->m_player1) {
        if (auto* data = findTrajectoryLayer(layer)) {
            if (CCDrawNode* node = liveTrajectoryNode(*data)) {
                node->clear();
                node->setVisible(false);
            }
        }
        return;
    }

    purgeDeadTrajectoryLayers();
    auto& data = trajectoryLayerFor(layer);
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
        if (auto* sim1 = getOrCreateSimPlayer(layer, data.simRoot, data.simP1)) {
            drawSimulatedPath(layer, drawNode, sim1, layer->m_player1, true, iterations, fast.showTrajectoryThickness, holdCol, fast.showTrajectoryHitbox);
            drawSimulatedPath(layer, drawNode, sim1, layer->m_player1, false, iterations, fast.showTrajectoryThickness, releaseCol, fast.showTrajectoryHitbox);
        }
    }

    if (fast.showTrajectoryP2 && layer->m_gameState.m_isDualMode && layer->m_player2 && !layer->m_player2->m_isDead) {
        if (auto* sim2 = getOrCreateSimPlayer(layer, data.simRoot, data.simP2)) {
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
