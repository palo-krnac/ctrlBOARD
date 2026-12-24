// Projects of EasyEDA: Standard (JSON) and Pro (version 2 and 3), small ones made for the tests.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Geometry.h"
#include "ctrlboard/core/Zones.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/EasyEdaImport.h"
#include "ctrlboard/io/Outputs.h"

using namespace ctrlboard;
using namespace ctrlboard::core;

namespace {

bool isNear(Coord value, double mm, double by = 0.002) { return std::abs(toMm(value) - mm) < by; }
bool isAt(Point p, double x, double y, double by = 0.002) { return isNear(p.x, x, by) && isNear(p.y, y, by); }

std::string listOf(const std::vector<std::string>& items) {
    std::string text = "[";
    for (const std::string& item : items) {
        if (text.size() > 1) text += ",";
        text += "\"";
        for (char c : item) {
            if (c == '"' || c == '\\') text += '\\';
            text += c;
        }
        text += "\"";
    }
    return text + "]";
}

std::string joined(const std::vector<std::string>& parts) {
    std::string text;
    for (const std::string& part : parts) text += (text.empty() ? "" : "#@$") + part;
    return text;
}

// 10 mil a unit, y down, the origin at 4000, 3000: 100 x 60 units are 25.4 x 15.24 mm.
std::string standardBoard(const std::vector<std::string>& more = {}, const std::string& outline = "TRACK~1~10~~4000 3000 4100 3000 4100 2940 4000 2940 4000 3000~o1~0") {
    std::vector<std::string> shapes = {
        outline,
        "TRACK~2~1~SIG~4020 2990 4040 2990~t1~0",
        "ARC~2~2~GND~M 4060 2990 A 10 10 0 0 1 4070 2980~~a1~0",
        "VIA~4050~2970~2.4~GND~0.6~v1~0",
        "HOLE~4010~2950~5~h1~0",
        // A chip resistor on the front, turned by 90 degrees; its pads one over the other.
        joined({"LIB~4030~2970~package`R0603`BOM_Manufacturer Part`RC0603`BOM_Supplier Part`C21190`~90~~r1~1~~~0~", "PAD~RECT~4030~2973~3~4~1~SIG~1~0~~90~p1~0~~Y~0", "PAD~RECT~4030~2967~3~4~1~GND~2~0~~90~p2~0~~Y~0",
                "TRACK~0.6~3~~4028 2970 4032 2970~s1~0", "TEXT~P~4034~2970~0.6~0~~3~~4.5~R1~M 4034 2967 L 4037 2967~~x1", "TEXT~N~4034~2975~0.6~0~~3~~4.5~10k~~none~x2"}),
        // The same on the back.
        joined({"LIB~4080~2970~package`R0603`~0~~r2~2~~~0~", "PAD~RECT~4083~2970~4~3~2~SIG~1~0~~0~p3~0~~Y~0", "PAD~RECT~4077~2970~4~3~2~GND~2~0~~0~p4~0~~Y~0",
                "TEXT~P~4080~2965~0.6~0~~4~~4.5~R2~~~x3"}),
        // A plug with a slotted hole and a pad of its own shape.
        joined({"LIB~4060~2950~package`PLUG`~0~~j1~1~~~0~", "PAD~OVAL~4055~2950~6~10~11~GND~1~1~~0~p5~6~~Y~0", "PAD~POLYGON~4065~2950~4~4~1~SIG~2~0~4063 2952 4067 2952 4067 2948 4065 2946 4063 2948~0~p6~0~~Y~0",
                "TEXT~P~4060~2942~0.6~0~~3~~4.5~J1~~~x4"}),
        "COPPERAREA~1~2~GND~M 4002 2998 L 4098 2998 L 4098 2942 L 4002 2942 Z~1~solid~z1~spoke~none~[]~0~n~1~1~2~1~yes~2",
        "SOLIDREGION~3~~M 4080 2990 L 4090 2990 L 4090 2985 L 4080 2985 Z M 4083 2989 L 4087 2989 L 4087 2986 L 4083 2986 Z~solid~f1",
        "SOLIDREGION~11~~M 4090 2960 L 4095 2960 L 4095 2950 L 4090 2950 Z~npth~c1",
        "SOLIDREGION~2~~M 4010 2975 L 4020 2975 L 4020 2965 L 4010 2965 Z~cutout~k1",
        "TEXT~L~4005~2996~0.8~0~0~3~~6~v1.0~~~x5",
    };
    shapes.insert(shapes.end(), more.begin(), more.end());
    return "{\"head\":{\"docType\":\"3\",\"editorVersion\":\"6.5.34\",\"x\":\"4000\",\"y\":\"3000\"},\"canvas\":\"CA~1000\",\"shape\":" + listOf(shapes) +
           ",\"layers\":[\"1~TopLayer~#FF0000~true~true~true~\",\"2~BottomLayer~#0000FF~true~false~true~\",\"21~Inner1~#999966~false~false~false~~\"],"
           "\"DRCRULE\":{\"Default\":{\"trackWidth\":1,\"clearance\":0.6,\"viaHoleDiameter\":2.4,\"viaHoleD\":1.2}}}";
}

std::string pinShape(const std::string& number, const std::string& name, int x, int y, int length) {
    const std::string at = std::to_string(x) + "~" + std::to_string(y);
    return "P~show~1~" + number + "~" + at + "~180~p" + number + "~0^^" + at + "^^M " + std::to_string(x) + " " + std::to_string(y) + " h " + std::to_string(length) +
           "~#880000^^1~0~0~0~" + name + "~start~~~#0000FF^^1~0~0~0~" + number + "~end~~~#0000FF^^0~0~0^^0~M 0 0 L 1 1";
}

std::string partShape(const std::string& reference, const std::string& value, const std::string& package, int x, int y, const std::vector<std::string>& pins) {
    std::vector<std::string> parts = {"LIB~" + std::to_string(x) + "~" + std::to_string(y) + "~package`" + package + "`spiceSymbolName`" + value + "`BOM_Manufacturer Part`MPN-" + value + "`~0~0~id" + reference + "~~~0~~yes~yes~~~",
                                      "T~P~" + std::to_string(x) + "~" + std::to_string(y - 25) + "~0~#000080~Arial~~~~~comment~" + reference + "~1~start~t1~0~pinpart",
                                      "T~N~" + std::to_string(x) + "~" + std::to_string(y - 15) + "~0~#000080~Arial~~~~~comment~" + value + "~1~start~t2~0~pinpart",
                                      "R~" + std::to_string(x - 10) + "~" + std::to_string(y - 10) + "~~~20~20~#880000~1~0~none~r~0~"};
    parts.insert(parts.end(), pins.begin(), pins.end());
    return joined(parts);
}

std::string sheetJson(const std::string& title, const std::vector<std::string>& shapes) {
    return "{\"docType\":\"1\",\"title\":\"" + title + "\",\"dataStr\":{\"head\":{\"docType\":\"1\",\"editorVersion\":\"6.5.34\"},\"canvas\":\"CA\",\"shape\":" + listOf(shapes) + "}}";
}

std::string standardSchematic() {
    const std::string first = sheetJson("Power", {
        partShape("U1.1", "LM358", "SOIC-8", 100, 100, {pinShape("1", "OUT", 120, 100, -10), pinShape("2", "-IN", 80, 95, 10), pinShape("3", "+IN", 80, 105, 10)}),
        partShape("R1", "10k", "R0603", 200, 100, {pinShape("1", "", 180, 100, 10), pinShape("2", "", 220, 100, -10)}),
        "W~120 100 180 100~#0099FF~1~0~none~w1~0",
        "W~220 100 240 100~#0099FF~1~0~none~w2~0",
        "F~part_netLabel_gnD~240~100~0~f1~~0^^240~100^^GND~#000000~228~126~0~start~1~Times New Roman~9pt~flag^^PL~240 110 240 100~#000000~1~0~transparent~g1~0^^PL~231 110 249 110~#000000~1~0~transparent~g2~0",
        // Two wires that cross: joined only by the dot at 60, 95.
        "W~80 95 40 95~#0099FF~1~0~none~w3~0", "W~60 70 60 120~#0099FF~1~0~none~w4~0", "J~60~95~2.5~#CC0000~j1~0",
        "W~50 60 50 130~#0099FF~1~0~none~w5~0",
        "N~60~70~0~#880000~VREF~n1~start~62~67~Times New Roman~7pt~0",
        "N~50~60~0~#880000~OTHER~n2~start~52~57~Times New Roman~7pt~0",
        "O~80~105~o1~M 76 101 L 84 109 M 84 101 L 76 109~#FF0000~0",
        "T~L~300~60~0~#000000~~9pt~~~~comment~A note\\nof two lines~1~start~x1~0~pinpart",
        "PL~300 100 400 100 400 150~#FF0000~1~1~none~d1~0",
        joined({"LIB~0~0~package`NONE`~~0~frame_lib_1~~~0~", "PL~0 0 1000 0~#000000~1~0~none~frame_tick"}),
    });
    const std::string second = sheetJson("Amp", {
        partShape("U1.2", "LM358", "SOIC-8", 100, 100, {pinShape("7", "OUT", 120, 100, -10), pinShape("6", "-IN", 80, 95, 10)}),
        "W~80 95 60 95~#0099FF~1~0~none~w6~0",
        "N~60~95~0~#880000~VREF~n3~start~62~92~Times New Roman~7pt~0",
        "F~part_netLabel_netPort~120~100~0~f2~~0^^120~100^^AUDIO~#0000FF~132~103~0~start~1~Times New Roman~8pt~flag^^PL~120 100 125 95 150 95~#0000FF~1~0~transparent~g3~0",
    });
    return "{\"editorVersion\":\"6.5.34\",\"docType\":\"5\",\"title\":\"Two sheets\",\"schematics\":[" + first + "," + second + "]}";
}

const Footprint& partOf(const Board& board, const std::string& reference) {
    const int index = board.findFootprint(reference);
    if (index < 0) throw std::runtime_error("no part " + reference);
    return board.footprints[static_cast<std::size_t>(index)];
}

std::string netOf(const Board& board, const std::string& reference, const std::string& number) {
    for (const Pad& pad : partOf(board, reference).pads) if (pad.name == number) return board.nets[static_cast<std::size_t>(pad.net)].name;
    return "?";
}

// Reference.pin of everything on the net.
std::set<std::string> pinsOf(const Schematic& schematic, const std::string& net) {
    std::set<std::string> pins;
    for (const SchNet& one : findSchematicNets(schematic).nets) {
        if (one.name == net) for (const auto& [reference, pin] : one.pins) pins.insert(reference + "." + pin);
    }
    return pins;
}

bool told(const io::KicadProjectReport& report, const std::string& words) {
    return std::any_of(report.notes.begin(), report.notes.end(), [&](const std::string& note) { return note.find(words) != std::string::npos; });
}

struct Folder {
    std::filesystem::path path;
    explicit Folder(const char* name) : path(std::filesystem::temp_directory_path() / name) {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~Folder() {
        std::error_code failed;
        std::filesystem::remove_all(path, failed);
    }
    std::string put(const std::string& name, const std::string& text) const {
        std::ofstream(path / name, std::ios::binary) << text;
        return (path / name).string();
    }
};

// ---- a project of Pro: a resistor on the back between SIG and GND, a two-part amplifier on the front ----

std::map<std::string, std::string> proFiles() {
    std::map<std::string, std::string> files;
    files["project.json"] =
        R"({"schematics":{"s1":{"name":"Main","sheets":[{"name":"One","id":1,"uuid":"p1"},{"name":"Two","id":2,"uuid":"p2"}]}},"pcbs":{"b1":"Board","b2":"Spare"},)"
        R"("symbols":{"yr":{"title":"RES","type":2},"yg":{"title":"Ground","type":18},"ya":{"title":"AMP","type":2}},)"
        R"("footprints":{"fr":{"title":"R0603"},"fa":{"title":"SOIC"}},)"
        R"("devices":{"dr":{"title":"RC0603","attributes":{"Symbol":"yr","Footprint":"fr","Designator":"R?","Value":"10k","Name":"={Value} 1%","Manufacturer Part":"RC-10K","Supplier Part":"C1234"}},)"
        R"("da":{"title":"LM358","attributes":{"Symbol":"ya","Footprint":"fa","Designator":"U?","Name":"={Manufacturer Part}","Manufacturer Part":"LM358"}},)"
        R"("dg":{"title":"GND","attributes":{"Symbol":"yg","Global Net Name":"GND"}}},)"
        R"("boards":{"Amplifier":{"schematic":"s1","pcb":"b1"}}})";
    files["SYMBOL/yr.esym"] = "[\"DOCTYPE\",\"SYMBOL\",\"1.1\"]\n[\"HEAD\",{\"symbolType\":2}]\n[\"PART\",\"RES.1\",{}]\n"
                              "[\"RECT\",\"e1\",-10,-4,10,4,0,0,0,\"st1\",0]\n"
                              "[\"PIN\",\"e2\",1,1,-20,0,10,0,null,0,0]\n[\"ATTR\",\"e3\",\"e2\",\"NUMBER\",\"1\",0,0,0,0,0,\"st1\",0]\n"
                              "[\"PIN\",\"e4\",1,1,20,0,10,180,null,0,0]\n[\"ATTR\",\"e5\",\"e4\",\"NUMBER\",\"2\",0,0,0,0,0,\"st1\",0]\n";
    files["SYMBOL/yg.esym"] = "[\"HEAD\",{\"symbolType\":18}]\n[\"PART\",\"\",{}]\n[\"PIN\",\"e1\",1,1,0,0,5,270,null,0,0]\n[\"POLY\",\"e2\",[-9,-10,9,-10],false,\"st1\",0]\n";
    files["SYMBOL/ya.esym"] = "[\"HEAD\",{\"symbolType\":2}]\n[\"PART\",\"AMP.1\",{}]\n[\"RECT\",\"e1\",-10,-10,10,10,0,0,0,\"st1\",0]\n"
                              "[\"PIN\",\"e2\",1,1,20,0,10,180,null,0,0]\n[\"ATTR\",\"e3\",\"e2\",\"NUMBER\",\"1\",0,1,0,0,0,\"st1\",0]\n"
                              "[\"PART\",\"AMP.2\",{}]\n[\"RECT\",\"e4\",-10,-10,10,10,0,0,0,\"st1\",0]\n"
                              "[\"PIN\",\"e5\",1,1,20,0,10,180,null,0,0]\n[\"ATTR\",\"e6\",\"e5\",\"NUMBER\",\"7\",0,1,0,0,0,\"st1\",0]\n";
    // R1 stands upright: pin 1 below, on GND, pin 2 above, on SIG.
    files["SHEET/s1/1.esch"] =
        "[\"DOCTYPE\",\"SCH\",\"1.1\"]\n[\"COMPONENT\",\"c1\",\"RES.1\",100,100,90,0,{},0]\n[\"ATTR\",\"a1\",\"c1\",\"Designator\",\"R1\",0,1,110,100,0,\"st1\",0]\n[\"ATTR\",\"a2\",\"c1\",\"Device\",\"dr\",0,0,null,null,0,\"st1\",0]\n"
        "[\"COMPONENT\",\"c2\",\"\",100,70,0,0,{},0]\n[\"ATTR\",\"a3\",\"c2\",\"Device\",\"dg\",0,0,null,null,0,\"st1\",0]\n"
        "[\"WIRE\",\"w1\",[[100,80,100,70]],\"st1\",0]\n[\"ATTR\",\"a4\",\"w1\",\"NET\",\"GND\",0,0,100,75,0,\"st1\",0]\n"
        "[\"COMPONENT\",\"c3\",\"AMP.1\",60,120,0,0,{},0]\n[\"ATTR\",\"a5\",\"c3\",\"Designator\",\"U1\",0,1,50,140,0,\"st1\",0]\n[\"ATTR\",\"a6\",\"c3\",\"Device\",\"da\",0,0,null,null,0,\"st1\",0]\n"
        "[\"WIRE\",\"w2\",[[80,120,100,120]],\"st1\",0]\n[\"ATTR\",\"a7\",\"w2\",\"NET\",\"SIG\",0,1,90,122,0,\"st1\",0]\n";
    files["SHEET/s1/2.esch"] =
        "[\"COMPONENT\",\"c1\",\"AMP.2\",60,120,0,0,{},0]\n[\"ATTR\",\"a1\",\"c1\",\"Designator\",\"U1\",0,1,50,140,0,\"st1\",0]\n[\"ATTR\",\"a2\",\"c1\",\"Device\",\"da\",0,0,null,null,0,\"st1\",0]\n"
        "[\"ATTR\",\"a3\",\"c1e5\",\"NO_CONNECT\",\"yes\",0,0,0,0,0,\"st1\",0]\n";
    // Thousandths of an inch, y up. R0603: pad 1 on the left, 2 on the right.
    files["FOOTPRINT/fr.efoo"] = "[\"DOCTYPE\",\"FOOTPRINT\",\"1.3\"]\n[\"CANVAS\",0,0,\"mil\",5,5]\n[\"PAD\",\"e1\",0,\"\",1,\"1\",-30,0,0,null,[\"RECT\",30,40,0],[],0,0,0,1,0,2,2,0,0,0]\n"
                                 "[\"PAD\",\"e2\",0,\"\",1,\"2\",30,0,0,null,[\"RECT\",30,40,50],[],0,0,0,1,0,2,2,0,0,0]\n[\"POLY\",\"e3\",0,\"\",3,6,[-10,25,\"L\",10,25],0]\n";
    files["FOOTPRINT/fa.efoo"] = "[\"CANVAS\",0,0,\"mil\",5,5]\n[\"PAD\",\"e1\",0,\"\",1,\"1\",-50,0,0,null,[\"OVAL\",20,60],[],0,0,0,1,0,2,2,0,0,0]\n"
                                 "[\"PAD\",\"e2\",0,\"\",12,\"7\",50,0,0,[\"SLOT\",60,30],[\"OVAL\",60,90],[],0,0,90,1,0,2,2,0,0,0]\n";
    files["PCB/b1.epcb"] =
        "[\"DOCTYPE\",\"PCB\",\"1.6\"]\n[\"CANVAS\",0,0,\"mil\",5,5]\n[\"LAYER\",1,\"TOP\",\"Top Layer\",3,\"#ff0000\",1,\"#ff0000\",1]\n[\"LAYER\",15,\"SIGNAL\",\"Inner1\",3,\"#ff0000\",1,\"#ff0000\",1]\n"
        "[\"LAYER\",16,\"SIGNAL\",\"Inner2\",3,\"#ff0000\",1,\"#ff0000\",1]\n[\"LAYER\",17,\"SIGNAL\",\"Inner3\",0,\"#ff0000\",1,\"#ff0000\",1]\n"
        "[\"LAYER_PHYS\",5,\"\",0.394,3.3,0.02,1]\n[\"LAYER_PHYS\",1,null,1.4,null,null,1]\n[\"LAYER_PHYS\",101,\"PP\",8,4.2,0,1]\n[\"LAYER_PHYS\",15,null,0.6,null,null,1]\n[\"LAYER_PHYS\",102,\"FR4\",42,4.5,0,1]\n"
        "[\"LAYER_PHYS\",16,null,0.6,null,null,1]\n[\"LAYER_PHYS\",103,\"PP\",8,4.2,0,1]\n[\"LAYER_PHYS\",2,null,1.4,null,null,1]\n"
        "[\"RULE\",\"1\",\"safeClearance\",1,[\"mil\",[[5],[6,6]]]]\n[\"RULE\",\"1\",\"tight\",0,[\"mil\",[[3.5],[6,6]]]]\n[\"RULE\",\"3\",\"trackWidth\",1,[\"mil\",4,7,100]]\n[\"RULE\",\"3\",\"wide\",0,[\"mil\",10,20,100]]\n"
        "[\"RULE\",\"7\",\"copperRegion\",1,[\"mil\",12,10,\"0\",9,11,90,\"0\",\"0\",10,10,90]]\n[\"RULE\",\"7\",\"solid\",0,[\"mil\",6,6,\"1\",6,6,90,\"0\",\"0\",6,6,90]]\n"
        "[\"RULE_SELECTOR\",[\"NET\",\"GND\"],4,{\"3\":\"wide\"}]\n[\"RULE_SELECTOR\",[\"POUR\",\"z2\"],2,{\"7\":\"solid\"}]\n[\"RULE_SELECTOR\",[\"REGION\",\"g2\"],2,{\"1\":\"tight\"}]\n"
        "[\"POLY\",\"o1\",0,\"\",11,10,[\"R\",0,1000,2000,1000,0,100],0]\n[\"FILL\",\"o2\",0,\"\",12,1,0,[[\"CIRCLE\",1800,200,50]],0]\n"
        "[\"COMPONENT\",\"k1\",0,2,500,500,90,{},0]\n[\"ATTR\",\"n1\",0,\"k1\",4,560,520,\"Designator\",\"R1\",0,1,\"default\",45,6,0,0,3,90,0,0,0,0]\n[\"ATTR\",\"n2\",0,\"k1\",4,null,null,\"Device\",\"dr\",0,0,\"default\",45,6,0,0,3,0,0,0,0,0]\n"
        "[\"PAD_NET\",\"k1\",\"1\",\"GND\",\"e1\"]\n[\"PAD_NET\",\"k1\",\"2\",\"SIG\",\"e2\"]\n"
        "[\"COMPONENT\",\"k2\",0,1,1000,500,0,{},0]\n[\"ATTR\",\"n3\",0,\"k2\",3,900,600,\"Designator\",\"U1\",0,1,\"default\",45,6,0,0,3,0,0,0,0,0]\n[\"ATTR\",\"n4\",0,\"k2\",3,null,null,\"Device\",\"da\",0,0,\"default\",45,6,0,0,3,0,0,0,0,0]\n"
        "[\"PAD_NET\",\"k2\",\"1\",\"SIG\",\"e1\"]\n"
        "[\"LINE\",\"t1\",0,\"SIG\",2,500,530,700,530,10,0]\n[\"ARC\",\"t2\",0,\"SIG\",2,700,530,800,630,90,10,0]\n[\"VIA\",\"v1\",0,\"SIG\",\"\",800,630,12,24,0,-1000,-1000,0]\n"
        "[\"STRING\",\"t1\",0,1,100,300,\"CU\",\"default\",45,6,0,0,3,0,0,0,0]\n"
        "[\"POUR\",\"z1\",0,\"GND\",2,0.2,\"BACK\",3,[[\"R\",20,980,1960,960,0,0]],[\"SOLID\",6],0,0]\n[\"POUR\",\"z2\",0,\"GND\",15,0.2,\"PLANE\",1,[[\"R\",20,980,1960,960,0,0]],[\"SOLID\",6],0,0]\n"
        "[\"REGION\",\"g1\",0,1,1,[2,5],[[1500,800,\"L\",1600,800,1600,700,1500,700,1500,800]],0]\n[\"REGION\",\"g2\",0,1,1,[],[[900,600,\"L\",1100,600,1100,400,900,400,900,600]],0]\n"
        "[\"PAD\",\"h1\",0,\"\",12,\"1\",200,200,0,[\"ROUND\",120,120],[\"ELLIPSE\",120,120],[],0,0,0,0,0,null,null,null,null,0]\n"
        "[\"STRING\",\"x1\",0,3,300,900,\"PRO\",\"default\",60,8,0,0,3,0,0,0,0,0]\n";
    files["PCB/b2.epcb"] = "[\"DOCTYPE\",\"PCB\",\"1.6\"]\n[\"POLY\",\"o1\",0,\"\",11,10,[\"R\",0,100,300,100,0,0],0]\n";
    return files;
}

}  // namespace

TEST_CASE("a board of EasyEDA Standard comes over as it is drawn", "[io][easyeda]") {
    Board board;
    io::KicadProjectReport report;
    io::importEasyEdaBoard(standardBoard(), board, &report);
    CHECK(board.copperLayers == 2);
    REQUIRE(board.outline.size() == 4);
    Point high{};
    for (Point p : board.outline) high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    CHECK(isAt(high, 25.4, 15.24));
    REQUIRE(board.cutouts.size() == 1);
    CHECK(isNear(board.rules.clearance, 0.1524));
    CHECK(isNear(board.rules.trackWidth, 0.254));
    CHECK(isNear(board.rules.viaDrill, 0.3048));

    // R1, turned by 90 degrees: in its own coordinates the pads lie side by side.
    const Footprint& r1 = partOf(board, "R1");
    CHECK(r1.name == "R0603");
    CHECK(r1.value == "10k");
    CHECK(r1.fields.at("mpn") == "RC0603");
    CHECK(r1.fields.at("lcsc") == "C21190");
    CHECK(isAt(r1.position, 7.62, 7.62));
    CHECK(r1.rotation == 90);
    REQUIRE(r1.pads.size() == 2);
    CHECK(isAt(r1.pads[0].offset, -0.762, 0));
    CHECK(isAt(padPosition(r1, r1.pads[0]), 7.62, 6.858));
    CHECK(netOf(board, "R1", "1") == "SIG");
    CHECK(std::any_of(r1.graphics.begin(), r1.graphics.end(), [](const FootprintGraphic& g) { return g.text == "${REFERENCE}"; }));
    CHECK(std::none_of(r1.graphics.begin(), r1.graphics.end(), [](const FootprintGraphic& g) { return g.text == "${VALUE}"; }));

    // R2 on the back: its pads stand where they are drawn, on the back.
    const Footprint& r2 = partOf(board, "R2");
    CHECK(r2.side == Side::Back);
    CHECK(isAt(padPosition(r2, r2.pads[0]), 83 * 0.254, 7.62));
    CHECK_FALSE(r2.pads[0].opposite);
    REQUIRE_FALSE(r2.graphics.empty());
    CHECK(onBack(r2, r2.graphics.front()));

    // The slot stands upright in the upright pad; the shape of a pad is around its middle.
    const Footprint& plug = partOf(board, "J1");
    CHECK(plug.pads[0].type == PadType::ThroughHole);
    CHECK(isNear(plug.pads[0].drill, 0.508));
    CHECK(isNear(plug.pads[0].drillHeight, 1.524));
    CHECK(plug.pads[1].shape == PadShape::Polygon);
    CHECK(plug.pads[1].outline.size() == 5);

    // An arc of a track stays one.
    const auto arc = std::find_if(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.bow != 0; });
    REQUIRE(arc != board.tracks.end());
    CHECK(arc->layer == 1);
    CHECK(std::abs(trackLength(*arc) / 1e6 - 2.54 * 3.14159265 / 2) < 0.01);
    REQUIRE(board.vias.size() == 1);
    CHECK(isNear(board.vias[0].drill, 0.3048));
    CHECK(partOf(board, "H1").pads[0].type == PadType::Mechanical);

