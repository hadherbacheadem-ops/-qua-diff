#include "WaveSession.hpp"

#include <Geode/binding/MusicDownloadManager.hpp>
#include <Geode/binding/SongInfoObject.hpp>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <random>

#include "Rating.hpp"
#include "ShareCode.hpp"
#include "Stats.hpp"
#include "Strings.hpp"

using namespace geode::prelude;

namespace wave {

namespace {

// Niveau généré en cours : niveau « éditeur » temporaire, jamais enregistré.
Ref<GJGameLevel> s_current;
SessionKind s_kind = SessionKind::None;
uint32_t s_currentSeed = 0;
int s_currentMode = 0;
bool s_currentCompleted = false;
int s_currentDailyKey = 0;

bool s_autoStart = false;
bool s_launching = false;

// Niveau en cours : config (sans pointeur d'analyse), code de partage, sections.
WaveConfig s_currentConfig;
std::string s_currentCode;
int s_currentSections = 0;
bool s_currentAdaptive = false;  // la cote est en jeu sur ce niveau
bool s_ratingResolved = false;   // gain ou perte déjà appliqué
int s_levelDeaths = 0;           // morts hors entraînement sur ce niveau
Ref<GJGameLevel> s_savedCopy;    // copie dans « mes niveaux » de ce niveau
Ref<GJGameLevel> s_editorLevel;  // à ouvrir dans l'éditeur au retour

// Temps de jeu.
bool s_playing = false;
std::chrono::steady_clock::time_point s_playStart;

// Carte des morts (fichier deaths.txt du dossier de sauvegarde).
DeathStore s_deathStore;
bool s_deathsLoaded = false;
bool s_deathsDirty = false;

Proposal s_proposal;
uint32_t s_randomSeed = 0; // seed aléatoire de la proposition (si aucune seed saisie)
bool s_override = false;   // proposition imposée par un code de partage
WaveConfig s_overrideConfig;

// Survie.
bool s_survivalActive = false;
int s_survivalStage = 1;
int s_survivalLives = SURVIVAL_LIVES;
uint32_t s_survivalRunSeed = 0;
bool s_survivalGameOver = false;
int s_survivalLastCleared = 0;
bool s_survivalNewRecord = false;

uint32_t randomSeed() {
    static std::random_device rd;
    return rd() % 999999999u + 1u;
}

uint32_t mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

WaveConfig baseConfig() {
    WaveConfig cfg;
    cfg.height = static_cast<int>(Mod::get()->getSettingValue<int64_t>("height"));
    cfg.yOffset = static_cast<int>(Mod::get()->getSettingValue<int64_t>("y-offset"));
    cfg.theme = selectedTheme();
    cfg.reduceFlashes = reduceFlashes();
    cfg.startPositions = true;
    return cfg;
}

// Mode Rythme : la chanson doit être fixée (la seed choisit la chanson
// officielle quand « hasard » est sélectionné) et son analyse chargée.
void resolveRhythm(WaveConfig& cfg) {
    cfg.rhythm = nullptr;
    if (cfg.mode != WaveMode::Rhythm) return;
    if (cfg.customSongID <= 0 && cfg.songID < 0) cfg.songID = static_cast<int>(mix(cfg.seed) % SONG_COUNT);
    SongRef const song = cfg.customSongID > 0 ? SongRef{true, cfg.customSongID} : SongRef{false, cfg.songID};
    if (!loadedAnalysis(song)) loadAnalysisFromDisk(song);
    cfg.rhythm = loadedAnalysis(song);
}

asp::fs::Path deathFile() { return Mod::get()->getSaveDir() / "deaths.txt"; }

void loadDeaths() {
    if (s_deathsLoaded) return;
    s_deathsLoaded = true;
    auto res = file::readString(deathFile());
    if (!res.isOk()) return;
    if (!s_deathStore.parse(std::move(res).unwrap())) log::warn("deaths.txt : format inconnu, ignore");
}

void saveDeaths() {
    if (!s_deathsDirty) return;
    s_deathsDirty = false;
    auto written = file::writeString(deathFile(), s_deathStore.serialize());
    if (written.isErr()) log::warn("deaths.txt non ecrit");
}

void setRating(int value) {
    int const r = rating::clampRating(value);
    setSavedInt("rating", r);
    stats::onRatingChanged(r);
}

WaveConfig menuConfig(uint32_t seed) {
    WaveConfig cfg = baseConfig();
    cfg.mode = static_cast<WaveMode>(selectedMode());
    // Le gap choisi impose la hauteur du couloir et la densité des virages ;
    // difficulty ne sert plus qu'aux stats (le générateur l'ignore si gap > 0).
    // La cote adaptative ne le remplace jamais (skill reste à -1).
    cfg.gap = selectedGap();
    cfg.difficulty = difficultyForGap(cfg.gap);
    cfg.skill = -1;
    cfg.length = LENGTH_VALUES[selectedLengthIndex()];
    cfg.mini = selectedMini();
    cfg.speed = selectedSpeed();
    cfg.speedChanges = selectedSpeedChanges();
    cfg.sizeChanges = selectedSizeChanges();
    cfg.musicSync = selectedMusicSync();
    cfg.songID = selectedSong();
    cfg.seed = seed;
    // Musique custom (si téléchargée) : prioritaire sur la chanson officielle.
    cfg.customSongID = activeCustomSong();
    cfg.rhythmOffsetMs = selectedRhythmOffset();
    resolveRhythm(cfg);
    return cfg;
}

std::string modeLabel(WaveMode mode) {
    return modeName(static_cast<int>(mode));
}

// Crée le niveau temporaire et lance le PlayLayer.
void launch(WaveConfig const& cfg, WaveLevel const& result, SessionKind kind, std::string const& name,
            bool adaptive = false) {
    if (s_launching) return;
    s_launching = true;

    log::info("Wave challenge : contexte {}, mode {}, seed {}, {} objets",
              static_cast<int>(kind), static_cast<int>(cfg.mode), cfg.seed, result.objectCount);

    auto level = GJGameLevel::create();
    level->m_levelName = name;
    level->m_creatorName = "Random Wave Challenges";
    // Format des niveaux sauvegardés par GD : gzip + base64.
    level->m_levelString = ZipUtils::compressString(result.levelString, false, 0, 0);
    level->m_levelType = GJLevelType::Editor;
    int const custom = result.customSongID > 0 ? result.customSongID : cfg.customSongID;
    if (custom > 0) {
        // Musique Newgrounds / bibliothèque : GD la lit via m_songID (fichier
        // téléchargé, MusicDownloadManager::pathForSong) quand il est non nul.
        level->m_songID = custom;
        level->m_audioTrack = 0;
        level->m_songIDs = std::to_string(custom);
    } else {
        level->m_songID = 0;
        level->m_audioTrack = result.songID;
    }
    level->m_isEditable = true;
    level->m_levelVersion = 1;

    s_current = level;
    s_kind = kind;
    s_currentSeed = cfg.seed;
    s_currentMode = static_cast<int>(cfg.mode);
    s_currentCompleted = false;
    s_currentConfig = cfg;
    s_currentConfig.rhythm = nullptr;
    s_currentConfig.customSongID = custom;
    s_currentCode = kind == SessionKind::Catalogue ? std::string() : shareCode(s_currentConfig);
    s_currentSections = static_cast<int>(result.sectionColumns.size());
    s_currentAdaptive = adaptive && kind == SessionKind::Normal;
    s_ratingResolved = false;
    s_levelDeaths = 0;
    s_savedCopy = nullptr;
    s_editorLevel = nullptr;

    // Comme EditLevelLayer::onPlay (bindings inline/EditLevelLayer.cpp:55) :
    // m_sceneEnum = 3 dit à GD qu'on vient de la page d'un niveau éditeur. En
    // quittant (PlayLayer::onQuit, EndLevelLayer::onMenu), GD revient à la
    // « dernière scène » (GameManager::returnToLastScene) d'après ce champ :
    // sans lui, il valait celui du menu principal et GD y retournait au lieu
    // d'appeler EditLevelLayer::scene (notre hook → menu du mod / étape suivante).
    GameManager::sharedState()->m_sceneEnum = 3;
    CCDirector::get()->replaceScene(CCTransitionFade::create(0.5f, PlayLayer::scene(level, false)));

    if (result.usedFallback) {
        Notification::create(tr("Generation simplifiee : mode plus simple utilise",
                                "Simplified generation: an easier mode was used"),
                             NotificationIcon::Info)->show();
    }
}

WaveConfig survivalConfig(int stage) {
    WaveConfig cfg = baseConfig();
    uint32_t const h = mix(s_survivalRunSeed + static_cast<uint32_t>(stage) * 7919u);
    cfg.seed = h % 999999999u + 1u;
    cfg.length = 80 + std::min(40, (stage - 1) * 4);
    // Le couloir se resserre : gap 6, puis -1 toutes les 2 étapes, jusqu'à 3.
    cfg.gap = std::max(3, 6 - (stage - 1) / 2);
    cfg.difficulty = difficultyForGap(cfg.gap);
    cfg.speed = 1 + std::min(2, (stage - 1) / 4); // 1x, 2x, 3x
    cfg.speedChanges = stage >= 8;
    cfg.sizeChanges = stage >= 6 && (h >> 12) % 2 == 0;
    cfg.musicSync = true;
    cfg.songID = -1;
    cfg.mini = stage >= 6 && (h >> 8) % 3 == 0;
    if (stage <= 2) {
        cfg.mode = WaveMode::Classic;
    } else if (stage <= 4) {
        cfg.mode = (h >> 4) % 2 == 0 ? WaveMode::Classic : WaveMode::Spam;
    } else if (stage <= 7) {
        cfg.mode = static_cast<WaveMode>((h >> 4) % 3); // Classique, Spam, Unorthodox
    } else {
        cfg.mode = static_cast<WaveMode>((h >> 4) % ROTATION_MODE_COUNT); // tout sauf Rythme
    }
    return cfg;
}

void endSurvival(bool gameOver) {
    if (!s_survivalActive) return;
    s_survivalActive = false;
    int const cleared = s_survivalStage - 1;
    int const best = survivalBest();
    s_survivalNewRecord = cleared > best;
    if (s_survivalNewRecord) setSavedInt("survival-best", cleared);
    s_survivalLastCleared = cleared;
    s_survivalGameOver = gameOver;
}

} // namespace

// ---------------------------------------------------------------------------
// Options

int savedInt(std::string const& key, int def, int min, int max) {
    auto value = Mod::get()->getSavedValue<int64_t>(key, static_cast<int64_t>(def));
    return static_cast<int>(std::clamp<int64_t>(value, min, max));
}

void setSavedInt(std::string const& key, int value) {
    Mod::get()->setSavedValue<int64_t>(key, static_cast<int64_t>(value));
}

int difficultyForGap(int gap) {
    if (gap <= 2) return 3;
    if (gap == 3) return 2;
    if (gap <= 5) return 1;
    return 0;
}

int selectedMode() { return savedInt("mode", 0, 0, WAVE_MODE_COUNT - 1); }
int selectedGap() { return savedInt("gap", GAP_DEFAULT, GAP_MIN, GAP_MAX); }
int selectedDifficulty() { return difficultyForGap(selectedGap()); }
int selectedTheme() { return savedInt("theme", 0, 0, WAVE_THEME_COUNT - 1); }
bool reduceFlashes() { return savedInt("reduce-flashes", 0, 0, 1) != 0; }
int selectedLengthIndex() { return savedInt("length-index", 1, 0, LENGTH_COUNT - 1); }
int selectedSpeed() { return savedInt("speed", 1, 0, SPEED_COUNT - 1); }
bool selectedMini() { return savedInt("mini", 0, 0, 1) != 0; }
bool selectedSpeedChanges() { return savedInt("speed-changes", 0, 0, 1) != 0; }
bool selectedSizeChanges() { return savedInt("size-changes", 0, 0, 1) != 0; }
bool selectedMusicSync() { return savedInt("music-sync", 1, 0, 1) != 0; }
int selectedSong() { return savedInt("song", -1, -1, SONG_COUNT - 1); }

std::string selectedSeedText() {
    return Mod::get()->getSavedValue<std::string>("seed", std::string());
}

void setSelectedSeedText(std::string const& text) {
    Mod::get()->setSavedValue<std::string>("seed", text);
}

int selectedRhythmOffset() {
    return savedInt("rhythm-offset", 0, RHYTHM_OFFSET_MIN, RHYTHM_OFFSET_MAX);
}

int selectedCustomSong() { return savedInt("custom-song", 0, 0, 999999999); }

void setSelectedCustomSong(int id) { setSavedInt("custom-song", std::max(0, id)); }

bool customSongDownloaded(int id) {
    if (id <= 0) return false;
    auto mdm = MusicDownloadManager::sharedState();
    return mdm && mdm->isSongDownloaded(id);
}

int activeCustomSong() {
    int const id = selectedCustomSong();
    return customSongDownloaded(id) ? id : 0;
}

std::string customSongName(int id) {
    if (id > 0) {
        if (auto mdm = MusicDownloadManager::sharedState()) {
            if (auto info = mdm->getSongInfoObject(id)) {
                std::string name = info->m_songName;
                if (!name.empty()) return name;
            }
        }
    }
    return fmt::format("{} {}", tr("Musique", "Song"), id);
}

std::vector<InstalledSong> installedCustomSongs() {
    std::vector<InstalledSong> out;
    auto mdm = MusicDownloadManager::sharedState();
    if (!mdm) return out;
    // getDownloadedSongs : SongInfoObject des musiques dont le fichier est
    // présent (infos connues de GD). Tableau autoreleased, lu tout de suite.
    if (auto songs = mdm->getDownloadedSongs()) {
        for (auto obj : CCArrayExt<CCObject*>(songs)) {
            auto info = typeinfo_cast<SongInfoObject*>(obj);
            if (!info || info->m_songID <= 0) continue;
            bool dup = false;
            for (auto const& s : out) dup = dup || s.id == info->m_songID;
            if (dup) continue;
            InstalledSong song;
            song.id = info->m_songID;
            song.name = displayText(info->m_songName);
            song.artist = displayText(info->m_artistName);
            if (song.name.empty()) song.name = fmt::format("{} {}", tr("Musique", "Song"), song.id);
            out.push_back(std::move(song));
            if (out.size() >= 500) break; // borne : liste de l'interface
        }
    }
    // La musique choisie dans le champ ID, si téléchargée mais absente de la liste.
    int const selected = selectedCustomSong();
    if (customSongDownloaded(selected)) {
        bool found = false;
        for (auto const& s : out) found = found || s.id == selected;
        if (!found) out.push_back({selected, displayText(customSongName(selected)), ""});
    }
    auto lower = [](std::string v) {
        for (auto& c : v) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return v;
    };
    std::stable_sort(out.begin(), out.end(), [&](InstalledSong const& a, InstalledSong const& b) {
        return lower(a.name) < lower(b.name);
    });
    return out;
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
        if (replaced) continue;
        unsigned char c = static_cast<unsigned char>(in[i]);
        if (c < 0x80) {
            out += in[i];
            ++i;
        } else if (in.compare(i, 3, "\xE2\x80\x99") == 0) { // apostrophe typographique
            out += '\'';
            i += 3;
        } else if (in.compare(i, 2, "\xC2\xB7") == 0) { // point médian
            out += '-';
            i += 2;
        } else {
            ++i; // autres octets non ASCII : ignorés
        }
    }
    return out;
}

