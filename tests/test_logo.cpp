// Pictures as shapes on the board.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Geometry.h"
#include "ctrlboard/core/Logo.h"
#include "ctrlboard/io/View3d.h"

using namespace ctrlboard;
using namespace ctrlboard::core;

namespace {

double areaOf(const std::vector<std::vector<Point>>& shapes) {
    double all = 0;
    for (const auto& ring : shapes) {
        double twice = 0;
        for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) twice += toMm(ring[j].x) * toMm(ring[i].y) - toMm(ring[i].x) * toMm(ring[j].y);
        all += std::abs(twice) / 2;
    }
    return all;
}
bool drawnAt(const std::vector<std::vector<Point>>& shapes, double x, double y) {
    return std::any_of(shapes.begin(), shapes.end(), [&](const auto& ring) { return insidePolygon({x * 1e6, y * 1e6}, ring); });
}
std::string svg(const std::string& inside) { return "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" height=\"50\" viewBox=\"0 0 100 50\">" + inside + "</svg>"; }

}  // namespace

TEST_CASE("An SVG becomes shapes of the right size, with its holes") {
    // A ring and a bar; y goes down in the picture and up on the board.
    const Logo logo = traceLogo(svg("<circle cx=\"25\" cy=\"25\" r=\"20\" fill=\"black\"/><circle cx=\"25\" cy=\"25\" r=\"10\" fill=\"white\"/><rect x=\"60\" y=\"5\" width=\"35\" height=\"10\"/>"), {});
    REQUIRE(logo.error.empty());
    REQUIRE(std::abs(toMm(logo.width) - 20) < 0.001);
    // Drawn from x 5 to 95 and y 5 to 45: 90 units are 20 mm.
    const double unit = 20.0 / 90;
    REQUIRE(std::abs(toMm(logo.height) - 40 * unit) < 0.03);
    REQUIRE(std::abs(areaOf(logo.shapes) - (3.14159265 * 300 + 350) * unit * unit) < 0.15);
    const auto at = [&](double x, double y) { return drawnAt(logo.shapes, (x - 50) * unit, (25 - y) * unit); };
    REQUIRE_FALSE(at(25, 25));
    REQUIRE(at(25, 10));
    REQUIRE(at(80, 10));
    REQUIRE_FALSE(at(80, 40));
    REQUIRE(logo.tooThin == 0);
    // Few corners: a circle of 9 mm needs no thousands.
    std::size_t corners = 0;
    for (const auto& shape : logo.shapes) corners += shape.size();
    REQUIRE(corners < 400);
}

TEST_CASE("A picture of points: what is printed, thin lines, what cannot be read") {
    io::Frame frame;
    frame.width = 200, frame.height = 100;
    frame.rgb.assign(200 * 100 * 3, 255);
    const auto fill = [&](int x0, int y0, int x1, int y1, unsigned char value) {
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) for (int c = 0; c < 3; ++c) frame.rgb[static_cast<std::size_t>((y * 200 + x) * 3 + c)] = value;
    };
    fill(20, 20, 120, 80, 0);
    fill(150, 20, 151, 80, 0);   // a line one point wide
    const std::string png = io::encodePng(frame);
    LogoOptions options;
    options.width = fromMm(13.1);   // 131 points: 0.1 mm each
    const Logo logo = traceLogo(png, options);
    REQUIRE(logo.error.empty());
    REQUIRE(std::abs(areaOf(logo.shapes) - (60 + 0.6)) < 0.8);
    REQUIRE(logo.tooThin > 0.004);
    REQUIRE(logo.tooThin < 0.03);
    // The other way round: the ground.
    options.ink = LogoOptions::Ink::Light;
    options.width = fromMm(20);
    const Logo ground = traceLogo(png, options);
    REQUIRE(std::abs(areaOf(ground.shapes) - (200 - 60.6)) < 1.5);
    // Grey is printed or not by the threshold.
    fill(20, 20, 120, 80, 150);
    fill(150, 20, 151, 80, 255);
    options.ink = LogoOptions::Ink::Dark;
    REQUIRE_FALSE(traceLogo(io::encodePng(frame), options).error.empty());
    options.threshold = 0.3;
    REQUIRE(traceLogo(io::encodePng(frame), options).error.empty());

    REQUIRE_FALSE(traceLogo("", {}).error.empty());
    REQUIRE_FALSE(traceLogo("no picture at all", {}).error.empty());
    REQUIRE_FALSE(traceLogo(png.substr(0, png.size() / 2), {}).error.empty());
    REQUIRE_FALSE(traceLogo(svg("<text x=\"5\" y=\"20\">inovaea</text>"), {}).error.empty());
    const Logo letters = traceLogo(svg("<rect x=\"10\" y=\"10\" width=\"30\" height=\"10\"/><text x=\"5\" y=\"20\">inovaea</text>"), {});
    REQUIRE(letters.error.empty());
    REQUIRE(letters.hasText);
    // White shapes on a transparent ground are meant to be seen.
    REQUIRE(traceLogo(svg("<rect x=\"10\" y=\"10\" width=\"30\" height=\"10\" fill=\"white\"/>"), {}).error.empty());
}

TEST_CASE("Outlines of random points close and cover what they are drawn from") {
    // Every way four points can lie, saddles too.
    unsigned state = 12345;
    io::Frame frame;
    frame.width = frame.height = 60;
    frame.rgb.assign(60 * 60 * 3, 255);
    double dark = 0;
    for (int y = 0; y < 60; ++y) for (int x = 0; x < 60; ++x) {
        state = state * 1664525u + 1013904223u;
        if ((state >> 20) % 2 == 0) continue;
        for (int c = 0; c < 3; ++c) frame.rgb[static_cast<std::size_t>((y * 60 + x) * 3 + c)] = 0;
        dark += 1;
    }
    LogoOptions options;
    options.width = fromMm(60), options.trim = false;
    const Logo logo = traceLogo(io::encodePng(frame), options);
    REQUIRE(logo.error.empty());
    REQUIRE(std::abs(areaOf(logo.shapes) / dark - 1) < 0.12);
}

TEST_CASE("A logo on the board is one group, on the back it reads from there") {
    Board board;
    board.setRectangularOutline(fromMm(50), fromMm(30));
    // An L: the foot goes to the right.
    const Logo logo = traceLogo(svg("<path d=\"M10 5h10v30h20v10h-30z\"/>"), {});
    REQUIRE(addLogo(board, logo, DrawLayer::Silkscreen, false, {fromMm(25), fromMm(15)}) == 0);
    const std::size_t front = board.drawings.size();
    const auto shapesOf = [&](std::size_t from) {
        std::vector<std::vector<Point>> shapes;
        for (std::size_t i = from; i < board.drawings.size(); ++i) shapes.push_back(board.drawings[i].points);
        return shapes;
    };
    REQUIRE(drawnAt(shapesOf(0), 32, 8));
    REQUIRE_FALSE(drawnAt(shapesOf(0), 32, 22));
    REQUIRE(addLogo(board, logo, DrawLayer::Silkscreen, true, {fromMm(25), fromMm(15)}) == static_cast<int>(front));
    REQUIRE(drawnAt(shapesOf(0), 18, 22));
    REQUIRE(drawnAt(shapesOf(front), 32, 22));
    REQUIRE_FALSE(drawnAt(shapesOf(front), 18, 22));
    for (const FootprintGraphic& drawing : board.drawings) REQUIRE(drawing.filled);
}
