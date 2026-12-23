// The pins of a microcontroller for its firmware.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "ctrlboard/core/BasicLibrary.h"
#include "ctrlboard/core/PinMap.h"
#include "ctrlboard/core/Schematic.h"

using namespace ctrlboard::core;

namespace {

SchSymbol part(const std::string& reference, const std::string& value, const SymbolDef& symbol, Point at) {
    SchSymbol placed;
    placed.reference = reference, placed.value = value, placed.symbol = symbol, placed.position = at;
    return placed;
}
// A net name on a pin.
void name(Schematic& sheet, const std::string& reference, const std::string& pin, const std::string& net) {
    for (const SchSymbol& symbol : sheet.symbols) {
        if (symbol.reference != reference) continue;
        for (const SymbolPin& p : symbol.symbol.pins) {
            if (p.number != pin) continue;
            SchLabel label;
            label.net = net, label.at = pinPosition(symbol, p);
            sheet.labels.push_back(label);
        }
    }
}
const ChipPin& pinOf(const Chip& chip, const std::string& number) {
    return *std::find_if(chip.pins.begin(), chip.pins.end(), [&](const ChipPin& pin) { return pin.number == number; });
}

}  // namespace

TEST_CASE("The pins of an ESP32 for its firmware") {
    Schematic sheet;
    const SymbolDef chip = makeBoxSymbol("ESP32-S3-WROOM-1", "U", {{"1", "GND", "left"}, {"2", "3V3", "left"}, {"3", "EN", "left"}, {"4", "IO4", "left"}, {"5", "GPIO5/ADC1_CH4", "left"},
                                                                    {"6", "TXD0", "right"}, {"7", "IO0", "right"}, {"8", "IO19", "right"}, {"9", "IO21", "right"}, {"10", "IO38", "right"}});
    const auto symbols = basicSymbols();
    sheet.symbols = {part("U1", "ESP32-S3-WROOM-1-N8", chip, {0, 0}), part("R1", "1k", symbols.at("R"), {fromMm(100), 0}), part("D1", "red", symbols.at("LED"), {fromMm(150), 0}),
                     part("R2", "10k", symbols.at("R"), {fromMm(200), 0})};
    const auto pins = [&](const std::string& reference) { return sheet.symbols[reference == "R1" ? 1 : reference == "D1" ? 2 : 3].symbol.pins; };
    name(sheet, "U1", "4", "LED red"), name(sheet, "R1", pins("R1")[0].number, "LED red");
    name(sheet, "R1", pins("R1")[1].number, "LED_A"), name(sheet, "D1", pins("D1")[0].number, "LED_A");
    name(sheet, "U1", "5", "~{RESET_OUT}");
    name(sheet, "U1", "6", "TX"), name(sheet, "R2", pins("R2")[0].number, "TX"), name(sheet, "R2", pins("R2")[1].number, "+3V3");
    name(sheet, "U1", "7", "BOOT"), name(sheet, "U1", "8", "USB_D-"), name(sheet, "U1", "1", "GND");
    const std::vector<Chip> chips = findChips(sheet);
    REQUIRE(chips.size() == 1);
    const Chip& u1 = chips[0];
    REQUIRE(u1.family == Chip::Family::Esp32);
    REQUIRE(u1.pins.size() == 7);   // no supply, no EN
    REQUIRE(pinOf(u1, "4").gpio == 4);
    REQUIRE(pinOf(u1, "4").macro == "LED_RED");
    REQUIRE(pinOf(u1, "4").others == std::vector<std::string>{"R1 1k -> D1 red"});
    REQUIRE(pinOf(u1, "5").macro == "RESET_OUT_N");
    REQUIRE(pinOf(u1, "6").gpio == 43);
    REQUIRE(pinOf(u1, "6").others == std::vector<std::string>{"R2 10k -> +3V3"});
    REQUIRE(pinOf(u1, "7").remark.find("strapping") != std::string::npos);
    REQUIRE(pinOf(u1, "8").macro == "USB_D_N");
    REQUIRE(pinOf(u1, "9").net.empty());

    const std::string idf = pinHeader(u1, PinFormat::EspIdf, "Demo */ board", "2");
    REQUIRE(idf.find("#define PIN_LED_RED") != std::string::npos);
    REQUIRE(idf.find("GPIO_NUM_4 ") != std::string::npos);
    REQUIRE(idf.find("driver/gpio.h") != std::string::npos);
    REQUIRE(idf.find("Demo */") == std::string::npos);   // a name does not end the comment
    REQUIRE(idf.find("Free: GPIO21 GPIO38") != std::string::npos);
    REQUIRE(idf == pinHeader(findChips(sheet)[0], PinFormat::EspIdf, "Demo */ board", "2"));
    REQUIRE(pinHeader(u1, PinFormat::Arduino, "Demo").find("GPIO_NUM") == std::string::npos);
    const nlohmann::json table = nlohmann::json::parse(pinHeader(u1, PinFormat::Json, "a \"b\" \\", "1"));
    REQUIRE(table["pins"].size() == 7);
    REQUIRE(table["board"] == "a \"b\" \\");
    REQUIRE(table["pins"][1]["signal"] == "LED_RED");
}

