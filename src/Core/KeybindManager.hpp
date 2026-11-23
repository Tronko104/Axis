#pragma once

#include <Geode/Geode.hpp>
#include <imgui.h>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace axis::core {

enum class BindMode {
    None = 0,
    SetHack = 1,
    RemoveHack = 2
};

struct BoundHack {
    std::string hackId;
    std::string displayName;
    cocos2d::enumKeyCodes key = cocos2d::KEY_None;
};

class KeybindManager {
public:
    static KeybindManager& get();

    void init();
    void load();
    void save();

    void registerAction(const std::string& hackId, const std::string& displayName, std::function<void()> callback);
    void onKeyDown(cocos2d::enumKeyCodes key);

    void setPendingKey(cocos2d::enumKeyCodes key) { m_pendingKey = key; }
    cocos2d::enumKeyCodes getPendingKey() const { return m_pendingKey; }

    void setBindMode(BindMode mode) { m_bindMode = mode; }
    BindMode getBindMode() const { return m_bindMode; }

    // Called when user clicks a hack in the UI while SetHack or RemoveHack mode is active
    bool handleHackClick(const std::string& hackId, const std::string& displayName);

    void setKeybind(const std::string& hackId, const std::string& displayName, cocos2d::enumKeyCodes key);
    void removeKeybind(const std::string& hackId);
    cocos2d::enumKeyCodes getKeybindForHack(const std::string& hackId) const;
    const std::unordered_map<std::string, BoundHack>& getAllKeybinds() const { return m_binds; }

    static std::string keyToString(cocos2d::enumKeyCodes key);
    static cocos2d::enumKeyCodes imguiKeyToCocos(ImGuiKey key);
    static ImGuiKey cocosKeyToImGui(cocos2d::enumKeyCodes key);

private:
    KeybindManager() = default;

    cocos2d::enumKeyCodes m_pendingKey = cocos2d::KEY_None;
    BindMode m_bindMode = BindMode::None;
    std::unordered_map<std::string, BoundHack> m_binds;
    std::unordered_map<std::string, std::function<void()>> m_actions;
};

} // namespace axis::core
