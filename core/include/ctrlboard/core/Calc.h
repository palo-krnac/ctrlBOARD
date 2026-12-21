#pragma once

// The sums a board designer does on the side: how wide a track must be for a current, and the
// impedance of a track over a plane. All lengths in millimetres, as numbers - these are estimates
// by the usual formulas, not field solutions.

#include <algorithm>
#include <cmath>
#include <utility>

namespace ctrlboard::core::calc {

// IPC-2221: I = k * dT^0.44 * A^0.725, A in square mils, k 0.048 on an outer layer and 0.024 inside.
// The width of a track that carries the current with the given rise of temperature.
inline double trackWidth(double amperes, double riseC, double copperMm, bool outer) {
    if (amperes <= 0 || riseC <= 0 || copperMm <= 0) return 0;
    const double area = std::pow(amperes / ((outer ? 0.048 : 0.024) * std::pow(riseC, 0.44)), 1 / 0.725);  // mil^2
    return area / (copperMm / 0.0254) * 0.0254;
}

// The current a track of the given width carries with that rise.
inline double trackCurrent(double widthMm, double riseC, double copperMm, bool outer) {
    if (widthMm <= 0 || riseC <= 0 || copperMm <= 0) return 0;
    const double area = (widthMm / 0.0254) * (copperMm / 0.0254);
    return (outer ? 0.048 : 0.024) * std::pow(riseC, 0.44) * std::pow(area, 0.725);
}

// The resistance of a track in ohms at 20 degrees: copper has 1.72e-8 ohm metres.
inline double trackResistance(double widthMm, double lengthMm, double copperMm) {
    if (widthMm <= 0 || copperMm <= 0) return 0;
    return 1.72e-8 * (lengthMm / 1000) / ((widthMm / 1000) * (copperMm / 1000));
}

// A via carries its current through the copper plated onto the wall of its hole: a tube of the
// drill's diameter and the plating's thickness. Its cross-section in square millimetres.
inline double viaArea(double drillMm, double platingMm) {
    if (drillMm <= 0 || platingMm <= 0) return 0;
    return 3.14159265358979323846 * (drillMm + platingMm) * platingMm;
}

// The current one via carries with the given rise of temperature: IPC-2221 for an outer conductor
// of the tube's cross-section. An estimate on the safe side - the pads and planes around cool a via.
inline double viaCurrent(double drillMm, double platingMm, double riseC) {
    const double area = viaArea(drillMm, platingMm) / (0.0254 * 0.0254);  // mil^2
    if (area <= 0 || riseC <= 0) return 0;
    return 0.048 * std::pow(riseC, 0.44) * std::pow(area, 0.725);
}

// The resistance of a via through a board of the given thickness, in ohms at 20 degrees.
inline double viaResistance(double drillMm, double platingMm, double boardMm) {
    const double area = viaArea(drillMm, platingMm);
    return area > 0 ? 1.72e-8 * (boardMm / 1000) / (area * 1e-6) : 0;
}

// A track on an outer layer over a plane (microstrip), by Hammerstad; the thickness of the copper
// widens the track a little. Height is the dielectric between the track and the plane.
inline double microstrip(double widthMm, double heightMm, double copperMm, double er) {
    if (widthMm <= 0 || heightMm <= 0 || er < 1) return 0;
    const double pi = 3.14159265358979323846;
    double w = widthMm;
    if (copperMm > 0) w += copperMm / pi * (1 + std::log(2 * heightMm / copperMm));
    const double u = w / heightMm;
    if (u <= 1) {
        const double eff = (er + 1) / 2 + (er - 1) / 2 * (1 / std::sqrt(1 + 12 / u) + 0.04 * (1 - u) * (1 - u));
        return 60 / std::sqrt(eff) * std::log(8 / u + u / 4);
    }
    const double eff = (er + 1) / 2 + (er - 1) / 2 / std::sqrt(1 + 12 / u);
    return 120 * pi / (std::sqrt(eff) * (u + 1.393 + 0.667 * std::log(u + 1.444)));
}

// The complete elliptic integral of the first kind, by the arithmetic-geometric mean.
inline double ellipticK(double k) {
    if (k < 0 || k >= 1) return 0;
    double a = 1, b = std::sqrt(1 - k * k);
    for (int i = 0; i < 40 && std::abs(a - b) > 1e-15 * a; ++i) {
        const double mean = (a + b) / 2;
        b = std::sqrt(a * b);
        a = mean;
    }
    return 3.14159265358979323846 / (2 * a);
}

// A track on an outer layer with ground poured on both sides of it, the gap away, over a plane
// (coplanar waveguide with ground), by the conformal mapping of Ghione and Naldi; the thickness of the
// copper widens the track into the gaps. Ground beside a track can only take impedance away, so with a wide gap,
// where the mapping reads too high, it is that of the microstrip. Within 3 % of a field solution for thin copper.
inline double coplanar(double widthMm, double gapMm, double heightMm, double copperMm, double er) {
    if (widthMm <= 0 || gapMm <= 0 || heightMm <= 0 || er < 1) return 0;
    const double pi = 3.14159265358979323846;
    double grown = copperMm > 0 ? 1.25 * copperMm / pi * (1 + std::log(4 * pi * widthMm / copperMm)) : 0;
    grown = std::clamp(grown, 0.0, gapMm / 2);
    const double a = widthMm + grown, b = widthMm + 2 * gapMm;   // the track, and from ground to ground
    const auto ratio = [](double k) { return ellipticK(k) / ellipticK(std::sqrt(1 - k * k)); };
    const double k = a / b;
    // tanh(x) / tanh(y) runs to 1 for a board thick against the gaps' opposite: kept off it, where K has no value.
    const double under = std::min(std::tanh(pi * a / (4 * heightMm)) / std::tanh(pi * b / (4 * heightMm)), 1 - 1e-12);
    const double air = ratio(k), filled = ratio(under);
    double eff = (air + er * filled) / (air + filled);
    // The copper's thickness holds a part of the field in air, between the walls of the gaps.
    if (copperMm > 0) eff -= 0.7 * (eff - 1) * (copperMm / gapMm) / (air + 0.7 * copperMm / gapMm);
    return std::min(60 * pi / std::sqrt(eff) / (air + filled), microstrip(widthMm, heightMm, copperMm, er));
}

// A track in the middle between two planes (stripline), IPC-2141; height is the whole distance
// between the planes.
inline double stripline(double widthMm, double betweenMm, double copperMm, double er) {
    if (widthMm <= 0 || betweenMm <= 0 || er < 1) return 0;
    return 60 / std::sqrt(er) * std::log(4 * betweenMm / (0.67 * 3.14159265358979323846 * (0.8 * widthMm + copperMm)));
}

// A track between two planes but nearer to one of them, IPC-2141: the dielectric to the nearer plane
// and to the farther one. In the middle it gives what stripline() gives.
inline double asymmetricStripline(double widthMm, double nearMm, double farMm, double copperMm, double er) {
    if (nearMm > farMm) std::swap(nearMm, farMm);
    if (widthMm <= 0 || nearMm <= 0 || er < 1) return 0;
    return 80 / std::sqrt(er) * std::log(1.9 * (2 * nearMm + copperMm) / (0.8 * widthMm + copperMm)) * (1 - nearMm / (4 * farMm));
}

// A pair of such tracks, edge to edge the gap apart: the differential impedance from the single one.
inline double differentialMicrostrip(double single, double gapMm, double heightMm) {
    return heightMm > 0 ? 2 * single * (1 - 0.48 * std::exp(-0.96 * gapMm / heightMm)) : 0;
}
inline double differentialStripline(double single, double gapMm, double betweenMm) {
    return betweenMm > 0 ? 2 * single * (1 - 0.347 * std::exp(-2.9 * gapMm / betweenMm)) : 0;
}

}  // namespace ctrlboard::core::calc
