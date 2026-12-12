#pragma once

// Codes de partage lisibles : « RWC1-XXXXX-XXXXX-XXXXX-XXXXX ».
// C++ pur (aucune dépendance à Geode) : testé sous Linux par aller-retour.
//
// Contenu (v1), bits écrits du poids fort au poids faible :
//   mode 3 | type de difficulté 1 (0 = palier, 1 = skill continu)
//   | palier 2 ou skill 9 (0..300) | longueur 11 (1..2047 colonnes)
//   | hauteur 5 (1..31) | vitesse 3 (0..4) | mini 1 | vitesse variable 1
//   | portails de taille 1 | gap 4 (0 = auto, 2..8) | synchro 1 | type de chanson 1 (0 = officielle, 1 = custom)
//   | officielle : songID + 1 sur 5 bits (0 = hasard) ; custom : ID sur 30 bits
//   | thème 3 | seed 30 (1..999 999 999) | CRC-16/CCITT 16 bits
// Les bits sont écrits en base 32 de Crockford (pas de I, L, O, U ; à la
// lecture O = 0, I et L = 1, minuscules acceptées), complétés par des zéros
// jusqu'à un multiple de 5 caractères, en groupes de 5 séparés par « - ».
// Code officiel : 4 groupes ; code avec musique custom : 5 groupes.

#include <string>

#include "Generator.hpp"

namespace wave {

constexpr char const* SHARE_CODE_PREFIX = "RWC1";
constexpr int SHARE_MAX_LENGTH = 2047;
constexpr int SHARE_MAX_HEIGHT = 31;
constexpr int SHARE_MAX_GAP = 15;           // WaveConfig::gap (0 ou 2..8 en pratique)
constexpr int SHARE_MAX_SONG = 30;          // songID officiel max encodable
constexpr int SHARE_MAX_CUSTOM = 999999999; // ID de musique custom max
constexpr uint32_t SHARE_MAX_SEED = 999999999u;

// Encode les champs partageables de cfg (valeurs ramenées dans leurs bornes).
std::string encodeShareCode(WaveConfig const& cfg);

// Cherche un code dans text (texte autour, espaces et tirets tolérés) et le
// décode. Renvoie false si absent ou invalide (caractère inconnu, longueur,
// checksum, valeur hors bornes). En cas de succès, écrit dans out : mode,
// difficulty, skill, length, height, speed, mini, speedChanges, sizeChanges,
// gap, musicSync,
// songID, customSongID, theme, seed. Les autres champs ne sont pas touchés.
bool decodeShareCode(std::string const& text, WaveConfig& out);

} // namespace wave
