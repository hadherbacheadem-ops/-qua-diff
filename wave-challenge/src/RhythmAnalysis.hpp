#pragma once

#include <cstdint>
#include <vector>

// Analyse rythmique d'une chanson, sans dépendance à Geode ni à GD.
// Entrée : signal mono (float, -1..1) à un taux d'échantillonnage donné.
// Sortie : attaques de notes (onsets) et enveloppe d'énergie, utilisées par
// le mode Rythme du générateur. Testable sous Linux sur des signaux connus.

struct RhythmOnset {
    int timeMs = 0;        // instant de l'attaque depuis le début de la chanson
    float strength = 0.f;  // force normalisée 0..1 (1 = attaque la plus forte du morceau)
    uint8_t band = 0;      // 0 = graves (grosse caisse), 1 = médiums (caisse claire, voix), 2 = aigus (charleston)
};

struct RhythmAnalysis {
    std::vector<RhythmOnset> onsets; // triés par temps croissant
    int hopMs = 0;                   // pas de l'enveloppe d'énergie
    std::vector<float> energy;       // énergie normalisée 0..1, une valeur par pas
    std::vector<int> sectionStartsMs; // changements nets d'énergie (drops, ruptures), triés
    int durationMs = 0;
    int estimatedBpm = 0;            // tempo estimé (0 si incertain)
    bool valid() const { return durationMs > 0 && !onsets.empty(); }
};

// Analyse complète. samples : mono, sampleRate typiquement 22050 ou 44100.
RhythmAnalysis analyzeRhythm(float const* samples, int count, int sampleRate);

// Sérialisation compacte (cache sur disque côté Geode). Format texte stable.
std::vector<uint8_t> serializeRhythm(RhythmAnalysis const& a);
bool deserializeRhythm(std::vector<uint8_t> const& data, RhythmAnalysis& out);
