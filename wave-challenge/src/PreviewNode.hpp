#pragma once

#include <Geode/Geode.hpp>

#include <vector>

#include "Generator.hpp"

// Aperçu miniature d'un niveau généré : couloir (remplissage sombre, bords
// néon), trajectoire de la wave, couloir miroir en Dual, marqueurs de portails.
// Tout le niveau tient dans le cadre (échelles horizontale et verticale séparées).
class PreviewNode : public cocos2d::CCNode {
public:
    static PreviewNode* create(cocos2d::CCSize const& size);
    // deaths : colonnes où le joueur est mort sur ce niveau (carte des
    // morts), dessinées en petits traits rouges sous le couloir. Vide = rien.
    void setPreview(WavePreview const& preview, std::vector<int> const& deaths = {});

protected:
    bool init(cocos2d::CCSize const& size);

    cocos2d::CCDrawNode* m_draw = nullptr;
};

// Petit aperçu du gap choisi dans le menu : une wave qui rebondit à 45° entre
// le sol et le plafond d'un couloir de `gap` blocs. Plus le gap est petit,
// plus les zigzags sont serrés.
class GapPreviewNode : public cocos2d::CCNode {
public:
    static GapPreviewNode* create(cocos2d::CCSize const& size);
    void setGap(int gap);

protected:
    bool init(cocos2d::CCSize const& size);

    cocos2d::CCDrawNode* m_draw = nullptr;
};
