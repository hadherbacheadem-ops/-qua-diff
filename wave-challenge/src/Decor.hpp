#pragma once

// Outils de rendu partagés par Render.cpp (niveaux générés) et
// Catalogue.cpp (niveau de debug) : couleurs, encodage, écriture d'objets GD.
// Interne au générateur : ne pas inclure depuis le code Geode.

#include "LevelPlan.hpp"

#include <cstdint>
#include <string>

namespace wavegen {

// --- IDs et clés -----------------------------------------------------------
// Sources : gd.py (gd/enums.py, gd/api/objects.py) et gddocs
// (docs/resources/client/level-components/level-string.md).
constexpr int PULSE_TRIGGER_ID = 1006; // gd.py enums.py TriggerType.PULSE
constexpr int MOVE_TRIGGER_ID = 901;   // gd.py enums.py TriggerType.MOVE
constexpr int ALPHA_TRIGGER_ID = 1007; // gd.py enums.py TriggerType.ALPHA
// INCERTAIN : trigger « Zoom Camera » de 2.2. Ni gd.py ni gddocs ne le
// documentent. 1913 et la clé 371 viennent de mémoire. Désactivé dans les
// niveaux générés (ENABLE_CAMERA_ZOOM), testé seulement dans le catalogue.
constexpr int ZOOM_TRIGGER_ID = 1913;
constexpr int ZOOM_KEY = 371;
constexpr bool ENABLE_CAMERA_ZOOM = false;
// Décor de fond en parallaxe : désactivé tant que la clé 121 (No Touch) n'est pas
// confirmée en jeu (voir le catalogue), car il utilise des blocs 1.
constexpr bool ENABLE_PARALLAX = false;

// Points de départ (Start Pos, objet 31) au début de chaque section, désactivés.
// Format : gd.py (StartPosition.to_robtop : kA2 mode, kA3 mini, kA4 vitesse,
// kA8 dual, kA9 = 1, kA11 gravité, clés intégrées à l'objet) ; kA21 = « Disable »
// d'après gddocs (level-start.md, propriétés propres au Start Pos depuis 2.2).
// Confiance moyenne-haute : si kA21 n'était pas lu, la partie démarrerait au
// dernier point de départ. À vérifier en jeu ; mettre à false pour couper.
constexpr bool ENABLE_START_POSITIONS = true;
constexpr int START_POS_ID = 31;

// Textures fixes (en-tête kA6 fond, kA7 sol, kA17 ligne du sol) : les
// textures par défaut, les plus discrètes ; teintées sombre, elles se voient à
// peine. Une texture tirée au hasard donnait des niveaux chargés.
constexpr int BG_TEXTURE = 1;
constexpr int GROUND_TEXTURE = 1;
constexpr int GROUND_LINE = 1;

// Canaux de couleur utilisés par les niveaux générés.
constexpr int CH_ACCENT = 1; // surface du couloir (néon)
constexpr int CH_DARK = 2;   // remplissage
constexpr int CH_DECO = 3;   // décor de fond (semi-transparent ; seulement le décor en parallaxe, désactivé)
constexpr int CH_BG = 1000;
constexpr int CH_GROUND = 1001;
constexpr int CH_LINE = 1002;

// Couches Z (clé 24) : valeurs de l'enum ZLayer de GD (Geode Enums.hpp).
constexpr int ZLAYER_B5 = -5;
constexpr int ZLAYER_B4 = -3;

struct Rgb {
    int r, g, b;
};

// h en degrés, s et v en pourcents. Calcul entier : même résultat partout.
inline Rgb hsv(int h, int s, int v) {
    h = ((h % 360) + 360) % 360;
    s = std::clamp(s, 0, 100);
    v = std::clamp(v, 0, 100);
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

// Base64 URL-safe avec padding (format du texte des objets 914, gd.py encoding.py).
inline std::string base64UrlSafe(std::string const& in) {
    static char const* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    size_t i = 0;
    while (i + 2 < in.size()) {
        uint32_t n = (uint32_t(uint8_t(in[i])) << 16) | (uint32_t(uint8_t(in[i + 1])) << 8) | uint8_t(in[i + 2]);
        out += table[(n >> 18) & 63];
        out += table[(n >> 12) & 63];
        out += table[(n >> 6) & 63];
        out += table[n & 63];
        i += 3;
    }
    if (in.size() - i == 1) {
        uint32_t n = uint32_t(uint8_t(in[i])) << 16;
        out += table[(n >> 18) & 63];
        out += table[(n >> 12) & 63];
        out += "==";
    } else if (in.size() - i == 2) {
        uint32_t n = (uint32_t(uint8_t(in[i])) << 16) | (uint32_t(uint8_t(in[i + 1])) << 8);
        out += table[(n >> 18) & 63];
        out += table[(n >> 12) & 63];
        out += table[(n >> 6) & 63];
        out += '=';
    }
    return out;
}

// Garde l'ASCII imprimable (les polices des textes GD n'ont pas les accents).
inline std::string asciiOnly(std::string const& in) {
    std::string out;
    for (char ch : in) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c >= 0x20 && c < 0x7f) out += ch;
    }
    return out;
}

