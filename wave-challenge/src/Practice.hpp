#pragma once

// Entraînement par section : reprendre au début d'une section du niveau.
//
// Mécanisme :
//  1. Le générateur place, si WaveConfig::startPositions, un point de départ
//     (StartPosObject, ID 31) au début de chaque section, marqué « désactivé »
//     pour que GD ne le choisisse pas au chargement (au chargement, GD prend
//     le point de départ actif le plus à droite : GJBaseGameLayer::
//     findStartPosWinnerInArray, qui ignore les désactivés).
//  2. Ici, on parcourt GJBaseGameLayer::m_objects et on garde les objets
//     d'ID 31, triés par x. Section 1 = début du niveau (aucun point de
//     départ), section k + 1 = k-ième point de départ.
//  3. Pour appliquer : PlayLayer::removeAllCheckpoints() (sinon, en
//     entraînement, resetLevel repart du dernier checkpoint), puis
//     PlayLayer::switchToStartPosObject(obj) — la fonction qu'utilise le
//     sélecteur de points de départ de GD : setActiveStartPosObject(obj)
//     (m_startPosObject, m_isTestMode = obj != nullptr), resetLevelFromStart(),
//     mise à jour de la caméra et de la visibilité, startMusic().
//     Avec obj = nullptr : retour au vrai début (m_isTestMode = false).
//  4. Si aucun objet d'ID 31 n'est trouvé (générateur sans points de départ),
//     l'option n'est pas affichée.

#include <Geode/Geode.hpp>

#include <vector>

namespace wave::practice {

// Points de départ du niveau en cours, triés par x (vide si aucun).
std::vector<StartPosObject*> startPositions(PlayLayer* layer);

// Section courante (0 = début du niveau, k = k-ième point de départ).
int currentSection(PlayLayer* layer, std::vector<StartPosObject*> const& list);

// Reprend au début de la section (0 = début du niveau).
void goToSection(PlayLayer* layer, int section);

} // namespace wave::practice
