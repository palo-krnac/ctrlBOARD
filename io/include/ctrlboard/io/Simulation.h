#pragma once

#include <string>
#include <vector>

#include "ctrlboard/core/Schematic.h"

namespace ctrlboard::io {

// A simulation of the schematic with ngspice: what to work out, what to look at, and what came out.
struct SimAnalysis {
    // Op: the voltages at rest. Dc: a source swept from start to stop by step. Ac: the answer to small signals
    // from start to stop hertz, `points` per decade. Tran: the course in time, every step seconds up to stop.
    enum class Kind { Op, Dc, Ac, Tran };
    Kind kind = Kind::Op;
    std::string source;   // Dc: the name of the source swept (V1)
    double start = 0, stop = 0, step = 0;
    int points = 10;
};

// The name a net has in the netlist ("0" for ground; others with what SPICE cannot read changed to '_'),
// and the nets of the schematic by those names, ground left out, in order.
std::string spiceNode(const std::string& net);
std::vector<std::string> spiceNodes(const core::Schematic& schematic);

// The netlist with what ngspice is to do: the analysis, and the results written as an ASCII raw file to
// `rawPath` (a name without spaces). A probe is a node ("OUT": its voltage) or anything ngspice can write ("i(V1)"); no probe: all.
std::string simulationDeck(const core::Schematic& schematic, const SimAnalysis& analysis, const std::vector<std::string>& probes,
                           const std::string& rawPath, const std::string& title = {});

// What a simulation gave: the sweep (time, frequency, the swept voltage; none for an operating point) in
// column 0 and each probe after it. Complex values (AC) have their imaginary parts in `imag`.
struct SimResult {
    std::string plot;                 // "Transient Analysis", "AC Analysis" ...
    bool complex = false;
    std::vector<std::string> names;   // "time", "v(out)" ...
    std::vector<std::vector<double>> real, imag;   // [variable][point]
    std::string error;                // empty when it went well
    std::string log;                  // what ngspice said
    std::size_t points() const { return real.empty() ? 0 : real.front().size(); }
};
SimResult parseSpiceRaw(const std::string& text);

// A number as SPICE writes it: "1u", "10k", "2.2meg", "100n", "1e-3", "5V" (letters after a suffix are
// let be). False for text that is no number.
bool spiceNumber(const std::string& text, double& value);

// Where ngspice is: on the PATH, or in its usual places on Windows; empty when not found.
std::string findNgspice();
// Runs ngspice on the deck in batch mode, in a folder of its own and reads what it wrote. `ngspice` empty: findNgspice().
SimResult runSimulation(const core::Schematic& schematic, const SimAnalysis& analysis, const std::vector<std::string>& probes,
                        const std::string& ngspice = {}, const std::string& title = {});

}  // namespace ctrlboard::io
