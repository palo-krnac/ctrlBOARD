#include "ctrlboard/core/StrokeFont.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <map>

namespace ctrlboard::core {
namespace {

#include "StrokeFontData.inc"

struct Glyph {
    int advance = 0;
    std::vector<std::vector<std::pair<int, int>>> runs;  // thousandths of an em, y up from the base line
};

struct Face {
    std::map<char32_t, Glyph> glyphs;
    double base = 0, cap = 0;  // where the middle line of the capital H starts and ends, in ems
    double pen = 0;
};

// A pen outline thinned to its middle line grows a short spur out of every sharp corner (the two
// points at the top of M, the tip of A and V, the bottoms of W): the middle lines of the two strokes
// meet a little inside the corner, and the rest of the corner becomes a stroke of its own. Where a
// short stroke leaves a point where two others meet at a sharp angle, pointing straight out of that
// angle, and ends free, the two strokes are drawn on to its end instead and the spur goes.
void sharpenCorners(Glyph& glyph) {
    using P = std::pair<int, int>;
    const auto dist = [](P a, P b) { return std::hypot(a.first - b.first, a.second - b.second); };
    const auto length = [&](const std::vector<P>& run) {
        double sum = 0;
        for (std::size_t i = 1; i < run.size(); ++i) sum += dist(run[i - 1], run[i]);
        return sum;
    };
    const auto unit = [](double x, double y) {
        const double l = std::hypot(x, y);
        return l > 0 ? std::pair<double, double>{x / l, y / l} : std::pair<double, double>{0, 0};
    };
    auto& runs = glyph.runs;
    for (bool changed = true; changed;) {
        changed = false;
        for (std::size_t i = 0; i < runs.size() && !changed; ++i) {
            const auto& spur = runs[i];
            if (spur.size() < 2 || length(spur) >= 110) continue;
            for (int end = 0; end < 2 && !changed; ++end) {
                const P joint = end == 0 ? spur.front() : spur.back();
                const P tip = end == 0 ? spur.back() : spur.front();
                bool tipFree = true;
                for (std::size_t j = 0; j < runs.size(); ++j) {
                    if (j == i) continue;
                    for (const P& p : runs[j]) tipFree = tipFree && dist(p, tip) > 4;
                }
                if (!tipFree) continue;
                // The strokes leaving the joint: their direction to a point 100 further on.
                struct Arm {
                    std::size_t run, at;
                    std::pair<double, double> to;
                };
                std::vector<Arm> arms;
                for (std::size_t j = 0; j < runs.size(); ++j) {
                    if (j == i) continue;
                    const auto& run = runs[j];
                    for (std::size_t k = 0; k < run.size(); ++k) {
                        if (dist(run[k], joint) > 4) continue;
                        for (int step : {-1, 1}) {
                            const long next = static_cast<long>(k) + step;
                            if (next < 0 || next >= static_cast<long>(run.size())) continue;
                            long at = next;
                            while (at + step >= 0 && at + step < static_cast<long>(run.size()) && dist(run[static_cast<std::size_t>(at)], joint) < 100) at += step;
                            const P far = run[static_cast<std::size_t>(at)];
                            arms.push_back({j, k, unit(far.first - joint.first, far.second - joint.second)});
                        }
                    }
                }
                if (arms.size() != 2) continue;
                const double between = arms[0].to.first * arms[1].to.first + arms[0].to.second * arms[1].to.second;
                if (between < std::cos(100 * 3.14159265358979 / 180)) continue;  // not a sharp corner
                const auto middle = unit(arms[0].to.first + arms[1].to.first, arms[0].to.second + arms[1].to.second);
                const auto out = unit(tip.first - joint.first, tip.second - joint.second);
                if (-(out.first * middle.first + out.second * middle.second) < std::cos(30 * 3.14159265358979 / 180)) continue;
                for (const Arm& arm : arms) runs[arm.run][arm.at] = tip;
                runs.erase(runs.begin() + static_cast<std::ptrdiff_t>(i));
                changed = true;
            }
        }
    }
}

Face read(const int* data, std::size_t count, int pen) {
    Face face;
    std::size_t i = 0;
    while (i + 3 <= count) {
        const char32_t code = static_cast<char32_t>(data[i]);
        Glyph glyph;
        glyph.advance = data[i + 1];
        const int runs = data[i + 2];
        i += 3;
        for (int r = 0; r < runs && i < count; ++r) {
            const int points = data[i++];
            std::vector<std::pair<int, int>> run;
            for (int p = 0; p < points && i + 1 < count; ++p, i += 2) run.emplace_back(data[i], data[i + 1]);
            glyph.runs.push_back(std::move(run));
        }
        sharpenCorners(glyph);
        face.glyphs.emplace(code, std::move(glyph));
    }
    int low = std::numeric_limits<int>::max(), high = std::numeric_limits<int>::min();
    for (const auto& run : face.glyphs.at(U'H').runs) {
        for (const auto& [x, y] : run) low = std::min(low, y), high = std::max(high, y);
    }
    face.base = low / 1000.0;
    face.cap = (high - low) / 1000.0;
    face.pen = pen / 1000.0;
    return face;
}

// osifont's asterisk does not survive the thinning (its three strokes cross in one blot): drawn again
// as osifont draws it, a level stroke and two slanted ones through the middle.
Face osifontFace() {
    Face face = read(kOsifontData, sizeof(kOsifontData) / sizeof(kOsifontData[0]), kOsifontPen);
    face.glyphs[U'*'].runs = {{{88, 290}, {378, 290}}, {{125, 186}, {341, 398}}, {{125, 398}, {341, 186}}};
    return face;
}

const Face& faceOf(StrokeFace which) {
    static const Face osifont = osifontFace();
    static const Face newstroke = read(kNewstrokeData, sizeof(kNewstrokeData) / sizeof(kNewstrokeData[0]), kNewstrokePen);
    return which == StrokeFace::Newstroke ? newstroke : osifont;
}

std::atomic<int> g_face{0};

std::vector<char32_t> decode(const std::string& text) {
    std::vector<char32_t> letters;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        const int extra = lead < 0x80 ? 0 : (lead >> 5) == 0x6 ? 1 : (lead >> 4) == 0xE ? 2 : (lead >> 3) == 0x1E ? 3 : 0;
        char32_t letter = extra == 0 ? lead : lead & (0x3F >> extra);
        ++i;
        for (int k = 0; k < extra && i < text.size(); ++k, ++i) {
            letter = (letter << 6) | (static_cast<unsigned char>(text[i]) & 0x3F);
        }
        letters.push_back(letter);
    }
    return letters;
}

// The ink of a text in ems: from the leftmost to the rightmost point of its strokes.
std::pair<double, double> inkExtent(const EmText& text) {
    double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
    for (const auto& run : text.runs) {
        for (const auto& [x, y] : run) low = std::min(low, x), high = std::max(high, x);
    }
    return low <= high ? std::pair{low, high} : std::pair{0.0, 0.0};
}

}  // namespace

