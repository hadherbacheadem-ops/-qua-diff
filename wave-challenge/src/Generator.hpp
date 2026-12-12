#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "RhythmAnalysis.hpp"

// API publique du générateur de wave challenges. Aucune dépendance à Geode ni
// à GD : le générateur produit une chaîne de niveau GD (non compressée) et des
// données d'aperçu. Testable sous Linux sans le jeu.

enum class WaveMode {
    Classic = 0,    // couloir parallèle, motifs réguliers
    Spam = 1,       // changements de direction très rapprochés, couloir serré
    Unorthodox = 2, // glissades, largeur variable, portails de taille et de gravité
    Mixed = 3,      // enchaîne des sections des modes précédents
    Dual = 4,       // deux waves en miroir (portail dual), couloir symétrique
    Rhythm = 5,     // trajectoire calquée sur les attaques de la musique (analyse audio)
};
constexpr int WAVE_MODE_COUNT = 6;

struct WaveConfig {
    WaveMode mode = WaveMode::Classic;
    int difficulty = 1;        // 0 = Facile, 1 = Normal, 2 = Difficile, 3 = Extrême
    int length = 200;          // longueur de la partie aléatoire, en colonnes de 1 bloc
    int height = 10;           // hauteur max du plafond au-dessus du sol, en blocs (relevée si trop petite)
    bool mini = false;         // mini wave au départ (pente 2:1 au lieu de 1:1)
    int speed = 1;             // 0 = 0.5x, 1 = 1x, 2 = 2x, 3 = 3x, 4 = 4x
    bool speedChanges = false; // portails de vitesse aléatoires
    bool sizeChanges = false;  // portails de taille (normale <-> mini) aléatoires, dans tous les modes
    // Taille du gap (hauteur verticale du couloir, en lignes de 1 bloc).
    // 0 = déduite de `difficulty`/`skill` ; 2..8 = imposée. Quand elle est
    // imposée, elle règle aussi la densité des virages (petit gap = virages
    // plus rapprochés autorisés), et `difficulty`/`skill` sont ignorés.
    int gap = 0;
    bool musicSync = true;     // changements de direction calés sur le tempo de la chanson
    int songID = -1;           // piste officielle 0..20 ; -1 = choisie par le générateur
    int customSongID = 0;      // > 0 : musique Newgrounds / bibliothèque (m_songID) ; prioritaire sur songID
    // Mode Rythme : analyse de la musique jouée (obligatoire pour ce mode ;
    // sans elle, le générateur se rabat sur Classique avec usedFallback).
    // Pointeur non possédé, valide pendant l'appel à generateWaveLevel.
    RhythmAnalysis const* rhythm = nullptr;
    int rhythmOffsetMs = 0;    // décalage de calage audio/visuel (+ = les virages arrivent plus tard)
    uint32_t seed = 1;
    int yOffset = 0;           // décalage vertical global (unités GD, 30 = 1 bloc)
    // Difficulté continue (difficulté adaptative) : -1 = utiliser `difficulty`
    // (4 paliers) ; 0..300 = interpolation continue entre les paliers
    // (0 = Facile, 100 = Normal, 200 = Difficile, 300 = Extrême).
    int skill = -1;
    int theme = 0;             // WaveTheme (palette)
    bool reduceFlashes = false; // accessibilité : pas de flash ni de pulsation rapide
    bool startPositions = true; // points de départ (désactivés) au début des sections, pour l'entraînement
};

// Palettes. Les thèmes « daltonien » n'utilisent que des contrastes
// bleu/orange et des différences de luminosité.
enum class WaveTheme {
    Neon = 0,
    Monochrome = 1,
    Sunset = 2,
    Retro = 3,
    Pastel = 4,
    ColorblindSafe = 5,
};
constexpr int WAVE_THEME_COUNT = 6;
char const* waveThemeName(WaveTheme theme); // nom affichable (français)

// Marqueur d'objet de gameplay, pour l'aperçu du menu.
enum class WaveMarker : uint8_t {
    Speed = 0,
    SizeMini = 1,
    SizeNormal = 2,
    GravityFlip = 3,
    GravityNormal = 4,
    DualOn = 5,
    DualOff = 6,
};

struct WavePreview {
    // Valeurs aux frontières de colonnes (taille = colonnes + 1), en lignes de 1 bloc.
    std::vector<int> y;     // trajectoire de la wave du bas
    std::vector<int> floor; // sol du couloir du bas
    std::vector<int> ceil;  // plafond du couloir du bas
    // Mode Dual : le couloir du haut est le miroir du couloir du bas par
    // rapport à l'axe y = mirrorAxis2 / 2 (en lignes), sur les colonnes
    // [dualStart, dualEnd). En dehors, il n'y a qu'un couloir.
    bool dual = false;
    int mirrorAxis2 = 0;
    int dualStart = 0;
    int dualEnd = 0;
    std::vector<std::pair<int, WaveMarker>> markers; // (colonne, type)
    int height = 10;        // hauteur effective utilisée
    // Couleurs de départ du thème (fond et accent néon), pour colorer l'aperçu.
    uint8_t bg[3] = {20, 20, 60};
    uint8_t accent[3] = {0, 255, 255};
};

struct WaveLevel {
    std::string levelString; // chaîne de niveau brute : "header;obj;obj;..."
    int objectCount = 0;
    int songID = 0;          // piste officielle (m_audioTrack), 0..20
    int customSongID = 0;    // > 0 : musique custom à mettre dans m_songID
    std::string songName;    // nom de la chanson officielle
    int bpm = 0;             // tempo utilisé pour la synchro (0 = pas de synchro)
    bool usedFallback = false; // true si la génération a dû se rabattre sur un mode plus simple
    int estimatedSeconds = 0;  // durée approximative du niveau
    // Sections (entraînement) : colonne de début de chaque section, triée.
    // Si config.startPositions, un objet point de départ (désactivé) y est posé.
    std::vector<int> sectionColumns;
    int totalColumns = 0;      // longueur totale du niveau en colonnes (entrée et sortie comprises)
    WavePreview preview;
};

// Noms affichables (UTF-8, français).
char const* waveModeName(WaveMode mode);
char const* waveModeDescription(WaveMode mode); // une ou deux phrases courtes
char const* waveDifficultyName(int difficulty);

WaveLevel generateWaveLevel(WaveConfig const& config);

// Niveau de debug : tous les objets candidats (blocs colorés, pentes, portails,
// décor, triggers pulse/caméra/move…) côte à côte, chacun avec une étiquette,
// pour vérifier en une capture ce qui marche en jeu.
WaveLevel generateCatalogueLevel(int yOffset);
