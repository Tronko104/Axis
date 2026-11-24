#include "MobileUI.hpp"
#include "Menu.hpp"
#include "../Core/Config.hpp"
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

namespace axis::ui {

namespace {

// ============================================================================
// Theme Helpers (synchronized with Config theme colors)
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

static cocos2d::ccColor3B getCardBgColor(bool active) {
    if (active) {
        auto acc = Config::get().getColor("home.theme.accent", {0.796f, 0.651f, 0.969f, 1.0f});
        auto bg = Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
        return {
            static_cast<GLubyte>(std::clamp(bg[0] * 0.72f + acc[0] * 0.28f, 0.0f, 1.0f) * 255.0f),
            static_cast<GLubyte>(std::clamp(bg[1] * 0.72f + acc[1] * 0.28f, 0.0f, 1.0f) * 255.0f),
            static_cast<GLubyte>(std::clamp(bg[2] * 0.72f + acc[2] * 0.28f, 0.0f, 1.0f) * 255.0f)
        };
    }
    auto bg = Config::get().getColor("home.theme.background", {0.118f, 0.118f, 0.180f, 1.0f});
    return {
        static_cast<GLubyte>(std::clamp(bg[0] + 0.045f, 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[1] + 0.045f, 0.0f, 1.0f) * 255.0f),
        static_cast<GLubyte>(std::clamp(bg[2] + 0.060f, 0.0f, 1.0f) * 255.0f)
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

static cocos2d::CCSprite* makeIconSprite(char const* spritePath, float targetSize, cocos2d::ccColor3B color = {255, 255, 255}) {
    if (!spritePath || !spritePath[0]) return nullptr;
    auto* spr = CCSprite::create(spritePath);
    if (!spr) return nullptr;
    auto sz = spr->getContentSize();
    float maxDim = std::max(sz.width, sz.height);
    if (maxDim > 0.01f) {
        spr->setScale(targetSize / maxDim);
    }
    spr->setColor(color);
    return spr;
}

class AxisMobileMenu;
class AxisMacroPopup;
class AxisLabelLayoutOverlay;
static AxisMobileMenu* s_activeMenu = nullptr;
static AxisMacroPopup* s_activeMacroPopup = nullptr;
static AxisLabelLayoutOverlay* s_activeLabelEditor = nullptr;
static int s_selectedTabIndex = 1; // 0 = Favorites, 1 = Level (opened by default)

// ============================================================================
// AxisValueEditPopup: Tap any slider's numeric badge to type an exact value
// (Avoids accidental keyboard popups while scrolling the menu!)
// ============================================================================
class AxisValueEditPopup : public geode::Popup {
public:
    static AxisValueEditPopup* create(
        std::string const& title,
        float currentVal,
        float minVal,
        float maxVal,
        bool isInt,
        int decimals,
        std::function<void(float)> onApply
    ) {
        auto* ret = new AxisValueEditPopup();
        if (ret && ret->initValue(title, currentVal, minVal, maxVal, isInt, decimals, std::move(onApply))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    TextInput* m_input = nullptr;
    float m_min = 0.0f;
    float m_max = 1.0f;
    bool m_isInt = false;
    std::function<void(float)> m_onApply;

    bool initValue(
        std::string const& title,
        float currentVal,
        float minVal,
        float maxVal,
        bool isInt,
        int decimals,
        std::function<void(float)> onApply
    ) {
        if (!Popup::init(240.0f, 130.0f)) return false;
        m_min = minVal;
        m_max = maxVal;
        m_isInt = isInt;
        m_onApply = std::move(onApply);

        m_bgSprite->setVisible(false);

        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{3.0f, 3.0f});
        border->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize(m_size);
        bg->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(bg, Anchor::Center);

        auto* titleLbl = CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
        titleLbl->limitLabelWidth(180.0f, 0.45f, 0.2f);
        titleLbl->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::Top, {0.0f, -18.0f});

        m_input = TextInput::create(160.0f, "Value");
        m_input->setCommonFilter(isInt ? CommonFilter::Int : CommonFilter::Float);
        m_input->setString(isInt
            ? fmt::format("{}", static_cast<int>(std::lround(currentVal)))
            : fmt::format("{:.{}f}", currentVal, decimals));
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, {0.0f, 4.0f});

        auto* okMenu = CCMenu::create();
        okMenu->setContentSize({180.0f, 30.0f});
        auto* okSpr = NineSlice::create("square02b_001.png");
        okSpr->setContentSize({96.0f, 26.0f});
        okSpr->setColor(getAccentColor());
        auto* okLbl = CCLabelBMFont::create("Apply", "bigFont.fnt");
        okLbl->setScale(0.45f);
        okLbl->setColor({20, 20, 34});
        okSpr->addChildAtPosition(okLbl, Anchor::Center);

        auto* okBtn = CCMenuItemExt::createSpriteExtra(okSpr, [this](auto) {
            applyAndClose();
        });
        okMenu->addChildAtPosition(okBtn, Anchor::Center);
        m_mainLayer->addChildAtPosition(okMenu, Anchor::Bottom, {0.0f, 20.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({m_size.width - 16.0f, m_size.height - 16.0f});
            m_closeBtn->setScale(0.65f);
        }
        return true;
    }

    void applyAndClose() {
        if (m_input) {
            std::string s = m_input->getString();
            if (!s.empty() && s != "-" && s != ".") {
                try {
                    float val = std::clamp(std::stof(s), m_min, m_max);
                    if (m_isInt) val = std::round(val);
                    if (m_onApply) m_onApply(val);
                } catch (...) {}
            }
        }
        this->onClose(nullptr);
    }
};

class AxisTextEditPopup : public geode::Popup {
public:
    static AxisTextEditPopup* create(
        std::string const& title,
        std::string const& initialText,
        std::string const& placeholder,
        std::function<void(std::string const&)> onApply
    ) {
        auto* ret = new AxisTextEditPopup();
        if (ret && ret->initText(title, initialText, placeholder, std::move(onApply))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    TextInput* m_input = nullptr;
    std::function<void(std::string const&)> m_onApply;

    bool initText(
        std::string const& title,
        std::string const& initialText,
        std::string const& placeholder,
        std::function<void(std::string const&)> onApply
    ) {
        if (!Popup::init(260.0f, 132.0f)) return false;
        m_onApply = std::move(onApply);
        m_bgSprite->setVisible(false);

        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{3.0f, 3.0f});
        border->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize(m_size);
        bg->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(bg, Anchor::Center);

        auto* titleLbl = CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
        titleLbl->limitLabelWidth(200.0f, 0.45f, 0.2f);
        titleLbl->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::Top, {0.0f, -18.0f});

        m_input = TextInput::create(205.0f, placeholder);
        m_input->setString(initialText);
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, {0.0f, 4.0f});

        auto* okMenu = CCMenu::create();
        okMenu->setContentSize({180.0f, 30.0f});
        auto* okSpr = NineSlice::create("square02b_001.png");
        okSpr->setContentSize({104.0f, 26.0f});
        okSpr->setColor(getAccentColor());
        if (auto* ic = makeIconSprite("axis_ic_save.png"_spr, 12.0f, {20, 20, 34})) {
            okSpr->addChildAtPosition(ic, Anchor::Left, {14.0f, 0.0f});
        }
        auto* okLbl = CCLabelBMFont::create("Apply", "bigFont.fnt");
        okLbl->setScale(0.43f);
        okLbl->setColor({20, 20, 34});
        okSpr->addChildAtPosition(okLbl, Anchor::Center, {7.0f, 0.0f});

        auto* okBtn = CCMenuItemExt::createSpriteExtra(okSpr, [this](auto) {
            if (m_input && m_onApply) {
                m_onApply(m_input->getString());
            }
            this->onClose(nullptr);
        });
        okMenu->addChildAtPosition(okBtn, Anchor::Center);
        m_mainLayer->addChildAtPosition(okMenu, Anchor::Bottom, {0.0f, 20.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({m_size.width - 16.0f, m_size.height - 16.0f});
            m_closeBtn->setScale(0.65f);
        }
        return true;
    }
};

// ============================================================================
// AxisTouchSlider: Smooth, thumb-friendly Mauve slider (never steals scroll!)
// ============================================================================
class AxisTouchSlider : public cocos2d::CCLayer {
public:
    static AxisTouchSlider* create(
        float width,
        float minVal,
        float maxVal,
        float initialVal,
        std::function<void(float)> onSlide,
        std::function<void(float)> onEnd = nullptr
    ) {
        auto* ret = new AxisTouchSlider();
        if (ret && ret->initSlider(width, minVal, maxVal, initialVal, std::move(onSlide), std::move(onEnd))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void setRangedValue(float val) {
        float span = std::max(0.0001f, m_max - m_min);
        m_t = std::clamp((val - m_min) / span, 0.0f, 1.0f);
        updateVisuals();
    }

    float getRangedValue() const {
        return m_min + (m_max - m_min) * m_t;
    }

protected:
    float m_width = 160.0f;
    float m_min = 0.0f;
    float m_max = 1.0f;
    float m_t = 0.0f;
    NineSlice* m_track = nullptr;
    NineSlice* m_fill = nullptr;
    CCSprite* m_thumb = nullptr;
    bool m_dragging = false;
    std::function<void(float)> m_onSlide;
    std::function<void(float)> m_onEnd;

    bool initSlider(
        float width,
        float minVal,
        float maxVal,
        float initialVal,
        std::function<void(float)> onSlide,
        std::function<void(float)> onEnd
    ) {
        if (!CCLayer::init()) return false;
        m_width = std::max(60.0f, width);
        m_min = minVal;
        m_max = maxVal;
        m_onSlide = std::move(onSlide);
        m_onEnd = std::move(onEnd);

        this->ignoreAnchorPointForPosition(false);
        this->setContentSize({m_width, 22.0f});
        this->setTouchMode(kCCTouchesOneByOne);
        this->setTouchEnabled(true);
        this->setTouchPriority(-129);

        m_track = NineSlice::create("square02b_001.png");
        m_track->setContentSize({m_width - 12.0f, 5.0f});
        m_track->setColor({28, 28, 42});
        m_track->setPosition({m_width * 0.5f, 11.0f});
        this->addChild(m_track, 1);

        m_fill = NineSlice::create("square02b_001.png");
        m_fill->setAnchorPoint({0.0f, 0.5f});
        m_fill->setPosition({6.0f, 11.0f});
        m_fill->setColor(getAccentColor());
        this->addChild(m_fill, 2);

        m_thumb = CCSprite::create("sliderthumb.png");
        if (!m_thumb) {
            m_thumb = CCSprite::createWithSpriteFrameName("GJ_button_01.png");
        }
        if (m_thumb) {
            m_thumb->setScale(0.62f);
            m_thumb->setColor({245, 240, 255});
            this->addChild(m_thumb, 3);
        }

        setRangedValue(initialVal);
        return true;
    }

    void updateVisuals() {
        float usable = std::max(1.0f, m_width - 12.0f);
        float x = 6.0f + usable * m_t;
        if (m_fill) {
            m_fill->setContentSize({std::max(3.0f, usable * m_t), 5.0f});
            m_fill->setColor(getAccentColor());
        }
        if (m_thumb) {
            m_thumb->setPosition({x, 11.0f});
        }
    }

    void updateFromTouch(CCTouch* touch) {
        if (!touch) return;
        CCPoint local = this->convertToNodeSpace(touch->getLocation());
        float usable = std::max(1.0f, m_width - 12.0f);
        m_t = std::clamp((local.x - 6.0f) / usable, 0.0f, 1.0f);
        updateVisuals();
        if (m_onSlide) m_onSlide(getRangedValue());
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!touch || !this->isVisible()) return false;
        // Walk ancestors to make sure parent scroll/popup is visible
        for (CCNode* p = this->getParent(); p; p = p->getParent()) {
            if (!p->isVisible()) return false;
        }
        CCPoint local = this->convertToNodeSpace(touch->getLocation());
        if (local.x < -8.0f || local.x > m_width + 8.0f || local.y < -6.0f || local.y > 28.0f) {
            return false;
        }
        m_dragging = true;
        if (m_thumb) m_thumb->setScale(0.74f);
        updateFromTouch(touch);
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (!m_dragging) return;
        updateFromTouch(touch);
    }

    void ccTouchEnded(CCTouch* touch, CCEvent*) override {
        if (!m_dragging) return;
        m_dragging = false;
        if (m_thumb) m_thumb->setScale(0.62f);
        updateFromTouch(touch);
        if (m_onEnd) m_onEnd(getRangedValue());
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* ev) override {
        ccTouchEnded(touch, ev);
    }
};

// ============================================================================
// MobileContentBuilder: QOLMod 2-Column Grid + Full-Row Tap + Touch Sliders
// ============================================================================
class AxisMobileOptionsPopup;
using OptionsBuilderFn = std::function<void(class MobileContentBuilder&)>;

class MobileContentBuilder {
public:
    MobileContentBuilder(CCNode* contentLayer, float width)
        : m_parent(contentLayer), m_width(width) {}

    ~MobileContentBuilder() {
        flushPendingGrid();
    }

    void finalize() {
        flushPendingGrid();
    }

    void setFavoriteCallback(std::function<void()> cb) {
        m_onFavToggled = std::move(cb);
    }

    void addHeader(std::string const& title) {
        flushPendingGrid();
        auto* row = CCNode::create();
        row->setContentSize({m_width, 19.0f});

        auto* lbl = CCLabelBMFont::create(title.c_str(), "goldFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 12.0f, 0.44f, 0.2f);
        lbl->setColor(getAccentColor());
        row->addChildAtPosition(lbl, Anchor::Left, {4.0f, 0.0f});

        auto* line = CCLayerColor::create({203, 166, 247, 70}, m_width - 8.0f, 1.0f);
        line->setPosition({4.0f, 1.0f});
        row->addChild(line);

        m_parent->addChild(row);
    }

    void addNote(std::string const& text) {
        flushPendingGrid();
        auto* row = CCNode::create();
        row->setContentSize({m_width, 18.0f});
        auto* lbl = CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 14.0f, 0.62f, 0.3f);
        lbl->setColor({185, 190, 210});
        row->addChildAtPosition(lbl, Anchor::Left, {6.0f, 0.0f});
        m_parent->addChild(row);
    }

    // 2-column grid item (QOLMod-style): whole row card + checkbox are tappable!
    void addToggle(
        std::string const& label,
        std::string const& key,
        OptionsBuilderFn optionsFn = nullptr,
        std::function<void(bool)> onChanged = nullptr
    ) {
        float colW = (m_width - 4.0f) * 0.5f;
        auto* card = makeToggleCard(colW, label, key, std::move(optionsFn), std::move(onChanged));
        pushGridItem(card);
    }

    // Full-width row toggle + color swatch (cleanly spaced in popups / Universal)
    void addToggleWithColor(
        std::string const& label,
        std::string const& toggleKey,
        std::string const& colorKey,
        std::function<void()> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 30.0f});

        bool curVal = Config::get().getBool(toggleKey, false);
        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 28.0f});
        bg->setColor(getCardBgColor(curVal));
        bg->setOpacity(curVal ? 215 : 170);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* toggler = CCMenuItemExt::createTogglerWithStandardSprites(0.70f, [toggleKey, bg, onChanged](CCMenuItemToggler* sender) {
            bool newVal = !sender->isToggled();
            Config::get().setBool(toggleKey, newVal);
            Config::get().markDirty();
            if (bg) {
                bg->setColor(getCardBgColor(newVal));
                bg->setOpacity(newVal ? 215 : 170);
            }
            if (onChanged) onChanged();
        });
        toggler->toggle(curVal);
        menu->addChildAtPosition(toggler, Anchor::Left, {16.0f, 0.0f});

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 78.0f, 0.42f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {33.0f, 0.0f});

        // Wide invisible hit area over label so tapping the text also toggles!
        auto* tapHit = CCNode::create();
        tapHit->setContentSize({m_width - 70.0f, 28.0f});
        auto* tapBtn = CCMenuItemExt::createSpriteExtra(tapHit, [toggler](auto) {
            if (toggler) toggler->activate();
        });
        tapBtn->m_scaleMultiplier = 1.0f;
        menu->addChildAtPosition(tapBtn, Anchor::Left, {(m_width - 70.0f) * 0.5f + 26.0f, 0.0f});

