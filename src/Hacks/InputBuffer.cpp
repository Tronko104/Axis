// Axis Input Buffer — a declared input assist for Geometry Dash 2.2091.
//
// Method and attribution:
//   - The landing buffer, the flight minimum hold, the hidden-player prediction and
//     the reset handling are adapted from GMD-Buffer-Mod
//     (https://github.com/Lyoph/GMD-Buffer-Mod), MIT License, Copyright (c) 2026
//     Lyophi. The licence text is in LICENSES/MIT-GMD-Buffer-Mod.txt.
//   - Delivering a buffered click through the game's own handleButton path, checking
//     that the player got it, and falling back to the player directly when another
//     input mod holds it, follows the method described by GD-Input-Buffer / Nova
//     (https://github.com/bockatta/GD-Input-Buffer). That repository has no LICENSE
//     file, so no code was copied from it: only the method (ideas), including its
//     rule that a click which would kill the player is moved to the first later tick
//     where the same click survives.
//   - Predictive-Input-Buffer (Mifu999) gave the per-gamemode strategy idea and the
//     method ideas for the tap-length estimate, survivor-tick scoring and per-click
//     time budget only (that repository has no LICENSE file; no code copied).
//   - Click Between Frames (syzzi) is not an input buffer: it only needs this file to
//     leave its clicks alone. Every real click keeps its timestamp; this file only
//     takes a click out of the game's queue when it deliberately moves THAT click.
//
// How every press and release is seen:
//   - `GJBaseGameLayer::handleButton` runs at Priority::First (before CBF, Nova and
//     basu.input-buffer), so Axis sees the raw click even when another mod swallows it.
//   - `GJBaseGameLayer::processQueuedButtons` looks at the due jump commands in
//     `m_queuedButtons` before the game reads them. This catches a click even when the
//     game inlined handleButton, and it is the only place where a command this file
//     moves is taken out of the queue.
//   - The same click can be seen in both places; `held` turns the second sighting into
//     a harmless duplicate.
//   - The physics clock and the delivery of buffered clicks live in
//     `processCommands` (one call per 240 Hz physics step).
//
// What it does:
//   - Ground (cube, ball, robot, spider):
//       * Early press in the air: remembered silently. The real press still reaches
//         the game untouched. When the player lands or touches an orb, if the button
//         was already released, one press is sent and released on the next step; if
//         it is still held, the game's own hold jumps.
//       * Press on the ground (no orb under the player): tested on a hidden copy of
//         the player, with a tap length taken from the player's last holds. The copy
//         lives in an invisible container layer owned by the level, starts from a full
//         copy of the real player (copyAttributes + PlayerCheckpoint + the jump, ground
//         and dash fields), and advances with the same physics step the game passes
//         to PlayerObject::update (60 fps frame units: 0.25 for one 240 Hz tick).
//         Each copied tick does what GJBaseGameLayer::update does: update, then
//         checkCollisions(..., true), and its return value (1 = the player would die or
//         take damage) is the death signal, then updateRotation. ignoreDamage=true makes
//         checkCollisions return 1 on a hazard without calling destroyPlayer, so the
//         copy never runs a real death path in PlayLayer or the editor. The simulation
//         guards filter collisionCheckObjects to the physical objects only (solids,
//         hazards, breakables, slopes, animated hazards) and suppress destroyObject,
//         pickupItem and playerTouchedTrigger while a copy is stepping, so the copy can
//         never break, collect, trigger or remove real level objects. If jumping now
//         dies and a click moved 1..window ticks later reaches the horizon alive, the
//         press is held back and sent at that later step, keeping the hold length the
//         player gave it. A safe press goes through untouched. A per-click time budget
//         stops the search cleanly.
//       * A press that touches an orb is left to the game; the copy does not model
//         ring jumps.
//   - Flight (ship, UFO, wave, swing): Min Hold delays a too-short release; Predictive
//     moves a press 1..window ticks forward when the hidden copy survives the shift.
//   - Noclip: prediction is off (the player cannot die); everything else works.
//   - Click Between Frames: works with and without it. No queued click is changed unless
//     this file moves it; buffered clicks go through handleButton. CBF delivers a real
//     click through handleButton too (logged as "via hook").
//   - The context banner repeats whenever the window, a strategy, CBF, Noclip or basu
//     changes, and a press whose strategy is off says so with the live ground/flight
//     values, so a log that spans a settings change shows what was active.
//   - basu.input-buffer: never stands down; only prediction is off to avoid double shifts,
//     and buffered clicks go straight to the player so basu cannot hold them again.

#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/loader/Priority.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <string>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::FastConfig;

