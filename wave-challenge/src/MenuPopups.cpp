#include "MenuPopups.hpp"

#include <algorithm>

#include "Stats.hpp"
#include "Strings.hpp"

using namespace geode::prelude;

namespace {

CCMenuItemSpriteExtra* arrowButton(CCObject* target, bool right, float scale, SEL_MenuHandler cb) {
    CCNode* node = nullptr;
    if (CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName("GJ_arrow_03_001.png")) {
        auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
        spr->setScale(scale);
        spr->setFlipX(right);
        node = spr;
    } else {
        auto label = CCLabelBMFont::create(right ? ">" : "<", "bigFont.fnt");
        label->setScale(scale);
        node = label;
    }
    return CCMenuItemSpriteExtra::create(node, target, cb);
}

CCMenuItemSpriteExtra* textButton(CCObject* target, char const* text, char const* bg, int width, float scale,
                                  SEL_MenuHandler cb) {
    auto spr = ButtonSprite::create(text, width, 0, 0.8f, true, "goldFont.fnt", bg);
    spr->setScale(scale);
    return CCMenuItemSpriteExtra::create(spr, target, cb);
}

CCLabelBMFont* leftLabel(CCNode* parent, char const* text, char const* font, float scale, CCPoint pos, float maxWidth) {
    auto label = CCLabelBMFont::create(text, font);
    label->setAnchorPoint({0.f, 0.5f});
    label->setPosition(pos);
    label->setScale(scale);
    label->limitLabelWidth(maxWidth, scale, 0.15f);
    parent->addChild(label, 2);
    return label;
}

} // namespace

// ---------------------------------------------------------------------------
// Options

