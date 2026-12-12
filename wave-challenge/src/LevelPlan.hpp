#pragma once

// Structures internes partagées entre la génération du gameplay
// (Generator.cpp, Songs.cpp) et le rendu en objets GD (Render.cpp).
// Ne pas inclure depuis le code Geode : passer par Generator.hpp.

#include "Generator.hpp"

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

namespace wavegen {

// Géométrie (unités GD : 1 bloc = 30).
//   - Colonne j : x de 30*j à 30*(j+1). Frontière i : x = 30*i.
//   - Ligne r : y de 30*r à 30*(r+1) au-dessus du sol.
//   - y[i], F[i], C[i] : trajectoire, sol et plafond aux frontières (en lignes).
// Contraintes du couloir (vérifiées par validate) :
//   sol plat     : y >= F        sol en pente     : y - F >= 1
//   plafond plat : C >= y        plafond en pente : C - y >= 1
//   partout      : C - F >= 2, 0 <= F, C <= hauteur ; |dF|, |dC| <= 2

// IDs d'objets confirmés (gd.py / gddocs).
constexpr int BLOCK_ID = 1;
constexpr int SLOPE_ID = 289; // pente 1x1, angle droit en bas à droite par défaut (validé en jeu)
constexpr int TEXT_ID = 914;
constexpr int COLOR_TRIGGER_ID = 899;
constexpr int SIZE_MINI_ID = 101;
constexpr int SIZE_NORMAL_ID = 99;
constexpr int GRAVITY_FLIP_ID = 11;   // portail jaune
constexpr int GRAVITY_NORMAL_ID = 10; // portail bleu
constexpr int DUAL_ON_ID = 286;
constexpr int DUAL_OFF_ID = 287;
constexpr int SPEED_PORTALS[5] = {200, 201, 202, 203, 1334}; // 0.5x, 1x, 2x, 3x, 4x
constexpr int HEADER_SPEED[5] = {1, 0, 2, 3, 4};             // valeur kA4

constexpr int LEAD_IN = 10;
constexpr int LEAD_OUT = 8;

// Vitesse horizontale en blocs/s (gddocs : unités/s divisées par 30).
constexpr double BLOCKS_PER_SECOND[5] = {251.16 / 30, 311.58 / 30, 387.42 / 30, 468.0 / 30, 576.0 / 30};

enum class Slide : uint8_t { None, Floor, Ceiling };

class Rng {
public:
    explicit Rng(uint32_t seed) : m_engine(seed) {}
    // Uniforme sur [lo, hi], identique sur toutes les plateformes
    // (std::uniform_int_distribution ne l'est pas).
    int range(int lo, int hi) {
        return lo + static_cast<int>(m_engine() % static_cast<uint32_t>(hi - lo + 1));
    }
    bool chance(int percent) { return range(0, 99) < percent; }

private:
    std::mt19937 m_engine;
};

struct Column {
    int dy = 0;                  // variation de y dans la colonne
    int k = 1;                   // pente de la wave dans cette colonne
    Slide slide = Slide::None;
    WaveMode mode = WaveMode::Classic;
    int targetLow = 1;           // marge visée y - F
    int targetHigh = 1;          // marge visée C - y
    bool randomShape = false;    // surfaces moins régulières
    bool sectionStart = false;   // début de section : changement de palette + flash
    int sizePortal = 0;          // 0 = aucun, 1 = vers mini, 2 = vers normal
    int speedPortal = -1;        // index de vitesse, -1 = aucun
    int gravityPortal = 0;       // 0 = aucun, 1 = inverse, 2 = normale
    int dualPortal = 0;          // 0 = aucun, 1 = début dual, 2 = fin dual
    int speed = 1;               // vitesse en cours dans cette colonne (0..4)
    bool beat = false;           // un temps de la musique tombe dans cette colonne
    bool downbeat = false;       // premier temps de la mesure
    int intensity = 0;           // 0..100, courbe de difficulté (pour le rendu : pulsations, flashs)
    // --- Ajouts v0.3 (agent GAMEPLAY) ---
    bool gravityFlipped = false; // état de gravité dans cette colonne (après un éventuel portail posé ici)
    int dualPortalX = 0;         // si dualPortal != 0 : x absolu (unités GD) du centre du portail
                                 // (= 30*j + 15) ; il est posé dans une glissade au sol, à la hauteur de la wave
    int pattern = -1;            // motif (Pattern de Patterns.hpp) qui a produit la colonne, -1 = entrée/sortie
};

struct Plan {
    std::vector<Column> cols;    // N colonnes
    std::vector<int> y, F, C;    // N + 1 frontières
    int height = 10;
    int songID = 0;
    int bpm = 0;                 // 0 = pas de synchro
    // Mode Dual : couloir du haut = miroir du couloir du bas par rapport à
    // y = mirrorAxis2 / 2, sur les colonnes [dualStart, dualEnd).
    bool dual = false;
    int mirrorAxis2 = 0;
    int dualStart = 0;
    int dualEnd = 0;
    // --- Ajouts v0.3 (agent GAMEPLAY) ---
    // Dual v0.3 : couloir UNIQUE symétrique, C[i] = mirrorAxis2 - F[i] pour
    // i >= dualStart (jusqu'à N). Pas de mur central : ces deux champs restent 0.
    int dualWallStart = 0;
    int dualWallEnd = 0;
    int firstBeatMs = 0;          // instant du premier temps (synchro)
    // --- Ajouts v0.4 (agent RYTHME-GÉNÉRATEUR) ---
    int rhythmRelax = 0;          // mode Rythme : niveau d'assouplissement (0..3) fixé par la boucle d'essais
    int rhythmTurns = 0;          // mode Rythme : nombre de virages calés sur des onsets
};

// Gameplay (Generator.cpp) : trajectoire + surfaces + validation.
bool buildPlan(WaveConfig const& cfg, Rng& rng, Plan& plan);
bool validate(Plan const& plan);

// Rendu (Render.cpp) : transforme le plan en chaîne de niveau et remplit
// levelString, objectCount et les couleurs de l'aperçu.
void renderLevel(WaveConfig const& cfg, Plan const& plan, Rng& rng, WaveLevel& out);
WaveLevel renderCatalogue(int yOffset);

} // namespace wavegen
