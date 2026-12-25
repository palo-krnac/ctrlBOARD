#include <cctype>
#include <random>
#include <cmath>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <set>

#include <map>
#include <string>

#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/BasicLibrary.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/io/Fabrication.h"
#include "ctrlboard/io/Ipc2581.h"
#include "ctrlboard/io/Odb.h"
#include "ctrlboard/core/Zones.h"
#include <cstdio>
#include <sstream>
#include "ctrlboard/io/KicadImport.h"
#include "ctrlboard/io/CadDrawing.h"
#include "ctrlboard/io/Outputs.h"
#include "ctrlboard/io/Specctra.h"
#include "ctrlboard/drc/Drc.h"
#include "ctrlboard/io/GerberView.h"
#include "helpers.h"

using namespace ctrlboard::core;
using namespace ctrlboard;

namespace {

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

int count(const std::string& text, const std::string& part) {
    int found = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) {
        ++found;
    }
    return found;
}

// A board with one of everything the fabrication files have to show.
Board sample() {
    Board board;
    board.name = "sample";
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 5, 5), test::chip("R2", 15, 5, 90), test::chip("R3", 25, 5, 30)};
    board.footprints[1].side = Side::Back;
    board.footprints[1].value = "4k7 1%";

    Footprint connector;
    connector.reference = "J1";
    connector.name = "PIN";
    connector.position = {fromMm(10), fromMm(15)};
    Pad pin;
    pin.name = "1";
    pin.type = PadType::ThroughHole;
    pin.shape = PadShape::Oval;
    pin.width = fromMm(1.7);
    pin.height = fromMm(2.2);
    pin.drill = fromMm(1.0);
    connector.pads.push_back(pin);
    Pad hole;
    hole.type = PadType::Mechanical;
    hole.shape = PadShape::Circle;
    hole.offset = {fromMm(10), 0};
    hole.width = hole.height = hole.drill = fromMm(3.2);
    connector.pads.push_back(hole);
    board.footprints.push_back(connector);

    const int net = board.addNet("A");
    board.tracks.push_back({net, 0, {fromMm(5.8), fromMm(5)}, {fromMm(8), fromMm(7.2)}, fromMm(0.25)});
    board.tracks.push_back({net, 1, {fromMm(8), fromMm(7.2)}, {fromMm(10), fromMm(15)}, fromMm(0.4)});
    board.vias.push_back({net, {fromMm(8), fromMm(7.2)}, fromMm(0.6), fromMm(0.3)});
    return board;
}

}  // namespace

TEST_CASE("The netlist for the electrical test, the turned placement and the archive for the factory") {
    Board board = sample();
    const std::string netlist = io::ipcD356(board);
    REQUIRE(netlist.rfind("C  IPC-D-356", 0) == 0);
    REQUIRE(netlist.find("P  UNITS CUST 1\n") != std::string::npos);
    REQUIRE(netlist.substr(netlist.size() - 4) == "999\n");
    // One record for every pad that carries copper and every via; each starts with 317 or 327 and its net.
    std::size_t pads = 0;
    for (const Footprint& footprint : board.footprints) {
        for (const Pad& pad : footprint.pads) pads += pad.type != PadType::Mechanical;
    }
    std::size_t records = 0;
    std::istringstream lines(netlist);
    for (std::string line; std::getline(lines, line);) {
        if (line.rfind("317", 0) == 0 || line.rfind("327", 0) == 0) {
            ++records;
            REQUIRE(line.size() > 60);
            REQUIRE(line.find('X') != std::string::npos);
        }
    }
    REQUIRE(records == pads + board.vias.size());
    const Footprint& first = board.footprints.front();
    char place[32];
    std::snprintf(place, sizeof place, "X%+07lldY%+07lld", static_cast<long long>(padPosition(first, first.pads[0]).x / 1000),
                  static_cast<long long>(padPosition(first, first.pads[0]).y / 1000));
    REQUIRE(netlist.find(place) != std::string::npos);
    // A net with a long name gets a short one, listed at the top.
    board.nets[1].name = "A_VERY_LONG_NAME_OF_A_NET";
    REQUIRE(io::ipcD356(board).find("P  NNAME00001 A_VERY_LONG_NAME_OF_A_NET\n") != std::string::npos);

    // A reel that feeds the part a quarter turn off its footprint: corrected by a field of the part.
    board.footprints[0].rotation = 350;
    board.footprints[0].fields["placement_rotation"] = "90";
    REQUIRE(io::placementRotation(board.footprints[0]) == 80);
    REQUIRE(io::placementCsv(board).find(",80,") != std::string::npos);

    // The table of the board turns every part of a footprint; the longest fitting name counts.
    const double plain = io::placementRotation(board, board.footprints[0]);
    board.placementRotations[board.footprints[0].name.substr(0, 2) + "*"] = 90;
    REQUIRE(io::placementRotation(board, board.footprints[0]) == std::fmod(plain + 90, 360.0));
    board.placementRotations[board.footprints[0].name] = 180;
    REQUIRE(io::placementRotation(board, board.footprints[0]) == std::fmod(plain + 180, 360.0));
    board.placementRotations["Other*"] = 45;
    REQUIRE(io::placementRotation(board, board.footprints[0]) == std::fmod(plain + 180, 360.0));
    board.placementRotations.clear();

    // A fiducial is a mark for the cameras: in no bill of materials and no placement file, in a list of its own.
    REQUIRE(io::fiducialsCsv(board).empty());
    Footprint mark = board.footprints[0];
    mark.reference = "FID1";
    mark.fields.clear();
    mark.position = {fromMm(2), fromMm(3)};
    board.footprints.push_back(mark);
    REQUIRE(io::isFiducial(board.footprints.back()));
    REQUIRE_FALSE(io::isFiducial(board.footprints[0]));
    const Footprint dot = basicFootprints().at("Fiducial_1mm_Mask2mm");
    REQUIRE(io::isFiducial(dot));
    REQUIRE((dot.pads[0].noPaste && dot.pads[0].maskExpansion == fromMm(0.5)));
    REQUIRE(io::bomCsv(board).find("FID1") == std::string::npos);
    REQUIRE(io::placementCsv(board).find("FID1") == std::string::npos);
    REQUIRE(io::fiducialsCsv(board) == "Reference,X (mm),Y (mm),Side\nFID1,2,3,front\n");

    // The files as JLCPCB wants them: its own headings, designators of a group in one cell, no parts left out.
    {
        Board assembled = board;
        assembled.footprints.resize(1);
        assembled.footprints[0].reference = "R1";
        assembled.footprints[0].value = "10k";
        assembled.footprints[0].fields = {{"supplier_pn", "C25744"}};
        Footprint second = assembled.footprints[0];
        second.reference = "R2";
        second.position = {fromMm(12), fromMm(4)};
        second.side = Side::Back;
        Footprint left = second;
        left.reference = "R3";
        left.doNotPlace = true;
        assembled.footprints.push_back(second);
        assembled.footprints.push_back(left);
        const std::string bill = io::bomCsv(assembled, "jlcpcb");
        REQUIRE(bill.rfind("Comment,Designator,Footprint,LCSC Part #\n", 0) == 0);
        REQUIRE(bill.find("10k,\"R1,R2\"," + assembled.footprints[0].name + ",C25744\n") != std::string::npos);
        REQUIRE(bill.find("R3") == std::string::npos);
        const std::string places = io::placementCsv(assembled, "jlcpcb");
        REQUIRE(places.rfind("Designator,Mid X,Mid Y,Layer,Rotation\n", 0) == 0);
        REQUIRE(places.find("R2,12,4,Bottom,") != std::string::npos);
        REQUIRE(places.find("R3") == std::string::npos);

        // The workbook: a ZIP with the parts Excel asks for; numbers are numbers, a name like 0402 stays text.
        const std::string book = io::xlsxFromCsv("Item,Value,Footprint\n1,\"a, b\",0402\n", "BOM");
        REQUIRE(book.compare(0, 2, "PK") == 0);
        for (const char* part : {"[Content_Types].xml", "_rels/.rels", "xl/workbook.xml", "xl/_rels/workbook.xml.rels", "xl/worksheets/sheet1.xml"}) {
            REQUIRE(book.find(part) != std::string::npos);
        }
        REQUIRE(book.find("<c r=\"A2\"><v>1</v></c>") != std::string::npos);
        REQUIRE(book.find("<c r=\"B2\" t=\"inlineStr\"><is><t xml:space=\"preserve\">a, b</t></is></c>") != std::string::npos);
        REQUIRE(book.find("<c r=\"C2\" t=\"inlineStr\"><is><t xml:space=\"preserve\">0402</t></is></c>") != std::string::npos);
        // The head row is bold and stays in place, the columns are as wide as what is in them.
        REQUIRE(book.find("xl/styles.xml") != std::string::npos);
        REQUIRE(book.find("<c r=\"A1\" s=\"1\" t=\"inlineStr\">") != std::string::npos);
        REQUIRE(book.find("<pane ySplit=\"1\"") != std::string::npos);
        REQUIRE(book.find("<col min=\"3\" max=\"3\" width=\"11\" customWidth=\"1\"/>") != std::string::npos);
        REQUIRE(book.find("<autoFilter ref=\"A1:C2\"/>") != std::string::npos);
        std::ofstream((std::filesystem::temp_directory_path() / "ctrlboard-bom-test.xlsx").string(), std::ios::binary) << book;
        REQUIRE(io::assemblyExtras(assembled, "x").count("x-cpl-jlcpcb.csv") == 1);

        // As PCBWay's own KiCad plugin writes them: equal parts in one row, a part not placed in a row of its
        // own; every placed part in the placement with its side, mount type, part number and package.
        assembled.footprints[0].fields["mpn"] = "RC0603FR-0710KL";
        assembled.footprints[1].fields["mpn"] = "RC0603FR-0710KL";
        assembled.footprints[0].fields["package"] = "0603";
        assembled.footprints[1].fields["package"] = "0603";
        const std::string pcbwayBill = io::bomCsv(assembled, "pcbway");
        REQUIRE(pcbwayBill.rfind("Designator,Quantity,Value,Footprint,Package,MPN,DNP,Mount_Type\n", 0) == 0);
        REQUIRE(pcbwayBill.find("\"R1, R2\",2,10k," + assembled.footprints[0].name + ",0603,RC0603FR-0710KL,,smt\n") != std::string::npos);
        REQUIRE(pcbwayBill.find("R3,1,10k," + assembled.footprints[0].name + ",,,Yes,smt\n") != std::string::npos);
        const std::string pcbwayPlaces = io::placementCsv(assembled, "pcbway");
        REQUIRE(pcbwayPlaces.rfind("pos_x,pos_y,rotation,side,designator,mpn,pack,footprint,value,mount_type\n", 0) == 0);
        INFO(pcbwayPlaces);
        assembled.footprints[1].rotation = 0;
        REQUIRE(io::placementCsv(assembled, "pcbway").find("\n12,4,0,bottom,R2,RC0603FR-0710KL,0603," + assembled.footprints[0].name + ",10k,smt\n") != std::string::npos);
        REQUIRE(pcbwayPlaces.find("R3") == std::string::npos);
        REQUIRE(io::assemblyExtras(assembled, "x").count("x-bom-pcbway.csv") == 1);
        REQUIRE(io::assemblyExtras(assembled, "x").count("x-pos-pcbway.csv") == 1);
    }

    // The archive: a header for each file, the files as they are, the directory with their count at the end.
    const std::map<std::string, std::string> files = {{"a.txt", "hello"}, {"b/c.gbr", "G04 test*\n"}};
    const std::string zip = io::zipArchive(files);
    REQUIRE(zip.substr(0, 4) == std::string("PK\x03\x04", 4));
    REQUIRE(zip.find("hello") != std::string::npos);
    REQUIRE(zip.substr(zip.size() - 22, 4) == std::string("PK\x05\x06", 4));
    REQUIRE(static_cast<unsigned char>(zip[zip.size() - 12]) == 2);  // two files
    // The check sum of "hello" as every ZIP tool works it out.
    const std::string sum("\x86\xa6\x10\x36", 4);
    REQUIRE(zip.find(sum) != std::string::npos);
}