TEST_CASE("The pins of an STM32, an AVR and an nRF52, and two pins on one net") {
    Schematic sheet;
    const SymbolDef stm = makeBoxSymbol("STM32F405RGT6", "U", {{"14", "PA0", "left"}, {"46", "PA13/SWDIO", "left"}, {"3", "PC14-OSC32_IN", "left"}, {"60", "BOOT0", "right"}, {"32", "VDD", "right"}, {"5", "PH0", "right"}});
    const SymbolDef avr = makeBoxSymbol("ATmega328P-AU", "U", {{"17", "PB5(SCK)", "left"}, {"29", "PC6/~{RESET}", "left"}, {"18", "AVCC", "left"}});
    const SymbolDef nrf = makeBoxSymbol("nRF52840-QIAA", "U", {{"A1", "P0.13", "left"}, {"A2", "P1.02/NFC", "left"}, {"A3", "DEC1", "left"}});
    const SymbolDef other = makeBoxSymbol("TPS54331", "U", {{"1", "PH", "left"}, {"2", "EN", "left"}, {"3", "GND", "left"}});
    sheet.symbols = {part("U1", "STM32F405RGT6", stm, {0, 0}), part("U2", "ATmega328P", avr, {fromMm(100), 0}), part("U3", "", nrf, {fromMm(200), 0}), part("U4", "TPS54331", other, {fromMm(300), 0})};
    name(sheet, "U1", "14", "GATE"), name(sheet, "U1", "3", "GATE"), name(sheet, "U2", "17", "LED"), name(sheet, "U3", "A2", "LED");
    const std::vector<Chip> chips = findChips(sheet);
    REQUIRE(chips.size() == 3);
    REQUIRE(chips[0].reference == "U1");
    REQUIRE(chips[0].pins.size() == 4);
    REQUIRE(pinOf(chips[0], "14").macro == "GATE");
    REQUIRE(pinOf(chips[0], "3").macro == "GATE_2");
    const std::string hal = pinHeader(chips[0], PinFormat::Stm32Hal, "x");
    REQUIRE(hal.find("#define GATE_GPIO_Port") != std::string::npos);
    REQUIRE(hal.find("GPIO_PIN_14") != std::string::npos);
    const Chip& u2 = *std::find_if(chips.begin(), chips.end(), [](const Chip& c) { return c.reference == "U2"; });
    REQUIRE(pinOf(u2, "17").port == "B");
    REQUIRE(pinHeader(u2, PinFormat::AvrPorts, "x").find("DDRB") != std::string::npos);
    const Chip& u3 = *std::find_if(chips.begin(), chips.end(), [](const Chip& c) { return c.reference == "U3"; });
    REQUIRE(pinOf(u3, "A2").gpio == 34);
    REQUIRE(findChips(Schematic{}).empty());
}
