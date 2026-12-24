#include "ctrlboard/core/OutlineFont.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <tuple>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wuseless-cast"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace ctrlboard::core {
namespace fonts {
extern const unsigned char kDejaVuSans[];
extern const std::size_t kDejaVuSansSize;
extern const unsigned char kDejaVuSansBold[];
extern const std::size_t kDejaVuSansBoldSize;
}  // namespace fonts

namespace {

namespace fs = std::filesystem;

struct Face {
    std::vector<unsigned char> bytes;
    stbtt_fontinfo info{};
    double em = 1;       // font units to ems
    double capEm = 0.7;  // the height of a capital in ems
};

// "Liberation Sans", "LiberationSans-Regular.ttf" and "liberation_sans" all become "liberationsans".
std::string squeezed(const std::string& name) {
    std::string out;
    for (char c : name) {
        if (std::isalnum(static_cast<unsigned char>(c))) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool bundled(const std::string& name, bool& bold) {
    const std::string key = squeezed(name);
    bold = key == "sansbold" || key == "dejavusansbold";
    return bold || key == "sans" || key == "dejavusans";
}

// The font files of the system, by their squeezed stem; looked for once.
const std::map<std::string, fs::path>& systemFonts() {
    static const std::map<std::string, fs::path> found = [] {
        std::map<std::string, fs::path> files;
        std::vector<fs::path> folders;
        const auto env = [](const char* name) {
            const char* value = std::getenv(name);
            return value ? std::string(value) : std::string();
        };
#ifdef _WIN32
        if (!env("WINDIR").empty()) folders.push_back(fs::path(env("WINDIR")) / "Fonts");
        if (!env("LOCALAPPDATA").empty()) folders.push_back(fs::path(env("LOCALAPPDATA")) / "Microsoft" / "Windows" / "Fonts");
#else
        folders = {"/usr/share/fonts", "/usr/local/share/fonts", "/System/Library/Fonts", "/Library/Fonts"};
        if (!env("HOME").empty()) {
            folders.push_back(fs::path(env("HOME")) / ".fonts");
            folders.push_back(fs::path(env("HOME")) / ".local" / "share" / "fonts");
            folders.push_back(fs::path(env("HOME")) / "Library" / "Fonts");
        }
#endif
        for (const fs::path& folder : folders) {
            std::error_code error;
            if (!fs::is_directory(folder, error)) continue;
            for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end; it != end; it.increment(error)) {
                if (error) break;
                const std::string extension = squeezed(it->path().extension().string());
                if (extension != "ttf" && extension != "otf" && extension != "ttc") continue;   // of a collection the first font
                std::string stem = squeezed(it->path().stem().string());
                files.emplace(stem, it->path());
                // "Arial" names arial.ttf; "Liberation Sans" names LiberationSans-Regular.ttf.
                if (stem.size() > 7 && stem.compare(stem.size() - 7, 7, "regular") == 0) files.emplace(stem.substr(0, stem.size() - 7), it->path());
            }
        }
        return files;
    }();
    return found;
}

std::unique_ptr<Face> load(std::vector<unsigned char> bytes) {
    auto face = std::make_unique<Face>();
    face->bytes = std::move(bytes);
    const int offset = stbtt_GetFontOffsetForIndex(face->bytes.data(), 0);
    if (offset < 0 || !stbtt_InitFont(&face->info, face->bytes.data(), offset)) return nullptr;
    face->em = stbtt_ScaleForMappingEmToPixels(&face->info, 1.0f);
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (stbtt_GetCodepointBox(&face->info, 'H', &x0, &y0, &x1, &y1) && y1 > 0) face->capEm = y1 * face->em;
    return face;
}

std::mutex cacheLock;
std::map<std::string, std::unique_ptr<Face>> cache;

// The face of a name; null when there is none.
const Face* faceNamed(const std::string& name) {
    const std::lock_guard<std::mutex> lock(cacheLock);
    const std::string key = squeezed(name);
    if (const auto it = cache.find(key); it != cache.end()) return it->second.get();
    std::unique_ptr<Face> face;
    bool bold = false;
    if (bundled(name, bold)) {
        const unsigned char* data = bold ? fonts::kDejaVuSansBold : fonts::kDejaVuSans;
        const std::size_t size = bold ? fonts::kDejaVuSansBoldSize : fonts::kDejaVuSansSize;
        face = load(std::vector<unsigned char>(data, data + size));
    } else {
        fs::path file;
        std::error_code error;
        if (!name.empty() && fs::is_regular_file(fs::path(name), error)) {
            file = name;
        } else {
            const auto& known = systemFonts();
            if (const auto it = known.find(key); it != known.end()) file = it->second;
        }
        if (!file.empty()) {
            std::ifstream in(file, std::ios::binary);
            std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (!bytes.empty()) face = load(std::move(bytes));
        }
    }
    const Face* found = face.get();
    cache[key] = std::move(face);
    return found;
}

const Face& faceOrSans(const std::string& name) {
    if (const Face* face = faceNamed(name)) return *face;
    return *faceNamed("Sans");
}

// The next code point of UTF-8 text; a broken byte stands for itself.
std::uint32_t nextCodepoint(const std::string& text, std::size_t& at) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned char first = byte(at);
    int extra = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    std::uint32_t code = extra == 3 ? first & 0x07u : extra == 2 ? first & 0x0Fu : extra == 1 ? first & 0x1Fu : first;
    if (at + static_cast<std::size_t>(extra) >= text.size() + (extra ? 0 : 1)) extra = 0, code = first;
    for (int k = 1; k <= extra; ++k) {
        if ((byte(at + static_cast<std::size_t>(k)) & 0xC0) != 0x80) {
            extra = 0, code = first;
            break;
        }
        code = (code << 6) | (byte(at + static_cast<std::size_t>(k)) & 0x3Fu);
    }
    at += 1 + static_cast<std::size_t>(extra);
    return code;
}

using Contour = std::vector<std::pair<double, double>>;

// The outlines of one line of text in ems: x from its start, y up from the base line.
std::vector<Contour> lineOutlines(const Face& face, const std::string& text) {
    std::vector<Contour> contours;
    double x = 0;
    int previous = 0;
    for (std::size_t at = 0; at < text.size();) {
        const std::uint32_t code = nextCodepoint(text, at);
        const int glyph = stbtt_FindGlyphIndex(&face.info, static_cast<int>(code));
        if (previous) x += stbtt_GetGlyphKernAdvance(&face.info, previous, glyph) * face.em;
        stbtt_vertex* vertices = nullptr;
        const int count = stbtt_GetGlyphShape(&face.info, glyph, &vertices);
        double px = 0, py = 0;
        const auto put = [&](double fx, double fy) { contours.back().emplace_back(x + fx * face.em, fy * face.em); };
        for (int i = 0; i < count; ++i) {
            const stbtt_vertex& v = vertices[i];
            switch (v.type) {
                case STBTT_vmove:
                    contours.emplace_back();
                    put(v.x, v.y);
                    break;
                case STBTT_vline:
                    if (contours.empty()) contours.emplace_back();
                    put(v.x, v.y);
                    break;
                case STBTT_vcurve:
                    if (contours.empty()) contours.emplace_back();
                    for (int k = 1; k <= 8; ++k) {
                        const double t = k / 8.0, u = 1 - t;
                        put(u * u * px + 2 * u * t * v.cx + t * t * v.x, u * u * py + 2 * u * t * v.cy + t * t * v.y);
                    }
                    break;
                case STBTT_vcubic:
                    if (contours.empty()) contours.emplace_back();
                    for (int k = 1; k <= 10; ++k) {
                        const double t = k / 10.0, u = 1 - t;
                        put(u * u * u * px + 3 * u * u * t * v.cx + 3 * u * t * t * v.cx1 + t * t * t * v.x,
                            u * u * u * py + 3 * u * u * t * v.cy + 3 * u * t * t * v.cy1 + t * t * t * v.y);
                    }
                    break;
                default:
                    break;
            }
            px = v.x, py = v.y;
        }
        stbtt_FreeShape(&face.info, vertices);
        int advance = 0, bearing = 0;
        stbtt_GetGlyphHMetrics(&face.info, glyph, &advance, &bearing);
        x += advance * face.em;
        previous = glyph;
    }
    // Closed, without the last point repeating the first.
    for (Contour& contour : contours) {
        while (contour.size() > 1 && contour.front() == contour.back()) contour.pop_back();
    }
    std::erase_if(contours, [](const Contour& c) { return c.size() < 3; });
    return contours;
}

// How many times the outlines wind round a point (non-zero: inside a letter).
int winding(const std::vector<Contour>& contours, double x, double y) {
    int turns = 0;
    for (const Contour& c : contours) {
        for (std::size_t i = 0; i < c.size(); ++i) {
            const auto [x0, y0] = c[i];
            const auto [x1, y1] = c[(i + 1) % c.size()];
            if ((y0 <= y) != (y1 <= y)) {
                const double at = x0 + (y - y0) / (y1 - y0) * (x1 - x0);
                if (at > x) turns += y1 > y0 ? 1 : -1;
            }
        }
    }
    return turns;
}

// The strokes that fill the outlines with a pen `pen` wide (all in ems): rows across, and each outline moved
// half a pen into the letter.
std::vector<std::pair<std::pair<double, double>, std::pair<double, double>>> fill(const std::vector<Contour>& contours, double pen) {
    std::vector<std::pair<std::pair<double, double>, std::pair<double, double>>> strokes;
    if (contours.empty() || pen <= 0) return strokes;
    double low = 1e300, high = -1e300;
    for (const Contour& c : contours) {
        for (const auto& [x, y] : c) low = std::min(low, y), high = std::max(high, y);
    }
    const double half = pen / 2, step = pen * 0.8;
    // Rows: where a row is inside a letter, a stroke from half a pen after its entry to half a pen before its exit.
    for (double y = low + half; y <= high - half + 1e-12; y += step) {
        std::vector<std::pair<double, int>> crossings;
        for (const Contour& c : contours) {
            for (std::size_t i = 0; i < c.size(); ++i) {
                const auto [x0, y0] = c[i];
                const auto [x1, y1] = c[(i + 1) % c.size()];
                if ((y0 <= y) != (y1 <= y)) crossings.emplace_back(x0 + (y - y0) / (y1 - y0) * (x1 - x0), y1 > y0 ? 1 : -1);
            }
        }
        std::sort(crossings.begin(), crossings.end());
        int turns = 0;
        double enter = 0;
        for (const auto& [x, direction] : crossings) {
            const int before = turns;
            turns += direction;
            if (before == 0 && turns != 0) enter = x;
            if (before != 0 && turns == 0) {
                const double a = enter + half, b = x - half;
                if (b > a) strokes.push_back({{a, y}, {b, y}});
                else if (x - enter > pen * 0.3) strokes.push_back({{(enter + x) / 2, y}, {(enter + x) / 2, y}});
            }
        }
    }
    // Each outline half a pen inside: on the side of each edge where the letter is.
    for (const Contour& c : contours) {
        std::size_t longest = 0;
        double length = 0;
        for (std::size_t i = 0; i < c.size(); ++i) {
            const auto [x0, y0] = c[i];
            const auto [x1, y1] = c[(i + 1) % c.size()];
            if (std::hypot(x1 - x0, y1 - y0) > length) length = std::hypot(x1 - x0, y1 - y0), longest = i;
        }
        if (length <= 0) continue;
        const auto [ax, ay] = c[longest];
        const auto [bx, by] = c[(longest + 1) % c.size()];
        const double nx = (by - ay) / length, ny = -(bx - ax) / length;   // the right of the edge
        const double probe = std::min(half, length) * 0.5;
        const double side = winding(contours, (ax + bx) / 2 + nx * probe, (ay + by) / 2 + ny * probe) != 0 ? 1.0 : -1.0;
        Contour inset;
        for (std::size_t i = 0; i < c.size(); ++i) {
            const auto [px, py] = c[(i + c.size() - 1) % c.size()];
            const auto [x, y] = c[i];
            const auto [qx, qy] = c[(i + 1) % c.size()];
            const double l1 = std::hypot(x - px, y - py), l2 = std::hypot(qx - x, qy - y);
            if (l1 <= 0 || l2 <= 0) continue;
            const double n1x = (y - py) / l1 * side, n1y = -(x - px) / l1 * side;
            const double n2x = (qy - y) / l2 * side, n2y = -(qx - x) / l2 * side;
            double mx = n1x + n2x, my = n1y + n2y;
            const double m = std::hypot(mx, my);
            if (m < 1e-9) continue;
            mx /= m, my /= m;
            const double cosine = mx * n1x + my * n1y;
            const double reach = half / std::max(cosine, 0.5);   // at a sharp corner no farther than twice
            inset.emplace_back(x + mx * reach, y + my * reach);
        }
        for (std::size_t i = 0; i < inset.size() && inset.size() >= 2; ++i) strokes.push_back({inset[i], inset[(i + 1) % inset.size()]});
    }
    return strokes;
}

}  // namespace