namespace axis::hacks {

namespace {

constexpr int kMinWindow = 2;
constexpr int kMaxWindow = 32;
// PlayerObject::update and GJBaseGameLayer::checkCollisions take the physics step in
// 60 fps frame units (GJBaseGameLayer::update passes physicsDelta * 60): one 240 Hz
// tick is 0.25, not 1/240. The live value is derived from processCommands every step.
constexpr float kDefaultSimDt = 0.25f;
constexpr int kGroundHorizon = 150;    // ticks after a ground click that count as safe
constexpr double kPredictionBudgetMs = 12.0; // per-click time cap so a search cannot hitch
constexpr int kHoldSamples = 8;        // recent real holds used as the simulated tap length

// Raised by the PlayLayer hooks on death, restart and checkpoint load.
int s_resetEpoch = 0;

// Hidden-copy simulation guards. PlayerObject::playerDestroyed checks these before
// it lets the real death path run, exactly like the Trajectory preview does.
bool s_simActive = false;
bool s_simDied = false;
PlayerObject* s_simPlayer = nullptr;

// Counters for the Buffer Activity card and the log.
int s_received = 0;
int s_held = 0;
int s_fired = 0;
int s_expired = 0;
int s_hookEvents = 0;
// What the last context banner said. The banner comes back every time one of these
// changes (window, strategies, CBF, Noclip, basu), so a log that spans a settings
// change shows the settings that were live for each click.
struct ContextKey {
    int window = -1;
    int ground = -1;
    int flight = -1;
    int cbf = -1;
    int noclip = -1;
    int other = -1;
    bool operator==(ContextKey const& o) const {
        return window == o.window && ground == o.ground && flight == o.flight &&
               cbf == o.cbf && noclip == o.noclip && other == o.other;
    }
};
ContextKey s_context{};
bool s_contextSet = false;
bool s_groundOffNote = false;
bool s_flightOffNote = false;
std::string s_lastInactive = "none";

int presetTicks(int tier) {
    static constexpr int kPresets[4] = {2, 4, 8, 16};
    return kPresets[std::clamp(tier, 0, 3)];
}

// Window in physics steps. Tiers 0..3 are the 2/4/8/16 presets, tier 4 reads the
// custom value the shell's slider writes.
int windowTicks(FastConfig const& fast) {
    int const tier = std::clamp(fast.inputBufferWindowTier, 0, 4);
    if (tier < 4) return presetTicks(tier);
    return std::clamp(fast.inputBufferWindow, kMinWindow, kMaxWindow);
}

bool isFlightMode(PlayerObject* p) {
    return p && (p->m_isShip || p->m_isBird || p->m_isDart || p->m_isSwing);
}

int ringsTouching(PlayerObject* p) {
    return p && p->m_touchingRings ? static_cast<int>(p->m_touchingRings->count()) : 0;
}

bool holdsJump(PlayerObject* p) {
    if (!p) return false;
    auto it = p->m_holdingButtons.find(static_cast<int>(PlayerButton::Jump));
    return it != p->m_holdingButtons.end() && it->second;
}

// basu.input-buffer (Click Before Frames) hooks the same jump command. getLoadedMod()
// only returns a mod that is installed, enabled and loaded.
bool otherBufferModLoaded() {
    return Loader::get()->getLoadedMod("basu.input-buffer") != nullptr;
}

void hideSim(PlayerObject* sim) {
    if (!sim) return;
    sim->setVisible(false);
    sim->unscheduleUpdate();
    if (sim->m_regularTrail) sim->m_regularTrail->setVisible(false);
    if (sim->m_shipStreak) sim->m_shipStreak->setVisible(false);
    if (sim->m_waveTrail) sim->m_waveTrail->setVisible(false);
    if (sim->m_dashFireSprite) sim->m_dashFireSprite->setVisible(false);
    if (sim->m_dashParticles) sim->m_dashParticles->setVisible(false);
}

// Copy the real player's physics state into the hidden copy. PlayerCheckpoint
// carries the game's own saved state, copyAttributes the scale/content/visual
// state, and the explicit fields below the jump-buffer, ground, portal, dash and
// slope values a reused PlayerObject keeps from its previous run (a stale jump
// buffer made the copy flap on its first tick).
void copyGhostState(PlayerObject* dst, PlayerObject* src) {
    if (!dst || !src) return;
    if (auto* cp = PlayerCheckpoint::create()) {
        src->saveToCheckpoint(cp);
        dst->loadFromCheckpoint(cp);
    }
    dst->copyAttributes(src);
    dst->setScale(src->getScale());
    dst->setContentSize(src->getContentSize());
    dst->m_width = src->m_width;
    dst->m_height = src->m_height;

    dst->m_position = src->m_position;
    dst->setPosition(src->getPosition());
    dst->setRotation(src->getRotation());
    dst->m_yVelocity = src->m_yVelocity;
    dst->m_gravity = src->m_gravity;
    dst->m_gravityMod = src->m_gravityMod;
    dst->m_playerSpeed = src->m_playerSpeed;
    dst->m_vehicleSize = src->m_vehicleSize;
    dst->m_isUpsideDown = src->m_isUpsideDown;
    dst->m_isGoingLeft = src->m_isGoingLeft;
    dst->m_isSideways = src->m_isSideways;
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

    // Jump-buffer / touched state: without this the copy keeps the previous test's
    // state (usually a held or buffered jump) and its first tick is wrong.
    dst->m_holdingButtons = src->m_holdingButtons;
    dst->m_jumpBuffered = src->m_jumpBuffered;
    dst->m_wasJumpBuffered = src->m_wasJumpBuffered;
    dst->m_stateJumpBuffered = src->m_stateJumpBuffered;
    dst->m_stateRingJump = src->m_stateRingJump;
    dst->m_statePreJump = src->m_statePreJump;
    dst->m_wasRobotJump = src->m_wasRobotJump;
    dst->m_touchedRing = src->m_touchedRing;
    dst->m_touchedCustomRing = src->m_touchedCustomRing;
    dst->m_touchedPad = src->m_touchedPad;
    dst->m_touchedGravityPortal = src->m_touchedGravityPortal;
    dst->m_lastActivatedPortal = src->m_lastActivatedPortal;

    dst->m_isDead = false;
    dst->resetTouchedRings(true);
    dst->resetCollisionLog(true);
    hideSim(dst);
}

// The hidden copy lives in an invisible container layer that is a child of the level
// (so the scene graph takes it down with the level and it can never outlive it). Only
// this file steps the copy, by hand. PlayerObject::create does not add the player to
// the parent layer itself, so the copy is added to the container explicitly; the last
// argument is false so the copy never counts as a real play-layer player (stats).
PlayerObject* ensureGhost(GJBaseGameLayer* layer, geode::Ref<cocos2d::CCLayer>& root,
                          geode::WeakRef<PlayerObject>& slot) {
    if (auto ref = slot.lock()) {
        PlayerObject* ghost = ref.data();
        if (ghost && ghost->getParent()) {
            hideSim(ghost);
            return ghost;
        }
    }
    if (!layer) return nullptr;
    if (!root || root->getParent() != static_cast<CCNode*>(layer)) {
        if (root && root->getParent()) root->removeFromParent();
        root = cocos2d::CCLayer::create();
        if (!root) return nullptr;
        root->setID("axis-input-buffer-ghost-root");
        root->setVisible(false);
        layer->addChild(root);
    }
    auto* ghost = PlayerObject::create(1, 1, layer, root, false);
    if (!ghost) return nullptr;
    ghost->setID("axis-input-buffer-sim");
    root->addChild(ghost);
    hideSim(ghost);
    slot = geode::WeakRef<PlayerObject>(ghost);
    return ghost;
}

// Runs the hidden copy forward exactly as GJBaseGameLayer::update runs a player:
// press on `delayTicks`, PlayerObject::update with the game's own physics step
// (`dt`, in 60 fps frame units), then checkCollisions with ignoreDamage=true, whose
// return value is still the death signal (1 = hazard/damage) but which does not call
// destroyPlayer, then updateRotation. Returns the ticks survived after the click, or
// `horizon` when it survives the whole horizon. `holdTicks` is how long the simulated
// tap stays down.
int runGhost(GJBaseGameLayer* layer, PlayerObject* real, PlayerObject* ghost,
             int delayTicks, int holdTicks, int horizon, float dt) {
    if (!layer || !real || !ghost) return horizon;
    copyGhostState(ghost, real);
    s_simActive = true;
    s_simDied = false;
    s_simPlayer = ghost;

    int const hold = std::max(1, holdTicks);
    int survived = 0;
    for (int tick = 0; tick < delayTicks + horizon; ++tick) {
        if (tick == delayTicks) ghost->pushButton(PlayerButton::Jump);
        if (tick == delayTicks + hold) ghost->releaseButton(PlayerButton::Jump);
        ghost->resetTouchedRings(false);
        ghost->resetCollisionLog(false);
        ghost->update(dt);
        // ignoreDamage=true: a hazard returns 1 without calling destroyPlayer, so the
        // simulation never runs a real death path on PlayLayer or the editor.
        int const hit = layer->checkCollisions(ghost, dt, true);
        ghost->updateRotation(dt);
        if (hit != 0 || s_simDied || ghost->m_isDead) break;
        if (tick >= delayTicks) ++survived;
    }

    s_simActive = false;
    s_simPlayer = nullptr;
    s_simDied = false;
    return survived;
}

// One player's buffer state.
struct Slot {
    PlayerObject* player = nullptr;
    bool held = false;            // last real button state the hooks saw
    bool pending = false;         // early ground press remembered for the landing/orb
    int pendingStart = 0;
    bool releaseNext = false;     // release our landing press on the next step
    bool syntheticDown = false;   // a press this file sent is still down
    int syntheticReleaseAt = -1;  // step to release a moved press whose finger already lifted
    bool movedClick = false;      // a real press is waiting to be sent later
    bool movedReleased = false;   // the finger already lifted before it was sent
    int movedHold = 1;            // how many steps the finger held the real press
    int pressStart = 0;           // step of the real press that is being moved
    bool scheduledPress = false;  // the moved press is waiting for pressAt
    int pressAt = 0;
    bool delayingRelease = false; // flight min hold: real release held back
    int releaseAt = 0;
    int pressStep = -1;           // step of the last real press (flight min hold)
    int holdPressAt = -1;         // step of the last real press (hold-length samples)
    int holdSamples[kHoldSamples] = {};
    int holdCount = 0;
    int holdIndex = 0;
};

// Median of the player's last few real holds; a typical tap models the simulated
// click better than holding forever (holding auto-jumps on landing). The samples
// survive deaths and restarts, so every attempt uses the player's real tap length.
int holdEstimate(Slot const& s) {
    if (s.holdCount == 0) return 18; // ~75 ms at 240 Hz
    int tmp[kHoldSamples];
    std::copy(s.holdSamples, s.holdSamples + s.holdCount, tmp);
    std::nth_element(tmp, tmp + s.holdCount / 2, tmp + s.holdCount);
    return std::clamp(tmp[s.holdCount / 2], 1, 60);
}

void recordHold(Slot& s, int step) {
    if (s.holdPressAt < 0) return;
    int const held = std::clamp(step - s.holdPressAt, 1, 240);
    s.holdPressAt = -1;
    s.holdSamples[s.holdIndex] = held;
    s.holdIndex = (s.holdIndex + 1) % kHoldSamples;
    s.holdCount = std::min(s.holdCount + 1, kHoldSamples);
}

// Clear a slot's click state but keep the hold-length history.
void clearSlot(Slot& s, PlayerObject* player) {
    int samples[kHoldSamples];
    std::copy(s.holdSamples, s.holdSamples + kHoldSamples, samples);
    int const count = s.holdCount;
    int const index = s.holdIndex;
    s = Slot{};
    s.player = player;
    std::copy(samples, samples + kHoldSamples, s.holdSamples);
    s.holdCount = count;
    s.holdIndex = index;
}

void scheduleMoved(Slot& s, int step, int shift) {
    s.movedClick = true;
    s.movedReleased = false;
    s.movedHold = 1;
    s.pressStart = step;
    s.scheduledPress = true;
    s.pressAt = step + std::max(1, shift);
}

} // namespace

bool isInputBufferEnabled() {
    auto const& fast = Config::get().fast();
    return fast.inputBuffer && (fast.inputBufferGround != 0 || fast.inputBufferFlight != 0);
}

int inputBufferWindowTicks() {
    return windowTicks(Config::get().fast());
}

bool isInputBufferOtherModActive() {
    return otherBufferModLoaded();
}

InputBufferStats inputBufferStats() {
    return {s_received, s_held, s_fired, s_expired, s_hookEvents};
}

void resetInputBufferStats() {
    s_received = 0;
    s_held = 0;
    s_fired = 0;
    s_expired = 0;
    s_hookEvents = 0;
}

bool isInputBufferSimulating() {
    return s_simActive;
}

bool isInputBufferSimPlayer(PlayerObject* player) {
    return s_simActive && player && s_simPlayer &&
           &player->m_position == &s_simPlayer->m_position;
}

// A hidden copy of the player catches its own death here, so the preview can never
// kill the real attempt or play a death effect.
class $modify(AxisInputBufferPlayerHook, PlayerObject) {
    void playerDestroyed(bool noEffects) {
        if (isInputBufferSimPlayer(this)) {
            this->m_isDead = true;
            s_simDied = true;
            return;
        }
        PlayerObject::playerDestroyed(noEffects);
    }
};

// Death, restart and checkpoint loads clear the buffer state on the next step.
class $modify(AxisInputBufferResetHook, PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        ++s_resetEpoch;
    }

