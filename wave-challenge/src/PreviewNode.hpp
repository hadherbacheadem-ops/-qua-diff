#pragma once

#include <Geode/Geode.hpp>

#include "Generator.hpp"

// Aperçu miniature d'un niveau généré : couloir (remplissage sombre, bords
// néon), trajectoire de la wave, couloir miroir en Dual, marqueurs de portails.
// Tout le niveau tient dans le cadre (échelles horizontale et verticale séparées).
class PreviewNode : public cocos2d::CCNode {
public:
    static PreviewNode* create(cocos2d::CCSize const& size);
    void setPreview(WavePreview const& preview);

protected:
    bool init(cocos2d::CCSize const& size);

    cocos2d::CCDrawNode* m_draw = nullptr;
};