        auto* swatch = ColorChannelSprite::create();
        swatch->setScale(0.60f);
        swatch->setColor(to3B(Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f})));
        auto* colBtn = CCMenuItemExt::createSpriteExtra(swatch, [colorKey, swatch, onChanged](auto) {
            auto c = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
            auto* picker = ColorPickPopup::create(to4B(c));
            picker->setCallback([colorKey, swatch, onChanged](cocos2d::ccColor4B const& chosen) {
                Config::get().setColor(colorKey, {
                    chosen.r / 255.0f, chosen.g / 255.0f, chosen.b / 255.0f, chosen.a / 255.0f
                });
                Config::get().markDirty();
                if (swatch) swatch->setColor({chosen.r, chosen.g, chosen.b});
                if (onChanged) onChanged();
            });
            picker->show();
        });
        menu->addChildAtPosition(colBtn, Anchor::Right, {-18.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addColor(
        std::string const& label,
        std::string const& colorKey,
        std::function<void()> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 30.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 28.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 60.0f, 0.42f, 0.2f);
        menu->addChildAtPosition(lbl, Anchor::Left, {10.0f, 0.0f});

        auto* swatch = ColorChannelSprite::create();
        swatch->setScale(0.60f);
        swatch->setColor(to3B(Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f})));
        auto* colBtn = CCMenuItemExt::createSpriteExtra(swatch, [colorKey, swatch, onChanged](auto) {
            auto c = Config::get().getColor(colorKey, {1.0f, 1.0f, 1.0f, 1.0f});
            auto* picker = ColorPickPopup::create(to4B(c));
            picker->setCallback([colorKey, swatch, onChanged](cocos2d::ccColor4B const& chosen) {
                Config::get().setColor(colorKey, {
                    chosen.r / 255.0f, chosen.g / 255.0f, chosen.b / 255.0f, chosen.a / 255.0f
                });
                Config::get().markDirty();
                if (swatch) swatch->setColor({chosen.r, chosen.g, chosen.b});
                if (onChanged) onChanged();
            });
            picker->show();
        });
        menu->addChildAtPosition(colBtn, Anchor::Right, {-18.0f, 0.0f});

        m_parent->addChild(menu);
    }

    // Smooth draggable touch slider + clickable value badge to enter exact values
    void addFloatSlider(
        std::string const& label,
        std::string const& key,
        float minVal,
        float maxVal,
        int decimals = 2,
        std::string const& suffix = "",
        std::function<void(float)> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* container = CCNode::create();
        container->setContentSize({m_width, 40.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 38.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        container->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 84.0f, 0.38f, 0.18f);
        container->addChildAtPosition(lbl, Anchor::TopLeft, {8.0f, -10.0f});

        float initVal = std::clamp(Config::get().getFloat(key, minVal), minVal, maxVal);
        auto fmtVal = [decimals, suffix](float v) {
            return fmt::format("{:.{}f}{}", v, decimals, suffix);
        };

        auto* valBadgeBg = NineSlice::create("square02b_001.png");
        valBadgeBg->setContentSize({64.0f, 15.0f});
        valBadgeBg->setColor(getAccentColor());
        valBadgeBg->setOpacity(225);
        auto* valLbl = CCLabelBMFont::create(fmtVal(initVal).c_str(), "bigFont.fnt");
        valLbl->limitLabelWidth(58.0f, 0.31f, 0.16f);
        valLbl->setColor({20, 20, 34});
        valBadgeBg->addChildAtPosition(valLbl, Anchor::Center);

        AxisTouchSlider* slider = nullptr;
        slider = AxisTouchSlider::create(
            m_width - 14.0f, minVal, maxVal, initVal,
            [key, decimals, suffix, valLbl, onChanged, fmtVal](float val) {
                Config::get().setFloat(key, val);
                Config::get().syncFastCache();
                if (valLbl) {
                    valLbl->setString(fmtVal(val).c_str());
                    valLbl->limitLabelWidth(58.0f, 0.31f, 0.16f);
                }
                if (onChanged) onChanged(val);
            },
            [key](float val) {
                Config::get().setFloat(key, val);
                Config::get().markDirty();
            }
        );
        container->addChildAtPosition(slider, Anchor::Bottom, {0.0f, 12.0f});

        auto* badgeMenu = CCMenu::create();
        badgeMenu->setContentSize({68.0f, 17.0f});
        auto* valBtn = CCMenuItemExt::createSpriteExtra(valBadgeBg, [label, key, minVal, maxVal, decimals, fmtVal, valLbl, slider, onChanged](auto) {
            float cur = Config::get().getFloat(key, minVal);
            auto* pop = AxisValueEditPopup::create(label, cur, minVal, maxVal, false, decimals,
                [key, fmtVal, valLbl, slider, onChanged](float v) {
                    Config::get().setFloat(key, v);
                    Config::get().markDirty();
                    if (valLbl) {
                        valLbl->setString(fmtVal(v).c_str());
                        valLbl->limitLabelWidth(58.0f, 0.31f, 0.16f);
                    }
                    if (slider) slider->setRangedValue(v);
                    if (onChanged) onChanged(v);
                });
            if (pop) pop->show();
        });
        badgeMenu->addChildAtPosition(valBtn, Anchor::Center);
        container->addChildAtPosition(badgeMenu, Anchor::TopRight, {-38.0f, -10.0f});

        m_parent->addChild(container);
    }

    void addIntSlider(
        std::string const& label,
        std::string const& key,
        int minVal,
        int maxVal,
        std::string const& suffix = "",
        std::function<void(int)> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* container = CCNode::create();
        container->setContentSize({m_width, 40.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 38.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        container->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 84.0f, 0.38f, 0.18f);
        container->addChildAtPosition(lbl, Anchor::TopLeft, {8.0f, -10.0f});

        int initVal = std::clamp(Config::get().getInt(key, minVal), minVal, maxVal);
        auto fmtVal = [suffix](int v) {
            return fmt::format("{}{}", v, suffix);
        };

        auto* valBadgeBg = NineSlice::create("square02b_001.png");
        valBadgeBg->setContentSize({64.0f, 15.0f});
        valBadgeBg->setColor(getAccentColor());
        valBadgeBg->setOpacity(225);
        auto* valLbl = CCLabelBMFont::create(fmtVal(initVal).c_str(), "bigFont.fnt");
        valLbl->limitLabelWidth(58.0f, 0.31f, 0.16f);
        valLbl->setColor({20, 20, 34});
        valBadgeBg->addChildAtPosition(valLbl, Anchor::Center);

        AxisTouchSlider* slider = nullptr;
        slider = AxisTouchSlider::create(
            m_width - 14.0f, static_cast<float>(minVal), static_cast<float>(maxVal), static_cast<float>(initVal),
            [key, minVal, maxVal, valLbl, onChanged, fmtVal](float val) {
                int iv = std::clamp(static_cast<int>(std::lround(val)), minVal, maxVal);
                Config::get().setInt(key, iv);
                Config::get().syncFastCache();
                if (valLbl) {
                    valLbl->setString(fmtVal(iv).c_str());
                    valLbl->limitLabelWidth(58.0f, 0.31f, 0.16f);
                }
                if (onChanged) onChanged(iv);
            },
            [key, minVal, maxVal](float val) {
                int iv = std::clamp(static_cast<int>(std::lround(val)), minVal, maxVal);
                Config::get().setInt(key, iv);
                Config::get().markDirty();
            }
        );
        container->addChildAtPosition(slider, Anchor::Bottom, {0.0f, 12.0f});

        auto* badgeMenu = CCMenu::create();
        badgeMenu->setContentSize({68.0f, 17.0f});
        auto* valBtn = CCMenuItemExt::createSpriteExtra(valBadgeBg, [label, key, minVal, maxVal, fmtVal, valLbl, slider, onChanged](auto) {
            int cur = Config::get().getInt(key, minVal);
            auto* pop = AxisValueEditPopup::create(label, static_cast<float>(cur),
                static_cast<float>(minVal), static_cast<float>(maxVal), true, 0,
                [key, minVal, maxVal, fmtVal, valLbl, slider, onChanged](float v) {
                    int iv = std::clamp(static_cast<int>(std::lround(v)), minVal, maxVal);
                    Config::get().setInt(key, iv);
                    Config::get().markDirty();
                    if (valLbl) {
                        valLbl->setString(fmtVal(iv).c_str());
                        valLbl->limitLabelWidth(58.0f, 0.31f, 0.16f);
                    }
                    if (slider) slider->setRangedValue(static_cast<float>(iv));
                    if (onChanged) onChanged(iv);
                });
            if (pop) pop->show();
        });
        badgeMenu->addChildAtPosition(valBtn, Anchor::Center);
        container->addChildAtPosition(badgeMenu, Anchor::TopRight, {-38.0f, -10.0f});

        m_parent->addChild(container);
    }

    void addCycle(
        std::string const& label,
        std::string const& key,
        std::vector<std::string> options,
        std::function<void(int)> onChanged = nullptr
    ) {
        if (options.empty()) return;
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 30.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 28.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width - 154.0f, 0.40f, 0.18f);
        menu->addChildAtPosition(lbl, Anchor::Left, {8.0f, 0.0f});

        int cur = std::clamp(Config::get().getInt(key, 0), 0, static_cast<int>(options.size()) - 1);
        auto* valLbl = CCLabelBMFont::create(options[cur].c_str(), "bigFont.fnt");
        valLbl->limitLabelWidth(90.0f, 0.37f, 0.18f);
        valLbl->setColor(getAccentColor());
        menu->addChildAtPosition(valLbl, Anchor::Right, {-68.0f, 0.0f});

        auto* leftSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        leftSpr->setScale(0.46f);
        auto* leftBtn = CCMenuItemExt::createSpriteExtra(leftSpr, [key, options, valLbl, onChanged](auto) {
            int count = static_cast<int>(options.size());
            int idx = (Config::get().getInt(key, 0) - 1 + count) % count;
            Config::get().setInt(key, idx);
            Config::get().markDirty();
            if (valLbl) {
                valLbl->setString(options[idx].c_str());
                valLbl->limitLabelWidth(90.0f, 0.37f, 0.18f);
            }
            if (onChanged) onChanged(idx);
        });
        menu->addChildAtPosition(leftBtn, Anchor::Right, {-124.0f, 0.0f});

        auto* rightSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        rightSpr->setScale(0.46f);
        rightSpr->setFlipX(true);
        auto* rightBtn = CCMenuItemExt::createSpriteExtra(rightSpr, [key, options, valLbl, onChanged](auto) {
            int count = static_cast<int>(options.size());
            int idx = (Config::get().getInt(key, 0) + 1) % count;
            Config::get().setInt(key, idx);
            Config::get().markDirty();
            if (valLbl) {
                valLbl->setString(options[idx].c_str());
                valLbl->limitLabelWidth(90.0f, 0.37f, 0.18f);
            }
            if (onChanged) onChanged(idx);
        });
        menu->addChildAtPosition(rightBtn, Anchor::Right, {-14.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addTextInput(
        std::string const& label,
        std::string const& key,
        std::string const& placeholder,
        std::function<void(std::string const&)> onChanged = nullptr
    ) {
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 32.0f});

        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({m_width - 2.0f, 30.0f});
        bg->setColor(getCardBgColor(false));
        bg->setOpacity(175);
        menu->addChildAtPosition(bg, Anchor::Center);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(m_width * 0.36f, 0.38f, 0.18f);
        menu->addChildAtPosition(lbl, Anchor::Left, {8.0f, 0.0f});

        auto* input = TextInput::create(m_width * 0.54f, placeholder);
        input->setScale(0.76f);
        input->setString(Config::get().getString(key, ""));
        input->setCallback([key, onChanged](std::string const& s) {
            Config::get().setString(key, s);
            Config::get().markDirty();
            if (onChanged) onChanged(s);
        });
        menu->addChildAtPosition(input, Anchor::Right, {-m_width * 0.25f - 8.0f, 0.0f});

        m_parent->addChild(menu);
    }

    void addButton(
        std::string const& label,
        std::function<void()> onClick,
        bool accent = false,
        char const* iconPath = nullptr
    ) {
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 30.0f});

        auto* spr = NineSlice::create("square02b_001.png");
        spr->setContentSize({m_width - 4.0f, 26.0f});
        spr->setColor(accent ? getAccentColor() : getCardBgColor(false));
        spr->setOpacity(accent ? 235 : 210);

        ccColor3B fg = accent ? ccColor3B{20, 20, 34} : ccColor3B{245, 246, 252};
        bool hasIcon = false;
        if (auto* ic = makeIconSprite(iconPath, 13.0f, accent ? fg : getAccentColor())) {
            spr->addChildAtPosition(ic, Anchor::Left, {14.0f, 0.0f});
            hasIcon = true;
        }

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->limitLabelWidth(m_width - (hasIcon ? 42.0f : 22.0f), 0.41f, 0.18f);
        if (accent) lbl->setColor(fg);
        spr->addChildAtPosition(lbl, Anchor::Center, {hasIcon ? 7.0f : 0.0f, 0.0f});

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
        bool accent2 = false,
        char const* icon1 = nullptr,
        char const* icon2 = nullptr
    ) {
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 29.0f});
        float btnW = (m_width - 8.0f) * 0.5f;

        auto makeBtn = [&](std::string const& label, std::function<void()> cb, bool accent, char const* iconPath, Anchor anchor, float xOff) {
            auto* spr = NineSlice::create("square02b_001.png");
            spr->setContentSize({btnW, 25.0f});
            spr->setColor(accent ? getAccentColor() : getCardBgColor(false));
            spr->setOpacity(accent ? 235 : 210);
            ccColor3B fg = accent ? ccColor3B{20, 20, 34} : ccColor3B{245, 246, 252};
            bool hasIcon = false;
            if (auto* ic = makeIconSprite(iconPath, 12.0f, accent ? fg : getAccentColor())) {
                spr->addChildAtPosition(ic, Anchor::Left, {12.0f, 0.0f});
                hasIcon = true;
            }
            auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
            lbl->limitLabelWidth(btnW - (hasIcon ? 30.0f : 12.0f), 0.38f, 0.17f);
            if (accent) lbl->setColor(fg);
            spr->addChildAtPosition(lbl, Anchor::Center, {hasIcon ? 6.0f : 0.0f, 0.0f});

            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
                if (cb) cb();
            });
            menu->addChildAtPosition(btn, anchor, {xOff, 0.0f});
        };

        makeBtn(label1, std::move(cb1), accent1, icon1, Anchor::Left, btnW * 0.5f + 2.0f);
        makeBtn(label2, std::move(cb2), accent2, icon2, Anchor::Right, -(btnW * 0.5f + 2.0f));
        m_parent->addChild(menu);
    }

    void addButtonRow(std::vector<std::pair<std::string, std::function<void()>>> items) {
        if (items.empty()) return;
        flushPendingGrid();
        auto* menu = CCMenu::create();
        menu->setContentSize({m_width, 28.0f});
        int n = static_cast<int>(items.size());
        float gap = 4.0f;
        float btnW = (m_width - gap * static_cast<float>(n - 1) - 2.0f) / static_cast<float>(n);
        for (int i = 0; i < n; ++i) {
            auto* spr = NineSlice::create("square02b_001.png");
            spr->setContentSize({btnW, 24.0f});
            spr->setColor(getCardBgColor(false));
            spr->setOpacity(210);
            auto* lbl = CCLabelBMFont::create(items[i].first.c_str(), "bigFont.fnt");
            lbl->limitLabelWidth(btnW - 8.0f, 0.36f, 0.16f);
            lbl->setColor(getAccentColor());
            spr->addChildAtPosition(lbl, Anchor::Center);

            auto cb = items[i].second;
            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
                if (cb) cb();
            });
            float cx = 1.0f + btnW * 0.5f + static_cast<float>(i) * (btnW + gap);
            btn->setPosition({cx, 14.0f});
            menu->addChild(btn);
        }
        m_parent->addChild(menu);
    }

private:
    CCNode* m_parent = nullptr;
    float m_width = 320.0f;
    CCNode* m_pendingLeftCard = nullptr;
    std::function<void()> m_onFavToggled;

    CCNode* makeToggleCard(
        float colW,
        std::string const& label,
        std::string const& key,
        OptionsBuilderFn optionsFn,
        std::function<void(bool)> onChanged
    );

    void pushGridItem(CCNode* card) {
        if (!m_pendingLeftCard) {
            m_pendingLeftCard = card;
        } else {
            auto* row = CCNode::create();
            row->setContentSize({m_width, 29.0f});
            m_pendingLeftCard->setPosition({0.0f, 0.0f});
            card->setPosition({m_width - card->getContentWidth(), 0.0f});
            row->addChild(m_pendingLeftCard);
            row->addChild(card);
            m_parent->addChild(row);
            m_pendingLeftCard = nullptr;
        }
    }

    void flushPendingGrid() {
        if (m_pendingLeftCard) {
            auto* row = CCNode::create();
            row->setContentSize({m_width, 29.0f});
            m_pendingLeftCard->setPosition({0.0f, 0.0f});
            row->addChild(m_pendingLeftCard);
            m_parent->addChild(row);
            m_pendingLeftCard = nullptr;
        }
    }
};

