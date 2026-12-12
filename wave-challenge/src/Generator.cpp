#include "Generator.hpp"
#include "LevelPlan.hpp"
#include "Patterns.hpp"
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

// ---------------------------------------------------------------------------
// Temps
//
// Durée d'une colonne (30 unités) en µs pour chaque vitesse : 30 / (unités/s).
// Tout le timing est en entiers : même niveau sur toutes les plateformes.
constexpr int64_t COL_US[5] = {119445, 96283, 77435, 64103, 52083};

// Difficulté exprimée en temps :
//   f10      : fréquence max des changements d'input, en dixièmes d'actions/s ;
//   trMs     : temps de réaction pour un changement isolé (non rythmique) ;
//   spamF10  : fréquence max dans une rafale de spam (régulière, prévisible) ;
//   breathMs : une respiration au moins toutes les breathMs.
// Segment normal : durée >= max(1/f, tr). Segment de spam : durée >= 1/spamF.
struct Timing {
    int f10;
    int trMs;
    int spamF10;
    int breathMs;
};
constexpr Timing TIMINGS[4] = {
    {45, 350, 45, 10000},   // Facile
    {65, 260, 65, 12000},   // Normal
    {85, 200, 85, 15000},   // Difficile
    {105, 160, 110, 18000}, // Extrême : rafales jusqu'à 11 actions/s
};

int64_t regularUs(int diff) {
    return std::max<int64_t>(10000000 / TIMINGS[diff].f10, TIMINGS[diff].trMs * 1000LL);
}
int64_t spamUs(int diff) { return 10000000 / TIMINGS[diff].spamF10; }
int ceilDiv(int64_t a, int64_t b) { return static_cast<int>((a + b - 1) / b); }
int lminRegular(int diff, int speed) { return std::max(1, ceilDiv(regularUs(diff), COL_US[speed])); }
int lminSpam(int diff, int speed) { return std::max(1, ceilDiv(spamUs(diff), COL_US[speed])); }

struct ModeParams {
    int gap; // hauteur verticale visée du couloir (lignes)
};

ModeParams paramsFor(WaveMode mode, int diff) {
    static constexpr int CLASSIC[4] = {5, 4, 3, 2};
    static constexpr int SPAM[4] = {3, 3, 2, 2};
    static constexpr int UNORTHODOX[4] = {4, 3, 3, 2};
    diff = std::clamp(diff, 0, 3);
    switch (mode) {
        case WaveMode::Spam: return {SPAM[diff]};
        case WaveMode::Unorthodox: return {UNORTHODOX[diff]};
        case WaveMode::Dual: return {std::min(CLASSIC[diff], 3)};
        default: return {CLASSIC[diff]};
    }
}

// Courbe de difficulté : intro douce, montée, final à fond.
int intensityAt(int progress) {
    if (progress < 12) return 25 + progress * 2;
    if (progress < 85) return 50 + (progress - 12) * 30 / 73;
    return 100;
}

WaveMode pickMixedMode(Rng& rng, WaveMode previous, bool hasPrevious) {
    for (;;) {
        auto m = static_cast<WaveMode>(rng.range(0, 2));
        if (!hasPrevious || m != previous) return m;
    }
}

// ---------------------------------------------------------------------------
// 1. Trajectoire

class PathBuilder {
public:
    PathBuilder(WaveConfig const& cfg, Rng& rng, Plan& plan) : m_cfg(cfg), m_rng(rng), m_plan(plan) {}

    bool build();

private:
    // --- état ---
    WaveConfig const& m_cfg;
    Rng& m_rng;
    Plan& m_plan;
    int m_diff = 1;
    int m_H = 10;
    int m_y = 0;
    int m_k = 1;
    int m_speed = 1;
    int m_lastDir = -1;            // dernière direction diagonale
    Slide m_lastKind = Slide::Floor;
    Slide m_lastSlide = Slide::Floor;
    int m_travel = 0;              // lignes parcourues depuis la dernière glissade
    bool m_flipped = false;
    int64_t m_timeUs = 0;
    int64_t m_beatUs = 0;
    int64_t m_firstUs = 0;
    WaveMode m_cur = WaveMode::Classic;
    int m_intensity = 30;
    int m_tLow = 1;
    int m_tHigh = 1;
    bool m_randomShape = false;
    int m_pattern = -1;
    bool m_pendingSection = false;
    bool m_forceSection = false;
    bool m_pendingSpeedPortal = false;
    int m_lastSectionCol = -1000;
    int m_lo = 0;
    int m_hi = 10;
    bool m_portalsAllowed = false;
    // portail dual à poser sur la prochaine colonne
    int m_pendingDual = 0;
    int m_pendingDualX = 0;

