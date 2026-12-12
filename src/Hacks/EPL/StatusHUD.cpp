// SPDX-License-Identifier: EPL-2.0
// Copyright (c) EclipseMenu contributors (https://git.eclipse.menu/EclipseMenu/EclipseMenu)
// Derived from EclipseMenu: https://git.eclipse.menu/EclipseMenu/EclipseMenu/src/branch/main/src/hacks/Labels/LabelContainer.cpp
// Modifications for Axis: manual Cocos2d anchor-node vertical stacking replacing geode::AxisLayout, 20 Axis status label slots, FPS/CPS/Noclip tracking, and Axis cap-height font scaling.

#include "../Hacks.hpp"
#include "../../Core/Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;

namespace axis::hacks {

// Matches Menu.cpp / MobileUI.cpp: 0 = Big Font, 1 = Chat Font, 2 = Gold Font
static const char* getFontFile(int fontIdx) {
    switch (fontIdx) {
        case 1: return "chatFont.fnt";
        case 2: return "goldFont.fnt";
        default: return "bigFont.fnt";
    }
}

static cocos2d::CCPoint getAnchorPointForIndex(int idx) {
    // 0: Top-left, 1: Top-right, 2: Bottom-left, 3: Bottom-right, 4: Top-centre,
    // 5: Bottom-centre, 6: Center-left, 7: Center-right, 8: Centre
    switch (idx) {
        case 0: return {0.0f, 1.0f};
        case 1: return {1.0f, 1.0f};
        case 2: return {0.0f, 0.0f};
        case 3: return {1.0f, 0.0f};
        case 4: return {0.5f, 1.0f};
        case 5: return {0.5f, 0.0f};
        case 6: return {0.0f, 0.5f};
        case 7: return {1.0f, 0.5f};
        case 8: return {0.5f, 0.5f};
        default: return {0.0f, 1.0f};
    }
}

static int getAlignmentForAnchor(cocos2d::CCPoint anchor) {
    if (anchor.x <= 0.01f) return kCCTextAlignmentLeft;
    if (anchor.x >= 0.99f) return kCCTextAlignmentRight;
    return kCCTextAlignmentCenter;
}

static void replaceAllInPlace(std::string& str, std::string_view from, std::string_view to) {
    if (from.empty()) return;
    size_t pos = 0;
    while ((pos = str.find(from, pos)) != std::string::npos) {
        str.replace(pos, from.size(), to);
        pos += to.size();
    }
}

// Replicates Eclipse LabelContainer sorted vertical stacking
static void sortAnchorChildren(CCNode* anchorNode, CCPoint anchorPt) {
    if (!anchorNode) return;
    auto* children = anchorNode->getChildren();
    if (!children) return;

    std::vector<CCNode*> ordered;
    ordered.reserve(children->count());
    float totalHeight = 0.0f;
    for (unsigned int i = 0; i < children->count(); ++i) {
        auto* n = static_cast<CCNode*>(children->objectAtIndex(i));
        if (!n || !n->isVisible()) continue;
        ordered.push_back(n);
        totalHeight += n->boundingBox().size.height;
    }

    std::stable_sort(ordered.begin(), ordered.end(), [](CCNode* a, CCNode* b) {
        return a->getTag() < b->getTag();
    });

    float y = 0.0f;
    float modX = (anchorPt.x <= 0.01f) ? 0.5f : (anchorPt.x >= 0.99f ? -0.5f : 0.0f);

    for (auto* n : ordered) {
        auto bb = n->boundingBox();
        float h = bb.size.height;
        n->setPositionX(bb.size.width * modX);

        if (anchorPt.y <= 0.01f) {
            n->setPositionY(totalHeight - y - h * 0.5f);
        } else if (anchorPt.y < 0.99f) {
            n->setPositionY((totalHeight * 0.5f) - y - h * 0.5f);
        } else {
            n->setPositionY(-y - h * 0.5f);
        }

        y += h;
    }
}

// The game draws its own "Testmode" text when playing from a StartPos. As soon
// as any Axis HUD label is visible, that native text must disappear completely
// so it never overlaps / duplicates the Axis Testmode label.
//
// This is a CONTENT check, not a "hide this label" check: a label is only ever
// touched while its own text is exactly "testmode" (case-insensitive, outer
// whitespace ignored). Attempts, percentage, status text, etc. are left alone,
// and a hidden label is restored as soon as its text changes.
static bool isTestModeText(char const* text) {
    if (!text) return false;
    std::string_view value(text);
    auto isSpace = [](char c) {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    };
    while (!value.empty() && isSpace(value.front())) value.remove_prefix(1);
    while (!value.empty() && isSpace(value.back())) value.remove_suffix(1);

    static constexpr std::string_view kTestMode = "testmode";
    if (value.size() != kTestMode.size()) return false;
    for (size_t i = 0; i < kTestMode.size(); ++i) {
        if (static_cast<char>(std::tolower(static_cast<unsigned char>(value[i]))) != kTestMode[i]) {
            return false;
        }
    }
    return true;
}

class $modify(AxisStatusHUDPlayLayer, PlayLayer) {
    static constexpr int kSlotCount = 20;

