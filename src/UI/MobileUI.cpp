#include "MobileUI.hpp"
#include "Menu.hpp"
#include "../Core/Config.hpp"
#include "../Core/Localisation.hpp"
#include "../Hacks/Hacks.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/CCTouchDispatcher.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/UILayer.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/ui/ColorPickPopup.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/OverlayManager.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/web.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

using namespace geode::prelude;
using axis::core::Config;
using axis::core::Localisation;

namespace axis::ui {

namespace {

// ============================================================================
// Theme Helpers (synchronized live with Config theme colors)
// ============================================================================
static cocos2d::ccColor3B to3B(std::array<float, 4> const& c) {
    return {
        static_cast<GLubyte>(std::clamp(c[0], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[1], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[2], 0.0f, 1.0f) * 255.0f)
    };
}

static cocos2d::ccColor4B to4B(std::array<float, 4> const& c) {
    return {
        static_cast<GLubyte>(std::clamp(c[0], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[1], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[2], 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(c[3], 0.0f, 1.0f) * 255.0f)
    };
}

static cocos2d::ccColor3B getAccentColor() {
    return to3B(Config::get().getColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f}));
}

static cocos2d::ccColor3B getPanelBgColor() {
    return to3B(Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f}));
}

static cocos2d::ccColor3B getSubPanelBgColor() {
    auto bg = Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
    return {
        static_cast<GLubyte>(std::clamp(bg[0] * 0.72f, 0.04f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[1] * 0.72f, 0.04f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[2] * 0.72f, 0.04f, 1.0f) * 255.0f)
    };
}

static cocos2d::ccColor3B getRowBgColor() {
    auto bg = Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
    return {
        static_cast<GLubyte>(std::clamp(bg[0] + 0.055f, 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[1] + 0.055f, 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[2] + 0.065f, 0.0f, 1.0f) * 255.0f)
    };
}

static std::string toLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

class AxisMobileMenu;
static AxisMobileMenu* s_activeMenu = nullptr;
static int s_selectedTabIndex = 1; // Default to "Level" (0 is "Search")

// ============================================================================
// MobileContentBuilder: Touch-friendly native Cocos2d component builder
// (Combines QOLMod AndroidUI + Eclipse Cocos UI ergonomics)
// ============================================================================
class AxisMobileOptionsPopup;
using OptionsBuilderFn = std::function<void(class MobileContentBuilder&)>;

class MobileContentBuilder {
public:
    MobileContentBuilder(CCNode* contentLayer, float width)
        : m_parent(contentLayer), m_width(width) {}

    void addHeader(std::string const& title) {
        auto* row = CCNode::create();
        row->setContentSize({m_width, 20.0f});

        auto* lbl = CCLabelBMFont::create(title.c_str(), "goldFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 14.0f, 0.48f, 0.2f);
        lbl->setColor(getAccentColor());
        row->addChildAtPosition(lbl, Anchor::Left, {6.0f, 0.0f});

        auto* line = CCLayerColor::create({203, 166, 247, 70}, m_width - 12.0f, 1.0f);
        line->setPosition({6.0f, 1.0f});
        row->addChild(line);

        m_parent->addChild(row);
    }

    void addNote(std::string const& text) {
        auto* row = CCNode::create();
        row->setContentSize({m_width, 18.0f});
        auto* lbl = CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 16.0f, 0.65f, 0.3f);
        lbl->setColor({185, 190, 210});
        row->addChildAtPosition(lbl, Anchor::Left, {8.0f, 0.0f});
        m_parent->addChild(row);
    }

    void addToggle(
        std::string const& label,
        std::string const& key,
        OptionsBuilderFn optionsFn = nullptr,
        std::function<void(bool)> onChanged = nullptr
    );

    void addToggleWithColor(
        std::string const& label,
        std::string const& toggleKey,
        std::string const& colorKey,
        std::function<void()> onChanged = nullptr
    ) {
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 32.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 4.0f, 29.0f});
        bg->setColor(getRowBgColor());
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        bool curVal = Config::get().getBool(toggleKey, false);
        auto* toggler = CCMenuItemExt::createTogglerWithStandardSprites(0.72f, [toggleKey, onChanged](CCMenuItemToggler* sender) {
            bool newVal = !sender->isToggled();
            Config::get().setBool(toggleKey, newVal);
            Config::get().markDirty();
            if (onChanged) onChanged();
        });
        toggler->toggle(curVal);
        menu->addChildAtPosition(toggler, Anchor::Left, {18.0f, 0.0f});

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 78.0f, 0.44f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {36.0f, 0.0f});

        auto* swatch = ColorChannelSprite::create();
        swatch->setScale(0.62f);
        auto curCol = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
        swatch->setColor(to3B(curCol));
        auto* colBtn = CCMenuItemExt::createSpriteExtra(swatch, [colorKey, swatch, onChanged](auto) {
            auto c = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
            auto* picker = ColorPickPopup::create(to4B(c));
            picker->setCallback([colorKey, swatch, onChanged](cocos2d::ccColor4B const& chosen) {
                Config::get().setColor(colorKey, {
                    chosen.r / 255.0f,
                    chosen.g / 255.0f,
                    chosen.b / 255.0f,
                    chosen.a / 255.0f
                });
                Config::get().markDirty();
                if (swatch) swatch->setColor({chosen.r, chosen.g, chosen.b});
                if (onChanged) onChanged();
            });
            picker->show();
        });
        menu->addChildAtPosition(colBtn, Anchor::Right, {-19.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addColor(
        std::string const& label,
        std::string const& colorKey,
        std::function<void()> onChanged = nullptr
    ) {
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 32.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 4.0f, 29.0f});
        bg->setColor(getRowBgColor());
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 60.0f, 0.44f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {12.0f, 0.0f});

        auto* swatch = ColorChannelSprite::create();
        swatch->setScale(0.62f);
        swatch->setColor(to3B(Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f})));
        auto* colBtn = CCMenuItemExt::createSpriteExtra(swatch, [colorKey, swatch, onChanged](auto) {
            auto c = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
            auto* picker = ColorPickPopup::create(to4B(c));
            picker->setCallback([colorKey, swatch, onChanged](cocos2d::ccColor4B const& chosen) {
                Config::get().setColor(colorKey, {
                    chosen.r / 255.0f,
                    chosen.g / 255.0f,
                    chosen.b / 255.0f,
                    chosen.a / 255.0f
                });
                Config::get().markDirty();
                if (swatch) swatch->setColor({chosen.r, chosen.g, chosen.b});
                if (onChanged) onChanged();
            });
            picker->show();
        });
        menu->addChildAtPosition(colBtn, Anchor::Right, {-19.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addFloatControl(
        std::string const& label,
        std::string const& key,
        float step,
        float minVal,
        float maxVal,
        int decimals = 2,
        std::string const& suffix = "",
        std::function<void(float)> onChanged = nullptr
    ) {
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 34.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 4.0f, 31.0f});
        bg->setColor(getRowBgColor());
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 146.0f, 0.42f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {10.0f, 0.0f});

        auto* input = TextInput::create(68.0f, "0");
        input->setScale(0.72f);
        input->setCommonFilter(CommonFilter::Float);
        float initVal = std::clamp(Config::get().getFloat(key, minVal), minVal, maxVal);
        input->setString(fmt::format("{:.{}f}", initVal, decimals));
        menu->addChildAtPosition(input, Anchor::Right, {-62.0f, 0.0f});

        if (!suffix.empty()) {
            auto* sufLbl = CCLabelBMFont::create(suffix.c_str(), "bigFont.fnt");
            sufLbl->setScale(0.32f);
            sufLbl->setColor({180, 184, 205});
            menu->addChildAtPosition(sufLbl, Anchor::Right, {-98.0f, 0.0f});
        }

        input->setCallback([key, minVal, maxVal, onChanged](std::string const& str) {
            if (str.empty() || str == "-" || str == ".") return;
            try {
                float parsed = std::clamp(std::stof(str), minVal, maxVal);
                Config::get().setFloat(key, parsed);
                Config::get().markDirty();
                if (onChanged) onChanged(parsed);
            } catch (...) {}
        });

        auto makeStepBtn = [&](const char* txt, float delta, float rightOffset) {
            auto* spr = NineSlice::create("square02b_001.png");
            spr->setContentSize({22.0f, 22.0f});
            spr->setColor(getAccentColor());
            spr->setOpacity(200);
            auto* t = CCLabelBMFont::create(txt, "bigFont.fnt");
            t->setScale(0.5f);
            t->setColor({20, 20, 32});
            spr->addChildAtPosition(t, Anchor::Center, {0.0f, 1.0f});

            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [key, delta, minVal, maxVal, decimals, input, onChanged](auto) {
                float cur = Config::get().getFloat(key, minVal);
                float next = std::clamp(cur + delta, minVal, maxVal);
                Config::get().setFloat(key, next);
                Config::get().markDirty();
                if (input) input->setString(fmt::format("{:.{}f}", next, decimals));
                if (onChanged) onChanged(next);
            });
            menu->addChildAtPosition(btn, Anchor::Right, {rightOffset, 0.0f});
        };

        makeStepBtn("-", -step, -114.0f);
        makeStepBtn("+", step, -18.0f);

        m_parent->addChild(menu);
    }

    void addIntControl(
        std::string const& label,
        std::string const& key,
        int step,
        int minVal,
        int maxVal,
        std::string const& suffix = "",
        std::function<void(int)> onChanged = nullptr
    ) {
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 34.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 4.0f, 31.0f});
        bg->setColor(getRowBgColor());
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 146.0f, 0.42f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {10.0f, 0.0f});

        auto* input = TextInput::create(68.0f, "0");
        input->setScale(0.72f);
        input->setCommonFilter(CommonFilter::Int);
        int initVal = std::clamp(Config::get().getInt(key, minVal), minVal, maxVal);
        input->setString(fmt::format("{}", initVal));
        menu->addChildAtPosition(input, Anchor::Right, {-62.0f, 0.0f});

        if (!suffix.empty()) {
            auto* sufLbl = CCLabelBMFont::create(suffix.c_str(), "bigFont.fnt");
            sufLbl->setScale(0.3f);
            sufLbl->setColor({180, 184, 205});
            menu->addChildAtPosition(sufLbl, Anchor::Right, {-98.0f, 0.0f});
        }

        input->setCallback([key, minVal, maxVal, onChanged](std::string const& str) {
            if (str.empty() || str == "-") return;
            try {
                int parsed = std::clamp(std::stoi(str), minVal, maxVal);
                Config::get().setInt(key, parsed);
                Config::get().markDirty();
                if (onChanged) onChanged(parsed);
            } catch (...) {}
        });

        auto makeStepBtn = [&](const char* txt, int delta, float rightOffset) {
            auto* spr = NineSlice::create("square02b_001.png");
            spr->setContentSize({22.0f, 22.0f});
            spr->setColor(getAccentColor());
            spr->setOpacity(200);
            auto* t = CCLabelBMFont::create(txt, "bigFont.fnt");
            t->setScale(0.5f);
            t->setColor({20, 20, 32});
            spr->addChildAtPosition(t, Anchor::Center, {0.0f, 1.0f});

            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [key, delta, minVal, maxVal, input, onChanged](auto) {
                int cur = Config::get().getInt(key, minVal);
                int next = std::clamp(cur + delta, minVal, maxVal);
                Config::get().setInt(key, next);
                Config::get().markDirty();
                if (input) input->setString(fmt::format("{}", next));
                if (onChanged) onChanged(next);
            });
            menu->addChildAtPosition(btn, Anchor::Right, {rightOffset, 0.0f});
        };

        makeStepBtn("-", -step, -114.0f);
        makeStepBtn("+", step, -18.0f);

        m_parent->addChild(menu);
    }

    void addCycle(
        std::string const& label,
        std::string const& key,
        std::vector<std::string> options,
        std::function<void(int)> onChanged = nullptr
    ) {
        if (options.empty()) return;
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 34.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 4.0f, 31.0f});
        bg->setColor(getRowBgColor());
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 154.0f, 0.42f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {10.0f, 0.0f});

        int cur = std::clamp(Config::get().getInt(key, 0), 0, static_cast<int>(options.size()) - 1);
        auto* valLbl = CCLabelBMFont::create(options[cur].c_str(), "bigFont.fnt");
        valLbl->limitLabelWidth(88.0f, 0.38f, 0.18f);
        valLbl->setColor(getAccentColor());
        menu->addChildAtPosition(valLbl, Anchor::Right, {-70.0f, 0.0f});

        auto* leftSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        leftSpr->setScale(0.48f);
        auto* leftBtn = CCMenuItemExt::createSpriteExtra(leftSpr, [key, options, valLbl, onChanged](auto) {
            int count = static_cast<int>(options.size());
            int idx = (Config::get().getInt(key, 0) - 1 + count) % count;
            Config::get().setInt(key, idx);
            Config::get().markDirty();
            if (valLbl) {
                valLbl->setString(options[idx].c_str());
                valLbl->limitLabelWidth(88.0f, 0.38f, 0.18f);
            }
            if (onChanged) onChanged(idx);
        });
        menu->addChildAtPosition(leftBtn, Anchor::Right, {-124.0f, 0.0f});

        auto* rightSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        rightSpr->setScale(0.48f);
        rightSpr->setFlipX(true);
        auto* rightBtn = CCMenuItemExt::createSpriteExtra(rightSpr, [key, options, valLbl, onChanged](auto) {
            int count = static_cast<int>(options.size());
            int idx = (Config::get().getInt(key, 0) + 1) % count;
            Config::get().setInt(key, idx);
            Config::get().markDirty();
            if (valLbl) {
                valLbl->setString(options[idx].c_str());
                valLbl->limitLabelWidth(88.0f, 0.38f, 0.18f);
            }
            if (onChanged) onChanged(idx);
        });
        menu->addChildAtPosition(rightBtn, Anchor::Right, {-16.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addTextInput(
        std::string const& label,
        std::string const& key,
        std::string const& placeholder,
        std::function<void(std::string const&)> onChanged = nullptr
    ) {
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 34.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 4.0f, 31.0f});
        bg->setColor(getRowBgColor());
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width * 0.38f, 0.4f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {10.0f, 0.0f});

        auto* input = TextInput::create(m_width * 0.55f, placeholder);
        input->setScale(0.8f);
        input->setString(Config::get().getString(key, ""));
        input->setCallback([key, onChanged](std::string const& s) {
            Config::get().setString(key, s);
            Config::get().markDirty();
            if (onChanged) onChanged(s);
        });
        menu->addChildAtPosition(input, Anchor::Right, {-m_width * 0.25f - 8.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addButton(std::string const& label, std::function<void()> onClick, bool accent = false) {
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 32.0f});

        auto* spr = NineSlice::create("square02b_001.png");
        spr->setContentSize({m_width - 8.0f, 27.0f});
        spr->setColor(accent ? getAccentColor() : getRowBgColor());
        spr->setOpacity(accent ? 235 : 220);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->limitLabelWidth(m_width - 28.0f, 0.44f, 0.2f);
        if (accent) lbl->setColor({20, 20, 34});
        spr->addChildAtPosition(lbl, Anchor::Center);

        auto* btn = CCMenuItemExt::createSpriteExtra(spr, [onClick](auto) {
            if (onClick) onClick();
        });
        menu->addChildAtPosition(btn, Anchor::Center);
        m_parent->addChild(menu);
    }

    void addSplitButtons(
        std::string const& label1,
        std::function<void()> cb1,
        std::string const& label2,
        std::function<void()> cb2,
        bool accent1 = false,
        bool accent2 = false
    ) {
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 32.0f});
        float btnW = (m_width - 14.0f) * 0.5f;

        auto makeBtn = [&](std::string const& label, std::function<void()> cb, bool accent, Anchor anchor, float xOff) {
            auto* spr = NineSlice::create("square02b_001.png");
            spr->setContentSize({btnW, 27.0f});
            spr->setColor(accent ? getAccentColor() : getRowBgColor());
            spr->setOpacity(accent ? 235 : 220);
            auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
            lbl->limitLabelWidth(btnW - 14.0f, 0.42f, 0.18f);
            if (accent) lbl->setColor({20, 20, 34});
            spr->addChildAtPosition(lbl, Anchor::Center);

            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
                if (cb) cb();
            });
            menu->addChildAtPosition(btn, anchor, {xOff, 0.0f});
        };

        makeBtn(label1, std::move(cb1), accent1, Anchor::Left, btnW * 0.5f + 4.0f);
        makeBtn(label2, std::move(cb2), accent2, Anchor::Right, -(btnW * 0.5f + 4.0f));
        m_parent->addChild(menu);
    }

