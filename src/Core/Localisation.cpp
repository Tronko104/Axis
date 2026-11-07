#include "Localisation.hpp"
#include <Geode/Geode.hpp>
#include <fstream>
#include <matjson.hpp>

using namespace geode::prelude;

namespace axis::core {

Localisation& Localisation::get() {
    static Localisation instance;
    return instance;
}

void Localisation::init() {
    loadLanguage("en-GB");
}

bool Localisation::loadLanguage(const std::string& langCode) {
    auto resDir = Mod::get()->getResourcesDir();
    auto path = resDir / (langCode + ".json");
    if (!std::filesystem::exists(path)) {
        path = resDir / "langs" / (langCode + ".json");
    }
    if (!std::filesystem::exists(path)) {
        return false;
    }

    std::ifstream ifs(path);
    if (!ifs.is_open()) return false;

    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    auto parsed = matjson::parse(content);
    if (!parsed.isOk()) return false;

    auto obj = parsed.unwrap();
    if (!obj.isObject()) return false;

    m_strings.clear();
    for (auto& [k, v] : obj) {
        if (v.isString()) {
            m_strings[k] = v.asString().unwrapOr("");
        }
    }
    return true;
}

std::string Localisation::tr(const std::string& key, const std::string& fallback) const {
    auto it = m_strings.find(key);
    if (it != m_strings.end()) return it->second;
    return fallback.empty() ? key : fallback;
}

std::string Localisation::tip(const std::string& key) const {
    auto it = m_strings.find(key + "/TIP");
    if (it != m_strings.end()) return it->second;
    return "";
}

} // namespace axis::core
