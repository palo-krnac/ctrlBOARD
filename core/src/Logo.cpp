#include "ctrlboard/core/Logo.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <unordered_map>

#include "ctrlboard/core/Geometry.h"
#include "ctrlboard/core/Zones.h"

#include "clipper2/clipper.h"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wold-style-cast"
#pragma GCC diagnostic ignored "-Wuseless-cast"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-function"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4996 4244 4456 4457 4702)
#endif
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_TGA
#define STBI_MAX_DIMENSIONS 20000
#include "third_party/stb_image.h"
#include <cstdio>
#define NANOSVG_IMPLEMENTATION
#include "third_party/nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "third_party/nanosvgrast.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace ctrlboard::core {
namespace {

constexpr std::size_t kLargestFile = 40'000'000;
constexpr int kFinest = 2400;       // points along the longer side of what is traced
constexpr std::size_t kMostCorners = 400'000;

struct Pixels {
    int width = 0, height = 0;
    std::vector<unsigned char> rgba;
};

bool looksLikeSvg(const std::string& bytes) { return bytes.substr(0, 4000).find("<svg") != std::string::npos || (bytes.rfind("<?xml", 0) == 0 && bytes.find("<svg") != std::string::npos); }

std::string readPixels(const std::string& bytes, Pixels& out, bool& hasText) {
    if (bytes.empty()) return "The picture is empty";
    if (bytes.size() > kLargestFile) return "The picture is larger than 40 MB";
    if (looksLikeSvg(bytes)) {
        hasText = bytes.find("<text") != std::string::npos;
        std::string text = bytes;   // the reader writes into it
        const std::unique_ptr<NSVGimage, void (*)(NSVGimage*)> image(nsvgParse(text.data(), "px", 96), nsvgDelete);
        if (!image || !(image->width > 0) || !(image->height > 0)) {
            return hasText ? "The SVG has only letters: turn them into curves first" : "The SVG has no size or cannot be read";
        }
        if (!image->shapes) return hasText ? "The SVG has only letters: turn them into curves first" : "The SVG has nothing drawn";
        const float scale = static_cast<float>(kFinest) / std::max(image->width, image->height);
        out.width = std::max(1, static_cast<int>(std::ceil(image->width * scale))), out.height = std::max(1, static_cast<int>(std::ceil(image->height * scale)));
        out.rgba.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4, 0);
        const std::unique_ptr<NSVGrasterizer, void (*)(NSVGrasterizer*)> rasterizer(nsvgCreateRasterizer(), nsvgDeleteRasterizer);
        if (!rasterizer) return "Not enough memory";
        nsvgRasterize(rasterizer.get(), image.get(), 0, 0, scale, out.rgba.data(), out.width, out.height, out.width * 4);
        return {};
    }
    int width = 0, height = 0, channels = 0;
    const stbi_uc* data = reinterpret_cast<const stbi_uc*>(bytes.data());
    const int size = static_cast<int>(bytes.size());
    if (!stbi_info_from_memory(data, size, &width, &height, &channels)) return "This is no PNG, JPEG, BMP, GIF or SVG picture";
    if (width <= 0 || height <= 0 || static_cast<double>(width) * height > 120e6) return "The picture has too many points";
    const std::unique_ptr<stbi_uc, void (*)(void*)> read(stbi_load_from_memory(data, size, &width, &height, &channels, 4), stbi_image_free);
    if (!read) return "The picture is damaged";
    out.width = width, out.height = height;
    out.rgba.assign(read.get(), read.get() + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    return {};
}

// Closed rings of the places where the field crosses 0, between its points; corners in points of the picture.
std::vector<std::vector<Vec2>> contours(const std::vector<float>& field, int width, int height) {
    // One crossing on each edge of the grid: its number is the edge's.
    const auto value = [&](int x, int y) { return field[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]; };
    const std::int64_t row = width;
    const auto across = [&](int x, int y) { return 2 * (static_cast<std::int64_t>(y) * row + x); };        // from x, y to the right
    const auto down = [&](int x, int y) { return 2 * (static_cast<std::int64_t>(y) * row + x) + 1; };       // from x, y downwards
    std::unordered_map<std::int64_t, std::int64_t> next;
    const auto step = [&](std::int64_t from, std::int64_t to) { next[from] = to; };
    for (int y = 0; y + 1 < height; ++y) {
        for (int x = 0; x + 1 < width; ++x) {
            const float a = value(x, y), b = value(x + 1, y), c = value(x + 1, y + 1), d = value(x, y + 1);
            const int which = (a > 0 ? 1 : 0) | (b > 0 ? 2 : 0) | (c > 0 ? 4 : 0) | (d > 0 ? 8 : 0);
            if (which == 0 || which == 15) continue;
            const std::int64_t top = across(x, y), bottom = across(x, y + 1), left = down(x, y), right = down(x + 1, y);
            // The ink on the right hand of the way.
            switch (which) {
                case 1: step(left, top); break;
                case 2: step(top, right); break;
                case 3: step(left, right); break;
                case 4: step(right, bottom); break;
                case 5:
                    if (a + b + c + d > 0) step(left, bottom), step(right, top);
                    else step(left, top), step(right, bottom);
                    break;
                case 6: step(top, bottom); break;
                case 7: step(left, bottom); break;
                case 8: step(bottom, left); break;
                case 9: step(bottom, top); break;
                case 10:
                    if (a + b + c + d > 0) step(top, left), step(bottom, right);
                    else step(top, right), step(bottom, left);
                    break;
                case 11: step(bottom, right); break;
                case 12: step(right, left); break;
                case 13: step(right, top); break;
                case 14: step(top, left); break;
                default: break;
            }
        }
    }
    const auto place = [&](std::int64_t edge) {
        const std::int64_t point = edge / 2;
        const int x = static_cast<int>(point % row), y = static_cast<int>(point / row);
        const float here = value(x, y);
        if (edge % 2 == 0) return Vec2{x + static_cast<double>(here) / (here - value(x + 1, y)), static_cast<double>(y)};
        return Vec2{static_cast<double>(x), y + static_cast<double>(here) / (here - value(x, y + 1))};
    };
    std::vector<std::vector<Vec2>> rings;
    while (!next.empty()) {
        const std::int64_t first = next.begin()->first;
        std::vector<Vec2> ring;
        for (std::int64_t at = first;;) {
            const auto way = next.find(at);
            if (way == next.end()) break;
            ring.push_back(place(at));
            at = way->second;
            next.erase(way);
        }
        if (ring.size() >= 3) rings.push_back(std::move(ring));
    }
    return rings;
}

// Fewer corners: none further from the way than `reach`.
std::vector<Vec2> simplified(const std::vector<Vec2>& ring, double reach) {
    if (ring.size() < 5) return ring;
    // From the two corners furthest apart, so that both halves are open lines.
    std::size_t far = 0;
    double most = 0;
    for (std::size_t i = 1; i < ring.size(); ++i) {
        const double away = std::hypot(ring[i].x - ring[0].x, ring[i].y - ring[0].y);
        if (away > most) most = away, far = i;
    }
    std::vector<Vec2> closed = ring;
    closed.push_back(ring[0]);
    std::vector<char> kept(closed.size(), 0);
    kept[0] = kept[far] = kept[closed.size() - 1] = 1;
    std::vector<std::pair<std::size_t, std::size_t>> todo = {{0, far}, {far, closed.size() - 1}};
    while (!todo.empty()) {
        const auto [from, to] = todo.back();
        todo.pop_back();
        double worst = reach;
        std::size_t at = 0;
        for (std::size_t i = from + 1; i < to; ++i) {
            const double away = pointSegmentDistance(closed[i], closed[from], closed[to]);
            if (away > worst) worst = away, at = i;
        }
        if (at == 0) continue;
        kept[at] = 1;
        todo.push_back({from, at});
        todo.push_back({at, to});
    }
    std::vector<Vec2> out;
    for (std::size_t i = 0; i + 1 < closed.size(); ++i) if (kept[i]) out.push_back(closed[i]);
    return out;
}

}  // namespace

