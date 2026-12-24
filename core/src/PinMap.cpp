#include "ctrlboard/core/PinMap.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace ctrlboard::core {
namespace {

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}
bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }

std::string wordOf(const SchSymbol& symbol) {
    std::string all = symbol.symbol.name + ' ' + symbol.value;
    for (const char* key : {"mpn", "MPN", "Manufacturer_Part_Number", "part"}) {
        if (const auto field = symbol.fields.find(key); field != symbol.fields.end()) all += ' ' + field->second;
        if (const auto field = symbol.symbol.fields.find(key); field != symbol.symbol.fields.end()) all += ' ' + field->second;
    }
    return upper(all);
}

Chip::Family familyOf(const std::string& words) {
    const auto has = [&](const char* text) { return words.find(text) != std::string::npos; };
    if (has("ESP32") || has("ESP8266") || has("ESP-12") || has("ESP-WROOM")) return Chip::Family::Esp32;
    if (has("STM32") || has("GD32") || has("CH32") || has("AT32F")) return Chip::Family::Stm32;
    if (has("RP2040") || has("RP2350") || has("RP2354") || has("RASPBERRY PI PICO") || has("RPI_PICO") || has("RASPBERRYPI-PICO")) return Chip::Family::Rp2;
    if (has("ATMEGA") || has("ATTINY") || has("ATXMEGA") || has("AVR128") || has("AVR64") || has("AVR32D")) return Chip::Family::Avr;
    if (has("NRF52") || has("NRF53") || has("NRF54") || has("NRF51") || has("NRF91")) return Chip::Family::Nrf52;
    if (has("ATSAM") || has("SAMD21") || has("SAMD51")) return Chip::Family::Samd;
    return Chip::Family::None;
}

// The number after one of these words anywhere in a pin name, where a word begins: "GPIO4/ADC1", "IO4", "SENSOR_VP(GPIO36)".
int numberAfter(const std::string& name, std::initializer_list<const char*> words) {
    for (const char* word : words) {
        const std::string w = word;
        for (std::size_t at = name.find(w); at != std::string::npos; at = name.find(w, at + 1)) {
            if (at > 0 && (letter(name[at - 1]) || digit(name[at - 1]))) continue;
            std::size_t i = at + w.size();
            if (i < name.size() && name[i] == '_') ++i;
            if (i >= name.size() || !digit(name[i])) continue;
            int value = 0;
            std::size_t length = 0;
            for (; i < name.size() && digit(name[i]) && length < 4; ++i, ++length) value = value * 10 + (name[i] - '0');
            if (i < name.size() && letter(name[i])) continue;
            return value;
        }
    }
    return -1;
}

// "PA5", "PC14-OSC32_IN", "PB3(MOSI)": the port and the bit; not "PWR1", "PG" or "PA_EN".
bool portPin(const std::string& name, std::string& port, int& bit) {
    for (std::size_t at = 0; at + 2 < name.size() + 0; ++at) {
        if (name[at] != 'P' || (at > 0 && (letter(name[at - 1]) || digit(name[at - 1])))) continue;
        const char which = name[at + 1];
        if (which < 'A' || which > 'L' || !digit(name[at + 2])) continue;
        std::size_t i = at + 2;
        int value = 0;
        for (; i < name.size() && digit(name[i]); ++i) value = value * 10 + (name[i] - '0');
        if ((i < name.size() && letter(name[i])) || value > 31) continue;
        port = std::string(1, which), bit = value;
        return true;
    }
    return false;
}

std::string espKind(const std::string& words) {
    for (const char* kind : {"ESP32-S31", "ESP32-S3", "ESP32-S2", "ESP32-C2", "ESP32-C3", "ESP32-C5", "ESP32-C61", "ESP32-C6", "ESP32-H2", "ESP32-P4", "ESP8266"}) if (words.find(kind) != std::string::npos) return kind;
    if (words.find("ESP-12") != std::string::npos) return "ESP8266";
    return "ESP32";
}