    static constexpr std::array<const char*, kSlotCount> kSlotKeys = {
        "status.cheat_indicator",
        "status.fps",
        "status.cps",
        "status.noclip_accuracy",
        "status.noclip_deaths",
        "status.percentage",
        "status.attempts",
        "status.best_run",
        "status.session_time",
        "status.clock",
        "status.testmode",
        "status.message",
        "status.jumps",
        "status.level_time",
        "status.frame",
        "status.position",
        "status.velocity",
        "status.dead",
        "status.replay_state",
        "status.custom_fields"
    };

    struct SlotState {
        CCLabelBMFont* label = nullptr;
        int anchorIdx = -1;
        int order = -999;
        int alignMode = -1;
        bool visible = false;
        bool styleApplied = false;
        float appliedScale = -1.0f;
        GLubyte appliedOpacity = 0;
        std::string text;
        ccColor3B color{255, 255, 255};
        bool isDot = false;
    };

    struct Fields {
        Ref<CCNode> m_hudContainer = nullptr;
        Ref<CCLabelBMFont> m_recordingLabel = nullptr;
        std::array<CCNode*, 9> m_anchors{};
        std::array<SlotState, kSlotCount> m_slots{};
        float m_normScale = 0.42f;
        int m_lastFontIdx = -1;
        float m_lastScale = -1.0f;
        GLubyte m_lastOpacity = 255;
        bool m_hasAppliedStyle = false;
        CCSize m_lastWinSize{};
        // Set when a window resize moved the nine anchors: every group must be
        // re-stacked on the next pass, not only the groups the value diffs touch.
        bool m_layoutDirty = false;

        struct HiddenTestModeLabel {
            Ref<CCLabelBMFont> label = nullptr;
            bool wasVisible = true;
        };
        std::vector<HiddenTestModeLabel> m_hiddenTestModeLabels;
    };

