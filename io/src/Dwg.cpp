// DWG, the format of AutoCAD: R13, R14, 2000, 2004, 2007, 2010, 2013 and 2018 (which later versions write too). Only
// what a board needs is read: the lines, arcs, circles, ellipses, splines and polylines of the model with the blocks
// inserted into it, their layers and the unit of the drawing. The layout of the files follows the public descriptions
// of the format (the Open Design Specification for .dwg files; checked against the drawings of LibreDWG's tests).
//
// A file is untrusted: every read is checked against the end of what is read from, and what is not understood ends
// with a std::runtime_error.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <stdexcept>

#include "Cad.h"

namespace ctrlboard::io {

namespace {

using Bytes = std::vector<std::uint8_t>;
constexpr double kPi = 3.14159265358979323846;
constexpr std::size_t kMostBytes = 1u << 30;

[[noreturn]] void broken() { throw std::runtime_error("the DWG file is damaged or of a kind that is not known; save it from the CAD program as DXF"); }

enum Version { R13 = 1012, R14 = 1014, R2000 = 1015, R2004 = 1018, R2007 = 1021, R2010 = 1024, R2013 = 1027, R2018 = 1032 };

// A stream of bits, the highest of a byte first.
class Bits {
public:
    Bits(const std::uint8_t* data, std::size_t bytes, int version, std::size_t bit = 0) : m_data(data), m_end(bytes * 8), m_at(bit), m_version(version) {
        if (bit > m_end) broken();
    }
    std::size_t at() const { return m_at; }
    void seek(std::size_t bit) {
        if (bit > m_end) broken();
        m_at = bit;
    }
    void skipBytes(std::uint64_t count) {
        if (count > (m_end - m_at) / 8) broken();
        m_at += static_cast<std::size_t>(count) * 8;
    }
    bool b() {
        if (m_at >= m_end) broken();
        const bool set = m_data[m_at / 8] & (0x80 >> (m_at % 8));
        ++m_at;
        return set;
    }
    int bb() { const int high = b(); return high * 2 + b(); }
    std::uint8_t rc() {
        if (m_at + 8 > m_end) broken();
        const std::size_t byte = m_at / 8, shift = m_at % 8;
        m_at += 8;
        return shift == 0 ? m_data[byte] : static_cast<std::uint8_t>(m_data[byte] << shift | m_data[byte + 1] >> (8 - shift));
    }
    std::uint16_t rs() { const std::uint16_t low = rc(); return static_cast<std::uint16_t>(low | rc() << 8); }
    std::uint32_t rl() { const std::uint32_t low = rs(); return low | static_cast<std::uint32_t>(rs()) << 16; }
    std::uint64_t rll() { const std::uint64_t low = rl(); return low | static_cast<std::uint64_t>(rl()) << 32; }
    double rd() { return real(rll()); }
    int bs() {
        switch (bb()) {
        case 0: return static_cast<std::int16_t>(rs());
        case 1: return rc();
        case 2: return 0;
        default: return 256;
        }
    }
    std::uint32_t bl() {
        switch (bb()) {
        case 0: return rl();
        case 1: return rc();
        default: return 0;
        }
    }
    std::uint64_t bll() {
        const int bytes = bb() * 2 + b();
        std::uint64_t value = 0;
        for (int i = 0; i < bytes; ++i) value |= static_cast<std::uint64_t>(rc()) << (8 * i);
        return value;
    }
    double bd() {
        switch (bb()) {
        case 0: return rd();
        case 1: return 1;
        default: return 0;
        }
    }
    // A number kept as what differs from another one.
    double dd(double other) {
        const int code = bb();
        if (code == 0) return other;
        if (code == 3) return rd();
        std::uint64_t u = 0;
        std::memcpy(&u, &other, 8);
        static constexpr int kMore[6] = {4, 5, 0, 1, 2, 3};
        for (int i = code == 2 ? 0 : 2; i < 6; ++i) {
            const int shift = 8 * kMore[i];
            u = (u & ~(std::uint64_t{0xff} << shift)) | static_cast<std::uint64_t>(rc()) << shift;
        }
        return real(u);
    }
    CadPoint point3() { CadPoint p; p.x = bd(), p.y = bd(), bd(); return p; }
    CadPoint point2() { CadPoint p; p.x = rd(), p.y = rd(); return p; }
    void thickness() { if (m_version < R2000 || !b()) bd(); }
    // The direction the plane of an entity is seen from: true when from below.
    bool below() {
        if (m_version >= R2000 && b()) return false;
        bd(), bd();
        return bd() < 0;
    }
    // Lengths and steps of seven bits a byte; signed ones keep the sign in the last byte.
    std::uint64_t umc() {
        std::uint64_t value = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            const std::uint8_t byte = rc();
            value |= static_cast<std::uint64_t>(byte & 0x7f) << shift;
            if (!(byte & 0x80)) return value;
        }
        broken();
    }
    std::int64_t mc() {
        std::int64_t value = 0;
        for (int shift = 0; shift < 63; shift += 7) {
            const std::uint8_t byte = rc();
            if (byte & 0x80) {
                value |= static_cast<std::int64_t>(byte & 0x7f) << shift;
                continue;
            }
            value |= static_cast<std::int64_t>(byte & 0x3f) << shift;
            return byte & 0x40 ? -value : value;
        }
        broken();
    }
    std::uint32_t ms() {
        const std::uint32_t low = rs();
        return low & 0x8000 ? (low & 0x7fff) | static_cast<std::uint32_t>(rs()) << 15 : low;
    }
    struct Handle {
        int code = 0;
        std::uint64_t value = 0;
        // A reference may be written as a step from the object it stands in.
        std::uint64_t from(std::uint64_t own) const {
            return code == 6 ? own + 1 : code == 8 ? own - 1 : code == 10 ? own + value : code == 12 ? own - value : value;
        }
    };
    Handle h() {
        const std::uint8_t head = rc();
        Handle handle{head >> 4, 0};
        if ((head & 15) > 8) broken();
        for (int i = 0; i < (head & 15); ++i) handle.value = handle.value << 8 | rc();
        return handle;
    }
    // A text in one-byte letters, or in UTF-16 since 2007.
    std::string text() {
        const int length = static_cast<std::uint16_t>(bs());
        std::string out;
        for (int i = 0; i < length; ++i) {
            const std::uint32_t letter = m_version >= R2007 ? rs() : rc();
            if (letter == 0) continue;
            if (letter < 0x80) out += static_cast<char>(letter);
            else if (letter < 0x800) out += {static_cast<char>(0xc0 | letter >> 6), static_cast<char>(0x80 | (letter & 63))};
            else out += {static_cast<char>(0xe0 | letter >> 12), static_cast<char>(0x80 | (letter >> 6 & 63)), static_cast<char>(0x80 | (letter & 63))};
        }
        return out;
    }

private:
    static double real(std::uint64_t u) {
        double value = 0;
        std::memcpy(&value, &u, 8);
        return std::isfinite(value) ? value : 0;
    }
    const std::uint8_t* m_data;
    std::size_t m_end, m_at;
    int m_version;
};

std::uint64_t little(const std::uint8_t* data, std::size_t size, std::uint64_t at, int bytes) {
    if (at > size || size - at < static_cast<std::size_t>(bytes)) broken();
    std::uint64_t value = 0;
    for (int i = 0; i < bytes; ++i) value |= static_cast<std::uint64_t>(data[at + static_cast<std::size_t>(i)]) << (8 * i);
    return value;
}

// What the file is made of, whatever way it is packed.
struct Parts {
    Bytes header;                                   // the variables of the drawing, from its sentinel
    Bytes classes;
    Bytes handles;                                  // where every object is
    Bytes objects;                                  // the objects; before 2004 the whole file
};

// ---- 2004, 2010, 2013, 2018: pages packed with a kind of LZ77 -------------------

Bytes unpack2004(const std::uint8_t* from, std::size_t size, std::size_t most) {
    Bytes out;
    std::size_t at = 0;
    const auto next = [&]() -> std::uint8_t {
        if (at >= size) broken();
        return from[at++];
    };
    const auto longer = [&](std::size_t bits) {   // a length that goes on in further bytes
        std::size_t length = 0;
        std::uint8_t byte = 0;
        while ((byte = next()) == 0) length += 0xff;
        return length + byte + bits;
    };
    const auto literal = [&](std::uint8_t opcode) { return (opcode & 15) == 0 ? longer(15) + 3 : static_cast<std::size_t>(opcode & 15) + 3; };
    const auto copy = [&](std::size_t length) {
        if (length > size - at || out.size() + length > most) broken();
        out.insert(out.end(), from + at, from + at + length);
        at += length;
        return next();
    };
    std::uint8_t opcode = next();
    if ((opcode & 0xf0) == 0) opcode = copy(literal(opcode));
    while (opcode != 0x11 && out.size() < most) {
        std::size_t length = 0, offset = 0;
        if (opcode < 0x10 || opcode >= 0x40) {
            if (opcode < 0x10) broken();
            length = static_cast<std::size_t>(opcode >> 4) - 1;
            offset = (static_cast<std::size_t>(opcode >> 2 & 3) | static_cast<std::size_t>(next()) << 2) + 1;
        } else {
            const std::size_t bits = opcode < 0x20 ? 7 : 31;
            length = ((opcode & bits) == 0 ? longer(bits) : opcode & bits) + 2;
            offset = opcode < 0x20 ? static_cast<std::size_t>(opcode & 8) << 11 : 0;
            const std::size_t plus = opcode < 0x20 ? 0x4000 : 1;
            opcode = next();
            offset |= static_cast<std::size_t>(opcode >> 2);
            offset |= static_cast<std::size_t>(next()) << 6;
            offset += plus;
        }
        if (offset > out.size()) broken();
        for (std::size_t i = 0; i < length && out.size() < most; ++i) out.push_back(out[out.size() - offset]);
        std::size_t plain = opcode & 3;
        if (plain == 0) {
            opcode = next();
            if ((opcode & 0xf0) == 0) plain = literal(opcode);
        }
        if (plain > 0) {
            if (out.size() + plain > most) break;   // the last page ends in the middle
            opcode = copy(plain);
        }
    }
    return out;
}

Parts parts2004(const std::uint8_t* file, std::size_t size) {
    // The header at 0x80 is written under a mask.
    if (size < 0x100) broken();
    std::array<std::uint8_t, 0x6c> head{};
    std::uint32_t seed = 1;
    for (std::size_t i = 0; i < head.size(); ++i) {
        seed = seed * 0x343fd + 0x269ec3;
        head[i] = file[0x80 + i] ^ static_cast<std::uint8_t>(seed >> 16);
    }
    if (std::memcmp(head.data(), "AcFssFcAJMB", 11) != 0) broken();
    const std::uint64_t mapAt = little(head.data(), head.size(), 0x54, 8) + 0x100;
    const std::uint32_t infoPage = static_cast<std::uint32_t>(little(head.data(), head.size(), 0x5c, 4));
    // A page of the system: its kind, its sizes, then its packed contents.
    const auto system = [&](std::uint64_t at, std::uint32_t kind) {
        if (little(file, size, at, 4) != kind) broken();
        const std::uint64_t whole = little(file, size, at + 4, 4), packed = little(file, size, at + 8, 4);
        if (at + 20 > size || packed > size - at - 20 || whole > kMostBytes) broken();
        return unpack2004(file + at + 20, static_cast<std::size_t>(packed), static_cast<std::size_t>(whole));
    };
    // The pages follow one another from 0x100.
    std::map<std::int32_t, std::uint64_t> pages;
    {
        const Bytes map = system(mapAt, 0x41630e3b);
        std::uint64_t address = 0x100;
        for (std::size_t at = 0; at + 8 <= map.size();) {
            const std::int32_t number = static_cast<std::int32_t>(little(map.data(), map.size(), at, 4));
            pages[number] = address;
            address += little(map.data(), map.size(), at + 4, 4);
            at += number < 0 ? 24 : 8;
        }
    }
    const auto infoAt = pages.find(static_cast<std::int32_t>(infoPage));
    if (infoAt == pages.end()) broken();
    const Bytes info = system(infoAt->second, 0x4163003b);
    const auto word = [&](std::uint64_t at, int bytes) { return little(info.data(), info.size(), at, bytes); };
    Parts parts;
    std::uint64_t at = 20;
    for (std::uint64_t left = word(0, 4); left > 0; --left) {
        const std::uint64_t whole = word(at, 8), count = word(at + 8, 4), pageSize = word(at + 12, 4), packed = word(at + 20, 4), masked = word(at + 28, 4);
        if (at + 96 > info.size()) broken();
        const std::string name(reinterpret_cast<const char*>(info.data()) + at + 32, strnlen(reinterpret_cast<const char*>(info.data()) + at + 32, 64));
        at += 96;
        Bytes* into = name == "AcDb:Header" ? &parts.header : name == "AcDb:Classes" ? &parts.classes : name == "AcDb:Handles" ? &parts.handles
                      : name == "AcDb:AcDbObjects" ? &parts.objects : nullptr;
        if (count > info.size()) broken();
        if (into) {
            if (masked == 1) throw std::runtime_error("the DWG file is protected by a password");
            if (whole > kMostBytes || pageSize == 0 || pageSize > (1u << 24)) broken();
            into->assign(static_cast<std::size_t>(whole), 0);
        }
        for (std::uint64_t i = 0; i < count; ++i, at += 16) {
            const auto page = pages.find(static_cast<std::int32_t>(word(at, 4)));
            const std::uint64_t start = word(at + 8, 8);
            if (!into) continue;
            if (page == pages.end() || page->second + 32 > size) broken();
            const std::uint32_t mask = 0x4164536b ^ static_cast<std::uint32_t>(page->second);
            const std::uint64_t bytes = static_cast<std::uint32_t>(little(file, size, page->second + 8, 4)) ^ mask;
            const std::uint64_t data = page->second + 32;
            if (bytes > size - data || start > into->size()) broken();
            Bytes got;
            if (packed == 2) got = unpack2004(file + data, static_cast<std::size_t>(bytes), static_cast<std::size_t>(pageSize));
            else got.assign(file + data, file + data + bytes);
            std::copy_n(got.begin(), std::min(got.size(), into->size() - static_cast<std::size_t>(start)), into->begin() + static_cast<std::ptrdiff_t>(start));
        }
    }
    return parts;
}

// ---- 2007: pages in blocks of an error correcting code, packed another way --------

// The bytes of the message; the code itself is not used to repair anything.
Bytes unwoven(const std::uint8_t* from, std::size_t size, std::size_t blocks, std::size_t message) {
    if (blocks == 0 || blocks * message > size) broken();
    Bytes out;
    out.reserve(blocks * message);
    for (std::size_t block = 0; block < blocks; ++block) {
        for (std::size_t i = 0; i < message; ++i) out.push_back(from[block + i * blocks]);
    }
    return out;
}

// Plain bytes are stored in groups in an order of their own: for a rest of 1 to 31 bytes the groups by size and where
// they are in the file; 2 and 3 stand backwards, 16 is two times 8 the other way round.
void plain2007(Bytes& out, const std::uint8_t* from, std::size_t length) {
    const auto group = [&](std::size_t size, std::size_t at) {
        if (size == 16) {
            out.insert(out.end(), from + at + 8, from + at + 16);
            out.insert(out.end(), from + at, from + at + 8);
        } else if (size == 2 || size == 3) {
            for (std::size_t i = size; i > 0; --i) out.push_back(from[at + i - 1]);
        } else {
            out.insert(out.end(), from + at, from + at + size);
        }
    };
    for (; length >= 32; length -= 32, from += 32) group(16, 16), group(16, 0);
    using Groups = std::vector<std::pair<std::uint8_t, std::uint8_t>>;
    static const std::array<Groups, 32> kGroups = {{
        {}, {{1, 0}}, {{2, 0}}, {{3, 0}}, {{4, 0}}, {{1, 4}, {4, 0}}, {{1, 5}, {4, 1}, {1, 0}}, {{2, 5}, {4, 1}, {1, 0}},
        {{8, 0}}, {{1, 8}, {8, 0}}, {{1, 9}, {8, 1}, {1, 0}}, {{2, 9}, {8, 1}, {1, 0}}, {{4, 8}, {8, 0}}, {{1, 12}, {4, 8}, {8, 0}},
        {{1, 13}, {4, 9}, {8, 1}, {1, 0}}, {{2, 13}, {4, 9}, {8, 1}, {1, 0}}, {{16, 0}}, {{8, 9}, {1, 8}, {8, 0}}, {{1, 17}, {16, 1}, {1, 0}},
        {{3, 16}, {16, 0}}, {{4, 16}, {16, 0}}, {{1, 20}, {4, 16}, {16, 0}}, {{2, 20}, {4, 16}, {16, 0}}, {{3, 20}, {4, 16}, {16, 0}},
        {{8, 16}, {16, 0}}, {{8, 17}, {1, 16}, {16, 0}}, {{1, 25}, {8, 17}, {1, 16}, {16, 0}}, {{2, 25}, {8, 17}, {1, 16}, {16, 0}},
        {{4, 24}, {8, 16}, {16, 0}}, {{1, 28}, {4, 24}, {8, 16}, {16, 0}}, {{2, 28}, {4, 24}, {8, 16}, {16, 0}}, {{1, 30}, {4, 26}, {8, 18}, {16, 2}, {2, 0}},
    }};
    for (const auto& [size, at] : kGroups[length]) group(size, at);
}

Bytes unpack2007(const Bytes& from, std::size_t size, std::size_t most) {
    size = std::min(size, from.size());
    Bytes out;
    std::size_t at = 0;
    const auto next = [&]() -> std::size_t {
        if (at >= size) broken();
        return from[at++];
    };
    std::size_t length = 0, offset = 0, opcode = next();
    if ((opcode & 0xf0) == 0x20) {
        next(), next();
        length = next() & 7;
        if (length == 0) broken();
    }
    const auto instruction = [&] {
        switch (opcode >> 4) {
        case 0:
            length = (opcode & 15) + 0x13;
            offset = next(), opcode = next();
            length += opcode >> 3 & 0x10;
            offset += ((opcode & 0x78) << 5) + 1;
            break;
        case 1:
            length = (opcode & 15) + 3;
            offset = next(), opcode = next();
            offset += ((opcode & 0xf8) << 5) + 1;
            break;
        case 2:
            offset = next();
            offset |= next() << 8;
            length = opcode & 7;
            if ((opcode & 8) == 0) {
                opcode = next();
                length += opcode & 0xf8;
            } else {
                ++offset;
                length += next() << 3;
                opcode = next();
                length += ((opcode & 0xf8) << 8) + 0x100;
            }
            break;
        default:
            length = opcode >> 4;
            offset = opcode & 15;
            opcode = next();
            offset += ((opcode & 0xf8) << 1) + 1;
        }
    };
    while (at < size) {
        if (length == 0) {
            length = opcode + 8;
            if (length == 0x17) {
                std::size_t more = next();
                length += more;
                if (more == 0xff) {
                    do {
                        more = next();
                        more |= next() << 8;
                        length += more;
                    } while (more == 0xffff);
                }
            }
        }
        if (length > size - at || out.size() + length > most) broken();
        plain2007(out, from.data() + at, length);
        at += length;
        length = 0;
        if (at >= size) break;
        opcode = next();
        instruction();
        while (true) {
            if (offset > out.size() || out.size() + length > most) broken();
            for (std::size_t i = 0; i < length; ++i) out.push_back(out[out.size() - offset]);
            length = opcode & 7;
            if (length != 0 || at >= size) break;
            opcode = next();
            if (opcode >> 4 == 0) break;
            if (opcode >> 4 == 15) opcode &= 15;
            instruction();
        }
    }
    return out;
}

Parts parts2007(const std::uint8_t* file, std::size_t size) {
    if (size < 0x480) broken();
    const Bytes first = unwoven(file + 0x80, 0x3d8, 3, 239);
    const std::int32_t packed = static_cast<std::int32_t>(little(first.data(), first.size(), 24, 4));
    const Bytes rest(first.begin() + 32, first.end());
    const Bytes head = packed > 0 ? unpack2007(rest, static_cast<std::size_t>(packed), 0x110) : rest;
    const auto field = [&](std::size_t index) { return little(head.data(), head.size(), index * 8, 8); };
    // A page of the system: written several times over, in blocks of 239 bytes.
    const auto system = [&](std::uint64_t at, std::uint64_t packedSize, std::uint64_t whole, std::uint64_t times) {
        if (packedSize > size || whole > kMostBytes || times == 0 || times > 1000 || at > size) broken();
        const std::size_t blocks = (((static_cast<std::size_t>(packedSize) + 7) & ~std::size_t{7}) * static_cast<std::size_t>(times) + 238) / 239;
        const std::size_t page = (blocks * 255 + 7) & ~std::size_t{7};
        if (page > size - at) broken();
        Bytes data = unwoven(file + at, page, blocks, 239);
        if (packedSize < whole) return unpack2007(data, static_cast<std::size_t>(packedSize), static_cast<std::size_t>(whole));
        data.resize(static_cast<std::size_t>(whole));
        return data;
    };
    struct Page {
        std::uint64_t at = 0, size = 0;
    };
    std::map<std::int64_t, Page> pages;
    {
        const Bytes map = system(0x480 + field(7), field(10), field(11), field(3));
        std::uint64_t at = 0x480;
        for (std::size_t i = 0; i + 16 <= map.size(); i += 16) {
            const std::uint64_t bytes = little(map.data(), map.size(), i, 8);
            pages.insert({static_cast<std::int64_t>(little(map.data(), map.size(), i + 8, 8)), {at, bytes}});
            if (bytes > size) broken();
            at += bytes;
        }
    }
    const auto mapPage = pages.find(static_cast<std::int64_t>(field(24)));
    if (mapPage == pages.end()) broken();
    const Bytes map = system(mapPage->second.at, field(22), field(25), field(27));
    const auto word = [&](std::uint64_t at) { return little(map.data(), map.size(), at, 8); };
    Parts parts;
    for (std::uint64_t at = 0; at + 64 <= map.size();) {
        const std::uint64_t whole = word(at), letters = word(at + 32), encoding = word(at + 48), count = word(at + 56);
        at += 64;
        std::string name;
        if (letters > 256) broken();
        for (std::uint64_t i = 0; i + 1 < letters; i += 2) {
            const char letter = static_cast<char>(little(map.data(), map.size(), at + i, 2));
            if (letter) name += letter;
        }
        at += (letters + 1) & ~std::uint64_t{1};
        Bytes* into = name == "AcDb:Header" ? &parts.header : name == "AcDb:Classes" ? &parts.classes : name == "AcDb:Handles" ? &parts.handles
                      : name == "AcDb:AcDbObjects" ? &parts.objects : nullptr;
        if (into) {
            if (whole > kMostBytes) broken();
            into->assign(static_cast<std::size_t>(whole), 0);
        }
        if (count > map.size()) broken();
        for (std::uint64_t i = 0; i < count; ++i, at += 56) {
            const std::uint64_t start = word(at), bytes = word(at + 24), packedBytes = word(at + 32);
            const auto page = pages.find(static_cast<std::int64_t>(word(at + 16)));
            if (!into) continue;
            if (page == pages.end() || page->second.at > size || page->second.size > size - page->second.at || start > into->size() || bytes > into->size() - start || packedBytes > size) broken();
            const std::size_t blocks = (((static_cast<std::size_t>(packedBytes) + 7) & ~std::size_t{7}) + 250) / 251;
            const bool coded = packedBytes != bytes || (encoding != 1 && page->second.size == ((blocks * 255 + 31) & ~std::size_t{31}));
            Bytes got;
            if (coded) {
                got = unwoven(file + page->second.at, static_cast<std::size_t>(page->second.size), blocks, 251);
                if (packedBytes < bytes) got = unpack2007(got, static_cast<std::size_t>(packedBytes), static_cast<std::size_t>(bytes));
            } else {
                if (bytes > page->second.size) broken();
                got.assign(file + page->second.at, file + page->second.at + bytes);
            }
            std::copy_n(got.begin(), std::min<std::size_t>(got.size(), static_cast<std::size_t>(bytes)), into->begin() + static_cast<std::ptrdiff_t>(start));
        }
    }
    return parts;
}

// ---- R13 to 2000: everything at its place in the file -----------------------------

Parts parts2000(const std::uint8_t* file, std::size_t size) {
    Parts parts;
    const std::uint64_t count = little(file, size, 0x15, 4);
    if (count > 100) broken();
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::uint64_t at = 0x19 + i * 9, kind = little(file, size, at, 1), start = little(file, size, at + 1, 4), bytes = little(file, size, at + 5, 4);
        if (kind > 2) continue;
        if (start > size || bytes > size - start) broken();
        (kind == 0 ? parts.header : kind == 1 ? parts.classes : parts.handles).assign(file + start, file + start + bytes);
    }
    parts.objects.assign(file, file + size);
    return parts;
}