    int cols() const { return static_cast<int>(m_plan.cols.size()); }
    int lminReg() const { return lminRegular(m_diff, m_speed); }

    void push(Column c) {
        c.k = c.k == 0 ? m_k : c.k;
        c.mode = m_cur;
        c.targetLow = m_tLow;
        c.targetHigh = m_tHigh;
        c.randomShape = m_randomShape;
        c.intensity = m_intensity;
        c.speed = m_speed;
        c.pattern = m_pattern;
        if (m_pendingSpeedPortal) {
            c.speedPortal = m_speed;
            m_pendingSpeedPortal = false;
        }
        if (m_pendingDual != 0) {
            c.dualPortal = m_pendingDual;
            c.dualPortalX = m_pendingDualX;
            m_pendingDual = 0;
        }
        if (m_pendingSection && (m_forceSection || cols() - m_lastSectionCol >= 20)) {
            c.sectionStart = true;
            m_lastSectionCol = cols();
        }
        m_pendingSection = false;
        m_forceSection = false;
        if (c.gravityPortal == 1) m_flipped = true;
        if (c.gravityPortal == 2) m_flipped = false;
        c.gravityFlipped = m_flipped;

        int64_t const t0 = m_timeUs;
        int64_t const t1 = t0 + COL_US[m_speed];
        if (m_beatUs > 0) {
            int64_t n = t0 <= m_firstUs ? 0 : (t0 - m_firstUs + m_beatUs - 1) / m_beatUs;
            if (m_firstUs + n * m_beatUs < t1) {
                c.beat = true;
                c.downbeat = n % 4 == 0;
            }
        }
        m_timeUs = t1;
        m_y += c.dy;
        m_plan.cols.push_back(c);
        m_plan.y.push_back(m_y);
    }

    void setTargets(WaveMode mode) {
        int gap = paramsFor(mode, m_diff).gap + (m_intensity < 40 && mode != WaveMode::Dual ? 1 : 0);
        if (mode == WaveMode::Unorthodox) {
            m_tLow = m_rng.range(1, std::max(1, gap - 1));
            m_tHigh = std::max(1, gap + m_rng.range(-1, 1) - m_tLow);
        } else {
            m_tLow = gap / 2;
            m_tHigh = gap - m_tLow;
        }
        if (mode == WaveMode::Dual) m_tHigh = std::max(2, m_tHigh);
        m_randomShape = mode == WaveMode::Unorthodox;
    }

    void setBounds(WaveMode mode) {
        int gap = paramsFor(mode, m_diff).gap;
        if (mode == WaveMode::Unorthodox) {
            m_lo = 1;
            m_hi = m_H - 1;
        } else {
            m_lo = gap / 2;
            m_hi = m_H - (gap - gap / 2);
        }
        m_portalsAllowed = mode == WaveMode::Unorthodox;
    }

    int room(int dir) const {
        int r = dir > 0 ? (m_hi - m_y) / m_k : (m_y - m_lo) / m_k;
        return std::max(0, r);
    }

    // Nombre de colonnes pour une durée voulue ; calé sur la grille de temps
    // (temps / subdiv) quand la synchro est active.
    int colsFor(int64_t durUs, int lmin, int subdiv) const {
        int64_t const col = COL_US[m_speed];
        if (m_beatUs > 0) {
            int64_t const grid = m_beatUs / std::max(1, subdiv);
            int64_t const target = m_timeUs + durUs;
            int64_t n = target <= m_firstUs ? 0 : (target - m_firstUs + grid / 2) / grid;
            int64_t g = m_firstUs + n * grid;
            int64_t const minEnd = m_timeUs + lmin * col - col / 2;
            while (g < minEnd) g += grid;
            int L = static_cast<int>((g - m_timeUs + col / 2) / col);
            return std::max(L, lmin);
        }
        return std::max(lmin, static_cast<int>((durUs + col / 2) / col));
    }

