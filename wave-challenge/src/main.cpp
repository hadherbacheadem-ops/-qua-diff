#include <Geode/Geode.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "Practice.hpp"
#include "Strings.hpp"
#include "WaveMenuLayer.hpp"
#include "WaveSession.hpp"

using namespace geode::prelude;

namespace {

CCMenuItemSpriteExtra* textButton(char const* text, char const* bg, CCObject* target, SEL_MenuHandler cb) {
    auto spr = ButtonSprite::create(text, "goldFont.fnt", bg, .8f);
    return CCMenuItemSpriteExtra::create(spr, target, cb);
}

// Scène à afficher en quittant un niveau généré : la page de la copie
// sauvegardée si « Éditeur » a été demandé, sinon le menu du mod (qui
// enchaîne l'étape de survie / le niveau suivant, ou affiche le bilan).
CCScene* sceneAfterGeneratedLevel() {
    wave::onLeftGeneratedLevel();
    if (auto saved = wave::consumeEditorLevel()) return EditLevelLayer::scene(saved);
    return WaveMenuLayer::scene();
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
        // Filet : si GD est revenu ici depuis un niveau généré sans passer par
        // nos hooks de retour, on clôt proprement la partie (survie abandonnée).
        if (wave::currentKind() != wave::SessionKind::None) wave::onLeftGeneratedLevel();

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
                text = fmt::format("{} {} - {} {}", wave::tr("Etape", "Stage"), wave::survivalStage(),
                                   wave::tr("Vies", "Lives"), wave::survivalLives());
                break;
            case wave::SessionKind::Daily:
                text = fmt::format("{} - record {}%", wave::tr("Defi du jour", "Daily"),
                                   wave::dailyBestPercent(wave::todayKey()));
                break;
            case wave::SessionKind::Catalogue:
                text = "Catalogue (debug)";
                break;
            default:
                break;
        }
        if ((m_isPracticeMode || m_isTestMode) && wave::currentKind() != wave::SessionKind::Catalogue &&
            wave::currentKind() != wave::SessionKind::Normal) {
            text += wave::tr(" (entrainement : ne compte pas)", " (practice: not counted)");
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
        wave::onPlayStarted();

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
            int const column = m_player1 ? static_cast<int>(m_player1->getPositionX() / 30.f) : 0;
            wave::onAttemptDeath(this->getCurrentPercentInt(), m_isPracticeMode || m_isTestMode, column);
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
        // Retour au menu du mod (hooks de retour ci-dessous), qui affiche le bilan.
        this->onQuit();
    }

    void levelComplete() {
        if (wave::isGenerated(m_level)) wave::onLevelCompleted(m_isPracticeMode || m_isTestMode);
        PlayLayer::levelComplete();
    }
};

// Menu pause : « Nouveau » (partie normale), « Sauver », « Éditeur »,
// « Copier seed », « Code » (code de partage), et entraînement par section.
class $modify(WavePauseLayer, PauseLayer) {
    struct Fields {
        bool leaving = false;
    };