std::string formatDuration(int seconds) {
    seconds = std::max(0, seconds);
    return fmt::format("{}:{:02}", seconds / 60, seconds % 60);
}

// ---------------------------------------------------------------------------
// Proposition

Proposal const& proposal() {
    if (!s_proposal.valid) refreshProposal();
    return s_proposal;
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

void refreshProposal() {
    if (s_override) {
        WaveConfig cfg = s_overrideConfig;
        cfg.reduceFlashes = reduceFlashes();
        cfg.rhythmOffsetMs = selectedRhythmOffset();
        cfg.yOffset = baseConfig().yOffset;
        resolveRhythm(cfg);
        s_proposal.config = cfg;
        s_proposal.adaptive = false;
    } else {
        uint32_t seed = parseSeed(selectedSeedText());
        if (seed == 0) {
            if (s_randomSeed == 0) s_randomSeed = randomSeed();
            seed = s_randomSeed;
        }
        s_proposal.config = menuConfig(seed);
        s_proposal.adaptive = false;
    }
    s_proposal.level = generateWaveLevel(s_proposal.config);
    s_proposal.valid = true;
}

SongRef proposalSong() {
    auto const& cfg = proposal().config;
    if (cfg.customSongID > 0) return SongRef{true, cfg.customSongID};
    return SongRef{false, std::max(0, cfg.songID)};
}

bool proposalNeedsAnalysis() {
    auto const& p = proposal();
    return p.config.mode == WaveMode::Rhythm && p.config.rhythm == nullptr;
}

void rerollProposal() {
    s_override = false;
    s_randomSeed = randomSeed();
    setSelectedSeedText("");
    refreshProposal();
}

// ---------------------------------------------------------------------------
// Lancements

bool playProposal() {
    if (s_launching) return true;
    if (proposalNeedsAnalysis()) {
        // Une analyse a pu arriver depuis la dernière génération.
        refreshProposal();
        if (proposalNeedsAnalysis()) return false;
    }
    if (s_survivalActive) endSurvival(false);
    auto const& p = proposal();
    launch(p.config, p.level, SessionKind::Normal,
           fmt::format("Wave #{} {}", p.config.seed, modeLabel(p.config.mode)), p.adaptive);
    return true;
}

bool playNextNormal() {
    if (s_launching) return true;
    s_override = false;
    s_randomSeed = randomSeed();
    setSelectedSeedText("");
    refreshProposal();
    return playProposal();
}

void startDaily() {
    if (s_launching) return;
    if (s_survivalActive) endSurvival(false);
    int const key = todayKey();
    auto cfg = dailyConfig(key);
    auto level = generateWaveLevel(cfg);
    s_currentDailyKey = key;
    launch(cfg, level, SessionKind::Daily,
           fmt::format("{} {:02}/{:02} {}", tr("Defi du", "Daily"), key % 100, (key / 100) % 100,
                       modeLabel(cfg.mode)));
}

void startSurvival() {
    if (s_launching) return;
    s_survivalActive = true;
    s_survivalStage = 1;
    s_survivalLives = SURVIVAL_LIVES;
    s_survivalRunSeed = randomSeed();
    s_survivalGameOver = false;
    playSurvivalStage();
}

void playSurvivalStage() {
    if (s_launching || !s_survivalActive) return;
    auto cfg = survivalConfig(s_survivalStage);
    auto level = generateWaveLevel(cfg);
    launch(cfg, level, SessionKind::Survival,
           fmt::format("{} {} {}", tr("Survie - etape", "Survival - stage"), s_survivalStage, modeLabel(cfg.mode)));
}

void playCatalogue() {
    if (s_launching) return;
    if (s_survivalActive) endSurvival(false);
    WaveConfig cfg = baseConfig();
    cfg.seed = 0;
    auto level = generateCatalogueLevel(cfg.yOffset);
    launch(cfg, level, SessionKind::Catalogue, "Catalogue (debug)");
}

void clearLaunchGuard() { s_launching = false; }

// ---------------------------------------------------------------------------
// Contexte

SessionKind currentKind() { return s_kind; }

bool isGenerated(GJGameLevel* level) {
    return level && s_current && level == s_current.data();
}

uint32_t currentSeed() { return s_currentSeed; }

GJGameLevel* saveCurrentToMyLevels() {
    if (!s_current) return nullptr;
    if (s_savedCopy) return s_savedCopy.data(); // déjà sauvegardé pendant cette partie
    auto saved = GameLevelManager::sharedState()->createNewLevel();
    if (!saved) return nullptr;
    saved->m_levelName = s_current->m_levelName;
    saved->m_levelString = s_current->m_levelString;
    saved->m_audioTrack = s_current->m_audioTrack;
    saved->m_songID = s_current->m_songID;
    saved->m_songIDs = s_current->m_songIDs;
    s_savedCopy = saved;
    std::string const name = s_current->m_levelName;
    Notification::create(
        english() ? fmt::format("{} added to your created levels", name)
                  : fmt::format("{} ajoute a tes niveaux crees", name),
        NotificationIcon::Success
    )->show();
    return saved;
}

bool requestOpenInEditor() {
    auto saved = saveCurrentToMyLevels();
    if (!saved) return false;
    s_editorLevel = saved;
    return true;
}

GJGameLevel* consumeEditorLevel() {
    GJGameLevel* level = s_editorLevel.data();
    if (level) level->retain(); // garde-le vivant au-delà du reset du Ref
    s_editorLevel = nullptr;
    if (level) level->autorelease();
    return level;
}

int currentSectionCount() { return s_currentSections; }

void copySeedToClipboard(uint32_t seed) {
    if (seed == 0) return;
    auto text = std::to_string(seed);
    if (utils::clipboard::write(text)) {
        Notification::create(fmt::format("{} {}", tr("Seed copiee :", "Seed copied:"), text),
                             NotificationIcon::Success)->show();
    } else {
        Notification::create(tr("Impossible de copier la seed", "Could not copy the seed"),
                             NotificationIcon::Error)->show();
    }
}

// ---------------------------------------------------------------------------
// Codes de partage

std::string shareCode(WaveConfig const& cfg) { return encodeShareCode(cfg); }

std::string proposalShareCode() { return shareCode(proposal().config); }

std::string currentShareCode() { return s_currentCode; }

bool applyShareCode(std::string const& text) {
    WaveConfig cfg = baseConfig();
    if (!decodeShareCode(text, cfg)) return false;

    // Reflète le code dans les options du menu (au plus près) ; la proposition
    // reste exactement celle du code tant qu'aucune option ne change.
    setSavedInt("mode", static_cast<int>(cfg.mode));
    if (cfg.gap >= GAP_MIN && cfg.gap <= GAP_MAX) setSavedInt("gap", cfg.gap);
    setSavedInt("size-changes", cfg.sizeChanges ? 1 : 0);
    for (int i = 0; i < LENGTH_COUNT; ++i) {
        if (LENGTH_VALUES[i] == cfg.length) setSavedInt("length-index", i);
    }
    setSavedInt("speed", cfg.speed);
    setSavedInt("mini", cfg.mini ? 1 : 0);
    setSavedInt("speed-changes", cfg.speedChanges ? 1 : 0);
    setSavedInt("music-sync", cfg.musicSync ? 1 : 0);
    if (cfg.customSongID > 0) {
        setSelectedCustomSong(cfg.customSongID);
    } else {
        setSelectedCustomSong(0);
        setSavedInt("song", std::clamp(cfg.songID, -1, SONG_COUNT - 1));
        cfg.songID = std::clamp(cfg.songID, -1, SONG_COUNT - 1);
    }
    setSavedInt("theme", cfg.theme);
    setSelectedSeedText(std::to_string(cfg.seed));

    s_overrideConfig = cfg;
    s_override = true;
    refreshProposal();
    return true;
}

bool hasCodeOverride() { return s_override; }

void clearCodeOverride() { s_override = false; }

void copyShareCode(std::string const& code) {
    if (code.empty()) return;
    if (utils::clipboard::write(code)) {
        Notification::create(fmt::format("{} {}", tr("Code copie :", "Code copied:"), code),
                             NotificationIcon::Success)->show();
    } else {
        Notification::create(tr("Impossible de copier le code", "Could not copy the code"),
                             NotificationIcon::Error)->show();
    }
}

// ---------------------------------------------------------------------------
// Cote

int currentRating() { return savedInt("rating", rating::START, rating::MIN, rating::MAX); }

std::string ratingLabel(int r) {
    r = rating::clampRating(r);
    int const lo = std::min(3, r / 100);
    int const rem = r - lo * 100;
    std::string where;
    if (r >= 300 || rem <= 10) {
        where = fmt::format("~ {}", difficultyName(lo));
    } else if (rem >= 90) {
        where = fmt::format("~ {}", difficultyName(lo + 1));
    } else {
        where = english() ? fmt::format("between {} and {}", difficultyName(lo), difficultyName(lo + 1))
                          : fmt::format("entre {} et {}", difficultyName(lo), difficultyName(lo + 1));
    }
    return fmt::format("{} {} - {}", tr("Cote :", "Rating:"), r, where);
}

// ---------------------------------------------------------------------------
// Carte des morts

LevelDeaths const* deathsFor(std::string const& code) {
    loadDeaths();
    return s_deathStore.find(code);
}

void requestAutoStart() { s_autoStart = true; }

bool consumeAutoStart() {
    bool value = s_autoStart;
    s_autoStart = false;
    return value;
}

// ---------------------------------------------------------------------------
// Événements

void onAttemptDeath(int percent, bool practice, int column) {
    if (!s_currentCode.empty()) {
        loadDeaths();
        s_deathStore.recordDeath(s_currentCode, column, practice);
        s_deathsDirty = true;
    }
    if (practice) return;
    stats::onDeath();
    ++s_levelDeaths;
    if (s_currentAdaptive && !s_ratingResolved && s_levelDeaths >= rating::FAIL_DEATHS) {
        s_ratingResolved = true;
        setRating(rating::afterLoss(currentRating()));
    }
    if (s_kind == SessionKind::Daily) {
        auto key = fmt::format("daily-{}-best", s_currentDailyKey);
        if (percent > savedInt(key, 0, 0, 100)) setSavedInt(key, std::clamp(percent, 0, 100));
    } else if (s_kind == SessionKind::Survival && s_survivalActive) {
        s_survivalLives = std::max(0, s_survivalLives - 1);
        if (s_survivalLives == 0) endSurvival(true);
    }
}

void onLevelCompleted(bool practice) {
    if (practice || s_currentCompleted) return; // une seule fois par niveau généré
    s_currentCompleted = true;
    if (s_kind == SessionKind::Catalogue) return;

    auto key = fmt::format("completed-{}", s_currentMode);
    setSavedInt(key, completedCount(s_currentMode) + 1);

    if (!s_currentCode.empty()) {
        loadDeaths();
        s_deathStore.recordCompletion(s_currentCode);
        s_deathsDirty = true;
        saveDeaths();
    }

    // Cote avant les stats (succès « Cote 200 »).
    if (s_currentAdaptive && !s_ratingResolved) {
        s_ratingResolved = true;
        setRating(rating::afterWin(currentRating(), s_levelDeaths));
    }

    auto const& cfg = s_currentConfig;
    stats::Completion c;
    c.mode = s_currentMode;
    c.skill = cfg.skill >= 0 ? cfg.skill : cfg.difficulty * 100;
    c.bucket = s_currentAdaptive ? UI_DIFFICULTY_ADAPTIVE : std::min(3, c.skill / 100);
    c.deaths = s_levelDeaths;
    c.length = cfg.length;
    c.speed = cfg.speed;
    c.customSong = cfg.customSongID > 0;
    stats::onCompletion(c);

    if (s_kind == SessionKind::Daily) {
        setSavedInt(fmt::format("daily-{}-best", s_currentDailyKey), 100);
        setSavedInt(fmt::format("daily-{}-done", s_currentDailyKey), 1);
        stats::onDailyCompleted(s_currentDailyKey);
    } else if (s_kind == SessionKind::Survival && s_survivalActive) {
        ++s_survivalStage; // étape franchie : la suivante sera lancée par l'écran de fin
        stats::onSurvivalStageCleared(s_survivalStage - 1);
    }
}

void onLeftGeneratedLevel() {
    onPlayStopped();
    // Quitter une partie de survie sans passer par « étape suivante » = abandon.
    if (s_kind == SessionKind::Survival && s_survivalActive && !s_autoStart) endSurvival(false);
    // Adaptatif : quitter sans finir après au moins une mort = échec.
    if (s_currentAdaptive && !s_currentCompleted && !s_ratingResolved && s_levelDeaths >= 1) {
        s_ratingResolved = true;
        setRating(rating::afterLoss(currentRating()));
    }
    saveDeaths();
    s_kind = SessionKind::None;
}

void onPlayStarted() {
    onPlayStopped();
    s_playing = true;
    s_playStart = std::chrono::steady_clock::now();
}

void onPlayStopped() {
    if (!s_playing) return;
    s_playing = false;
    auto const elapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - s_playStart);
    // Borne de sécurité (jeu laissé ouvert en pause toute une nuit…).
    stats::addPlaySeconds(static_cast<int>(std::min<int64_t>(elapsed.count(), 4 * 3600)));
}