// ---- the drawing ------------------------------------------------------------------

// INSUNITS stands far inside the variables: what is before it is read over. Letters: d a number, s l short and long whole
// ones, b a bit, r a plain number, c a colour, H a handle kept with the numbers; h and t - handles and texts - have
// streams of their own since 2007.
double unitOfHeader(const Bytes& header, int version) {
    if (version < R2000 || header.size() < 40) return 0;
    for (const std::size_t start : {std::size_t{20}, std::size_t{24}, std::size_t{28}}) {
        try {
            Bits in(header.data(), header.size(), version, start * 8);
            if (version >= R2013) in.bll();
            if (std::abs(in.bd() - 412148564080.0) > 1) continue;   // every drawing begins with this number
            in.seek(start * 8);
            const auto over = [&](const char* fields) {
                for (const char* f = fields; *f; ++f) {
                    switch (*f) {
                    case 'd': in.bd(); break;
                    case 's': in.bs(); break;
                    case 'l': in.bl(); break;
                    case 'b': in.b(); break;
                    case 'q': in.bll(); break;
                    case 'r': in.rd(); break;
                    case 'H': in.h(); break;
                    case 'h': if (version < R2007) in.h(); break;
                    case 't': if (version < R2007) in.text(); break;
                    case 'c':
                        in.bs();
                        if (version >= R2004) {
                            in.bl();
                            const int flag = in.rc();
                            if (version < R2007) {
                                if (flag & 1) in.text();
                                if (flag & 2) in.text();
                            }
                        }
                        break;
                    default: break;
                    }
                }
            };
            const bool from2004 = version >= R2004, from2007 = version >= R2007;
            if (version >= R2013) over("q");
            over("ddddttttll");
            if (!from2004) over("h");
            over("bbbbbbbbb");                                       // DIMASO to LIMCHECK
            if (from2004) over("b");
            over("bbbbbbbbbbbssssssss");                             // USRTIMER to PELLIPSE, PROXYGRAPHICS to PDMODE
            if (from2004) over("lll");
            over("sssssssssssssssssssdddddddddddddddddddddtllll");   // USERI1 to TEXTQLTY, LTSCALE to CELTSCALE, MENU, the times
            if (from2004) over("lll");
            over("llllcHhhhhhd");                                    // the times, CECOLOR, HANDSEED, CLAYER to CMLSTYLE, PSVPSCALE
            over("dddddddddrrrrddddddddddhhshdddddddddddddddddd");   // the paper: its extents and its coordinate system
            over("dddddddddrrrrddddddddddhhshdddddddddddddddddd");   // the model
            over("ttddddddddd");                                     // DIMPOST to DIMTM
            if (from2007) over("ddsc");
            over("bbbbbbsss");
            if (from2007) over("s");
            over("dddddddddbsbbbbcccsssssssssssbbssssbs");           // DIMTXT to DIMATFIT
            if (from2007) over("b");
            if (version >= R2010) over("bdd");
            over("hhhhhsshhhhhhhhh");                                // DIMTXSTY to the tables
            if (!from2004) over("h");
            over("hhhsstthhh");
            if (from2004) over("hh");
            over("l");
            const int unit = in.bs();
            if (unit >= 0 && unit <= 24) return cad::unitOf(unit);
        } catch (const std::runtime_error&) {
            // Not this place: the next one, else the unit is not known.
        }
    }
    return 0;
}

