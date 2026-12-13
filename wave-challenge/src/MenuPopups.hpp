#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>

#include "WaveMenuLayer.hpp"

// Popups du menu du mod (Geode 6 : geode::Popup non templatée).

// Options secondaires : thème, réduction des flashs, calage audio du mode
// Rythme, langue, codes de partage, statistiques, réglages du mod.
class WaveOptionsPopup : public geode::Popup {
public:
    static WaveOptionsPopup* create(WaveMenuLayer* owner);

protected:
    bool init(WaveMenuLayer* owner);
    void refresh();

    void onPrevTheme(cocos2d::CCObject*);
    void onNextTheme(cocos2d::CCObject*);
    void onToggleFlashes(cocos2d::CCObject*);
    void onPrevOffset(cocos2d::CCObject*);
    void onNextOffset(cocos2d::CCObject*);
    void onLanguage(cocos2d::CCObject*);
    void onCopyCode(cocos2d::CCObject*);
    void onPasteCode(cocos2d::CCObject*);
    void onStats(cocos2d::CCObject*);
    void onModSettings(cocos2d::CCObject*);

    geode::Ref<WaveMenuLayer> m_owner;
    cocos2d::CCMenu* m_menu = nullptr;
    cocos2d::CCLabelBMFont* m_themeLabel = nullptr;
    cocos2d::CCLabelBMFont* m_offsetLabel = nullptr;
    bool m_reduceFlashes = false;
};

// Liste déroulante des musiques : chansons officielles (et « hasard ») puis
// musiques custom déjà téléchargées sur l'appareil. Choisir une ligne règle
// la chanson comme les flèches / le champ ID du menu.
class SongPickerPopup : public geode::Popup {
public:
    static SongPickerPopup* create(WaveMenuLayer* owner);

protected:
    bool init(WaveMenuLayer* owner);
    void onOfficial(cocos2d::CCObject* sender); // tag = -1..20
    void onCustom(cocos2d::CCObject* sender);   // tag = ID

    geode::Ref<WaveMenuLayer> m_owner;
};
