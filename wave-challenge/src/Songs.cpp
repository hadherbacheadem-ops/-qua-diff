#include "Songs.hpp"

#include <algorithm>

namespace wavegen {

namespace {
// Tempos à compléter et vérifier : 0 = inconnu (pas de synchro).
constexpr OfficialSong SONGS[OFFICIAL_SONG_COUNT] = {
    {0, "Stereo Madness", 0, 0, false},
    {1, "Back On Track", 0, 0, false},
    {2, "Polargeist", 0, 0, false},
    {3, "Dry Out", 0, 0, false},
    {4, "Base After Base", 0, 0, false},
    {5, "Can't Let Go", 0, 0, false},
    {6, "Jumper", 0, 0, false},
    {7, "Time Machine", 0, 0, false},
    {8, "Cycles", 0, 0, false},
    {9, "xStep", 0, 0, false},
    {10, "Clutterfunk", 0, 0, false},
    {11, "Theory of Everything", 0, 0, false},
    {12, "Electroman Adventures", 0, 0, false},
    {13, "Clubstep", 0, 0, false},
    {14, "Electrodynamix", 0, 0, false},
    {15, "Hexagon Force", 0, 0, false},
    {16, "Blast Processing", 0, 0, false},
    {17, "Theory of Everything 2", 0, 0, false},
    {18, "Geometrical Dominator", 0, 0, false},
    {19, "Deadlocked", 0, 0, false},
    {20, "Fingerdash", 0, 0, false},
};
} // namespace

OfficialSong const& officialSong(int id) {
    return SONGS[std::clamp(id, 0, OFFICIAL_SONG_COUNT - 1)];
}

} // namespace wavegen