struct Object {
    int type = 0;
    std::uint64_t handle = 0, owner = 0, layer = 0;
    bool entity = false, model = false, paper = false, hidden = false;
    std::string name;                  // of a layer or a block
    CadPoint base;                     // of a block
    bool off = false;                  // a layer that is not shown
    cad::Entity what;                  // of an entity
    std::uint64_t block = 0;           // that an insert puts there
    std::vector<CadPoint> corners;     // of a vertex: one
    double bulge = 0;
    int flags = 0;
    bool below = false;
};

enum Type { Insert = 7, Minsert = 8, Vertex2d = 10, Vertex3d = 11, Polyline2d = 15, Polyline3d = 16, Arc = 17, Circle = 18, Line = 19,
            Ellipse = 35, Spline = 36, BlockHeader = 49, Layer = 51, LwPolyline = 77 };

// The kinds that are drawn and left out here, by their numbers.
const char* otherKind(int type) {
    switch (type) {
    case 1: return "TEXT";
    case 20: case 21: case 22: case 23: case 24: case 25: case 26: return "DIMENSION";
    case 27: return "POINT";
    case 28: return "3DFACE";
    case 29: case 30: return "MESH";
    case 31: return "SOLID";
    case 32: return "TRACE";
    case 37: return "REGION";
    case 38: return "3DSOLID";
    case 39: return "BODY";
    case 40: return "RAY";
    case 41: return "XLINE";
    case 44: return "MTEXT";
    case 45: return "LEADER";
    case 46: return "TOLERANCE";
    case 47: return "MLINE";
    case 78: return "HATCH";
    default: return nullptr;
    }
}

