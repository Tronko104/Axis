// Axis Input Buffer — a declared input assist for Geometry Dash 2.2091.
//
// Ideas read from four open-source mods; none of their code was copied (see
// THIRD_PARTY.md):
//   - Click Between Frames (syzzi / theyareonit, MIT): Axis never registers frames
//     itself, never removes a command from the game's button queue and never moves a
//     real click backwards. The real press and release always reach the game at their
//     own timestamp, so CBF keeps its sub-tick precision.
//   - GMD-Buffer-Mod (Lyoph, MIT): the landing buffer only REMEMBERS an early press
//     and adds a press at the landing when the player already let go. The original
//     press is left alone ("passive" model). Code written from the Geode bindings.
//   - Predictive-Input-Buffer (Mifu999, no license file): one strategy per gamemode
//     group. Only the idea of the strategy list is reused.
//   - GD-Input-Buffer (bockatta, no license file): a hidden player copy decides
//     whether a click has to move forward. Implemented with the Geode SDK contract
//     the rest of Axis already uses (Trajectory preview).
//
// Why the press is only remembered (and not swallowed):
//   Geometry Dash jumps on the press. A press made in the air is read once and thrown
//   away, so holding it until the landing changes nothing. Swallowing that press and
//   sending a new one at the landing loses the real event for every other mod in the
//   chain (CBF registers the press with its own timestamp). Instead the real press
//   goes through untouched; if the player has already let go when the player lands or
//   touches an orb, this file sends one press and releases it on the next tick. If the
//   button is still held, the game itself jumps at the landing.
//
// Live clicks are observed in `handleButton` (what a touch calls) and, without
// modifying it, in `m_queuedButtons` inside `processQueuedButtons` (on ARM the game
// can inline handleButton there). The clock and the only place a delayed press is sent
// is `processCommands`, the 240 Hz physics step.
//
// Coexistence:
//   - Noclip: prediction stands down (the real player cannot die, so a shift would
//     change nothing) and the buffer never swallows a press.
//   - Click Between Frames (syzzi.click_between_frames) / vanilla Click on Steps: no
//     queued command is removed, flight minimum hold and prediction stand down, and
//     only the passive landing press is added when the player already let go.
//   - basu.input-buffer: it hooks the same jump command. While it is enabled this
//     buffer stands down and the log says so, so the two can never double-click.

#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <algorithm>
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
constexpr int kMaxShift = 3;
constexpr float kSimStep = 1.0f / 240.0f;
constexpr int kLogFirst = 8;
constexpr int kLogEvery = 8;

// Hidden-copy simulation guards. PlayerObject::playerDestroyed checks these before
// it lets the real death path run, exactly like the Trajectory preview does.
bool s_simActive = false;
bool s_simDied = false;
PlayerObject* s_simPlayer = nullptr;

// Counters for the section's diagnostics card and the log. A quiet buffer and a
// buffer that never sees a click look the same from the outside, so both are shown.
int s_received = 0;
int s_held = 0;
int s_fired = 0;
int s_expired = 0;
int s_hookEvents = 0;
bool s_announced = false;
bool s_cbfNote = false;
bool s_noclipNote = false;
std::string s_lastInactive = "none";

void announce(FastConfig const& fast, int window) {
    if (s_announced) return;
    s_announced = true;
    log::info("[InputBuffer] live clicks intercepted (window {} steps, ground {}, flight {})",
              window, fast.inputBufferGround, fast.inputBufferFlight);
}

int presetTicks(int tier) {
    static constexpr int kPresets[4] = {2, 4, 8, 16};
    return kPresets[std::clamp(tier, 0, 3)];
}

// Window in physics steps. Tiers 0..3 are the 2/4/8/16 presets, tier 4 reads the
// custom value the shell's slider writes. One step is one processCommands call, which
// is the 240 Hz physics clock the rest of Axis counts in.
int windowTicks(FastConfig const& fast) {
    int const tier = std::clamp(fast.inputBufferWindowTier, 0, 4);
    if (tier < 4) return presetTicks(tier);
    return std::clamp(fast.inputBufferWindow, kMinWindow, kMaxWindow);
}

bool isFlightMode(PlayerObject* p) {
    return p && (p->m_isShip || p->m_isBird || p->m_isDart || p->m_isSwing);
}