    REQUIRE(board.zones.size() == 1);
    CHECK(board.zones[0].padConnection == Zone::PadConnection::Thermal);
    CHECK_FALSE(board.zones[0].filled.empty());
    REQUIRE(board.keepouts.size() == 1);
    CHECK_FALSE(board.keepouts[0].keepsTracks());
    // The ring on the silkscreen has its hole.
    double inked = 0;
    for (const FootprintGraphic& g : board.drawings) {
        if (g.kind != FootprintGraphic::Kind::Polygon) continue;
        CHECK_FALSE(insidePolygon({85 * 0.254e6, 12.5 * 0.254e6}, g.points));
        for (std::size_t i = 0, j = g.points.size() - 1; i < g.points.size(); j = i++) inked += toMm(g.points[j].x) * toMm(g.points[i].y) - toMm(g.points[i].x) * toMm(g.points[j].y);
    }
    CHECK(std::abs(std::abs(inked) / 2 - (50 - 12) * 0.254 * 0.254) < 0.01);
    CHECK(std::any_of(board.drawings.begin(), board.drawings.end(), [](const FootprintGraphic& g) { return g.text == "v1.0"; }));
    CHECK(report.footprints == 4);
    // It can be kept and read again.
    CHECK(io::readBoard(io::writeBoard(board)).footprints.size() == board.footprints.size());
}