// ---------------------------------------------------------------------------
// Survie

bool survivalActive() { return s_survivalActive; }
int survivalStage() { return s_survivalStage; }
int survivalLives() { return s_survivalLives; }
bool survivalGameOverPending() { return s_survivalGameOver; }

bool consumeSurvivalGameOver(int& stagesCleared, bool& newRecord) {
    if (!s_survivalGameOver) return false;
    s_survivalGameOver = false;
    stagesCleared = s_survivalLastCleared;
    newRecord = s_survivalNewRecord;
    return true;
}

int survivalBest() { return savedInt("survival-best", 0, 0, 1 << 30); }

// ---------------------------------------------------------------------------
// Défi du jour

int todayKey() {
    std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &now) != 0) return 20260101;
#else
    if (!localtime_r(&now, &local)) return 20260101;
#endif
    return (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
}

WaveConfig dailyConfig(int dateKey) {
    WaveConfig cfg = baseConfig();
    uint32_t const h = mix(static_cast<uint32_t>(dateKey) * 2654435761u + 0x9e3779b9u);
    cfg.seed = h % 999999999u + 1u;
    // Jours consécutifs : le mode tourne, la difficulté alterne.
    std::tm t{};
    t.tm_year = dateKey / 10000 - 1900;
    t.tm_mon = (dateKey / 100) % 100 - 1;
    t.tm_mday = dateKey % 100;
    t.tm_hour = 12;
    std::time_t const tt = std::mktime(&t);
    long const day = tt > 0 ? static_cast<long>(tt / 86400) : dateKey;
    // Rythme exclu : il dépend d'une analyse audio locale. Le défi garde la
    // même rotation de 5 modes qu'en v0.3.
    cfg.mode = static_cast<WaveMode>(day % ROTATION_MODE_COUNT);
    // Gap fixe tiré de la seed du jour : 3..6.
    cfg.gap = 3 + static_cast<int>((h >> 12) % 4u);
    cfg.difficulty = difficultyForGap(cfg.gap);
    cfg.length = LENGTH_VALUES[1];
    cfg.speed = 1;
    cfg.speedChanges = cfg.gap <= 4;
    cfg.sizeChanges = (h >> 20) % 3u == 0;
    cfg.musicSync = true;
    cfg.songID = -1;
    cfg.mini = false;
    return cfg;
}

int dailyBestPercent(int dateKey) {
    return savedInt(fmt::format("daily-{}-best", dateKey), 0, 0, 100);
}

bool dailyCompleted(int dateKey) {
    return savedInt(fmt::format("daily-{}-done", dateKey), 0, 0, 1) != 0;
}

// ---------------------------------------------------------------------------
// Statistiques

int completedCount(int mode) {
    return savedInt(fmt::format("completed-{}", mode), 0, 0, 1 << 30);
}

} // namespace wave
