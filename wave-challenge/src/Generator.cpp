#include "Generator.hpp"
#include "LevelPlan.hpp"
#include "Patterns.hpp"
#include "Songs.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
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
// Données du dernier niveau généré, pour le harnais de test Linux.
struct Info {
    std::vector<int> y, F, C;
    std::vector<int> speed;   // vitesse par colonne
    std::vector<int> input;   // 1 = maintenu, 0 = relâché (input attendu par colonne)
    std::vector<int> spam;    // 1 si la colonne vient d'un motif de spam
    int bpm = 0;
    int dual = 0, axis2 = 0, dualStart = 0, dualEnd = 0, wallStart = 0, wallEnd = 0, height = 0;
    // Mode Rythme : instant visé de chaque virage (onset + décalage) et
    // colonne où il a été posé ; instant de début de chaque colonne.
    std::vector<long long> turnTargetUs;
    std::vector<int> turnCol;
    std::vector<long long> colStartUs;
    int relax = 0;
    std::vector<int> k;       // pente de la wave par colonne (1 normale, 2 mini)
    std::vector<int> sizePortal; // 0, 1 (vers mini), 2 (vers normale) par colonne
    std::vector<int> slide;   // 0 diagonale, 1 glissade au sol, 2 au plafond
};
Info g_last;
Info const& last() { return g_last; }
} // namespace wavegen_debug

