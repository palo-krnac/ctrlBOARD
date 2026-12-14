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
    double qrr = 0;       // the reverse recovery charge of the body diode (silicon MOSFETs; GaN has none)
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
    t.qrr = get("QRR", false);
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
    double reverseRecovery = 0;  // the other switch's body diode recovering into this one as it turns on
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
        out.reverseRecovery = t.qrr * v * f;      // the recovery charge of the opposite diode, at the bus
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
        out.total = out.conduction + out.turnOn + out.turnOff + out.outputCharge + out.deadTime + out.reverseRecovery;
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

// The conditions a datasheet value was measured at, from its text: "0.45 mJ at 300 V, 15 A" -> (300, 15).
// Zero where the text does not say.
inline std::pair<double, double> conditionsOf(const std::string& text) {
    double volts = 0, amps = 0;
    const std::size_t at = text.find("at ");
    const std::string rest = at == std::string::npos ? std::string() : text.substr(at + 3);
    std::size_t i = 0;
    while (i < rest.size()) {
        while (i < rest.size() && !std::isdigit(static_cast<unsigned char>(rest[i]))) ++i;
        if (i >= rest.size()) break;
        std::size_t used = 0;
        double value = 0;
        try {
            value = std::stod(rest.substr(i), &used);
        } catch (...) {
            break;
        }
        std::size_t j = i + used;
        while (j < rest.size() && rest[j] == ' ') ++j;
        if (j < rest.size() && rest[j] == 'V' && volts == 0) volts = value;
        else if (j < rest.size() && rest[j] == 'A' && amps == 0) amps = value;
        i = j + 1;
    }
    return {volts, amps};
}

// An IGBT with its free-wheeling diode, one switch of an inverter or of an IPM, by the datasheet values.
struct Igbt {
    std::string name;
    double vce0 = 0, rce = 0;     // VCE(sat) = vce0 + rce * I, at 25 °C
    double vf0 = 0, rf = 0;       // VF of the diode = vf0 + rf * I
    double eon = 0, eoff = 0, err = 0;     // J per pulse at the reference
    double eVoltage = 0, eCurrent = 0;     // the reference of the energies
    double rthIgbt = 0, rthDiode = 0;      // K/W junction to case, of one IGBT and one diode
    double voltage = 0, current = 0;       // the ratings
    double satRise = 0.004;       // the rise of VCE(sat) per K above 25 °C (trench IGBTs: about 0.3-0.5 %/K)
};

// The IGBT of a part by its fields: "VCE(sat)" ("1.65 V at 15 A"), "VCE0" (the knee; without it two thirds of
// VCE(sat) at its current, the usual line of a trench IGBT), the same for the diode ("VF", "VF0"), "Eon",
// "Eoff", "Err" ("0.45 mJ at 300 V, 15 A"), "RthJC" and "RthJC diode" (per switch, K/W).
inline Igbt igbtFrom(const std::map<std::string, std::string>& fields, std::vector<std::string>* missing = nullptr) {
    Igbt t;
    const auto text = [&](const char* name) {
        const auto found = fields.find(name);
        return found == fields.end() ? std::string() : found->second;
    };
    const auto get = [&](const char* name, bool needed) {
        const double value = quantity(text(name));
        if (std::isnan(value)) {
            if (needed && missing) missing->push_back(name);
            return 0.0;
        }
        return value;
    };
    if (const auto mpn = fields.find("mpn"); mpn != fields.end()) t.name = mpn->second;
    t.voltage = get("Voltage", false);
    t.current = get("Current", false);
    const auto line = [&](const char* drop, const char* knee, double& v0, double& r) {
        const double v = get(drop, true);
        double at = conditionsOf(text(drop)).second;
        if (at <= 0) at = t.current;
        v0 = std::isnan(quantity(text(knee))) ? v * 2 / 3 : quantity(text(knee));
        r = at > 0 && v > v0 ? (v - v0) / at : 0;
    };
    line("VCE(sat)", "VCE0", t.vce0, t.rce);
    line("VF", "VF0", t.vf0, t.rf);
    t.eon = get("Eon", true);
    t.eoff = get("Eoff", true);
    t.err = get("Err", true);
    for (const char* name : {"Eon", "Eoff", "Err"}) {
        const auto [v, i] = conditionsOf(text(name));
        if (t.eVoltage <= 0 && v > 0) t.eVoltage = v;
        if (t.eCurrent <= 0 && i > 0) t.eCurrent = i;
    }
    if (t.eCurrent <= 0) t.eCurrent = t.current;
    if (t.eVoltage <= 0) t.eVoltage = t.voltage / 2;
    t.rthIgbt = get("RthJC", true);
    t.rthDiode = get("RthJC diode", false);
    if (t.rthDiode <= 0) t.rthDiode = t.rthIgbt * 1.6;  // a smaller chip: about this much more
    return t;
}

