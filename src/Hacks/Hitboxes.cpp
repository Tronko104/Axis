// Clean-room Hitboxes & Trail overlay implemented from Geometry Dash / Geode SDK APIs.

#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::FastConfig;

namespace axis::hacks {

namespace {

enum class HitboxKind {
    Ignore,
    Solid,
    Hazard,
    Passable,
    Special
};

struct TrailSnapshot {
    CCRect outer;
    CCRect inner;
    bool halfTick = false;
};

// Every pointer the overlay keeps is a WeakRef, and each entry remembers the layer it
// belongs to. A level layer (PlayLayer / LevelEditorLayer) can be destroyed and a new
// one allocated at the same address; the old raw overlay node, death object and raw
// map key then pointed into memory that no longer belonged to the overlay. Locking a
// WeakRef never dereferences freed memory, and an entry whose layer is gone is dropped
// before it can be reused.
struct HitboxLayerData {
    geode::WeakRef<GJBaseGameLayer> owner;
    geode::WeakRef<CCDrawNode> node;
    bool suppressedNativeDebug = false;
    geode::WeakRef<GameObject> deathObject;
    std::deque<TrailSnapshot> trailP1;
    std::deque<TrailSnapshot> trailP2;
    // Every object the layer still owns: its CCArray (m_objects) retains each
    // GameObject, so a pointer in this set cannot be freed. Section buckets are raw
    // pointers kept by the game, and a mod can remove or destroy an object during the
    // frame while a bucket still hands out that address. Membership is checked by
    // address only, before any field, vtable call or getObjectRect on the candidate.
    std::unordered_set<GameObject*> liveObjects;
    uint64_t liveObjectsHash = 0;
    unsigned int liveObjectsCount = 0;
    bool liveObjectsBuilt = false;
};

std::unordered_map<GJBaseGameLayer*, HitboxLayerData> s_hitboxLayers;
std::unordered_set<GameObject*> s_visitedObjects;
std::vector<GameObject*> s_candidates;

// Entry for `layer`, or nullptr. A key match whose owner WeakRef expired (or now
// resolves to a different object) is a leftover from a destroyed layer: erase it
// without touching its node or objects.
HitboxLayerData* findHitboxLayer(GJBaseGameLayer* layer) {
    if (!layer) {
        return nullptr;
    }
    auto it = s_hitboxLayers.find(layer);
    if (it == s_hitboxLayers.end()) {
        return nullptr;
    }
    auto owner = it->second.owner.lock();
    if (owner && owner.data() == layer) {
        return &it->second;
    }
    s_hitboxLayers.erase(it);
    return nullptr;
}

HitboxLayerData& hitboxLayerFor(GJBaseGameLayer* layer) {
    if (auto* existing = findHitboxLayer(layer)) {
        return *existing;
    }
    auto& data = s_hitboxLayers[layer];
    data.owner = geode::WeakRef<GJBaseGameLayer>(layer);
    return data;
}

void purgeDeadHitboxLayers() {
    for (auto it = s_hitboxLayers.begin(); it != s_hitboxLayers.end();) {
        auto owner = it->second.owner.lock();
        if (owner) {
            ++it;
        } else {
            it = s_hitboxLayers.erase(it);
        }
    }
}

CCDrawNode* liveOverlayNode(HitboxLayerData& data) {
    if (auto ref = data.node.lock()) {
        return ref.data();
    }
    return nullptr;
}

uint64_t hashLayerObjectArray(CCArray* objects, unsigned int count) {
    uint64_t hash = 1469598103934665603ULL;
    for (unsigned int i = 0; i < count; ++i) {
        hash ^= static_cast<uint64_t>(reinterpret_cast<uintptr_t>(objects->objectAtIndex(i)));
        hash *= 1099511628211ULL;
    }
    return hash;
}

// Rebuilds the layer's live-object set from its retained object array (m_objects)
// whenever that array changed. Only the retained array is read, never the section
// buckets, so a stale section pointer never reaches an object dereference.
void refreshLiveObjects(GJBaseGameLayer* layer, HitboxLayerData& data) {
    CCArray* objects = layer ? layer->m_objects : nullptr;
    if (!objects) {
        data.liveObjects.clear();
        data.liveObjectsBuilt = false;
        data.liveObjectsCount = 0;
        data.liveObjectsHash = 0;
        return;
    }
    unsigned int const count = objects->count();
    uint64_t const hash = hashLayerObjectArray(objects, count);
    if (data.liveObjectsBuilt && data.liveObjectsCount == count && data.liveObjectsHash == hash) {
        return;
    }
    data.liveObjects.clear();
    data.liveObjects.reserve(count);
    for (unsigned int i = 0; i < count; ++i) {
        if (auto* obj = static_cast<GameObject*>(objects->objectAtIndex(i))) {
            data.liveObjects.insert(obj);
        }
    }
    data.liveObjectsCount = count;
    data.liveObjectsHash = hash;
    data.liveObjectsBuilt = true;
}

bool isLiveLayerObject(HitboxLayerData const& data, GameObject* obj) {
    return obj && data.liveObjects.find(obj) != data.liveObjects.end();
}

ccColor4F makeColor4F(const std::array<float, 4>& rgba, float alphaMul) {
    return {
        std::clamp(rgba[0], 0.0f, 1.0f),
        std::clamp(rgba[1], 0.0f, 1.0f),
        std::clamp(rgba[2], 0.0f, 1.0f),
        std::clamp(rgba[3] * alphaMul, 0.0f, 1.0f)
    };
}

HitboxKind classifyGameObject(GameObject* obj) {
    if (!obj) {
        return HitboxKind::Ignore;
    }

    switch (obj->m_objectType) {
        case GameObjectType::Hazard:
        case GameObjectType::AnimatedHazard:
            return HitboxKind::Hazard;

        case GameObjectType::Slope:
            if (obj->m_slopeIsHazard) {
                return HitboxKind::Hazard;
            }
            return obj->m_isPassable ? HitboxKind::Passable : HitboxKind::Solid;

        case GameObjectType::Solid:
        case GameObjectType::Breakable:
        case GameObjectType::CollisionObject:
            return obj->m_isPassable ? HitboxKind::Passable : HitboxKind::Solid;

        case GameObjectType::InverseGravityPortal:
        case GameObjectType::NormalGravityPortal:
        case GameObjectType::ShipPortal:
        case GameObjectType::CubePortal:
        case GameObjectType::BallPortal:
        case GameObjectType::RegularSizePortal:
        case GameObjectType::MiniSizePortal:
        case GameObjectType::UfoPortal:
        case GameObjectType::WavePortal:
        case GameObjectType::RobotPortal:
        case GameObjectType::SpiderPortal:
        case GameObjectType::SwingPortal:
        case GameObjectType::DualPortal:
        case GameObjectType::SoloPortal:
        case GameObjectType::InverseMirrorPortal:
        case GameObjectType::NormalMirrorPortal:
        case GameObjectType::TeleportPortal:
        case GameObjectType::GravityTogglePortal:
        case GameObjectType::YellowJumpPad:
        case GameObjectType::PinkJumpPad:
        case GameObjectType::GravityPad:
        case GameObjectType::RedJumpPad:
        case GameObjectType::SpiderPad:
        case GameObjectType::YellowJumpRing:
        case GameObjectType::PinkJumpRing:
        case GameObjectType::GravityRing:
        case GameObjectType::GreenRing:
        case GameObjectType::DropRing:
        case GameObjectType::RedJumpRing:
        case GameObjectType::CustomRing:
        case GameObjectType::DashRing:
        case GameObjectType::GravityDashRing:
        case GameObjectType::SpiderOrb:
        case GameObjectType::TeleportOrb:
        case GameObjectType::SecretCoin:
        case GameObjectType::UserCoin:
        case GameObjectType::Collectible:
        case GameObjectType::Special:
            return HitboxKind::Special;

        default:
            return HitboxKind::Ignore;
    }
}

void drawPolyBox(
    CCDrawNode* node,
    const CCPoint* pts,
    unsigned int count,
    const ccColor4F& border,
    float strokeHalfWidth,
    bool fill
) {
    if (!node || !pts || count < 3) {
        return;
    }
    // Eclipse's fill reads through the outline at 25% instead of dyeing the object:
    // the border stays the readable part, the translucent face only adds depth.
    ccColor4F fillCol = fill
        ? ccColor4F{border.r, border.g, border.b, border.a * 0.25f}
        : ccColor4F{0.0f, 0.0f, 0.0f, 0.0f};
    node->drawPolygon(const_cast<CCPoint*>(pts), count, fillCol, strokeHalfWidth, border);
}

void drawAxisRect(
    CCDrawNode* node,
    const CCRect& rect,
    const ccColor4F& border,
    float strokeHalfWidth,
    bool fill
) {
    if (rect.size.width <= 0.0f || rect.size.height <= 0.0f) {
        return;
    }
    std::array<CCPoint, 4> corners = {{
        {rect.getMinX(), rect.getMinY()},
        {rect.getMaxX(), rect.getMinY()},
        {rect.getMaxX(), rect.getMaxY()},
        {rect.getMinX(), rect.getMaxY()}
    }};
    drawPolyBox(node, corners.data(), 4, border, strokeHalfWidth, fill);
}

void drawCircleApprox(
    CCDrawNode* node,
    const CCPoint& center,
    float radius,
    const ccColor4F& border,
    float strokeHalfWidth,
    bool fill
) {
    if (radius <= 0.0f) {
        return;
    }
    constexpr unsigned int kSegments = 28;
    std::array<CCPoint, kSegments> ring{};
    constexpr float kTwoPi = 6.28318530718f;
    for (unsigned int i = 0; i < kSegments; ++i) {
        float angle = (kTwoPi * static_cast<float>(i)) / static_cast<float>(kSegments);
        ring[i] = CCPoint{
            center.x + std::cos(angle) * radius,
            center.y + std::sin(angle) * radius
        };
    }
    drawPolyBox(node, ring.data(), kSegments, border, strokeHalfWidth, fill);
}

void drawRotatedRect(
    CCDrawNode* node,
    const CCRect& rect,
    float degrees,
    const ccColor4F& border,
    float strokeHalfWidth,
    bool fill
) {
    if (rect.size.width <= 0.0f || rect.size.height <= 0.0f) {
        return;
    }
    CCPoint center{rect.getMidX(), rect.getMidY()};
    float hw = rect.size.width * 0.5f;
    float hh = rect.size.height * 0.5f;
    float rad = -CC_DEGREES_TO_RADIANS(degrees);
    float c = std::cos(rad);
    float s = std::sin(rad);

    std::array<CCPoint, 4> local = {{
        {-hw, -hh},
        { hw, -hh},
        { hw,  hh},
        {-hw,  hh}
    }};
    std::array<CCPoint, 4> world{};
    for (size_t i = 0; i < 4; ++i) {
        world[i] = CCPoint{
            center.x + local[i].x * c - local[i].y * s,
            center.y + local[i].x * s + local[i].y * c
        };
    }
    drawPolyBox(node, world.data(), 4, border, strokeHalfWidth, fill);
}

void drawObjectHitbox(
    CCDrawNode* node,
    GameObject* obj,
    const ccColor4F& border,
    float strokeHalfWidth,
    bool fill,
    bool axisAlignedOnly
) {
    if (!obj) {
        return;
    }

    // Only hazards use the object radius (saws, spikes, circular dangers). Solids
    // such as round blocks still need their real rect/oriented box, otherwise the
    // hitbox looked nothing like the object it was supposed to describe.
    bool const isHazard = obj->m_objectType == GameObjectType::Hazard ||
                          obj->m_objectType == GameObjectType::AnimatedHazard;
    float circleRad = isHazard ? obj->getObjectRadius() : 0.0f;
    if (!axisAlignedOnly && circleRad > 0.0f) {
        drawCircleApprox(node, obj->getPosition(), circleRad, border, strokeHalfWidth, fill);
        return;
    }

    CCRect rect = obj->getObjectRect();
    if (rect.size.width <= 0.0f || rect.size.height <= 0.0f) {
        return;
    }

    if (!axisAlignedOnly && obj->m_objectType == GameObjectType::Slope) {
        // Same corner mapping as Eclipse: slopeDirection selects which corner is
        // the missing one, so the triangle sits on the real 45-degree face.
        std::array<CCPoint, 3> tri = {{
            {rect.getMinX(), rect.getMinY()},
            {rect.getMinX(), rect.getMaxY()},
            {rect.getMaxX(), rect.getMinY()}
        }};
        CCPoint const topRight{rect.getMaxX(), rect.getMaxY()};
        switch (obj->m_slopeDirection) {
            case 0:
            case 7:
                tri[1] = topRight;
                break;
            case 1:
            case 5:
                tri[0] = topRight;
                break;
            case 3:
            case 6:
                tri[2] = topRight;
                break;
            default:
                break;
        }
        drawPolyBox(node, tri.data(), 3, border, strokeHalfWidth, fill);
        return;
    }

    if (!axisAlignedOnly) {
        if (obj->m_isOrientedBoxDirty) {
            obj->updateOrientedBox();
        }
        if (auto* obb = obj->getOrientedBox()) {
            drawPolyBox(node, obb->m_corners.data(), 4, border, strokeHalfWidth, fill);
            return;
        }
    }

    drawAxisRect(node, rect, border, strokeHalfWidth, fill);
}

void drawPlayerHitboxes(
    CCDrawNode* node,
    PlayerObject* player,
    const FastConfig& fast,
    float alpha,
    float strokeHalfWidth
) {
    if (!player) {
        return;
    }

    // Eclipse's player hitbox is two axis-aligned rectangles: the full outer box in
    // red and the real collision box at 0.25 of its size in green. Axis used a 0.3
    // inner box plus an always-on rotated orange outline, which is why it read as a
    // different (and much noisier) hitbox overlay.
    CCRect outer = player->getObjectRect();
    if (fast.showHitboxesPlayer) {
        ccColor4F playerCol{1.0f, 0.0f, 0.0f, alpha};
        drawAxisRect(node, outer, playerCol, strokeHalfWidth, fast.showHitboxesFill);
    }

    if (fast.showHitboxesPlayerRot) {
        ccColor4F rotCol{1.0f, 0.65f, 0.1f, alpha};
        // The real OBB follows the ship/ball rotation; the old rotated AABB was a
        // rectangle around the sprite and read as a second, wrong hitbox.
        if (player->m_isOrientedBoxDirty) {
            player->updateOrientedBox();
        }
        if (auto* obb = player->getOrientedBox()) {
            drawPolyBox(node, obb->m_corners.data(), 4, rotCol, strokeHalfWidth, false);
        } else {
            drawRotatedRect(node, outer, player->getRotation(), rotCol, strokeHalfWidth, false);
        }
    }

    if (fast.showHitboxesPlayerCol) {
        float const innerScale = 0.25f; // Eclipse's inner player box
        CCRect inner = player->getObjectRect(innerScale, innerScale);
        ccColor4F innerCol{0.0f, 1.0f, 0.0f, alpha};
        drawAxisRect(node, inner, innerCol, strokeHalfWidth, fast.showHitboxesFill);
    }
}

void computeVisibleWorldBounds(CCLayer* objectLayer, float& outMinX, float& outMaxX, float& outMinY, float& outMaxY) {
    auto winSize = CCDirector::sharedDirector()->getWinSize();
    std::array<CCPoint, 4> corners = {{
        objectLayer->convertToNodeSpace(CCPoint{0.0f, 0.0f}),
        objectLayer->convertToNodeSpace(CCPoint{winSize.width, 0.0f}),
        objectLayer->convertToNodeSpace(CCPoint{0.0f, winSize.height}),
        objectLayer->convertToNodeSpace(CCPoint{winSize.width, winSize.height})
    }};
    outMinX = corners[0].x;
    outMaxX = corners[0].x;
    outMinY = corners[0].y;
    outMaxY = corners[0].y;
    for (size_t i = 1; i < 4; ++i) {
        outMinX = std::min(outMinX, corners[i].x);
        outMaxX = std::max(outMaxX, corners[i].x);
        outMinY = std::min(outMinY, corners[i].y);
        outMaxY = std::max(outMaxY, corners[i].y);
    }
    constexpr float kPad = 240.0f;
    outMinX -= kPad;
    outMaxX += kPad;
    outMinY -= kPad;
    outMaxY += kPad;
}

CCDrawNode* ensureOverlayNode(GJBaseGameLayer* layer, HitboxLayerData& data) {
    if (!layer || !layer->m_objectLayer) {
        return nullptr;
    }
    CCNode* parent = (layer->m_debugDrawNode && layer->m_debugDrawNode->getParent())
        ? layer->m_debugDrawNode->getParent()
        : static_cast<CCNode*>(layer->m_objectLayer);
    if (!parent) {
        return nullptr;
    }
    if (CCDrawNode* existing = liveOverlayNode(data)) {
        if (existing->getParent() == parent) {
            return existing;
        }
        // The scene or debug layer changed: never draw through a node that now
        // belongs to another parent.
        if (existing->getParent()) {
            existing->removeFromParent();
        }
    }
    auto* node = CCDrawNode::create();
    if (!node) {
        return nullptr;
    }
    node->setID("axis-hitbox-overlay");
    int z = layer->m_debugDrawNode ? (layer->m_debugDrawNode->getZOrder() + 1) : 1050;
    parent->addChild(node, z);
    data.node = geode::WeakRef<CCDrawNode>(node);
    return node;
}

void appendTrailSample(std::deque<TrailSnapshot>& deque, PlayerObject* player, bool isHalfTick, int maxDraw, bool uncapped) {
    if (!player) {
        return;
    }
    float innerScale = 0.25f;
    deque.push_back({
        player->getObjectRect(),
        player->getObjectRect(innerScale, innerScale),
        isHalfTick
    });
    if (!uncapped) {
        while (static_cast<int>(deque.size()) > maxDraw) {
            deque.pop_front();
        }
    }
}

void drawTrailQueue(
    CCDrawNode* node,
    const std::deque<TrailSnapshot>& queue,
    const FastConfig& fast,
    float strokeHalfWidth,
    float viewMinX,
    float viewMaxX
) {
    float trailAlpha = std::clamp(fast.showHitboxesTrailOpacity, 0.0f, 100.0f) / 100.0f;
    if (trailAlpha <= 0.0f) {
        return;
    }
    ccColor4F outerCol{1.0f, 0.2f, 0.2f, trailAlpha};
    ccColor4F innerCol{0.15f, 0.95f, 0.35f, trailAlpha};
    ccColor4F halfCol{0.2f, 0.95f, 1.0f, trailAlpha};

    for (const auto& sample : queue) {
        if (sample.outer.getMaxX() < viewMinX || sample.outer.getMinX() > viewMaxX) {
            continue;
        }
        bool useHalf = fast.showHitboxesTrailHighlightHalf && sample.halfTick;
        if (fast.showHitboxesPlayer || !fast.showHitboxesPlayerCol) {
            drawAxisRect(node, sample.outer, useHalf ? halfCol : outerCol, strokeHalfWidth, false);
        }
        if (fast.showHitboxesPlayerCol) {
            drawAxisRect(node, sample.inner, useHalf ? halfCol : innerCol, strokeHalfWidth, false);
        }
    }
}

} // namespace

void recordHitboxTrailTick(GJBaseGameLayer* layer, bool isHalfTick, bool editorPlaying) {
    if (!layer || !layer->m_player1 || isTrajectorySimulating()) {
        return;
    }
    auto const& fast = Config::get().fast();
    bool wantTrail = fast.showHitboxesTrail || (fast.showHitboxesOnDeath && fast.showHitboxesOnDeathTrail);
    if (!wantTrail) {
        return;
    }

    auto const& runtime = getRuntimeState();
    auto* pl = PlayLayer::get();
    auto* ed = LevelEditorLayer::get();

    bool aliveInPlay = (pl == layer) && !runtime.isDead && !pl->m_hasCompletedLevel && !layer->m_player1->m_isDead;
    bool aliveInEd = (ed == layer) && editorPlaying && !runtime.editorDead && !layer->m_player1->m_isDead;
    if (!aliveInPlay && !aliveInEd) {
        return;
    }

    purgeDeadHitboxLayers();
    auto& data = hitboxLayerFor(layer);
    int maxDraw = std::clamp(fast.showHitboxesTrailMaxDraw, 10, 2400);
    bool uncapped = (ed == layer) && fast.showHitboxesTrailUncappedEditor;

    appendTrailSample(data.trailP1, layer->m_player1, isHalfTick, maxDraw, uncapped);
    if (layer->m_gameState.m_isDualMode && layer->m_player2 && !layer->m_player2->m_isDead) {
        appendTrailSample(data.trailP2, layer->m_player2, isHalfTick, maxDraw, uncapped);
    }
}

void recordHitboxDeathObject(GJBaseGameLayer* layer, GameObject* obj) {
    if (!layer || !obj || isTrajectorySimulating()) {
        return;
    }
    hitboxLayerFor(layer).deathObject = geode::WeakRef<GameObject>(obj);
}

void resetHitboxTrail(GJBaseGameLayer* layer) {
    auto* data = findHitboxLayer(layer);
    if (!data) {
        return;
    }
    data->deathObject = geode::WeakRef<GameObject>();
    data->trailP1.clear();
    data->trailP2.clear();
    if (CCDrawNode* node = liveOverlayNode(*data)) {
        node->clear();
        node->setVisible(false);
    }
}

void clearHitboxesState(GJBaseGameLayer* layer) {
    if (!layer) {
        return;
    }
    auto it = s_hitboxLayers.find(layer);
    if (it != s_hitboxLayers.end()) {
        auto owner = it->second.owner.lock();
        if (owner && owner.data() == layer) {
            if (CCDrawNode* node = liveOverlayNode(it->second)) {
                node->clear();
                node->setVisible(false);
            }
        }
        // A stale entry (owner expired: the layer was destroyed and this address was
        // reused) must not be touched; drop it as it is.
        s_hitboxLayers.erase(it);
    }
}

void updateHitboxesAndTrail(GJBaseGameLayer* layer, bool isPlaying) {
    if (!layer || !layer->m_objectLayer || isTrajectorySimulating()) {
        return;
    }

    auto& cfg = Config::get();
    auto const& fast = cfg.fast();
    auto const& runtime = getRuntimeState();
    auto* pl = PlayLayer::get();
    auto* ed = LevelEditorLayer::get();
    bool isPlayLayer = (pl == layer);
    bool isEditorLayer = (ed == layer);

    bool nativeRobtopDebug = false;
    if (isPlayLayer && pl) {
        nativeRobtopDebug = pl->m_isPracticeMode && GameManager::sharedState()->getGameVariable("0166");
    } else if (isEditorLayer) {
        nativeRobtopDebug = GameManager::sharedState()->getGameVariable("0045");
    }

    bool deadState = isPlayLayer ? runtime.isDead : runtime.editorDead;
    bool deathHitboxesActive = fast.showHitboxesOnDeath &&
        (deadState || (isPlaying && fast.showHitboxesOnDeathNoclip && runtime.noclipCollidingNow));
    bool showHitboxes = fast.showHitboxes || deathHitboxesActive;

    bool drawTrail = false;
    if (fast.showHitboxesTrail) {
        if (isEditorLayer && fast.showHitboxesTrailAlwaysEditor) {
            drawTrail = true;
        } else {
            drawTrail = !fast.showHitboxesTrailRequireHB || showHitboxes || nativeRobtopDebug;
        }
    } else if (deathHitboxesActive && fast.showHitboxesOnDeathTrail) {
        drawTrail = true;
    }

    purgeDeadHitboxLayers();
    if (!showHitboxes && !drawTrail) {
        if (auto* data = findHitboxLayer(layer)) {
            if (CCDrawNode* node = liveOverlayNode(*data)) {
                node->clear();
                node->setVisible(false);
            }
            if (data->suppressedNativeDebug && layer->m_debugDrawNode) {
                layer->m_debugDrawNode->setVisible(nativeRobtopDebug);
                data->suppressedNativeDebug = false;
            }
        }
        return;
    }

    auto& data = hitboxLayerFor(layer);
    CCDrawNode* node = ensureOverlayNode(layer, data);
    if (!node) {
        return;
    }
    refreshLiveObjects(layer, data);
    GameObject* deathObject = nullptr;
    if (auto deathRef = data.deathObject.lock()) {
        if (isLiveLayerObject(data, deathRef.data())) {
            deathObject = deathRef.data();
        } else {
            data.deathObject = geode::WeakRef<GameObject>();
        }
    }

    if (layer->m_debugDrawNode) {
        if (showHitboxes) {
            data.suppressedNativeDebug = true;
            layer->m_debugDrawNode->setVisible(false);
        } else if (data.suppressedNativeDebug) {
            data.suppressedNativeDebug = false;
            layer->m_debugDrawNode->setVisible(nativeRobtopDebug);
        }
    }

    node->clear();
    node->setVisible(true);

    float viewMinX = 0.0f, viewMaxX = 0.0f, viewMinY = 0.0f, viewMaxY = 0.0f;
    computeVisibleWorldBounds(layer->m_objectLayer, viewMinX, viewMaxX, viewMinY, viewMaxY);

    float strokeHalfWidth = std::clamp(fast.showHitboxesStroke, 0.25f, 5.0f) * 0.45f;
    float alpha = std::clamp(fast.showHitboxesOpacity, 0.0f, 100.0f) / 100.0f;

    if (showHitboxes && alpha > 0.0f) {
        ccColor4F solidCol = makeColor4F(fast.showHitboxesSolidsColor, alpha);
        ccColor4F hazardCol = makeColor4F(fast.showHitboxesHazardsColor, alpha);
        ccColor4F passableCol = makeColor4F(fast.showHitboxesPassableColor, alpha);
        ccColor4F specialCol = makeColor4F(fast.showHitboxesSpecialsColor, alpha);

        s_visitedObjects.clear();
        s_candidates.clear();
        int skipped = 0;

        // Collect the objects first, validating every section pointer by address
        // against the layer's retained array. A pointer that is no longer in that
        // array is skipped before any dereference; the valid list is drawn afterwards.
        auto considerCandidate = [&](GameObject* obj) {
            if (!obj) {
                return;
            }
            if (!isLiveLayerObject(data, obj)) {
                ++skipped;
                return;
            }
            if (!s_visitedObjects.insert(obj).second) {
                return;
            }
            s_candidates.push_back(obj);
        };

        auto renderCandidate = [&](GameObject* obj) {
            if (!obj) {
                return;
            }
            if (isPlayLayer && (obj->m_isHide || obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp)) {
                return;
            }
            if (isEditorLayer) {
                if (isPlaying && (obj->m_isHide || obj->m_isGroupDisabled || obj->m_isGroupDisabledTemp)) {
                    return;
                }
                if (fast.showHitboxesSelectedOnly && !obj->m_isSelected) {
                    return;
                }
            }
            if (fast.showHitboxesHideUsed && obj->m_isActivated) {
                return;
            }
            // The death object gets its own outline pass below. Skipping it here
            // keeps the global Fill Hitboxes option from filling the corpse too.
            if (deathHitboxesActive && deathObject == obj) {
                return;
            }

            HitboxKind kind = classifyGameObject(obj);
            if (kind == HitboxKind::Ignore) {
                return;
            }

            ccColor4F borderCol{};
            switch (kind) {
                case HitboxKind::Solid:
                    if (!fast.showHitboxesSolids) return;
                    borderCol = solidCol;
                    break;
                case HitboxKind::Hazard:
                    if (!fast.showHitboxesHazards) return;
                    borderCol = hazardCol;
                    break;
                case HitboxKind::Passable:
                    if (!fast.showHitboxesPassable) return;
                    borderCol = passableCol;
                    break;
                case HitboxKind::Special:
                    if (!fast.showHitboxesSpecials) return;
                    borderCol = specialCol;
                    break;
                case HitboxKind::Ignore:
                    return;
            }

            CCRect const& r = obj->getObjectRect();
            if (r.getMaxX() < viewMinX || r.getMinX() > viewMaxX ||
                r.getMaxY() < viewMinY || r.getMinY() > viewMaxY) {
                return;
            }

            drawObjectHitbox(node, obj, borderCol, strokeHalfWidth, fast.showHitboxesFill, fast.showHitboxesAxisAligned);
        };

        if (!layer->m_sections.empty()) {
            int maxSec = static_cast<int>(layer->m_sections.size()) - 1;
            int startSec = std::clamp(static_cast<int>(std::floor(viewMinX / 100.0f)) - 1, 0, maxSec);
            int endSec = std::clamp(static_cast<int>(std::floor(viewMaxX / 100.0f)) + 1, 0, maxSec);
            for (int sec = startSec; sec <= endSec; ++sec) {
                auto* outer = layer->m_sections[sec];
                if (!outer) {
                    continue;
                }
                auto* sizes = sec < static_cast<int>(layer->m_sectionSizes.size())
                    ? layer->m_sectionSizes[sec] : nullptr;
                int bucketIndex = 0;
                for (auto* bucket : *outer) {
                    if (bucket) {
                        // m_sectionSizes holds the layer's active count for this
                        // bucket; never read past it when the vector is longer.
                        std::size_t limit = bucket->size();
                        if (sizes && bucketIndex < static_cast<int>(sizes->size())) {
                            int const recorded = (*sizes)[bucketIndex];
                            if (recorded >= 0 && static_cast<std::size_t>(recorded) < limit) {
                                limit = static_cast<std::size_t>(recorded);
                            }
                        }
                        for (std::size_t i = 0; i < limit; ++i) {
                            considerCandidate((*bucket)[i]);
                        }
                    }
                    ++bucketIndex;
                }
            }
        } else if (layer->m_objects) {
            unsigned int count = layer->m_objects->count();
            for (unsigned int i = 0; i < count; ++i) {
                considerCandidate(static_cast<GameObject*>(layer->m_objects->objectAtIndex(i)));
            }
        }

        static bool s_skipLogged = false;
        if (skipped == 0) {
            s_skipLogged = false;
        } else if (!s_skipLogged) {
            s_skipLogged = true;
            log::info("[Hitboxes] skipped {} object(s) that are no longer in the layer's object list", skipped);
        }
        for (GameObject* obj : s_candidates) {
            renderCandidate(obj);
        }

        if (deathHitboxesActive && deathObject &&
            cfg.getBool("level.show_hitboxes_on_death.death_obj", true)) {
            ccColor4F deathHighlight{1.0f, 0.95f, 0.25f, std::min(1.0f, alpha + 0.15f)};
            // Always outline only, even when Fill Hitboxes is enabled everywhere else.
            drawObjectHitbox(node, deathObject, deathHighlight, strokeHalfWidth * 1.4f, false, fast.showHitboxesAxisAligned);
        }

        drawPlayerHitboxes(node, layer->m_player1, fast, alpha, strokeHalfWidth);
        if (layer->m_gameState.m_isDualMode && layer->m_player2) {
            drawPlayerHitboxes(node, layer->m_player2, fast, alpha, strokeHalfWidth);
        }
    }

    if (drawTrail) {
        drawTrailQueue(node, data.trailP1, fast, strokeHalfWidth, viewMinX, viewMaxX);
        if (layer->m_gameState.m_isDualMode || !data.trailP2.empty()) {
            drawTrailQueue(node, data.trailP2, fast, strokeHalfWidth, viewMinX, viewMaxX);
        }
    }
}

class $modify(AxisHitboxBGLHook, GJBaseGameLayer) {
    void updateDebugDraw() {
        auto const& fast = Config::get().fast();
        auto const& runtime = getRuntimeState();
        bool isPlay = (static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this);
        bool dead = isPlay ? runtime.isDead : runtime.editorDead;
        bool deathActive = fast.showHitboxesOnDeath &&
            (dead || (fast.showHitboxesOnDeathNoclip && runtime.noclipCollidingNow));
        if (fast.showHitboxes || deathActive) {
            if (m_debugDrawNode) {
                m_debugDrawNode->setVisible(false);
            }
            return;
        }
        GJBaseGameLayer::updateDebugDraw();
    }
};

} // namespace axis::hacks
