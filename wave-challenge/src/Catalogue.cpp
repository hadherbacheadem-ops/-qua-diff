#include "Decor.hpp"
#include "Generator.hpp"
#include "LevelPlan.hpp"

#include <string>
#include <vector>

// Niveau catalogue (debug) : un couloir plat et large, en 0.5x. La wave glisse
// sur le sol (relâché). Au-dessus du plafond, une galerie d'objets candidats ;
// dans le couloir, une étiquette par objet qui dit quoi observer.
// Ordre : objets statiques, puis triggers, puis tests de gameplay sans danger,
// puis en tout dernier le seul test qui peut tuer (No Touch).

namespace wavegen {

namespace {

constexpr int CAT_CEIL = 4;      // plafond du couloir (ligne)
constexpr int ITEM_ROW_Y = 6 * 30 + 15; // centre des objets de la galerie
constexpr int LABEL_Y = 80;      // étiquettes dans le couloir
constexpr int LABEL2_Y = 55;
constexpr int SPACING = 9;       // colonnes entre deux objets

// Canaux de test.
constexpr int CH_RED = 3;
constexpr int CH_GREEN = 4;
constexpr int CH_DECO_TEST = 5;
constexpr int CH_YELLOW = 6;

struct Item {
    int id;
    std::string extra;
    std::string label;
    std::string label2;
};

} // namespace

WaveLevel renderCatalogue(int yOffset) {
    ObjectBuilder b(yOffset);
    std::vector<Item> gallery = {
        {BLOCK_ID, ",21,3,22,4", "1 : 21=rouge 22=vert", "quelle partie est rouge ?"},
        {BLOCK_ID, ",21,3", "1 : 21 rouge seul", ""},
        {BLOCK_ID, ",22,4", "1 : 22 vert seul", ""},
        {BLOCK_ID, "", "1 : defaut", ""},
        {SLOPE_ID, "", "289 sans flip", "attendu : montee / (BR)"},
        {SLOPE_ID, ",4,1", "289 flipX", "attendu : descente (BL)"},
        {SLOPE_ID, ",5,1", "289 flipY", "attendu : TR"},
        {SLOPE_ID, ",4,1,5,1", "289 flipX+Y", "attendu : TL"},
        {SLOPE_ID, ",129,2", "289 scaleY=2 (129)", "doit faire 1x2 blocs"},
        {SLOPE_ID, ",21,3,22,4", "289 : 21=rouge 22=vert", ""},
        {SIZE_MINI_ID, "", "101 portail mini", ""},
        {SIZE_NORMAL_ID, "", "99 portail normal", ""},
        {GRAVITY_FLIP_ID, "", "11 gravite inversee", "(jaune)"},
        {GRAVITY_NORMAL_ID, "", "10 gravite normale", "(bleu)"},
        {DUAL_ON_ID, "", "286 dual", ""},
        {DUAL_OFF_ID, "", "287 fin dual", ""},
        {SPEED_PORTALS[0], "", "200 vitesse 0.5x", ""},
        {SPEED_PORTALS[1], "", "201 vitesse 1x", ""},
        {SPEED_PORTALS[2], "", "202 vitesse 2x", ""},
        {SPEED_PORTALS[3], "", "203 vitesse 3x", ""},
        {SPEED_PORTALS[4], "", "1334 vitesse 4x", ""},
        {BLOCK_ID, ",21,5,22,5,96,1,121,1,32,3,6,45,24,-3", "deco : bloc 1 + 121 + B4", "carre violet translucide"},
        {BLOCK_ID, ",21,5,22,5,96,1,121,1,32,5,24,-5", "deco : bloc 1 + 121 + B5", "doit etre derriere"},
    };

    int col = 14;
    for (auto const& it : gallery) {
        int const x = col * 30 + 15;
        b.obj(it.id, x, ITEM_ROW_Y, it.extra);
        b.text(x, LABEL_Y, it.label, 0.32);
        if (!it.label2.empty()) b.text(x, LABEL2_Y, it.label2, 0.28);
        col += SPACING;
    }

    int const triggerY = 14 * 30;

    // Pulse 1006 sur le fond.
    {
        int const x = col * 30 + 15;
        b.text(x, LABEL_Y, "PULSE 1006 : le fond", 0.32);
        b.text(x, LABEL2_Y, "doit flasher en blanc ici", 0.28);
        b.pulseChannel(x + 60, triggerY, CH_BG, {255, 255, 255}, 0.0, 0.2, 0.8);
        col += SPACING + 2;
    }
    // Move 901 sur un groupe : déplacement de 30 en Y.
    {
        int const x = col * 30 + 15;
        b.obj(BLOCK_ID, x + 90, ITEM_ROW_Y, ",21,4,22,4,121,1,57,9");
        b.text(x, LABEL_Y, "MOVE 901 : carre vert", 0.32);
        b.text(x, LABEL2_Y, "monte de 1 bloc ? (3 = unite 10)", 0.28);
        b.moveGroup(x + 60, triggerY, 9, 0, 30, 1.0);
        col += SPACING + 2;
    }
    // Alpha 1007 sur un groupe.
    {
        int const x = col * 30 + 15;
        b.obj(BLOCK_ID, x + 90, ITEM_ROW_Y, ",21,3,22,3,121,1,57,10");
        b.text(x, LABEL_Y, "ALPHA 1007 : carre rouge", 0.32);
        b.text(x, LABEL2_Y, "devient transparent", 0.28);
        b.alphaGroup(x + 60, triggerY, 10, 0.15, 1.0);
        col += SPACING + 2;
    }
    // Color 899 sur un canal.
    {
        int const x = col * 30 + 15;
        b.obj(BLOCK_ID, x + 90, ITEM_ROW_Y, ",21,6,22,6,121,1");
        b.text(x, LABEL_Y, "COLOR 899 : carre jaune", 0.32);
        b.text(x, LABEL2_Y, "devient bleu", 0.28);
        b.colorTrigger(x + 60, triggerY, CH_YELLOW, {40, 90, 255}, 1.0);
        col += SPACING + 2;
    }
    // Zoom caméra (INCERTAIN), puis retour à 1.
    {
        int const x = col * 30 + 15;
        b.text(x, LABEL_Y, "ZOOM 1913 (incertain)", 0.32);
        b.text(x, LABEL2_Y, "l'ecran dezoome puis revient", 0.28);
        b.obj(ZOOM_TRIGGER_ID, x + 60, triggerY, "," + std::to_string(ZOOM_KEY) + ",0.70,10,1.00");
        b.obj(ZOOM_TRIGGER_ID, x + 60 + 8 * 30, triggerY, "," + std::to_string(ZOOM_KEY) + ",1.00,10,1.00");
        col += SPACING + 6;
    }

    // Tests de gameplay sans danger (couloir de 4 lignes).
    struct Live {
        int id;
        std::string extra;
        int y;
        std::string label;
        std::string label2;
    };
    std::vector<Live> live = {
        {SPEED_PORTALS[0], ",129,3.00", 60, "200 etire (129=3)", "pas de changement : deja 0.5x"},
        {SIZE_MINI_ID, "", 15 + 15, "101 en glissade", "tu deviens mini"},
        {SIZE_NORMAL_ID, "", 15 + 15, "99 en glissade", "tu redeviens normal"},
        {GRAVITY_FLIP_ID, "", 15 + 15, "11 gravite inversee", "relache : glisse au plafond ?"},
        {GRAVITY_NORMAL_ID, "", CAT_CEIL * 30 - 15, "10 gravite normale", "relache : retour au sol"},
    };
    for (auto const& it : live) {
        int const x = col * 30 + 15;
        b.text(x - 60, LABEL_Y + 15, it.label, 0.32);
        b.text(x - 60, LABEL2_Y + 15, it.label2, 0.28);
        b.obj(it.id, x + 60, it.y, it.extra);
        col += SPACING + 3;
    }

    // Dernier test (peut tuer) : un bloc 121 « No Touch » dans le couloir.
    {
        int const x = col * 30 + 15;
        b.text(x - 60, LABEL_Y + 15, "121 No Touch : tu dois passer", 0.32);
        b.text(x - 60, LABEL2_Y + 15, "a travers (si mort : 121 KO)", 0.28);
        b.obj(BLOCK_ID, x + 90, 15, ",21,5,22,5,96,1,121,1,32,1");
        col += SPACING + 4;
    }
    int const totalCols = col + 6;

    // Couloir : sol = sol du jeu, plafond plat à CAT_CEIL, une ligne de remplissage.
    for (int j = 0; j < totalCols; ++j) {
        b.block(j, CAT_CEIL, true);
        b.block(j, CAT_CEIL + 1, false);
    }
    b.text(4 * 30, LABEL_Y, "CATALOGUE DEBUG", 0.45);
    b.text(4 * 30, LABEL2_Y, "relache : glisse au sol", 0.3);
    b.text((totalCols - 3) * 30, LABEL_Y, "FIN", 0.6);

    std::string header = "kS38,";
    header += colorEntry(CH_BG, {30, 30, 60});
    header += colorEntry(CH_GROUND, {20, 20, 40});
    header += colorEntry(CH_LINE, {255, 255, 255});
    header += colorEntry(CH_ACCENT, {0, 230, 255});
    header += colorEntry(CH_DARK, {15, 15, 30});
    header += colorEntry(CH_RED, {255, 30, 30});
    header += colorEntry(CH_GREEN, {30, 255, 60});
    header += colorEntry(CH_DECO_TEST, {180, 80, 255}, 0.5);
    header += colorEntry(CH_YELLOW, {255, 230, 0});
    header += ",kA1,0,kA2,4,kA3,0,kA4,1,kA6,1,kA7,1,kA17,1,kA8,0;";

    WaveLevel out;
    out.levelString = header + b.objects();
    out.objectCount = b.count();
    out.songID = 0;
    out.estimatedSeconds = static_cast<int>(totalCols / BLOCKS_PER_SECOND[0]) + 1;
    return out;
}

} // namespace wavegen
