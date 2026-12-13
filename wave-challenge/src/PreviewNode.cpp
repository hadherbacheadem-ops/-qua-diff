#include "PreviewNode.hpp"

#include <algorithm>

using namespace geode::prelude;

namespace {

ccColor4F col(uint8_t const rgb[3], float a = 1.f, float k = 1.f) {
    return {std::min(1.f, rgb[0] / 255.f * k), std::min(1.f, rgb[1] / 255.f * k), std::min(1.f, rgb[2] / 255.f * k), a};
}

ccColor4F markerColor(WaveMarker m) {
    switch (m) {
        case WaveMarker::Speed: return {1.f, 0.85f, 0.2f, 1.f};
        case WaveMarker::SizeMini: return {1.f, 0.35f, 0.8f, 1.f};
        case WaveMarker::SizeNormal: return {0.35f, 1.f, 0.45f, 1.f};
        case WaveMarker::GravityFlip: return {1.f, 0.95f, 0.3f, 1.f};
        case WaveMarker::GravityNormal: return {0.3f, 0.7f, 1.f, 1.f};
        case WaveMarker::DualOn: return {1.f, 0.6f, 0.1f, 1.f};
        case WaveMarker::DualOff: return {0.2f, 0.9f, 1.f, 1.f};
    }
    return {1.f, 1.f, 1.f, 1.f};
}

} // namespace

