#include "WaveMenuLayer.hpp"

using namespace geode::prelude;

namespace {
constexpr char const* SELECTED_BG = "GJ_button_01.png";
constexpr char const* UNSELECTED_BG = "GJ_button_04.png";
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

CCMenuItemSpriteExtra* WaveMenuLayer::makeArrow(bool right, float scale, SEL_MenuHandler callback) {
    auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
    spr->setScale(scale);
    spr->setFlipX(right);
    return CCMenuItemSpriteExtra::create(spr, this, callback);
}

bool WaveMenuLayer::init() {
    if (!CCLayer::init()) return false;

    auto win = CCDirector::get()->getWinSize();
    float const cx = win.width / 2.f;
    float const h = win.height;

    // Fond dégradé teinté + décor des coins, comme les menus de GD.
    auto bg = CCSprite::create("GJ_gradientBG.png");
    bg->setAnchorPoint({0.f, 0.f});
    bg->setScaleX(win.width / bg->getContentSize().width);
    bg->setScaleY(win.height / bg->getContentSize().height);
    bg->setColor({40, 30, 120});
    this->addChild(bg, -2);

    auto cornerL = CCSprite::createWithSpriteFrameName("GJ_sideArt_001.png");
    cornerL->setAnchorPoint({0.f, 0.f});
    cornerL->setPosition({-1.f, -1.f});
    this->addChild(cornerL, -1);
    auto cornerR = CCSprite::createWithSpriteFrameName("GJ_sideArt_001.png");
    cornerR->setAnchorPoint({1.f, 0.f});
    cornerR->setFlipX(true);
    cornerR->setPosition({win.width + 1.f, -1.f});
    this->addChild(cornerR, -1);

    auto title = CCLabelBMFont::create("Wave Challenges", "goldFont.fnt");
    title->setPosition({cx, h - 22.f});
    title->setScale(0.9f);
    this->addChild(title);

    auto menu = CCMenu::create();
    menu->setPosition({0.f, 0.f});
    this->addChild(menu, 2);

    // Retour et réglages.
    auto backSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
    auto backBtn = CCMenuItemSpriteExtra::create(backSpr, this, menu_selector(WaveMenuLayer::onBack));
    backBtn->setPosition({25.f, h - 25.f});
    menu->addChild(backBtn);

    auto gearSpr = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
    gearSpr->setScale(0.6f);
    auto gearBtn = CCMenuItemSpriteExtra::create(gearSpr, this, menu_selector(WaveMenuLayer::onSettings));
    gearBtn->setPosition({win.width - 25.f, h - 25.f});
    menu->addChild(gearBtn);

    // Carte du mode.
    float const cardY = h - 82.f;
    auto card = CCScale9Sprite::create("GJ_square01.png", {0.f, 0.f, 80.f, 80.f});
    card->setContentSize({340.f, 80.f});
    card->setPosition({cx, cardY});
    this->addChild(card);

    m_modeName = CCLabelBMFont::create("", "bigFont.fnt");
    m_modeName->setPosition({170.f, 62.f});
    card->addChild(m_modeName);

    m_modeDesc = CCLabelBMFont::create("", "chatFont.fnt", 320.f / 0.8f, kCCTextAlignmentCenter);
    m_modeDesc->setScale(0.8f);
    m_modeDesc->setPosition({170.f, 35.f});
    card->addChild(m_modeDesc);

    m_completed = CCLabelBMFont::create("", "goldFont.fnt");
    m_completed->setScale(0.45f);
    m_completed->setPosition({170.f, 11.f});
    card->addChild(m_completed);

    auto prevMode = makeArrow(false, 0.8f, menu_selector(WaveMenuLayer::onPrevMode));
    prevMode->setPosition({cx - 205.f, cardY});
    menu->addChild(prevMode);
    auto nextMode = makeArrow(true, 0.8f, menu_selector(WaveMenuLayer::onNextMode));
    nextMode->setPosition({cx + 205.f, cardY});
    menu->addChild(nextMode);

    // Difficulté.
    float const diffY = h - 150.f;
    for (int i = 0; i < wave::DIFFICULTY_COUNT; ++i) {
        auto name = wave::displayText(waveDifficultyName(i));
        auto spr = ButtonSprite::create(name.c_str(), "goldFont.fnt", UNSELECTED_BG, 0.8f);
        spr->setScale(0.85f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(WaveMenuLayer::onDifficulty));
        btn->setTag(i);
        btn->setPosition({cx + (i - 1.5f) * 112.f, diffY});
        menu->addChild(btn);
        m_difficultyButtons[i] = spr;
    }

    // Longueur et vitesse.
    float const optY = h - 195.f;
    auto makeSelector = [&](float x, char const* caption, CCLabelBMFont*& valueLabel,
                            SEL_MenuHandler prev, SEL_MenuHandler next) {
        auto cap = CCLabelBMFont::create(caption, "goldFont.fnt");
        cap->setScale(0.5f);
        cap->setPosition({x, optY + 20.f});
        this->addChild(cap);

        valueLabel = CCLabelBMFont::create("", "bigFont.fnt");
        valueLabel->setPosition({x, optY - 2.f});
        this->addChild(valueLabel);

        auto l = makeArrow(false, 0.55f, prev);
        l->setPosition({x - 75.f, optY - 2.f});
        menu->addChild(l);
        auto r = makeArrow(true, 0.55f, next);
        r->setPosition({x + 75.f, optY - 2.f});
        menu->addChild(r);
    };
    makeSelector(cx - 120.f, "Longueur", m_lengthLabel,
                 menu_selector(WaveMenuLayer::onPrevLength), menu_selector(WaveMenuLayer::onNextLength));
    makeSelector(cx + 120.f, "Vitesse", m_speedLabel,
                 menu_selector(WaveMenuLayer::onPrevSpeed), menu_selector(WaveMenuLayer::onNextSpeed));

    // Options on/off.
    float const togY = h - 240.f;
    m_mini = wave::selectedMini();
    m_speedChanges = wave::selectedSpeedChanges();
    auto makeToggle = [&](float x, char const* caption, bool on, SEL_MenuHandler cb) {
        auto toggler = CCMenuItemToggler::createWithStandardSprites(this, cb, 0.8f);
        toggler->toggle(on);
        toggler->setPosition({x, togY});
        menu->addChild(toggler);

        auto label = CCLabelBMFont::create(caption, "bigFont.fnt");
        label->setScale(0.45f);
        label->setAnchorPoint({0.f, 0.5f});
        label->setPosition({x + 20.f, togY});
        this->addChild(label);
    };
    makeToggle(cx - 230.f, "Mini wave", m_mini, menu_selector(WaveMenuLayer::onToggleMini));
    makeToggle(cx - 70.f, "Vitesse variable", m_speedChanges, menu_selector(WaveMenuLayer::onToggleSpeedChanges));

    // Seed.
    auto seedCap = CCLabelBMFont::create("Seed (vide = aleatoire)", "goldFont.fnt");
    seedCap->setScale(0.45f);
    seedCap->setPosition({cx - 120.f, 58.f});
    this->addChild(seedCap);

    m_seedInput = TextInput::create(170.f, "aleatoire");
    m_seedInput->setCommonFilter(CommonFilter::Uint);
    m_seedInput->setMaxCharCount(9);
    m_seedInput->setString(wave::selectedSeedText());
    m_seedInput->setPosition({cx - 120.f, 32.f});
    m_seedInput->setCallback([](std::string const& value) {
        Mod::get()->setSavedValue<std::string>("seed", value);
    });
    this->addChild(m_seedInput);

    // Jouer.
    auto playSpr = CCSprite::createWithSpriteFrameName("GJ_playBtn2_001.png");
    playSpr->setScale(0.65f);
    auto playBtn = CCMenuItemSpriteExtra::create(playSpr, this, menu_selector(WaveMenuLayer::onPlay));
    playBtn->setPosition({cx + 195.f, 48.f});
    menu->addChild(playBtn);

    this->setKeypadEnabled(true);
    this->refresh();
    return true;
}

void WaveMenuLayer::refresh() {
    int const mode = wave::selectedMode();
    auto waveMode = static_cast<WaveMode>(mode);

    m_modeName->setString(wave::displayText(waveModeName(waveMode)).c_str());
    m_modeName->limitLabelWidth(300.f, 0.8f, 0.3f);
    m_modeDesc->setString(wave::displayText(waveModeDescription(waveMode)).c_str());
    m_completed->setString(fmt::format("Completes : {}", wave::completedCount(mode)).c_str());

    int const diff = wave::selectedDifficulty();
    for (int i = 0; i < wave::DIFFICULTY_COUNT; ++i) {
        m_difficultyButtons[i]->updateBGImage(i == diff ? SELECTED_BG : UNSELECTED_BG);
    }

    m_lengthLabel->setString(wave::LENGTH_NAMES[wave::selectedLengthIndex()]);
    m_lengthLabel->limitLabelWidth(110.f, 0.55f, 0.3f);
    m_speedLabel->setString(wave::SPEED_NAMES[wave::selectedSpeed()]);
    m_speedLabel->limitLabelWidth(110.f, 0.55f, 0.3f);
}

void WaveMenuLayer::onEnterTransitionDidFinish() {
    CCLayer::onEnterTransitionDidFinish();
    // Retour depuis « Nouveau » (pause) ou « Suivant » (fin de niveau).
    if (wave::consumeAutoStart()) wave::playNewChallenge(false);
}

void WaveMenuLayer::keyBackClicked() {
    this->onBack(nullptr);
}

void WaveMenuLayer::onBack(CCObject*) {
    CCDirector::get()->replaceScene(CCTransitionFade::create(0.5f, MenuLayer::scene(false)));
}

void WaveMenuLayer::onPlay(CCObject*) {
    wave::playNewChallenge(true);
}

void WaveMenuLayer::onSettings(CCObject*) {
    openSettingsPopup(Mod::get());
}

void WaveMenuLayer::onPrevMode(CCObject*) {
    wave::setSavedInt("mode", (wave::selectedMode() + WAVE_MODE_COUNT - 1) % WAVE_MODE_COUNT);
    this->refresh();
}

void WaveMenuLayer::onNextMode(CCObject*) {
    wave::setSavedInt("mode", (wave::selectedMode() + 1) % WAVE_MODE_COUNT);
    this->refresh();
}

void WaveMenuLayer::onDifficulty(CCObject* sender) {
    wave::setSavedInt("difficulty", static_cast<CCNode*>(sender)->getTag());
    this->refresh();
}

void WaveMenuLayer::onPrevLength(CCObject*) {
    wave::setSavedInt("length-index", (wave::selectedLengthIndex() + wave::LENGTH_COUNT - 1) % wave::LENGTH_COUNT);
    this->refresh();
}

void WaveMenuLayer::onNextLength(CCObject*) {
    wave::setSavedInt("length-index", (wave::selectedLengthIndex() + 1) % wave::LENGTH_COUNT);
    this->refresh();
}

void WaveMenuLayer::onPrevSpeed(CCObject*) {
    wave::setSavedInt("speed", (wave::selectedSpeed() + wave::SPEED_COUNT - 1) % wave::SPEED_COUNT);
    this->refresh();
}

void WaveMenuLayer::onNextSpeed(CCObject*) {
    wave::setSavedInt("speed", (wave::selectedSpeed() + 1) % wave::SPEED_COUNT);
    this->refresh();
}

// GD bascule l'état visuel du toggler après l'appel du callback : on garde
// notre propre état plutôt que de lire isToggled().
void WaveMenuLayer::onToggleMini(CCObject*) {
    m_mini = !m_mini;
    wave::setSavedInt("mini", m_mini ? 1 : 0);
}

void WaveMenuLayer::onToggleSpeedChanges(CCObject*) {
    m_speedChanges = !m_speedChanges;
    wave::setSavedInt("speed-changes", m_speedChanges ? 1 : 0);
}
