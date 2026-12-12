#include <Geode/Geode.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "WaveMenuLayer.hpp"
#include "WaveSession.hpp"

using namespace geode::prelude;

// Bouton « Wave » du menu principal : ouvre le menu du mod.
class $modify(WaveMainMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        // Un « Suivant » qui n'est pas passé par le menu du mod ne doit pas
        // relancer de niveau plus tard.
        wave::consumeAutoStart();

        auto label = CCLabelBMFont::create("Wave", "bigFont.fnt");
        auto sprite = CircleButtonSprite::create(label, CircleBaseColor::Green, CircleBaseSize::MediumAlt);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(WaveMainMenuLayer::onWaveChallenges));
        button->setID("wave-challenge-button"_spr);

        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(button);
            menu->updateLayout();
        }
        return true;
    }

    void onWaveChallenges(CCObject*) {
        CCDirector::get()->replaceScene(CCTransitionFade::create(0.5f, WaveMenuLayer::scene()));
    }
};

// Menu pause d'un challenge généré : « Nouveau » et « Sauver ».
class $modify(WavePauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto playLayer = PlayLayer::get();
        if (!playLayer || !wave::isGenerated(playLayer->m_level)) return;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("wave-challenge-menu"_spr);
        menu->setPosition({winSize.width - 75.f, 30.f});

        auto newBtn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Nouveau", "goldFont.fnt", "GJ_button_01.png", .8f),
            this, menu_selector(WavePauseLayer::onWaveNew)
        );
        auto saveBtn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Sauver", "goldFont.fnt", "GJ_button_02.png", .8f),
            this, menu_selector(WavePauseLayer::onWaveSave)
        );
        newBtn->setPosition({0.f, 0.f});
        saveBtn->setPosition({0.f, 40.f});
        menu->addChild(newBtn);
        menu->addChild(saveBtn);
        this->addChild(menu, 10);
    }

    void onWaveNew(CCObject* sender) {
        // Quitte proprement via GD (musique, nettoyage du PlayLayer…). Le hook
        // EditLevelLayer::scene renvoie vers WaveMenuLayer, qui relance un niveau.
        wave::requestAutoStart();
        PauseLayer::onQuit(sender);
    }

    void onWaveSave(CCObject*) {
        wave::saveCurrentToMyLevels();
    }
};

// Écran de fin d'un challenge généré : bouton « Suivant ».
class $modify(WaveEndLevelLayer, EndLevelLayer) {
    void customSetup() {
        EndLevelLayer::customSetup();

        if (!m_playLayer || !wave::isGenerated(m_playLayer->m_level) || !m_mainLayer) return;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("wave-challenge-end-menu"_spr);
        // Coin bas droit de l'écran : à l'écart des boutons de GD, centrés.
        menu->setPosition({winSize.width - 70.f, 35.f});

        auto nextBtn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Suivant", "goldFont.fnt", "GJ_button_01.png", .8f),
            this, menu_selector(WaveEndLevelLayer::onWaveNext)
        );
        nextBtn->setPosition({0.f, 0.f});
        menu->addChild(nextBtn);
        m_mainLayer->addChild(menu, 10);
    }

    void onWaveNext(CCObject* sender) {
        wave::requestAutoStart();
        EndLevelLayer::onMenu(sender);
    }
};

// Compteur de challenges terminés (hors mode entraînement).
class $modify(WavePlayLayer, PlayLayer) {
    void levelComplete() {
        if (wave::isGenerated(m_level) && !m_isPracticeMode) {
            wave::onGeneratedLevelCompleted();
        }
        PlayLayer::levelComplete();
    }
};

// En quittant un niveau « éditeur », GD ouvre sa page (EditLevelLayer).
// Notre niveau temporaire n'en a pas : on renvoie au menu du mod.
class $modify(WaveEditLevelLayer, EditLevelLayer) {
    static CCScene* scene(GJGameLevel* level) {
        if (wave::isGenerated(level)) return WaveMenuLayer::scene();
        return EditLevelLayer::scene(level);
    }
};
