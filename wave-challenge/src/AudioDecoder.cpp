#include "AudioDecoder.hpp"

#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/LevelTools.hpp>
#include <Geode/binding/MusicDownloadManager.hpp>
#include <Geode/utils/file.hpp>

#include <fmod.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <thread>

using namespace geode::prelude;

namespace wave {

namespace {

constexpr int TARGET_RATE = 22050;
// Un niveau dure au plus ~96 s (800 colonnes à 0.5x) : 180 s suffisent.
constexpr unsigned int MAX_SECONDS = 180;
constexpr unsigned int CHUNK_FRAMES = 8192;
constexpr double FRAME_BUDGET_MS = 8.0;

// Les entrées ne sont jamais effacées : les pointeurs restent valides.
std::map<std::string, std::shared_ptr<RhythmAnalysis>>& store() {
    static std::map<std::string, std::shared_ptr<RhythmAnalysis>> s;
    return s;
}

asp::fs::Path cacheDir() {
    return Mod::get()->getSaveDir() / "rhythm";
}

asp::fs::Path cachePath(SongRef const& song) {
    return cacheDir() / (song.key() + ".rwa");
}

std::string fmodError(char const* what, FMOD_RESULT r) {
    return std::string(what) + " (erreur FMOD " + std::to_string(static_cast<int>(r)) + ")";
}

// Chemins candidats, essayés dans l'ordre jusqu'à ce que FMOD ouvre le fichier.
std::vector<std::string> candidatePaths(SongRef const& song) {
    std::vector<std::string> out;
    if (song.custom) {
        std::string p = MusicDownloadManager::sharedState()->pathForSong(song.id);
        if (!p.empty()) out.push_back(p);
        return out;
    }
    std::string name = LevelTools::getAudioFileName(song.id);
    if (name.empty()) return out;
    std::string full = CCFileUtils::sharedFileUtils()->fullPathForFilename(name.c_str(), false);
    if (!full.empty()) {
        out.push_back(full);
        // Android : les ressources sont dans l'APK ("assets/..."), FMOD les
        // lit via le préfixe file:///android_asset/.
        std::string const assets = "assets/";
        if (full.rfind(assets, 0) == 0) {
            out.push_back("file:///android_asset/" + full.substr(assets.size()));
        }
    }
    out.push_back("file:///android_asset/" + name);
    out.push_back(name);
    // Dédoublonnage en gardant l'ordre.
    std::vector<std::string> unique;
    for (auto& p : out) {
        if (std::find(unique.begin(), unique.end(), p) == unique.end()) unique.push_back(p);
    }
    return unique;
}

} // namespace

std::string SongRef::key() const {
    return (custom ? "custom-" : "official-") + std::to_string(id);
}

RhythmAnalysis const* loadedAnalysis(SongRef const& song) {
    auto it = store().find(song.key());
    if (it == store().end() || !it->second) return nullptr;
    return it->second.get();
}

bool loadAnalysisFromDisk(SongRef const& song) {
    if (loadedAnalysis(song)) return true;
    auto res = file::readBinary(cachePath(song));
    if (!res.isOk()) return false;
    auto data = std::move(res).unwrap();
    auto analysis = std::make_shared<RhythmAnalysis>();
    if (!deserializeRhythm(data, *analysis) || !analysis->valid()) return false;
    store()[song.key()] = analysis;
    return true;
}

// ---------------------------------------------------------------------------

RhythmLoader* RhythmLoader::create(SongRef song, ProgressFn onProgress, DoneFn onDone) {
    auto ret = new RhythmLoader();
    if (ret->init(song, std::move(onProgress), std::move(onDone))) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool RhythmLoader::init(SongRef song, ProgressFn onProgress, DoneFn onDone) {
    if (!CCNode::init()) return false;
    m_song = song;
    m_onProgress = std::move(onProgress);
    m_onDone = std::move(onDone);
    m_shared = std::make_shared<Shared>();
    // Le travail commence à la première frame (update), une fois le nœud
    // attaché, pour que les callbacks ne soient jamais appelés pendant create().
    this->scheduleUpdate();
    return true;
}

RhythmLoader::~RhythmLoader() {
    if (m_shared) m_shared->cancelled = true;
    this->releaseSound();
}

void RhythmLoader::cancel() {
    if (m_shared) m_shared->cancelled = true;
    m_finished = true;
    this->unscheduleUpdate();
    this->releaseSound();
}

void RhythmLoader::releaseSound() {
    if (m_sound) {
        m_sound->release();
        m_sound = nullptr;
    }
}

void RhythmLoader::fail(std::string const& error) {
    m_finished = true;
    m_decoding = false;
    this->unscheduleUpdate();
    this->releaseSound();
    log::warn("Analyse rythmique de {} impossible : {}", m_song.key(), error);
    // Copie : le callback peut retirer ce nœud de son parent (et le détruire).
    auto done = m_onDone;
    if (done) done(false, error);
}

bool RhythmLoader::openSound(std::string& error) {
    auto engine = FMODAudioEngine::sharedEngine();
    if (!engine || !engine->m_system) {
        error = "moteur audio indisponible";
        return false;
    }
    if (m_song.custom && !MusicDownloadManager::sharedState()->isSongDownloaded(m_song.id)) {
        error = "la musique " + std::to_string(m_song.id) + " n'est pas téléchargée";
        return false;
    }
    auto paths = candidatePaths(m_song);
    if (paths.empty()) {
        error = "fichier audio introuvable";
        return false;
    }
    FMOD_RESULT last = FMOD_OK;
    for (auto const& path : paths) {
        FMOD::Sound* sound = nullptr;
        last = engine->m_system->createSound(
            path.c_str(), FMOD_OPENONLY | FMOD_ACCURATETIME, nullptr, &sound
        );
        if (last == FMOD_OK && sound) {
            m_sound = sound;
            log::info("Analyse rythmique : ouverture de {}", path);
            break;
        }
    }
    if (!m_sound) {
        error = fmodError("ouverture du fichier audio impossible", last);
        return false;
    }

    FMOD_SOUND_TYPE type = FMOD_SOUND_TYPE_UNKNOWN;
    FMOD_SOUND_FORMAT format = FMOD_SOUND_FORMAT_NONE;
    int channels = 0;
    int bits = 0;
    FMOD_RESULT r = m_sound->getFormat(&type, &format, &channels, &bits);
    if (r != FMOD_OK) {
        error = fmodError("format audio illisible", r);
        return false;
    }
    switch (format) {
        case FMOD_SOUND_FORMAT_PCM8: m_bytesPerSample = 1; break;
        case FMOD_SOUND_FORMAT_PCM16: m_bytesPerSample = 2; break;
        case FMOD_SOUND_FORMAT_PCM24: m_bytesPerSample = 3; break;
        case FMOD_SOUND_FORMAT_PCM32: m_bytesPerSample = 4; break;
        case FMOD_SOUND_FORMAT_PCMFLOAT: m_bytesPerSample = 4; break;
        default:
            error = "format audio non géré (" + std::to_string(static_cast<int>(format)) + ")";
            return false;
    }
    m_format = static_cast<int>(format);
    m_channels = std::max(1, channels);

    float frequency = 0.f;
    r = m_sound->getDefaults(&frequency, nullptr);
    if (r != FMOD_OK || frequency < 1000.f) {
        error = fmodError("fréquence d'échantillonnage illisible", r);
        return false;
    }
    m_inputRate = static_cast<int>(std::lround(frequency));
    m_decimation = std::max(1, static_cast<int>(std::lround(frequency / TARGET_RATE)));

    unsigned int length = 0;
    r = m_sound->getLength(&length, FMOD_TIMEUNIT_PCM);
    if (r != FMOD_OK || length == 0) {
        error = fmodError("durée audio illisible", r);
        return false;
    }
    m_totalFrames = length;
    m_maxFrames = std::min<unsigned int>(length, static_cast<unsigned int>(m_inputRate) * MAX_SECONDS);
    m_samples.clear();
    m_samples.reserve(m_maxFrames / m_decimation + 16);
    m_buffer.assign(static_cast<size_t>(CHUNK_FRAMES) * m_channels * m_bytesPerSample, 0);
    return true;
}

void RhythmLoader::update(float) {
    if (m_finished) return;

    if (!m_started) {
        m_started = true;
        // Cache mémoire puis disque : rien à décoder.
        if (loadAnalysisFromDisk(m_song)) {
            m_finished = true;
            this->unscheduleUpdate();
            if (m_onProgress) m_onProgress(100, "Analyse en cache");
            auto done = m_onDone;
            if (done) done(true, "");
            return;
        }
        std::string error;
        if (!this->openSound(error)) {
            this->fail(error);
            return;
        }
        m_decoding = true;
        if (m_onProgress) m_onProgress(0, "Décodage de la musique");
        return;
    }

    if (!m_decoding) return;

    auto const start = std::chrono::steady_clock::now();
    int const frameBytes = m_channels * m_bytesPerSample;
    bool reachedEnd = false;

    while (true) {
        unsigned int remaining = m_maxFrames - m_readFrames;
        if (remaining == 0) {
            reachedEnd = true;
            break;
        }
        unsigned int wantFrames = std::min(remaining, CHUNK_FRAMES);
        unsigned int got = 0;
        FMOD_RESULT r = m_sound->readData(
            m_buffer.data(), wantFrames * static_cast<unsigned int>(frameBytes), &got
        );
        if (r != FMOD_OK && r != FMOD_ERR_FILE_EOF) {
            this->fail(fmodError("lecture audio impossible", r));
            return;
        }
        unsigned int frames = got / static_cast<unsigned int>(frameBytes);
        unsigned char const* p = m_buffer.data();
        for (unsigned int f = 0; f < frames; ++f) {
            float sum = 0.f;
            for (int c = 0; c < m_channels; ++c) {
                float v = 0.f;
                switch (m_format) {
                    case FMOD_SOUND_FORMAT_PCM8:
                        v = static_cast<float>(static_cast<int8_t>(p[0])) / 128.f;
                        break;
                    case FMOD_SOUND_FORMAT_PCM16: {
                        int16_t s;
                        std::memcpy(&s, p, 2);
                        v = static_cast<float>(s) / 32768.f;
                        break;
                    }
                    case FMOD_SOUND_FORMAT_PCM24: {
                        int32_t s = static_cast<int32_t>(
                            static_cast<uint32_t>(p[0]) |
                            (static_cast<uint32_t>(p[1]) << 8) |
                            (static_cast<uint32_t>(p[2]) << 16)
                        );
                        if (s & 0x800000) s -= 0x1000000;
                        v = static_cast<float>(s) / 8388608.f;
                        break;
                    }
                    case FMOD_SOUND_FORMAT_PCM32: {
                        int32_t s;
                        std::memcpy(&s, p, 4);
                        v = static_cast<float>(static_cast<double>(s) / 2147483648.0);
                        break;
                    }
                    default: { // PCMFLOAT
                        float s;
                        std::memcpy(&s, p, 4);
                        v = std::isfinite(s) ? s : 0.f;
                        break;
                    }
                }
                sum += v;
                p += m_bytesPerSample;
            }
            m_accum += sum / static_cast<float>(m_channels);
            if (++m_accumCount >= m_decimation) {
                m_samples.push_back(static_cast<float>(m_accum / m_accumCount));
                m_accum = 0.0;
                m_accumCount = 0;
            }
        }
        m_readFrames += frames;
        if (r == FMOD_ERR_FILE_EOF || frames == 0) {
            reachedEnd = true;
            break;
        }
        auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start
        ).count();
        if (elapsed >= FRAME_BUDGET_MS) break;
    }

    if (m_onProgress && m_maxFrames > 0) {
        int percent = static_cast<int>(80.0 * m_readFrames / m_maxFrames);
        m_onProgress(std::clamp(percent, 0, 80), "Décodage de la musique");
    }

    if (reachedEnd) this->finishDecoding();
}

void RhythmLoader::finishDecoding() {
    m_decoding = false;
    m_finished = true;
    this->unscheduleUpdate();
    this->releaseSound();

    int const outRate = std::max(1, m_inputRate / m_decimation);
    if (m_samples.size() < static_cast<size_t>(outRate)) {
        this->fail("musique trop courte ou vide");
        return;
    }
    if (m_onProgress) m_onProgress(85, "Analyse du rythme");

    auto shared = m_shared;
    SongRef song = m_song;
    DoneFn done = m_onDone;
    std::vector<float> samples = std::move(m_samples);
    m_samples = {};

    std::thread([shared, song, done, outRate, samples = std::move(samples)]() mutable {
        RhythmAnalysis analysis = analyzeRhythm(
            samples.data(), static_cast<int>(samples.size()), outRate
        );
        samples.clear();
        samples.shrink_to_fit();
        bool ok = analysis.valid();
        if (ok) {
            auto bytes = serializeRhythm(analysis);
            auto dir = cacheDir();
            (void)file::createDirectoryAll(dir);
            auto written = file::writeBinary(cachePath(song), bytes);
            if (written.isErr()) {
                log::warn("Cache rythmique non écrit pour {}", song.key());
            }
        }
        geode::queueInMainThread(
            [shared, song, done, ok, analysis = std::move(analysis)]() mutable {
                if (ok) {
                    store()[song.key()] = std::make_shared<RhythmAnalysis>(std::move(analysis));
                }
                if (shared->cancelled) return;
                if (done) done(ok, ok ? "" : "aucun temps fort détecté dans la musique");
            }
        );
    }).detach();
}

} // namespace wave
