// Axis Input Buffer — a declared input assist for Geometry Dash 2.2091.
//
// Ideas read from four open-source mods; none of their code was copied (see
// THIRD_PARTY.md):
//   - Click Between Frames (syzzi / theyareonit, MIT): Axis keeps using the real mod
//     for sub-tick registration. This file never registers frames itself and never
//     moves a click backwards, so the two can run together.
//   - GMD-Buffer-Mod (Lyoph, MIT): landing buffer for the ground modes and a minimum
//     hold for the flight modes.
//   - Predictive-Input-Buffer (Mifu999, no license file): one strategy per gamemode
//     group. Only the idea of the strategy list is reused.
//   - GD-Input-Buffer (bockatta, no license file): a hidden player copy decides
//     whether a click has to move forward. Implemented here with the Geode SDK
//     contract the rest of Axis already uses (Trajectory preview).
//
// The buffer only ever delays a real click: it never presses a button the player did
// not press, and never moves a click earlier.

#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <algorithm>
#include <cmath>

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
// Set while a buffered press/release is handed to the game, so the hook does not
// intercept its own event again.
bool s_forwarding = false;

int presetTicks(int tier) {
    static constexpr int kPresets[4] = {2, 4, 8, 16};
    return kPresets[std::clamp(tier, 0, 3)];
}

// Window in ticks. Tiers 0..3 are the 2/4/8/16 presets, tier 4 reads the custom
// value the shell's slider writes.
int windowTicks(FastConfig const& fast) {
    int const tier = std::clamp(fast.inputBufferWindowTier, 0, 4);
    if (tier < 4) return presetTicks(tier);
    return std::clamp(fast.inputBufferWindow, kMinWindow, kMaxWindow);
}

bool isFlightMode(PlayerObject* p) {
    return p && (p->m_isShip || p->m_isBird || p->m_isDart || p->m_isSwing);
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

} // namespace

bool isInputBufferEnabled() {
    auto const& fast = Config::get().fast();
    return fast.inputBuffer && (fast.inputBufferGround != 0 || fast.inputBufferFlight != 0);
}