TEST_CASE("an outline whose lines do not quite meet is closed", "[io][easyeda]") {
    Board board;
    io::KicadProjectReport report;
    // Drawn twice, the corners up to 0.3 mm apart.
    const std::vector<std::string> sides = {"TRACK~1~10~~4100 2999 4100 2941~o2~0", "TRACK~1~10~~4099 2940 4001 2940~o3~0", "TRACK~1~10~~4000 2941 4000 2999~o4~0", "TRACK~1~10~~4000 3000 4100 3000~o5~0"};
    io::importEasyEdaBoard(standardBoard(sides, "TRACK~1~10~~4000 3000 4100 3000~o1~0"), board, &report);
    REQUIRE(board.outline.size() >= 4);
    CHECK(told(report, "did not meet"));
    Point high{};
    for (Point p : board.outline) high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    CHECK(isAt(high, 25.4, 15.24));
}

TEST_CASE("a schematic of EasyEDA Standard keeps its nets, units and sheets", "[io][easyeda]") {
    io::KicadProjectReport report;
    const Schematic schematic = io::importEasyEdaSchematic(standardSchematic(), &report);
    CHECK(schematic.sheet.title == "Two sheets");
    REQUIRE(schematic.boxes.size() == 1);
    CHECK(schematic.boxes[0].name == "Amp");
    CHECK(report.sheets == 2);
    CHECK(told(report, "frame of ctrlBOARD"));

    const auto amplifier = std::find_if(schematic.symbols.begin(), schematic.symbols.end(), [](const SchSymbol& s) { return s.reference == "U1"; });
    REQUIRE(amplifier != schematic.symbols.end());
    CHECK(amplifier->unit == 1);
    CHECK(amplifier->symbol.units == 2);
    CHECK(amplifier->footprint == "SOIC-8");
    CHECK(amplifier->fields.at("mpn") == "MPN-LM358");
    CHECK(schematic.children[0].symbols[0].unit == 2);

    CHECK(pinsOf(schematic, "GND") == std::set<std::string>{"R1.2"});
    // The dot joins the crossing wires, the wire without one stays apart; the name reaches the other sheet.
    CHECK(pinsOf(schematic, "VREF") == std::set<std::string>{"U1.2", "U1.6"});
    CHECK(pinsOf(schematic, "OTHER").empty());
    CHECK(pinsOf(schematic, "AUDIO") == std::set<std::string>{"U1.7"});
    REQUIRE(schematic.noConnects.size() == 1);
    CHECK(isAt(schematic.noConnects[0], 80 * 0.254, -105 * 0.254));
    REQUIRE(schematic.texts.size() == 1);
    CHECK(schematic.texts[0].text == "A note\nof two lines");
    REQUIRE(schematic.drawings.size() == 2);
    CHECK(schematic.drawings[0].stroke == SymbolGraphic::Stroke::Dashed);
    CHECK(schematic.drawings[0].colour == "#ff0000");
}