PreviewNode* PreviewNode::create(CCSize const& size) {
    auto ret = new PreviewNode();
    if (ret->init(size)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool PreviewNode::init(CCSize const& size) {
    if (!CCNode::init()) return false;
    this->setContentSize(size);
    this->setAnchorPoint({0.5f, 0.5f});
    m_draw = CCDrawNode::create();
    m_draw->disableDrawArea();
    this->addChild(m_draw);
    return true;
}

void PreviewNode::setPreview(WavePreview const& p, std::vector<int> const& deaths) {
    m_draw->clear();
    auto const size = this->getContentSize();
    float const W = size.width;
    float const Hpx = size.height;

    // Fond.
    m_draw->drawRect(CCPoint{0.f, 0.f}, CCPoint{W, Hpx}, col(p.bg, 1.f, 0.8f), 0.f, ccColor4F{0.f, 0.f, 0.f, 0.f});

    int const n = static_cast<int>(p.y.size()) - 1; // nombre de colonnes
    if (n <= 0 || p.floor.size() != p.y.size() || p.ceil.size() != p.y.size()) return;

    auto mirror = [&](int v) { return p.mirrorAxis2 - v; };
    auto inDual = [&](int col) { return p.dual && col >= p.dualStart && col < p.dualEnd; };

    // Hauteur totale à afficher (en lignes) : plafond max, miroir compris.
    int top = p.height;
    for (int i = 0; i <= n; ++i) {
        top = std::max(top, p.ceil[i]);
    }
    top += 1;

    float const sx = W / static_cast<float>(n);
    float const sy = Hpx / static_cast<float>(top);
    // Pas d'échantillonnage : au plus ~1 trapèze par pixel.
    int const step = std::max(1, static_cast<int>(n / std::max(1.f, W)));

    ccColor4F const fill = col(p.bg, 1.f, 0.35f);
    ccColor4F const edge = col(p.accent, 1.f);
    ccColor4F const path = {1.f, 1.f, 1.f, 0.7f};
    ccColor4F const none = {0.f, 0.f, 0.f, 0.f};
    float const edgeR = std::max(0.6f, std::min(1.2f, sy * 0.12f));

    auto pt = [&](int i, float rows) { return CCPoint{i * sx, rows * sy}; };
    // Trapèze plein entre les frontières a et b, de lo à hi (en lignes).
    auto quad = [&](int a, int b, float loA, float hiA, float loB, float hiB) {
        if (hiA <= loA && hiB <= loB) return;
        CCPoint v[4] = {pt(a, loA), pt(b, loB), pt(b, hiB), pt(a, hiA)};
        m_draw->drawPolygon(v, 4, fill, 0.f, none);
    };

    for (int a = 0; a < n; a += step) {
        int const b = std::min(n, a + step);
        float const fA = static_cast<float>(p.floor[a]), fB = static_cast<float>(p.floor[b]);
        float const cA = static_cast<float>(p.ceil[a]), cB = static_cast<float>(p.ceil[b]);
        float const t = static_cast<float>(top);
        quad(a, b, 0.f, fA, 0.f, fB); // sous le sol
        // Dual : un seul couloir symétrique (C = axe2 - F), les deux waves s'y
        // croisent. On dessine en plus la trajectoire miroir de la wave du haut.
        quad(a, b, cA, t, cB, t); // au-dessus du plafond
        if (inDual(a)) {
            m_draw->drawSegment(pt(a, static_cast<float>(mirror(p.y[a]))), pt(b, static_cast<float>(mirror(p.y[b]))), 0.5f, path);
        }
        m_draw->drawSegment(pt(a, fA), pt(b, fB), edgeR, edge);
        m_draw->drawSegment(pt(a, cA), pt(b, cB), edgeR, edge);
        m_draw->drawSegment(pt(a, static_cast<float>(p.y[a])), pt(b, static_cast<float>(p.y[b])), 0.5f, path);
    }

    // Marqueurs de portails, posés sur la trajectoire.
    for (auto const& [column, type] : p.markers) {
        if (column < 0 || column > n) continue;
        m_draw->drawDot(pt(column, static_cast<float>(p.y[column])), 1.8f, markerColor(type));
    }

    // Carte des morts : un trait rouge par mort, en bas du cadre.
    if (!deaths.empty()) {
        ccColor4F const red = {1.f, 0.15f, 0.15f, 0.55f};
        float const tick = std::max(3.f, Hpx * 0.08f);
        for (int column : deaths) {
            if (column < 0 || column > n) continue;
            float const x = column * sx;
            m_draw->drawSegment(CCPoint{x, 1.f}, CCPoint{x, 1.f + tick}, 0.6f, red);
        }
    }

    // Cadre.
    m_draw->drawRect(CCPoint{0.f, 0.f}, CCPoint{W, Hpx}, none, 1.f, col(p.accent, 0.8f));
}

// ---------------------------------------------------------------------------
// Aperçu du gap

GapPreviewNode* GapPreviewNode::create(CCSize const& size) {
    auto ret = new GapPreviewNode();
    if (ret->init(size)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool GapPreviewNode::init(CCSize const& size) {
    if (!CCNode::init()) return false;
    this->setContentSize(size);
    this->setAnchorPoint({0.5f, 0.5f});
    m_draw = CCDrawNode::create();
    m_draw->disableDrawArea();
    this->addChild(m_draw);
    return true;
}

void GapPreviewNode::setGap(int gap) {
    m_draw->clear();
    auto const size = this->getContentSize();
    float const W = size.width;
    float const H = size.height;
    gap = std::clamp(gap, 1, 12);

    // Échelle : gap max (8) + 1 bloc de mur de chaque côté = 10 lignes.
    float const rows = 10.f;
    float const sy = H / rows;
    float const floorY = (rows - static_cast<float>(gap)) / 2.f * sy;
    float const ceilY = floorY + static_cast<float>(gap) * sy;

    ccColor4F const bg = {20.f / 255.f, 20.f / 255.f, 60.f / 255.f, 1.f};
    ccColor4F const wall = {40.f / 255.f, 10.f / 255.f, 90.f / 255.f, 1.f};
    ccColor4F const neon = {0.f, 1.f, 1.f, 1.f};
    ccColor4F const path = {1.f, 1.f, 1.f, 0.9f};
    ccColor4F const none = {0.f, 0.f, 0.f, 0.f};

    m_draw->drawRect(CCPoint{0.f, 0.f}, CCPoint{W, H}, bg, 0.f, none);
    m_draw->drawRect(CCPoint{0.f, 0.f}, CCPoint{W, floorY}, wall, 0.f, none);
    m_draw->drawRect(CCPoint{0.f, ceilY}, CCPoint{W, H}, wall, 0.f, none);
    m_draw->drawSegment(CCPoint{0.f, floorY}, CCPoint{W, floorY}, 0.8f, neon);
    m_draw->drawSegment(CCPoint{0.f, ceilY}, CCPoint{W, ceilY}, 0.8f, neon);

    // Wave à 45° : chaque segment monte (ou descend) de toute la hauteur
    // libre, donc sa longueur suit le gap.
    float const margin = std::min(0.5f * sy, (ceilY - floorY) * 0.25f);
    float const lo = floorY + margin;
    float const hi = ceilY - margin;
    float const amp = std::max(1.f, hi - lo);
    float x = 0.f;
    float y = lo;
    bool up = true;
    for (int i = 0; i < 200 && x < W; ++i) {
        float nx = x + amp;
        float ny = up ? hi : lo;
        if (nx > W) { // dernier segment coupé au bord
            float const t = (W - x) / amp;
            ny = y + (ny - y) * t;
            nx = W;
        }
        m_draw->drawSegment(CCPoint{x, y}, CCPoint{nx, ny}, 0.9f, path);
        x = nx;
        y = ny;
        up = !up;
    }
    m_draw->drawDot(CCPoint{std::max(0.f, x - 1.f), y}, 2.f, neon);

    m_draw->drawRect(CCPoint{0.f, 0.f}, CCPoint{W, H}, none, 1.f, ccColor4F{0.f, 1.f, 1.f, 0.6f});
}