// A three-phase inverter with sine modulation (a motor drive, an IPM).
struct Inverter {
    double busVoltage = 300;   // V
    double current = 10;       // A RMS of the phase current
    double frequency = 10e3;   // Hz of the switching
    double modulation = 0.9;   // the peak phase voltage over half the bus (0..1, 1.15 with third harmonic)
    double powerFactor = 0.85; // cos phi of the load
    double ambient = 40;       // °C
    double rthCaseAmbient = 0.5;  // K/W of the whole module (or of one switch's share) from the case to the air
    bool caseShared = true;    // the six switches warm one case (an IPM, a six-pack); false: one switch alone
};

struct InverterLosses {
    double igbtConduction = 0, igbtSwitching = 0, diodeConduction = 0, diodeRecovery = 0;  // W per switch
    double igbt = 0, diode = 0, perSwitch = 0, total = 0;  // W: one IGBT, one diode, one switch, all six
    double peak = 0;                         // A, the peak of the phase current
    double caseTemperature = 0, igbtJunction = 0, diodeJunction = 0;  // °C, steady
    double efficiency = 0;                   // of the inverter, by the power it delivers
    bool converged = true;
};

// The losses by the usual averages over a period of the output (Infineon, Semikron application notes):
// conduction with the forward lines, switching with the energies scaled by voltage and current over the
// half wave (1/pi of the peak), the forward drops rising with the junction temperature.
inline InverterLosses inverterLosses(const Igbt& t, const Inverter& op) {
    InverterLosses out;
    const double pi = 3.14159265358979323846;
    const double peak = std::sqrt(2.0) * std::abs(op.current), m = op.modulation, pf = op.powerFactor;
    out.peak = peak;
    const double scale = (t.eVoltage > 0 ? op.busVoltage / t.eVoltage : 1) * (t.eCurrent > 0 ? peak / t.eCurrent : 1);
    out.igbtSwitching = op.frequency / pi * (t.eon + t.eoff) * scale;
    out.diodeRecovery = op.frequency / pi * t.err * scale;
    double tIgbt = op.ambient, tDiode = op.ambient;
    for (int n = 0; n < 200; ++n) {
        // VCE(sat) of a trench IGBT rises with its temperature; the drop of a fast diode at load current
        // changes little (it falls at small currents and rises at large ones): taken as it is.
        const double hot = 1 + t.satRise * (tIgbt - 25);
        out.igbtConduction = ((1 / (2 * pi) + m * pf / 8) * t.vce0 * peak + (1.0 / 8 + m * pf / (3 * pi)) * t.rce * peak * peak) * hot;
        out.diodeConduction = std::max(0.0, (1 / (2 * pi) - m * pf / 8) * t.vf0 * peak + (1.0 / 8 - m * pf / (3 * pi)) * t.rf * peak * peak);
        out.igbt = out.igbtConduction + out.igbtSwitching;
        out.diode = out.diodeConduction + out.diodeRecovery;
        out.perSwitch = out.igbt + out.diode;
        out.total = 6 * out.perSwitch;
        out.caseTemperature = op.ambient + (op.caseShared ? out.total : out.perSwitch) * op.rthCaseAmbient;
        const double nextI = out.caseTemperature + out.igbt * t.rthIgbt, nextD = out.caseTemperature + out.diode * t.rthDiode;
        if (!std::isfinite(nextI) || nextI > 1000) {
            out.converged = false;
            tIgbt = nextI, tDiode = nextD;
            break;
        }
        const bool settled = std::abs(nextI - tIgbt) < 1e-4 && std::abs(nextD - tDiode) < 1e-4;
        tIgbt = nextI, tDiode = nextD;
        if (settled) break;
    }
    out.igbtJunction = tIgbt, out.diodeJunction = tDiode;
    const double delivered = 3 * (m * op.busVoltage / 2 / std::sqrt(2.0)) * std::abs(op.current) * pf;
    out.efficiency = delivered > 0 ? delivered / (delivered + out.total) : 0;
    return out;
}

}  // namespace ctrlboard::core::loss
