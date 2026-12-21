#include "ctrlboard/core/Ipc7351.h"

#include <tuple>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <stdexcept>

namespace ctrlboard::core::ipc {

namespace {

// A dimension with the tolerance the standard works with: the full one (max - min) and the one of
// the root of the squares (RMS) of the tolerances it was made from. A dimension measured on its own
// has both alike; one worked out from others has a smaller RMS tolerance, and its least and most
// values for the equations move inwards by half the difference.
struct Tol {
    double min = 0, max = 0, rms = 0;
    static Tol of(Dim d) { return {d.min, d.max, d.max - d.min}; }
    double tol() const { return max - min; }
    double minRms() const { return min + (tol() - rms) / 2; }
    double maxRms() const { return max - (tol() - rms) / 2; }
};
Tol minus(Tol a, Tol b) {
    return {a.min - b.max, a.max - b.min, std::sqrt(a.rms * a.rms + b.rms * b.rms)};
}
// Two leads of the same tolerance, independent of each other: the tolerance grows with the root of two.
Tol twice(Tol a) { return {2 * a.min, 2 * a.max, a.rms * std::sqrt(2.0)}; }

double roundTo(double value, double step) { return std::round(value / step) * step; }

void check(Dim d, const char* what, bool needed = true) {
    if (!d.given()) {
        if (needed) throw std::invalid_argument(std::string("the ") + what + " is missing");
        return;
    }
    if (d.min < 0 || d.min > d.max) throw std::invalid_argument(std::string("the least ") + what + " must be between 0 and the most one");
}

struct Row { double least, nominal, most; };
double pick(Density density, Row row) {
    return density == Density::Most ? row.most : density == Density::Least ? row.least : row.nominal;
}

}  // namespace

Fillets fillets(Lead lead, Density density, double pitch, double bodyLength) {
    Fillets f;
    f.courtyard = pick(density, {0.1, 0.25, 0.5});
    switch (lead) {
        case Lead::Chip:
            if (bodyLength > 0 && bodyLength < 1.4) {   // smaller than 0603 (1608 metric)
                f.toe = pick(density, {0.1, 0.2, 0.3});
                f.heel = 0;
                f.side = pick(density, {-0.05, 0, 0.05});
                f.courtyard = pick(density, {0.1, 0.15, 0.2});
                f.round = 0.02;
            } else {
                f.toe = pick(density, {0.15, 0.35, 0.55});
                f.heel = 0;
                f.side = pick(density, {-0.05, 0, 0.05});
            }
            break;
        case Lead::GullWing:
            f.toe = pick(density, {0.15, 0.35, 0.55});
            f.heel = pick(density, {0.25, 0.35, 0.45});
            f.side = pitch > 0 && pitch <= 0.625 ? pick(density, {-0.04, -0.02, 0.01}) : pick(density, {0.01, 0.03, 0.05});
            break;
        case Lead::JLead:
            f.toe = pick(density, {-0.1, 0, 0.1});
            f.heel = pick(density, {0.15, 0.35, 0.55});
            f.side = pick(density, {0.01, 0.03, 0.05});
            break;
        case Lead::FlatNoLead:
            f.toe = pick(density, {0.2, 0.3, 0.4});
            f.heel = 0;
            f.side = -0.04;
            break;
        case Lead::PullBack:
            f.toe = f.heel = f.side = pick(density, {-0.05, 0, 0.05});
            break;
        case Lead::Castellated:
            // The standard names the outer fillet of a castellation its heel; here it is the toe,
            // the one that points away from the part, as for every other lead.
            f.toe = pick(density, {0.45, 0.55, 0.65});
            f.heel = pick(density, {0.05, 0.15, 0.25});
            f.side = pick(density, {-0.15, -0.05, 0.05});
            break;
        case Lead::Melf:
            // IPC-7351B table 3-9, cylindrical end caps.
            f.toe = pick(density, {0.2, 0.4, 0.6});
            f.heel = pick(density, {0.02, 0.1, 0.2});
            f.side = pick(density, {0.01, 0.05, 0.1});
            break;
        case Lead::Molded:
            f.toe = pick(density, {0.07, 0.15, 0.25});
            f.heel = pick(density, {0.2, 0.5, 0.8});
            f.side = pick(density, {-0.1, -0.05, 0.01});
            break;
    }
    return f;
}

Land land(const LandInput& in) {
    check(in.span, "lead span");
    check(in.width, "lead width");
    if (in.inside.given()) {
        check(in.inside, "span between the leads");
    } else {
        check(in.length, "lead length");
    }
    if (in.pullBack.given()) check(in.pullBack, "pull back");
    if (in.fabrication < 0 || in.placement < 0) throw std::invalid_argument("the tolerances of the board and the placement must not be negative");
    const Fillets f = fillets(in.lead, in.density, in.pitch, in.span.nominal());
    const double fp = in.fabrication * in.fabrication + in.placement * in.placement;

    // The lead tips: the span, or for terminations pulled back from the body edge, the body less both.
    Tol outside = Tol::of(in.span);
    if (in.lead == Lead::PullBack && in.pullBack.given()) outside = minus(outside, twice(Tol::of(in.pullBack)));
    const Tol width = Tol::of(in.width);
    const Tol inside = in.inside.given() ? Tol::of(in.inside) : minus(outside, twice(Tol::of(in.length)));
    if (inside.max <= 0) throw std::invalid_argument("the leads are longer than half the span");

    Land result;
    result.z = roundTo(outside.minRms() + 2 * f.toe + std::sqrt(outside.rms * outside.rms + fp), f.round);
    result.g = roundTo(inside.maxRms() - 2 * f.heel - std::sqrt(inside.rms * inside.rms + fp), f.round);
    result.x = roundTo(width.minRms() + 2 * f.side + std::sqrt(width.rms * width.rms + fp), f.round);
    result.courtyard = f.courtyard;
    if (result.g < 0) {
        result.g = 0;
        result.notes.push_back("the pads would overlap: their inner ends meet in the middle");
    }
    if (result.z <= result.g || result.x <= 0) throw std::invalid_argument("the dimensions give no pad");
    if (in.pitch > 0 && result.x >= in.pitch) throw std::invalid_argument("the pads would be wider than the pitch");
    if (in.pitch > 0 && in.pitch - result.x < 0.15) {
        result.notes.push_back("less than 0.15 mm of copper between neighbouring pads: check it against the board maker's rules");
    }
    return result;
}

double bgaLand(double ball, bool collapsing, std::string* note) {
    // Nominal ball, land nominal, land most.
    struct Row { double ball, nominal, most; };
    static const Row collapsingRows[] = {
        {0.15, 0.13, 0.15}, {0.17, 0.15, 0.18}, {0.20, 0.17, 0.20}, {0.25, 0.20, 0.20}, {0.30, 0.25, 0.25},
        {0.35, 0.28, 0.33}, {0.40, 0.30, 0.35}, {0.45, 0.35, 0.40}, {0.50, 0.40, 0.45}, {0.55, 0.40, 0.50},
        {0.60, 0.45, 0.50}, {0.65, 0.50, 0.55}, {0.75, 0.55, 0.60}};
    static const Row solidRows[] = {
        {0.15, 0.16, 0.19}, {0.17, 0.18, 0.21}, {0.20, 0.21, 0.24}, {0.25, 0.28, 0.33}, {0.30, 0.33, 0.38},
        {0.40, 0.45, 0.50}, {0.45, 0.50, 0.55}, {0.50, 0.55, 0.60}, {0.55, 0.65, 0.70}, {0.60, 0.70, 0.75},
        {0.75, 0.85, 0.90}};
    const Row* rows = collapsing ? collapsingRows : solidRows;
    const std::size_t count = collapsing ? std::size(collapsingRows) : std::size(solidRows);
    if (ball < rows[0].ball - 1e-9) throw std::invalid_argument("balls smaller than 0.15 mm are not in the tables of IPC-7351B: give the land size");
    if (ball > rows[count - 1].ball + 0.1) throw std::invalid_argument("balls larger than 0.85 mm are not in the tables of IPC-7351B: give the land size");
    const Row* row = &rows[0];
    for (std::size_t i = 0; i < count; ++i) {
        if (rows[i].ball <= ball + 1e-9) row = &rows[i];
    }
    if (note && std::abs(row->ball - ball) > 1e-9) {
        char text[160];
        std::snprintf(text, sizeof text, "a ball of %.3g mm is not in the table: the row of %.3g mm was used", ball, row->ball);
        *note = text;
    }
    return row->most;
}

const std::vector<StandardPackage>& standardPackages() {
    static const std::vector<StandardPackage> list = [] {
        std::vector<StandardPackage> made;
        // Gull-wing rows: pins, pitch, span E, lead length L, lead width b, body across E1, body along D, height A.
        const auto rows = [&](const char* name, Family family, int pins, double pitch, Dim span, Dim length, Dim width, Dim across, Dim along, double height) {
            Package p;
            p.family = family;
            p.pins = pins;
            p.pitch = pitch;
            p.span = span;
            p.length = length;
            p.width = width;
            p.bodyX = across.nominal();
            p.bodyY = along.nominal();
            p.height = height;
            made.push_back({name, p});
        };
        // JEDEC MS-012: SOIC 3.9 mm.
        for (const auto& [pins, d, name] : {std::tuple{8, Dim{4.80, 5.00}, "SOIC-8 (MS-012 AA)"}, std::tuple{14, Dim{8.55, 8.75}, "SOIC-14 (MS-012 AB)"},
                                           std::tuple{16, Dim{9.80, 10.00}, "SOIC-16 (MS-012 AC)"}}) {
            rows(name, Family::Soic, pins, 1.27, {5.80, 6.20}, {0.40, 1.27}, {0.31, 0.51}, {3.80, 4.00}, d, 1.75);
        }
        // JEDEC MS-013: SOIC 7.5 mm.
        for (const auto& [pins, d, name] : {std::tuple{16, Dim{10.10, 10.50}, "SOIC-16W (MS-013 AA)"}, std::tuple{20, Dim{12.60, 13.00}, "SOIC-20W (MS-013 AC)"},
                                           std::tuple{24, Dim{15.20, 15.60}, "SOIC-24W (MS-013 AD)"}, std::tuple{28, Dim{17.70, 18.10}, "SOIC-28W (MS-013 AE)"}}) {
            rows(name, Family::Soic, pins, 1.27, {10.00, 10.65}, {0.40, 1.27}, {0.31, 0.51}, {7.40, 7.60}, d, 2.65);
        }
        // JEDEC MO-153: TSSOP 4.4 mm, 0.65 mm pitch.
        for (const auto& [pins, d, name] : {std::tuple{8, Dim{2.90, 3.10}, "TSSOP-8 (MO-153 AA)"}, std::tuple{14, Dim{4.90, 5.10}, "TSSOP-14 (MO-153 AB-1)"},
                                           std::tuple{16, Dim{4.90, 5.10}, "TSSOP-16 (MO-153 AB)"}, std::tuple{20, Dim{6.40, 6.60}, "TSSOP-20 (MO-153 AC)"},
                                           std::tuple{24, Dim{7.70, 7.90}, "TSSOP-24 (MO-153 AD)"}, std::tuple{28, Dim{9.60, 9.80}, "TSSOP-28 (MO-153 AE)"}}) {
            rows(name, Family::Sop, pins, 0.65, {6.20, 6.60}, {0.45, 0.75}, {0.19, 0.30}, {4.30, 4.50}, d, 1.20);
        }
        // JEDEC MO-187: MSOP 3 mm.
        rows("MSOP-8 (MO-187 AA)", Family::Sop, 8, 0.65, {4.75, 5.05}, {0.40, 0.70}, {0.22, 0.38}, {2.90, 3.10}, {2.90, 3.10}, 1.10);
        rows("MSOP-10 (MO-187 BA)", Family::Sop, 10, 0.50, {4.75, 5.05}, {0.40, 0.70}, {0.17, 0.27}, {2.90, 3.10}, {2.90, 3.10}, 1.10);
        // SOT: rows of unlike sides.
        const auto sot = [&](const char* name, int places, std::vector<int> skip, int second, double pitch, Dim span, Dim length, Dim width, Dim across, Dim along,
                             double height, Dim tab) {
            Package p;
            p.family = Family::Sot;
            p.pins = places;
            p.skip = std::move(skip);
            p.secondRow = second;
            p.pitch = pitch;
            p.span = span;
            p.length = length;
            p.width = width;
            p.bodyX = across.nominal();
            p.bodyY = along.nominal();
            p.height = height;
            p.secondWidth = tab;
            made.push_back({name, p});
        };
        sot("SOT-23 (TO-236 AB)", 4, {2}, 1, 0.95, {2.10, 2.64}, {0.30, 0.60}, {0.30, 0.50}, {1.20, 1.40}, {2.80, 3.04}, 1.12, {});
        sot("SOT-23-5 (MO-178 AA)", 6, {5}, -1, 0.95, {2.60, 3.00}, {0.30, 0.60}, {0.30, 0.50}, {1.50, 1.70}, {2.80, 3.00}, 1.45, {});
        sot("SOT-23-6 (MO-178 AB)", 6, {}, -1, 0.95, {2.60, 3.00}, {0.30, 0.60}, {0.30, 0.50}, {1.50, 1.70}, {2.80, 3.00}, 1.45, {});
        sot("SOT-223 (TO-261 AA)", 4, {}, 1, 2.30, {6.70, 7.30}, {0.75, 1.10}, {0.66, 0.84}, {3.30, 3.70}, {6.30, 6.70}, 1.80, {2.90, 3.15});
        // SOD: two leads; span HE, lead length L, lead width b, body width D (and length E across).
        const auto sod = [&](const char* name, Dim span, Dim length, Dim width, Dim bodyWidth, Dim bodyLength, double height) {
            Package p;
            p.family = Family::Sod;
            p.pins = 2;
            p.pitch = 0;
            p.span = span;
            p.length = length;
            p.width = width;
            p.bodyX = bodyLength.nominal();
            p.bodyY = bodyWidth.nominal();
            p.height = height;
            made.push_back({name, p});
        };
        sod("SOD-123", {3.55, 3.85}, {0.25, 0.55}, {0.50, 0.70}, {1.40, 1.80}, {2.55, 2.85}, 1.35);
        sod("SOD-323", {2.30, 2.70}, {0.20, 0.45}, {0.25, 0.40}, {1.15, 1.35}, {1.60, 1.80}, 1.10);
        sod("SOD-523", {1.50, 1.70}, {0.15, 0.35}, {0.25, 0.35}, {0.70, 0.90}, {1.10, 1.30}, 0.70);
        // JEDEC MS-026: LQFP 1.4 mm thick, pins on four sides, the span the same both ways.
        for (const auto& [pins, pitch, body, span, width, name] :
             {std::tuple{32, 0.80, 7.0, Dim{8.80, 9.20}, Dim{0.30, 0.45}, "LQFP-32 7x7 (MS-026 BBA)"},
              std::tuple{48, 0.50, 7.0, Dim{8.80, 9.20}, Dim{0.17, 0.27}, "LQFP-48 7x7 (MS-026 BBC)"},
              std::tuple{64, 0.50, 10.0, Dim{11.80, 12.20}, Dim{0.17, 0.27}, "LQFP-64 10x10 (MS-026 BCD)"},
              std::tuple{100, 0.50, 14.0, Dim{15.80, 16.20}, Dim{0.17, 0.27}, "LQFP-100 14x14 (MS-026 BED)"},
              std::tuple{144, 0.50, 20.0, Dim{21.80, 22.20}, Dim{0.17, 0.27}, "LQFP-144 20x20 (MS-026 BFB)"}}) {
            rows(name, Family::Qfp, pins, pitch, span, {0.45, 0.75}, width, {body, body}, {body, body}, 1.60);
        }
        // JEDEC MO-220: QFN 0.5 mm pitch, 1 mm thick. The exposed pad differs from maker to maker; these are the
        // usual ones, to be checked against the part's data sheet.
        // VQFN is at most 1.00 mm high, WQFN 0.80 mm (MO-220 W); the terminals the same.
        const auto qfn = [&](const std::string& name, int pins, double body, double exposed, double height, Dim pullBack) {
            Package p;
            p.family = Family::Qfn;
            p.pins = pins;
            p.pitch = 0.5;
            p.span = {body - 0.10, body + 0.10};
            p.length = {0.30, 0.50};
            p.width = {0.18, 0.30};
            p.bodyX = p.bodyY = body;
            p.height = height;
            p.thermalX = p.thermalY = exposed;
            p.pullBack = pullBack;
            made.push_back({name, p});
        };
        for (const auto& [pins, body, exposed, size] :
             {std::tuple{16, 3.0, 1.70, "3x3"}, std::tuple{20, 4.0, 2.70, "4x4"}, std::tuple{24, 4.0, 2.70, "4x4"},
              std::tuple{32, 5.0, 3.45, "5x5"}, std::tuple{48, 7.0, 5.30, "7x7"}, std::tuple{64, 9.0, 7.30, "9x9"}}) {
            char ep[16];
            std::snprintf(ep, sizeof ep, "%.2f", exposed);
            const std::string tail = std::string(" (MO-220, EP ") + ep + ")";
            qfn("QFN-" + std::to_string(pins) + " " + size + tail, pins, body, exposed, 1.00, {});
            qfn("WQFN-" + std::to_string(pins) + " " + size + tail, pins, body, exposed, 0.80, {});
        }
        // Terminals pulled back from the edge of the body (MO-220 with L1 0.05-0.15 mm, as in many data sheets):
        // the pad does not reach out past the body as far.
        qfn("QFN-16 3x3 pulled back (MO-220, EP 1.70)", 16, 3.0, 1.70, 1.00, {0.05, 0.15});
        qfn("QFN-20 4x4 pulled back (MO-220, EP 2.70)", 20, 4.0, 2.70, 1.00, {0.05, 0.15});
        qfn("QFN-24 4x4 pulled back (MO-220, EP 2.70)", 24, 4.0, 2.70, 1.00, {0.05, 0.15});
        // DPAK and D2PAK: three lead places with the middle one cut off, the heat tab on the other side.
        const auto dpak = [&](const char* name, double pitch, Dim span, Dim length, Dim width, Dim tab, Dim tabLength, double height) {
            Package p;
            p.family = Family::Dpak;
            p.pins = 3;
            p.skip = {2};
            p.pitch = pitch;
            p.span = span;
            p.length = length;
            p.width = width;
            p.secondWidth = tab;
            p.tabLength = tabLength;
            p.height = height;
            made.push_back({name, p});
        };
        dpak("DPAK (TO-252 AA)", 2.28, {9.40, 10.41}, {1.40, 1.78}, {0.63, 0.89}, {4.95, 5.46}, {5.00, 5.60}, 2.38);
        // D2PAK: the thermal pad underneath E1 x D1 by JEDEC TO-263 AB (the widest any maker's drawing allows).
        dpak("D2PAK (TO-263 AB)", 2.54, {14.61, 15.88}, {1.78, 2.79}, {0.51, 0.99}, {6.22, 8.37}, {6.86, 8.37}, 4.83);
        return made;
    }();
    return list;
}

Lead leadOf(Family family) {
    switch (family) {
        case Family::Resistor: case Family::Capacitor: case Family::Inductor: case Family::Diode: return Lead::Chip;
        case Family::TantalumCapacitor: return Lead::Molded;
        case Family::MelfResistor: case Family::MelfDiode: return Lead::Melf;
        case Family::Soic: case Family::Sop: case Family::Qfp: return Lead::GullWing;
        case Family::Soj: case Family::Plcc: return Lead::JLead;
        case Family::Son: case Family::Qfn: return Lead::FlatNoLead;
        case Family::Sot: case Family::Sod: case Family::Dpak: return Lead::GullWing;
        case Family::Bga: return Lead::GullWing;   // not used: balls have a table of their own
    }
    return Lead::GullWing;
}

namespace {

bool isChip(Family family) { return leadOf(family) == Lead::Chip || family == Family::TantalumCapacitor || leadOf(family) == Lead::Melf; }
bool fourSides(Family family) { return family == Family::Qfp || family == Family::Qfn || family == Family::Plcc; }
int padCount(const Package& p) {
    int skipped = 0;
    for (int place : p.skip) skipped += place >= 1 && place <= p.pins ? 1 : 0;
    return p.pins - skipped;
}
bool noLead(Family family) { return family == Family::Son || family == Family::Qfn; }

double bodyX(const Package& p) { return p.bodyX > 0 ? p.bodyX : (isChip(p.family) || noLead(p.family)) ? p.span.nominal() : 0; }
int bgaColumns(const Package& p) {
    return std::max(1, p.columns > 0 ? p.columns : static_cast<int>(std::lround(std::sqrt(static_cast<double>(p.pins)))));
}
double bodyY(const Package& p) {
    if (p.bodyY > 0) return p.bodyY;
    if (isChip(p.family)) return p.width.nominal();
    if (noLead(p.family) && fourSides(p.family)) return p.spanY.given() ? p.spanY.nominal() : bodyX(p);
    return 0;
}

std::string hundredths(double mm) { return std::to_string(std::lround(mm * 100)); }
std::string tenths(double mm) {
    char text[16];
    // Chips are named by their size in tenths of a millimetre, cut off: 2.0 x 1.25 mm is 2012.
    std::snprintf(text, sizeof text, "%02ld", static_cast<long>(std::floor(mm * 10 + 1e-6)));
    return text;
}

}  // namespace

std::string ipcName(const Package& p) {
    const char density = p.density == Density::Most ? 'M' : p.density == Density::Least ? 'L' : 'N';
    const std::string height = p.height > 0 ? "X" + hundredths(p.height) : std::string();
    if (isChip(p.family)) {
        const char* prefix = p.family == Family::Resistor ? "RESC" : p.family == Family::Capacitor ? "CAPC"
                           : p.family == Family::Inductor ? "INDC" : p.family == Family::Diode ? "DIOC"
                           : p.family == Family::MelfResistor ? "RESMELF" : p.family == Family::MelfDiode ? "DIOMELF" : "CAPMP";
        // A MELF is named by its length and diameter alone: the diameter is its height.
        if (leadOf(p.family) == Lead::Melf) return prefix + tenths(bodyX(p)) + tenths(bodyY(p)) + density;
        return prefix + tenths(bodyX(p)) + tenths(bodyY(p)) + height + density;
    }
    const char* prefix = "";
    switch (p.family) {
        case Family::Soic: prefix = "SOIC"; break;
        case Family::Sop: prefix = "SOP"; break;
        case Family::Qfp: prefix = "QFP"; break;
        case Family::Soj: prefix = "SOJ"; break;
        case Family::Plcc: prefix = "PLCC"; break;
        // Terminations pulled back from the body edge: IPC-7351B's PSON and PQFN.
        case Family::Son: prefix = p.pullBack.given() ? "PSON" : "SON"; break;
        case Family::Qfn: prefix = p.pullBack.given() ? "PQFN" : "QFN"; break;
        case Family::Sot: prefix = "SOT"; break;
        default: break;
    }
    // SOD: lead span and body width, as IPC-7351B names them: SOD3716X135N is SOD-123.
    if (p.family == Family::Sod) {
        const auto inTenths = [](double mm) { return std::to_string(std::lround(mm * 10)); };
        return "SOD" + inTenths(p.span.nominal()) + inTenths(p.bodyY > 0 ? p.bodyY : p.bodyX) + height + density;
    }
    // DPAK, D2PAK: TO + pitch P + lead span X height - pads (the tab counted): TO228P970X238-3N is DPAK.
    if (p.family == Family::Dpak) return "TO" + hundredths(p.pitch) + "P" + hundredths(p.span.nominal()) + height + "-" + std::to_string(padCount(p) + 1) + density;
    if (p.family == Family::Bga) {
        // BGA + balls + C (collapsing) or N + pitch P + columns X rows _ body X X body Y X height.
        const int columns = bgaColumns(p), rows = (p.pins + columns - 1) / columns;
        return "BGA" + std::to_string(padCount(p)) + (p.collapsing ? "C" : "N") + hundredths(p.pitch) + "P" + std::to_string(columns) + "X" +
               std::to_string(rows) + "_" + hundredths(p.bodyX) + "X" + hundredths(p.bodyY) + height + density;
    }
    std::string name = prefix + hundredths(p.pitch) + "P";
    if (noLead(p.family)) {
        name += hundredths(bodyX(p)) + "X" + hundredths(bodyY(p));
    } else if (fourSides(p.family)) {
        name += hundredths(p.span.nominal()) + "X" + hundredths((p.spanY.given() ? p.spanY : p.span).nominal());
    } else {
        name += hundredths(p.span.nominal());
    }
    const int pads = padCount(p) + (p.thermalX > 0 && p.thermalY > 0 ? 1 : 0);
    return name + height + "-" + std::to_string(pads) + density;
}

PackageSpec ipcPackage(const Package& p, std::vector<Land>* lands) {
    if (p.family == Family::Bga) {
        if (p.pins < 1 || p.pins > 10000) throw std::invalid_argument("a ball grid has 1 to 10000 places");
        if (p.pitch <= 0) throw std::invalid_argument("the pitch is missing");
        if (p.ball <= 0) throw std::invalid_argument("the ball diameter is missing");
        if (p.bodyX <= 0 || p.bodyY <= 0) throw std::invalid_argument("the body size is missing");
        std::string note;
        Land l;
        l.x = l.z = bgaLand(p.ball, p.collapsing, &note);
        if (!note.empty()) l.notes.push_back(note);
        if (l.x >= p.pitch) throw std::invalid_argument("the lands would be wider than the pitch");
        if (p.pitch - l.x < 0.1) l.notes.push_back("less than 0.1 mm of copper between neighbouring lands: check it against the board maker's rules");
        if (!p.collapsing) l.notes.push_back("lands larger than the ball: usually filled vias in the lands (IPC-4761 type VII)");
        const int columns = bgaColumns(p), rows = (p.pins + columns - 1) / columns;
        if ((columns - 1) * p.pitch + l.x > p.bodyX + 1e-9 || (rows - 1) * p.pitch + l.x > p.bodyY + 1e-9) {
            throw std::invalid_argument("the grid of balls does not fit on the body");
        }
        l.courtyard = p.density == Density::Most ? 2.0 : p.density == Density::Least ? 0.5 : 1.0;
        PackageSpec spec;
        spec.name = ipcName(p);
        spec.pads.kind = PadPattern::Kind::Grid;
        spec.pads.pins = p.pins;
        spec.pads.columns = columns;
        spec.pads.pitch = fromMm(p.pitch);
        spec.pads.padWidth = spec.pads.padLength = fromMm(l.x);
        spec.pads.skip = p.skip;
        spec.bodyWidth = fromMm(p.bodyX);
        spec.bodyHeight = fromMm(p.bodyY);
        spec.courtyardMargin = fromMm(l.courtyard);
        if (lands) *lands = {l};
        return spec;
    }
    if (p.family == Family::Sod) {
        // Two leads, one on each side: a gull-wing pair of one place each.
        Package pair = p;
        pair.family = Family::Sot;
        pair.pins = 2;
        pair.pitch = p.pitch > 0 ? p.pitch : 1;   // one pad a row: the pitch does not count
        pair.skip.clear();
        pair.secondRow = 1;
        if (pair.bodyX <= 0) pair.bodyX = pair.bodyY;
        PackageSpec spec = ipcPackage(pair, lands);
        spec.name = ipcName(p);
        return spec;
    }
    if (p.family == Family::Dpak) {
        if (p.pins < 2 || p.pins > 9) throw std::invalid_argument("DPAK and D2PAK have 2 to 9 lead places");
        if (!p.secondWidth.given()) throw std::invalid_argument("the width of the heat tab is missing");
        if (!p.tabLength.given()) throw std::invalid_argument("the length of the heat tab on the pad is missing");
        // The leads as a gull-wing row; the tab in the second row, as wide as it is and as long as it lies, its
        // outer end where a lead's would be.
        Package leads = p;
        leads.family = Family::Sot;
        leads.pins = p.pins + 1;
        leads.secondRow = 1;
        leads.secondWidth = {};
        if (leads.bodyX <= 0) leads.bodyX = p.span.nominal() - 2 * p.length.nominal();
        if (leads.bodyY <= 0) leads.bodyY = std::max(p.secondWidth.max, (p.pins - 1) * p.pitch + p.width.max);
        std::vector<Land> found;
        PackageSpec spec = ipcPackage(leads, &found);
        LandInput tab;
        tab.lead = Lead::GullWing;
        tab.density = p.density;
        tab.span = p.span;
        tab.width = p.secondWidth;
        tab.length = p.tabLength;
        tab.fabrication = p.fabrication;
        tab.placement = p.placement;
        const Land wide = land(tab);
        spec.pads.secondPadWidth = fromMm(wide.x);
        spec.pads.secondPadLength = fromMm(wide.padLength());
        spec.name = ipcName(p);
        if (lands) {
            *lands = found;
            if (lands->size() > 1) lands->resize(1);
            lands->push_back(wide);
        }
        return spec;
    }
    const Lead lead = leadOf(p.family);
    const bool chip = isChip(p.family), four = fourSides(p.family);
    if (chip && p.pins != 2) throw std::invalid_argument("a chip has two pads");
    if (!chip && p.pitch <= 0) throw std::invalid_argument("the pitch is missing");
    int across = 0, sides = 0;
    if (four) {
        across = p.pinsAcross > 0 ? p.pinsAcross : p.pins / 4;
        sides = (p.pins - 2 * across) / 2;
        if (across < 1 || sides < 1 || 2 * across + 2 * sides != p.pins) throw std::invalid_argument("the pads do not split evenly over the four sides");
    } else if (!chip && p.secondRow >= 0) {
        if (p.secondRow < 1 || p.secondRow >= p.pins) throw std::invalid_argument("both rows need a place at least");
    } else if (!chip && (p.pins < 2 || p.pins % 2 != 0)) {
        throw std::invalid_argument("two rows need an even number of pads");
    }
    for (int place : p.skip) {
        if (place < 1 || place > p.pins) throw std::invalid_argument("a place left without a pad is not in the pattern");
    }
    if (!p.skip.empty() && padCount(p) < 1) throw std::invalid_argument("no pad is left");
    if (p.pins > 2000) throw std::invalid_argument("2000 pads at most");
    const double bx = bodyX(p), by = bodyY(p);
    if (bx <= 0) throw std::invalid_argument("the body size along X is missing");
    if (by <= 0) throw std::invalid_argument("the body size along Y is missing");

    LandInput in;
    in.lead = lead == Lead::FlatNoLead && p.pullBack.given() ? Lead::PullBack : lead;
    in.density = p.density;
    in.pitch = chip ? 0 : p.pitch;
    in.span = p.span;
    in.width = p.width;
    in.length = p.length;
    in.inside = p.inside;
    in.pullBack = p.pullBack;
    in.fabrication = p.fabrication;
    in.placement = p.placement;
    Land alongX = land(in);
    Land alongY = alongX;
    if (four && p.spanY.given()) {
        in.span = p.spanY;
        if (p.inside.given()) in.inside = {};   // the span between the leads is the one along X
        if (!p.length.given()) throw std::invalid_argument("four sides with unlike spans need the lead length");
        alongY = land(in);
    }
    // Pads of a no-lead package keep 0.2 mm from the pad under the body: their heels are shortened.
    const auto clear = [&](Land& l, double thermal) {
        if (!noLead(p.family) || thermal <= 0 || l.g >= thermal + 0.4 - 1e-9) return;
        l.g = std::ceil((thermal + 0.4) / 0.05 - 1e-9) * 0.05;
        if (l.z - l.g < 0.1) throw std::invalid_argument("the pad under the body leaves no room for the other pads");
        l.notes.push_back("the pads were shortened at the heel to keep 0.2 mm from the pad under the body");
    };
    if (p.thermalX > 0 && p.thermalY > 0) {
        if (p.thermalX >= bx || p.thermalY >= by) throw std::invalid_argument("the pad under the body is larger than the body");
        clear(alongX, p.thermalX);
        clear(alongY, p.thermalY);
    }

    PackageSpec spec;
    spec.name = ipcName(p);
    spec.pads.roundedCorners = p.rounded;
    spec.bodyWidth = fromMm(bx);
    spec.bodyHeight = fromMm(by);
    spec.courtyardMargin = fromMm(alongX.courtyard);
    if (chip) {
        // Two pads along X; along the row means along X here.
        spec.pads.kind = PadPattern::Kind::Row;
        spec.pads.pins = 2;
        spec.pads.pitch = fromMm(alongX.span());
        spec.pads.padWidth = fromMm(alongX.padLength());
        spec.pads.padLength = fromMm(alongX.x);
    } else {
        spec.pads.kind = four ? PadPattern::Kind::FourSides : PadPattern::Kind::TwoRows;
        spec.pads.pins = p.pins;
        spec.pads.pitch = fromMm(p.pitch);
        spec.pads.span = fromMm(alongX.span());
        spec.pads.padLength = fromMm(alongX.padLength());
        spec.pads.padWidth = fromMm(alongX.x);
        spec.pads.skip = p.skip;
        if (!four && p.secondRow >= 0) {
            spec.pads.secondRow = p.secondRow;
            if (p.secondWidth.given()) {
                // The tab: the same lead span and length, its own width.
                LandInput tab = in;
                tab.width = p.secondWidth;
                tab.pitch = 0;
                const Land wide = land(tab);
                spec.pads.secondPadWidth = fromMm(wide.x);
                alongY = wide;
            }
        }
        if (four) {
            spec.pads.pinsAcross = p.pinsAcross > 0 ? across : 0;
            if (alongY.z != alongX.z || alongY.g != alongX.g || alongY.x != alongX.x) {
                spec.pads.spanY = fromMm(alongY.span());
                spec.pads.padLengthY = fromMm(alongY.padLength());
                spec.pads.padWidthY = fromMm(alongY.x);
            }
        }
        // The rows must not run into each other at the corners of a four-sided package.
        if (four) {
            // The last pad of a left or right row and the first of the bottom or top row, at a corner.
            const double rowX = (sides - 1) * p.pitch / 2 + alongX.x / 2, rowY = (across - 1) * p.pitch / 2 + alongY.x / 2;
            const double dx = std::max(0.0, alongX.g / 2 - rowY), dy = std::max(0.0, alongY.g / 2 - rowX);
            const double gap = std::hypot(dx, dy);
            if (gap < 1e-6) throw std::invalid_argument("the rows of pads run into each other at the corners");
            if (gap < 0.15) alongX.notes.push_back("the pads at the corners are less than 0.15 mm apart");
        }
    }
    if (p.thermalX > 0 && p.thermalY > 0) {
        spec.thermalWidth = fromMm(p.thermalX);
        spec.thermalHeight = fromMm(p.thermalY);
    }
    if (lands) {
        lands->clear();
        lands->push_back(alongX);
        if (four || (p.secondRow >= 0 && p.secondWidth.given())) lands->push_back(alongY);
    }
    return spec;
}

}  // namespace ctrlboard::core::ipc