    void ensureHUDNodes() {
        if (!m_uiLayer) return;
        int fontIdx = std::clamp(Config::get().getInt("status.font", 0), 0, 2);
        auto winSize = CCDirector::sharedDirector()->getWinSize();

        if (m_fields->m_hudContainer && m_fields->m_hudContainer->getParent() == m_uiLayer && m_fields->m_lastFontIdx == fontIdx) {
            // The HUD used to be laid out exactly once. After a resolution, fullscreen
            // or split-screen change the container kept the old window size, so every
            // anchor stayed at the old edge and the labels sat off centre or off
            // screen. Reflow the same nodes (no rebuild, so the slots keep their
            // state) and re-stack every group on the next pass.
            if (m_fields->m_lastWinSize.width != winSize.width ||
                m_fields->m_lastWinSize.height != winSize.height) {
                m_fields->m_lastWinSize = winSize;
                constexpr float kSafe = 4.0f;
                CCSize containerSize{
                    std::max(100.0f, winSize.width - kSafe * 2.0f),
                    std::max(100.0f, winSize.height - kSafe * 2.0f)
                };
                m_fields->m_hudContainer->setContentSize(containerSize);
                for (int a = 0; a < 9; ++a) {
                    auto pt = getAnchorPointForIndex(a);
                    if (m_fields->m_anchors[a]) {
                        m_fields->m_anchors[a]->setPosition(
                            {containerSize.width * pt.x, containerSize.height * pt.y});
                    }
                }
                if (m_fields->m_recordingLabel) {
                    m_fields->m_recordingLabel->setPosition({winSize.width - 6.5f, 12.0f});
                }
                // Same normalisation the first layout uses, re-derived for the new
                // height so the labels keep their ~4.2% of the scene height.
                if (auto* probe = CCLabelBMFont::create("L", getFontFile(fontIdx))) {
                    float const lh = probe->getContentHeight();
                    if (lh > 1.0f) {
                        float const targetPtHeight = std::clamp(winSize.height * 0.042f, 12.0f, 16.0f);
                        m_fields->m_normScale = targetPtHeight / lh;
                    }
                }
                m_fields->m_layoutDirty = true;
            }
            return;
        }
        if (m_fields->m_hudContainer) {
            m_fields->m_hudContainer->removeFromParent();
            m_fields->m_hudContainer = nullptr;
        }
        if (m_fields->m_recordingLabel && m_fields->m_recordingLabel->getParent() != m_uiLayer) {
            m_fields->m_recordingLabel->removeFromParent();
            m_fields->m_recordingLabel = nullptr;
        }

        m_fields->m_lastFontIdx = fontIdx;
        m_fields->m_hasAppliedStyle = false;

        // Safe-zone inset matching Eclipse LabelContainer edge margin
        constexpr float kSafeMargin = 4.0f;
        m_fields->m_lastWinSize = winSize;
        CCSize containerSize{
            std::max(100.0f, winSize.width - kSafeMargin * 2.0f),
            std::max(100.0f, winSize.height - kSafeMargin * 2.0f)
        };

        auto* container = CCNode::create();
        container->setID("axis-status-hud"_spr);
        container->setContentSize(containerSize);
        container->setPosition({kSafeMargin, kSafeMargin});
        m_uiLayer->addChild(container, 999);
        m_fields->m_hudContainer = container;

        for (int a = 0; a < 9; ++a) {
            auto pt = getAnchorPointForIndex(a);
            auto* anchorNode = CCNode::create();
            anchorNode->setAnchorPoint(pt);
            anchorNode->setPosition({containerSize.width * pt.x, containerSize.height * pt.y});
            container->addChild(anchorNode);
            m_fields->m_anchors[a] = anchorNode;
        }

        if (!m_fields->m_recordingLabel) {
            if (auto* recLbl = CCLabelBMFont::create("Recording", "chatFont.fnt")) {
                recLbl->setID("axis-recording-indicator"_spr);
                recLbl->setAnchorPoint({1.0f, 0.5f});
                recLbl->setPosition({winSize.width - 6.5f, 12.0f});
                recLbl->setScale(0.625f);
                recLbl->setOpacity(160);
                recLbl->setColor({255, 255, 255});
                recLbl->setVisible(false);
                m_uiLayer->addChild(recLbl, 1001);
                m_fields->m_recordingLabel = recLbl;
            }
        }

        const char* fontFile = getFontFile(fontIdx);

        // Normalize font height to ~4.2% of logical scene height (clamped 12..16 pt) so all 3 GD fonts stay readable across resolutions
        float targetPtHeight = std::clamp(winSize.height * 0.042f, 12.0f, 16.0f);
        float normScale = 0.42f;
        if (auto* probe = CCLabelBMFont::create("L", fontFile)) {
            float lh = probe->getContentHeight();
            if (lh > 1.0f) {
                normScale = targetPtHeight / lh;
            }
        }
        m_fields->m_normScale = normScale;

        auto& cfg = Config::get();
        // A saved status.scale of 2-3x used to render labels at 30-50% of the screen
        // height. The user slider still has its full range, but the effective scale is
        // capped so no label can ever take over the screen again.
        float maxRenderedPt = std::max(11.0f, winSize.height * 0.075f);
        float maxUserScale = std::clamp(maxRenderedPt / std::max(1.0f, targetPtHeight), 0.2f, 3.0f);
        float initBaseScale = normScale * std::clamp(cfg.getFloat("status.scale", 1.0f), 0.2f, maxUserScale);
        GLubyte initOpacity = static_cast<GLubyte>(std::clamp(cfg.getFloat("status.opacity", 1.0f), 0.05f, 1.0f) * 255.0f);

        for (int s = 0; s < kSlotCount; ++s) {
            auto* lbl = CCLabelBMFont::create("", fontFile);
            if (!lbl) continue;
            lbl->setAnchorPoint({0.5f, 0.5f});
            lbl->setScale(initBaseScale);
            lbl->setOpacity(initOpacity);
            lbl->setVisible(false);
            m_fields->m_anchors[0]->addChild(lbl);

            m_fields->m_slots[s] = SlotState{};
            m_fields->m_slots[s].label = lbl;
            m_fields->m_slots[s].anchorIdx = 0;
            m_fields->m_slots[s].visible = false;
        }
    }

