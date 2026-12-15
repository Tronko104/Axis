#pragma once

#include <Geode/Geode.hpp>
#include <array>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace axis::core {

struct TransparentStringHash {
    using is_transparent = void;
    size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
    }
    size_t operator()(const std::string& s) const noexcept {
        return std::hash<std::string_view>{}(s);
    }
    size_t operator()(const char* s) const noexcept {
        return std::hash<std::string_view>{}(s);
    }
};

enum class Ruleset : int {
    Axis = 0,
    DemonList = 1,
    Leaderboards = 2,
    None = 3
};

// Zero-allocation hot-path cache refreshed whenever config mutates.
// Eliminates string hashing in per-object / per-frame hooks (getObjectRect, drawPolygon, particles, etc.).
struct FastConfig {
    // Speedhack & Display
    bool speedhackEnabled = false;
    bool speedhackAudio = true;
    bool speedhackClassic = false;
    bool speedhackGameplayOnly = true;
    float speedhackSpeed = 0.4f;
    bool lockDelta = false;
    bool realTime = false;
    bool unlockFps = true;
    int targetFps = 120;
    bool physicsTpsEnabled = false;
    int physicsTps = 240;
    bool vsync = false;

    // Level hot-path
    bool noclip = false;
    bool noclipP1 = true;
    bool noclipP2 = true;
    bool noclipCompleteOn0Deaths = true;
    bool noclipTint = true;
    std::array<float, 4> noclipTintColor = {1.0f, 0.0f, 0.0f, 1.0f};
    bool hitboxMultiplier = false;
    bool hitboxMultHazards = true;
    float hitboxMultHazardsVal = 0.5f;
    bool hitboxMultSaws = true;
    float hitboxMultSawsVal = 0.5f;
    bool hitboxMultSolids = false;
    float hitboxMultSolidsVal = 1.0f;
    bool showHitboxes = false;
    bool showHitboxesOnDeath = false;
    bool showHitboxesOnDeathNoclip = true;
    bool showHitboxesOnDeathTrail = false;
    bool showHitboxesTrail = false;
    bool showHitboxesTrailAlwaysEditor = true;
    bool showHitboxesTrailRequireHB = true;
    bool showHitboxesTrailUncappedEditor = false;
    bool showHitboxesTrailHighlightHalf = false;
    float showHitboxesTrailOpacity = 75.0f;
    int showHitboxesTrailMaxDraw = 240;
    bool showHitboxesFill = false;
    float showHitboxesOpacity = 100.0f;
    float showHitboxesStroke = 1.5f;
    bool showHitboxesPlayer = true;
    bool showHitboxesPlayerRot = true;
    bool showHitboxesPlayerCol = true;
    bool showHitboxesAxisAligned = false;
    bool showHitboxesHideUsed = false;
    bool showHitboxesActiveOnly = false;
    bool showHitboxesSelectedOnly = false;
    bool showHitboxesSolids = true;
    bool showHitboxesHazards = true;
    bool showHitboxesPassable = true;
    bool showHitboxesSpecials = true;
    std::array<float, 4> showHitboxesSolidsColor = {0.0f, 0.25f, 1.0f, 1.0f};
    std::array<float, 4> showHitboxesHazardsColor = {1.0f, 0.0f, 0.0f, 1.0f};
    std::array<float, 4> showHitboxesPassableColor = {0.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 4> showHitboxesSpecialsColor = {0.0f, 1.0f, 0.0f, 1.0f};
    bool showLayout = false;
    bool showTrajectory = false;
    int showTrajectoryIterations = 240;
    float showTrajectoryThickness = 1.5f;
    bool showTrajectoryP1 = true;
    bool showTrajectoryP2 = true;
    bool showTrajectoryHitbox = true;
    std::array<float, 4> showTrajectoryHoldColor = {0.0f, 1.0f, 0.25f, 1.0f};
    std::array<float, 4> showTrajectoryReleaseColor = {1.0f, 0.2f, 0.2f, 1.0f};
    bool showTriggers = false;
    bool jumpHack = false;
    bool frameStepper = false;
    bool autoClicker = false;
    bool stopTriggersOnDeath = false;
    bool allModesPlatformer = false;
    bool forcePlatformer = false;
    bool forceIce = false;
    bool forceIceDisable = false;
    bool collectCoinsPractice = false;
    int replayState = 0;
    bool replayBlockInputs = true;

    // Input Buffer (declared input assist)
    bool inputBuffer = false;
    int inputBufferWindowTier = 2; // 0=2, 1=4, 2=8, 3=16 ticks, 4=custom
    int inputBufferWindow = 8;     // custom window in ticks (2..32)
    int inputBufferGround = 1;     // 0=off, 1=landing buffer + early-click prediction
    int inputBufferFlight = 1;     // 0=off, 1=min hold, 2=predictive

    // Cosmetic hot-path
    bool noParticles = false;
    bool noParticlesClassic = false;
    bool noGlow = false;
    bool noShaders = false;
    bool noPulse = false;
    bool noWaveTrail = false;
    bool noWavePulse = false;
    bool wavePulseSize = false;
    float wavePulseMult = 2.1f;
    bool solidWaveTrail = false;
    bool noTrail = false;
    bool trailAlwaysOn = false;
    bool noTrailBehindWave = false;
    bool hidePlayer = false;
    bool noDashFire = false;
    bool noRobotFire = false;
    bool noSwingFire = false;
    bool accuratePercentage = false;
    bool accuratePercentageBetter = true;
    int accuratePercentageDecimals = 2;
    bool smoothEditorTrail = false;
};

class Config {
public:
    static Config& get();