TEST_CASE("A ZIP archive from the factory or from another program is read back, squeezed or stored") {
    // Our own archive, stored.
    const std::map<std::string, std::string> files = {{"a.txt", "hello"}, {"b/c.gbr", "G04 test*\n"}};
    CHECK(io::readZipArchive(io::zipArchive(files)) == files);
    // Written by Python's zipfile: a folder, a Gerber and a drill file squeezed (deflate, dynamic codes),
    // a text stored and one of two letters squeezed with fixed codes.
    static const char packed[] =
    "\x50\x4b\x03\x04\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x07\x00\x00\x00\x67\x65\x72\x62\x65\x72\x2f\x50\x4b\x03"
    "\x04\x14\x00\x00\x00\x08\x00\x03\x6d\x95\x5d\x87\x83\xaa\xc6\x25\x02\x00\x00\x58\x09\x00\x00\x15\x00\x00\x00\x67\x65\x72\x62\x65\x72\x2f\x62\x6f\x61\x72\x64\x2d"
    "\x46\x5f\x43\x75\x2e\x67\x74\x6c\x65\x95\x31\xae\x1b\x31\x0c\x44\x7b\xdf\xc3\x8d\x11\x04\x1c\x92\xa2\xc8\xf2\x23\x46\xaa\x18\x29\xd2\xf8\xdf\xff\x22\x81\xb8\x86"
    "\xbd\x14\x2b\x43\x4f\x43\x5b\x3b\x90\xdf\x5e\x7f\xff\xfb\xf3\xf5\x54\xfb\x56\xbb\x5d\x2f\xd7\xc7\xdf\xc7\x63\x7d\x7e\xdd\xef\xa0\x5f\x3f\xe8\x27\x0f\x22\xa2\xdb"
    "\xf5\x72\x07\xdd\x2e\x4f\xfa\xa6\x3b\xf1\xed\xf2\x4c\x9c\x2b\xdc\x2e\x4f\x1e\xba\x56\xe0\x49\xf4\x0a\xcc\x8a\x90\x33\xbe\xd0\x11\x3e\x52\xa0\xca\x56\x6c\x1a\x2f"
    "\x24\x8e\x4f\x8c\x2b\x43\x8e\xc2\x16\x3b\xbe\xf5\x95\x1b\x95\x65\x2e\x4f\x40\xdf\x26\xe3\x93\x9b\x95\x65\x6e\x70\x9e\xf8\xf8\xf9\x23\xc7\x54\x19\x8e\x59\x7f\x3d"
    "\x7a\x46\xf8\xbd\xcc\x26\x48\x78\xaf\x82\x47\x65\x99\x63\xb7\xbd\x0c\x9e\x95\x7d\x9a\xad\x6d\x08\x55\x96\xb9\x19\xba\xb7\x21\x5c\x19\x8e\x59\xdf\xdb\x90\x51\x59"
    "\xe6\x84\x78\x6f\x43\xbc\xb2\xcc\x8d\x61\xa7\x36\x94\xde\xcb\xdc\xcd\x13\xd6\x36\x54\x2a\x43\x8e\x99\xee\x6d\xe8\xa8\x0c\xc7\xac\xef\x6d\xa8\x57\x96\xb9\x31\x79"
    "\x6f\x63\x50\x65\x99\x73\xb6\xbd\x8d\x21\x95\x7d\x6e\x6e\x6d\x63\x8c\xca\x32\x27\xa2\xa7\x36\x86\xbf\x97\x38\x26\x7c\x6f\xc3\xa8\xb2\xcc\xb9\xf2\xde\x86\x49\x65"
    "\xc8\xd9\xb0\xbd\x0d\x1b\x95\x65\x2e\x9f\xa4\xb6\x61\x5e\x59\xe6\x2c\x2f\x56\x69\x63\xa2\x32\x1c\xb3\xbe\xb7\x31\xa5\xb2\xfc\x23\x03\x7c\x6a\x63\xda\x7b\x99\xbb"
    "\x62\xd6\xa4\xe1\x95\x7d\x74\x50\xdb\x70\x54\x96\x39\x9f\xba\xb7\xe1\x52\x19\x8e\x59\xdf\xdb\x70\xab\x2c\x73\xe2\xbc\xb7\xe1\x5e\x59\xe6\x4c\x6c\x6f\x23\x50\x59"
    "\xe6\x3c\xe8\xd4\x46\x48\x9c\x0d\x1a\xd0\xa6\xd0\x30\x6d\x0e\x0d\x89\x26\xd1\xf0\x68\x12\x0d\x1b\xdd\xa2\x84\xd1\x34\x1a\x41\x5d\xa3\xa4\xd4\x3d\x7a\xf8\x76\x13"
    "\x29\x99\x75\x93\x92\xa2\xa9\x14\x14\xe8\x2e\x25\xb3\xb3\x4c\x01\xd8\xd9\xa6\xa0\xe0\xa6\x53\x40\xb9\xf9\x14\xc0\x6c\x42\x05\x6c\x36\xa3\x02\x2a\x4d\xa9\x40\x48"
    "\x73\xea\x3a\x4c\x93\x2a\x18\xde\xac\xba\xc6\x9b\x56\xc1\x2a\xcd\xab\x60\x44\x13\x2b\xd8\xa2\x99\x15\xac\x7a\x56\x2b\x38\xf4\xec\xd6\xd7\x7b\x6d\xeb\x26\xdf\x34"
    "\x7b\x37\x1c\xa3\xe9\x15\xa2\xa3\xf9\x75\x8d\x37\xc1\x42\x26\x35\xc3\x42\xd4\x9a\x62\x21\x61\xcd\xb1\x90\x89\x26\x59\x28\xa3\x59\x16\x12\xb3\x69\x16\xaa\xb3\x79"
    "\x76\xdd\x80\xb3\x68\xa1\x93\xcf\xa6\x5d\x43\x4d\xb5\xd0\x98\xcd\xb5\xd0\x29\x4d\xb6\x18\x2c\xcd\xb6\xd0\xf0\xa6\x5b\x0c\xf5\xdd\xb7\x8f\xb5\xf3\x1f\x50\x4b\x03"
    "\x04\x14\x00\x00\x00\x08\x00\x03\x6d\x95\x5d\xd6\x08\xe6\x9e\x82\x00\x00\x00\xa3\x01\x00\x00\x10\x00\x00\x00\x67\x65\x72\x62\x65\x72\x2f\x62\x6f\x61\x72\x64\x2e"
    "\x64\x72\x6c\x45\xcd\x21\x0e\x03\x31\x0c\x44\x51\xee\x7b\x94\x5a\xb6\x27\x6d\xb7\x78\x55\x50\x10\x52\x05\x6c\xee\x7f\x91\x2a\x20\xbf\x6c\xc0\xe8\xbf\xde\x0e\xeb"
    "\xef\xf1\xfd\x9c\x36\xf2\x0c\x57\x84\xdd\x6c\xa4\x5d\xe1\x31\xc3\xc3\xae\xf4\x98\xb9\x46\x79\xcc\x5a\x43\x1e\x53\x6b\x34\x8f\xd9\xd6\xb8\xef\xf3\x63\x9f\x9f\xfb"
    "\x7c\xec\xf3\x6b\x9f\xf3\x9f\xa6\x9d\xc4\x93\x7a\x92\x4f\xfa\x09\x90\x08\x09\x91\x18\x85\x51\x18\x85\x51\x18\x85\x51\x18\x85\x51\x18\x85\x51\x18\xc2\x10\x86\x30"
    "\x84\x21\x0c\x61\x08\x43\x18\xc2\xd0\x36\xba\xc2\x7e\x50\x4b\x03\x04\x14\x00\x00\x00\x00\x00\x03\x6d\x95\x5d\x86\xa6\x10\x36\x05\x00\x00\x00\x05\x00\x00\x00\x0a"
    "\x00\x00\x00\x72\x65\x61\x64\x6d\x65\x2e\x74\x78\x74\x68\x65\x6c\x6c\x6f\x50\x4b\x03\x04\x14\x00\x00\x00\x08\x00\x03\x6d\x95\x5d\x6d\x48\x83\x9e\x04\x00\x00\x00"
    "\x02\x00\x00\x00\x08\x00\x00\x00\x74\x69\x6e\x79\x2e\x74\x78\x74\x4b\x4c\x02\x00\x50\x4b\x01\x02\x14\x03\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x07\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x01\x00\x00\x00\x00\x67\x65\x72\x62\x65\x72\x2f\x50\x4b\x01\x02\x14\x03\x14"
    "\x00\x00\x00\x08\x00\x03\x6d\x95\x5d\x87\x83\xaa\xc6\x25\x02\x00\x00\x58\x09\x00\x00\x15\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x01\x25\x00\x00\x00\x67"
    "\x65\x72\x62\x65\x72\x2f\x62\x6f\x61\x72\x64\x2d\x46\x5f\x43\x75\x2e\x67\x74\x6c\x50\x4b\x01\x02\x14\x03\x14\x00\x00\x00\x08\x00\x03\x6d\x95\x5d\xd6\x08\xe6\x9e"
    "\x82\x00\x00\x00\xa3\x01\x00\x00\x10\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x01\x7d\x02\x00\x00\x67\x65\x72\x62\x65\x72\x2f\x62\x6f\x61\x72\x64\x2e\x64"
    "\x72\x6c\x50\x4b\x01\x02\x14\x03\x14\x00\x00\x00\x00\x00\x03\x6d\x95\x5d\x86\xa6\x10\x36\x05\x00\x00\x00\x05\x00\x00\x00\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x80\x01\x2d\x03\x00\x00\x72\x65\x61\x64\x6d\x65\x2e\x74\x78\x74\x50\x4b\x01\x02\x14\x03\x14\x00\x00\x00\x08\x00\x03\x6d\x95\x5d\x6d\x48\x83\x9e\x04\x00"
    "\x00\x00\x02\x00\x00\x00\x08\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x01\x5a\x03\x00\x00\x74\x69\x6e\x79\x2e\x74\x78\x74\x50\x4b\x05\x06\x00\x00\x00\x00"
    "\x05\x00\x05\x00\x24\x01\x00\x00\x84\x03\x00\x00\x00\x00";
    const std::map<std::string, std::string> read = io::readZipArchive(std::string(packed, sizeof packed - 1));
    REQUIRE(read.size() == 4);
    CHECK(read.count("gerber/") == 0);
    const std::string& copper = read.at("gerber/board-F_Cu.gtl");
    CHECK(copper.size() == 2392);
    CHECK(copper.rfind("%FSLAX46Y46*%\n", 0) == 0);
    CHECK(copper.find("X14986000Y381000D02*\n") != std::string::npos);
    CHECK(copper.substr(copper.size() - 5) == "M02*\n");
    CHECK(read.at("gerber/board.drl").size() == 419);
    CHECK(read.at("readme.txt") == "hello");
    CHECK(read.at("tiny.txt") == "ab");
    CHECK(io::readGerber(copper).strokes.size() == 60);
    CHECK_THROWS(io::readZipArchive("not a zip at all, but longer than twenty-two bytes"));
    CHECK_THROWS(io::inflateRaw(std::string("\x07", 1)));   // block type 3
}

TEST_CASE("Fabrication files cover copper, mask, paste, outline and both kinds of holes") {
    const std::map<std::string, std::string> files = io::fabricationFiles(sample(), "sample");
    for (const char* name : {"sample-F_Cu.gbr", "sample-B_Cu.gbr", "sample-F_Mask.gbr", "sample-B_Mask.gbr",
                             "sample-F_Paste.gbr", "sample-B_Paste.gbr", "sample-Edge_Cuts.gbr", "sample-PTH.drl",
                             "sample-NPTH.drl"}) {
        INFO(name);
        REQUIRE(files.count(name) == 1);
    }
    REQUIRE(files.size() == 9);

    const std::string& front = files.at("sample-F_Cu.gbr");
    REQUIRE(has(front, "%TF.FileFunction,Copper,L1,Top*%"));
    REQUIRE(has(front, "%FSLAX46Y46*%"));
    REQUIRE(has(front, "%MOMM*%"));
    REQUIRE(front.substr(front.size() - 5) == "M02*\n");
    // R1's pads: 0.8 x 0.9 rectangles flashed at their centres, in nanometres.
    REQUIRE(has(front, "R,0.800000X0.900000*%"));
    REQUIRE(has(front, "X4200000Y5000000D03*"));
    // The track on the front and the via; the track on the back is not here.
    REQUIRE(has(front, "C,0.250000*%"));
    REQUIRE(has(front, "X5800000Y5000000D02*\nX8000000Y7200000D01*"));
    REQUIRE(has(front, "C,0.600000*%"));
    REQUIRE_FALSE(has(front, "C,0.400000*%"));
    // R3 is turned by 30 degrees: its pads are drawn as filled outlines.
    REQUIRE(count(front, "G36*") == 2);
    // The oval through-hole pad is a stroke with a round aperture; the mounting hole has no copper.
    REQUIRE(has(front, "C,1.700000*%"));
    REQUIRE_FALSE(has(front, "C,3.200000*%"));

    const std::string& back = files.at("sample-B_Cu.gbr");
    REQUIRE(has(back, "%TF.FileFunction,Copper,L2,Bot*%"));
    // R2 is on the back, turned a quarter: its pads are 0.9 x 0.8 there.
    REQUIRE(has(back, "R,0.900000X0.800000*%"));
    REQUIRE(has(back, "C,0.400000*%"));
    REQUIRE(has(back, "C,1.700000*%"));

    // Mask openings are 0.05 mm larger on every side; vias stay covered.
    const std::string& mask = files.at("sample-F_Mask.gbr");
    REQUIRE(has(mask, "%TF.FileFunction,Soldermask,Top*%"));
    REQUIRE(has(mask, "%TF.FilePolarity,Negative*%"));
    REQUIRE(has(mask, "R,0.900000X1.000000*%"));
    REQUIRE_FALSE(has(mask, "C,0.600000*%"));
    // Unless the rules open the mask over the vias: then each via has an opening, 0.05 mm larger all round.
    Board open = sample();
    open.rules.viasCovered = false;
    REQUIRE(has(io::fabricationFiles(open, "sample").at("sample-F_Mask.gbr"), "C,0.700000*%"));
    REQUIRE(has(io::fabricationFiles(open, "sample").at("sample-B_Mask.gbr"), "C,0.700000*%"));
    REQUIRE_FALSE(io::readBoard(io::writeBoard(open)).rules.viasCovered);

    // Paste only where surface-mount parts are: R2 alone on the back.
    REQUIRE(count(files.at("sample-B_Paste.gbr"), "D03*") == 2);
    REQUIRE_FALSE(has(files.at("sample-F_Paste.gbr"), "C,1.700000"));

    const std::string& outline = files.at("sample-Edge_Cuts.gbr");
    REQUIRE(has(outline, "%TF.FileFunction,Profile,NP*%"));
    REQUIRE(count(outline, "D01*") == 4);

    const std::string& plated = files.at("sample-PTH.drl");
    REQUIRE(plated.rfind("M48\n", 0) == 0);
    REQUIRE(has(plated, "METRIC\n"));
    REQUIRE(has(plated, "T1C0.300\nT2C1.000\n"));
    REQUIRE(has(plated, "T1\nX8.0000Y7.2000\nT2\nX10.0000Y15.0000\nM30\n"));
    const std::string& nonPlated = files.at("sample-NPTH.drl");
    REQUIRE(has(nonPlated, "T1C3.200\n"));
    REQUIRE(has(nonPlated, "X20.0000Y15.0000\n"));
}

TEST_CASE("A four-layer board gets a file for every copper layer") {
    Board board = sample();
    board.copperLayers = 4;
    const std::map<std::string, std::string> files = io::fabricationFiles(board, "b");
    REQUIRE(has(files.at("b-In1_Cu.gbr"), "Copper,L2,Inr"));
    REQUIRE(has(files.at("b-In2_Cu.gbr"), "Copper,L3,Inr"));
    REQUIRE(has(files.at("b-B_Cu.gbr"), "Copper,L4,Bot"));
    // Through-hole pads and vias are on the inner layers too.
    REQUIRE(has(files.at("b-In2_Cu.gbr"), "C,0.600000*%"));
    REQUIRE(has(files.at("b-In2_Cu.gbr"), "C,1.700000*%"));
}

TEST_CASE("The OpenPnP placement file has one side per file and no spaces in a column") {
    const Board board = sample();
    const std::string top = io::placementPos(board, Side::Front);
    REQUIRE(has(top, "## Side : top\n"));
    REQUIRE(has(top, "R1        -         R_0603                     5.0000     5.0000    0.0000 top\n"));
    REQUIRE(has(top, "R3        -         R_0603                    25.0000     5.0000   30.0000 top\n"));
    REQUIRE_FALSE(has(top, "R2 "));
    REQUIRE_FALSE(has(top, "J1 "));  // through-hole: not placed by the machine

    // Parts on the back: X negated, as in the files OpenPnP expects for that side.
    const std::string bottom = io::placementPos(board, Side::Back);
    REQUIRE(has(bottom, "R2        4k7_1%    R_0603                   -15.0000     5.0000   90.0000 bottom\n"));
    REQUIRE_FALSE(has(bottom, "R1 "));
}