TEST_CASE("the halves of an EasyEDA Standard project find each other", "[io][easyeda]") {
    const Folder folder("ctrlboard_easyeda_test");
    const std::string board = folder.put("PCB_PCB_Watch_2023.json", standardBoard());
    const std::string schematic = folder.put("SCH_Watch_2023.json", standardSchematic());
    const std::string other = folder.put("package.json", "{\"name\": \"something else\"}");
    CHECK(io::easyEdaProject(board) == board);
    CHECK(io::easyEdaProject(schematic) == board);
    CHECK(io::easyEdaProject(other).empty());
    for (const std::string& path : {board, schematic}) {
        const Board both = io::importEasyEdaProject(path);
        CHECK(both.footprints.size() == 4);
        CHECK(both.schematic.symbols.size() == 3);
    }
    // A backup: a ZIP of ZIPs.
    const std::string inside = io::zipArchive({{"1-PCB_PCB_Watch.json", standardBoard()}, {"1-Schematic_Watch.json", standardSchematic()}, {"README.txt", "hello"}});
    const std::string backup = folder.put("Backup.zip", io::zipArchive({{"Watch_1.zip", inside}}));
    CHECK(io::easyEdaProject(backup) == backup);
    const Board both = io::importEasyEdaProject(backup);
    CHECK(both.footprints.size() == 4);
    CHECK_FALSE(both.schematic.empty());
    CHECK(io::easyEdaProject(folder.put("gerber.zip", io::zipArchive({{"board.gtl", "G04*"}}))).empty());
}

