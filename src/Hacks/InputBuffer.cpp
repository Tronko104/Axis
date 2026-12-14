// Axis Input Buffer — a declared input assist for Geometry Dash 2.2091.
//
// Ideas read from four open-source mods; none of their code was copied (see
// THIRD_PARTY.md):
//   - Click Between Frames (syzzi / theyareonit, MIT): Axis keeps using the real mod
//     for sub-tick registration. This file never registers frames itself and never
//     moves a click backwards, so the two can run together.
//   - GMD-Buffer-Mod (Lyoph, MIT): the landing buffer holds the PRESS back and sends it
//     at the landing, and the flight modes keep a minimum hold. The idea is reused; the
//     code below is written from the Geode bindings.
//   - Predictive-Input-Buffer (Mifu999, no license file): one strategy per gamemode
//     group. Only the idea of the strategy list is reused.
//   - GD-Input-Buffer (bockatta, no license file): a hidden player copy decides
//     whether a click has to move forward. Implemented here with the Geode SDK
//     contract the rest of Axis already uses (Trajectory preview).
//
// Why the press (and not the release) moves:
//   Geometry Dash jumps on the press. A press made in the air is read once and thrown
//   away, so holding it until the landing changes nothing — that was the first version
//   of this file and it did nothing on a phone. A ground click is therefore HELD BACK
//   and sent at the first landing or orb, and a click the player already let go of is
//   released one step later, so exactly one real click reaches the game.
//
// Two interception paths, because the game does not always call the same one:
//   - `GJBaseGameLayer::handleButton` is what a touch calls on Windows.
//   - On ARM the call can be inlined into `processQueuedButtons` (Axis already keeps a
//     fallback for that in its replay code), so the live jump commands are also taken
//     out of `m_queuedButtons` there.
// The buffer only ever delays a real click: it never presses a button the player did
// not press, and never moves a click earlier.

#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::FastConfig;

namespace axis::hacks {

namespace {

constexpr int kMinWindow = 2;
constexpr int kMaxWindow = 32;
constexpr int kMaxShift = 3;
constexpr float kSimStep = 1.0f / 240.0f;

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
bool s_announced = false;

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

// Per-player state. `finger` is the player's own button, `ours` is a press this file
// sent and the game still has down. Keeping them apart is what makes the release of a
// buffered click safe: the release is sent only when the player is not pressing.
struct SlotState {
    PlayerObject* player = nullptr;
    bool finger = false;
    bool ours = false;
    int pressStep = 0;
    bool pending = false;
    int pendingSince = 0;
    bool releaseWhenFired = false;
    bool releaseNext = false;
    bool delayedRelease = false;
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

InputBufferStats inputBufferStats() {
    return {s_received, s_held, s_fired, s_expired};
}

void resetInputBufferStats() {
    s_received = 0;
    s_held = 0;
    s_fired = 0;
    s_expired = 0;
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
        // The modify class is not the layer type itself, so compare a unique member
        // address instead of the pointers.
        return pl && &this->m_gameState == &pl->m_gameState && pl->m_started &&
               !pl->m_isPaused && !pl->m_hasCompletedLevel;
    }

    bool bufferActive() {
        auto const& fast = Config::get().fast();
        return fast.inputBuffer && fast.replayState == 0 && liveLayer() &&
               (fast.inputBufferGround != 0 || fast.inputBufferFlight != 0);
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
        if (st.ours) sendRelease(playerAt(idx));
        st = SlotState{};
        st.player = playerAt(idx);
    }

    void resetAll() {
        for (int i = 0; i < 2; ++i) resetSlot(i);
        m_fields->predicting = false;
    }

    // 0 when the click already survives its minimum hold. Otherwise the first shift
    // (1..3 steps) whose plan survives, so the click moves forward only.
    int predictShift(PlayerObject* p, int idx, int window) {
        auto* sim = ensureSim(this, m_fields->sims[idx]);
        if (!sim) return 0;
        int const lookahead = std::clamp(window + kMaxShift + 2, 6, 40);
        if (simulatePlan(this, p, sim, 0, window, lookahead)) return 0;
        for (int shift = 1; shift <= kMaxShift; ++shift) {
            if (simulatePlan(this, p, sim, shift, window, lookahead + shift)) return shift;
        }
        return 0;
    }