bool outlineFontAvailable(const std::string& name) { return faceNamed(name) != nullptr; }

std::string outlineFontUsed(const std::string& name) {
    bool bold = false;
    if (bundled(name, bold)) return bold ? "Sans Bold" : "Sans";
    return faceNamed(name) ? name : std::string("Sans");
}

std::string outlineFontWith(const std::string& text) {
    std::vector<int> signs;
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        const std::size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
        int code = length == 1 ? lead : lead & (0xFF >> (length + 1));
        for (std::size_t k = 1; k < length && i + k < text.size(); ++k) code = (code << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
        i += length;
        if (code > ' ') signs.push_back(code);
    }
    // The fonts Windows, macOS and Linux have for those languages, the plain ones first; a search through every font
    // of the machine would read hundreds of files.
    for (const char* name : {"msyh", "simhei", "deng", "simsun", "malgun", "meiryo", "msgothic", "yugothr", "hiraginosansgb", "stheitilight", "stheitimedium", "applesdgothicneo",
                             "notosanscjkregular", "notosanscjkscregular", "notosanssc", "notosansscregular", "sourcehansanscnregular", "wqymicrohei", "wqyzenhei", "droidsansfallbackfull", "droidsansfallback"}) {
        const Face* face = faceNamed(name);
        if (face && std::all_of(signs.begin(), signs.end(), [&](int code) { return stbtt_FindGlyphIndex(&face->info, code) != 0; })) return name;
    }
    return {};
}