    void syncNativeTestModeLabel(bool hide) {
        auto& hidden = m_fields->m_hiddenTestModeLabels;

        // Re-evaluate every hidden node first. Restore it immediately when it
        // was repurposed for another text (attempts, percentage, ...), was
        // detached, or Axis labels are no longer shown.
        for (auto it = hidden.begin(); it != hidden.end(); ) {
            auto* label = static_cast<CCLabelBMFont*>(it->label);
            bool attached = label && label->getParent();
            bool stillTestmode = attached && isTestModeText(label->getString());
            if (!attached || !hide || !stillTestmode) {
                if (attached) label->setVisible(it->wasVisible);
                it = hidden.erase(it);
            } else {
                if (label->isVisible()) label->setVisible(false);
                ++it;
            }
        }

        if (!hide) return;

        auto alreadyHidden = [&](CCLabelBMFont* label) {
            for (auto& entry : hidden) {
                if (static_cast<CCLabelBMFont*>(entry.label) == label) return true;
            }
            return false;
        };
        auto consider = [&](CCLabelBMFont* label) {
            if (!label || !label->getParent() || !isTestModeText(label->getString())) return;
            if (alreadyHidden(label)) return;

            Fields::HiddenTestModeLabel entry;
            entry.label = label;
            entry.wasVisible = label->isVisible();
            label->setVisible(false);
            hidden.push_back(entry);
        };

        // Known PlayLayer HUD labels: only hidden when their own text is
        // "testmode". m_infoLabel keeps showing the attempt counter otherwise.
        consider(m_statusLabel);
        consider(m_infoLabel);

        // Fallback for a separate native label added directly to the layer or
        // UILayer. Never recurse into the object graph, and never touch the
        // Axis HUD container.
        auto scan = [&](CCNode* root) {
            if (!root) return;
            auto* children = root->getChildren();
            if (!children) return;
            for (unsigned int i = 0; i < children->count(); ++i) {
                auto* child = static_cast<CCNode*>(children->objectAtIndex(i));
                if (!child || child == m_fields->m_hudContainer) continue;
                consider(typeinfo_cast<CCLabelBMFont*>(child));
            }
        };
        scan(this);
        if (m_uiLayer) scan(m_uiLayer);
    }

