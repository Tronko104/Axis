#include "KeybindManager.hpp"
#include "Config.hpp"
#include "../Hacks/Hacks.hpp"
#include <filesystem>
#include <fstream>
#include <matjson.hpp>

using namespace geode::prelude;

namespace axis::core {

KeybindManager& KeybindManager::get() {
    static KeybindManager instance;
    return instance;
}

void KeybindManager::init() {
    load();
    int chosen = Config::get().getInt("keybinds.chosen_key", 0);
    if (chosen > 0 && chosen < 512) {
        m_pendingKey = static_cast<cocos2d::enumKeyCodes>(chosen);
    }
}

void KeybindManager::load() {
    auto path = std::filesystem::path(Mod::get()->getSaveDir().native()) / "axis_keybinds.json";
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return;

    std::ifstream ifs(path);
    if (!ifs.is_open()) return;

    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    auto parsed = matjson::parse(content);
    if (!parsed.isOk()) return;

    auto root = parsed.unwrap();
    if (!root.isArray()) return;

    m_binds.clear();
    bool migrated = false;
    for (auto const& item : root.asArray().unwrap()) {
        if (!item.isObject()) continue;
        std::string id = item["id"].asString().unwrapOr("");
        std::string name = item["name"].asString().unwrapOr(id);
        int keyInt = static_cast<int>(item["key"].asInt().unwrapOr(0));
        if (id.empty() || keyInt <= 0) continue;

        // Migrate legacy ImGuiKey integers (>= 512) stored by older builds
        cocos2d::enumKeyCodes key = cocos2d::KEY_None;
        if (keyInt >= 512) {
            key = imguiKeyToCocos(static_cast<ImGuiKey>(keyInt));
            migrated = true;
        } else {
            key = static_cast<cocos2d::enumKeyCodes>(keyInt);
        }

        if (key != cocos2d::KEY_None) {
            m_binds[id] = BoundHack{id, name, key};
        }
    }
    if (migrated) {
        save();
    }
}

void KeybindManager::save() {
    std::vector<matjson::Value> arr;
    arr.reserve(m_binds.size());
    for (auto const& [id, bind] : m_binds) {
        if (bind.key == cocos2d::KEY_None) continue;
        matjson::Value obj = matjson::Value::object();
        obj["id"] = bind.hackId;
        obj["name"] = bind.displayName;
        obj["key"] = static_cast<int>(bind.key);
        arr.push_back(std::move(obj));
    }
    matjson::Value root = std::move(arr);

    auto saveDir = std::filesystem::path(Mod::get()->getSaveDir().native());
    std::error_code ec;
    std::filesystem::create_directories(saveDir, ec);
    auto path = saveDir / "axis_keybinds.json";
    auto tmpPath = saveDir / "axis_keybinds.json.tmp";

    std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
    if (ofs.is_open()) {
        std::string dumped = root.dump(2);
        ofs.write(dumped.data(), static_cast<std::streamsize>(dumped.size()));
        ofs.flush();
        ofs.close();

        if (!ofs.good()) {
            ec.clear();
            std::filesystem::remove(tmpPath, ec);
            return;
        }

        std::filesystem::rename(tmpPath, path, ec);
        if (ec) {
            ec.clear();
            std::filesystem::copy_file(tmpPath, path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmpPath, ec);
        }
    }
}

void KeybindManager::registerAction(const std::string& hackId, const std::string& displayName, std::function<void()> callback) {
    m_actions[hackId] = std::move(callback);
    auto it = m_binds.find(hackId);
    if (it != m_binds.end()) {
        it->second.displayName = displayName;
    }
}

void KeybindManager::onKeyDown(cocos2d::enumKeyCodes key) {
    if (key == cocos2d::KEY_None) return;

    // Respect "Disable in Editor" setting
    if (Config::get().getBool("keybinds.disable_in_editor", true) && LevelEditorLayer::get() != nullptr) {
        return;
    }

    bool toggledAny = false;
    for (auto const& [id, bind] : m_binds) {
        if (bind.key == key) {
            auto actIt = m_actions.find(id);
            if (actIt != m_actions.end() && actIt->second) {
                actIt->second();
            } else {
                // Only real boolean toggles can be flipped from a keybind. Ids
                // that are action buttons (bound by their label) or int/float
                // settings must not create a phantom bool entry in the config.
                if (!Config::get().hasBool(id)) {
                    continue;
                }
                bool cur = Config::get().getBool(id, false);
                Config::get().setBool(id, !cur);
                Config::get().markAttemptCheated();
                toggledAny = true;
            }
        }
    }
    if (toggledAny) {
        Config::get().markDirty();
    }
}

bool KeybindManager::handleHackClick(const std::string& hackId, const std::string& displayName) {
    if (m_bindMode == BindMode::SetHack) {
        if (m_pendingKey != cocos2d::KEY_None) {
            setKeybind(hackId, displayName, m_pendingKey);
            axis::hacks::showQuickToast(
                fmt::format("Bound '{}' to {}", displayName, keyToString(m_pendingKey)),
                axis::hacks::ToastIcon::Success,
                0.75f
            );
        }
        m_bindMode = BindMode::None;
        return true;
    }
    if (m_bindMode == BindMode::RemoveHack) {
        removeKeybind(hackId);
        axis::hacks::showQuickToast(
            fmt::format("Removed keybind from '{}'", displayName),
            axis::hacks::ToastIcon::Info,
            0.75f
        );
        m_bindMode = BindMode::None;
        return true;
    }
    return false;
}

void KeybindManager::setKeybind(const std::string& hackId, const std::string& displayName, cocos2d::enumKeyCodes key) {
    m_binds[hackId] = BoundHack{hackId, displayName, key};
    save();
}

void KeybindManager::removeKeybind(const std::string& hackId) {
    m_binds.erase(hackId);
    save();
}

cocos2d::enumKeyCodes KeybindManager::getKeybindForHack(const std::string& hackId) const {
    auto it = m_binds.find(hackId);
    return it != m_binds.end() ? it->second.key : cocos2d::KEY_None;
}

cocos2d::enumKeyCodes KeybindManager::imguiKeyToCocos(ImGuiKey key) {
    using namespace cocos2d;
    if (key >= ImGuiKey_A && key <= ImGuiKey_Z) {
        return static_cast<enumKeyCodes>(KEY_A + (key - ImGuiKey_A));
    }
    if (key >= ImGuiKey_0 && key <= ImGuiKey_9) {
        return static_cast<enumKeyCodes>(KEY_Zero + (key - ImGuiKey_0));
    }
    if (key >= ImGuiKey_F1 && key <= ImGuiKey_F12) {
        return static_cast<enumKeyCodes>(KEY_F1 + (key - ImGuiKey_F1));
    }
    if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9) {
        return static_cast<enumKeyCodes>(KEY_NumPad0 + (key - ImGuiKey_Keypad0));
    }
    switch (key) {
        case ImGuiKey_Tab:           return KEY_Tab;
        case ImGuiKey_LeftArrow:     return KEY_Left;
        case ImGuiKey_RightArrow:    return KEY_Right;
        case ImGuiKey_UpArrow:       return KEY_Up;
        case ImGuiKey_DownArrow:     return KEY_Down;
        case ImGuiKey_PageUp:        return KEY_PageUp;
        case ImGuiKey_PageDown:      return KEY_PageDown;
        case ImGuiKey_Home:          return KEY_Home;
        case ImGuiKey_End:           return KEY_End;
        case ImGuiKey_Insert:        return KEY_Insert;
        case ImGuiKey_Delete:        return KEY_Delete;
        case ImGuiKey_Backspace:     return KEY_Backspace;
        case ImGuiKey_Space:         return KEY_Space;
        case ImGuiKey_Enter:         return KEY_Enter;
        case ImGuiKey_KeypadEnter:   return KEY_Enter;
        case ImGuiKey_Escape:        return KEY_Escape;
        case ImGuiKey_LeftCtrl:      return KEY_LeftControl;
        case ImGuiKey_RightCtrl:     return KEY_RightControl;
        case ImGuiKey_LeftShift:     return KEY_LeftShift;
        case ImGuiKey_RightShift:    return KEY_RightShift;
        case ImGuiKey_LeftAlt:       return KEY_Alt;
        case ImGuiKey_RightAlt:      return KEY_Alt;
        case ImGuiKey_CapsLock:      return KEY_CapsLock;
        case ImGuiKey_Apostrophe:    return KEY_OEM7;
        case ImGuiKey_Comma:         return KEY_OEMComma;
        case ImGuiKey_Minus:         return KEY_OEMMinus;
        case ImGuiKey_Period:        return KEY_OEMPeriod;
        case ImGuiKey_Slash:         return KEY_OEM2;
        case ImGuiKey_Semicolon:     return KEY_OEM1;
        case ImGuiKey_Equal:         return KEY_OEMPlus;
        case ImGuiKey_LeftBracket:   return KEY_OEM4;
        case ImGuiKey_Backslash:     return KEY_OEM5;
        case ImGuiKey_RightBracket:  return KEY_OEM6;
        case ImGuiKey_GraveAccent:   return KEY_OEM3;
        default:                     return KEY_None;
    }
}

