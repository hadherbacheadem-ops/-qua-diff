#include "Generator.hpp"
#include "LevelPlan.hpp"
#include "Songs.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

// Génération du gameplay (trajectoire + surfaces) et API publique.
// Le rendu en objets GD est dans Render.cpp.
//
// Géométrie (unités GD : 1 bloc = 30).
//   - Colonne j : x de 30*j à 30*(j+1). Frontière i : x = 30*i.
//   - Ligne r : y de 30*r à 30*(r+1) au-dessus du sol.
//
// Architecture « enveloppe » :
//   1. On génère la trajectoire de la wave y[i] (en lignes, aux frontières de
//      colonnes). Dans chaque colonne, elle monte ou descend de k lignes
//      (k = 1 en wave normale, pente 45° ; k = 2 en mini, ~63°) ou reste à
//      plat pendant une glissade sur le sol ou le plafond.
//   2. On construit le sol F[i] et le plafond C[i] autour de cette trajectoire,
//      avec des pentes de -2..+2 lignes par colonne, par programmation
//      dynamique : une passe arrière calcule les hauteurs admissibles, une passe
//      avant choisit au hasard parmi elles (avec un biais selon le mode).
//      Contraintes, vérifiées aux deux bouts de chaque colonne (tout est
//      linéaire dans une colonne, donc ça suffit) :
//        sol plat     : y >= F        sol en pente     : y - F >= 1
//        plafond plat : C >= y        plafond en pente : C - y >= 1
//        partout      : C - F >= 2, 0 <= F, C <= hauteur
//   La trajectoire y est donc toujours jouable : elle ne touche que des
//   surfaces plates (glissade) et reste à au moins 1 ligne des pentes.

namespace wavegen_debug {
struct Info {
    std::vector<int> y, F, C;
};
Info g_last;
Info const& last() { return g_last; }
} // namespace wavegen_debug

