#include "Hacks.hpp"
#include "../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks {

// Matches Menu.cpp: 0 = Big Font, 1 = Chat Font, 2 = Gold Font
static const char* getFontFile(int fontIdx) {
    switch (fontIdx) {
        case 0: return "bigFont.fnt";
        case 2: return "goldFont.fnt";
        default: return "chatFont.fnt";
    }
}

static float getFontBaseScale(int fontIdx) {
    switch (fontIdx) {
        case 0: return 0.34f; // bigFont.fnt is much larger natively
        case 2: return 0.38f; // goldFont.fnt
        default: return 0.60f; // chatFont.fnt
    }
}

static void replaceAllInPlace(std::string& str, std::string_view from, std::string_view to) {
    if (from.empty()) return;
    size_t pos = 0;
    while ((pos = str.find(from, pos)) != std::string::npos) {
        str.replace(pos, from.size(), to);
        pos += to.size();
    }
}

class $modify(AxisStatusHUDPlayLayer, PlayLayer) {
    struct Fields {
        CCNode* m_hudContainer = nullptr;
        std::array<CCLabelBMFont*, 6> m_anchorLabels = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
        std::array<std::string, 6> m_lastStrings;
        int m_lastFontIdx = -1;
        float m_lastScale = -1.0f;
        GLubyte m_lastOpacity = 255;
        bool m_hasAppliedStyle = false;
    };

