#include "RhythmAnalysis.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <string>

// Analyse rythmique :
//   1. Décimation vers ~22 kHz (moyenne par blocs).
//   2. STFT : fenêtre de Hann de 1024 échantillons, pas de 512 (~23 ms).
//   3. Flux spectral par bande sur le spectre compressé log(1 + 100|X|) :
//        SF_b(t) = moyenne sur la bande b de max(0, L_t(f) - max(L_{t-1}(f-1..f+1)))
//      (SuperFlux : le max sur ±1 bin de la trame précédente neutralise le vibrato)
//      Bandes : graves < 200 Hz, médiums 200-2000 Hz, aigus > 2000 Hz.
//   4. Pics par bande : maximum local (±3 trames) au-dessus d'un seuil
//      adaptatif (moyenne + 1,5·écart-type sur ±0,5 s, ou 5× la médiane
//      locale ; et toujours >= 2,5× la médiane locale) et d'un plancher absolu
//      (contre les faux onsets dans le silence) ; 50 ms minimum entre deux
//      onsets d'une même bande.
//   5. Fusion des bandes : deux onsets à moins de 30 ms → on garde le plus fort.
//   6. Enveloppe RMS sur une grille de 25 ms exacts (pas de dérive), sections
//      aux sauts d'énergie lissée, tempo par autocorrélation de la fonction
//      d'onset.
// Aucun appel dépendant de la locale (sérialisation en entiers).

