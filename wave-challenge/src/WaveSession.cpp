#include "WaveSession.hpp"

#include <algorithm>
#include <random>

using namespace geode::prelude;

namespace wave {

namespace {

// Niveau généré en cours : niveau « éditeur » temporaire, jamais enregistré.
Ref<GJGameLevel> s_current;
int s_currentMode = 0;
bool s_currentCompleted = false;
bool s_autoStart = false;

uint32_t randomSeed() {
    static std::random_device rd;
    return rd() % 999999999u + 1u;
}

uint32_t parseSeed(std::string const& text) {
    if (text.empty()) return 0;
    uint64_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return 0;
        value = value * 10 + static_cast<uint64_t>(c - '0');
        if (value > 999999999ull) return 999999999u;
    }
    return static_cast<uint32_t>(value);
}

} // namespace

int savedInt(char const* key, int def, int min, int max) {
    auto value = Mod::get()->getSavedValue<int64_t>(key, static_cast<int64_t>(def));
    return static_cast<int>(std::clamp<int64_t>(value, min, max));
}

void setSavedInt(char const* key, int value) {
    Mod::get()->setSavedValue<int64_t>(key, static_cast<int64_t>(value));
}

int selectedMode() { return savedInt("mode", 0, 0, WAVE_MODE_COUNT - 1); }
int selectedDifficulty() { return savedInt("difficulty", 1, 0, DIFFICULTY_COUNT - 1); }
int selectedLengthIndex() { return savedInt("length-index", 1, 0, LENGTH_COUNT - 1); }
int selectedSpeed() { return savedInt("speed", 1, 0, SPEED_COUNT - 1); }
bool selectedMini() { return savedInt("mini", 0, 0, 1) != 0; }
bool selectedSpeedChanges() { return savedInt("speed-changes", 0, 0, 1) != 0; }
std::string selectedSeedText() {
    return Mod::get()->getSavedValue<std::string>("seed", std::string());
}

std::string displayText(std::string const& in) {
    // Remplace les lettres accentuées françaises courantes (UTF-8, 2 octets).
    static constexpr struct { char const* from; char to; } MAP[] = {
        {"é", 'e'}, {"è", 'e'}, {"ê", 'e'}, {"ë", 'e'}, {"à", 'a'}, {"â", 'a'},
        {"î", 'i'}, {"ï", 'i'}, {"ô", 'o'}, {"ù", 'u'}, {"û", 'u'}, {"ü", 'u'},
        {"ç", 'c'}, {"É", 'E'}, {"È", 'E'}, {"Ê", 'E'}, {"À", 'A'}, {"Ç", 'C'},
        {"Î", 'I'}, {"Ô", 'O'},
    };
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();) {
        bool replaced = false;
        for (auto const& m : MAP) {
            size_t len = std::char_traits<char>::length(m.from);
            if (in.compare(i, len, m.from) == 0) {
                out += m.to;
                i += len;
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            unsigned char c = static_cast<unsigned char>(in[i]);
            if (c < 0x80) out += in[i];
            else if (in.compare(i, 3, "\xE2\x80\x99") == 0) { out += '\''; i += 2; } // apostrophe typographique
            ++i; // autres octets non ASCII : ignorés
        }
    }
    return out;
}

void playNewChallenge(bool useTypedSeed) {
    uint32_t seed = useTypedSeed ? parseSeed(selectedSeedText()) : 0;
    if (seed == 0) seed = randomSeed();

    WaveConfig cfg;
    cfg.mode = static_cast<WaveMode>(selectedMode());
    cfg.difficulty = selectedDifficulty();
    cfg.length = LENGTH_VALUES[selectedLengthIndex()];
    cfg.height = static_cast<int>(Mod::get()->getSettingValue<int64_t>("height"));
    cfg.mini = selectedMini();
    cfg.speed = selectedSpeed();
    cfg.speedChanges = selectedSpeedChanges();
    cfg.seed = seed;
    cfg.yOffset = static_cast<int>(Mod::get()->getSettingValue<int64_t>("y-offset"));

    auto result = generateWaveLevel(cfg);
    log::info("Wave challenge : mode {}, seed {}, {} objets", static_cast<int>(cfg.mode), seed, result.objectCount);

    auto level = GJGameLevel::create();
    level->m_levelName = fmt::format("Wave #{} {}", seed, displayText(waveModeName(cfg.mode)));
    level->m_creatorName = "Random Wave Challenges";
    // Format des niveaux sauvegardés par GD : gzip + base64.
    level->m_levelString = ZipUtils::compressString(result.levelString, false, 0, 0);
    level->m_levelType = GJLevelType::Editor;
    level->m_audioTrack = result.songID;
    level->m_isEditable = true;
    level->m_levelVersion = 1;

    s_current = level;
    s_currentMode = static_cast<int>(cfg.mode);
    s_currentCompleted = false;

    CCDirector::get()->replaceScene(CCTransitionFade::create(0.5f, PlayLayer::scene(level, false)));

    if (result.usedFallback) {
        Notification::create("Generation simplifiee : mode Classique utilise", NotificationIcon::Info)->show();
    }
}

void requestAutoStart() { s_autoStart = true; }

bool consumeAutoStart() {
    bool value = s_autoStart;
    s_autoStart = false;
    return value;
}

bool isGenerated(GJGameLevel* level) {
    return level && s_current && level == s_current.data();
}

void saveCurrentToMyLevels() {
    if (!s_current) return;
    auto saved = GameLevelManager::sharedState()->createNewLevel();
    saved->m_levelName = s_current->m_levelName;
    saved->m_levelString = s_current->m_levelString;
    saved->m_audioTrack = s_current->m_audioTrack;
    Notification::create(
        fmt::format("{} ajoute a tes niveaux crees", std::string(s_current->m_levelName)),
        NotificationIcon::Success
    )->show();
}

int completedCount(int mode) {
    return savedInt(fmt::format("completed-{}", mode).c_str(), 0, 0, 1 << 30);
}

void onGeneratedLevelCompleted() {
    if (s_currentCompleted) return; // une seule fois par niveau généré
    s_currentCompleted = true;
    auto key = fmt::format("completed-{}", s_currentMode);
    setSavedInt(key.c_str(), completedCount(s_currentMode) + 1);
}

} // namespace wave
