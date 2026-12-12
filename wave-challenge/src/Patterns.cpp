#include "Patterns.hpp"

#include <algorithm>

namespace wavegen {

namespace {

// Poids de base par mode (Classique, Spam, Unorthodox), dans l'ordre de Pattern.
//                                        Esc Zig Acc  W  Long Plong Sin Spam Resp
constexpr int WEIGHTS_CLASSIC[PATTERN_COUNT] = {14, 20, 10, 12, 10, 4, 16, 4, 10};
constexpr int WEIGHTS_SPAM[PATTERN_COUNT] = {4, 16, 12, 6, 2, 2, 6, 42, 10};
constexpr int WEIGHTS_UNORTHODOX[PATTERN_COUNT] = {12, 8, 8, 10, 10, 22, 10, 6, 14};

// Sinus × 100 sur 8 pas (entiers : même résultat sur toutes les plateformes).
constexpr int SINE8[8] = {0, 71, 100, 71, 0, -71, -100, -71};

int const* weightsFor(WaveMode mode) {
    switch (mode) {
        case WaveMode::Spam: return WEIGHTS_SPAM;
        case WaveMode::Unorthodox: return WEIGHTS_UNORTHODOX;
        default: return WEIGHTS_CLASSIC; // Classique, Dual
    }
}

// Affinité (en pourcents) de la transition previous -> next.
int affinity(int previous, Pattern next) {
    if (previous < 0) return 100;
    auto prev = static_cast<Pattern>(previous);
    if (prev == next) return next == Pattern::Zigzag ? 50 : 0;
    switch (prev) {
        case Pattern::SpamBurst: return next == Pattern::Breath ? 300 : 100;
        case Pattern::LongDiagonal: return next == Pattern::ZigzagAccel ? 150 : 100;
        case Pattern::Breath:
            return (next == Pattern::SpamBurst || next == Pattern::ZigzagAccel) ? 150 : 100;
        case Pattern::ZigzagAccel: return next == Pattern::Breath ? 150 : 100;
        default: return 100;
    }
}

Seg diag(int units10, int subdiv = 2) { return Seg{SegKind::Diag, units10, false, subdiv}; }

} // namespace

char const* patternName(Pattern p) {
    switch (p) {
        case Pattern::Staircase: return "Escalier";
        case Pattern::Zigzag: return "Zigzag";
        case Pattern::ZigzagAccel: return "Zigzag accelere";
        case Pattern::WShape: return "W";
        case Pattern::LongDiagonal: return "Longue diagonale";
        case Pattern::SlidePlunge: return "Glissade-plongeon";
        case Pattern::SineWave: return "Vague";
        case Pattern::SpamBurst: return "Spam";
        case Pattern::Breath: return "Respiration";
    }
    return "?";
}

PatternInstance nextPattern(Rng& rng, WaveMode mode, int previous, int intensity, bool allowSlides,
                            bool forceBreath, bool finale) {
    Pattern type = Pattern::Breath;
    if (!forceBreath) {
        int const* base = weightsFor(mode);
        int w[PATTERN_COUNT];
        int total = 0;
        for (int i = 0; i < PATTERN_COUNT; ++i) {
            auto p = static_cast<Pattern>(i);
            int v = base[i] * affinity(previous, p);
            if (p == Pattern::SlidePlunge && !allowSlides) v = 0;
            if (p == Pattern::SpamBurst && intensity < 45) v = 0;     // pas de spam dans l'intro
            if (p == Pattern::Breath && finale) v = 0;                // final sans répit
            if (finale && (p == Pattern::SpamBurst || p == Pattern::ZigzagAccel)) v = v * 3 / 2;
            w[i] = v;
            total += v;
        }
        if (total > 0) {
            int r = rng.range(0, total - 1);
            for (int i = 0; i < PATTERN_COUNT; ++i) {
                if (r < w[i]) {
                    type = static_cast<Pattern>(i);
                    break;
                }
                r -= w[i];
            }
        } else {
            type = Pattern::Zigzag;
        }
    }

    PatternInstance out;
    out.type = type;
    auto& s = out.segs;
    s.reserve(32); // évite aussi un faux positif -Wstringop-overflow de GCC 13
    switch (type) {
        case Pattern::Staircase: {
            int pairs = rng.range(3, 5);
            int lng = rng.range(20, 26);
            for (int i = 0; i < pairs; ++i) {
                s.push_back(diag(lng, 2));
                s.push_back(diag(10, 2));
            }
            out.towardRoom = true;
            break;
        }
        case Pattern::Zigzag: {
            int n = rng.range(4, 8);
            int len = rng.range(12, 20);
            for (int i = 0; i < n; ++i) s.push_back(diag(len, 2));
            break;
        }
        case Pattern::ZigzagAccel: {
            int n = rng.range(5, 8);
            for (int i = 0; i < n; ++i) s.push_back(diag(30 - 20 * i / (n - 1), 4));
            out.marquant = true;
            break;
        }
        case Pattern::WShape: {
            int a = rng.range(22, 28);
            int b = a / 2;
            s = {diag(a, 2), diag(b, 2), diag(b, 2), diag(a, 2)};
            out.marquant = true;
            break;
        }
        case Pattern::LongDiagonal:
            s.push_back(diag(rng.range(40, 70), 1));
            out.towardRoom = true;
            break;
        case Pattern::SlidePlunge: {
            bool ceilFirst = rng.chance(50);
            s.push_back(Seg{ceilFirst ? SegKind::SlideCeil : SegKind::SlideFloor, rng.range(15, 30), false, 1});
            s.push_back(diag(rng.range(30, 50), 1));
            s.push_back(Seg{ceilFirst ? SegKind::SlideFloor : SegKind::SlideCeil, rng.range(10, 20), false, 1});
            out.marquant = true;
            break;
        }
        case Pattern::SineWave: {
            int n = rng.range(8, 12);
            int phase = rng.range(0, 7);
            for (int i = 0; i < n; ++i) s.push_back(diag(15 + 7 * SINE8[(i + phase) % 8] / 100, 2));
            break;
        }
        case Pattern::SpamBurst: {
            int n = rng.range(6, 14);
            for (int i = 0; i < n; ++i) s.push_back(Seg{SegKind::Diag, 10, true, 4});
            out.marquant = true;
            break;
        }
        case Pattern::Breath:
            if (allowSlides) {
                s.push_back(Seg{SegKind::SlideFloor, rng.range(25, 40), false, 1});
            } else {
                s.push_back(diag(35, 1));
                s.push_back(diag(35, 1));
            }
            break;
    }
    return out;
}

} // namespace wavegen
