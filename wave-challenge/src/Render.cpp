#include "Decor.hpp"
#include "Generator.hpp"
#include "LevelPlan.hpp"
#include "Songs.hpp"

#include <algorithm>
#include <string>

// Rendu : transforme le plan (trajectoire + surfaces) en objets GD :
// couloir (simple ou miroir en Dual), portails, palettes par section, flashs,
// pulsations sur le tempo, décor de fond en parallaxe, textes et fin.
// Le décor n'ajoute jamais d'objet solide : tout ce qui n'est pas couloir est
// un trigger, un texte, un portail ou un bloc « No Touch » (clé 121).

namespace wavegen {

namespace render_debug {
// Nombre de colonnes Dual où le mur central n'avait pas l'épaisseur minimale
// (contrat : mirrorAxis2 - 2*C[i] >= 1 sur [dualStart, dualEnd]).
int g_dualWallViolations = 0;
int g_decoObjects = 0;
} // namespace render_debug

namespace {

constexpr int FLOOR_THICKNESS = 12; // épaisseur max du remplissage sous le sol (1 objet étiré)
constexpr int CEIL_THICKNESS = 7;   // épaisseur du remplissage au-dessus du plafond (1 objet étiré)
constexpr int SECTION_FALLBACK = 40; // si le plan ne marque aucune section

// Hauteurs de base approximatives des portails (unités GD), pour les étirer
// sur toute la hauteur du couloir. INCERTAIN (non documenté) ; une valeur trop
// petite ne fait qu'agrandir le portail, qui n'est pas solide.
constexpr double SPEED_PORTAL_HEIGHT = 44.0;
constexpr double TALL_PORTAL_HEIGHT = 86.0;

constexpr int GROUP_PARALLAX_NEAR = 1;
constexpr int GROUP_PARALLAX_FAR = 2;

struct Theme {
    int hue;
    int accentOffset;
    // intensity 0..100 : plus intense = fond un peu plus clair, néon plus vif.
    Rgb bg(int intensity) const { return hsv(hue, 80, 22 + intensity / 10); }
    Rgb ground(int intensity) const { return hsv(hue, 85, 13 + intensity / 20); }
    Rgb line(int) const { return hsv(hue + accentOffset, 55, 100); }
    Rgb accent(int intensity) const { return hsv(hue + accentOffset, 75 + intensity / 5, 85 + intensity / 7); }
    Rgb dark(int) const { return hsv(hue, 70, 10); }
    Rgb deco(int intensity) const { return hsv(hue + accentOffset / 2, 55, 40 + intensity / 5); }
    Rgb flash() const { return hsv(hue + accentOffset, 25, 100); }
    Rgb beatLight() const { return hsv(hue + accentOffset, 45, 100); }
};

char const* modeAscii(WaveMode m) {
    switch (m) {
        case WaveMode::Spam: return "Spam";
        case WaveMode::Unorthodox: return "Unorthodox";
        case WaveMode::Mixed: return "Mixte";
        case WaveMode::Dual: return "Dual";
        default: return "Classique";
    }
}

char const* difficultyAscii(int d) {
    static char const* names[4] = {"Facile", "Normal", "Difficile", "Extreme"};
    return names[std::clamp(d, 0, 3)];
}

// --- Couloir ---------------------------------------------------------------

// Sol simple : surface en F, remplissage dessous.
void renderFloor(ObjectBuilder& b, int j, int F0, int F1) {
    int const df = F1 - F0;
    if (df == 0) {
        if (F0 > 0) {
            b.block(j, F0 - 1, true);
            b.fill(j, std::max(0, F0 - 1 - FLOOR_THICKNESS), F0 - 1);
        }
    } else if (df > 0) {
        b.slope(j, F0, df, Corner::BottomRight);
        b.fill(j, std::max(0, F0 - FLOOR_THICKNESS), F0);
    } else {
        b.slope(j, F1, -df, Corner::BottomLeft);
        b.fill(j, std::max(0, F1 - FLOOR_THICKNESS), F1);
    }
}

// Plafond : surface en C, remplissage au-dessus sur `thickness` lignes.
void renderCeiling(ObjectBuilder& b, int j, int C0, int C1, int thickness) {
    int const dc = C1 - C0;
    if (dc == 0) {
        b.block(j, C0, true);
        b.fill(j, C0 + 1, C0 + 1 + thickness);
    } else if (dc > 0) {
        b.slope(j, C0, dc, Corner::TopLeft);
        b.fill(j, C1, C1 + thickness);
    } else {
        b.slope(j, C1, -dc, Corner::TopRight);
        b.fill(j, C0, C0 + thickness);
    }
}

// Colonne Dual : couloir du bas (F, C) + couloir du haut, miroir par rapport à
// y = A2/2 : sol du haut = A2 - C, plafond du haut = A2 - F. Le mur central,
// entre C et A2 - C, est rempli sans doublon.
void renderDualColumn(ObjectBuilder& b, int j, int A2, int F0, int F1, int C0, int C1) {
    renderFloor(b, j, F0, F1);

    int const dc = C1 - C0;
    // Couloir du bas : surface du plafond.
    int topLow; // première ligne libre au-dessus de la surface du plafond du bas
    if (dc == 0) {
        topLow = C0 + 1;
    } else {
        topLow = std::max(C0, C1);
    }
    // Couloir du haut : surface du sol (miroir du plafond du bas).
    int const U0 = A2 - C0;
    int const U1 = A2 - C1;
    int botHigh; // première ligne occupée par la surface du sol du haut
    if (dc == 0) {
        botHigh = U0 - 1;
    } else {
        botHigh = std::min(U0, U1);
    }

    if (A2 - 2 * C0 < 1 || A2 - 2 * C1 < 1) ++render_debug::g_dualWallViolations;

    if (dc == 0 && botHigh == C0) {
        // Mur d'une ligne : un seul bloc de surface.
        b.block(j, C0, true);
    } else {
        if (dc == 0) b.block(j, C0, true);
        else if (dc > 0) b.slope(j, C0, dc, Corner::TopLeft);
        else b.slope(j, C1, -dc, Corner::TopRight);

        if (botHigh >= topLow) {
            b.fill(j, topLow, botHigh);
            int const du = U1 - U0; // = -dc
            if (du == 0) b.block(j, U0 - 1, true);
            else if (du > 0) b.slope(j, U0, du, Corner::BottomRight);
            else b.slope(j, U1, -du, Corner::BottomLeft);
        }
        // Sinon le mur est trop fin (contrat non respecté) : on garde seulement
        // la surface du bas pour ne pas boucher le couloir du haut.
    }

    // Plafond du haut = miroir du sol du bas (y compris quand ce sol est le sol du jeu).
    renderCeiling(b, j, A2 - F0, A2 - F1, CEIL_THICKNESS);
}

// --- Portails --------------------------------------------------------------

// Position verticale (unités) et échelle d'un portail dans la colonne j.
struct PortalPlace {
    int y;
    double scaleY;
};

PortalPlace portalPlace(Plan const& plan, int j, double baseHeight) {
    auto const& c = plan.cols[j];
    if (c.slide == Slide::Floor) return {plan.y[j] * 30 + 15, 1.0};
    if (c.slide == Slide::Ceiling) return {plan.y[j] * 30 - 15, 1.0};
    int const sumF = plan.F[j] + plan.F[j + 1];
    int const sumC = plan.C[j] + plan.C[j + 1];
    int const cy = (sumF + sumC) * 15 / 2;
    double const gapUnits = (sumC - sumF) * 15.0;
    return {cy, std::max(1.0, (gapUnits + 20.0) / baseHeight)};
}

void placePortal(ObjectBuilder& b, Plan const& plan, int j, int id, int mirroredId, double baseHeight) {
    int const x = j * 30 + 15;
    auto p = portalPlace(plan, j, baseHeight);
    std::string const extra = p.scaleY > 1.0 ? ",129," + fmtFloat(p.scaleY) : std::string();
    b.obj(id, x, p.y, extra);
    bool const inDual = plan.dual && j >= plan.dualStart && j < plan.dualEnd;
    if (inDual && mirroredId > 0) b.obj(mirroredId, x, plan.mirrorAxis2 * 30 - p.y, extra);
}

int sectionIntensity(Plan const& plan, int j) {
    return std::clamp(plan.cols[j].intensity, 0, 100);
}

} // namespace

void renderLevel(WaveConfig const& cfg, Plan const& plan, Rng& rng, WaveLevel& out) {
    int const N = static_cast<int>(plan.cols.size());
    int const H = plan.height;
    auto const& F = plan.F;
    auto const& C = plan.C;
    ObjectBuilder b(cfg.yOffset);

    static constexpr int ACCENT_OFFSETS[4] = {0, 30, 180, 150};
    Theme theme{rng.range(0, 359), ACCENT_OFFSETS[rng.range(0, 3)]};
    Theme const startTheme = theme;

    // Hauteur de référence au-dessus de tout (triggers, décor).
    int topRow = H;
    if (plan.dual) topRow = std::max(topRow, plan.mirrorAxis2 - 0); // A2 - F max = A2
    int const triggerY = (topRow + CEIL_THICKNESS + 4) * 30;

    bool anySection = false;
    for (int j = LEAD_IN + 1; j < N; ++j) anySection = anySection || plan.cols[j].sectionStart;

    // Durée estimée (pour les mouvements du décor).
    double seconds = 0;
    for (auto const& c : plan.cols) seconds += 1.0 / BLOCKS_PER_SECOND[std::clamp(c.speed, 0, 4)];
    seconds = std::max(seconds, 1.0);

    int const endStart = std::max(LEAD_IN, N - LEAD_OUT);

    for (int j = 0; j < N; ++j) {
        auto const& c = plan.cols[j];
        int const x = j * 30 + 15;
        int const intensity = sectionIntensity(plan, j);

        // Couloir.
        bool const inDual = plan.dual && j >= plan.dualStart && j < plan.dualEnd;
        if (inDual) {
            renderDualColumn(b, j, plan.mirrorAxis2, F[j], F[j + 1], C[j], C[j + 1]);
        } else {
            renderFloor(b, j, F[j], F[j + 1]);
            renderCeiling(b, j, C[j], C[j + 1], CEIL_THICKNESS);
        }

        // Portails.
        if (c.sizePortal != 0) {
            int const id = c.sizePortal == 1 ? SIZE_MINI_ID : SIZE_NORMAL_ID;
            placePortal(b, plan, j, id, id, TALL_PORTAL_HEIGHT);
        }
        if (c.gravityPortal != 0) {
            int const id = c.gravityPortal == 1 ? GRAVITY_FLIP_ID : GRAVITY_NORMAL_ID;
            // La wave du haut a déjà la gravité inversée : son miroir est l'autre portail.
            int const mirrored = c.gravityPortal == 1 ? GRAVITY_NORMAL_ID : GRAVITY_FLIP_ID;
            placePortal(b, plan, j, id, mirrored, TALL_PORTAL_HEIGHT);
        }
        if (c.dualPortal != 0) {
            placePortal(b, plan, j, c.dualPortal == 1 ? DUAL_ON_ID : DUAL_OFF_ID, 0, TALL_PORTAL_HEIGHT);
        }
        if (c.speedPortal >= 0) {
            int const id = SPEED_PORTALS[std::clamp(c.speedPortal, 0, 4)];
            placePortal(b, plan, j, id, id, SPEED_PORTAL_HEIGHT);
            if (ENABLE_CAMERA_ZOOM) {
                double const zoom = c.speedPortal >= 3 ? 0.8 : 1.0;
                b.obj(ZOOM_TRIGGER_ID, x, triggerY + 240,
                      "," + std::to_string(ZOOM_KEY) + "," + fmtFloat(zoom) + ",10,1.00");
            }
        }

        // Palette par section + flash.
        bool const section = j > LEAD_IN && j < endStart &&
                             (anySection ? c.sectionStart : (j - LEAD_IN) % SECTION_FALLBACK == 0);
        if (section) {
            theme.hue = (theme.hue + rng.range(25, 70)) % 360;
            b.colorTrigger(x, triggerY, CH_BG, theme.bg(intensity), 1.5);
            b.colorTrigger(x, triggerY + 30, CH_GROUND, theme.ground(intensity), 1.5);
            b.colorTrigger(x, triggerY + 60, CH_LINE, theme.line(intensity), 1.5);
            b.colorTrigger(x, triggerY + 90, CH_ACCENT, theme.accent(intensity), 1.5);
            b.colorTrigger(x, triggerY + 120, CH_DARK, theme.dark(intensity), 1.5);
            b.colorTrigger(x, triggerY + 150, CH_DECO, theme.deco(intensity), 1.5);
            double const fade = 0.3 + intensity * 0.006;
            b.pulseChannel(x, triggerY + 180, CH_BG, theme.flash(), 0.0, 0.05, fade);
        }

        // Pulsations sur le tempo.
        if (plan.bpm > 0 && c.beat && j >= LEAD_IN && j < endStart) {
            double const beatSec = 60.0 / plan.bpm;
            if (c.downbeat) {
                b.pulseChannel(x, triggerY + 210, CH_ACCENT, theme.flash(), 0.0, 0.03,
                               std::min(0.35, beatSec * 0.7));
                b.pulseChannel(x, triggerY + 240, CH_DECO, theme.beatLight(), 0.0, 0.0,
                               std::min(0.4, beatSec * 0.8));
            } else {
                b.pulseChannel(x, triggerY + 210, CH_ACCENT, theme.beatLight(), 0.0, 0.0,
                               std::min(0.2, beatSec * 0.5));
            }
        }
    }

    // Décor de fond en parallaxe : carrés « No Touch » derrière tout, en deux
    // groupes déplacés lentement vers la droite (le plus lointain plus vite,
    // pour qu'il paraisse défiler moins vite que le couloir).
    {
        int const before = b.count();
        int j = rng.range(2, 8);
        while (j < N + 10) {
            bool const far = rng.chance(50);
            int const row = rng.range(-1, topRow + 4);
            int const scale = far ? rng.range(4, 7) : rng.range(2, 4);
            int const rotation = rng.chance(50) ? 45 : 0;
            std::string extra = ",21,3,22,3,96,1,121,1,64,1,67,1,32," + std::to_string(scale) + ",24," +
                                std::to_string(far ? ZLAYER_B5 : ZLAYER_B4) + ",57," +
                                std::to_string(far ? GROUP_PARALLAX_FAR : GROUP_PARALLAX_NEAR);
            if (rotation) extra += ",6," + std::to_string(rotation);
            b.obj(BLOCK_ID, j * 30 + rng.range(0, 29), row * 30 + 15, extra);
            j += rng.range(9, 18);
        }
        int const totalUnits = (N + 10) * 30;
        b.moveGroup(15, triggerY + 270, GROUP_PARALLAX_NEAR, totalUnits * 30 / 100, 0, seconds);
        b.moveGroup(15, triggerY + 300, GROUP_PARALLAX_FAR, totalUnits * 55 / 100, 0, seconds);
        render_debug::g_decoObjects = b.count() - before;
    }

    // Fin : flash, palette finale, pulsations rapides, « GG ».
    if (N > LEAD_OUT) {
        int const x = endStart * 30 + 15;
        Theme final = theme;
        final.hue = (theme.hue + 180) % 360;
        b.pulseChannel(x, triggerY, CH_BG, {255, 255, 255}, 0.0, 0.1, 1.0);
        b.colorTrigger(x, triggerY + 30, CH_BG, final.bg(100), 1.0);
        b.colorTrigger(x, triggerY + 60, CH_GROUND, final.ground(100), 1.0);
        b.colorTrigger(x, triggerY + 90, CH_ACCENT, final.accent(100), 1.0);
        b.colorTrigger(x, triggerY + 120, CH_LINE, final.line(100), 1.0);
        b.colorTrigger(x, triggerY + 150, CH_DECO, final.deco(100), 1.0);
        for (int k = 1; k <= 3; ++k) {
            b.pulseChannel(x + k * 60, triggerY + 180, CH_ACCENT, {255, 255, 255}, 0.0, 0.02, 0.25);
        }
        int const endCol = std::min(N - 1, endStart + LEAD_OUT / 2);
        b.text(endCol * 30, (F[endCol] + C[endCol]) * 15, "GG", 1.2);
    }

    // Textes de départ.
    {
        int const c0 = std::max(C[0], 3);
        auto const& song = officialSong(plan.songID);
        b.text(5 * 30, c0 * 30 * 3 / 4, std::string(modeAscii(cfg.mode)) + " - " + difficultyAscii(cfg.difficulty), 0.45);
        b.text(5 * 30, c0 * 30 / 2, "#" + std::to_string(cfg.seed), 0.35);
        b.text(5 * 30, c0 * 30 / 4, std::string("Musique : ") + song.name, 0.3);
    }

    // En-tête.
    std::string header = "kS38,";
    header += colorEntry(CH_BG, startTheme.bg(0));
    header += colorEntry(CH_GROUND, startTheme.ground(0));
    header += colorEntry(CH_LINE, startTheme.line(0));
    header += colorEntry(CH_ACCENT, startTheme.accent(0));
    header += colorEntry(CH_DARK, startTheme.dark(0));
    header += colorEntry(CH_DECO, startTheme.deco(0), 0.45);
    header += ",kA1," + std::to_string(plan.songID) + ",kA2,4,kA3," + std::to_string(cfg.mini ? 1 : 0) + ",kA4," +
              std::to_string(HEADER_SPEED[std::clamp(cfg.speed, 0, 4)]) + ",kA6," +
              std::to_string(rng.range(1, 20)) + ",kA7," + std::to_string(rng.range(1, 17)) + ",kA17," +
              std::to_string(rng.range(1, 2)) + ",kA8,0;";

    out.levelString = header + b.objects();
    out.objectCount = b.count();
    Rgb const bg = startTheme.bg(0);
    Rgb const ac = startTheme.accent(0);
    out.preview.bg[0] = static_cast<uint8_t>(bg.r);
    out.preview.bg[1] = static_cast<uint8_t>(bg.g);
    out.preview.bg[2] = static_cast<uint8_t>(bg.b);
    out.preview.accent[0] = static_cast<uint8_t>(ac.r);
    out.preview.accent[1] = static_cast<uint8_t>(ac.g);
    out.preview.accent[2] = static_cast<uint8_t>(ac.b);
}

} // namespace wavegen