namespace wavegen {

namespace {

constexpr int MAX_ATTEMPTS = 20;

struct ModeParams {
    int gap;      // hauteur verticale visée du couloir (lignes)
    int segMin;   // longueur des segments diagonaux
    int segMax;
};

ModeParams paramsFor(WaveMode mode, int diff) {
    static constexpr ModeParams CLASSIC[4] = {{5, 4, 10}, {4, 3, 8}, {3, 2, 6}, {2, 1, 4}};
    static constexpr ModeParams SPAM[4] = {{3, 1, 3}, {3, 1, 3}, {2, 1, 2}, {2, 1, 2}};
    static constexpr ModeParams UNORTHODOX[4] = {{4, 2, 7}, {3, 2, 6}, {3, 1, 5}, {2, 1, 4}};
    diff = std::clamp(diff, 0, 3);
    switch (mode) {
        case WaveMode::Spam: return SPAM[diff];
        case WaveMode::Unorthodox: return UNORTHODOX[diff];
        default: return CLASSIC[diff];
    }
}

// ---------------------------------------------------------------------------
// 1. Trajectoire

WaveMode pickMixedMode(Rng& rng, WaveMode previous, bool hasPrevious) {
    for (;;) {
        auto m = static_cast<WaveMode>(rng.range(0, 2));
        if (!hasPrevious || m != previous) return m;
    }
}

bool buildPath(WaveConfig const& cfg, Rng& rng, Plan& plan) {
    int const diff = std::clamp(cfg.difficulty, 0, 3);
    bool const mixed = cfg.mode == WaveMode::Mixed;
    bool const mayChangeSize = cfg.mode == WaveMode::Unorthodox || mixed;
    int const startK = cfg.mini ? 2 : 1;
    int const kMax = mayChangeSize ? 2 : startK;
    int maxGap = 0;
    for (int m = 0; m < 3; ++m) maxGap = std::max(maxGap, paramsFor(static_cast<WaveMode>(m), diff).gap);
    int const H = std::max(cfg.height, maxGap + 2 * kMax + 1);
    plan.height = H;

    int const length = std::max(cfg.length, 1);
    WaveMode cur = mixed ? pickMixedMode(rng, WaveMode::Classic, false) : cfg.mode;
    int sectionLeft = mixed ? rng.range(30, 50) : 40;

    auto& cols = plan.cols;
    auto& ys = plan.y;
    cols.clear();
    ys.assign(1, 0);
    int y = 0;
    int k = startK;
    int speed = std::clamp(cfg.speed, 0, 4);

    // Zone d'entrée : glissade sur le sol du jeu.
    {
        ModeParams p = paramsFor(cur, diff);
        for (int j = 0; j < LEAD_IN; ++j) {
            Column c;
            c.k = k;
            c.slide = Slide::Floor;
            c.mode = cur;
            c.targetLow = 0;
            c.targetHigh = p.gap;
            cols.push_back(c);
            ys.push_back(y);
        }
    }

    Slide lastKind = Slide::Floor; // la dernière chose faite : glissade au sol
    Slide kind = Slide::None;
    int dir = 1;
    int remaining = 0;
    int segLen = 0;
    int sizeAt = -1; // index dans la glissade où poser un portail de taille
    int tLow = 1, tHigh = 1;
    // Lignes parcourues en diagonale depuis la dernière glissade : passer d'une
    // glissade au sol à une glissade au plafond (ou l'inverse) demande au moins
    // 2 lignes, sinon le couloir aurait moins de 2 lignes de haut.
    int travel = 0;

    auto bounds = [&](WaveMode m, int& lo, int& hi) {
        ModeParams p = paramsFor(m, diff);
        if (m == WaveMode::Unorthodox) {
            lo = 1;
            hi = H - 1;
        } else {
            lo = p.gap / 2;
            hi = H - (p.gap - p.gap / 2);
        }
    };

    for (int i = 0; i < length; ++i) {
        Column c;
        if (i == 0) c.sectionStart = true;
        if (sectionLeft == 0) {
            if (mixed) {
                cur = pickMixedMode(rng, cur, true);
                remaining = 0; // nouveau segment dans le nouveau mode
            }
            sectionLeft = mixed ? rng.range(30, 50) : 40;
            c.sectionStart = true;
        }
        --sectionLeft;

        ModeParams const p = paramsFor(cur, diff);
        int lo, hi;
        bounds(cur, lo, hi);
        bool segStart = false;

        if (remaining <= 0) {
            segStart = true;
            sizeAt = -1;
            // Sens imposé à la sortie d'une glissade.
            int forcedDir = lastKind == Slide::Floor ? 1 : lastKind == Slide::Ceiling ? -1 : 0;
            kind = Slide::None;
            if (cur == WaveMode::Unorthodox && forcedDir == 0 && travel >= 2 && rng.chance(35)) {
                // Glissade : au sol si on descendait, au plafond si on montait.
                // On garde la place de repartir dans l'autre sens (k pouvant devenir 2).
                if (dir < 0 && y + 2 <= hi && y <= H - 2) kind = Slide::Floor;
                else if (dir > 0 && y - 2 >= lo && y >= 2) kind = Slide::Ceiling;
            }
            if (kind != Slide::None) {
                segLen = rng.range(2, 6);
                if (segLen >= 3 && rng.chance(40)) sizeAt = segLen / 2;
            } else {
                dir = forcedDir != 0 ? forcedDir : -dir;
                if (cur == WaveMode::Spam) {
                    segLen = rng.chance(15) ? rng.range(3, 6) : rng.range(p.segMin, p.segMax);
                } else {
                    segLen = rng.range(p.segMin, p.segMax);
                }
            }
            remaining = segLen;
            if (cur == WaveMode::Unorthodox) {
                tLow = rng.range(1, std::max(1, p.gap - 1));
                tHigh = std::max(1, p.gap + rng.range(-1, 1) - tLow);
            } else {
                tLow = p.gap / 2;
                tHigh = p.gap - tLow;
            }
        }

        c.k = k;
        c.mode = cur;
        c.targetLow = tLow;
        c.targetHigh = tHigh;
        c.randomShape = cur == WaveMode::Unorthodox;

        if (kind == Slide::None) {
            int next = y + dir * k;
            if ((dir > 0 && next > hi) || (dir < 0 && next < lo)) {
                // Rebond sur les bornes, interdit juste après une glissade.
                if (lastKind != Slide::None && segLen == remaining) return false;
                dir = -dir;
                next = y + dir * k;
                segLen = remaining = rng.range(p.segMin, p.segMax);
                segStart = true;
            }
            if (next < 0 || next > H) return false;
            c.dy = next - y;
            y = next;
            travel += std::abs(c.dy);
            lastKind = Slide::None;
        } else {
            c.dy = 0;
            c.slide = kind;
            if (segLen - remaining == sizeAt) {
                c.sizePortal = k == 1 ? 1 : 2;
                k = 3 - k; // l'angle change pour la suite ; sans effet pendant la glissade
            }
            lastKind = kind;
            travel = 0;
        }
        --remaining;

        if (cfg.speedChanges && segStart && i > 0 && rng.chance(15)) {
            int lo2 = std::max(0, speed - 1);
            int hi2 = std::min(4, speed + 1);
            int s = rng.range(lo2, hi2 - 1);
            if (s >= speed) ++s;
            speed = s;
            c.speedPortal = s;
        }

        cols.push_back(c);
        ys.push_back(y);
    }

    // Arrivée : il faut entrer dans la glissade finale par une descente.
    auto pushMove = [&](int d) {
        Column c;
        c.k = k;
        c.dy = d;
        c.mode = cur;
        c.targetLow = tLow;
        c.targetHigh = tHigh;
        y += d;
        cols.push_back(c);
        ys.push_back(y);
    };
    for (int guard = 0; guard < 4 && (y > H - 2 || cols.back().dy >= 0) &&
                        cols.back().slide != Slide::Floor;
         ++guard) {
        if (cols.back().slide == Slide::Ceiling || y - k >= 0) pushMove(-k);
        else pushMove(k);
    }
    if (y > H - 2 || (cols.back().dy >= 0 && cols.back().slide != Slide::Floor)) return false;

    for (int j = 0; j < LEAD_OUT; ++j) {
        Column c;
        c.k = k;
        c.slide = Slide::Floor;
        c.mode = cur;
        c.targetLow = 0;
        c.targetHigh = paramsFor(cur, diff).gap;
        cols.push_back(c);
        ys.push_back(y);
    }
    return true;
}

// ---------------------------------------------------------------------------
// 2. Sol et plafond

// Choisit le prochain point d'une surface parmi les candidats admissibles.
// margin(v) = marge obtenue avec la valeur v, d = variation de la surface.
template <class Feasible, class Margin>
int chooseNext(Rng& rng, Column const& c, int current, int target, Feasible feasible, Margin margin) {
    int candidates[5];
    int n = 0;
    for (int d = -2; d <= 2; ++d) {
        if (feasible(current + d)) candidates[n++] = d;
    }
    if (n == 0) return current;
    if (c.randomShape && rng.chance(50)) return current + candidates[rng.range(0, n - 1)];
    int best = candidates[0];
    int bestScore = 1 << 30;
    for (int idx = 0; idx < n; ++idx) {
        int d = candidates[idx];
        int m = margin(current + d);
        int score = 4 * std::abs(m - target);
        if (d != c.dy) score += 2;                         // parallèle à la wave
        if (d != 0 && std::abs(d) != c.k) score += 1;      // pente assortie
        if (score < bestScore) {
            bestScore = score;
            best = d;
        }
    }
    return current + best;
}

bool buildSurfaces(Rng& rng, Plan& plan) {
    int const N = static_cast<int>(plan.cols.size());
    int const H = plan.height;
    auto const& y = plan.y;
    auto const& cols = plan.cols;

    auto slideAt = [&](int i, Slide s) {
        return (i > 0 && cols[i - 1].slide == s) || (i < N && cols[i].slide == s);
    };

    // --- Sol ---
    std::vector<int> lo(N + 1), hi(N + 1);
    for (int i = 0; i <= N; ++i) {
        lo[i] = 0;
        hi[i] = std::min(y[i], H - 2);
        if (slideAt(i, Slide::Ceiling)) hi[i] = std::min(hi[i], y[i] - 2);
        if (slideAt(i, Slide::Floor)) {
            if (y[i] < lo[i] || y[i] > hi[i]) return false;
            lo[i] = hi[i] = y[i];
        }
        if (lo[i] > hi[i]) return false;
    }
    auto floorColOk = [&](int j, int f0, int f1) {
        if (std::abs(f1 - f0) > 2) return false;
        if (f0 == f1) return true; // y >= F garanti par les bornes
        if (cols[j].slide == Slide::Floor) return false;
        return y[j] - f0 >= 1 && y[j + 1] - f1 >= 1;
    };
    int const W = H + 1;
    std::vector<char> feas(static_cast<size_t>(N + 1) * W, 0);
    auto at = [&](int i, int v) -> char& { return feas[static_cast<size_t>(i) * W + v]; };
    for (int v = lo[N]; v <= hi[N]; ++v) at(N, v) = 1;
    for (int i = N - 1; i >= 0; --i) {
        for (int v = lo[i]; v <= hi[i]; ++v) {
            for (int d = -2; d <= 2 && !at(i, v); ++d) {
                int w = v + d;
                if (w >= lo[i + 1] && w <= hi[i + 1] && at(i + 1, w) && floorColOk(i, v, w)) at(i, v) = 1;
            }
        }
    }
    if (!at(0, 0)) return false;
    auto& F = plan.F;
    F.assign(N + 1, 0);
    for (int j = 0; j < N; ++j) {
        F[j + 1] = chooseNext(
            rng, cols[j], F[j], cols[j].targetLow,
            [&](int w) { return w >= lo[j + 1] && w <= hi[j + 1] && at(j + 1, w) && floorColOk(j, F[j], w); },
            [&](int w) { return y[j + 1] - w; }
        );
        if (!at(j + 1, F[j + 1]) || !floorColOk(j, F[j], F[j + 1])) return false;
    }

    // --- Plafond ---
    for (int i = 0; i <= N; ++i) {
        lo[i] = std::max(y[i], F[i] + 2);
        hi[i] = H;
        if (slideAt(i, Slide::Ceiling)) {
            if (y[i] < lo[i] || y[i] > hi[i]) return false;
            lo[i] = hi[i] = y[i];
        }
        if (lo[i] > hi[i]) return false;
    }
    auto ceilColOk = [&](int j, int c0, int c1) {
        if (std::abs(c1 - c0) > 2) return false;
        if (c0 == c1) return true;
        if (cols[j].slide == Slide::Ceiling) return false;
        return c0 - y[j] >= 1 && c1 - y[j + 1] >= 1;
    };
    std::fill(feas.begin(), feas.end(), 0);
    for (int v = lo[N]; v <= hi[N]; ++v) at(N, v) = 1;
    for (int i = N - 1; i >= 0; --i) {
        for (int v = lo[i]; v <= hi[i]; ++v) {
            for (int d = -2; d <= 2 && !at(i, v); ++d) {
                int w = v + d;
                if (w >= lo[i + 1] && w <= hi[i + 1] && at(i + 1, w) && ceilColOk(i, v, w)) at(i, v) = 1;
            }
        }
    }
    auto& C = plan.C;
    C.assign(N + 1, 0);
    // Départ : le plafond le plus proche de la hauteur visée.
    int start = -1;
    for (int v = lo[0]; v <= hi[0]; ++v) {
        if (at(0, v) && (start < 0 || std::abs(v - cols[0].targetHigh) < std::abs(start - cols[0].targetHigh))) start = v;
    }
    if (start < 0) return false;
    C[0] = start;
    for (int j = 0; j < N; ++j) {
        C[j + 1] = chooseNext(
            rng, cols[j], C[j], cols[j].targetHigh,
            [&](int w) { return w >= lo[j + 1] && w <= hi[j + 1] && at(j + 1, w) && ceilColOk(j, C[j], w); },
            [&](int w) { return w - y[j + 1]; }
        );
        if (!at(j + 1, C[j + 1]) || !ceilColOk(j, C[j], C[j + 1])) return false;
    }
    return true;
}

// Revérifie toutes les contraintes (filet de sécurité).
bool validateImpl(Plan const& plan) {
    int const N = static_cast<int>(plan.cols.size());
    auto const& y = plan.y;
    auto const& F = plan.F;
    auto const& C = plan.C;
    for (int i = 0; i <= N; ++i) {
        if (F[i] < 0 || C[i] > plan.height || C[i] - F[i] < 2) return false;
        if (y[i] < F[i] || y[i] > C[i]) return false;
    }
    for (int j = 0; j < N; ++j) {
        auto const& c = plan.cols[j];
        if (y[j + 1] - y[j] != c.dy) return false;
        if (c.dy != 0 && std::abs(c.dy) != c.k) return false;
        if (c.dy == 0) {
            bool onFloor = c.slide == Slide::Floor && F[j] == y[j] && F[j + 1] == y[j];
            bool onCeil = c.slide == Slide::Ceiling && C[j] == y[j] && C[j + 1] == y[j];
            if (!onFloor && !onCeil) return false;
        }
        if (F[j] != F[j + 1] && (y[j] - F[j] < 1 || y[j + 1] - F[j + 1] < 1)) return false;
        if (C[j] != C[j + 1] && (C[j] - y[j] < 1 || C[j + 1] - y[j + 1] < 1)) return false;
        if (std::abs(F[j + 1] - F[j]) > 2 || std::abs(C[j + 1] - C[j]) > 2) return false;
    }
    return true;
}

} // namespace

bool validate(Plan const& plan) { return validateImpl(plan); }

bool buildPlan(WaveConfig const& cfg, Rng& rng, Plan& plan) {
    if (!buildPath(cfg, rng, plan)) return false;
    if (!buildSurfaces(rng, plan)) return false;
    return validate(plan);
}

} // namespace wavegen

