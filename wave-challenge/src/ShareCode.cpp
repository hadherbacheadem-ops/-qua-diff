#include "ShareCode.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace wave {

namespace {

constexpr char ALPHABET[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr int GROUP = 5;
constexpr int MIN_CHARS = 15;
constexpr int MAX_CHARS = 30;

class BitWriter {
public:
    void put(uint32_t value, int bits) {
        for (int i = bits - 1; i >= 0; --i) m_bits.push_back(static_cast<uint8_t>((value >> i) & 1u));
    }
    std::vector<uint8_t> const& bits() const { return m_bits; }

private:
    std::vector<uint8_t> m_bits;
};

class BitReader {
public:
    explicit BitReader(std::vector<uint8_t> const& bits) : m_bits(bits) {}
    bool get(int bits, uint32_t& out) {
        if (m_pos + static_cast<size_t>(bits) > m_bits.size()) return false;
        uint32_t v = 0;
        for (int i = 0; i < bits; ++i) v = (v << 1) | m_bits[m_pos++];
        out = v;
        return true;
    }
    size_t pos() const { return m_pos; }

private:
    std::vector<uint8_t> const& m_bits;
    size_t m_pos = 0;
};

// CRC-16/CCITT-FALSE sur les bits de la charge utile (regroupés en octets,
// dernier octet complété par des zéros), précédés de l'octet de version.
uint16_t checksum(std::vector<uint8_t> const& bits, size_t count) {
    uint16_t crc = 0xFFFF;
    auto feed = [&](uint8_t byte) {
        crc ^= static_cast<uint16_t>(byte) << 8;
        for (int k = 0; k < 8; ++k) {
            crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
        }
    };
    feed(1); // version du format
    for (size_t i = 0; i < count; i += 8) {
        uint8_t byte = 0;
        for (size_t k = 0; k < 8; ++k) {
            byte = static_cast<uint8_t>(byte << 1);
            if (i + k < count) byte |= bits[i + k];
        }
        feed(byte);
    }
    return crc;
}

int charValue(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (c == 'O') c = '0';
    if (c == 'I' || c == 'L') c = '1';
    for (int i = 0; i < 32; ++i) {
        if (ALPHABET[i] == c) return i;
    }
    return -1;
}

bool isAlnum(char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

// Position juste après le préfixe « RWC1 » (casse ignorée), ou npos.
size_t findPrefix(std::string const& text) {
    std::string upper = text;
    for (auto& c : upper) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    size_t const at = upper.find(SHARE_CODE_PREFIX);
    if (at == std::string::npos) return std::string::npos;
    return at + 4;
}

} // namespace

std::string encodeShareCode(WaveConfig const& cfg) {
    BitWriter w;
    w.put(static_cast<uint32_t>(std::clamp(static_cast<int>(cfg.mode), 0, 7)), 3);
    if (cfg.skill >= 0) {
        w.put(1, 1);
        w.put(static_cast<uint32_t>(std::clamp(cfg.skill, 0, 300)), 9);
    } else {
        w.put(0, 1);
        w.put(static_cast<uint32_t>(std::clamp(cfg.difficulty, 0, 3)), 2);
    }
    w.put(static_cast<uint32_t>(std::clamp(cfg.length, 1, SHARE_MAX_LENGTH)), 11);
    w.put(static_cast<uint32_t>(std::clamp(cfg.height, 1, SHARE_MAX_HEIGHT)), 5);
    w.put(static_cast<uint32_t>(std::clamp(cfg.speed, 0, 4)), 3);
    w.put(cfg.mini ? 1u : 0u, 1);
    w.put(cfg.speedChanges ? 1u : 0u, 1);
    w.put(cfg.sizeChanges ? 1u : 0u, 1);
    w.put(static_cast<uint32_t>(std::clamp(cfg.gap, 0, SHARE_MAX_GAP)), 4);
    w.put(cfg.musicSync ? 1u : 0u, 1);
    if (cfg.customSongID > 0) {
        w.put(1, 1);
        w.put(static_cast<uint32_t>(std::min(cfg.customSongID, SHARE_MAX_CUSTOM)), 30);
    } else {
        w.put(0, 1);
        w.put(static_cast<uint32_t>(std::clamp(cfg.songID, -1, SHARE_MAX_SONG) + 1), 5);
    }
    w.put(static_cast<uint32_t>(std::clamp(cfg.theme, 0, 7)), 3);
    w.put(std::clamp<uint32_t>(cfg.seed, 1u, SHARE_MAX_SEED), 30);

    std::vector<uint8_t> bits = w.bits();
    uint16_t const crc = checksum(bits, bits.size());
    for (int i = 15; i >= 0; --i) bits.push_back(static_cast<uint8_t>((crc >> i) & 1u));

    size_t chars = (bits.size() + 4) / 5;
    chars = (chars + GROUP - 1) / GROUP * GROUP;
    bits.resize(chars * 5, 0);

    std::string out = SHARE_CODE_PREFIX;
    for (size_t c = 0; c < chars; ++c) {
        if (c % GROUP == 0) out += '-';
        int v = 0;
        for (int k = 0; k < 5; ++k) v = (v << 1) | bits[c * 5 + k];
        out += ALPHABET[v];
    }
    return out;
}

bool decodeShareCode(std::string const& text, WaveConfig& out) {
    size_t pos = findPrefix(text);
    if (pos == std::string::npos) return false;

    // Caractères du code : alphanumériques, tirets et espaces ignorés ; on
    // s'arrête au premier autre caractère (ou à la fin).
    std::vector<int> values;
    for (; pos < text.size(); ++pos) {
        char const c = text[pos];
        if (c == '-' || c == ' ') continue;
        if (!isAlnum(c)) break;
        int const v = charValue(c);
        if (v < 0) return false;
        values.push_back(v);
        if (static_cast<int>(values.size()) > MAX_CHARS) return false;
    }
    int const count = static_cast<int>(values.size());
    if (count < MIN_CHARS || count % GROUP != 0) return false;

    std::vector<uint8_t> bits;
    bits.reserve(values.size() * 5);
    for (int v : values) {
        for (int k = 4; k >= 0; --k) bits.push_back(static_cast<uint8_t>((v >> k) & 1));
    }

    BitReader r(bits);
    uint32_t mode, diffKind, diff = 0, skill = 0, length, height, speed, mini, speedChanges, sizeChanges, gap, sync,
        songKind;
    uint32_t song = 0, custom = 0, theme, seed, crc;
    if (!r.get(3, mode) || !r.get(1, diffKind)) return false;
    if (diffKind) {
        if (!r.get(9, skill)) return false;
    } else if (!r.get(2, diff)) {
        return false;
    }
    if (!r.get(11, length) || !r.get(5, height) || !r.get(3, speed) || !r.get(1, mini) ||
        !r.get(1, speedChanges) || !r.get(1, sizeChanges) || !r.get(4, gap) || !r.get(1, sync) || !r.get(1, songKind)) {
        return false;
    }
    if (songKind) {
        if (!r.get(30, custom)) return false;
    } else if (!r.get(5, song)) {
        return false;
    }
    if (!r.get(3, theme) || !r.get(30, seed)) return false;
    size_t const payloadBits = r.pos();
    if (!r.get(16, crc)) return false;
    if (crc != checksum(bits, payloadBits)) return false;

    // Bourrage : uniquement des zéros, et pas un groupe de trop.
    size_t const used = r.pos();
    for (size_t i = used; i < bits.size(); ++i) {
        if (bits[i]) return false;
    }
    size_t expected = (used + 4) / 5;
    expected = (expected + GROUP - 1) / GROUP * GROUP;
    if (expected != values.size()) return false;

    // Bornes.
    if (mode >= static_cast<uint32_t>(WAVE_MODE_COUNT)) return false;
    if (diffKind && skill > 300) return false;
    if (length < 1 || height < 1 || speed > 4) return false;
    if (songKind && (custom < 1 || custom > static_cast<uint32_t>(SHARE_MAX_CUSTOM))) return false;
    if (theme >= static_cast<uint32_t>(WAVE_THEME_COUNT)) return false;
    if (seed < 1 || seed > SHARE_MAX_SEED) return false;

    out.mode = static_cast<WaveMode>(mode);
    out.skill = diffKind ? static_cast<int>(skill) : -1;
    out.difficulty = diffKind ? std::min(3, static_cast<int>(skill) / 100) : static_cast<int>(diff);
    out.length = static_cast<int>(length);
    out.height = static_cast<int>(height);
    out.speed = static_cast<int>(speed);
    out.mini = mini != 0;
    out.speedChanges = speedChanges != 0;
    out.sizeChanges = sizeChanges != 0;
    out.gap = static_cast<int>(gap);
    out.musicSync = sync != 0;
    out.customSongID = songKind ? static_cast<int>(custom) : 0;
    out.songID = songKind ? -1 : static_cast<int>(song) - 1;
    out.theme = static_cast<int>(theme);
    out.seed = seed;
    return true;
}

} // namespace wave