int inputBufferWindowTicks() {
    return windowTicks(Config::get().fast());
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
    struct SlotState {
        bool held = false;
        int pressTick = 0;
        bool waitingRelease = false;
        int releaseAtTick = 0;
        bool landHold = false;
        bool waitingPress = false;
        int pressAtTick = 0;
        bool releaseAfterPress = false;
    };

    struct Fields {
        int tick = 0;
        SlotState slots[2];
        geode::WeakRef<PlayerObject> sims[2];
        bool predicting = false;
    };

    static bool livePlay(GJBaseGameLayer* layer, PlayerObject* p) {
        auto* pl = PlayLayer::get();
        return pl && pl == layer && p && !p->m_isDead && pl->m_started &&
               !pl->m_isPaused && !pl->m_hasCompletedLevel;
    }

    void sendButton(bool down, bool player1) {
        s_forwarding = true;
        GJBaseGameLayer::handleButton(down, 1, player1);
        s_forwarding = false;
    }

    void clearSlot(int idx) {
        auto& st = m_fields->slots[idx];
        if (st.held) sendButton(false, idx == 0);
        st = SlotState{};
    }

    void clearAll() {
        for (int i = 0; i < 2; ++i) clearSlot(i);
        m_fields->predicting = false;
    }

    // 0 when the click already survives its minimum hold. Otherwise the first shift
    // (1..3 ticks) whose plan survives, so the click moves forward only.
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

    void applyBuffer() {
        auto const& fast = Config::get().fast();
        auto* pl = PlayLayer::get();
        // The modify class is not the layer type itself, so compare a unique member
        // address instead of the pointers.
        if (!fast.inputBuffer || fast.replayState != 0 || !pl ||
            &this->m_gameState != &pl->m_gameState ||
            !pl->m_started || pl->m_isPaused || pl->m_hasCompletedLevel) {
            clearAll();
            return;
        }

        int const window = windowTicks(fast);
        for (int i = 0; i < 2; ++i) {
            PlayerObject* p = (i == 0) ? m_player1 : m_player2;
            auto& st = m_fields->slots[i];
            if (!p || p->m_isDead) {
                clearSlot(i);
                continue;
            }
            int const strategy = isFlightMode(p) ? fast.inputBufferFlight : fast.inputBufferGround;
            if (strategy == 0) {
                clearSlot(i);
                continue;
            }

            if (st.waitingPress && m_fields->tick >= st.pressAtTick) {
                st.waitingPress = false;
                st.held = true;
                st.pressTick = m_fields->tick;
                sendButton(true, i == 0);
                if (st.releaseAfterPress) {
                    st.releaseAfterPress = false;
                    st.waitingRelease = true;
                    st.releaseAtTick = st.pressTick + window;
                    st.landHold = !isFlightMode(p);
                } else {
                    st.waitingRelease = false;
                }
                continue;
            }

            if (!st.held || !st.waitingRelease) continue;
            bool const deadline = m_fields->tick >= st.releaseAtTick;
            bool const landed = st.landHold && p->m_isOnGround && m_fields->tick > st.pressTick;
            if (deadline || landed) {
                st.waitingRelease = false;
                st.held = false;
                sendButton(false, i == 0);
            }
        }
    }

    void processQueuedButtons(float dt, bool clearInputQueue) {
        ++m_fields->tick;
        applyBuffer();
        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto const& fast = Config::get().fast();
        int const idx = isPlayer1 ? 0 : 1;
        auto& st = m_fields->slots[idx];
        PlayerObject* p = isPlayer1 ? m_player1 : m_player2;

        bool const bufferOn = !s_forwarding && fast.inputBuffer && fast.replayState == 0 &&
                              button == 1 && livePlay(this, p);
        if (!bufferOn) {
            if (!s_forwarding && button == 1) clearSlot(idx);
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        int const window = windowTicks(fast);
        bool const flight = isFlightMode(p);
        int const strategy = flight ? fast.inputBufferFlight : fast.inputBufferGround;
        if (strategy == 0) {
            clearSlot(idx);
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        if (down) {
            if (st.waitingPress) {
                st.waitingPress = false;
                st.releaseAfterPress = false;
            }
            // Predictive only exists for the flight group: a grounded jump is decided
            // by the landing, which the landing strategy already covers.
            if (flight && strategy == 2 && !m_fields->predicting) {
                m_fields->predicting = true;
                int const shift = predictShift(p, idx, window);
                m_fields->predicting = false;
                if (shift > 0) {
                    st.waitingPress = true;
                    st.pressAtTick = m_fields->tick + shift;
                    st.releaseAfterPress = false;
                    return;
                }
            }
            st.held = true;
            st.pressTick = m_fields->tick;
            st.waitingRelease = false;
            st.landHold = false;
            GJBaseGameLayer::handleButton(true, 1, isPlayer1);
            return;
        }

        if (st.waitingPress) {
            // The player already let go while the press waited for its safe tick.
            st.releaseAfterPress = true;
            return;
        }
        if (!st.held) {
            GJBaseGameLayer::handleButton(false, 1, isPlayer1);
            return;
        }
        int const held = m_fields->tick - st.pressTick;
        if (held < window) {
            if (flight) {
                st.waitingRelease = true;
                st.releaseAtTick = st.pressTick + window;
                st.landHold = false;
                return;
            }
            if (!p->m_isOnGround) {
                st.waitingRelease = true;
                st.releaseAtTick = st.pressTick + window;
                st.landHold = true;
                return;
            }
        }
        st.held = false;
        st.waitingRelease = false;
        GJBaseGameLayer::handleButton(false, 1, isPlayer1);
    }
};

} // namespace axis::hacks