// Pins of Espressif's chips that have another name than their number.
int espNamed(const std::string& kind, const std::string& name) {
    static const std::map<std::string, std::map<std::string, int>> table = {
        {"ESP32", {{"TXD0", 1}, {"U0TXD", 1}, {"TXD", 1}, {"RXD0", 3}, {"U0RXD", 3}, {"RXD", 3}, {"SENSOR_VP", 36}, {"SENSOR_VN", 39}, {"VDET_1", 34}, {"VDET_2", 35}, {"32K_XP", 32}, {"32K_XN", 33}, {"MTMS", 14}, {"MTDI", 12}, {"MTCK", 13}, {"MTDO", 15}}},
        {"ESP32-S3", {{"TXD0", 43}, {"U0TXD", 43}, {"RXD0", 44}, {"U0RXD", 44}, {"MTCK", 39}, {"MTDO", 40}, {"MTDI", 41}, {"MTMS", 42}, {"USB_D-", 19}, {"USB_D+", 20}}},
        {"ESP32-S2", {{"TXD0", 43}, {"U0TXD", 43}, {"RXD0", 44}, {"U0RXD", 44}, {"MTCK", 39}, {"MTDO", 40}, {"MTDI", 41}, {"MTMS", 42}, {"USB_D-", 19}, {"USB_D+", 20}}},
        {"ESP32-C3", {{"TXD0", 21}, {"U0TXD", 21}, {"TXD", 21}, {"RXD0", 20}, {"U0RXD", 20}, {"RXD", 20}, {"MTMS", 4}, {"MTDI", 5}, {"MTCK", 6}, {"MTDO", 7}, {"USB_D-", 18}, {"USB_D+", 19}}},
        {"ESP32-C6", {{"TXD0", 16}, {"U0TXD", 16}, {"RXD0", 17}, {"U0RXD", 17}, {"MTMS", 4}, {"MTDI", 5}, {"MTCK", 6}, {"MTDO", 7}}}};
    const auto chip = table.find(kind);
    if (chip == table.end()) return -1;
    const auto pin = chip->second.find(name);
    return pin == chip->second.end() ? -1 : pin->second;
}

// By Espressif's datasheets: read while the chip starts; wired to the flash inside; only inputs.
std::string espRemark(const std::string& kind, int gpio) {
    static const std::map<std::string, std::set<int>> strapping = {{"ESP32", {0, 2, 5, 12, 15}}, {"ESP32-S2", {0, 45, 46}}, {"ESP32-S3", {0, 3, 45, 46}}, {"ESP32-C2", {8, 9}}, {"ESP32-C3", {2, 8, 9}},
                                                                  {"ESP32-C6", {4, 5, 8, 9, 15}}, {"ESP32-H2", {2, 3, 8, 9, 25}}, {"ESP32-P4", {34, 35, 36, 37, 38}}, {"ESP8266", {0, 2, 15}}};
    if (kind == "ESP32" && gpio >= 34 && gpio <= 39) return "input only";
    if (kind == "ESP32" && gpio >= 6 && gpio <= 11) return "used by the flash of most modules";
    if (kind == "ESP8266" && gpio >= 6 && gpio <= 11) return "used by the flash";
    const auto chip = strapping.find(kind);
    return chip != strapping.end() && chip->second.count(gpio) ? "read at start (strapping pin)" : "";
}

bool isNamed(const std::string& net) { return !net.empty() && net.rfind("Net-(", 0) != 0 && net.rfind("unconnected-(", 0) != 0; }

// A name C can have: "~{RESET}" RESET_N, "USB_D+" USB_D_P, "/mcu/LED red" LED_RED.
std::string macroOf(std::string name) {
    // KiCad's bar over a name, and a slash or a tilde before it.
    bool low = false;
    for (std::size_t at = name.find("~{"); at != std::string::npos; at = name.find("~{")) {
        const std::size_t close = name.find('}', at);
        if (close != std::string::npos) name.erase(close, 1);
        name.erase(at, 2);
        low = true;
    }
    if (!name.empty() && (name[0] == '~' || name[0] == '!' || name[0] == '#')) name.erase(0, 1), low = true;
    std::string out;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (letter(c) || digit(c)) out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        else if (c == '+' && i + 1 == name.size()) out += "_P";
        else if (c == '-' && i + 1 == name.size()) out += "_N";
        else if (c == '+' && out.empty()) out += "P";
        else if (!out.empty() && out.back() != '_') out += '_';
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    if (low) out += "_N";
    if (!out.empty() && digit(out[0])) out = "N" + out;
    return out;
}

bool isSupply(const std::string& net) {
    const std::string name = upper(net.substr(net.rfind('/') == std::string::npos ? 0 : net.rfind('/') + 1));
    if (name.find("GND") != std::string::npos || name == "VSS" || name == "VDD" || name == "VCC" || name == "VBUS" || name == "VDDA" || name == "VBAT") return true;
    return !name.empty() && name[0] == '+' && name.size() > 1 && digit(name[1]);
}

