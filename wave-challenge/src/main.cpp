#include <Geode/Geode.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "WaveMenuLayer.hpp"
#include "WaveSession.hpp"

using namespace geode::prelude;

namespace {

CCMenuItemSpriteExtra* textButton(char const* text, char const* bg, CCObject* target, SEL_MenuHandler cb) {
    auto spr = ButtonSprite::create(text, "goldFont.fnt", bg, .8f);
    return CCMenuItemSpriteExtra::create(spr, target, cb);
}

} // namespace

// Bouton « Wave » du menu principal : ouvre le menu du mod.
class $modify(WaveMainMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        // Un lancement automatique qui n'est pas passé par le menu du mod ne
        // doit pas se déclencher plus tard.
        wave::consumeAutoStart();
        wave::clearLaunchGuard();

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

// PlayLayer : HUD (survie, défi du jour), morts, réussites, catalogue en entraînement.
class $modify(WavePlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* hud = nullptr;
        bool deathCounted = false;
        bool quitting = false;
    };

    void updateWaveHud() {
        auto hud = m_fields->hud;
        if (!hud) return;
        std::string text;
        switch (wave::currentKind()) {
            case wave::SessionKind::Survival:
                text = fmt::format("Etape {} - Vies {}", wave::survivalStage(), wave::survivalLives());
                break;
            case wave::SessionKind::Daily:
                text = fmt::format("Defi du jour - record {}%", wave::dailyBestPercent(wave::todayKey()));
                break;
            case wave::SessionKind::Catalogue:
                text = "Catalogue (debug)";
                break;
            default:
                break;
        }
        if (m_isPracticeMode && wave::currentKind() != wave::SessionKind::Catalogue &&
            wave::currentKind() != wave::SessionKind::Normal) {
            text += " (entrainement : ne compte pas)";
        }
        hud->setString(text.c_str());
        hud->setVisible(!text.empty());
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        if (!wave::isGenerated(m_level)) return;

        auto win = CCDirector::get()->getWinSize();
        auto hud = CCLabelBMFont::create("", "goldFont.fnt");
        hud->setAnchorPoint({0.f, 1.f});
        hud->setScale(0.45f);
        hud->setPosition({8.f, win.height - 8.f});
        hud->setID("wave-hud"_spr);
        this->addChild(hud, 1000);
        m_fields->hud = hud;
        this->updateWaveHud();

        if (wave::currentKind() == wave::SessionKind::Catalogue && !m_isPracticeMode) {
            this->togglePracticeMode(true);
        }
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->deathCounted = false;
        this->updateWaveHud();
    }

    void togglePracticeMode(bool practiceMode) {
        PlayLayer::togglePracticeMode(practiceMode);
        this->updateWaveHud();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        // GD appelle destroyPlayer avec l'objet anti-triche au début du niveau :
        // ce n'est pas une mort.
        if (wave::isGenerated(m_level) && object != m_anticheatSpike && !m_fields->deathCounted &&
            !m_fields->quitting) {
            m_fields->deathCounted = true; // dual : une seule mort par tentative
            wave::onAttemptDeath(this->getCurrentPercentInt(), m_isPracticeMode);
            this->updateWaveHud();
            if (wave::survivalGameOverPending()) {
                m_fields->quitting = true;
                this->runAction(CCSequence::create(
                    CCDelayTime::create(0.5f),
                    CCCallFunc::create(this, callfunc_selector(WavePlayLayer::onWaveGameOver)),
                    nullptr
                ));
            }
        }
        PlayLayer::destroyPlayer(player, object);
    }

    void onWaveGameOver() {
        // Retour au menu du mod (hook EditLevelLayer::scene), qui affiche le bilan.
        this->onQuit();
    }

    void levelComplete() {
        if (wave::isGenerated(m_level)) wave::onLevelCompleted(m_isPracticeMode);
        PlayLayer::levelComplete();
    }
};

