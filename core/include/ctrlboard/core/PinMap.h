#pragma once

// What is on which pin of a microcontroller, from the schematic: a header for its firmware, or a table.

#include <string>
#include <vector>

#include "ctrlboard/core/Schematic.h"

namespace ctrlboard::core {

struct ChipPin {
    std::string number;        // of the part: "12"
    std::string name;          // as the symbol has it: "GPIO4/ADC1_CH3", "PA5"
    std::string port;          // "A" of PA5; empty for chips that number all their pins
    int gpio = -1;             // 4; the bit of its port
    std::string net;           // as in the schematic; empty when it is not connected
    std::string macro;         // "LED_RED"; empty for nets without a name of their own
    std::vector<std::string> others;   // what is on the net: "D3 LED red", "R4 1k -> D3"
    std::string remark;        // "input only", "read at start (strapping pin)"
};

struct Chip {
    enum class Family { None, Esp32, Stm32, Rp2, Avr, Nrf52, Samd, Other };
    std::string reference;
    std::string part;          // "ESP32-S3-WROOM-1"
    Family family = Family::None;
    std::vector<ChipPin> pins;         // its signals, in the order of their numbers
};
// The parts of the schematic with pins a program can use, the one with the most of them first.
std::vector<Chip> findChips(const Schematic& schematic);

enum class PinFormat { Arduino, EspIdf, Stm32Hal, PicoSdk, AvrPorts, Json };
// The one that suits the chip.
PinFormat usualFormat(Chip::Family family);
bool parsePinFormat(const std::string& name, PinFormat& format);   // "arduino", "esp-idf", "stm32-hal", "pico-sdk", "avr", "json"
// The header ("board.h"), or the table as JSON. The same schematic gives the same text, so that it can be kept in git.
std::string pinHeader(const Chip& chip, PinFormat format, const std::string& boardName, const std::string& revision = {});

}  // namespace ctrlboard::core
