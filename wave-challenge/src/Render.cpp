#include "Generator.hpp"
#include "LevelPlan.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

// Rendu : transforme le plan (trajectoire + surfaces) en objets GD,
// couleurs, triggers et décor.

namespace wavegen {

namespace {

constexpr int FLOOR_THICKNESS = 8; // épaisseur max du remplissage sous le sol
constexpr int CEIL_THICKNESS = 5;  // épaisseur du remplissage au-dessus du plafond

// Canaux de couleur.
constexpr int CH_ACCENT = 1;
constexpr int CH_DARK = 2;
constexpr int CH_BG = 1000;
constexpr int CH_GROUND = 1001;
constexpr int CH_LINE = 1002;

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
    out.songID = plan.songID;
    header += ",kA1," + std::to_string(out.songID) + ",kA2,4,kA3," + std::to_string(cfg.mini ? 1 : 0) + ",kA4," +
              std::to_string(HEADER_SPEED[std::clamp(cfg.speed, 0, 4)]) + ",kA6," +
              std::to_string(rng.range(1, 20)) + ",kA7," + std::to_string(rng.range(1, 17)) + ",kA17," +
              std::to_string(rng.range(1, 2)) + ",kA8,0;";

    out.levelString = header + b.objects();
    out.objectCount = b.count();
    return out;
}

} // namespace

void renderLevel(WaveConfig const& cfg, Plan const& plan, Rng& rng, WaveLevel& out) {
    out = render(cfg, plan, rng);
}

WaveLevel renderCatalogue(int yOffset) {
    // Provisoire : sera remplacé par le vrai catalogue.
    WaveLevel out;
    out.levelString = "kS38,1_40_2_40_3_80_6_1000_7_1|,kA2,4,kA4,0;1,1,2,15,3," + std::to_string(15 + yOffset) + ";";
    out.objectCount = 1;
    return out;
}

} // namespace wavegen
