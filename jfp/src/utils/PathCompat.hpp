// Port 2.2091 : Geode 6 utilise asp::fs::Path au lieu de std::filesystem::path.
// Ces helpers convertissent entre les deux pour garder le code d'origine.
#pragma once
#include <Geode/Geode.hpp>
#include <asp/fs/std.hpp>
#include <filesystem>
#include <string>

inline std::filesystem::path jfpStd(asp::fs::Path const& p) {
    return p.toStdPath().unwrapOrDefault();
}
inline asp::fs::Path jfpAsp(std::filesystem::path const& p) {
    return asp::fs::Path::fromStdPath(p);
}
inline std::string jfpPathStr(std::filesystem::path const& p) {
    return asp::fs::Path::fromStdPath(p).string();
}
inline std::string jfpPathStr(asp::fs::Path const& p) {
    return p.string();
}
