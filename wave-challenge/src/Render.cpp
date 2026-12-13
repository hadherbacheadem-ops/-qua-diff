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

// Triangle 0..span..0 sur une période 2*span : promène une teinte dans une bande.
int tri(int h, int span) {
    int const t = ((h % (2 * span)) + 2 * span) % (2 * span);
    return t < span ? t : 2 * span - t;
}

// Palette Okabe-Ito (distinguable avec les daltonismes courants).
constexpr Rgb OKABE_ITO[6] = {
    {240, 228, 66},  // jaune
    {86, 180, 233},  // bleu ciel
    {230, 159, 0},   // orange
    {0, 158, 115},   // vert bleuté
    {204, 121, 167}, // pourpre
    {213, 94, 0},    // vermillon
};

constexpr Rgb grey(int v) {
    return {v * 255 / 100, v * 255 / 100, v * 255 / 100};
}

struct Theme {
    WaveTheme kind;
    int hue;
    int accentOffset;
    int step = 0; // nombre de sections traversées

    // Changement de section (Néon : tirage historique, sortie inchangée).
    void advance(Rng& rng) {
        hue = (hue + rng.range(25, 70)) % 360;
        ++step;
    }
    Theme opposite() const {
        Theme t = *this;
        t.hue = (hue + 180) % 360;
        t.step = step + 3;
        return t;
    }

    int baseHue() const {
        switch (kind) {
            case WaveTheme::Sunset: return 330 + tri(hue, 75); // magenta -> orange
            case WaveTheme::Retro: return 245 + tri(hue, 45);  // bleu nuit -> violet
            default: return hue;
        }
    }
    int accentHue() const {
        switch (kind) {
            case WaveTheme::Sunset: return 20 + tri(hue + 60, 35); // orange -> jaune
            case WaveTheme::Retro: {
                static constexpr int R[3] = {320, 185, 50}; // rose, cyan, jaune
                return R[step % 3];
            }
            default: return hue + accentOffset;
        }
    }

    // intensity 0..100 : plus intense = fond un peu plus clair, néon plus vif.
    Rgb bg(int intensity) const {
        switch (kind) {
            case WaveTheme::Monochrome: return grey(14 + intensity / 10);
            case WaveTheme::Pastel: return hsv(baseHue(), 28, 52 + intensity / 10);
            case WaveTheme::ColorblindSafe: return hsv(220, 45, 12 + intensity / 20);
            case WaveTheme::Retro: return hsv(baseHue(), 85, 20 + intensity / 10);
            default: return hsv(baseHue(), 80, 22 + intensity / 10);
        }
    }
    Rgb ground(int intensity) const {
        switch (kind) {
            case WaveTheme::Monochrome: return grey(7 + intensity / 20);
            case WaveTheme::Pastel: return hsv(baseHue() + 20, 30, 32 + intensity / 20);
            case WaveTheme::ColorblindSafe: return hsv(220, 30, 6);
            default: return hsv(baseHue(), 85, 13 + intensity / 20);
        }
    }
    Rgb line(int) const {
        switch (kind) {
            case WaveTheme::Monochrome:
            case WaveTheme::ColorblindSafe: return {255, 255, 255};
            case WaveTheme::Pastel: return hsv(accentHue(), 20, 100);
            default: return hsv(accentHue(), 55, 100);
        }
    }
    Rgb accent(int intensity) const {
        switch (kind) {
            case WaveTheme::Monochrome: return grey(80 + intensity / 5);
            case WaveTheme::Pastel: return hsv(accentHue(), 40, 100);
            case WaveTheme::ColorblindSafe: return OKABE_ITO[step % 6];
            case WaveTheme::Retro: return hsv(accentHue(), 90, 100);
            default: return hsv(accentHue(), 75 + intensity / 5, 85 + intensity / 7);
        }
    }
    Rgb dark(int) const {
        switch (kind) {
            case WaveTheme::Monochrome: return grey(4);
            case WaveTheme::Pastel: return hsv(baseHue(), 30, 22);
            case WaveTheme::ColorblindSafe: return {0, 0, 0};
            default: return hsv(baseHue(), 70, 10);
        }
    }
    Rgb deco(int intensity) const {
        switch (kind) {
            case WaveTheme::Monochrome: return grey(30 + intensity / 5);
            case WaveTheme::Pastel: return hsv(accentHue(), 25, 80);
            case WaveTheme::ColorblindSafe: return OKABE_ITO[(step + 1) % 6];
            default: return hsv(baseHue() + accentOffset / 2, 55, 40 + intensity / 5);
        }
    }
    Rgb flash() const {
        switch (kind) {
            case WaveTheme::Monochrome:
            case WaveTheme::ColorblindSafe: return {255, 255, 255};
            default: return hsv(accentHue(), 25, 100);
        }
    }
    Rgb beatLight() const {
        switch (kind) {
            case WaveTheme::Monochrome: return grey(85);
            case WaveTheme::ColorblindSafe: return OKABE_ITO[step % 6];
            default: return hsv(accentHue(), 45, 100);
        }
    }
};