    void postUpdate(float dt) {
        if (isPhysicsTpsHiddenSubstep()) {
            return;
        }
        if (float rdt = getPhysicsTpsRealDelta(); rdt > 0.0f) {
            dt = rdt;
        }
        PlayLayer::postUpdate(dt);

        ensureHUDNodes();
        if (!m_fields->m_hudContainer) {
            syncNativeTestModeLabel(false);
            return;
        }

        auto& cfg = Config::get();

        if (m_fields->m_recordingLabel) {
            bool showRec = (cfg.fast().replayState == 1) && !cfg.getBool("status.hide_recording_label", false);
            if (m_fields->m_recordingLabel->isVisible() != showRec) {
                m_fields->m_recordingLabel->setVisible(showRec);
            }
        }

        if (cfg.getBool("status.hide", false)) {
            if (m_fields->m_hudContainer->isVisible()) {
                m_fields->m_hudContainer->setVisible(false);
            }
            syncNativeTestModeLabel(false);
            return;
        }
        if (!m_fields->m_hudContainer->isVisible()) {
            m_fields->m_hudContainer->setVisible(true);
        }

        auto& rt = getRuntimeState();
        auto winSz = CCDirector::sharedDirector()->getWinSize();
        float maxRenderedPt = std::max(11.0f, winSz.height * 0.075f);
        float targetPtHeight = std::clamp(winSz.height * 0.042f, 12.0f, 16.0f);
        float maxUserScale = std::clamp(maxRenderedPt / targetPtHeight, 0.2f, 3.0f);
        float userScale = std::clamp(cfg.getFloat("status.scale", 1.0f), 0.2f, maxUserScale);
        float baseScale = m_fields->m_normScale * userScale;
        float opacityF = std::clamp(cfg.getFloat("status.opacity", 1.0f), 0.05f, 1.0f);
        GLubyte opacity = static_cast<GLubyte>(opacityF * 255.0f);

        bool styleChanged = !m_fields->m_hasAppliedStyle ||
                            std::abs(baseScale - m_fields->m_lastScale) > 0.0005f ||
                            opacity != m_fields->m_lastOpacity;

        struct DesiredSlot {
            bool active = false;
            int anchor = 0;
            std::string text;
            ccColor3B color{255, 255, 255};
            bool isDot = false;
        };
        std::array<DesiredSlot, kSlotCount> desired{};

        float curPct = this->getCurrentPercent();
        int curCPS = getCurrentCPS();
        float measuredFPS = getMeasuredFPS();
        bool noclipEnabled = cfg.fast().noclip;

        // 0: Cheat Indicator (colored dot '.')
        if (cfg.getBool("status.cheat_indicator", false)) {
            bool cheating = cfg.isFlaggedCheatActive();
            bool tripped = cfg.hasAttemptCheated() || rt.trippedSafeMode;
            bool hideLegit = cfg.getBool("status.cheat_indicator.hide_legit", false);
            if (cheating || tripped || !hideLegit) {
                desired[0].active = true;
                desired[0].anchor = std::clamp(cfg.getInt("status.cheat_indicator.pos", 0), 0, 8);
                desired[0].text = ".";
                desired[0].isDot = true;
                if (cheating) desired[0].color = {255, 65, 85};
                else if (tripped) desired[0].color = {255, 175, 55};
                else desired[0].color = {85, 255, 110};
            }
        }

        // 1: FPS Counter
        if (cfg.getBool("status.fps", false)) {
            bool units = cfg.getBool("status.fps.units", true);
            desired[1].active = true;
            desired[1].anchor = std::clamp(cfg.getInt("status.fps.pos", 0), 0, 8);
            desired[1].text = units ? fmt::format("{:.0f} FPS", measuredFPS) : fmt::format("{:.0f}", measuredFPS);
        }

        // 2: CPS Counter
        if (cfg.getBool("status.cps", false)) {
            bool showMax = cfg.getBool("status.cps.max", false);
            bool showTotal = cfg.getBool("status.cps.total", false);
            bool units = cfg.getBool("status.cps.units", true);
            std::string cpsStr = fmt::format("{}", curCPS);
            if (showMax) cpsStr += fmt::format("/{}", rt.maxCPS);
            if (showTotal) cpsStr += fmt::format("/{}", rt.totalClicks);
            if (units) cpsStr += " CPS";
            desired[2].active = true;
            desired[2].anchor = std::clamp(cfg.getInt("status.cps.pos", 0), 0, 8);
            desired[2].text = std::move(cpsStr);
            if (isClickHighlightActive()) {
                desired[2].color = {0, 255, 0};
            }
        }

        // 3: Noclip Accuracy
        if (cfg.getBool("status.noclip_accuracy", false) &&
            (!cfg.getBool("status.noclip_accuracy.noclip_only", true) || noclipEnabled)) {
            bool prefix = cfg.getBool("status.noclip_accuracy.prefix", false);
            bool units = cfg.getBool("status.noclip_accuracy.units", true);
            desired[3].active = true;
            desired[3].anchor = std::clamp(cfg.getInt("status.noclip_accuracy.pos", 0), 0, 8);
            desired[3].text = fmt::format("{}{:.2f}{}", prefix ? "Accuracy: " : "", rt.noclipAccuracy, units ? "%" : "");
            if (rt.noclipCollidingNow) desired[3].color = {255, 48, 48};
        }

        // 4: Noclip Deaths
        if (cfg.getBool("status.noclip_deaths", false) &&
            (!cfg.getBool("status.noclip_deaths.noclip_only", true) || noclipEnabled)) {
            bool units = cfg.getBool("status.noclip_deaths.units", true);
            desired[4].active = true;
            desired[4].anchor = std::clamp(cfg.getInt("status.noclip_deaths.pos", 0), 0, 8);
            if (units) {
                desired[4].text = fmt::format("{} Death{}", rt.noclipDeaths, rt.noclipDeaths == 1 ? "" : "s");
            } else {
                desired[4].text = fmt::format("{}", rt.noclipDeaths);
            }
            if (rt.noclipCollidingNow) desired[4].color = {255, 48, 48};
        }

        // 5: Percentage
        if (cfg.getBool("status.percentage", false)) {
            bool units = cfg.getBool("status.percentage.units", true);
            desired[5].active = true;
            desired[5].anchor = std::clamp(cfg.getInt("status.percentage.pos", 0), 0, 8);
            desired[5].text = units ? fmt::format("{:.2f}%", curPct) : fmt::format("{:.2f}", curPct);
        }

        // 6: Attempts
        if (cfg.getBool("status.attempts", false)) {
            bool units = cfg.getBool("status.attempts.units", true);
            desired[6].active = true;
            desired[6].anchor = std::clamp(cfg.getInt("status.attempts.pos", 0), 0, 8);
            desired[6].text = units ? fmt::format("Attempt {}", m_attempts) : fmt::format("{}", m_attempts);
        }

        // 7: Best Run
        if (cfg.getBool("status.best_run", false)) {
            bool accurate = cfg.getBool("status.best_run.accurate", true);
            bool onlyCurrent = cfg.getBool("status.best_run.only_current", false);
            bool units = cfg.getBool("status.best_run.units", true);
            float startPct = rt.bestRunStart;
            float endPct = rt.bestRunEnd;
            if (!onlyCurrent || std::abs(startPct - rt.currentRunStart) < 0.5f) {
                const char* pctSym = units ? "%" : "";
                desired[7].active = true;
                desired[7].anchor = std::clamp(cfg.getInt("status.best_run.pos", 0), 0, 8);
                if (accurate) {
                    if (startPct < 0.01f) {
                        desired[7].text = fmt::format("Best Run: {:.2f}{}", endPct, pctSym);
                    } else {
                        desired[7].text = fmt::format("Best Run: {:.2f}{} - {:.2f}{}", startPct, pctSym, endPct, pctSym);
                    }
                } else {
                    int sI = static_cast<int>(startPct);
                    int eI = static_cast<int>(endPct);
                    if (sI == 0) desired[7].text = fmt::format("Best Run: {}{}", eI, pctSym);
                    else desired[7].text = fmt::format("Best Run: {}{} - {}{}", sI, pctSym, eI, pctSym);
                }
            }
        }

        // 8: Session Time
        if (cfg.getBool("status.session_time", false)) {
            int sec = static_cast<int>(rt.sessionStartTime);
            int mins = (sec / 60) % 60;
            int hrs = sec / 3600;
            desired[8].active = true;
            desired[8].anchor = std::clamp(cfg.getInt("status.session_time.pos", 0), 0, 8);
            desired[8].text = fmt::format("{:02d}:{:02d}:{:02d}", hrs, mins, sec % 60);
        }

        // 9: Clock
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
            desired[9].active = true;
            desired[9].anchor = std::clamp(cfg.getInt("status.clock.pos", 1), 0, 8);
            desired[9].text = oss.str();
        }