// ============================================================================
// AxisMobileOptionsPopup: Modal Options Popup (with 2-column grid + Sliders)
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
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* panel = NineSlice::create("square02b_001.png");
        panel->setContentSize(m_size);
        panel->setColor(getPanelBgColor());
        m_mainLayer->addChildAtPosition(panel, Anchor::Center);

        auto* titleLbl = CCLabelBMFont::create(title.c_str(), "bigFont.fnt");
        titleLbl->limitLabelWidth(290.0f, 0.52f, 0.25f);
        titleLbl->setColor(getAccentColor());
        m_mainLayer->addChildAtPosition(titleLbl, Anchor::Top, {0.0f, -18.0f});

        if (m_closeBtn) {
            m_closeBtn->setPosition({m_size.width - 18.0f, m_size.height - 18.0f});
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

        {
            MobileContentBuilder contentBuilder(scroll->m_contentLayer, listSize.width - 8.0f);
            if (builder) builder(contentBuilder);
            contentBuilder.finalize();
        }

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

CCNode* MobileContentBuilder::makeToggleCard(
    float colW,
    std::string const& label,
    std::string const& key,
    OptionsBuilderFn optionsFn,
    std::function<void(bool)> onChanged
) {
    auto* menu = CCMenu::create();
    menu->setContentSize({colW, 28.0f});
    menu->setAnchorPoint({0.0f, 0.0f});

    bool curVal = Config::get().getBool(key, false);
    auto* bg = NineSlice::create("square02b_001.png");
    bg->setContentSize({colW, 27.0f});
    bg->setColor(getCardBgColor(curVal));
    bg->setOpacity(curVal ? 225 : 170);
    menu->addChildAtPosition(bg, Anchor::Center);

    bool isCheating = Config::get().isKeyFlaggedByRuleset(key);
    auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
    lbl->setAnchorPoint({0.0f, 0.5f});
    float rightReserve = optionsFn ? 44.0f : 24.0f;
    float textMaxW = std::max(40.0f, colW - 28.0f - rightReserve);
    lbl->limitLabelWidth(textMaxW, 0.35f, 0.15f);
    lbl->setColor(isCheating ? ccColor3B{243, 165, 188} : ccColor3B{245, 246, 252});
    menu->addChildAtPosition(lbl, Anchor::Left, {26.0f, 0.0f});

    auto* toggler = CCMenuItemExt::createTogglerWithStandardSprites(0.62f, [key, bg, onChanged](CCMenuItemToggler* sender) {
        bool newVal = !sender->isToggled();
        Config::get().setBool(key, newVal);
        Config::get().markDirty();
        if (bg) {
            bg->setColor(getCardBgColor(newVal));
            bg->setOpacity(newVal ? 225 : 170);
        }
        if (onChanged) onChanged(newVal);
    });
    toggler->toggle(curVal);
    menu->addChildAtPosition(toggler, Anchor::Left, {13.5f, 0.0f});

    // Make the label/card area toggle the hack on tap (stopping before star/gear icons)
    float tapW = std::max(40.0f, colW - rightReserve);
    auto* tapZone = CCNode::create();
    tapZone->setContentSize({tapW, 27.0f});
    auto* rowTapBtn = CCMenuItemExt::createSpriteExtra(tapZone, [toggler](auto) {
        if (toggler) toggler->activate();
    });
    rowTapBtn->m_scaleMultiplier = 1.0f;
    menu->addChildAtPosition(rowTapBtn, Anchor::Left, {tapW * 0.5f + 1.0f, 0.0f});

    // Crisp Lucide Star favorite button: gray outline by default, yellow filled when saved
    bool isFav = Config::get().isFavorite(key);
    auto* starOff = makeIconSprite("axis_ic_star.png"_spr, 11.5f, {135, 140, 165});
    auto* starOn = makeIconSprite("axis_ic_star_fill.png"_spr, 11.5f, {255, 212, 68});
    if (starOff && starOn) {
        starOff->setOpacity(115);
        auto onFavCb = m_onFavToggled;
        auto* favToggler = CCMenuItemExt::createToggler(starOn, starOff, [key, label, onFavCb](CCMenuItemToggler*) {
            Config::get().toggleFavorite(key, label);
            if (onFavCb) {
                Loader::get()->queueInMainThread([onFavCb] { onFavCb(); });
            }
        });
        favToggler->toggle(isFav);
        float starX = optionsFn ? -31.0f : -12.0f;
        menu->addChildAtPosition(favToggler, Anchor::Right, {starX, 0.0f});
    }

    if (optionsFn) {
        CCSprite* gearSpr = makeIconSprite("axis_ic_settings.png"_spr, 12.5f, getAccentColor());
        if (!gearSpr) {
            gearSpr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn02_001.png");
            if (gearSpr) gearSpr->setScale(0.48f);
        }
        if (gearSpr) {
            auto* gearBtn = CCMenuItemExt::createSpriteExtra(gearSpr, [label, optionsFn](auto) {
                if (auto* pop = AxisMobileOptionsPopup::create(label, optionsFn)) {
                    pop->show();
                }
            });
            menu->addChildAtPosition(gearBtn, Anchor::Right, {-12.0f, 0.0f});
        }
    }

    return menu;
}

// ============================================================================
// Options Builders & Search Registry (Android-Relevant Working Hacks Only!)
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
        "Top-left", "Top-right", "Bottom-left", "Bottom-right",
        "Top-centre", "Bottom-centre", "Center-left", "Center-right", "Centre"
    };
    b.addCycle("Position", key + ".pos", kPositions);
    b.addToggle("Show Units", key + ".units");
    if (extra) extra(b);
}

static OptionsBuilderFn makeNoclipOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Player 1", "level.noclip.p1");
        b.addToggle("Player 2", "level.noclip.p2");
        b.addToggle("Passable Plat", "level.noclip.passable_plat");
        b.addToggleWithColor("Noclip Tint", "level.noclip.tint", "level.noclip.tint_color");
    };
}

static OptionsBuilderFn makeNoclipLimitsOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Accuracy Limit", "level.noclip_limits.acc_on");
        b.addFloatSlider("Min Accuracy", "level.noclip_limits.acc_limit", 50.0f, 100.0f, 1, "%");
        b.addToggle("Death Limit", "level.noclip_limits.deaths_on");
        b.addIntSlider("Max Deaths", "level.noclip_limits.deaths_limit", 1, 100, "");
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
        b.addToggle("Player Box", "level.show_hitboxes.player");
        b.addToggle("Inner Box", "level.show_hitboxes.player_col");
        b.addToggle("Fill Hitboxes", "level.show_hitboxes.fill");
        b.addToggleWithColor("Solids", "level.show_hitboxes.solids", "level.show_hitboxes.solids_color");
        b.addToggleWithColor("Hazards", "level.show_hitboxes.hazards", "level.show_hitboxes.hazards_color");
        b.addToggleWithColor("Passable", "level.show_hitboxes.passable", "level.show_hitboxes.passable_color");
        b.addToggleWithColor("Specials", "level.show_hitboxes.specials", "level.show_hitboxes.specials_color");
        b.addFloatSlider("Opacity", "level.show_hitboxes.opacity", 5.0f, 100.0f, 0, "%");
        b.addFloatSlider("Stroke Size", "level.show_hitboxes.stroke", 0.25f, 5.0f, 2, "");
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
        b.addToggle("Require Hitboxes", "level.show_hitboxes_trail.require_hitboxes");
        b.addToggle("Highlight Half-Ticks", "level.show_hitboxes_trail.highlight_halfticks");
        b.addIntSlider("Trail Length", "level.show_hitboxes_trail.max_draw", 10, 1200, "");
        b.addFloatSlider("Trail Opacity", "level.show_hitboxes_trail.opacity", 5.0f, 100.0f, 0, "%");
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
        b.addToggle("On-Screen Arrows", "level.startpos_switcher.classic_ui");
        b.addToggle("Hide HUD", "level.startpos_switcher.hide_ui");
        b.addToggle("Allow in Rated", "level.startpos_switcher.allow_rated");
        b.addToggle("Disable Practice", "level.startpos_switcher.disable_practice");
        b.addToggle("Switch on Death", "level.startpos_switcher.switch_after_death");
        b.addFloatSlider("Switcher Scale", "level.startpos_switcher.ui_scale", 0.4f, 2.5f, 2, "x");
        b.addSplitButtons(
            "Prev StartPos", [] { hacks::switchStartPosDelta(-1); },
            "Next StartPos", [] { hacks::switchStartPosDelta(1); }
        );
    };
}

static OptionsBuilderFn makeSmartStartPosOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Gamemode", "level.smart_startpos.gamemode");
        b.addToggle("Speed", "level.smart_startpos.speed");
        b.addToggle("Size", "level.smart_startpos.size");
        b.addToggle("Mirror", "level.smart_startpos.mirror");
    };
}

static OptionsBuilderFn makeAutoClickerOptions() {
    return [](MobileContentBuilder& b) {
        b.addIntSlider("Hold Frames", "level.auto_clicker.hold", 1, 60);
        b.addIntSlider("Release Frames", "level.auto_clicker.release", 1, 60);
        b.addIntSlider("Offset Frames", "level.auto_clicker.offset", 0, 120);
        b.addCycle("Target", "level.auto_clicker.mode", {"Both", "Player 1", "Player 2"});
    };
}

static OptionsBuilderFn makeAutoKillOptions() {
    return [](MobileContentBuilder& b) {
        b.addFloatSlider("Classic %", "level.auto_kill.classic_pct", 1.0f, 100.0f, 1, "%");
        b.addFloatSlider("Platformer (s)", "level.auto_kill.plat_time", 1.0f, 300.0f, 1, "s");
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
        b.addFloatSlider("Hazards Mult", "level.hitbox_mult.hazards_val", 0.1f, 3.0f, 2, "x");
        b.addToggle("Scale Saws", "level.hitbox_mult.saws");
        b.addFloatSlider("Saws Mult", "level.hitbox_mult.saws_val", 0.1f, 3.0f, 2, "x");
        b.addToggle("Scale Solids", "level.hitbox_mult.solids");
        b.addFloatSlider("Solids Mult", "level.hitbox_mult.solids_val", 0.1f, 3.0f, 2, "x");
    };
}

static OptionsBuilderFn makeRespawnTimeOptions() {
    return [](MobileContentBuilder& b) {
        b.addIntSlider("Delay (ms)", "level.respawn_time.ms", 0, 3000, "ms");
        b.addToggle("Ignore Speedhack", "level.respawn_time.ignore_speedhack");
    };
}

static OptionsBuilderFn makeRandomSeedOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Lock Variance", "level.random_seed.lock_variance");
        b.addIntSlider("Seed", "level.random_seed.seed", 1, 99999);
    };
}

static OptionsBuilderFn makeAccuratePctOptions() {
    return [](MobileContentBuilder& b) {
        b.addToggle("Fix 0% / Precision", "cosmetic.accurate_percentage.better_calc");
        b.addIntSlider("Decimals", "cosmetic.accurate_percentage.decimals", 0, 6);
    };
}

static OptionsBuilderFn makeWavePulseOptions() {
    return [](MobileContentBuilder& b) {
        b.addFloatSlider("Pulse Size", "cosmetic.wave_pulse_size.mult", 0.0f, 5.0f, 2, "x");
    };
}

static OptionsBuilderFn makeTrailCuttingOptions() {
    return [](MobileContentBuilder& b) {
        b.addFloatSlider("Cut Rate", "cosmetic.trail_cutting.rate", 0.1f, 5.0f, 2, "x");
    };
}

