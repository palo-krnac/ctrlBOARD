#pragma once

// The currents in the copper of a supply and the heat of the board: how much voltage is lost on the way from the
// source to every part, where the copper is too narrow, and how warm the board and its parts get. Direct current and
// a steady state. The copper is taken as it is drawn: tracks by their length and width, pours as a sheet cut into
// small squares, vias and pads by their plated holes.

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"

namespace ctrlboard::core {

struct FlowOptions {
    double platingMm = 0.02;                // copper on the walls of the holes
    int mostCells = 120'000;                // of the pours of one net: more is finer and slower
    // The temperature of the copper at a place (nm) of a layer; none: 20 degrees everywhere.
    std::function<double(Vec2, int)> temperature;
};

// A net current goes into or out of at some places.
struct FlowPort {
    std::string at;            // "U3" or "J1.2"
    double amperes = 0;        // out of the net at this place (a load of a supply); negative: into it
    bool fixed = false;        // held at `volts`: a source; its current is worked out
    double volts = 0;
};

struct NetFlow {
    std::string net;
    double nominal = 0;        // the voltage it is meant to have
    struct Pad {
        int footprint = 0, pad = 0;
        double volts = 0;
        double amperes = 0;    // out of the copper into the pad (or the other way, negative), for a port of one pad
    };
    std::vector<Pad> pads;     // those the copper joins to a source
    struct Port {
        std::string at;
        double volts = 0, amperes = 0;
    };
    std::vector<Port> ports;
    struct Piece {             // of a track, between two places where something meets it
        int track = 0;
        Point a, b;
        std::vector<Point> points;   // the way between them, more than two for an arc
        double fromVolts = 0, toVolts = 0;
        double amperes = 0;    // without sign
        double density = 0;    // A/mm2
        double rise = 0;       // by IPC-2221, K
    };
    std::vector<Piece> pieces;
    struct Hole {
        int via = 0;
        double amperes = 0;    // the most between two of its layers
        double rise = 0;
    };
    std::vector<Hole> vias;
    // The pours of a layer, square by square.
    struct Sheet {
        int layer = 0;
        Point corner;          // lower left
        double cell = 0;       // nm
        int columns = 0, rows = 0;
        std::vector<float> volts;      // NaN: no copper, or not joined to a source
        std::vector<float> density;    // A/mm2
        std::size_t at(int column, int row) const { return static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(column); }
    };
    std::vector<Sheet> sheets;
    double watts = 0;                              // lost in the copper
    struct Warmth { Vec2 at; int layer = 0; double watts = 0; };
    std::vector<Warmth> warmth;                    // where
    std::vector<std::string> unreached;            // places the copper does not join to a source
    std::vector<std::string> unknown;              // places that are no pad of this net
    double lowest() const;                         // of the ports
    double highest() const;
};
NetFlow solveNet(const Board& board, const std::string& net, const std::vector<FlowPort>& ports, const FlowOptions& options = {});

// ---- heat ------------------------------------------------------------------------------------------

struct HeatSource {
    Vec2 at;
    int layer = 0;
    double watts = 0;
};
// A part: its heat goes into the board by the pads it finds the easiest way through, not evenly.
struct HeatBody {
    double watts = 0;
    struct Foot {
        Vec2 at;
        int layer = 0;
        double conductance = 0;   // from the inside of the part to the board there, W/K
    };
    std::vector<Foot> feet;
};
struct BoardHeat {
    Point corner;
    double cell = 0;           // nm
    int columns = 0, rows = 0, layers = 0;
    std::vector<float> celsius;                    // layer by layer, row by row; NaN outside the board
    float at(int column, int row, int layer) const {
        return celsius[(static_cast<std::size_t>(layer) * static_cast<std::size_t>(rows) + static_cast<std::size_t>(row)) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(column)];
    }
    double celsiusAt(Vec2 place, int layer) const;   // of the nearest square of the board
    double hottest = 0;
    Point hottestAt;
    int hottestLayer = 0;
    double watts = 0;          // that go in; the same goes out to the air
    double toAir = 0;
};
// The heat spreads through the copper of all layers, through the board and the vias, and leaves both faces by
// moving air and by radiation. Sources on places outside the board count at the nearest place on it.
BoardHeat solveHeat(const Board& board, const std::vector<HeatSource>& sources, const BoardCooling& cooling, double platingMm = 0.02,
                    const std::vector<HeatBody>& bodies = {});

// ---- the whole board ------------------------------------------------------------------------------------

struct PowerLimits {
    double dropPercent = 3;    // of the voltage of the rail, there and back together
    double trackRise = 20;     // K, by IPC-2221
    double viaRise = 20;
};
struct PowerFinding {
    enum class Kind { Drop, Track, Via, Hot, Unreached, Unknown, NoSource, NoReturn };
    Kind kind = Kind::Drop;
    std::string where;         // "U3", "track 5", "via 2"
    std::string net;
    double value = 0, limit = 0;
    Point at;
    int layer = 0;
    std::string message;       // in English
    double wantedWidth = 0;    // of a track, mm: what would do; of a via: how many
    double width = 0, amperes = 0, volts = 0;   // of the track (mm); what it carries; what arrives at a load
};
struct PowerReport {
    std::vector<NetFlow> flows;                    // the supplies, then the nets back
    struct Load {
        std::string at, net;
        double amperes = 0, volts = 0;             // volts between its supply and its return
        double dropSupply = 0, dropReturn = 0;
    };
    std::vector<Load> loads;
    BoardHeat heat;
    struct Part {
        std::string reference;
        double watts = 0, board = 0, junction = 0;   // degrees; junction is `board` when its theta is not known
        bool given = false;                          // the watts were given, not worked out from the rails
    };
    std::vector<Part> parts;
    double copperWatts = 0;
    std::vector<PowerFinding> findings;              // the worst first
};
// The heat of the parts by the rails: a load takes voltage times current; a part that is itself the source of a rail
// (a regulator) keeps what it does not pass on. Connectors keep nothing: what they feed is elsewhere.
std::map<std::string, double> wattsByRails(const Board& board);
// The supplies a board seems to have, by the names of its nets (+5V, 3V3, VBUS, 12V...): their voltage, the net back
// (GND), the part they come from (a connector, or a part that also is on a supply of a higher voltage) and the parts on
// them. The currents are not known: they are 0. Nets that have a rail already are left out.
std::vector<PowerRail> guessRails(const Board& board);
// The voltage a net name tells: "+3V3", "3.3V", "5V_USB", "VBUS", "12V"; 0 when it tells none.
double voltageOfName(const std::string& net);

PowerReport analysePower(const Board& board, const PowerLimits& limits = {}, const FlowOptions& options = {});

}  // namespace ctrlboard::core