    void resetLevelFromStart() {
        PlayLayer::resetLevelFromStart();
        ++s_resetEpoch;
    }

    void loadFromCheckpoint(CheckpointObject* object) {
        PlayLayer::loadFromCheckpoint(object);
        ++s_resetEpoch;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (isInputBufferSimPlayer(player)) {
            if (player) player->m_isDead = true;
            s_simDied = true;
            return;
        }
        PlayLayer::destroyPlayer(player, object);
        ++s_resetEpoch;
    }
};

class $modify(AxisInputBufferLayerHook, GJBaseGameLayer) {
    struct Fields {
        int step = 0;
        int tps = 240;
        float simDt = kDefaultSimDt; // physics step in 60 fps frame units, from dt * 60
        int epoch = 0;
        bool injecting = false;      // our own buffered click is passing through
        bool directMode = false;     // another mod held a buffered click: go direct
        bool fallbackLogged = false;
        Slot slots[2];
        geode::WeakRef<PlayerObject> sims[2];
        geode::Ref<cocos2d::CCLayer> ghostRoot;
    };

    static void onModify(auto& self) {
        // See the raw click before CBF (VeryEarly), Nova and basu.input-buffer.
        (void)self.setHookPriority("GJBaseGameLayer::handleButton", geode::Priority::First);
        (void)self.setHookPriority("GJBaseGameLayer::processQueuedButtons", geode::Priority::First);
        // Priority::First: before-code first, after-code last -> tick() runs after the
        // game (and CBF) finished this physics step.
        (void)self.setHookPriority("GJBaseGameLayer::processCommands", geode::Priority::First);
        (void)self.setHookPriorityBeforePre("GJBaseGameLayer::handleButton", "syzzi.click_between_frames");
        (void)self.setHookPriorityBeforePre("GJBaseGameLayer::handleButton", "basu.input-buffer");
        (void)self.setHookPriorityBeforePre("GJBaseGameLayer::handleButton", "alquerez.nova");
    }

