// Copyright 2025 GDSRWave
#include <Geode/cocos/support/zip_support/ZipUtils.h>
#include <fmt/core.h>
#include <cmath>
#include <random>
#include <string>
#include <Geode/Geode.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/binding/LocalLevelManager.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/utils/cocos.hpp>
#include <Geode/utils/file.hpp>
#include "../utils/shared.hpp"
#include "../utils/StringGen.hpp"
#include "../ui/JFPMenuLayer.hpp"

using namespace geode::prelude;

#include <Geode/modify/LevelBrowserLayer.hpp>
class $modify(LBGenerateLevelLayer, LevelBrowserLayer) {
    bool init(GJSearchObject* s) {
        if (!LevelBrowserLayer::init(s)) {
            return false;
        }

        if (Mod::get()->getSavedValue<bool>("opt-u-waveman-button-shown")) {
            if (s->m_searchType != SearchType::MyLevels) return true;
            auto genButton = CCMenuItemSpriteExtra::create(
                CircleButtonSprite::createWithSpriteFrameName(
                    "waveman_s.png"_spr, .90f,
                    CircleBaseColor::Cyan,
                    CircleBaseSize::Medium),
                this,
                menu_selector(LBGenerateLevelLayer::onGenButton));

            auto menu = this->getChildByID("my-levels-menu");
            menu->addChild(genButton);
            genButton->setID("generate-level-button"_spr);
            menu->updateLayout();
        }

        return true;
    }

    // waveman button callback -- return type here must be void and parameter
    // must be CCObject*
    void onGenButton(CCObject*) {
        // Special thanks to HJFod for their work on GDShare and GMD-API,
        // which was used as reference here - https://github.com/HJfod
        std::srand(std::time(0));
        // Port 2.2091 : GMD-API n'existe pas pour 2.2091, on construit le
        // GJGameLevel directement (même méthode que CreatorLayer).
        std::string levelString = "<?xml version=\"1.0\"?>"
            "<plist version=\"1.0\" gjver=\"2.0\"><dict><k>root</k>"
            + JFPGen::jfpStringGen(false) + "</dict></plist>";
        auto dict = std::make_unique<DS_Dictionary>();
        if (!dict->loadRootSubDictFromString(levelString)) {
            return FLAlertLayer::create("Import Error",
                "Could not load the generated level.", "Sure thing...")->show();
        }
        dict->stepIntoSubDictWithKey("root");
        GJGameLevel* level = GJGameLevel::create();
        level->dataLoaded(dict.get());
        level->m_levelType = GJLevelType::Editor;

        // Insert level object into local list
        LocalLevelManager::get()->m_localLevels->insertObject(
            level, 0);

        // create new scene
        auto newScene = CCScene::create();
        auto newLayer = LevelBrowserLayer::create(
            GJSearchObject::create(SearchType::MyLevels));
        newScene->addChild(newLayer);
        CCDirector::sharedDirector()->replaceScene(newScene);
    }
};