TEST_CASE("a project of EasyEDA Pro comes over with its board and its sheets", "[io][easyeda]") {
    const Folder folder("ctrlboard_easyeda_pro_test");
    const std::string path = folder.put("Amplifier.epro", io::zipArchive(proFiles()));
    CHECK(io::easyEdaProject(path) == path);
    CHECK(io::easyEdaBoards(path) == std::vector<std::string>{"Amplifier", "Spare"});
    io::KicadProjectReport report;
    const Board board = io::importEasyEdaProject(path, &report);
    CHECK(board.name == "Amplifier");
    CHECK(board.copperLayers == 4);
    CHECK(isNear(board.thickness, 62 * 0.0254, 0.01));
    REQUIRE(board.cutouts.size() == 1);
    CHECK(board.outline.size() > 20);   // round corners

    // On the back: turned over its level axis and then by 90 degrees; pad 1, on the left, comes to stand below.
    const Footprint& r1 = partOf(board, "R1");
    CHECK(r1.side == Side::Back);
    CHECK(r1.value == "10k");
    CHECK(r1.name == "R0603");
    CHECK(r1.fields.at("mpn") == "RC-10K");
    CHECK(isAt(padPosition(r1, r1.pads[0]), 12.7, 12.7 - 0.762));
    CHECK(r1.pads[1].shape == PadShape::RoundRect);
    CHECK(netOf(board, "R1", "1") == "GND");
    const Footprint& u1 = partOf(board, "U1");
    CHECK(u1.value == "LM358");
    // The slot is given along the other axis than the pad.
    CHECK(isNear(u1.pads[1].drill, 0.762));
    CHECK(isNear(u1.pads[1].drillHeight, 1.524));
    CHECK(partOf(board, "H1").pads[0].type == PadType::Mechanical);

    // A quarter turn counter-clockwise from 700, 530 to 800, 630: bent towards the lower right.
    const auto arc = std::find_if(board.tracks.begin(), board.tracks.end(), [](const Track& t) { return t.bow != 0; });
    REQUIRE(arc != board.tracks.end());
    const Point middle = trackMiddle(*arc);
    CHECK(isAt(middle, (700 + 70.711) * 0.0254, (630 - 70.711) * 0.0254, 0.02));

    // Letters in copper: tracks of no net, standing right of and over their place.
    int letters = 0;
    for (const Track& t : board.tracks) {
        if (t.net != 0 || t.layer != 0 || t.bow != 0) continue;
        ++letters;
        CHECK(t.a.x >= fromMm(100 * 0.0254 - 0.05));
        CHECK(t.a.x <= fromMm(200 * 0.0254));
        CHECK(t.a.y >= fromMm(300 * 0.0254 - 0.05));
    }
    CHECK(letters > 4);

    // Its rules, also those of a net, of an area and of one of the pours.
    CHECK(isNear(board.rules.clearance, 0.127));
    CHECK(isNear(board.rules.trackWidth, 7 * 0.0254));
    REQUIRE(board.rules.classes.size() == 1);
    CHECK(board.rules.classes[0].patterns == std::vector<std::string>{"GND"});
    CHECK(isNear(board.rules.classes[0].trackWidth, 20 * 0.0254));
    REQUIRE(board.ruleAreas.size() == 1);
    CHECK(isNear(board.ruleAreas[0].clearance, 3.5 * 0.0254));
    REQUIRE(board.zones.size() == 2);
    CHECK(board.zones[0].padConnection == Zone::PadConnection::Thermal);
    CHECK(isNear(board.zones[0].clearance, 12 * 0.0254));
    CHECK(board.zones[1].padConnection == Zone::PadConnection::Solid);
    CHECK(board.zones[1].layer == 1);
    REQUIRE(board.keepouts.size() == 1);
    CHECK(board.keepouts[0].parts);
    CHECK(board.keepouts[0].keepsTracks());

    // The schematic says the same as the board.
    CHECK(board.schematic.children.size() == 1);
    CHECK(pinsOf(board.schematic, "GND") == std::set<std::string>{"R1.1"});
    CHECK(pinsOf(board.schematic, "SIG") == std::set<std::string>{"R1.2", "U1.1"});
    CHECK(board.schematic.children[0].symbols[0].unit == 2);
    CHECK(board.schematic.children[0].noConnects.size() == 1);
    CHECK(told(report, "several boards"));

    const Board spare = io::importEasyEdaProject(path, nullptr, "Spare");
    CHECK(spare.footprints.empty());
    CHECK(spare.outline.size() == 4);
    CHECK_THROWS(io::importEasyEdaProject(path, nullptr, "None"));
}

