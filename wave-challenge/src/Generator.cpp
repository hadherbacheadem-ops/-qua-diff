#include "Generator.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

// Géométrie (unités GD : 1 bloc = 30).
//   - Colonne i : x de 30*i à 30*(i+1).
//   - Ligne r : y de 30*r à 30*(r+1) au-dessus du sol (centre d'un bloc = 30*r + 15).
//   - Le couloir a un sol à la hauteur F (en lignes) et un plafond à F + G.
//     Dans chaque colonne, F monte ou descend de k lignes (k = 1 en wave normale,
//     pente 45° ; k = 2 en mini wave, pente ~63°). La wave suit le même angle,
//     quelle que soit la vitesse, donc le couloir lui est toujours parallèle.

namespace {

constexpr int BLOCK_ID = 1;       // bloc par défaut 30x30
constexpr int SLOPE_ID = 289;     // pente 1x1 ; orientation par défaut : angle droit en bas à droite (montée "/")
constexpr int SPEED_PORTALS[5] = {200, 201, 202, 203, 1334}; // 0.5x, 1x, 2x, 3x, 4x
constexpr int HEADER_SPEED[5] = {1, 0, 2, 3, 4};             // valeur kA4 (enum Speed de GD)

struct Difficulty {
    int gap;    // hauteur verticale du couloir, en lignes
    int segMin; // longueur min d'un segment (colonnes sans changer de direction)
    int segMax;
};

constexpr Difficulty DIFFICULTIES[4] = {
    {5, 4, 10}, // Facile
    {4, 3, 8},  // Normal
    {3, 2, 6},  // Difficile
    {2, 1, 4},  // Extrême
};

// Coin où se trouve l'angle droit (la partie pleine) de la pente.
enum class Corner { BottomRight, BottomLeft, TopRight, TopLeft };

class Rng {
public:
    explicit Rng(uint32_t seed) : m_engine(seed) {}
    // Uniforme sur [lo, hi]. On évite std::uniform_int_distribution, dont la
    // sortie diffère selon la bibliothèque standard : avec ce calcul, une seed
    // donne le même niveau sur Windows, Android et macOS.
    int range(int lo, int hi) {
        return lo + static_cast<int>(m_engine() % static_cast<uint32_t>(hi - lo + 1));
    }
    bool chance(int percent) { return range(0, 99) < percent; }

private:
    std::mt19937 m_engine;
};

class Builder {
public:
    explicit Builder(int yOffset) : m_yOffset(yOffset) {}

    void block(int col, int row) {
        add(BLOCK_ID, col * 30 + 15, row * 30 + 15, "");
    }

    // Pente couvrant les lignes [rowStart, rowStart + k) de la colonne col.
    void slope(int col, int rowStart, int k, Corner corner) {
        std::string extra;
        if (corner == Corner::BottomLeft || corner == Corner::TopLeft) extra += ",4,1";  // flip X
        if (corner == Corner::TopRight || corner == Corner::TopLeft) extra += ",5,1";    // flip Y
        if (k != 1) extra += ",129," + std::to_string(k);                                // scale Y
        add(SLOPE_ID, col * 30 + 15, rowStart * 30 + k * 15, extra);
    }

    // Portail de vitesse centré en (x, y), étiré verticalement pour couvrir tout le couloir.
    void speedPortal(int x, int y, int speedIndex, int gapRows) {
        char buf[32];
        double scaleY = std::max(1.0, (gapRows * 30.0 + 20.0) / 40.0);
        std::snprintf(buf, sizeof(buf), ",129,%.2f", scaleY);
        add(SPEED_PORTALS[speedIndex], x, y, buf);
    }

    std::string const& objects() const { return m_out; }
    int count() const { return m_count; }

private:
    void add(int id, int x, int y, std::string const& extra) {
        m_out += "1," + std::to_string(id) + ",2," + std::to_string(x) + ",3," +
                 std::to_string(y + m_yOffset) + extra + ";";
        ++m_count;
    }

    std::string m_out;
    int m_count = 0;
    int m_yOffset;
};

void hsvToRgb(double h, double s, double v, int& r, int& g, int& b) {
    double c = v * s;
    double hp = std::fmod(h / 60.0, 6.0);
    double x = c * (1 - std::fabs(std::fmod(hp, 2.0) - 1));
    double rr = 0, gg = 0, bb = 0;
    if (hp < 1) { rr = c; gg = x; }
    else if (hp < 2) { rr = x; gg = c; }
    else if (hp < 3) { gg = c; bb = x; }
    else if (hp < 4) { gg = x; bb = c; }
    else if (hp < 5) { rr = x; bb = c; }
    else { rr = c; bb = x; }
    double m = v - c;
    r = static_cast<int>(std::lround((rr + m) * 255));
    g = static_cast<int>(std::lround((gg + m) * 255));
    b = static_cast<int>(std::lround((bb + m) * 255));
}

std::string colorEntry(int channel, int r, int g, int b) {
    return "1_" + std::to_string(r) + "_2_" + std::to_string(g) + "_3_" + std::to_string(b) +
           "_6_" + std::to_string(channel) + "_7_1|";
}

} // namespace