    PlayerObject* playerAt(int idx) {
        return idx == 0 ? m_player1 : m_player2;
    }

    bool twoPlayerMode() {
        return m_levelSettings && m_levelSettings->m_twoPlayerMode;
    }

    // In a one-player level any jump input (even one flagged as player 2) goes to P1.
    int slotIndex(bool player2Flag) {
        return (player2Flag && twoPlayerMode()) ? 1 : 0;
    }

    // A dual portal in a one-player level sends one click to both icons; leave those
    // sections to plain game input.
    bool sharedDual() {
        return m_gameState.m_isDualMode && m_levelSettings && !m_levelSettings->m_twoPlayerMode;
    }

    bool liveLayer() {
        auto* pl = PlayLayer::get();
        if (pl && &this->m_gameState == &pl->m_gameState && pl->m_started &&
            !pl->m_isPaused && !pl->m_hasCompletedLevel) {
            return true;
        }
        if (auto* lel = LevelEditorLayer::get()) {
            if (&this->m_gameState == &lel->m_gameState &&
                lel->m_playbackMode == PlaybackMode::Playing) {
                return true;
            }
        }
        return false;
    }

    char const* inactiveReason() {
        auto const& fast = Config::get().fast();
        if (!fast.inputBuffer) return "Input Buffer toggle is off";
        if (fast.replayState != 0) return "macro recording or playback";
        if (fast.inputBufferGround == 0 && fast.inputBufferFlight == 0) return "both strategies are off";
        if (sharedDual()) return "shared dual portal section";
        if (!liveLayer()) return "no live attempt";
        return "inactive";
    }

