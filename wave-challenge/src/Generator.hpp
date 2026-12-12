#pragma once

#include <cstdint>
#include <string>

// Générateur de wave challenges, sans dépendance à Geode ni à GD :
// il produit seulement une chaîne de niveau GD (non compressée).
// Cela permet de le tester sous Linux sans le jeu.

struct WaveConfig {
    int difficulty = 1;        // 0 = Facile, 1 = Normal, 2 = Difficile, 3 = Extrême
    int length = 150;          // longueur du couloir aléatoire, en colonnes de 1 bloc
    int height = 10;           // hauteur max du plafond au-dessus du sol, en blocs
    bool mini = false;         // mini wave (pente 2:1 au lieu de 1:1)
    int speed = 1;             // 0 = 0.5x, 1 = 1x, 2 = 2x, 3 = 3x, 4 = 4x
    bool speedChanges = false; // portails de vitesse aléatoires
    bool randomColors = true;
    uint32_t seed = 1;
    int yOffset = 0;           // décalage vertical global (unités GD, 30 = 1 bloc)
};

struct WaveLevel {
    std::string levelString; // chaîne de niveau brute : "header;obj;obj;..."
    int objectCount = 0;
    int songID = 0;          // piste officielle (m_audioTrack)
};

WaveLevel generateWaveLevel(WaveConfig const& config);