    // Segment diagonal. Renvoie false si impossible.
    bool emitDiag(int dirWanted, int L, int lmin) {
        int dir = dirWanted;
        if (room(dir) < lmin) {
            // Pas la place de changer de direction ici : on prolonge la
            // diagonale en cours (aucun changement d'input).
            if (m_lastKind == Slide::None && m_lastDir == -dir && room(-dir) >= 1) {
                dir = -dir;
                L = std::min(L, room(dir));
            } else {
                return false;
            }
        } else {
            L = std::min(L, room(dir));
        }
        if (L <= 0) return false;
        for (int i = 0; i < L; ++i) {
            Column c;
            c.dy = dir * m_k;
            push(c);
        }
        m_lastDir = dir;
        m_lastKind = Slide::None;
        m_travel += L * m_k;
        return true;
    }

    int nextDir() const {
        if (m_lastKind == Slide::Floor) return 1;
        if (m_lastKind == Slide::Ceiling) return -1;
        return -m_lastDir;
    }

    // Glissade. Renvoie false si elle n'est pas possible ici (l'appelant
    // remplace alors par une diagonale).
    bool emitSlide(Slide kind, int L, int lmin) {
        int const kAfterMax = m_portalsAllowed ? 2 : m_k;
        // Entrée : glissade au sol par une descente, au plafond par une montée.
        bool const entryOk = kind == Slide::Floor
                                 ? (m_lastKind == Slide::Floor || (m_lastKind == Slide::None && m_lastDir < 0))
                                 : (m_lastKind == Slide::Ceiling || (m_lastKind == Slide::None && m_lastDir > 0));
        if (!entryOk) {
            // Pont : un segment dans le bon sens, de durée minimale.
            int dir = kind == Slide::Floor ? -1 : 1;
            int yAfter = m_y + dir * lmin * m_k;
            if (room(dir) < lmin) return false;
            if (!slideRoomOk(kind, yAfter, lmin, kAfterMax)) return false;
            if (!emitDiag(dir, lmin, lmin)) return false;
        }
        if (!slideRoomOk(kind, m_y, lmin, kAfterMax)) return false;
        // Deux glissades opposées : au moins 2 lignes de diagonale entre elles.
        if (m_lastKind != kind && m_lastSlide != kind && m_travel < 2) return false;

        L = std::max(L, lmin);
        int portalAt = -1;
        int portalType = 0; // 1 taille, 2 gravité
        if (m_portalsAllowed) {
            if (L >= 3 && m_rng.chance(40)) {
                int kNew = 3 - m_k;
                // Il faut encore pouvoir sortir de la glissade avec la nouvelle pente.
                if (slideRoomOk(kind, m_y, lmin, kNew)) {
                    portalAt = L / 2;
                    portalType = 1;
                }
            } else if (L >= 2 * lmin && m_rng.chance(35)) {
                portalAt = L / 2;
                portalType = 2;
            }
        }
        for (int i = 0; i < L; ++i) {
            Column c;
            c.dy = 0;
            c.slide = kind;
            if (i == portalAt) {
                if (portalType == 1) {
                    c.sizePortal = m_k == 1 ? 1 : 2;
                    c.k = m_k;
                    m_k = 3 - m_k; // l'angle change pour la suite ; sans effet pendant la glissade
                } else {
                    c.gravityPortal = m_flipped ? 2 : 1;
                }
            }
            push(c);
        }
        m_lastKind = kind;
        m_lastSlide = kind;
        m_travel = 0;
        return true;
    }

    bool slideRoomOk(Slide kind, int y, int lmin, int kExit) const {
        if (kind == Slide::Floor) return y >= 0 && y + lmin * kExit <= m_hi && y <= m_H - 2;
        return y >= 2 && y - lmin * kExit >= m_lo && y <= m_H;
    }

    bool runPattern(PatternInstance const& inst, int stopCol);
    bool buildDual(int length);
};