std::vector<std::string> outlineFontNames() {
    std::vector<std::string> names = {"Sans", "Sans Bold"};
    std::vector<std::string> found;
    for (const auto& [key, path] : systemFonts()) found.push_back(path.stem().string());
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    names.insert(names.end(), found.begin(), found.end());
    return names;
}

Coord outlinePen(Coord height) { return std::max<Coord>(height / 40, 40'000); }

std::vector<std::pair<Point, Point>> outlineTextStrokes(const std::string& text, const std::string& name, Point centre, Coord height,
                                                        double rotation, bool mirrored, Coord pen) {
    if (pen <= 0) pen = outlinePen(height);
    // Several lines: each centred, one under the other, the block as a whole around the middle.
    if (text.find('\n') != std::string::npos) {
        std::vector<std::string> lines(1);
        for (char c : text) {
            if (c == '\n') lines.emplace_back();
            else lines.back() += c;
        }
        const double pitch = 1.6 * static_cast<double>(height), turn = rotation * 3.14159265358979323846 / 180.0;
        std::vector<std::pair<Point, Point>> all;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const double up = ((static_cast<double>(lines.size()) - 1) / 2 - static_cast<double>(i)) * pitch;
            const Point middle{centre.x + static_cast<Coord>(std::llround(-up * std::sin(turn))), centre.y + static_cast<Coord>(std::llround(up * std::cos(turn)))};
            const std::vector<std::pair<Point, Point>> one = outlineTextStrokes(lines[i], name, middle, height, rotation, mirrored, pen);
            all.insert(all.end(), one.begin(), one.end());
        }
        return all;
    }
    // The text laid out flat around its middle, in nm; kept, as the same texts are drawn again and again.
    using Flat = std::vector<std::pair<std::pair<double, double>, std::pair<double, double>>>;
    static std::mutex flatLock;
    static std::map<std::tuple<std::string, std::string, Coord, Coord>, std::shared_ptr<const Flat>> flats;
    std::shared_ptr<const Flat> flat;
    const auto key = std::make_tuple(text, squeezed(name), height, pen);
    {
        const std::lock_guard<std::mutex> lock(flatLock);
        if (const auto it = flats.find(key); it != flats.end()) flat = it->second;
    }
    if (!flat) {
        const Face& face = faceOrSans(name);
        const std::vector<Contour> contours = lineOutlines(face, text);
        double low = 1e300, high = -1e300;
        for (const Contour& c : contours) {
            for (const auto& [x, y] : c) low = std::min(low, x), high = std::max(high, x);
        }
        const double scale = static_cast<double>(height) / face.capEm;
        auto made = std::make_shared<Flat>();
        // Centred like a stroke text: the middle of the ink left and right, half a capital above the base line.
        const auto flatten = [&](std::pair<double, double> p) { return std::pair{(p.first - (low + high) / 2) * scale, (p.second - face.capEm / 2) * scale}; };
        for (const auto& [from, to] : fill(contours, static_cast<double>(pen) / scale)) made->emplace_back(flatten(from), flatten(to));
        flat = made;
        const std::lock_guard<std::mutex> lock(flatLock);
        if (flats.size() > 4000) flats.clear();
        flats[key] = flat;
    }
    const double angle = rotation * 3.14159265358979323846 / 180.0, c = std::cos(angle), s = std::sin(angle);
    const auto place = [&](std::pair<double, double> p) {
        const double x = mirrored ? -p.first : p.first, y = p.second;
        return Point{centre.x + static_cast<Coord>(std::llround(x * c - y * s)), centre.y + static_cast<Coord>(std::llround(x * s + y * c))};
    };
    std::vector<std::pair<Point, Point>> strokes;
    strokes.reserve(flat->size());
    for (const auto& [from, to] : *flat) strokes.emplace_back(place(from), place(to));
    return strokes;
}

}  // namespace ctrlboard::core
