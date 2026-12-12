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

void PreviewNode::setPreview(WavePreview const& p) {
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
        if (p.dual) top = std::max(top, mirror(p.floor[i]));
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
        if (inDual(a)) {
            float const mcA = static_cast<float>(mirror(p.ceil[a])), mcB = static_cast<float>(mirror(p.ceil[b]));
            float const mfA = static_cast<float>(mirror(p.floor[a])), mfB = static_cast<float>(mirror(p.floor[b]));
            quad(a, b, cA, mcA, cB, mcB); // mur central
            quad(a, b, mfA, t, mfB, t);   // au-dessus du couloir miroir
            m_draw->drawSegment(pt(a, mcA), pt(b, mcB), edgeR, edge);
            m_draw->drawSegment(pt(a, mfA), pt(b, mfB), edgeR, edge);
            m_draw->drawSegment(pt(a, static_cast<float>(mirror(p.y[a]))), pt(b, static_cast<float>(mirror(p.y[b]))), 0.5f, path);
        } else {
            quad(a, b, cA, t, cB, t); // au-dessus du plafond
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

    // Cadre.
    m_draw->drawRect(CCPoint{0.f, 0.f}, CCPoint{W, Hpx}, none, 1.f, col(p.accent, 0.8f));
}