class Reader {
public:
    Reader(const Parts& parts, int version) : m_parts(parts), m_version(version) {}

    CadDrawing read() {
        if (m_version <= R2000) readClasses();
        CadDrawing drawing;
        std::map<std::uint64_t, Object> objects;
        const Bytes& map = m_parts.handles;
        for (std::size_t at = 0; at + 2 <= map.size();) {
            const std::size_t bytes = static_cast<std::size_t>(map[at]) << 8 | map[at + 1];
            if (bytes <= 2 || bytes > map.size() - at) break;
            Bits in(map.data() + at + 2, bytes - 2, m_version);
            std::uint64_t handle = 0;
            std::int64_t offset = 0;
            while (in.at() + 16 <= (bytes - 2) * 8) {
                handle += in.umc();
                offset += in.mc();
                if (objects.size() > 5'000'000) broken();
                try {
                    Object object;
                    if (offset < 0 || !objectAt(static_cast<std::uint64_t>(offset), object, drawing)) continue;
                    if (object.handle != 0 && object.handle != handle) continue;   // not the object the map means
                    object.handle = handle;
                    objects[handle] = std::move(object);
                } catch (const std::runtime_error&) {
                    ++drawing.skipped["UNREADABLE"];   // one object that is damaged does not lose the others
                }
            }
            at += bytes + 2;
        }
        if (objects.empty()) broken();

        const auto layerOf = [&](const Object& object) {
            const auto layer = objects.find(object.layer);
            return layer != objects.end() && layer->second.type == Layer ? layer->second.name : std::string("0");
        };
        // The corners of the old polylines are objects of their own that belong to it.
        std::map<std::uint64_t, std::pair<std::vector<CadPoint>, std::vector<double>>> corners;
        for (const auto& [handle, object] : objects) {
            if ((object.type != Vertex2d && object.type != Vertex3d) || (object.flags & 16)) continue;
            auto& [points, bulges] = corners[object.owner];
            points.push_back(object.corners.front());
            bulges.push_back(object.bulge);
        }
        std::vector<cad::Entity> model;
        std::map<std::string, cad::Block> blocks;
        for (const auto& [handle, object] : objects) {
            if (object.type == BlockHeader) blocks[std::to_string(handle)].base = object.base;
            if (object.type == Layer && object.off) drawing.hidden.insert(object.name);
        }
        for (auto& [handle, object] : objects) {
            if (!object.entity || object.paper || object.hidden) continue;
            cad::Entity entity = object.what;
            if (object.type == Polyline2d || object.type == Polyline3d) {
                const auto own = corners.find(handle);
                if (own == corners.end() || own->second.first.size() < 2) continue;
                entity.closed = object.flags & 1;
                entity.way = cad::polyline(own->second.first, own->second.second, entity.closed);
                if (object.below) entity.way = cad::mirrored(entity.way);
            } else if (object.type == Insert || object.type == Minsert) {
                entity.insert.block = std::to_string(object.block);
            }
            if (!entity.way && entity.insert.block.empty()) continue;
            entity.layer = layerOf(object);
            const auto owner = objects.find(object.owner);
            if (object.model || (owner != objects.end() && isModel(owner->second.name))) model.push_back(std::move(entity));
            else if (owner != objects.end() && owner->second.type == BlockHeader) blocks[std::to_string(object.owner)].entities.push_back(std::move(entity));
        }
        cad::place(drawing, model, blocks);
        drawing.unit = unitOfHeader(m_parts.header, m_version);
        return drawing;
    }

private:
    static bool isModel(const std::string& name) {
        static const std::string kModel = "*model_space";
        return name.size() == kModel.size() && std::equal(name.begin(), name.end(), kModel.begin(), [](char a, char b) { return (a >= 'A' && a <= 'Z' ? a + 32 : a) == b; });
    }

