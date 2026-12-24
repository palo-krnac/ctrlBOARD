#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ctrlboard/core/Schematic.h"

namespace ctrlboard::core {

namespace {

std::uint32_t big32(const std::string& d, std::size_t at) {
    return (static_cast<std::uint32_t>(static_cast<unsigned char>(d[at])) << 24) | (static_cast<std::uint32_t>(static_cast<unsigned char>(d[at + 1])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(d[at + 2])) << 8) | static_cast<std::uint32_t>(static_cast<unsigned char>(d[at + 3]));
}
unsigned big16(const std::string& d, std::size_t at) {
    return (static_cast<unsigned>(static_cast<unsigned char>(d[at])) << 8) | static_cast<unsigned>(static_cast<unsigned char>(d[at + 1]));
}

}  // namespace

std::string imageFormat(const std::string& data) {
    if (data.size() > 24 && data.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0) return "png";
    if (data.size() > 4 && static_cast<unsigned char>(data[0]) == 0xFF && static_cast<unsigned char>(data[1]) == 0xD8) return "jpeg";
    return "";
}

bool imagePixels(const std::string& data, int& width, int& height, double& dpi) {
    dpi = 0;
    const std::string format = imageFormat(data);
    if (format == "png") {
        // The first chunk is IHDR: width and height. A pHYs chunk gives pixels per metre.
        width = static_cast<int>(big32(data, 16));
        height = static_cast<int>(big32(data, 20));
        for (std::size_t at = 8; at + 12 <= data.size();) {
            const std::uint32_t length = big32(data, at);
            const std::string type = data.substr(at + 4, 4);
            if (type == "pHYs" && length >= 9 && at + 17 <= data.size() && data[at + 16] == 1) {
                dpi = big32(data, at + 8) * 0.0254;
            }
            if (type == "IDAT" || type == "IEND") break;
            at += 12 + static_cast<std::size_t>(length);
        }
        return width > 0 && height > 0;
    }
    if (format == "jpeg") {
        // Markers one after the other; a start of frame (C0..CF but C4, C8, CC) holds the size, JFIF the density.
        for (std::size_t at = 2; at + 9 < data.size();) {
            if (static_cast<unsigned char>(data[at]) != 0xFF) return false;
            const unsigned marker = static_cast<unsigned char>(data[at + 1]);
            const unsigned length = big16(data, at + 2);
            if (marker == 0xE0 && data.compare(at + 4, 5, std::string("JFIF\0", 5)) == 0 && at + 16 < data.size()) {
                const unsigned units = static_cast<unsigned char>(data[at + 11]);
                const unsigned x = big16(data, at + 12);
                if (units == 1) dpi = x;
                if (units == 2) dpi = x * 2.54;
            }
            if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
                height = static_cast<int>(big16(data, at + 5));
                width = static_cast<int>(big16(data, at + 7));
                return width > 0 && height > 0;
            }
            at += 2 + length;
        }
    }
    return false;
}

SchImage makeImage(const std::string& data, Point at, double scale, double given) {
    SchImage image;
    image.at = at;
    int width = 0, height = 0;
    double dpi = 0;
    if (!imagePixels(data, width, height, dpi)) return image;
    if (given > 1) dpi = given;
    if (dpi <= 1) dpi = 300;
    image.data = data;
    image.width = static_cast<Coord>(std::llround(width / dpi * 25.4e6 * scale));
    image.height = static_cast<Coord>(std::llround(height / dpi * 25.4e6 * scale));
    return image;
}

Coord SchTable::width() const {
    Coord sum = 0;
    for (Coord c : columns) sum += c;
    return sum;
}

Coord SchTable::height() const {
    Coord sum = 0;
    for (Coord r : rows) sum += r;
    return sum;
}

std::pair<Point, Point> SchTable::room() const {
    const Coord w = width(), h = height();
    const Point middle{at.x + w / 2, at.y - h / 2};
    const bool sideways = rotation % 180 != 0;
    const Coord rw = sideways ? h : w, rh = sideways ? w : h;
    return {{middle.x - rw / 2, middle.y - rh / 2}, {middle.x + rw / 2, middle.y + rh / 2}};
}

