#include "Stats.hpp"

#include <Geode/Geode.hpp>

#include <algorithm>

#include "Generator.hpp"
#include "Strings.hpp"
#include "WaveSession.hpp"

using namespace geode::prelude;

namespace wave::stats {

namespace {

enum Ach {
    A_FIRST,
    A_TEN,
    A_FIFTY,
    A_HUNDRED,
    A_EXTREME,
    A_NO_DEATH,
    A_RHYTHM_HARD,
    A_ALL_MODES,
    A_DAILY,
    A_STREAK7,
    A_SURVIVAL5,
    A_SURVIVAL10,
    A_RATING200,
    A_MARATHON,
    A_SPEED4,
    A_DEATHS1000,
    A_CUSTOM,
    A_COUNT,
};

Achievement const ACHIEVEMENTS[A_COUNT] = {
    {"Premier challenge", "First challenge", "Finir un niveau", "Finish a level"},
    {"Habitue", "Regular", "Finir 10 niveaux", "Finish 10 levels"},
    {"Veteran", "Veteran", "Finir 50 niveaux", "Finish 50 levels"},
    {"Centurion", "Centurion", "Finir 100 niveaux", "Finish 100 levels"},
    {"Extreme", "Extreme", "Finir un niveau Extreme (ou cote 250+)", "Finish an Extreme level (or rating 250+)"},
    {"Sans faute", "Flawless", "Finir un niveau sans mourir", "Finish a level without dying"},
    {"Dans le rythme", "On beat", "Finir le mode Rythme en Difficile+", "Finish Rhythm mode on Hard+"},
    {"Touche-a-tout", "All-rounder", "Finir les 6 modes", "Finish all 6 modes"},
    {"Defi releve", "Daily done", "Reussir un defi du jour", "Beat a daily challenge"},
    {"Une semaine", "One week", "7 defis du jour d'affilee", "7 daily challenges in a row"},
    {"Survivant", "Survivor", "Survie : 5 etapes", "Survival: 5 stages"},
    {"Increvable", "Unkillable", "Survie : 10 etapes", "Survival: 10 stages"},
    {"Cote 200", "Rating 200", "Atteindre la cote 200", "Reach rating 200"},
    {"Marathonien", "Marathoner", "Finir un niveau Marathon", "Finish a Marathon level"},
    {"Vitesse lumiere", "Light speed", "Finir un niveau en 4x", "Finish a level at 4x"},
    {"Perseverant", "Persistent", "1000 morts", "1000 deaths"},
    {"DJ", "DJ", "Finir un niveau sur une musique custom", "Finish a level with a custom song"},
};

int64_t mask() { return Mod::get()->getSavedValue<int64_t>("achievements", 0); }

void unlock(int id) {
    if (id < 0 || id >= A_COUNT) return;
    int64_t const m = mask();
    int64_t const bit = int64_t{1} << id;
    if (m & bit) return;
    Mod::get()->setSavedValue<int64_t>("achievements", m | bit);
    auto const& a = ACHIEVEMENTS[id];
    std::string const text = english() ? fmt::format("Achievement unlocked: {}", a.nameEn)
                                       : fmt::format("Succes debloque : {}", a.nameFr);
    Notification::create(text, NotificationIcon::Success, 3.f)->show();
}

int counter(char const* key) { return savedInt(key, 0, 0, 1 << 30); }
void addCounter(char const* key, int delta) { setSavedInt(key, std::min(1 << 30, counter(key) + delta)); }

// Succès qui ne dépendent que des compteurs.
void checkCounters() {
    int const total = totalCompletions();
    if (total >= 1) unlock(A_FIRST);
    if (total >= 10) unlock(A_TEN);
    if (total >= 50) unlock(A_FIFTY);
    if (total >= 100) unlock(A_HUNDRED);
    bool allModes = true;
    for (int m = 0; m < WAVE_MODE_COUNT; ++m) {
        if (completedCount(m) == 0) allModes = false; // compteur par mode (existe depuis v0.3)
    }
    if (allModes) unlock(A_ALL_MODES);
    if (bestDailyStreak() >= 7) unlock(A_STREAK7);
    if (bestRating() >= 200) unlock(A_RATING200);
    if (totalDeaths() >= 1000) unlock(A_DEATHS1000);
    int const survival = survivalBest();
    if (survival >= 5) unlock(A_SURVIVAL5);
    if (survival >= 10) unlock(A_SURVIVAL10);
}

} // namespace

long dayNumber(int dateKey) {
    // Algorithme « days from civil » (H. Hinnant), calendrier grégorien.
    long y = dateKey / 10000;
    long const m = (dateKey / 100) % 100;
    long const d = dateKey % 100;
    y -= m <= 2;
    long const era = (y >= 0 ? y : y - 399) / 400;
    long const yoe = y - era * 400;
    long const doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long const doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void onCompletion(Completion const& c) {
    int const bucket = std::clamp(c.bucket, 0, DIFF_BUCKETS - 1);
    int const mode = std::clamp(c.mode, 0, WAVE_MODE_COUNT - 1);
    setSavedInt(fmt::format("stat-c-{}-{}", mode, bucket), completions(mode, bucket) + 1);
    addCounter("stat-total", 1);

    if (c.skill >= 250 || (bucket == 3)) unlock(A_EXTREME);
    if (c.deaths == 0) unlock(A_NO_DEATH);
    if (mode == static_cast<int>(WaveMode::Rhythm) && c.skill >= 200) unlock(A_RHYTHM_HARD);
    if (c.length >= LENGTH_VALUES[LENGTH_COUNT - 1]) unlock(A_MARATHON);
    if (c.speed >= 4) unlock(A_SPEED4);
    if (c.customSong) unlock(A_CUSTOM);
    checkCounters();
}

void onDeath() {
    addCounter("stat-deaths", 1);
    if (totalDeaths() == 1000) checkCounters();
}

void addPlaySeconds(int seconds) {
    if (seconds > 0) addCounter("stat-seconds", seconds);
}

void onDailyCompleted(int dateKey) {
    int const last = savedInt("daily-streak-last", 0, 0, 99999999);
    if (last == dateKey) return;
    int streak = 1;
    if (last > 0 && dayNumber(last) + 1 == dayNumber(dateKey)) streak = counter("daily-streak") + 1;
    setSavedInt("daily-streak", streak);
    setSavedInt("daily-streak-last", dateKey);
    if (streak > bestDailyStreak()) setSavedInt("daily-streak-best", streak);
    unlock(A_DAILY);
    checkCounters();
}

void onSurvivalStageCleared(int stagesCleared) {
    if (stagesCleared >= 5) unlock(A_SURVIVAL5);
    if (stagesCleared >= 10) unlock(A_SURVIVAL10);
}

void onRatingChanged(int rating) {
    if (rating > bestRating()) setSavedInt("rating-best", rating);
    if (rating >= 200) unlock(A_RATING200);
}

int completions(int mode, int bucket) { return counter(fmt::format("stat-c-{}-{}", mode, bucket).c_str()); }
int totalCompletions() {
    // Les réussites d'avant v0.5 ne sont que dans les compteurs par mode.
    int legacy = 0;
    for (int m = 0; m < WAVE_MODE_COUNT; ++m) legacy += completedCount(m);
    return std::max(counter("stat-total"), legacy);
}
int totalDeaths() { return counter("stat-deaths"); }
int playSeconds() { return counter("stat-seconds"); }

int dailyStreak() {
    int const last = savedInt("daily-streak-last", 0, 0, 99999999);
    if (last <= 0) return 0;
    long const gap = dayNumber(todayKey()) - dayNumber(last);
    return gap <= 1 ? counter("daily-streak") : 0;
}

int bestDailyStreak() { return counter("daily-streak-best"); }
int bestRating() { return savedInt("rating-best", 0, 0, 300); }

int achievementCount() { return A_COUNT; }
Achievement const& achievement(int index) { return ACHIEVEMENTS[std::clamp(index, 0, A_COUNT - 1)]; }
bool unlocked(int index) { return index >= 0 && index < A_COUNT && (mask() & (int64_t{1} << index)) != 0; }

int unlockedCount() {
    int n = 0;
    for (int i = 0; i < A_COUNT; ++i) n += unlocked(i) ? 1 : 0;
    return n;
}

} // namespace wave::stats