using namespace wavegen;

namespace {

bool tryGenerate(WaveConfig const& cfg, uint32_t attemptSeed, WaveLevel& out) {
    Rng rng(attemptSeed);
    Plan plan;
    if (!buildPlan(cfg, rng, plan)) return false;
    plan.songID = cfg.songID >= 0 ? std::clamp(cfg.songID, 0, OFFICIAL_SONG_COUNT - 1)
                                  : rng.range(0, OFFICIAL_SONG_COUNT - 1);
    out = WaveLevel{};
    renderLevel(cfg, plan, rng, out);
    out.songID = plan.songID;
    out.songName = officialSong(plan.songID).name;
    out.bpm = plan.bpm;
    out.preview.y = plan.y;
    out.preview.floor = plan.F;
    out.preview.ceil = plan.C;
    out.preview.height = plan.height;
    out.preview.dual = plan.dual;
    out.preview.mirrorAxis2 = plan.mirrorAxis2;
    out.preview.dualStart = plan.dualStart;
    out.preview.dualEnd = plan.dualEnd;
    double seconds = 0;
    for (int j = 0; j < static_cast<int>(plan.cols.size()); ++j) {
        auto const& c = plan.cols[j];
        seconds += 1.0 / BLOCKS_PER_SECOND[std::clamp(c.speed, 0, 4)];
        if (c.speedPortal >= 0) out.preview.markers.push_back({j, WaveMarker::Speed});
        if (c.sizePortal == 1) out.preview.markers.push_back({j, WaveMarker::SizeMini});
        if (c.sizePortal == 2) out.preview.markers.push_back({j, WaveMarker::SizeNormal});
        if (c.gravityPortal == 1) out.preview.markers.push_back({j, WaveMarker::GravityFlip});
        if (c.gravityPortal == 2) out.preview.markers.push_back({j, WaveMarker::GravityNormal});
        if (c.dualPortal == 1) out.preview.markers.push_back({j, WaveMarker::DualOn});
        if (c.dualPortal == 2) out.preview.markers.push_back({j, WaveMarker::DualOff});
    }
    out.estimatedSeconds = static_cast<int>(seconds + 0.5);
    wavegen_debug::g_last = {plan.y, plan.F, plan.C};
    return true;
}

uint32_t derivedSeed(uint32_t seed, int attempt) {
    return attempt == 0 ? seed : seed * 2654435761u + static_cast<uint32_t>(attempt) * 40503u + 1u;
}

} // namespace