TEST_CASE("version 3 of EasyEDA Pro is one stream of records", "[io][easyeda]") {
    const auto row = [](const std::string& type, const std::string& id, int ticket, const std::string& values) {
        std::string quoted;
        for (char c : id) quoted += c == '"' ? std::string("\\\"") : std::string(1, c);
        return "{\"type\":\"" + type + "\",\"ticket\":" + std::to_string(ticket) + ",\"id\":\"" + quoted + "\"}||" + values + "|\n";
    };
    const auto head = [&](const std::string& kind, const std::string& id) { return row("DOCHEAD", "", 1, "{\"docType\":\"" + kind + "\",\"uuid\":\"" + id + "\"}"); };
    std::string text;
    text += head("BOARD", "bb") + row("META", "META", 1, R"({"title":"Main"})");
    text += head("SCH", "ss") + row("META", "META", 1, R"({"title":"Sheets","board":"bb"})");
    text += head("SYMBOL", "yr") + row("META", "META", 1, R"({"title":"RES","docType":2})") + row("PART", "RES.1", 2, R"({"BBOX":[0,0,1,1]})") +
            row("PIN", "e1", 3, R"({"partId":"RES.1","x":-20,"y":0,"length":10,"rotation":0})") + row("ATTR", "e2", 4, R"({"parentId":"e1","key":"Pin Number","value":"1"})") +
            row("PIN", "e3", 5, R"({"partId":"RES.1","x":20,"y":0,"length":10,"rotation":180})") + row("ATTR", "e4", 6, R"({"parentId":"e3","key":"Pin Number","value":"2"})");
    text += head("FOOTPRINT", "fr") + row("META", "META", 1, R"({"title":"R0603"})") +
            row("PAD", "e1", 2, R"({"layerId":1,"num":"1","centerX":-30,"centerY":0,"padAngle":0,"hole":null,"defaultPad":{"padType":"RECT","width":30,"height":40,"radius":0}})") +
            row("PAD", "e2", 3, R"({"layerId":1,"num":"2","centerX":30,"centerY":0,"padAngle":0,"hole":null,"defaultPad":{"padType":"RECT","width":30,"height":40,"radius":0}})") +
            row("PAD", "e3", 4, R"({"layerId":1,"num":"3","centerX":90,"centerY":0,"padAngle":0,"hole":null,"defaultPad":{"padType":"RECT","width":30,"height":40,"radius":0}})") +
            row("PAD", "e3", 5, "");   // deleted
    text += head("DEVICE", "dr") + row("META", "META", 1, R"({"title":"RC","attributes":{"Symbol":"yr","Footprint":"fr","Value":"10k"}})");
    // The sheet has its y downwards: turned by 90 degrees, pin 1 is above, at 100, 80.
    text += head("SCH_PAGE", "pp") + row("META", "META", 1, R"({"title":"One","schematic":"ss","zIndex":1})") + row("COMPONENT", "c1", 2, R"({"partId":"RES.1","x":100,"y":100,"rotation":90,"isMirror":false,"attrs":{}})") +
            row("ATTR", "a1", 3, R"({"parentId":"c1","key":"Designator","value":"R1","x":110,"y":100})") + row("ATTR", "a2", 4, R"({"parentId":"c1","key":"Device","value":"dr"})") +
            row("WIRE", "w1", 5, "{}") + row("LINE", "l1", 6, R"({"lineGroup":"w1","startX":100,"startY":120,"endX":150,"endY":120})") + row("ATTR", "a3", 7, R"({"parentId":"w1","key":"NET","value":"LOW","valueVisible":true,"x":150,"y":120})");
    text += head("PCB", "cc") + row("META", "META", 1, R"({"title":"PCB1","board":"bb"})") + row("POLY", "o1", 2, R"({"layerId":11,"width":10,"path":["R",0,500,1000,500,0,0]})") +
            row("COMPONENT", "k1", 3, R"({"layerId":1,"x":500,"y":250,"angle":0,"attrs":{}})") + row("ATTR", "k1-1", 4, R"({"parentId":"k1","layerId":3,"key":"Designator","value":"R1","x":500,"y":300,"valueVisible":true,"fontSize":45,"strokeWidth":6,"origin":"CENTER_BOTTOM","angle":0})") +
            row("ATTR", "k1-2", 5, R"({"parentId":"k1","layerId":3,"key":"Device","value":"dr"})") + row("PAD_NET", R"(["PAD_NET","k1","1","e1"])", 6, R"({"padNet":"LOW"})");
    const Folder folder("ctrlboard_easyeda_v3_test");
    const std::string path = folder.put("New.epro2", io::zipArchive({{"project2.json", "{}"}, {"New.epru", text}}));
    const Board board = io::importEasyEdaProject(path);
    const Footprint& r1 = partOf(board, "R1");
    CHECK(r1.pads.size() == 2);
    CHECK(r1.value == "10k");
    CHECK(netOf(board, "R1", "1") == "LOW");
    CHECK(isAt(r1.position, 12.7, 6.35));
    CHECK(pinsOf(board.schematic, "LOW") == std::set<std::string>{"R1.1"});
    REQUIRE(board.schematic.wires.size() == 1);
    CHECK(isNear(board.schematic.wires[0].a.y, -30.48));   // downwards on the sheet
}