TEST_CASE("A KiCad netlist places new parts, updates the ones on the board and sets the nets") {
    const std::string text = R"((export (version "E")
      (design (source "demo.kicad_sch"))
      (components
        (comp (ref "R1") (value "10k") (footprint "Resistor_SMD:R_0603")
          (fields (field (name "MPN") "RC0603FR-0710KL"))
          (property (name "Sheetname") (value "Root")))
        (comp (ref "R2") (value "1k") (footprint "Resistor_SMD:R_0603")
          (property (name "Manufacturer") (value "Yageo"))
          (property (name "LCSC") (value "C21190"))
          (property (name "dnp")))
        (comp (ref "U1") (value "MCU") (footprint "Package_QFP:LQFP-999")))
      (nets
        (net (code "1") (name "GND") (node (ref "R1") (pin "1") (pintype "passive")) (node (ref "R2") (pin "1")))
        (net (code "2") (name "/SIG") (node (ref "R1") (pin "2")) (node (ref "R2") (pin "7")) (node (ref "U1") (pin "1"))))
    ))";
    const io::Netlist netlist = io::readKicadNetlist(text);
    REQUIRE(netlist.components.size() == 3);
    REQUIRE(netlist.components[0].footprint == "R_0603");
    REQUIRE(netlist.components[0].fields.at("mpn") == "RC0603FR-0710KL");
    REQUIRE(netlist.components[0].fields.count("sheetname") == 0);
    REQUIRE(netlist.components[1].fields.at("supplier_pn") == "C21190");
    REQUIRE(netlist.components[1].doNotPlace);
    REQUIRE(netlist.nets[1].pins.size() == 3);

    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 12, 8, 90), test::chip("R9", 20, 8)};
    test::connect(board, "OLD", "R1", "1");
    Footprint entry = test::chip("", 0, 0);
    const std::map<std::string, Footprint> library = {{"R_0603", entry}};

    const io::NetlistReport report = io::applyNetlist(board, netlist, library);
    REQUIRE(report.updated == std::vector<std::string>{"R1"});
    REQUIRE(report.added == std::vector<std::string>{"R2"});
    REQUIRE(report.missing.size() == 1);
    REQUIRE(has(report.missing[0], "U1"));
    REQUIRE(has(report.missing[0], "LQFP-999"));
    REQUIRE(report.unknownPins == std::vector<std::string>{"R2.7"});
    REQUIRE(report.notInNetlist == std::vector<std::string>{"R9"});
    REQUIRE(report.nets == 2);

    // R1 stayed where it was; its old net is gone, the new ones are set.
    const Footprint& r1 = board.footprints[board.findFootprint("R1")];
    REQUIRE(r1.position == Point{fromMm(12), fromMm(8)});
    REQUIRE(r1.rotation == 90);
    REQUIRE(r1.value == "10k");
    REQUIRE(board.nets[r1.pads[0].net].name == "GND");
    REQUIRE(board.nets[r1.pads[1].net].name == "/SIG");

    // R2 is new: parked below the board, with its fields.
    const Footprint& r2 = board.footprints[board.findFootprint("R2")];
    REQUIRE(r2.position.y < 0);
    REQUIRE(r2.doNotPlace);
    REQUIRE(r2.fields.at("manufacturer") == "Yageo");
    REQUIRE(board.nets[r2.pads[0].net].name == "GND");
    REQUIRE(r2.pads[1].net == 0);

    // A second import changes nothing more.
    const io::NetlistReport again = io::applyNetlist(board, netlist, library);
    REQUIRE(again.added.empty());
    REQUIRE(board.footprints.size() == 3);

    REQUIRE_THROWS(io::readKicadNetlist("(footprint \"x\")"));
}

TEST_CASE("The board as DXF for a mechanical CAD program") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.cutouts.push_back({{fromMm(5), fromMm(5)}, {fromMm(8), fromMm(5)}, {fromMm(8), fromMm(8)}});
    Footprint part = test::chip("J1", 15, 10);
    part.pads[0].type = PadType::ThroughHole;
    part.pads[0].drill = fromMm(1);
    FootprintGraphic box;
    box.kind = FootprintGraphic::Kind::Circle;
    box.layer = DrawLayer::Fabrication;
    box.radius = fromMm(2);
    part.graphics.push_back(box);
    board.footprints.push_back(part);
    board.vias.push_back({0, {fromMm(20), fromMm(15)}, fromMm(0.6), fromMm(0.3)});
    FootprintGraphic note;
    note.kind = FootprintGraphic::Kind::Text;
    note.layer = DrawLayer::Silkscreen;
    note.text = "A";
    note.a = {fromMm(25), fromMm(3)};
    board.drawings.push_back(note);
    const std::string dxf = io::boardDxf(board);
    const auto count = [&](const std::string& what) {
        std::size_t found = 0;
        for (std::size_t at = dxf.find(what); at != std::string::npos; at = dxf.find(what, at + 1)) ++found;
        return found;
    };
    REQUIRE(dxf.rfind("0\nSECTION\n2\nHEADER\n", 0) == 0);
    REQUIRE(dxf.size() > 5);
    REQUIRE(dxf.compare(dxf.size() - 6, 6, "0\nEOF\n") == 0);
    REQUIRE(count("0\nLINE\n8\nEdge.Cuts\n") == 7);  // four sides of the board, three of the cut-out
    REQUIRE(count("0\nCIRCLE\n8\nDrill\n") == 2);    // the pad and the via
    REQUIRE(dxf.find("0\nCIRCLE\n8\nDrill\n10\n20\n20\n15\n40\n0.15\n") != std::string::npos);
    REQUIRE(count("0\nCIRCLE\n8\nF.Fab\n") == 1);
    REQUIRE(count("0\nLINE\n8\nF.SilkS\n") >= 3);    // the letter A in strokes
    REQUIRE(count("0\nLAYER\n2\n") == 4);
    REQUIRE(dxf.find("$INSUNITS\n70\n4\n") != std::string::npos);

    // And back: the outline and the cut-out come out of the drawing again, the drills stay on their layer.
    io::CadOptions edge;
    edge.layers = {"Edge.Cuts"};
    const io::CadOutline back = io::outlineOf(io::readDxf(dxf), edge);
    REQUIRE(back.loops.size() == 2);
    REQUIRE(back.open.empty());
    Board fresh;
    REQUIRE(io::applyOutline(fresh, back) == 1);
    REQUIRE(fresh.outline.size() == board.outline.size());
    REQUIRE(fresh.cutouts.size() == 1);
    REQUIRE(fresh.cutouts[0].size() == 3);
    for (const Point& corner : board.outline) {
        REQUIRE(std::find(fresh.outline.begin(), fresh.outline.end(), corner) != fresh.outline.end());
    }
    REQUIRE(io::outlineOf(io::readDxf(dxf)).loops.size() > 2);  // every layer: the drills and drawn circles are shapes too
}

TEST_CASE("The outline of a board is read from a DXF drawing of a mechanical CAD program") {
    using ctrlboard::core::toMm;
    const auto box = [](const std::vector<Point>& loop) {
        Coord x0 = loop[0].x, x1 = x0, y0 = loop[0].y, y1 = y0;
        for (const Point& p : loop) {
            x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
        }
        return std::array<double, 4>{toMm(x0), toMm(y0), toMm(x1), toMm(y1)};
    };
    // A rounded rectangle 2 x 1 inch as one closed polyline with bulges, a round hole and a slot of two
    // lines and two arcs; a text is not read and a stray line closes nothing.
    const double b = 0.41421356;  // a quarter circle
    std::ostringstream dxf;
    dxf << "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n1\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n"
        << "0\nLWPOLYLINE\n8\nOUTLINE\n90\n8\n70\n1\n"
        << "10\n0.1\n20\n0\n10\n1.9\n20\n0\n42\n" << b << "\n10\n2\n20\n0.1\n10\n2\n20\n0.9\n42\n" << b
        << "\n10\n1.9\n20\n1\n10\n0.1\n20\n1\n42\n" << b << "\n10\n0\n20\n0.9\n10\n0\n20\n0.1\n42\n" << b << "\n"
        << "0\nCIRCLE\n8\nOUTLINE\n10\n0.5\n20\n0.5\n40\n0.125\n"
        << "0\nLINE\n8\nOUTLINE\n10\n1.2\n20\n0.4\n11\n1.6\n21\n0.4\n"
        << "0\nARC\n8\nOUTLINE\n10\n1.6\n20\n0.5\n40\n0.1\n50\n270\n51\n90\n"
        << "0\nLINE\n8\nOUTLINE\n10\n1.6\n20\n0.6\n11\n1.2\n21\n0.6\n"
        << "0\nARC\n8\nOUTLINE\n10\n1.2\n20\n0.5\n40\n0.1\n50\n90\n51\n270\n"
        << "0\nLINE\n8\nNOTES\n10\n5\n20\n5\n11\n6\n21\n5\n"
        << "0\nTEXT\n8\nOUTLINE\n10\n0\n20\n0\n"
        << "0\nENDSEC\n0\nEOF\n";
    const io::CadOutline drawing = io::outlineOf(io::readCad(dxf.str()));
    REQUIRE(drawing.loops.size() == 3);
    REQUIRE(drawing.open.size() == 1);
    REQUIRE(drawing.skipped == 1);
    REQUIRE(drawing.layers == std::vector<std::string>{"NOTES", "OUTLINE"});
    Board board;
    REQUIRE(io::applyOutline(board, drawing) == 2);
    // Inches became millimetres; the rounded corners stay inside the box and off its corners.
    const auto whole = box(board.outline);
    REQUIRE(whole[0] == Catch::Approx(0).margin(0.001));
    REQUIRE(whole[2] == Catch::Approx(50.8).margin(0.001));
    REQUIRE(whole[3] == Catch::Approx(25.4).margin(0.001));
    REQUIRE(board.outline.size() > 20);
    REQUIRE(std::find(board.outline.begin(), board.outline.end(), Point{0, 0}) == board.outline.end());
    // The hole is a circle of 6.35 mm, the slot 15.24 x 5.08 mm.
    const auto hole = box(board.cutouts[0]);
    const auto other = box(board.cutouts[1]);
    const auto& slot = (hole[2] - hole[0] > other[2] - other[0]) ? hole : other;
    const auto& round = (hole[2] - hole[0] > other[2] - other[0]) ? other : hole;
    REQUIRE(slot[2] - slot[0] == Catch::Approx(15.24).margin(0.01));
    REQUIRE(slot[3] - slot[1] == Catch::Approx(5.08).margin(0.01));
    REQUIRE(round[2] - round[0] == Catch::Approx(6.35).margin(0.01));
    REQUIRE(round[3] - round[1] == Catch::Approx(6.35).margin(0.02));
    // Asked for one layer only, the other is not read; no closed shape is an error, and so is a text that is no DXF.
    io::CadOptions notes;
    notes.layers = {"NOTES"};
    REQUIRE(io::outlineOf(io::readDxf(dxf.str()), notes).loops.empty());
    Board none;
    REQUIRE_THROWS(io::applyOutline(none, io::outlineOf(io::readDxf(dxf.str()), notes)));
    REQUIRE_THROWS(io::readCad("hello\nworld\n"));
}

TEST_CASE("The board goes out to another autorouter as a Specctra design and its tracks come back") {
    Board board;
    board.name = "pair";
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 5, 10), test::chip("R2", 25, 10)};
    board.footprints[1].side = Side::Back;
    test::connect(board, "SIG", "R1", "2");
    test::connect(board, "SIG", "R2", "1");
    test::connect(board, "GND", "R1", "1");
    Zone pour;
    pour.net = board.findNet("GND");
    board.zones.push_back(pour);
    board.keepouts.push_back({-1, {{fromMm(14), fromMm(2)}, {fromMm(16), fromMm(2)}, {fromMm(16), fromMm(6)}}});
    const std::string dsn = io::specctraDsn(board);
    CHECK(dsn.rfind("(pcb \"pair\"", 0) == 0);
    CHECK(dsn.find("(layer F.Cu") != std::string::npos);
    CHECK(dsn.find("(layer B.Cu") != std::string::npos);
    CHECK(dsn.find("(boundary\n      (path pcb 0 0 0 30000 0 30000 20000 0 20000 0 0)") != std::string::npos);
    CHECK(dsn.find("(keepout \"\" (polygon signal 0 14000 2000 16000 2000 16000 6000))") != std::string::npos);
    CHECK(dsn.find("(net \"SIG\"\n      (pins \"R1\"-\"2\" \"R2\"-\"1\")") != std::string::npos);
    CHECK(dsn.find("(net \"GND\"") == std::string::npos);  // the net of the pour is finished here
    CHECK(dsn.find("(place \"R2\" 0 0 front 0)") != std::string::npos);
    CHECK(dsn.find("(use_via \"Via[0-1]_600:300_um\")") != std::string::npos);
    // The pad of the part on the back is given where it stands, on the back layer.
    const Point pad = padPosition(board.footprints[1], board.footprints[1].pads[0]);
    char place[64];
    std::snprintf(place, sizeof place, "\"1\" %lld %lld)", static_cast<long long>(pad.x / 1000), static_cast<long long>(pad.y / 1000));
    CHECK(dsn.find(place) != std::string::npos);
    CHECK(dsn.find("B.Cu -") != std::string::npos);
    long depth = 0;
    for (char c : dsn) depth += c == '(' ? 1 : c == ')' ? -1 : 0;
    CHECK(depth == 0);

    // A session as FreeRouting writes it: tenths of a micrometre.
    const std::string session = R"((session pair.ses
  (base_design pair.dsn)
  (placement (resolution um 10) (component R1 (place R1 0 0 front 0)))
  (was_is)
  (routes
    (resolution um 10)
    (parser (string_quote ") (space_in_quoted_tokens on) (host_cad "x") (host_version "1"))
    (library_out (padstack "Via[0-1]_600:300_um" (shape (circle F.Cu 6000 0 0)) (shape (circle B.Cu 6000 0 0)) (attach off)))
    (network_out
      (net SIG
        (wire (path F.Cu 2500 58000 100000 150000 100000 150000 120000))
        (via "Via[0-1]_600:300_um" 150000 120000)
        (wire (path B.Cu 2500 150000 120000 242000 100000))
      )
      (net OTHER (wire (path F.Cu 2500 0 0 10000 0)))
    )
  )
))";
    const io::SessionReport report = io::applySpecctraSession(board, session);
    CHECK(report.tracks == 3);
    CHECK(report.vias == 1);
    REQUIRE(report.unknownNets.size() == 1);
    CHECK(report.unknownNets[0] == "OTHER");
    REQUIRE(board.tracks.size() == 3);
    CHECK(board.tracks[0].a == Point{fromMm(5.8), fromMm(10)});
    CHECK(board.tracks[0].width == fromMm(0.25));
    CHECK(board.tracks[2].layer == 1);
    CHECK(board.vias[0].position == Point{fromMm(15), fromMm(12)});
    CHECK(board.vias[0].net == board.findNet("SIG"));
    CHECK_THROWS(io::applySpecctraSession(board, "(pcb x)"));
    // Wires that are there already (sent as protected, an arc as its chords) come back without being laid twice.
    {
        Track bend{board.findNet("SIG"), 0, {fromMm(30), fromMm(10)}, {fromMm(34), fromMm(10)}, fromMm(0.25)};
        bend.bow = fromMm(1);
        board.tracks.push_back(bend);
        const std::size_t before = board.tracks.size();
        std::string wire = "(wire (path F.Cu 2500";
        for (const Point p : trackPoints(bend)) wire += " " + std::to_string(p.x / 100) + " " + std::to_string(p.y / 100);
        wire += "))";
        const std::string again = "(session s (routes (resolution um 10) (network_out (net SIG " + wire +
                                  " (wire (path F.Cu 2500 58000 100000 150000 100000)) (wire (path F.Cu 2500 0 50000 10000 50000))))))";
        CHECK(io::applySpecctraSession(board, again).tracks == 1);   // only the new one
        CHECK(board.tracks.size() == before + 1);
        CHECK(board.tracks[before - 1].bow == fromMm(1));
    }
}