ImGuiKey KeybindManager::cocosKeyToImGui(cocos2d::enumKeyCodes key) {
    using namespace cocos2d;
    if (key >= KEY_A && key <= KEY_Z) {
        return static_cast<ImGuiKey>(ImGuiKey_A + (key - KEY_A));
    }
    if (key >= KEY_Zero && key <= KEY_Nine) {
        return static_cast<ImGuiKey>(ImGuiKey_0 + (key - KEY_Zero));
    }
    if (key >= KEY_F1 && key <= KEY_F12) {
        return static_cast<ImGuiKey>(ImGuiKey_F1 + (key - KEY_F1));
    }
    if (key >= KEY_NumPad0 && key <= KEY_NumPad9) {
        return static_cast<ImGuiKey>(ImGuiKey_Keypad0 + (key - KEY_NumPad0));
    }
    switch (key) {
        case KEY_Tab:           return ImGuiKey_Tab;
        case KEY_Left:
        case KEY_ArrowLeft:     return ImGuiKey_LeftArrow;
        case KEY_Right:
        case KEY_ArrowRight:    return ImGuiKey_RightArrow;
        case KEY_Up:
        case KEY_ArrowUp:       return ImGuiKey_UpArrow;
        case KEY_Down:
        case KEY_ArrowDown:     return ImGuiKey_DownArrow;
        case KEY_PageUp:        return ImGuiKey_PageUp;
        case KEY_PageDown:      return ImGuiKey_PageDown;
        case KEY_Home:          return ImGuiKey_Home;
        case KEY_End:           return ImGuiKey_End;
        case KEY_Insert:        return ImGuiKey_Insert;
        case KEY_Delete:        return ImGuiKey_Delete;
        case KEY_Backspace:     return ImGuiKey_Backspace;
        case KEY_Space:         return ImGuiKey_Space;
        case KEY_Enter:         return ImGuiKey_Enter;
        case KEY_Escape:        return ImGuiKey_Escape;
        case KEY_Control:
        case KEY_LeftControl:   return ImGuiKey_LeftCtrl;
        case KEY_RightControl:  return ImGuiKey_RightCtrl;
        case KEY_Shift:
        case KEY_LeftShift:     return ImGuiKey_LeftShift;
        case KEY_RightShift:    return ImGuiKey_RightShift;
        case KEY_Alt:           return ImGuiKey_LeftAlt;
        case KEY_CapsLock:      return ImGuiKey_CapsLock;
        case KEY_OEM7:          return ImGuiKey_Apostrophe;
        case KEY_OEMComma:      return ImGuiKey_Comma;
        case KEY_OEMMinus:      return ImGuiKey_Minus;
        case KEY_OEMPeriod:     return ImGuiKey_Period;
        case KEY_OEM2:          return ImGuiKey_Slash;
        case KEY_OEM1:          return ImGuiKey_Semicolon;
        case KEY_OEMPlus:       return ImGuiKey_Equal;
        case KEY_OEM4:          return ImGuiKey_LeftBracket;
        case KEY_OEM5:          return ImGuiKey_Backslash;
        case KEY_OEM6:          return ImGuiKey_RightBracket;
        case KEY_OEM3:          return ImGuiKey_GraveAccent;
        default:                return ImGuiKey_None;
    }
}

