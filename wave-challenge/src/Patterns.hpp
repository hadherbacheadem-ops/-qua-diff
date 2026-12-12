#pragma once

// Bibliothèque de motifs de gameplay. Un motif est une suite de segments
// exprimés en DURÉES (dixièmes d'une unité de temps qui dépend de la
// difficulté), convertis en colonnes selon la vitesse par Generator.cpp.
// Les segments diagonaux alternent automatiquement de direction.

#include "LevelPlan.hpp"

#include <vector>

namespace wavegen {

enum class Pattern : int {
    Staircase = 0,    // escalier : long/court répétés, dérive verticale
    Zigzag,           // zigzag régulier
    ZigzagAccel,      // zigzag qui accélère
    WShape,           // W / M
    LongDiagonal,     // une longue diagonale
    SlidePlunge,      // glissade, plongeon, glissade opposée
    SineWave,         // longueurs qui varient en sinus
    SpamBurst,        // rafale de spam régulière
    Breath,           // respiration
};
constexpr int PATTERN_COUNT = 9;

enum class SegKind : uint8_t { Diag, SlideFloor, SlideCeil };

struct Seg {
    SegKind kind = SegKind::Diag;
    int units10 = 10;    // durée en dixièmes d'unité de temps
    bool spam = false;   // segment de rafale : unité et minimum « spam »
    int subdiv = 2;      // synchro : subdivision de temps visée (1, 2 ou 4)
};

struct PatternInstance {
    Pattern type = Pattern::Zigzag;
    std::vector<Seg> segs;
    bool towardRoom = false; // premier segment orienté vers la plus grande marge verticale
    bool marquant = false;   // début de section visuelle (palette + flash)
};

char const* patternName(Pattern p);

// Choisit le motif suivant (chaîne de Markov : poids du mode × affinité avec
// le motif précédent) puis génère ses segments.
//   allowSlides  : glissades autorisées (pas en Dual)
//   forceBreath  : respiration imposée (respirations régulières)
//   finale       : dernière partie du niveau (plus dur, pas de respiration)
PatternInstance nextPattern(Rng& rng, WaveMode mode, int previous, int intensity, bool allowSlides,
                            bool forceBreath, bool finale);

} // namespace wavegen