TEST_CASE("The manufacturing files read back show what was written") {
    Board board;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.footprints = {test::chip("R1", 10, 10)};
    test::connect(board, "A", "R1", "1");
    const int a = board.findNet("A");
    board.tracks.push_back({a, 0, {fromMm(10.8), fromMm(10)}, {fromMm(20), fromMm(10)}, fromMm(0.25)});
    board.vias.push_back({a, {fromMm(20), fromMm(10)}, fromMm(0.6), fromMm(0.3)});
    const std::map<std::string, std::string> files = io::fabricationFiles(board, "b");
    int copper = 0, drills = 0;
    for (const auto& [name, text] : files) {
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".csv") == 0) continue;
        if (io::looksLikeDrill(text)) {
            const io::GerberImage holes = io::readDrill(text);
            CHECK(holes.notUnderstood == 0);
            for (const io::GerberImage::Flash& hole : holes.flashes) {
                ++drills;
                CHECK(hole.at == Point{fromMm(20), fromMm(10)});
                CHECK(hole.width == fromMm(0.3));
            }
        } else if (text.find("%FSLAX") != std::string::npos) {
            const io::GerberImage image = io::readGerber(text);
            INFO(name);
            CHECK(image.notUnderstood == 0);
            if (name.find("F_Cu") != std::string::npos) {
                ++copper;
                // The track as one stroke of its width, the two pads and the via as flashes.
                REQUIRE(image.strokes.size() == 1);
                CHECK(image.strokes[0].a == Point{fromMm(10.8), fromMm(10)});
                CHECK(image.strokes[0].width == fromMm(0.25));
                CHECK(image.flashes.size() + image.regions.size() >= 3);
                CHECK(image.max.x == fromMm(20.3));
            }
            if (name.find("Edge_Cuts") != std::string::npos) {
                CHECK(image.min.x <= 0);
                CHECK(image.max.x >= fromMm(30));
                CHECK(image.max.y >= fromMm(20));
            }
        }
    }
    CHECK(copper == 1);
    CHECK(drills == 1);

    // What our own files do not use: inches, arcs, clear polarity, an aperture macro.
    const io::GerberImage other = io::readGerber("%FSLAX24Y24*%\n%MOIN*%\n%AMX*1,1,0.01,0,0*%\n%ADD10C,0.01*%\n%ADD11O,0.02X0.04*%\n"
                                                 "D10*\nX10000Y0D02*\nG75*\nG03X0Y10000I-10000J0D01*\nG01*\n%LPC*%\nD11*\nX5000Y5000D03*\nM02*\n");
    CHECK(other.notUnderstood == 0);  // the macro is read, though nothing uses it
    CHECK(other.strokes.size() >= 10);  // a quarter of a circle in chords
    CHECK(other.strokes.back().b == Point{0, fromMm(25.4)});
    for (const io::GerberImage::Stroke& chord : other.strokes) {
        CHECK(std::abs(std::hypot(static_cast<double>(chord.b.x), static_cast<double>(chord.b.y)) - 25.4e6) < 10);
    }
    REQUIRE(other.flashes.size() == 1);
    CHECK(other.flashes[0].clear);
    CHECK(other.flashes[0].kind == io::GerberImage::Flash::Kind::Obround);
    CHECK(other.flashes[0].height == fromMm(1.016));
}

TEST_CASE("The layer build goes with the fabrication files when the board has one of its own") {
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    // The usual build is an assumption of the program: nothing is asked of the maker.
    REQUIRE(io::fabricationFiles(board, "b").count("b-stackup.txt") == 0);
    std::vector<Board::StackLayer> own = defaultStackup(4, fromMm(1.6));
    own[1] = {false, "2116", fromMm(0.11), 4.2};
    setStackup(board, own);
    const std::map<std::string, std::string> files = io::fabricationFiles(board, "b");
    REQUIRE(files.count("b-stackup.txt") == 1);
    const std::string& text = files.at("b-stackup.txt");
    REQUIRE(text.find("Thickness of the board: 1.51 mm") != std::string::npos);
    REQUIRE(text.find("copper      0.035 mm  F.Cu\n") != std::string::npos);
    REQUIRE(text.find("dielectric  0.11 mm  er 4.2  2116\n") != std::string::npos);
    REQUIRE(text.find("copper      0.035 mm  B.Cu\n") != std::string::npos);
    REQUIRE(std::count(text.begin(), text.end(), '\n') == 3 + 7);
}

TEST_CASE("Blind and buried vias: copper only on their layers, drilled apart from the through holes") {
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.rules.viasCovered = false;
    const int net = board.addNet("SIG");
    Via through{net, {fromMm(5), fromMm(5)}, fromMm(0.6), fromMm(0.3)};
    Via blind{net, {fromMm(10), fromMm(5)}, fromMm(0.5), fromMm(0.2)};
    Via buried{net, {fromMm(15), fromMm(5)}, fromMm(0.5), fromMm(0.25)};
    setViaLayers(board, blind, 0, 1);
    setViaLayers(board, buried, 1, 2);
    board.vias = {through, blind, buried};
    const std::map<std::string, std::string> files = io::fabricationFiles(board, "b");
    const auto flashes = [&](const std::string& file) {
        const std::string& text = files.at(file);
        int count = 0;
        for (std::size_t at = text.find("D03*"); at != std::string::npos; at = text.find("D03*", at + 1)) ++count;
        return count;
    };
    REQUIRE(flashes("b-F_Cu.gbr") == 2);     // through and blind
    REQUIRE(flashes("b-In1_Cu.gbr") == 3);   // all three
    REQUIRE(flashes("b-In2_Cu.gbr") == 2);   // through and buried
    REQUIRE(flashes("b-B_Cu.gbr") == 1);     // through only
    REQUIRE(flashes("b-F_Mask.gbr") == 2);   // open where the via reaches the face
    REQUIRE(flashes("b-B_Mask.gbr") == 1);
    // The through holes keep their file; each pair of layers has one of its own.
    REQUIRE(has(files.at("b-PTH.drl"), "Plated,1,4,PTH"));
    REQUIRE(has(files.at("b-PTH.drl"), "X5.0000Y5.0000"));
    REQUIRE_FALSE(has(files.at("b-PTH.drl"), "X10.0000"));
    REQUIRE_FALSE(has(files.at("b-PTH.drl"), "X15.0000"));
    REQUIRE(has(files.at("b-PTH-F_Cu-In1_Cu.drl"), "Plated,1,2,Blind"));
    REQUIRE(has(files.at("b-PTH-F_Cu-In1_Cu.drl"), "T1C0.200"));
    REQUIRE(has(files.at("b-PTH-F_Cu-In1_Cu.drl"), "X10.0000Y5.0000"));
    REQUIRE(has(files.at("b-PTH-In1_Cu-In2_Cu.drl"), "Plated,2,3,Buried"));
    REQUIRE(has(files.at("b-PTH-In1_Cu-In2_Cu.drl"), "X15.0000Y5.0000"));
    // A board without such vias has no such files.
    board.vias = {through};
    for (const auto& [file, content] : io::fabricationFiles(board, "b")) REQUIRE(file.find("-PTH-") == std::string::npos);
}

TEST_CASE("Blind and buried vias in the netlist for the tester and in the file for an outside router") {
    Board board;
    board.name = "four";
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(30), fromMm(20));
    const int net = board.addNet("SIG");
    Via through{net, {fromMm(5), fromMm(5)}, fromMm(0.6), fromMm(0.3)};
    Via top{net, {fromMm(10), fromMm(5)}, fromMm(0.6), fromMm(0.3)};
    Via bottom{net, {fromMm(15), fromMm(5)}, fromMm(0.6), fromMm(0.3)};
    Via buried{net, {fromMm(20), fromMm(5)}, fromMm(0.6), fromMm(0.3)};
    setViaLayers(board, top, 0, 1);
    setViaLayers(board, bottom, 2, 3);
    setViaLayers(board, buried, 1, 2);
    board.vias = {through, top, bottom, buried};
    // The tester probes a via from the faces it reaches: both, the front, the back; a buried one is left out.
    const std::string netlist = io::ipcD356(board);
    REQUIRE(has(netlist, "D0300PA00X+005000Y+005000"));
    REQUIRE(has(netlist, "D0300PA01X+010000Y+005000"));
    REQUIRE(has(netlist, "D0300PA04X+015000Y+005000"));
    REQUIRE_FALSE(has(netlist, "X+020000Y+005000"));
    // The outside router gets each with copper on its own layers only.
    const std::string dsn = io::specctraDsn(board);
    REQUIRE(has(dsn, "(padstack \"Via[0-3]_600:300_um_1-2\"\n      (shape (circle F.Cu 600))\n      (shape (circle In1.Cu 600))\n      (attach off)"));
    REQUIRE(has(dsn, "(padstack \"Via[0-3]_600:300_um_2-3\"\n      (shape (circle In1.Cu 600))\n      (shape (circle In2.Cu 600))\n      (attach off)"));
    REQUIRE(has(dsn, "(via \"Via[0-3]_600:300_um\" 5000 5000 (net \"SIG\")"));
    REQUIRE(has(dsn, "(via \"Via[0-3]_600:300_um_1-2\" 10000 5000 (net \"SIG\")"));
    REQUIRE(has(dsn, "(via \"Via[0-3]_600:300_um_3-4\" 15000 5000 (net \"SIG\")"));
    // The router is offered only the via through the board for what it lays itself.
    REQUIRE(has(dsn, "(via \"Via[0-3]_600:300_um\")"));
}

TEST_CASE("The Gerber reader draws aperture macros and polygon apertures") {
    const auto box = [](const io::GerberImage::Region& region) {
        Point low = region.corners[0], high = region.corners[0];
        for (Point p : region.corners) {
            low = {std::min(low.x, p.x), std::min(low.y, p.y)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y)};
        }
        return std::pair<Point, Point>{low, high};
    };
    // A rounded rectangle as KiCad writes it: an outline and four circles, the sizes given by the aperture.
    // A rectangle by its middle, turned by a quarter; a line by its ends; a variable worked out in the macro.
    const io::GerberImage image = io::readGerber(
        "%FSLAX46Y46*%\n%MOMM*%\n"
        "%AMBOX*\n0 a rectangle $1 by $2 turned by $3*\n21,1,$1,$2,0,0,$3*%\n"
        "%AMLINE*20,1,0.2,-1,0,1,0,0*%\n"
        "%AMRING*$3=$1/2*\n1,1,$1,0,0*\n1,0,$3,0,0*%\n"
        "%AMSHAPE*4,1,3,0,0,1,0,0,1,0,0,0*%\n"
        "%AMHEX*5,1,6,0,0,2,0*%\n"
        "%AMBAD*6,0,0,5,0.5,0.5,2,0.1,6,0*%\n"
        "%ADD10BOX,2X1X0*%\n%ADD11BOX,2X1X90*%\n%ADD12LINE*%\n%ADD13RING,1.0*%\n%ADD14SHAPE*%\n%ADD15HEX*%\n%ADD16P,2X4X45*%\n%ADD17BAD*%\n%ADD18NOSUCH*%\n"
        "D10*\nX10000000Y10000000D03*\nD11*\nX20000000Y10000000D03*\nD12*\nX30000000Y10000000D03*\n"
        "D13*\nX40000000Y10000000D03*\nD14*\nX50000000Y10000000D03*\nD15*\nX60000000Y10000000D03*\nD16*\nX70000000Y10000000D03*\n"
        "D17*\nX80000000Y10000000D03*\nD18*\nX90000000Y10000000D03*\nM02*\n");
    CHECK(image.notUnderstood == 1);   // the aperture of a macro that was not given
    REQUIRE(image.regions.size() == 8 + 6);   // the moire last: two rings of two halves, and a cross
    CHECK(box(image.regions[8]) == std::pair<Point, Point>{{fromMm(77.5), fromMm(10)}, {fromMm(82.5), fromMm(12.5)}});
    CHECK(box(image.regions[12]) == std::pair<Point, Point>{{fromMm(77), fromMm(9.95)}, {fromMm(83), fromMm(10.05)}});
    // 2 x 1 at (10, 10).
    CHECK(box(image.regions[0]) == std::pair<Point, Point>{{fromMm(9), fromMm(9.5)}, {fromMm(11), fromMm(10.5)}});
    // The same turned by a quarter: 1 x 2 at (20, 10).
    CHECK(box(image.regions[1]) == std::pair<Point, Point>{{fromMm(19.5), fromMm(9)}, {fromMm(20.5), fromMm(11)}});
    // A line 2 long and 0.2 wide at (30, 10).
    CHECK(box(image.regions[2]) == std::pair<Point, Point>{{fromMm(29), fromMm(9.9)}, {fromMm(31), fromMm(10.1)}});
    // A circle of 1.0 and inside it one of half that, taking away.
    CHECK_FALSE(image.regions[3].clear);
    CHECK(box(image.regions[3]).second.x == fromMm(40.5));
    CHECK(image.regions[4].clear);
    CHECK(box(image.regions[4]).second.x == fromMm(40.25));
    // The outline: a triangle, its closing corner not kept twice.
    CHECK(image.regions[5].corners == std::vector<Point>{{fromMm(50), fromMm(10)}, {fromMm(51), fromMm(10)}, {fromMm(50), fromMm(11)}});
    // A hexagon in a circle of 2, and a square aperture turned to stand on its sides.
    CHECK(image.regions[6].corners.size() == 6);
    CHECK(box(image.regions[6]).second.x == fromMm(61));
    REQUIRE(image.regions[7].corners.size() == 4);
    const double half = std::sqrt(0.5);
    CHECK(std::abs(static_cast<double>(box(image.regions[7]).second.x) - (70 + half) * 1e6) < 2);
    // What was not understood is still put down as a dot, so the place is seen.
    CHECK(image.flashes.size() == 1);
    // On a clear layer what a macro draws takes away, and what it takes away draws.
    const io::GerberImage cleared = io::readGerber("%FSLAX46Y46*%\n%MOMM*%\n%AMRING*1,1,1,0,0*\n1,0,0.5,0,0*%\n%ADD13RING*%\n%LPC*%\nD13*\nX0Y0D03*\nM02*\n");
    REQUIRE(cleared.regions.size() == 2);
    CHECK(cleared.regions[0].clear);
    CHECK_FALSE(cleared.regions[1].clear);
    // A thermal: four pieces of a ring, none across the gaps on the axes.
    const io::GerberImage thermal = io::readGerber("%FSLAX46Y46*%\n%MOMM*%\n%AMTH*7,0,0,2,1.2,0.3,0*%\n%ADD10TH*%\nD10*\nX0Y0D03*\nM02*\n");
    REQUIRE(thermal.regions.size() == 4);
    for (const io::GerberImage::Region& piece : thermal.regions) {
        for (Point corner : piece.corners) {
            CHECK(std::abs(corner.x) >= fromMm(0.15) - 2);
            CHECK(std::abs(corner.y) >= fromMm(0.15) - 2);
            CHECK(std::hypot(static_cast<double>(corner.x), static_cast<double>(corner.y)) <= 1e6 + 2);
            CHECK(std::hypot(static_cast<double>(corner.x), static_cast<double>(corner.y)) >= 0.6e6 - 2);
        }
    }
}