static std::vector<SearchableHack> getAllSearchableHacks() {
    return {
        // Level (working Android gameplay features only)
        {"Level", "Noclip", "level.noclip", makeNoclipOptions()},
        {"Level", "Show Hitboxes", "level.show_hitboxes", makeShowHitboxesOptions()},
        {"Level", "Noclip Limits", "level.noclip_limits", makeNoclipLimitsOptions()},
        {"Level", "Hitboxes on Death", "level.show_hitboxes_on_death", makeShowHitboxesOnDeathOptions()},
        {"Level", "Hitbox Trail", "level.show_hitboxes_trail", makeShowHitboxesTrailOptions()},
        {"Level", "No Collision", "level.no_collision", makeNoCollisionOptions()},
        {"Level", "StartPos Switcher", "level.startpos_switcher", makeStartPosOptions()},
        {"Level", "Smart StartPos", "level.smart_startpos", makeSmartStartPosOptions()},
        {"Level", "Jump Hack", "level.jump_hack", nullptr},
        {"Level", "Instant Complete", "level.instant_complete", nullptr},
        {"Level", "Practice Music", "level.practice_music", nullptr},
        {"Level", "0% Practice Win", "level.0_practice_complete", nullptr},
        {"Level", "Practice Coins", "level.collect_coins_practice", nullptr},
        {"Level", "No Chk Limit", "level.checkpoint_limit_bypass", nullptr},
        {"Level", "All Modes Plat", "level.all_modes_platformer", nullptr},
        {"Level", "Force Platformer", "level.force_platformer", nullptr},
        {"Level", "Auto Song DL", "level.auto_song_download", nullptr},
        {"Level", "Auto Pickup Coins", "level.auto_pickup_coins", makeAutoCoinsOptions()},
        {"Level", "Show Layout", "level.show_layout", makeShowLayoutOptions()},
        {"Level", "Show Triggers", "level.show_triggers", nullptr},
        {"Level", "Hitbox Mult", "level.hitbox_multiplier", makeHitboxMultOptions()},
        {"Level", "Frame Stepper", "level.frame_stepper", nullptr},
        {"Level", "Auto Clicker", "level.auto_clicker", makeAutoClickerOptions()},
        {"Level", "Auto Kill", "level.auto_kill", makeAutoKillOptions()},
        {"Level", "Respawn Delay", "level.respawn_time", makeRespawnTimeOptions()},
        {"Level", "Random Seed", "level.random_seed", makeRandomSeedOptions()},
        {"Level", "Force Ice", "level.force_ice", [](MobileContentBuilder& b) { b.addToggle("Disable Ice", "level.force_ice.disable"); }},
        {"Level", "Shipcopter", "level.shipcopter", nullptr},
        {"Level", "Pause Complete", "level.pause_during_complete", nullptr},
        {"Level", "Pause Buffering", "level.allow_pause_buffering", nullptr},
        {"Level", "Replay Checkpoint", "level.replay_last_checkpoint", nullptr},
        {"Level", "Confirm Exit", "level.confirm_exit", nullptr},
        {"Level", "Confirm Reset", "level.confirm_reset", nullptr},
        {"Level", "Confirm Full Reset", "level.confirm_full_reset", nullptr},
        {"Level", "Confirm Practice", "level.confirm_practice", nullptr},
        {"Level", "Confirm Normal", "level.confirm_normal", nullptr},

        // Cosmetic (working Android visual tweaks only; no Pause Menu softlock)
        {"Cosmetic", "Accurate %", "cosmetic.accurate_percentage", makeAccuratePctOptions()},
        {"Cosmetic", "Total Attempts", "cosmetic.show_total_attempts", nullptr},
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
        {"Cosmetic", "No Death VFX", "cosmetic.no_death_effect", nullptr},
        {"Cosmetic", "No Respawn Flash", "cosmetic.no_respawn_flash", nullptr},
        {"Cosmetic", "No Spider Dash", "cosmetic.no_spider_dash", nullptr},
        {"Cosmetic", "No Ghost Trail", "cosmetic.no_ghost_trail", nullptr},
        {"Cosmetic", "No Orb Ring", "cosmetic.no_orb_ring", nullptr},
        {"Cosmetic", "No Portal Circle", "cosmetic.no_portal_circle", nullptr},
        {"Cosmetic", "No Lightning", "cosmetic.no_portal_lightning", nullptr},
        {"Cosmetic", "No Dash Fire", "cosmetic.no_dash_fire", nullptr},
        {"Cosmetic", "No Robot Fire", "cosmetic.no_robot_fire", nullptr},
        {"Cosmetic", "No Swing Fire", "cosmetic.no_swing_fire", nullptr},
        {"Cosmetic", "No New Best", "cosmetic.no_new_best_popup", nullptr},
        {"Cosmetic", "Hide Player", "cosmetic.hide_player", nullptr},
        {"Cosmetic", "Player on Top", "cosmetic.player_on_top", nullptr},
        {"Cosmetic", "P1 on Top", "cosmetic.player_1_on_top", nullptr},
        {"Cosmetic", "StartPos Camera", "cosmetic.startpos_reset_camera", nullptr},
        {"Cosmetic", "Stop Triggers", "cosmetic.stop_triggers_on_death", nullptr},
        {"Cosmetic", "Hide Pause Btn", "cosmetic.hide_pause_button", nullptr},

        // Speed / TPS
        {"Speed/TPS", "Speedhack", "speedhack.enabled", nullptr},
        {"Speed/TPS", "Speedhack Audio", "speedhack.audio", nullptr},
        {"Speed/TPS", "Classic Speed", "speedhack.classic", nullptr},
        {"Speed/TPS", "Physics TPS", "display.physics_tps", nullptr},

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
        {"Creator", "Custom Obj Bypass", "creator.custom_object_bypass", nullptr},
        {"Creator", "Song Bypass", "creator.default_song_bypass", nullptr},
        {"Creator", "Free Scroll", "creator.free_scroll", nullptr},
        {"Creator", "Hide Editor UI", "creator.hide_ui", nullptr},
        {"Creator", "Hide Grid", "creator.hide_grid", nullptr},
        {"Creator", "Smooth Trail", "creator.smooth_editor_trail", nullptr},
        {"Creator", "Toolbox Bypass", "creator.toolbox_button_bypass", nullptr},

        // Labels (QOLMod-style)
        {"Labels", "Hide Labels", "status.hide", nullptr},
        {"Labels", "Cheat Indicator", "status.cheat_indicator", [](MobileContentBuilder& b) {
            addStatusItemOptions(b, "status.cheat_indicator", [](MobileContentBuilder& sb) {
                sb.addToggle("Hide when Legit", "status.cheat_indicator.hide_legit");
            });
        }},
        {"Labels", "FPS Counter", "status.fps", [](MobileContentBuilder& b) { addStatusItemOptions(b, "status.fps"); }},
        {"Labels", "CPS Counter", "status.cps", [](MobileContentBuilder& b) {
            addStatusItemOptions(b, "status.cps", [](MobileContentBuilder& sb) {
                sb.addToggle("Show Max", "status.cps.max");
                sb.addToggle("Show Total", "status.cps.total");
            });
        }},
        {"Labels", "Noclip Accuracy", "status.noclip_accuracy", [](MobileContentBuilder& b) {
            addStatusItemOptions(b, "status.noclip_accuracy", [](MobileContentBuilder& sb) {
                sb.addToggle("Only in Noclip", "status.noclip_accuracy.noclip_only");
                sb.addToggle("Show Prefix", "status.noclip_accuracy.prefix");
            });
        }},
        {"Labels", "Noclip Deaths", "status.noclip_deaths", [](MobileContentBuilder& b) {
            addStatusItemOptions(b, "status.noclip_deaths", [](MobileContentBuilder& sb) {
                sb.addToggle("Only in Noclip", "status.noclip_deaths.noclip_only");
            });
        }},
        {"Labels", "Percentage", "status.percentage", [](MobileContentBuilder& b) { addStatusItemOptions(b, "status.percentage"); }},
        {"Labels", "Best Run", "status.best_run", [](MobileContentBuilder& b) {
            addStatusItemOptions(b, "status.best_run", [](MobileContentBuilder& sb) {
                sb.addToggle("Accurate %", "status.best_run.accurate");
                sb.addToggle("Only Current %", "status.best_run.only_current");
            });
        }},
        {"Labels", "Hide Rec Label", "status.hide_recording_label", nullptr},

        // Universal & Settings
        {"Settings", "Safe Mode", "cheat_safety.safe_mode", nullptr},
        {"Settings", "Auto Safe Mode", "cheat_safety.auto_safe_mode", nullptr},
        {"Settings", "Safe Mode Popup", "cheat_safety.safe_mode_popup", nullptr},
        {"Settings", "Allow Low Volume", "universal.allow_low_volume", nullptr},
        {"Settings", "Compact Lists", "universal.compact_lists", nullptr},
        {"Settings", "Fast Chests", "universal.fast_chests", nullptr},
        {"Settings", "Main Menu Play", "universal.main_menu_play", nullptr},
        {"Settings", "No Audio Fade", "universal.no_music_fade_out", nullptr},
        {"Settings", "No Transition", "universal.no_transition", nullptr},
        {"Settings", "Transparent Lists", "universal.transparent_lists", nullptr},
    };
}

