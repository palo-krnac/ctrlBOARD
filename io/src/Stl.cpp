#include "ctrlboard/io/Stl.h"

#include "ctrlboard/core/Checked.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <stdexcept>

namespace ctrlboard::io {
namespace {

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::uint32_t u32(const std::string& bytes, std::size_t at) {
    std::uint32_t value = 0;
    for (int i = 3; i >= 0; --i) {
        value = (value << 8) | static_cast<unsigned char>(bytes[at + i]);
    }
    return value;
}

float f32(const std::string& bytes, std::size_t at) {
    const std::uint32_t bits = u32(bytes, at);
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

}  // namespace

std::vector<float> readStl(const std::string& bytes, double scale) {
    std::vector<float> mesh;
    // A binary file says how many triangles it has; when the size agrees, it is binary.
    if (bytes.size() >= 84) {
        const std::size_t count = u32(bytes, 80);
        if (bytes.size() == 84 + count * 50) {
            mesh.reserve(count * 9);
            for (std::size_t i = 0; i < count; ++i) {
                const std::size_t at = 84 + i * 50 + 12;  // after the normal
                for (int k = 0; k < 9; ++k) {
                    mesh.push_back(static_cast<float>(f32(bytes, at + 4 * k) * scale));
                }
            }
            if (mesh.empty()) {
                throw std::runtime_error("The STL file has no triangles");
            }
            core::checkCorners(mesh);
            return mesh;
        }
    }
    std::istringstream in(bytes);
    std::string word;
    while (in >> word) {
        if (word == "vertex") {
            for (int k = 0; k < 3; ++k) {
                std::string number;
                if (!(in >> number)) {
                    throw std::runtime_error("The STL file ends in the middle of a triangle");
                }
                mesh.push_back(static_cast<float>(core::checkedWholeNumber(number) * scale));
            }
        }
    }
    if (mesh.empty() || mesh.size() % 9 != 0) {
        throw std::runtime_error("This is not an STL file");
    }
    core::checkCorners(mesh);
    return mesh;
}

std::string toBase64(const std::string& bytes) {
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::uint32_t a = static_cast<unsigned char>(bytes[i]);
        const std::uint32_t b = i + 1 < bytes.size() ? static_cast<unsigned char>(bytes[i + 1]) : 0;
        const std::uint32_t c = i + 2 < bytes.size() ? static_cast<unsigned char>(bytes[i + 2]) : 0;
        const std::uint32_t n = (a << 16) | (b << 8) | c;
        out += kAlphabet[(n >> 18) & 63];
        out += kAlphabet[(n >> 12) & 63];
        out += i + 1 < bytes.size() ? kAlphabet[(n >> 6) & 63] : '=';
        out += i + 2 < bytes.size() ? kAlphabet[n & 63] : '=';
    }
    return out;
}

std::string fromBase64(const std::string& text) {
    std::string out;
    std::uint32_t buffer = 0;
    int bits = 0;
    for (char c : text) {
        const char* found = c == '=' || c == 0 ? nullptr : std::strchr(kAlphabet, c);
        if (!found) {
            continue;
        }
        buffer = (buffer << 6) | static_cast<std::uint32_t>(found - kAlphabet);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>((buffer >> bits) & 0xff);
        }
    }
    return out;
}

}  // namespace ctrlboard::io
