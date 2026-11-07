#include "KeybindManager.hpp"
#include "Config.hpp"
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
}

void KeybindManager::load() {
    auto path = Mod::get()->getSaveDir() / "axis_keybinds.json";
    if (!std::filesystem::exists(path)) return;

    std::ifstream ifs(path);
    if (!ifs.is_open()) return;

    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    auto parsed = matjson::parse(content);
    if (!parsed.isOk()) return;

    auto root = parsed.unwrap();
    if (!root.isArray()) return;

    m_binds.clear();
    for (auto const& item : root.asArray().unwrap()) {
        if (!item.isObject()) continue;
        std::string id = item["id"].asString().unwrapOr("");
        std::string name = item["name"].asString().unwrapOr(id);
        int keyInt = static_cast<int>(item["key"].asInt().unwrapOr(0));
        if (!id.empty() && keyInt != 0) {
            m_binds[id] = BoundHack{id, name, static_cast<cocos2d::enumKeyCodes>(keyInt)};
        }
    }
}

void KeybindManager::save() {
    std::vector<matjson::Value> arr;
    for (auto const& [id, bind] : m_binds) {
        if (bind.key == cocos2d::KEY_None) continue;
        matjson::Value obj = matjson::Value::object();
        obj["id"] = bind.hackId;
        obj["name"] = bind.displayName;
        obj["key"] = static_cast<int>(bind.key);
        arr.push_back(obj);
    }
    matjson::Value root = arr;
    auto path = Mod::get()->getSaveDir() / "axis_keybinds.json";
    std::ofstream ofs(path);
    if (ofs.is_open()) {
        ofs << root.dump(2);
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

    for (auto const& [id, bind] : m_binds) {
        if (bind.key == key) {
            auto actIt = m_actions.find(id);
            if (actIt != m_actions.end() && actIt->second) {
                actIt->second();
            } else {
                // Toggle boolean config key directly
                bool cur = Config::get().getBool(id, false);
                Config::get().setBool(id, !cur);
                Config::get().save();
            }
        }
    }
}

bool KeybindManager::handleHackClick(const std::string& hackId, const std::string& displayName) {
    if (m_bindMode == BindMode::SetHack) {
        if (m_pendingKey != cocos2d::KEY_None) {
            setKeybind(hackId, displayName, m_pendingKey);
        }
        m_bindMode = BindMode::None;
        return true;
    }
    if (m_bindMode == BindMode::RemoveHack) {
        removeKeybind(hackId);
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

std::string KeybindManager::keyToString(cocos2d::enumKeyCodes key) {
    if (key == cocos2d::KEY_None || static_cast<int>(key) <= 0) return "N/A";
    auto* dispatcher = cocos2d::CCDirector::sharedDirector()->getKeyboardDispatcher();
    if (dispatcher) {
        if (const char* name = dispatcher->keyToString(key)) {
            return name;
        }
    }
    if (key >= cocos2d::KEY_A && key <= cocos2d::KEY_Z) {
        return std::string(1, static_cast<char>('A' + (key - cocos2d::KEY_A)));
    }
    if (key >= cocos2d::KEY_Zero && key <= cocos2d::KEY_Nine) {
        return std::string(1, static_cast<char>('0' + (key - cocos2d::KEY_Zero)));
    }
    return fmt::format("Key {}", static_cast<int>(key));
}

} // namespace axis::core