WaveLevel generateWaveLevel(WaveConfig const& cfg) {
    Rng rng(cfg.seed);
    Difficulty const diff = DIFFICULTIES[std::clamp(cfg.difficulty, 0, 3)];
    int const k = cfg.mini ? 2 : 1;
    int const gap = diff.gap;
    // Il faut au moins 2 pas de marge verticale pour que le couloir puisse onduler.
    int const height = std::max(cfg.height, gap + 2 * k);
    int const maxFloor = height - gap;
    int const topRow = height + 2; // les remplissages du plafond s'arrêtent sous cette ligne
    int const length = std::max(cfg.length, 1);
    int speed = std::clamp(cfg.speed, 0, 4);

    constexpr int LEAD_IN = 10;  // zone plate au départ : la wave glisse au sol
    constexpr int LEAD_OUT = 8;  // zone plate à la fin

    Builder b(cfg.yOffset);

    auto fillCeiling = [&](int col, int fromRow) {
        for (int r = fromRow; r < topRow; ++r) b.block(col, r);
    };
    auto fillFloor = [&](int col, int toRow) {
        for (int r = 0; r < toRow; ++r) b.block(col, r);
    };

    // 1. Départ : sol = sol du jeu, plafond plat à la hauteur gap.
    for (int col = 0; col < LEAD_IN; ++col) fillCeiling(col, gap);

    // 2. Couloir aléatoire.
    int floor = 0;
    int dir = 1;
    int remaining = rng.range(diff.segMin, diff.segMax);
    for (int i = 0; i < length; ++i) {
        int const col = LEAD_IN + i;
        bool newSegment = false;
        if (remaining <= 0) {
            dir = -dir;
            remaining = rng.range(diff.segMin, diff.segMax);
            newSegment = true;
        }
        int next = floor + dir * k;
        if (next < 0 || next > maxFloor) {
            dir = -dir;
            remaining = rng.range(diff.segMin, diff.segMax);
            next = floor + dir * k;
            newSegment = true;
        }
        --remaining;

        int const ceil = floor + gap;
        if (dir > 0) {
            b.slope(col, floor, k, Corner::BottomRight); // sol qui monte
            fillFloor(col, floor);
            b.slope(col, ceil, k, Corner::TopLeft);      // plafond qui monte
            fillCeiling(col, ceil + k);
        } else {
            b.slope(col, floor - k, k, Corner::BottomLeft); // sol qui descend
            fillFloor(col, floor - k);
            b.slope(col, ceil - k, k, Corner::TopRight);    // plafond qui descend
            fillCeiling(col, ceil);
        }

        if (cfg.speedChanges && newSegment && i > 0 && rng.chance(15)) {
            int lo = std::max(0, speed - 1);
            int hi = std::min(4, speed + 1);
            int s = rng.range(lo, hi - 1);
            if (s >= speed) ++s; // nouvelle vitesse, différente de l'actuelle
            speed = s;
            // Centre du couloir au milieu de la colonne : hauteur floor + dir*k/2 + gap/2 lignes.
            b.speedPortal(col * 30 + 15, (2 * floor + dir * k + gap) * 15, speed, gap);
        }
        floor = next;
    }

    // 3. Arrivée : couloir plat, la wave glisse sur le sol.
    for (int j = 0; j < LEAD_OUT; ++j) {
        int const col = LEAD_IN + length + j;
        fillFloor(col, floor);
        fillCeiling(col, floor + gap);
    }

    // En-tête : mode de départ wave (kA2 = 4), taille, vitesse, couleurs.
    std::string header = "kS38,";
    if (cfg.randomColors) {
        double hue = rng.range(0, 359);
        int r, g, bl;
        hsvToRgb(hue, 0.75, 0.45, r, g, bl);
        header += colorEntry(1000, r, g, bl); // fond
        hsvToRgb(hue, 0.80, 0.30, r, g, bl);
        header += colorEntry(1001, r, g, bl); // sol
    } else {
        header += colorEntry(1000, 40, 125, 255);
        header += colorEntry(1001, 0, 102, 255);
    }
    header += ",kA2,4,kA3," + std::to_string(cfg.mini ? 1 : 0) +
              ",kA4," + std::to_string(HEADER_SPEED[std::clamp(cfg.speed, 0, 4)]) +
              ",kA6,0,kA7,0,kA8,0;";

    WaveLevel out;
    out.levelString = header + b.objects();
    out.objectCount = b.count();
    out.songID = rng.range(0, 20);
    return out;
}
