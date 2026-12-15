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
//       * Press that would act now (on the ground or on an orb): checked on a hidden
//         copy of the player with a tap length taken from the player's last holds.
//         If jumping now dies and a click moved 1..window steps later lives clearly
//         longer (or lands safely), the press is held back and sent at that later
//         step, and the click keeps the hold length the player gave it. A safe press
//         goes through untouched. A per-click time budget stops the search cleanly.
//   - Flight (ship, UFO, wave, swing): Min Hold delays a too-short release; Predictive
//     moves a press 1..window steps forward when a hidden copy survives the shift.
//   - Noclip: prediction is off (the player cannot die); everything else works.
//   - Click Between Frames: works with and without it. No queued click is changed unless
//     this file moves it; buffered clicks go through handleButton.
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
constexpr float kSimStep = 1.0f / 240.0f;
constexpr int kGroundHorizon = 240;    // ticks after a ground click that count as safe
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
bool s_announced = false;
bool s_cbfNote = false;
bool s_noclipNote = false;
bool s_basuNote = false;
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

// Copy every physics field the next tick depends on. Same contract as the Trajectory
// preview, written from the public PlayerObject bindings.
void copyPhysics(PlayerObject* dst, PlayerObject* src) {
    if (!dst || !src) return;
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
    hideSim(dst);
}

PlayerObject* ensureSim(GJBaseGameLayer* layer, geode::WeakRef<PlayerObject>& slot) {
    if (auto ref = slot.lock()) {
        PlayerObject* sim = ref.data();
        if (sim && sim->getParent()) {
            hideSim(sim);
            return sim;
        }
    }
    if (!layer || !layer->m_objectLayer) return nullptr;
    auto* sim = PlayerObject::create(1, 1, layer, layer->m_objectLayer, PlayLayer::get() == layer);
    if (!sim) return nullptr;
    sim->setID("axis-input-buffer-sim");
    hideSim(sim);
    slot = geode::WeakRef<PlayerObject>(sim);
    return sim;
}

