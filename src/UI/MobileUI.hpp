#pragma once

#include <Geode/Geode.hpp>
#include <functional>
#include <string>

namespace axis::ui {

class MobileUI {
public:
    static MobileUI& get();

    // Attaches the draggable floating menu ball to OverlayManager (idempotent).
    void ensureFloatingButton();

    // Opens, closes, or toggles the native Cocos2d mobile menu popup.
    void open();
    void close();
    void toggle();
    bool isOpen() const;

    // Opens the dedicated Macro Studio popup (triggered from PauseLayer right menu).
    void openXdBotPopup();

    // Re-reads the saved floating-button position (and its visibility) after config changes.
    void refreshFloatingButton();

    // Keeps the floating ball out of the way while the mobile shell is on screen.
    void setFloatingButtonHidden(bool hidden);
};

} // namespace axis::ui
