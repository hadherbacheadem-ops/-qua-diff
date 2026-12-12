#pragma once

#include <Geode/Geode.hpp>

#include <array>

#include "PreviewNode.hpp"
#include "WaveSession.hpp"

// Menu plein écran du mod.
//   Colonne gauche : mode, difficulté, longueur, vitesse, options, chanson, seed.
//   Colonne droite : aperçu du niveau proposé, infos, défi du jour, survie, Jouer.
class WaveMenuLayer : public cocos2d::CCLayer {
public:
    static WaveMenuLayer* create();
    static cocos2d::CCScene* scene();

protected:
    bool init() override;
    void keyBackClicked() override;
    void onEnter() override;
    void onEnterTransitionDidFinish() override;

    void onBack(cocos2d::CCObject*);
    void onPlay(cocos2d::CCObject*);
    void onDaily(cocos2d::CCObject*);
    void onSurvival(cocos2d::CCObject*);
    void onCatalogue(cocos2d::CCObject*);
    void onReroll(cocos2d::CCObject*);
    void onCopySeed(cocos2d::CCObject*);
    void onPrevMode(cocos2d::CCObject*);
    void onNextMode(cocos2d::CCObject*);
    void onDifficulty(cocos2d::CCObject* sender);
    void onPrevLength(cocos2d::CCObject*);
    void onNextLength(cocos2d::CCObject*);
    void onPrevSpeed(cocos2d::CCObject*);
    void onNextSpeed(cocos2d::CCObject*);
    void onPrevSong(cocos2d::CCObject*);
    void onNextSong(cocos2d::CCObject*);
    void onToggleMini(cocos2d::CCObject*);
    void onToggleSpeedChanges(cocos2d::CCObject*);
    void onToggleMusicSync(cocos2d::CCObject*);
    void onSettings(cocos2d::CCObject*);
    void onSeedTimer(float);

    // Régénère la proposition puis met à jour tout l'affichage.
    void regenerate();
    void refreshLabels();

    cocos2d::CCNode* spriteOrText(char const* frame, char const* fallback, float scale);
    CCMenuItemSpriteExtra* makeArrow(bool right, float scale, cocos2d::SEL_MenuHandler callback);
    CCMenuItemSpriteExtra* makeTextButton(char const* text, char const* bg, float width, float scale,
                                          cocos2d::SEL_MenuHandler callback);
    cocos2d::CCLabelBMFont* makeLabel(char const* text, char const* font, float scale,
                                      cocos2d::CCPoint const& pos);

    cocos2d::CCMenu* m_menu = nullptr;
    cocos2d::CCLabelBMFont* m_modeName = nullptr;
    cocos2d::CCLabelBMFont* m_modeDesc = nullptr;
    cocos2d::CCLabelBMFont* m_lengthLabel = nullptr;
    cocos2d::CCLabelBMFont* m_speedLabel = nullptr;
    cocos2d::CCLabelBMFont* m_songLabel = nullptr;
    cocos2d::CCLabelBMFont* m_info1 = nullptr;
    cocos2d::CCLabelBMFont* m_info2 = nullptr;
    cocos2d::CCLabelBMFont* m_dailyLabel = nullptr;
    cocos2d::CCLabelBMFont* m_survivalLabel = nullptr;
    std::array<ButtonSprite*, wave::DIFFICULTY_COUNT> m_difficultyButtons{};
    geode::TextInput* m_seedInput = nullptr;
    PreviewNode* m_preview = nullptr;
    bool m_mini = false;
    bool m_speedChanges = false;
    bool m_musicSync = true;
};