private:
    CCNode* m_parent = nullptr;
    float m_width = 320.0f;
};

// ============================================================================
// AxisMobileOptionsPopup: Sub-options modal popup (Eclipse OptionsPopup + QOLMod OptionsUI)
// ============================================================================
class AxisMobileOptionsPopup : public geode::Popup {
public:
    static AxisMobileOptionsPopup* create(std::string const& title, OptionsBuilderFn builder) {
        auto* ret = new AxisMobileOptionsPopup();
        if (ret && ret->initWithBuilder(title, std::move(builder))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    bool initWithBuilder(std::string const& title, OptionsBuilderFn builder) {
        if (!Popup::init(370.0f, 236.0f)) return false;

        m_bgSprite->setVisible(false);

        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{3.0f, 3.0f});
        border->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(border, Anchor::Center, {0.0f, 0.0f});

        auto* panel = NineSlice::create("square02b_001.png");
        panel->setContentSize(m_size);
        panel->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(panel, Anchor::Center, {0.0f, 0.0f});

        auto* titleLbl = CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
        titleLbl->limitLabelWidth(300.0f, 0.55f, 0.25f);
        titleLbl->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::Top, {0.0f, -18.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({18.0f, m_size.height - 18.0f});
            m_closeBtn->setScale(0.75f);
        }

        CCSize listSize{342.0f, 190.0f};
        auto* listBg = NineSlice::create("square02b_001.png");
        listBg->setContentSize(listSize + CCSize{8.0f, 6.0f});
        listBg->setColor(getSubPanelBgColor());
        m_mainLayer->addChildAtPosition(listBg, Anchor::Bottom, {0.0f, listSize.height * 0.5f + 10.0f});

        auto* scroll = ScrollLayer::create(listSize);
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(8.0f);
        scroll->setPosition({(m_size.width - listSize.width) * 0.5f - 4.0f, 10.0f});

        MobileContentBuilder contentBuilder(scroll->m_contentLayer, listSize.width - 8.0f);
        if (builder) builder(contentBuilder);

        scroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
        scroll->scrollToTop();
        m_mainLayer->addChild(scroll, 2);

        auto* scrollbar = Scrollbar::create(scroll);
        scrollbar->setPosition({m_size.width - 10.0f, 10.0f + listSize.height * 0.5f});
        m_mainLayer->addChild(scrollbar, 3);

        return true;
    }

    void onClose(CCObject* sender) override {
        Config::get().flushSave(true);
        Popup::onClose(sender);
    }
};

void MobileContentBuilder::addToggle(
    std::string const& label,
    std::string const& key,
    OptionsBuilderFn optionsFn,
    std::function<void(bool)> onChanged
) {
    auto* menu = CCMenu::create();
    menu->setContentSize({m_width, 32.0f});

    auto* bg = NineSlice::create("square02b_001.png");
    bg->setContentSize({m_width - 4.0f, 29.0f});
    bg->setColor(getRowBgColor());
    bg->setOpacity(175);
    menu->addChildAtPosition(bg, Anchor::Center);

    bool curVal = Config::get().getBool(key, false);
    auto* toggler = CCMenuItemExt::createTogglerWithStandardSprites(0.72f, [key, onChanged](CCMenuItemToggler* sender) {
        bool newVal = !sender->isToggled();
        Config::get().setBool(key, newVal);
        Config::get().markDirty();
        if (onChanged) onChanged(newVal);
    });
    toggler->toggle(curVal);
    menu->addChildAtPosition(toggler, Anchor::Left, {18.0f, 0.0f});

    float labelWidth = m_width - (optionsFn ? 78.0f : 48.0f);
    auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
    lbl->setAnchorPoint({0.0f, 0.5f});
    lbl->limitLabelWidth(labelWidth, 0.44f, 0.2f);
    menu->addChildAtPosition(lbl, Anchor::Left, {36.0f, 0.0f});

    // Flagged cheat indicator dot on toggle row
    if (Config::get().isKeyFlaggedByRuleset(key)) {
        auto* dot = CCLabelBMFont::create(".", "bigFont.fnt");
        dot->setScale(0.8f);
        dot->setColor({243, 139, 168});
        menu->addChildAtPosition(dot, Anchor::Right, {optionsFn ? -38.0f : -12.0f, 4.0f});
    }

    if (optionsFn) {
        auto* gearBtn = CCMenuItemExt::createSpriteExtraWithFrameName("GJ_optionsBtn02_001.png", 0.58f, [label, optionsFn](auto) {
            if (auto* pop = AxisMobileOptionsPopup::create(label, optionsFn)) {
                pop->show();
            }
        });
        menu->addChildAtPosition(gearBtn, Anchor::Right, {-19.0f, 0.0f});
    }

    m_parent->addChild(menu);
}

// ============================================================================
// Search Registry (mirrors all toggles + options for instant Android Search)
// ============================================================================
struct SearchableHack {
    std::string category;
    std::string label;
    std::string key;
    OptionsBuilderFn optionsFn;
    std::function<void(bool)> onChanged;
};

static void addStatusItemOptions(MobileContentBuilder& b, std::string const& key, std::function<void(MobileContentBuilder&)> extra = nullptr) {
    static std::vector<std::string> const kPositions = {
        "Top-left", "Top-right", "Bottom-left", "Bottom-right", "Top-centre", "Bottom-centre"
    };
    b.addCycle("Position", key + ".pos", kPositions);
    b.addToggle("Show Units", key + ".units");
    if (extra) extra(b);
}

static OptionsBuilderFn makeNoclipOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Player 1", "level.noclip.p1");
        b.addToggle("Player 2", "level.noclip.p2");
        b.addToggle("Safe Mode", "level.noclip.safe_mode");
        b.addToggleWithColor("Noclip Tint", "level.noclip.tint", "level.noclip.tint_color");
        b.addToggle("Passable Platformer", "level.noclip.passable_plat");
    };
}

static OptionsBuilderFn makeNoclipLimitsOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Enable Accuracy Limit", "level.noclip_limits.acc_on");
        b.addFloatControl("Accuracy Limit", "level.noclip_limits.acc_limit", 0.5f, 1.0f, 100.0f, 2, "%");
        b.addToggle("Enable Death Limit", "level.noclip_limits.deaths_on");
        b.addIntControl("Death Limit", "level.noclip_limits.deaths_limit", 1, 1, 1000, "");
    };
}

