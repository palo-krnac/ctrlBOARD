#include "ctrlboard/core/Ipc7351.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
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

Lead leadOf(Family family) {
    switch (family) {
        case Family::Resistor: case Family::Capacitor: case Family::Inductor: case Family::Diode: return Lead::Chip;
        case Family::TantalumCapacitor: return Lead::Molded;
        case Family::Soic: case Family::Sop: case Family::Qfp: return Lead::GullWing;
        case Family::Soj: case Family::Plcc: return Lead::JLead;
        case Family::Son: case Family::Qfn: return Lead::FlatNoLead;
    }
    return Lead::GullWing;
}

namespace {

bool isChip(Family family) { return leadOf(family) == Lead::Chip || family == Family::TantalumCapacitor; }
bool fourSides(Family family) { return family == Family::Qfp || family == Family::Qfn || family == Family::Plcc; }
bool noLead(Family family) { return family == Family::Son || family == Family::Qfn; }

double bodyX(const Package& p) { return p.bodyX > 0 ? p.bodyX : (isChip(p.family) || noLead(p.family)) ? p.span.nominal() : 0; }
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
                           : p.family == Family::Inductor ? "INDC" : p.family == Family::Diode ? "DIOC" : "CAPMP";
        return prefix + tenths(bodyX(p)) + tenths(bodyY(p)) + height + density;
    }
    const char* prefix = "";
    switch (p.family) {
        case Family::Soic: prefix = "SOIC"; break;
        case Family::Sop: prefix = "SOP"; break;
        case Family::Qfp: prefix = "QFP"; break;
        case Family::Soj: prefix = "SOJ"; break;
        case Family::Plcc: prefix = "PLCC"; break;
        case Family::Son: prefix = "SON"; break;
        case Family::Qfn: prefix = "QFN"; break;
        default: break;
    }
    std::string name = prefix + hundredths(p.pitch) + "P";
    if (noLead(p.family)) {
        name += hundredths(bodyX(p)) + "X" + hundredths(bodyY(p));
    } else if (fourSides(p.family)) {
        name += hundredths(p.span.nominal()) + "X" + hundredths((p.spanY.given() ? p.spanY : p.span).nominal());
    } else {
        name += hundredths(p.span.nominal());
    }
    const int pads = p.pins + (p.thermalX > 0 && p.thermalY > 0 ? 1 : 0);
    return name + height + "-" + std::to_string(pads) + density;
}

PackageSpec ipcPackage(const Package& p, std::vector<Land>* lands) {
    const Lead lead = leadOf(p.family);
    const bool chip = isChip(p.family), four = fourSides(p.family);
    if (chip && p.pins != 2) throw std::invalid_argument("a chip has two pads");
    if (!chip && p.pitch <= 0) throw std::invalid_argument("the pitch is missing");
    int across = 0, sides = 0;
    if (four) {
        across = p.pinsAcross > 0 ? p.pinsAcross : p.pins / 4;
        sides = (p.pins - 2 * across) / 2;
        if (across < 1 || sides < 1 || 2 * across + 2 * sides != p.pins) throw std::invalid_argument("the pads do not split evenly over the four sides");
    } else if (!chip && (p.pins < 2 || p.pins % 2 != 0)) {
        throw std::invalid_argument("two rows need an even number of pads");
    }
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
        if (four) lands->push_back(alongY);
    }
    return spec;
}

}  // namespace ctrlboard::core::ipc