    bool activeNow() {
        auto const& fast = Config::get().fast();
        return fast.inputBuffer && fast.replayState == 0 &&
               (fast.inputBufferGround != 0 || fast.inputBufferFlight != 0) &&
               !sharedDual() && liveLayer();
    }

    Slot& slotFor(int idx) {
        PlayerObject* p = playerAt(idx);
        Slot& s = m_fields->slots[idx];
        if (s.player != p) {
            s = Slot{};
            s.player = p;
        }
        return s;
    }

    void syncEpoch() {
        if (m_fields->epoch == s_resetEpoch) return;
        m_fields->epoch = s_resetEpoch;
        bool had = false;
        for (int i = 0; i < 2; ++i) {
            Slot& s = m_fields->slots[i];
            PlayerObject* p = playerAt(i);
            had = had || s.pending || s.syntheticDown || s.delayingRelease ||
                  s.scheduledPress || s.movedClick;
            if (p && (s.syntheticDown || s.delayingRelease)) {
                p->releaseButton(PlayerButton::Jump);
            }
            clearSlot(s, p);
        }
        if (had) log::info("[InputBuffer] state reset (death / restart / checkpoint)");
    }

    void cleanupSlot(int idx) {
        Slot& s = m_fields->slots[idx];
        PlayerObject* p = playerAt(idx);
        if (p && (s.syntheticDown || s.delayingRelease)) {
            p->releaseButton(PlayerButton::Jump);
        }
        clearSlot(s, p);
    }

    // Logs the live settings for this click again whenever they changed since the last
    // banner, plus the one-line note for each coexistence rule that applies now.
    void noteContext(FastConfig const& fast) {
        ContextKey const now{
            windowTicks(fast), fast.inputBufferGround, fast.inputBufferFlight,
            isCbfActive() ? 1 : 0, fast.noclip ? 1 : 0, otherBufferModLoaded() ? 1 : 0};
        if (s_contextSet && now == s_context) return;
        s_contextSet = true;
        s_context = now;
        s_groundOffNote = false;
        s_flightOffNote = false;
        log::info("[InputBuffer] live clicks intercepted (window {} steps, ground {}, flight {}, cbf {}, noclip {}, other-buffer {})",
                  now.window, now.ground, now.flight, now.cbf, now.noclip, now.other);
        if (now.cbf) {
            log::info("[InputBuffer] Click Between Frames is active: real clicks are left untouched, buffered clicks are sent through handleButton");
        }
        if (now.noclip) {
            log::info("[InputBuffer] Noclip is on: prediction is off, landing buffer and min hold still work");
        }
        if (now.other) {
            log::info("[InputBuffer] basu.input-buffer is loaded: prediction is off, landing buffer and min hold still work");
        }
    }

    // Predictive mode needs the player to actually die, so it is off with Noclip and
    // when another input buffer mod is active (two predictors would shift the same click).
    bool predictionAllowed(FastConfig const& fast) {
        return !fast.noclip && !otherBufferModLoaded();
    }