static OptionsBuilderFn makeNoCollisionOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Hazards", "level.no_collision.hazards");
        b.addToggle("Slopes", "level.no_collision.slopes");
        b.addToggle("Solids", "level.no_collision.solids");
        b.addToggle("Specials", "level.no_collision.specials");
    };
}

static OptionsBuilderFn makeShowHitboxesOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Player", "level.show_hitboxes.player");
        b.addToggle("Player Collision Block", "level.show_hitboxes.player_col");
        b.addToggleWithColor("Solids", "level.show_hitboxes.solids", "level.show_hitboxes.solids_color");
        b.addToggleWithColor("Hazards", "level.show_hitboxes.hazards", "level.show_hitboxes.hazards_color");
        b.addToggleWithColor("Passable", "level.show_hitboxes.passable", "level.show_hitboxes.passable_color");
        b.addToggleWithColor("Specials", "level.show_hitboxes.specials", "level.show_hitboxes.specials_color");
        b.addToggle("Fill Hitboxes", "level.show_hitboxes.fill");
        b.addFloatControl("Opacity", "level.show_hitboxes.opacity", 5.0f, 0.0f, 100.0f, 0, "%");
        b.addFloatControl("Stroke Size", "level.show_hitboxes.stroke", 0.25f, 0.25f, 10.0f, 2, "");
    };
}

static OptionsBuilderFn makeShowHitboxesOnDeathOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Show with Noclip", "level.show_hitboxes_on_death.noclip");
        b.addToggle("Show Death Object", "level.show_hitboxes_on_death.death_obj");
    };
}

static OptionsBuilderFn makeShowHitboxesTrailOptions() {
    return [](MobileContentBuilder& b) {
        b.addIntControl("Draw Length", "level.show_hitboxes_trail.max_draw", 20, 10, 2400, "");
        b.addFloatControl("Trail Opacity", "level.show_hitboxes_trail.opacity", 5.0f, 0.0f, 100.0f, 0, "%");
        b.addToggle("Require Show Hitboxes", "level.show_hitboxes_trail.require_hitboxes");
        b.addToggle("Highlight Half-ticks", "level.show_hitboxes_trail.highlight_halfticks");
    };
}

static OptionsBuilderFn makeShowLayoutOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggleWithColor("Background", "level.show_layout.bg", "level.show_layout.bg_color");
        b.addToggleWithColor("Ground", "level.show_layout.ground", "level.show_layout.ground_color");
        b.addToggleWithColor("Middle Ground", "level.show_layout.mg", "level.show_layout.mg_color");
        b.addToggleWithColor("Objects", "level.show_layout.obj", "level.show_layout.obj_color");
    };
}

static OptionsBuilderFn makeStartPosOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Classic Arrows UI", "level.startpos_switcher.classic_ui");
        b.addToggle("Hide On-Screen UI", "level.startpos_switcher.hide_ui");
        b.addToggle("Allow in Rated Levels", "level.startpos_switcher.allow_rated");
        b.addToggle("Disable in Practice", "level.startpos_switcher.disable_practice");
        b.addFloatControl("UI Scale", "level.startpos_switcher.ui_scale", 0.1f, 0.25f, 3.0f, 2, "x");
        b.addToggle("Switch After Death", "level.startpos_switcher.switch_after_death");
        b.addSplitButtons(
            "Prev StartPos", [] { hacks::switchStartPosDelta(-1); },
            "Next StartPos", [] { hacks::switchStartPosDelta(1); }
        );
    };
}

static OptionsBuilderFn makeSmartStartPosOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Gamemode Portals", "level.smart_startpos.gamemode");
        b.addToggle("Speed Portals", "level.smart_startpos.speed");
        b.addToggle("Size Portals", "level.smart_startpos.size");
        b.addToggle("Mirror Portals", "level.smart_startpos.mirror");
    };
}

static OptionsBuilderFn makeAutoClickerOptions() {
    return [](MobileContentBuilder& b) {
        b.addIntControl("Hold Frames", "level.auto_clicker.hold", 1, 1, 1000);
        b.addIntControl("Release Frames", "level.auto_clicker.release", 1, 1, 1000);
        b.addIntControl("Offset Frames", "level.auto_clicker.offset", 1, 0, 1000);
        b.addCycle("Target", "level.auto_clicker.mode", {"Both", "Player 1", "Player 2"});
    };
}

static OptionsBuilderFn makeAutoKillOptions() {
    return [](MobileContentBuilder& b) {
        b.addFloatControl("Classic %", "level.auto_kill.classic_pct", 1.0f, 0.0f, 100.0f, 1, "%");
        b.addFloatControl("Platformer Time", "level.auto_kill.plat_time", 1.0f, 0.1f, 3600.0f, 1, "s");
    };
}

static OptionsBuilderFn makeAutoCoinsOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Coin 1", "level.auto_pickup_coins.coin_0");
        b.addToggle("Coin 2", "level.auto_pickup_coins.coin_1");
        b.addToggle("Coin 3", "level.auto_pickup_coins.coin_2");
    };
}

static OptionsBuilderFn makeHitboxMultOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Scale Hazards", "level.hitbox_mult.hazards");
        b.addFloatControl("Hazards Mult", "level.hitbox_mult.hazards_val", 0.05f, 0.01f, 10.0f, 2, "x");
        b.addToggle("Scale Saws", "level.hitbox_mult.saws");
        b.addFloatControl("Saws Mult", "level.hitbox_mult.saws_val", 0.05f, 0.01f, 10.0f, 2, "x");
        b.addToggle("Scale Solids", "level.hitbox_mult.solids");
        b.addFloatControl("Solids Mult", "level.hitbox_mult.solids_val", 0.05f, 0.01f, 10.0f, 2, "x");
    };
}

static OptionsBuilderFn makeRespawnTimeOptions() {
    return [](MobileContentBuilder& b) {
        b.addIntControl("Delay (ms)", "level.respawn_time.ms", 50, 0, 5000);
        b.addToggle("Ignore Speedhack", "level.respawn_time.ignore_speedhack");
    };
}

static OptionsBuilderFn makeRandomSeedOptions() {
    return [](MobileContentBuilder& b) {
        b.addIntControl("Seed", "level.random_seed.seed", 1, 0, 9999999);
        b.addToggle("Lock Variance", "level.random_seed.lock_variance");
    };
}

static OptionsBuilderFn makeAccuratePctOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Better Calculation", "cosmetic.accurate_percentage.better_calc");
        b.addIntControl("Decimals", "cosmetic.accurate_percentage.decimals", 1, 0, 8);
    };
}

static OptionsBuilderFn makeWavePulseOptions() {
    return [](MobileContentBuilder& b) {
        b.addFloatControl("Multiplier", "cosmetic.wave_pulse_size.mult", 0.1f, 0.0f, 10.0f, 1, "x");
    };
}

static OptionsBuilderFn makeTrailCuttingOptions() {
    return [](MobileContentBuilder& b) {
        b.addFloatControl("Cut Rate", "cosmetic.trail_cutting.rate", 0.1f, 0.1f, 10.0f, 1, "x");
    };
}

static OptionsBuilderFn makeCBFOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Click on Steps", "level.cbf.click_on_steps", nullptr, [](bool) {
            hacks::syncCBFSettings();
        });
    };
}