bool PathBuilder::runPattern(PatternInstance const& inst, int stopCol) {
    int const scale100 = 100 + (100 - m_intensity) * 60 / 100;
    bool first = true;
    for (auto const& seg : inst.segs) {
        if (cols() >= stopCol) break;
        int const lmin = seg.spam ? lminSpam(m_diff, m_speed) : lminReg();
        int L;
        if (seg.spam) {
            int64_t unit = spamUs(m_diff);
            if (m_beatUs > 0) {
                // Rafale rythmique : la subdivision la plus fine qui respecte la fréquence max.
                int sub = 1;
                for (int s : {4, 2, 1}) {
                    if (m_beatUs / s * 100 >= unit * 97) {
                        sub = s;
                        break;
                    }
                }
                L = colsFor(m_beatUs / sub, lmin, sub);
            } else {
                L = lmin;
            }
        } else {
            int64_t dur = regularUs(m_diff) * seg.units10 / 10 * scale100 / 100;
            L = colsFor(dur, lmin, seg.subdiv);
        }

        if (m_pattern >= 0 && m_cur == WaveMode::Unorthodox && !first) setTargets(m_cur);

        if (seg.kind != SegKind::Diag) {
            Slide kind = seg.kind == SegKind::SlideFloor ? Slide::Floor : Slide::Ceiling;
            if (emitSlide(kind, L, lminReg())) {
                first = false;
                continue;
            }
            // Glissade impossible ici : diagonale de même durée.
        }
        int dir = nextDir();
        if (first && inst.towardRoom && m_lastKind == Slide::None) dir = room(1) >= room(-1) ? 1 : -1;
        if (!emitDiag(dir, L, lmin)) return false;
        first = false;
    }
    return true;
}

bool PathBuilder::build() {
    m_diff = std::clamp(m_cfg.difficulty, 0, 3);
    WaveMode const mode = m_cfg.mode;
    bool const mixed = mode == WaveMode::Mixed;
    bool const dual = mode == WaveMode::Dual;
    m_k = m_cfg.mini ? 2 : 1;
    m_speed = std::clamp(m_cfg.speed, 0, 4);
    int const length = std::max(m_cfg.length, 1);

    // Chanson et synchro.
    auto const& song = officialSong(m_plan.songID);
    m_plan.bpm = (m_cfg.musicSync && song.bpm > 0) ? song.bpm : 0;
    m_plan.firstBeatMs = m_plan.bpm > 0 ? song.firstBeatMs : 0;
    m_beatUs = m_plan.bpm > 0 ? 60000000LL / m_plan.bpm : 0;
    m_firstUs = m_plan.firstBeatMs * 1000LL;

    // Hauteur : il faut la place verticale pour le segment minimal le plus long.
    int lmaxReg = lminRegular(m_diff, m_speed);
    if (m_cfg.speedChanges) {
        for (int s = 0; s < 5; ++s) lmaxReg = std::max(lmaxReg, lminRegular(m_diff, s));
    }
    bool const mayChangeSize = mode == WaveMode::Unorthodox || mixed;
    int const kMax = mayChangeSize ? 2 : m_k;
    int maxGap = 0;
    for (int m = 0; m < 3; ++m) maxGap = std::max(maxGap, paramsFor(static_cast<WaveMode>(m), m_diff).gap + 1);

    m_cur = mixed ? pickMixedMode(m_rng, WaveMode::Classic, false) : mode;
    m_intensity = intensityAt(0);
    setTargets(m_cur);

    if (dual) {
        int const gap = paramsFor(WaveMode::Dual, m_diff).gap;
        int const lo = gap / 2;
        int y0 = std::max(7, lo + lmaxReg * m_k + 3);
        y0 = (y0 + m_k - 1) / m_k * m_k; // atteignable depuis 0 par pas de k
        m_H = 2 * y0;
        m_plan.height = m_H;
        m_plan.dual = true;
        m_plan.mirrorAxis2 = 2 * y0;
    } else {
        m_H = std::max({m_cfg.height, maxGap + 2 * kMax + 1, maxGap + lmaxReg * kMax + 2});
        m_plan.height = m_H;
    }
    setBounds(m_cur);

    auto& colsv = m_plan.cols;
    colsv.clear();
    m_plan.y.assign(1, 0);
    m_y = 0;

    // Zone d'entrée : glissade sur le sol du jeu.
    m_tLow = 0;
    m_tHigh = paramsFor(m_cur, m_diff).gap + 1;
    for (int j = 0; j < LEAD_IN; ++j) {
        Column c;
        c.slide = Slide::Floor;
        push(c);
    }
    m_lastKind = Slide::Floor;
    m_lastSlide = Slide::Floor;
    setTargets(m_cur);

    if (dual) {
        if (!buildDual(length)) return false;
    } else {
        int const startCol = cols();
        int const target = startCol + length;
        int sectionEnd = startCol + (mixed ? m_rng.range(30, 50) : 1 << 30);
        int prev = -1;
        int64_t lastBreathUs = m_timeUs;
        m_pendingSection = true;
        m_forceSection = true;
        while (cols() < target) {
            int const progress = (cols() - startCol) * 100 / length;
            m_intensity = intensityAt(progress);
            if (mixed && cols() >= sectionEnd) {
                m_cur = pickMixedMode(m_rng, m_cur, true);
                sectionEnd = cols() + m_rng.range(30, 50);
                m_pendingSection = true;
                m_forceSection = true;
                prev = -1;
            }
            setBounds(m_cur);
            bool const finale = progress >= 85;
            bool const forceBreath =
                !finale && m_timeUs - lastBreathUs > TIMINGS[m_diff].breathMs * 1000LL;
            PatternInstance inst = nextPattern(m_rng, m_cur, prev, m_intensity, true, forceBreath, finale);
            if (m_cfg.speedChanges && progress > 0 && m_rng.chance(15)) {
                int lo2 = std::max(0, m_speed - 1);
                int hi2 = std::min(4, m_speed + 1);
                int s = m_rng.range(lo2, hi2 - 1);
                if (s >= m_speed) ++s;
                m_speed = s;
                m_pendingSpeedPortal = true;
            }
            if (inst.marquant || prev == static_cast<int>(Pattern::Breath)) m_pendingSection = true;
            m_pattern = static_cast<int>(inst.type);
            setTargets(m_cur);
            if (!runPattern(inst, target + 40)) return false;
            if (inst.type == Pattern::Breath) lastBreathUs = m_timeUs;
            prev = static_cast<int>(inst.type);
        }
    }

    // Arrivée : entrer dans la glissade finale par une descente.
    m_pattern = -1;
    setBounds(dual ? WaveMode::Classic : m_cur);
    if (dual) m_lo = 0;
    if (!(m_lastKind == Slide::Floor || (m_lastKind == Slide::None && m_lastDir < 0))) {
        int const lmin = lminReg();
        int lo0 = m_lo;
        m_lo = 0;
        bool ok = emitDiag(-1, lmin, lmin);
        m_lo = lo0;
        if (!ok) return false;
    }
    if (m_y > m_H - 2) return false;

    m_tLow = 0;
    m_tHigh = paramsFor(m_cur, m_diff).gap;
    for (int j = 0; j < LEAD_OUT; ++j) {
        Column c;
        c.slide = Slide::Floor;
        // Toujours finir en gravité normale.
        if (j == LEAD_OUT / 2 - 1 && m_flipped) c.gravityPortal = 2;
        push(c);
    }
    return !m_flipped;
}