// True when a press made right now would be used by the game: on the ground, or on
// top of an orb/ring the player is touching.
bool canCatch(PlayerObject* p) {
    if (!p) return false;
    if (p->m_isOnGround) return true;
    return p->m_touchingRings && p->m_touchingRings->count() > 0;
}

// getLoadedMod() only returns a mod that is installed and loaded (enabled).
bool otherBufferModActive() {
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

// Runs the player's own physics forward with one planned click. Returns true when the
// copy survives the whole window.
bool simulatePlan(GJBaseGameLayer* layer, PlayerObject* real, PlayerObject* sim,
                  int delayTicks, int holdTicks, int ticks) {
    if (!layer || !real || !sim) return true;
    copyPhysics(sim, real);
    s_simActive = true;
    s_simDied = false;
    s_simPlayer = sim;

    bool pressed = false;
    bool released = false;
    bool survived = true;
    for (int i = 0; i < ticks; ++i) {
        if (!pressed && i >= delayTicks) {
            sim->pushButton(PlayerButton::Jump);
            pressed = true;
        }
        if (pressed && !released && i >= delayTicks + std::max(1, holdTicks)) {
            sim->releaseButton(PlayerButton::Jump);
            released = true;
        }
        sim->update(kSimStep);
        layer->checkCollisions(sim, kSimStep, false);
        if (s_simDied || sim->m_isDead) {
            survived = false;
            break;
        }
    }

    s_simActive = false;
    s_simPlayer = nullptr;
    s_simDied = false;
    return survived;
}

// Per-player state. `finger` is the player's real button as seen by this file;
// `syntheticDown` is a press this file sent and the game still has down.
struct SlotState {
    PlayerObject* player = nullptr;
    bool finger = false;
    int fingerDownStep = 0;
    bool pending = false;
    int pendingSince = 0;
    bool syntheticDown = false;
    bool releaseNext = false;
    bool delayingRelease = false;
    int releaseAt = 0;
    bool scheduledPress = false;
    int pressAtStep = 0;
};

} // namespace

bool isInputBufferEnabled() {
    auto const& fast = Config::get().fast();
    return fast.inputBuffer && (fast.inputBufferGround != 0 || fast.inputBufferFlight != 0);
}

int inputBufferWindowTicks() {
    return windowTicks(Config::get().fast());
}