TEST_CASE("A slot comes from KiCad, is kept in the file, drilled with G85 and read back as a stroke") {
    const Footprint read = io::importKicadFootprint(R"((footprint "Slot" (layer "F.Cu")
  (pad "1" thru_hole oval (at 0 0) (size 3.6 2.2) (drill oval 2.85 1.35) (layers "*.Cu" "*.Mask"))
  (pad "2" thru_hole oval (at 10 0 90) (size 3.6 2.2) (drill oval 2.85 1.35) (layers "*.Cu" "*.Mask"))
  (pad "3" thru_hole circle (at 20 0) (size 2 2) (drill 1) (layers "*.Cu" "*.Mask"))))");
    REQUIRE(read.pads.size() == 3);
    REQUIRE(read.pads[0].drill == fromMm(2.85));
    REQUIRE(read.pads[0].drillHeight == fromMm(1.35));
    REQUIRE(padSlot(read.pads[0]));
    REQUIRE_FALSE(padSlot(read.pads[2]));
    REQUIRE(padDrillWidth(read.pads[0]) == fromMm(1.35));

    Board board;
    board.name = "slot";
    board.setRectangularOutline(fromMm(40), fromMm(20));
    Footprint placed = read;
    placed.reference = "J1";
    placed.position = {fromMm(5), fromMm(10)};
    board.footprints.push_back(placed);

    // Along the pad's x: the slot runs 1.5 mm (2.85 - 1.35) between the middles of its round ends.
    const PadHole flat = padHole(board.footprints[0], board.footprints[0].pads[0]);
    REQUIRE(flat.slot());
    REQUIRE(flat.width == fromMm(1.35));
    REQUIRE(flat.b.x - flat.a.x == fromMm(1.5));
    REQUIRE(flat.a.y == flat.b.y);
    // The pad turned by 90 degrees turns its slot with it.
    const PadHole turned = padHole(board.footprints[0], board.footprints[0].pads[1]);
    REQUIRE(std::abs(turned.a.x - turned.b.x) <= 1);
    REQUIRE(std::abs(turned.b.y - turned.a.y) == fromMm(1.5));

    const Board again = io::readBoard(io::writeBoard(board));
    REQUIRE(again.footprints[0].pads[0].drillHeight == fromMm(1.35));
    REQUIRE(again.footprints[0].pads[2].drillHeight == 0);

    const std::map<std::string, std::string> files = io::fabricationFiles(board, "slot");
    const std::string& drill = files.at("slot-PTH.drl");
    REQUIRE(has(drill, "C1.350"));
    REQUIRE(has(drill, "X4.2500Y10.0000G85X5.7500Y10.0000"));
    REQUIRE(count(drill, "G85") == 2);
    const io::GerberImage image = io::readDrill(drill);
    REQUIRE(image.notUnderstood == 0);
    REQUIRE(image.strokes.size() == 2);
    REQUIRE(image.flashes.size() == 1);
    REQUIRE(image.strokes[0].width == fromMm(1.35));
}

TEST_CASE("Drill files with numbers without a decimal point are read by the format they give") {
    // KiCad 5: format 3:3 in a comment, metric, trailing zeros kept (the digits stand at the right).
    const io::GerberImage kicad = io::readDrill("M48\n; FORMAT={3:3/ absolute / metric / suppress leading zeros}\nFMAT,2\nMETRIC,TZ\n"
                                                "T1C0.400\nT2C1.000\n%\nG90\nG05\nT1\nX21590Y-62230\nX5Y-1000\nT2\nX100000Y-5000G85X101500Y-5000\nM30\n");
    CHECK(kicad.notUnderstood == 0);
    REQUIRE(kicad.flashes.size() == 2);
    CHECK(kicad.flashes[0].at == Point{fromMm(21.59), fromMm(-62.23)});
    CHECK(kicad.flashes[0].width == fromMm(0.4));
    CHECK(kicad.flashes[1].at == Point{fromMm(0.005), fromMm(-1)});
    REQUIRE(kicad.strokes.size() == 1);
    CHECK(kicad.strokes[0].a == Point{fromMm(100), fromMm(-5)});
    CHECK(kicad.strokes[0].b == Point{fromMm(101.5), fromMm(-5)});
    // Inches 2.4 with leading zeros kept: the digits stand at the left, the zeros at the end were left out.
    const io::GerberImage inch = io::readDrill("M48\nINCH,LZ\nT01C0.0320\n%\nT01\nX0125Y015\nX-01Y02\nM30\n");
    CHECK(inch.notUnderstood == 0);
    REQUIRE(inch.flashes.size() == 2);
    CHECK(inch.flashes[0].at == Point{fromMm(1.25 * 25.4), fromMm(1.5 * 25.4)});
    CHECK(inch.flashes[1].at == Point{fromMm(-1 * 25.4), fromMm(2 * 25.4)});
    // The pattern in the units line (METRIC,TZ,000.00) and Altium's FILE_FORMAT comment.
    const io::GerberImage pattern = io::readDrill("M48\nMETRIC,TZ,000.00\nT1C0.3\n%\nT1\nX12345Y-100\nM30\n");
    REQUIRE(pattern.flashes.size() == 1);
    CHECK(pattern.flashes[0].at == Point{fromMm(123.45), fromMm(-1)});
    // A routed slot as KiCad 5 writes one: G00 to the start, M15 down, G01 along, M16 up.
    const io::GerberImage routed = io::readDrill("M48\nMETRIC,TZ\nT1C0.600\n%\nG90\nG05\nT1\nG00X77700Y-21500\nM15\nG01X77700Y-21850\nM16\nG05\nM30\n");
    CHECK(routed.notUnderstood == 0);
    CHECK(routed.flashes.empty());
    REQUIRE(routed.strokes.size() == 1);
    CHECK(routed.strokes[0].a == Point{fromMm(77.7), fromMm(-21.5)});
    CHECK(routed.strokes[0].b == Point{fromMm(77.7), fromMm(-21.85)});
    CHECK(routed.strokes[0].width == fromMm(0.6));
    const io::GerberImage altium = io::readDrill("M48\n;FILE_FORMAT=2:5\nINCH,TZ\nT1C0.0130\n%\nT01\nX132500Y-25000\nM30\n");
    REQUIRE(altium.flashes.size() == 1);
    CHECK(altium.flashes[0].at == Point{fromMm(1.325 * 25.4), fromMm(-0.25 * 25.4)});
}

TEST_CASE("Openings a footprint draws on the mask and paste layers go into those files, a pad shrunk away gives none") {
    // Solder-mask-defined bumps (EPC): the pad itself opens nothing, the opening is drawn smaller than the copper.
    Board board;
    board.name = "bump";
    board.setRectangularOutline(fromMm(10), fromMm(10));
    Footprint part;
    part.reference = "Q1";
    part.position = {fromMm(5), fromMm(5)};
    Pad pad;
    pad.name = "1";
    pad.type = PadType::Smd;
    pad.shape = PadShape::Circle;
    pad.width = pad.height = fromMm(0.4);
    pad.maskExpansion = -fromMm(0.4);
    pad.pasteShrink = fromMm(0.3);
    part.pads.push_back(pad);
    FootprintGraphic mask;
    mask.kind = FootprintGraphic::Kind::Polygon;
    mask.layer = DrawLayer::Mask;
    mask.filled = true;
    mask.points = {{-fromMm(0.15), -fromMm(0.15)}, {fromMm(0.15), -fromMm(0.15)}, {fromMm(0.15), fromMm(0.15)}, {-fromMm(0.15), fromMm(0.15)}};
    part.graphics.push_back(mask);
    FootprintGraphic paste;
    paste.kind = FootprintGraphic::Kind::Circle;
    paste.layer = DrawLayer::Paste;
    paste.filled = true;
    paste.radius = fromMm(0.12);
    part.graphics.push_back(paste);
    board.footprints.push_back(part);
    const auto files = io::fabricationFiles(board, "bump");
    const std::string& maskFile = files.at("bump-F_Mask.gbr");
    REQUIRE_FALSE(has(maskFile, "C,0.400000"));                 // the pad opens nothing itself
    REQUIRE(count(maskFile, "G36*") == 1);                        // the drawn opening
    REQUIRE(has(maskFile, "X4850000Y4850000D01*"));
    const std::string& pasteFile = files.at("bump-F_Paste.gbr");
    REQUIRE(has(pasteFile, "C,0.240000*%"));                     // the drawn window, not the shrunk pad
    REQUIRE(count(pasteFile, "D03*") == 1);
    REQUIRE(files.at("bump-B_Mask.gbr").find("G36*") == std::string::npos);
}

TEST_CASE("The board as one IPC-2581 file: layers, packages, nets, copper, holes, slots and the bill of materials") {
    Board board = sample();
    // A slot, a cutout, a pour and a part number besides what the sample has.
    Footprint slotted;
    slotted.reference = "J2";
    slotted.name = "SLOT";
    slotted.position = {fromMm(20), fromMm(15)};
    Pad slot;
    slot.name = "1";
    slot.type = PadType::ThroughHole;
    slot.shape = PadShape::Oval;
    slot.width = fromMm(1.6);
    slot.height = fromMm(3.0);
    slot.drill = fromMm(0.8);
    slot.drillHeight = fromMm(2.2);
    slotted.pads.push_back(slot);
    board.footprints.push_back(slotted);
    board.footprints[0].fields["mpn"] = "RC0603FR-0710KL";
    board.cutouts.push_back({{fromMm(26), fromMm(12)}, {fromMm(28), fromMm(12)}, {fromMm(28), fromMm(14)}, {fromMm(26), fromMm(14)}});
    const int net = board.findNet("A");
    board.footprints[0].pads[1].net = net;

    Track bend{net, 0, {fromMm(20), fromMm(4)}, {fromMm(24), fromMm(4)}, fromMm(0.25)};
    bend.bow = fromMm(1);
    board.tracks.push_back(bend);
    const std::string xml = io::ipc2581(board, "sample");
    CHECK(has(xml, "<IPC-2581 revision=\"C\" xmlns=\"http://webstds.ipc.org/2581\""));
    // The arc track as one Arc around its centre.
    CHECK(count(xml, "<Arc startX=\"20\" startY=\"4\" endX=\"24\" endY=\"4\" centerX=\"22\"") == 1);
    CHECK(xml.substr(xml.size() - 12) == "</IPC-2581>\n");
    // Copper on two layers, mask, paste and the drill through the board.
    CHECK(has(xml, "<Layer name=\"F.Cu\" layerFunction=\"SIGNAL\" side=\"TOP\""));
    CHECK(has(xml, "<Layer name=\"B.Cu\" layerFunction=\"SIGNAL\" side=\"BOTTOM\""));
    CHECK(has(xml, "layerFunction=\"SOLDERMASK\" side=\"TOP\""));
    CHECK(has(xml, "<Layer name=\"DRILL_1_2\" layerFunction=\"DRILL\" side=\"ALL\" polarity=\"POSITIVE\"><Span fromLayer=\"F.Cu\" toLayer=\"B.Cu\"/>"));
    // A part for each footprint, the one on the back mirrored; packages shared by footprints alike.
    CHECK(count(xml, "<Component ") == 5);
    CHECK(has(xml, "refDes=\"R2\" packageRef=\"R_0603\" part=\"4k7 1%\" layerRef=\"B.Cu\" mountType=\"SMT\"><Xform rotation=\"90\" mirror=\"true\"/>"));
    CHECK(count(xml, "<Package name=\"R_0603\"") == 1);
    CHECK(has(xml, "part=\"RC0603FR-0710KL\""));
    // The net with the pin it joins; tracks on both layers, the via on both, its hole.
    CHECK(has(xml, "<LogicalNet name=\"A\"><PinRef componentRef=\"R1\" pin=\"2\"/></LogicalNet>"));
    CHECK(count(xml, "<Line startX=\"5.8\" startY=\"5\" endX=\"8\" endY=\"7.2\">") == 1);
    CHECK(count(xml, "padUsage=\"VIA\"") == 2);
    CHECK(has(xml, "diameter=\"0.3\" platingStatus=\"VIA\""));
    CHECK(has(xml, "diameter=\"3.2\" platingStatus=\"NONPLATED\""));
    CHECK(has(xml, "diameter=\"1\" platingStatus=\"PLATED\""));
    // The slot as a cavity as long as the hole, turned the way it runs.
    CHECK(count(xml, "<SlotCavity ") == 1);
    CHECK(has(xml, "<Oval width=\"2.2\" height=\"0.8\"/>"));
    // The outline with its cutout, and a line of the bill of materials for each kind of part.
    CHECK(has(xml, "<Profile><Polygon>"));
    CHECK(count(xml, "<Cutout>") == 1);
    CHECK(count(xml, "<BomItem ") == 5);
    CHECK(has(xml, "OEMDesignNumberRef=\"RC0603FR-0710KL\" quantity=\"1\""));

    // Checked against the schema of IPC-2581C where xmllint is there to do it.
    namespace fs = std::filesystem;
    const fs::path schema = fs::path(CTRLBOARD_TEST_DATA) / "ipc2581" / "IPC-2581C.xsd";
    const fs::path file = fs::temp_directory_path() / "ctrlboard-ipc2581-test.xml";
    { std::ofstream(file) << xml; }
#ifndef _WIN32
    if (std::system("xmllint --version >/dev/null 2>&1") == 0) {
        const std::string command = "xmllint --noout --schema '" + schema.string() + "' '" + file.string() + "' >/dev/null 2>&1";
        CHECK(std::system(command.c_str()) == 0);
    }
#endif
    fs::remove(file);
}

