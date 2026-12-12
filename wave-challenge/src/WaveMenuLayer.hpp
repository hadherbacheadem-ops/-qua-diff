#pragma once

#include <Geode/Geode.hpp>

#include <array>

#include "WaveSession.hpp"

// Menu plein écran du mod : choix du mode, de la difficulté et des options.
class WaveMenuLayer : public cocos2d::CCLayer {
public:
    static WaveMenuLayer* create();
    static cocos2d::CCScene* scene();

protected:
    bool init() override;
    void keyBackClicked() override;
    void onEnterTransitionDidFinish() override;

    void onBack(cocos2d::CCObject*);
    void onPlay(cocos2d::CCObject*);
    void onPrevMode(cocos2d::CCObject*);
    void onNextMode(cocos2d::CCObject*);
    void onDifficulty(cocos2d::CCObject* sender);
    void onPrevLength(cocos2d::CCObject*);
    void onNextLength(cocos2d::CCObject*);
    void onPrevSpeed(cocos2d::CCObject*);
    void onNextSpeed(cocos2d::CCObject*);
    void onToggleMini(cocos2d::CCObject*);
    void onToggleSpeedChanges(cocos2d::CCObject*);
    void onSettings(cocos2d::CCObject*);

    void refresh();
    CCMenuItemSpriteExtra* makeArrow(bool right, float scale, cocos2d::SEL_MenuHandler callback);

    cocos2d::CCLabelBMFont* m_modeName = nullptr;
    cocos2d::CCLabelBMFont* m_modeDesc = nullptr;
    cocos2d::CCLabelBMFont* m_completed = nullptr;
    cocos2d::CCLabelBMFont* m_lengthLabel = nullptr;
    cocos2d::CCLabelBMFont* m_speedLabel = nullptr;
    std::array<ButtonSprite*, wave::DIFFICULTY_COUNT> m_difficultyButtons{};
    geode::TextInput* m_seedInput = nullptr;
    bool m_mini = false;
    bool m_speedChanges = false;
};
