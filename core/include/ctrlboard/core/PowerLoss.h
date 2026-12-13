#pragma once

// The losses of a transistor switching in a half bridge (a buck, a motor phase, a class-D stage) and
// the temperature they give: by the usual estimates from the datasheet values that the parts of the
// libraries carry in their fields (RDS(on), QG, QGS, QGD, QOSS, RthJC and the Foster network of the
// thermal model). Estimates for choosing a part and its cooling, not a simulation.

#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ctrlboard::core::loss {

// The first number of a field and the SI prefix of the unit after it: "7 mOhm at VGS 5 V" is 0.007,
// "6 nC" 6e-9, "8.519 K/W" 8.519, "500 kHz" 5e5. NaN when the text has no number.
inline double quantity(const std::string& text) {
    std::size_t i = 0;
    while (i < text.size() && !(std::isdigit(static_cast<unsigned char>(text[i])) || ((text[i] == '-' || text[i] == '.') && i + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[i + 1]))))) ++i;
    if (i >= text.size()) return std::numeric_limits<double>::quiet_NaN();
    std::size_t used = 0;
    double value = 0;
    try {
        value = std::stod(text.substr(i), &used);
    } catch (...) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    std::size_t j = i + used;
    while (j < text.size() && text[j] == ' ') ++j;
    if (j < text.size()) {
        // A prefix counts only before a unit: "5 m" is five metres, "5 mOhm" five milliohms.
        const char p = text[j];
        const bool unitFollows = j + 1 < text.size() && std::isalpha(static_cast<unsigned char>(text[j + 1]));
        const std::string rest = text.substr(j);
        if (rest.rfind("µ", 0) == 0) value *= 1e-6;
        else if (unitFollows && p == 'p') value *= 1e-12;
        else if (unitFollows && p == 'n') value *= 1e-9;
        else if (unitFollows && p == 'u') value *= 1e-6;
        else if (unitFollows && p == 'm' && rest.rfind("mm", 0) != 0) value *= 1e-3;
        else if (unitFollows && p == 'k') value *= 1e3;
        else if (unitFollows && p == 'M' && rest.rfind("MHz", 0) == 0) value *= 1e6;
    }
    return value;
}

