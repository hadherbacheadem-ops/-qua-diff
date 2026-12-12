#include <Geode/Geode.hpp>
#include <Geode/modify/EditLevelLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

#include <random>

#include "Generator.hpp"

using namespace geode::prelude;

namespace {

// Niveau généré en cours. Il n'est enregistré nulle part : c'est un niveau
// « éditeur » temporaire, que GD joue comme un test de niveau.
Ref<GJGameLevel> s_current;
// Mis à true par « Nouveau challenge » dans le menu pause : au retour au menu,
// on relance directement un nouveau niveau.
bool s_startNewOnMenu = false;

int indexOf(std::string const& value, std::initializer_list<char const*> options, int fallback) {
    int i = 0;
    for (auto opt : options) {
        if (value == opt) return i;
        ++i;
    }
    return fallback;
}

uint32_t pickSeed(bool allowFixed) {
    if (allowFixed) {
        auto fixed = Mod::get()->getSettingValue<int64_t>("seed");
        if (fixed > 0) return static_cast<uint32_t>(fixed);
    }
    static std::random_device rd;
    return rd() % 999999999u + 1u;
}

WaveConfig readConfig(uint32_t seed) {
    auto mod = Mod::get();
    WaveConfig cfg;
    cfg.difficulty = indexOf(mod->getSettingValue<std::string>("difficulty"),
                             {"Facile", "Normal", "Difficile", "Extrême"}, 1);
    cfg.length = static_cast<int>(mod->getSettingValue<int64_t>("length"));
    cfg.height = static_cast<int>(mod->getSettingValue<int64_t>("height"));
    cfg.mini = mod->getSettingValue<bool>("mini");
    cfg.speed = indexOf(mod->getSettingValue<std::string>("speed"),
                        {"0.5x", "1x", "2x", "3x", "4x"}, 1);
    cfg.speedChanges = mod->getSettingValue<bool>("speed-changes");
    cfg.randomColors = mod->getSettingValue<bool>("random-colors");
    cfg.yOffset = static_cast<int>(mod->getSettingValue<int64_t>("y-offset"));
    cfg.seed = seed;
    return cfg;
}

GJGameLevel* makeLevel(uint32_t seed) {
    auto result = generateWaveLevel(readConfig(seed));
    log::info("Wave challenge généré : seed {}, {} objets", seed, result.objectCount);

    auto level = GJGameLevel::create();
    level->m_levelName = fmt::format("Wave #{}", seed);
    level->m_creatorName = "Random Wave Challenges";
    // Format des niveaux sauvegardés par GD : gzip + base64.
    level->m_levelString = ZipUtils::compressString(result.levelString, false, 0, 0);
    level->m_levelType = GJLevelType::Editor;
    level->m_audioTrack = result.songID;
    level->m_isEditable = true;
    level->m_levelVersion = 1;
    s_current = level;
    return level;
}

bool isGenerated(GJGameLevel* level) {
    return level && s_current && level == s_current.data();
}

void playNewChallenge(bool allowFixedSeed) {
    auto level = makeLevel(pickSeed(allowFixedSeed));
    CCDirector::get()->replaceScene(CCTransitionFade::create(0.5f, PlayLayer::scene(level, false)));
}

void saveCurrentToMyLevels() {
    if (!s_current) return;
    auto saved = GameLevelManager::sharedState()->createNewLevel();
    saved->m_levelName = s_current->m_levelName;
    saved->m_levelString = s_current->m_levelString;
    saved->m_audioTrack = s_current->m_audioTrack;
    Notification::create(
        fmt::format("« {} » ajouté à tes niveaux créés", std::string(s_current->m_levelName)),
        NotificationIcon::Success
    )->show();
}

std::string settingsSummary() {
    auto mod = Mod::get();
    auto seed = mod->getSettingValue<int64_t>("seed");
    return fmt::format(
        "Difficulté : <cy>{}</c>\nLongueur : <cy>{}</c> blocs, hauteur : <cy>{}</c>\n"
        "Mini : <cy>{}</c>, vitesse : <cy>{}</c>{}\nSeed : <cy>{}</c>",
        mod->getSettingValue<std::string>("difficulty"),
        mod->getSettingValue<int64_t>("length"),
        mod->getSettingValue<int64_t>("height"),
        mod->getSettingValue<bool>("mini") ? "oui" : "non",
        mod->getSettingValue<std::string>("speed"),
        mod->getSettingValue<bool>("speed-changes") ? " (variable)" : "",
        seed > 0 ? std::to_string(seed) : std::string("aléatoire")
    );
}

} // namespace

class $modify(WaveMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        auto label = CCLabelBMFont::create("Wave", "bigFont.fnt");
        auto sprite = CircleButtonSprite::create(label, CircleBaseColor::Green, CircleBaseSize::MediumAlt);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(WaveMenuLayer::onWaveChallenge));
        button->setID("wave-challenge-button"_spr);

        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(button);
            menu->updateLayout();
        }

        // Retour depuis « Nouveau challenge » du menu pause : on relance tout de suite.
        if (s_startNewOnMenu) {
            s_startNewOnMenu = false;
            Loader::get()->queueInMainThread([] { playNewChallenge(false); });
        }
        return true;
    }

    void onWaveChallenge(CCObject*) {
        createQuickPopup(
            "Wave Challenge",
            settingsSummary(),
            "Réglages", "Jouer",
            [](FLAlertLayer*, bool play) {
                if (play) playNewChallenge(true);
                else openSettingsPopup(Mod::get());
            }
        );
    }
};

class $modify(WavePauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto playLayer = PlayLayer::get();
        if (!playLayer || !isGenerated(playLayer->m_level)) return;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("wave-challenge-menu"_spr);
        menu->setPosition({winSize.width - 75.f, 30.f});

        auto newBtn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Nouveau", "goldFont.fnt", "GJ_button_01.png", .8f),
            this, menu_selector(WavePauseLayer::onNewChallenge)
        );
        auto saveBtn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Sauver", "goldFont.fnt", "GJ_button_02.png", .8f),
            this, menu_selector(WavePauseLayer::onSaveChallenge)
        );
        newBtn->setPosition({0.f, 0.f});
        saveBtn->setPosition({0.f, 40.f});
        menu->addChild(newBtn);
        menu->addChild(saveBtn);
        this->addChild(menu, 10);
    }

    void onNewChallenge(CCObject* sender) {
        s_startNewOnMenu = true;
        // Quitte proprement via GD (musique, nettoyage du PlayLayer…), puis
        // MenuLayer::init relance un nouveau niveau.
        PauseLayer::onQuit(sender);
    }

    void onSaveChallenge(CCObject*) {
        saveCurrentToMyLevels();
    }
};

// En quittant un niveau « éditeur », GD ouvre sa page (EditLevelLayer).
// Notre niveau temporaire n'en a pas : on renvoie au menu principal à la place.
class $modify(WaveEditLevelLayer, EditLevelLayer) {
    static CCScene* scene(GJGameLevel* level) {
        if (isGenerated(level)) return MenuLayer::scene(false);
        return EditLevelLayer::scene(level);
    }
};
