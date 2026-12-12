#pragma once

// Statistiques et succès (valeurs sauvegardées du mod).

#include <cstdint>

namespace wave::stats {

constexpr int DIFF_BUCKETS = 5; // Facile, Normal, Difficile, Extrême, Adaptatif

struct Completion {
    int mode = 0;
    int bucket = 1;       // 0..3 palier, 4 adaptatif
    int skill = 100;      // difficulté effective 0..300 (palier × 100 ou cote)
    int deaths = 0;       // morts hors entraînement sur ce niveau
    int length = 200;     // colonnes
    int speed = 1;
    bool customSong = false;
};

// Événements.
void onCompletion(Completion const& c);
void onDeath();
void addPlaySeconds(int seconds);
void onDailyCompleted(int dateKey);
void onSurvivalStageCleared(int stagesCleared);
void onRatingChanged(int rating);

// Lecture.
int completions(int mode, int bucket);
int totalCompletions();
int totalDeaths();
int playSeconds();
int dailyStreak();      // série en cours (0 si le dernier défi réussi date d'avant-hier ou plus)
int bestDailyStreak();
int bestRating();

// Succès.
struct Achievement {
    char const* nameFr;
    char const* nameEn;
    char const* descFr;
    char const* descEn;
};
int achievementCount();
Achievement const& achievement(int index);
bool unlocked(int index);
int unlockedCount();

// Numéro de jour (jours depuis 1970-01-01) d'une clé AAAAMMJJ.
long dayNumber(int dateKey);

} // namespace wave::stats