bool isInputBufferOtherModActive() {
    return otherBufferModActive();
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

// A hidden copy of the player catches its own death here, so the preview can never
// kill the real attempt or play a death effect.
class $modify(AxisInputBufferPlayerHook, PlayerObject) {
    void playerDestroyed(bool noEffects) {
        // The modify class is not the PlayerObject type itself, so compare a unique
        // member address instead of the pointers.
        if (s_simActive && s_simPlayer && &this->m_position == &s_simPlayer->m_position) {
            this->m_isDead = true;
            s_simDied = true;
            return;
        }
        PlayerObject::playerDestroyed(noEffects);
    }
};

class $modify(AxisInputBufferLayerHook, GJBaseGameLayer) {
    struct Fields {
        int step = 0;
        SlotState slots[2];
        geode::WeakRef<PlayerObject> sims[2];
        bool predicting = false;
    };

    PlayerObject* playerAt(int idx) {
        return idx == 0 ? m_player1 : m_player2;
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
        if (!fast.inputBuffer) return "the Input Buffer toggle is off";
        if (fast.replayState != 0) return "a macro is being recorded or played";
        if (fast.inputBufferGround == 0 && fast.inputBufferFlight == 0) return "both strategies are off";
        if (otherBufferModActive()) return "the mod basu.input-buffer is enabled";
        if (!liveLayer()) return "no live attempt";
        return "inactive";
    }

    bool bufferActive() {
        auto const& fast = Config::get().fast();
        return fast.inputBuffer && fast.replayState == 0 &&
               (fast.inputBufferGround != 0 || fast.inputBufferFlight != 0) &&
               !otherBufferModActive() && liveLayer();
    }

    SlotState& stateFor(int idx) {
        SlotState& st = m_fields->slots[idx];
        PlayerObject* p = playerAt(idx);
        if (st.player != p) {
            st = SlotState{};
            st.player = p;
        }
        return st;
    }

    static void sendPress(PlayerObject* p) {
        if (p) p->pushButton(PlayerButton::Jump);
    }

    static void sendRelease(PlayerObject* p) {
        if (p) p->releaseButton(PlayerButton::Jump);
    }

    void resetSlot(int idx) {
        SlotState& st = m_fields->slots[idx];
        PlayerObject* p = playerAt(idx);
        // Give back a press/release this file was holding, so no button stays stuck.
        if (p && (st.syntheticDown || st.delayingRelease)) sendRelease(p);
        st = SlotState{};
        st.player = p;
    }

    void resetAll() {
        for (int i = 0; i < 2; ++i) resetSlot(i);
        m_fields->predicting = false;
    }

    // 0 when the click already survives its minimum hold. Otherwise the first shift
    // (1..3 steps) whose plan survives, so the click moves forward only.
    int predictShift(PlayerObject* p, int idx, int window) {
        auto const& fast = Config::get().fast();
        if (fast.noclip) {
            // With Noclip the real player cannot die, so a predicted death is not a
            // reason to move the click. Prediction changes nothing.
            if (!s_noclipNote) {
                s_noclipNote = true;
                log::info("[InputBuffer] Noclip is on: prediction stands down, clicks stay where they are");
            }
            return 0;
        }
        auto* sim = ensureSim(this, m_fields->sims[idx]);
        if (!sim) return 0;
        int const lookahead = std::clamp(window + kMaxShift + 2, 6, 40);
        if (simulatePlan(this, p, sim, 0, window, lookahead)) return 0;
        for (int shift = 1; shift <= kMaxShift; ++shift) {
            if (simulatePlan(this, p, sim, shift, window, lookahead + shift)) return shift;
        }
        return 0;
    }

    // Handles one jump event. Returns true only when the event must not be forwarded
    // to the game: a flight release held for the minimum hold, or a predictive press
    // that this file sends later. A ground press is NEVER swallowed.
    bool onInput(bool down, int idx) {
        PlayerObject* p = playerAt(idx);
        if (!p || p->m_isDead) return false;

        auto const& fast = Config::get().fast();
        bool const flight = isFlightMode(p);
        int const strategy = flight ? fast.inputBufferFlight : fast.inputBufferGround;
        if (strategy == 0) return false;

        SlotState& st = stateFor(idx);
        int const step = m_fields->step;
        int const window = windowTicks(fast);
        bool const cbf = isCbfActive();
        announce(fast, window);
        if (cbf && !s_cbfNote) {
            s_cbfNote = true;
            log::info("[InputBuffer] Click Between Frames is active: real clicks are left untouched, min hold and prediction stand down");
        }

        if (!down) {
            // Duplicate (the queue scan and handleButton can both see one event). A
            // release this file is already holding stays held.
            if (!st.finger) return st.delayingRelease;
            st.finger = false;
            if (st.pending || st.scheduledPress) return false; // the landing press is ours
            if (flight && strategy == 1 && !cbf && step - st.fingerDownStep < window) {
                // Minimum hold: keep the button down until the window is full.
                st.delayingRelease = true;
                st.releaseAt = st.fingerDownStep + window;
                log::info("[InputBuffer] release held to step {} (min hold, pressed at {})",
                          st.releaseAt, st.fingerDownStep);
                return true;
            }
            return false;
        }

        // Same press seen twice (queue scan + handleButton). If the first sighting
        // already moved it forward, the second one must not reach the game.
        if (st.finger) return st.scheduledPress;
        st.finger = true;
        st.fingerDownStep = step;
        st.delayingRelease = false; // a new press keeps the button down
        ++s_received;
        ++s_hookEvents;
        if (s_received <= kLogFirst || (s_received % kLogEvery) == 0) {
            log::info("[InputBuffer] click event #{} down=1 p1={} ground={} rings={} step={}",
                      s_received, idx == 0 ? 1 : 0, p->m_isOnGround ? 1 : 0,
                      p->m_touchingRings ? static_cast<int>(p->m_touchingRings->count()) : 0,
                      step);
        }
        if (st.pending || st.scheduledPress) return false; // one click stays one click
        if (canCatch(p)) return false;                    // usable right now, nothing to buffer

        if (flight) {
            if (strategy == 2 && !cbf) {
                int const shift = predictShift(p, idx, window);
                if (shift > 0) {
                    ++s_held;
                    st.scheduledPress = true;
                    st.pressAtStep = step + shift;
                    log::info("[InputBuffer] press moved {} steps forward (flight, step {})", shift, step);
                    return true; // moved, not removed: sent by tick()
                }
            }
            return false; // min hold: the press goes through, only the release may wait
        }

        // Ground: remember the early press and let the real press through (passive).
        // CBF and every other input mod keep every real click at its own timestamp.
        st.pending = true;
        st.pendingSince = step;
        ++s_held;
        log::info("[InputBuffer] early press held back at step {} (window {} steps)", step, window);
        return false; // passive: never swallow a real press
    }

    void tick() {
        if (!bufferActive()) {
            resetAll();
            return;
        }

        auto const& fast = Config::get().fast();
        int const step = m_fields->step;
        int const window = windowTicks(fast);

        for (int i = 0; i < 2; ++i) {
            PlayerObject* p = playerAt(i);
            if (!p) {
                m_fields->slots[i] = SlotState{};
                continue;
            }
            SlotState& st = stateFor(i);
            if (p->m_isDead) {
                st = SlotState{};
                st.player = p;
                continue;
            }

            // Finish the press from the previous tick first: a press and its release
            // never land on the same step.
            if (st.releaseNext) {
                st.releaseNext = false;
                if (st.syntheticDown) {
                    st.syntheticDown = false;
                    sendRelease(p);
                }
            }
            if (st.delayingRelease && step >= st.releaseAt) {
                st.delayingRelease = false;
                sendRelease(p);
                log::info("[InputBuffer] minimum hold release sent at step {}", step);
            }
            if (st.scheduledPress && step >= st.pressAtStep) {
                st.scheduledPress = false;
                sendPress(p);
                st.syntheticDown = true;
                st.releaseNext = true;
                ++s_fired;
                log::info("[InputBuffer] moved press sent at step {}", step);
            }
            if (!st.pending) continue;

            int const waited = step - st.pendingSince;
            if (canCatch(p)) {
                st.pending = false;
                ++s_fired;
                if (st.finger) {
                    // Still held: the game's own hold jumps at the landing.
                    log::info("[InputBuffer] landing at step {} (+{} steps) with the button held; the game jumps",
                              step, waited);
                } else {
                    sendPress(p);
                    st.syntheticDown = true;
                    st.releaseNext = true;
                    log::info("[InputBuffer] held press sent at step {} (+{} steps)", step, waited);
                }
            } else if (waited > window) {
                st.pending = false;
                ++s_expired;
                log::info("[InputBuffer] early press expired after {} steps (window {})", waited, window);
            }
        }
    }

    // The physics clock and the only place a delayed press can be sent: the landing
    // state of this step is known when the base call returns.
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        ++m_fields->step;
        tick();
    }

    // Path one: a touch or a keybind calls handleButton directly.
    void handleButton(bool down, int button, bool isPlayer1) {
        if (button == 1) {
            if (bufferActive()) {
                if (onInput(down, isPlayer1 ? 0 : 1)) return;
            } else {
                // A log line for a click the buffer did not use, so the Geode log
                // shows at once whether the hook works and why the buffer is off.
                ++s_hookEvents;
                char const* reason = inactiveReason();
                if (s_lastInactive != reason) {
                    s_lastInactive = reason;
                    log::info("[InputBuffer] click seen but the buffer is off: {} (down {}, p1 {})",
                              reason, down ? 1 : 0, isPlayer1 ? 1 : 0);
                }
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    // Path two: on ARM the game can inline handleButton inside this function. Look at
    // the due jump commands here too, but NEVER change the queue: the game still
    // drains every command, so CBF and other mods see the same clicks. A command seen
    // twice is ignored by the finger flag in onInput().
    void processQueuedButtons(float dt, bool clearInputQueue) {
        if (bufferActive()) {
            for (auto const& cmd : m_queuedButtons) {
                if (!clearInputQueue && cmd.m_timestamp >= m_timestamp + dt) break;
                if (static_cast<int>(cmd.m_button) != 1) continue;
                onInput(cmd.m_isPush, cmd.m_isPlayer2 ? 1 : 0);
            }
        }
        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);
    }
};

} // namespace axis::hacks
