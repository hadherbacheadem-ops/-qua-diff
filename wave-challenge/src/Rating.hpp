#pragma once

// Cote de la difficulté adaptative (C++ pur, testable).
//
// Cote R entière dans [0, 300] (0 = Facile, 100 = Normal, 200 = Difficile,
// 300 = Extrême), départ 100. Le niveau adaptatif est généré avec skill = R :
// sa difficulté est donc « égale » à la cote et le score attendu E est la
// cible de réussite. Mise à jour de type Elo, ΔR = K (s − E), avec
// K = 22 et E = 0,45 :
//   réussite (s = 1) : +K(1 − E) ≈ +12, modulé par les morts sur ce niveau
//     (0 mort ×1,5 → +18 ; 1–4 ×1,25 → +15 ; 5–14 ×1 → +12 ; ≥ 15 ×0,75 → +9) ;
//   échec (s = 0)    : −K E ≈ −10, appliqué une seule fois par niveau, quand
//     le joueur atteint 25 morts (hors entraînement) ou quitte le niveau sans
//     l'avoir fini après au moins une mort.
// Équilibre : la cote se stabilise quand P(réussite)·gain = P(échec)·perte,
// soit P* = 10 / (10 + gain) : 36 % (sans faute) à 53 % (beaucoup de morts),
// 45 % au gain nominal, dans la cible 40–60 %.

#include <algorithm>

namespace wave::rating {

constexpr int MIN = 0;
constexpr int MAX = 300;
constexpr int START = 100;
constexpr int LOSS = 10;              // K·E arrondi
constexpr int BASE_GAIN = 12;         // K·(1 − E) arrondi
constexpr int FAIL_DEATHS = 25;       // morts sur un même niveau = échec

inline int winGain(int deaths) {
    if (deaths <= 0) return BASE_GAIN * 3 / 2;     // 18
    if (deaths <= 4) return BASE_GAIN * 5 / 4;     // 15
    if (deaths <= 14) return BASE_GAIN;            // 12
    return BASE_GAIN * 3 / 4;                      // 9
}

inline int clampRating(int r) { return std::clamp(r, MIN, MAX); }
inline int afterWin(int r, int deaths) { return clampRating(r + winGain(deaths)); }
inline int afterLoss(int r) { return clampRating(r - LOSS); }

} // namespace wave::rating