// Mode Dual.
//
// Hypothèse GD (à confirmer en jeu) : le portail dual jaune (286) fait
// apparaître un 2e joueur à la position du 1er, avec la gravité inversée ; les
// deux reçoivent le même input, donc leurs trajectoires sont symétriques par
// rapport à la hauteur où le portail est touché. Le portail bleu (287) retire
// le 2e joueur.
//
// Géométrie : le plan décrit le couloir du BAS ; le couloir du haut est son
// miroir par rapport à l'axe y0 (mirrorAxis2 = 2*y0). La wave monte jusqu'à
// l'axe, le portail est au sommet (la wave du bas redescend, celle du haut
// monte), un mur central (de C à 2*y0 - C) sépare les deux couloirs, puis la
// wave remonte à l'axe où le portail bleu fusionne les deux joueurs.
//
// Le portail doit être touché AU SOMMET : touché plus tôt ou plus tard, l'axe
// réel est plus bas que y0 et la wave du haut est décalée vers le mur. D'où :
//   - centre du portail décalé de +32 unités (≈ demi-largeur joueur 15 +
//     demi-largeur portail 17 ; 26 en mini) pour qu'il soit touché au sommet ;
//   - marge plafond >= 2 lignes dans la partie avec mur (tolère ~0,5 ligne d'erreur d'axe).
// Le portail de sortie est placé 15 unités AVANT le sommet : le toucher tôt ne
// gêne pas (la wave du bas continue seule).
bool PathBuilder::buildDual(int length) {
    int const y0 = m_plan.mirrorAxis2 / 2;
    int const gap = paramsFor(WaveMode::Dual, m_diff).gap;
    int const lmin = lminReg();
    int const open = std::max(lmin, (3 + m_k - 1) / m_k);

    // Montée jusqu'à l'axe (couloir simple).
    m_lo = 0;
    m_hi = y0;
    m_portalsAllowed = false;
    if (!emitDiag(1, y0 / m_k, std::min(lmin, y0 / m_k))) return false;
    if (m_y != y0) return false;

    // Portail dual au sommet + ouverture (descente sans mur central).
    int const p = cols();
    m_plan.dualStart = p;
    m_pendingDual = 1;
    m_pendingDualX = 30 * p + (m_k == 2 ? 26 : 32);
    m_lo = gap / 2;
    m_hi = y0 - 3;
    {
        int hiSave = m_hi;
        m_hi = y0;
        if (!emitDiag(-1, open, open)) return false;
        m_hi = hiSave;
    }
    if (m_y > y0 - 3) return false;
    m_plan.dualWallStart = cols();

    // Section dual : motifs sans glissade.
    int const startCol = cols();
    int const target = startCol + length;
    int prev = -1;
    int64_t lastBreathUs = m_timeUs;
    m_pendingSection = true;
    m_forceSection = true;
    while (cols() < target) {
        int const progress = (cols() - startCol) * 100 / length;
        m_intensity = intensityAt(progress);
        bool const finale = progress >= 85;
        bool const forceBreath = !finale && m_timeUs - lastBreathUs > TIMINGS[m_diff].breathMs * 1000LL;
        PatternInstance inst = nextPattern(m_rng, WaveMode::Dual, prev, m_intensity, false, forceBreath, finale);
        if (m_cfg.speedChanges && progress > 0 && m_rng.chance(15)) {
            int lo2 = std::max(0, m_speed - 1);
            int hi2 = std::min(4, m_speed + 1);
            int s = m_rng.range(lo2, hi2 - 1);
            if (s >= m_speed) ++s;
            m_speed = s;
            m_pendingSpeedPortal = true;
        }
        if (inst.marquant || prev == static_cast<int>(Pattern::Breath)) m_pendingSection = true;
        m_pattern = static_cast<int>(inst.type);
        setTargets(WaveMode::Dual);
        if (!runPattern(inst, target + 40)) return false;
        if (inst.type == Pattern::Breath) lastBreathUs = m_timeUs;
        prev = static_cast<int>(inst.type);
    }

    // Fermeture : remonter jusqu'à l'axe, en partant d'au moins max(lmin, 3 lignes) plus bas.
    m_pattern = -1;
    int const lminNow = lminReg();
    int const needRise = std::max(lminNow, (3 + m_k - 1) / m_k);
    if (!(m_lastKind == Slide::None && m_lastDir > 0)) {
        // On descendait : continuer à descendre si la montée finale serait trop courte.
        int const extra = needRise - (y0 - m_y) / m_k;
        if (extra > 0) {
            if (m_y - extra * m_k < 0) return false;
            int loSave = m_lo;
            m_lo = 0;
            bool ok = emitDiag(-1, extra, 1);
            m_lo = loSave;
            if (!ok) return false;
        }
    }
    {
        int const rise = (y0 - m_y) / m_k;
        if (rise <= 0 || m_y + rise * m_k != y0) return false;
        // Durée depuis le dernier changement : la montée elle-même doit durer >= lmin
        // si on vient de changer de sens.
        if (!(m_lastKind == Slide::None && m_lastDir > 0) && rise < lminNow) return false;
        int hiSave = m_hi;
        m_hi = y0;
        bool ok = emitDiag(1, rise, std::min(rise, lminNow));
        m_hi = hiSave;
        if (!ok) return false;
    }
    int const q = cols();
    // Fin du mur : dernière frontière où la wave est à au moins 3 lignes sous l'axe.
    int wallEnd = q;
    while (wallEnd > m_plan.dualWallStart && m_plan.y[wallEnd] > y0 - 3) --wallEnd;
    m_plan.dualWallEnd = wallEnd;
    m_plan.dualEnd = q;
    m_pendingDual = 2;
    m_pendingDualX = 30 * q - 15;

    // Après la fusion : redescendre jusqu'au sol (couloir simple).
    m_lo = 0;
    m_hi = m_H;
    int const lminAfter = lminReg();
    if (!emitDiag(-1, y0 / m_k, std::min(lminAfter, y0 / m_k))) return false;
    return m_y == 0;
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