    void init();
    void load();
    void save();
    void markDirty();
    void flushSave(bool force = false);
    void syncFastCache();

    const FastConfig& fast() const noexcept { return m_fast; }

    bool getBool(std::string_view key, bool defaultVal = false) const;
    // True only when the key is actually stored as a boolean, so callers can
    // avoid creating phantom bool entries for a key of another type.
    bool hasBool(std::string_view key) const;
    void setBool(const std::string& key, bool val);
    bool& refBool(const std::string& key, bool defaultVal = false);

    int getInt(std::string_view key, int defaultVal = 0) const;
    void setInt(const std::string& key, int val);
    int& refInt(const std::string& key, int defaultVal = 0);

    float getFloat(std::string_view key, float defaultVal = 0.0f) const;
    void setFloat(const std::string& key, float val);
    float& refFloat(const std::string& key, float defaultVal = 0.0f);

    std::string getString(std::string_view key, const std::string& defaultVal = "") const;
    void setString(const std::string& key, const std::string& val);
    std::string& refString(const std::string& key, const std::string& defaultVal = "");

    std::array<float, 4> getColor(std::string_view key, std::array<float, 4> defaultVal = {1.f, 1.f, 1.f, 1.f}) const;
    void setColor(const std::string& key, std::array<float, 4> val);
    std::array<float, 4>& refColor(const std::string& key, std::array<float, 4> defaultVal = {1.f, 1.f, 1.f, 1.f});

    // Cheat Safety & Rulesets
    void registerCheatKey(const std::string& key, const std::string& displayName, bool demonListOnly = false);
    // True when the key is registered as a cheat at all, regardless of the current
    // ruleset and of whether the hack is on. The UI uses this for the always-visible
    // red CHEAT tag: a hack that can trip Auto Safe Mode must be recognisable also
    // while it is off.
    bool isRegisteredCheatKey(std::string_view key) const;
    bool isKeyFlaggedByRuleset(std::string_view key) const;
    bool isFlaggedCheatActive() const;
    bool isCheating() const { return isFlaggedCheatActive(); }
    bool isSafeModeActive() const;
    // --- Reset to Default -------------------------------------------------
    // applyDefaults() snapshots every map, so the UI can restore exactly the
    // shipped value of a key (or of every key) without keeping a second list of
    // defaults that could drift from the real defaults.
    bool hasDefault(std::string_view key) const;
    bool resetKeyToDefault(std::string_view key);
    std::size_t resetAllToDefaults();
    void markAttemptCheated();
    void resetAttemptCheated();
    bool hasAttemptCheated() const { return m_trippedAttempt; }
    void disableAllFlaggedCheats();
    std::vector<std::string> getActiveCheatNames() const;
    // Same set as getActiveCheatNames(), paired with the config key so UI lists can
    // toggle each entry off without re-deriving the key from a translated label.
    std::vector<std::pair<std::string, std::string>> getActiveCheatKeys() const;

    // Change journal (newest last, capped): every bool flip made through the UI,
    // so the dashboard can offer Ctrl+Z undo and a "recent changes" timeline.
    struct ChangeRecord {
        std::string key;
        bool before = false;
        bool after = false;
    };
    std::vector<ChangeRecord> const& journal() const { return m_journal; }
    bool undoLastChange();
    // Reverts one journal entry by index (0 = oldest) and drops it.
    bool revertChange(size_t index);
    void clearJournal() { m_journal.clear(); }

    // Every stored boolean key, sorted: used by the command palette to index
    // the whole feature set without a hand-maintained registry.
    std::vector<std::string> boolKeys() const;

    // Favorites (ordered, persisted in "home.favorites" as "key|label;key|label")
    struct FavoriteEntry {
        std::string key;
        std::string label;
    };
    std::vector<FavoriteEntry> const& getFavorites() const;
    bool isFavorite(std::string_view key) const;
    void toggleFavorite(const std::string& key, const std::string& label);

private:
    Config() = default;
    void applyDefaults();

    struct CheatEntry {
        std::string displayName;
        bool demonListOnly = false;
    };

    template <typename V>
    using StringMap = std::unordered_map<std::string, V, TransparentStringHash, std::equal_to<>>;

    mutable StringMap<bool> m_bools;
    mutable StringMap<int> m_ints;
    mutable StringMap<float> m_floats;
    mutable StringMap<std::string> m_strings;
    mutable StringMap<std::array<float, 4>> m_colors;
    StringMap<bool> m_defaultBools;
    StringMap<int> m_defaultInts;
    StringMap<float> m_defaultFloats;
    StringMap<std::string> m_defaultStrings;
    StringMap<std::array<float, 4>> m_defaultColors;
    StringMap<CheatEntry> m_cheatKeys;
    FastConfig m_fast;
    bool m_trippedAttempt = false;
    bool m_initialized = false;
    bool m_dirty = false;
    bool m_journaling = false;
    bool m_undoing = false;
    std::vector<ChangeRecord> m_journal;
    double m_lastDirtyTime = 0.0;

    mutable std::string m_favCacheSrc = "\x01";
    mutable std::vector<FavoriteEntry> m_favCache;
};

} // namespace axis::core