// Nombre à 2 décimales avec un point, sans printf : printf suit la locale du
// système et écrirait « 0,30 » sur un appareil en français, ce qui casserait
// la chaîne de niveau (séparée par des virgules).
inline std::string fmtFloat(double v) {
    long long hundredths = static_cast<long long>(v * 100.0 + (v >= 0 ? 0.5 : -0.5));
    std::string sign = hundredths < 0 ? "-" : "";
    if (hundredths < 0) hundredths = -hundredths;
    long long const whole = hundredths / 100;
    int const frac = static_cast<int>(hundredths % 100);
    return sign + std::to_string(whole) + "." + (frac < 10 ? "0" : "") + std::to_string(frac);
}

// Coin où se trouve l'angle droit (partie pleine) d'une pente 289.
enum class Corner { BottomRight, BottomLeft, TopRight, TopLeft };

class ObjectBuilder {
public:
    explicit ObjectBuilder(int yOffset) : m_yOffset(yOffset) {}

    // Objet générique : x et y en unités GD (centre), extra = ",clé,valeur..."
    void obj(int id, int x, int y, std::string const& extra = "") {
        m_out += "1," + std::to_string(id) + ",2," + std::to_string(x) + ",3," + std::to_string(y + m_yOffset) +
                 extra + ";";
        ++m_count;
    }

    // Bloc de surface (néon) ou de remplissage (sombre, sans glow).
    void block(int col, int row, bool surface) {
        obj(BLOCK_ID, col * 30 + 15, row * 30 + 15, surface ? ",21,1,22,2" : ",21,2,22,2,96,1");
    }

    // Remplissage sombre des lignes [rowStart, rowEnd) de la colonne col, en un
    // seul bloc étiré verticalement (clé 129) : 1 objet au lieu de n.
    void fill(int col, int rowStart, int rowEnd) {
        int const n = rowEnd - rowStart;
        if (n <= 0) return;
        std::string extra = ",21,2,22,2,96,1";
        if (n != 1) extra += ",129," + std::to_string(n);
        obj(BLOCK_ID, col * 30 + 15, (rowStart + rowEnd) * 15, extra);
    }

    // Pente couvrant les lignes [rowStart, rowStart + h) de la colonne col.
    void slope(int col, int rowStart, int h, Corner corner, std::string const& colors = ",21,1,22,2") {
        std::string extra;
        if (corner == Corner::BottomLeft || corner == Corner::TopLeft) extra += ",4,1";
        if (corner == Corner::TopRight || corner == Corner::TopLeft) extra += ",5,1";
        if (h != 1) extra += ",129," + std::to_string(h);
        extra += colors;
        obj(SLOPE_ID, col * 30 + 15, rowStart * 30 + h * 15, extra);
    }

    void colorTrigger(int x, int y, int channel, Rgb c, double duration) {
        obj(COLOR_TRIGGER_ID, x, y,
            ",7," + std::to_string(c.r) + ",8," + std::to_string(c.g) + ",9," + std::to_string(c.b) + ",10," +
                fmtFloat(duration) + ",23," + std::to_string(channel));
    }

    // Pulse sur un canal de couleur (gd.py PulseColorChannelTrigger : cible en 51, type 52 = 0).
    void pulseChannel(int x, int y, int channel, Rgb c, double fadeIn, double hold, double fadeOut) {
        obj(PULSE_TRIGGER_ID, x, y,
            ",7," + std::to_string(c.r) + ",8," + std::to_string(c.g) + ",9," + std::to_string(c.b) + ",45," +
                fmtFloat(fadeIn) + ",46," + fmtFloat(hold) + ",47," + fmtFloat(fadeOut) + ",48,0,51," +
                std::to_string(channel) + ",52,0");
    }

    // Move trigger (gd.py BaseMoveTrigger/NormalMoveTrigger). INCERTAIN : unité
    // des décalages 28/29 (vérifiée dans le catalogue).
    void moveGroup(int x, int y, int group, int dx, int dy, double duration, int easing = 0) {
        obj(MOVE_TRIGGER_ID, x, y,
            ",28," + std::to_string(dx) + ",29," + std::to_string(dy) + ",10," + fmtFloat(duration) + ",30," +
                std::to_string(easing) + ",51," + std::to_string(group));
    }

    void alphaGroup(int x, int y, int group, double opacity, double duration) {
        obj(ALPHA_TRIGGER_ID, x, y,
            ",51," + std::to_string(group) + ",35," + fmtFloat(opacity) + ",10," + fmtFloat(duration));
    }

    void text(int x, int y, std::string const& s, double scale) {
        obj(TEXT_ID, x, y, ",31," + base64UrlSafe(asciiOnly(s)) + ",32," + fmtFloat(scale));
    }

    std::string const& objects() const { return m_out; }
    int count() const { return m_count; }

private:
    std::string m_out;
    int m_count = 0;
    int m_yOffset;
};

// Entrée de la chaîne de couleurs kS38 (gddocs color-string.md).
inline std::string colorEntry(int channel, Rgb c, double opacity = 1.0) {
    return "1_" + std::to_string(c.r) + "_2_" + std::to_string(c.g) + "_3_" + std::to_string(c.b) + "_6_" +
           std::to_string(channel) + "_7_" + (opacity >= 1.0 ? std::string("1") : fmtFloat(opacity)) + "|";
}

} // namespace wavegen