void SchTable::resize(int r, int c) {
    r = std::max(1, r);
    c = std::max(1, c);
    columns.resize(static_cast<std::size_t>(c), 20'000'000);
    rows.resize(static_cast<std::size_t>(r), 5'080'000);
    cells.resize(static_cast<std::size_t>(r));
    for (auto& row : cells) row.resize(static_cast<std::size_t>(c));
    if (align.size() > static_cast<std::size_t>(r)) align.resize(static_cast<std::size_t>(r));
    for (std::string& row : align) {
        if (row.size() > static_cast<std::size_t>(c)) row.resize(static_cast<std::size_t>(c));
    }
    // Joins that no longer fit are cut to the table, and dropped when one cell is left.
    for (Merge& m : merged) {
        m.rows = std::min(m.rows, r - m.row);
        m.columns = std::min(m.columns, c - m.column);
    }
    merged.erase(std::remove_if(merged.begin(), merged.end(), [](const Merge& m) { return m.rows < 1 || m.columns < 1 || m.rows * m.columns < 2; }), merged.end());
}

char SchTable::alignOf(int row, int column) const {
    if (row < 0 || column < 0 || row >= static_cast<int>(align.size()) || column >= static_cast<int>(align[static_cast<std::size_t>(row)].size())) return 'l';
    const char a = align[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)];
    return a == 'c' || a == 'r' ? a : 'l';
}

const SchTable::Merge* SchTable::mergeAt(int row, int column) const {
    for (const Merge& m : merged) {
        if (row >= m.row && row < m.row + m.rows && column >= m.column && column < m.column + m.columns) return &m;
    }
    return nullptr;
}

bool SchTable::hidden(int row, int column) const {
    const Merge* m = mergeAt(row, column);
    return m && (m->row != row || m->column != column);
}

bool SchTable::merge(int row, int column, int r, int c) {
    if (row < 0 || column < 0 || r < 1 || c < 1 || row + r > static_cast<int>(rows.size()) || column + c > static_cast<int>(columns.size())) return false;
    merged.erase(std::remove_if(merged.begin(), merged.end(), [&](const Merge& m) {
                     return m.row < row + r && row < m.row + m.rows && m.column < column + c && column < m.column + m.columns;
                 }),
                 merged.end());
    if (r * c > 1) merged.push_back({row, column, r, c});
    return true;
}

std::string toBase64(const std::string& bytes) {
    static const char* letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    text.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::uint32_t a = static_cast<unsigned char>(bytes[i]);
        const std::uint32_t b = i + 1 < bytes.size() ? static_cast<unsigned char>(bytes[i + 1]) : 0;
        const std::uint32_t c = i + 2 < bytes.size() ? static_cast<unsigned char>(bytes[i + 2]) : 0;
        const std::uint32_t n = (a << 16) | (b << 8) | c;
        text += letters[(n >> 18) & 63];
        text += letters[(n >> 12) & 63];
        text += i + 1 < bytes.size() ? letters[(n >> 6) & 63] : '=';
        text += i + 2 < bytes.size() ? letters[n & 63] : '=';
    }
    return text;
}

std::string fromBase64(const std::string& text) {
    std::string bytes;
    std::uint32_t buffer = 0;
    int bits = 0;
    for (char ch : text) {
        int value;
        if (ch >= 'A' && ch <= 'Z') value = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') value = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') value = ch - '0' + 52;
        else if (ch == '+') value = 62;
        else if (ch == '/') value = 63;
        else if (ch == '=' || ch == '\n' || ch == '\r' || ch == ' ' || ch == '\t') continue;
        else return {};
        buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            bytes += static_cast<char>((buffer >> bits) & 0xFF);
        }
    }
    return bytes;
}

}  // namespace ctrlboard::core
