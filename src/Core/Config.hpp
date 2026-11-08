#pragma once

#include <Geode/Geode.hpp>
#include <array>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace axis::core {

enum class Ruleset : int {
    Axis = 0,
    DemonList = 1,
    Leaderboards = 2,
    None = 3
};

class Config {
public:
    static Config& get();

    void init();
    void load();
    void save();

    bool getBool(const std::string& key, bool defaultVal = false) const;
    void setBool(const std::string& key, bool val);
    bool& refBool(const std::string& key, bool defaultVal = false);

    int getInt(const std::string& key, int defaultVal = 0) const;
    void setInt(const std::string& key, int val);
    int& refInt(const std::string& key, int defaultVal = 0);

    float getFloat(const std::string& key, float defaultVal = 0.0f) const;
    void setFloat(const std::string& key, float val);
    float& refFloat(const std::string& key, float defaultVal = 0.0f);

    std::string getString(const std::string& key, const std::string& defaultVal = "") const;
    void setString(const std::string& key, const std::string& val);
    std::string& refString(const std::string& key, const std::string& defaultVal = "");

    std::array<float, 4> getColor(const std::string& key, std::array<float, 4> defaultVal = {1.f, 1.f, 1.f, 1.f}) const;
    void setColor(const std::string& key, std::array<float, 4> val);
    std::array<float, 4>& refColor(const std::string& key, std::array<float, 4> defaultVal = {1.f, 1.f, 1.f, 1.f});

    // Cheat Safety & Rulesets
    void registerCheatKey(const std::string& key, const std::string& displayName);
    bool isFlaggedCheatActive() const;
    bool isCheating() const { return isFlaggedCheatActive(); }
    bool isSafeModeActive() const;
    void markAttemptCheated();
    void resetAttemptCheated();
    bool hasAttemptCheated() const { return m_trippedAttempt; }
    void disableAllFlaggedCheats();
    std::vector<std::string> getActiveCheatNames() const;

private:
    Config() = default;
    void applyDefaults();

    mutable std::unordered_map<std::string, bool> m_bools;
    mutable std::unordered_map<std::string, int> m_ints;
    mutable std::unordered_map<std::string, float> m_floats;
    mutable std::unordered_map<std::string, std::string> m_strings;
    mutable std::unordered_map<std::string, std::array<float, 4>> m_colors;
    std::unordered_map<std::string, std::string> m_cheatKeys;
    bool m_trippedAttempt = false;
    bool m_initialized = false;
};

} // namespace axis::core