TEST_CASE("JLCPCB's corrections of the turn of parts fill the table and turn the parts in the placement file") {
    const std::map<std::string, double> rows = io::jlcpcbPlacementRotations();
    CHECK(rows.at("SOT-23*") == -90);
    CHECK(rows.at("SOIC-*") == 270);
    CHECK(rows.at("SOP-18_*") == 0);
    CHECK(rows.at("SOP-*") == 270);
    Board board;
    board.setRectangularOutline(fromMm(20), fromMm(20));
    Footprint sot;
    sot.reference = "Q1";
    sot.name = "SOT-23";
    sot.rotation = 90;
    board.footprints.push_back(sot);
    Footprint sop = sot;
    sop.reference = "U1";
    sop.name = "SOP-18_7.0x12.5mm_P1.27mm";
    board.footprints.push_back(sop);
    Footprint chip = sot;
    chip.reference = "R1";
    chip.name = "R_0603_1608Metric";
    board.footprints.push_back(chip);
    board.placementRotations = rows;
    CHECK(io::placementRotation(board, board.footprints[0]) == 0);     // 90 - 90
    CHECK(io::placementRotation(board, board.footprints[1]) == 90);    // the longer row SOP-18_ wins over SOP-
    CHECK(io::placementRotation(board, board.footprints[2]) == 90);    // a chip has no row

    // The two rows that also move the part: the move turns with the part and is mirrored on the back.
    const std::map<std::string, Point> moves = io::jlcpcbPlacementOffsets();
    REQUIRE(moves.size() == 2);
    CHECK(moves.at("PinHeader_2x05_P1.27mm_Vertical*") == Point{fromMm(2.54), fromMm(0.635)});
    CHECK(rows.at("PinHeader_2x05_P1.27mm_Vertical*") == 90);
    board.placementOffsets = moves;
    Footprint usb = sot;
    usb.reference = "J1";
    usb.name = "USB_C_Receptacle_XKB_U262-16XN-4BVC11";
    usb.position = {fromMm(10), fromMm(5)};
    usb.rotation = 0;
    Pad pin;
    pin.name = "A1";
    pin.width = pin.height = fromMm(0.3);
    usb.pads = {pin};
    board.footprints.push_back(usb);
    CHECK(io::placementPosition(board, board.footprints[3]) == Point{fromMm(11.44), fromMm(5)});
    board.footprints[3].rotation = 90;
    CHECK(io::placementPosition(board, board.footprints[3]) == Point{fromMm(10), fromMm(6.44)});
    board.footprints[3].rotation = 0;
    board.footprints[3].side = Side::Back;
    CHECK(io::placementPosition(board, board.footprints[3]) == Point{fromMm(8.56), fromMm(5)});
    CHECK(io::placementPosition(board, board.footprints[2]) == board.footprints[2].position);   // no row: where it is
    // All placement files take the moved place.
    board.footprints[3].side = Side::Front;
    CHECK(io::placementCsv(board).find(",11.44,5,") != std::string::npos);
    CHECK(io::placementCsv(board, "jlcpcb").find("J1,11.44,5,Top") != std::string::npos);
    CHECK(io::placementPos(board, Side::Front).find("11.4400") != std::string::npos);
    // Kept with the board.
    CHECK(io::readBoard(io::writeBoard(board)).placementOffsets == moves);
}

namespace {

// The lines of a file of an ODB++ job.
std::vector<std::string> odbLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}
std::vector<std::string> odbWords(const std::string& line) {
    std::vector<std::string> words;
    std::istringstream in(line.substr(0, line.find(';')));
    for (std::string word; in >> word;) words.push_back(word);
    return words;
}

// Checks an ODB++ job the way a reader takes it apart: every layer of the matrix has its file, every
// features file counts its features and names the symbols and attributes it uses, surfaces run the right
// way round, and every reference of eda/data and of the component files points at something there.
void checkOdbJob(const std::map<std::string, std::string>& files, const std::string& job) {
    INFO("ODB++ job " << job);
    REQUIRE(files.count(job + "/matrix/matrix"));
    REQUIRE(files.count(job + "/misc/info"));
    REQUIRE(files.count(job + "/steps/pcb/stephdr"));
    REQUIRE(files.count(job + "/steps/pcb/profile"));
    REQUIRE(files.count(job + "/steps/pcb/eda/data"));
    // The matrix: layers by name and type.
    std::map<std::string, std::string> typeOf;
    std::string name, type;
    for (const std::string& line : odbLines(files.at(job + "/matrix/matrix"))) {
        const std::string trimmed = line.substr(line.find_first_not_of(' ') == std::string::npos ? line.size() : line.find_first_not_of(' '));
        if (trimmed.rfind("NAME=", 0) == 0) name = trimmed.substr(5);
        if (trimmed.rfind("TYPE=", 0) == 0) type = trimmed.substr(5);
        if (trimmed == "}" && !type.empty()) {
            CHECK(typeOf.emplace(name, type).second);   // names are unique
            for (const char c : name) CHECK(((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '+' || c == '.'));
            type.clear();
        }
    }
    REQUIRE(typeOf.size() >= 10);
    // Each features file.
    std::map<std::string, int> featureCount;
    const auto checkFeatures = [&](const std::string& path) {
        INFO(path);
        int declared = -1, symbols = 0, attributes = 0, records = 0;
        bool inSurface = false;
        for (const std::string& line : odbLines(files.at(path))) {
            const std::vector<std::string> w = odbWords(line);
            if (w.empty() || line[0] == '#') continue;
            if (w[0] == "F") declared = std::stoi(w[1]);
            else if (w[0][0] == '$') {
                CHECK(std::stoi(w[0].substr(1)) == symbols++);
            } else if (w[0][0] == '@') {
                CHECK(std::stoi(w[0].substr(1)) == attributes++);
            } else if (w[0] == "L") {
                ++records;
                REQUIRE(w.size() == 8);
                CHECK(std::stoi(w[5]) < symbols);
            } else if (w[0] == "A") {
                // An arc: start, end, centre, symbol, polarity, dcode, clockwise.
                ++records;
                REQUIRE(w.size() == 11);
                CHECK(std::stoi(w[7]) < symbols);
                CHECK((w[10] == "Y" || w[10] == "N"));
            } else if (w[0] == "P") {
                ++records;
                REQUIRE(w.size() == 8);
                CHECK(std::stoi(w[3]) < symbols);
                CHECK(w[6] == "8");
            } else if (w[0] == "S") {
                ++records;
                inSurface = true;
            } else if (w[0] == "SE") {
                CHECK(inSurface);
                inSurface = false;
            }
            // The attributes of a feature name only attributes of the file.
            const auto semicolon = line.find(';');
            if (semicolon != std::string::npos && (w[0] == "L" || w[0] == "A" || w[0] == "P" || w[0] == "S")) {
                std::istringstream list(line.substr(semicolon + 1));
                for (std::string item; std::getline(list, item, ',');) {
                    if (item.empty() || item == ";") continue;
                    CHECK(std::stoi(item.substr(0, item.find('='))) < attributes);
                }
            }
        }
        CHECK_FALSE(inSurface);
        CHECK(declared == records);
        return records;
    };
    for (const auto& [layerName, layerType] : typeOf) {
        if (layerType == "COMPONENT") {
            REQUIRE(files.count(job + "/steps/pcb/layers/" + layerName + "/components"));
        } else {
            REQUIRE(files.count(job + "/steps/pcb/layers/" + layerName + "/features"));
            featureCount[layerName] = checkFeatures(job + "/steps/pcb/layers/" + layerName + "/features");
        }
    }
    CHECK(checkFeatures(job + "/steps/pcb/profile") == 1);
    // Surfaces: islands clockwise, holes counter-clockwise.
    for (const auto& [path, text] : files) {
        std::vector<std::pair<double, double>> ring;
        bool island = true;
        for (const std::string& line : odbLines(text)) {
            const std::vector<std::string> w = odbWords(line);
            if (w.empty()) continue;
            if (w[0] == "OB") {
                ring = {{std::stod(w[1]), std::stod(w[2])}};
                island = w[3] == "I";
            } else if (w[0] == "OS") {
                ring.push_back({std::stod(w[1]), std::stod(w[2])});
            } else if (w[0] == "OE") {
                double twice = 0;
                for (std::size_t i = 0; i + 1 < ring.size(); ++i) twice += ring[i].first * ring[i + 1].second - ring[i + 1].first * ring[i].second;
                INFO(path);
                CHECK((island ? twice < 0 : twice > 0));
                CHECK(ring.front() == ring.back());   // closed
            }
        }
    }
    // eda/data: layers, nets and their subnets with the features they are; packages.
    std::vector<std::string> edaLayers;
    std::vector<std::vector<std::vector<std::string>>> subnets;   // net -> subnet -> its head
    int packages = 0;
    for (const std::string& line : odbLines(files.at(job + "/steps/pcb/eda/data"))) {
        const std::vector<std::string> w = odbWords(line);
        if (w.empty() || line[0] == '#') continue;
        if (w[0] == "LYR") edaLayers.assign(w.begin() + 1, w.end());
        else if (w[0] == "NET") subnets.emplace_back();
        else if (w[0] == "SNT") {
            REQUIRE_FALSE(subnets.empty());
            subnets.back().push_back(std::vector<std::string>(w.begin() + 1, w.end()));
        } else if (w[0] == "FID") {
            REQUIRE(w.size() == 4);
            const std::size_t layer = std::stoul(w[2]);
            REQUIRE(layer < edaLayers.size());
            const std::string& layerType = typeOf.at(edaLayers[layer]);
            CHECK((w[1] == "C" ? (layerType == "SIGNAL" || layerType == "POWER_GROUND") : layerType == "DRILL"));
            CHECK(std::stoi(w[3]) < featureCount.at(edaLayers[layer]));
        } else if (w[0] == "PKG") ++packages;
    }
    REQUIRE(subnets.size() >= 1);
    // The parts: each names a package, each pin the net and the subnet that is that very pin.
    for (const char* side : {"comp_+_top", "comp_+_bot"}) {
        int component = -1;
        for (const std::string& line : odbLines(files.at(job + "/steps/pcb/layers/" + side + "/components"))) {
            const std::vector<std::string> w = odbWords(line);
            if (w.empty() || line[0] == '#') continue;
            if (w[0] == "CMP") {
                ++component;
                REQUIRE(w.size() == 8);
                CHECK(std::stoi(w[1]) < packages);
                CHECK(w[5] == (std::string(side) == "comp_+_top" ? "N" : "M"));
            } else if (w[0] == "TOP") {
                REQUIRE(w.size() == 9);
                const std::size_t net = std::stoul(w[6]), subnet = std::stoul(w[7]);
                REQUIRE(net < subnets.size());
                REQUIRE(subnet < subnets[net].size());
                const std::vector<std::string>& head = subnets[net][subnet];
                REQUIRE(head.size() == 4);
                CHECK(head[0] == "TOP");
                CHECK(head[1] == (std::string(side) == "comp_+_top" ? "T" : "B"));
                CHECK(std::stoi(head[2]) == component);
                CHECK(head[3] == w[1]);
            }
        }
    }
}

}  // namespace

TEST_CASE("The board as an ODB++ job: matrix, layers, profile, parts and nets that hold together") {
    Board board = sample();
    // A slot, a cutout, a pour, a blind via on four layers besides what the sample has.
    board.copperLayers = 4;
    Footprint slotted;
    slotted.reference = "J2";
    slotted.name = "SLOT";
    slotted.position = {fromMm(20), fromMm(15)};
    Pad slot;
    slot.name = "1";
    slot.type = PadType::ThroughHole;
    slot.shape = PadShape::Oval;
    slot.width = fromMm(1.6);
    slot.height = fromMm(3.0);
    slot.drill = fromMm(0.8);
    slot.drillHeight = fromMm(2.2);
    slotted.pads.push_back(slot);
    board.footprints.push_back(slotted);
    board.cutouts.push_back({{fromMm(26), fromMm(12)}, {fromMm(28), fromMm(12)}, {fromMm(28), fromMm(14)}, {fromMm(26), fromMm(14)}});
    Via blind{board.findNet("A"), {fromMm(14), fromMm(4)}, fromMm(0.3), fromMm(0.15)};
    setViaLayers(board, blind, 0, 1);
    board.vias.push_back(blind);
    Zone pour;
    pour.net = board.findNet("A");
    pour.layer = 2;
    pour.outline = {{fromMm(1), fromMm(1)}, {fromMm(10), fromMm(1)}, {fromMm(10), fromMm(8)}, {fromMm(1), fromMm(8)}};
    board.zones.push_back(pour);
    fillZones(board);
    // An arc track: one arc feature, not a row of chords.
    Track bend{board.findNet("A"), 0, {fromMm(20), fromMm(4)}, {fromMm(24), fromMm(4)}, fromMm(0.25)};
    bend.bow = fromMm(1);
    board.tracks.push_back(bend);
    const auto files = io::odbFiles(board, "Sample Board");
    checkOdbJob(files, "sample_board");
    {
        int arcs = 0;
        for (const std::string& line : odbLines(files.at("sample_board/steps/pcb/layers/top/features"))) arcs += line.rfind("A 20 4 24 4 ", 0) == 0;
        CHECK(arcs == 1);
    }
    const std::string matrix = files.at("sample_board/matrix/matrix");
    // Four copper layers between the masks, the drill through the board and the one of the blind via.
    CHECK(has(matrix, "NAME=top\n"));
    CHECK(has(matrix, "NAME=in1\n"));
    CHECK(has(matrix, "NAME=in2\n"));
    CHECK(has(matrix, "NAME=bottom\n"));
    CHECK(has(matrix, "NAME=drill\n   OLD_NAME=\n   POLARITY=POSITIVE\n   START_NAME=top\n   END_NAME=bottom\n"));
    CHECK(has(matrix, "NAME=drill_top-in1\n"));
    CHECK(matrix.find("NAME=smt") < matrix.find("NAME=top\n"));
    CHECK(matrix.find("NAME=bottom\n") < matrix.find("NAME=smb"));
    // The holes: plated, not plated, vias by the attribute .drill; the slot as a line.
    const std::string drill = files.at("sample_board/steps/pcb/layers/drill/features");
    CHECK(has(drill, "@0 .drill"));
    CHECK(has(drill, " ;0=0\n"));
    CHECK(has(drill, " ;0=1\n"));
    CHECK(has(drill, " ;0=2\n"));
    CHECK(has(drill, "\nL 20 14.3 20 15.7 "));
    CHECK(has(files.at("sample_board/steps/pcb/layers/drill_top-in1/features"), "\nP 14 4 "));
    // The profile with its cutout as a hole, the parts on their sides, the poured copper of net A.
    CHECK(count(files.at("sample_board/steps/pcb/profile"), " H\n") == 1);
    CHECK(count(files.at("sample_board/steps/pcb/layers/comp_+_bot/components"), "\nCMP ") == 1);
    CHECK(has(files.at("sample_board/steps/pcb/layers/comp_+_bot/components"), " 270 M R2 "));   // 90 counter-clockwise: 270 clockwise
    CHECK(has(files.at("sample_board/steps/pcb/eda/data"), "NET A ;;\nSNT VIA\nFID C 0 "));   // net A joins no pin here: its vias first, then its tracks
    CHECK(count(files.at("sample_board/steps/pcb/layers/in2/features"), "\nS P 0") >= 1);   // as a surface
    CHECK(count(files.at("sample_board/steps/pcb/layers/in2/features"), "\nOB ") >= 1);
    // As one archive, the files under the job's folder.
    const std::string zip = io::odbArchive(board, "Sample Board");
    CHECK(zip.substr(0, 4) == std::string("PK\x03\x04", 4));
    CHECK(has(zip, "sample_board/steps/pcb/eda/data"));
}