char const* modeAscii(WaveMode m) {
    switch (m) {
        case WaveMode::Spam: return "Spam";
        case WaveMode::Unorthodox: return "Unorthodox";
        case WaveMode::Mixed: return "Mixte";
        case WaveMode::Dual: return "Dual";
        case WaveMode::Rhythm: return "Rythme";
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
    // Dual symétrique : un portail centré et étiré couvre les deux waves ; on
    // ne pose une copie miroir que pour les portails collés à une glissade.
    bool const inDual = plan.dual && j >= plan.dualStart && j < plan.dualEnd;
    bool const sliding = plan.cols[j].slide != Slide::None;
    if (inDual && sliding && mirroredId > 0) b.obj(mirroredId, x, plan.mirrorAxis2 * 30 - p.y, extra);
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
    WaveTheme const themeKind = static_cast<WaveTheme>(std::clamp(cfg.theme, 0, WAVE_THEME_COUNT - 1));
    int const startHue = rng.range(0, 359);
    Theme theme{themeKind, startHue, ACCENT_OFFSETS[rng.range(0, 3)]};
    Theme const startTheme = theme;

    // Accessibilité : sans flash ni pulsation, transitions de couleur lentes (>= 2 s).
    bool const calm = cfg.reduceFlashes;
    double const sectionFade = calm ? 2.0 : 1.5;
    double const endFade = calm ? 2.0 : 1.0;

    // Hauteur de référence au-dessus de tout (triggers, décor).
    int topRow = H;
    int const triggerY = (topRow + CEIL_THICKNESS + 4) * 30;

    bool anySection = false;
    for (int j = LEAD_IN + 1; j < N; ++j) anySection = anySection || plan.cols[j].sectionStart;

    // Durée estimée (pour les mouvements du décor).
    double seconds = 0;
    for (auto const& c : plan.cols) seconds += 1.0 / BLOCKS_PER_SECOND[std::clamp(c.speed, 0, 4)];
    seconds = std::max(seconds, 1.0);

    int const endStart = std::max(LEAD_IN, N - LEAD_OUT);
    out.totalColumns = N;
    bool miniNow = cfg.mini;
    bool dualNow = false;

    for (int j = 0; j < N; ++j) {
        auto const& c = plan.cols[j];
        int const x = j * 30 + 15;
        int const intensity = sectionIntensity(plan, j);

        // Couloir.
        // Dual : le générateur produit un seul couloir symétrique (C = axe2 - F)
        // où les deux waves se croisent ; il se rend comme un couloir simple.
        renderFloor(b, j, F[j], F[j + 1]);
        renderCeiling(b, j, C[j], C[j + 1], CEIL_THICKNESS);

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
        // État du joueur après les portails de cette colonne (portails absolus).
        if (c.sizePortal == 1) miniNow = true;
        if (c.sizePortal == 2) miniNow = false;
        if (c.dualPortal == 1) dualNow = true;
        if (c.dualPortal == 2) dualNow = false;
        if (section) {
            out.sectionColumns.push_back(j);
            // Point de départ désactivé, au milieu du couloir sur la frontière
            // gauche de la colonne (C - F >= 2 : au moins 1 bloc de chaque mur ;
            // en Dual, c'est l'axe de symétrie, où les deux waves se croisent).
            if (ENABLE_START_POSITIONS && cfg.startPositions) {
                b.obj(START_POS_ID, j * 30, (F[j] + C[j]) * 15,
                      ",kA2,4,kA3," + std::to_string(miniNow ? 1 : 0) + ",kA4," +
                          std::to_string(HEADER_SPEED[std::clamp(c.speed, 0, 4)]) + ",kA8," +
                          std::to_string(dualNow ? 1 : 0) + ",kA9,1,kA11," +
                          std::to_string(c.gravityFlipped ? 1 : 0) + ",kA21,1");
            }
            theme.advance(rng);
            b.colorTrigger(x, triggerY, CH_BG, theme.bg(intensity), sectionFade);
            b.colorTrigger(x, triggerY + 30, CH_GROUND, theme.ground(intensity), sectionFade);
            b.colorTrigger(x, triggerY + 60, CH_LINE, theme.line(intensity), sectionFade);
            b.colorTrigger(x, triggerY + 90, CH_ACCENT, theme.accent(intensity), sectionFade);
            b.colorTrigger(x, triggerY + 120, CH_DARK, theme.dark(intensity), sectionFade);
            b.colorTrigger(x, triggerY + 150, CH_DECO, theme.deco(intensity), sectionFade);
            double const fade = 0.3 + intensity * 0.006;
            if (!calm) b.pulseChannel(x, triggerY + 180, CH_BG, theme.flash(), 0.0, 0.05, fade);
        }

        // Pulsations sur le tempo.
        // Mode Rythme : un temps par virage, même si aucun tempo n'a été estimé.
        bool const pulses = plan.bpm > 0 || cfg.mode == WaveMode::Rhythm;
        if (pulses && !calm && c.beat && j >= LEAD_IN && j < endStart) {
            double const beatSec = plan.bpm > 0 ? 60.0 / plan.bpm : 0.5;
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
    // DÉSACTIVÉ tant que la clé 121 (No Touch) n'est pas confirmée en jeu par
    // le catalogue : ces carrés sont des blocs 1, solides si 121 ne marche pas,
    // et ils peuvent traverser le couloir.
    if (ENABLE_PARALLAX) {
        int const before = b.count();
        int j = rng.range(2, 8);
        while (j < N + 10) {
            bool const isFar = rng.chance(50);
            int const row = rng.range(-1, topRow + 4);
            int const scale = isFar ? rng.range(4, 7) : rng.range(2, 4);
            int const rotation = rng.chance(50) ? 45 : 0;
            std::string extra = ",21,3,22,3,96,1,121,1,64,1,67,1,32," + std::to_string(scale) + ",24," +
                                std::to_string(isFar ? ZLAYER_B5 : ZLAYER_B4) + ",57," +
                                std::to_string(isFar ? GROUP_PARALLAX_FAR : GROUP_PARALLAX_NEAR);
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
        Theme const final = theme.opposite();
        if (!calm) b.pulseChannel(x, triggerY, CH_BG, {255, 255, 255}, 0.0, 0.1, 1.0);
        b.colorTrigger(x, triggerY + 30, CH_BG, final.bg(100), endFade);
        b.colorTrigger(x, triggerY + 60, CH_GROUND, final.ground(100), endFade);
        b.colorTrigger(x, triggerY + 90, CH_ACCENT, final.accent(100), endFade);
        b.colorTrigger(x, triggerY + 120, CH_LINE, final.line(100), endFade);
        b.colorTrigger(x, triggerY + 150, CH_DECO, final.deco(100), endFade);
        for (int k = 1; k <= 3 && !calm; ++k) {
            b.pulseChannel(x + k * 60, triggerY + 180, CH_ACCENT, {255, 255, 255}, 0.0, 0.02, 0.25);
        }
        int const endCol = std::min(N - 1, endStart + LEAD_OUT / 2);
        b.text(endCol * 30, (F[endCol] + C[endCol]) * 15, "GG", 1.2);
    }

    // Textes de départ.
    {
        int const c0 = std::max(C[0], 3);
        auto const& song = officialSong(plan.songID);
        b.text(5 * 30, c0 * 30 * 3 / 4, std::string(modeAscii(cfg.mode)) + " - " +
                   (cfg.gap > 0 ? "Gap " + std::to_string(std::clamp(cfg.gap, 2, 8))
                   : cfg.skill >= 0 ? "Skill " + std::to_string(std::clamp(cfg.skill, 0, 300))
                                   : std::string(difficultyAscii(cfg.difficulty))), 0.45);
        b.text(5 * 30, c0 * 30 / 2, "#" + std::to_string(cfg.seed), 0.35);
        std::string const songText = cfg.customSongID > 0
            ? "Musique custom #" + std::to_string(cfg.customSongID)
            : std::string(song.name);
        b.text(5 * 30, c0 * 30 / 4, "Musique : " + songText, 0.3);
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