TEST_CASE("broken files of EasyEDA are refused and leave the board alone", "[io][easyeda]") {
    Board board;
    board.setRectangularOutline(fromMm(10), fromMm(10));
    const std::string before = io::writeBoard(board);
    CHECK_THROWS(io::importEasyEdaBoard("", board));
    CHECK_THROWS(io::importEasyEdaBoard("{}", board));
    CHECK_THROWS(io::importEasyEdaBoard("[1, 2]", board));
    CHECK_THROWS(io::importEasyEdaBoard(standardSchematic(), board));
    CHECK_THROWS(io::importEasyEdaSchematic(standardBoard()));
    CHECK_THROWS(io::importEasyEdaBoard(standardBoard({"TRACK~2~1~A~1e30 0 10 10~t~0"}), board));
    CHECK_THROWS(io::importEasyEdaBoard(standardBoard({"VIA~1e300~0~2.4~A~0.6~v~0"}), board));
    CHECK(io::writeBoard(board) == before);
    // Records that are cut short or make no sense are passed over.
    for (const char* bad : {"TRACK", "ARC~1~1~A~M 1 2 A", "PAD~RECT", "LIB", "LIB~1~2~a`b", "SVGNODE~{", "SVGNODE~[]", "COPPERAREA~1~1", "SOLIDREGION~1~A~M 0 0 L", "TEXT~L", "VIA~1~2", "HOLE", "~~~~", "", "DIMENSION~1~M",
                            "ARC~1~1~A~M 0 0 A 5 5 0 0 0 0 0", "PAD~POLYGON~1~1~0~0~1~A~1~0~1 2 3~0", "RECT~1~2~0~0~1", "CIRCLE~1~2~0~1~3"}) {
        Board other;
        INFO(bad);
        CHECK_NOTHROW(io::importEasyEdaBoard(standardBoard({bad}), other));
        CHECK(other.footprints.size() >= 4);
    }
    const Folder folder("ctrlboard_easyeda_bad_test");
    CHECK_THROWS(io::importEasyEdaProject(folder.put("a.epro", "no archive")));
    CHECK_THROWS(io::importEasyEdaProject(folder.put("b.epro", io::zipArchive({{"project.json", "{"}, {"PCB/x.epcb", "["}}))));
    CHECK_THROWS(io::importEasyEdaProject(folder.put("c.epro2", io::zipArchive({{"x.epru", "{}||{}|\n"}}))));
    CHECK_THROWS(io::importEasyEdaProject(folder.put("d.json", "{\"a\": 1}")));
    // Each file of a Pro project cut in the middle: an error or a board, never worse.
    for (const auto& [name, content] : proFiles()) {
        for (const std::size_t part : {std::size_t{4}, std::size_t{2}, content.size() - 1}) {
            auto files = proFiles();
            files[name] = content.substr(0, content.size() / std::max<std::size_t>(1, part));
            try {
                io::importEasyEdaProject(folder.put("cut.epro", io::zipArchive(files)));
            } catch (const std::exception&) {
            }
        }
    }
    SUCCEED();
}