TEST_CASE("Every example board makes an ODB++ job that holds together") {
    namespace fs = std::filesystem;
    int checked = 0;
    for (const auto& entry : fs::recursive_directory_iterator(fs::path(CTRLBOARD_TEST_DATA) / ".." / ".." / "examples")) {
        if (entry.path().extension() != ".ctrlboard") continue;
        const Board board = io::loadBoard(entry.path().string());
        INFO(entry.path().string());
        checkOdbJob(io::odbFiles(board, entry.path().stem().string()), [&] {
            std::string n;
            for (const char c : entry.path().stem().string()) n += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '+' || c == '.') ? c : '_';
            return n;
        }());
        ++checked;
    }
    CHECK(checked >= 12);
}

TEST_CASE("A track that is an arc: kept in the file, one circular stroke in the Gerber, its copper checked along the arc") {
    Board board;
    board.name = "arc";
    board.setRectangularOutline(fromMm(30), fromMm(30));
    const int net = board.addNet("SIG"), other = board.addNet("GND");
    // A half circle of radius 5 mm round (15, 10), from (10, 10) to (20, 10), bowing up to (15, 15).
    Track arc{net, 0, {fromMm(10), fromMm(10)}, {fromMm(20), fromMm(10)}, fromMm(0.3)};
    arc.bow = arcBow(arc.a, arc.b, {fromMm(15), fromMm(15)});
    REQUIRE(arc.bow != 0);
    board.tracks.push_back(arc);
    TrackArc circle;
    REQUIRE(trackArc(arc, circle));
    CHECK(std::abs(circle.radius - 5e6) < 2);
    CHECK(std::abs(circle.centreX - 15e6) < 2);
    CHECK(std::abs(circle.centreY - 10e6) < 2);
    CHECK(std::abs(trackLength(arc) - 3.14159265358979323846 * 5e6) < 10);
    CHECK(trackMiddle(arc) == Point{fromMm(15), fromMm(15)});
    for (const Point p : trackPoints(arc)) CHECK(std::abs(std::hypot(p.x - 15e6, p.y - 10e6) - 5e6) < 2);
    CHECK(trackDistance({15e6, 15.1e6}, arc) == Catch::Approx(1e5).margin(5));
    CHECK(trackDistance({15e6, 10e6}, arc) == Catch::Approx(5e6).margin(5));   // the centre: the chord would say 0

    // The file keeps it as one arc.
    const Board again = io::readBoard(io::writeBoard(board));
    REQUIRE(again.tracks.size() == 1);
    CHECK(again.tracks[0].bow == arc.bow);

    // The Gerber: one counter-clockwise or clockwise stroke with its centre, read back on the circle.
    const std::map<std::string, std::string> files = io::fabricationFiles(board, "arc");
    const std::string& top = files.at("arc-F_Cu.gbr");
    CHECK((has(top, "G02*") || has(top, "G03*")));
    const io::GerberImage image = io::readGerber(top);
    CHECK(image.notUnderstood == 0);
    REQUIRE(image.strokes.size() >= 8);
    double highest = 0;
    for (const auto& stroke : image.strokes) {
        CHECK(std::abs(std::hypot(stroke.a.x - 15e6, stroke.a.y - 10e6) - 5e6) < 1000);
        highest = std::max(highest, static_cast<double>(std::max(stroke.a.y, stroke.b.y)));
    }
    CHECK(highest > 14.9e6);   // up, not down

    // The rules see the arc, not its chord: a via of another net at the centre is far from it, one on the arc is not.
    board.vias.push_back({other, {fromMm(15), fromMm(10)}, fromMm(0.6), fromMm(0.3)});
    const auto shorts = [&] {
        const drc::Report report = drc::check(board);
        return std::count_if(report.violations.begin(), report.violations.end(), [](const drc::Violation& v) { return v.type == "clearance" || v.type == "short"; });
    };
    CHECK(shorts() == 0);
    board.vias.back().position = {fromMm(15), fromMm(15)};
    CHECK(shorts() > 0);

    // Mirrored to the back with its group the arc bends the other way, still through the mirrored middle.
    board.vias.clear();
    board.tracks[0].group = 7;
    Footprint part;
    part.reference = "U1";
    part.group = 7;
    part.position = {fromMm(15), fromMm(20)};
    board.footprints.push_back(part);
    board.flipGroup(7, {fromMm(15), fromMm(20)});
    CHECK(board.tracks[0].layer == board.copperLayers - 1);
    const Point middle = trackMiddle(board.tracks[0]);
    CHECK(middle.y == fromMm(15));
}

TEST_CASE("Block apertures, repeated parts and turned, mirrored and grown apertures of a Gerber file") {
    const std::string head = "%FSLAX46Y46*%\n%MOMM*%\n%ADD10C,1*%\n%ADD11R,2X1*%\n%ADD12O,3X1*%\n";
    // A block of a pad and a line, put down twice; its own polarity turned about on a clear layer.
    const io::GerberImage blocks = io::readGerber(head +
        "%ABD20*%\nD10*\nX1000000Y0D03*\nX0Y0D02*\nX0Y2000000D01*\n%AB*%\n"
        "D20*\nX10000000Y10000000D03*\n%LPC*%\nX20000000Y10000000D03*\nM02*\n");
    CHECK(blocks.notUnderstood == 0);
    REQUIRE(blocks.flashes.size() == 2);
    REQUIRE(blocks.strokes.size() == 2);
    CHECK(blocks.flashes[0].at == Point{fromMm(11), fromMm(10)});
    CHECK(blocks.flashes[1].at == Point{fromMm(21), fromMm(10)});
    CHECK_FALSE(blocks.flashes[0].clear);
    CHECK(blocks.flashes[1].clear);
    CHECK(blocks.strokes[0].b == Point{fromMm(10), fromMm(12)});
    // A block inside a block, and a block turned by a quarter and grown.
    const io::GerberImage nested = io::readGerber(head +
        "%ABD20*%\n%ABD21*%\nD11*\nX2000000Y0D03*\n%AB*%\nD21*\nX0Y0D03*\nX0Y5000000D03*\n%AB*%\n"
        "%LR90*%\n%LS2*%\nD20*\nX0Y0D03*\nM02*\n");
    CHECK(nested.notUnderstood == 0);
    REQUIRE(nested.flashes.size() == 2);
    CHECK(nested.flashes[0].at == Point{0, fromMm(4)});
    CHECK(nested.flashes[1].at == Point{fromMm(-10), fromMm(4)});
    CHECK(nested.flashes[0].width == fromMm(2));    // 2 x 1 turned and twice as large
    CHECK(nested.flashes[0].height == fromMm(4));
    // Three across and two up; SR alone ends it.
    const io::GerberImage repeated = io::readGerber(head +
        "%SRX3Y2I5.0J4.0*%\nD10*\nX1000000Y1000000D03*\nG36*\nX0Y0D02*\nX1000000Y0D01*\nX0Y1000000D01*\nX0Y0D01*\nG37*\n%SR*%\nX50000000Y0D03*\nM02*\n");
    CHECK(repeated.notUnderstood == 0);
    CHECK(repeated.flashes.size() == 7);
    CHECK(repeated.regions.size() == 6);
    CHECK(std::any_of(repeated.flashes.begin(), repeated.flashes.end(), [](const io::GerberImage::Flash& f) { return f.at == Point{fromMm(11), fromMm(5)}; }));
    // Turned askew a rectangle and an obround are outlines; mirrored, a macro changes sides.
    const io::GerberImage turned = io::readGerber(head + "%AMFLAG*21,1,2,1,3,0,0*%\n%ADD13FLAG*%\n%LR45*%\nD11*\nX0Y0D03*\nD12*\nX10000000Y0D03*\n%LR0*%\n%LMX*%\nD13*\nX20000000Y0D03*\nM02*\n");
    CHECK(turned.notUnderstood == 0);
    REQUIRE(turned.regions.size() == 3);
    const auto right = [](const io::GerberImage::Region& region) {
        Coord most = region.corners[0].x;
        for (const Point p : region.corners) most = std::max(most, p.x);
        return toMm(most);
    };
    CHECK(right(turned.regions[0]) == Catch::Approx(1.5 / std::sqrt(2.0)).margin(0.001));
    CHECK(right(turned.regions[1]) == Catch::Approx(10 + 1 / std::sqrt(2.0) + 0.5).margin(0.005));
    CHECK(right(turned.regions[2]) == Catch::Approx(18));
    // A repeat that would fill the memory is refused, a stray end of a block counted.
    CHECK(io::readGerber(head + "%SRX1000000Y1000000I1J1*%\nD10*\nX0Y0D03*\n%SR*%\nM02*\n").notUnderstood == 1);
    CHECK(io::readGerber(head + "%AB*%\nM02*\n").notUnderstood == 1);
}

namespace {

// A Gerber reader of its own, written for this test after the standard and sharing nothing with the program: it knows
// round, rectangular and oblong apertures, lines, arcs, flashes and regions, and answers one thing only - how far a
// place is from the copper.
class GerberReference {
public:
    explicit GerberReference(const std::string& text) {
        std::string word;
        bool extended = false;
        for (const char c : text) {
            if (c == '\n' || c == '\r') continue;
            if (c == '%') {
                extended = !extended;
            } else if (c == '*') {
                extended ? parameter(word) : command(word);
                word.clear();
            } else {
                word += c;
            }
        }
        REQUIRE(m_ended);
        REQUIRE_FALSE(m_inRegion);
    }
    // Millimetres to the copper; 0 on it.
    double gap(double x, double y) const {
        double best = 1e300;
        for (const Line& line : m_lines) best = std::min(best, std::max(0.0, toLine(x, y, line) - line.r));
        for (const Box& box : m_boxes) best = std::min(best, std::hypot(std::max(0.0, std::abs(x - box.x) - box.w / 2), std::max(0.0, std::abs(y - box.y) - box.h / 2)));
        for (const Region& region : m_regions) {
            int turns = 0;
            double edge = 1e300;
            for (std::size_t i = 0; i + 1 < region.size(); ++i) {
                const auto [ax, ay] = region[i];
                const auto [bx, by] = region[i + 1];
                const double side = (bx - ax) * (y - ay) - (by - ay) * (x - ax);
                if (ay <= y && by > y && side > 0) ++turns;
                if (ay > y && by <= y && side < 0) --turns;
                edge = std::min(edge, toLine(x, y, {ax, ay, bx, by, 0}));
            }
            best = std::min(best, turns != 0 ? 0 : edge);
        }
        return best;
    }
    std::size_t things() const { return m_lines.size() + m_boxes.size() + m_regions.size(); }
    std::size_t regions() const { return m_regions.size(); }
    std::size_t arcs() const { return m_arcs; }

private:
    struct Line {
        double ax, ay, bx, by, r;
    };
    struct Box {
        double x, y, w, h;
    };
    using Region = std::vector<std::pair<double, double>>;
    struct Aperture {
        char kind = 0;
        double a = 0, b = 0;
    };
    static double toLine(double x, double y, const Line& l) {
        const double dx = l.bx - l.ax, dy = l.by - l.ay, whole = dx * dx + dy * dy;
        const double t = whole > 0 ? std::min(1.0, std::max(0.0, ((x - l.ax) * dx + (y - l.ay) * dy) / whole)) : 0;
        return std::hypot(x - l.ax - t * dx, y - l.ay - t * dy);
    }
    void parameter(const std::string& p) {
        if (p.rfind("FSLA", 0) == 0) {
            REQUIRE(p == "FSLAX46Y46");
        } else if (p.rfind("MO", 0) == 0) {
            REQUIRE(p == "MOMM");
        } else if (p.rfind("LP", 0) == 0) {
            REQUIRE(p == "LPD");
        } else if (p.rfind("ADD", 0) == 0) {
            std::size_t at = 3;
            int code = 0;
            while (std::isdigit(static_cast<unsigned char>(p[at]))) code = code * 10 + (p[at++] - '0');
            Aperture made;
            made.kind = p[at];
            REQUIRE((made.kind == 'C' || made.kind == 'R' || made.kind == 'O'));
            REQUIRE(p[at + 1] == ',');
            const std::string sizes = p.substr(at + 2);
            made.a = std::stod(sizes);
            made.b = made.kind == 'C' ? made.a : std::stod(sizes.substr(sizes.find('X') + 1));
            m_apertures[code] = made;
        } else {
            REQUIRE(p[0] == 'T');   // attributes
        }
    }
    void command(std::string c) {
        if (c.rfind("G04", 0) == 0) return;
        if (c == "M02") {
            m_ended = true;
            return;
        }
        while (!c.empty() && c[0] == 'G') {
            const std::string code = c.substr(0, 3);
            c = c.substr(3);
            if (code == "G01") m_mode = 1;
            else if (code == "G02") m_mode = 2;
            else if (code == "G03") m_mode = 3;
            else if (code == "G36") m_inRegion = true;
            else if (code == "G37") m_inRegion = false;
            else REQUIRE(code == "G75");
        }
        if (c.empty()) return;
        double x = m_x, y = m_y, i = 0, j = 0;
        int d = 0;
        for (std::size_t at = 0; at < c.size();) {
            const char letter = c[at++];
            std::size_t used = 0;
            const long long value = std::stoll(c.substr(at), &used);
            at += used;
            if (letter == 'X') x = value / 1e6;
            else if (letter == 'Y') y = value / 1e6;
            else if (letter == 'I') i = value / 1e6;
            else if (letter == 'J') j = value / 1e6;
            else if (letter == 'D') d = static_cast<int>(value);
            else FAIL("letter " << letter);
        }
        if (d >= 10) {
            REQUIRE(m_apertures.count(d));
            m_tool = m_apertures[d];
            return;
        }
        if (d == 2) {
            if (m_inRegion) m_regions.push_back({{x, y}});
        } else if (d == 1) {
            std::vector<std::pair<double, double>> way{{m_x, m_y}};
            if (m_mode != 1) {
                ++m_arcs;
                const double cx = m_x + i, cy = m_y + j, r = std::hypot(i, j), pi = std::acos(-1.0);
                const double from = std::atan2(m_y - cy, m_x - cx);
                double sweep = std::atan2(y - cy, x - cx) - from;
                if (m_mode == 3 && sweep <= 1e-12) sweep += 2 * pi;
                if (m_mode == 2 && sweep >= -1e-12) sweep -= 2 * pi;
                for (int k = 1; k < 200; ++k) way.emplace_back(cx + r * std::cos(from + sweep * k / 200), cy + r * std::sin(from + sweep * k / 200));
            }
            way.emplace_back(x, y);
            if (m_inRegion) {
                REQUIRE_FALSE(m_regions.empty());
                m_regions.back().insert(m_regions.back().end(), way.begin() + 1, way.end());
            } else {
                REQUIRE(m_tool.kind == 'C');
                for (std::size_t k = 0; k + 1 < way.size(); ++k) m_lines.push_back({way[k].first, way[k].second, way[k + 1].first, way[k + 1].second, m_tool.a / 2});
            }
        } else {
            REQUIRE(d == 3);
            if (m_tool.kind == 'C') m_lines.push_back({x, y, x, y, m_tool.a / 2});
            if (m_tool.kind == 'R') m_boxes.push_back({x, y, m_tool.a, m_tool.b});
            if (m_tool.kind == 'O') {
                const double r = std::min(m_tool.a, m_tool.b) / 2, dx = m_tool.a / 2 - r, dy = m_tool.b / 2 - r;
                m_lines.push_back({x - dx, y - dy, x + dx, y + dy, r});
            }
        }
        m_x = x, m_y = y;
    }

