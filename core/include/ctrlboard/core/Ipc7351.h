#pragma once

// Land patterns by IPC-7351B: the size and place of the pads follow from the dimensions of the
// package and their tolerances, the solder fillets the standard asks for at the toe, heel and side
// of each lead, and the tolerances of making the board and placing the part:
//
//   Zmax = Lmin + 2 JT + sqrt(CL^2 + F^2 + P^2)   outer edge to outer edge of opposite pads
//   Gmin = Smax - 2 JH - sqrt(CS^2 + F^2 + P^2)   inner edge to inner edge
//   Xmax = Wmin + 2 JS + sqrt(CW^2 + F^2 + P^2)   pad width
//
// L is the lead span (tip to tip; for chips the body length), S the span between the inner ends of
// the leads, W the lead width, C the tolerance of each, F the board and P the placement tolerance.
// S and its tolerance are worked out from L and the lead length T the way the standard does it: the
// tolerances add as the root of their squares (RMS), not in full. All lengths in millimetres.

#include <string>
#include <vector>

#include "ctrlboard/core/BasicLibrary.h"

namespace ctrlboard::core::ipc {

// Level A, B, C of the standard: most material (wave or hand soldering, rugged), nominal, least (dense).
enum class Density { Most, Nominal, Least };

enum class Lead {
    Chip,          // rectangular end terminations: resistors, capacitors, inductors (0402 and up)
    GullWing,      // SOIC, SOP, TSSOP, QFP
    JLead,         // SOJ, PLCC
    FlatNoLead,    // QFN, DFN, SON: terminations flush with the body
    PullBack,      // QFN, SON whose terminations stop short of the body edge
    Castellated,   // half holes on the edge of a module
    Molded,        // tantalum capacitors and molded bodies with leads bent under (SMA, SOD-123F...)
    Melf,          // cylindrical end caps: MELF, MiniMELF, MicroMELF resistors and diodes
};

// A dimension from the drawing of a package: least and most. A nominal value with a tolerance is
// min = nominal - tolerance, max = nominal + tolerance. Not given = both 0.
struct Dim {
    double min = 0, max = 0;
    bool given() const { return max > 0; }
    double nominal() const { return (min + max) / 2; }
};

// The solder fillets the standard asks for, the courtyard excess around the part and the step the
// results are rounded to.
struct Fillets {
    double toe = 0, heel = 0, side = 0, courtyard = 0.25, round = 0.05;
};
// `pitch` tells fine pitch gull-wings (0.625 mm and less) from the others; `bodyLength` the chips
// smaller than 0603 (1608 metric) from the larger ones.
Fillets fillets(Lead lead, Density density, double pitch = 0, double bodyLength = 0);

struct LandInput {
    Lead lead = Lead::GullWing;
    Density density = Density::Nominal;
    double pitch = 0;
    Dim span;        // L: lead tip to lead tip; chips and no-lead packages: the body length
    Dim width;       // W: lead width; chips: the body (or terminal) width
    Dim length;      // T: lead length, the part of the lead that lies on the pad
    Dim inside;      // S, when the drawing gives it instead of T (chips often do)
    Dim pullBack;    // PullBack: from the body edge to the end of the termination
    double fabrication = 0.1;   // F
    double placement = 0.05;    // P
};

struct Land {
    double z = 0, g = 0, x = 0;   // rounded to the step of the fillets
    double courtyard = 0;         // excess around the land pattern and the body
    double padLength() const { return (z - g) / 2; }
    double span() const { return (z + g) / 2; }   // between the centres of opposite pads
    std::vector<std::string> notes;
};
// Throws std::invalid_argument when a dimension is missing or makes no sense.
Land land(const LandInput& input);

// A whole package: the land pattern with everything around it, and its name the way IPC-7351
// names it (SOIC127P600X175-8N, QFN50P500X500X100-33N, RESC2012X65N...).
enum class Family {
    Resistor, Capacitor, Inductor, Diode,          // chips: RESC, CAPC, INDC, DIOC
    TantalumCapacitor,                             // CAPMP
    MelfResistor, MelfDiode,                       // cylindrical end caps: RESMELF, DIOMELF (span = body length, width = diameter, length = end cap)
    Soic, Sop, Qfp,                                 // gull-wing
    Soj, Plcc,                                      // J-lead
    Son, Qfn,                                       // no-lead
    Sot,                                            // SOT-23, SOT-223...: gull-wing rows of unlike sides
    Sod,                                            // SOD-123, SOD-323, SOD-523: two gull-wing leads (span, body width)
    Dpak,                                           // TO-252 (DPAK), TO-263 (D2PAK): leads on one side, the heat tab on the other
    Bga,                                            // ball grid
};
struct Package {
    Family family = Family::Soic;
    Density density = Density::Nominal;
    int pins = 8;                // pads of the leads, without the one under the body
    int pinsAcross = 0;          // QFP, QFN, PLCC with unlike sides: pads on the bottom and the top side each; 0 = a quarter
    double pitch = 1.27;
    Dim span;                    // lead span along X (chips: body length)
    Dim spanY;                   // four sides: lead span along Y; not given = as along X
    Dim width;                   // lead width (chips: body width)
    Dim length;                  // lead length
    Dim inside;                  // instead of the lead length
    Dim pullBack;                // no-lead packages with pulled back terminations
    double bodyX = 0, bodyY = 0; // nominal body size; chips: 0 = from span and width
    double height = 0;           // most height, for the name; 0 = left out of the name
    double thermalX = 0, thermalY = 0;   // the pad under the body (most size of the exposed pad), 0 = none
    double fabrication = 0.1, placement = 0.05;
    // Two rows of unlike sides (SOT-23, SOT-223): places of the pattern without a pad, counted as the
    // pattern numbers them (1 at the top left, down the left side, up the right one); how many places
    // stand in the right row (-1 = half); the lead width of the right row when it differs (the tab).
    std::vector<int> skip;
    int secondRow = -1;
    Dim secondWidth;
    // DPAK, D2PAK: the heat tab, how long it lies on the pad (from its outer end in under the body, E1 or L3
    // + the visible part); its width is `secondWidth`. The leads are `pins` places in the left row, the
    // middle ones that are cut off left out by `skip`.
    Dim tabLength;
    // Pads with rounded corners, as IPC-7351C asks of new land patterns: a radius of a quarter of the
    // shorter side, 0.25 mm at most. Off: sharp corners, as IPC-7351B draws them.
    bool rounded = false;
    // BGA: `pins` places in rows of `columns` balls (0 = square), `ball` the nominal ball diameter,
    // collapsing balls (the usual ones) or not.
    int columns = 0;
    double ball = 0;
    bool collapsing = true;
};
// The land of a ball by IPC-7351B tables 14-5 and 14-6: the most size of the land variation, as
// section 14.4.2 asks. A ball between two rows of the table takes the row of the smaller one.
// `note` gets a line when the ball is not a row of the table. Throws outside the table.
double bgaLand(double ball, bool collapsing, std::string* note = nullptr);
// Packages of the standard outlines (JEDEC MS-012, MS-013, MO-153, MO-187, MO-178, TO-236, TO-261 and the usual
// SOD sizes) with the least and most values of their drawings, to start from instead of copying a drawing.
// The datasheet of the part still has the last word.
struct StandardPackage {
    std::string name;      // "SOIC-8 (MS-012 AA)"
    Package package;
};
const std::vector<StandardPackage>& standardPackages();
Lead leadOf(Family family);
std::string ipcName(const Package& package);
// The footprint spec with the IPC land pattern; `lands` gets the land along X (and along Y for
// four sides) when given. Throws std::invalid_argument like `land`.
PackageSpec ipcPackage(const Package& package, std::vector<Land>* lands = nullptr);

}  // namespace ctrlboard::core::ipc
