#pragma once

#include <Geode/Geode.hpp>

#include <string>
#include <vector>

#include "AudioDecoder.hpp"
#include "DeathMap.hpp"
#include "Generator.hpp"

// État partagé entre le menu (WaveMenuLayer) et les hooks (main.cpp) :
// options persistées, proposition affichée dans le menu, contexte de la
// partie en cours (normale, défi du jour, survie, catalogue).
namespace wave {

// Options de longueur proposées dans le menu (en colonnes de 1 bloc).
constexpr int LENGTH_COUNT = 4;
constexpr int LENGTH_VALUES[LENGTH_COUNT] = {100, 200, 400, 800};
constexpr char const* LENGTH_NAMES[LENGTH_COUNT] = {"Court", "Moyen", "Long", "Marathon"};

constexpr int SPEED_COUNT = 5;
constexpr char const* SPEED_NAMES[SPEED_COUNT] = {"0.5x", "1x", "2x", "3x", "4x"};

constexpr int DIFFICULTY_COUNT = 4;

// Taille du gap (hauteur du couloir, en blocs) choisie dans le menu.
constexpr int GAP_MIN = 2;
constexpr int GAP_MAX = 8;
constexpr int GAP_DEFAULT = 5;
// Palier « équivalent » d'un gap (statistiques, succès, code de partage) :
// 2 = Extrême, 3 = Difficile, 4-5 = Normal, 6-8 = Facile.
int difficultyForGap(int gap);

// Chansons officielles (m_audioTrack 0..20), mêmes noms que Songs.cpp.
constexpr int SONG_COUNT = 21;
constexpr char const* SONG_NAMES[SONG_COUNT] = {
    "Stereo Madness", "Back On Track", "Polargeist", "Dry Out", "Base After Base",
    "Can't Let Go", "Jumper", "Time Machine", "Cycles", "xStep", "Clutterfunk",
    "Theory of Everything", "Electroman Adventures", "Clubstep", "Electrodynamix",
    "Hexagon Force", "Blast Processing", "Theory of Everything 2", "Geometrical Dominator",
    "Deadlocked", "Fingerdash",
};

constexpr int SURVIVAL_LIVES = 5;

// Modes tirés par la survie et le défi du jour : tous sauf Rythme (qui exige
// une analyse audio préalable, impossible à garantir au lancement).
constexpr int ROTATION_MODE_COUNT = 5;
static_assert(static_cast<int>(WaveMode::Rhythm) == ROTATION_MODE_COUNT, "Rythme doit etre le dernier mode");

// Calage audio du mode Rythme (ms).
constexpr int RHYTHM_OFFSET_MIN = -300;
constexpr int RHYTHM_OFFSET_MAX = 300;
constexpr int RHYTHM_OFFSET_STEP = 10;

enum class SessionKind { None, Normal, Daily, Survival, Catalogue };

// ---- Options persistées (Mod::getSavedValue), bornées.
int savedInt(std::string const& key, int def, int min, int max);
void setSavedInt(std::string const& key, int value);

int selectedMode();        // 0..WAVE_MODE_COUNT-1
int selectedGap();         // GAP_MIN..GAP_MAX (défaut GAP_DEFAULT)
int selectedDifficulty();  // palier équivalent au gap choisi (difficultyForGap)
int selectedTheme();       // 0..WAVE_THEME_COUNT-1
bool reduceFlashes();      // accessibilité : pas de flash (niveau et interface)
int selectedLengthIndex(); // 0..LENGTH_COUNT-1
int selectedSpeed();       // 0..4
bool selectedMini();
bool selectedSpeedChanges();
bool selectedSizeChanges(); // portails de taille normale <-> mini
bool selectedMusicSync();
int selectedSong();        // -1 = aléatoire, sinon 0..20
std::string selectedSeedText(); // vide = aléatoire
void setSelectedSeedText(std::string const& text);
int selectedRhythmOffset(); // RHYTHM_OFFSET_MIN..MAX ms

// ---- Musique custom (Newgrounds / bibliothèque de GD), tous modes du menu.
int selectedCustomSong();              // 0 = aucune
void setSelectedCustomSong(int id);
bool customSongDownloaded(int id);
// Musique custom effectivement utilisée : choisie ET téléchargée, sinon 0.
int activeCustomSong();
std::string customSongName(int id);    // nom connu par GD, sinon "Musique <id>"

// Musiques custom déjà téléchargées sur l'appareil (MusicDownloadManager).
struct InstalledSong {
    int id = 0;
    std::string name;   // déjà passé par displayText
    std::string artist; // idem, peut être vide
};
std::vector<InstalledSong> installedCustomSongs(); // triées par nom

// Les polices de GD n'ont pas toutes les lettres accentuées : on les retire
// pour l'affichage dans des CCLabelBMFont.
std::string displayText(std::string const& utf8);
std::string formatDuration(int seconds); // "1:05"

// ---- Proposition du menu : seed + options + niveau généré (affiché dans l'aperçu).
struct Proposal {
    WaveConfig config;
    WaveLevel level;
    bool valid = false;
    bool adaptive = false; // toujours false depuis le sélecteur de gap (cote désactivée)
};
Proposal const& proposal();
// Régénère avec les options du menu. Seed : celle saisie si valide, sinon
// la seed aléatoire courante (gardée tant qu'on ne relance pas le dé).
void refreshProposal();
// Nouveau tirage de seed aléatoire, puis régénération.
void rerollProposal();
uint32_t parseSeed(std::string const& text); // 0 = invalide / vide
// Mode Rythme : chanson à analyser pour la proposition, et analyse manquante ?
SongRef proposalSong();
bool proposalNeedsAnalysis();

// ---- Codes de partage (ShareCode.hpp).
std::string shareCode(WaveConfig const& cfg);
std::string proposalShareCode();
std::string currentShareCode();   // niveau en cours ("" pour le catalogue)
// Applique un code (texte du presse-papier ou saisi) : la proposition devient
// exactement ce niveau (longueur, hauteur, skill compris) jusqu'au prochain
// changement d'option. Renvoie false si aucun code valide.
bool applyShareCode(std::string const& text);
bool hasCodeOverride();
void clearCodeOverride();
void copyShareCode(std::string const& code);

// ---- Difficulté adaptative (Rating.hpp).
int currentRating();              // 0..300
std::string ratingLabel(int rating); // "Cote : 142 - entre Normal et Difficile"

// ---- Carte des morts (clé = code de partage).
LevelDeaths const* deathsFor(std::string const& code);

// ---- Lancements. Chacun ignore l'appel si un lancement est déjà en cours.
// Ces deux-là renvoient false sans rien lancer si la proposition est en mode
// Rythme et que l'analyse de sa musique n'est pas encore chargée : le menu
// lance alors le chargement (RhythmLoader) puis rappelle playProposal.
bool playProposal();             // partie normale, exactement la proposition
bool playNextNormal();           // « Nouveau » / « Suivant » : nouvelle seed, mêmes options
void startDaily();
void startSurvival();
void playSurvivalStage();        // étape courante de la survie
void playCatalogue();
void clearLaunchGuard();         // appelé quand un menu s'affiche

// ---- Contexte de la partie en cours.
SessionKind currentKind();
bool isGenerated(GJGameLevel* level);
uint32_t currentSeed();
// Copie le niveau en cours dans « mes niveaux » (une seule copie par partie).
GJGameLevel* saveCurrentToMyLevels();
void copySeedToClipboard(uint32_t seed);
// « Ouvrir dans l'éditeur » : sauvegarde, puis au prochain EditLevelLayer::
// scene(niveau temporaire), le hook ouvre la page de la copie sauvegardée.
bool requestOpenInEditor();
GJGameLevel* consumeEditorLevel(); // nullptr si rien de demandé
int currentSectionCount();       // sections du niveau en cours (WaveLevel::sectionColumns)

// Retour au menu du mod demandé par « Nouveau » / « Suivant » / étape suivante.
void requestAutoStart();
bool consumeAutoStart();

// ---- Événements de jeu (hooks).
// practice = entraînement OU point de départ (m_isTestMode) : ne compte ni
// pour les records, ni pour la cote, ni pour les stats (mais va dans la carte
// des morts, marqué). column = x du joueur / 30.
void onAttemptDeath(int percent, bool practice, int column); // une fois par tentative
void onLevelCompleted(bool practice);
void onLeftGeneratedLevel();     // le joueur revient au menu du mod
void onPlayStarted();            // temps de jeu : début (PlayLayer prêt)
void onPlayStopped();            // temps de jeu : fin (idempotent)

// ---- Survie.
bool survivalActive();
int survivalStage();             // étape en cours (1..)
int survivalLives();
bool survivalGameOverPending();  // la partie vient de se terminer (vies à 0)
bool consumeSurvivalGameOver(int& stagesCleared, bool& newRecord);
int survivalBest();

// ---- Défi du jour.
int todayKey();                  // AAAAMMJJ, date locale
WaveConfig dailyConfig(int dateKey);
int dailyBestPercent(int dateKey);
bool dailyCompleted(int dateKey);

// ---- Statistiques.
int completedCount(int mode);

} // namespace wave