    // 0 when the click is safe as made. Otherwise the first shift (1..window) whose
    // simulated tap reaches the horizon alive, so the click only ever moves forward.
    //
    // Method (ideas from Nova / GMD / Mifu, own code): simulate the click now with
    // the game's own update order and time step; checkCollisions' return value is
    // the death signal. If the copy survives the horizon the click passes untouched.
    // If it dies after `base` ticks, try shifts 1..window and take the first that
    // survives the whole horizon. A per-click time budget stops the search without a
    // hitch; then the click is left as made.
    int predictShift(PlayerObject* p, int idx, int window, bool ground, int holdTicks, float dt) {
        auto* ghost = ensureGhost(this, m_fields->ghostRoot, m_fields->sims[idx]);
        if (!ghost) {
            log::info("[InputBuffer] prediction skipped: hidden copy unavailable");
            return 0;
        }
        int const hold = std::clamp(holdTicks, 1, 60);
        int const configured = std::clamp(window, 1, kMaxWindow);
        int const horizon = ground ? kGroundHorizon : std::clamp(configured + 24, 32, 72);
        float const stepDt = std::clamp(dt, 0.02f, 2.0f);
        auto const start = std::chrono::steady_clock::now();
        auto overBudget = [&start]() {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >
                   kPredictionBudgetMs;
        };

        int const base = runGhost(this, p, ghost, 0, hold, horizon, stepDt);
        if (base >= horizon) {
            log::info("[InputBuffer] prediction: press now is safe (hold {}, horizon {}, dt {:.3f})",
                      hold, horizon, stepDt);
            return 0;
        }
        int bestShift = 0;
        int bestRet = base;
        bool budgetHit = false;
        for (int shift = 1; shift <= configured; ++shift) {
            int const ret = runGhost(this, p, ghost, shift, hold, horizon, stepDt);
            if (ret >= horizon) {
                log::info("[InputBuffer] prediction: press now dies after {} steps, shift +{} is safe (horizon {}, dt {:.3f})",
                          base, shift, horizon, stepDt);
                return shift;
            }
            if (ret > bestRet) {
                bestRet = ret;
                bestShift = shift;
            }
            if (overBudget()) {
                budgetHit = true;
                log::info("[InputBuffer] prediction budget hit at shift {} (press now dies after {} steps)",
                          shift, base);
                break;
            }
        }
        // No shift reached the horizon inside the budget: if one still makes the copy
        // live clearly longer than pressing now, move the click there instead of
        // letting a click we know dies through unchanged.
        if (bestShift > 0 && bestRet >= base + 3) {
            log::info("[InputBuffer] prediction: press now dies after {} steps, best shift +{} survives {} steps{}",
                      base, bestShift, bestRet, budgetHit ? " (budget)" : "");
            return bestShift;
        }
        log::info("[InputBuffer] prediction: press now dies after {} steps, no better shift in 1..{} (best {} at +{})",
                  base, configured, bestRet, bestShift);
        return 0;
    }

    // Send a click this file decided to buffer. First through the game's own
    // handleButton path (guarded so our hook does not buffer it again), then check
    // that the player received it; if another mod held it, apply it directly from
    // now on (its method, see the file header).
    void deliver(bool down, int idx) {
        PlayerObject* p = playerAt(idx);
        if (!p) return;
        // basu.input-buffer hooks the same jump path and may hold our buffered
        // click: send it straight to the player so it cannot arrive twice.
        if (!m_fields->directMode && otherBufferModLoaded()) {
            m_fields->directMode = true;
        }
        if (!m_fields->directMode) {
            if (auto* pl = PlayLayer::get(); pl && &this->m_gameState == &pl->m_gameState) {
                m_fields->injecting = true;
                pl->handleButton(down, 1, idx == 0);
                m_fields->injecting = false;
            } else {
                m_fields->directMode = true;
            }
        }
        if (m_fields->directMode) {
            if (down) p->pushButton(PlayerButton::Jump);
            else p->releaseButton(PlayerButton::Jump);
            return;
        }
        if (holdsJump(p) != down) {
            m_fields->directMode = true;
            if (!m_fields->fallbackLogged) {
                m_fields->fallbackLogged = true;
                log::info("[InputBuffer] another mod held our buffered click; applying buffered clicks directly from now on");
            }
            if (down) p->pushButton(PlayerButton::Jump);
            else p->releaseButton(PlayerButton::Jump);
        }
    }