// ============================================================================
// AxisMobileMenu: Streamlined QOLMod × Eclipse 480x280 Popup (Zero Sidebar Scroll!)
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
        char const* icon;
        std::function<void(MobileContentBuilder&)> draw;
    };

    std::vector<TabDef> m_tabs;
    std::vector<NineSlice*> m_tabBgs;
    std::vector<CCLabelBMFont*> m_tabLabels;
    std::vector<CCSprite*> m_tabIcons;
    CCNode* m_contentHost = nullptr;
    CCLabelBMFont* m_headerSubtitle = nullptr;
    CCLabelBMFont* m_statusBadgeLbl = nullptr;
    NineSlice* m_statusBadgeBg = nullptr;
    NineSlice* m_borderBg = nullptr;
    NineSlice* m_panelBg = nullptr;
    NineSlice* m_sidebarBg = nullptr;
    NineSlice* m_contentBg = nullptr;
    bool m_searchMode = false;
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
        auto rowBg = getCardBgColor(false);
        for (size_t i = 0; i < m_tabBgs.size(); ++i) {
            bool active = (!m_searchMode && static_cast<int>(i) == s_selectedTabIndex);
            if (m_tabBgs[i]) {
                m_tabBgs[i]->setColor(active ? acc : rowBg);
                m_tabBgs[i]->setOpacity(active ? 245 : 140);
            }
            if (m_tabLabels[i]) {
                m_tabLabels[i]->setColor(active ? ccColor3B{20, 20, 34} : ccColor3B{235, 238, 250});
            }
            if (i < m_tabIcons.size() && m_tabIcons[i]) {
                m_tabIcons[i]->setColor(active ? ccColor3B{20, 20, 34} : acc);
            }
        }
    }

    void registerTabs() {
        m_tabs.clear();

        // 0. Favorites (pinned hacks with 1-tap star on any card)
        m_tabs.push_back({"Favorites", "axis_ic_star_fill.png"_spr, [this](MobileContentBuilder& b) {
            b.setFavoriteCallback([this] {
                if (!m_searchMode && s_selectedTabIndex == 0) {
                    selectTab(0);
                }
            });
            b.addHeader("Saved Favorites");
            auto favs = Config::get().getFavorites();
            if (favs.empty()) {
                b.addNote("Tap the star icon on any hack to save it here.");
                return;
            }
            auto catalog = getAllSearchableHacks();
            for (auto const& fav : favs) {
                SearchableHack const* match = nullptr;
                for (auto const& h : catalog) {
                    if (h.key == fav.key) {
                        match = &h;
                        break;
                    }
                }
                if (match) {
                    b.addToggle(match->label, match->key, match->optionsFn, [this, match](bool v) {
                        if (match->onChanged) match->onChanged(v);
                        updateStatusBadge();
                    });
                } else {
                    b.addToggle(fav.label, fav.key, nullptr, [this](bool) {
                        updateStatusBadge();
                    });
                }
            }
        }});

        // 1. Level (most used on Android — opened by default in 2-column QOLMod grid!)
        m_tabs.push_back({"Level", "axis_ic_gamepad_2.png"_spr, [this](MobileContentBuilder& b) {
            b.addHeader("Gameplay");
            b.addToggle("Noclip", "level.noclip", makeNoclipOptions(), [this](bool) { updateStatusBadge(); });
            b.addToggle("Show Hitboxes", "level.show_hitboxes", makeShowHitboxesOptions(), [this](bool) { updateStatusBadge(); });
            b.addToggle("Noclip Limits", "level.noclip_limits", makeNoclipLimitsOptions());
            b.addToggle("Death Hitboxes", "level.show_hitboxes_on_death", makeShowHitboxesOnDeathOptions());
            b.addToggle("Hitbox Trail", "level.show_hitboxes_trail", makeShowHitboxesTrailOptions());
            b.addToggle("No Collision", "level.no_collision", makeNoCollisionOptions());
            b.addToggle("StartPos Switch", "level.startpos_switcher", makeStartPosOptions());
            b.addToggle("Smart StartPos", "level.smart_startpos", makeSmartStartPosOptions());
            b.addToggle("Jump Hack", "level.jump_hack", nullptr, [this](bool) { updateStatusBadge(); });
            b.addToggle("Instant Win", "level.instant_complete", nullptr, [this](bool) { updateStatusBadge(); });
            b.addToggle("Hitbox Mult", "level.hitbox_multiplier", makeHitboxMultOptions(), [this](bool) { updateStatusBadge(); });
            b.addToggle("Frame Stepper", "level.frame_stepper", nullptr, [this](bool) { updateStatusBadge(); });
            b.addToggle("Auto Clicker", "level.auto_clicker", makeAutoClickerOptions(), [this](bool) { updateStatusBadge(); });
            b.addToggle("Auto Kill", "level.auto_kill", makeAutoKillOptions());
            b.addToggle("Auto Coins", "level.auto_pickup_coins", makeAutoCoinsOptions());
            b.addToggle("Auto Song DL", "level.auto_song_download");

            b.addHeader("Practice & Utility");
            b.addToggle("Practice Music", "level.practice_music");
            b.addToggle("0% Practice Win", "level.0_practice_complete");
            b.addToggle("Practice Coins", "level.collect_coins_practice");
            b.addToggle("No Chk Limit", "level.checkpoint_limit_bypass");
            b.addToggle("All Modes Plat", "level.all_modes_platformer");
            b.addToggle("Force Plat", "level.force_platformer");
            b.addToggle("Show Layout", "level.show_layout", makeShowLayoutOptions());
            b.addToggle("Show Triggers", "level.show_triggers");
            b.addToggle("Respawn Delay", "level.respawn_time", makeRespawnTimeOptions());
            b.addToggle("Random Seed", "level.random_seed", makeRandomSeedOptions());
            b.addToggle("Force Ice", "level.force_ice", [](MobileContentBuilder& sb) {
                sb.addToggle("Disable Ice", "level.force_ice.disable");
            });
            b.addToggle("Shipcopter", "level.shipcopter");
            b.addToggle("Pause Complete", "level.pause_during_complete");
            b.addToggle("Pause Buffer", "level.allow_pause_buffering");
            b.addToggle("Replay Chk", "level.replay_last_checkpoint");

            b.addHeader("Confirm Popups");
            b.addToggle("Confirm Exit", "level.confirm_exit");
            b.addToggle("Confirm Reset", "level.confirm_reset");
            b.addToggle("Full Reset", "level.confirm_full_reset");
            b.addToggle("Confirm Prac", "level.confirm_practice");
            b.addToggle("Confirm Normal", "level.confirm_normal");
        }});

        // 2. Cosmetic (no Hide Pause Menu softlock, no stubs)
        m_tabs.push_back({"Cosmetic", "axis_ic_palette.png"_spr, [](MobileContentBuilder& b) {
            b.addHeader("Wave & Trails");
            b.addToggle("Solid Wave", "cosmetic.solid_wave_trail");
            b.addToggle("Wave Pulse", "cosmetic.wave_pulse_size", makeWavePulseOptions());
            b.addToggle("No Wave Pulse", "cosmetic.no_wave_pulse");
            b.addToggle("No Wave Trail", "cosmetic.no_wave_trail");
            b.addToggle("No Wave Behind", "cosmetic.no_trail_behind_wave");
            b.addToggle("No Trail", "cosmetic.no_trail");
            b.addToggle("Trail Always", "cosmetic.trail_always_on");
            b.addToggle("Trail Cutting", "cosmetic.trail_cutting", makeTrailCuttingOptions());

            b.addHeader("Effects & HUD");
            b.addToggle("Accurate %", "cosmetic.accurate_percentage", makeAccuratePctOptions());
            b.addToggle("Total Attempts", "cosmetic.show_total_attempts");
            b.addToggle("No Particles", "cosmetic.no_particles");
            b.addToggle("No Glow", "cosmetic.no_glow");
            b.addToggle("No Shaders", "cosmetic.no_shaders");
            b.addToggle("No Pulse", "cosmetic.no_pulse");
            b.addToggle("No Shake", "cosmetic.no_shake");
            b.addToggle("No Mirror", "cosmetic.no_mirror");
            b.addToggle("No Cam Zoom", "cosmetic.no_camera_zoom");
            b.addToggle("No Death VFX", "cosmetic.no_death_effect");
            b.addToggle("No Respawn", "cosmetic.no_respawn_flash");
            b.addToggle("No Spider VFX", "cosmetic.no_spider_dash");
            b.addToggle("No Ghost Trail", "cosmetic.no_ghost_trail");
            b.addToggle("No Orb Ring", "cosmetic.no_orb_ring");
            b.addToggle("No Portal Ring", "cosmetic.no_portal_circle");
            b.addToggle("No Lightning", "cosmetic.no_portal_lightning");
            b.addToggle("No Dash Fire", "cosmetic.no_dash_fire");
            b.addToggle("No Robot Fire", "cosmetic.no_robot_fire");
            b.addToggle("No Swing Fire", "cosmetic.no_swing_fire");
            b.addToggle("No New Best", "cosmetic.no_new_best_popup");
            b.addToggle("Hide Player", "cosmetic.hide_player");
            b.addToggle("Player on Top", "cosmetic.player_on_top");
            b.addToggle("P1 on Top", "cosmetic.player_1_on_top");
            b.addToggle("StartPos Cam", "cosmetic.startpos_reset_camera");
            b.addToggle("Stop Triggers", "cosmetic.stop_triggers_on_death");
            b.addToggle("Hide Pause Btn", "cosmetic.hide_pause_button");
        }});

        // 3. Speed / TPS (Speedhack + Physics TPS, no desktop-only FPS unlocker on mobile)
        m_tabs.push_back({"Speed / TPS", "axis_ic_gauge.png"_spr, [this](MobileContentBuilder& b) {
            b.addHeader("Speedhack");
            b.addToggle("Enable Speed", "speedhack.enabled", nullptr, [this](bool) { updateStatusBadge(); });
            b.addToggle("Audio Pitch", "speedhack.audio");
            b.addToggle("Classic Mode", "speedhack.classic");
            b.addFloatSlider("Speed Multiplier", "speedhack.speed", 0.05f, 3.0f, 2, "x");
            b.addButtonRow({
                {"0.25x", [this] { Config::get().setFloat("speedhack.speed", 0.25f); Config::get().markDirty(); selectTab(s_selectedTabIndex); }},
                {"0.5x",  [this] { Config::get().setFloat("speedhack.speed", 0.50f); Config::get().markDirty(); selectTab(s_selectedTabIndex); }},
                {"0.75x", [this] { Config::get().setFloat("speedhack.speed", 0.75f); Config::get().markDirty(); selectTab(s_selectedTabIndex); }},
                {"1.0x",  [this] { Config::get().setFloat("speedhack.speed", 1.00f); Config::get().markDirty(); selectTab(s_selectedTabIndex); }},
                {"1.5x",  [this] { Config::get().setFloat("speedhack.speed", 1.50f); Config::get().markDirty(); selectTab(s_selectedTabIndex); }}
            });

            b.addHeader("Physics");
            b.addToggle("Physics TPS", "display.physics_tps", nullptr, [this](bool) { updateStatusBadge(); });
            b.addIntSlider("Physics TPS", "display.tps", 60, 480, " Hz");
        }});

        // 4. Bypass
        m_tabs.push_back({"Bypass", "axis_ic_lock_open.png"_spr, [](MobileContentBuilder& b) {
            b.addHeader("Unlocks & Limits");
            b.addToggle("Unlock Icons", "bypass.unlock_icons");
            b.addToggle("Main Levels", "bypass.main_levels");
            b.addToggle("Music Unlock", "bypass.music_unlocker");
            b.addToggle("Slider Limit", "bypass.slider_limit");
            b.addToggle("Text Length", "bypass.text_length");
            b.addToggle("Anti-Kick", "bypass.anti_kick");
            b.addToggle("Challenge Lvl", "bypass.challenge");
            b.addToggle("Keymaster", "bypass.keymaster");
            b.addToggle("Treasure Room", "bypass.treasure_room");
            b.addToggle("Unlock Shops", "bypass.unlock_shops");
            b.addToggle("Unlock Vaults", "bypass.unlock_vaults");
        }});

        // 5. Creator
        m_tabs.push_back({"Creator", "axis_ic_hammer.png"_spr, [](MobileContentBuilder& b) {
            b.addHeader("Level & Editor");
            b.addToggle("Copy Hack", "creator.copy_hack");
            b.addToggle("Verify Hack", "creator.verify_hack");
            b.addToggle("Level Edit", "creator.level_edit");
            b.addToggle("No C Mark", "creator.no_c_mark");
            b.addToggle("Custom Objects", "creator.custom_object_bypass");
            b.addToggle("Song Bypass", "creator.default_song_bypass");
            b.addToggle("Free Scroll", "creator.free_scroll");
            b.addToggle("Hide Editor UI", "creator.hide_ui");
            b.addToggle("Hide Grid", "creator.hide_grid");
            b.addToggle("Smooth Trail", "creator.smooth_editor_trail");
            b.addToggle("Toolbox Bypass", "creator.toolbox_button_bypass");
        }});

        // 6. Labels (QOLMod-style Status HUD!)
        m_tabs.push_back({"Labels", "axis_ic_tag.png"_spr, [](MobileContentBuilder& b) {
            b.addHeader("QOLMod-Style HUD");
            b.addSplitButtons(
                "Move Labels", [] {
                    MobileUI::get().close();
                    MobileUI::get().openLabelLayoutEditor();
                },
                "Reset Layout", [] {
                    MobileUI::get().resetLabelLayout();
                },
                true, false,
                "axis_ic_layout_grid.png"_spr,
                "axis_ic_eraser.png"_spr
            );
            b.addToggle("Hide All Labels", "status.hide");
            b.addToggle("Hide Rec Label", "status.hide_recording_label");
            b.addToggle("Cheat Indicator", "status.cheat_indicator", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.cheat_indicator", [](MobileContentBuilder& x) {
                    x.addToggle("Hide when Legit", "status.cheat_indicator.hide_legit");
                });
            });
            b.addToggle("FPS Counter", "status.fps", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.fps"); });
            b.addToggle("CPS Counter", "status.cps", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.cps", [](MobileContentBuilder& x) {
                    x.addToggle("Show Max", "status.cps.max");
                    x.addToggle("Show Total", "status.cps.total");
                });
            });
            b.addToggle("Noclip Accuracy", "status.noclip_accuracy", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.noclip_accuracy", [](MobileContentBuilder& x) {
                    x.addToggle("Only in Noclip", "status.noclip_accuracy.noclip_only");
                    x.addToggle("Show Prefix", "status.noclip_accuracy.prefix");
                });
            });
            b.addToggle("Noclip Deaths", "status.noclip_deaths", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.noclip_deaths", [](MobileContentBuilder& x) {
                    x.addToggle("Only in Noclip", "status.noclip_deaths.noclip_only");
                });
            });
            b.addToggle("Percentage", "status.percentage", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.percentage"); });
            b.addToggle("Best Run", "status.best_run", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.best_run", [](MobileContentBuilder& x) {
                    x.addToggle("Accurate %", "status.best_run.accurate");
                    x.addToggle("Only Current %", "status.best_run.only_current");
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
            b.addToggle("Testmode", "status.testmode", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.testmode"); });
            b.addToggle("Position", "status.position", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.position"); });
            b.addToggle("Velocity", "status.velocity", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.velocity"); });
            b.addToggle("Replay State", "status.replay_state", [](MobileContentBuilder& sb) { addStatusItemOptions(sb, "status.replay_state"); });
            b.addToggle("Custom Message", "status.message", [](MobileContentBuilder& sb) {
                addStatusItemOptions(sb, "status.message", [](MobileContentBuilder& x) {
                    x.addTextInput("Text", "status.message.text", "Axis");
                });
            });

            b.addHeader("Appearance");
            b.addCycle("Font", "status.font", {"Big Font", "Chat Font", "Gold Font"});
            b.addFloatSlider("Label Scale", "status.scale", 0.3f, 2.0f, 2, "x");
            b.addFloatSlider("Label Opacity", "status.opacity", 0.1f, 1.0f, 2, "");
        }});

        // 7. Settings (Cheat Safety + Universal Audio/Visual + Floating Ball + Theme + Quick Actions)
        m_tabs.push_back({"Settings", "axis_ic_settings.png"_spr, [this](MobileContentBuilder& b) {
            b.addHeader("Cheat Safety");
            b.addToggle("Safe Mode", "cheat_safety.safe_mode", nullptr, [this](bool) { updateStatusBadge(); });
            b.addToggle("Auto Safe Mode", "cheat_safety.auto_safe_mode", nullptr, [this](bool) { updateStatusBadge(); });
            b.addToggle("Safe Mode Popup", "cheat_safety.safe_mode_popup");
            b.addToggle("Hide End Dot", "interface.hide_endscreen_cheats");
            b.addCycle("Ruleset", "cheat_safety.ruleset", {"Axis", "Demon List", "Leaderboards", "None"}, [this](int) {
                updateStatusBadge();
            });
            b.addButton("Disable All Flagged Cheats", [this] {
                Config::get().disableAllFlaggedCheats();
                updateStatusBadge();
                Notification::create("Disabled all flagged cheats", NotificationIcon::Success, 1.3f)->show();
            }, true, "axis_ic_shield.png"_spr);

            b.addHeader("Quick Actions");
            b.addButtonRow({
                {"Restart", [this] { closeNow(); hacks::restartCurrentLevel(); }},
                {"Practice", [this] { closeNow(); hacks::togglePracticeMode(); }},
                {"Screenshot", [this] {
                    Config::get().setInt("screenshot.mode", 2);
                    closeNow();
                    Loader::get()->queueInMainThread([] { hacks::takeScreenshot(); });
                }}
            });
            b.addSplitButtons(
                "Uncomplete Level", [] { hacks::uncompleteCurrentLevel(); },
                "GD Settings", [this] { closeNow(); hacks::openGameSettings(); },
                false, false,
                "axis_ic_trash_2.png"_spr, "axis_ic_settings.png"_spr
            );

            b.addHeader("Universal & Audio");
            b.addToggle("Fast Chests", "universal.fast_chests");
            b.addToggle("Compact Lists", "universal.compact_lists");
            b.addToggle("Transp. Lists", "universal.transparent_lists");
            b.addToggle("Main Menu Play", "universal.main_menu_play");
            b.addToggle("No Audio Fade", "universal.no_music_fade_out");
            b.addToggle("No Transition", "universal.no_transition");
            b.addToggle("Allow Low Vol", "universal.allow_low_volume");
            b.addToggle("Pitch Shifter", "universal.pitch_shifter", [](MobileContentBuilder& sb) {
                sb.addFloatSlider("Semitones", "universal.pitch_shifter.semitones", -12.0f, 12.0f, 1, "");
            });
            b.addToggleWithColor("Custom Menu BG", "universal.custom_bg", "universal.custom_bg.color");

            b.addHeader("Floating Button");
            b.addToggle("Show Button", "home.floating_button", nullptr, [](bool) { MobileUI::get().refreshFloatingButton(); });
            b.addToggle("In Gameplay", "home.floating_button.show_in_level", nullptr, [](bool) { MobileUI::get().refreshFloatingButton(); });
            b.addToggle("In Editor", "home.floating_button.show_in_editor", nullptr, [](bool) { MobileUI::get().refreshFloatingButton(); });
            b.addToggle("Allow Dragging", "home.floating_button.allow_drag");
            b.addToggle("Smooth Move", "home.floating_button.smooth_move");
            b.addFloatSlider("Button Scale", "home.floating_button.scale", 0.5f, 1.5f, 2, "x", [](float) {
                MobileUI::get().refreshFloatingButton();
            });
            b.addFloatSlider("Idle Opacity", "home.floating_button.opacity", 0.15f, 1.0f, 2, "", [](float) {
                MobileUI::get().refreshFloatingButton();
            });
            b.addButton("Reset Ball Position", [] {
                auto ws = CCDirector::sharedDirector()->getWinSize();
                Config::get().setFloat("home.floating_button.x", 32.0f);
                Config::get().setFloat("home.floating_button.y", ws.height * 0.5f);
                Config::get().markDirty();
                MobileUI::get().refreshFloatingButton();
            }, false, "axis_ic_layout_grid.png"_spr);

            b.addHeader("Theme");
            b.addCycle("Preset", "home.theme", {
                "Mauve v9", "Pink", "Teal v8", "Classic Dark", "Crimson", "Royal Blue"
            }, [this](int p) { applyThemePreset(p); });
            b.addColor("Accent Color", "home.theme.accent", [this] {
                refreshChromeColors();
                MobileUI::get().refreshFloatingButton();
            });
            b.addColor("Background", "home.theme.background", [this] {
                refreshChromeColors();
            });
        }});
    }

    void openSearchView() {
        m_searchMode = true;
        updateTabHighlights();
        if (m_headerSubtitle) m_headerSubtitle->setString("Search");
        if (!m_contentHost) return;
        m_contentHost->removeAllChildren();

        CCSize hostSize = m_contentHost->getContentSize();
        auto* searchInput = TextInput::create(hostSize.width - 14.0f, "Type to search hacks...");
        searchInput->setScale(0.86f);
        searchInput->setString(m_searchQuery);
        searchInput->setPosition({hostSize.width * 0.5f, hostSize.height - 17.0f});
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

        auto populateResults = [this, scroll, listSize](std::string const& query) {
            scroll->m_contentLayer->removeAllChildren();
            {
                MobileContentBuilder builder(scroll->m_contentLayer, listSize.width - 6.0f);
                std::string needle = toLowerAscii(query);

                int shown = 0;
                for (auto const& h : getAllSearchableHacks()) {
                    if (!needle.empty()) {
                        std::string hay = toLowerAscii(h.label + " " + h.category);
                        if (hay.find(needle) == std::string::npos) continue;
                    }
                    builder.addToggle(h.label, h.key, h.optionsFn, [this, h](bool v) {
                        if (h.onChanged) h.onChanged(v);
                        updateStatusBadge();
                    });
                    shown++;
                    if (needle.empty() && shown >= 24) break;
                }
                if (shown == 0) {
                    builder.addNote("No matching hacks found.");
                }
                builder.finalize();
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
        m_searchMode = false;
        idx = std::clamp(idx, 0, static_cast<int>(m_tabs.size()) - 1);
        s_selectedTabIndex = idx;
        updateTabHighlights();
        updateStatusBadge();

        if (m_headerSubtitle) {
            m_headerSubtitle->setString(m_tabs[idx].name.c_str());
        }
        if (!m_contentHost) return;

        m_contentHost->removeAllChildren();
        CCSize hostSize = m_contentHost->getContentSize();
        CCSize listSize{hostSize.width - 10.0f, hostSize.height - 6.0f};

        auto* scroll = ScrollLayer::create(listSize);
        scroll->setStealingTouches(true);
        scroll->setCancelTouchLimit(8.0f);
        scroll->setPosition({2.0f, 3.0f});

        {
            MobileContentBuilder builder(scroll->m_contentLayer, listSize.width - 6.0f);
            m_tabs[idx].draw(builder);
            builder.finalize();
        }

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

        // Top Header Bar: Title + Subtitle + 1-Tap Search + Safety Pill + Close Button
        auto* headerMenu = CCMenu::create();
        headerMenu->setContentSize({m_size.width, 30.0f});
        m_mainLayer->addChildAtPosition(headerMenu, Anchor::Top, {0.0f, -15.0f});

        auto* titleLbl = CCLabelBMFont::create("Axis", "bigFont.fnt");
        titleLbl->setScale(0.56f);
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        headerMenu->addChildAtPosition(titleLbl, Anchor::Left, {12.0f, 0.0f});

        m_headerSubtitle = CCLabelBMFont::create("Level", "bigFont.fnt");
        m_headerSubtitle->setScale(0.42f);
        m_headerSubtitle->setAnchorPoint({0.0f, 0.5f});
        m_headerSubtitle->setColor(getAccentColor());
        headerMenu->addChildAtPosition(m_headerSubtitle, Anchor::Left, {56.0f, -1.0f});

        // 1-Tap Search pill button with crisp Lucide icon
        auto* searchBg = NineSlice::create("square02b_001.png");
        searchBg->setContentSize({72.0f, 19.0f});
        searchBg->setColor(getCardBgColor(false));
        if (auto* searchIcon = makeIconSprite("axis_ic_search.png"_spr, 11.0f, getAccentColor())) {
            searchBg->addChildAtPosition(searchIcon, Anchor::Left, {11.0f, 0.0f});
        }
        auto* searchLbl = CCLabelBMFont::create("Search", "bigFont.fnt");
        searchLbl->setScale(0.32f);
        searchBg->addChildAtPosition(searchLbl, Anchor::Center, {7.0f, 0.0f});
        auto* searchBtn = CCMenuItemExt::createSpriteExtra(searchBg, [this](auto) {
            openSearchView();
        });
        headerMenu->addChildAtPosition(searchBtn, Anchor::Right, {-150.0f, 0.0f});

        // Clickable Cheat Safety status pill with crisp shield icon
        m_statusBadgeBg = NineSlice::create("square02b_001.png");
        m_statusBadgeBg->setContentSize({74.0f, 19.0f});
        if (auto* shieldIcon = makeIconSprite("axis_ic_shield.png"_spr, 10.5f, {255, 255, 255})) {
            m_statusBadgeBg->addChildAtPosition(shieldIcon, Anchor::Left, {10.0f, 0.0f});
        }
        m_statusBadgeLbl = CCLabelBMFont::create("Legit", "bigFont.fnt");
        m_statusBadgeLbl->setScale(0.29f);
        m_statusBadgeBg->addChildAtPosition(m_statusBadgeLbl, Anchor::Center, {6.0f, 0.0f});
        auto* badgeBtn = CCMenuItemExt::createSpriteExtra(m_statusBadgeBg, [this](auto) {
            selectTab(7); // Settings / Safety tab
        });
        headerMenu->addChildAtPosition(badgeBtn, Anchor::Right, {-69.0f, 0.0f});

        // Sleek easy-to-tap Close button on top-right with crisp Lucide X logo
        auto* closeBg = NineSlice::create("square02b_001.png");
        closeBg->setContentSize({20.0f, 20.0f});
        closeBg->setColor({175, 50, 75});
        if (auto* xIcon = makeIconSprite("axis_ic_x.png"_spr, 12.0f, {255, 255, 255})) {
            closeBg->addChildAtPosition(xIcon, Anchor::Center);
        }
        auto* closeBtn = CCMenuItemExt::createSpriteExtra(closeBg, [this](auto) {
            this->onClose(nullptr);
        });
        headerMenu->addChildAtPosition(closeBtn, Anchor::Right, {-14.0f, 0.0f});

        // Left Sidebar: All 8 compact categories with crisp icons fit on screen WITHOUT scrolling!
        CCSize sideSize{108.0f, 236.0f};
        m_sidebarBg = NineSlice::create("square02b_001.png");
        m_sidebarBg->setContentSize(sideSize);
        m_sidebarBg->setColor(getSubPanelBgColor());
        m_mainLayer->addChildAtPosition(m_sidebarBg, Anchor::BottomLeft, {sideSize.width * 0.5f + 8.0f, sideSize.height * 0.5f + 10.0f});

        auto* tabMenu = CCMenu::create();
        tabMenu->setContentSize(sideSize);
        tabMenu->setPosition({8.0f, 10.0f});
        tabMenu->setAnchorPoint({0.0f, 0.0f});
        m_mainLayer->addChild(tabMenu, 2);

        m_tabBgs.clear();
        m_tabLabels.clear();
        m_tabIcons.clear();
        int count = static_cast<int>(m_tabs.size());
        float slotH = (sideSize.height - 12.0f) / static_cast<float>(std::max(1, count));
        for (int i = 0; i < count; ++i) {
            auto* tBg = NineSlice::create("square02b_001.png");
            tBg->setContentSize({sideSize.width - 10.0f, std::min(25.0f, slotH - 3.0f)});

            CCSprite* tIcon = makeIconSprite(m_tabs[i].icon, 11.5f, getAccentColor());
            if (tIcon) {
                tBg->addChildAtPosition(tIcon, Anchor::Left, {11.0f, 0.0f});
            }

            auto* tLbl = CCLabelBMFont::create(m_tabs[i].name.c_str(), "bigFont.fnt");
            tLbl->setAnchorPoint({0.0f, 0.5f});
            tLbl->limitLabelWidth(sideSize.width - 34.0f, 0.34f, 0.17f);
            tBg->addChildAtPosition(tLbl, Anchor::Left, {22.0f, 0.0f});

            m_tabBgs.push_back(tBg);
            m_tabLabels.push_back(tLbl);
            m_tabIcons.push_back(tIcon);

            auto* btn = CCMenuItemExt::createSpriteExtra(tBg, [this, i](auto) {
                this->selectTab(i);
            });
            btn->m_scaleMultiplier = 1.04f;
            float cy = sideSize.height - 6.0f - (static_cast<float>(i) + 0.5f) * slotH;
            btn->setPosition({sideSize.width * 0.5f, cy});
            tabMenu->addChild(btn);
        }

        // Right Content Area
        CCSize contentSize{350.0f, 236.0f};
        m_contentBg = NineSlice::create("square02b_001.png");
        m_contentBg->setContentSize(contentSize);
        m_contentBg->setColor(getSubPanelBgColor());
        m_mainLayer->addChildAtPosition(m_contentBg, Anchor::BottomRight, {-(contentSize.width * 0.5f + 8.0f), contentSize.height * 0.5f + 10.0f});

        m_contentHost = CCNode::create();
        m_contentHost->setContentSize(contentSize);
        m_contentHost->setPosition({m_size.width - contentSize.width - 8.0f, 10.0f});
        m_mainLayer->addChild(m_contentHost, 2);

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
// AxisMacroPopup: Original Split-Pane Macro Studio (Transport + Inline Library)
// Zero duplicated mod-menu hacks, zero xdBot 3-box clone clutter
// ============================================================================
class AxisMacroPopup : public geode::Popup {
public:
    static AxisMacroPopup* create() {
        auto* ret = new AxisMacroPopup();
        if (ret && ret->initStudio()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

protected:
    CCLabelBMFont* m_statusLbl = nullptr;
    NineSlice* m_statusBg = nullptr;
    CCLabelBMFont* m_actionsLbl = nullptr;
    CCLabelBMFont* m_fileLbl = nullptr;
    CCLabelBMFont* m_libHeaderLbl = nullptr;
    ScrollLayer* m_libScroll = nullptr;

    NineSlice* m_segBg[3] = {nullptr, nullptr, nullptr}; // 0=Stop, 1=Rec, 2=Play
    CCLabelBMFont* m_segLbl[3] = {nullptr, nullptr, nullptr};
    CCSprite* m_segIcon[3] = {nullptr, nullptr, nullptr};

    ~AxisMacroPopup() override {
        if (s_activeMacroPopup == this) {
            s_activeMacroPopup = nullptr;
        }
    }

    CCMenuItemSpriteExtra* makeFlatBtn(
        float w,
        float h,
        std::string const& text,
        char const* iconPath,
        ccColor3B bgCol,
        ccColor3B fgCol,
        ccColor3B iconCol,
        std::function<void()> cb
    ) {
        auto* spr = NineSlice::create("square02b_001.png");
        spr->setContentSize({w, h});
        spr->setColor(bgCol);
        spr->setOpacity(235);

        bool hasIcon = false;
        if (auto* ic = makeIconSprite(iconPath, 10.5f, iconCol)) {
            spr->addChildAtPosition(ic, Anchor::Left, {11.0f, 0.0f});
            hasIcon = true;
        }
        auto* lbl = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        lbl->limitLabelWidth(w - (hasIcon ? 26.0f : 10.0f), 0.32f, 0.15f);
        lbl->setColor(fgCol);
        spr->addChildAtPosition(lbl, Anchor::Center, {hasIcon ? 6.0f : 0.0f, 0.0f});

        return CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
            if (cb) cb();
        });
    }

    void addCompactToggleChip(CCNode* parentMenu, float cx, float cy, float w, float h, std::string const& label, std::string const& key) {
        bool cur = Config::get().getBool(key, false);
        auto* bg = NineSlice::create("square02b_001.png");
        bg->setContentSize({w, h});
        bg->setColor(getCardBgColor(cur));
        bg->setOpacity(cur ? 225 : 165);
        bg->setPosition({cx, cy});
        parentMenu->addChild(bg, -1);

        auto* tg = CCMenuItemExt::createTogglerWithStandardSprites(0.52f, [key, bg](CCMenuItemToggler* s) {
            bool nv = !s->isToggled();
            Config::get().setBool(key, nv);
            Config::get().markDirty();
            if (bg) {
                bg->setColor(getCardBgColor(nv));
                bg->setOpacity(nv ? 225 : 165);
            }
        });
        tg->toggle(cur);
        tg->setPosition({cx - w * 0.5f + 12.0f, cy});
        parentMenu->addChild(tg, 1);

        auto* lbl = CCLabelBMFont::create(label.c_str(), "bigFont.fnt");
        lbl->setAnchorPoint({0.0f, 0.5f});
        lbl->limitLabelWidth(w - 26.0f, 0.29f, 0.14f);
        lbl->setColor({236, 238, 248});
        lbl->setPosition({cx - w * 0.5f + 22.0f, cy});
        parentMenu->addChild(lbl, 1);

        auto* hit = CCNode::create();
        hit->setContentSize({w - 4.0f, h});
        auto* tap = CCMenuItemExt::createSpriteExtra(hit, [tg](auto) {
            if (tg) tg->activate();
        });
        tap->m_scaleMultiplier = 1.0f;
        tap->setPosition({cx, cy});
        parentMenu->addChild(tap, 0);
    }

    void setReplayMode(int newState) {
        if (newState == 2 && hacks::getRuntimeState().replayEvents.empty()) {
            std::string fn = Config::get().getString("replay.filename", "");
            if (!fn.empty()) hacks::loadReplay(fn);
        }
        Config::get().setInt("replay.state", newState);
        Config::get().markDirty();
        refreshAll();
    }

    void refreshTransportAndHeader() {
        int st = Config::get().getInt("replay.state", 0); // 0=Idle, 1=Record, 2=Play
        auto acc = getAccentColor();

        // Top live pill + action count
        if (m_statusLbl && m_statusBg) {
            if (st == 1) {
                m_statusLbl->setString("REC");
                m_statusBg->setColor({190, 52, 76});
            } else if (st == 2) {
                m_statusLbl->setString("PLAY");
                m_statusBg->setColor({52, 155, 98});
            } else {
                m_statusLbl->setString("IDLE");
                m_statusBg->setColor({58, 60, 82});
            }
        }
        if (m_actionsLbl) {
            size_t count = hacks::getRuntimeState().replayEvents.size();
            if (hacks::isCbfActive()) {
                m_actionsLbl->setString(fmt::format("CBF | {} inputs", count).c_str());
                m_actionsLbl->setColor({140, 235, 195});
            } else {
                m_actionsLbl->setString(fmt::format("{} inputs", count).c_str());
                m_actionsLbl->setColor({180, 185, 208});
            }
        }

        // Segmented bar styling
        for (int i = 0; i < 3; ++i) {
            bool active = (st == i);
            ccColor3B activeBg = acc;
            ccColor3B activeFg{20, 20, 34};
            ccColor3B inactiveIcon = acc;
            if (i == 1) {
                activeBg = {190, 52, 76};
                activeFg = {255, 255, 255};
                inactiveIcon = {235, 95, 115};
            } else if (i == 2) {
                activeBg = {52, 155, 98};
                activeFg = {255, 255, 255};
                inactiveIcon = {110, 230, 155};
            }

            if (m_segBg[i]) {
                m_segBg[i]->setColor(active ? activeBg : ccColor3B{30, 30, 46});
                m_segBg[i]->setOpacity(active ? 245 : 175);
            }
            if (m_segLbl[i]) {
                m_segLbl[i]->setColor(active ? activeFg : ccColor3B{215, 218, 235});
            }
            if (m_segIcon[i]) {
                m_segIcon[i]->setColor(active ? activeFg : inactiveIcon);
            }
        }

        if (m_fileLbl) {
            std::string fn = Config::get().getString("replay.filename", "");
            if (fn.empty()) fn = "axis_replay";
            m_fileLbl->setString(fn.c_str());
            m_fileLbl->limitLabelWidth(148.0f, 0.33f, 0.15f);
        }
    }

    void rebuildLibrary() {
        if (!m_libScroll) return;
        m_libScroll->m_contentLayer->removeAllChildren();

        auto files = hacks::listReplays();
        std::string cur = Config::get().getString("replay.filename", "");
        if (m_libHeaderLbl) {
            m_libHeaderLbl->setString(fmt::format("Saved Macros ({})", files.size()).c_str());
        }

        float rowW = m_libScroll->getContentWidth() - 4.0f;
        if (files.empty()) {
            auto* emptyRow = CCNode::create();
            emptyRow->setContentSize({rowW, 48.0f});
            auto* lbl = CCLabelBMFont::create("No saved macros yet.\nRecord and tap Save.", "chatFont.fnt");
            lbl->setAlignment(CCTextAlignment::kCCTextAlignmentCenter);
            lbl->setScale(0.66f);
            lbl->setColor({170, 175, 198});
            emptyRow->addChildAtPosition(lbl, Anchor::Center);
            m_libScroll->m_contentLayer->addChild(emptyRow);
        } else {
            auto acc = getAccentColor();
            for (auto const& f : files) {
                bool sel = (f == cur);
                auto* menu = CCMenu::create();
                menu->setContentSize({rowW, 29.0f});

                auto* bg = NineSlice::create("square02b_001.png");
                bg->setContentSize({rowW, 27.0f});
                bg->setColor(getCardBgColor(sel));
                bg->setOpacity(sel ? 225 : 165);
                menu->addChildAtPosition(bg, Anchor::Center);

                auto* nameLbl = CCLabelBMFont::create(f.c_str(), "bigFont.fnt");
                nameLbl->setAnchorPoint({0.0f, 0.5f});
                nameLbl->limitLabelWidth(rowW - 86.0f, 0.34f, 0.15f);
                nameLbl->setColor(sel ? acc : ccColor3B{242, 244, 252});
                menu->addChildAtPosition(nameLbl, Anchor::Left, {9.0f, 0.0f});

                auto* loadBg = NineSlice::create("square02b_001.png");
                loadBg->setContentSize({42.0f, 20.0f});
                loadBg->setColor(sel ? acc : ccColor3B{48, 49, 72});
                auto* loadLbl = CCLabelBMFont::create("Load", "bigFont.fnt");
                loadLbl->setScale(0.29f);
                loadLbl->setColor(sel ? ccColor3B{20, 20, 34} : ccColor3B{240, 242, 252});
                loadBg->addChildAtPosition(loadLbl, Anchor::Center);
                auto* loadBtn = CCMenuItemExt::createSpriteExtra(loadBg, [this, f](auto) {
                    Config::get().setString("replay.filename", f);
                    Config::get().markDirty();
                    hacks::loadReplay(f);
                    refreshAll();
                });
                menu->addChildAtPosition(loadBtn, Anchor::Right, {-48.0f, 0.0f});

                auto* delBg = NineSlice::create("square02b_001.png");
                delBg->setContentSize({20.0f, 20.0f});
                delBg->setColor({165, 50, 72});
                if (auto* tIc = makeIconSprite("axis_ic_trash_2.png"_spr, 10.5f, {255, 255, 255})) {
                    delBg->addChildAtPosition(tIc, Anchor::Center);
                }
                auto* delBtn = CCMenuItemExt::createSpriteExtra(delBg, [this, f](auto) {
                    Config::get().setString("replay.filename", f);
                    hacks::deleteCurrentReplay();
                    refreshAll();
                });
                menu->addChildAtPosition(delBtn, Anchor::Right, {-13.0f, 0.0f});

                m_libScroll->m_contentLayer->addChild(menu);
            }
        }

        m_libScroll->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3.0f));
        m_libScroll->scrollToTop();
    }

    void refreshAll() {
        refreshTransportAndHeader();
        rebuildLibrary();
    }

    bool initStudio() {
        if (!Popup::init(458.0f, 266.0f)) return false;
        s_activeMacroPopup = this;

        m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        auto acc = getAccentColor();
        auto bgCol = getPanelBgColor();
        auto subCol = getSubPanelBgColor();

        // Outer frame + main surface (matching Axis dark Mauve aesthetic)
        auto* border = NineSlice::create("square02b_001.png");
        border->setContentSize(m_size + CCSize{2.5f, 2.5f});
        border->setColor(acc);
        m_mainLayer->addChildAtPosition(border, Anchor::Center);

        auto* panel = NineSlice::create("square02b_001.png");
        panel->setContentSize(m_size);
        panel->setColor(bgCol);
        m_mainLayer->addChildAtPosition(panel, Anchor::Center);

        // Top Bar: Logo + Title + Live Mode Pill + Inputs Counter + Close X
        auto* topMenu = CCMenu::create();
        topMenu->setContentSize({m_size.width, 32.0f});
        m_mainLayer->addChildAtPosition(topMenu, Anchor::Top, {0.0f, -16.0f});

        if (auto* botIc = makeIconSprite("axis_ic_bot.png"_spr, 15.0f, acc)) {
            topMenu->addChildAtPosition(botIc, Anchor::Left, {18.0f, 0.0f});
        }
        auto* titleLbl = CCLabelBMFont::create("Macros", "bigFont.fnt");
        titleLbl->setScale(0.50f);
        titleLbl->setAnchorPoint({0.0f, 0.5f});
        titleLbl->setColor({245, 246, 252});
        topMenu->addChildAtPosition(titleLbl, Anchor::Left, {32.0f, 0.0f});

        m_statusBg = NineSlice::create("square02b_001.png");
        m_statusBg->setContentSize({44.0f, 16.0f});
        m_statusLbl = CCLabelBMFont::create("IDLE", "bigFont.fnt");
        m_statusLbl->setScale(0.28f);
        m_statusBg->addChildAtPosition(m_statusLbl, Anchor::Center);
        topMenu->addChildAtPosition(m_statusBg, Anchor::Left, {132.0f, 0.0f});

        m_actionsLbl = CCLabelBMFont::create("0 inputs", "chatFont.fnt");
        m_actionsLbl->setAnchorPoint({0.0f, 0.5f});
        m_actionsLbl->setScale(0.65f);
        m_actionsLbl->setColor({180, 185, 208});
        topMenu->addChildAtPosition(m_actionsLbl, Anchor::Left, {162.0f, 0.0f});

        auto* closeBg = NineSlice::create("square02b_001.png");
        closeBg->setContentSize({20.0f, 20.0f});
        closeBg->setColor({175, 50, 75});
        if (auto* xIc = makeIconSprite("axis_ic_x.png"_spr, 12.0f, {255, 255, 255})) {
            closeBg->addChildAtPosition(xIc, Anchor::Center);
        }
        auto* closeBtn = CCMenuItemExt::createSpriteExtra(closeBg, [this](auto) {
            this->onClose(nullptr);
        });
        topMenu->addChildAtPosition(closeBtn, Anchor::Right, {-14.0f, 0.0f});

        // ====================================================================
        // LEFT COLUMN: Transport Bar + Active File + Replay Options & Export
        // ====================================================================
        constexpr float kLeftW = 190.0f;
        constexpr float kBodyH = 218.0f;
        auto* leftBg = NineSlice::create("square02b_001.png");
        leftBg->setContentSize({kLeftW, kBodyH});
        leftBg->setColor(subCol);
        leftBg->setPosition({10.0f + kLeftW * 0.5f, 10.0f + kBodyH * 0.5f});
        m_mainLayer->addChild(leftBg, 1);

        auto* leftMenu = CCMenu::create();
        leftMenu->setContentSize({kLeftW, kBodyH});
        leftMenu->setPosition({0.0f, 0.0f});
        leftBg->addChild(leftMenu, 2);

        // 1) Unified 3-Way Segmented Transport (Rec | Stop | Play)
        auto* track = NineSlice::create("square02b_001.png");
        track->setContentSize({kLeftW - 12.0f, 34.0f});
        track->setColor({18, 18, 30});
        track->setPosition({kLeftW * 0.5f, kBodyH - 23.0f});
        leftBg->addChild(track, 1);

        struct SegInfo { int state; char const* label; char const* icon; };
        SegInfo segs[3] = {
            {1, "Rec",  "axis_ic_circle_dot_fill.png"_spr},
            {0, "Stop", "axis_ic_square_fill.png"_spr},
            {2, "Play", "axis_ic_play_fill.png"_spr}
        };
        float segW = 55.0f;
        for (int idx = 0; idx < 3; ++idx) {
            int stVal = segs[idx].state;
            auto* sBg = NineSlice::create("square02b_001.png");
            sBg->setContentSize({segW, 27.0f});
            auto* sIc = makeIconSprite(segs[idx].icon, 10.0f, {255, 255, 255});
            if (sIc) sBg->addChildAtPosition(sIc, Anchor::Left, {10.0f, 0.0f});
            auto* sLbl = CCLabelBMFont::create(segs[idx].label, "bigFont.fnt");
            sLbl->setScale(0.31f);
            sBg->addChildAtPosition(sLbl, Anchor::Center, {6.0f, 0.0f});

            m_segBg[stVal] = sBg;
            m_segIcon[stVal] = sIc;
            m_segLbl[stVal] = sLbl;

            auto* btn = CCMenuItemExt::createSpriteExtra(sBg, [this, stVal](auto) {
                setReplayMode(stVal);
            });
            float cx = kLeftW * 0.5f + static_cast<float>(idx - 1) * (segW + 3.0f);
            btn->setPosition({cx, kBodyH - 23.0f});
            leftMenu->addChild(btn);
        }

        // 2) Tappable Filename Pill
        auto* fnBg = NineSlice::create("square02b_001.png");
        fnBg->setContentSize({kLeftW - 12.0f, 26.0f});
        fnBg->setColor(getCardBgColor(false));
        if (auto* penIc = makeIconSprite("axis_ic_pencil.png"_spr, 11.0f, acc)) {
            fnBg->addChildAtPosition(penIc, Anchor::Left, {12.0f, 0.0f});
        }
        m_fileLbl = CCLabelBMFont::create("axis_replay", "bigFont.fnt");
        m_fileLbl->setAnchorPoint({0.0f, 0.5f});
        m_fileLbl->limitLabelWidth(148.0f, 0.33f, 0.15f);
        fnBg->addChildAtPosition(m_fileLbl, Anchor::Left, {24.0f, 0.0f});

        auto* fnBtn = CCMenuItemExt::createSpriteExtra(fnBg, [this](auto) {
            std::string cur = Config::get().getString("replay.filename", "axis_replay");
            if (auto* pop = AxisTextEditPopup::create("Macro Name", cur, "axis_replay", [this](std::string const& s) {
                Config::get().setString("replay.filename", s);
                Config::get().markDirty();
                refreshAll();
            })) {
                pop->show();
            }
        });
        fnBtn->setPosition({kLeftW * 0.5f, kBodyH - 61.0f});
        leftMenu->addChild(fnBtn);

        // 3) Save & Clear Primary Row
        float halfW = (kLeftW - 16.0f) * 0.5f;
        auto* saveBtn = makeFlatBtn(halfW, 26.0f, "Save", "axis_ic_save.png"_spr, acc, {20, 20, 34}, {20, 20, 34}, [this] {
            if (Config::get().getString("replay.filename", "").empty()) {
                if (auto* pl = PlayLayer::get(); pl && pl->m_level) {
                    Config::get().setString("replay.filename", pl->m_level->m_levelName);
                } else {
                    Config::get().setString("replay.filename", "axis_replay");
                }
            }
            hacks::saveCurrentReplay();
            refreshAll();
        });
        saveBtn->setPosition({kLeftW * 0.5f - halfW * 0.5f - 2.0f, kBodyH - 95.0f});
        leftMenu->addChild(saveBtn);

        auto* clearBtn = makeFlatBtn(halfW, 26.0f, "Clear", "axis_ic_eraser.png"_spr, getCardBgColor(false), {242, 244, 252}, acc, [this] {
            hacks::clearCurrentReplay();
            refreshAll();
        });
        clearBtn->setPosition({kLeftW * 0.5f + halfW * 0.5f + 2.0f, kBodyH - 95.0f});
        leftMenu->addChild(clearBtn);

        // 4) Replay Options (Auto-Save, Block Input, Allow Randomness)
        addCompactToggleChip(leftMenu, kLeftW * 0.5f - halfW * 0.5f - 2.0f, kBodyH - 130.0f, halfW, 25.0f, "Auto-Save", "replay.auto_save");
        addCompactToggleChip(leftMenu, kLeftW * 0.5f + halfW * 0.5f + 2.0f, kBodyH - 130.0f, halfW, 25.0f, "Block Input", "replay.block_inputs");
        addCompactToggleChip(leftMenu, kLeftW * 0.5f, kBodyH - 160.0f, kLeftW - 12.0f, 25.0f, "Allow Randomness", "replay.allow_randomness");

        // 5) Export Strip (.json | .gdr)
        auto* jsonBtn = makeFlatBtn(halfW, 25.0f, "Export .json", "axis_ic_file_down.png"_spr, getCardBgColor(false), {242, 244, 252}, acc, [] {
            hacks::convertCurrentReplay(true);
        });
        jsonBtn->setPosition({kLeftW * 0.5f - halfW * 0.5f - 2.0f, kBodyH - 196.0f});
        leftMenu->addChild(jsonBtn);

        auto* gdrBtn = makeFlatBtn(halfW, 25.0f, "Export .gdr", "axis_ic_file_down.png"_spr, getCardBgColor(false), {242, 244, 252}, acc, [] {
            hacks::convertCurrentReplay(false);
        });
        gdrBtn->setPosition({kLeftW * 0.5f + halfW * 0.5f + 2.0f, kBodyH - 196.0f});
        leftMenu->addChild(gdrBtn);

        // ====================================================================
        // RIGHT COLUMN: Inline Scrollable Saved Macros Library
        // ====================================================================
        constexpr float kRightW = 240.0f;
        auto* rightBg = NineSlice::create("square02b_001.png");
        rightBg->setContentSize({kRightW, kBodyH});
        rightBg->setColor(subCol);
        rightBg->setPosition({m_size.width - 10.0f - kRightW * 0.5f, 10.0f + kBodyH * 0.5f});
        m_mainLayer->addChild(rightBg, 1);

        if (auto* libIc = makeIconSprite("axis_ic_folder_open.png"_spr, 11.5f, acc)) {
            rightBg->addChildAtPosition(libIc, Anchor::TopLeft, {14.0f, -14.0f});
        }
        m_libHeaderLbl = CCLabelBMFont::create("Saved Macros (0)", "bigFont.fnt");
        m_libHeaderLbl->setAnchorPoint({0.0f, 0.5f});
        m_libHeaderLbl->setScale(0.35f);
        m_libHeaderLbl->setColor(acc);
        rightBg->addChildAtPosition(m_libHeaderLbl, Anchor::TopLeft, {25.0f, -14.0f});

        CCSize listSz{kRightW - 16.0f, kBodyH - 32.0f};
        m_libScroll = ScrollLayer::create(listSz);
        m_libScroll->setStealingTouches(true);
        m_libScroll->setCancelTouchLimit(8.0f);
        m_libScroll->setPosition({4.0f, 5.0f});
        rightBg->addChild(m_libScroll, 2);

        auto* libSb = Scrollbar::create(m_libScroll);
        libSb->setPosition({kRightW - 6.0f, 5.0f + listSz.height * 0.5f});
        rightBg->addChild(libSb, 3);

        refreshAll();
        return true;
    }

    void onClose(CCObject* sender) override {
        Config::get().flushSave(true);
        if (s_activeMacroPopup == this) {
            s_activeMacroPopup = nullptr;
        }
        Popup::onClose(sender);
    }
};

// ============================================================================
// AxisLabelLayoutOverlay: Interactive Drag-and-Drop HUD Label Positioner
// ============================================================================
class AxisLabelLayoutOverlay : public geode::Popup {
public:
    static AxisLabelLayoutOverlay* create() {
        auto* ret = new AxisLabelLayoutOverlay();
        if (ret && ret->initEditor()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    ~AxisLabelLayoutOverlay() override {
        if (s_activeLabelEditor == this) {
            s_activeLabelEditor = nullptr;
        }
    }

    struct DragItem {
        std::string key;
        std::string title;
        std::string sampleText;
        int defaultAnchor = 0;
        NineSlice* pill = nullptr;
        CCLabelBMFont* label = nullptr;
        CCSize boxSize{};
        CCPoint pos{};
        bool isDot = false;
    };

    static CCPoint anchorPt(int idx) {
        switch (idx) {
            case 0: return {0.0f, 1.0f};
            case 1: return {1.0f, 1.0f};
            case 2: return {0.0f, 0.0f};
            case 3: return {1.0f, 0.0f};
            case 4: return {0.5f, 1.0f};
            case 5: return {0.5f, 0.0f};
            case 6: return {0.0f, 0.5f};
            case 7: return {1.0f, 0.5f};
            default: return {0.5f, 0.5f};
        }
    }

    static char const* hudFontFile(int fontIdx) {
        switch (fontIdx) {
            case 1: return "chatFont.fnt";
            case 2: return "goldFont.fnt";
            default: return "bigFont.fnt";
        }
    }

    bool initEditor() {
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        if (!Popup::init(winSize.width, winSize.height)) return false;
        s_activeLabelEditor = this;

        this->setOpacity(170);
        if (m_bgSprite) m_bgSprite->setVisible(false);
        if (m_closeBtn) m_closeBtn->setVisible(false);

        auto acc = getAccentColor();

        // Subtle center guide lines
        auto* vMid = CCLayerColor::create({255, 255, 255, 26}, 1.0f, m_size.height);
        vMid->setPosition({m_size.width * 0.5f - 0.5f, 0.0f});
        m_mainLayer->addChild(vMid, 0);

        auto* hMid = CCLayerColor::create({255, 255, 255, 26}, m_size.width, 1.0f);
        hMid->setPosition({0.0f, m_size.height * 0.5f - 0.5f});
        m_mainLayer->addChild(hMid, 0);

        // Active magnetic snap lines
        m_snapLineX = CCLayerColor::create({acc.r, acc.g, acc.b, 185}, 1.25f, m_size.height);
        m_snapLineX->setVisible(false);
        m_mainLayer->addChild(m_snapLineX, 5);

        m_snapLineY = CCLayerColor::create({acc.r, acc.g, acc.b, 185}, m_size.width, 1.25f);
        m_snapLineY->setVisible(false);
        m_mainLayer->addChild(m_snapLineY, 5);

        // Top instructional pill
        auto* hintPill = NineSlice::create("square02b_001.png");
        hintPill->setContentSize({276.0f, 22.0f});
        hintPill->setColor(getPanelBgColor());
        hintPill->setOpacity(215);
        auto* hintLbl = CCLabelBMFont::create("Drag labels freely  |  Pull close to stack", "chatFont.fnt");
        hintLbl->setScale(0.68f);
        hintLbl->setColor({235, 238, 250});
        hintPill->addChildAtPosition(hintLbl, Anchor::Center);
        m_mainLayer->addChildAtPosition(hintPill, Anchor::Top, {0.0f, -16.0f});
        hintPill->setZOrder(12);

        // Empty state hint (shown only if no labels are enabled)
        m_emptyHint = CCLabelBMFont::create("No active HUD labels. Enable counters in Labels tab first.", "bigFont.fnt");
        m_emptyHint->limitLabelWidth(m_size.width - 60.0f, 0.42f, 0.2f);
        m_emptyHint->setColor({210, 214, 232});
        m_emptyHint->setVisible(false);
        m_mainLayer->addChildAtPosition(m_emptyHint, Anchor::Center, {0.0f, 10.0f});
        m_emptyHint->setZOrder(4);

        // Bottom floating toolbar (Stack All | Snap | Reset | Done)
        constexpr float kToolW = 352.0f;
        constexpr float kToolH = 34.0f;
        m_toolbarBg = NineSlice::create("square02b_001.png");
        m_toolbarBg->setContentSize({kToolW, kToolH});
        m_toolbarBg->setColor(getPanelBgColor());
        m_toolbarBg->setOpacity(240);
        m_mainLayer->addChildAtPosition(m_toolbarBg, Anchor::Bottom, {0.0f, 22.0f});
        m_toolbarBg->setZOrder(12);

        auto* toolMenu = CCMenu::create();
        toolMenu->setContentSize({kToolW, kToolH});
        toolMenu->setPosition({0.0f, 0.0f});
        m_toolbarBg->addChild(toolMenu, 2);

        auto addToolBtn = [&](float cx, float w, std::string const& text, char const* icon, ccColor3B bg, ccColor3B fg, std::function<void()> cb, NineSlice** outBg = nullptr, CCLabelBMFont** outLbl = nullptr) {
            auto* spr = NineSlice::create("square02b_001.png");
            spr->setContentSize({w, 24.0f});
            spr->setColor(bg);
            spr->setOpacity(235);
            bool hasIc = false;
            if (auto* ic = makeIconSprite(icon, 10.5f, fg)) {
                spr->addChildAtPosition(ic, Anchor::Left, {11.0f, 0.0f});
                hasIc = true;
            }
            auto* lbl = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
            lbl->limitLabelWidth(w - (hasIc ? 26.0f : 10.0f), 0.34f, 0.16f);
            lbl->setColor(fg);
            spr->addChildAtPosition(lbl, Anchor::Center, {hasIc ? 6.0f : 0.0f, 0.0f});
            if (outBg) *outBg = spr;
            if (outLbl) *outLbl = lbl;

            auto* btn = CCMenuItemExt::createSpriteExtra(spr, [cb](auto) {
                if (cb) cb();
            });
            btn->setPosition({cx, kToolH * 0.5f});
            toolMenu->addChild(btn);
        };

        addToolBtn(48.0f, 80.0f, "Stack", "axis_ic_layout_grid.png"_spr, getCardBgColor(false), {236, 238, 248}, [this] {
            stackAllTopLeft();
        });
        addToolBtn(134.0f, 80.0f, "Snap: ON", "axis_ic_circle_dot.png"_spr, getCardBgColor(true), acc, [this] {
            m_snapEnabled = !m_snapEnabled;
            if (m_snapBtnLbl) m_snapBtnLbl->setString(m_snapEnabled ? "Snap: ON" : "Snap: OFF");
            if (m_snapBtnBg) m_snapBtnBg->setColor(getCardBgColor(m_snapEnabled));
        }, &m_snapBtnBg, &m_snapBtnLbl);
        addToolBtn(220.0f, 80.0f, "Reset", "axis_ic_eraser.png"_spr, getCardBgColor(false), {236, 238, 248}, [this] {
            MobileUI::get().resetLabelLayout();
            rebuildItems();
        });
        addToolBtn(306.0f, 80.0f, "Done", "axis_ic_x.png"_spr, acc, {20, 20, 34}, [this] {
            this->onClose(nullptr);
        });

        rebuildItems();
        return true;
    }

    void rebuildItems() {
        for (auto& it : m_items) {
            if (it.pill) it.pill->removeFromParent();
        }
        m_items.clear();
        m_dragIdx = -1;
        hideSnapGuides();

        auto& cfg = Config::get();
        int fontIdx = std::clamp(cfg.getInt("status.font", 0), 0, 2);
        char const* fontFile = hudFontFile(fontIdx);

        float normScale = 0.44f;
        if (auto* probe = CCLabelBMFont::create("L", fontFile)) {
            float lh = probe->getContentHeight();
            if (lh > 1.0f) normScale = (32.5f / lh) * 0.44f;
        }
        float userScale = std::clamp(cfg.getFloat("status.scale", 0.75f), 0.2f, 3.0f);
        float baseScale = normScale * userScale;

        struct DefSpec {
            char const* key;
            char const* title;
            std::string sample;
            int defAnchor;
            bool isDot = false;
        };
        std::vector<DefSpec> specs = {
            {"status.cheat_indicator", "Cheat Dot", ".", 0, true},
            {"status.fps", "FPS", "240 FPS", 0},
            {"status.cps", "CPS", "12 CPS", 0},
            {"status.noclip_accuracy", "Noclip Acc", "100.00%", 0},
            {"status.noclip_deaths", "Noclip Deaths", "0 Deaths", 0},
            {"status.percentage", "Percentage", "45.20%", 0},
            {"status.best_run", "Best Run", "Best Run: 67%", 0},
            {"status.attempts", "Attempts", "Attempt 12", 0},
            {"status.jumps", "Jumps", "Jumps: 42", 0},
            {"status.level_time", "Level Time", "12.34s", 0},
            {"status.session_time", "Session Time", "00:15:30", 0},
            {"status.clock", "Clock", "14:25:00", 1},
            {"status.testmode", "Testmode", "Testmode", 0},
            {"status.position", "Position", "X: 120.5 Y: 90.0", 0},
            {"status.velocity", "Velocity", "Vel Y: 0.00", 0},
            {"status.frame", "Frame", "Frame: 1200", 0},
            {"status.replay_state", "Replay State", "Replay: Idle", 3},
        };
        if (cfg.getBool("status.message", false)) {
            std::string msg = cfg.getString("status.message.text", "Axis");
            if (!msg.empty()) {
                specs.push_back({"status.message", "Message", msg, 0});
            }
        }
        std::string customSample;
        for (int i = 1; i <= 24; ++i) {
            std::string tmpl = cfg.getString(fmt::format("status.field.{}", i), "");
            if (!tmpl.empty()) {
                customSample = "Custom Fields";
                break;
            }
        }
        if (!customSample.empty()) {
            specs.push_back({"status.custom_fields", "Custom Fields", customSample, 0});
        }

        constexpr float kSafeMargin = 4.0f;
        CCSize containerSize{
            std::max(100.0f, m_size.width - kSafeMargin * 2.0f),
            std::max(100.0f, m_size.height - kSafeMargin * 2.0f)
        };

        std::array<std::vector<size_t>, 9> anchorGroups{};
        for (auto const& sp : specs) {
            bool isCustomField = (std::string(sp.key) == "status.custom_fields");
            if (!isCustomField && !cfg.getBool(sp.key, false)) continue;

            auto* lbl = CCLabelBMFont::create(sp.sample.c_str(), fontFile);
            if (!lbl) continue;
            float sc = sp.isDot ? (baseScale * 1.45f) : baseScale;
            lbl->setScale(sc);
            lbl->setColor({245, 247, 255});

            auto bb = lbl->boundingBox().size;
            CCSize boxSize{std::max(26.0f, bb.width + 12.0f), std::max(18.0f, bb.height + 6.0f)};

            auto* pill = NineSlice::create("square02b_001.png");
            pill->setContentSize(boxSize);
            pill->setColor(getCardBgColor(false));
            pill->setOpacity(170);
            pill->addChildAtPosition(lbl, Anchor::Center);
            m_mainLayer->addChild(pill, 6);

            DragItem item;
            item.key = sp.key;
            item.title = sp.title;
            item.sampleText = sp.sample;
            item.defaultAnchor = std::clamp(cfg.getInt(std::string(sp.key) + ".pos", sp.defAnchor), 0, 8);
            item.pill = pill;
            item.label = lbl;
            item.boxSize = boxSize;
            item.isDot = sp.isDot;

            size_t idx = m_items.size();
            if (cfg.getBool(std::string(sp.key) + ".custom_pos", false)) {
                float nx = std::clamp(cfg.getFloat(std::string(sp.key) + ".x", 0.5f), 0.0f, 1.0f);
                float ny = std::clamp(cfg.getFloat(std::string(sp.key) + ".y", 0.5f), 0.0f, 1.0f);
                item.pos = CCPoint{kSafeMargin + containerSize.width * nx, kSafeMargin + containerSize.height * ny};
                pill->setPosition(item.pos);
            } else {
                anchorGroups[item.defaultAnchor].push_back(idx);
            }
            m_items.push_back(std::move(item));
        }

        // Compute default anchor positions identically to StatusHUD::sortAnchorChildren
        for (int a = 0; a < 9; ++a) {
            auto const& grp = anchorGroups[a];
            if (grp.empty()) continue;
            CCPoint pt = anchorPt(a);
            CCPoint origin{
                kSafeMargin + containerSize.width * pt.x,
                kSafeMargin + containerSize.height * pt.y
            };
            float totalH = 0.0f;
            for (size_t idx : grp) {
                totalH += m_items[idx].label->boundingBox().size.height;
            }
            float y = 0.0f;
            float modX = (pt.x <= 0.01f) ? 0.5f : (pt.x >= 0.99f ? -0.5f : 0.0f);
            for (size_t idx : grp) {
                auto& it = m_items[idx];
                auto lb = it.label->boundingBox().size;
                float px = origin.x + lb.width * modX;
                float py = origin.y;
                if (pt.y <= 0.01f) {
                    py += y + lb.height * 0.5f;
                } else if (pt.y < 0.99f) {
                    py += (totalH * 0.5f) - y - lb.height * 0.5f;
                } else {
                    py += -y - lb.height * 0.5f;
                }
                it.pos = CCPoint{px, py};
                it.pill->setPosition(it.pos);
                y += lb.height;
            }
        }

        if (m_emptyHint) {
            m_emptyHint->setVisible(m_items.empty());
        }
    }

    void saveItemPosition(DragItem const& it) {
        constexpr float kSafeMargin = 4.0f;
        CCSize containerSize{
            std::max(100.0f, m_size.width - kSafeMargin * 2.0f),
            std::max(100.0f, m_size.height - kSafeMargin * 2.0f)
        };
        float nx = std::clamp((it.pos.x - kSafeMargin) / containerSize.width, 0.0f, 1.0f);
        float ny = std::clamp((it.pos.y - kSafeMargin) / containerSize.height, 0.0f, 1.0f);

        auto& cfg = Config::get();
        cfg.setBool(it.key + ".custom_pos", true);
        cfg.setFloat(it.key + ".x", nx);
        cfg.setFloat(it.key + ".y", ny);
        cfg.markDirty();
    }

    void stackAllTopLeft() {
        if (m_items.empty()) return;
        constexpr float kSafeMargin = 4.0f;
        float curY = m_size.height - kSafeMargin - 42.0f;
        for (auto& it : m_items) {
            float halfW = it.boxSize.width * 0.5f;
            float halfH = it.boxSize.height * 0.5f;
            it.pos.x = kSafeMargin + halfW + 6.0f;
            it.pos.y = std::max(kSafeMargin + halfH + 44.0f, curY - halfH);
            if (it.pill) it.pill->setPosition(it.pos);
            saveItemPosition(it);
            curY -= (it.boxSize.height + 2.0f);
        }
        Config::get().flushSave(true);
    }

    void hideSnapGuides() {
        if (m_snapLineX) m_snapLineX->setVisible(false);
        if (m_snapLineY) m_snapLineY->setVisible(false);
    }

    bool handleTouchBegan(CCTouch* touch) {
        if (!touch || !m_mainLayer) return false;
        CCPoint loc = m_mainLayer->convertToNodeSpace(touch->getLocation());

        // Toolbar always keeps priority over label pills
        if (m_toolbarBg) {
            CCRect barBox = m_toolbarBg->boundingBox();
            barBox.origin = barBox.origin - CCPoint{6.0f, 6.0f};
            barBox.size = barBox.size + CCSize{12.0f, 12.0f};
            if (barBox.containsPoint(loc)) return false;
        }

        for (int i = static_cast<int>(m_items.size()) - 1; i >= 0; --i) {
            auto& it = m_items[i];
            float hw = std::max(18.0f, it.boxSize.width * 0.5f + 8.0f);
            float hh = std::max(14.0f, it.boxSize.height * 0.5f + 8.0f);
            if (std::abs(loc.x - it.pos.x) <= hw && std::abs(loc.y - it.pos.y) <= hh) {
                m_dragIdx = i;
                m_dragOffset = it.pos - loc;
                if (it.pill) {
                    it.pill->setColor(getAccentColor());
                    it.pill->setOpacity(225);
                    it.pill->setZOrder(9);
                }
                if (it.label) it.label->setColor({20, 20, 34});
                return true;
            }
        }
        return false;
    }

    bool handleTouchMoved(CCTouch* touch) {
        if (m_dragIdx < 0 || m_dragIdx >= static_cast<int>(m_items.size()) || !touch) return false;
        CCPoint loc = m_mainLayer->convertToNodeSpace(touch->getLocation());
        auto& active = m_items[m_dragIdx];

        constexpr float kSafeMargin = 4.0f;
        float hw = active.boxSize.width * 0.5f;
        float hh = active.boxSize.height * 0.5f;
        float nx = std::clamp(loc.x + m_dragOffset.x, kSafeMargin + hw, std::max(kSafeMargin + hw + 1.0f, m_size.width - kSafeMargin - hw));
        float ny = std::clamp(loc.y + m_dragOffset.y, kSafeMargin + hh, std::max(kSafeMargin + hh + 1.0f, m_size.height - kSafeMargin - hh));

        bool snappedX = false;
        bool snappedY = false;

        if (m_snapEnabled) {
            if (std::abs(nx - m_size.width * 0.5f) < 7.0f) {
                nx = m_size.width * 0.5f;
                snappedX = true;
            }
            if (std::abs(ny - m_size.height * 0.5f) < 7.0f) {
                ny = m_size.height * 0.5f;
                snappedY = true;
            }

            for (int j = 0; j < static_cast<int>(m_items.size()); ++j) {
                if (j == m_dragIdx) continue;
                auto const& other = m_items[j];
                if (!snappedX && std::abs(nx - other.pos.x) < 9.0f) {
                    nx = other.pos.x;
                    snappedX = true;
                }
                if (!snappedX && std::abs((nx - hw) - (other.pos.x - other.boxSize.width * 0.5f)) < 8.0f) {
                    nx = (other.pos.x - other.boxSize.width * 0.5f) + hw;
                    snappedX = true;
                }
                if (std::abs(nx - other.pos.x) < 22.0f) {
                    float step = hh + other.boxSize.height * 0.5f + 2.0f;
                    if (!snappedY && std::abs(ny - (other.pos.y - step)) < 8.5f) {
                        ny = other.pos.y - step;
                        snappedY = true;
                    } else if (!snappedY && std::abs(ny - (other.pos.y + step)) < 8.5f) {
                        ny = other.pos.y + step;
                        snappedY = true;
                    }
                }
                if (!snappedY && std::abs(ny - other.pos.y) < 7.0f) {
                    ny = other.pos.y;
                    snappedY = true;
                }
            }
        }

        if (m_snapLineX) {
            m_snapLineX->setVisible(snappedX);
            if (snappedX) m_snapLineX->setPositionX(nx - 0.5f);
        }
        if (m_snapLineY) {
            m_snapLineY->setVisible(snappedY);
            if (snappedY) m_snapLineY->setPositionY(ny - 0.5f);
        }

        active.pos = CCPoint{nx, ny};
        if (active.pill) active.pill->setPosition(active.pos);
        return true;
    }

    bool handleTouchEnded(CCTouch*) {
        if (m_dragIdx < 0 || m_dragIdx >= static_cast<int>(m_items.size())) return false;
        auto& active = m_items[m_dragIdx];
        if (active.pill) {
            active.pill->setColor(getCardBgColor(false));
            active.pill->setOpacity(170);
            active.pill->setZOrder(6);
        }
        if (active.label) active.label->setColor({245, 247, 255});
        saveItemPosition(active);
        m_dragIdx = -1;
        hideSnapGuides();
        return true;
    }

    void onClose(CCObject* sender) override {
        Config::get().flushSave(true);
        if (s_activeLabelEditor == this) {
            s_activeLabelEditor = nullptr;
        }
        Popup::onClose(sender);
    }

private:
    std::vector<DragItem> m_items;
    int m_dragIdx = -1;
    CCPoint m_dragOffset{};
    bool m_snapEnabled = true;

    NineSlice* m_toolbarBg = nullptr;
    NineSlice* m_snapBtnBg = nullptr;
    CCLabelBMFont* m_snapBtnLbl = nullptr;
    CCLabelBMFont* m_emptyHint = nullptr;
    CCLayerColor* m_snapLineX = nullptr;
    CCLayerColor* m_snapLineY = nullptr;
};

// ============================================================================
// AxisFloatingBall: QOLMod AndroidBall + Eclipse FloatingButton architecture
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

    static bool isAnyMenuOpen() {
        if (s_activeMacroPopup != nullptr || s_activeLabelEditor != nullptr) return true;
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
        return true;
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
            if (s_activeLabelEditor != nullptr) {
                if (auto* touch = static_cast<CCTouch*>(pTouches->anyObject())) {
                    switch (uIndex) {
                        case ccTouchType::CCTOUCHBEGAN:
                            if (s_activeLabelEditor->handleTouchBegan(touch)) return;
                            break;
                        case ccTouchType::CCTOUCHMOVED:
                            if (s_activeLabelEditor->handleTouchMoved(touch)) return;
                            break;
                        case ccTouchType::CCTOUCHENDED:
                        case ccTouchType::CCTOUCHCANCELLED:
                            if (s_activeLabelEditor->handleTouchEnded(touch)) return;
                            break;
                        default:
                            break;
                    }
                }
            } else if (auto* ball = AxisFloatingBall::get(); ball && ball->shouldShow() && !AxisFloatingBall::isAnyMenuOpen()) {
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

// ============================================================================
// PauseLayer Right-Side Dedicated Macro Button (All Platforms) + Mobile Fallback
// ============================================================================
class $modify(AxisMacroPauseHook, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        // Dedicated Macro Studio button on the right side of PauseLayer
        CCNode* rightMenu = this->getChildByID("right-button-menu");
        CCSprite* btnSpr = nullptr;
        if (auto* botIcon = makeIconSprite("axis_ic_bot.png"_spr, 22.0f, {255, 255, 255})) {
            btnSpr = CircleButtonSprite::create(botIcon, CircleBaseColor::DarkPurple, CircleBaseSize::Small);
        }
        if (!btnSpr) {
            btnSpr = CCSprite::createWithSpriteFrameName("GJ_playBtn2_001.png");
            if (btnSpr) btnSpr->setScale(0.35f);
        }
        if (btnSpr) {
            auto* macroBtn = CCMenuItemExt::createSpriteExtra(btnSpr, [](auto) {
                MobileUI::get().openXdBotPopup();
            });
            macroBtn->setID("axis-macro-pause-button"_spr);
            if (rightMenu) {
                rightMenu->addChild(macroBtn);
                rightMenu->updateLayout();
            } else {
                auto* fallbackMenu = CCMenu::create();
                fallbackMenu->setID("axis-macro-fallback-menu"_spr);
                auto winSize = CCDirector::sharedDirector()->getWinSize();
                macroBtn->setPosition({winSize.width - 34.0f, winSize.height * 0.5f + 56.0f});
                fallbackMenu->setPosition({0.0f, 0.0f});
                fallbackMenu->addChild(macroBtn);
                this->addChild(fallbackMenu, 10);
            }
        }

#ifdef GEODE_IS_MOBILE
        // Only show left-side fallback menu shortcut if the user disabled the floating ball
        // (Fixes duplicate Axis menu button appearing on PauseLayer!)
        if (!Config::get().getBool("home.floating_button", true)) {
            if (auto* leftMenu = this->getChildByID("left-button-menu")) {
                auto* lbl = CCLabelBMFont::create("A", "bigFont.fnt");
                if (auto* spr = CircleButtonSprite::create(lbl, CircleBaseColor::Pink, CircleBaseSize::Small)) {
                    auto* btn = CCMenuItemExt::createSpriteExtra(spr, [](auto) {
                        MobileUI::get().toggle();
                    });
                    btn->setID("axis-pause-button"_spr);
                    leftMenu->addChild(btn);
                    leftMenu->updateLayout();
                }
            }
        }
#endif
    }
};

#ifdef GEODE_IS_MOBILE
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

void MobileUI::openXdBotPopup() {
    if (s_activeMacroPopup) return;
    if (auto* pop = AxisMacroPopup::create()) {
        pop->show();
    }
}

void MobileUI::openLabelLayoutEditor() {
    if (s_activeLabelEditor) return;
    if (auto* pop = AxisLabelLayoutOverlay::create()) {
        pop->show();
    }
}

void MobileUI::resetLabelLayout() {
    static constexpr std::array<const char*, 20> kStatusKeys = {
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
    auto& cfg = Config::get();
    for (auto const* k : kStatusKeys) {
        cfg.setBool(std::string(k) + ".custom_pos", false);
    }
    cfg.markDirty();
    cfg.flushSave(true);
    Notification::create("Label positions reset to anchors", NotificationIcon::Info, 1.3f)->show();
}

void MobileUI::refreshFloatingButton() {
    if (auto* ball = AxisFloatingBall::get()) {
        ball->refreshStyle();
    }
}

} // namespace axis::ui
