#pragma once

#include <map>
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

// ---- several runs: a part swept through values, or Monte Carlo ---------------------------------------

// One run of several: the values its parts get instead of their own (by reference, as SPICE reads them) and
// what it is called on the curves ("R1=4.7k", "#3").
struct SimRun {
    std::string label;
    std::map<std::string, std::string> values;
};
// The schematic with these parts given these values, on whatever sheet they are.
core::Schematic withValues(const core::Schematic& schematic, const std::map<std::string, std::string>& values);
// A part swept from start to stop: by step (linear), or `perDecade` points in each decade (step not used).
// Throws std::invalid_argument when it would not end or makes more than 200 runs.
std::vector<SimRun> parameterSweep(const std::string& reference, double start, double stop, double step, int perDecade = 0);
// Monte Carlo: every resistor, capacitor and inductor with a value takes a value within its tolerance (its
// field "tolerance": "1%" or "0.01"; else `tolerance`, a share, 0.05 = 5 %), evenly spread or as a normal
// spread with 3 sigma at the tolerance (cut there). The first run is the nominal one. The same seed gives the
// same values on every system.
std::vector<SimRun> monteCarlo(const core::Schematic& schematic, int runs, double tolerance, unsigned seed, bool gaussian = false);
// Runs one simulation for each run, and puts them together: every probe of every run a variable of its own
// named "<probe> [<label>]", on the sweep of the first run (the others taken onto it in a straight line between
// their points, as a transient one has steps of its own). The error of the first run that failed, if any.
SimResult runSimulations(const core::Schematic& schematic, const SimAnalysis& analysis, const std::vector<std::string>& probes,
                         const std::vector<SimRun>& runs, const std::string& ngspice = {}, const std::string& title = {});
SimResult mergeRuns(const std::vector<SimResult>& results, const std::vector<std::string>& labels);

// ---- models of common parts -----------------------------------------------------------------------------

// A SPICE model the program knows: diodes, LEDs, Zener diodes, transistors, MOSFETs and an ideal op-amp.
// `prefix` is the letter its part's reference starts with (D, Q, M, X); `text` the .model or .subckt that
// goes into the netlist (field spice_lib); `model` what goes in the part's line (field spice_model);
// `pins` the order of the pins (field spice_pins) when it is not by number, as for a subcircuit.
struct SpiceLibraryModel {
    std::string name, kind, prefix, model, text, pins, note;
    std::string rating = {};   // its limits in figures only, the same in every language: "40 V, 200 mA"
};
const std::vector<SpiceLibraryModel>& spiceLibrary();
const SpiceLibraryModel* findSpiceModel(const std::string& name);
// Gives a part the model: its fields spice_model and spice_lib (and spice_pins when the model has them).
void useSpiceModel(core::SchSymbol& symbol, const SpiceLibraryModel& model);

}  // namespace ctrlboard::io