// Runs the player's own physics forward with one planned click. Returns how many
// ticks after the click the copy survived, or `horizon` when the click is safe:
// either it reaches `stopAt`, or (ground modes, `stopOnLanding`) it lands alive and
// stays on the ground for `groundConfirm` ticks after at least 6 air ticks. The
// grounded check is long on purpose: an early jump can land just before a spike and
// die several ticks later, so stopping at the first landing would call it safe.
// A copy that dies stops the run at that tick. `holdTicks` is how long the
// simulated tap stays down after the press.
int simulatePlan(GJBaseGameLayer* layer, PlayerObject* real, PlayerObject* sim,
                 int delayTicks, int holdTicks, int horizon, int stopAt, bool stopOnLanding,
                 int groundConfirm) {
    if (!layer || !real || !sim) return horizon;
    copyPhysics(sim, real);
    s_simActive = true;
    s_simDied = false;
    s_simPlayer = sim;

    int const hold = std::max(1, holdTicks);
    int const result = [&]() -> int {
        bool pressed = false;
        bool released = false;
        int survived = 0;
        int airTicks = 0;
        int groundTicks = 0;
        for (int tick = 0; tick < delayTicks + horizon; ++tick) {
            if (!pressed && tick >= delayTicks) {
                sim->pushButton(PlayerButton::Jump);
                pressed = true;
            }
            if (pressed && !released && tick >= delayTicks + hold) {
                sim->releaseButton(PlayerButton::Jump);
                released = true;
            }
            sim->update(kSimStep);
            layer->checkCollisions(sim, kSimStep, false);
            if (s_simDied || sim->m_isDead) return survived;
            if (tick < delayTicks) continue;
            ++survived;
            if (survived >= stopAt) return horizon;
            if (!stopOnLanding) continue;
            if (!sim->m_isOnGround) {
                ++airTicks;
                groundTicks = 0;
            } else if (airTicks >= 6) {
                if (++groundTicks >= groundConfirm) return horizon; // landed and stayed alive
            }
        }
        return survived;
    }();

    s_simActive = false;
    s_simPlayer = nullptr;
    s_simDied = false;
    return result;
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
        int epoch = 0;
        bool injecting = false;      // our own buffered click is passing through
        bool directMode = false;     // another mod held a buffered click: go direct
        bool fallbackLogged = false;
        Slot slots[2];
        geode::WeakRef<PlayerObject> sims[2];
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

    void noteContext(FastConfig const& fast) {
        if (!s_announced) {
            s_announced = true;
            log::info("[InputBuffer] live clicks intercepted (window {} steps, ground {}, flight {}, cbf {}, noclip {}, other-buffer {})",
                      windowTicks(fast), fast.inputBufferGround, fast.inputBufferFlight,
                      isCbfActive() ? 1 : 0, fast.noclip ? 1 : 0, otherBufferModLoaded() ? 1 : 0);
        }
        if (!s_cbfNote && isCbfActive()) {
            s_cbfNote = true;
            log::info("[InputBuffer] Click Between Frames is active: real clicks are left untouched, buffered clicks are sent through handleButton");
        }
        if (!s_noclipNote && fast.noclip) {
            s_noclipNote = true;
            log::info("[InputBuffer] Noclip is on: prediction is off, landing buffer and min hold still work");
        }
        if (!s_basuNote && otherBufferModLoaded()) {
            s_basuNote = true;
            log::info("[InputBuffer] basu.input-buffer is loaded: prediction is off, landing buffer and min hold still work");
        }
    }

    // Predictive mode needs the player to actually die, so it is off with Noclip and
    // when another input buffer mod is active (two predictors would shift the same click).
    bool predictionAllowed(FastConfig const& fast) {
        return !fast.noclip && !otherBufferModLoaded();
    }

    // 0 when the click is safe as made. Otherwise the first shift (1..window) that
    // clearly beats pressing now, so the click only ever moves forward.
    //
    // Method (ideas from Nova / GMD / Mifu, own code): simulate the click now; if the
    // copy survives the horizon (or lands alive in ground modes) the click passes
    // untouched. If it dies after `base` ticks, try shifts 1..window and take the
    // first that reaches `base + 12` ticks (or the horizon, or a safe landing).
    // A per-click time budget stops the search without a hitch; then the click is
    // left as made.
    int predictShift(PlayerObject* p, int idx, int window, bool ground, int holdTicks) {
        auto* sim = ensureSim(this, m_fields->sims[idx]);
        if (!sim) {
            log::info("[InputBuffer] prediction skipped: hidden copy unavailable");
            return 0;
        }
        int const hold = std::clamp(holdTicks, 1, 60);
        int const configured = std::clamp(window, 1, kMaxWindow);
        // Ground: search the configured window first; if a fatal click is earlier than
        // that, keep looking up to the 32-step ceiling before letting it die.
        int const maxShift = ground ? kMaxWindow : configured;
        int const horizon = ground ? kGroundHorizon : std::clamp(window + 32, 40, 96);
        int const confirm = ground ? std::clamp(window + 32, 36, 64) : 0;
        auto const start = std::chrono::steady_clock::now();
        auto overBudget = [&start]() {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >
                   kPredictionBudgetMs;
        };

        int const base = simulatePlan(this, p, sim, 0, hold, horizon, horizon, ground, confirm);
        if (base >= horizon) {
            log::info("[InputBuffer] prediction: press now is safe (hold {}, horizon {})", hold, horizon);
            return 0;
        }
        // Ground requires the shifted click to reach the horizon or land safe; a
        // shorter survival is not enough, the copy could still die after landing.
        // Flight keeps the cheaper "clearly longer than pressing now" test.
        int const target = ground ? horizon : std::min(horizon, base + 12);
        int bestShift = 0;
        int bestRet = base;
        bool budgetHit = false;
        for (int shift = 1; shift <= maxShift; ++shift) {
            int const ret = simulatePlan(this, p, sim, shift, hold, horizon, target, ground, confirm);
            if (ret >= target) {
                log::info("[InputBuffer] prediction: press now dies after {} steps, shift +{} is safe{}",
                          base, shift, shift > configured ? " (extended window)" : "");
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
        // No shift was fully safe inside the budget: if one still makes the copy
        // live longer than pressing now, move the click there instead of letting a
        // click we know dies through unchanged.
        if (bestShift > 0 && bestRet >= base + 3) {
            log::info("[InputBuffer] prediction: press now dies after {} steps, best shift +{} survives {} steps{}",
                      base, bestShift, bestRet, budgetHit ? " (budget)" : "");
            return bestShift;
        }
        log::info("[InputBuffer] prediction: press now dies after {} steps, no better shift in 1..{} (best {} at +{})",
                  base, maxShift, bestRet, bestShift);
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
                int const shift = predictShift(p, idx, window, false, holdEstimate(s));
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
        if (!p->m_isOnGround && rings == 0) {
            if (!s.pending) {
                s.pending = true;
                s.pendingStart = step;
                ++s_held;
                log::info("[InputBuffer] early press held back at step {} (window {} steps)", step, window);
            }
            return false;
        }

        // A press that can act right now (on the ground or on an orb): a real press
        // replaces any earlier waiting tap, then the hidden copy checks whether
        // jumping now is safe. A safe press goes through untouched; a fatal early
        // press moves to the first later step where the same jump survives.
        if (s.pending) s.pending = false;
        if (predictionAllowed(fast)) {
            int const shift = predictShift(p, idx, window, true, holdEstimate(s));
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
        }
        ++m_fields->step;
        preStep();
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        syncEpoch();
        tick();
    }
};

} // namespace axis::hacks