static std::vector<SearchableHack> getAllSearchableHacks() {
    return {
        // Level
        {"Level", "Noclip", "level.noclip", makeNoclipOptions()},
        {"Level", "Noclip Limits", "level.noclip_limits", makeNoclipLimitsOptions()},
        {"Level", "No Collision", "level.no_collision", makeNoCollisionOptions()},
        {"Level", "Show Hitboxes", "level.show_hitboxes", makeShowHitboxesOptions()},
        {"Level", "Show Hitboxes on Death", "level.show_hitboxes_on_death", makeShowHitboxesOnDeathOptions()},
        {"Level", "Show Hitboxes Trail", "level.show_hitboxes_trail", makeShowHitboxesTrailOptions()},
        {"Level", "Show Layout", "level.show_layout", makeShowLayoutOptions()},
        {"Level", "Show Triggers", "level.show_triggers", nullptr},
        {"Level", "StartPos Switcher", "level.startpos_switcher", makeStartPosOptions()},
        {"Level", "Smart StartPos", "level.smart_startpos", makeSmartStartPosOptions()},
        {"Level", "Hitbox Multiplier", "level.hitbox_multiplier", makeHitboxMultOptions()},
        {"Level", "Instant Complete", "level.instant_complete", nullptr},
        {"Level", "Jump Hack", "level.jump_hack", nullptr},
        {"Level", "Frame Stepper", "level.frame_stepper", nullptr},
        {"Level", "Auto Clicker", "level.auto_clicker", makeAutoClickerOptions()},
        {"Level", "Auto Kill", "level.auto_kill", makeAutoKillOptions()},
        {"Level", "Auto Pickup Coins", "level.auto_pickup_coins", makeAutoCoinsOptions()},
        {"Level", "Auto Song Download", "level.auto_song_download", nullptr},
        {"Level", "0% Practice Complete", "level.0_practice_complete", nullptr},
        {"Level", "Practice Music", "level.practice_music", nullptr},
        {"Level", "Collect Coins In Practice", "level.collect_coins_practice", nullptr},
        {"Level", "Checkpoint Limit Bypass", "level.checkpoint_limit_bypass", nullptr},
        {"Level", "All Modes Platformer", "level.all_modes_platformer", nullptr},
        {"Level", "Force Platformer", "level.force_platformer", nullptr},
        {"Level", "Force Ice", "level.force_ice", [](MobileContentBuilder& b) { b.addToggle("Disable Ice", "level.force_ice.disable"); }},
        {"Level", "Shipcopter", "level.shipcopter", nullptr},
        {"Level", "Respawn Time", "level.respawn_time", makeRespawnTimeOptions()},
        {"Level", "Random Seed", "level.random_seed", makeRandomSeedOptions()},
        {"Level", "Pause During Complete", "level.pause_during_complete", nullptr},
        {"Level", "Allow Pause Buffering", "level.allow_pause_buffering", nullptr},
        {"Level", "Replay Last Checkpoint", "level.replay_last_checkpoint", nullptr},
        {"Level", "Click Between Frames", "level.cbf", makeCBFOptions(), [](bool) { hacks::syncCBFSettings(); }},
        {"Level", "Confirm Exit", "level.confirm_exit", nullptr},
        {"Level", "Confirm Reset", "level.confirm_reset", nullptr},
        {"Level", "Confirm Full Reset", "level.confirm_full_reset", nullptr},
        {"Level", "Confirm Practice", "level.confirm_practice", nullptr},
        {"Level", "Confirm Normal", "level.confirm_normal", nullptr},
        // Cosmetic
        {"Cosmetic", "Accurate Percentage", "cosmetic.accurate_percentage", makeAccuratePctOptions()},
        {"Cosmetic", "Solid Wave Trail", "cosmetic.solid_wave_trail", nullptr},
        {"Cosmetic", "Wave Pulse Size", "cosmetic.wave_pulse_size", makeWavePulseOptions()},
        {"Cosmetic", "No Wave Pulse", "cosmetic.no_wave_pulse", nullptr},
        {"Cosmetic", "No Wave Trail", "cosmetic.no_wave_trail", nullptr},
        {"Cosmetic", "No Trail Behind Wave", "cosmetic.no_trail_behind_wave", nullptr},
        {"Cosmetic", "No Trail", "cosmetic.no_trail", nullptr},
        {"Cosmetic", "Trail Always On", "cosmetic.trail_always_on", nullptr},
        {"Cosmetic", "Trail Cutting", "cosmetic.trail_cutting", makeTrailCuttingOptions()},
        {"Cosmetic", "No Particles", "cosmetic.no_particles", nullptr},
        {"Cosmetic", "No Glow", "cosmetic.no_glow", nullptr},
        {"Cosmetic", "No Shaders", "cosmetic.no_shaders", nullptr},
        {"Cosmetic", "No Pulse", "cosmetic.no_pulse", nullptr},
        {"Cosmetic", "No Shake", "cosmetic.no_shake", nullptr},
        {"Cosmetic", "No Mirror", "cosmetic.no_mirror", nullptr},
        {"Cosmetic", "No Camera Zoom", "cosmetic.no_camera_zoom", nullptr},
        {"Cosmetic", "No Death Effect", "cosmetic.no_death_effect", nullptr},
        {"Cosmetic", "No Respawn Flash", "cosmetic.no_respawn_flash", nullptr},
        {"Cosmetic", "No Spider Dash", "cosmetic.no_spider_dash", nullptr},
        {"Cosmetic", "No Ghost Trail", "cosmetic.no_ghost_trail", nullptr},
        {"Cosmetic", "No Orb Ring", "cosmetic.no_orb_ring", nullptr},
        {"Cosmetic", "No Portal Circle", "cosmetic.no_portal_circle", nullptr},
        {"Cosmetic", "No Portal Lightning", "cosmetic.no_portal_lightning", nullptr},
        {"Cosmetic", "No Dash Fire", "cosmetic.no_dash_fire", nullptr},
        {"Cosmetic", "No Robot Fire", "cosmetic.no_robot_fire", nullptr},
        {"Cosmetic", "No Swing Fire", "cosmetic.no_swing_fire", nullptr},
        {"Cosmetic", "No New Best Popup", "cosmetic.no_new_best_popup", nullptr},
        {"Cosmetic", "Hide Player", "cosmetic.hide_player", nullptr},
        {"Cosmetic", "Player on Top", "cosmetic.player_on_top", nullptr},
        {"Cosmetic", "Player 1 on Top", "cosmetic.player_1_on_top", nullptr},
        {"Cosmetic", "Show Total Attempts", "cosmetic.show_total_attempts", nullptr},
        {"Cosmetic", "Stop Triggers on Death", "cosmetic.stop_triggers_on_death", nullptr},
        {"Cosmetic", "StartPos Reset Camera", "cosmetic.startpos_reset_camera", nullptr},
        {"Cosmetic", "Hide Pause Button", "cosmetic.hide_pause_button", nullptr},
        {"Cosmetic", "Hide Pause Menu", "cosmetic.hide_pause_menu", nullptr},
        // Speedhack & Display
        {"Speedhack", "Speedhack Enabled", "speedhack.enabled", nullptr},
        {"Speedhack", "Speedhack Audio", "speedhack.audio", nullptr},
        {"Speedhack", "Speedhack Classic Mode", "speedhack.classic", nullptr},
        {"Display", "Unlock FPS", "display.unlock_fps", nullptr},
        {"Display", "Physics TPS Bypass", "display.physics_tps", nullptr},
        {"Display", "Vertical Sync", "display.vsync", nullptr},
        {"Display", "Lock Delta", "display.lock_delta", nullptr},
        {"Display", "Real Time", "display.real_time", nullptr},
        // Bypass
        {"Bypass", "Unlock Icons", "bypass.unlock_icons", nullptr},
        {"Bypass", "Main Levels", "bypass.main_levels", nullptr},
        {"Bypass", "Music Customiser", "bypass.music_unlocker", nullptr},
        {"Bypass", "Slider Limit", "bypass.slider_limit", nullptr},
        {"Bypass", "Text Length", "bypass.text_length", nullptr},
        {"Bypass", "Anti-Kick", "bypass.anti_kick", nullptr},
        {"Bypass", "Challenge Level", "bypass.challenge", nullptr},
        {"Bypass", "Keymaster", "bypass.keymaster", nullptr},
        {"Bypass", "Treasure Room", "bypass.treasure_room", nullptr},
        {"Bypass", "Unlock Shops", "bypass.unlock_shops", nullptr},
        {"Bypass", "Unlock Vaults", "bypass.unlock_vaults", nullptr},
        // Creator
        {"Creator", "Copy Hack", "creator.copy_hack", nullptr},
        {"Creator", "Verify Hack", "creator.verify_hack", nullptr},
        {"Creator", "Level Edit", "creator.level_edit", nullptr},
        {"Creator", "No C Mark", "creator.no_c_mark", nullptr},
        {"Creator", "Custom Object Bypass", "creator.custom_object_bypass", nullptr},
        {"Creator", "Default Song Bypass", "creator.default_song_bypass", nullptr},
        {"Creator", "Free Scroll", "creator.free_scroll", nullptr},
        {"Creator", "Hide UI", "creator.hide_ui", nullptr},
        {"Creator", "Hide Grid", "creator.hide_grid", nullptr},
        {"Creator", "Smooth Editor Trail", "creator.smooth_editor_trail", nullptr},
        {"Creator", "Toolbox Button Bypass", "creator.toolbox_button_bypass", nullptr},
        // Universal & Safety
        {"Universal", "Allow Low Volume", "universal.allow_low_volume", nullptr},
        {"Universal", "Compact Lists", "universal.compact_lists", nullptr},
        {"Universal", "Custom Background", "universal.custom_bg", nullptr},
        {"Universal", "Fast Chests", "universal.fast_chests", nullptr},
        {"Universal", "Main Menu Play", "universal.main_menu_play", nullptr},
        {"Universal", "No Music Fade Out", "universal.no_music_fade_out", nullptr},
        {"Universal", "No Transition", "universal.no_transition", nullptr},
        {"Universal", "Pitch Shifter", "universal.pitch_shifter", nullptr},
        {"Universal", "Transparent Lists", "universal.transparent_lists", nullptr},
        {"Safety", "Auto Safe Mode", "cheat_safety.auto_safe_mode", nullptr},
        {"Safety", "Safe Mode", "cheat_safety.safe_mode", nullptr},
        {"Safety", "Safe Mode Popup", "cheat_safety.safe_mode_popup", nullptr},
        // Status
        {"Status", "Hide Status", "status.hide", nullptr},
        {"Status", "FPS Counter", "status.fps", [](MobileContentBuilder& b) { addStatusItemOptions(b, "status.fps"); }},
        {"Status", "CPS Counter", "status.cps", [](MobileContentBuilder& b) {
            addStatusItemOptions(b, "status.cps", [](MobileContentBuilder& sb) {
                sb.addToggle("Show Max", "status.cps.max");
                sb.addToggle("Show Total", "status.cps.total");
            });
        }},
        {"Status", "Percentage", "status.percentage", [](MobileContentBuilder& b) { addStatusItemOptions(b, "status.percentage"); }},
        {"Status", "Noclip Deaths", "status.noclip_deaths", [](MobileContentBuilder& b) { addStatusItemOptions(b, "status.noclip_deaths"); }},
        {"Status", "Noclip Accuracy", "status.noclip_accuracy", [](MobileContentBuilder& b) {
            addStatusItemOptions(b, "status.noclip_accuracy", [](MobileContentBuilder& sb) {
                sb.addToggle("Show Prefix", "status.noclip_accuracy.prefix");
            });
        }},
        {"Status", "Best Run", "status.best_run", [](MobileContentBuilder& b) {
            addStatusItemOptions(b, "status.best_run", [](MobileContentBuilder& sb) {
                sb.addToggle("Accurate %", "status.best_run.accurate");
                sb.addToggle("Only Current %", "status.best_run.only_current");
            });
        }},
        {"Status", "Cheat Indicator", "status.cheat_indicator", [](MobileContentBuilder& b) {
            addStatusItemOptions(b, "status.cheat_indicator", [](MobileContentBuilder& sb) {
                sb.addToggle("Hide when Legit", "status.cheat_indicator.hide_legit");
            });
        }},
    };
}

// ============================================================================
// AxisMobileMenu: Main Native Cocos2d Android Popup (480x280, QOLMod + Eclipse)
// ============================================================================
class AxisMobileMenu : public geode::Popup {
public:
    static AxisMobileMenu* create() {
        auto* ret = new AxisMobileMenu();
        if (ret && ret->initMobile()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void closeNow() {
        this->onClose(nullptr);
    }

protected:
    struct TabDef {
        std::string name;
        std::function<void(MobileContentBuilder&)> draw;
    };

    std::vector<TabDef> m_tabs;
    std::vector<NineSlice*> m_tabBgs;
    std::vector<CCLabelBMFont*> m_tabLabels;
    CCNode* m_contentHost = nullptr;
    CCLabelBMFont* m_headerSubtitle = nullptr;
    CCLabelBMFont* m_statusBadgeLbl = nullptr;
    NineSlice* m_statusBadgeBg = nullptr;
    NineSlice* m_borderBg = nullptr;
    NineSlice* m_panelBg = nullptr;
    NineSlice* m_sidebarBg = nullptr;
    NineSlice* m_contentBg = nullptr;
    std::string m_searchQuery;

    ~AxisMobileMenu() override {
        if (s_activeMenu == this) {
            s_activeMenu = nullptr;
        }
    }

    void applyThemePreset(int preset) {
        Config::get().setInt("home.theme", preset);
        switch (preset) {
            case 0: // Mega Hack v9 Mauve
                Config::get().setColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.796f, 0.651f, 0.969f, 1.0f});
                Config::get().setColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
                break;
            case 1: // Mega Hack Pink
                Config::get().setColor("home.theme.accent", {0.910f, 0.220f, 0.400f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.910f, 0.220f, 0.400f, 1.0f});
                Config::get().setColor("home.theme.background", {0.165f, 0.165f, 0.165f, 1.0f});
                break;
            case 2: // Mega Hack v8 Teal
                Config::get().setColor("home.theme.accent", {0.302f, 0.749f, 0.612f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.302f, 0.749f, 0.612f, 1.0f});
                Config::get().setColor("home.theme.background", {0.161f, 0.161f, 0.161f, 1.0f});
                break;
            case 3: // Classic Dark
                Config::get().setColor("home.theme.accent", {0.85f, 0.85f, 0.85f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.22f, 0.22f, 0.22f, 1.0f});
                Config::get().setColor("home.theme.background", {0.12f, 0.12f, 0.12f, 1.0f});
                break;
            case 4: // Crimson
                Config::get().setColor("home.theme.accent", {0.92f, 0.18f, 0.22f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.92f, 0.18f, 0.22f, 1.0f});
                Config::get().setColor("home.theme.background", {0.15f, 0.14f, 0.14f, 1.0f});
                break;
            case 5: // Royal Blue
                Config::get().setColor("home.theme.accent", {0.25f, 0.56f, 0.96f, 1.0f});
                Config::get().setColor("home.theme.title_accent", {0.25f, 0.56f, 0.96f, 1.0f});
                Config::get().setColor("home.theme.background", {0.14f, 0.15f, 0.18f, 1.0f});
                break;
        }
        Config::get().markDirty();
        refreshChromeColors();
        MobileUI::get().refreshFloatingButton();
        selectTab(s_selectedTabIndex);
    }

