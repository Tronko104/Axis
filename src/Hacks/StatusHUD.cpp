#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks {

static const char* getFontFile(int fontIdx) {
    switch (fontIdx) {
        case 1: return "goldFont.fnt";
        case 2: return "bigFont.fnt";
        default: return "chatFont.fnt"; // Clean sans-serif font matching Mega Hack v9.1.3
    }
}

class $modify(AxisStatusHUDPlayLayer, PlayLayer) {
    struct Fields {
        CCNode* m_hudContainer = nullptr;
        std::array<CCLabelBMFont*, 6> m_anchorLabels = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
        int m_lastFontIdx = -1;
    };

    void ensureHUDNodes() {
        if (!m_uiLayer) return;
        int fontIdx = Config::get().getInt("status.font", 0);

        if (m_fields->m_hudContainer && m_fields->m_lastFontIdx == fontIdx) {
            return;
        }
        if (m_fields->m_hudContainer) {
            m_fields->m_hudContainer->removeFromParent();
            m_fields->m_hudContainer = nullptr;
        }

        m_fields->m_lastFontIdx = fontIdx;
        auto* container = CCNode::create();
        container->setID("axis-status-hud"_spr);
        m_uiLayer->addChild(container, 999);
        m_fields->m_hudContainer = container;

        const char* fontFile = getFontFile(fontIdx);
        auto winSize = CCDirector::sharedDirector()->getWinSize();

        // 0: Top Left, 1: Top Right, 2: Top, 3: Bottom Left, 4: Bottom Right, 5: Bottom
        for (int i = 0; i < 6; ++i) {
            auto* lbl = CCLabelBMFont::create("", fontFile);
            if (!lbl) continue;

            switch (i) {
                case 0: // Top Left
                    lbl->setAnchorPoint({0.0f, 1.0f});
                    lbl->setPosition({6.0f, winSize.height - 6.0f});
                    lbl->setAlignment(kCCTextAlignmentLeft);
                    break;
                case 1: // Top Right
                    lbl->setAnchorPoint({1.0f, 1.0f});
                    lbl->setPosition({winSize.width - 6.0f, winSize.height - 6.0f});
                    lbl->setAlignment(kCCTextAlignmentRight);
                    break;
                case 2: // Top
                    lbl->setAnchorPoint({0.5f, 1.0f});
                    lbl->setPosition({winSize.width * 0.5f, winSize.height - 6.0f});
                    lbl->setAlignment(kCCTextAlignmentCenter);
                    break;
                case 3: // Bottom Left
                    lbl->setAnchorPoint({0.0f, 0.0f});
                    lbl->setPosition({6.0f, 6.0f});
                    lbl->setAlignment(kCCTextAlignmentLeft);
                    break;
                case 4: // Bottom Right
                    lbl->setAnchorPoint({1.0f, 0.0f});
                    lbl->setPosition({winSize.width - 6.0f, 6.0f});
                    lbl->setAlignment(kCCTextAlignmentRight);
                    break;
                case 5: // Bottom
                    lbl->setAnchorPoint({0.5f, 0.0f});
                    lbl->setPosition({winSize.width * 0.5f, 6.0f});
                    lbl->setAlignment(kCCTextAlignmentCenter);
                    break;
            }
            container->addChild(lbl);
            m_fields->m_anchorLabels[i] = lbl;
        }
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        ensureHUDNodes();
        if (!m_fields->m_hudContainer) return;

        auto& cfg = Config::get();
        auto& rt = getRuntimeState();

        float opacityF = std::clamp(cfg.getFloat("status.opacity", 0.8f), 0.0f, 1.0f);
        GLubyte opacity = static_cast<GLubyte>(opacityF * 255.0f);
        float scale = std::clamp(cfg.getFloat("status.scale", 0.5f), 0.1f, 3.0f) * 0.65f;

        std::array<std::string, 6> lines;
        auto appendLine = [&lines](int pos, std::string const& text) {
            int idx = std::clamp(pos, 0, 5);
            if (!lines[idx].empty()) lines[idx] += "\n";
            lines[idx] += text;
        };

        // 1. Cheat Indicator
        if (cfg.getBool("status.cheat_indicator", false)) {
            int pos = cfg.getInt("status.cheat_indicator.pos", 0);
            appendLine(pos, cfg.isFlaggedCheatActive() ? "Cheating" : (rt.trippedSafeMode ? "Safe Mode" : "Legit"));
        }

        // 2. Testmode
        if (cfg.getBool("status.testmode", false) && m_isTestMode) {
            appendLine(cfg.getInt("status.testmode.pos", 0), "Testmode");
        }

        // 3. Message
        if (cfg.getBool("status.message", false)) {
            std::string msg = cfg.getString("status.message.text", "Axis");
            if (!msg.empty()) {
                appendLine(cfg.getInt("status.message.pos", 0), msg);
            }
        }

        // 4. FPS Counter
        if (cfg.getBool("status.fps", false)) {
            float fps = 60.0f;
            if (auto* dir = CCDirector::sharedDirector(); dir && dir->getAnimationInterval() > 0.0) {
                fps = static_cast<float>(1.0 / dir->getAnimationInterval());
            }
            appendLine(cfg.getInt("status.fps.pos", 0), fmt::format("{:.0f} FPS", fps));
        }

        // 5. CPS Counter (Mega Hack v9.1.3 style: 0/0/0 CPS)
        if (cfg.getBool("status.cps", false)) {
            int cps = getCurrentCPS();
            if (cfg.getBool("status.cps.triple", true)) {
                appendLine(cfg.getInt("status.cps.pos", 0), fmt::format("{}/0/{} CPS", cps, rt.totalClicks));
            } else if (cfg.getBool("status.cps.total", true)) {
                appendLine(cfg.getInt("status.cps.pos", 0), fmt::format("{}/{} CPS", cps, rt.totalClicks));
            } else {
                appendLine(cfg.getInt("status.cps.pos", 0), fmt::format("{} CPS", cps));
            }
        }

        // 6. Percentage (Mega Hack v9.1.3 overlay order: 100.00%)
        if (cfg.getBool("status.percentage", false)) {
            appendLine(cfg.getInt("status.percentage.pos", 0), fmt::format("{:.2f}%", this->getCurrentPercent()));
        }

        // 7. Noclip Deaths (Mega Hack v9.1.3 uppercase: 0 DEATHS)
        if (cfg.getBool("status.noclip_deaths", false)) {
            appendLine(cfg.getInt("status.noclip_deaths.pos", 0), fmt::format("{} DEATHS", rt.noclipDeaths));
        }

        // 8. Best Run
        if (cfg.getBool("status.best_run", false)) {
            if (rt.bestRunStart == 0) {
                appendLine(cfg.getInt("status.best_run.pos", 0), fmt::format("Best Run: {}%", rt.bestRunEnd));
            } else {
                appendLine(cfg.getInt("status.best_run.pos", 0), fmt::format("Best Run: {}% - {}%", rt.bestRunStart, rt.bestRunEnd));
            }
        }

        // 9. Noclip Accuracy
        if (cfg.getBool("status.noclip_accuracy", false)) {
            appendLine(cfg.getInt("status.noclip_accuracy.pos", 0), fmt::format("Accuracy: {:.2f}%", rt.noclipAccuracy));
        }

        // 10. Attempts
        if (cfg.getBool("status.attempts", false)) {
            appendLine(cfg.getInt("status.attempts.pos", 0), fmt::format("Attempt {}", m_attempts));
        }

        // 11. Jumps
        if (cfg.getBool("status.jumps", false)) {
            appendLine(cfg.getInt("status.jumps.pos", 0), fmt::format("Jumps: {}", m_jumps));
        }

        // 12. Level Time
        if (cfg.getBool("status.level_time", false)) {
            appendLine(cfg.getInt("status.level_time.pos", 0), fmt::format("Time: {:.2f}s", m_attemptTime));
        }

        // 13. Session Time
        if (cfg.getBool("status.session_time", false)) {
            int sec = static_cast<int>(rt.sessionStartTime);
            int mins = (sec / 60) % 60;
            int hrs = sec / 3600;
            appendLine(cfg.getInt("status.session_time.pos", 0), fmt::format("Session: {:02d}:{:02d}:{:02d}", hrs, mins, sec % 60));
        }

        // 14. Clock
        if (cfg.getBool("status.clock", false)) {
            auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            std::tm tmBuf{};
#if defined(_WIN32)
            localtime_s(&tmBuf, &now);
#else
            localtime_r(&now, &tmBuf);
#endif
            std::ostringstream oss;
            if (cfg.getBool("status.clock.24h", true)) {
                oss << std::put_time(&tmBuf, "%H:%M:%S");
            } else {
                oss << std::put_time(&tmBuf, "%I:%M:%S %p");
            }
            appendLine(cfg.getInt("status.clock.pos", 1), oss.str());
        }

        // 15. Frame Counter
        if (cfg.getBool("status.frame_counter", false)) {
            appendLine(cfg.getInt("status.frame_counter.pos", 0), fmt::format("Frame: {}", rt.totalFrames));
        }

        // 16. Position
        if (cfg.getBool("status.position", false) && m_player1) {
            appendLine(
                cfg.getInt("status.position.pos", 0),
                fmt::format("X: {:.1f} Y: {:.1f}", m_player1->getPositionX(), m_player1->getPositionY())
            );
        }

        // 17. Velocity
        if (cfg.getBool("status.velocity", false) && m_player1) {
            appendLine(
                cfg.getInt("status.velocity.pos", 0),
                fmt::format("Vel Y: {:.2f}", m_player1->m_yVelocity)
            );
        }

        // 18. Dead
        if (cfg.getBool("status.dead", false) && rt.isDead) {
            appendLine(cfg.getInt("status.dead.pos", 0), "Dead");
        }

        // 19. Replay State
        if (cfg.getBool("status.replay", false)) {
            int rState = cfg.getInt("replay.state", 0);
            const char* sName = (rState == 1) ? "Recording" : (rState == 2 ? "Playing" : "Idle");
            appendLine(
                cfg.getInt("status.replay.pos", 3),
                fmt::format("Replay: {} ({} inputs)", sName, rt.replayEvents.size())
            );
        }

        for (int i = 0; i < 6; ++i) {
            if (auto* lbl = m_fields->m_anchorLabels[i]) {
                lbl->setScale(scale);
                lbl->setOpacity(opacity);
                lbl->setString(lines[i].c_str());
                lbl->setVisible(!lines[i].empty());
            }
        }
    }
};

} // namespace axis::hacks