namespace wavegen {

namespace {

constexpr int MAX_ATTEMPTS = 20;
// Hauteur max du couloir (max(C) - min(F)), en lignes : la zone visible en
// wave fait ~10,7 lignes, au-delà le gameplay sort de l'écran.
constexpr int MAX_HEIGHT = 10;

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

// Difficulté continue : « skill » S de 0 à 300 (0 = Facile, 100 = Normal,
// 200 = Difficile, 300 = Extrême). Les paramètres sont interpolés
// linéairement entre les paliers, en entiers (arrondi au plus proche) :
// aux valeurs exactes 0/100/200/300, on retrouve les tables à l'identique.
int lerpSkill(int const (&tab)[4], int S) {
    S = std::clamp(S, 0, 300);
    int const i = std::min(S / 100, 2);
    int const f = S - i * 100; // 0..100
    int const num = tab[i] * (100 - f) + tab[i + 1] * f;
    return num >= 0 ? (num + 50) / 100 : -((-num + 50) / 100);
}

// Gap imposé (cfg.gap = 2..8) : la clé de difficulté vaut GAP_KEY + gap au
// lieu du skill 0..300. Le timing est alors interpolé linéairement sur le gap :
// gap 8 -> 4,5 actions/s, 350 ms ; gap 2 -> 10,5 actions/s, 160 ms (rafales
// jusqu'à 11/s). Petit gap = virages plus rapprochés autorisés.
constexpr int GAP_KEY = 1000;
bool isGapKey(int key) { return key >= GAP_KEY; }
int gapOfKey(int key) { return std::clamp(key - GAP_KEY, 2, 8); }
// Skill équivalent (0..300) d'un gap, pour les seuils qui n'ont pas d'autre réglage.
int skillOfKey(int key) { return isGapKey(key) ? 50 * (8 - gapOfKey(key)) : key; }
int lerpGap(int at8, int at2, int key) {
    int const num = 8 - gapOfKey(key); // 0..6
    int const v = at8 * (6 - num) + at2 * num;
    return (v + 3) / 6;
}

Timing timingAt(int S) {
    if (isGapKey(S)) return {lerpGap(45, 105, S), lerpGap(350, 160, S), lerpGap(45, 110, S), lerpGap(10000, 18000, S)};
    int const f10[4] = {TIMINGS[0].f10, TIMINGS[1].f10, TIMINGS[2].f10, TIMINGS[3].f10};
    int const tr[4] = {TIMINGS[0].trMs, TIMINGS[1].trMs, TIMINGS[2].trMs, TIMINGS[3].trMs};
    int const sp[4] = {TIMINGS[0].spamF10, TIMINGS[1].spamF10, TIMINGS[2].spamF10, TIMINGS[3].spamF10};
    int const br[4] = {TIMINGS[0].breathMs, TIMINGS[1].breathMs, TIMINGS[2].breathMs, TIMINGS[3].breathMs};
    return {lerpSkill(f10, S), lerpSkill(tr, S), lerpSkill(sp, S), lerpSkill(br, S)};
}

int64_t regularUs(int S) {
    Timing const t = timingAt(S);
    return std::max<int64_t>(10000000 / t.f10, t.trMs * 1000LL);
}
int64_t spamUs(int S) { return 10000000 / timingAt(S).spamF10; }
int ceilDiv(int64_t a, int64_t b) { return static_cast<int>((a + b - 1) / b); }
int lminRegular(int diff, int speed) { return std::max(1, ceilDiv(regularUs(diff), COL_US[speed])); }
int lminSpam(int diff, int speed) { return std::max(1, ceilDiv(spamUs(diff), COL_US[speed])); }

struct ModeParams {
    int gap; // hauteur verticale visée du couloir (lignes)
};

ModeParams paramsFor(WaveMode mode, int S) {
    if (isGapKey(S)) return {gapOfKey(S)};
    static constexpr int CLASSIC[4] = {5, 4, 3, 2};
    static constexpr int SPAM[4] = {3, 3, 2, 2};
    static constexpr int UNORTHODOX[4] = {4, 3, 3, 2};
    switch (mode) {
        case WaveMode::Spam: return {lerpSkill(SPAM, S)};
        case WaveMode::Unorthodox: return {lerpSkill(UNORTHODOX, S)};
        case WaveMode::Dual: return {std::min(lerpSkill(CLASSIC, S), 3)};
        default: return {lerpSkill(CLASSIC, S)};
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

// Phase de la grille de temps d'une musique analysée : instant (dans le
// niveau) du premier onset fort, ramené dans [0, durée d'un temps).
int rhythmPhaseMs(RhythmAnalysis const& ra, int offsetMs) {
    if (ra.estimatedBpm <= 0) return 0;
    int const beatMs = 60000 / ra.estimatedBpm;
    for (auto const& o : ra.onsets) {
        if (o.strength >= 0.6f) {
            int const t = o.timeMs + offsetMs;
            return ((t % beatMs) + beatMs) % beatMs;
        }
    }
    return 0;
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
    int m_maxSpeed = 4;
    // Instant de début de chaque colonne (µs), pour caler les onsets.
    std::vector<int64_t> m_colT;

    int cols() const { return static_cast<int>(m_plan.cols.size()); }
    int lminReg() const { return lminRegular(m_diff, m_speed); }

    void push(Column c) {
        c.k = m_k;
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
        m_colT.push_back(t0);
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
        bool const fixedGap = isGapKey(m_diff);
        // Gap imposé : pas d'élargissement d'intro, hauteur visée = gap.
        int gap = paramsFor(mode, m_diff).gap + (!fixedGap && m_intensity < 40 && mode != WaveMode::Dual ? 1 : 0);
        if (mode == WaveMode::Unorthodox) {
            m_tLow = m_rng.range(1, std::max(1, gap - 1));
            // Largeur variable ; avec un gap imposé, jamais plus étroit que lui.
            m_tHigh = std::max(1, gap + (fixedGap ? m_rng.range(0, 1) : m_rng.range(-1, 1)) - m_tLow);
        } else {
            m_tLow = gap / 2;
            m_tHigh = gap - m_tLow;
        }
        if (mode == WaveMode::Dual) m_tHigh = std::max(2, m_tHigh);
        m_randomShape = mode == WaveMode::Unorthodox;
    }

    void setBounds(WaveMode mode) {
        // Bande de la wave : la hauteur étant plafonnée (écran), un grand gap
        // n'en mange pas plus que H - 4 lignes ; la bande garde >= 4 lignes et
        // le couloir est un peu pincé (soft) aux extrémités.
        int gap = std::min(paramsFor(mode, m_diff).gap, std::max(2, m_H - 4));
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
                // Sinon : diagonale jusqu'au bord de la bande, puis glissade
                // sur la surface atteinte pour le reste de la durée (même
                // input). Hauteur plafonnée : on réduit l'amplitude au lieu
                // d'agrandir le couloir.
                return emitDiagThenSlide(dir, std::max(L, lmin));
            }
        } else {
            // Segment bien plus long que la bande (hauteur plafonnée) : on
            // garde sa durée avec une glissade au bout plutôt que de le couper
            // (sinon les virages se resserrent quand la bande rétrécit).
            if (L >= 2 * room(dir) + 2 && emitDiagThenSlide(dir, L)) return true;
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

    // Segment de durée L (colonnes) qui ne tient pas en diagonale dans la
    // bande : r colonnes de diagonale jusqu'au bord, puis glissade (sol si on
    // descend, plafond si on monte). L'input ne change pas pendant le segment.
    bool emitDiagThenSlide(int dir, int L) {
        int const r = room(dir);
        if (r < 1 || r >= L) return false;
        Slide const kind = dir > 0 ? Slide::Ceiling : Slide::Floor;
        int const yEnd = m_y + dir * r * m_k;
        // Place pour la glissade et pour en repartir (au moins une colonne).
        if (!slideRoomOk(kind, yEnd, 1, m_k)) return false;
        // Deux glissades opposées : au moins 2 lignes de diagonale entre elles.
        if (m_lastSlide != kind && m_travel + r * m_k < 2) return false;
        for (int i = 0; i < r; ++i) {
            Column c;
            c.dy = dir * m_k;
            push(c);
        }
        for (int i = r; i < L; ++i) {
            Column c;
            c.slide = kind;
            push(c);
        }
        m_lastDir = dir;
        m_lastKind = kind;
        m_lastSlide = kind;
        m_travel = 0;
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
                // Il faut encore pouvoir sortir de la glissade avec la nouvelle
                // pente, et glisser encore >= 2 colonnes après le portail (pas de
                // virage juste dessus).
                if (L >= 4 && slideRoomOk(kind, m_y, lmin, kNew)) {
                    portalAt = std::max(1, std::min(L / 2, L - 3));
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
            bool sizeChange = false;
            if (i == portalAt) {
                if (portalType == 1) {
                    c.sizePortal = m_k == 1 ? 1 : 2;
                    sizeChange = true;
                } else {
                    c.gravityPortal = m_flipped ? 2 : 1;
                }
            }
            push(c);
            // L'angle change pour la suite ; sans effet pendant la glissade.
            if (sizeChange) m_k = 3 - m_k;
        }
        m_lastKind = kind;
        m_lastSlide = kind;
        m_travel = 0;
        return true;
    }

    // Portail de taille (cfg.sizeChanges) : courte glissade droite insérée
    // entre deux motifs, dans le prolongement du segment en cours (sol si la
    // wave descend, plafond si elle monte : pas de changement d'input). Le
    // portail est sur la 2e colonne : une colonne pour se poser avant, deux
    // pour finir de glisser après, donc jamais de virage sur le portail. La
    // suite repart avec la nouvelle pente ; il faut au moins une colonne de
    // place pour elle. Renvoie false (rien n'est émis) si c'est impossible ici.
    bool emitSizeSlide() {
        Slide const kind =
            (m_lastKind == Slide::Floor || (m_lastKind == Slide::None && m_lastDir < 0)) ? Slide::Floor : Slide::Ceiling;
        int const kNew = 3 - m_k;
        if (!slideRoomOk(kind, m_y, 1, kNew) || !slideRoomOk(kind, m_y, 1, m_k)) return false;
        if (m_lastKind != kind && m_lastSlide != kind && m_travel < 2) return false;
        constexpr int SIZE_SLIDE_LEN = 4;
        for (int i = 0; i < SIZE_SLIDE_LEN; ++i) {
            Column c;
            c.slide = kind;
            if (i == 1) c.sizePortal = m_k == 1 ? 1 : 2;
            push(c);
            if (i == 1) m_k = kNew;
        }
        m_lastKind = kind;
        m_lastSlide = kind;
        m_travel = 0;
        return true;
    }

    bool slideRoomOk(Slide kind, int y, int lmin, int kExit) const {
        // Dual : la wave du haut glisse sur la surface miroir ; le couloir
        // symétrique exige une glissade au sol sous l'axe, au plafond au-dessus.
        // Il faut aussi que le couloir puisse s'ouvrir quand la wave en repart
        // (le sol ne bouge que si la wave est à >= 1 ligne de lui ET de son
        // miroir) : 2y <= A2 - k - 1 au sol, 2y >= A2 + k + 1 au plafond.
        int const A2 = m_plan.dual ? m_H : -1;
        if (kind == Slide::Floor)
            return y >= 0 && y + lmin * kExit <= m_hi && y <= m_H - 2 && (A2 < 0 || 2 * y <= A2 - kExit - 1);
        return y >= 2 && y - lmin * kExit >= m_lo && y <= m_H && (A2 < 0 || 2 * y >= A2 + kExit + 1);
    }

    bool runPattern(PatternInstance const& inst, int stopCol);
    bool buildDual(int length);
    bool buildRhythm(int length);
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
    // m_diff = skill continu 0..300 (paliers : difficulté × 100).
    // Gap imposé (2..8) : clé GAP_KEY + gap, difficulty et skill ignorés.
    m_diff = m_cfg.gap > 0 ? GAP_KEY + std::clamp(m_cfg.gap, 2, 8)
             : m_cfg.skill >= 0 ? std::clamp(m_cfg.skill, 0, 300) : std::clamp(m_cfg.difficulty, 0, 3) * 100;
    WaveMode const mode = m_cfg.mode;
    bool const mixed = mode == WaveMode::Mixed;
    bool const dual = mode == WaveMode::Dual;
    m_k = m_cfg.mini ? 2 : 1;
    m_speed = std::clamp(m_cfg.speed, 0, 4);
    int const length = std::max(m_cfg.length, 1);

    // Chanson et synchro. Musique custom : tempo et phase viennent de
    // l'analyse rythmique si elle existe, sinon pas de synchro.
    auto const& song = officialSong(m_plan.songID);
    RhythmAnalysis const* ra = (m_cfg.rhythm && m_cfg.rhythm->valid()) ? m_cfg.rhythm : nullptr;
    if (m_cfg.customSongID > 0 || mode == WaveMode::Rhythm) {
        m_plan.bpm = 0;
        m_plan.firstBeatMs = 0;
        if (ra && ra->estimatedBpm > 0 && (m_cfg.musicSync || mode == WaveMode::Rhythm)) {
            m_plan.bpm = ra->estimatedBpm;
            m_plan.firstBeatMs = rhythmPhaseMs(*ra, m_cfg.rhythmOffsetMs);
        } else if (m_cfg.customSongID <= 0 && m_cfg.musicSync && song.bpm > 0) {
            m_plan.bpm = song.bpm;
            m_plan.firstBeatMs = song.firstBeatMs;
        }
    } else {
        m_plan.bpm = (m_cfg.musicSync && song.bpm > 0) ? song.bpm : 0;
        m_plan.firstBeatMs = m_plan.bpm > 0 ? song.firstBeatMs : 0;
    }
    // Mode Rythme : les temps (beat/downbeat) viennent des onsets, pas d'une grille.
    m_beatUs = (m_plan.bpm > 0 && mode != WaveMode::Rhythm) ? 60000000LL / m_plan.bpm : 0;
    m_firstUs = m_plan.firstBeatMs * 1000LL;

    // Hauteur : il faut la place verticale pour le segment minimal le plus long.
    int lmaxReg = lminRegular(m_diff, m_speed);
    if (m_cfg.speedChanges) {
        for (int s = 0; s < 5; ++s) lmaxReg = std::max(lmaxReg, lminRegular(m_diff, s));
    }
    bool const mayChangeSize = mode == WaveMode::Unorthodox || mixed || m_cfg.sizeChanges;
    int const kMax = mayChangeSize ? 2 : m_k;
    int maxGap = 0;
    for (int m = 0; m < 3; ++m) maxGap = std::max(maxGap, paramsFor(static_cast<WaveMode>(m), m_diff).gap + 1);

    m_cur = mixed ? pickMixedMode(m_rng, WaveMode::Classic, false) : mode;
    m_intensity = intensityAt(0);
    setTargets(m_cur);

    if (dual) {
        // Couloir symétrique de 10 lignes au plus (visible en entier à l'écran),
        // axe à y0 = 5. Bande de la wave : [1, 9], soit 8 lignes (6 utiles en
        // mini, hauteurs paires). Vitesse plafonnée pour que le segment minimal
        // tienne dans la bande.
        int const y0 = 5;
        int const band = m_k == 1 ? 8 : 6;
        m_maxSpeed = -1;
        for (int s = 0; s <= m_speed; ++s) {
            if (lminRegular(m_diff, s) * m_k <= band) m_maxSpeed = s;
        }
        if (m_maxSpeed < 0) return false;
        m_speed = std::min(m_speed, m_maxSpeed);
        if (!m_cfg.speedChanges) m_maxSpeed = m_speed;
        else {
            for (int s = m_speed; s < 5; ++s) {
                if (lminRegular(m_diff, s) * m_k <= band) m_maxSpeed = s;
            }
        }
        m_H = 2 * y0;
        m_plan.height = m_H;
        m_plan.dual = true;
        m_plan.mirrorAxis2 = 2 * y0;
    } else {
        // Relevée si besoin, mais jamais au-dessus de MAX_HEIGHT (zone visible
        // de la wave : ~10,7 lignes). Un segment minimal trop long pour la
        // bande devient diagonale + glissade (emitDiagThenSlide).
        m_H = std::min(MAX_HEIGHT, std::max({m_cfg.height, maxGap + 2 * kMax + 1, maxGap + lmaxReg * kMax + 2}));
        m_plan.height = m_H;
    }
    setBounds(m_cur);

    auto& colsv = m_plan.cols;
    colsv.clear();
    m_plan.y.assign(1, 0);
    m_y = 0;

    // Zone d'entrée : glissade sur le sol du jeu.
    m_tLow = 0;
    m_tHigh = paramsFor(m_cur, m_diff).gap + (isGapKey(m_diff) ? 0 : 1);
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
    } else if (mode == WaveMode::Rhythm) {
        if (!buildRhythm(length)) return false;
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
                !finale && m_timeUs - lastBreathUs > timingAt(m_diff).breathMs * 1000LL;
            PatternInstance inst = nextPattern(m_rng, m_cur, prev, m_intensity, true, forceBreath, finale);
            if (m_cfg.speedChanges && progress > 0 && m_rng.chance(15)) {
                int lo2 = std::max(0, m_speed - 1);
                int hi2 = std::min(4, m_speed + 1);
                int s = m_rng.range(lo2, hi2 - 1);
                if (s >= m_speed) ++s;
                m_speed = s;
                m_pendingSpeedPortal = true;
            }
            if (m_cfg.sizeChanges && progress > 0 && m_rng.chance(15)) {
                setTargets(m_cur);
                emitSizeSlide();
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
    if (dual) {
        // Glissade de sortie sous l'axe (le sol y est le bas du couloir symétrique).
        int const y0 = m_plan.mirrorAxis2 / 2;
        while (m_y > y0 - 1) {
            if (!emitDiag(-1, 1, 1)) return false;
        }
    }

    m_tLow = 0;
    m_tHigh = paramsFor(m_cur, m_diff).gap;
    for (int j = 0; j < LEAD_OUT; ++j) {
        Column c;
        c.slide = Slide::Floor;
        // Toujours finir en gravité normale.
        if (j == LEAD_OUT / 2 - 1 && m_flipped) c.gravityPortal = 2;
        if (dual && j == LEAD_OUT / 2 - 1) {
            m_plan.dualEnd = cols();
            c.dualPortal = 2;
            c.dualPortalX = 30 * cols() + 15;
        }
        push(c);
    }
    return !m_flipped;
}

// Mode Dual.
//
// Hypothèse GD (à confirmer en jeu) : le portail dual jaune (286) fait
// apparaître un 2e joueur à la position du 1er, avec la gravité inversée ; les
// deux reçoivent le même input, donc tant qu'aucun ne touche rien, leurs
// trajectoires sont symétriques. Le portail bleu (287) retire le 2e joueur.
//
// Géométrie : couloir PARTAGÉ symétrique par rapport à l'axe y0
// (mirrorAxis2 = 2*y0) : sur [dualStart, dualEnd], C = 2*y0 - F. Le couloir du
// haut (miroir du couloir du bas) est donc le MÊME couloir : pas de mur central,
// les deux waves se croisent librement. Pourquoi pas de mur :
//   - l'écran de GD montre ~10,7 lignes de haut ; avec un mur, les deux waves
//     seraient trop loin l'une de l'autre pour rester visibles ensemble ;
//   - l'axe réel est la hauteur du 2e joueur à son apparition : il dépend de
//     l'endroit exact où le joueur touche le portail. On l'élimine :
// Synchronisation exacte : le portail est posé dans un tunnel plat (sol F=0,
// plafond 2*y0) assez long pour que la wave du haut le traverse entièrement
// (2*y0/k colonnes). Quoi que fasse le joueur, les deux waves finissent collées
// l'une au sol, l'autre au plafond : leurs hauteurs sont alors symétriques par
// rapport à y0, exactement. Ensuite, le couloir étant symétrique, toute
// collision (glissade) est symétrique aussi : la symétrie se conserve.
// Sortie : portail bleu au milieu de la glissade finale au sol (la wave du bas
// y est collée au sol, donc le touche à coup sûr).
bool PathBuilder::buildDual(int length) {
    int const y0 = m_plan.mirrorAxis2 / 2;
    m_portalsAllowed = false;

    // Tunnel d'entrée : la glissade d'entrée continue, portail en colonne 1.
    m_plan.dualStart = 1;
    m_plan.cols[1].dualPortal = 1;
    m_plan.cols[1].dualPortalX = 30 * 1 + 15;
    int const tunnel = 2 * y0 / m_k + 3 - (LEAD_IN - 2);
    for (int j = 0; j < tunnel; ++j) {
        Column c;
        c.slide = Slide::Floor;
        push(c);
    }

    // Section dual : motifs, la wave reste dans la bande [y0-4, y0+4].
    m_lo = y0 - 4;
    m_hi = y0 + 4;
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
        bool const forceBreath = !finale && m_timeUs - lastBreathUs > timingAt(m_diff).breathMs * 1000LL;
        PatternInstance inst = nextPattern(m_rng, WaveMode::Dual, prev, m_intensity, true, forceBreath, finale);
        if (m_cfg.speedChanges && progress > 0 && m_rng.chance(15)) {
            int lo2 = std::max(0, m_speed - 1);
            int hi2 = std::min(m_maxSpeed, m_speed + 1);
            if (hi2 > lo2) {
                int s = m_rng.range(lo2, hi2 - 1);
                if (s >= m_speed) ++s;
                m_speed = s;
                m_pendingSpeedPortal = true;
            }
        }
        if (m_cfg.sizeChanges && progress > 0 && m_rng.chance(15)) {
            setTargets(WaveMode::Dual);
            emitSizeSlide();
        }
        if (inst.marquant || prev == static_cast<int>(Pattern::Breath)) m_pendingSection = true;
        m_pattern = static_cast<int>(inst.type);
        setTargets(WaveMode::Dual);
        if (!runPattern(inst, target + 40)) return false;
        if (inst.type == Pattern::Breath) lastBreathUs = m_timeUs;
        prev = static_cast<int>(inst.type);
    }
    // La suite (descente puis glissade de sortie avec le portail bleu) est
    // faite par build() ; la glissade finale doit être sous l'axe.
    return true;
}

// Mode Rythme : un virage (changement d'input) par onset retenu.
//
// Temps : la musique démarre avec le niveau, donc l'instant d'une colonne est
// la somme des durées des colonnes précédentes (vitesse colonne par colonne).
// Un onset à t (ms, dans la chanson) donne un virage visé à
// T = (t + rhythmOffsetMs) ms ; il est posé au début de la première colonne
// dont le début atteint T - demi-colonne : erreur <= une demi-colonne.
//
// Sélection (gloutonne, des plus forts aux plus faibles) : seuil de force par
// difficulté et par bande, écart minimal entre deux virages retenus
// = L_min colonnes à la vitesse du moment (si T_b - T_a >= L_min colonnes,
// les colonnes de virage, ceil((T - demi-colonne) / colonne), sont aussi
// espacées d'au moins L_min) ; L_min « spam » à l'intérieur d'une
// rafale régulière détectée (>= 4 onsets à intervalles égaux à ±15 %),
// L_min normal ailleurs.
bool PathBuilder::buildRhythm(int length) {
    RhythmAnalysis const* ra = m_cfg.rhythm;
    if (!ra || !ra->valid()) return false;
    int const relax = std::clamp(m_plan.rhythmRelax, 0, 3);
    int64_t const offUs = static_cast<int64_t>(m_cfg.rhythmOffsetMs) * 1000;

    m_portalsAllowed = false;
    // Bande de la wave : tout le niveau. Bas à 0 (comme la glissade d'entrée) :
    // toutes les glissades au sol sont à la même hauteur, sinon une glissade à
    // y=1 juste après une montée d'une colonne depuis y=0 serait impossible
    // (le sol devrait monter sous la wave sans marge).
    m_lo = 0;
    m_hi = m_H - 1;
    m_pattern = static_cast<int>(Pattern::Zigzag);

    int const startCol = cols();
    int const stopCol = startCol + length;

    // Changements de vitesse aux débuts de section (calculés d'avance : la
    // sélection des onsets dépend de la vitesse au moment de chaque virage).
    struct SpeedAt {
        int64_t t;
        int speed;
    };
    std::vector<SpeedAt> sched{{0, m_speed}};
    std::vector<int64_t> sectionUs;
    for (int ms : ra->sectionStartsMs) {
        int64_t const t = static_cast<int64_t>(ms) * 1000 + offUs;
        if (t <= m_timeUs) continue;
        sectionUs.push_back(t);
        if (m_cfg.speedChanges) {
            int const cur = sched.back().speed;
            int const lo2 = std::max(0, cur - 1), hi2 = std::min(4, cur + 1);
            int sp = m_rng.range(lo2, hi2 - 1);
            if (sp >= cur) ++sp;
            sched.push_back({t, sp});
        }
    }
    auto speedAt = [&](int64_t t) {
        int sp = sched.front().speed;
        for (auto const& e : sched) {
            if (e.t <= t) sp = e.speed;
        }
        return sp;
    };

    // Fin : fin de la chanson, plafonnée par la longueur demandée (en colonnes).
    int64_t const songEndUs = static_cast<int64_t>(ra->durationMs) * 1000 + offUs;
    int64_t capUs = m_timeUs;
    for (int j = 0; j < length; ++j) capUs += COL_US[speedAt(capUs)];
    int64_t const endUs = std::min(songEndUs, capUs);

    // Premier virage possible : après la zone d'entrée et un segment minimal.
    int64_t const firstUs = m_timeUs + lminRegular(m_diff, m_speed) * COL_US[m_speed];

    // --- Candidats ---
    // Assouplissement (essais successifs) : seuils divisés par 2, puis nuls,
    // puis couloir élargi d'une ligne. Utile quand un passage calme ne
    // contient aucun onset assez fort (sinon pas assez de virages).
    static constexpr float RELAX_SCALE[4] = {1.f, 0.5f, 0.f, 0.f};
    // Seuils de force par bande (millièmes), par palier : Facile = temps forts,
    // surtout graves ; Extrême = presque tout, charleston compris. Interpolés
    // selon le skill.
    static constexpr int THRESH_MILLI[3][4] = {
        {350, 250, 150, 60}, // graves
        {700, 350, 200, 80}, // médiums
        {900, 600, 300, 100}, // aigus
    };
    float const thresh[3] = {
        static_cast<float>(lerpSkill(THRESH_MILLI[0], skillOfKey(m_diff))) / 1000.f,
        static_cast<float>(lerpSkill(THRESH_MILLI[1], skillOfKey(m_diff))) / 1000.f,
        static_cast<float>(lerpSkill(THRESH_MILLI[2], skillOfKey(m_diff))) / 1000.f,
    };
    struct Cand {
        int64_t t;
        float s;
        int band;
        int run; // -1 hors rafale, sinon numéro de rafale
    };
    std::vector<Cand> cand;
    for (auto const& o : ra->onsets) {
        int64_t const t = static_cast<int64_t>(o.timeMs) * 1000 + offUs;
        if (t < firstUs || t > endUs - COL_US[speedAt(t)]) continue;
        int const band = std::min<int>(o.band, 2);
        float const thr = thresh[band] * RELAX_SCALE[relax];
        if (o.strength < thr) continue;
        cand.push_back({t, o.strength, band, -1});
    }
    if (cand.empty()) return false;

    auto regGapUs = [&](int64_t t) {
        int const sp = speedAt(t);
        return lminRegular(m_diff, sp) * COL_US[sp];
    };
    auto spamGapUs = [&](int64_t t) {
        int const sp = speedAt(t);
        return lminSpam(m_diff, sp) * COL_US[sp];
    };

    // Rafales régulières (charleston, roulements) : intervalles courts et égaux.
    {
        int const n = static_cast<int>(cand.size());
        int runId = 0;
        int i = 0;
        while (i + 1 < n) {
            int j = i + 1;
            int64_t prevD = cand[j].t - cand[i].t;
            if (prevD >= regGapUs(cand[i].t)) {
                ++i;
                continue;
            }
            while (j + 1 < n) {
                int64_t const d = cand[j + 1].t - cand[j].t;
                if (d >= regGapUs(cand[j].t) || std::abs(d - prevD) * 100 > prevD * 15) break;
                prevD = d;
                ++j;
            }
            if (j - i + 1 >= 4) {
                for (int q = i; q <= j; ++q) cand[q].run = runId;
                ++runId;
            }
            i = j;
        }
    }

    // Sélection gloutonne par force décroissante.
    std::vector<int> order(cand.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return cand[a].s > cand[b].s; });
    std::vector<char> taken(cand.size(), 0);
    auto gapOk = [&](Cand const& a, Cand const& b) { // a avant b
        bool const burst = a.run >= 0 && a.run == b.run;
        int64_t const need = burst ? std::max(spamGapUs(a.t), spamGapUs(b.t))
                                   : std::max(regGapUs(a.t), regGapUs(b.t));
        return b.t - a.t >= need;
    };
    for (int idx : order) {
        Cand const& c = cand[idx];
        bool ok = true;
        for (int q = idx - 1; q >= 0 && ok; --q) {
            if (taken[q]) {
                ok = gapOk(cand[q], c);
                break;
            }
        }
        for (int q = idx + 1; q < static_cast<int>(cand.size()) && ok; ++q) {
            if (taken[q]) {
                ok = gapOk(c, cand[q]);
                break;
            }
        }
        if (ok) taken[idx] = 1;
    }
    std::vector<Cand> turns;
    for (size_t i = 0; i < cand.size(); ++i) {
        if (taken[i]) turns.push_back(cand[i]);
    }
    if (turns.size() < 2) return false;

    // --- Émission ---
    auto energyAt = [&](int64_t tUs) {
        if (ra->energy.empty() || ra->hopMs <= 0) return 0.5f;
        int64_t const ms = (tUs - offUs) / 1000;
        int64_t idx = ms / ra->hopMs;
        idx = std::clamp<int64_t>(idx, 0, static_cast<int64_t>(ra->energy.size()) - 1);
        return std::clamp(ra->energy[static_cast<size_t>(idx)], 0.f, 1.f);
    };
    int const baseGap = paramsFor(WaveMode::Classic, m_diff).gap;
    size_t nextSection = 0;
    size_t nextSpeed = 1;
    // Lissage de l'énergie sur ~0,5 s pour que le couloir ne tremble pas.
    auto updateState = [&]() {
        while (nextSection < sectionUs.size() && sectionUs[nextSection] <= m_timeUs) {
            m_pendingSection = true;
            m_forceSection = true;
            ++nextSection;
        }
        while (nextSpeed < sched.size() && sched[nextSpeed].t <= m_timeUs) {
            if (sched[nextSpeed].speed != m_speed) {
                m_speed = sched[nextSpeed].speed;
                m_pendingSpeedPortal = true;
            }
            ++nextSpeed;
        }
        float e = 0;
        for (int d = -2; d <= 2; ++d) e += energyAt(m_timeUs + d * 125000);
        e /= 5;
        m_intensity = static_cast<int>(e * 100 + 0.5f);
        // Énergie haute : couloir plus serré ; basse : plus large. Dernier
        // niveau d'assouplissement : une ligne de plus partout.
        // Gap imposé : pas de modulation par l'énergie.
        int gap = isGapKey(m_diff) ? baseGap : baseGap + (e < 0.35f ? 1 : 0) - (e > 0.8f ? 1 : 0);
        gap = std::max(2, gap) + (relax >= 3 ? 1 : 0);
        m_tLow = gap / 2;
        m_tHigh = gap - m_tLow;
    };

    // État : direction en cours et glissade éventuelle. On part de la
    // glissade d'entrée au sol.
    Slide sliding = Slide::Floor;
    int dir = -1;
    int segStart = startCol;
    int64_t segStartUs = m_timeUs;
    bool segSpam = false;
    // Portails de taille (cfg.sizeChanges) : posés dans une glissade déjà
    // commencée (>= 1 colonne), avec >= 2 colonnes de glissade avant le
    // virage suivant ; au plus un par segment.
    int slideRun = 0;
    bool sizeDone = false;
    auto emitOne = [&](bool portalOk) {
        updateState();
        m_pattern = segSpam ? static_cast<int>(Pattern::SpamBurst) : static_cast<int>(Pattern::Zigzag);
        Column c;
        if (sliding == Slide::None && room(dir) >= 1) {
            c.dy = dir * m_k;
            push(c);
            m_lastDir = dir;
            m_lastKind = Slide::None;
            m_travel += m_k;
            return;
        }
        // Plus de place : la wave glisse sur la surface qu'elle vient d'atteindre
        // (aucun changement d'input).
        if (sliding == Slide::None) sliding = dir < 0 ? Slide::Floor : Slide::Ceiling;
        c.slide = sliding;
        bool sizeChange = false;
        if (portalOk && slideRun >= 1 && !sizeDone && slideRoomOk(sliding, m_y, 1, 3 - m_k) && m_rng.chance(35)) {
            c.sizePortal = m_k == 1 ? 1 : 2;
            sizeChange = true;
            sizeDone = true;
        }
        push(c);
        ++slideRun;
        if (sizeChange) m_k = 3 - m_k;
        if (m_lastKind != sliding) m_travel = 0;
        m_lastKind = sliding;
        m_lastSlide = sliding;
    };

    auto& dbgT = wavegen_debug::g_last.turnTargetUs;
    auto& dbgC = wavegen_debug::g_last.turnCol;
    dbgT.clear();
    dbgC.clear();
    int placed = 0;
    for (size_t i = 0; i <= turns.size(); ++i) {
        bool const last = i == turns.size();
        int64_t const T = last ? endUs : turns[i].t;
        // Durée minimale du segment en cours, en temps (sécurité : la
        // sélection la garantit déjà à vitesse constante).
        int64_t const needUs = segSpam ? spamUs(m_diff) : regularUs(m_diff);
        while (cols() < stopCol + 40) {
            updateState(); // vitesse de la PROCHAINE colonne avant de tester l'arrivée
            int64_t const half = COL_US[m_speed] / 2;
            bool const longEnough = m_timeUs - segStartUs >= needUs || segStart == startCol;
            if (m_timeUs + half >= T && longEnough) break;
            if (cols() >= stopCol && longEnough) break;
            bool const portalOk = m_cfg.sizeChanges && segStart != startCol && T - m_timeUs >= 3 * COL_US[m_speed];
            emitOne(portalOk);
        }
        if (last || cols() >= stopCol) break;
        // Virage.
        if (sliding == Slide::Floor) dir = 1;
        else if (sliding == Slide::Ceiling) dir = -1;
        else dir = -dir;
        sliding = Slide::None;
        slideRun = 0;
        sizeDone = false;
        segStart = cols();
        segStartUs = m_timeUs;
        segSpam = turns[i].run >= 0 && i + 1 < turns.size() && turns[i + 1].run == turns[i].run;
        dbgT.push_back(static_cast<long long>(T));
        dbgC.push_back(cols());
        ++placed;
    }
    m_plan.rhythmTurns = placed;

    // Temps (pulsations du rendu) : chaque virage ; temps fort si onset fort.
    for (size_t i = 0; i < dbgC.size(); ++i) {
        int const j = dbgC[i];
        if (j < cols()) {
            m_plan.cols[j].beat = true;
            m_plan.cols[j].downbeat = turns[i].s >= 0.75f;
        }
    }
    m_pattern = -1;
    return placed >= 2;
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

    // Dual : à partir de dualStart, couloir symétrique C = A2 - F. Le sol doit
    // donc laisser passer la wave et son miroir A2 - y.
    int const A2 = plan.mirrorAxis2;
    auto sym = [&](int i) { return plan.dual && i >= plan.dualStart; };

    // --- Sol ---
    std::vector<int> lo(N + 1), hi(N + 1);
    for (int i = 0; i <= N; ++i) {
        lo[i] = 0;
        hi[i] = std::min({y[i], H - 2});
        if (sym(i)) hi[i] = std::min({hi[i], A2 - y[i], A2 / 2 - 1});
        if (slideAt(i, Slide::Ceiling)) {
            hi[i] = std::min(hi[i], y[i] - 2);
            if (sym(i)) {
                // Plafond collé à la wave : sol imposé par la symétrie.
                if (A2 - y[i] < lo[i] || A2 - y[i] > hi[i]) return false;
                lo[i] = hi[i] = A2 - y[i];
            }
        }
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
        if (sym(j) && (cols[j].slide == Slide::Ceiling || A2 - f0 - y[j] < 1 || A2 - f1 - y[j + 1] < 1))
            return false;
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
        if (sym(i)) lo[i] = hi[i] = A2 - F[i];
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
        if (c.sizePortal != 0 && c.slide == Slide::None) return false;
        if (c.gravityPortal != 0 && c.slide == Slide::None) return false;
    }
    if (!plan.cols.empty() && plan.cols.back().gravityFlipped) return false;
    if (plan.dual) {
        int const A2 = plan.mirrorAxis2;
        if (A2 <= 0 || plan.height != A2) return false;
        int const p = plan.dualStart, q = plan.dualEnd;
        if (!(0 < p && p < q && q < N)) return false;
        if (plan.cols[p].dualPortal != 1 || plan.cols[q].dualPortal != 2) return false;
        // Couloir symétrique jusqu'au bout.
        for (int i = p; i <= N; ++i) {
            if (C[i] != A2 - F[i]) return false;
        }
        // Tunnel de synchronisation : glissade au sol, plafond à A2, assez
        // longue pour que la wave du haut atteigne le plafond.
        int const k = plan.cols[p].k;
        int const need = A2 / k + 2;
        if (p + need > N) return false;
        for (int j = p; j <= p + need; ++j) {
            if (plan.cols[j].slide != Slide::Floor || F[j] != 0) return false;
        }
        // Sortie : glissade au sol sous l'axe.
        if (plan.cols[q].slide != Slide::Floor || 2 * y[q] >= A2) return false;
        for (int j = p; j <= q; ++j) {
            auto const& c = plan.cols[j];
            // Portails de taille admis (en glissade, vérifié plus haut) : les
            // deux waves, en miroir, touchent chacune leur portail (placePortal).
            if (c.gravityPortal) return false;
            if (j != p && j != q && c.dualPortal) return false;
        }
    }
    return true;
}

} // namespace

bool validate(Plan const& plan) { return validateImpl(plan); }

bool buildPlan(WaveConfig const& cfg, Rng& rng, Plan& plan) {
    // Chanson : imposée, sinon tirée parmi celles au tempo connu (synchro
    // active) ou parmi toutes.
    if (cfg.customSongID > 0) {
        // Musique custom (Newgrounds) : kA1 reste 0, l'ID custom est posé par
        // le code Geode à partir de WaveLevel::customSongID.
        plan.songID = 0;
    } else if (cfg.songID >= 0) {
        plan.songID = std::clamp(cfg.songID, 0, OFFICIAL_SONG_COUNT - 1);
    } else if (cfg.musicSync) {
        int known[OFFICIAL_SONG_COUNT];
        int n = 0;
        for (int i = 0; i < OFFICIAL_SONG_COUNT; ++i) {
            if (officialSong(i).bpm > 0) known[n++] = i;
        }
        plan.songID = n > 0 ? known[rng.range(0, n - 1)] : rng.range(0, OFFICIAL_SONG_COUNT - 1);
    } else {
        plan.songID = rng.range(0, OFFICIAL_SONG_COUNT - 1);
    }
    PathBuilder builder(cfg, rng, plan);
    if (!builder.build()) return false;
    if (!buildSurfaces(rng, plan)) return false;
    return validate(plan);
}

} // namespace wavegen

using namespace wavegen;

namespace {

bool tryGenerate(WaveConfig const& cfg, uint32_t attemptSeed, int rhythmRelax, WaveLevel& out) {
    Rng rng(attemptSeed);
    Plan plan;
    plan.rhythmRelax = rhythmRelax;
    if (!buildPlan(cfg, rng, plan)) return false;
    out = WaveLevel{};
    renderLevel(cfg, plan, rng, out);
    out.songID = plan.songID;
    if (cfg.customSongID > 0) {
        out.customSongID = cfg.customSongID;
        out.songName = "Musique custom #" + std::to_string(cfg.customSongID);
    } else {
        out.songName = officialSong(plan.songID).name;
    }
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
    {
        auto& d = wavegen_debug::g_last;
        auto turnT = std::move(d.turnTargetUs);
        auto turnC = std::move(d.turnCol);
        d = {};
        if (cfg.mode == WaveMode::Rhythm) {
            d.turnTargetUs = std::move(turnT);
            d.turnCol = std::move(turnC);
        }
        d.relax = plan.rhythmRelax;
        d.y = plan.y;
        d.F = plan.F;
        d.C = plan.C;
        long long tUs = 0;
        for (auto const& c : plan.cols) {
            d.colStartUs.push_back(tUs);
            tUs += COL_US[std::clamp(c.speed, 0, 4)];
            d.speed.push_back(c.speed);
            bool up = c.dy > 0 || (c.dy == 0 && c.slide == Slide::Ceiling);
            d.input.push_back((up != c.gravityFlipped) ? 1 : 0);
            d.spam.push_back(c.pattern == 7 ? 1 : 0);
            d.k.push_back(c.k);
            d.sizePortal.push_back(c.sizePortal);
            d.slide.push_back(static_cast<int>(c.slide));
        }
        d.bpm = plan.bpm;
        d.dual = plan.dual;
        d.axis2 = plan.mirrorAxis2;
        d.dualStart = plan.dualStart;
        d.dualEnd = plan.dualEnd;
        d.wallStart = plan.dualWallStart;
        d.wallEnd = plan.dualWallEnd;
        d.height = plan.height;
    }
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
        case WaveMode::Rhythm: return "Rythme";
        default: return "Classique";
    }
}

char const* waveModeDescription(WaveMode mode) {
    switch (mode) {
        case WaveMode::Spam: return "Changements de direction très rapprochés dans un couloir serré.";
        case WaveMode::Unorthodox:
            return "Glissades, couloir de largeur variable, changements de taille et de gravité.";
        case WaveMode::Mixed: return "Enchaîne des sections Classique, Spam et Unorthodox.";
        case WaveMode::Dual: return "Deux waves en miroir dans des couloirs symétriques.";
        case WaveMode::Rhythm: return "Le niveau suit la musique : un virage sur chaque attaque marquante.";
        default: return "Couloir régulier qui ondule, avec des segments de longueur variée.";
    }
}

char const* waveDifficultyName(int difficulty) {
    static char const* names[4] = {"Facile", "Normal", "Difficile", "Extrême"};
    return names[std::clamp(difficulty, 0, 3)];
}

char const* waveThemeName(WaveTheme theme) {
    static char const* names[WAVE_THEME_COUNT] = {"Néon", "Monochrome", "Coucher de soleil",
                                                  "Rétro", "Pastel", "Daltonien"};
    return names[std::clamp(static_cast<int>(theme), 0, WAVE_THEME_COUNT - 1)];
}

WaveLevel generateWaveLevel(WaveConfig const& config) {
    WaveLevel out;
    // Mode Rythme : seuils assouplis tous les 5 essais (0..3).
    bool const rhythm = config.mode == WaveMode::Rhythm;
    for (int attempt = 0; attempt < MAX_ATTEMPTS; ++attempt) {
        if (tryGenerate(config, derivedSeed(config.seed, attempt), rhythm ? attempt / 5 : 0, out)) return out;
    }
    WaveConfig fallback = config;
    fallback.mode = WaveMode::Classic;
    for (int attempt = 0; attempt < MAX_ATTEMPTS; ++attempt) {
        if (tryGenerate(fallback, derivedSeed(config.seed, attempt), 0, out)) {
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