    void refreshChromeColors() {
        auto acc = getAccentColor();
        auto bg = getPanelBgColor();
        auto sub = getSubPanelBgColor();
        if (m_borderBg) m_borderBg->setColor(acc);
        if (m_panelBg) m_panelBg->setColor(bg);
        if (m_sidebarBg) m_sidebarBg->setColor(sub);
        if (m_contentBg) m_contentBg->setColor(sub);
        if (m_headerSubtitle) m_headerSubtitle->setColor(acc);
        updateTabHighlights();
        updateStatusBadge();
    }

    void updateStatusBadge() {
        if (!m_statusBadgeLbl || !m_statusBadgeBg) return;
        auto& cfg = Config::get();
        bool cheating = cfg.isFlaggedCheatActive();
        bool safe = cfg.isSafeModeActive() || cfg.hasAttemptCheated();
        if (cheating) {
            m_statusBadgeLbl->setString("Cheating");
            m_statusBadgeBg->setColor({180, 50, 75});
        } else if (safe) {
            m_statusBadgeLbl->setString("Safe Mode");
            m_statusBadgeBg->setColor({195, 115, 45});
        } else {
            m_statusBadgeLbl->setString("Legit");
            m_statusBadgeBg->setColor({55, 145, 85});
        }
    }

    void updateTabHighlights() {
        auto acc = getAccentColor();
        auto rowBg = getRowBgColor();
        for (size_t i = 0; i < m_tabBgs.size(); ++i) {
            bool active = (static_cast<int>(i) == s_selectedTabIndex);
            if (m_tabBgs[i]) {
                m_tabBgs[i]->setColor(active ? acc : rowBg);
                m_tabBgs[i]->setOpacity(active ? 245 : 140);
            }
            if (m_tabLabels[i]) {
                m_tabLabels[i]->setColor(active ? ccColor3B{20, 20, 34} : ccColor3B{235, 238, 250});
            }
        }
    }

