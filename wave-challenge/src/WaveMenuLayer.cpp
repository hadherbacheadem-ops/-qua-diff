#include "WaveMenuLayer.hpp"

#include <Geode/binding/MusicDownloadManager.hpp>

#include <algorithm>

using namespace geode::prelude;

namespace {
constexpr char const* SELECTED_BG = "GJ_button_01.png";
constexpr char const* UNSELECTED_BG = "GJ_button_04.png";
constexpr float DOWNLOAD_POLL = 0.5f;
constexpr float DOWNLOAD_TIMEOUT = 120.f;
constexpr int OVERLAY_Z = 50;
} // namespace

WaveMenuLayer* WaveMenuLayer::create() {
    auto ret = new WaveMenuLayer();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

CCScene* WaveMenuLayer::scene() {
    auto scene = CCScene::create();
    scene->addChild(WaveMenuLayer::create());
    return scene;
}

// Sprite d'une frame GD, ou texte de secours si la frame n'existe pas.
CCNode* WaveMenuLayer::spriteOrText(char const* frame, char const* fallback, float scale) {
    if (CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(frame)) {
        if (auto spr = CCSprite::createWithSpriteFrameName(frame)) {
            spr->setScale(scale);
            return spr;
        }
    }
    auto label = CCLabelBMFont::create(fallback, "bigFont.fnt");
    label->setScale(scale * 0.6f);
    return label;
}

CCMenuItemSpriteExtra* WaveMenuLayer::makeArrow(bool right, float scale, SEL_MenuHandler callback) {
    auto node = spriteOrText("GJ_arrow_03_001.png", right ? ">" : "<", scale);
    if (auto spr = typeinfo_cast<CCSprite*>(node)) spr->setFlipX(right);
    return CCMenuItemSpriteExtra::create(node, this, callback);
}

CCMenuItemSpriteExtra* WaveMenuLayer::makeTextButton(char const* text, char const* bg, float width, float scale,
                                                     SEL_MenuHandler callback) {
    auto spr = ButtonSprite::create(text, static_cast<int>(width), 0, 0.8f, true, "goldFont.fnt", bg);
    spr->setScale(scale);
    return CCMenuItemSpriteExtra::create(spr, this, callback);
}

CCLabelBMFont* WaveMenuLayer::makeLabel(char const* text, char const* font, float scale, CCPoint const& pos) {
    auto label = CCLabelBMFont::create(text, font);
    label->setScale(scale);
    label->setPosition(pos);
    this->addChild(label, 1);
    return label;
}

bool WaveMenuLayer::init() {
    if (!CCLayer::init()) return false;

    auto const win = CCDirector::get()->getWinSize();
    float const w = win.width;
    float const h = win.height;
    // Colonne gauche centrée sur lx ; colonne droite de x = 262 au bord droit.
    float const lx = 132.f;
    float const rLeft = 262.f;
    float const rw = std::max(180.f, w - rLeft - 8.f);
    float const rx = rLeft + rw / 2.f;

    // Fond dégradé teinté + décor des coins, comme les menus de GD.
    auto bg = CCSprite::create("GJ_gradientBG.png");
    if (bg) {
        bg->setAnchorPoint({0.f, 0.f});
        bg->setScaleX(w / bg->getContentSize().width);
        bg->setScaleY(h / bg->getContentSize().height);
        bg->setColor({40, 30, 120});
        this->addChild(bg, -2);
    }
    if (CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName("GJ_sideArt_001.png")) {
        auto cornerL = CCSprite::createWithSpriteFrameName("GJ_sideArt_001.png");
        cornerL->setAnchorPoint({0.f, 0.f});
        cornerL->setPosition({-1.f, -1.f});
        cornerL->setOpacity(140);
        this->addChild(cornerL, -1);
        auto cornerR = CCSprite::createWithSpriteFrameName("GJ_sideArt_001.png");
        cornerR->setAnchorPoint({1.f, 0.f});
        cornerR->setFlipX(true);
        cornerR->setPosition({w + 1.f, -1.f});
        cornerR->setOpacity(140);
        this->addChild(cornerR, -1);
    }

    makeLabel("Wave Challenges", "goldFont.fnt", 0.75f, {w / 2.f, h - 17.f});

    m_menu = CCMenu::create();
    m_menu->setPosition({0.f, 0.f});
    this->addChild(m_menu, 2);

    // Retour, réglages, catalogue (debug).
    auto backBtn = CCMenuItemSpriteExtra::create(spriteOrText("GJ_arrow_01_001.png", "<", 0.8f), this,
                                                 menu_selector(WaveMenuLayer::onBack));
    backBtn->setPosition({22.f, h - 22.f});
    m_menu->addChild(backBtn);

    auto gearBtn = CCMenuItemSpriteExtra::create(spriteOrText("GJ_optionsBtn_001.png", "Reglages", 0.5f), this,
                                                 menu_selector(WaveMenuLayer::onSettings));
    gearBtn->setPosition({w - 22.f, h - 22.f});
    m_menu->addChild(gearBtn);

    auto catBtn = makeTextButton("Debug", "GJ_button_05.png", 60.f, 0.45f, menu_selector(WaveMenuLayer::onCatalogue));
    catBtn->setPosition({w - 70.f, h - 22.f});
    m_menu->addChild(catBtn);

    // ---- Colonne gauche
    // Mode.
    m_modeName = makeLabel("", "bigFont.fnt", 0.6f, {lx, h - 55.f});
    auto prevMode = makeArrow(false, 0.6f, menu_selector(WaveMenuLayer::onPrevMode));
    prevMode->setPosition({lx - 112.f, h - 62.f});
    m_menu->addChild(prevMode);
    auto nextMode = makeArrow(true, 0.6f, menu_selector(WaveMenuLayer::onNextMode));
    nextMode->setPosition({lx + 112.f, h - 62.f});
    m_menu->addChild(nextMode);

    m_modeDesc = CCLabelBMFont::create("", "chatFont.fnt", 190.f / 0.6f, kCCTextAlignmentCenter);
    m_modeDesc->setScale(0.6f);
    m_modeDesc->setPosition({lx, h - 80.f});
    this->addChild(m_modeDesc, 1);

    // Difficulté : 4 boutons de même largeur.
    for (int i = 0; i < wave::DIFFICULTY_COUNT; ++i) {
        auto name = wave::displayText(waveDifficultyName(i));
        auto spr = ButtonSprite::create(name.c_str(), 80, 0, 0.8f, true, "goldFont.fnt", UNSELECTED_BG);
        spr->setScale(0.65f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(WaveMenuLayer::onDifficulty));
        btn->setTag(i);
        btn->setPosition({lx + (i - 1.5f) * 60.f, h - 110.f});
        m_menu->addChild(btn);
        m_difficultyButtons[i] = spr;
    }

    // Longueur et vitesse.
    float const optY = h - 150.f;
    auto makeSelector = [&](float x, char const* caption, CCLabelBMFont*& valueLabel,
                            SEL_MenuHandler prev, SEL_MenuHandler next) {
        makeLabel(caption, "goldFont.fnt", 0.4f, {x, optY + 15.f});
        valueLabel = makeLabel("", "bigFont.fnt", 0.45f, {x, optY - 3.f});
        auto l = makeArrow(false, 0.45f, prev);
        l->setPosition({x - 45.f, optY - 3.f});
        m_menu->addChild(l);
        auto r = makeArrow(true, 0.45f, next);
        r->setPosition({x + 45.f, optY - 3.f});
        m_menu->addChild(r);
    };
    makeSelector(lx - 62.f, "Longueur", m_lengthLabel,
                 menu_selector(WaveMenuLayer::onPrevLength), menu_selector(WaveMenuLayer::onNextLength));
    makeSelector(lx + 62.f, "Vitesse", m_speedLabel,
                 menu_selector(WaveMenuLayer::onPrevSpeed), menu_selector(WaveMenuLayer::onNextSpeed));

    // Options on/off. GD bascule l'état visuel du toggler lui-même : le menu
    // garde son propre état pour la valeur réelle.
    m_mini = wave::selectedMini();
    m_speedChanges = wave::selectedSpeedChanges();
    m_musicSync = wave::selectedMusicSync();
    auto makeToggle = [&](float x, float y, char const* caption, bool on, SEL_MenuHandler cb) {
        auto toggler = CCMenuItemToggler::createWithStandardSprites(this, cb, 0.65f);
        toggler->toggle(on);
        toggler->setPosition({x, y});
        m_menu->addChild(toggler);
        auto label = makeLabel(caption, "bigFont.fnt", 0.35f, {x + 16.f, y});
        label->setAnchorPoint({0.f, 0.5f});
    };
    makeToggle(lx - 110.f, h - 188.f, "Mini wave", m_mini, menu_selector(WaveMenuLayer::onToggleMini));
    makeToggle(lx + 5.f, h - 188.f, "Vitesse var.", m_speedChanges, menu_selector(WaveMenuLayer::onToggleSpeedChanges));
    makeToggle(lx - 110.f, h - 216.f, "Synchro musique", m_musicSync, menu_selector(WaveMenuLayer::onToggleMusicSync));

    // Calage audio du mode Rythme (ms), à droite de « Synchro musique ».
    m_offsetLabel = makeLabel("", "bigFont.fnt", 0.33f, {lx + 76.f, h - 216.f});
    auto prevOffset = makeArrow(false, 0.4f, menu_selector(WaveMenuLayer::onPrevOffset));
    prevOffset->setPosition({lx + 33.f, h - 216.f});
    m_menu->addChild(prevOffset);
    auto nextOffset = makeArrow(true, 0.4f, menu_selector(WaveMenuLayer::onNextOffset));
    nextOffset->setPosition({lx + 119.f, h - 216.f});
    m_menu->addChild(nextOffset);

    // Chanson.
    m_songLabel = makeLabel("", "bigFont.fnt", 0.4f, {lx, h - 244.f});
    auto prevSong = makeArrow(false, 0.45f, menu_selector(WaveMenuLayer::onPrevSong));
    prevSong->setPosition({lx - 112.f, h - 244.f});
    m_menu->addChild(prevSong);
    auto nextSong = makeArrow(true, 0.45f, menu_selector(WaveMenuLayer::onNextSong));
    nextSong->setPosition({lx + 112.f, h - 244.f});
    m_menu->addChild(nextSong);

    // Musique custom : ID Newgrounds / bibliothèque + téléchargement.
    m_customInput = TextInput::create(130.f, "ID musique custom");
    m_customInput->setCommonFilter(CommonFilter::Uint);
    m_customInput->setMaxCharCount(9);
    m_customInput->setScale(0.8f);
    if (wave::selectedCustomSong() > 0) m_customInput->setString(std::to_string(wave::selectedCustomSong()));
    m_customInput->setPosition({lx - 52.f, 54.f});
    m_customInput->setCallback([this](std::string const&) {
        this->unschedule(schedule_selector(WaveMenuLayer::onCustomTimer));
        this->scheduleOnce(schedule_selector(WaveMenuLayer::onCustomTimer), 0.6f);
    });
    this->addChild(m_customInput, 2);

    m_downloadBtn = makeTextButton("Telecharger", "GJ_button_02.png", 90.f, 0.5f,
                                   menu_selector(WaveMenuLayer::onDownloadSong));
    m_downloadBtn->setPosition({lx + 72.f, 54.f});
    m_menu->addChild(m_downloadBtn);

    // Seed : saisie + hasard + copier.
    m_seedInput = TextInput::create(130.f, "Seed (vide = hasard)");
    m_seedInput->setCommonFilter(CommonFilter::Uint);
    m_seedInput->setMaxCharCount(9);
    m_seedInput->setScale(0.8f);
    m_seedInput->setString(wave::selectedSeedText());
    m_seedInput->setPosition({lx - 52.f, 22.f});
    m_seedInput->setCallback([this](std::string const& value) {
        wave::setSelectedSeedText(value);
        // Régénère un peu après la dernière frappe, pas à chaque touche.
        this->unschedule(schedule_selector(WaveMenuLayer::onSeedTimer));
        this->scheduleOnce(schedule_selector(WaveMenuLayer::onSeedTimer), 0.6f);
    });
    this->addChild(m_seedInput, 2);

    auto rerollBtn = makeTextButton("Hasard", "GJ_button_02.png", 50.f, 0.45f, menu_selector(WaveMenuLayer::onReroll));
    rerollBtn->setPosition({lx + 44.f, 22.f});
    m_menu->addChild(rerollBtn);
    auto copyBtn = makeTextButton("Copier", "GJ_button_04.png", 50.f, 0.45f, menu_selector(WaveMenuLayer::onCopySeed));
    copyBtn->setPosition({lx + 100.f, 22.f});
    m_menu->addChild(copyBtn);

    // ---- Colonne droite
    auto frameBg = CCScale9Sprite::create("square02b_001.png", {0.f, 0.f, 80.f, 80.f});
    float const pvW = rw - 10.f;
    float const pvH = 112.f;
    float const pvY = h - 100.f;
    if (frameBg) {
        frameBg->setContentSize({pvW + 8.f, pvH + 8.f});
        frameBg->setPosition({rx, pvY});
        frameBg->setColor({0, 0, 0});
        frameBg->setOpacity(110);
        this->addChild(frameBg, 0);
    }
    m_preview = PreviewNode::create({pvW, pvH});
    m_preview->setPosition({rx, pvY});
    this->addChild(m_preview, 1);

    m_info1 = makeLabel("", "chatFont.fnt", 0.6f, {rx, pvY - pvH / 2.f - 12.f});
    m_info2 = makeLabel("", "chatFont.fnt", 0.6f, {rx, pvY - pvH / 2.f - 26.f});

    // Défi du jour et survie, à gauche de Jouer.
    float const bx = rx - rw / 2.f + 62.f;
    auto dailyBtn = makeTextButton("Defi du jour", "GJ_button_03.png", 110.f, 0.55f, menu_selector(WaveMenuLayer::onDaily));
    dailyBtn->setPosition({bx, 100.f});
    m_menu->addChild(dailyBtn);
    m_dailyLabel = makeLabel("", "chatFont.fnt", 0.55f, {bx, 82.f});

    auto survivalBtn = makeTextButton("Survie", "GJ_button_06.png", 110.f, 0.55f, menu_selector(WaveMenuLayer::onSurvival));
    survivalBtn->setPosition({bx, 52.f});
    m_menu->addChild(survivalBtn);
    m_survivalLabel = makeLabel("", "chatFont.fnt", 0.55f, {bx, 34.f});

    auto playBtn = CCMenuItemSpriteExtra::create(spriteOrText("GJ_playBtn2_001.png", "Jouer", 0.6f), this,
                                                 menu_selector(WaveMenuLayer::onPlay));
    playBtn->setPosition({rx + rw / 2.f - 55.f, 70.f});
    m_menu->addChild(playBtn);

    this->setKeypadEnabled(true);
    this->regenerate();
    return true;
}

void WaveMenuLayer::regenerate() {
    wave::refreshProposal();
    this->refreshLabels();
    if (wave::proposalNeedsAnalysis()) {
        auto const song = wave::proposalSong();
        bool const skipped = m_hasSkippedSong && m_skippedSong == song;
        if (!skipped) this->startRhythmLoad(false);
    }
}

void WaveMenuLayer::refreshLabels() {
    int const mode = wave::selectedMode();
    auto const waveMode = static_cast<WaveMode>(mode);

    m_modeName->setString(wave::displayText(waveModeName(waveMode)).c_str());
    m_modeName->limitLabelWidth(170.f, 0.6f, 0.3f);
    m_modeDesc->setString(wave::displayText(waveModeDescription(waveMode)).c_str());

    int const diff = wave::selectedDifficulty();
    for (int i = 0; i < wave::DIFFICULTY_COUNT; ++i) {
        m_difficultyButtons[i]->updateBGImage(i == diff ? SELECTED_BG : UNSELECTED_BG);
    }

    m_lengthLabel->setString(wave::LENGTH_NAMES[wave::selectedLengthIndex()]);
    m_lengthLabel->limitLabelWidth(65.f, 0.45f, 0.2f);
    m_speedLabel->setString(wave::SPEED_NAMES[wave::selectedSpeed()]);
    m_speedLabel->limitLabelWidth(65.f, 0.45f, 0.2f);

    this->updateCustomSongUI();

    int const offset = wave::selectedRhythmOffset();
    m_offsetLabel->setString(fmt::format("Calage {}{} ms", offset > 0 ? "+" : "", offset).c_str());
    m_offsetLabel->limitLabelWidth(68.f, 0.33f, 0.15f);

    auto const& p = wave::proposal();
    m_preview->setPreview(p.level.preview);
    std::string info1 = p.config.customSongID > 0 ? wave::displayText(wave::customSongName(p.config.customSongID))
                                                  : wave::displayText(p.level.songName);
    if (p.level.bpm > 0) info1 += fmt::format(" - {} BPM", p.level.bpm);
    info1 += " - " + wave::formatDuration(p.level.estimatedSeconds);
    if (wave::proposalNeedsAnalysis()) info1 += " - analyse requise";
    m_info1->setString(info1.c_str());
    m_info1->limitLabelWidth(280.f, 0.6f, 0.3f);
    m_info2->setString(fmt::format("Seed {} - completes ({}) : {}", p.config.seed,
                                   wave::displayText(waveModeName(waveMode)), wave::completedCount(mode))
                           .c_str());
    m_info2->limitLabelWidth(280.f, 0.6f, 0.3f);

    int const today = wave::todayKey();
    auto const daily = wave::dailyConfig(today);
    std::string dailyText = wave::displayText(waveModeName(daily.mode)) + " - ";
    dailyText += wave::dailyCompleted(today) ? std::string("reussi !")
                                             : fmt::format("record {}%", wave::dailyBestPercent(today));
    m_dailyLabel->setString(dailyText.c_str());
    m_dailyLabel->limitLabelWidth(120.f, 0.55f, 0.3f);

    m_survivalLabel->setString(fmt::format("Record : {} etapes", wave::survivalBest()).c_str());
    m_survivalLabel->limitLabelWidth(120.f, 0.55f, 0.3f);
}

void WaveMenuLayer::onEnter() {
    CCLayer::onEnter();
    wave::clearLaunchGuard();
}

void WaveMenuLayer::onEnterTransitionDidFinish() {
    CCLayer::onEnterTransitionDidFinish();

    int cleared = 0;
    bool record = false;
    if (wave::consumeSurvivalGameOver(cleared, record)) {
        wave::consumeAutoStart();
        this->refreshLabels();
        createQuickPopup(
            "Partie terminee",
            fmt::format("Tu as franchi <cy>{}</c> etape{}.{}", cleared, cleared > 1 ? "s" : "",
                        record ? "\n<cg>Nouveau record !</c>" : ""),
            "OK", nullptr
        );
        return;
    }

    // Retour depuis « Nouveau » (pause), « Suivant » (fin) ou étape de survie.
    if (wave::consumeAutoStart()) {
        if (wave::survivalActive()) {
            wave::playSurvivalStage();
        } else if (!wave::playNextNormal()) {
            // Mode Rythme : la nouvelle seed a tiré une musique pas encore analysée.
            this->refreshLabels();
            this->startRhythmLoad(true);
        }
    }
}

void WaveMenuLayer::keyBackClicked() {
    if (m_loader) {
        this->onCancelLoad(nullptr);
        return;
    }
    this->onBack(nullptr);
}

void WaveMenuLayer::onBack(CCObject*) {
    CCDirector::get()->replaceScene(CCTransitionFade::create(0.5f, MenuLayer::scene(false)));
}

void WaveMenuLayer::onPlay(CCObject*) {
    // La saisie peut être plus récente que la proposition (délai de 0.6 s).
    this->unschedule(schedule_selector(WaveMenuLayer::onSeedTimer));
    if (wave::parseSeed(wave::selectedSeedText()) != wave::proposal().config.seed &&
        !wave::selectedSeedText().empty()) {
        wave::refreshProposal();
    }
    if (m_loader) return;
    if (!wave::playProposal()) this->startRhythmLoad(true);
}

void WaveMenuLayer::onDaily(CCObject*) { wave::startDaily(); }
void WaveMenuLayer::onSurvival(CCObject*) { wave::startSurvival(); }
void WaveMenuLayer::onCatalogue(CCObject*) { wave::playCatalogue(); }

void WaveMenuLayer::onReroll(CCObject*) {
    this->unschedule(schedule_selector(WaveMenuLayer::onSeedTimer));
    wave::rerollProposal();
    if (m_seedInput) m_seedInput->setString("");
    this->refreshLabels();
}

void WaveMenuLayer::onCopySeed(CCObject*) {
    wave::copySeedToClipboard(wave::proposal().config.seed);
}

void WaveMenuLayer::onSeedTimer(float) { this->regenerate(); }

void WaveMenuLayer::onSettings(CCObject*) { openSettingsPopup(Mod::get()); }

void WaveMenuLayer::onPrevMode(CCObject*) {
    wave::setSavedInt("mode", (wave::selectedMode() + WAVE_MODE_COUNT - 1) % WAVE_MODE_COUNT);
    this->regenerate();
}

void WaveMenuLayer::onNextMode(CCObject*) {
    wave::setSavedInt("mode", (wave::selectedMode() + 1) % WAVE_MODE_COUNT);
    this->regenerate();
}

void WaveMenuLayer::onDifficulty(CCObject* sender) {
    wave::setSavedInt("difficulty", static_cast<CCNode*>(sender)->getTag());
    this->regenerate();
}

void WaveMenuLayer::onPrevLength(CCObject*) {
    wave::setSavedInt("length-index", (wave::selectedLengthIndex() + wave::LENGTH_COUNT - 1) % wave::LENGTH_COUNT);
    this->regenerate();
}

void WaveMenuLayer::onNextLength(CCObject*) {
    wave::setSavedInt("length-index", (wave::selectedLengthIndex() + 1) % wave::LENGTH_COUNT);
    this->regenerate();
}

void WaveMenuLayer::onPrevSpeed(CCObject*) {
    wave::setSavedInt("speed", (wave::selectedSpeed() + wave::SPEED_COUNT - 1) % wave::SPEED_COUNT);
    this->regenerate();
}

void WaveMenuLayer::onNextSpeed(CCObject*) {
    wave::setSavedInt("speed", (wave::selectedSpeed() + 1) % wave::SPEED_COUNT);
    this->regenerate();
}

// Chanson : -1 (hasard), 0..20. Revenir aux chansons officielles retire la
// musique custom.
void WaveMenuLayer::onPrevSong(CCObject*) {
    if (wave::selectedCustomSong() > 0) {
        this->stopDownload();
        wave::setSelectedCustomSong(0);
        m_customInput->setString("");
        this->regenerate();
        return;
    }
    int s = wave::selectedSong() - 1;
    if (s < -1) s = wave::SONG_COUNT - 1;
    wave::setSavedInt("song", s);
    this->regenerate();
}

void WaveMenuLayer::onNextSong(CCObject*) {
    if (wave::selectedCustomSong() > 0) {
        this->stopDownload();
        wave::setSelectedCustomSong(0);
        m_customInput->setString("");
        this->regenerate();
        return;
    }
    int s = wave::selectedSong() + 1;
    if (s >= wave::SONG_COUNT) s = -1;
    wave::setSavedInt("song", s);
    this->regenerate();
}

void WaveMenuLayer::onToggleMini(CCObject*) {
    m_mini = !m_mini;
    wave::setSavedInt("mini", m_mini ? 1 : 0);
    this->regenerate();
}

void WaveMenuLayer::onToggleSpeedChanges(CCObject*) {
    m_speedChanges = !m_speedChanges;
    wave::setSavedInt("speed-changes", m_speedChanges ? 1 : 0);
    this->regenerate();
}

void WaveMenuLayer::onToggleMusicSync(CCObject*) {
    m_musicSync = !m_musicSync;
    wave::setSavedInt("music-sync", m_musicSync ? 1 : 0);
    this->regenerate();
}

// ---------------------------------------------------------------------------
// Calage audio

void WaveMenuLayer::onPrevOffset(CCObject*) {
    int v = std::max(wave::RHYTHM_OFFSET_MIN, wave::selectedRhythmOffset() - wave::RHYTHM_OFFSET_STEP);
    wave::setSavedInt("rhythm-offset", v);
    this->regenerate();
}

void WaveMenuLayer::onNextOffset(CCObject*) {
    int v = std::min(wave::RHYTHM_OFFSET_MAX, wave::selectedRhythmOffset() + wave::RHYTHM_OFFSET_STEP);
    wave::setSavedInt("rhythm-offset", v);
    this->regenerate();
}

// ---------------------------------------------------------------------------
// Musique custom

void WaveMenuLayer::updateCustomSongUI() {
    int const custom = wave::selectedCustomSong();
    std::string text;
    if (custom <= 0) {
        int const song = wave::selectedSong();
        text = song < 0 ? std::string("Chanson : hasard") : wave::displayText(wave::SONG_NAMES[song]);
    } else if (wave::customSongDownloaded(custom)) {
        text = "Custom : " + wave::displayText(wave::customSongName(custom));
    } else if (m_downloadID == custom) {
        int progress = MusicDownloadManager::sharedState()->getDownloadProgress(custom);
        text = progress >= 0 ? fmt::format("Telechargement {} %", std::clamp(progress, 0, 100))
                             : std::string("Telechargement...");
    } else {
        text = fmt::format("Custom {} : a telecharger", custom);
    }
    m_songLabel->setString(text.c_str());
    m_songLabel->limitLabelWidth(190.f, 0.4f, 0.2f);
    if (m_downloadBtn) m_downloadBtn->setVisible(custom > 0 && !wave::customSongDownloaded(custom));
}

void WaveMenuLayer::onCustomTimer(float) {
    int const id = static_cast<int>(wave::parseSeed(m_customInput->getString()));
    if (id == wave::selectedCustomSong()) return;
    this->stopDownload();
    wave::setSelectedCustomSong(id);
    this->regenerate();
}

void WaveMenuLayer::onDownloadSong(CCObject*) {
    this->unschedule(schedule_selector(WaveMenuLayer::onCustomTimer));
    int const id = static_cast<int>(wave::parseSeed(m_customInput->getString()));
    if (id <= 0) {
        Notification::create("Entre l'ID d'une musique Newgrounds", NotificationIcon::Info)->show();
        return;
    }
    if (id != wave::selectedCustomSong()) wave::setSelectedCustomSong(id);
    if (wave::customSongDownloaded(id)) {
        this->regenerate();
        return;
    }
    if (m_downloadID == id) return; // déjà en cours
    this->stopDownload();

    auto mdm = MusicDownloadManager::sharedState();
    // Infos connues : téléchargement direct ; sinon GD récupère d'abord les
    // infos (URL) puis lance le téléchargement (download = true).
    if (mdm->getSongInfoObject(id)) mdm->downloadSong(id);
    else mdm->getSongInfo(id, true);

    m_downloadID = id;
    m_downloadElapsed = 0.f;
    m_downloadRetried = false;
    this->schedule(schedule_selector(WaveMenuLayer::onDownloadPoll), DOWNLOAD_POLL);
    this->refreshLabels();
}

void WaveMenuLayer::onDownloadPoll(float dt) {
    if (m_downloadID <= 0) {
        this->unschedule(schedule_selector(WaveMenuLayer::onDownloadPoll));
        return;
    }
    int const id = m_downloadID;
    auto mdm = MusicDownloadManager::sharedState();
    m_downloadElapsed += dt;

    if (mdm->isSongDownloaded(id)) {
        this->stopDownload();
        Notification::create(fmt::format("Musique {} telechargee", id), NotificationIcon::Success)->show();
        this->regenerate();
        return;
    }
    // Les infos sont arrivées mais aucun téléchargement actif : on relance une fois.
    if (!m_downloadRetried && m_downloadElapsed > 3.f && mdm->getSongInfoObject(id) &&
        mdm->getDownloadProgress(id) < 0) {
        m_downloadRetried = true;
        mdm->downloadSong(id);
    }
    if (m_downloadElapsed > DOWNLOAD_TIMEOUT) {
        this->stopDownload();
        Notification::create(fmt::format("Echec du telechargement de la musique {}", id),
                             NotificationIcon::Error)->show();
        this->refreshLabels();
        return;
    }
    this->updateCustomSongUI();
}

void WaveMenuLayer::stopDownload() {
    m_downloadID = 0;
    this->unschedule(schedule_selector(WaveMenuLayer::onDownloadPoll));
}

// ---------------------------------------------------------------------------
// Analyse rythmique

void WaveMenuLayer::setLoadingUI(bool loading) {
    m_menu->setEnabled(!loading);
    if (m_seedInput) m_seedInput->setEnabled(!loading);
    if (m_customInput) m_customInput->setEnabled(!loading);

    if (!loading) {
        if (m_overlay) m_overlay->removeFromParent();
        if (m_overlayMenu) m_overlayMenu->removeFromParent();
        m_overlay = nullptr;
        m_overlayLabel = nullptr;
        m_overlayMenu = nullptr;
        return;
    }
    if (m_overlay) return;

    auto const win = CCDirector::get()->getWinSize();
    m_overlay = CCLayerColor::create({0, 0, 0, 170}, win.width, win.height);
    this->addChild(m_overlay, OVERLAY_Z);

    auto title = CCLabelBMFont::create("Mode Rythme", "goldFont.fnt");
    title->setScale(0.7f);
    title->setPosition({win.width / 2.f, win.height / 2.f + 40.f});
    m_overlay->addChild(title);

    m_overlayLabel = CCLabelBMFont::create("Analyse de la musique...", "bigFont.fnt");
    m_overlayLabel->setScale(0.45f);
    m_overlayLabel->setPosition({win.width / 2.f, win.height / 2.f + 8.f});
    m_overlay->addChild(m_overlayLabel);

    auto hint = CCLabelBMFont::create("Une seule fois par musique (mise en cache)", "chatFont.fnt");
    hint->setScale(0.6f);
    hint->setPosition({win.width / 2.f, win.height / 2.f - 14.f});
    m_overlay->addChild(hint);

    m_overlayMenu = CCMenu::create();
    m_overlayMenu->setPosition({0.f, 0.f});
    auto cancelBtn = makeTextButton("Annuler", "GJ_button_06.png", 80.f, 0.6f,
                                    menu_selector(WaveMenuLayer::onCancelLoad));
    cancelBtn->setPosition({win.width / 2.f, win.height / 2.f - 48.f});
    m_overlayMenu->addChild(cancelBtn);
    this->addChild(m_overlayMenu, OVERLAY_Z + 1);
}

void WaveMenuLayer::startRhythmLoad(bool playAfter) {
    auto const song = wave::proposalSong();
    if (m_loader) {
        if (m_loader->song() == song) {
            m_playAfterLoad = m_playAfterLoad || playAfter;
            return;
        }
        this->stopRhythmLoad();
    }
    if (song.custom && !wave::customSongDownloaded(song.id)) {
        Notification::create("Telecharge d'abord la musique custom", NotificationIcon::Info)->show();
        return;
    }

    m_playAfterLoad = playAfter;
    m_loadOk = false;
    m_loadError.clear();
    m_hasSkippedSong = false;
    this->setLoadingUI(true);

    m_loader = wave::RhythmLoader::create(
        song,
        [this](int percent, std::string const& stage) {
            if (!m_overlayLabel) return;
            m_overlayLabel->setString(fmt::format("{} {} %", wave::displayText(stage), percent).c_str());
            m_overlayLabel->limitLabelWidth(320.f, 0.45f, 0.2f);
        },
        [this](bool ok, std::string const& error) {
            // Différé : ce callback peut être appelé depuis update() du loader,
            // qu'on ne détruit pas pendant son propre update.
            m_loadOk = ok;
            m_loadError = error;
            this->scheduleOnce(schedule_selector(WaveMenuLayer::onLoaderFinished), 0.f);
        }
    );
    if (!m_loader) {
        this->setLoadingUI(false);
        return;
    }
    this->addChild(m_loader);
}

void WaveMenuLayer::stopRhythmLoad() {
    this->unschedule(schedule_selector(WaveMenuLayer::onLoaderFinished));
    if (m_loader) {
        m_loader->cancel();
        m_loader->removeFromParent();
        m_loader = nullptr;
    }
    m_playAfterLoad = false;
    this->setLoadingUI(false);
}

void WaveMenuLayer::onCancelLoad(CCObject*) {
    if (m_loader) {
        m_hasSkippedSong = true;
        m_skippedSong = m_loader->song();
    }
    this->stopRhythmLoad();
    this->refreshLabels();
}

void WaveMenuLayer::onLoaderFinished(float) {
    if (!m_loader) return;
    auto const song = m_loader->song();
    bool const playAfter = m_playAfterLoad;
    bool const ok = m_loadOk;
    m_loader->removeFromParent();
    m_loader = nullptr;
    m_playAfterLoad = false;
    this->setLoadingUI(false);

    if (!ok) {
        m_hasSkippedSong = true;
        m_skippedSong = song;
        this->refreshLabels();
        createQuickPopup("Analyse impossible",
                         wave::displayText(m_loadError) + "\nLe mode Rythme utilise un trace classique.",
                         "OK", nullptr);
        return;
    }
    this->regenerate();
    if (playAfter && !wave::playProposal()) {
        Notification::create("Analyse indisponible pour cette musique", NotificationIcon::Error)->show();
    }
}
