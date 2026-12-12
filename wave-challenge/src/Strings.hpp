#pragma once

// Traduction FR / EN de l'interface.
//
// Chaînes simples : tr("Jouer", "Play") renvoie la version de la langue
// choisie (valeur sauvegardée « language » : 0 = français, 1 = anglais).
// Les deux langues restent côte à côte dans le code appelant : une chaîne ne
// peut pas exister dans une seule langue.
// Noms indexés (modes, difficultés, thèmes, longueurs) : tables ci-dessous ;
// les noms du générateur (français) ne sont jamais affichés tels quels.
//
// Les polices de GD n'ont pas d'accents : les chaînes françaises sont écrites
// sans accents (sinon passer par wave::displayText).

#include <string>

namespace wave {

enum class Lang { French = 0, English = 1 };

Lang language();
void setLanguage(Lang lang);
inline bool english() { return language() == Lang::English; }

inline char const* tr(char const* fr, char const* en) { return english() ? en : fr; }

constexpr int UI_DIFFICULTY_COUNT = 5; // 4 paliers + Adaptatif
constexpr int UI_DIFFICULTY_ADAPTIVE = 4;

char const* modeName(int mode);
char const* modeDescription(int mode);
char const* difficultyName(int difficulty); // 0..3, 4 = Adaptatif
char const* themeName(int theme);
char const* lengthName(int lengthIndex);

} // namespace wave