std::string escaped(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) < 0x20) out += ' ';
        else out += c;
    }
    return out;
}
// What a comment cannot hold: its end, a new line.
std::string comment(std::string text) {
    for (char& c : text) if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    for (std::size_t at = text.find("*/"); at != std::string::npos; at = text.find("*/")) text[at + 1] = ' ';
    while (!text.empty() && text.back() == '\\') text.back() = ' ';
    return text;
}

}  // namespace

std::vector<Chip> findChips(const Schematic& schematic) {
    const SchConnectivity connectivity = findSchematicNets(schematic);
    const Schematic all = flattenSchematic(schematic);
    std::map<std::pair<std::string, std::string>, const SchNet*> netOf;
    for (const SchNet& net : connectivity.nets) for (const auto& pin : net.pins) netOf[pin] = &net;
    std::map<std::string, const SchSymbol*> partOf;
    for (const SchSymbol& symbol : all.symbols) partOf.emplace(symbol.reference, &symbol);
    const auto described = [&](const std::string& reference) {
        const auto part = partOf.find(reference);
        const std::string value = part != partOf.end() ? part->second->value : std::string();
        return value.empty() || value == reference ? reference : reference + ' ' + value;
    };
    const auto lettersOf = [](const std::string& reference) {
        std::string letters;
        for (char c : reference) {
            if (!letter(c)) break;
            letters += c;
        }
        return letters;
    };

    std::map<std::string, Chip> chips;
    for (const SchSymbol& symbol : all.symbols) {
        const std::string words = wordOf(symbol);
        const Chip::Family family = familyOf(words);
        if (symbol.symbol.power || symbol.reference.empty()) continue;
        const std::string kind = family == Chip::Family::Esp32 ? espKind(words) : std::string();
        std::vector<ChipPin> pins;
        for (const SymbolPin& pin : symbol.symbol.pins) {
            if (pin.unit != 0 && symbol.symbol.units > 1 && pin.unit != symbol.unit) continue;
            ChipPin entry;
            entry.number = pin.number, entry.name = pin.name;
            const std::string name = upper(pin.name);
            if (family == Chip::Family::Stm32 || family == Chip::Family::Avr || family == Chip::Family::Samd) {
                if (!portPin(name, entry.port, entry.gpio)) continue;
            } else if (family == Chip::Family::Nrf52) {
                // "P0.13", "P1.02"
                for (std::size_t at = name.find('P'); at != std::string::npos && entry.gpio < 0; at = name.find('P', at + 1)) {
                    if (at + 3 < name.size() && (name[at + 1] == '0' || name[at + 1] == '1' || name[at + 1] == '2') && (name[at + 2] == '.' || name[at + 2] == '_') && digit(name[at + 3])) {
                        int bit = name[at + 3] - '0';
                        if (at + 4 < name.size() && digit(name[at + 4])) bit = bit * 10 + (name[at + 4] - '0');
                        entry.gpio = 32 * (name[at + 1] - '0') + bit;
                    }
                }
                if (entry.gpio < 0) continue;
            } else {
                entry.gpio = numberAfter(name, {"GPIO", "IO", "GP"});
                if (entry.gpio < 0 && family == Chip::Family::Esp32) {
                    entry.gpio = espNamed(kind, name);
                    for (std::size_t from = 0; entry.gpio < 0 && from < name.size();) {
                        std::size_t to = name.find_first_of("/ ()", from);
                        if (to == std::string::npos) to = name.size();
                        entry.gpio = espNamed(kind, name.substr(from, to - from));
                        from = to + 1;
                    }
                }
                if (entry.gpio < 0) continue;
                if (family == Chip::Family::Esp32) entry.remark = espRemark(kind, entry.gpio);
            }
            if (const auto net = netOf.find({symbol.reference, pin.number}); net != netOf.end() && net->second->pins.size() > 1) {
                entry.net = net->second->name;
                for (const auto& [reference, number] : net->second->pins) {
                    if (reference == symbol.reference || entry.others.size() >= 6) continue;
                    std::string words2 = described(reference);
                    const std::string letters = lettersOf(reference);
                    // Through a resistor: what is behind it, unless that is a supply (then it only pulls).
                    if (letters == "R" || letters == "RN" || letters == "FB") {
                        std::string behind;
                        const auto part = partOf.find(reference);
                        if (part != partOf.end() && part->second->symbol.pins.size() == 2) {
                            for (const SymbolPin& other : part->second->symbol.pins) {
                                if (other.number == number) continue;
                                const auto far = netOf.find({reference, other.number});
                                if (far == netOf.end()) continue;
                                if (isSupply(far->second->name)) {
                                    behind = far->second->name;
                                } else {
                                    for (const auto& [next, unused] : far->second->pins) if (next != reference && next != symbol.reference && behind.empty()) behind = described(next);
                                }
                            }
                        }
                        if (!behind.empty()) words2 += " -> " + behind;
                    } else if (const auto part = partOf.find(reference); part != partOf.end()) {
                        for (const SymbolPin& other : part->second->symbol.pins) if (other.number == number && !other.name.empty() && other.name != number) { words2 += " (" + other.name + ")"; break; }
                    }
                    if (std::find(entry.others.begin(), entry.others.end(), words2) == entry.others.end()) entry.others.push_back(words2);
                }
            } else if (net != netOf.end() && isNamed(net->second->name)) {
                entry.net = net->second->name;
            }
            pins.push_back(std::move(entry));
        }
        if (pins.empty()) continue;
        // A chip nobody knows is one when many of its pins are numbered as those of a program are.
        if (family == Chip::Family::None && pins.size() < 8) continue;
        Chip& chip = chips[symbol.reference];
        if (chip.reference.empty()) {
            chip.reference = symbol.reference;
            chip.part = symbol.value.empty() || symbol.value == symbol.reference ? symbol.symbol.name : symbol.value;
            chip.family = family == Chip::Family::None ? Chip::Family::Other : family;
        }
        for (ChipPin& pin : pins) {
            const bool there = std::any_of(chip.pins.begin(), chip.pins.end(), [&](const ChipPin& p) { return p.number == pin.number; });
            if (!there) chip.pins.push_back(std::move(pin));
        }
    }
    std::vector<Chip> found;
    for (auto& [reference, chip] : chips) {
        std::stable_sort(chip.pins.begin(), chip.pins.end(), [](const ChipPin& a, const ChipPin& b) { return a.port != b.port ? a.port < b.port : a.gpio < b.gpio; });
        // Names: the last part of the path; with the sheet before it where two would be the same.
        std::map<std::string, std::set<std::string>> same;
        const auto last = [](const std::string& net) { return net.substr(net.rfind('/') == std::string::npos ? 0 : net.rfind('/') + 1); };
        for (ChipPin& pin : chip.pins) if (isNamed(pin.net) && !isSupply(pin.net)) pin.macro = macroOf(last(pin.net)), same[pin.macro].insert(pin.net);
        std::map<std::string, int> used;
        for (ChipPin& pin : chip.pins) {
            if (pin.macro.empty()) continue;
            if (same[pin.macro].size() > 1) pin.macro = macroOf(pin.net);
            // Two pins on one net: both are told, the second with a number.
            if (const int before = used[pin.macro]++; before > 0) pin.macro += "_" + std::to_string(before + 1);
        }
        found.push_back(std::move(chip));
    }
    std::stable_sort(found.begin(), found.end(), [](const Chip& a, const Chip& b) {
        const bool ka = a.family != Chip::Family::Other, kb = b.family != Chip::Family::Other;
        return ka != kb ? ka : a.pins.size() > b.pins.size();
    });
    return found;
}