StrokeFace strokeFace() { return static_cast<StrokeFace>(g_face.load()); }

void setStrokeFace(StrokeFace face) { g_face.store(static_cast<int>(face)); }

bool strokeFaceNamed(const std::string& name, StrokeFace& face) {
    if (name == "osifont") {
        face = StrokeFace::Osifont;
        return true;
    }
    if (name == "KiCad" || name == "newstroke") {
        face = StrokeFace::Newstroke;
        return true;
    }
    return false;
}

double capHeightEm(StrokeFace face) { return faceOf(face).cap; }

double penEm(StrokeFace face) { return faceOf(face).pen; }

EmText emText(const std::string& text, StrokeFace which) {
    const Face& face = faceOf(which);
    const Face& other = faceOf(which == StrokeFace::Osifont ? StrokeFace::Newstroke : StrokeFace::Osifont);
    // The letters of the other lettering are brought to the height of this one's capitals.
    const double fit = face.cap / other.cap;
    EmText out;
    double x = 0;
    for (char32_t letter : decode(text)) {
        if (letter == U'\n' || letter == U'\r') continue;
        const Glyph* glyph = nullptr;
        double scale = 1, lift = -face.base;
        if (const auto found = face.glyphs.find(letter); found != face.glyphs.end()) {
            glyph = &found->second;
        } else if (const auto borrowed = other.glyphs.find(letter); borrowed != other.glyphs.end()) {
            glyph = &borrowed->second;
            scale = fit;
            lift = -other.base * fit;
        }
        if (!glyph) {
            // A letter neither lettering has: a box as tall as a capital.
            const double w = 0.5 * face.cap, gap = 0.1 * face.cap;
            out.runs.push_back({{x + gap, 0}, {x + gap + w, 0}, {x + gap + w, face.cap}, {x + gap, face.cap}, {x + gap, 0}});
            x += w + 2 * gap;
            continue;
        }
        for (const auto& run : glyph->runs) {
            std::vector<std::pair<double, double>> points;
            points.reserve(run.size());
            for (const auto& [gx, gy] : run) points.emplace_back(x + gx * scale / 1000.0, gy * scale / 1000.0 + lift);
            out.runs.push_back(std::move(points));
        }
        x += glyph->advance * scale / 1000.0;
    }
    out.width = x;
    return out;
}

Coord textWidth(const std::string& text, Coord height) {
    const std::size_t line = text.find('\n');
    if (line != std::string::npos) {
        return std::max(textWidth(text.substr(0, line), height), textWidth(text.substr(line + 1), height));  // the longest line
    }
    const StrokeFace face = strokeFace();
    const auto [low, high] = inkExtent(emText(text, face));
    return static_cast<Coord>(std::llround((high - low) * static_cast<double>(height) / capHeightEm(face)));
}

std::vector<std::pair<Point, Point>> textStrokes(const std::string& text, Point centre, Coord height, double rotation, bool mirrored) {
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
            const std::vector<std::pair<Point, Point>> one = textStrokes(lines[i], middle, height, rotation, mirrored);
            all.insert(all.end(), one.begin(), one.end());
        }
        return all;
    }
    const StrokeFace face = strokeFace();
    const EmText em = emText(text, face);
    const auto [low, high] = inkExtent(em);
    const double cap = capHeightEm(face);
    const double scale = static_cast<double>(height) / cap;
    const double angle = rotation * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle), s = std::sin(angle);
    const auto place = [&](double gx, double gy) {
        // Centred: the middle of the ink left and right, half the height of a capital above the base line.
        double x = (gx - (low + high) / 2) * scale, y = (gy - cap / 2) * scale;
        if (mirrored) x = -x;
        return Point{centre.x + static_cast<Coord>(std::llround(x * c - y * s)), centre.y + static_cast<Coord>(std::llround(x * s + y * c))};
    };
    std::vector<std::pair<Point, Point>> strokes;
    for (const auto& run : em.runs) {
        if (run.size() == 1) {
            strokes.emplace_back(place(run[0].first, run[0].second), place(run[0].first, run[0].second));
        }
        for (std::size_t i = 0; i + 1 < run.size(); ++i) {
            strokes.emplace_back(place(run[i].first, run[i].second), place(run[i + 1].first, run[i + 1].second));
        }
    }
    return strokes;
}

}  // namespace ctrlboard::core
