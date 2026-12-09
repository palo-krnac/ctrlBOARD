#include "ctrlboard/io/GerberView.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

namespace ctrlboard::io {

using namespace ctrlboard::core;

namespace {

struct Aperture {
    GerberImage::Flash::Kind kind = GerberImage::Flash::Kind::Circle;
    double width = 0, height = 0;  // in the units of the file
    bool known = true;
};

void bounds(GerberImage& image) {
    bool first = true;
    const auto take = [&](Point p, Coord half) {
        if (first) {
            image.min = {p.x - half, p.y - half};
            image.max = {p.x + half, p.y + half};
            first = false;
        }
        image.min = {std::min(image.min.x, p.x - half), std::min(image.min.y, p.y - half)};
        image.max = {std::max(image.max.x, p.x + half), std::max(image.max.y, p.y + half)};
    };
    for (const GerberImage::Stroke& stroke : image.strokes) take(stroke.a, stroke.width / 2), take(stroke.b, stroke.width / 2);
    for (const GerberImage::Flash& flash : image.flashes) take(flash.at, std::max(flash.width, flash.height) / 2);
    for (const GerberImage::Region& region : image.regions) {
        for (Point p : region.corners) take(p, 0);
    }
}

}  // namespace

bool looksLikeDrill(const std::string& text) {
    const std::string start = text.substr(0, 400);
    return start.find("M48") != std::string::npos && start.find("%FS") == std::string::npos;
}

GerberImage readGerber(const std::string& text) {
    GerberImage image;
    double unit = 1e6;                       // nanometres in one unit of the file
    int decimalsX = 6, decimalsY = 6;
    std::map<int, Aperture> apertures;
    int current = 0;
    bool clear = false, region = false;
    int interpolation = 1;                   // 1 line, 2 clockwise arc, 3 counter-clockwise arc
    double x = 0, y = 0;                     // where the pen is, in nanometres
    std::vector<Point> contour;
    const auto point = [](double px, double py) { return Point{static_cast<Coord>(std::llround(px)), static_cast<Coord>(std::llround(py))}; };
    const auto closeContour = [&] {
        if (contour.size() >= 3) image.regions.push_back({contour, clear});
        contour.clear();
    };

    std::size_t i = 0;
    while (i < text.size()) {
        // One command: up to the next star; an extended one stands between percent signs.
        while (i < text.size() && (std::isspace(static_cast<unsigned char>(text[i])) || text[i] == '%')) ++i;
        const std::size_t end = text.find('*', i);
        if (end == std::string::npos) break;
        std::string command = text.substr(i, end - i);
        i = end + 1;
        command.erase(std::remove_if(command.begin(), command.end(), [](char c) { return c == '\n' || c == '\r'; }), command.end());
        if (command.empty()) continue;

        if (command.rfind("FS", 0) == 0) {
            const std::size_t px = command.find('X'), py = command.find('Y');
            if (px != std::string::npos && px + 2 < command.size()) decimalsX = command[px + 2] - '0';
            if (py != std::string::npos && py + 2 < command.size()) decimalsY = command[py + 2] - '0';
        } else if (command.rfind("MO", 0) == 0) {
            unit = command.find("IN") != std::string::npos ? 25.4e6 : 1e6;
        } else if (command.rfind("ADD", 0) == 0) {
            char* rest = nullptr;
            const int code = static_cast<int>(std::strtol(command.c_str() + 3, &rest, 10));
            Aperture aperture;
            const std::string shape = rest;
            const std::size_t comma = shape.find(',');
            const std::string name = shape.substr(0, comma);
            const std::string numbers = comma == std::string::npos ? "" : shape.substr(comma + 1);
            aperture.width = std::strtod(numbers.c_str(), nullptr);
            const std::size_t by = numbers.find('X');
            aperture.height = by == std::string::npos ? aperture.width : std::strtod(numbers.c_str() + by + 1, nullptr);
            if (name == "C") {
                aperture.kind = GerberImage::Flash::Kind::Circle;
                aperture.height = aperture.width;
            } else if (name == "R") {
                aperture.kind = GerberImage::Flash::Kind::Rect;
            } else if (name == "O") {
                aperture.kind = GerberImage::Flash::Kind::Obround;
            } else {
                aperture.known = false;  // a macro or a polygon: shown as a dot, and counted
                ++image.notUnderstood;
            }
            apertures[code] = aperture;
        } else if (command.rfind("LP", 0) == 0) {
            clear = command.size() > 2 && command[2] == 'C';
        } else if (command.rfind("TF", 0) == 0 || command.rfind("TA", 0) == 0 || command.rfind("TO", 0) == 0 || command.rfind("TD", 0) == 0 ||
                   command.rfind("G04", 0) == 0 || command == "M02" || command == "M00" || command == "G75" || command == "G74" || command.rfind("IP", 0) == 0 ||
                   command.rfind("LN", 0) == 0 || command.rfind("OF", 0) == 0 || command.rfind("G70", 0) == 0 || command.rfind("G71", 0) == 0 ||
                   command.rfind("G90", 0) == 0 || command.rfind("G91", 0) == 0) {
            // attributes, comments and settings that change nothing in the picture
        } else if (command.rfind("AM", 0) == 0 || command.rfind("AB", 0) == 0 || command.rfind("SR", 0) == 0 || command.rfind("LM", 0) == 0 ||
                   command.rfind("LR", 0) == 0 || command.rfind("LS", 0) == 0) {
            ++image.notUnderstood;
            // The body of a macro goes on to the closing percent sign.
            if (command.rfind("AM", 0) == 0) {
                const std::size_t close = text.find('%', i);
                i = close == std::string::npos ? text.size() : close + 1;
            }
        } else {
            // Words of a drawing command: G.., X.., Y.., I.., J.., D..
            double nx = x, ny = y, ci = 0, cj = 0;
            int d = -1;
            bool moved = false;
            std::size_t k = 0;
            bool fine = true;
            while (k < command.size() && fine) {
                const char letter = command[k++];
                char* rest = nullptr;
                const double value = std::strtod(command.c_str() + k, &rest);
                const std::size_t used = static_cast<std::size_t>(rest - (command.c_str() + k));
                if (used == 0) {
                    fine = false;
                    break;
                }
                k += used;
                switch (letter) {
                    case 'G': {
                        const int g = static_cast<int>(value);
                        if (g == 1 || g == 2 || g == 3) interpolation = g;
                        else if (g == 36) region = true, contour.clear();
                        else if (g == 37) closeContour(), region = false;
                        break;
                    }
                    case 'X': nx = value / std::pow(10.0, decimalsX) * unit, moved = true; break;
                    case 'Y': ny = value / std::pow(10.0, decimalsY) * unit, moved = true; break;
                    case 'I': ci = value / std::pow(10.0, decimalsX) * unit; break;
                    case 'J': cj = value / std::pow(10.0, decimalsY) * unit; break;
                    case 'D': d = static_cast<int>(value); break;
                    default: fine = false; break;
                }
            }
            if (!fine) {
                ++image.notUnderstood;
                continue;
            }
            if (d >= 10) {
                current = d;
                continue;
            }
            if (d < 0 && !moved) continue;
            if (d < 0) d = 1;  // a coordinate alone repeats the last operation; drawing is the usual one
            const Aperture aperture = apertures.count(current) ? apertures[current] : Aperture{};
            const Coord width = static_cast<Coord>(std::llround(aperture.width * unit));
            if (d == 2) {
                if (region) closeContour();
                if (region) contour.push_back(point(nx, ny));
            } else if (d == 1) {
                // The way from the pen to the new point: straight, or an arc cut into chords.
                std::vector<Point> way{point(x, y)};
                if (interpolation != 1) {
                    const double cx = x + ci, cy = y + cj, radius = std::hypot(ci, cj);
                    double from = std::atan2(y - cy, x - cx), to = std::atan2(ny - cy, nx - cx);
                    const double pi = 3.14159265358979323846;
                    if (interpolation == 2) {
                        while (to >= from) to -= 2 * pi;  // clockwise: the angle falls
                    } else {
                        while (to <= from) to += 2 * pi;
                    }
                    const int steps = std::max(2, static_cast<int>(std::ceil(std::abs(to - from) / (pi / 24))));
                    for (int s = 1; s < steps; ++s) {
                        const double angle = from + (to - from) * s / steps;
                        way.push_back(point(cx + radius * std::cos(angle), cy + radius * std::sin(angle)));
                    }
                }
                way.push_back(point(nx, ny));
                for (std::size_t s = 0; s + 1 < way.size(); ++s) {
                    if (region) {
                        if (contour.empty()) contour.push_back(way[s]);
                        contour.push_back(way[s + 1]);
                    } else {
                        image.strokes.push_back({way[s], way[s + 1], width, clear});
                    }
                }
            } else if (d == 3) {
                GerberImage::Flash flash;
                flash.kind = aperture.kind;
                flash.at = point(nx, ny);
                flash.width = width;
                flash.height = static_cast<Coord>(std::llround(aperture.height * unit));
                flash.clear = clear;
                image.flashes.push_back(flash);
            }
            x = nx, y = ny;
        }
    }
    closeContour();
    bounds(image);
    return image;
}

GerberImage readDrill(const std::string& text) {
    GerberImage image;
    double unit = 1e6;
    std::map<int, double> tools;
    int current = 0;
    bool header = true;
    double x = 0, y = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t end = text.find('\n', i);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(i, end - i);
        i = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == ';') continue;
        if (line == "%" || line == "M95") {
            header = false;
        } else if (line.rfind("METRIC", 0) == 0) {
            unit = 1e6;
        } else if (line.rfind("INCH", 0) == 0) {
            unit = 25.4e6;
        } else if (line[0] == 'T') {
            char* rest = nullptr;
            const int tool = static_cast<int>(std::strtol(line.c_str() + 1, &rest, 10));
            if (rest && *rest == 'C') tools[tool] = std::strtod(rest + 1, nullptr);
            else if (!header) current = tool;
            if (rest && *rest != 'C' && header) current = tool;
        } else if (line[0] == 'X' || line[0] == 'Y') {
            const std::size_t py = line.find('Y');
            if (line[0] == 'X') x = std::strtod(line.c_str() + 1, nullptr) * unit;
            if (py != std::string::npos) y = std::strtod(line.c_str() + py + 1, nullptr) * unit;
            // Without a decimal point the numbers have a fixed format this reader does not guess.
            if (line.find('.') == std::string::npos) {
                ++image.notUnderstood;
                continue;
            }
            GerberImage::Flash hole;
            hole.at = {static_cast<Coord>(std::llround(x)), static_cast<Coord>(std::llround(y))};
            hole.width = hole.height = static_cast<Coord>(std::llround((tools.count(current) ? tools[current] : 0.3) * unit));
            image.flashes.push_back(hole);
        } else if (line == "M48" || line == "M30" || line.rfind("FMAT", 0) == 0 || line.rfind("G90", 0) == 0 || line.rfind("G05", 0) == 0) {
            // the frame of the file
        } else {
            ++image.notUnderstood;
        }
    }
    bounds(image);
    return image;
}

}  // namespace ctrlboard::io