    void customSetup() {
        PauseLayer::customSetup();

        auto playLayer = PlayLayer::get();
        if (!playLayer || !wave::isGenerated(playLayer->m_level)) return;
        auto const kind = wave::currentKind();
        if (kind == wave::SessionKind::Catalogue) return;
        using wave::tr;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("wave-challenge-menu"_spr);
        menu->setPosition({winSize.width - 70.f, 28.f});

        float y = 0.f;
        auto add = [&](char const* text, char const* bg, SEL_MenuHandler cb) {
            auto btn = textButton(text, bg, this, cb);
            btn->setScale(0.85f);
            btn->setPosition({0.f, y});
            menu->addChild(btn);
            y += 36.f;
        };
        add(tr("Copier seed", "Copy seed"), "GJ_button_04.png", menu_selector(WavePauseLayer::onWaveCopySeed));
        add("Code", "GJ_button_04.png", menu_selector(WavePauseLayer::onWaveCopyCode));
        if (kind != wave::SessionKind::Survival) {
            add(tr("Sauver", "Save"), "GJ_button_02.png", menu_selector(WavePauseLayer::onWaveSave));
            add(tr("Editeur", "Editor"), "GJ_button_02.png", menu_selector(WavePauseLayer::onWaveEditor));
        }
        if (kind == wave::SessionKind::Normal) {
            add(tr("Nouveau", "New"), "GJ_button_01.png", menu_selector(WavePauseLayer::onWaveNew));
        }
        this->addChild(menu, 10);

        // Entraînement par section (points de départ désactivés posés par le
        // générateur) : pas en survie, où il servirait à tricher.
        if (kind == wave::SessionKind::Survival) return;
        auto const starts = wave::practice::startPositions(playLayer);
        if (starts.empty()) return;
        int const count = static_cast<int>(starts.size()) + 1;
        int const current = wave::practice::currentSection(playLayer, starts);

        auto sectionMenu = CCMenu::create();
        sectionMenu->setID("wave-section-menu"_spr);
        sectionMenu->setPosition({95.f, 30.f});
        // Le libellé va dans le PauseLayer : un CCMenu n'accepte que des items.
        auto label = CCLabelBMFont::create(
            fmt::format("{} {}/{}", tr("Section", "Section"), current + 1, count).c_str(), "goldFont.fnt");
        label->setScale(0.55f);
        label->limitLabelWidth(100.f, 0.55f, 0.2f);
        label->setPosition({95.f, 30.f});
        label->setID("wave-section-label"_spr);
        this->addChild(label, 10);
        auto makeArrow = [&](bool right) {
            auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
            spr->setScale(0.6f);
            spr->setFlipX(right);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(WavePauseLayer::onWaveSection));
            btn->setTag(right ? 1 : -1);
            btn->setPosition({right ? 70.f : -70.f, 0.f});
            sectionMenu->addChild(btn);
        };
        makeArrow(false);
        makeArrow(true);
        this->addChild(sectionMenu, 10);
    }

    void onWaveNew(CCObject* sender) {
        if (m_fields->leaving) return;
        m_fields->leaving = true;
        // Quitte proprement via GD (musique, nettoyage du PlayLayer…). Le hook
        // de retour renvoie vers WaveMenuLayer, qui relance un niveau.
        wave::requestAutoStart();
        PauseLayer::onQuit(sender);
    }

    void onWaveEditor(CCObject* sender) {
        if (m_fields->leaving) return;
        if (!wave::requestOpenInEditor()) return;
        m_fields->leaving = true;
        // Le hook de retour ouvre la page de la copie sauvegardée.
        PauseLayer::onQuit(sender);
    }

    void onWaveSection(CCObject* sender) {
        if (m_fields->leaving) return;
        auto playLayer = PlayLayer::get();
        if (!playLayer || !sender) return;
        auto const starts = wave::practice::startPositions(playLayer);
        if (starts.empty()) return;
        int const count = static_cast<int>(starts.size()) + 1;
        int const current = wave::practice::currentSection(playLayer, starts);
        int const target = ((current + static_cast<CCNode*>(sender)->getTag()) % count + count) % count;
        m_fields->leaving = true;
        wave::practice::goToSection(playLayer, target);
        PauseLayer::onResume(sender); // peut détruire ce PauseLayer : plus rien après
    }

    void onWaveSave(CCObject*) { wave::saveCurrentToMyLevels(); }

    void onWaveCopySeed(CCObject*) { wave::copySeedToClipboard(wave::currentSeed()); }

    void onWaveCopyCode(CCObject*) { wave::copyShareCode(wave::currentShareCode()); }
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
        auto nextBtn = textButton(survival ? wave::tr("Etape suivante", "Next stage") : wave::tr("Suivant", "Next"),
                                  "GJ_button_01.png", this,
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

// Retour d'un niveau généré (PlayLayer::onQuit, EndLevelLayer::onMenu).
// GD revient à la « dernière scène » d'après GameManager::m_sceneEnum : sans
// précaution, c'était celle du menu principal (le menu du mod ne la change
// pas), et GD y retournait directement : « Étape suivante », le game over de
// la survie et « Nouveau » finissaient au menu principal. On intercepte donc
// ici le retour pour nos niveaux, et launch() met aussi m_sceneEnum = 3
// (« page du niveau », comme EditLevelLayer::onPlay) pour que le hook
// EditLevelLayer::scene ci-dessous serve de second filet.
class $modify(WaveGameManager, GameManager) {
    void returnToLastScene(GJGameLevel* level) {
        if (wave::isGenerated(level)) {
            CCDirector::get()->replaceScene(CCTransitionFade::create(0.5f, sceneAfterGeneratedLevel()));
            return;
        }
        GameManager::returnToLastScene(level);
    }
};

// En quittant un niveau « éditeur », GD ouvre sa page (EditLevelLayer).
// Notre niveau temporaire n'en a pas : on renvoie au menu du mod.
class $modify(WaveEditLevelLayer, EditLevelLayer) {
    static CCScene* scene(GJGameLevel* level) {
        if (wave::isGenerated(level)) return sceneAfterGeneratedLevel();
        return EditLevelLayer::scene(level);
    }
};
