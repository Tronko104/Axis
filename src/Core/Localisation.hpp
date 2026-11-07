#pragma once

#include <string>
#include <unordered_map>

namespace axis::core {

class Localisation {
public:
    static Localisation& get();

    void init();
    bool loadLanguage(const std::string& langCode);
    std::string tr(const std::string& key, const std::string& fallback = "") const;
    std::string tip(const std::string& key) const;

private:
    Localisation() = default;
    std::unordered_map<std::string, std::string> m_strings;
};

} // namespace axis::core
