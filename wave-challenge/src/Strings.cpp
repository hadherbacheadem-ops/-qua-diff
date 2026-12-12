#include "Strings.hpp"

#include <Geode/Geode.hpp>

#include <algorithm>

#include "Generator.hpp"
#include "WaveSession.hpp"

using namespace geode::prelude;

namespace wave {

namespace {

template <size_t N>
char const* pick(char const* const (&fr)[N], char const* const (&en)[N], int index) {
    int const i = std::clamp(index, 0, static_cast<int>(N) - 1);
    return english() ? en[i] : fr[i];
}

} // namespace

Lang language() {
    return savedInt("language", 0, 0, 1) == 1 ? Lang::English : Lang::French;
}

void setLanguage(Lang lang) { setSavedInt("language", lang == Lang::English ? 1 : 0); }

char const* modeName(int mode) {
    static char const* const FR[WAVE_MODE_COUNT] = {"Classique", "Spam", "Unorthodox", "Mixte", "Dual", "Rythme"};
    static char const* const EN[WAVE_MODE_COUNT] = {"Classic", "Spam", "Unorthodox", "Mixed", "Dual", "Rhythm"};
    return pick(FR, EN, mode);
}

char const* modeDescription(int mode) {
    static char const* const FR[WAVE_MODE_COUNT] = {
        "Couloir regulier qui ondule, avec des segments de longueur variee.",
        "Changements de direction tres rapproches dans un couloir serre.",
        "Glissades, couloir de largeur variable, changements de taille et de gravite.",
        "Enchaine des sections Classique, Spam et Unorthodox.",
        "Deux waves en miroir dans un couloir symetrique.",
        "Le niveau suit la musique : un virage sur chaque attaque marquante.",
    };
    static char const* const EN[WAVE_MODE_COUNT] = {
        "A steady winding corridor with segments of varied length.",
        "Very close direction changes in a tight corridor.",
        "Slides, corridor of varying width, size and gravity changes.",
        "Chains Classic, Spam and Unorthodox sections.",
        "Two mirrored waves in a symmetric corridor.",
        "The level follows the music: one turn on every strong onset.",
    };
    return pick(FR, EN, mode);
}

char const* difficultyName(int difficulty) {
    static char const* const FR[UI_DIFFICULTY_COUNT] = {"Facile", "Normal", "Difficile", "Extreme", "Adaptatif"};
    static char const* const EN[UI_DIFFICULTY_COUNT] = {"Easy", "Normal", "Hard", "Extreme", "Adaptive"};
    return pick(FR, EN, difficulty);
}

char const* themeName(int theme) {
    static char const* const FR[WAVE_THEME_COUNT] = {"Neon", "Monochrome", "Coucher de soleil",
                                                     "Retro", "Pastel", "Daltonien"};
    static char const* const EN[WAVE_THEME_COUNT] = {"Neon", "Monochrome", "Sunset",
                                                     "Retro", "Pastel", "Colorblind safe"};
    return pick(FR, EN, theme);
}

char const* lengthName(int lengthIndex) {
    static char const* const FR[LENGTH_COUNT] = {"Court", "Moyen", "Long", "Marathon"};
    static char const* const EN[LENGTH_COUNT] = {"Short", "Medium", "Long", "Marathon"};
    return pick(FR, EN, lengthIndex);
}

} // namespace wave