char const* waveModeName(WaveMode mode) {
    switch (mode) {
        case WaveMode::Spam: return "Spam";
        case WaveMode::Unorthodox: return "Unorthodox";
        case WaveMode::Mixed: return "Mixte";
        case WaveMode::Dual: return "Dual";
        default: return "Classique";
    }
}

char const* waveModeDescription(WaveMode mode) {
    switch (mode) {
        case WaveMode::Spam: return "Changements de direction très rapprochés dans un couloir serré.";
        case WaveMode::Unorthodox:
            return "Glissades au sol et au plafond, couloir de largeur variable, changements de taille.";
        case WaveMode::Mixed: return "Enchaîne des sections Classique, Spam et Unorthodox.";
        case WaveMode::Dual: return "Deux waves en miroir dans des couloirs symétriques.";
        default: return "Couloir régulier qui ondule, avec des segments de longueur variée.";
    }
}

char const* waveDifficultyName(int difficulty) {
    static char const* names[4] = {"Facile", "Normal", "Difficile", "Extrême"};
    return names[std::clamp(difficulty, 0, 3)];
}

WaveLevel generateWaveLevel(WaveConfig const& config) {
    WaveLevel out;
    for (int attempt = 0; attempt < MAX_ATTEMPTS; ++attempt) {
        if (tryGenerate(config, derivedSeed(config.seed, attempt), out)) return out;
    }
    WaveConfig fallback = config;
    fallback.mode = WaveMode::Classic;
    for (int attempt = 0; attempt < MAX_ATTEMPTS; ++attempt) {
        if (tryGenerate(fallback, derivedSeed(config.seed, attempt), out)) {
            out.usedFallback = true;
            return out;
        }
    }
    out.usedFallback = true;
    return out;
}


WaveLevel generateCatalogueLevel(int yOffset) {
    return renderCatalogue(yOffset);
}
