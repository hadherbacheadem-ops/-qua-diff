#pragma once

// Chansons officielles de GD (m_audioTrack 0..20) et leur tempo, pour la
// synchro musicale et les pulsations.

namespace wavegen {

struct OfficialSong {
    int id;            // m_audioTrack
    char const* name;
    int bpm;           // 0 = inconnu : pas de synchro pour cette chanson
    int firstBeatMs;   // instant du premier temps depuis le début de la chanson
    bool verified;     // tempo vérifié dans une source (sinon estimation)
};

constexpr int OFFICIAL_SONG_COUNT = 21;
OfficialSong const& officialSong(int id); // id borné à 0..20

} // namespace wavegen