namespace {

constexpr int FFT_SIZE = 1024;
constexpr int HOP = 512;
constexpr int ENERGY_HOP_MS = 25;
constexpr float BAND_LOW_HZ = 200.f;
constexpr float BAND_HIGH_HZ = 2000.f;
constexpr int BANDS = 3;
constexpr float ABS_FLOOR = 0.5f;

void fft(std::vector<std::complex<float>>& a) {
    int const n = static_cast<int>(a.size());
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        float const ang = -2.f * 3.14159265358979f / static_cast<float>(len);
        std::complex<float> const wl(std::cos(ang), std::sin(ang));
        for (int i = 0; i < n; i += len) {
            std::complex<float> w(1.f, 0.f);
            for (int j = 0; j < len / 2; ++j) {
                auto u = a[i + j];
                auto v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

float percentile(std::vector<float> v, float p) {
    if (v.empty()) return 0.f;
    size_t const idx = std::min(v.size() - 1, static_cast<size_t>(p * static_cast<float>(v.size() - 1)));
    std::nth_element(v.begin(), v.begin() + static_cast<long>(idx), v.end());
    return v[idx];
}

struct Candidate {
    int timeMs;
    float value; // force normalisée par bande
    int band;
};

// Pics d'une fonction d'onset (une valeur par trame).
void pickPeaks(std::vector<float> const& odf, int band, double frameMs, double offsetMs, float globalP99,
               std::vector<Candidate>& out) {
    int const n = static_cast<int>(odf.size());
    if (n < 3) return;
    float const p99 = percentile(odf, 0.99f);
    if (p99 <= 1e-6f) return;
    // Planchers : absolu (le silence et le souffle restent sous ~0,45 en flux
    // log moyen par bin), relatif à la bande, et relatif au morceau entier
    // (une bande qui ne contient que du bruit ne produit pas d'onsets).
    float const floorAbs = std::max({ABS_FLOOR, 0.12f * p99, 0.15f * globalP99});
    int const W = std::max(2, static_cast<int>(500.0 / frameMs)); // ±0,5 s
    int const L = 3;                                              // maximum local ±3 trames
    float const k = 1.5f;
    // Un pic doit dominer nettement son voisinage : un son tenu (voix, nappe)
    // produit un flux continu, sans pics marqués.
    float const ratio = 2.5f;
    int const minGapMs = 50;

    // Sommes glissantes pour moyenne et variance locales.
    std::vector<double> s1(n + 1, 0.0), s2(n + 1, 0.0);
    for (int i = 0; i < n; ++i) {
        s1[i + 1] = s1[i] + odf[i];
        s2[i + 1] = s2[i] + static_cast<double>(odf[i]) * odf[i];
    }
    std::vector<float> win;
    int lastMs = -1000000;
    for (int i = 1; i < n - 1; ++i) {
        float const v = odf[i];
        if (v < floorAbs) continue;
        bool isMax = true;
        for (int d = -L; d <= L && isMax; ++d) {
            int const j = i + d;
            if (d == 0 || j < 0 || j >= n) continue;
            if (odf[j] > v || (odf[j] == v && j < i)) isMax = false;
        }
        if (!isMax) continue;
        int const a = std::max(0, i - W), b = std::min(n, i + W + 1);
        double const cnt = b - a;
        double const mean = (s1[b] - s1[a]) / cnt;
        double const var = std::max(0.0, (s2[b] - s2[a]) / cnt - mean * mean);
        // Médiane locale : robuste aux rafales denses (charleston), alors
        // qu'un son tenu a une médiane proche de ses pics.
        win.assign(odf.begin() + a, odf.begin() + b);
        std::nth_element(win.begin(), win.begin() + static_cast<long>(win.size() / 2), win.end());
        float const median = win[win.size() / 2];
        if (v < mean + k * std::sqrt(var) && v < ratio * 2.f * median) continue;
        if (v < ratio * median) continue;
        int const t = static_cast<int>(std::lround(i * frameMs + offsetMs));
        if (t - lastMs < minGapMs) continue;
        lastMs = t;
        out.push_back({t, std::min(1.f, v / p99), band});
    }
}

int estimateBpm(std::vector<float> const& odf, double frameMs) {
    int const n = static_cast<int>(odf.size());
    if (n < 64) return 0;
    // Soustraction de la moyenne locale (±0,5 s) : un flux continu (son tenu)
    // ne crée pas de périodicité artificielle.
    int const W = std::max(2, static_cast<int>(500.0 / frameMs));
    std::vector<double> ps(n + 1, 0.0);
    for (int i = 0; i < n; ++i) ps[i + 1] = ps[i] + odf[i];
    std::vector<double> x(n);
    for (int i = 0; i < n; ++i) {
        int const a = std::max(0, i - W), b = std::min(n, i + W + 1);
        x[i] = std::max(0.0, odf[i] - 1.5 * (ps[b] - ps[a]) / (b - a));
    }
    int const lagMin = std::max(1, static_cast<int>(60000.0 / 200.0 / frameMs));
    int const lagMax = std::min(n / 2, static_cast<int>(60000.0 / 60.0 / frameMs) + 1);
    if (lagMax <= lagMin + 2) return 0;
    std::vector<double> ac(lagMax + 2, 0.0);
    for (int lag = std::max(1, lagMin - 1); lag <= lagMax + 1 && lag < n; ++lag) {
        double s = 0;
        for (int i = lag; i < n; ++i) s += x[i] * x[i - lag];
        ac[lag] = s / (n - lag);
    }
    double acMean = 0;
    int cnt = 0;
    for (int lag = lagMin; lag <= lagMax; ++lag) {
        acMean += ac[lag];
        ++cnt;
    }
    acMean /= std::max(1, cnt);
    // Pondération douce autour de 130 BPM (évite les octaves trop lentes).
    int best = -1;
    double bestScore = 0;
    for (int lag = lagMin; lag <= lagMax; ++lag) {
        if (ac[lag] < ac[lag - 1] || ac[lag] < ac[lag + 1]) continue;
        double const bpm = 60000.0 / (lag * frameMs);
        double const o = std::log2(bpm / 130.0);
        double const score = ac[lag] * std::exp(-0.5 * o * o / (0.9 * 0.9));
        if (score > bestScore) {
            bestScore = score;
            best = lag;
        }
    }
    if (best < 0 || acMean <= 0 || ac[best] < 2.0 * acMean) return 0;
    // Interpolation parabolique du pic.
    double const y0 = ac[best - 1], y1 = ac[best], y2 = ac[best + 1];
    double const den = y0 - 2 * y1 + y2;
    double const delta = std::abs(den) > 1e-12 ? 0.5 * (y0 - y2) / den : 0.0;
    double const lag = best + std::clamp(delta, -0.5, 0.5);
    return static_cast<int>(std::lround(60000.0 / (lag * frameMs)));
}

} // namespace

RhythmAnalysis analyzeRhythm(float const* samples, int count, int sampleRate) {
    RhythmAnalysis out;
    if (!samples || count <= 0 || sampleRate <= 0) return out;
    out.durationMs = static_cast<int>(static_cast<int64_t>(count) * 1000 / sampleRate);

    // 1. Décimation.
    int const factor = std::max(1, static_cast<int>(std::lround(sampleRate / 22050.0)));
    int const sr = sampleRate / factor;
    int const m = count / factor;
    std::vector<float> x(m);
    for (int i = 0; i < m; ++i) {
        float s = 0;
        for (int j = 0; j < factor; ++j) s += samples[i * factor + j];
        x[i] = s / static_cast<float>(factor);
    }

    // 2-3. STFT et flux spectral par bande.
    double const frameMs = HOP * 1000.0 / sr;
    int const frames = m >= FFT_SIZE ? 1 + (m - FFT_SIZE) / HOP : 0;
    std::vector<float> window(FFT_SIZE);
    for (int i = 0; i < FFT_SIZE; ++i)
        window[i] = 0.5f - 0.5f * std::cos(2.f * 3.14159265358979f * static_cast<float>(i) / (FFT_SIZE - 1));
    int const bins = FFT_SIZE / 2 + 1;
    int const lowBin = std::max(1, static_cast<int>(BAND_LOW_HZ * FFT_SIZE / static_cast<float>(sr)));
    int const highBin = std::max(lowBin + 1, static_cast<int>(BAND_HIGH_HZ * FFT_SIZE / static_cast<float>(sr)));
    std::vector<float> prev(bins, 0.f), cur(bins, 0.f);
    std::vector<std::vector<float>> odf(BANDS, std::vector<float>(std::max(0, frames), 0.f));
    std::vector<float> total(std::max(0, frames), 0.f);
    std::vector<std::complex<float>> buf(FFT_SIZE);
    for (int f = 0; f < frames; ++f) {
        int const base = f * HOP;
        for (int i = 0; i < FFT_SIZE; ++i) buf[i] = std::complex<float>(x[base + i] * window[i], 0.f);
        fft(buf);
        for (int b = 0; b < bins; ++b) cur[b] = std::log1p(100.f * std::abs(buf[b]));
        if (f > 0) {
            for (int b = 1; b < bins; ++b) {
                // SuperFlux : référence = max sur ±1 bin de la trame précédente,
                // ce qui neutralise le vibrato et les glissements de hauteur.
                float ref = prev[b];
                if (prev[b - 1] > ref) ref = prev[b - 1];
                if (b + 1 < bins && prev[b + 1] > ref) ref = prev[b + 1];
                float const d = cur[b] - ref;
                if (d <= 0) continue;
                int const band = b < lowBin ? 0 : (b < highBin ? 1 : 2);
                odf[band][f] += d;
            }
            // Les bandes larges ont plus de bins : on ramène à une moyenne par bin.
            odf[0][f] /= static_cast<float>(lowBin - 1);
            odf[1][f] /= static_cast<float>(highBin - lowBin);
            odf[2][f] /= static_cast<float>(bins - highBin);
            total[f] = odf[0][f] + odf[1][f] + odf[2][f];
        }
        std::swap(prev, cur);
    }

    // 4. Pics par bande. Le flux de la trame f compare les fenêtres f-1 et f :
    // une attaque à l'instant a apparaît surtout dans la première fenêtre qui
    // la contient bien, d'où un décalage calibré sur des signaux de test.
    // Décalage calibré sur des kicks synthétiques (biais mesuré ~0 ms).
    double const offsetMs = FFT_SIZE * 1000.0 / sr * 0.62;
    float globalP99 = 0;
    for (int b = 0; b < BANDS; ++b) globalP99 = std::max(globalP99, percentile(odf[b], 0.99f));
    std::vector<Candidate> cands;
    for (int b = 0; b < BANDS; ++b) pickPeaks(odf[b], b, frameMs, offsetMs, globalP99, cands);

    // 5. Fusion des bandes.
    std::sort(cands.begin(), cands.end(), [](Candidate const& a, Candidate const& b) {
        return a.timeMs != b.timeMs ? a.timeMs < b.timeMs : a.value > b.value;
    });
    std::vector<Candidate> merged;
    for (auto const& c : cands) {
        if (!merged.empty() && c.timeMs - merged.back().timeMs < 30) {
            if (c.value > merged.back().value) merged.back() = c;
            continue;
        }
        merged.push_back(c);
    }
    float maxV = 0;
    for (auto const& c : merged) maxV = std::max(maxV, c.value);
    for (auto const& c : merged) {
        RhythmOnset o;
        o.timeMs = std::max(0, c.timeMs);
        o.strength = maxV > 0 ? c.value / maxV : 0.f;
        o.band = static_cast<uint8_t>(c.band);
        out.onsets.push_back(o);
    }

    // 6. Énergie RMS sur une grille de 25 ms exacts.
    out.hopMs = ENERGY_HOP_MS;
    int const nE = out.durationMs / ENERGY_HOP_MS;
    std::vector<float> e(std::max(0, nE), 0.f);
    for (int i = 0; i < nE; ++i) {
        int64_t const a = static_cast<int64_t>(i) * ENERGY_HOP_MS * sr / 1000;
        int64_t const b = std::min<int64_t>(m, static_cast<int64_t>(i + 1) * ENERGY_HOP_MS * sr / 1000);
        double s = 0;
        for (int64_t j = a; j < b; ++j) s += static_cast<double>(x[j]) * x[j];
        e[i] = b > a ? static_cast<float>(std::sqrt(s / static_cast<double>(b - a))) : 0.f;
    }
    float const eRef = percentile(e, 0.95f);
    for (auto& v : e) v = eRef > 1e-6f ? std::min(1.f, v / eRef) : 0.f;
    out.energy = e;

    // Sections : saut de l'énergie lissée (moyenne sur 2 s) entre la seconde
    // qui précède et celle qui suit, local au maximum, espacées de 8 s.
    if (nE > 0) {
        int const half = 1000 / ENERGY_HOP_MS; // 1 s
        int const smoothW = 2000 / ENERGY_HOP_MS;
        std::vector<double> ps(nE + 1, 0.0);
        for (int i = 0; i < nE; ++i) ps[i + 1] = ps[i] + e[i];
        auto avg = [&](int a, int b) {
            a = std::clamp(a, 0, nE);
            b = std::clamp(b, 0, nE);
            return b > a ? (ps[b] - ps[a]) / (b - a) : 0.0;
        };
        std::vector<double> jump(nE, 0.0);
        for (int i = 0; i < nE; ++i) {
            jump[i] = std::abs(avg(i, i + smoothW / 2 + half / 2) - avg(i - smoothW / 2 - half / 2, i));
        }
        int lastMs = -100000;
        for (int i = half; i < nE - half; ++i) {
            if (jump[i] < 0.25) continue;
            bool isMax = true;
            for (int d = -half; d <= half && isMax; ++d) {
                if (d != 0 && jump[i + d] > jump[i]) isMax = false;
            }
            if (!isMax) continue;
            int const t = i * ENERGY_HOP_MS;
            if (t - lastMs < 8000) continue;
            lastMs = t;
            out.sectionStartsMs.push_back(t);
        }
    }

    // Tempo (seulement s'il y a assez d'onsets pour qu'il ait un sens).
    out.estimatedBpm = out.onsets.size() >= 8 ? estimateBpm(total, frameMs) : 0;
    return out;
}

// --- Sérialisation ----------------------------------------------------------
// Format texte, entiers uniquement (indépendant de la locale) :
//   RWA1
//   <durationMs> <hopMs> <bpm> <nOnsets> <nEnergy> <nSections>
//   <t> <force 0..1000> <bande>          (nOnsets lignes)
//   <e0> <e1> ...                        (énergie 0..1000)
//   <s0> <s1> ...                        (sections, ms)

std::vector<uint8_t> serializeRhythm(RhythmAnalysis const& a) {
    std::string s = "RWA1\n";
    s += std::to_string(a.durationMs) + " " + std::to_string(a.hopMs) + " " + std::to_string(a.estimatedBpm) +
         " " + std::to_string(a.onsets.size()) + " " + std::to_string(a.energy.size()) + " " +
         std::to_string(a.sectionStartsMs.size()) + "\n";
    for (auto const& o : a.onsets) {
        int const st = static_cast<int>(std::lround(std::clamp(o.strength, 0.f, 1.f) * 1000.f));
        s += std::to_string(o.timeMs) + " " + std::to_string(st) + " " + std::to_string(o.band) + "\n";
    }
    for (size_t i = 0; i < a.energy.size(); ++i) {
        if (i) s += ' ';
        s += std::to_string(static_cast<int>(std::lround(std::clamp(a.energy[i], 0.f, 1.f) * 1000.f)));
    }
    s += "\n";
    for (size_t i = 0; i < a.sectionStartsMs.size(); ++i) {
        if (i) s += ' ';
        s += std::to_string(a.sectionStartsMs[i]);
    }
    s += "\n";
    return std::vector<uint8_t>(s.begin(), s.end());
}

namespace {

class Reader {
public:
    explicit Reader(std::vector<uint8_t> const& d) : m_d(d) {}
    bool literal(char const* s) {
        for (; *s; ++s, ++m_i) {
            if (m_i >= m_d.size() || m_d[m_i] != static_cast<uint8_t>(*s)) return false;
        }
        return true;
    }
    // Entier signé, précédé d'espaces / retours à la ligne éventuels.
    bool integer(int64_t& v, int64_t lo, int64_t hi) {
        while (m_i < m_d.size() && (m_d[m_i] == ' ' || m_d[m_i] == '\n' || m_d[m_i] == '\r')) ++m_i;
        bool neg = false;
        if (m_i < m_d.size() && m_d[m_i] == '-') {
            neg = true;
            ++m_i;
        }
        size_t const start = m_i;
        int64_t r = 0;
        while (m_i < m_d.size() && m_d[m_i] >= '0' && m_d[m_i] <= '9') {
            r = r * 10 + (m_d[m_i] - '0');
            if (r > 4000000000LL) return false;
            ++m_i;
        }
        if (m_i == start) return false;
        v = neg ? -r : r;
        return v >= lo && v <= hi;
    }

private:
    std::vector<uint8_t> const& m_d;
    size_t m_i = 0;
};

} // namespace

bool deserializeRhythm(std::vector<uint8_t> const& data, RhythmAnalysis& out) {
    Reader r(data);
    RhythmAnalysis a;
    int64_t dur, hop, bpm, nOn, nE, nS;
    if (!r.literal("RWA1\n")) return false;
    if (!r.integer(dur, 0, 24LL * 3600 * 1000) || !r.integer(hop, 1, 10000) || !r.integer(bpm, 0, 1000) ||
        !r.integer(nOn, 0, 2000000) || !r.integer(nE, 0, 10000000) || !r.integer(nS, 0, 100000))
        return false;
    a.durationMs = static_cast<int>(dur);
    a.hopMs = static_cast<int>(hop);
    a.estimatedBpm = static_cast<int>(bpm);
    a.onsets.reserve(static_cast<size_t>(nOn));
    int64_t lastT = -1;
    for (int64_t i = 0; i < nOn; ++i) {
        int64_t t, st, band;
        if (!r.integer(t, 0, dur + 1000) || !r.integer(st, 0, 1000) || !r.integer(band, 0, 2)) return false;
        if (t < lastT) return false;
        lastT = t;
        RhythmOnset o;
        o.timeMs = static_cast<int>(t);
        o.strength = static_cast<float>(st) / 1000.f;
        o.band = static_cast<uint8_t>(band);
        a.onsets.push_back(o);
    }
    a.energy.reserve(static_cast<size_t>(nE));
    for (int64_t i = 0; i < nE; ++i) {
        int64_t v;
        if (!r.integer(v, 0, 1000)) return false;
        a.energy.push_back(static_cast<float>(v) / 1000.f);
    }
    for (int64_t i = 0; i < nS; ++i) {
        int64_t v;
        if (!r.integer(v, 0, dur + 1000)) return false;
        a.sectionStartsMs.push_back(static_cast<int>(v));
    }
    out = std::move(a);
    return true;
}
