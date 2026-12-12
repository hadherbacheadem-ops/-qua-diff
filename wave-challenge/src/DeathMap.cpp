#include "DeathMap.hpp"

#include <algorithm>
#include <sstream>

namespace wave {

LevelDeaths& DeathStore::touch(std::string const& code) {
    ++m_clock;
    for (auto& level : m_levels) {
        if (level.code == code) {
            level.lastUse = m_clock;
            return level;
        }
    }
    if (static_cast<int>(m_levels.size()) >= DEATH_MAP_MAX_LEVELS) {
        auto oldest = std::min_element(m_levels.begin(), m_levels.end(),
                                       [](LevelDeaths const& a, LevelDeaths const& b) { return a.lastUse < b.lastUse; });
        m_levels.erase(oldest);
    }
    LevelDeaths level;
    level.code = code;
    level.lastUse = m_clock;
    m_levels.push_back(std::move(level));
    return m_levels.back();
}

void DeathStore::recordDeath(std::string const& code, int column, bool practice) {
    if (code.empty()) return;
    auto& level = touch(code);
    level.deaths.push_back({std::max(0, column), practice});
    if (static_cast<int>(level.deaths.size()) > DEATHS_PER_LEVEL) {
        level.deaths.erase(level.deaths.begin(), level.deaths.end() - DEATHS_PER_LEVEL);
    }
    if (!practice) ++level.attempts;
}

void DeathStore::recordCompletion(std::string const& code) {
    if (code.empty()) return;
    ++touch(code).attempts;
}

LevelDeaths const* DeathStore::find(std::string const& code) const {
    for (auto const& level : m_levels) {
        if (level.code == code) return &level;
    }
    return nullptr;
}

std::string DeathStore::serialize() const {
    std::string out = "RWCD1 " + std::to_string(m_clock) + "\n";
    for (auto const& level : m_levels) {
        out += level.code + " " + std::to_string(level.lastUse) + " " + std::to_string(level.attempts) + " ";
        if (level.deaths.empty()) out += "-";
        for (size_t i = 0; i < level.deaths.size(); ++i) {
            if (i) out += ',';
            if (level.deaths[i].practice) out += 'p';
            out += std::to_string(level.deaths[i].column);
        }
        out += "\n";
    }
    return out;
}

bool DeathStore::parse(std::string const& text) {
    std::istringstream in(text);
    std::string magic;
    uint64_t clock = 0;
    if (!(in >> magic >> clock) || magic != "RWCD1") return false;

    std::vector<LevelDeaths> levels;
    std::string code, list;
    uint64_t lastUse = 0;
    int attempts = 0;
    while (in >> code >> lastUse >> attempts >> list) {
        LevelDeaths level;
        level.code = code;
        level.lastUse = std::min(lastUse, clock);
        level.attempts = std::max(0, attempts);
        if (list != "-") {
            std::istringstream items(list);
            std::string item;
            while (std::getline(items, item, ',')) {
                DeathEntry e;
                size_t start = 0;
                if (!item.empty() && item[0] == 'p') {
                    e.practice = true;
                    start = 1;
                }
                if (start >= item.size() || item.size() - start > 9) continue;
                bool digits = true;
                int v = 0;
                for (size_t k = start; k < item.size(); ++k) {
                    if (item[k] < '0' || item[k] > '9') {
                        digits = false;
                        break;
                    }
                    v = v * 10 + (item[k] - '0');
                }
                if (!digits) continue;
                e.column = v;
                level.deaths.push_back(e);
            }
            if (static_cast<int>(level.deaths.size()) > DEATHS_PER_LEVEL) {
                level.deaths.erase(level.deaths.begin(), level.deaths.end() - DEATHS_PER_LEVEL);
            }
        }
        levels.push_back(std::move(level));
        if (static_cast<int>(levels.size()) >= DEATH_MAP_MAX_LEVELS) break;
    }
    m_levels = std::move(levels);
    m_clock = clock;
    return true;
}

} // namespace wave