        // 10: Testmode
        if (cfg.getBool("status.testmode", false) && m_isTestMode) {
            desired[10].active = true;
            desired[10].anchor = std::clamp(cfg.getInt("status.testmode.pos", 0), 0, 8);
            desired[10].text = "Testmode";
        }

        // 11: Message
        if (cfg.getBool("status.message", false)) {
            std::string msg = cfg.getString("status.message.text", "Axis");
            if (!msg.empty()) {
                desired[11].active = true;
                desired[11].anchor = std::clamp(cfg.getInt("status.message.pos", 0), 0, 8);
                desired[11].text = std::move(msg);
            }
        }

        // 12: Jumps
        if (cfg.getBool("status.jumps", false)) {
            bool units = cfg.getBool("status.jumps.units", true);
            desired[12].active = true;
            desired[12].anchor = std::clamp(cfg.getInt("status.jumps.pos", 0), 0, 8);
            desired[12].text = units ? fmt::format("Jumps: {}", m_jumps) : fmt::format("{}", m_jumps);
        }

        // 13: Level Time
        if (cfg.getBool("status.level_time", false)) {
            bool units = cfg.getBool("status.level_time.units", true);
            desired[13].active = true;
            desired[13].anchor = std::clamp(cfg.getInt("status.level_time.pos", 0), 0, 8);
            desired[13].text = units ? fmt::format("{:.2f}s", m_attemptTime) : fmt::format("{:.2f}", m_attemptTime);
        }