    // One real press or release. `via` says where it was seen ("hook" or "queue").
    // Returns true only when this click must not reach the game now: a too-short
    // flight release (min hold), an early ground press that waits for the landing/orb,
    // or a press/release moved forward by the hidden-copy prediction.
    bool onEvent(bool down, int idx, char const* via) {
        PlayerObject* p = playerAt(idx);
        if (!p || p->m_isDead) return false;

        Slot& s = slotFor(idx);
        int const step = m_fields->step;
        auto const& fast = Config::get().fast();

        // Same state again: auto-repeat, or the same command seen in both places.
        if (down == s.held) return false;
        s.held = down;
        if (down) s.holdPressAt = step;
        else recordHold(s, step);

        ++s_hookEvents;
        if (down) ++s_received;
        noteContext(fast);

        int const window = windowTicks(fast);
        int const rings = ringsTouching(p);
        log::info("[InputBuffer] {} {} via {} | tps {} gameTick {} step {} | ground {} rings {} | seen {} held {} fired {} expired {}",
                  idx == 0 ? "P1" : "P2", down ? "PRESS" : "RELEASE", via,
                  m_fields->tps, static_cast<unsigned>(m_gameState.m_commandIndex), step,
                  p->m_isOnGround ? 1 : 0, rings,
                  s_received, s_held, s_fired, s_expired);

        bool const flight = isFlightMode(p);
        int const strategy = flight ? fast.inputBufferFlight : fast.inputBufferGround;
        if (down && strategy == 0) {
            bool& noted = flight ? s_flightOffNote : s_groundOffNote;
            if (!noted) {
                noted = true;
                log::info("[InputBuffer] {} strategy is off: presses are left as made (ground {}, flight {})",
                          flight ? "in-flight" : "on-ground", fast.inputBufferGround, fast.inputBufferFlight);
            }
        }

        if (!down) {
            // The finger lifted before a moved press was sent: remember the click's
            // hold length; the replay releases it at the right step.
            if (s.movedClick) {
                s.movedReleased = true;
                s.movedHold = std::max(1, step - s.pressStart);
                log::info("[InputBuffer] release held back for the moved press (hold {} steps)", s.movedHold);
                return true;
            }
            // An early air press waits for the landing/orb; the real release already
            // passed the game untouched.
            if (s.pending) return false;
            if (s.releaseNext) return true;
            // A press this file sent is still down and the player lets go now.
            if (s.syntheticDown) {
                if (s.syntheticReleaseAt >= 0) return true; // its release is already planned
                s.syntheticDown = false;
                return false;
            }
            if (flight && strategy == 1 && s.pressStep >= 0 && step - s.pressStep < window) {
                // Min hold: keep the button down until the window is full.
                s.delayingRelease = true;
                s.releaseAt = s.pressStep + window;
                log::info("[InputBuffer] release delayed for min hold until step {} (pressed at {})",
                          s.releaseAt, s.pressStep);
                return true;
            }
            return false;
        }

        if (strategy == 0) return false;

        // A new press while an older click is still waiting to be moved replaces it.
        if (s.movedClick) {
            s.movedClick = false;
            s.scheduledPress = false;
            s.movedReleased = false;
            s.movedHold = 1;
        }
        if (s.delayingRelease) s.delayingRelease = false; // a new press keeps the button down

        if (flight) {
            s.pressStep = step;
            if (strategy == 2 && predictionAllowed(fast)) {
                int const shift = predictShift(p, idx, window, false, holdEstimate(s), m_fields->simDt);
                if (shift > 0) {
                    scheduleMoved(s, step, shift);
                    ++s_held;
                    log::info("[InputBuffer] press moved {} steps forward (predictive flight, step {})", shift, step);
                    return true;
                }
            }
            return false; // min hold: the press goes through, only the release may wait
        }

        // Ground modes: an air press is remembered and left untouched for the game.
        if (!p->m_isOnGround) {
            if (rings == 0 && !s.pending) {
                s.pending = true;
                s.pendingStart = step;
                ++s_held;
                log::info("[InputBuffer] early press held back at step {} (window {} steps)", step, window);
            }
            return false;
        }

        if (s.pending) s.pending = false;
        // Only a plain ground press is predicted. A press that touches an orb is
        // left to the game: the hidden copy does not model ring jumps.
        if (rings > 0) return false;
        // A press that can act right now: the hidden copy checks whether jumping now
        // is safe. A safe press goes through untouched; a fatal early press moves to
        // the first later step where the same jump survives.
        if (predictionAllowed(fast)) {
            int const shift = predictShift(p, idx, window, true, holdEstimate(s), m_fields->simDt);
            if (shift > 0) {
                scheduleMoved(s, step, shift);
                ++s_held;
                log::info("[InputBuffer] press moved {} steps forward (predictive, step {})", shift, step);
                return true;
            }
        }
        return false;
    }

    // Runs before the physics step: sends a moved press on its planned step, and
    // releases a moved press whose finger already lifted. Doing this before the base
    // call makes the click affect the same step the hidden copy simulated.
    void preStep() {
        if (!activeNow()) return;
        syncEpoch();
        int const step = m_fields->step;
        for (int i = 0; i < 2; ++i) {
            PlayerObject* p = playerAt(i);
            Slot& s = slotFor(i);
            if (!p || p->m_isDead) continue;
            if (s.scheduledPress && step >= s.pressAt) {
                s.scheduledPress = false;
                s.movedClick = false;
                int const from = s.pressStart;
                deliver(true, i);
                s.syntheticDown = true;
                if (s.movedReleased) {
                    s.syntheticReleaseAt = step + std::max(1, s.movedHold);
                    s.movedReleased = false;
                } else {
                    s.syntheticReleaseAt = -1;
                }
                ++s_fired;
                log::info("[InputBuffer] moved press sent at step {} ({} steps after the real press at {})",
                          step, step - from, from);
            }
            if (s.syntheticDown && s.syntheticReleaseAt >= 0 && step >= s.syntheticReleaseAt) {
                s.syntheticReleaseAt = -1;
                s.syntheticDown = false;
                deliver(false, i);
                log::info("[InputBuffer] moved press released at step {}", step);
            }
        }
    }