PinFormat usualFormat(Chip::Family family) {
    switch (family) {
        case Chip::Family::Esp32: return PinFormat::EspIdf;
        case Chip::Family::Stm32: return PinFormat::Stm32Hal;
        case Chip::Family::Rp2: return PinFormat::PicoSdk;
        case Chip::Family::Avr: return PinFormat::AvrPorts;
        default: return PinFormat::Arduino;
    }
}

bool parsePinFormat(const std::string& name, PinFormat& format) {
    static const std::map<std::string, PinFormat> names = {{"arduino", PinFormat::Arduino}, {"esp-idf", PinFormat::EspIdf}, {"stm32-hal", PinFormat::Stm32Hal},
                                                           {"pico-sdk", PinFormat::PicoSdk}, {"avr", PinFormat::AvrPorts}, {"json", PinFormat::Json}};
    const auto known = names.find(name);
    if (known == names.end()) return false;
    format = known->second;
    return true;
}

std::string pinHeader(const Chip& chip, PinFormat format, const std::string& boardName, const std::string& revision) {
    const auto pinName = [](const ChipPin& pin) { return pin.port.empty() ? "GPIO" + std::to_string(pin.gpio) : "P" + pin.port + std::to_string(pin.gpio); };
    if (format == PinFormat::Json) {
        std::string out = "{\n  \"board\": \"" + escaped(boardName) + "\",\n  \"revision\": \"" + escaped(revision) + "\",\n  \"chip\": \"" + escaped(chip.part) + "\",\n  \"reference\": \"" + escaped(chip.reference) + "\",\n  \"pins\": [";
        bool first = true;
        for (const ChipPin& pin : chip.pins) {
            out += first ? "\n" : ",\n";
            first = false;
            out += "    {\"pin\": \"" + escaped(pin.number) + "\", \"name\": \"" + pinName(pin) + "\", \"gpio\": " + std::to_string(pin.gpio) + ", \"port\": \"" + pin.port + "\", \"net\": \"" + escaped(pin.net) + "\", \"signal\": \"" + pin.macro + "\", \"on_it\": [";
            for (std::size_t i = 0; i < pin.others.size(); ++i) out += (i ? ", \"" : "\"") + escaped(pin.others[i]) + "\"";
            out += "], \"remark\": \"" + escaped(pin.remark) + "\"}";
        }
        return out + "\n  ]\n}\n";
    }
    std::string out = "/* " + comment(boardName.empty() ? "Board" : boardName) + (revision.empty() ? "" : ", revision " + comment(revision)) + ": the pins of " + comment(chip.reference + ", " + chip.part) +
                      ".\n * Made by ctrlBOARD from the schematic. Do not edit: make it anew when the schematic changes. */\n#pragma once\n\n";
    if (format == PinFormat::EspIdf) out += "#include \"driver/gpio.h\"\n\n";
    if (format == PinFormat::Stm32Hal) out += "/* Include the HAL of your chip first, for example stm32f4xx_hal.h. */\n\n";
    if (format == PinFormat::AvrPorts) out += "#include <avr/io.h>\n\n";
    std::size_t widest = 0;
    for (const ChipPin& pin : chip.pins) widest = std::max(widest, pin.macro.size());
    const auto defined = [&](const std::string& name, const std::string& value, const std::string& about) {
        std::string line = "#define " + name;
        line += std::string(std::max<std::size_t>(1, widest + 18 > line.size() ? widest + 18 - line.size() : 1), ' ') + value;
        if (!about.empty()) line += std::string(line.size() < 48 ? 48 - line.size() : 1, ' ') + "/* " + about + " */";
        out += line + "\n";
    };
    std::vector<const ChipPin*> unnamed, open;
    for (const ChipPin& pin : chip.pins) {
        if (pin.macro.empty()) {
            if (pin.net.empty()) open.push_back(&pin);
            else unnamed.push_back(&pin);
            continue;
        }
        std::string about;
        for (const std::string& other : pin.others) about += (about.empty() ? "" : ", ") + other;
        if (!pin.remark.empty()) about += (about.empty() ? "" : "; ") + pin.remark;
        about = comment(about);
        const std::string number = std::to_string(pin.gpio);
        switch (format) {
            case PinFormat::EspIdf: defined("PIN_" + pin.macro, "GPIO_NUM_" + number, about); break;
            case PinFormat::Stm32Hal:
                defined(pin.macro + "_GPIO_Port", "GPIO" + pin.port, about);
                defined(pin.macro + "_Pin", "GPIO_PIN_" + number, "");
                break;
            case PinFormat::AvrPorts:
                defined(pin.macro + "_PORT", "PORT" + pin.port, about);
                defined(pin.macro + "_DDR", "DDR" + pin.port, "");
                defined(pin.macro + "_PIN", "PIN" + pin.port, "");
                defined(pin.macro + "_BIT", number, "");
                break;
            case PinFormat::PicoSdk: defined("PIN_" + pin.macro, number + "u", about); break;
            default: defined("PIN_" + pin.macro, pin.port.empty() ? number : "P" + pin.port + number, about); break;
        }
    }
    if (!unnamed.empty()) {
        out += "\n/* On nets without a name of their own. Name the net in the schematic to have the pin above.\n";
        for (const ChipPin* pin : unnamed) {
            out += " *   " + pinName(*pin) + ":";
            for (std::size_t i = 0; i < pin->others.size(); ++i) out += (i ? ", " : " ") + comment(pin->others[i]);
            if (isNamed(pin->net)) out += ' ' + comment(pin->net);
            out += pin->remark.empty() ? "\n" : " (" + pin->remark + ")\n";
        }
        out += " */\n";
    }
    if (!open.empty()) {
        out += "\n/* Free:";
        std::size_t width = 8;
        for (const ChipPin* pin : open) {
            const std::string name = ' ' + pinName(*pin);
            if (width + name.size() > 96) out += "\n *      ", width = 8;
            out += name, width += name.size();
        }
        out += " */\n";
    }
    return out;
}

}  // namespace ctrlboard::core
