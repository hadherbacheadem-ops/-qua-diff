#pragma once

// Carte des morts : colonnes où le joueur meurt, par niveau (clé = code de
// partage). C++ pur (testable sous Linux) ; la lecture / l'écriture du
// fichier sont faites par WaveSession (dossier de sauvegarde du mod).
//
// Limites : DEATHS_PER_LEVEL morts par niveau (les plus anciennes tombent),
// MAX_LEVELS niveaux (le moins récemment utilisé est oublié : LRU).
//
// Format texte (une ligne par niveau) :
//   RWCD1 <horloge>
//   <code> <dernier usage> <tentatives> <morts>
// <morts> : colonnes séparées par des virgules, préfixe « p » = mort en
// entraînement, « - » si aucune.

#include <cstdint>
#include <string>
#include <vector>

namespace wave {

constexpr int DEATHS_PER_LEVEL = 200;
constexpr int DEATH_MAP_MAX_LEVELS = 50;

struct DeathEntry {
    int column = 0;
    bool practice = false;
};

struct LevelDeaths {
    std::string code;
    uint64_t lastUse = 0;
    int attempts = 0; // tentatives hors entraînement (morts + réussites)
    std::vector<DeathEntry> deaths;
};

class DeathStore {
public:
    void recordDeath(std::string const& code, int column, bool practice);
    void recordCompletion(std::string const& code); // compte une tentative
    LevelDeaths const* find(std::string const& code) const;
    size_t size() const { return m_levels.size(); }

    std::string serialize() const;
    bool parse(std::string const& text); // remplace le contenu ; false si format inconnu

private:
    LevelDeaths& touch(std::string const& code);

    std::vector<LevelDeaths> m_levels;
    uint64_t m_clock = 0;
};

} // namespace wave