        // 14: Frame Counter
        if (cfg.getBool("status.frame", false)) {
            bool units = cfg.getBool("status.frame.units", true);
            desired[14].active = true;
            desired[14].anchor = std::clamp(cfg.getInt("status.frame.pos", 0), 0, 8);
            desired[14].text = units ? fmt::format("Frame: {}", rt.totalFrames) : fmt::format("{}", rt.totalFrames);
        }

        // 15: Position
        if (cfg.getBool("status.position", false) && m_player1) {
            desired[15].active = true;
            desired[15].anchor = std::clamp(cfg.getInt("status.position.pos", 0), 0, 8);
            desired[15].text = fmt::format("X: {:.1f} Y: {:.1f}", m_player1->getPositionX(), m_player1->getPositionY());
        }

        // 16: Velocity
        if (cfg.getBool("status.velocity", false) && m_player1) {
            desired[16].active = true;
            desired[16].anchor = std::clamp(cfg.getInt("status.velocity.pos", 0), 0, 8);
            desired[16].text = fmt::format("Vel Y: {:.2f}", m_player1->m_yVelocity);
        }

        // 17: Dead
        if (cfg.getBool("status.dead", false) && rt.isDead) {
            desired[17].active = true;
            desired[17].anchor = std::clamp(cfg.getInt("status.dead.pos", 0), 0, 8);
            desired[17].text = "Dead";
            desired[17].color = {255, 85, 85};
        }

        // 18: Replay State
        if (cfg.getBool("status.replay_state", false)) {
            int rState = cfg.fast().replayState;
            const char* sName = (rState == 1) ? "Recording" : (rState == 2 ? "Playing" : "Idle");
            desired[18].active = true;
            desired[18].anchor = std::clamp(cfg.getInt("status.replay_state.pos", 3), 0, 8);
            desired[18].text = fmt::format("Replay: {} ({})", sName, rt.replayEvents.size());
        }

        // 19: Custom formatted fields (status.field.1..24 merged if set)
        std::string customCombined;
        for (int i = 1; i <= 24; ++i) {
            std::string tmpl = cfg.getString(fmt::format("status.field.{}", i), "");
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
            if (!customCombined.empty()) customCombined += "\n";
            customCombined += tmpl;
        }
        if (!customCombined.empty()) {
            desired[19].active = true;
            desired[19].anchor = 0;
            desired[19].text = std::move(customCombined);
        }

        bool anyLabelActive = false;
        for (auto const& d : desired) {
            if (d.active) {
                anyLabelActive = true;
                break;
            }
        }
        syncNativeTestModeLabel(anyLabelActive);

