#include "Practice.hpp"

#include <Geode/binding/StartPosObject.hpp>

#include <algorithm>

using namespace geode::prelude;

namespace wave::practice {

namespace {
constexpr int START_POS_ID = 31;
}

std::vector<StartPosObject*> startPositions(PlayLayer* layer) {
    std::vector<StartPosObject*> out;
    if (!layer || !layer->m_objects) return out;
    for (auto obj : CCArrayExt<GameObject*>(layer->m_objects)) {
        if (obj && obj->m_objectID == START_POS_ID) out.push_back(static_cast<StartPosObject*>(obj));
    }
    std::sort(out.begin(), out.end(), [](StartPosObject* a, StartPosObject* b) {
        return a->getPositionX() < b->getPositionX();
    });
    return out;
}

int currentSection(PlayLayer* layer, std::vector<StartPosObject*> const& list) {
    if (!layer || !layer->m_startPosObject) return 0;
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i] == layer->m_startPosObject) return static_cast<int>(i) + 1;
    }
    return 0;
}

void goToSection(PlayLayer* layer, int section) {
    if (!layer) return;
    auto const list = startPositions(layer);
    StartPosObject* target = nullptr;
    if (section >= 1 && section <= static_cast<int>(list.size())) target = list[section - 1];
    layer->removeAllCheckpoints();
    layer->switchToStartPosObject(target);
}

} // namespace wave::practice