    void registerTabs() {
        m_tabs.clear();

        // 0. Search
        m_tabs.push_back({"Search", [this](MobileContentBuilder&) {
            buildSearchView();
        }});

        // 1. Level (most used on Android — opened by default!)
        m_tabs.push_back({"Level", [](MobileContentBuilder& b) {
            b.addHeader("Gameplay & Physics");
            b.addToggle("Noclip", "level.noclip", makeNoclipOptions());
            b.addToggle("Noclip Limits", "level.noclip_limits", makeNoclipLimitsOptions());
            b.addToggle("No Collision", "level.no_collision", makeNoCollisionOptions());
            b.addToggle("Show Hitboxes", "level.show_hitboxes", makeShowHitboxesOptions());
            b.addToggle("Show Hitboxes on Death", "level.show_hitboxes_on_death", makeShowHitboxesOnDeathOptions());
            b.addToggle("Show Hitboxes Trail", "level.show_hitboxes_trail", makeShowHitboxesTrailOptions());
            b.addToggle("Show Layout", "level.show_layout", makeShowLayoutOptions());
            b.addToggle("Show Triggers", "level.show_triggers");
            b.addToggle("StartPos Switcher", "level.startpos_switcher", makeStartPosOptions());
            b.addToggle("Smart StartPos", "level.smart_startpos", makeSmartStartPosOptions());
            b.addToggle("Hitbox Multiplier", "level.hitbox_multiplier", makeHitboxMultOptions());
            b.addToggle("Instant Complete", "level.instant_complete");
            b.addToggle("Jump Hack", "level.jump_hack");
            b.addToggle("Frame Stepper", "level.frame_stepper");
            b.addToggle("Auto Clicker", "level.auto_clicker", makeAutoClickerOptions());
            b.addToggle("Auto Kill", "level.auto_kill", makeAutoKillOptions());
            b.addToggle("Auto Pickup Coins", "level.auto_pickup_coins", makeAutoCoinsOptions());
            b.addToggle("Auto Song Download", "level.auto_song_download");

            b.addHeader("Practice & Platformer");
            b.addToggle("0% Practice Complete", "level.0_practice_complete");
            b.addToggle("Practice Music", "level.practice_music");
            b.addToggle("Collect Coins In Practice", "level.collect_coins_practice");
            b.addToggle("Checkpoint Limit Bypass", "level.checkpoint_limit_bypass");
            b.addToggle("Replay Last Checkpoint", "level.replay_last_checkpoint");
            b.addToggle("All Modes Platformer", "level.all_modes_platformer");
            b.addToggle("Force Platformer", "level.force_platformer");
            b.addToggle("Force Ice", "level.force_ice", [](MobileContentBuilder& sb) {
                sb.addToggle("Disable Ice", "level.force_ice.disable");
            });
            b.addToggle("Shipcopter", "level.shipcopter");
            b.addToggle("Respawn Time", "level.respawn_time", makeRespawnTimeOptions());
            b.addToggle("Random Seed", "level.random_seed", makeRandomSeedOptions());
            b.addToggle("Pause During Complete", "level.pause_during_complete");
            b.addToggle("Allow Pause Buffering", "level.allow_pause_buffering");
            b.addToggle("Click Between Frames", "level.cbf", makeCBFOptions(), [](bool) {
                hacks::syncCBFSettings();
            });

            b.addHeader("Confirmation Popups");
            b.addToggle("Confirm Exit", "level.confirm_exit");
            b.addToggle("Confirm Reset", "level.confirm_reset");
            b.addToggle("Confirm Full Reset", "level.confirm_full_reset");
            b.addToggle("Confirm Practice", "level.confirm_practice");
            b.addToggle("Confirm Normal", "level.confirm_normal");
        }});

        // 2. Cosmetic
        m_tabs.push_back({"Cosmetic", [](MobileContentBuilder& b) {
            b.addHeader("HUD & Percentage");
            b.addToggle("Accurate Percentage", "cosmetic.accurate_percentage", makeAccuratePctOptions());
            b.addToggle("Show Total Attempts", "cosmetic.show_total_attempts");
            b.addToggle("No New Best Popup", "cosmetic.no_new_best_popup");
            b.addToggle("Hide Pause Button", "cosmetic.hide_pause_button");
            b.addToggle("Hide Pause Menu", "cosmetic.hide_pause_menu");

            b.addHeader("Wave & Trails");
            b.addToggle("Solid Wave Trail", "cosmetic.solid_wave_trail");
            b.addToggle("Wave Pulse Size", "cosmetic.wave_pulse_size", makeWavePulseOptions());
            b.addToggle("No Wave Pulse", "cosmetic.no_wave_pulse");
            b.addToggle("No Wave Trail", "cosmetic.no_wave_trail");
            b.addToggle("No Trail Behind Wave", "cosmetic.no_trail_behind_wave");
            b.addToggle("No Trail", "cosmetic.no_trail");
            b.addToggle("Trail Always On", "cosmetic.trail_always_on");
            b.addToggle("Trail Cutting", "cosmetic.trail_cutting", makeTrailCuttingOptions());

            b.addHeader("Effects & Performance");
            b.addToggle("No Particles", "cosmetic.no_particles");
            b.addToggle("No Glow", "cosmetic.no_glow");
            b.addToggle("No Shaders", "cosmetic.no_shaders");
            b.addToggle("No Pulse", "cosmetic.no_pulse");
            b.addToggle("No Shake", "cosmetic.no_shake");
            b.addToggle("No Mirror", "cosmetic.no_mirror");
            b.addToggle("No Camera Zoom", "cosmetic.no_camera_zoom");
            b.addToggle("No Death Effect", "cosmetic.no_death_effect");
            b.addToggle("No Respawn Flash", "cosmetic.no_respawn_flash");
            b.addToggle("No Spider Dash", "cosmetic.no_spider_dash");
            b.addToggle("No Ghost Trail", "cosmetic.no_ghost_trail");
            b.addToggle("No Orb Ring", "cosmetic.no_orb_ring");
            b.addToggle("No Portal Circle", "cosmetic.no_portal_circle");
            b.addToggle("No Portal Lightning", "cosmetic.no_portal_lightning");
            b.addToggle("No Dash Fire", "cosmetic.no_dash_fire");
            b.addToggle("No Robot Fire", "cosmetic.no_robot_fire");
            b.addToggle("No Swing Fire", "cosmetic.no_swing_fire");

            b.addHeader("Player & Camera");
            b.addToggle("Hide Player", "cosmetic.hide_player");
            b.addToggle("Player on Top", "cosmetic.player_on_top");
            b.addToggle("Player 1 on Top", "cosmetic.player_1_on_top");
            b.addToggle("StartPos Reset Camera", "cosmetic.startpos_reset_camera");
            b.addToggle("Stop Triggers on Death", "cosmetic.stop_triggers_on_death");
        }});

        // 3. Speedhack
        m_tabs.push_back({"Speedhack", [this](MobileContentBuilder& b) {
            b.addHeader("Speedhack");
            b.addToggle("Enable Speedhack", "speedhack.enabled", nullptr, [this](bool) { updateStatusBadge(); });
            b.addFloatControl("Speed", "speedhack.speed", 0.05f, 0.01f, 100.0f, 2, "x");
            b.addToggle("Speedhack Audio", "speedhack.audio");
            b.addToggle("Classic Mode", "speedhack.classic");
            b.addHeader("Quick Presets");
            b.addSplitButtons(
                "0.5x", [this] { Config::get().setFloat("speedhack.speed", 0.5f); Config::get().markDirty(); selectTab(s_selectedTabIndex); },
                "0.75x", [this] { Config::get().setFloat("speedhack.speed", 0.75f); Config::get().markDirty(); selectTab(s_selectedTabIndex); }
            );
            b.addSplitButtons(
                "1.0x", [this] { Config::get().setFloat("speedhack.speed", 1.0f); Config::get().markDirty(); selectTab(s_selectedTabIndex); },
                "1.5x", [this] { Config::get().setFloat("speedhack.speed", 1.5f); Config::get().markDirty(); selectTab(s_selectedTabIndex); }
            );
        }});

        // 4. Bypass
        m_tabs.push_back({"Bypass", [](MobileContentBuilder& b) {
            b.addHeader("Unlocks & Limits");
            b.addToggle("Unlock Icons", "bypass.unlock_icons");
            b.addToggle("Main Levels", "bypass.main_levels");
            b.addToggle("Music Customiser", "bypass.music_unlocker");
            b.addToggle("Slider Limit", "bypass.slider_limit");
            b.addToggle("Text Length", "bypass.text_length");
            b.addToggle("Anti-Kick", "bypass.anti_kick");
            b.addToggle("Challenge Level", "bypass.challenge");
            b.addToggle("Keymaster", "bypass.keymaster");
            b.addToggle("Treasure Room", "bypass.treasure_room");
            b.addToggle("Unlock Shops", "bypass.unlock_shops");
            b.addToggle("Unlock Vaults", "bypass.unlock_vaults");
        }});

        // 5. Display
        m_tabs.push_back({"Display", [](MobileContentBuilder& b) {
            b.addHeader("FPS & Physics");
            b.addToggle("Unlock FPS", "display.unlock_fps");
            b.addIntControl("Target FPS", "display.fps", 10, 30, 3600);
            b.addToggle("Physics TPS Bypass", "display.physics_tps");
            b.addIntControl("Physics TPS", "display.tps", 10, 60, 3600);
            b.addHeader("Frame Timing");
            b.addToggle("Vertical Sync", "display.vsync");
            b.addToggle("Lock Delta", "display.lock_delta");
            b.addToggle("Real Time", "display.real_time");
        }});

        // 6. Status HUD
        m_tabs.push_back({"Status", [](MobileContentBuilder& b) {
            b.addHeader("Overlay Settings");
            b.addToggle("Hide Status HUD", "status.hide");
            b.addCycle("Font", "status.font", {"Big Font", "Chat Font", "Gold Font"});
            b.addFloatControl("Scale", "status.scale", 0.05f, 0.2f, 3.0f, 2, "x");
            b.addFloatControl("Opacity", "status.opacity", 0.05f, 0.05f, 1.0f, 2, "x");

            b.addHeader("HUD Counters (Tap gear for pos)");
            b.addToggle("FPS Counter", "status.fps", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.fps"); });
            b.addToggle("CPS Counter", "status.cps", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.cps", [](MobileContentBuilder& x) {
                    x.addToggle("Show Max", "status.cps.max");
                    x.addToggle("Show Total", "status.cps.total");
                });
            });
            b.addToggle("Percentage", "status.percentage", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.percentage"); });
            b.addToggle("Noclip Deaths", "status.noclip_deaths", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.noclip_deaths"); });
            b.addToggle("Noclip Accuracy", "status.noclip_accuracy", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.noclip_accuracy", [](MobileContentBuilder& x) {
                    x.addToggle("Show Prefix", "status.noclip_accuracy.prefix");
                });
            });
            b.addToggle("Best Run", "status.best_run", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.best_run", [](MobileContentBuilder& x) {
                    x.addToggle("Accurate %", "status.best_run.accurate");
                    x.addToggle("Only Current %", "status.best_run.only_current");
                });
            });
            b.addToggle("Cheat Indicator", "status.cheat_indicator", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.cheat_indicator", [](MobileContentBuilder& x) {
                    x.addToggle("Hide when Legit", "status.cheat_indicator.hide_legit");
                });
            });
            b.addToggle("Testmode", "status.testmode", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.testmode"); });
            b.addToggle("Message", "status.message", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.message", [](MobileContentBuilder& x) {
                    x.addTextInput("Text", "status.message.text", "Axis");
                });
            });
            b.addToggle("Attempts", "status.attempts", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.attempts"); });
            b.addToggle("Jumps", "status.jumps", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.jumps"); });
            b.addToggle("Level Time", "status.level_time", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.level_time"); });
            b.addToggle("Session Time", "status.session_time", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.session_time"); });
            b.addToggle("Clock", "status.clock", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.clock", [](MobileContentBuilder& x) {
                    x.addToggle("12-hour", "status.clock.twelve_hour");
                });
            });
            b.addToggle("Frame Counter", "status.frame", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.frame"); });
            b.addToggle("Position", "status.position", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.position"); });
            b.addToggle("Velocity", "status.velocity", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.velocity"); });
            b.addToggle("Dead", "status.dead", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.dead"); });
            b.addToggle("Replay State", "status.replay_state", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.replay_state"); });
        }});

        // 7. Creator
        m_tabs.push_back({"Creator", [](MobileContentBuilder& b) {
            b.addHeader("Level Creation");
            b.addToggle("Copy Hack", "creator.copy_hack");
            b.addToggle("Verify Hack", "creator.verify_hack");
            b.addToggle("Level Edit", "creator.level_edit");
            b.addToggle("No C Mark", "creator.no_c_mark");
            b.addToggle("Custom Object Bypass", "creator.custom_object_bypass");
            b.addToggle("Default Song Bypass", "creator.default_song_bypass");
            b.addHeader("Editor Utilities");
            b.addToggle("Free Scroll", "creator.free_scroll");
            b.addToggle("Hide UI", "creator.hide_ui");
            b.addToggle("Hide Grid", "creator.hide_grid");
            b.addToggle("Smooth Editor Trail", "creator.smooth_editor_trail");
            b.addToggle("Toolbox Button Bypass", "creator.toolbox_button_bypass");
        }});

        // 8. Replay
        m_tabs.push_back({"Replay", [this](MobileContentBuilder& b) {
            b.addHeader("Replay Bot");
            b.addCycle("Mode", "replay.state", {"Off", "Record", "Play"}, [](int st) {
                if (st == 2 && hacks::getRuntimeState().replayEvents.empty()) {
                    std::string fn = Config::get().getString("replay.filename", "");
                    if (!fn.empty()) hacks::loadReplay(fn);
                }
            });
            b.addTextInput("Filename", "replay.filename", "axis_replay");
            b.addToggle("Auto-Save", "replay.auto_save");
            b.addToggle("Block Inputs on Play", "replay.block_inputs");
            b.addSplitButtons(
                "Save", [this] { hacks::saveCurrentReplay(); selectTab(s_selectedTabIndex); },
                "Clear Buffer", [] { hacks::clearCurrentReplay(); }
            );
            b.addSplitButtons(
                "Export .json", [] { hacks::convertCurrentReplay(true); },
                "Export .gdr", [] { hacks::convertCurrentReplay(false); }
            );
            b.addButton("Delete Selected Replay", [this] {
                hacks::deleteCurrentReplay();
                selectTab(s_selectedTabIndex);
            });

            auto files = hacks::listReplays();
            b.addHeader(fmt::format("Saved Replays ({})", files.size()));
            if (files.empty()) {
                b.addNote("No replays saved yet.");
            } else {
                for (auto const& f : files) {
                    bool sel = (Config::get().getString("replay.filename", "") == f);
                    b.addButton(sel ? ("> " + f) : f, [this, f] {
                        Config::get().setString("replay.filename", f);
                        Config::get().markDirty();
                        hacks::loadReplay(f);
                        selectTab(s_selectedTabIndex);
                    }, sel);
                }
            }
        }});

        // 9. Universal
        m_tabs.push_back({"Universal", [](MobileContentBuilder& b) {
            b.addHeader("General & Audio");
            b.addToggle("Allow Low Volume", "universal.allow_low_volume");
            b.addToggle("Compact Lists", "universal.compact_lists");
            b.addToggleWithColor("Custom Background", "universal.custom_bg", "universal.custom_bg.color");
            b.addToggle("Fast Chests", "universal.fast_chests");
            b.addToggle("Main Menu Play", "universal.main_menu_play");
            b.addToggle("No Music Fade Out", "universal.no_music_fade_out");
            b.addToggle("No Transition", "universal.no_transition");
            b.addToggle("Transition Customiser", "universal.transition_customiser", [](MobileContentBuilder& sb) {
                sb.addFloatControl("Duration", "universal.transition_customiser.duration", 0.05f, 0.0f, 5.0f, 2, "s");
            });
            b.addToggle("Pitch Shifter", "universal.pitch_shifter", [](MobileContentBuilder& sb) {
                sb.addFloatControl("Semitones", "universal.pitch_shifter.semitones", 0.5f, -12.0f, 12.0f, 1, "");
            });
            b.addToggle("Transparent Lists", "universal.transparent_lists");
        }});

        // 10. Cheat Safety
        m_tabs.push_back({"Cheat Safety", [this](MobileContentBuilder& b) {
            b.addHeader("Fair Play & Rulesets");
            b.addCycle("Ruleset", "cheat_safety.ruleset", {"Axis", "Demon List", "Leaderboards", "None"}, [this](int) {
                updateStatusBadge();
            });
            b.addToggle("Auto Safe Mode", "cheat_safety.auto_safe_mode", nullptr, [this](bool) { updateStatusBadge(); });
            b.addToggle("Safe Mode", "cheat_safety.safe_mode", nullptr, [this](bool) { updateStatusBadge(); });
            b.addToggle("Safe Mode Popup", "cheat_safety.safe_mode_popup");
            b.addButton("Disable All Flagged Cheats", [this] {
                Config::get().disableAllFlaggedCheats();
                updateStatusBadge();
                Notification::create("Disabled all flagged cheats", NotificationIcon::Success, 1.3f)->show();
            }, true);

            auto active = Config::get().getActiveCheatNames();
            b.addHeader(fmt::format("Active Flagged Cheats ({})", active.size()));
            if (active.empty()) {
                b.addNote("None - you are currently Legit.");
            } else {
                for (auto const& name : active) {
                    b.addNote(" - " + name);
                }
            }
        }});

        // 11. Interface
        m_tabs.push_back({"Interface", [](MobileContentBuilder& b) {
            b.addHeader("GD Interface Tweaks");
            b.addToggle("Hide Endscreen Cheats", "interface.hide_endscreen_cheats");
            b.addToggle("Hide Endscreen Extras", "interface.hide_endscreen_extras");
            b.addToggle("Hide Menu Snow", "interface.hide_menu_snow");
            b.addToggle("Hide Iconic on Pause", "interface.hide_pause_iconic");
            b.addToggle("Hide RobsVault Shortcut", "interface.hide_robsvault");
        }});

        // 12. Utility
        m_tabs.push_back({"Utility", [this](MobileContentBuilder& b) {
            b.addHeader("Quick Actions");
            b.addSplitButtons(
                "Restart Level", [this] { closeNow(); hacks::restartCurrentLevel(); },
                "Practice Mode", [this] { closeNow(); hacks::togglePracticeMode(); }
            );
            b.addButton("Uncomplete Current Level", [] { hacks::uncompleteCurrentLevel(); });
            b.addButton("Open Game Settings", [this] { closeNow(); hacks::openGameSettings(); });
            b.addButton("Toggle DevTools", [] { hacks::toggleDevTools(); });
        }});

        // 13. Screenshot
        m_tabs.push_back({"Screenshot", [this](MobileContentBuilder& b) {
            b.addHeader("Capture");
            b.addButton("Take Screenshot Now", [this] {
                closeNow();
                Loader::get()->queueInMainThread([] {
                    hacks::takeScreenshot();
                });
            }, true);
            b.addCycle("Save Mode", "screenshot.mode", {"Save & Copy", "Copy Only", "Save Only"});
        }});

        // 14. Axis Settings (Floating Button, Theme, Language, Config)
        m_tabs.push_back({"Axis Menu", [this](MobileContentBuilder& b) {
            b.addHeader("Floating Button (Android)");
            b.addToggle("Show Floating Button", "home.floating_button", nullptr, [](bool) {
                MobileUI::get().refreshFloatingButton();
            });
            b.addToggle("Show During Gameplay", "home.floating_button.show_in_level", nullptr, [](bool) {
                MobileUI::get().refreshFloatingButton();
            });
            b.addToggle("Show in Editor", "home.floating_button.show_in_editor", nullptr, [](bool) {
                MobileUI::get().refreshFloatingButton();
            });
            b.addToggle("Allow Dragging", "home.floating_button.allow_drag");
            b.addToggle("Smooth Movement", "home.floating_button.smooth_move");
            b.addFloatControl("Button Scale", "home.floating_button.scale", 0.05f, 0.5f, 1.5f, 2, "x", [](float) {
                MobileUI::get().refreshFloatingButton();
            });
            b.addFloatControl("Idle Opacity", "home.floating_button.opacity", 0.05f, 0.15f, 1.0f, 2, "", [](float) {
                MobileUI::get().refreshFloatingButton();
            });
            b.addButton("Reset Button Position", [] {
                auto ws = CCDirector::sharedDirector()->getWinSize();
                Config::get().setFloat("home.floating_button.x", 32.0f);
                Config::get().setFloat("home.floating_button.y", ws.height * 0.5f);
                Config::get().markDirty();
                MobileUI::get().refreshFloatingButton();
            });

            b.addHeader("Theme");
            b.addCycle("Preset", "home.theme", {
                "Mauve v9", "Pink", "Teal v8", "Classic Dark", "Crimson", "Royal Blue"
            }, [this](int p) { applyThemePreset(p); });
            b.addColor("Accent Color", "home.theme.accent", [this] {
                refreshChromeColors();
                MobileUI::get().refreshFloatingButton();
            });
            b.addColor("Background Color", "home.theme.background", [this] {
                refreshChromeColors();
            });

            b.addHeader("Config & About");
            b.addSplitButtons(
                "Reload Config", [this] { Config::get().load(); refreshChromeColors(); selectTab(s_selectedTabIndex); },
                "GitHub Repo", [] { geode::utils::web::openLinkInBrowser("https://github.com/Tronko104/Axis"); }
            );
        }});
    }

    void buildSearchView() {
        if (!m_contentHost) return;
        m_contentHost->removeAllChildren();

        CCSize hostSize = m_contentHost->getContentSize();
        auto* searchInput = TextInput::create(hostSize.width - 14.0f, "Search hacks...");
        searchInput->setScale(0.88f);
        searchInput->setString(m_searchQuery);
        searchInput->setPosition({hostSize.width * 0.5f - 2.0f, hostSize.height - 18.0f});
        m_contentHost->addChild(searchInput, 4);

        CCSize listSize{hostSize.width - 10.0f, hostSize.height - 38.0f};
        auto* scroll = ScrollLayer::create(listSize);
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(8.0f);
        scroll->setPosition({2.0f, 2.0f});
        m_contentHost->addChild(scroll, 2);

        auto* scrollbar = Scrollbar::create(scroll);
        scrollbar->setPosition({hostSize.width - 4.0f, 2.0f + listSize.height * 0.5f});
        m_contentHost->addChild(scrollbar, 3);

        auto populateResults = [scroll, listSize](std::string const& query) {
            scroll->m_contentLayer->removeAllChildren();
            MobileContentBuilder builder(scroll->m_contentLayer, listSize.width - 6.0f);
            std::string needle = toLowerAscii(query);

            int shown = 0;
            for (auto const& h : getAllSearchableHacks()) {
                if (!needle.empty()) {
                    std::string hay = toLowerAscii(h.label + " " + h.category);
                    if (hay.find(needle) == std::string::npos) continue;
                }
                builder.addToggle(h.label, h.key, h.optionsFn, h.onChanged);
                shown++;
                if (needle.empty() && shown >= 25) break;
            }
            if (shown == 0) {
                builder.addNote("No matching hacks found.");
            }
            scroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
            scroll->scrollToTop();
        };

        populateResults(m_searchQuery);

        searchInput->setCallback([this, populateResults](std::string const& text) {
            m_searchQuery = text;
            populateResults(text);
        });
    }

    void selectTab(int idx) {
        if (m_tabs.empty()) return;
        idx = std::clamp(idx, 0, static_cast<int>(m_tabs.size()) - 1);
        s_selectedTabIndex = idx;
        updateTabHighlights();
        updateStatusBadge();

        if (m_headerSubtitle) {
            m_headerSubtitle->setString(m_tabs[idx].name.c_str());
        }

        if (!m_contentHost) return;
        if (idx == 0) {
            buildSearchView();
            return;
        }

        m_contentHost->removeAllChildren();
        CCSize hostSize = m_contentHost->getContentSize();
        CCSize listSize{hostSize.width - 10.0f, hostSize.height - 6.0f};

        auto* scroll = ScrollLayer::create(listSize);
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(8.0f);
        scroll->setPosition({2.0f, 3.0f});

        MobileContentBuilder builder(scroll->m_contentLayer, listSize.width - 6.0f);
        m_tabs[idx].draw(builder);

        scroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
        scroll->scrollToTop();
        m_contentHost->addChild(scroll, 2);

        auto* scrollbar = Scrollbar::create(scroll);
        scrollbar->setPosition({hostSize.width - 4.0f, 3.0f + listSize.height * 0.5f});
        m_contentHost->addChild(scrollbar, 3);
    }

    bool initMobile() {
        if (!Popup::init(480.0f, 280.0f)) return false;
        s_activeMenu = this;

        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        registerTabs();

        // Outer Accent Border + Main Panel (Axis Mauve Dark)
        m_borderBg = NineSlice::create("square02b_001.png");
        m_borderBg->setContentSize(m_size + CCSize{3.0f, 3.0f});
        m_borderBg->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(m_borderBg, Anchor::Center);

        m_panelBg = NineSlice::create("square02b_001.png");
        m_panelBg->setContentSize(m_size);
        m_panelBg->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(m_panelBg, Anchor::Center);

        // Top Header Bar (Close arrow like QOLMod + Title + Live Cheat Badge)
        auto* headerMenu = CCMenu::create();
        headerMenu->setContentSize({m_size.width, 30.0f});
        m_mainLayer->addChildAtPosition(headerMenu, Anchor::Top, {0.0f, -15.0f});

        auto* backSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
        backSpr->setScale(0.65f);
        auto* backBtn = CCMenuItemExt::createSpriteExtra(backSpr, [this](auto) {
            this->onClose(nullptr);
        });
        headerMenu->addChildAtPosition(backBtn, Anchor::Left, {18.0f, 0.0f});

        auto* titleLbl = CCLabelBMFont::create("Axis", "bigFont.fnt");
        titleLbl->setScale(0.58f);
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        headerMenu->addChildAtPosition(titleLbl, Anchor::Left, {38.0f, 0.0f});

        m_headerSubtitle = CCLabelBMFont::create("Level", "bigFont.fnt");
        m_headerSubtitle->setScale(0.42f);
        m_headerSubtitle->setAnchorPoint({0.0f, 0.5f});
        m_headerSubtitle->setColor(getAccentColor());
        headerMenu->addChildAtPosition(m_headerSubtitle, Anchor::Left, {84.0f, -1.0f});

        // Clickable Cheat Safety status pill on top right
        m_statusBadgeBg = NineSlice::create("square02b_001.png");
        m_statusBadgeBg->setContentSize({76.0f, 18.0f});
        m_statusBadgeLbl = CCLabelBMFont::create("Legit", "bigFont.fnt");
        m_statusBadgeLbl->setScale(0.32f);
        m_statusBadgeBg->addChildAtPosition(m_statusBadgeLbl, Anchor::Center);
        auto* badgeBtn = CCMenuItemExt::createSpriteExtra(m_statusBadgeBg, [this](auto) {
            selectTab(10); // Cheat Safety tab
        });
        headerMenu->addChildAtPosition(badgeBtn, Anchor::Right, {-48.0f, 0.0f});

        // Left Sidebar (scrollable categories, QOLMod + Eclipse style)
        CCSize sideSize{112.0f, 236.0f};
        m_sidebarBg = NineSlice::create("square02b_001.png");
        m_sidebarBg->setContentSize(sideSize);
        m_sidebarBg->setColor(getSubPanelBgColor());
        m_mainLayer->addChildAtPosition(m_sidebarBg, Anchor::BottomLeft, {sideSize.width * 0.5f + 8.0f, sideSize.height * 0.5f + 10.0f});

        auto* tabScroll = ScrollLayer::create(CCSize{sideSize.width - 8.0f, sideSize.height - 6.0f});
        tabScroll->setStealingTouches(true);
        tabScroll->setCancelTouchLimit(8.0f);
        tabScroll->setPosition({10.0f, 13.0f});
        m_mainLayer->addChild(tabScroll, 2);

        m_tabBgs.clear();
        m_tabLabels.clear();
        for (size_t i = 0; i < m_tabs.size(); ++i) {
            auto* rowMenu = CCMenu::create();
            rowMenu->setContentSize({sideSize.width - 12.0f, 23.0f});

            auto* tBg = NineSlice::create("square02b_001.png");
            tBg->setContentSize({sideSize.width - 14.0f, 21.0f});
            auto* tLbl = CCLabelBMFont::create(m_tabs[i].name.c_str(), "bigFont.fnt");
            tLbl->limitLabelWidth(sideSize.width - 24.0f, 0.36f, 0.18f);
            tBg->addChildAtPosition(tLbl, Anchor::Center);

            m_tabBgs.push_back(tBg);
            m_tabLabels.push_back(tLbl);

            int tabIdx = static_cast<int>(i);
            auto* btn = CCMenuItemExt::createSpriteExtra(tBg, [this, tabIdx](auto) {
                this->selectTab(tabIdx);
            });
            btn->m_scaleMultiplier = 1.04f;
            rowMenu->addChildAtPosition(btn, Anchor::Center);
            tabScroll->m_contentLayer->addChild(rowMenu);
        }
        tabScroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(2.0f));
        tabScroll->scrollToTop();

        auto* tabScrollbar = Scrollbar::create(tabScroll);
        tabScrollbar->setPosition({sideSize.width + 6.0f, 13.0f + (sideSize.height - 6.0f) * 0.5f});
        m_mainLayer->addChild(tabScrollbar, 3);

        // Right Content Area
        CCSize contentSize{346.0f, 236.0f};
        m_contentBg = NineSlice::create("square02b_001.png");
        m_contentBg->setContentSize(contentSize);
        m_contentBg->setColor(getSubPanelBgColor());
        m_mainLayer->addChildAtPosition(m_contentBg, Anchor::BottomRight, {-(contentSize.width * 0.5f + 8.0f), contentSize.height * 0.5f + 10.0f});

        m_contentHost = CCNode::create();
        m_contentHost->setContentSize(contentSize);
        m_contentHost->setPosition({m_size.width - contentSize.width - 8.0f, 10.0f});
        m_mainLayer->addChild(m_contentHost, 2);

        // Subtle version footer (like QOLMod)
        auto* verLbl = CCLabelBMFont::create("Axis v1.0.0  •  GD 2.2081", "chatFont.fnt");
        verLbl->setScale(0.48f);
        verLbl->setColor({135, 138, 160});
        verLbl->setAnchorPoint({1.0f, 0.0f});
        m_mainLayer->addChildAtPosition(verLbl, Anchor::BottomRight, {-10.0f, 1.5f});

        selectTab(s_selectedTabIndex);
        return true;
    }

    void onClose(CCObject* sender) override {
        Config::get().flushSave(true);
        if (s_activeMenu == this) {
            s_activeMenu = nullptr;
        }
        Popup::onClose(sender);
    }
};