        // Apply diffs per slot & track which anchor containers need re-stacking
        std::array<bool, 9> dirtyAnchors{};
        for (int s = 0; s < kSlotCount; ++s) {
            auto& slot = m_fields->m_slots[s];
            auto const& want = desired[s];
            auto* lbl = slot.label;
            if (!lbl) continue;

            std::string const key = kSlotKeys[s];
            int wantOrder = cfg.getInt(key + ".order", s);
            int wantAlign = std::clamp(cfg.getInt(key + ".align", 0), 0, 3); // 0=Auto, 1=Left, 2=Center, 3=Right

            if (want.active != slot.visible) {
                slot.visible = want.active;
                lbl->setVisible(want.active);
                if (slot.anchorIdx >= 0 && slot.anchorIdx < 9) {
                    dirtyAnchors[slot.anchorIdx] = true;
                }
                dirtyAnchors[want.anchor] = true;
            }

            if (!want.active) continue;

            if (wantOrder != slot.order) {
                slot.order = wantOrder;
                lbl->setTag(wantOrder * kSlotCount + s);
                dirtyAnchors[want.anchor] = true;
            }

            bool anchorChanged = (want.anchor != slot.anchorIdx || lbl->getParent() != m_fields->m_anchors[want.anchor]);
            if (anchorChanged) {
                if (!m_fields->m_anchors[want.anchor]) continue;
                if (slot.anchorIdx >= 0 && slot.anchorIdx < 9) {
                    dirtyAnchors[slot.anchorIdx] = true;
                }
                lbl->retain();
                lbl->removeFromParentAndCleanup(false);
                m_fields->m_anchors[want.anchor]->addChild(lbl);
                lbl->release();
                slot.anchorIdx = want.anchor;
                dirtyAnchors[want.anchor] = true;
            }

            if (anchorChanged || wantAlign != slot.alignMode) {
                slot.alignMode = wantAlign;
                CCTextAlignment align = static_cast<CCTextAlignment>(getAlignmentForAnchor(getAnchorPointForIndex(want.anchor)));
                if (wantAlign == 1) align = kCCTextAlignmentLeft;
                else if (wantAlign == 2) align = kCCTextAlignmentCenter;
                else if (wantAlign == 3) align = kCCTextAlignmentRight;
                lbl->setAlignment(align);
                dirtyAnchors[want.anchor] = true;
            }

            float targetScale = want.isDot ? (baseScale * 1.45f) : baseScale;
            GLubyte targetOpacity = want.isDot ? static_cast<GLubyte>(std::min(255, static_cast<int>(opacity) + 60)) : opacity;
            if (!slot.styleApplied || want.isDot != slot.isDot ||
                std::abs(slot.appliedScale - targetScale) > 0.0005f ||
                slot.appliedOpacity != targetOpacity) {
                slot.isDot = want.isDot;
                slot.styleApplied = true;
                slot.appliedScale = targetScale;
                slot.appliedOpacity = targetOpacity;
                lbl->setScale(targetScale);
                lbl->setOpacity(targetOpacity);
                dirtyAnchors[want.anchor] = true;
            }

            if (want.color.r != slot.color.r || want.color.g != slot.color.g || want.color.b != slot.color.b) {
                slot.color = want.color;
                lbl->setColor(want.color);
            }

            if (want.text != slot.text) {
                slot.text = want.text;
                lbl->setString(want.text.c_str());
                dirtyAnchors[want.anchor] = true;
            }
        }

        // A resize moved every anchor at once: re-stack all nine groups even when no
        // label changed this frame, or the labels keep their old local offsets.
        if (m_fields->m_layoutDirty) {
            m_fields->m_layoutDirty = false;
            for (int a = 0; a < 9; ++a) dirtyAnchors[a] = true;
        }

        for (int a = 0; a < 9; ++a) {
            if (dirtyAnchors[a] || styleChanged) {
                sortAnchorChildren(m_fields->m_anchors[a], getAnchorPointForIndex(a));
            }
        }

        m_fields->m_lastScale = baseScale;
        m_fields->m_lastOpacity = opacity;
        m_fields->m_hasAppliedStyle = true;
    }
};

} // namespace axis::hacks