    void ensureHUDNodes() {
        if (!m_uiLayer) return;
        int fontIdx = std::clamp(Config::get().getInt("status.font", 1), 0, 2);

        if (m_fields->m_hudContainer && m_fields->m_lastFontIdx == fontIdx) {
            return;
        }
        if (m_fields->m_hudContainer) {
            m_fields->m_hudContainer->removeFromParent();
            m_fields->m_hudContainer = nullptr;
        }

        m_fields->m_lastFontIdx = fontIdx;
        m_fields->m_hasAppliedStyle = false;
        for (auto& s : m_fields->m_lastStrings) s.clear();

        auto* container = CCNode::create();
        container->setID("axis-status-hud"_spr);
        m_uiLayer->addChild(container, 999);
        m_fields->m_hudContainer = container;

        const char* fontFile = getFontFile(fontIdx);
        auto winSize = CCDirector::sharedDirector()->getWinSize();

        // Matches Menu.cpp positions:
        // 0: Top-left, 1: Top-right, 2: Bottom-left, 3: Bottom-right, 4: Top-centre, 5: Bottom-centre
        for (int i = 0; i < 6; ++i) {
            auto* lbl = CCLabelBMFont::create("", fontFile);
            if (!lbl) continue;

            switch (i) {
                case 0: // Top-left
                    lbl->setAnchorPoint({0.0f, 1.0f});
                    lbl->setPosition({6.0f, winSize.height - 6.0f});
                    lbl->setAlignment(kCCTextAlignmentLeft);
                    break;
                case 1: // Top-right
                    lbl->setAnchorPoint({1.0f, 1.0f});
                    lbl->setPosition({winSize.width - 6.0f, winSize.height - 6.0f});
                    lbl->setAlignment(kCCTextAlignmentRight);
                    break;
                case 2: // Bottom-left
                    lbl->setAnchorPoint({0.0f, 0.0f});
                    lbl->setPosition({6.0f, 6.0f});
                    lbl->setAlignment(kCCTextAlignmentLeft);
                    break;
                case 3: // Bottom-right
                    lbl->setAnchorPoint({1.0f, 0.0f});
                    lbl->setPosition({winSize.width - 6.0f, 6.0f});
                    lbl->setAlignment(kCCTextAlignmentRight);
                    break;
                case 4: // Top-centre
                    lbl->setAnchorPoint({0.5f, 1.0f});
                    lbl->setPosition({winSize.width * 0.5f, winSize.height - 6.0f});
                    lbl->setAlignment(kCCTextAlignmentCenter);
                    break;
                case 5: // Bottom-centre
                    lbl->setAnchorPoint({0.5f, 0.0f});
                    lbl->setPosition({winSize.width * 0.5f, 6.0f});
                    lbl->setAlignment(kCCTextAlignmentCenter);
                    break;
            }
            lbl->setVisible(false);
            container->addChild(lbl);
            m_fields->m_anchorLabels[i] = lbl;
        }
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        ensureHUDNodes();
        if (!m_fields->m_hudContainer) return;

        auto& cfg = Config::get();

        // Honor status.hide
        if (cfg.getBool("status.hide", false)) {
            if (m_fields->m_hudContainer->isVisible()) {
                m_fields->m_hudContainer->setVisible(false);
            }
            return;
        }
        if (!m_fields->m_hudContainer->isVisible()) {
            m_fields->m_hudContainer->setVisible(true);
        }

        auto& rt = getRuntimeState();
        int fontIdx = std::clamp(cfg.getInt("status.font", 1), 0, 2);

        float opacityF = std::clamp(cfg.getFloat("status.opacity", 1.0f), 0.05f, 1.0f);
        GLubyte opacity = static_cast<GLubyte>(opacityF * 255.0f);
        float scale = std::clamp(cfg.getFloat("status.scale", 1.0f), 0.2f, 3.0f) * getFontBaseScale(fontIdx);

        std::array<std::string, 6> lines;
        auto appendLine = [&lines](int pos, std::string const& text) {
            if (text.empty()) return;
            int idx = std::clamp(pos, 0, 5);
            if (!lines[idx].empty()) lines[idx] += "\n";
            lines[idx] += text;
        };

        float curPct = this->getCurrentPercent();
        int curCPS = getCurrentCPS();
        float measuredFPS = getMeasuredFPS();

        // 1. Message
        if (cfg.getBool("status.message", false)) {
            std::string msg = cfg.getString("status.message.text", "Axis");
            appendLine(cfg.getInt("status.message.pos", 0), msg);
        }

        // 2. Testmode
        if (cfg.getBool("status.testmode", false) && m_isTestMode) {
            appendLine(cfg.getInt("status.testmode.pos", 0), "Testmode");
        }

        // 3. Cheat Indicator
        if (cfg.getBool("status.cheat_indicator", false)) {
            bool cheating = cfg.isFlaggedCheatActive();
            bool tripped = cfg.hasAttemptCheated() || rt.trippedSafeMode;
            bool hideLegit = cfg.getBool("status.cheat_indicator.hide_legit", false);
            if (cheating || tripped || !hideLegit) {
                const char* statusStr = cheating ? "Cheating" : (tripped ? "Safe Mode" : "Legit");
                appendLine(cfg.getInt("status.cheat_indicator.pos", 0), statusStr);
            }
        }

        // 4. FPS Counter (real measured FPS)
        if (cfg.getBool("status.fps", false)) {
            bool units = cfg.getBool("status.fps.units", true);
            appendLine(
                cfg.getInt("status.fps.pos", 0),
                units ? fmt::format("{:.0f} FPS", measuredFPS) : fmt::format("{:.0f}", measuredFPS)
            );
        }

        // 5. CPS Counter (Mega Hack v9.1.3 style: cur/max/total CPS)
        if (cfg.getBool("status.cps", false)) {
            bool showMax = cfg.getBool("status.cps.max", true);
            bool showTotal = cfg.getBool("status.cps.total", true);
            bool units = cfg.getBool("status.cps.units", true);
            std::string cpsStr = fmt::format("{}", curCPS);
            if (showMax) cpsStr += fmt::format("/{}", rt.maxCPS);
            if (showTotal) cpsStr += fmt::format("/{}", rt.totalClicks);
            if (units) cpsStr += " CPS";
            appendLine(cfg.getInt("status.cps.pos", 0), cpsStr);
        }

        // 6. Percentage
        if (cfg.getBool("status.percentage", false)) {
            bool units = cfg.getBool("status.percentage.units", true);
            appendLine(
                cfg.getInt("status.percentage.pos", 0),
                units ? fmt::format("{:.2f}%", curPct) : fmt::format("{:.2f}", curPct)
            );
        }

        // 7. Noclip Deaths
        if (cfg.getBool("status.noclip_deaths", false)) {
            bool units = cfg.getBool("status.noclip_deaths.units", true);
            appendLine(
                cfg.getInt("status.noclip_deaths.pos", 0),
                units ? fmt::format("{} DEATHS", rt.noclipDeaths) : fmt::format("{}", rt.noclipDeaths)
            );
        }

        // 8. Best Run
        if (cfg.getBool("status.best_run", false)) {
            bool accurate = cfg.getBool("status.best_run.accurate", true);
            bool onlyCurrent = cfg.getBool("status.best_run.only_current", false);
            bool units = cfg.getBool("status.best_run.units", true);
            float startPct = rt.bestRunStart;
            float endPct = rt.bestRunEnd;
            if (!onlyCurrent || std::abs(startPct - rt.currentRunStart) < 0.5f) {
                std::string runStr;
                const char* pctSym = units ? "%" : "";
                if (accurate) {
                    if (startPct < 0.01f) {
                        runStr = fmt::format("Best Run: {:.2f}{}", endPct, pctSym);
                    } else {
                        runStr = fmt::format("Best Run: {:.2f}{} - {:.2f}{}", startPct, pctSym, endPct, pctSym);
                    }
                } else {
                    int sI = static_cast<int>(startPct);
                    int eI = static_cast<int>(endPct);
                    if (sI == 0) {
                        runStr = fmt::format("Best Run: {}{}", eI, pctSym);
                    } else {
                        runStr = fmt::format("Best Run: {}{} - {}{}", sI, pctSym, eI, pctSym);
                    }
                }
                appendLine(cfg.getInt("status.best_run.pos", 0), runStr);
            }
        }

        // 9. Noclip Accuracy
        if (cfg.getBool("status.noclip_accuracy", false)) {
            bool prefix = cfg.getBool("status.noclip_accuracy.prefix", true);
            bool units = cfg.getBool("status.noclip_accuracy.units", true);
            appendLine(
                cfg.getInt("status.noclip_accuracy.pos", 0),
                fmt::format("{}{:.2f}{}", prefix ? "Accuracy: " : "", rt.noclipAccuracy, units ? "%" : "")
            );
        }

        // 10. Attempts
        if (cfg.getBool("status.attempts", false)) {
            bool units = cfg.getBool("status.attempts.units", true);
            appendLine(
                cfg.getInt("status.attempts.pos", 0),
                units ? fmt::format("Attempt {}", m_attempts) : fmt::format("{}", m_attempts)
            );
        }

        // 11. Jumps
        if (cfg.getBool("status.jumps", false)) {
            bool units = cfg.getBool("status.jumps.units", true);
            appendLine(
                cfg.getInt("status.jumps.pos", 0),
                units ? fmt::format("Jumps: {}", m_jumps) : fmt::format("{}", m_jumps)
            );
        }

        // 12. Level Time
        if (cfg.getBool("status.level_time", false)) {
            bool units = cfg.getBool("status.level_time.units", true);
            appendLine(
                cfg.getInt("status.level_time.pos", 0),
                units ? fmt::format("{:.2f}s", m_attemptTime) : fmt::format("{:.2f}", m_attemptTime)
            );
        }

        // 13. Session Time
        if (cfg.getBool("status.session_time", false)) {
            int sec = static_cast<int>(rt.sessionStartTime);
            int mins = (sec / 60) % 60;
            int hrs = sec / 3600;
            appendLine(
                cfg.getInt("status.session_time.pos", 0),
                fmt::format("{:02d}:{:02d}:{:02d}", hrs, mins, sec % 60)
            );
        }

        // 14. Clock (matches Menu.cpp key status.clock.twelve_hour)
        if (cfg.getBool("status.clock", false)) {
            auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            std::tm tmBuf{};
#if defined(_WIN32)
            localtime_s(&tmBuf, &now);
#else
            localtime_r(&now, &tmBuf);
#endif
            std::ostringstream oss;
            if (cfg.getBool("status.clock.twelve_hour", false)) {
                oss << std::put_time(&tmBuf, "%I:%M:%S %p");
            } else {
                oss << std::put_time(&tmBuf, "%H:%M:%S");
            }
            appendLine(cfg.getInt("status.clock.pos", 1), oss.str());
        }

        // 15. Frame Counter (matches Menu.cpp key status.frame)
        if (cfg.getBool("status.frame", false)) {
            bool units = cfg.getBool("status.frame.units", true);
            appendLine(
                cfg.getInt("status.frame.pos", 0),
                units ? fmt::format("Frame: {}", rt.totalFrames) : fmt::format("{}", rt.totalFrames)
            );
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

        // 19. Replay State (matches Menu.cpp key status.replay_state)
        if (cfg.getBool("status.replay_state", false)) {
            int rState = cfg.fast().replayState;
            const char* sName = (rState == 1) ? "Recording" : (rState == 2 ? "Playing" : "Idle");
            appendLine(
                cfg.getInt("status.replay_state.pos", 3),
                fmt::format("Replay: {} ({})", sName, rt.replayEvents.size())
            );
        }

        // Custom Field Formatting lines (status.field.1 .. status.field.24)
        for (int i = 1; i <= 24; ++i) {
            std::string key = fmt::format("status.field.{}", i);
            std::string tmpl = cfg.getString(key, "");
            if (tmpl.empty()) continue;
            replaceAllInPlace(tmpl, "{fps}", fmt::format("{:.0f}", measuredFPS));
            replaceAllInPlace(tmpl, "{cps}", fmt::format("{}", curCPS));
            replaceAllInPlace(tmpl, "{max_cps}", fmt::format("{}", rt.maxCPS));
            replaceAllInPlace(tmpl, "{clicks}", fmt::format("{}", rt.totalClicks));
            replaceAllInPlace(tmpl, "{percent}", fmt::format("{:.2f}", curPct));
            replaceAllInPlace(tmpl, "{attempts}", fmt::format("{}", m_attempts));
            replaceAllInPlace(tmpl, "{jumps}", fmt::format("{}", m_jumps));
            replaceAllInPlace(tmpl, "{deaths}", fmt::format("{}", rt.noclipDeaths));
            replaceAllInPlace(tmpl, "{accuracy}", fmt::format("{:.2f}", rt.noclipAccuracy));
            replaceAllInPlace(tmpl, "{frame}", fmt::format("{}", rt.totalFrames));
            appendLine(0, tmpl);
        }

        // Diff-only label updates (prevents rebuilding CCLabelBMFont glyphs every frame!)
        bool styleChanged = !m_fields->m_hasAppliedStyle ||
                            std::abs(scale - m_fields->m_lastScale) > 0.0005f ||
                            opacity != m_fields->m_lastOpacity;

        for (int i = 0; i < 6; ++i) {
            auto* lbl = m_fields->m_anchorLabels[i];
            if (!lbl) continue;

            if (styleChanged) {
                lbl->setScale(scale);
                lbl->setOpacity(opacity);
            }

            if (lines[i] != m_fields->m_lastStrings[i]) {
                m_fields->m_lastStrings[i] = lines[i];
                if (!lines[i].empty()) {
                    lbl->setString(lines[i].c_str());
                    lbl->setVisible(true);
                } else {
                    lbl->setVisible(false);
                }
            }
        }

        m_fields->m_lastScale = scale;
        m_fields->m_lastOpacity = opacity;
        m_fields->m_hasAppliedStyle = true;
    }
};

} // namespace axis::hacks
