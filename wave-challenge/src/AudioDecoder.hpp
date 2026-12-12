#pragma once

#include <Geode/Geode.hpp>

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "RhythmAnalysis.hpp"

namespace FMOD {
class Sound;
}

// Chargement de l'analyse rythmique d'une chanson : cache disque, sinon
// décodage FMOD par blocs (sur le thread principal, quelques ms par frame
// pour ne pas figer le jeu), puis analyse dans un thread.
namespace wave {

// Chanson : officielle (m_audioTrack 0..20) ou custom (m_songID > 0).
struct SongRef {
    bool custom = false;
    int id = 0;
    bool operator==(SongRef const& o) const { return custom == o.custom && id == o.id; }
    std::string key() const; // "official-3" / "custom-123456"
};

// Analyses déjà chargées (mémoire). nullptr si absente.
RhythmAnalysis const* loadedAnalysis(SongRef const& song);
// Lit le cache disque s'il existe (et le met en mémoire). true si trouvé.
bool loadAnalysisFromDisk(SongRef const& song);

// Nœud qui pilote un chargement ; à ajouter comme enfant d'un layer. Le
// détruire (ou appeler cancel) annule le chargement ; une analyse déjà
// lancée dans le thread est quand même mise en cache à la fin.
class RhythmLoader : public cocos2d::CCNode {
public:
    using ProgressFn = std::function<void(int percent, std::string const& stage)>;
    using DoneFn = std::function<void(bool ok, std::string const& error)>;

    static RhythmLoader* create(SongRef song, ProgressFn onProgress, DoneFn onDone);
    void cancel();
    SongRef song() const { return m_song; }

protected:
    ~RhythmLoader() override;
    bool init(SongRef song, ProgressFn onProgress, DoneFn onDone);
    void update(float dt) override;

    bool openSound(std::string& error);
    void finishDecoding();
    void fail(std::string const& error);
    void releaseSound();

    struct Shared {
        std::atomic<bool> cancelled{false};
    };

    SongRef m_song;
    ProgressFn m_onProgress;
    DoneFn m_onDone;
    std::shared_ptr<Shared> m_shared;
    FMOD::Sound* m_sound = nullptr;
    bool m_started = false;
    bool m_decoding = false;
    bool m_finished = false;
    int m_channels = 1;
    int m_bytesPerSample = 2;
    int m_format = 0;          // FMOD_SOUND_FORMAT
    int m_inputRate = 44100;
    int m_decimation = 2;      // facteur de réduction vers ~22050 Hz
    unsigned int m_totalFrames = 0;
    unsigned int m_maxFrames = 0;
    unsigned int m_readFrames = 0;
    std::vector<float> m_samples;     // mono, décimé
    double m_accum = 0.0;             // somme en cours pour la décimation
    int m_accumCount = 0;
    std::vector<unsigned char> m_buffer;
};

} // namespace wave