// A Foster network as the thermal fields write it, "R1,tau1; R2,tau2; ..." (K/W, seconds).
inline std::vector<std::pair<double, double>> fosterOf(const std::string& text) {
    std::vector<std::pair<double, double>> out;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find(';', start);
        const std::string part = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        const std::size_t comma = part.find(',');
        if (comma != std::string::npos) {
            try {
                out.push_back({std::stod(part.substr(0, comma)), std::stod(part.substr(comma + 1))});
            } catch (...) {
            }
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

// What the losses need of a transistor, in SI units (ohms, coulombs, kelvin per watt).
struct Transistor {
    std::string name;
    double rds = 0;       // RDS(on) at 25 °C, the maximum of the datasheet
    double qg = 0, qgs = 0, qgd = 0, qoss = 0;
    double voltage = 0, current = 0;  // the ratings
    double rthJC = 0, rthJB = 0;
    std::vector<std::pair<double, double>> fosterJC, fosterJB;  // (R, tau)
};

// The transistor of a part by its fields; the names of the fields the losses need and the part does not
// have go to `missing`.
inline Transistor transistorFrom(const std::map<std::string, std::string>& fields, std::vector<std::string>* missing = nullptr) {
    Transistor t;
    const auto get = [&](const char* name, bool needed) {
        const auto found = fields.find(name);
        const double value = found == fields.end() ? std::numeric_limits<double>::quiet_NaN() : quantity(found->second);
        if (std::isnan(value)) {
            if (needed && missing) missing->push_back(name);
            return 0.0;
        }
        return value;
    };
    const auto mpn = fields.find("mpn");
    if (mpn != fields.end()) t.name = mpn->second;
    t.rds = get("RDS(on) max", true);
    t.qg = get("QG", true);
    t.qgs = get("QGS", true);
    t.qgd = get("QGD", true);
    t.qoss = get("QOSS", true);
    t.voltage = get("Voltage", false);
    t.current = get("Current", false);
    t.rthJC = get("RthJC", true);
    t.rthJB = get("RthJB", false);
    if (const auto f = fields.find("Thermal Foster JC"); f != fields.end()) t.fosterJC = fosterOf(f->second);
    if (const auto f = fields.find("Thermal Foster JB"); f != fields.end()) t.fosterJB = fosterOf(f->second);
    return t;
}

// The work of the transistor.
struct Operation {
    double busVoltage = 48;      // V, switched across the transistor
    double current = 10;         // A, through it while it conducts (the load current)
    double duty = 0.5;           // the part of the period it conducts
    double frequency = 500e3;    // Hz
    double gateVoltage = 5;      // V, of the driver
    double plateau = 2.5;        // V, the Miller plateau of the gate
    double gateResistance = 2;   // ohms in the gate loop: the driver's and the gate's own
    double deadTime = 10e-9;     // s, per edge, when neither transistor of the bridge is on
    double reverseDrop = 2.0;    // V across it conducting backwards in the dead time (GaN: about 2 V)
    double ambient = 25;         // °C
    double rthCaseAmbient = 20;  // K/W from the case (or the board under it) to the air
    double caseTimeConstant = 10;  // s, of the board or heat sink warming up
    double rdsRise = 0.005;      // the rise of RDS(on) per kelvin above 25 °C (GaN: 1.5 x at 125 °C)
    bool hardSwitched = true;    // it switches on against the bus (the control switch of a buck);
                                 // false: it switches at no voltage (the synchronous switch)
};

struct Losses {
    double conduction = 0, turnOn = 0, turnOff = 0, outputCharge = 0, deadTime = 0;
    double total = 0;      // W in the transistor
    double gateDrive = 0;  // W the driver spends on the gate (mostly in the driver, not in the transistor)
    double riseTime = 0, fallTime = 0;  // s, of the voltage and current crossing at turn-on and turn-off
    double rdsHot = 0;     // ohms at the junction's temperature
    double junction = 0, caseTemperature = 0;  // °C, at the steady state
    bool converged = true;  // false: the losses grow faster than the cooling takes them (thermal runaway)
    std::vector<std::pair<double, double>> heating;  // (s, °C of the junction) after it starts, at the steady losses
};

// Zth(t) of a Foster network: sum of R (1 - e^(-t/tau)).
inline double zth(const std::vector<std::pair<double, double>>& foster, double seconds) {
    double z = 0;
    for (const auto& [r, tau] : foster) z += tau > 0 ? r * (1 - std::exp(-seconds / tau)) : r;
    return z;
}

inline Losses losses(const Transistor& t, const Operation& op) {
    Losses out;
    const double v = op.busVoltage, i = std::abs(op.current), f = op.frequency;
    // Switching: the gate current charges QGS (the current rises in its second half) and QGD (the voltage
    // falls) at the plateau, through the resistance of the gate loop.
    const double onCurrent = std::max(op.gateVoltage - op.plateau, 0.1) / std::max(op.gateResistance, 0.01);
    const double offCurrent = std::max(op.plateau, 0.1) / std::max(op.gateResistance, 0.01);
    out.riseTime = (t.qgs / 2 + t.qgd) / onCurrent;
    out.fallTime = (t.qgs / 2 + t.qgd) / offCurrent;
    if (op.hardSwitched) {
        out.turnOn = 0.5 * v * i * out.riseTime * f;
        out.turnOff = 0.5 * v * i * out.fallTime * f;
        out.outputCharge = 0.5 * t.qoss * v * f;  // the output capacitance emptied into the channel
    } else {
        out.deadTime = op.reverseDrop * i * 2 * op.deadTime * f;
    }
    out.gateDrive = t.qg * op.gateVoltage * f;
    const double rthJA = t.rthJC + op.rthCaseAmbient;
    // RDS(on) grows with the temperature it brings: until the junction settles.
    double junction = op.ambient;
    for (int n = 0; n < 200; ++n) {
        out.rdsHot = t.rds * (1 + op.rdsRise * (junction - 25));
        out.conduction = i * i * out.rdsHot * op.duty;
        out.total = out.conduction + out.turnOn + out.turnOff + out.outputCharge + out.deadTime;
        const double next = op.ambient + out.total * rthJA;
        if (next > 1000 || !std::isfinite(next)) {
            out.converged = false;
            junction = next;
            break;
        }
        const bool settled = std::abs(next - junction) < 1e-4;
        junction = next;
        if (settled) break;
    }
    out.junction = junction;
    out.caseTemperature = op.ambient + out.total * op.rthCaseAmbient;
    // Warming up: the Foster network of the junction to the case (or RthJC alone), on top of the case
    // warming with its own time constant; log-spaced from 1 us to 1000 s.
    std::vector<std::pair<double, double>> network = t.fosterJC;
    if (network.empty() && t.rthJC > 0) network.push_back({t.rthJC, 1e-3});
    for (int k = 0; k <= 90; ++k) {
        const double s = std::pow(10.0, -6 + k / 10.0);
        const double rise = out.total * (zth(network, s) + op.rthCaseAmbient * (1 - std::exp(-s / std::max(op.caseTimeConstant, 1e-6))));
        out.heating.push_back({s, op.ambient + rise});
    }
    return out;
}

}  // namespace ctrlboard::core::loss
