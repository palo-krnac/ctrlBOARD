#pragma once

// The currents and the heat of a board as colours: what the window lays over the board, and a picture of it.

#include <cstdint>
#include <string>
#include <vector>

#include "ctrlboard/core/PowerFlow.h"
#include "ctrlboard/io/View3d.h"

namespace ctrlboard::io {

enum class PowerView { Drop, Density, Temperature };

struct PowerMap {
    struct Grid {
        int layer = 0;
        core::Point corner;                  // lower left
        double cell = 0;                     // nm
        int columns = 0, rows = 0;           // rows upwards
        std::vector<std::uint32_t> colours;  // 0xAARRGGBB, 0: nothing there
        std::vector<float> values;           // in the unit of the map
    };
    struct Stroke {
        int layer = 0;
        std::vector<core::Point> points;
        core::Coord width = 0;
        std::uint32_t colour = 0;
        float value = 0;
    };
    struct Dot {
        core::Point at;
        core::Coord diameter = 0;
        std::uint32_t colour = 0;
        float value = 0;
    };
    std::vector<Grid> grids;
    std::vector<Stroke> strokes;
    std::vector<Dot> dots;
    PowerView view = PowerView::Drop;
    double low = 0, high = 1;                // of the colours: mV, A/mm2 or degrees Celsius
};

// The value under a place of a layer; false where there is none.
bool powerValueAt(const PowerMap& map, core::Point place, int layer, double& value);
// From blue over green and yellow to red.
std::uint32_t powerColour(double share);
// `net` empty: all of them. `layer` is of the temperature (the copper layer), -1 for the front.
PowerMap powerMap(const core::Board& board, const core::PowerReport& report, PowerView view, const std::string& net = {}, int layer = -1);
// The board from above with the map on it, `width` points wide. `layer` -1: all layers, the front on top.
Frame powerPicture(const core::Board& board, const PowerMap& map, int width, int layer = -1);
// Everything in the report as a table: supplies, loads, parts, findings.
std::string powerCsv(const core::Board& board, const core::PowerReport& report);

}  // namespace ctrlboard::io