Logo traceLogo(const std::string& picture, const LogoOptions& options) {
    Logo logo;
    Pixels pixels;
    logo.error = readPixels(picture, pixels, logo.hasText);
    if (!logo.error.empty()) return logo;
    if (options.width < 100'000 || options.width > 2'000'000'000) {
        logo.error = "The logo must be 0.1 mm to 2 m wide";
        return logo;
    }
    // How much is transparent, and whether what is left has light and dark in it.
    const std::size_t count = static_cast<std::size_t>(pixels.width) * static_cast<std::size_t>(pixels.height);
    std::size_t clear = 0, solid = 0;
    double lightest = 0, darkest = 1;
    const auto lightness = [&](std::size_t i) { return (0.2126 * pixels.rgba[4 * i] + 0.7152 * pixels.rgba[4 * i + 1] + 0.0722 * pixels.rgba[4 * i + 2]) / 255; };
    for (std::size_t i = 0; i < count; ++i) {
        const unsigned char alpha = pixels.rgba[4 * i + 3];
        clear += alpha < 20;
        if (alpha > 235) ++solid, lightest = std::max(lightest, lightness(i)), darkest = std::min(darkest, lightness(i));
    }
    LogoOptions::Ink ink = options.ink;
    if (ink == LogoOptions::Ink::Auto) {
        // White letters in a dark shape on a transparent ground are not to be lost; a shape of one lightness is taken whole.
        const bool ground = clear > count / 100;
        ink = ground && (solid == 0 || lightest - darkest < 0.5) ? LogoOptions::Ink::Opaque : LogoOptions::Ink::Dark;
    }
    const auto inkOf = [&](std::size_t i) {
        const double alpha = pixels.rgba[4 * i + 3] / 255.0;
        if (ink == LogoOptions::Ink::Opaque) return alpha;
        return alpha * (ink == LogoOptions::Ink::Dark ? 1 - lightness(i) : lightness(i));
    };
    // Large photographs made smaller, each point the mean of those it stands for; one point of nothing all around.
    const double shrink = std::max(1.0, static_cast<double>(std::max(pixels.width, pixels.height)) / kFinest);
    const int inner = std::max(1, static_cast<int>(pixels.width / shrink)), tall = std::max(1, static_cast<int>(pixels.height / shrink));
    const int width = inner + 2, height = tall + 2;
    const double level = std::clamp(options.threshold, 0.02, 0.98);
    std::vector<float> field(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), static_cast<float>(-level));
    for (int y = 0; y < tall; ++y) {
        const int y0 = static_cast<int>(y * shrink), y1 = std::min(pixels.height, std::max(y0 + 1, static_cast<int>((y + 1) * shrink)));
        for (int x = 0; x < inner; ++x) {
            const int x0 = static_cast<int>(x * shrink), x1 = std::min(pixels.width, std::max(x0 + 1, static_cast<int>((x + 1) * shrink)));
            double sum = 0;
            for (int v = y0; v < y1; ++v) for (int u = x0; u < x1; ++u) sum += inkOf(static_cast<std::size_t>(v) * static_cast<std::size_t>(pixels.width) + static_cast<std::size_t>(u));
            double value = sum / ((y1 - y0) * (x1 - x0)) - level;
            if (value == 0) value = -1e-6;   // never on the line itself
            field[static_cast<std::size_t>(y + 1) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x + 1)] = static_cast<float>(value);
        }
    }
    std::vector<std::vector<Vec2>> rings = contours(field, width, height);
    if (rings.empty()) {
        logo.error = "Nothing of the picture is printed: change what is drawn or the threshold";
        return logo;
    }
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& ring : rings) for (Vec2 p : ring) x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
    if (!options.trim) x0 = 0.5, y0 = 0.5, x1 = width - 1.5, y1 = height - 1.5;
    const double scale = static_cast<double>(options.width) / std::max(1e-9, x1 - x0);   // nm for a point
    // Steps of the points are smoothed over; never more than a few hundredths of a millimetre.
    const double reach = std::min(0.45, 40'000 / scale);
    const Vec2 middle{(x0 + x1) / 2, (y0 + y1) / 2};
    Zone area;   // the pours know how to take shapes with holes apart
    std::size_t corners = 0;
    for (const auto& ring : rings) {
        std::vector<Point> corner;
        for (Vec2 p : simplified(ring, std::max(reach, 3000 / scale))) corner.push_back({toCoord((p.x - middle.x) * scale), toCoord((middle.y - p.y) * scale)});
        corner.erase(std::unique(corner.begin(), corner.end()), corner.end());
        double twice = 0;
        for (std::size_t i = 0, j = corner.size() - 1; i < corner.size(); j = i++) twice += toMm(corner[j].x) * toMm(corner[i].y) - toMm(corner[i].x) * toMm(corner[j].y);
        if (corner.size() < 3 || std::abs(twice) / 2 < 0.0004) continue;   // a speck of 0.02 mm
        corners += corner.size();
        area.filled.push_back(std::move(corner));
    }
    if (corners > kMostCorners || area.filled.size() > 30'000) {
        logo.error = "The picture has too many details for a logo; a photograph must be made simpler first";
        return logo;
    }
    logo.width = toCoord((x1 - x0) * scale), logo.height = toCoord((y1 - y0) * scale);

    // What a pen of the thinnest line cannot draw: the shapes made thinner by half of it and thicker again.
    Clipper2Lib::Paths64 paths;
    for (const auto& ring : area.filled) {
        Clipper2Lib::Path64 path;
        for (Point p : ring) path.emplace_back(p.x, p.y);
        paths.push_back(std::move(path));
    }
    paths = Clipper2Lib::Union(paths, Clipper2Lib::FillRule::EvenOdd);
    const double whole = std::abs(Clipper2Lib::Area(paths));
    if (options.thinnest > 0 && whole > 0) {
        const double half = static_cast<double>(options.thinnest) / 2;
        const Clipper2Lib::Paths64 opened = Clipper2Lib::InflatePaths(Clipper2Lib::InflatePaths(paths, -half, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon, 2, 2000), half * 1.05,
                                                                       Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon, 2, 2000);
        logo.tooThin = std::clamp(1 - std::abs(Clipper2Lib::Area(Clipper2Lib::Intersect(paths, opened, Clipper2Lib::FillRule::NonZero))) / whole, 0.0, 1.0);
        if (logo.tooThin < 0.005) logo.tooThin = 0;   // corners
    }
    logo.covered = whole / (static_cast<double>(logo.width) * static_cast<double>(std::max<Coord>(1, logo.height)));
    area.filled.clear();
    for (const Clipper2Lib::Path64& path : paths) {
        std::vector<Point> ring;
        for (const auto& p : path) ring.push_back({p.x, p.y});
        if (ring.size() >= 3) area.filled.push_back(std::move(ring));
    }
    logo.shapes = zoneSurfaces(area);
    if (logo.shapes.empty()) logo.error = "Nothing of the picture is printed: change what is drawn or the threshold";
    return logo;
}

int addLogo(Board& board, const Logo& logo, DrawLayer layer, bool back, Point centre, double degrees) {
    if (logo.shapes.empty()) return -1;
    const double radians = degrees * 3.14159265358979323846 / 180, c = std::cos(radians), s = std::sin(radians);
    std::vector<FootprintGraphic> made;
    for (const std::vector<Point>& shape : logo.shapes) {
        FootprintGraphic drawing;
        drawing.kind = FootprintGraphic::Kind::Polygon;
        drawing.layer = layer, drawing.back = back, drawing.filled = true, drawing.width = 0;
        for (Point p : shape) {
            const double x = static_cast<double>(back ? -p.x : p.x), y = static_cast<double>(p.y);
            drawing.points.push_back({centre.x + toCoord(x * c - y * s), centre.y + toCoord(x * s + y * c)});
        }
        made.push_back(std::move(drawing));
    }
    const int first = static_cast<int>(board.drawings.size());
    board.addGroupedDrawings(std::move(made));
    return first;
}

}  // namespace ctrlboard::core
