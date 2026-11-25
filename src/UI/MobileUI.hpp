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

    // Opens the dedicated Playback & Frame Counter Studio popup (right below Bot button).
    void openPlaybackPopup();

    // Refresh floating button visuals (color, scale, opacity, visibility) after config changes.
    void refreshFloatingButton();
};

} // namespace axis::ui