    // Kinds of objects that came after the format have numbers from 500 that the file explains: in R14 LWPOLYLINE.
    void readClasses() {
        const Bytes& data = m_parts.classes;
        if (data.size() < 24) return;
        try {
            const std::size_t end = (20 + static_cast<std::size_t>(std::min<std::uint64_t>(little(data.data(), data.size(), 16, 4), data.size() - 20))) * 8;
            Bits in(data.data(), data.size(), m_version, 20 * 8);
            while (in.at() + 16 < end) {
                const int number = in.bs();
                in.bs(), in.text(), in.text();
                const std::string name = in.text();
                in.b(), in.bs();
                if (name == "LWPOLYLINE") m_polylineClass = number;
            }
        } catch (const std::runtime_error&) {
            // Without the classes only that kind is not known.
        }
    }

    // False: an object that is no part of the drawing.
    bool objectAt(std::uint64_t offset, Object& object, CadDrawing& drawing) const {
        const Bytes& all = m_parts.objects;
        if (offset >= all.size()) return false;
        const std::size_t start = static_cast<std::size_t>(offset);
        Bits length(all.data() + start, all.size() - start, m_version);
        const std::uint32_t bytes = length.ms();
        std::uint64_t handleBits = 0;
        if (m_version >= R2010) handleBits = length.umc();
        const std::size_t head = length.at() / 8;
        if (bytes == 0 || bytes > all.size() - start - head || handleBits > std::uint64_t{bytes} * 8) broken();
        const std::uint8_t* data = all.data() + start + head;
        Bits in(data, bytes, m_version);
        int type = 0;
        if (m_version >= R2010) {
            const int code = in.bb();
            type = code == 0 ? in.rc() : code == 1 ? in.rc() + 0x1f0 : in.rs();
        } else {
            type = static_cast<std::uint16_t>(in.bs());
        }
        if (m_polylineClass != 0 && type == m_polylineClass) type = LwPolyline;
        object.type = type;
        const bool drawn = type == Insert || type == Minsert || type == Vertex2d || type == Vertex3d || type == Polyline2d || type == Polyline3d || type == Arc || type == Circle ||
                           type == Line || type == Ellipse || type == Spline || type == LwPolyline;
        const char* other = otherKind(type);
        if (!drawn && !other && type != BlockHeader && type != Layer) return false;

        std::uint64_t dataBits = std::uint64_t{bytes} * 8 - handleBits;
        if (m_version >= R2000 && m_version <= R2007) dataBits = in.rl();
        object.handle = in.h().value;
        while (const int extra = in.bs()) {   // data of other programs
            in.h();
            in.skipBytes(static_cast<std::uint16_t>(extra));
        }
        if (type == BlockHeader || type == Layer) {
            if (m_version <= R14) in.rl();
            in.bl();
            if (m_version >= R2004) in.b();
            if (m_version >= R2013) in.b();
            readNamed(object, in, data, bytes, dataBits);
            return true;
        }

        object.entity = true;
        if (in.b()) in.skipBytes(m_version >= R2010 ? in.bll() : in.rl());   // a picture of it
        if (m_version <= R14) dataBits = in.rl();
        const int mode = in.bb();
        object.paper = mode == 1, object.model = mode == 2;
        const std::uint32_t reactors = in.bl();
        bool byLayer = true, noDictionary = false, noLinks = true;
        if (m_version <= R14) byLayer = in.b();
        if (m_version >= R2004) noDictionary = in.b();
        if (m_version <= R2000) noLinks = in.b();
        if (m_version >= R2013) in.b();
        int colour = in.bs();
        int colourFlags = 0;
        if (m_version >= R2004) {
            colourFlags = (colour >> 8) & 0xff;
            if (!(colourFlags & 0x40) && (colourFlags & 0x80)) in.bl();
            if (colourFlags & 0x20) in.bl();
            if (m_version < R2007) {
                if ((colourFlags & 0x41) == 0x41) in.text();
                if ((colourFlags & 0x42) == 0x42) in.text();
            }
        }
        in.bd();
        int line = 0, plot = 0, material = 0, shadow = 0, styles = 0;
        if (m_version >= R2000) line = in.bb();
        if (m_version >= R2007) material = in.bb();
        if (m_version >= R2000) plot = in.bb();
        if (m_version >= R2007) shadow = in.rc();
        if (m_version >= R2010) styles = in.b() + in.b() + in.b();
        object.hidden = in.bs() & 1;
        if (m_version >= R2000) in.rc();
        if (other) {
            if (object.model) ++drawing.skipped[other];
            return false;
        }
        readShape(object, in);

        // The handles stand behind the numbers.
        if (dataBits > std::uint64_t{bytes} * 8) broken();
        Bits handles(data, bytes, m_version, static_cast<std::size_t>(dataBits));
        const std::uint64_t own = object.handle;
        if (mode == 0) object.owner = handles.h().from(own);
        if (reactors > bytes) broken();
        for (std::uint32_t i = 0; i < reactors; ++i) handles.h();
        if (!noDictionary) handles.h();
        if (m_version <= R14) {
            object.layer = handles.h().from(own);
            if (!byLayer) handles.h();
        }
        if (!noLinks) handles.h(), handles.h();
        if (colourFlags & 0x40) handles.h();
        if (m_version >= R2000) object.layer = handles.h().from(own);
        if (type == Insert || type == Minsert) {
            if (line == 3) handles.h();
            if (material == 3) handles.h();
            if (shadow == 3) handles.h();
            if (plot == 3) handles.h();
            for (int i = 0; i < styles; ++i) handles.h();
            object.block = handles.h().from(own);
        }
        return true;
    }