    // Handles one live jump event. Returns true when the click is ours to send later,
    // so the caller must not forward it.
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
        announce(fast, window);

        if (!down) {
            st.finger = false;
            if (st.pending || st.scheduledPress) {
                // The player let go while the press waits: fire it, then release.
                st.releaseWhenFired = true;
                return true;
            }
            if (!st.ours) return false;
            if (flight && strategy == 1 && step - st.pressStep < window) {
                st.delayedRelease = true;
                st.releaseAt = st.pressStep + window;
                return true;
            }
            st.ours = false;
            st.delayedRelease = false;
            return false;
        }

        st.finger = true;
        ++s_received;
        if (st.pending || st.scheduledPress) return true; // one click stays one click
        if (canCatch(p)) return false;                    // usable right now, no buffer

        if (flight) {
            if (strategy == 2) {
                int const shift = predictShift(p, idx, window);
                if (shift > 0) {
                    ++s_held;
                    st.scheduledPress = true;
                    st.pressAtStep = step + shift;
                    st.releaseWhenFired = false;
                    log::info("[InputBuffer] press moved {} steps forward (flight, step {})", shift, step);
                    return true;
                }
            }
            return false; // min hold: the press goes through, only the release waits
        }

        // Ground: hold the press back and send it at the first landing or orb. Holding
        // an air press does nothing in this game, so the press itself has to move.
        st.pending = true;
        st.pendingSince = step;
        st.releaseWhenFired = false;
        ++s_held;
        log::info("[InputBuffer] early press held back at step {} (window {} steps)", step, window);
        return true;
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

            // Finish the previous click before starting a new one, so a press and its
            // release never land on the same step.
            if (st.releaseNext) {
                st.releaseNext = false;
                if (st.ours) {
                    st.ours = false;
                    sendRelease(p);
                }
            }
            if (st.delayedRelease && step >= st.releaseAt) {
                st.delayedRelease = false;
                st.ours = false;
                sendRelease(p);
            }
            if (st.scheduledPress && step >= st.pressAtStep) {
                st.scheduledPress = false;
                sendPress(p);
                st.ours = true;
                st.pressStep = step;
                if (st.releaseWhenFired) st.releaseNext = true;
                st.releaseWhenFired = false;
            }
            if (!st.pending) continue;

            int const waited = step - st.pendingSince;
            if (canCatch(p)) {
                st.pending = false;
                sendPress(p);
                st.ours = true;
                st.pressStep = step;
                if (st.releaseWhenFired) st.releaseNext = true;
                st.releaseWhenFired = false;
                ++s_fired;
                log::info("[InputBuffer] held press sent at step {} (+{} steps)", step, waited);
            } else if (waited > window) {
                st.pending = false;
                st.releaseWhenFired = false;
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
        if (button == 1 && bufferActive()) {
            int const idx = isPlayer1 ? 0 : 1;
            if (onInput(down, idx)) return;
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    // Path two: on ARM the game can inline handleButton inside this function, so a live
    // click arrives as a queued command and the hook above never sees it. Take the live
    // jump commands out of the queue before the game reads them and feed the same state
    // machine. The presses this file sends go straight to the player, never the queue,
    // so nothing is ever intercepted twice.
    void processQueuedButtons(float dt, bool clearInputQueue) {
        if (bufferActive()) {
            for (size_t i = 0; i < m_queuedButtons.size(); ) {
                auto const& cmd = m_queuedButtons[i];
                if (!clearInputQueue && cmd.m_timestamp >= m_timestamp + dt) break;
                if (static_cast<int>(cmd.m_button) != 1) {
                    ++i;
                    continue;
                }
                if (!onInput(cmd.m_isPush, cmd.m_isPlayer2 ? 1 : 0)) {
                    ++i;
                    continue;
                }
                m_queuedButtons.erase(std::next(m_queuedButtons.begin(), static_cast<std::ptrdiff_t>(i)));
            }
        }
        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);
    }
};

} // namespace axis::hacks