    // Runs after the game's physics step: landing check, min-hold release and
    // landing-press release all happen here, on the 240 Hz step clock.
    void tick() {
        if (!activeNow()) {
            for (int i = 0; i < 2; ++i) cleanupSlot(i);
            return;
        }

        auto const& fast = Config::get().fast();
        int const step = m_fields->step;
        int const window = windowTicks(fast);

        for (int i = 0; i < 2; ++i) {
            PlayerObject* p = playerAt(i);
            Slot& s = slotFor(i);
            if (!p) {
                s = Slot{};
                continue;
            }
            if (p->m_isDead) {
                cleanupSlot(i);
                continue;
            }

            // Finish the previous press first: a press and its release never land on
            // the same step.
            if (s.releaseNext) {
                s.releaseNext = false;
                if (s.syntheticDown) {
                    s.syntheticDown = false;
                    deliver(false, i);
                }
            }
            if (s.delayingRelease && step >= s.releaseAt) {
                s.delayingRelease = false;
                deliver(false, i);
                log::info("[InputBuffer] minimum hold release sent at step {}", step);
            }
            if (!s.pending) continue;

            int const waited = step - s.pendingStart;
            bool const onGround = p->m_isOnGround;
            int const rings = ringsTouching(p);
            if (isFlightMode(p) || waited > window) {
                s.pending = false;
                ++s_expired;
                log::info("[InputBuffer] early press expired after {} steps (window {})", waited, window);
                continue;
            }
            if (onGround || rings > 0) {
                s.pending = false;
                ++s_fired;
                char const* what = rings > 0 ? "orb" : "ground";
                if (s.held) {
                    // Still held: the game's own hold jumps at the landing.
                    log::info("[InputBuffer] landing at step {} (+{} steps) on {}: button still held, the game jumps",
                              step, waited, what);
                } else {
                    deliver(true, i);
                    s.syntheticDown = true;
                    s.releaseNext = true;
                    log::info("[InputBuffer] held press sent at step {} (+{} steps) on {}", step, waited, what);
                }
            }
        }
    }

    // Path one: handleButton is what the game calls for every click it applies.
    void handleButton(bool down, int button, bool isPlayer1) {
        if (button == 1 && !m_fields->injecting) {
            if (activeNow()) {
                syncEpoch();
                if (onEvent(down, slotIndex(!isPlayer1), "hook")) return;
            } else {
                ++s_hookEvents;
                char const* reason = inactiveReason();
                if (s_lastInactive != reason) {
                    s_lastInactive = reason;
                    log::info("[InputBuffer] click seen but the buffer is off: {} ({} {} via hook)",
                              reason, isPlayer1 ? "P1" : "P2", down ? "PRESS" : "RELEASE");
                }
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    // Path two: the game reads its queued commands here before applying them through
    // handleButton. Looking at them first catches a click even if handleButton was
    // inlined. A command is only removed when this file deliberately moves that click
    // (min-hold release or predictive press); everything else stays for the game.
    void processQueuedButtons(float dt, bool clearInputQueue) {
        if (activeNow()) {
            syncEpoch();
            for (size_t i = 0; i < m_queuedButtons.size(); ) {
                auto const& cmd = m_queuedButtons[i];
                if (!clearInputQueue && cmd.m_timestamp >= m_timestamp + dt) break;
                if (static_cast<int>(cmd.m_button) != 1) {
                    ++i;
                    continue;
                }
                int const idx = slotIndex(cmd.m_isPlayer2);
                if (onEvent(cmd.m_isPush, idx, "queue")) {
                    m_queuedButtons.erase(std::next(m_queuedButtons.begin(), static_cast<std::ptrdiff_t>(i)));
                } else {
                    ++i;
                }
            }
        }
        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);
    }

    // The physics clock: one call per 240 Hz physics step. dt gives the live step rate
    // (TPS) for the log; preStep() sends a moved press for this step and tick() runs
    // after the game finished the step.
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (dt > 0.00005f) {
            int const measured = static_cast<int>(std::lround(1.0f / dt));
            if (measured > 0) m_fields->tps = measured;
            // processCommands gets seconds; PlayerObject::update takes 60 fps frame
            // units and GJBaseGameLayer::update passes physicsDelta * 60 to it.
            float const stepDt = dt * 60.0f;
            if (stepDt > 0.02f && stepDt < 2.0f) m_fields->simDt = stepDt;
        }
        ++m_fields->step;
        preStep();
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        syncEpoch();
        tick();
    }
};

} // namespace axis::hacks
