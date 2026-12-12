#include "Songs.hpp"

#include <algorithm>

namespace wavegen {

namespace {
// Source des tempos : la table de GD lui-même, LevelTools::getAudioBPM et
// LevelTools::offsetBPMForTrack, reconstituées par Geode dans
// geode-sdk/bindings, bindings/2.2091/inline/LevelTools.cpp (GD 2.2091).
// GD n'y donne un tempo que pour les pistes 0-8, 10 et 12 ; pour les autres, il
// renvoie 130 par défaut, qui n'est pas un vrai tempo : on les laisse à 0
// (pas de synchro). Décalages : 0,1 s pour Clutterfunk, 0,07 s pour Electroman.
constexpr OfficialSong SONGS[OFFICIAL_SONG_COUNT] = {
    {0, "Stereo Madness", 160, 0, true},
    {1, "Back On Track", 142, 0, true},
    {2, "Polargeist", 163, 0, true},
    {3, "Dry Out", 145, 0, true},
    {4, "Base After Base", 142, 0, true},
    {5, "Can't Let Go", 170, 0, true},
    {6, "Jumper", 178, 0, true},
    {7, "Time Machine", 143, 0, true},
    {8, "Cycles", 140, 0, true},
    {9, "xStep", 0, 0, false},
    {10, "Clutterfunk", 140, 100, true},
    {11, "Theory of Everything", 0, 0, false},
    {12, "Electroman Adventures", 170, 70, true},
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