// Menu pause : « Nouveau » (partie normale), « Sauver », « Copier seed ».
class $modify(WavePauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto playLayer = PlayLayer::get();
        if (!playLayer || !wave::isGenerated(playLayer->m_level)) return;
        auto const kind = wave::currentKind();
        if (kind == wave::SessionKind::Catalogue) return;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("wave-challenge-menu"_spr);
        menu->setPosition({winSize.width - 75.f, 30.f});

        float y = 0.f;
        auto copyBtn = textButton("Copier seed", "GJ_button_04.png", this, menu_selector(WavePauseLayer::onWaveCopySeed));
        copyBtn->setPosition({0.f, y});
        menu->addChild(copyBtn);
        y += 40.f;
        if (kind != wave::SessionKind::Survival) {
            auto saveBtn = textButton("Sauver", "GJ_button_02.png", this, menu_selector(WavePauseLayer::onWaveSave));
            saveBtn->setPosition({0.f, y});
            menu->addChild(saveBtn);
            y += 40.f;
        }
        if (kind == wave::SessionKind::Normal) {
            auto newBtn = textButton("Nouveau", "GJ_button_01.png", this, menu_selector(WavePauseLayer::onWaveNew));
            newBtn->setPosition({0.f, y});
            menu->addChild(newBtn);
        }
        this->addChild(menu, 10);
    }

    void onWaveNew(CCObject* sender) {
        // Quitte proprement via GD (musique, nettoyage du PlayLayer…). Le hook
        // EditLevelLayer::scene renvoie vers WaveMenuLayer, qui relance un niveau.
        wave::requestAutoStart();
        PauseLayer::onQuit(sender);
    }

    void onWaveSave(CCObject*) { wave::saveCurrentToMyLevels(); }

    void onWaveCopySeed(CCObject*) { wave::copySeedToClipboard(wave::currentSeed()); }
};

// Écran de fin : « Suivant » (partie normale), étape suivante automatique (survie).
class $modify(WaveEndLevelLayer, EndLevelLayer) {
    struct Fields {
        bool advancing = false;
    };

    void customSetup() {
        EndLevelLayer::customSetup();

        if (!m_playLayer || !wave::isGenerated(m_playLayer->m_level) || !m_mainLayer) return;
        auto const kind = wave::currentKind();
        if (kind != wave::SessionKind::Normal && kind != wave::SessionKind::Survival) return;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("wave-challenge-end-menu"_spr);
        // Coin bas droit de l'écran : à l'écart des boutons de GD, centrés.
        menu->setPosition({winSize.width - 80.f, 35.f});

        bool const survival = kind == wave::SessionKind::Survival && wave::survivalActive();
        auto nextBtn = textButton(survival ? "Etape suivante" : "Suivant", "GJ_button_01.png", this,
                                  menu_selector(WaveEndLevelLayer::onWaveNext));
        nextBtn->setPosition({0.f, 0.f});
        menu->addChild(nextBtn);
        m_mainLayer->addChild(menu, 10);

        if (survival) {
            // Enchaîne tout seul après un court instant.
            this->runAction(CCSequence::create(
                CCDelayTime::create(2.f),
                CCCallFunc::create(this, callfunc_selector(WaveEndLevelLayer::onWaveAutoNext)),
                nullptr
            ));
        }
    }

    void onWaveAutoNext() { this->onWaveNext(this); }

    void onWaveNext(CCObject* sender) {
        if (m_fields->advancing) return;
        m_fields->advancing = true;
        wave::requestAutoStart();
        EndLevelLayer::onMenu(sender);
    }
};

// En quittant un niveau « éditeur », GD ouvre sa page (EditLevelLayer).
// Notre niveau temporaire n'en a pas : on renvoie au menu du mod.
class $modify(WaveEditLevelLayer, EditLevelLayer) {
    static CCScene* scene(GJGameLevel* level) {
        if (wave::isGenerated(level)) {
            wave::onLeftGeneratedLevel();
            return WaveMenuLayer::scene();
        }
        return EditLevelLayer::scene(level);
    }
};
