#include "ctrlboard/step/Step.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "ctrlboard/core/Checked.h"
#include "ctrlboard/core/Mechanical.h"

namespace ctrlboard::step {

std::shared_ptr<const core::Mesh3> readVrml(const std::string& text) {
    if (text.compare(0, 6, "#VRML ") != 0) throw std::runtime_error("The file is not a VRML model");
    std::vector<std::string_view> words;
    for (std::size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (c == '#') {
            while (i < text.size() && text[i] != '\n') ++i;
        } else if (c == '"') {
            const std::size_t end = text.find('"', i + 1);
            i = end == std::string::npos ? text.size() : end + 1;
        } else if (c == '{' || c == '}' || c == '[' || c == ']') {
            words.push_back(std::string_view(text).substr(i++, 1));
        } else if (c <= ' ' || c == ',') {
            ++i;
        } else {
            const std::size_t start = i;
            while (i < text.size() && text[i] > ' ' && text[i] != ',' && text[i] != '{' && text[i] != '}' && text[i] != '[' && text[i] != ']') ++i;
            words.push_back(std::string_view(text).substr(start, i - start));
        }
    }
    struct Frame {   // where a Transform puts what is in it
        double m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    };
    const auto times = [](const Frame& a, const Frame& b) {
        Frame out;
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 4; ++c) {
                out.m[r][c] = c == 3 ? a.m[r][3] : 0;
                for (int k = 0; k < 3; ++k) out.m[r][c] += a.m[r][k] * b.m[k][c];
            }
        }
        return out;
    };
    core::Mesh3 mesh;
    std::map<std::string, std::uint32_t> materials;             // DEF name -> colour
    std::map<std::string, std::vector<double>> coordinates;     // DEF name -> points
    std::size_t at = 0;
    const auto number = [&](std::size_t i) { return i < words.size() ? core::checkedNumber(std::string(words[i])) : 0.0; };
    const auto isNumber = [&](std::size_t i) { return i < words.size() && !words[i].empty() && (std::isdigit(static_cast<unsigned char>(words[i][0])) || words[i][0] == '-' || words[i][0] == '+' || words[i][0] == '.'); };
    struct Shape {
        std::vector<double> points;
        std::vector<long> faces;
        std::uint32_t colour = 0x9aa0a6;
    };
    // Reads up to the brace that closes what is open now; nodes inside are read in their turn.
    int depth = 0;
    const std::function<void(const Frame&, Shape*)> read = [&](const Frame& frame, Shape* shape) {
        struct Deeper {
            int& depth;
            explicit Deeper(int& d) : depth(d) {
                if (++depth > 200) throw std::runtime_error("The VRML file is damaged: its nodes are nested too deep");
            }
            ~Deeper() { --depth; }
        } const deeper(depth);
        Frame here = frame;
        std::string named;   // the name DEF gave the next node
        while (at < words.size()) {
            const std::string_view word = words[at];
            if (word == "}") {
                ++at;
                return;
            }
            if (word == "DEF" && at + 1 < words.size()) {
                named = std::string(words[at + 1]);
                at += 2;
            } else if (word == "USE" && at + 1 < words.size()) {
                const std::string used(words[at + 1]);
                if (shape && materials.count(used)) shape->colour = materials[used];
                if (shape && coordinates.count(used)) shape->points = coordinates[used];
                at += 2;
            } else if (word == "Transform" && at + 1 < words.size() && words[at + 1] == "{") {
                // Its own fields first: move, turn, scale - they may stand anywhere before or after its children.
                Frame move, turn, grow;
                int depth = 0;
                for (std::size_t i = at + 1; i < words.size(); ++i) {
                    if (words[i] == "{" || words[i] == "[") ++depth;
                    if (words[i] == "}" || words[i] == "]") {
                        if (--depth == 0) break;
                    }
                    if (depth != 1) continue;
                    if (words[i] == "translation") for (int k = 0; k < 3; ++k) move.m[k][3] = number(i + 1 + static_cast<std::size_t>(k));
                    if (words[i] == "scale") for (int k = 0; k < 3; ++k) grow.m[k][k] = number(i + 1 + static_cast<std::size_t>(k));
                    if (words[i] == "rotation") {
                        double x = number(i + 1), y = number(i + 2), z = number(i + 3);
                        const double angle = number(i + 4), size = std::sqrt(x * x + y * y + z * z);
                        if (size <= 0) continue;
                        x /= size, y /= size, z /= size;
                        const double c = std::cos(angle), s = std::sin(angle), t = 1 - c;
                        const double m[3][3] = {{t * x * x + c, t * x * y - s * z, t * x * z + s * y}, {t * x * y + s * z, t * y * y + c, t * y * z - s * x}, {t * x * z - s * y, t * y * z + s * x, t * z * z + c}};
                        for (int r = 0; r < 3; ++r) for (int k = 0; k < 3; ++k) turn.m[r][k] = m[r][k];
                    }
                }
                at += 2;
                read(times(times(times(here, move), turn), grow), nullptr);
            } else if (word == "Shape" && at + 1 < words.size() && words[at + 1] == "{") {
                at += 2;
                Shape made;
                read(here, &made);
                // Faces of any number of corners, as fans.
                std::vector<long> face;
                const auto corner = [&](long index) {
                    const std::size_t p = static_cast<std::size_t>(index) * 3;
                    for (int r = 0; r < 3; ++r) {
                        const double v = here.m[r][0] * made.points[p] + here.m[r][1] * made.points[p + 1] + here.m[r][2] * made.points[p + 2] + here.m[r][3];
                        mesh.vertices.push_back(static_cast<float>(v * 2.54));   // KiCad's unit for models is a tenth of an inch
                    }
                };
                made.faces.push_back(-1);
                for (const long index : made.faces) {
                    if (index >= 0) {
                        if (static_cast<std::size_t>(index) * 3 + 2 < made.points.size()) face.push_back(index);
                        continue;
                    }
                    for (std::size_t k = 2; k < face.size(); ++k) {
                        corner(face[0]), corner(face[k - 1]), corner(face[k]);
                        mesh.colours.push_back(made.colour);
                    }
                    face.clear();
                }
            } else if (word == "Material" && at + 1 < words.size() && words[at + 1] == "{") {
                at += 2;
                double colour[3] = {0.8, 0.8, 0.8};
                for (; at < words.size() && words[at] != "}"; ++at) {
                    if (words[at] == "diffuseColor") for (std::size_t k = 0; k < 3; ++k) colour[k] = std::clamp(number(at + 1 + k), 0.0, 1.0);
                }
                ++at;
                std::uint32_t rgb = 0;
                for (const double part : colour) rgb = rgb << 8 | static_cast<std::uint32_t>(std::lround(part * 255));
                if (!named.empty()) materials[named] = rgb;
                if (shape) shape->colour = rgb;
                named.clear();
            } else if (word == "point" && at + 1 < words.size() && words[at + 1] == "[") {
                std::vector<double> points;
                for (at += 2; at < words.size() && words[at] != "]"; ++at) points.push_back(number(at));
                ++at;
                if (shape) shape->points = points;
                if (!named.empty()) coordinates[named] = std::move(points);
                named.clear();
            } else if (word == "coordIndex" && at + 1 < words.size() && words[at + 1] == "[") {
                for (at += 2; at < words.size() && words[at] != "]"; ++at) {
                    if (shape && isNumber(at)) shape->faces.push_back(std::strtol(std::string(words[at]).c_str(), nullptr, 10));
                }
                ++at;
            } else if (word == "Coordinate" && at + 1 < words.size() && words[at + 1] == "{") {
                // Its points get the name the node was given.
                at += 2;
                while (at < words.size() && words[at] != "point" && words[at] != "}") ++at;
                if (at + 1 < words.size() && words[at] == "point") {
                    std::vector<double> points;
                    for (at += words[at + 1] == "[" ? 2 : 1; at < words.size() && words[at] != "]" && words[at] != "}"; ++at) points.push_back(number(at));
                    if (at < words.size() && words[at] == "]") ++at;
                    if (shape) shape->points = points;
                    if (!named.empty()) coordinates[named] = std::move(points);
                }
                while (at < words.size() && words[at] != "}") ++at;
                ++at;
                named.clear();
            } else if (word == "{") {
                ++at;
                read(here, shape);   // a node this reader does not know, or knows only the inside of
            } else {
                ++at;
            }
        }
    };
    while (at < words.size()) read(Frame{}, nullptr);
    return core::finishMesh(std::move(mesh));
}

}  // namespace ctrlboard::step
