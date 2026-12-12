#pragma once

#include <Geode/Geode.hpp>

#include <array>

#include "AudioDecoder.hpp"
#include "PreviewNode.hpp"
#include "WaveSession.hpp"

// Menu plein écran du mod.
//   Colonne gauche : mode, difficulté, longueur, vitesse, options, calage
//   audio, chanson, musique custom (ID Newgrounds / bibliothèque), seed.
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
    void onPrevOffset(cocos2d::CCObject*);
    void onNextOffset(cocos2d::CCObject*);
    void onCustomTimer(float);
    void onDownloadSong(cocos2d::CCObject*);
    void onDownloadPoll(float);
    void onCancelLoad(cocos2d::CCObject*);
    void onLoaderFinished(float);

    // Mode Rythme : charge l'analyse de la musique de la proposition (cache
    // ou décodage + analyse) derrière un écran de progression annulable.
    void startRhythmLoad(bool playAfter);
    void stopRhythmLoad();
    void setLoadingUI(bool loading);
    void updateCustomSongUI();
    void stopDownload();

    // Régénère la proposition puis met à jour tout l'affichage ; en mode
    // Rythme, lance le chargement de l'analyse si elle manque.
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
    geode::TextInput* m_customInput = nullptr;
    cocos2d::CCLabelBMFont* m_offsetLabel = nullptr;
    CCMenuItemSpriteExtra* m_downloadBtn = nullptr;

    // Téléchargement de la musique custom.
    int m_downloadID = 0;
    float m_downloadElapsed = 0.f;
    bool m_downloadRetried = false;

    // Chargement de l'analyse rythmique.
    wave::RhythmLoader* m_loader = nullptr;   // enfant de ce layer
    bool m_playAfterLoad = false;
    bool m_loadOk = false;
    std::string m_loadError;
    bool m_hasSkippedSong = false;            // chargement annulé/échoué : pas de relance auto
    wave::SongRef m_skippedSong;
    cocos2d::CCLayerColor* m_overlay = nullptr;
    cocos2d::CCLabelBMFont* m_overlayLabel = nullptr;
    cocos2d::CCMenu* m_overlayMenu = nullptr;
    PreviewNode* m_preview = nullptr;
    bool m_mini = false;
    bool m_speedChanges = false;
    bool m_musicSync = true;
};
