#pragma once

#include <Geode/Geode.hpp>

#include <string>

#include "Generator.hpp"

// État partagé entre le menu (WaveMenuLayer) et les hooks (main.cpp) :
// options persistées, niveau généré en cours, lancement d'un challenge.
namespace wave {

// Options de longueur proposées dans le menu (en colonnes de 1 bloc).
constexpr int LENGTH_COUNT = 4;
constexpr int LENGTH_VALUES[LENGTH_COUNT] = {100, 200, 400, 800};
constexpr char const* LENGTH_NAMES[LENGTH_COUNT] = {"Court", "Moyen", "Long", "Marathon"};

constexpr int SPEED_COUNT = 5;
constexpr char const* SPEED_NAMES[SPEED_COUNT] = {"0.5x", "1x", "2x", "3x", "4x"};

constexpr int DIFFICULTY_COUNT = 4;

// Valeurs sauvegardées (Mod::getSavedValue), bornées.
int savedInt(char const* key, int def, int min, int max);
void setSavedInt(char const* key, int value);

int selectedMode();       // 0..WAVE_MODE_COUNT-1
int selectedDifficulty(); // 0..3
int selectedLengthIndex();// 0..LENGTH_COUNT-1
int selectedSpeed();      // 0..4
bool selectedMini();
bool selectedSpeedChanges();
std::string selectedSeedText(); // vide = aléatoire

// Les polices de GD n'ont pas toutes les lettres accentuées : on les retire
// pour l'affichage dans des CCLabelBMFont.
std::string displayText(std::string const& utf8);

// Lance un nouveau challenge avec les options du menu. Si useTypedSeed est
// vrai et qu'une seed est saisie, elle est utilisée ; sinon seed aléatoire.
void playNewChallenge(bool useTypedSeed);

// Demande au menu de relancer un challenge dès qu'il s'affiche
// (boutons « Nouveau » / « Suivant »).
void requestAutoStart();
bool consumeAutoStart();

bool isGenerated(GJGameLevel* level);
void saveCurrentToMyLevels();

// Compteur de challenges terminés, par mode.
int completedCount(int mode);
void onGeneratedLevelCompleted();

} // namespace wave