WaveOptionsPopup* WaveOptionsPopup::create(WaveMenuLayer* owner) {
    auto ret = new WaveOptionsPopup();
    if (ret->init(owner)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool WaveOptionsPopup::init(WaveMenuLayer* owner) {
    float const W = 340.f;
    float const H = 256.f;
    if (!Popup::init(W, H)) return false;
    using wave::tr;
    m_owner = owner;
    this->setTitle("Options");

    // Coordonnées locales de m_mainLayer : (0, 0) en bas à gauche du popup.
    m_menu = CCMenu::create();
    m_menu->setPosition({0.f, 0.f});
    m_mainLayer->addChild(m_menu, 3);

    float const captionX = 24.f;
    float const valueX = 240.f;
    float const arrowDX = 78.f;

    // Thème.
    float y = H - 60.f;
    leftLabel(m_mainLayer, tr("Theme", "Theme"), "goldFont.fnt", 0.55f, {captionX, y}, 120.f);
    m_themeLabel = CCLabelBMFont::create("", "bigFont.fnt");
    m_themeLabel->setPosition({valueX, y});
    m_mainLayer->addChild(m_themeLabel, 2);
    auto prevTheme = arrowButton(this, false, 0.55f, menu_selector(WaveOptionsPopup::onPrevTheme));
    prevTheme->setPosition({valueX - arrowDX, y});
    m_menu->addChild(prevTheme);
    auto nextTheme = arrowButton(this, true, 0.55f, menu_selector(WaveOptionsPopup::onNextTheme));
    nextTheme->setPosition({valueX + arrowDX, y});
    m_menu->addChild(nextTheme);

    // Réduction des flashs (accessibilité).
    y -= 36.f;
    m_reduceFlashes = wave::reduceFlashes();
    auto flashes = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(WaveOptionsPopup::onToggleFlashes), 0.65f);
    flashes->toggle(m_reduceFlashes);
    flashes->setPosition({captionX + 12.f, y});
    m_menu->addChild(flashes);
    leftLabel(m_mainLayer, tr("Reduire les flashs", "Reduce flashes"), "bigFont.fnt", 0.4f, {captionX + 30.f, y}, 250.f);

    // Calage audio du mode Rythme.
    y -= 36.f;
    leftLabel(m_mainLayer, tr("Calage (Rythme)", "Offset (Rhythm)"), "goldFont.fnt", 0.5f, {captionX, y}, 130.f);
    m_offsetLabel = CCLabelBMFont::create("", "bigFont.fnt");
    m_offsetLabel->setPosition({valueX, y});
    m_mainLayer->addChild(m_offsetLabel, 2);
    auto prevOffset = arrowButton(this, false, 0.55f, menu_selector(WaveOptionsPopup::onPrevOffset));
    prevOffset->setPosition({valueX - arrowDX, y});
    m_menu->addChild(prevOffset);
    auto nextOffset = arrowButton(this, true, 0.55f, menu_selector(WaveOptionsPopup::onNextOffset));
    nextOffset->setPosition({valueX + arrowDX, y});
    m_menu->addChild(nextOffset);

    // Langue.
    y -= 36.f;
    leftLabel(m_mainLayer, tr("Langue", "Language"), "goldFont.fnt", 0.55f, {captionX, y}, 120.f);
    auto langBtn = textButton(this, wave::english() ? "English" : "Francais", "GJ_button_04.png", 90, 0.6f,
                              menu_selector(WaveOptionsPopup::onLanguage));
    langBtn->setPosition({valueX, y});
    m_menu->addChild(langBtn);

    // Boutons du bas.
    float const by = 32.f;
    auto copyBtn = textButton(this, tr("Copier code", "Copy code"), "GJ_button_01.png", 70, 0.55f,
                              menu_selector(WaveOptionsPopup::onCopyCode));
    copyBtn->setPosition({W * 0.14f, by});
    m_menu->addChild(copyBtn);
    auto pasteBtn = textButton(this, tr("Coller code", "Paste code"), "GJ_button_01.png", 70, 0.55f,
                               menu_selector(WaveOptionsPopup::onPasteCode));
    pasteBtn->setPosition({W * 0.38f, by});
    m_menu->addChild(pasteBtn);
    auto statsBtn = textButton(this, "Stats", "GJ_button_02.png", 70, 0.55f, menu_selector(WaveOptionsPopup::onStats));
    statsBtn->setPosition({W * 0.62f, by});
    m_menu->addChild(statsBtn);
    auto settingsBtn = textButton(this, tr("Reglages", "Settings"), "GJ_button_05.png", 70, 0.55f,
                                  menu_selector(WaveOptionsPopup::onModSettings));
    settingsBtn->setPosition({W * 0.86f, by});
    m_menu->addChild(settingsBtn);

    this->refresh();
    return true;
}

void WaveOptionsPopup::refresh() {
    m_themeLabel->setString(wave::displayText(wave::themeName(wave::selectedTheme())).c_str());
    m_themeLabel->limitLabelWidth(120.f, 0.45f, 0.15f);
    int const offset = wave::selectedRhythmOffset();
    m_offsetLabel->setString(fmt::format("{}{} ms", offset > 0 ? "+" : "", offset).c_str());
    m_offsetLabel->limitLabelWidth(110.f, 0.45f, 0.15f);
}

void WaveOptionsPopup::onPrevTheme(CCObject*) {
    wave::setSavedInt("theme", (wave::selectedTheme() + WAVE_THEME_COUNT - 1) % WAVE_THEME_COUNT);
    this->refresh();
    m_owner->optionsChanged();
}

void WaveOptionsPopup::onNextTheme(CCObject*) {
    wave::setSavedInt("theme", (wave::selectedTheme() + 1) % WAVE_THEME_COUNT);
    this->refresh();
    m_owner->optionsChanged();
}

void WaveOptionsPopup::onToggleFlashes(CCObject*) {
    m_reduceFlashes = !m_reduceFlashes;
    wave::setSavedInt("reduce-flashes", m_reduceFlashes ? 1 : 0);
    m_owner->optionsChanged();
}

void WaveOptionsPopup::onPrevOffset(CCObject*) {
    wave::setSavedInt("rhythm-offset",
                      std::max(wave::RHYTHM_OFFSET_MIN, wave::selectedRhythmOffset() - wave::RHYTHM_OFFSET_STEP));
    this->refresh();
    m_owner->optionsChanged();
}

void WaveOptionsPopup::onNextOffset(CCObject*) {
    wave::setSavedInt("rhythm-offset",
                      std::min(wave::RHYTHM_OFFSET_MAX, wave::selectedRhythmOffset() + wave::RHYTHM_OFFSET_STEP));
    this->refresh();
    m_owner->optionsChanged();
}

void WaveOptionsPopup::onLanguage(CCObject*) {
    wave::setLanguage(wave::english() ? wave::Lang::French : wave::Lang::English);
    // Les libellés du menu sont créés une fois : on le recrée.
    Ref<WaveMenuLayer> owner = m_owner;
    this->onClose(nullptr); // peut détruire le popup : plus d'accès aux membres
    owner->rebuild();
}

void WaveOptionsPopup::onCopyCode(CCObject*) { wave::copyShareCode(wave::proposalShareCode()); }

void WaveOptionsPopup::onPasteCode(CCObject*) {
    std::string const text = utils::clipboard::read();
    if (!wave::applyShareCode(text)) {
        Notification::create(wave::tr("Aucun code valide dans le presse-papier", "No valid code in the clipboard"),
                             NotificationIcon::Error)->show();
        return;
    }
    Notification::create(wave::tr("Code applique", "Code applied"), NotificationIcon::Success)->show();
    // Les options du menu reflètent le code : on recrée le menu.
    Ref<WaveMenuLayer> owner = m_owner;
    this->onClose(nullptr);
    owner->rebuild();
}

void WaveOptionsPopup::onStats(CCObject*) {
    using wave::tr;
    namespace st = wave::stats;
    int const secs = st::playSeconds();
    std::string body;
    body += fmt::format("{} <cy>{}</c>\n", tr("Niveaux reussis :", "Levels completed:"), st::totalCompletions());
    body += fmt::format("{} <cr>{}</c>\n", tr("Morts :", "Deaths:"), st::totalDeaths());
    body += fmt::format("{} {}h{:02}\n", tr("Temps de jeu :", "Play time:"), secs / 3600, (secs / 60) % 60);
    body += fmt::format("{} {} ({} {})\n", tr("Serie de defis :", "Daily streak:"), st::dailyStreak(),
                        tr("record", "best"), st::bestDailyStreak());
    body += fmt::format("{} {} {}\n", tr("Survie, record :", "Survival best:"), wave::survivalBest(),
                        tr("etapes", "stages"));
    body += fmt::format("{} <cg>{}</c> / {}", tr("Succes :", "Achievements:"), st::unlockedCount(),
                        st::achievementCount());
    // Succès débloqués (noms courts).
    std::string names;
    for (int i = 0; i < st::achievementCount(); ++i) {
        if (!st::unlocked(i)) continue;
        auto const& a = st::achievement(i);
        if (!names.empty()) names += ", ";
        names += wave::english() ? a.nameEn : a.nameFr;
    }
    if (!names.empty()) body += "\n" + names;
    createQuickPopup(tr("Statistiques", "Statistics"), body, "OK", nullptr, 380.f, nullptr);
}

void WaveOptionsPopup::onModSettings(CCObject*) { openSettingsPopup(Mod::get()); }

// ---------------------------------------------------------------------------
// Liste des musiques

SongPickerPopup* SongPickerPopup::create(WaveMenuLayer* owner) {
    auto ret = new SongPickerPopup();
    if (ret->init(owner)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool SongPickerPopup::init(WaveMenuLayer* owner) {
    float const W = 340.f;
    float const H = 270.f;
    if (!Popup::init(W, H)) return false;
    using wave::tr;
    m_owner = owner;
    this->setTitle(tr("Musiques", "Songs"));

    float const listW = W - 30.f;
    float const listH = H - 62.f;
    float const rowH = 30.f;
    float const rowW = listW - 8.f;

    auto listBg = CCLayerColor::create({0, 0, 0, 90}, listW, listH);
    listBg->setPosition({15.f, 16.f});
    m_mainLayer->addChild(listBg, 1);

    auto scroll = ScrollLayer::create(CCSize{listW, listH});
    scroll->setPosition({15.f, 16.f});
    m_mainLayer->addChild(scroll, 2);

    // Lignes : (texte, type, valeur). type 0 = titre de section, 1 = officielle, 2 = custom.
    struct Row {
        std::string text;
        int type;
        int value;
        bool selected;
    };
    std::vector<Row> rows;
    int const customSel = wave::selectedCustomSong();
    int const officialSel = customSel > 0 ? -2 : wave::selectedSong();

    rows.push_back({tr("Chansons officielles", "Official songs"), 0, 0, false});
    rows.push_back({tr("Hasard", "Random"), 1, -1, officialSel == -1});
    for (int i = 0; i < wave::SONG_COUNT; ++i) {
        rows.push_back({fmt::format("{}. {}", i + 1, wave::SONG_NAMES[i]), 1, i, officialSel == i});
    }
    auto const customs = wave::installedCustomSongs();
    rows.push_back({customs.empty() ? std::string(tr("Aucune musique custom telechargee", "No downloaded custom song"))
                                    : fmt::format("{} ({})", tr("Musiques custom installees", "Installed custom songs"),
                                                  customs.size()),
                    0, 0, false});
    for (auto const& song : customs) {
        std::string text = song.name;
        if (!song.artist.empty()) text += " - " + song.artist;
        text += fmt::format("  #{}", song.id);
        rows.push_back({text, 2, song.id, song.id == customSel});
    }

    auto content = scroll->m_contentLayer;
    float const contentH = std::max(listH, rows.size() * rowH);
    content->setContentSize({listW, contentH});

    for (size_t i = 0; i < rows.size(); ++i) {
        auto const& row = rows[i];
        float const y = contentH - (static_cast<float>(i) + 1.f) * rowH; // bas de la ligne

        if (row.type == 0) {
            // Titre de section (non cliquable), dans un nœud de la taille de la ligne.
            auto holder = CCNode::create();
            holder->setContentSize({listW, rowH});
            holder->setPosition({0.f, y});
            leftLabel(holder, row.text.c_str(), "goldFont.fnt", 0.5f, {10.f, rowH / 2.f}, rowW - 20.f);
            content->addChild(holder);
            continue;
        }

        // Ligne entière cliquable : fond + texte.
        auto node = CCNode::create();
        node->setContentSize({rowW, rowH - 4.f});
        if (auto bg = CCScale9Sprite::create("square02b_001.png", {0.f, 0.f, 80.f, 80.f})) {
            bg->setContentSize({rowW, rowH - 4.f});
            bg->setPosition({rowW / 2.f, (rowH - 4.f) / 2.f});
            bg->setColor(row.selected ? ccColor3B{0, 160, 80} : ccColor3B{30, 30, 70});
            bg->setOpacity(row.selected ? 200 : 150);
            node->addChild(bg);
        }
        auto label = leftLabel(node, row.text.c_str(), "bigFont.fnt", 0.4f, {10.f, (rowH - 4.f) / 2.f}, rowW - 20.f);
        if (row.selected) label->setColor({120, 255, 160});

        auto item = CCMenuItemSpriteExtra::create(
            node, this, row.type == 1 ? menu_selector(SongPickerPopup::onOfficial) : menu_selector(SongPickerPopup::onCustom));
        item->setTag(row.value);
        item->m_scaleMultiplier = 1.03f; // ligne large : à peine d'effet d'appui

        auto menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0.f, 0.f});
        menu->setContentSize({listW, rowH});
        menu->setPosition({0.f, y});
        item->setPosition({listW / 2.f, rowH / 2.f});
        menu->addChild(item);
        content->addChild(menu);
    }

    scroll->scrollToTop();
    return true;
}

void SongPickerPopup::onOfficial(CCObject* sender) {
    int const song = static_cast<CCNode*>(sender)->getTag();
    Ref<WaveMenuLayer> owner = m_owner;
    this->onClose(nullptr); // peut détruire le popup
    owner->officialSongChosen(song);
}

void SongPickerPopup::onCustom(CCObject* sender) {
    int const id = static_cast<CCNode*>(sender)->getTag();
    Ref<WaveMenuLayer> owner = m_owner;
    this->onClose(nullptr);
    owner->customSongChosen(id);
}