    void readNamed(Object& object, Bits& in, const std::uint8_t* data, std::size_t bytes, std::uint64_t dataBits) const {
        if (m_version >= R2007) {
            // The texts stand at the end of the numbers: a bit says that there are any, before it is their size.
            if (dataBits < 17 || dataBits > bytes * 8) broken();
            Bits end(data, bytes, m_version, static_cast<std::size_t>(dataBits) - 1);
            if (end.b()) {
                std::size_t at = static_cast<std::size_t>(dataBits) - 17;
                end.seek(at);
                std::uint64_t size = end.rs();
                if (size & 0x8000) {
                    if (at < 16) broken();
                    at -= 16;
                    end.seek(at);
                    size = (size & 0x7fff) | static_cast<std::uint64_t>(end.rs()) << 15;
                }
                if (size > at) broken();
                end.seek(at - static_cast<std::size_t>(size));
                object.name = end.text();
            }
        } else {
            object.name = in.text();
        }
        if (m_version < R2007) in.b(), in.bs(), in.b();
        else in.bs();
        if (object.type == Layer) {
            if (m_version <= R14) {
                const bool frozen = in.b();
                object.off = in.b() || frozen;
            } else {
                object.off = in.bs() & 3;
            }
            return;
        }
        in.b(), in.b();
        const bool outside = in.b(), overlaid = in.b();
        if (m_version >= R2000) in.b();
        if (m_version >= R2004 && !outside && !overlaid) in.bl();
        object.base = in.point3();
    }