    std::map<int, Aperture> m_apertures;
    Aperture m_tool;
    std::vector<Line> m_lines;
    std::vector<Box> m_boxes;
    std::vector<Region> m_regions;
    double m_x = 0, m_y = 0;
    int m_mode = 1;
    std::size_t m_arcs = 0;
    bool m_inRegion = false, m_ended = false;
};

}  // namespace

TEST_CASE("The copper in the Gerber files is the copper of the board, read by another reader") {
    std::mt19937 random(20261223);
    const auto between = [&](double low, double high) { return low + (high - low) * static_cast<double>(random() % 10000) / 10000; };
    std::size_t arcs = 0, regions = 0, onCopper = 0;
    for (int round = 0; round < 12; ++round) {
        Board board;
        board.name = "ref";
        board.setRectangularOutline(fromMm(30), fromMm(20));
        board.copperLayers = round % 3 == 0 ? 4 : 2;
        const auto place = [&] { return Point{fromMm(between(1, 29)), fromMm(between(1, 19))}; };
        for (int n = 0; n < 4; ++n) board.addNet("N" + std::to_string(n));
        for (int k = 0; k < 25; ++k) {
            Footprint part;
            part.reference = "U" + std::to_string(k);
            part.position = place();
            part.rotation = std::array{0.0, 90.0, 180.0, 30.0, 45.0, 213.7}[random() % 6];
            part.side = random() % 2 ? Side::Front : Side::Back;
            Pad pad;
            pad.name = "1";
            pad.shape = std::array{PadShape::Circle, PadShape::Rect, PadShape::Oval, PadShape::RoundRect, PadShape::Polygon}[random() % 5];
            pad.offset = {fromMm(between(-1, 1)), fromMm(between(-1, 1))};
            pad.width = fromMm(between(0.3, 2.5));
            pad.height = pad.shape == PadShape::Circle ? pad.width : fromMm(between(0.3, 2.5));
            pad.rotation = std::array{0.0, 90.0, 60.0}[random() % 3];
            pad.cornerRatio = between(0, 0.5);
            pad.net = 1 + static_cast<int>(random() % 4);
            if (pad.shape == PadShape::Polygon) {
                const Coord w = pad.width / 2, h = pad.height / 2;
                pad.outline = {{-w, -h}, {w, -h}, {w / 3, 0}, {w, h}, {-w, h}};
            }
            if (random() % 3 == 0) pad.type = PadType::ThroughHole, pad.drill = std::min(pad.width, pad.height) / 2;
            part.pads.push_back(pad);
            board.footprints.push_back(part);
        }
        for (int k = 0; k < 20; ++k) {
            Track track{1 + static_cast<int>(random() % 4), static_cast<int>(random() % static_cast<unsigned>(board.copperLayers)), place(), place(), fromMm(between(0.1, 1))};
            if (k % 3 == 0) track.bow = toCoord(trackLength(track) * between(-0.7, 0.7));
            board.tracks.push_back(track);
        }
        for (int k = 0; k < 8; ++k) {
            Via via;
            via.net = 1 + static_cast<int>(random() % 4);
            via.position = place();
            via.diameter = fromMm(between(0.4, 1));
            via.drill = via.diameter / 2;
            if (board.copperLayers == 4 && k % 2) via.from = 1, via.to = 2;
            board.vias.push_back(via);
        }
        Zone zone;
        zone.net = 1;
        zone.layer = round % 2;
        zone.outline = {{fromMm(2), fromMm(2)}, {fromMm(28), fromMm(3)}, {fromMm(20), fromMm(10)}, {fromMm(27), fromMm(18)}, {fromMm(3), fromMm(17)}};
        zone.hatched = round % 4 == 1;
        zone.padConnection = round % 3 == 1 ? Zone::PadConnection::Thermal : Zone::PadConnection::Solid;
        board.zones.push_back(zone);
        fillZones(board);

        const std::map<std::string, std::string> files = io::fabricationFiles(board, "ref");
        const std::vector<CopperItem> copper = collectCopper(board);
        for (int layer = 0; layer < board.copperLayers; ++layer) {
            std::string name = board.layerName(layer);
            std::replace(name.begin(), name.end(), '.', '_');
            INFO("round " << round << " " << name);
            REQUIRE(files.count("ref-" + name + ".gbr"));
            const GerberReference reference(files.at("ref-" + name + ".gbr"));
            arcs += reference.arcs(), regions += reference.regions();
            for (int k = 0; k < 1500; ++k) {
                const Point at{fromMm(between(0, 30)), fromMm(between(0, 20))};
                double ours = 1e300;
                for (const CopperItem& item : copper) {
                    if (item.onLayer(layer)) ours = std::min(ours, distance(toVec(at), item.shape) / 1e6);
                }
                const double theirs = reference.gap(toMm(at.x), toMm(at.y));
                CAPTURE(toMm(at.x), toMm(at.y), ours, theirs);
                // Arcs are made of short straight pieces in either. The program takes a round corner of a turned pad for
                // up to a hundredth of its radius larger than it is, never smaller: the check errs to the safe side.
                REQUIRE(theirs - ours < 0.013);
                REQUIRE(ours - theirs < 0.004);
                onCopper += ours == 0;
            }
        }
    }
    CHECK(regions > 20);
    CHECK(onCopper > 5000);
    CHECK(arcs > 10);
}

TEST_CASE("Blocks, splines, ellipses and gaps of a CAD drawing") {
    using ctrlboard::core::toMm;
    const std::string head = "0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n4\n0\nENDSEC\n0\nSECTION\n2\nTABLES\n0\nLAYER\n2\nHELP\n70\n1\n62\n7\n0\nENDSEC\n"
                             "0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nHOLE\n10\n1\n20\n1\n0\nCIRCLE\n8\n0\n10\n1\n20\n1\n40\n2\n0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n";
    const std::string tail = "0\nENDSEC\n0\nEOF\n";
    const auto line = [](double x0, double y0, double x1, double y1) {
        std::ostringstream text;
        text << "0\nLINE\n8\nEDGE\n10\n" << x0 << "\n20\n" << y0 << "\n11\n" << x1 << "\n21\n" << y1 << "\n";
        return text.str();
    };
    // A board whose corner is 0.2 mm open, one side drawn twice, and a block put there three times in a row, twice as large.
    const std::string board = line(0, 0, 60, 0) + line(60, 0, 60, 40) + line(60, 40, 60, 0) + line(60, 40, 0, 40) + line(0, 39.9, 0, 0.2);
    const std::string holes = "0\nINSERT\n8\nHOLES\n2\nHOLE\n10\n10\n20\n20\n41\n2\n42\n2\n70\n3\n44\n20\n";
    const io::CadDrawing drawing = io::readCad(head + board + holes + tail);
    REQUIRE(drawing.hidden == std::set<std::string>{"HELP"});
    REQUIRE(drawing.unit == 1);
    io::CadOptions options;
    REQUIRE(io::outlineOf(drawing, options).loops.size() == 3);   // the holes alone
    options.join = fromMm(0.25);
    const io::CadOutline closed = io::outlineOf(drawing, options);
    REQUIRE(closed.loops.size() == 4);
    REQUIRE(closed.open.empty());
    REQUIRE(closed.layers == std::vector<std::string>{"EDGE", "HOLES"});   // layer 0 of a block is the layer it is put on
    Board made;
    REQUIRE(io::applyOutline(made, closed) == 3);
    REQUIRE(made.outline.size() <= 7);
    const auto size = core::outlineSize(made.cutouts[0]);
    REQUIRE(toMm(size.width()) == Catch::Approx(8).margin(0.02));
    std::set<int> places;
    for (const auto& cutout : made.cutouts) places.insert(static_cast<int>(std::lround(toMm(core::outlineSize(cutout).low.x + core::outlineSize(cutout).high.x) / 2)));
    REQUIRE(places == std::set<int>{10, 30, 50});
    // Half an ellipse and the line that closes it; a circle drawn as a rational spline.
    const std::string half = "0\nELLIPSE\n8\nA\n10\n0\n20\n0\n11\n20\n21\n0\n40\n0.5\n41\n0\n42\n3.14159265358979\n" + line(-20, 0, 20, 0);
    const auto dome = io::outlineOf(io::readCad(head + half + tail));
    REQUIRE(dome.loops.size() == 1);
    REQUIRE(toMm(core::outlineSize(dome.loops[0]).height()) == Catch::Approx(10).margin(0.02));
    std::string round = "0\nSPLINE\n8\nA\n70\n8\n71\n2\n72\n12\n73\n9\n";
    for (const char* knot : {"0", "0", "0", "1", "1", "2", "2", "3", "3", "4", "4", "4"}) round += std::string("40\n") + knot + "\n";
    const int xs[] = {10, 10, 0, -10, -10, -10, 0, 10, 10}, ys[] = {0, 10, 10, 10, 0, -10, -10, -10, 0};
    for (int i = 0; i < 9; ++i) round += "10\n" + std::to_string(xs[i]) + "\n20\n" + std::to_string(ys[i]) + "\n41\n" + (i % 2 ? "0.70710678118655" : "1") + "\n";
    const auto circle = io::outlineOf(io::readCad(head + round + tail));
    REQUIRE(circle.loops.size() == 1);
    for (const Point& p : circle.loops[0]) REQUIRE(std::hypot(toMm(p.x), toMm(p.y)) == Catch::Approx(10).margin(0.001));
}

TEST_CASE("DWG drawings of AutoCAD 2000 to 2018") {
    // Drawings of the tests of LibreDWG, see data/dwg/README.md; what is in them is known from their DXF twins.
    struct Known {
        const char* file;
        double unit;
        std::size_t pieces, loops, open;
        double left, bottom, right, top;   // in the unit of the drawing
    };
    for (const Known& known : std::vector<Known>{{"2000-constraints.dwg", 25.4, 2, 1, 1, 3.760, 13.916, 13.467, 20.759},
             {"2004-constraints.dwg", 25.4, 2, 1, 1, 3.760, 13.916, 13.467, 20.759},
             {"2007-donut.dwg", 25.4, 1, 1, 0, 23.346, 0.612, 28.346, 5.612},
             {"2010-polyline.dwg", 25.4, 1, 0, 1, 9.005, 2.212, 20.783, 14.727},
             {"2013-constraints.dwg", 25.4, 2, 1, 1, 3.760, 13.916, 13.467, 20.759},
             {"2018-constraints.dwg", 25.4, 2, 1, 1, 3.760, 13.916, 13.467, 20.759}}) {
        INFO(known.file);
        const std::string bytes = io::readTextFile(std::string(CTRLBOARD_TEST_DATA) + "/dwg/" + known.file);
        const io::CadDrawing drawing = io::readCad(bytes);
        REQUIRE(drawing.unit == Catch::Approx(known.unit));
        REQUIRE(drawing.pieces.size() == known.pieces);
        double left = 1e9, bottom = 1e9, right = -1e9, top = -1e9;
        for (const io::CadPiece& piece : drawing.pieces) {
            for (const io::CadPoint& p : piece.way(0.0001)) left = std::min(left, p.x), right = std::max(right, p.x), bottom = std::min(bottom, p.y), top = std::max(top, p.y);
        }
        CHECK(left == Catch::Approx(known.left).margin(0.002));
        CHECK(bottom == Catch::Approx(known.bottom).margin(0.002));
        CHECK(right == Catch::Approx(known.right).margin(0.002));
        CHECK(top == Catch::Approx(known.top).margin(0.002));
        const io::CadOutline shapes = io::outlineOf(drawing);
        CHECK(shapes.loops.size() == known.loops);
        CHECK(shapes.open.size() == known.open);
        // Cut short or damaged it is refused or read in part; it never goes on beyond its end.
        for (std::size_t part : {std::size_t{6}, std::size_t{0x90}, bytes.size() / 3, bytes.size() - 40}) {
            try {
                (void)io::readCad(bytes.substr(0, part));
            } catch (const std::runtime_error&) {
            }
        }
        std::string damaged = bytes;
        for (std::size_t i = 0x80; i < damaged.size(); i += 997) damaged[i] = static_cast<char>(damaged[i] ^ 0x55);
        try {
            (void)io::readCad(damaged);
        } catch (const std::runtime_error&) {
        }
    }
    REQUIRE_THROWS_WITH(io::readCad("AC1009" + std::string(400, '\0')), Catch::Matchers::ContainsSubstring("older"));
}
