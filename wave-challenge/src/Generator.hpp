#pragma once

#include <cstdint>
#include <string>

// Générateur de wave challenges, sans dépendance à Geode ni à GD :
// il produit seulement une chaîne de niveau GD (non compressée).
// Cela permet de le tester sous Linux sans le jeu.

enum class WaveMode {
    Classic = 0,    // couloir parallèle, segments de longueur variée
    Spam = 1,       // changements de direction très rapprochés, couloir serré
    Unorthodox = 2, // glissades sol/plafond, couloir à largeur variable, changements de taille
    Mixed = 3,      // enchaîne des sections des trois modes précédents
};
constexpr int WAVE_MODE_COUNT = 4;

struct WaveConfig {
    WaveMode mode = WaveMode::Classic;
    int difficulty = 1;        // 0 = Facile, 1 = Normal, 2 = Difficile, 3 = Extrême
    int length = 200;          // longueur de la partie aléatoire, en colonnes de 1 bloc
    int height = 10;           // hauteur max du plafond au-dessus du sol, en blocs
    bool mini = false;         // mini wave au départ (pente 2:1 au lieu de 1:1)
    int speed = 1;             // 0 = 0.5x, 1 = 1x, 2 = 2x, 3 = 3x, 4 = 4x
    bool speedChanges = false; // portails de vitesse aléatoires
    uint32_t seed = 1;
    int yOffset = 0;           // décalage vertical global (unités GD, 30 = 1 bloc)
};

struct WaveLevel {
    std::string levelString; // chaîne de niveau brute : "header;obj;obj;..."
    int objectCount = 0;
    int songID = 0;          // piste officielle (m_audioTrack), 0..20
    bool usedFallback = false; // true si la génération a dû se rabattre sur le mode Classique
};

// Noms affichables (UTF-8, français).
char const* waveModeName(WaveMode mode);
char const* waveModeDescription(WaveMode mode); // une ou deux phrases courtes
char const* waveDifficultyName(int difficulty);

WaveLevel generateWaveLevel(WaveConfig const& config);
