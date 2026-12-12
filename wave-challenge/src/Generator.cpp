#include "Generator.hpp"

#include <algorithm>
#include <cstdio>
#include <random>
#include <vector>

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

namespace {

constexpr int BLOCK_ID = 1;
constexpr int SLOPE_ID = 289;    // pente 1x1, angle droit en bas à droite par défaut (montée "/")
constexpr int TEXT_ID = 914;
constexpr int COLOR_TRIGGER_ID = 899;
constexpr int SIZE_MINI_ID = 101;
constexpr int SIZE_NORMAL_ID = 99;
constexpr int SPEED_PORTALS[5] = {200, 201, 202, 203, 1334}; // 0.5x, 1x, 2x, 3x, 4x
constexpr int HEADER_SPEED[5] = {1, 0, 2, 3, 4};             // valeur kA4

constexpr int LEAD_IN = 10;
constexpr int LEAD_OUT = 8;
constexpr int FLOOR_THICKNESS = 8; // épaisseur max du remplissage sous le sol
constexpr int CEIL_THICKNESS = 5;  // épaisseur du remplissage au-dessus du plafond
constexpr int MAX_ATTEMPTS = 20;

// Canaux de couleur.
constexpr int CH_ACCENT = 1;
constexpr int CH_DARK = 2;
constexpr int CH_BG = 1000;
constexpr int CH_GROUND = 1001;
constexpr int CH_LINE = 1002;

enum class Slide { None, Floor, Ceiling };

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

class Rng {
public:
    explicit Rng(uint32_t seed) : m_engine(seed) {}
    // Uniforme sur [lo, hi], identique sur toutes les plateformes
    // (std::uniform_int_distribution ne l'est pas).
    int range(int lo, int hi) {
        return lo + static_cast<int>(m_engine() % static_cast<uint32_t>(hi - lo + 1));
    }
    bool chance(int percent) { return range(0, 99) < percent; }

private:
    std::mt19937 m_engine;
};

struct Column {
    int dy = 0;                  // variation de y dans la colonne
    int k = 1;                   // pente de la wave dans cette colonne
    Slide slide = Slide::None;
    WaveMode mode = WaveMode::Classic;
    int targetLow = 1;           // marge visée y - F
    int targetHigh = 1;          // marge visée C - y
    bool randomShape = false;    // surfaces moins régulières (Unorthodox)
    bool sectionStart = false;   // changement de couleurs ici
    int sizePortal = 0;          // 0 = aucun, 1 = vers mini, 2 = vers normal
    int speedPortal = -1;        // index de vitesse, -1 = aucun
};

struct Plan {
    std::vector<Column> cols;
    std::vector<int> y, F, C;
    int height = 10;
};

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
bool validate(Plan const& plan) {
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

// ---------------------------------------------------------------------------
// 3. Rendu

struct Rgb {
    int r, g, b;
};

// h en degrés [0, 360), s et v en pourcents. Calcul entier : même résultat partout.
Rgb hsv(int h, int s, int v) {
    h = ((h % 360) + 360) % 360;
    int const vv = v * 255 / 100;
    int const c = vv * s / 100;
    int const sector = h / 60;
    int const rem = h % 60;
    int const x = c * (sector % 2 == 0 ? rem : 60 - rem) / 60;
    int const m = vv - c;
    int r = 0, g = 0, b = 0;
    switch (sector) {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
    }
    return {r + m, g + m, b + m};
}

struct Theme {
    int hue;
    int accentOffset;
    Rgb bg() const { return hsv(hue, 80, 26); }
    Rgb ground() const { return hsv(hue, 85, 15); }
    Rgb line() const { return hsv(hue + accentOffset, 55, 100); }
    Rgb accent() const { return hsv(hue + accentOffset, 85, 100); }
    Rgb dark() const { return hsv(hue, 70, 11); }
};

std::string base64UrlSafe(std::string const& in) {
    static char const* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    size_t i = 0;
    while (i + 2 < in.size()) {
        uint32_t n = (uint8_t(in[i]) << 16) | (uint8_t(in[i + 1]) << 8) | uint8_t(in[i + 2]);
        out += table[(n >> 18) & 63];
        out += table[(n >> 12) & 63];
        out += table[(n >> 6) & 63];
        out += table[n & 63];
        i += 3;
    }
    if (in.size() - i == 1) {
        uint32_t n = uint8_t(in[i]) << 16;
        out += table[(n >> 18) & 63];
        out += table[(n >> 12) & 63];
        out += "==";
    } else if (in.size() - i == 2) {
        uint32_t n = (uint8_t(in[i]) << 16) | (uint8_t(in[i + 1]) << 8);
        out += table[(n >> 18) & 63];
        out += table[(n >> 12) & 63];
        out += table[(n >> 6) & 63];
        out += '=';
    }
    return out;
}

enum class Corner { BottomRight, BottomLeft, TopRight, TopLeft };

class Builder {
public:
    explicit Builder(int yOffset) : m_yOffset(yOffset) {}

    // Bloc de surface (néon) ou de remplissage (sombre, sans glow).
    void block(int col, int row, bool surface) {
        add(BLOCK_ID, std::to_string(col * 30 + 15), row * 30 + 15,
            surface ? ",21,1,22,2" : ",21,2,22,2,96,1");
    }

    // Pente couvrant les lignes [rowStart, rowStart + h) de la colonne col.
    void slope(int col, int rowStart, int h, Corner corner) {
        std::string extra;
        if (corner == Corner::BottomLeft || corner == Corner::TopLeft) extra += ",4,1";
        if (corner == Corner::TopRight || corner == Corner::TopLeft) extra += ",5,1";
        if (h != 1) extra += ",129," + std::to_string(h);
        extra += ",21,1,22,2";
        add(SLOPE_ID, std::to_string(col * 30 + 15), rowStart * 30 + h * 15, extra);
    }

    void raw(int id, int x, int y, std::string const& extra) { add(id, std::to_string(x), y, extra); }

    void colorTrigger(int x, int y, int channel, Rgb c) {
        add(COLOR_TRIGGER_ID, std::to_string(x), y,
            ",7," + std::to_string(c.r) + ",8," + std::to_string(c.g) + ",9," + std::to_string(c.b) +
                ",10,1.5,23," + std::to_string(channel));
    }

    void text(int x, int y, std::string const& s, char const* scale) {
        add(TEXT_ID, std::to_string(x), y, ",31," + base64UrlSafe(s) + ",32," + scale);
    }

    std::string const& objects() const { return m_out; }
    int count() const { return m_count; }

private:
    void add(int id, std::string const& x, int y, std::string const& extra) {
        m_out += "1," + std::to_string(id) + ",2," + x + ",3," + std::to_string(y + m_yOffset) + extra + ";";
        ++m_count;
    }

    std::string m_out;
    int m_count = 0;
    int m_yOffset;
};

char const* modeAscii(WaveMode m) {
    switch (m) {
        case WaveMode::Spam: return "Spam";
        case WaveMode::Unorthodox: return "Unorthodox";
        case WaveMode::Mixed: return "Mixte";
        default: return "Classique";
    }
}

char const* difficultyAscii(int d) {
    static char const* names[4] = {"Facile", "Normal", "Difficile", "Extreme"};
    return names[std::clamp(d, 0, 3)];
}

std::string colorEntry(int channel, Rgb c) {
    return "1_" + std::to_string(c.r) + "_2_" + std::to_string(c.g) + "_3_" + std::to_string(c.b) + "_6_" +
           std::to_string(channel) + "_7_1|";
}

WaveLevel render(WaveConfig const& cfg, Plan const& plan, Rng& rng) {
    int const N = static_cast<int>(plan.cols.size());
    int const H = plan.height;
    auto const& y = plan.y;
    auto const& F = plan.F;
    auto const& C = plan.C;
    Builder b(cfg.yOffset);

    static constexpr int ACCENT_OFFSETS[4] = {0, 30, 180, 150};
    Theme theme{rng.range(0, 359), ACCENT_OFFSETS[rng.range(0, 3)]};
    Theme const startTheme = theme;

    for (int j = 0; j < N; ++j) {
        auto const& c = plan.cols[j];
        int const x = j * 30 + 15;

        // Sol.
        int const df = F[j + 1] - F[j];
        if (df == 0) {
            if (F[j] > 0) {
                b.block(j, F[j] - 1, true);
                for (int r = std::max(0, F[j] - 1 - FLOOR_THICKNESS); r < F[j] - 1; ++r) b.block(j, r, false);
            }
        } else if (df > 0) {
            b.slope(j, F[j], df, Corner::BottomRight);
            for (int r = std::max(0, F[j] - FLOOR_THICKNESS); r < F[j]; ++r) b.block(j, r, false);
        } else {
            b.slope(j, F[j + 1], -df, Corner::BottomLeft);
            for (int r = std::max(0, F[j + 1] - FLOOR_THICKNESS); r < F[j + 1]; ++r) b.block(j, r, false);
        }

        // Plafond.
        int const dc = C[j + 1] - C[j];
        if (dc == 0) {
            b.block(j, C[j], true);
            for (int r = C[j] + 1; r <= C[j] + CEIL_THICKNESS; ++r) b.block(j, r, false);
        } else if (dc > 0) {
            b.slope(j, C[j], dc, Corner::TopLeft);
            for (int r = C[j + 1]; r < C[j + 1] + CEIL_THICKNESS; ++r) b.block(j, r, false);
        } else {
            b.slope(j, C[j + 1], -dc, Corner::TopRight);
            for (int r = C[j]; r < C[j] + CEIL_THICKNESS; ++r) b.block(j, r, false);
        }

        // Portail de taille, au milieu d'une glissade : collé à la surface.
        if (c.sizePortal != 0) {
            int py = c.slide == Slide::Floor ? y[j] * 30 + 15 : y[j] * 30 - 15;
            b.raw(c.sizePortal == 1 ? SIZE_MINI_ID : SIZE_NORMAL_ID, x, py, "");
        }

        // Portail de vitesse, étiré pour couvrir tout le couloir.
        if (c.speedPortal >= 0) {
            int const sumF = F[j] + F[j + 1];
            int const sumC = C[j] + C[j + 1];
            // centre = (moyenne de F + moyenne de C) / 2 lignes = (sumF + sumC) * 30 / 4
            int const cy = (sumF + sumC) * 15 / 2;
            double const gapUnits = (sumC - sumF) * 15.0;
            char extra[32];
            std::snprintf(extra, sizeof(extra), ",129,%.2f", std::max(1.0, (gapUnits + 20.0) / 40.0));
            b.raw(SPEED_PORTALS[c.speedPortal], x, cy, extra);
        }

        // Changement de couleurs en début de section.
        if (c.sectionStart && j > LEAD_IN) {
            theme.hue = (theme.hue + rng.range(25, 70)) % 360;
            int const ty = (H + CEIL_THICKNESS + 4) * 30;
            b.colorTrigger(x, ty, CH_BG, theme.bg());
            b.colorTrigger(x, ty + 30, CH_GROUND, theme.ground());
            b.colorTrigger(x, ty + 60, CH_LINE, theme.line());
            b.colorTrigger(x, ty + 90, CH_ACCENT, theme.accent());
            b.colorTrigger(x, ty + 120, CH_DARK, theme.dark());
        }
    }

    // Textes : nom du mode et seed au départ, « GG » à l'arrivée.
    {
        int const leadC = C[0];
        b.text(5 * 30, leadC * 20, std::string(modeAscii(cfg.mode)) + " - " + difficultyAscii(cfg.difficulty), "0.45");
        b.text(5 * 30, leadC * 10, "#" + std::to_string(cfg.seed), "0.35");
        int const endCol = N - LEAD_OUT / 2;
        b.text(endCol * 30, (F[endCol] + C[endCol]) * 15, "GG", "0.8");
    }

    std::string header = "kS38,";
    header += colorEntry(CH_BG, startTheme.bg());
    header += colorEntry(CH_GROUND, startTheme.ground());
    header += colorEntry(CH_LINE, startTheme.line());
    header += colorEntry(CH_ACCENT, startTheme.accent());
    header += colorEntry(CH_DARK, startTheme.dark());

    WaveLevel out;
    out.songID = rng.range(0, 20);
    header += ",kA1," + std::to_string(out.songID) + ",kA2,4,kA3," + std::to_string(cfg.mini ? 1 : 0) + ",kA4," +
              std::to_string(HEADER_SPEED[std::clamp(cfg.speed, 0, 4)]) + ",kA6," +
              std::to_string(rng.range(1, 20)) + ",kA7," + std::to_string(rng.range(1, 17)) + ",kA17," +
              std::to_string(rng.range(1, 2)) + ",kA8,0;";

    out.levelString = header + b.objects();
    out.objectCount = b.count();
    return out;
}

bool tryGenerate(WaveConfig const& cfg, uint32_t attemptSeed, WaveLevel& out) {
    Rng rng(attemptSeed);
    Plan plan;
    if (!buildPath(cfg, rng, plan)) return false;
    if (!buildSurfaces(rng, plan)) return false;
    if (!validate(plan)) return false;
    out = render(cfg, plan, rng);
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
        default: return "Classique";
    }
}

char const* waveModeDescription(WaveMode mode) {
    switch (mode) {
        case WaveMode::Spam: return "Changements de direction très rapprochés dans un couloir serré.";
        case WaveMode::Unorthodox:
            return "Glissades au sol et au plafond, couloir de largeur variable, changements de taille.";
        case WaveMode::Mixed: return "Enchaîne des sections Classique, Spam et Unorthodox.";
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