std::string KeybindManager::keyToString(cocos2d::enumKeyCodes key) {
    using namespace cocos2d;
    if (key == KEY_None || static_cast<int>(key) <= 0) return "N/A";
    if (key >= KEY_A && key <= KEY_Z) {
        return std::string(1, static_cast<char>('A' + (key - KEY_A)));
    }
    if (key >= KEY_Zero && key <= KEY_Nine) {
        return std::string(1, static_cast<char>('0' + (key - KEY_Zero)));
    }
    if (key >= KEY_F1 && key <= KEY_F12) {
        return fmt::format("F{}", 1 + (key - KEY_F1));
    }
    if (key >= KEY_NumPad0 && key <= KEY_NumPad9) {
        return fmt::format("Num {}", key - KEY_NumPad0);
    }
    switch (key) {
        case KEY_Tab:           return "Tab";
        case KEY_Space:         return "Space";
        case KEY_Enter:         return "Enter";
        case KEY_Escape:        return "Esc";
        case KEY_Backspace:     return "Bksp";
        case KEY_Left:
        case KEY_ArrowLeft:     return "Left";
        case KEY_Right:
        case KEY_ArrowRight:    return "Right";
        case KEY_Up:
        case KEY_ArrowUp:       return "Up";
        case KEY_Down:
        case KEY_ArrowDown:     return "Down";
        case KEY_PageUp:        return "PgUp";
        case KEY_PageDown:      return "PgDn";
        case KEY_Home:          return "Home";
        case KEY_End:           return "End";
        case KEY_Insert:        return "Ins";
        case KEY_Delete:        return "Del";
        case KEY_Shift:
        case KEY_LeftShift:     return "LShift";
        case KEY_RightShift:    return "RShift";
        case KEY_Control:
        case KEY_LeftControl:   return "LCtrl";
        case KEY_RightControl:  return "RCtrl";
        case KEY_Alt:           return "Alt";
        case KEY_CapsLock:      return "Caps";
        case KEY_OEM3:          return "`";
        case KEY_OEMMinus:      return "-";
        case KEY_OEMPlus:       return "=";
        case KEY_OEM4:          return "[";
        case KEY_OEM6:          return "]";
        case KEY_OEM5:          return "\\";
        case KEY_OEM1:          return ";";
        case KEY_OEM7:          return "'";
        case KEY_OEMComma:      return ",";
        case KEY_OEMPeriod:     return ".";
        case KEY_OEM2:          return "/";
        default: break;
    }
    if (auto* dir = CCDirector::sharedDirector()) {
        if (auto* dispatcher = dir->getKeyboardDispatcher()) {
            if (const char* name = dispatcher->keyToString(key)) {
                return name;
            }
        }
    }
    return fmt::format("Key {}", static_cast<int>(key));
}

} // namespace axis::core