// ============================================================================
// AxisFloatingBall: QOLMod AndroidBall + Eclipse FloatingButton architecture
// High-priority CCTouchDispatcher::touches interception + smooth lerp + bounce
// ============================================================================
class AxisFloatingBall : public cocos2d::CCNodeRGBA {
public:
    static AxisFloatingBall* get() {
        return s_instance;
    }

    static AxisFloatingBall* create() {
        auto* ret = new AxisFloatingBall();
        if (ret && ret->init()) {
            ret->autorelease();
            s_instance = ret;
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    ~AxisFloatingBall() override {
        if (s_instance == this) {
            s_instance = nullptr;
        }
    }

    bool init() override {
        if (!CCNodeRGBA::init()) return false;
        this->setID("axis-floating-ball"_spr);
        this->setZOrder(10000);

        auto* lbl = CCLabelBMFont::create("A", "bigFont.fnt");
        m_sprite = CircleButtonSprite::create(lbl, CircleBaseColor::Pink, CircleBaseSize::Medium);
        if (!m_sprite) return false;
        m_sprite->setID("axis-floating-ball-sprite");
        this->addChild(m_sprite);

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float sx = std::clamp(Config::get().getFloat("home.floating_button.x", 32.0f), 18.0f, std::max(24.0f, winSize.width - 18.0f));
        float sy = std::clamp(Config::get().getFloat("home.floating_button.y", winSize.height * 0.5f), 18.0f, std::max(24.0f, winSize.height - 18.0f));
        m_targetPos = CCPoint{sx, sy};
        this->setPosition(m_targetPos);

        refreshStyle();
        this->scheduleUpdate();
        return true;
    }

    void refreshStyle() {
        auto& cfg = Config::get();
        m_scale = std::clamp(cfg.getFloat("home.floating_button.scale", 0.85f), 0.5f, 1.5f);
        m_idleOpacity = std::clamp(cfg.getFloat("home.floating_button.opacity", 0.55f), 0.15f, 1.0f);

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        m_targetPos.x = std::clamp(cfg.getFloat("home.floating_button.x", m_targetPos.x), 18.0f, std::max(24.0f, winSize.width - 18.0f));
        m_targetPos.y = std::clamp(cfg.getFloat("home.floating_button.y", m_targetPos.y), 18.0f, std::max(24.0f, winSize.height - 18.0f));

        if (m_sprite) {
            m_sprite->setScale(m_scale);
            if (!m_isTouching) {
                m_sprite->setOpacity(static_cast<GLubyte>(m_idleOpacity * 255.0f));
            }
        }
    }

    bool shouldShow() const {
        auto& cfg = Config::get();
        if (!cfg.getBool("home.floating_button", false)) return false;

        if (auto* scene = CCScene::get()) {
            if (scene->getChildByType<LoadingLayer>(0)) return false;
        }

        if (auto* pl = PlayLayer::get()) {
            if (pl->m_isPaused || pl->m_hasCompletedLevel || pl->getChildByType<EndLevelLayer>(0)) {
                return true;
            }
            return cfg.getBool("home.floating_button.show_in_level", true);
        }

        if (auto* lel = LevelEditorLayer::get()) {
            if (lel->getChildByType<EditorPauseLayer>(0)) return true;
            if (lel->m_playbackMode == PlaybackMode::Playing) {
                return cfg.getBool("home.floating_button.show_in_level", true);
            }
            return cfg.getBool("home.floating_button.show_in_editor", true);
        }

        return true;
    }

    static bool isAnyMenuOpen() {
#ifdef GEODE_IS_MOBILE
        return MobileUI::get().isOpen();
#else
        return Menu::get().isOpen() || MobileUI::get().isOpen();
#endif
    }

    static void toggleAnyMenu() {
#ifdef GEODE_IS_MOBILE
        MobileUI::get().toggle();
#else
        Menu::get().toggle();
#endif
    }

    void update(float) override {
        bool vis = shouldShow() && !isAnyMenuOpen();
        this->setVisible(vis);
        if (!vis || !m_sprite) return;

        float dt = std::clamp(CCDirector::sharedDirector()->getActualDeltaTime(), 0.0f, 0.1f);
        bool smooth = Config::get().getBool("home.floating_button.smooth_move", true);

        if (smooth) {
            float t = std::clamp(12.0f * dt, 0.0f, 1.0f);
            CCPoint cur = this->getPosition();
            this->setPosition({
                cur.x + (m_targetPos.x - cur.x) * t,
                cur.y + (m_targetPos.y - cur.y) * t
            });
        } else {
            this->setPosition(m_targetPos);
        }

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        CCPoint p = this->getPosition();
        this->setPosition({
            std::clamp(p.x, 16.0f, std::max(20.0f, winSize.width - 16.0f)),
            std::clamp(p.y, 16.0f, std::max(20.0f, winSize.height - 16.0f))
        });
    }

    bool handleTouchBegan(CCTouch* touch) {
        if (!touch || !shouldShow() || isAnyMenuOpen() || !m_sprite) return false;
        CCPoint loc = touch->getLocation();
        float radius = 26.0f * m_scale;
        if (ccpDistance(loc, this->getPosition()) > radius) {
            return false;
        }

        m_isTouching = true;
        m_isDragging = false;
        m_touchStart = loc;

        m_sprite->stopAllActions();
        m_sprite->runAction(CCScaleTo::create(0.08f, m_scale * 0.88f));
        m_sprite->runAction(CCFadeTo::create(0.10f, 255));
        return true;
    }

    bool handleTouchMoved(CCTouch* touch) {
        if (!m_isTouching || !touch) return false;
        CCPoint loc = touch->getLocation();
        bool allowDrag = Config::get().getBool("home.floating_button.allow_drag", true);

        if (!m_isDragging && allowDrag && ccpDistance(loc, m_touchStart) > 8.0f) {
            m_isDragging = true;
        }

        if (m_isDragging) {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            m_targetPos.x = std::clamp(loc.x, 16.0f, std::max(20.0f, winSize.width - 16.0f));
            m_targetPos.y = std::clamp(loc.y, 16.0f, std::max(20.0f, winSize.height - 16.0f));
            return true;
        }
        return true; // swallow move while pressed on the ball
    }

    bool handleTouchEnded(CCTouch*) {
        if (!m_isTouching) return false;
        bool wasDrag = m_isDragging;
        m_isTouching = false;
        m_isDragging = false;

        if (m_sprite) {
            m_sprite->stopAllActions();
            m_sprite->runAction(CCEaseBackOut::create(CCScaleTo::create(0.28f, m_scale)));
            m_sprite->runAction(CCFadeTo::create(0.25f, static_cast<GLubyte>(m_idleOpacity * 255.0f)));
        }

        if (wasDrag) {
            Config::get().setFloat("home.floating_button.x", m_targetPos.x);
            Config::get().setFloat("home.floating_button.y", m_targetPos.y);
            Config::get().markDirty();
        } else {
            toggleAnyMenu();
        }
        return true;
    }

private:
    static inline AxisFloatingBall* s_instance = nullptr;
    CCSprite* m_sprite = nullptr;
    CCPoint m_targetPos{32.0f, 160.0f};
    CCPoint m_touchStart{};
    float m_scale = 0.85f;
    float m_idleOpacity = 0.55f;
    bool m_isTouching = false;
    bool m_isDragging = false;
};

#ifdef GEODE_IS_MOBILE
// ============================================================================
// Mobile On-Screen Frame Stepper Controls (EclipseMenu style)
// ============================================================================
class AxisMobileFrameStepperUI : public cocos2d::CCMenu {
public:
    static AxisMobileFrameStepperUI* create() {
        auto* ret = new AxisMobileFrameStepperUI();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    bool init() override {
        if (!CCMenu::init()) return false;
        this->setID("axis-mobile-frame-stepper"_spr);
        this->setPosition({0.0f, 0.0f});

        auto winSize = CCDirector::sharedDirector()->getWinSize();

        auto* stepSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        if (!stepSpr) return false;
        stepSpr->setFlipX(true);
        stepSpr->setScale(0.85f);
        auto* stepBtn = CCMenuItemExt::createSpriteExtra(stepSpr, [](auto) {
            hacks::getRuntimeState().stepNextFrame = true;
        });
        stepBtn->setPosition({winSize.width - 38.0f, winSize.height * 0.52f});
        stepBtn->setOpacity(190);
        this->addChild(stepBtn);

        auto* pauseLbl = CCLabelBMFont::create("||", "bigFont.fnt");
        auto* pauseSpr = CircleButtonSprite::create(pauseLbl, CircleBaseColor::DarkPurple, CircleBaseSize::Small);
        if (pauseSpr) {
            pauseSpr->setScale(0.75f);
            auto* pauseBtn = CCMenuItemExt::createSpriteExtra(pauseSpr, [](auto) {
                auto& rt = hacks::getRuntimeState();
                rt.frameStepperPaused = !rt.frameStepperPaused;
                Notification::create(
                    rt.frameStepperPaused ? "Frame Stepper: Paused" : "Frame Stepper: Running",
                    NotificationIcon::Info,
                    0.8f
                )->show();
            });
            pauseBtn->setPosition({winSize.width - 38.0f, winSize.height * 0.52f - 44.0f});
            pauseBtn->setOpacity(190);
            this->addChild(pauseBtn);
        }

        this->scheduleUpdate();
        return true;
    }

    void update(float) override {
        auto* pl = PlayLayer::get();
        bool vis = Config::get().fast().frameStepper && pl && !pl->m_isPaused && !pl->m_hasCompletedLevel;
        this->setVisible(vis);
    }
};
#endif

} // namespace

// ============================================================================
// High-priority Touch Interception for Floating Ball (QOLMod BallTouchDispatcher)
// ============================================================================
class $modify(AxisBallTouchHook, cocos2d::CCTouchDispatcher) {
    static void onModify(auto& self) {
        (void)self.setHookPriorityPre("cocos2d::CCTouchDispatcher::touches", -8008135);
    }

    void touches(cocos2d::CCSet* pTouches, cocos2d::CCEvent* pEvent, unsigned int uIndex) {
        if (pTouches) {
            if (auto* ball = AxisFloatingBall::get(); ball && ball->shouldShow() && !AxisFloatingBall::isAnyMenuOpen()) {
                if (auto* touch = static_cast<CCTouch*>(pTouches->anyObject())) {
                    switch (uIndex) {
                        case ccTouchType::CCTOUCHBEGAN:
                            if (ball->handleTouchBegan(touch)) return;
                            break;
                        case ccTouchType::CCTOUCHMOVED:
                            if (ball->handleTouchMoved(touch)) return;
                            break;
                        case ccTouchType::CCTOUCHENDED:
                        case ccTouchType::CCTOUCHCANCELLED:
                            if (ball->handleTouchEnded(touch)) return;
                            break;
                        default:
                            break;
                    }
                }
            }
        }
        CCTouchDispatcher::touches(pTouches, pEvent, uIndex);
    }
};

#ifdef GEODE_IS_MOBILE
// ============================================================================
// Mobile PauseLayer Shortcut Button + Frame Stepper On-Screen UI
// ============================================================================
class $modify(AxisMobilePauseHook, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (auto* menu = this->getChildByID("left-button-menu")) {
            auto* lbl = CCLabelBMFont::create("A", "bigFont.fnt");
            if (auto* spr = CircleButtonSprite::create(lbl, CircleBaseColor::Pink, CircleBaseSize::Small)) {
                auto* btn = CCMenuItemExt::createSpriteExtra(spr, [](auto) {
                    MobileUI::get().toggle();
                });
                btn->setID("axis-pause-button"_spr);
                menu->addChild(btn);
                menu->updateLayout();
            }
        }
    }
};

class $modify(AxisMobileUILayerHook, UILayer) {
    bool init(GJBaseGameLayer* bgl) {
        if (!UILayer::init(bgl)) return false;
        if (auto* fs = AxisMobileFrameStepperUI::create()) {
            this->addChild(fs, 950);
        }
        return true;
    }
};
#endif

// ============================================================================
// MobileUI Public Singleton API
// ============================================================================
MobileUI& MobileUI::get() {
    static MobileUI instance;
    return instance;
}

void MobileUI::ensureFloatingButton() {
    if (AxisFloatingBall::get()) return;
    if (auto* overlay = OverlayManager::get()) {
        if (auto* ball = AxisFloatingBall::create()) {
            overlay->addChild(ball, 10000);
        }
    }
}

void MobileUI::open() {
    if (s_activeMenu) return;
    if (auto* pop = AxisMobileMenu::create()) {
        pop->show();
    }
}

void MobileUI::close() {
    if (s_activeMenu) {
        s_activeMenu->closeNow();
    }
}

void MobileUI::toggle() {
    if (isOpen()) {
        close();
    } else {
        open();
    }
}

bool MobileUI::isOpen() const {
    return s_activeMenu != nullptr;
}

void MobileUI::refreshFloatingButton() {
    if (auto* ball = AxisFloatingBall::get()) {
        ball->refreshStyle();
    }
}

} // namespace axis::ui