    void readShape(Object& object, Bits& in) const {
        cad::Entity& what = object.what;
        const auto planar = [&](cad::Way way, bool below) { what.way = below ? cad::mirrored(std::move(way)) : std::move(way); };
        switch (object.type) {
        case Line: {
            CadPoint a, b;
            if (m_version >= R2000) {
                in.b();
                a.x = in.rd(), b.x = in.dd(a.x), a.y = in.rd(), b.y = in.dd(a.y);
            } else {
                a = in.point3(), b = in.point3();
            }
            what.way = cad::line(a, b);
            break;
        }
        case Circle:
        case Arc: {
            const CadPoint centre = in.point3();
            const double radius = in.bd();
            in.thickness();
            const bool below = in.below();
            double from = 0, sweep = 2 * kPi;
            if (object.type == Arc) {
                from = in.bd();
                sweep = std::fmod(in.bd() - from, 2 * kPi);
                if (sweep <= 0) sweep += 2 * kPi;
            }
            if (!(radius > 0)) broken();
            what.closed = object.type == Circle;
            planar(cad::arc(centre, radius, from, sweep), below);
            break;
        }
        case Ellipse: {
            const CadPoint centre = in.point3(), major = in.point3();
            in.bd(), in.bd();
            const bool below = in.bd() < 0;
            const double ratio = in.bd(), from = in.bd(), to = in.bd();
            what.closed = std::abs(to - from - 2 * kPi) < 1e-6;
            what.way = cad::ellipse(centre, major, ratio, std::fmod(from, 2 * kPi), std::fmod(from, 2 * kPi) + std::clamp(to - from, -2 * kPi, 2 * kPi), below);
            break;
        }
        case Spline: {
            std::uint32_t kind = in.bl();
            if (m_version >= R2013) {
                const std::uint32_t flags = in.bl(), knots = in.bl();
                if (flags & 1) kind = 2;
                if (knots == 15) kind = 1;
            }
            const std::uint32_t degree = in.bl();
            std::vector<double> knots, weights;
            std::vector<CadPoint> control, through;
            CadPoint start, end;
            if (kind & 1) {
                in.b();
                what.closed = in.b();
                in.b(), in.bd(), in.bd();
                const std::uint32_t knotCount = in.bl(), controlCount = in.bl();
                const bool weighted = in.b();
                if (knotCount > 100'000 || controlCount > 100'000) broken();
                for (std::uint32_t i = 0; i < knotCount; ++i) knots.push_back(in.bd());
                for (std::uint32_t i = 0; i < controlCount; ++i) {
                    control.push_back(in.point3());
                    if (weighted) weights.push_back(in.bd());
                }
            } else {
                in.bd();
                start = in.point3(), end = in.point3();
                const std::uint32_t count = in.bl();
                if (count > 100'000) broken();
                for (std::uint32_t i = 0; i < count; ++i) through.push_back(in.point3());
            }
            what.way = cad::spline(static_cast<int>(degree), std::move(knots), std::move(control), std::move(weights), std::move(through), start, end);
            break;
        }
        case LwPolyline: {
            const int flags = in.bs();
            if (flags & 4) in.bd();
            if (flags & 8) in.bd();
            if (flags & 2) in.bd();
            bool below = false;
            if (flags & 1) in.bd(), in.bd(), below = in.bd() < 0;
            const std::uint32_t count = in.bl();
            const std::uint32_t bulgeCount = flags & 16 ? in.bl() : 0;
            if (m_version >= R2010 && (flags & 1024)) in.bl();
            if (flags & 32) in.bl();
            if (count > 1'000'000 || bulgeCount > count) broken();
            std::vector<CadPoint> corners;
            std::vector<double> bulges;
            for (std::uint32_t i = 0; i < count; ++i) {
                CadPoint p;
                if (i == 0 || m_version < R2000) p = in.point2();
                else p.x = in.dd(corners.back().x), p.y = in.dd(corners.back().y);
                corners.push_back(p);
            }
            for (std::uint32_t i = 0; i < bulgeCount; ++i) bulges.push_back(in.bd());
            what.closed = flags & 512;
            if (corners.size() >= 2) planar(cad::polyline(std::move(corners), std::move(bulges), what.closed), below);
            break;
        }
        case Polyline2d:
            object.flags = in.bs();
            in.bs(), in.bd(), in.bd(), in.thickness(), in.bd();
            object.below = in.below();
            break;
        case Polyline3d:
            in.rc();
            object.flags = in.rc() & 1;
            break;
        case Vertex2d:
            object.flags = in.rc();
            object.corners.push_back(in.point3());
            if (in.bd() >= 0) in.bd();
            object.bulge = in.bd();
            break;
        case Vertex3d:
            object.flags = in.rc();
            object.corners.push_back(in.point3());
            break;
        case Insert:
        case Minsert: {
            cad::Insert& put = what.insert;
            put.at = in.point3();
            if (m_version <= R14) {
                put.sx = in.bd(), put.sy = in.bd();
                in.bd();
            } else {
                const int scale = in.bb();
                if (scale == 1) put.sy = in.dd(1), in.dd(1);
                else if (scale == 2) put.sx = put.sy = in.rd();
                else if (scale == 0) put.sx = in.rd(), put.sy = in.dd(put.sx), in.dd(put.sx);
            }
            put.turn = in.bd();
            in.bd(), in.bd();
            put.mirrored = in.bd() < 0;
            const bool attributes = in.b();
            if (object.type == Minsert) {
                if (m_version >= R2004 && attributes) in.bl();
                put.columns = in.bs(), put.rows = in.bs();
                put.columnGap = in.bd(), put.rowGap = in.bd();
            }
            break;
        }
        default: break;
        }
    }

    const Parts& m_parts;
    int m_version;
    int m_polylineClass = 0;
};

}  // namespace

CadDrawing readDwg(const std::string& bytes) {
    if (bytes.size() < 0x100 || bytes.compare(0, 2, "AC") != 0) throw std::runtime_error("not a DWG drawing");
    const int version = std::atoi(bytes.substr(2, 4).c_str());
    const auto* file = reinterpret_cast<const std::uint8_t*>(bytes.data());
    if (version < R13) throw std::runtime_error("the DWG file is older than AutoCAD R13; save it from the CAD program as DXF");
    if (version != R13 && version != R14 && version != R2000 && version != R2004 && version != R2007 && version != R2010 && version != R2013 && version != R2018) {
        throw std::runtime_error("the DWG file is of a version that is not known; save it from the CAD program as DWG 2018 or as DXF");
    }
    const Parts parts = version <= R2000 ? parts2000(file, bytes.size()) : version == R2007 ? parts2007(file, bytes.size()) : parts2004(file, bytes.size());
    return Reader(parts, version).read();
}

}  // namespace ctrlboard::io
