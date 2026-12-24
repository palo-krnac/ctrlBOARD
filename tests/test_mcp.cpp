#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
#include <cmath>

#include "ctrlboard/core/Length.h"
#include "ctrlboard/io/BoardFile.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "ctrlboard/io/Simulation.h"
#include "ctrlboard/mcp/Server.h"
#include "ctrlboard/mcp/Session.h"
#include "ctrlboard/step/Step.h"
#include "helpers.h"

using json = nlohmann::json;
using ctrlboard::mcp::Server;

namespace {

json rpc(Server& server, const std::string& method, json params = json::object(), int id = 1) {
    const json request = {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}};
    return json::parse(server.handleMessage(request.dump()));
}

// Calls a tool and returns its structured result; fails the test on any error.
json call(Server& server, const std::string& tool, json args = json::object()) {
    const json response = rpc(server, "tools/call", {{"name", tool}, {"arguments", args}});
    INFO(response.dump()); REQUIRE(response.contains("result"));
    INFO(response["result"]["content"][0]["text"].get<std::string>());
    REQUIRE_FALSE(response["result"]["isError"].get<bool>());
    return response["result"]["structuredContent"];
}

std::string callExpectingToolError(Server& server, const std::string& tool, json args = json::object()) {
    const json response = rpc(server, "tools/call", {{"name", tool}, {"arguments", args}});
    INFO(response.dump()); REQUIRE(response.contains("result"));
    REQUIRE(response["result"]["isError"].get<bool>());
    return response["result"]["content"][0]["text"].get<std::string>();
}

// Arguments that are not what tools/list says: refused before the tool runs.
std::string callExpectingParamError(Server& server, const std::string& tool, json args = json::object()) {
    const json response = rpc(server, "tools/call", {{"name", tool}, {"arguments", args}});
    INFO(response.dump());
    REQUIRE(response.contains("error"));
    REQUIRE(response["error"]["code"] == -32602);
    return response["error"]["message"].get<std::string>();
}

// A folder for the files of one test, removed afterwards.
struct TempFolder {
    std::filesystem::path path;
    TempFolder() {
        // A folder of its own: ctest runs the cases side by side, each in its own process.
        static int made = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("ctrlboard_test_mcp_" + std::to_string(stamp) + "_" + std::to_string(++made));
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~TempFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    std::string file(const std::string& name) const { return (path / name).string(); }
};

const char* kResistor = R"((footprint "R_Demo"
  (pad "1" smd roundrect (at -0.8 0) (size 0.8 0.9) (layers "F.Cu" "F.Paste" "F.Mask"))
  (pad "2" smd roundrect (at 0.8 0) (size 0.8 0.9) (layers "F.Cu" "F.Paste" "F.Mask")))
)";

// A session with a board, a library of one footprint and four placed resistors.
void setUp(Server& server, const TempFolder& folder) {
    std::ofstream(folder.file("R_Demo.kicad_mod")) << kResistor;
    call(server, "board_new", {{"name", "demo"}, {"width", 30}, {"height", 20}});
    call(server, "library_import_kicad", {{"path", folder.path.string()}});
    call(server, "footprint_place", {{"reference", "R1"}, {"footprint", "R_Demo"}, {"x", 5}, {"y", 5}, {"value", "10k"}});
    call(server, "footprint_place", {{"reference", "R2"}, {"footprint", "R_Demo"}, {"x", 25}, {"y", 5}, {"value", "10k"}});
    call(server, "footprint_place", {{"reference", "R3"}, {"footprint", "R_Demo"}, {"x", 5}, {"y", 15}, {"rotation", 90},
                                     {"value", "1k"}, {"fields", {{"mpn", "RC0603FR-071KL"}}}});
    call(server, "footprint_place", {{"reference", "R4"}, {"footprint", "R_Demo"}, {"x", 25}, {"y", 15}, {"side", "back"}});
    call(server, "net_connect", {{"net", "GND"}, {"pads", {"R1.1", "R2.1", "R3.1", "R4.1"}}});
    call(server, "net_connect", {{"net", "SIG"}, {"pads", {"R1.2", "R4.2"}}});
    call(server, "net_connect", {{"net", "PWR"}, {"pads", {"R2.2", "R3.2"}}, {"track_width", 0.5}});
}

}  // namespace

TEST_CASE("The server answers the MCP handshake and lists its tools") {
    Server server;
    const json init = rpc(server, "initialize", {{"protocolVersion", "2025-03-26"}});
    REQUIRE(init["result"]["protocolVersion"] == "2025-03-26");
    REQUIRE(init["result"]["serverInfo"]["name"] == "ctrlboard");

    REQUIRE(server.handleMessage(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").empty());
    REQUIRE(rpc(server, "ping")["result"].is_object());

    const json tools = rpc(server, "tools/list")["result"]["tools"];
    bool hasAutoroute = false;
    for (const json& tool : tools) {
        REQUIRE(tool["inputSchema"]["type"] == "object");
        REQUIRE_FALSE(tool["description"].get<std::string>().empty());
        hasAutoroute = hasAutoroute || tool["name"] == "autoroute";
    }
    REQUIRE(hasAutoroute);
}

TEST_CASE("Malformed requests get JSON-RPC errors") {
    Server server;
    REQUIRE(json::parse(server.handleMessage("{nonsense"))["error"]["code"] == -32700);
    REQUIRE(json::parse(server.handleMessage(R"({"id":1,"method":"ping"})"))["error"]["code"] == -32600);
    REQUIRE(rpc(server, "no/such/method")["error"]["code"] == -32601);
    REQUIRE(rpc(server, "tools/call", {{"name", "no_such_tool"}})["error"]["code"] == -32602);
    REQUIRE(rpc(server, "tools/call", {{"name", "board_new"}, {"arguments", {{"width", 10}}}})["error"]["code"] == -32602);
    REQUIRE(rpc(server, "tools/call", {{"name", "board_new"}, {"arguments", {{"width", "wide"}, {"height", 5}}}})["error"]["code"] == -32602);
}

TEST_CASE("An agent builds a board, routes it and gets a clean check") {
    Server server;
    TempFolder folder;
    setUp(server, folder);

    json info = call(server, "board_info");
    REQUIRE(info["footprints"] == 4);
    REQUIRE(info["open_connections"] == 5);
    REQUIRE(call(server, "airwires")["airwires"].size() == 5);

    const json routed = call(server, "autoroute");
    REQUIRE(routed["failed"] == 0);
    REQUIRE(routed["routed"] == 3);

    info = call(server, "board_info");
    REQUIRE(info["open_connections"] == 0);
    // Straightening what the router laid changes nothing that is joined.
    REQUIRE(call(server, "tracks_straighten")["tracks_fewer"].get<int>() >= 0);
    REQUIRE(call(server, "board_info")["open_connections"] == 0);
    // R4 is on the back, so at least one via was needed.
    REQUIRE(info["vias"].get<int>() >= 1);

    const json check = call(server, "drc_check");
    INFO(check.dump(1));
    REQUIRE(check["clean"] == true);

    const json picture = call(server, "render_svg");
    REQUIRE(picture["svg"].get<std::string>().rfind("<svg", 0) == 0);

    // Save, start over, open: the routed board is back.
    call(server, "board_save", {{"path", folder.file("demo.ctrlboard")}});
    call(server, "board_new", {{"width", 10}, {"height", 10}});
    REQUIRE(call(server, "board_open", {{"path", folder.file("demo.ctrlboard")}})["open_connections"] == 0);
    REQUIRE(call(server, "drc_check")["clean"] == true);
}

TEST_CASE("Edits can be undone and a failed edit changes nothing") {
    Server server;
    TempFolder folder;
    setUp(server, folder);

    call(server, "autoroute");
    REQUIRE(call(server, "board_info")["tracks"].get<int>() > 0);
    REQUIRE(call(server, "undo")["tracks"] == 0);
    REQUIRE(call(server, "redo")["tracks"].get<int>() > 0);

    REQUIRE(call(server, "unroute", {{"nets", {"SIG"}}})["removed"].get<int>() > 0);
    REQUIRE(call(server, "board_info")["open_connections"] == 1);
    call(server, "unroute");
    REQUIRE(call(server, "board_info")["tracks"] == 0);

    // One wrong pad in the list: no pad is moved to the net.
    const std::string error = callExpectingToolError(server, "net_connect", {{"net", "NEW"}, {"pads", {"R1.1", "R9.1"}}});
    REQUIRE(error.find("R9") != std::string::npos);
    const json netsList1 = call(server, "board_info")["nets"];
    for (const json& net : netsList1) {
        REQUIRE(net["name"] != "NEW");
    }

    callExpectingToolError(server, "footprint_place", {{"reference", "R1"}, {"footprint", "R_Demo"}, {"x", 1}, {"y", 1}});
    callExpectingToolError(server, "footprint_place", {{"reference", "R9"}, {"footprint", "nothing"}, {"x", 1}, {"y", 1}});
    callExpectingToolError(server, "track_add", {{"net", "GND"}, {"layer", "In1.Cu"}, {"points", {{1, 1}, {2, 2}}}});
    callExpectingToolError(server, "board_open", {{"path", folder.file("missing.ctrlboard")}});
}

TEST_CASE("Moving a part, hand-drawn copper and the outputs for manufacturing") {
    Server server;
    TempFolder folder;
    setUp(server, folder);

    const json moved = call(server, "footprint_update", {{"reference", "R1"}, {"x", 8}, {"do_not_place", true}});
    REQUIRE(moved["at"] == json::array({8.0, 5.0}));
    REQUIRE(moved["pads"][0]["at"] == json::array({7.2, 5.0}));

    call(server, "track_add", {{"net", "GND"}, {"layer", "F.Cu"}, {"points", {{7.2, 5}, {7.2, 8}, {10, 8}}}});
    call(server, "via_add", {{"net", "GND"}, {"x", 10}, {"y", 8}});
    REQUIRE(call(server, "board_info")["tracks"] == 2);

    // A track of another net across that one is a short circuit.
    call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{6, 7}, {9, 7}}}});
    const json check = call(server, "drc_check");
    REQUIRE(check["clean"] == false);
    bool sawShort = false;
    for (const json& violation : check["violations"]) {
        sawShort = sawShort || violation["type"] == "short";
    }
    REQUIRE(sawShort);

    const std::string bom = call(server, "export_bom")["csv"].get<std::string>();
    REQUIRE(bom.find("R3,1k,R_Demo,,RC0603FR-071KL") != std::string::npos);
    REQUIRE(bom.find("R1,10k,R_Demo,,,,,,,DNP") != std::string::npos);

    // An assembly variant: R3 is left out and has another value there; the board itself stays as it is.
    const json variant = call(server, "variant_set", {{"name", "basic"}, {"not_placed", {"R3"}}, {"values", {{"R3", "2k2"}}}});
    REQUIRE(variant["variants"] == 1);
    // The limits of AISLER for a board with HASL finish.
    {
        const json limits = call(server, "rules_set", {{"profile", "aisler-hasl"}});
        REQUIRE(call(server, "board_info")["rules"]["min_track_width"] == 0.2);
        REQUIRE(call(server, "board_info")["rules"]["clearance"].get<double>() >= 0.15);
        call(server, "undo");
    }
    // Footprints as a group, kept in the file; a dimension is a group of its drawings.
    // The track between R1 (5, 5) and R2 (25, 5) joins the group and is moved with it.
    call(server, "track_add", {{"net", "GND"}, {"layer", "F.Cu"}, {"points", {{8, 5}, {22, 5}}}});
    const json grouped = call(server, "footprint_group", {{"references", {"R1", "R2"}}});
    REQUIRE(grouped["group"].get<int>() > 0);
    const int copper = grouped["tracks_and_vias"].get<int>();
    REQUIRE(copper >= 1);
    REQUIRE(call(server, "group_move", {{"reference", "R2"}, {"dx", 1}, {"dy", 2}})["moved"] == 2 + copper);
    REQUIRE(call(server, "group_rotate", {{"reference", "R1"}})["turned"] == 2 + copper);
    call(server, "undo");
    REQUIRE(call(server, "group_flip", {{"reference", "R1"}})["flipped"] == 2 + copper);
    call(server, "undo");
    // A route laid later is put into the group by hand and moved with it, then taken out again.
    call(server, "track_add", {{"net", "GND"}, {"layer", "F.Cu"}, {"points", {{12, 15}, {16, 15}, {16, 18}}}});
    const json joined = call(server, "group_add_route", {{"reference", "R1"}, {"net", "GND"}, {"x", 14}, {"y", 15.05}});
    REQUIRE(joined["tracks"] == 2);
    REQUIRE(joined["changed"] == 2);
    REQUIRE(call(server, "group_move", {{"reference", "R2"}, {"dx", 1}})["moved"] == 2 + copper + 2);
    REQUIRE(call(server, "group_add_route", {{"net", "GND"}, {"x", 17}, {"y", 16}, {"single", true}, {"remove", true}})["changed"] == 1);
    callExpectingToolError(server, "group_add_route", {{"reference", "R3"}, {"net", "GND"}, {"x", 14}, {"y", 15}});
    callExpectingToolError(server, "group_add_route", {{"reference", "R1"}, {"net", "GND"}, {"x", 50}, {"y", 50}});
    for (int i = 0; i < 4; ++i) call(server, "undo");
    callExpectingToolError(server, "group_flip", {{"reference", "R3"}});
    callExpectingToolError(server, "group_rotate", {{"reference", "R3"}});
    callExpectingToolError(server, "group_move", {{"reference", "R3"}, {"dx", 1}});
    callExpectingToolError(server, "group_move", {{"reference", "nothing"}, {"dx", 1}});
    call(server, "undo");
    call(server, "undo");
    call(server, "undo");
    REQUIRE(call(server, "footprint_group", {{"references", {"R1", "R2"}}, {"with_copper", false}})["tracks_and_vias"] == 0);
    call(server, "undo");
    REQUIRE(call(server, "footprint_group", {{"references", {"R1", "R2"}}})["group"].get<int>() > 0);
    callExpectingToolError(server, "footprint_group", {{"references", {"R1"}}});
    REQUIRE(call(server, "footprint_group", {{"references", {"R1"}}, {"ungroup", true}})["group"] == 0);
    // A group in a group: with "inside" the inner one is moved alone.
    {
        const int pair = call(server, "footprint_group", {{"references", {"R1", "R2"}}, {"with_copper", false}})["group"].get<int>();
        const int all = call(server, "footprint_group", {{"references", {"R1", "R3"}}, {"with_copper", false}})["group"].get<int>();
        REQUIRE(all != pair);
        REQUIRE(call(server, "group_move", {{"reference", "R1"}, {"dx", 1}})["group"] == all);
        const json inner = call(server, "group_move", {{"reference", "R1"}, {"dx", 1}, {"inside", all}});
        REQUIRE(inner["group"] == pair);
        REQUIRE(inner["moved"] == 2);
        // R3 lies in the outer one directly: inside it, it is no group of its own.
        callExpectingToolError(server, "group_move", {{"reference", "R3"}, {"dx", 1}, {"inside", all}});
        for (int i = 0; i < 4; ++i) call(server, "undo");
    }
    // A footprint from the dimensions of a package goes into the library with its drawings.
    const json package = call(server, "footprint_package", {{"name", "SOIC-8_made"}, {"pattern", "two_rows"}, {"pins", 8}, {"pitch", 1.27}, {"span", 5.4},
                                                            {"pad_length", 1.55}, {"pad_width", 0.6}, {"body_width", 3.9}, {"body_height", 4.9}});
    REQUIRE(package["pads"] == 8);
    REQUIRE(package["graphics"].get<int>() > 10);
    callExpectingToolError(server, "footprint_package", {{"name", "odd"}, {"pattern", "four_sides"}, {"pins", 6}, {"pitch", 0.5}, {"span", 3},
                                                         {"pad_length", 0.8}, {"pad_width", 0.25}, {"body_width", 3}, {"body_height", 3}});
    // The same package by IPC-7351B from the drawing (JEDEC MS-012AA): the pads are worked out.
    const json soic = call(server, "footprint_ipc", {{"family", "soic"}, {"pins", 8}, {"pitch", 1.27}, {"span", {5.8, 6.2}}, {"lead_length", {0.4, 1.27}},
                                                    {"lead_width", {0.31, 0.51}}, {"body_x", 3.9}, {"body_y", 4.9}, {"height", 1.75}});
    REQUIRE(soic["name"] == "SOIC127P600X175-8N");
    REQUIRE(soic["pads"] == 8);
    REQUIRE(soic["lands"][0]["z"].get<double>() == Catch::Approx(6.9));
    REQUIRE(soic["lands"][0]["g"].get<double>() == Catch::Approx(3.0));
    REQUIRE(soic["lands"][0]["x"].get<double>() == Catch::Approx(0.6));
    const json chip = call(server, "footprint_ipc", {{"family", "capacitor"}, {"density", "most"}, {"span", {1.85, 2.15}}, {"lead_width", {1.1, 1.4}},
                                                    {"lead_length", {0.15, 0.65}}, {"name", "C_0805_most"}});
    REQUIRE(chip["name"] == "C_0805_most");
    REQUIRE(chip["ipc_name"] == "CAPC2012M");
    REQUIRE(chip["lands"][0]["z"].get<double>() > 2.85);
    const json oblong = call(server, "footprint_ipc", {{"family", "qfn"}, {"pins", 20}, {"pins_across", 4}, {"pitch", 0.5}, {"span", {2.9, 3.1}}, {"span_y", {3.9, 4.1}},
                                                      {"lead_length", {0.3, 0.5}}, {"lead_width", {0.18, 0.3}}, {"thermal_x", 1.6}, {"thermal_y", 2.6}});
    REQUIRE(oblong["pads"] == 21);
    REQUIRE(oblong["lands"].size() == 2);
    const json sot = call(server, "footprint_ipc", {{"family", "sot"}, {"pins", 4}, {"second_row", 1}, {"skip", {2}}, {"pitch", 0.95}, {"span", {2.6, 3.0}},
                                                   {"lead_length", {0.3, 0.6}}, {"lead_width", {0.3, 0.5}}, {"body_x", 1.6}, {"body_y", 2.9}});
    REQUIRE(sot["pads"] == 3);
    REQUIRE(sot["name"] == "SOT95P280-3N");
    const json grid = call(server, "footprint_ipc", {{"family", "bga"}, {"pins", 64}, {"pitch", 0.8}, {"ball", 0.45}, {"body_x", 7}, {"body_y", 7}});
    REQUIRE(grid["pads"] == 64);
    REQUIRE(grid["lands"][0]["x"].get<double>() == Catch::Approx(0.4));
    callExpectingToolError(server, "footprint_ipc", {{"family", "bga"}, {"pins", 64}, {"pitch", 0.8}, {"body_x", 7}, {"body_y", 7}});
    callExpectingToolError(server, "footprint_ipc", {{"family", "soic"}, {"pins", 8}, {"pitch", 1.27}, {"span", {5.8, 6.2}}, {"lead_width", {0.31, 0.51}}, {"body_x", 3.9}, {"body_y", 4.9}});
    callExpectingToolError(server, "footprint_ipc", {{"family", "soic"}, {"pins", 8}, {"pitch", 1.27}, {"span", {6.2, 5.8}}, {"lead_length", {0.4, 1.27}}, {"lead_width", {0.31, 0.51}}});
    // Unlike sides in the plain pattern too: 4 pads on the bottom and the top, 6 on the left and the right.
    REQUIRE(call(server, "footprint_package", {{"name", "QFN-20_3x4"}, {"pattern", "four_sides"}, {"pins", 20}, {"pins_across", 4}, {"pitch", 0.5}, {"span", 3}, {"span_y", 4},
                                               {"pad_length", 0.8}, {"pad_width", 0.25}, {"body_width", 3}, {"body_height", 4}})["pads"] == 20);
    callExpectingToolError(server, "footprint_package", {{"name", "odd"}, {"pattern", "four_sides"}, {"pins", 20}, {"pins_across", 10}, {"pitch", 0.5}, {"span", 3},
                                                         {"pad_length", 0.8}, {"pad_width", 0.25}, {"body_width", 3}, {"body_height", 4}});
    callExpectingToolError(server, "variant_set", {{"name", "wrong"}, {"not_placed", {"R99"}}});
    // Another part number in the variant, and the variant shown in the windows.
    const json numbered = call(server, "variant_set", {{"name", "basic"}, {"fields", {{"R2", {{"mpn", "RC0603-BASIC"}}}}}, {"show", true}});
    REQUIRE(numbered["shown"] == true);
    REQUIRE(numbered["not_placed"].size() == 1);  // what was not named stays
    REQUIRE(call(server, "export_bom", {{"variant", "basic"}})["csv"].get<std::string>().find("RC0603-BASIC") != std::string::npos);
    REQUIRE(call(server, "export_bom")["csv"].get<std::string>().find("RC0603-BASIC") == std::string::npos);
    REQUIRE(call(server, "variant_list")["variants"].size() == 1);
    const std::string basicBom = call(server, "export_bom", {{"variant", "basic"}})["csv"].get<std::string>();
    REQUIRE(basicBom.find("R3,2k2,R_Demo") != std::string::npos);
    REQUIRE(basicBom.find("R3,1k,R_Demo") == std::string::npos);
    REQUIRE(basicBom.find("DNP") != std::string::npos);
    REQUIRE(call(server, "export_bom")["csv"].get<std::string>() == bom);
    callExpectingToolError(server, "export_bom", {{"variant", "none"}});
    call(server, "board_save", {{"path", folder.file("variant.ctrlboard")}});
    {
        std::ifstream saved(folder.file("variant.ctrlboard"));
        std::stringstream content;
        content << saved.rdbuf();
        REQUIRE(content.str().find("\"not_placed\"") != std::string::npos);
    }
    // The files for the factory hold a bill of materials and placement files of the variant.
    int ofVariant = 0;
    const json written = call(server, "export_fabrication", {{"folder", folder.file("variant-fab")}});
    for (const json& file : written["files"]) {
        ofVariant += file.get<std::string>().find("-basic-") != std::string::npos;
    }
    REQUIRE(ofVariant == 9);  // the bill as CSV and as a workbook, placement, two .pos files, two files each for JLCPCB and PCBWay
    REQUIRE(written["files"].size() == 21 + 9);   // with the IPC-2581 file and the ODB++ job
    // Packed into one file for the factory as well, when asked.
    const json packed = call(server, "export_fabrication", {{"folder", folder.file("zip-fab")}, {"zip", true}});
    REQUIRE(packed["files"].size() == 21 + 9 + 1);

    call(server, "export_placement", {{"path", folder.file("placement.csv")}});
    std::ifstream file(folder.file("placement.csv"));
    std::stringstream placement;
    placement << file.rdbuf();
    REQUIRE(placement.str().find("R4,,R_Demo,25,15,0,back") != std::string::npos);
    REQUIRE(placement.str().find("R1,") == std::string::npos);

    // The library goes to ctrlBOARD's own format and back.
    call(server, "library_save", {{"path", folder.file("demo.ctrllib")}});
    Server other;
    const json opened = call(other, "library_open", {{"path", folder.file("demo.ctrllib")}});
    REQUIRE(std::find(opened["footprints"].begin(), opened["footprints"].end(), "R_Demo") != opened["footprints"].end());
    REQUIRE(call(other, "library_list", {{"filter", "r_demo"}})["footprints"][0]["pads"].size() == 2);
}

TEST_CASE("From a KiCad netlist to manufacturing files in one session") {
    Server server;
    TempFolder folder;
    std::ofstream(folder.file("R_Demo.kicad_mod")) << kResistor;
    std::ofstream(folder.file("demo.net")) << R"((export (version "E")
      (components
        (comp (ref "R1") (value "10k") (footprint "Lib:R_Demo"))
        (comp (ref "R2") (value "10k") (footprint "Lib:R_Demo"))
        (comp (ref "R3") (value "1k") (footprint "Lib:R_Demo")))
      (nets
        (net (code "1") (name "A") (node (ref "R1") (pin "2")) (node (ref "R2") (pin "1")))
        (net (code "2") (name "B") (node (ref "R2") (pin "2")) (node (ref "R3") (pin "1")))
        (net (code "3") (name "C") (node (ref "R3") (pin "2")) (node (ref "R1") (pin "1"))))))";

    call(server, "board_new", {{"name", "net demo"}, {"width", 20}, {"height", 15}});
    call(server, "library_import_kicad", {{"path", folder.path.string()}});
    const json imported = call(server, "netlist_import_kicad", {{"path", folder.file("demo.net")}});
    REQUIRE(imported["added"].size() == 3);
    REQUIRE(imported["nets"] == 3);
    REQUIRE(imported["missing_footprints"].empty());

    // The parts wait below the board until they are moved onto it.
    REQUIRE(call(server, "footprint_list")["footprints"][0]["at"][1].get<double>() < 0);
    call(server, "footprint_update", {{"reference", "R1"}, {"x", 5}, {"y", 10}});
    call(server, "footprint_update", {{"reference", "R2"}, {"x", 15}, {"y", 10}});
    call(server, "footprint_update", {{"reference", "R3"}, {"x", 10}, {"y", 4}, {"side", "back"}});

    REQUIRE(call(server, "autoroute")["failed"] == 0);
    REQUIRE(call(server, "drc_check")["clean"] == true);

    const json fabrication = call(server, "export_fabrication", {{"folder", folder.file("fab")}});
    REQUIRE(fabrication["drc_clean"] == true);
    REQUIRE(call(server, "export_ipc2581")["xml"].get<std::string>().find("<IPC-2581 revision=\"C\"") != std::string::npos);
    REQUIRE(fabrication["files"].size() == 21);  // with the netlist for the electrical test, the IPC-2581 file and the ODB++ job
    const json odb = call(server, "export_odb", {{"path", folder.file("job.zip")}});
    REQUIRE(odb["bytes"].get<std::size_t>() > 1000);
    // The table of the placement files: JLCPCB's rows with their two moves, a row of one's own with a move.
    const json table = call(server, "placement_rotation", {{"preset", "jlcpcb"}});
    REQUIRE(table["offsets"].size() == 2);
    REQUIRE(table["offsets"]["USB_C_Receptacle_XKB_U262-16XN-4BVC11*"][0] == 1.44);
    const json mine = call(server, "placement_rotation", {{"footprint", "MY_CONN*"}, {"degrees", 90}, {"offset_y", -0.5}});
    REQUIRE(mine["offsets"]["MY_CONN*"][1] == -0.5);
    REQUIRE(call(server, "placement_rotation", {{"footprint", "MY_CONN*"}, {"remove", true}})["offsets"].size() == 2);
    for (const char* name : {"net_demo-odb.zip", "net_demo-ipc2581.xml", "net_demo-F_Cu.gbr", "net_demo-PTH.drl", "net_demo-bom.csv", "net_demo-top.pos",
                             "net_demo-bottom.pos"}) {
        INFO(name);
        REQUIRE(std::filesystem::exists(folder.path / "fab" / name));
    }

    const std::string pos = call(server, "export_placement", {{"format", "openpnp"}, {"side", "back"}})["pos"].get<std::string>();
    REQUIRE(pos.find("R3 ") != std::string::npos);
    REQUIRE(pos.find("R1 ") == std::string::npos);
    REQUIRE(rpc(server, "tools/call", {{"name", "export_placement"}, {"arguments", {{"format", "xml"}}}})["error"]["code"] == -32602);
    callExpectingToolError(server, "netlist_import_kicad", {{"path", folder.file("R_Demo.kicad_mod")}});
}

TEST_CASE("Poured copper through the MCP tools") {
    Server server;
    TempFolder folder;
    setUp(server, folder);

    const json zones = call(server, "zone_add", {{"net", "GND"}, {"layer", "B.Cu"}});
    REQUIRE(zones.size() == 1);
    REQUIRE(zones[0]["net"] == "GND");
    // R4 is on the back and its ground pad holds the pour from the start.
    REQUIRE(zones[0]["filled"] == true);

    REQUIRE(call(server, "autoroute")["failed"] == 0);
    json info = call(server, "board_info");
    REQUIRE(info["open_connections"] == 0);
    REQUIRE(info["zones"][0]["filled"] == true);
    const json check = call(server, "drc_check");
    INFO(check.dump(1));
    REQUIRE(check["clean"] == true);

    // Moving a part pours the copper again around its new place; the board
    // then has open connections but no clearance problem from the pour.
    call(server, "footprint_update", {{"reference", "R4"}, {"x", 20}, {"y", 12}});
    const json violationsList2 = call(server, "drc_check")["violations"];
    for (const json& violation : violationsList2) {
        INFO(violation.dump());
        REQUIRE(violation["message"].get<std::string>().find("zone") == std::string::npos);
    }

    // A zone on a layer the board does not have, and a missing zone.
    callExpectingToolError(server, "zone_add", {{"net", "GND"}, {"layer", "In1.Cu"}});
    callExpectingToolError(server, "zone_remove", {{"index", 3}});
    REQUIRE(call(server, "zone_remove", {{"index", 0}}).empty());
    REQUIRE(call(server, "undo")["zones"].size() == 1);
}

TEST_CASE("The build of the board is read and set through the MCP tools") {
    Server server;
    call(server, "board_new", {{"name", "four"}, {"width", 30}, {"height", 20}, {"layers", 4}});
    const json usual = call(server, "stackup_get");
    REQUIRE(usual["own"] == false);
    REQUIRE(usual["thickness"] == 1.6);
    REQUIRE(usual["layers"].size() == 7);
    REQUIRE(usual["layers"][0]["kind"] == "copper");
    REQUIRE(usual["layers"][1]["kind"] == "dielectric");
    REQUIRE(usual["layers"][1]["thickness"] == 0.2);
    REQUIRE(usual["tracks"].size() == 4);
    REQUIRE(usual["tracks"][0]["kind"] == "microstrip");
    REQUIRE(usual["tracks"][0]["height"] == 0.2);
    REQUIRE(usual["tracks"][1]["kind"] == "stripline");
    REQUIRE(usual["tracks"][1]["to_nearer_plane"] == 0.2);
    REQUIRE_FALSE(usual["tracks"][0].contains("to_nearer_plane"));
    const json layers = json::array({{{"kind", "copper"}, {"thickness", 0.035}}, {{"kind", "dielectric"}, {"thickness", 0.1}, {"epsilon", 4.1}, {"name", "1080"}},
                                     {{"kind", "copper"}, {"thickness", 0.0175}}, {{"kind", "dielectric"}, {"thickness", 1.2}, {"epsilon", 4.6}},
                                     {{"kind", "copper"}, {"thickness", 0.0175}}, {{"kind", "dielectric"}, {"thickness", 0.1}, {"epsilon", 4.1}},
                                     {{"kind", "copper"}, {"thickness", 0.035}}});
    const json set = call(server, "stackup_set", {{"layers", layers}});
    REQUIRE(set["own"] == true);
    REQUIRE(std::abs(set["thickness"].get<double>() - 1.505) < 1e-9);
    const json own = call(server, "stackup_get");
    REQUIRE(own["own"] == true);
    REQUIRE(own["layers"][1]["name"] == "1080");
    REQUIRE(own["layers"][2]["name"] == "In1.Cu");
    REQUIRE(own["tracks"][0]["height"] == 0.1);
    REQUIRE(own["tracks"][0]["epsilon"] == 4.1);
    // Refused: two layers of copper for a board of four, a dielectric without permittivity, a kind that is none.
    callExpectingToolError(server, "stackup_set", {{"layers", json::array({{{"kind", "copper"}, {"thickness", 0.035}}, {{"kind", "dielectric"}, {"thickness", 1.5}, {"epsilon", 4.5}}, {{"kind", "copper"}, {"thickness", 0.035}}})}});
    callExpectingToolError(server, "stackup_set", {{"layers", json::array({{{"kind", "glass"}, {"thickness", 1}}})}});
    callExpectingToolError(server, "stackup_set", json::object());
    REQUIRE(call(server, "stackup_get")["layers"][1]["name"] == "1080");  // what it had stays
    call(server, "undo");
    REQUIRE(call(server, "stackup_get")["own"] == false);
    call(server, "redo");
    REQUIRE(call(server, "stackup_set", {{"reset", true}})["own"] == false);
    REQUIRE(call(server, "stackup_get")["layers"][1]["thickness"] == 0.2);
}

TEST_CASE("A differential pair is laid in one stroke through the MCP tools") {
    ctrlboard::mcp::Session session;
    Server server(session);
    call(server, "board_new", {{"name", "pair"}, {"width", 40}, {"height", 20}});
    session.board.addNet("USB_DP");
    session.board.addNet("USB_DM");
    call(server, "rules_set", {{"diff_pair_gap", 0.15}, {"track_width", 0.2}, {"clearance", 0.15}});
    const json laid = call(server, "diff_pair_route", {{"pair", "USB"}, {"layer", "F.Cu"}, {"points", {{5, 5}, {15, 5}, {20, 10}, {30, 10}}}});
    REQUIRE(laid["tracks_added"] == 6);
    REQUIRE(laid["gap"] == 0.15);
    REQUIRE(laid["width"] == 0.2);
    // Two turns that undo each other: the two tracks come out the same length.
    REQUIRE(laid["skew"].get<double>() < 0.002);
    REQUIRE(session.board.tracks.size() == 6);
    const json report = call(server, "drc_check");
    for (const json& violation : report["violations"]) {
        REQUIRE(violation["type"] != "diff_pair_gap");
        REQUIRE(violation["type"] != "clearance");
    }
    // One turn only: the outer track is the longer one and the tool says by how much.
    const json turned = call(server, "diff_pair_route", {{"pair", "USB"}, {"layer", "B.Cu"}, {"points", {{5, 5}, {15, 5}, {15, 15}}}, {"gap", 0.2}, {"width", 0.2}, {"positive", "right"}});
    REQUIRE(turned["skew"].get<double>() == Catch::Approx(0.8).margin(0.002));
    REQUIRE_FALSE(turned.contains("note"));
    // A gap under the clearance of the two nets is laid as asked, and said.
    REQUIRE(call(server, "diff_pair_route", {{"pair", "USB"}, {"layer", "B.Cu"}, {"points", {{25, 5}, {35, 5}}}, {"gap", 0.1}}).contains("note"));
    call(server, "undo");
    REQUIRE(turned["positive_length"].get<double>() > turned["negative_length"].get<double>());
    callExpectingToolError(server, "diff_pair_route", {{"pair", "NOPE"}, {"layer", "F.Cu"}, {"points", {{5, 5}, {15, 5}}}});
    callExpectingToolError(server, "diff_pair_route", {{"pair", "USB"}, {"layer", "F.Cu"}, {"points", {{5, 5}, {15, 5}, {10, 5}}}});
    callExpectingParamError(server, "diff_pair_route", {{"pair", "USB"}, {"layer", "F.Cu"}, {"points", {{5, 5}, {15, 5}}}, {"positive", "up"}});
    REQUIRE(session.board.tracks.size() == 10);
    call(server, "undo");
    REQUIRE(session.board.tracks.size() == 6);
}

TEST_CASE("The width for an impedance and a class that asks for one, through the MCP tools") {
    ctrlboard::mcp::Session session;
    Server server(session);
    call(server, "board_new", {{"name", "rf"}, {"width", 40}, {"height", 20}, {"layers", 4}});
    session.board.addNet("RF_OUT");
    const json outer = call(server, "impedance_width", {{"layer", "F.Cu"}, {"ohms", 50}});
    REQUIRE(outer["kind"] == "microstrip");
    REQUIRE(outer["width"].get<double>() > 0.25);
    REQUIRE(outer["width"].get<double>() < 0.45);
    REQUIRE(outer["ohms"].get<double>() == Catch::Approx(50).margin(0.3));
    const json inner = call(server, "impedance_width", {{"layer", "In1.Cu"}, {"ohms", 50}});
    REQUIRE(inner["kind"] == "stripline");
    REQUIRE(inner["width"].get<double>() < outer["width"].get<double>());
    // The other way round.
    const json told = call(server, "impedance_width", {{"layer", "F.Cu"}, {"width", outer["width"]}});
    REQUIRE(told["ohms"] == outer["ohms"]);
    callExpectingToolError(server, "impedance_width", {{"layer", "F.Cu"}});
    callExpectingToolError(server, "impedance_width", {{"layer", "F.Cu"}, {"ohms", 50}, {"width", 0.3}});
    callExpectingToolError(server, "impedance_width", {{"layer", "F.Cu"}, {"ohms", 900}});
    // A class that asks for 50 ohm, a track far too narrow, and the finding of the rule check.
    const json classes = call(server, "net_class_set", {{"name", "RF"}, {"nets", {"RF_*"}}, {"impedance", 50}});
    call(server, "track_add", {{"net", "RF_OUT"}, {"layer", "F.Cu"}, {"points", {{5, 5}, {20, 5}}}, {"width", 0.12}});
    int found = 0;
    const json checked = call(server, "drc_check");
    for (const json& violation : checked["violations"]) found += violation["type"] == "impedance";
    REQUIRE(found == 1);
    REQUIRE(call(server, "board_info")["rules"]["classes"][0]["impedance"] == 50.0);
    // A track drawn without a width gets the one that fits the layer, and the check is content with it.
    call(server, "track_add", {{"net", "RF_OUT"}, {"layer", "F.Cu"}, {"points", {{5, 10}, {20, 10}}}});
    REQUIRE(ctrlboard::core::toMm(session.board.tracks.back().width) == outer["width"].get<double>());
    call(server, "track_add", {{"net", "RF_OUT"}, {"layer", "In1.Cu"}, {"points", {{5, 12}, {20, 12}}}});
    REQUIRE(ctrlboard::core::toMm(session.board.tracks.back().width) == inner["width"].get<double>());
    const json again = call(server, "drc_check");
    found = 0;
    for (const json& violation : again["violations"]) found += violation["type"] == "impedance";
    REQUIRE(found == 1);   // still only the narrow one
    call(server, "net_class_set", {{"name", "RF"}, {"impedance", 0}});
    REQUIRE_FALSE(call(server, "board_info")["rules"]["classes"][0].contains("impedance"));
    (void)classes;
}

TEST_CASE("A pair is laid with the gap its class asks for, through the MCP tools") {
    ctrlboard::mcp::Session session;
    Server server(session);
    call(server, "board_new", {{"name", "usb"}, {"width", 40}, {"height", 20}, {"layers", 4}});
    session.board.addNet("USB_DP");
    session.board.addNet("USB_DM");
    call(server, "rules_set", {{"clearance", 0.1}});
    call(server, "net_class_set", {{"name", "USB"}, {"nets", {"USB_*"}}, {"impedance", 50}, {"diff_impedance", 90}});
    REQUIRE(call(server, "board_info")["rules"]["classes"][0]["diff_impedance"] == 90.0);
    const json width = call(server, "impedance_width", {{"layer", "F.Cu"}, {"ohms", 50}});
    const json gap = call(server, "impedance_width", {{"layer", "F.Cu"}, {"width", width["width"]}, {"diff_ohms", 90}});
    REQUIRE(gap["gap"].get<double>() > 0.2);
    REQUIRE(gap["gap"].get<double>() < 0.5);
    REQUIRE(gap["diff_ohms"].get<double>() == Catch::Approx(90).margin(0.3));
    callExpectingToolError(server, "impedance_width", {{"layer", "F.Cu"}, {"width", width["width"]}, {"diff_ohms", 150}});
    callExpectingToolError(server, "impedance_width", {{"layer", "F.Cu"}, {"diff_ohms", 90}});
    // Without a width or a gap the pair is laid as its class asks, and the rule check is content.
    const json laid = call(server, "diff_pair_route", {{"pair", "USB"}, {"layer", "F.Cu"}, {"points", {{5, 5}, {25, 5}}}});
    REQUIRE(laid["width"] == width["width"]);
    REQUIRE(laid["gap"] == gap["gap"]);
    const json checked = call(server, "drc_check");
    for (const json& violation : checked["violations"]) {
        REQUIRE(violation["type"] != "diff_pair_gap");
        REQUIRE(violation["type"] != "impedance");
        REQUIRE(violation["type"] != "clearance");
    }
    REQUIRE(rpc(server, "tools/call", {{"name", "net_class_set"}, {"arguments", {{"name", "USB"}, {"diff_impedance", -1}}}}).contains("error"));
}

TEST_CASE("A track drawn through an area with a track width of its own, through the MCP tools") {
    ctrlboard::mcp::Session session;
    Server server(session);
    call(server, "board_new", {{"name", "fine"}, {"width", 40}, {"height", 20}});
    session.board.addNet("SIG");
    call(server, "rules_set", {{"track_width", 0.3}});
    callExpectingToolError(server, "rule_area_add", {{"name", "nothing"}, {"x", 15}, {"y", 5}, {"width", 10}, {"height", 10}});
    call(server, "rule_area_add", {{"name", "fine"}, {"x", 15}, {"y", 5}, {"width", 10}, {"height", 10}, {"track_width", 0.1}});
    REQUIRE(call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{5, 10}, {35, 10}}}})["tracks_added"] == 3);
    REQUIRE(session.board.tracks[1].width == ctrlboard::core::fromMm(0.1));
    REQUIRE(session.board.tracks[0].width == ctrlboard::core::fromMm(0.3));
    // With a width of its own the track stays whole.
    REQUIRE(call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{5, 12}, {35, 12}}}, {"width", 0.4}, {"locked", true}})["tracks_added"] == 1);
    REQUIRE(session.board.tracks.back().locked);
}

TEST_CASE("A micro via through the MCP tools") {
    ctrlboard::mcp::Session session;
    Server server(session);
    call(server, "board_new", {{"name", "hdi"}, {"width", 30}, {"height", 20}, {"layers", 4}});
    session.board.addNet("SIG");
    callExpectingToolError(server, "rules_set", {{"micro_via_diameter", 0.3}});
    callExpectingToolError(server, "rules_set", {{"micro_via_diameter", 0.1}, {"micro_via_drill", 0.1}});
    REQUIRE(session.board.rules.microViaDiameter == 0);
    const json rules = call(server, "rules_set", {{"micro_via_diameter", 0.3}, {"micro_via_drill", 0.1}});
    REQUIRE(call(server, "board_info")["rules"]["micro_via_drill"] == 0.1);
    // Between neighbouring layers: a micro via. Further, or through the board: the via of the net.
    call(server, "via_add", {{"net", "SIG"}, {"x", 5}, {"y", 5}, {"from_layer", "F.Cu"}, {"to_layer", "In1.Cu"}});
    REQUIRE(session.board.vias.back().diameter == ctrlboard::core::fromMm(0.3));
    REQUIRE(session.board.vias.back().drill == ctrlboard::core::fromMm(0.1));
    call(server, "via_add", {{"net", "SIG"}, {"x", 10}, {"y", 5}, {"from_layer", "F.Cu"}, {"to_layer", "In2.Cu"}});
    REQUIRE(session.board.vias.back().diameter == session.board.rules.viaDiameter);
    call(server, "via_add", {{"net", "SIG"}, {"x", 15}, {"y", 5}});
    REQUIRE(session.board.vias.back().drill == session.board.rules.viaDrill);
    const json checked = call(server, "drc_check");
    for (const json& violation : checked["violations"]) {
        REQUIRE(violation["type"] != "via_drill");
        REQUIRE(violation["type"] != "via_diameter");
        REQUIRE(violation["type"] != "annular_ring");
    }
    call(server, "rules_set", {{"micro_via_diameter", 0}, {"micro_via_drill", 0}});
    REQUIRE(session.board.rules.microViaDrill == 0);
    (void)rules;
}

TEST_CASE("A call that goes wrong is answered and the server goes on") {
    Server server;
    call(server, "board_new", {{"name", "a"}, {"width", 50}, {"height", 40}});
    // Places that cannot be written to.
    for (const char* name : {"export_odb", "export_ipc2581", "export_dxf", "export_step", "export_bom", "board_save"}) {
        INFO(name);
        CHECK_FALSE(callExpectingToolError(server, name, {{"path", "/no such folder/\u017elt\u00fd/x"}}).empty());
    }
    // Numbers far out of any board.
    for (const double far : {1e300, -1e300, 1e18}) {
        rpc(server, "tools/call", {{"name", "sch_text"}, {"arguments", {{"text", "x"}, {"x", far}, {"y", 0}}}});
        rpc(server, "tools/call", {{"name", "board_panel"}, {"arguments", {{"path", "x"}, {"columns", far}, {"rows", 5}}}});
        rpc(server, "tools/call", {{"name", "autoroute"}, {"arguments", {{"grid", far}}}});
    }
    CHECK(rpc(server, "tools/call", {{"name", "autoroute"}, {"arguments", {{"grid", 1e-9}}}})["error"]["code"] == -32602);
    CHECK(rpc(server, "ping", json::object()).contains("result"));
}

TEST_CASE("A meander with round corners through the MCP tools") {
    ctrlboard::mcp::Session session;
    Server server(session);
    call(server, "board_new", {{"name", "tune"}, {"width", 60}, {"height", 30}});
    const int net = session.board.addNet("CLK");
    session.board.tracks.push_back({net, 0, {ctrlboard::core::fromMm(5), ctrlboard::core::fromMm(15)}, {ctrlboard::core::fromMm(45), ctrlboard::core::fromMm(15)}, ctrlboard::core::fromMm(0.2)});
    const json tuned = call(server, "track_tune_length", {{"net", "CLK"}, {"x", 25}, {"y", 15}, {"target", 50}, {"corners", "round"}});
    REQUIRE(tuned["bumps"].get<int>() >= 1);
    REQUIRE(tuned["length"].get<double>() == Catch::Approx(50).margin(0.001));
    REQUIRE(session.board.tracks.size() > 20);
    callExpectingParamError(server, "track_tune_length", {{"net", "CLK"}, {"x", 6}, {"y", 15}, {"target", 60}, {"corners", "wavy"}});
    // Both tracks of a pair together.
    using ctrlboard::core::fromMm;
    const int p = session.board.addNet("USB_P"), n = session.board.addNet("USB_N");
    session.board.tracks.push_back({p, 0, {fromMm(5), fromMm(25)}, {fromMm(45), fromMm(25)}, fromMm(0.2)});
    session.board.tracks.push_back({n, 0, {fromMm(5), fromMm(25.35)}, {fromMm(45), fromMm(25.35)}, fromMm(0.2)});
    const json pair = call(server, "track_tune_length", {{"net", "USB_N"}, {"x", 20}, {"y", 25.35}, {"target", 44}, {"corners", "45"}, {"pair", true}});
    REQUIRE(pair["length"].get<double>() == Catch::Approx(44).margin(0.02));
    REQUIRE(ctrlboard::core::netLength(session.board, p) == Catch::Approx(ctrlboard::core::netLength(session.board, n)).margin(0.02e6));
    REQUIRE(callExpectingToolError(server, "track_tune_length", {{"net", "CLK"}, {"x", 6}, {"y", 15}, {"target", 60}, {"pair", true}}).find("pair") != std::string::npos);
    // A track beside it is pushed aside when asked, the bumps around the point given.
    for (const auto& [name, y] : {std::pair{"PUSHED", 7.0}, std::pair{"WALL", 7.8}, std::pair{"WALL2", 6.2}}) {
        session.board.tracks.push_back({session.board.addNet(name), 0, {fromMm(5), fromMm(y)}, {fromMm(45), fromMm(y)}, fromMm(0.2)});
    }
    callExpectingToolError(server, "track_tune_length", {{"net", "PUSHED"}, {"x", 15}, {"y", 7}, {"target", 42}, {"corners", "45"}, {"here", true}});
    const json aside = call(server, "track_tune_length", {{"net", "PUSHED"}, {"x", 15}, {"y", 7}, {"target", 42}, {"corners", "45"}, {"here", true}, {"push", true}});
    REQUIRE(aside["pushed"].get<int>() >= 1);
    REQUIRE(std::abs(aside["length"].get<double>() - 42) < 0.01);
}

TEST_CASE("A blind via is placed through the MCP tools") {
    ctrlboard::mcp::Session session;
    Server server(session);
    call(server, "board_new", {{"name", "four"}, {"width", 30}, {"height", 20}, {"layers", 4}});
    session.board.addNet("SIG");
    REQUIRE_FALSE(call(server, "via_add", {{"net", "SIG"}, {"x", 5}, {"y", 5}}).contains("layers"));
    const json blind = call(server, "via_add", {{"net", "SIG"}, {"x", 10}, {"y", 5}, {"from_layer", "In1.Cu"}, {"to_layer", "F.Cu"}});
    REQUIRE(blind["layers"] == json::array({"F.Cu", "In1.Cu"}));
    // The whole board asked by name is a through via.
    REQUIRE_FALSE(call(server, "via_add", {{"net", "SIG"}, {"x", 15}, {"y", 5}, {"from_layer", "F.Cu"}, {"to_layer", "B.Cu"}}).contains("layers"));
    callExpectingToolError(server, "via_add", {{"net", "SIG"}, {"x", 20}, {"y", 5}, {"from_layer", "In1.Cu"}});
    callExpectingToolError(server, "via_add", {{"net", "SIG"}, {"x", 20}, {"y", 5}, {"from_layer", "In1.Cu"}, {"to_layer", "In1.Cu"}});
    const json found = call(server, "board_find", {{"text", "SIG"}});
    REQUIRE(found["vias"].size() == 3);
    REQUIRE(found["vias"][1]["layers"] == json::array({"F.Cu", "In1.Cu"}));
    REQUIRE_FALSE(found["vias"][0].contains("layers"));
    // The tracks of SIG by route, with their length.
    call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{2, 25}, {6, 25}, {6, 28}}}});
    const json routes = call(server, "board_find", {{"text", "SIG"}, {"whole", true}})["routes"];
    REQUIRE_FALSE(routes.empty());
    REQUIRE(std::any_of(routes.begin(), routes.end(), [](const json& route) { return route["tracks"] == 2 && route["length"] == 7.0 && route["layers"] == json::array({"F.Cu"}); }));
    REQUIRE(call(server, "board_find", {{"text", "In2.Cu"}})["routes"].empty());
}

TEST_CASE("The board is searched and its texts replaced through the MCP tools") {
    TempFolder folder;
    Server server;
    setUp(server, folder);
    call(server, "drawing_add", {{"kind", "text"}, {"text", "REV A"}, {"x1", 5}, {"y1", 18}});
    call(server, "drawing_add", {{"kind", "arc"}, {"layer", "Dwgs.User"}, {"x1", 0}, {"y1", 0}, {"x2", 4}, {"y2", 0}, {"xm", 2}, {"ym", 1}});
    const json parts = call(server, "board_find", {{"text", "10k"}});
    REQUIRE(parts["footprints"].size() >= 2);
    REQUIRE(parts["texts"].empty());
    const json arcs = call(server, "board_find", {{"text", "arc"}});
    REQUIRE(arcs["drawings"].size() == 1);
    REQUIRE(arcs["drawings"][0]["kind"] == "arc");
    REQUIRE(arcs["drawings"][0]["layer"] == "Dwgs.User");
    REQUIRE(call(server, "board_find", {{"text", "rev"}})["texts"].size() == 1);
    REQUIRE(call(server, "board_find", {{"text", "rev"}, {"match_case", true}})["texts"].empty());
    REQUIRE(call(server, "board_replace_text", {{"text", "REV A"}, {"replace", "REV B"}})["replaced"] == 1);
    REQUIRE(call(server, "board_find", {{"text", "REV B"}, {"whole", true}})["texts"].size() == 1);
    call(server, "undo");
    REQUIRE(call(server, "board_find", {{"text", "REV A"}})["texts"].size() == 1);
    callExpectingToolError(server, "board_find", {{"text", ""}});
}

TEST_CASE("Length groups are kept, listed and tuned through the MCP tools") {
    TempFolder folder;
    using ctrlboard::core::fromMm;
    ctrlboard::core::Board board;
    board.setRectangularOutline(fromMm(60), fromMm(30));
    const int a = board.addNet("D0"), b = board.addNet("D1"), c = board.addNet("D2");
    board.tracks.push_back({a, 0, {fromMm(10), fromMm(5)}, {fromMm(50), fromMm(5)}, fromMm(0.2)});
    board.tracks.push_back({b, 0, {fromMm(10), fromMm(12)}, {fromMm(46), fromMm(12)}, fromMm(0.2)});
    board.tracks.push_back({c, 0, {fromMm(10), fromMm(20)}, {fromMm(40), fromMm(20)}, fromMm(0.2)});
    ctrlboard::io::saveBoard(board, folder.file("bus.ctrlboard"));
    Server server;
    call(server, "board_open", {{"path", folder.file("bus.ctrlboard")}});
    REQUIRE(call(server, "length_group_list")["groups"].empty());
    callExpectingToolError(server, "length_group_set", {{"name", "DATA"}, {"nets", {"NOPE*"}}});
    callExpectingToolError(server, "length_group_set", {{"name", "DATA"}});  // nothing to remove
    const json made = call(server, "length_group_set", {{"name", "DATA"}, {"nets", {"D*"}}, {"tolerance", 0.2}});
    REQUIRE(made["groups"] == 1);
    REQUIRE(made["nets"] == 3);
    const json listed = call(server, "length_group_list")["groups"][0];
    REQUIRE(listed["name"] == "DATA");
    REQUIRE(listed["held_to"] == 40.0);
    REQUIRE(listed["off"] == 2);
    REQUIRE(listed["tolerance"] == 0.2);
    REQUIRE(listed["nets"].size() == 3);
    REQUIRE(listed["nets"][2]["length"] == 30.0);
    REQUIRE(listed["nets"][2]["fits"] == false);
    // The rule check reports the two that are off.
    int reported = 0;
    const json found = call(server, "drc_check");
    for (const json& violation : found["violations"]) reported += violation["type"] == "length_group";
    REQUIRE(reported == 2);
    // Tuned by the name of the group.
    callExpectingToolError(server, "nets_match_length", {{"group", "CLOCKS"}});
    callExpectingToolError(server, "nets_match_length", json::object());
    const json tuned = call(server, "nets_match_length", {{"group", "DATA"}});
    REQUIRE(tuned["tuned"] == 2);
    REQUIRE(call(server, "length_group_list")["groups"][0]["off"] == 0);
    // Replaced under the same name, kept with the file, removed with empty nets.
    REQUIRE(call(server, "length_group_set", {{"name", "DATA"}, {"nets", {"D0", "D1"}}, {"target", 41}})["groups"] == 1);
    call(server, "board_save", {{"path", folder.file("bus.ctrlboard")}});
    Server other;
    call(other, "board_open", {{"path", folder.file("bus.ctrlboard")}});
    const json kept = call(other, "length_group_list")["groups"][0];
    REQUIRE(kept["patterns"] == json::array({"D0", "D1"}));
    REQUIRE(kept["target"] == 41.0);
    REQUIRE(kept["off"] == 2);
    REQUIRE(call(other, "length_group_set", {{"name", "DATA"}, {"nets", json::array()}})["groups"] == 0);
}

TEST_CASE("An arc is drawn through the MCP tools as one drawing") {
    Server server;
    call(server, "board_new", {{"name", "arcs"}, {"width", 30}, {"height", 20}});
    const json made = call(server, "drawing_add", {{"kind", "arc"}, {"layer", "Dwgs.User"}, {"x1", 0}, {"y1", 0}, {"x2", 10}, {"y2", 0}, {"xm", 5}, {"ym", 5}});
    REQUIRE(made["drawings"] == 1);
    const json list = call(server, "drawing_list");
    const json& arc = list["drawings"][0];
    REQUIRE(arc["kind"] == "arc");
    REQUIRE(arc["at"] == json::array({0.0, 0.0}));
    REQUIRE(arc["to"] == json::array({10.0, 0.0}));
    REQUIRE(arc["centre"] == json::array({5.0, 0.0}));
    REQUIRE(arc["radius"] == 5.0);
    callExpectingToolError(server, "drawing_add", {{"kind", "arc"}, {"x1", 0}, {"y1", 0}, {"x2", 0}, {"y2", 0}, {"xm", 5}, {"ym", 5}});
    callExpectingToolError(server, "drawing_add", {{"kind", "arc"}, {"x1", 0}, {"y1", 0}, {"x2", 10}, {"y2", 0}, {"xm", 5}, {"ym", 0}});
    // In the picture it is a curve.
    REQUIRE(call(server, "render_svg")["svg"].get<std::string>().find("<polyline class=\"Dwgs.User\"") != std::string::npos);
    // A footprint made of pads and drawings takes an arc too.
    const json defined = call(server, "footprint_define", {{"name", "Round"},
        {"pads", {{{"name", "1"}, {"x", 0}, {"y", 0}, {"width", 1}, {"height", 1}}}},
        {"graphics", {{{"layer", "F.SilkS"}, {"arc", {-1, 0, 1, 0, 0, 1}}}}}});
    REQUIRE(defined["pads"] == 1);
    call(server, "footprint_place", {{"reference", "X1"}, {"footprint", "Round"}, {"x", 15}, {"y", 10}});
    REQUIRE(call(server, "render_svg")["svg"].get<std::string>().find("<polyline class=\"F.SilkS\"") != std::string::npos);
    // Three points on one line are no arc.
    const json flat = rpc(server, "tools/call", {{"name", "footprint_define"}, {"arguments", {{"name", "Flat"},
        {"pads", {{{"name", "1"}, {"x", 0}, {"y", 0}, {"width", 1}, {"height", 1}}}},
        {"graphics", {{{"layer", "F.SilkS"}, {"arc", {-1, 0, 1, 0, 0, 0}}}}}}}});
    REQUIRE((flat.contains("error") || flat["result"].value("isError", false)));
}

TEST_CASE("A dimension drawn through the MCP tools follows the footprint it holds on to") {
    TempFolder folder;
    Server server;
    setUp(server, folder);
    // From the middle of R1 (5, 5) to the middle of R2 (25, 5).
    const json made = call(server, "drawing_dimension", {{"x1", 5}, {"y1", 5}, {"x2", 25}, {"y2", 5}});
    REQUIRE(made["length"] == "20.00");
    REQUIRE(made["holds_on_to"] == json::array({"R1", "R2"}));
    const auto number = [&] {
        const json list = call(server, "drawing_list");
        for (const json& drawing : list["drawings"]) {
            if (drawing.contains("text")) return drawing["text"].get<std::string>();
        }
        return std::string("none");
    };
    call(server, "footprint_update", {{"reference", "R2"}, {"x", 20}});
    REQUIRE(number() == "15.00");
    call(server, "footprint_update", {{"reference", "R1"}, {"y", 9}});
    REQUIRE(number() == "15.52");  // hypot(15, 4)
    call(server, "undo");
    REQUIRE(number() == "15.00");
    // Kept with the project.
    call(server, "board_save", {{"path", folder.file("dim.ctrlboard")}});
    Server other;
    call(other, "board_open", {{"path", folder.file("dim.ctrlboard")}});
    call(other, "footprint_update", {{"reference", "R2"}, {"x", 15}});
    bool ten = false;
    const json opened = call(other, "drawing_list");
    for (const json& drawing : opened["drawings"]) ten = ten || drawing.value("text", std::string()) == "10.00";
    REQUIRE(ten);
    // Between free points, or when it is not to follow, nothing is held.
    REQUIRE_FALSE(call(server, "drawing_dimension", {{"x1", 12}, {"y1", 12}, {"x2", 14}, {"y2", 12}}).contains("holds_on_to"));
    REQUIRE_FALSE(call(server, "drawing_dimension", {{"x1", 5}, {"y1", 5}, {"x2", 0}, {"y2", 0}, {"follow", false}}).contains("holds_on_to"));
    // A corner of the board is held by its number.
    REQUIRE(call(server, "drawing_dimension", {{"x1", 0}, {"y1", 0}, {"x2", 12}, {"y2", 12}})["holds_on_to"] == json::array({"outline corner 0", ""}));
}

TEST_CASE("Sets of signals of a bus are named through the MCP tools") {
    Server server;
    call(server, "board_new", {{"name", "sets"}, {"width", 20}, {"height", 15}});
    REQUIRE(call(server, "sch_bus_alias")["sets"].empty());
    const json one = call(server, "sch_bus_alias", {{"name", "CTRL"}, {"members", "EN,  PG"}});
    REQUIRE(one["sets"]["CTRL"]["members"] == "EN PG");
    REQUIRE(one["sets"]["CTRL"]["signals"] == json::array({"EN", "PG"}));
    const json two = call(server, "sch_bus_alias", {{"name", "ALL"}, {"members", "CTRL D[0..1]"}});
    REQUIRE(two["sets"].size() == 2);
    REQUIRE(two["sets"]["ALL"]["signals"] == json::array({"EN", "PG", "D0", "D1"}));
    callExpectingToolError(server, "sch_bus_alias", {{"name", "A B"}, {"members", "X"}});
    callExpectingToolError(server, "sch_bus_alias", {{"name", "D[0..1]"}, {"members", "X"}});
    callExpectingToolError(server, "sch_bus_alias", {{"members", "X"}});
    callExpectingToolError(server, "sch_bus_alias", {{"name", "NOPE"}, {"members", ""}});
    // Kept with the project and taken away again.
    const std::string path = (std::filesystem::temp_directory_path() / "ctrlboard-bus-sets.ctrlboard").string();
    call(server, "board_save", {{"path", path}});
    Server other;
    call(other, "board_open", {{"path", path}});
    REQUIRE(call(other, "sch_bus_alias")["sets"].size() == 2);
    REQUIRE(call(other, "sch_bus_alias", {{"name", "ALL"}, {"members", ""}})["sets"].size() == 1);
    std::filesystem::remove(path);
}

TEST_CASE("A sheet repeated through the MCP tools follows the sheet it repeats") {
    Server server;
    call(server, "board_new", {{"name", "stereo"}, {"width", 20}, {"height", 15}});
    call(server, "sch_sheet_add", {{"name", "left"}, {"x", 0}, {"y", 0}, {"pins", {{{"name", "IN"}}}}});
    const json right = call(server, "sch_sheet_add", {{"name", "right"}, {"x", 60.96}, {"y", 0}, {"repeats", "left"}});
    REQUIRE(right["pins"].size() == 1);
    callExpectingToolError(server, "sch_sheet_add", {{"name", "third"}, {"x", 0}, {"y", 50.8}, {"repeats", "nothing"}});
    call(server, "sch_sheet_enter", {{"sheet", "right"}});
    call(server, "sch_place", {{"symbol", "R"}, {"x", 25.4}, {"y", 50.8}, {"value", "10k"}});
    call(server, "sch_sheet_enter", {{"sheet", "left"}});
    const json left = call(server, "sch_info");
    REQUIRE(left["parts"].size() == 1);
    REQUIRE(left["parts"][0]["reference"] == "R2");
    REQUIRE(left["parts"][0]["value"] == "10k");
    call(server, "sch_update", {{"reference", "R2"}, {"value", "22k"}});
    call(server, "sch_sheet_enter", {{"sheet", "right"}});
    REQUIRE(call(server, "sch_info")["parts"][0]["value"] == "22k");
    REQUIRE(call(server, "sch_info")["parts"][0]["reference"] == "R1");
    // A pin taken off the box that repeats goes off the box it repeats as well.
    call(server, "sch_sheet_enter", {{"sheet", ""}});
    REQUIRE(call(server, "sch_sheet_pin_remove", {{"name", "right"}, {"pin", "IN"}})["pins"].empty());
    callExpectingToolError(server, "sch_sheet_pin_remove", {{"name", "left"}, {"pin", "IN"}});
    callExpectingToolError(server, "sch_sheet_pin_remove", {{"name", "nowhere"}, {"pin", "IN"}});
    // Hierarchical names inside give the box its pins.
    call(server, "sch_sheet_enter", {{"sheet", "left"}});
    call(server, "sch_label", {{"net", "VOUT"}, {"x", 30}, {"y", 0}, {"kind", "hierarchical"}, {"shape", "output"}});
    call(server, "sch_sheet_enter", {{"sheet", ""}});
    const json synced = call(server, "sch_sheet_sync", {{"name", "left"}});
    REQUIRE(synced["added"] == 1);
    REQUIRE(synced["pins"].back()["name"] == "VOUT");
    REQUIRE(synced["pins"].back()["shape"] == "output");
    REQUIRE(call(server, "sch_sheet_sync", {{"name", "left"}})["added"] == 0);
    callExpectingToolError(server, "sch_sheet_sync", {{"name", "nowhere"}});
}

TEST_CASE("A text is found and replaced on all sheets through the server") {
    Server server;
    call(server, "board_new", {{"name", "find"}, {"width", 20}, {"height", 15}});
    call(server, "sch_place", {{"symbol", "R"}, {"x", 25.4}, {"y", 50.8}, {"value", "10k"}});
    call(server, "sch_label", {{"net", "SENSE_A"}, {"x", 25.4}, {"y", 54.61}});
    call(server, "sch_text", {{"text", "sense amplifier"}, {"x", 10.16}, {"y", 66.04}});
    call(server, "sch_sheet_add", {{"name", "amp"}, {"x", 60.96}, {"y", 40.64}, {"pins", {{{"name", "SENSE_A"}}}}});
    call(server, "sch_sheet_enter", {{"sheet", "amp"}});
    call(server, "sch_place", {{"symbol", "R"}, {"x", 25.4}, {"y", 50.8}, {"value", "10k"}});
    call(server, "sch_label", {{"net", "SENSE_A"}, {"x", 25.4}, {"y", 54.61}});

    json found = call(server, "sch_find", {{"text", "sense"}})["found"];
    REQUIRE(found.size() == 3);  // two net names and the note; capital letters do not matter
    REQUIRE(found[2]["sheet"] == "amp");
    REQUIRE(call(server, "sch_find", {{"text", "sense"}, {"match_case", true}})["found"].size() == 1);
    REQUIRE(call(server, "sch_find", {{"text", "10k"}, {"in", {"values"}}})["found"].size() == 2);
    REQUIRE(call(server, "sch_find", {{"text", "R"}, {"in", {"references"}}, {"whole", true}})["found"].empty());
    callExpectingParamError(server, "sch_find", {{"text", "x"}, {"in", {"everything"}}});

    // Net names are replaced in the pin of the box too, so the sheet stays joined.
    REQUIRE(call(server, "sch_find", {{"text", "SENSE_A"}, {"replace", "SENSE_B"}, {"in", {"net_names"}}})["replaced"] == 3);
    REQUIRE(call(server, "sch_find", {{"text", "SENSE_A"}})["found"].empty());
    REQUIRE(call(server, "sch_find", {{"text", "10k"}, {"replace", "22k"}})["replaced"] == 2);
}

TEST_CASE("The sheet, its frame, notes and buses through the MCP tools") {
    Server server;
    call(server, "board_new", {{"name", "divider"}, {"width", 20}, {"height", 15}});
    call(server, "sch_place", {{"symbol", "R"}, {"x", 25.4}, {"y", 50.8}, {"value", "10k"}});
    call(server, "sch_wire", {{"points", {{10.16, 60.96}, {40.64, 60.96}}}, {"bus", true}});
    call(server, "sch_text", {{"text", "Divider"}, {"x", 10.16}, {"y", 66.04}});
    // Drawings that are no part of the circuit.
    call(server, "sch_draw", {{"kind", "rect"}, {"x1", 5.08}, {"y1", 40.64}, {"x2", 45.72}, {"y2", 71.12}});
    call(server, "sch_draw", {{"kind", "line"}, {"x1", 5.08}, {"y1", 63.5}, {"x2", 45.72}, {"y2", 63.5}});
    REQUIRE(call(server, "sch_draw", {{"kind", "circle"}, {"x1", 25.4}, {"y1", 50.8}, {"radius", 7.62}})["drawings"] == 3);
    callExpectingToolError(server, "sch_draw", {{"kind", "line"}, {"x1", 1}, {"y1", 1}, {"x2", 1}, {"y2", 1}});
    // A solid, wider, filled frame and an arc; undone again so the count below stays.
    REQUIRE(call(server, "sch_draw", {{"kind", "rect"}, {"x1", 50.8}, {"y1", 40.64}, {"x2", 60.96}, {"y2", 50.8}, {"stroke", "solid"}, {"width", 0.4}, {"filled", true}})["drawings"] == 4);
    REQUIRE(call(server, "sch_draw", {{"kind", "arc"}, {"x1", 50.8}, {"y1", 60.96}, {"x2", 60.96}, {"y2", 60.96}, {"bow", 2.54}, {"stroke", "dotted"}})["drawings"] == 5);
    {
        const std::string drawn = call(server, "render_schematic_svg")["svg"].get<std::string>();
        REQUIRE(drawn.find("stroke-dasharray=\"none\" stroke-width=\"0.4\"") != std::string::npos);
        REQUIRE(drawn.find("stroke-dasharray=\"0.3 0.6\"") != std::string::npos);
    }
    callExpectingToolError(server, "sch_draw", {{"kind", "arc"}, {"x1", 1}, {"y1", 1}, {"x2", 5}, {"y2", 1}, {"bow", 0}});
    // A wire drawn thicker than the others, and back.
    REQUIRE(call(server, "sch_wire_line", {{"wires", {0}}, {"width", 0.6}, {"colour", "#cc0000"}, {"stroke", "dashed"}})["changed"] == 1);
    json drawnWire = call(server, "sch_info", json::object())["wires"][0];
    CHECK(drawnWire["width"] == 0.6);
    CHECK(drawnWire["colour"] == "#cc0000");
    CHECK(drawnWire["stroke"] == "dashed");
    call(server, "sch_wire_line", {{"wires", {0}}, {"width", 0}, {"colour", ""}, {"stroke", "solid"}});
    CHECK_FALSE(call(server, "sch_info", json::object())["wires"][0].contains("width"));
    callExpectingToolError(server, "sch_wire_line", {{"net", "no such net"}, {"width", 1}});
    call(server, "undo");
    call(server, "undo");
    REQUIRE(call(server, "render_schematic_svg")["svg"].get<std::string>().find("<g id=\"drawings\"") != std::string::npos);
    REQUIRE(call(server, "undo").is_object());
    REQUIRE(call(server, "redo").is_object());
    REQUIRE(call(server, "sch_no_connect", {{"pins", {"R1.1", "R1.2"}}})["marked"] == 2);
    callExpectingToolError(server, "sch_no_connect", {{"pins", {"R9.1"}}});

    const json sheet = call(server, "sch_sheet", {{"title", "Voltage divider"}, {"revision", "C"}, {"paper", "A3"}, {"frame", "ctrlBOARD full"}});
    REQUIRE(sheet["width_mm"] == 420);
    REQUIRE(sheet["drawing_fits"] == true);
    REQUIRE(call(server, "sch_sheet", {{"paper", "A5"}, {"landscape", false}})["drawing_fits"] == true);
    call(server, "sch_place", {{"symbol", "R"}, {"x", 400}, {"y", 50.8}});
    REQUIRE(call(server, "sch_sheet", {{"title", "Voltage divider"}})["drawing_fits"] == false);
    call(server, "sch_sheet", {{"paper", "A3"}, {"landscape", true}});
    REQUIRE(sheet["frame"] == "ctrlBOARD full");
    callExpectingToolError(server, "sch_sheet", {{"paper", "B7"}});
    callExpectingToolError(server, "sch_sheet", {{"frame", "nothing"}});
    // A frame of one's own.
    call(server, "sch_sheet", {{"frame", {{"name", "Small"}, {"block", {50, 8}}, {"texts", {{{"at", {2, 5.5}}, {"text", "${TITLE} rev. ${REV}"}, {"size", 3}}}}}}});
    const std::string svg = call(server, "render_schematic_svg")["svg"].get<std::string>();
    REQUIRE(svg.find(">Voltage divider rev. C<") != std::string::npos);
    REQUIRE(svg.find(">Divider<") != std::string::npos);
}

TEST_CASE("The library is looked through by category, and a part is a symbol with its footprint and model") {
    Server server;
    const json categories = call(server, "library_categories");
    REQUIRE(categories["parts"]["Resistors"].get<int>() >= 1);
    REQUIRE(categories["footprints"]["Resistors"].get<int>() >= 1);
    REQUIRE(categories["footprints"]["IC packages"].get<int>() >= 1);
    REQUIRE(categories["libraries"]["ctrlBOARD"].get<int>() >= 2);

    const json resistors = call(server, "library_list", {{"category", "Resistors"}, {"limit", 500}});
    REQUIRE(resistors["total"].get<int>() == categories["footprints"]["Resistors"].get<int>());
    for (const json& footprint : resistors["footprints"]) {
        REQUIRE(footprint["category"] == "Resistors");
        REQUIRE(footprint["name"].get<std::string>().rfind("R_", 0) == 0);
    }
    REQUIRE(call(server, "symbol_list", {{"category", "Capacitors"}})["symbols"][0]["category"] == "Capacitors");

    // The built-in resistor names no footprint; with one it fits, though that footprint has no 3D model.
    json part = call(server, "part_info", {{"symbol", "R"}});
    REQUIRE(part["category"] == "Resistors");
    REQUIRE(part["complete"] == false);
    call(server, "symbol_define", {{"name", "AMP"}, {"footprint", "SOT-23"}, {"fields", {{"category", "Amplifiers"}}},
                                    {"pins", {{{"number", "1"}, {"name", "IN"}}, {{"number", "2"}, {"name", "OUT"}},
                                              {{"number", "3"}, {"name", "GND"}}, {{"number", "9"}, {"name", "NC"}}}}});
    part = call(server, "part_info", {{"symbol", "AMP"}});
    REQUIRE(part["category"] == "Amplifiers");
    REQUIRE(part["pins_without_pad"] == json::array({"9"}));
    REQUIRE(part["complete"] == false);
    callExpectingToolError(server, "part_info", {{"symbol", "nothing"}});
}

TEST_CASE("Rules, net classes and the weight of findings through the MCP tools") {
    Server server;
    call(server, "board_new", {{"name", "rules"}, {"width", 30}, {"height", 20}});
    json rules = call(server, "rules_set", {{"min_annular_ring", 0.13}, {"hole_to_hole", 0.3}, {"checks", {{"dangling_track", "ignore"}}}});
    REQUIRE(rules["min_annular_ring"] == 0.13);
    REQUIRE(rules["checks"]["dangling_track"] == "ignore");
    REQUIRE(rules["checks"]["silk_over_pad"] == "warning");
    callExpectingToolError(server, "rules_set", {{"checks", {{"nothing", "ignore"}}}});
    callExpectingToolError(server, "rules_set", {{"via_drill", 5}});
    const auto found = [&](const std::string& type) {
        int count = 0;
        const json report = call(server, "drc_check");
        for (const json& violation : report["violations"]) {
            count += violation["type"] == type;
        }
        return count;
    };

    // Two resistors far apart; a track of each net runs between them, 0.3 mm from the other.
    call(server, "footprint_place", {{"reference", "R1"}, {"footprint", "R_0603"}, {"x", 3}, {"y", 10}});
    call(server, "footprint_place", {{"reference", "R2"}, {"footprint", "R_0603"}, {"x", 27}, {"y", 10}});
    call(server, "net_connect", {{"net", "+24V"}, {"pads", {"R1.1"}}});
    call(server, "net_connect", {{"net", "SIG"}, {"pads", {"R2.2"}}});
    const json made = call(server, "net_class_set", {{"name", "Power"}, {"nets", {"+24*"}}, {"clearance", 0.5}, {"track_width", 0.8}});
    REQUIRE(made["nets_now_in_it"] == json::array({"+24V"}));
    callExpectingToolError(server, "net_class_set", {{"name", "Power"}, {"via_drill", 3}});
    REQUIRE(call(server, "board_info")["rules"]["classes"][0]["clearance"] == 0.5);
    call(server, "track_add", {{"net", "+24V"}, {"layer", "F.Cu"}, {"points", {{8, 10}, {22, 10}}}});  // 0.8 wide by its class
    call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{8, 10.825}, {22, 10.825}}}});
    REQUIRE(found("clearance") == 1);
    REQUIRE(found("dangling_track") == 0);
    call(server, "net_class_remove", {{"name", "Power"}});
    REQUIRE(found("clearance") == 0);
    // The loose ends are warnings again when the check is told to report them.
    call(server, "rules_set", {{"checks", {{"dangling_track", "warning"}}}});
    const json report = call(server, "drc_check");
    REQUIRE(report["warnings"] == 4);
    REQUIRE(found("dangling_track") == 4);
}

TEST_CASE("Sheets in sheets through the MCP tools") {
    Server server;
    call(server, "board_new", {{"name", "amp"}, {"width", 20}, {"height", 15}});
    call(server, "sch_place", {{"symbol", "R"}, {"x", 0}, {"y", 0}, {"footprint", "R_0603"}});
    call(server, "sch_place", {{"symbol", "PWR"}, {"x", 0}, {"y", 3.81}, {"value", "+5V"}});
    const json box = call(server, "sch_sheet_add", {{"name", "filter"}, {"x", 10.16}, {"y", -25.4},
                                                    {"pins", {{{"name", "IN"}}, {{"name", "OUT"}, {"side", "right"}}}}});
    REQUIRE(box["sheet"] == "filter");
    REQUIRE(box["pins"][0]["at"] == json::array({10.16, -2.54}));
    REQUIRE(box["pins"][1]["at"] == json::array({50.8, -2.54}));
    callExpectingToolError(server, "sch_sheet_add", {{"name", "filter"}, {"x", 100}, {"y", 0}});
    call(server, "sch_wire", {{"points", {{0, -3.81}, {0, -2.54}, {10.16, -2.54}}}});

    // Inside the sheet: the next resistor is R2, between the net names IN and OUT.
    callExpectingToolError(server, "sch_sheet_enter", {{"sheet", "nothing"}});
    call(server, "sch_sheet_enter", {{"sheet", "filter"}});
    const json r2 = call(server, "sch_place", {{"symbol", "R"}, {"x", 0}, {"y", 0}, {"footprint", "R_0603"}});
    REQUIRE(r2["reference"] == "R2");
    callExpectingToolError(server, "sch_place", {{"symbol", "R"}, {"x", 20}, {"y", 0}, {"reference", "R1"}});
    call(server, "sch_label", {{"net", "IN"}, {"x", 0}, {"y", 3.81}});
    call(server, "sch_label", {{"net", "OUT"}, {"x", 0}, {"y", -3.81}});
    json info = call(server, "sch_info");
    REQUIRE(info["sheet"] == "filter");
    REQUIRE(info["all_sheets"] == json::array({"", "filter"}));
    REQUIRE(info["parts"].size() == 1);
    bool joined = false;
    for (const json& net : info["nets"]) {
        joined = joined || (net["name"] == "filter/IN" && net["pins"] == json::array({"R1.2", "R2.1"}));
    }
    REQUIRE(joined);
    REQUIRE(call(server, "render_schematic_svg")["svg"].get<std::string>().find(">R2<") != std::string::npos);

    // Back on top: the box is listed, the board gets both resistors.
    call(server, "sch_sheet_enter", {{"sheet", ""}});
    info = call(server, "sch_info");
    REQUIRE(info["sheets"][0]["name"] == "filter");
    REQUIRE(call(server, "render_schematic_svg")["svg"].get<std::string>().find(">filter<") != std::string::npos);
    REQUIRE(call(server, "sch_to_board")["added"].size() == 2);
    // A value changed on the board goes back into the schematic, into the sheet the part is on.
    call(server, "footprint_update", {{"reference", "R2"}, {"value", "33k"}});
    REQUIRE(call(server, "board_to_sch")["values"].size() == 1);
    call(server, "sch_sheet_enter", {{"sheet", "filter"}});
    REQUIRE(call(server, "sch_info")["parts"][0]["value"] == "33k");
    call(server, "sch_sheet_enter", {{"sheet", ""}});
    call(server, "sch_sheet_remove", {{"name", "filter"}});
    REQUIRE(call(server, "sch_info")["all_sheets"].size() == 1);
}

TEST_CASE("From a schematic to a routed board through the MCP tools") {
    Server server;
    TempFolder folder;
    std::ofstream(folder.file("R_Demo.kicad_mod")) << kResistor;
    call(server, "board_new", {{"name", "divider"}, {"width", 20}, {"height", 15}});
    call(server, "library_import_kicad", {{"path", folder.path.string()}});

    // The built-in symbols are there; a box symbol is made from a list of pins.
    bool hasResistor = false;
    const json symbolsList3 = call(server, "symbol_list")["symbols"];
    for (const json& symbol : symbolsList3) {
        hasResistor = hasResistor || symbol["name"] == "R";
    }
    REQUIRE(hasResistor);
    REQUIRE(call(server, "symbol_define", {{"name", "CONN_3"}, {"prefix", "J"}, {"footprint", "R_Demo"},
                                            {"pins", {{{"number", "1"}, {"name", "IN"}, {"side", "right"}},
                                                      {{"number", "2"}, {"name", "OUT"}, {"side", "right"}}}}})["pins"] == 2);

    // Two resistors in a row; references are numbered by themselves.
    const json r1 = call(server, "sch_place", {{"symbol", "R"}, {"x", 25.4}, {"y", 50.8}, {"value", "10k"}, {"footprint", "R_Demo"}});
    REQUIRE(r1["reference"] == "R1");
    REQUIRE(r1["pins"][0]["at"] == json::array({25.4, 54.61}));
    const json r2 = call(server, "sch_place", {{"symbol", "R"}, {"x", 25.4}, {"y", 38.1}, {"value", "4k7"}, {"footprint", "R_Demo"}});
    REQUIRE(r2["reference"] == "R2");
    call(server, "sch_place", {{"symbol", "CONN_3"}, {"x", 5.08}, {"y", 45.72}, {"value", "IO"}});
    call(server, "sch_place", {{"symbol", "GND"}, {"x", 25.4}, {"y", 34.29}});
    call(server, "sch_place", {{"symbol", "PWR"}, {"x", 25.4}, {"y", 54.61}, {"value", "+5V"}});
    callExpectingToolError(server, "sch_place", {{"symbol", "PWR"}, {"x", 0}, {"y", 0}});  // no net name
    callExpectingToolError(server, "sch_place", {{"symbol", "nothing"}, {"x", 0}, {"y", 0}});
    callExpectingToolError(server, "sch_place", {{"symbol", "R"}, {"reference", "R1"}, {"x", 0}, {"y", 0}});

    // R1.2 to R2.1 by a wire, the middle of it named, the connector by names.
    call(server, "sch_wire", {{"points", {{25.4, 46.99}, {25.4, 41.91}}}});
    call(server, "sch_label", {{"net", "MID"}, {"x", 25.4}, {"y", 44.45}});
    call(server, "sch_connect", {{"net", "MID"}, {"pins", {"J1.2"}}});
    call(server, "sch_connect", {{"net", "+5V"}, {"pins", {"J1.1"}}});
    callExpectingToolError(server, "sch_connect", {{"net", "X"}, {"pins", {"J1.9"}}});

    json info = call(server, "sch_info");
    REQUIRE(info["parts"].size() == 5);
    REQUIRE(info["problems"].empty());
    std::map<std::string, json> nets;
    for (const json& net : info["nets"]) {
        nets[net["name"].get<std::string>()] = net["pins"];
    }
    REQUIRE(nets.at("MID") == json::array({"J1.2", "R1.2", "R2.1"}));
    REQUIRE(nets.at("+5V") == json::array({"J1.1", "R1.1"}));
    REQUIRE(nets.at("GND") == json::array({"R2.2"}));
    // The kind, the shape and the way of a net name are set and changed by its index.
    {
        int index = -1;
        for (std::size_t i = 0; i < info["labels"].size(); ++i) {
            if (info["labels"][i]["net"] == "MID") index = static_cast<int>(i);
        }
        REQUIRE(index >= 0);
        REQUIRE(info["labels"][index]["kind"] == "plain");
        call(server, "sch_label", {{"index", index}, {"kind", "global"}, {"shape", "output"}, {"direction", "left"}});
        const json changed = call(server, "sch_info")["labels"][index];
        REQUIRE(changed["kind"] == "global");
        REQUIRE(changed["shape"] == "output");
        REQUIRE(changed["direction"] == "left");
        REQUIRE(changed["net"] == "MID");
        call(server, "sch_label", {{"index", index}, {"kind", "plain"}, {"direction", "auto"}});
        const json wrong = rpc(server, "tools/call", {{"name", "sch_label"}, {"arguments", {{"index", index}, {"shape", "sideways"}}}});
        REQUIRE((wrong.contains("error") || wrong["result"].value("isError", false)));
        callExpectingToolError(server, "sch_label", {{"index", 99}, {"kind", "global"}});
    }
    // A picture and a table on the sheet, listed by sch_info and removed by sch_erase.
    {
        const json picture = call(server, "sch_image", {{"data", "iVBORw0KGgoAAAANSUhEUgAAAlgAAADICAIAAAAAAAAAAAAAAElFTkQAAAAA"}, {"x", 100}, {"y", 0}, {"width", 25.4}});
        REQUIRE(std::abs(picture["height"].get<double>() - 8.4667) < 0.01);
        callExpectingToolError(server, "sch_image", {{"data", "bm90aGluZw=="}, {"x", 0}, {"y", 0}});
        const json table = call(server, "sch_table", {{"x", 150}, {"y", 50}, {"cells", json::array({json::array({"Rev", "Date"}), json::array({"A", "2026-12-12"})})}});
        REQUIRE(table["tables"] == 1);
        call(server, "sch_table", {{"index", 0}, {"header", false}, {"columns", {10, 30}}});
        const json listed = call(server, "sch_info");
        REQUIRE(listed["images"].size() == 1);
        REQUIRE(listed["images"][0]["format"] == "png");
        REQUIRE(listed["tables"][0]["cells"][1][1] == "2026-12-12");
        REQUIRE(listed["tables"][0]["width"] == 40);
        call(server, "sch_erase", {{"images", {0}}, {"tables", {0}}});
        REQUIRE(call(server, "sch_info")["tables"].empty());
    }
    // A simulation: what makes no sense is refused; with ngspice at hand the operating point comes back.
    {
        const json noSource = rpc(server, "tools/call", {{"name", "sch_simulate"}, {"arguments", {{"analysis", "dc"}, {"step", "0.1"}}}});
        REQUIRE((noSource.contains("error") || noSource["result"].value("isError", false)));
        const json noNumber = rpc(server, "tools/call", {{"name", "sch_simulate"}, {"arguments", {{"analysis", "tran"}, {"step", "fast"}, {"stop", "1m"}}}});
        REQUIRE((noNumber.contains("error") || noNumber["result"].value("isError", false)));
        if (!ctrlboard::io::findNgspice().empty()) {
            const json rest = call(server, "sch_simulate", {{"analysis", "op"}});
            REQUIRE(rest["points"] == 1);
            REQUIRE(rest["values"].is_object());
            // R2 swept: a value for each run; Monte Carlo: as many runs as asked, the first nominal.
            const json swept = call(server, "sch_simulate", {{"analysis", "op"}, {"sweep", {{"part", "R2"}, {"start", "1k"}, {"stop", "3k"}, {"step", "1k"}}}});
            REQUIRE(swept["runs"].size() == 3);
            REQUIRE(swept["runs"][1]["label"] == "R2=2000");
            bool named = false;
            for (const auto& [name, values] : swept["values"].items()) named = named || name.find("[R2=3000]") != std::string::npos;
            REQUIRE(named);
            const json spread = call(server, "sch_simulate", {{"analysis", "op"}, {"monte_carlo", {{"runs", 4}, {"tolerance", 0.1}, {"seed", 3}}}});
            REQUIRE(spread["runs"].size() == 4);
            REQUIRE(spread["runs"][0]["label"] == "nominal");
        }
        CHECK(rpc(server, "tools/call", {{"name", "sch_simulate"}, {"arguments", {{"analysis", "op"}, {"sweep", {{"part", "R2"}, {"start", 1}, {"stop", 3}, {"step", -1}}}}}})["error"]["code"] == -32602);
    }
    // The models of the library: listed, one given to a part.
    {
        const json models = call(server, "sch_spice_model");
        REQUIRE(models["models"].size() >= 20);
        const json given = call(server, "sch_spice_model", {{"reference", "R1"}, {"model", "1N4148"}});
        REQUIRE(given["model"] == "1N4148");
        REQUIRE(given["units"] == 1);
        REQUIRE(given["spice_primitive"] == "D");   // R1 is no diode by its name
        callExpectingToolError(server, "sch_spice_model", {{"reference", "R1"}, {"model", "NOTHING"}});
        callExpectingToolError(server, "sch_spice_model", {{"reference", "NONE"}, {"model", "1N4148"}});
        call(server, "undo");
    }

    REQUIRE(call(server, "render_schematic_svg")["svg"].get<std::string>().find(">R2<") != std::string::npos);

    // To the board, into place, routed, checked.
    const json synced = call(server, "sch_to_board");
    REQUIRE(synced["added"].size() == 3);
    REQUIRE(synced["missing_footprints"].empty());
    call(server, "footprint_update", {{"reference", "R1"}, {"x", 6}, {"y", 10}});
    call(server, "footprint_update", {{"reference", "R2"}, {"x", 14}, {"y", 10}});
    call(server, "footprint_update", {{"reference", "J1"}, {"x", 10}, {"y", 4}});
    REQUIRE(call(server, "autoroute")["failed"] == 0);
    REQUIRE(call(server, "drc_check")["clean"] == true);

    // A change in the schematic reaches the board on the next update, and the part stays where it is.
    call(server, "sch_update", {{"reference", "R2"}, {"value", "2k2"}});
    REQUIRE(call(server, "sch_to_board")["updated"].size() == 3);
    const json footprintsList4 = call(server, "footprint_list")["footprints"];
    for (const json& footprint : footprintsList4) {
        if (footprint["reference"] == "R2") {
            REQUIRE(footprint["value"] == "2k2");
            REQUIRE(footprint["at"] == json::array({14.0, 10.0}));
        }
    }

    // The schematic is saved with the board.
    call(server, "board_save", {{"path", folder.file("divider.ctrlboard")}});
    Server other;
    call(other, "board_open", {{"path", folder.file("divider.ctrlboard")}});
    REQUIRE(call(other, "sch_info")["parts"].size() == 5);

    REQUIRE(call(server, "sch_erase", {{"labels", {0}}})["removed"] == 1);
    REQUIRE(call(server, "sch_erase", {{"all", true}})["removed"].get<int>() >= 1);
    call(server, "sch_remove", {{"reference", "J1"}});
    REQUIRE(call(server, "sch_info")["parts"].size() == 4);
    REQUIRE(call(server, "undo")["footprints"] == 3);
}

TEST_CASE("Parts carry their parameters from the library to the bill of materials") {
    Server server;
    TempFolder folder;
    // A library of one part, as a manufacturer's library would be.
    std::ofstream(folder.file("R_Demo.kicad_mod")) << kResistor;
    std::ofstream(folder.file("parts.kicad_sym")) << R"((kicad_symbol_lib
      (symbol "LED_150060" (property "Reference" "D") (property "Value" "150060GS75000") (property "Footprint" "Lib:R_Demo")
        (property "Datasheet" "https://example.com/150060.pdf") (property "Manufacturer" "Example LEDs")
        (property "Part Number" "150060GS75000") (property "Color" "green") (property "ki_description" "Chip LED 0603")
        (symbol "LED_150060_1_1"
          (pin passive line (at 0 2.54 270) (length 1.27) (name "K") (number "1"))
          (pin passive line (at 0 -2.54 90) (length 1.27) (name "A") (number "2"))))))";
    call(server, "board_new", {{"width", 20}, {"height", 15}});
    call(server, "library_import_kicad", {{"path", folder.path.string()}});
    REQUIRE(call(server, "symbol_import_kicad", {{"path", folder.file("parts.kicad_sym")}})["imported"].size() == 1);

    // Found by any word of its parameters, upper and lower case alike.
    const json found = call(server, "symbol_list", {{"filter", "GREEN chip"}});
    REQUIRE(found["total"] == 1);
    REQUIRE(found["symbols"][0]["fields"]["manufacturer"] == "Example LEDs");
    REQUIRE(call(server, "symbol_list", {{"filter", "blue chip"}})["total"] == 0);
    // The built-in library is large: a list without a filter is cut short and says so.
    const json all = call(server, "symbol_list", {{"limit", 5}});
    REQUIRE(all["symbols"].size() == 5);
    REQUIRE(all["total"].get<int>() > 40);

    // The part starts with the value and the parameters of its symbol; more can be added.
    const json placed = call(server, "sch_place", {{"symbol", "LED_150060"}, {"x", 0}, {"y", 0},
                                                   {"fields", {{"license", "example terms"}, {"supplier", "TME"}}}});
    REQUIRE(placed["value"] == "150060GS75000");
    REQUIRE(placed["fields"]["mpn"] == "150060GS75000");
    REQUIRE(placed["fields"]["Color"] == "green");
    REQUIRE(placed["fields"]["license"] == "example terms");

    call(server, "sch_to_board");
    const std::string bom = call(server, "export_bom")["csv"].get<std::string>();
    REQUIRE(bom.find("Description,Datasheet,DNP") != std::string::npos);
    REQUIRE(bom.find("1,1,D1,150060GS75000,R_Demo,Example LEDs,150060GS75000,TME,,Chip LED 0603,https://example.com/150060.pdf,") != std::string::npos);

    // The same parts come back from a library file read as a whole folder.
    call(server, "library_save", {{"path", folder.file("all.ctrllib")}});
    ctrlboard::mcp::Session session;
    session.symbols.clear();
    session.library.clear();
    REQUIRE(session.loadLibraries(folder.path.string()) == 1);
    REQUIRE(session.symbols.at("LED_150060").fields.at("Color") == "green");
    REQUIRE(session.library.count("R_Demo") == 1);
    REQUIRE(session.loadLibraries(folder.file("no such folder")) == 0);
}

TEST_CASE("An agent builds the board into an enclosure with dimensions") {
    // The parts of the library have 3D models: only such parts are solid things.
    ctrlboard::mcp::Session session;
    session.library.at("R_0603").model = test::blockModel(1.6, 0.8, 0.45);
    session.library.at("PinHeader_1x04_P2.54mm").model = test::blockModel(2.5, 10.2, 8.5);
    Server server(session);
    call(server, "board_new", {{"width", 40}, {"height", 30}, {"thickness", 1.0}});
    call(server, "footprint_place", {{"footprint", "R_0603"}, {"reference", "R1"}, {"x", 10}, {"y", 10}});
    call(server, "footprint_place", {{"footprint", "PinHeader_1x04_P2.54mm"}, {"reference", "J1"}, {"x", 30}, {"y", 15}});

    // A tray made to fit: 0.5 mm around the board, the board 3 mm above its floor.
    const json box = call(server, "mech_add", {{"name", "box"}, {"kind", "enclosure"}, {"size_z", 12}});
    REQUIRE(box["size"] == json::array({45.0, 35.0, 12.0}));
    REQUIRE(box["at"][2] == -5.0);
    REQUIRE(callExpectingToolError(server, "mech_add", {{"name", "box"}, {"kind", "box"}, {"size_x", 1}, {"size_y", 1}, {"size_z", 1}})
                .find("already used") != std::string::npos);

    // A dimension with a value moves the part at its 'to' end.
    const json d = call(server, "dimension_add", {{"from", "board"}, {"from_edge", "min"}, {"to", "R1"}, {"to_edge", "centre"},
                                                  {"axis", "x"}, {"value", 6.5}});
    REQUIRE(d["name"] == "D1");
    REQUIRE(d["value"] == 6.5);
    REQUIRE(call(server, "footprint_list")["footprints"][0]["at"] == json::array({6.5, 10.0}));
    call(server, "dimension_set", {{"name", "D1"}, {"value", 8}});
    REQUIRE(call(server, "footprint_list")["footprints"][0]["at"][0] == 8.0);
    // To a pad: the copper of R1's pad 1, its low side.
    const json toPad = call(server, "dimension_add", {{"name", "pad"}, {"from", "board"}, {"from_edge", "min"}, {"to", "R1.1"}, {"to_edge", "min"}, {"axis", "x"}});
    REQUIRE(toPad["value"].get<double>() < 8.0);
    REQUIRE(callExpectingToolError(server, "dimension_add", {{"from", "board"}, {"to", "R1.1"}, {"to_edge", "hole_min"}, {"axis", "x"}}).find("hole") != std::string::npos);
    call(server, "dimension_remove", {{"name", "pad"}});

    // The header is 8.5 mm tall: the rim of a 12 mm tray is below its top.
    const json rim = call(server, "dimension_add", {{"name", "rim"}, {"from", "J1"}, {"from_edge", "max"}, {"to", "box"},
                                                    {"to_edge", "max"}, {"axis", "z"}});
    REQUIRE(rim["value"] == -2.5);
    REQUIRE(call(server, "collisions_check")["count"] == 0);

    // The opening for the header: it stands 10 mm from the right wall, which is the nearest one.
    const json cut = call(server, "mech_opening_for", {{"name", "box"}, {"reference", "J1"}, {"room", 0.5}});
    REQUIRE(cut["side"] == "right");
    REQUIRE(cut["width"] == 11.2);
    REQUIRE(cut["height"] == 9.5);
    REQUIRE(cut["openings"] == 1);
    REQUIRE(call(server, "mech_list")["parts"][0]["openings"] == 1);
    for (const json& wrong : {json{{"name", "box"}, {"reference", "X9"}}, json{{"name", "box"}, {"reference", "J1"}, {"room", -1}},
                              json{{"name", "nothing"}, {"reference", "J1"}}}) {
        const json refused = rpc(server, "tools/call", {{"name", "mech_opening_for"}, {"arguments", wrong}});
        REQUIRE((refused.contains("error") || refused["result"].value("isError", false)));
    }
    REQUIRE(call(server, "mech_list")["parts"][0]["openings"] == 1);
    // Round, and the enclosure found by itself: a circle as wide as the larger side.
    const json round = call(server, "mech_opening_for", {{"reference", "J1"}, {"room", 0.5}, {"round", true}});
    REQUIRE(round["enclosure"] == "box");
    REQUIRE(round["round"] == true);
    REQUIRE(round["width"] == 11.2);
    REQUIRE(round["height"] == 11.2);
    call(server, "mech_update", {{"name", "box"}, {"openings", {{{"side", "lid"}, {"width", 6}, {"height", 6}, {"round", true}}}}});
    REQUIRE(session.board.parts[0].openings.at(0).round);
    call(server, "mech_update", {{"name", "box"}, {"openings", json::array()}});

    // A lid on the rim runs into the header; a lower header fits.
    call(server, "mech_add", {{"name", "lid"}, {"kind", "box"}, {"x", 20}, {"y", 15}, {"z", 7}, {"size_x", 45}, {"size_y", 35}, {"size_z", 2}});
    const json hit = call(server, "collisions_check");
    REQUIRE(hit["count"] == 1);
    REQUIRE(hit["collisions"][0]["first"] == "J1");
    REQUIRE(hit["collisions"][0]["second"] == "lid");
    REQUIRE(call(server, "footprint_list")["footprints"][1]["model"]["height"] == 8.5);
    // Without its model the header is not a solid thing any more.
    REQUIRE(call(server, "footprint_update", {{"reference", "J1"}, {"model", ""}})["model"].is_null());
    REQUIRE(call(server, "collisions_check")["count"] == 0);
    call(server, "undo");
    REQUIRE(call(server, "collisions_check")["count"] == 1);
    // A part that lost its model gets the one of its library footprint back.
    call(server, "footprint_update", {{"reference", "J1"}, {"model", ""}});
    REQUIRE(call(server, "models_from_library")["given"] == 1);
    REQUIRE(call(server, "models_from_library")["without_model"] == 0);
    call(server, "mech_update", {{"name", "lid"}, {"z", 12}});
    REQUIRE(call(server, "collisions_check")["count"] == 0);

    // The picture comes back as a picture.
    const json response = rpc(server, "tools/call", {{"name", "render_3d"}, {"arguments", {{"width", 320}, {"height", 200}}}});
    const json content = response["result"]["content"];
    REQUIRE(content.size() == 2);
    REQUIRE(content[1]["type"] == "image");
    REQUIRE(content[1]["mimeType"] == "image/png");
    REQUIRE(content[1]["data"].get<std::string>().substr(0, 8) == "iVBORw0K");
    REQUIRE(response["result"]["structuredContent"]["dimensions"].size() == 2);

    // Removing a thing takes its dimensions along; the file keeps the rest.
    call(server, "footprint_remove", {{"reference", "J1"}});
    REQUIRE(call(server, "dimension_list")["dimensions"].size() == 1);
    TempFolder folder;
    const std::string path = (folder.path / "solid.ctrlboard").string();
    call(server, "board_save", {{"path", path}});
    call(server, "board_new", {{"width", 10}, {"height", 10}});
    REQUIRE(call(server, "mech_list")["parts"].empty());
    call(server, "board_open", {{"path", path}});
    REQUIRE(call(server, "mech_list")["parts"].size() == 2);
    REQUIRE(call(server, "mech_list")["board_thickness"] == 1.0);
    REQUIRE(call(server, "dimension_list")["dimensions"][0]["value"] == 8.0);
    call(server, "mech_remove", {{"name", "lid"}});
    REQUIRE(call(server, "mech_list")["parts"].size() == 1);
}

TEST_CASE("An agent makes its own footprint and keeps it in a library file") {
    Server server;
    json pads = json::array();
    for (int i = 0; i < 3; ++i) {
        pads.push_back({{"name", i + 1}, {"x", -0.95 + 0.95 * i}, {"y", -1.1}, {"width", 0.6}, {"height", 1.0}});
    }
    pads.push_back({{"name", "4"}, {"x", 0}, {"y", 1.1}, {"width", 0.6}, {"height", 1.0}});
    pads.push_back({{"name", "MH"}, {"type", "mechanical"}, {"shape", "circle"}, {"x", 3}, {"y", 0}, {"width", 1.2}, {"height", 1.2}, {"drill", 1.2}});
    const json made = call(server, "footprint_define", {{"name", "MY_SOT"}, {"pads", pads},
                                                        {"fields", {{"manufacturer", "ACME"}}}});
    REQUIRE(made["pads"] == 5);
    REQUIRE(callExpectingToolError(server, "footprint_define",
                                   {{"name", "BAD"}, {"pads", json::array({{{"type", "through_hole"}, {"x", 0}, {"y", 0}, {"width", 1}, {"height", 1}}})}})
                .find("drill") != std::string::npos);

    call(server, "board_new", {{"width", 20}, {"height", 20}});
    const json placed = call(server, "footprint_place", {{"footprint", "MY_SOT"}, {"reference", "Q1"}, {"x", 10}, {"y", 10}});
    REQUIRE(placed["pads"].size() == 5);
    REQUIRE(placed["fields"]["manufacturer"] == "ACME");

    // Only the user's own parts go into the user's file.
    call(server, "symbol_define", {{"name", "MY_SYM"}, {"pins", json::array({{{"number", "1"}, {"name", "A"}}})}});
    TempFolder folder;
    const std::string path = (folder.path / "own.ctrllib").string();
    const json saved = call(server, "library_save", {{"path", path}, {"own_only", true}});
    REQUIRE(saved["footprints"] == 1);
    REQUIRE(saved["symbols"] == 1);
    ctrlboard::mcp::Session other;
    REQUIRE(other.loadOwnLibrary(path));
    REQUIRE(other.ownFootprints.count("MY_SOT") == 1);
    REQUIRE(other.library.at("MY_SOT").pads.size() == 5);
}

TEST_CASE("A part gets its 3D model from a STEP file") {
    if (!ctrlboard::step::available()) {
        SUCCEED("This build has no Open CASCADE: nothing to check");
        return;
    }
    Server server;
    const std::string file = std::string(CTRLBOARD_TEST_DATA) + "/R_0603.step";
    call(server, "board_new", {{"width", 20}, {"height", 20}});
    REQUIRE(call(server, "footprint_place", {{"footprint", "R_0603"}, {"reference", "R1"}, {"x", 10}, {"y", 10}})["model"].is_null());
    const json part = call(server, "footprint_update", {{"reference", "R1"}, {"model", file}, {"model_rotate", json::array({0, 0, 90})}});
    REQUIRE(part["model"]["source"] == "R_0603.step");
    REQUIRE(part["model"]["triangles"] == 36);
    REQUIRE(part["model"]["size"] == json::array({0.8, 1.6, 0.45}));
    REQUIRE(callExpectingToolError(server, "footprint_update", {{"reference", "R1"}, {"model", "/nowhere/part.step"}}).find("STEP") != std::string::npos);

    // An enclosure can come from a STEP file too.
    const json box = call(server, "mech_add", {{"name", "cover"}, {"kind", "step"}, {"path", file}, {"z", 5}});
    REQUIRE(box["triangles"] == 36);

    // The board file carries the model; no STEP file is needed to open it again.
    TempFolder folder;
    const std::string path = (folder.path / "model.ctrlboard").string();
    call(server, "board_save", {{"path", path}});
    call(server, "board_new", {{"width", 5}, {"height", 5}});
    call(server, "board_open", {{"path", path}});
    REQUIRE(call(server, "footprint_list")["footprints"][0]["model"]["triangles"] == 36);
}

TEST_CASE("Footprints are locked, lined up, spread and repeated through the server") {
    Server server;
    TempFolder folder;
    setUp(server, folder);

    REQUIRE(call(server, "footprint_update", {{"reference", "R2"}, {"locked", true}})["locked"] == true);
    REQUIRE(callExpectingToolError(server, "footprint_update", {{"reference", "R2"}, {"x", 1}}).find("locked") != std::string::npos);

    // R2 is locked and stays at 25; R1 and R4 come to its line.
    REQUIRE(call(server, "footprint_align", {{"references", {"R1", "R2", "R4"}}, {"edge", "centre_y"}})["moved"] == 1);
    REQUIRE(call(server, "footprint_update", {{"reference", "R4"}})["at"] == json::array({25.0, 5.0}));

    REQUIRE(call(server, "footprint_update", {{"reference", "R2"}, {"locked", false}, {"x", 15}})["at"] == json::array({15.0, 5.0}));
    call(server, "footprint_update", {{"reference", "R2"}, {"x", 7}});
    REQUIRE(call(server, "footprint_distribute", {{"references", {"R1", "R2", "R4"}}, {"direction", "horizontal"}})["moved"] == 1);
    REQUIRE(call(server, "footprint_update", {{"reference", "R2"}})["at"] == json::array({15.0, 5.0}));

    const json made = call(server, "footprint_array", {{"reference", "R3"}, {"columns", 2}, {"rows", 2}, {"dx", 3}, {"dy", -2}});
    REQUIRE(made["created"] == json::array({"R5", "R6", "R7"}));
    REQUIRE(call(server, "footprint_update", {{"reference", "R7"}})["at"] == json::array({8.0, 13.0}));
    REQUIRE(call(server, "board_info")["footprints"] == 7);
}

TEST_CASE("Blind and buried vias are named in the rules through the server") {
    Server server;
    call(server, "board_new", {{"name", "hdi"}, {"width", 30}, {"height", 20}, {"layers", 4}});
    // (json::array: a list of pairs of strings would be read as an object)
    const json set = call(server, "rules_set", {{"via_spans", json::array({json::array({"F.Cu", "In1.Cu"}), json::array({"In2.Cu", "In1.Cu"})})}});
    REQUIRE(set["via_spans"].size() == 2);
    CHECK(set["via_spans"][1][0] == "In1.Cu");
    CHECK(set["via_spans"][1][1] == "In2.Cu");
    // From the front to the back is a through via; one layer is no via.
    CHECK(rpc(server, "tools/call", {{"name", "rules_set"}, {"arguments", {{"via_spans", json::array({json::array({"F.Cu", "B.Cu"})})}}}})["error"]["code"] == -32602);
    CHECK(rpc(server, "tools/call", {{"name", "rules_set"}, {"arguments", {{"via_spans", json::array({json::array({"F.Cu", "F.Cu"})})}}}})["error"]["code"] == -32602);
    CHECK(call(server, "rules_set", {{"via_spans", json::array()}}).value("via_spans", json::array()).empty());
}

TEST_CASE("Corners of tracks are rounded through the server") {
    Server server;
    TempFolder folder;
    setUp(server, folder);
    call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{10, 11}, {15, 11}, {15, 17}}}});
    const json rounded = call(server, "tracks_round_corners", {{"radius", 1.5}, {"nets", {"SIG"}}});
    CHECK(rounded["corners_rounded"] == 1);
    CHECK(rpc(server, "tools/call", {{"name", "tracks_round_corners"}, {"arguments", {{"radius", 0}}}})["error"]["code"] == -32602);
}

TEST_CASE("A corner of a track is dragged through the server") {
    Server server;
    TempFolder folder;
    setUp(server, folder);
    call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{10, 11}, {15, 11}, {15, 17}}}});
    const json moved = call(server, "track_corner_drag", {{"net", "SIG"}, {"x", 15}, {"y", 11}, {"to_x", 17}, {"to_y", 13}});
    CHECK(moved["pushed"] == 0);
    CHECK(moved["tracks"].get<int>() >= 3);
    // The loose end of the track is no corner.
    CHECK(callExpectingToolError(server, "track_corner_drag", {{"net", "SIG"}, {"x", 10}, {"y", 11}, {"to_x", 11}, {"to_y", 12}}).find("corner") != std::string::npos);
}

TEST_CASE("Thermal reliefs, keepout areas and teardrops are set through the server") {
    Server server;
    TempFolder folder;
    setUp(server, folder);

    const json zones = call(server, "zone_add", {{"net", "N1"}, {"layer", "B.Cu"}, {"pads", "thermal"}, {"thermal_gap", 0.4}});
    REQUIRE(zones[0]["pads"] == "thermal");
    REQUIRE(callExpectingToolError(server, "keepout_remove", {{"index", 0}}).find("keepout") != std::string::npos);

    const json keepouts = call(server, "keepout_add", {{"outline", {{10, 2}, {14, 2}, {14, 8}, {10, 8}}}, {"layer", "F.Cu"}});
    REQUIRE(keepouts.size() == 1);
    REQUIRE(keepouts[0]["layer"] == "F.Cu");
    REQUIRE(keepouts[0]["tracks"] == true);
    REQUIRE(call(server, "board_info")["keepouts"].size() == 1);
    // An area for vias only.
    const json viasOnly = call(server, "keepout_add", {{"outline", {{30, 2}, {34, 2}, {34, 8}, {30, 8}}}, {"tracks", false}});
    REQUIRE(viasOnly[1]["tracks"] == false);
    REQUIRE(viasOnly[1]["vias"] == true);
    call(server, "keepout_remove", {{"index", 1}});

    // A track across the area is reported.
    call(server, "track_add", {{"net", "N1"}, {"layer", "F.Cu"}, {"points", {{5.5, 5}, {20, 5}}}, {"width", 0.25}});
    bool reported = false;
    const json report = call(server, "drc_check");
    for (const json& violation : report["violations"]) {
        reported = reported || violation["type"] == "keepout";
    }
    REQUIRE(reported);
    REQUIRE(call(server, "keepout_remove", {{"index", 0}}).empty());

    // A thin track out of the pad R1.2 gets a teardrop there.
    call(server, "unroute");
    call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{5.8, 5}, {15, 5}}}, {"width", 0.2}});
    const json drops = call(server, "teardrops_add", json::object());
    REQUIRE(drops["track_ends"].get<int>() == 1);
    const std::size_t withDrops = drops["tracks"].get<std::size_t>();
    REQUIRE(withDrops > 1);
    // From now on the teardrops follow the tracks: taken away with them, and back with a new track.
    call(server, "unroute");
    REQUIRE(call(server, "board_info")["tracks"] == 0);
    call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{5.8, 5}, {15, 5}}}, {"width", 0.2}});
    REQUIRE(call(server, "board_info")["tracks"] == withDrops);
    REQUIRE(call(server, "teardrops_remove", json::object())["removed"].get<int>() >= 1);
    call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{15, 5}, {15, 8}}}, {"width", 0.2}});
    REQUIRE(call(server, "board_info")["tracks"] == 2);
    // The limits of a board maker, findings that are in order, parts without a part number, mask and paste.
    {
        const json before = call(server, "board_info")["rules"];
        const json jlc = call(server, "rules_set", {{"profile", "jlcpcb"}, {"paste_shrink", 0.02}});
        REQUIRE(jlc["clearance"] == 0.1);
        REQUIRE(jlc["edge_clearance"] == 0.2);
        REQUIRE(jlc["mask_expansion"] == 0.0);
        REQUIRE(jlc["paste_shrink"] == 0.02);
        callExpectingToolError(server, "rules_set", {{"profile", "nobody"}});
        call(server, "undo");
        REQUIRE(call(server, "board_info")["rules"]["clearance"] == before["clearance"]);

        call(server, "rules_set", {{"checks", {{"missing_mpn", "warning"}}}});
        json report = call(server, "drc_check");
        int missing = 0;
        json first;
        for (const json& violation : report["violations"]) {
            if (violation["type"] == "missing_mpn") {
                if (missing++ == 0) first = violation;
            }
        }
        REQUIRE(missing >= 2);
        // One of them is looked at and in order: it is left out, the others stay.
        callExpectingToolError(server, "drc_exclude", {{"type", "missing_mpn"}, {"x", -99}, {"y", -99}});
        REQUIRE(call(server, "drc_exclude", {{"type", "missing_mpn"}, {"x", first["at"][0]}, {"y", first["at"][1]}})["excluded"] == 1);
        report = call(server, "drc_check");
        REQUIRE(report["excluded"] == 1);
        int left = 0;
        for (const json& violation : report["violations"]) left += violation["type"] == "missing_mpn";
        REQUIRE(left == missing - 1);
        REQUIRE(call(server, "drc_exclude", {{"clear", true}})["excluded"] == 0);
        call(server, "rules_set", {{"checks", {{"missing_mpn", "ignore"}}}});
    }

    // What is drawn on the board itself: a text on the silkscreen, a frame on a user layer.
    {
        REQUIRE(call(server, "drawing_add", {{"kind", "text"}, {"text", "REV A"}, {"x1", 2}, {"y1", 2}})["index"] == 0);
        call(server, "drawing_add", {{"kind", "rect"}, {"layer", "Dwgs.User"}, {"x1", 1}, {"y1", 1}, {"x2", 9}, {"y2", 4}});
        callExpectingToolError(server, "drawing_add", {{"kind", "line"}, {"layer", "F.Cu"}, {"x1", 1}, {"y1", 1}, {"x2", 9}, {"y2", 4}});
        const json drawn = call(server, "drawing_list")["drawings"];
        REQUIRE(drawn.size() == 2);
        REQUIRE(drawn[0]["text"] == "REV A");
        REQUIRE(drawn[1]["layer"] == "Dwgs.User");
        // Where a text stands against its place is given and told back; a word that is none is refused.
        REQUIRE(!drawn[0].contains("align"));
        const json placed = call(server, "drawing_add", {{"kind", "text"}, {"text", "J1"}, {"x1", 5}, {"y1", 5}, {"align", "left"}, {"valign", "bottom"}, {"mirrored", true}});
        const json told = call(server, "drawing_list")["drawings"][placed["index"].get<std::size_t>()];
        REQUIRE(told["align"] == "left");
        REQUIRE(told["valign"] == "bottom");
        REQUIRE(told["mirrored"] == true);
        callExpectingParamError(server, "drawing_add", {{"kind", "text"}, {"text", "J2"}, {"x1", 5}, {"y1", 5}, {"valign", "upwards"}});
        call(server, "drawing_remove", {{"index", placed["index"]}});
        REQUIRE(call(server, "render_svg")["svg"].get<std::string>().find("<g id=\"drawings\"") != std::string::npos);
        REQUIRE(call(server, "drawing_remove", {{"index", 0}})["drawings"] == 1);
        REQUIRE(call(server, "drawing_remove", {{"index", 0}})["drawings"] == 0);
        // A dimension of 25 mm under the board: three lines, four strokes of the arrow heads and the number.
        const json measured = call(server, "drawing_dimension", {{"x1", 0}, {"y1", 0}, {"x2", 25}, {"y2", 0}, {"offset", -3}});
        REQUIRE(measured["length"] == "25.00");
        REQUIRE(measured["drawings"] == 8);
        const json parts = call(server, "drawing_list")["drawings"];
        REQUIRE(parts[7]["text"] == "25.00");
        REQUIRE(parts[7]["at"][1].get<double>() < -3);  // the number is beyond the line, away from the board
        callExpectingToolError(server, "drawing_dimension", {{"x1", 1}, {"y1", 1}, {"x2", 1}, {"y2", 1}});
        for (int i = 0; i < 8; ++i) call(server, "drawing_remove", {{"index", 0}});
    }

    // An opening cut through the board: copper keeps the edge clearance from it, a pour goes around it,
    // the factory gets it in the outline file.
    {
        call(server, "unroute", {{"locked", true}});
        const json openings = call(server, "cutout_add", {{"x", 12}, {"y", 9}, {"width", 4}, {"height", 2}});
        REQUIRE(openings.size() == 1);
        callExpectingToolError(server, "cutout_add", {{"x", -50}, {"y", 9}, {"width", 4}, {"height", 2}});
        const auto countOf = [&](const char* kind) {
            int n = 0;
            const json result = call(server, "drc_check");
            for (const json& violation : result["violations"]) n += violation["type"] == kind;
            return n;
        };
        const int before = countOf("edge_clearance");
        call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{11.9, 8.5}, {11.9, 11.5}}}, {"width", 0.2}});
        REQUIRE(countOf("edge_clearance") == before + 1);
        call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{13, 10}, {15, 10}}}, {"width", 0.2}});
        REQUIRE(countOf("outside_board") == 1);
        call(server, "unroute");
        const json fabricated = call(server, "export_fabrication", {{"folder", folder.file("cut-fab")}});
        std::string edge;
        for (const json& file : fabricated["files"]) {
            if (file.get<std::string>().find("Edge_Cuts") != std::string::npos) edge = file.get<std::string>();
        }
        std::ifstream cuts(folder.file("cut-fab") + "/" + edge);
        std::stringstream content;
        content << cuts.rdbuf();
        REQUIRE(content.str().find("X12000000Y9000000") != std::string::npos);
        REQUIRE(call(server, "render_svg")["svg"].get<std::string>().find("class=\"cutout\"") != std::string::npos);
        REQUIRE(call(server, "cutout_remove", {{"index", 0}}).empty());
    }

    // A locked track and a locked via stay when the board is unrouted, until that is asked for too.
    call(server, "track_add", {{"net", "SIG"}, {"layer", "F.Cu"}, {"points", {{15, 8}, {18, 8}}}, {"width", 0.2}, {"locked", true}});
    call(server, "via_add", {{"net", "SIG"}, {"x", 18}, {"y", 8}, {"locked", true}});
    REQUIRE(call(server, "unroute")["removed"] == 0);
    REQUIRE(call(server, "board_info")["tracks"] == 1);
    REQUIRE(call(server, "unroute", {{"locked", true}})["removed"] == 2);
}

TEST_CASE("Pin types are given to symbol_define and parts are numbered through the server") {
    Server server;
    call(server, "board_new", {{"name", "t"}, {"width", 20}, {"height", 20}});
    call(server, "symbol_define", {{"name", "REG"}, {"pins", {{{"number", "1"}, {"name", "IN"}, {"type", "power_in"}},
                                                           {{"number", "2"}, {"name", "OUT"}, {"side", "right"}, {"type", "power_out"}}}}});
    call(server, "sch_place", {{"symbol", "REG"}, {"x", 0}, {"y", 0}, {"reference", "U?"}});
    call(server, "sch_place", {{"symbol", "REG"}, {"x", 40}, {"y", 0}, {"reference", "U1"}});
    const json changed = call(server, "sch_annotate", json::object());
    REQUIRE(changed["changed"] == json{{"U?", "U2"}});

    // Each input pin stands alone on a named net with nothing to supply it.
    const json report = call(server, "sch_info");
    int unsupplied = 0;
    for (const json& problem : report["problems"]) {
        unsupplied += problem["type"] == "power_not_driven";
    }
    REQUIRE(unsupplied == 0);   // lone pins are reported as unconnected, not as unsupplied
}

TEST_CASE("A part of several units is defined and placed through the server") {
    Server server;
    call(server, "board_new", {{"name", "t"}, {"width", 20}, {"height", 20}});
    const json made = call(server, "symbol_define",
                           {{"name", "DUAL"},
                            {"pins", {{{"number", "1"}, {"name", "OUT"}, {"side", "right"}, {"unit", 1}}, {{"number", "2"}, {"name", "IN-"}, {"unit", 1}},
                                      {{"number", "3"}, {"name", "IN+"}, {"unit", 1}}, {{"number", "5"}, {"name", "IN+"}, {"unit", 2}},
                                      {{"number", "6"}, {"name", "IN-"}, {"unit", 2}}, {{"number", "7"}, {"name", "OUT"}, {"side", "right"}, {"unit", 2}},
                                      {{"number", "4"}, {"name", "V-"}, {"type", "power_in"}}, {{"number", "8"}, {"name", "V+"}, {"type", "power_in"}}}}});
    REQUIRE(made["units"] == 2);
    REQUIRE(made["pins"] == 8);
    call(server, "sch_place", {{"symbol", "DUAL"}, {"x", 0}, {"y", 0}, {"reference", "U1"}, {"unit", 1}});
    call(server, "sch_place", {{"symbol", "DUAL"}, {"x", 40}, {"y", 0}, {"reference", "U1"}, {"unit", 2}});
    const json info = call(server, "sch_info");
    REQUIRE(info["parts"].size() == 2);
    CHECK(info["parts"][0]["unit"] == 1);
    CHECK(info["parts"][1]["unit"] == 2);
    CHECK(info["parts"][1]["units"] == 2);
    CHECK(info["parts"][0]["reference"] == "U1");
    CHECK(info["parts"][1]["reference"] == "U1");
    // The check of the schematic takes them for one part: no doubled reference.
    for (const json& problem : info["problems"]) {
        CHECK(problem["type"] != "duplicate_reference");
    }
    // A pin is found on whichever unit holds it: names and open marks reach the second unit too.
    CHECK(call(server, "sch_connect", {{"net", "A"}, {"pins", {"U1.1", "U1.7"}}})["labels_added"] == 2);
    CHECK(call(server, "sch_no_connect", {{"pins", {"U1.5", "U1.3"}}})["marked"] == 2);
    CHECK(callExpectingToolError(server, "sch_connect", {{"net", "B"}, {"pins", {"U1.9"}}}).find("no pin") != std::string::npos);
    // The same unit twice under one reference is refused.
    CHECK(callExpectingToolError(server, "sch_place", {{"symbol", "DUAL"}, {"x", 80}, {"y", 0}, {"reference", "U1"}, {"unit", 2}}).find("already used") != std::string::npos);
    // A gap in the numbers of the units is told.
    const json bad = rpc(server, "tools/call", {{"name", "symbol_define"}, {"arguments", {{"name", "BAD"}, {"pins", {{{"number", "1"}, {"unit", 1}}, {{"number", "2"}, {"unit", 3}}}}}}});
    CHECK((bad.contains("error") || bad["result"].value("isError", false)));
}

TEST_CASE("The outline of the board comes from a DXF drawing through the server") {
    Server server;
    call(server, "board_new", {{"name", "t"}, {"width", 20}, {"height", 20}});
    const auto file = std::filesystem::temp_directory_path() / "ctrlboard-outline-test.dxf";
    {
        std::ofstream out(file);
        // An L-shaped board of lines in millimetres with a round hole, and a note on another layer.
        const double xs[] = {0, 40, 40, 20, 20, 0}, ys[] = {0, 0, 10, 10, 30, 30};
        out << "0\nSECTION\n2\nENTITIES\n";
        for (int i = 0; i < 6; ++i) {
            out << "0\nLINE\n8\nBOARD\n10\n" << xs[i] << "\n20\n" << ys[i] << "\n11\n" << xs[(i + 1) % 6] << "\n21\n" << ys[(i + 1) % 6] << "\n";
        }
        out << "0\nCIRCLE\n8\nBOARD\n10\n10\n20\n20\n40\n2\n0\nLINE\n8\nNOTE\n10\n50\n20\n0\n11\n60\n21\n0\n0\nENDSEC\n0\nEOF\n";
    }
    const json taken = call(server, "import_dxf", {{"path", file.string()}, {"layer", "BOARD"}});
    CHECK(taken["corners"] == 6);
    CHECK(taken["cutouts"] == 1);
    CHECK(taken["open_pieces"] == 0);
    CHECK(taken["layers"].size() == 2);
    // A layer without a closed shape is refused and the board keeps its outline.
    CHECK(callExpectingToolError(server, "import_dxf", {{"path", file.string()}, {"layer", "NOTE"}}).find("no closed shape") != std::string::npos);
    std::filesystem::remove(file);
}

TEST_CASE("A panel with marks and tooling holes is written through the server") {
    Server server;
    call(server, "board_new", {{"name", "small"}, {"width", 20}, {"height", 10}});
    const auto file = std::filesystem::temp_directory_path() / "ctrlboard-panel-test.ctrlboard";
    const json made = call(server, "board_panel", {{"path", file.string()}, {"columns", 3}, {"rows", 2}, {"fiducials", true}, {"tooling_hole", 3}});
    REQUIRE(made["boards"] == 6);
    const ctrlboard::core::Board panel = ctrlboard::io::loadBoard(file.string());
    int marks = 0, holes = 0;
    for (const ctrlboard::core::Footprint& part : panel.footprints) {
        marks += part.reference.rfind("FID", 0) == 0;
        holes += part.reference.rfind("PH", 0) == 0;
    }
    REQUIRE(marks == 3);
    REQUIRE(holes == 4);
    // The board of the session is as it was; rails too narrow for the hole are refused with the reason.
    REQUIRE(call(server, "footprint_list")["footprints"].empty());
    REQUIRE(callExpectingToolError(server, "board_panel", {{"path", file.string()}, {"columns", 3}, {"rail", 4}, {"tooling_hole", 3}}).find("rails") != std::string::npos);
    // With tabs: a slot of 2 mm round every board, a tab on each edge, the holes along the board edges.
    const json tabbed = call(server, "board_panel", {{"path", file.string()}, {"columns", 3}, {"rows", 2}, {"parting", "tabs"}});
    REQUIRE(tabbed["width"] == 78.0);
    REQUIRE(tabbed["tabs"] == 17);
    REQUIRE(tabbed["bites"] == 24 * 7);
    REQUIRE(tabbed["tabs_on_copper"] == 0);
    REQUIRE(ctrlboard::io::loadBoard(file.string()).cutouts.size() == 12);
    REQUIRE(callExpectingToolError(server, "board_panel", {{"path", file.string()}, {"parting", "tabs"}, {"gap", 0.5}}).find("slot") != std::string::npos);
    REQUIRE(rpc(server, "tools/call", {{"name", "board_panel"}, {"arguments", {{"path", file.string()}, {"parting", "laser"}}}})["error"]["code"] == -32602);
    std::filesystem::remove(file);
}

TEST_CASE("A polygon is drawn on a sheet through the server") {
    Server server;
    call(server, "board_new", {{"name", "t"}, {"width", 20}, {"height", 20}});
    // By its corners; two corners are no shape.
    REQUIRE(call(server, "sch_draw", {{"kind", "polygon"}, {"points", {{50.8, 40.64}, {60.96, 40.64}, {55.88, 48.26}}}, {"filled", true}})["drawings"] == 1);
    callExpectingToolError(server, "sch_draw", {{"kind", "polygon"}, {"points", {{1, 1}, {2, 2}}}});
    callExpectingToolError(server, "sch_draw", {{"kind", "polygon"}, {"points", {{1, 1}, {2, 2}, "three"}}});
    const std::string drawn = call(server, "render_schematic_svg")["svg"].get<std::string>();
    REQUIRE(drawn.find("<polygon") != std::string::npos);
}

TEST_CASE("The losses of a transistor of the schematic come from the values in its fields") {
    Server server;
    call(server, "board_new", {{"name", "t"}, {"width", 20}, {"height", 20}});
    call(server, "sch_place", {{"symbol", "R"}, {"x", 25.4}, {"y", 50.8}, {"value", "EPC2045"}});
    // The datasheet values of EPC2045 as the library writes them.
    call(server, "sch_update", {{"reference", "R1"}, {"fields", {{"mpn", "EPC2045"}, {"RDS(on) max", "7 mOhm at VGS 5 V"}, {"QG", "6 nC"}, {"QGS", "1.9 nC"},
                                                                 {"QGD", "0.8 nC"}, {"QOSS", "25 nC"}, {"RthJC", "1.414 K/W"}, {"Voltage", "100 V"},
                                                                 {"Thermal Foster JC", "1.08,0.00374; 0.238,0.00304; 0.0935,0.000444"}}}});
    const json result = call(server, "transistor_losses", {{"reference", "R1"}, {"bus_voltage", 48}, {"current", 10}, {"duty", 0.5}, {"frequency", 500000}});
    REQUIRE(result["part"] == "EPC2045");
    // Switching: (QGS/2 + QGD) / ((5 - 2.5) V / 2 ohm) = 1.4 ns each way; 0.5 * 48 V * 10 A * 1.4 ns * 500 kHz = 0.168 W.
    REQUIRE(result["switching_ns"]["turn_on"].get<double>() == Catch::Approx(1.4).margin(0.01));
    REQUIRE(result["losses_w"]["turn_on"].get<double>() == Catch::Approx(0.168).margin(0.001));
    REQUIRE(result["losses_w"]["output_charge"].get<double>() == Catch::Approx(0.3).margin(0.001));
    REQUIRE(result["gate_drive_w"].get<double>() == Catch::Approx(0.015).margin(0.001));
    REQUIRE(result["settles"] == true);
    // The junction is the air plus the losses through RthJC and the 20 K/W to the air, with RDS(on) as warm as it.
    const double total = result["losses_w"]["total"].get<double>();
    REQUIRE(result["junction_c"].get<double>() == Catch::Approx(25 + total * 21.414).margin(0.1));
    REQUIRE(result["rds_on_hot_mohm"].get<double>() == Catch::Approx(7 * (1 + 0.005 * (result["junction_c"].get<double>() - 25))).margin(0.02));
    REQUIRE(result["heating"].size() == 10);  // a point a decade, 1 us to 1000 s
    REQUIRE_FALSE(result.contains("missing_fields"));
    // As the synchronous switch: no switching losses, the dead time instead (2 V * 10 A * 2 * 10 ns * 500 kHz).
    const json soft = call(server, "transistor_losses", {{"reference", "R1"}, {"hard_switched", false}});
    REQUIRE(soft["losses_w"]["turn_on"].get<double>() == 0);
    REQUIRE(soft["losses_w"]["dead_time"].get<double>() == Catch::Approx(0.2).margin(0.001));
    // Too much for the cooling: it does not settle.
    REQUIRE(call(server, "transistor_losses", {{"reference", "R1"}, {"current", 100}, {"rth_case_ambient", 200}})["settles"] == false);
    // Values given without a part; those missing are named.
    const json given = call(server, "transistor_losses", {{"fields", {{"RDS(on) max", "10 mOhm"}}}, {"bus_voltage", 90}, {"current", 1}});
    REQUIRE(given["missing_fields"].size() == 5);
    callExpectingToolError(server, "transistor_losses", {{"reference", "Q9"}});
}

TEST_CASE("The losses of the IGBTs of a three-phase inverter come from the values in the fields of a part") {
    Server server;
    call(server, "board_new", {{"name", "t"}, {"width", 20}, {"height", 20}});
    call(server, "sch_place", {{"symbol", "R"}, {"x", 25.4}, {"y", 50.8}, {"value", "IPM"}});
    call(server, "sch_update", {{"reference", "R1"}, {"fields", {{"mpn", "TEST-IPM"}, {"VCE(sat)", "1.65 V at 15 A"}, {"VCE0", "0.8 V"},
                                                                 {"VF", "1.7 V at 15 A"}, {"VF0", "0.9 V"}, {"Eon", "0.4 mJ at 300 V, 15 A"},
                                                                 {"Eoff", "0.5 mJ at 300 V, 15 A"}, {"Err", "0.2 mJ at 300 V, 15 A"},
                                                                 {"RthJC", "2 K/W"}, {"RthJC diode", "3 K/W"}, {"Voltage", "600 V"}, {"Current", "15 A"}}}});
    const json result = call(server, "inverter_losses", {{"reference", "R1"}});
    REQUIRE(result["part"] == "TEST-IPM");
    // f/pi (Eon + Eoff) at 14.14 A peak against the 15 A of the datasheet: 2.70 W.
    REQUIRE(result["per_switch_w"]["igbt_switching"].get<double>() == Catch::Approx(2.701).margin(0.002));
    REQUIRE(result["total_w"].get<double>() == Catch::Approx(67.2).margin(0.05));
    REQUIRE(result["igbt_junction_c"].get<double>() == Catch::Approx(92.2).margin(0.1));
    REQUIRE(result["settles"] == true);
    REQUIRE_FALSE(result.contains("missing_fields"));
    REQUIRE_FALSE(result.contains("warning_current"));
    // 20 A RMS peaks at 28 A, above the 15 A of the part.
    REQUIRE(call(server, "inverter_losses", {{"reference", "R1"}, {"current", 20}}).contains("warning_current"));
    const json given = call(server, "inverter_losses", {{"fields", {{"VCE(sat)", "2 V at 10 A"}}}});
    REQUIRE(given["missing_fields"].size() >= 4);
    callExpectingToolError(server, "inverter_losses", {{"reference", "Q9"}});
}

TEST_CASE("Library files are read several at once and added in the order of their paths") {
    namespace fs = std::filesystem;
    using namespace ctrlboard;
    TempFolder folder;
    fs::create_directories(fs::path(folder.path) / "b");
    // Twelve files, more than there are threads; the later ones by path are the smaller ones, so the
    // threads finish them first: still the part of the last file by path wins, as when read one by one.
    for (int i = 0; i < 12; ++i) {
        std::vector<core::Footprint> footprints;
        std::vector<core::SymbolDef> symbols;
        core::Footprint shared = core::basicFootprints().at("R_0603");
        shared.name = "Shared";
        shared.value = "from " + std::to_string(i);
        footprints.push_back(shared);
        for (int k = 0; k < (12 - i) * 40; ++k) {   // the earlier files are the bigger ones
            core::Footprint own = shared;
            own.name = "Part_" + std::to_string(i) + "_" + std::to_string(k);
            footprints.push_back(own);
        }
        core::SymbolDef symbol = core::basicSymbols().at("R");
        symbol.name = "SharedSymbol";
        symbol.value = std::to_string(i);
        symbols.push_back(symbol);
        char name[32];
        std::snprintf(name, sizeof name, "lib%02d.ctrllib", i);
        const fs::path where = i >= 10 ? fs::path(folder.path) / "b" / name : fs::path(folder.path) / name;
        io::writeTextFile(where.string(), io::writeLibrary(footprints, symbols, false));
    }
    // One damaged file does not stop the others.
    io::writeTextFile((fs::path(folder.path) / "lib05x.ctrllib").string(), "{ damaged");

    mcp::Session session;
    session.library.clear();
    session.symbols.clear();
    REQUIRE(session.loadLibraries(folder.path.string()) == 12);
    // Paths sort part by part: b/lib10 and b/lib11 come before lib00, so lib09 is the last and wins.
    REQUIRE(session.library.at("Shared").value == "from 9");
    REQUIRE(session.footprintLibrary.at("Shared") == "lib09");
    REQUIRE(session.symbols.at("SharedSymbol").value == "9");
    REQUIRE(session.library.count("Part_0_479") == 1);
    REQUIRE(session.footprintLibrary.at("Part_0_479") == "lib00");
    REQUIRE(session.library.size() == 1 + 40 * (12 + 11 + 10 + 9 + 8 + 7 + 6 + 5 + 4 + 3 + 2 + 1));
}

TEST_CASE("An agent puts thermal vias into the pad under a QFN and lets the router fan ball grids out") {
    ctrlboard::mcp::Session session;
    Server server(session);
    call(server, "board_new", {{"width", 30}, {"height", 20}});
    call(server, "footprint_place", {{"footprint", "QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm"}, {"reference", "U1"}, {"x", 15}, {"y", 10}});
    ctrlboard::core::Footprint& qfn = session.board.footprints.back();
    const int gnd = session.board.addNet("GND");
    for (ctrlboard::core::Pad& pad : qfn.pads) {
        if (pad.name == "33") pad.net = gnd;
    }
    const json done = call(server, "fanout", {{"reference", "U1"}, {"thermal_vias", true}, {"thermal_pitch", 1.2}, {"via_diameter", 0.5}, {"via_drill", 0.25}});
    REQUIRE(done["thermal_vias"].get<int>() == 9);   // 3 x 3 at 1.2 mm: the outer ones 1.2 + 0.25 mm from the middle, inside 1.725
    REQUIRE(done["vias_added"].get<int>() == 9);
    for (const ctrlboard::core::Via& via : session.board.vias) REQUIRE(via.net == gnd);
    // Micro vias on a board of two layers: refused with the reason, nothing laid.
    const json micro = call(server, "fanout", {{"reference", "U1"}, {"micro_vias", true}, {"via_in_pad", true}});
    REQUIRE(micro["vias_added"].get<int>() == 0);
    REQUIRE(micro["notes"].dump().find("more than two layers") != std::string::npos);
    // The router reports what its fan-out did (here: no ball grid, nothing).
    const json routed = call(server, "autoroute", {{"fanout", true}});
    REQUIRE(!routed.contains("fanout_notes"));
}

TEST_CASE("An agent keeps supplier offers with the board and prices it for a batch, quantity discounts included") {
    ctrlboard::mcp::Session session;
    Server server(session);
    call(server, "board_new", {{"width", 30}, {"height", 20}});
    for (int i = 1; i <= 4; ++i) {
        call(server, "footprint_place", {{"footprint", "R_0603"}, {"reference", "R" + std::to_string(i)}, {"x", 5 + i * 3}, {"y", 10}});
        session.board.footprints.back().value = "10k";
        session.board.footprints.back().fields["mpn"] = "RC0603FR-0710KL";
    }
    const json kept = call(server, "offers_set", {{"offers", json::array({{{"mpn", "RC0603FR-0710KL"}, {"supplier", "Mouser"}, {"sku", "603-RC0603FR-0710KL"},
                                                                          {"stock", 50000}, {"breaks", json::array({json::array({1, 0.09}), json::array({100, 0.008})})}}})}});
    REQUIRE(kept["offers_kept"].get<int>() == 1);
    call(server, "offers_set", {{"csv", "Supplier,SKU,MPN,Currency,Qty 1,Price 1,Qty 2,Price 2\nTME,RC0603-10K,RC0603FR-0710KL,EUR,1,0.05,1000,0.004\n"}});
    REQUIRE(session.board.offers.size() == 2);
    // 20 boards: 80 pieces. Mouser: 80 x 0.09 = 7.20, or 100 x 0.008 = 0.80. TME: 80 x 0.05 = 4.00, or 1000 x 0.004 = 4.00.
    const json cost = call(server, "bom_cost", {{"boards", 20}});
    REQUIRE(cost["lines"].size() == 1);
    CHECK(cost["lines"][0]["supplier"] == "Mouser");
    CHECK(cost["lines"][0]["bought"] == 100);
    CHECK(cost["lines"][0]["more_for_less"] == true);
    CHECK(cost["total"].get<double>() == Catch::Approx(0.80));
    CHECK(cost["per_board"].get<double>() == Catch::Approx(0.04));
    // Kept in the file, offered back as a table.
    REQUIRE(ctrlboard::io::readBoard(ctrlboard::io::writeBoard(session.board)).offers.size() == 2);
    CHECK(call(server, "offers_list", {{"format", "csv"}})["csv"].get<std::string>().find("TME,RC0603-10K,RC0603FR-0710KL") != std::string::npos);
    // A break that is not a pair is refused.
    const json bad = rpc(server, "tools/call", {{"name", "offers_set"}, {"arguments", {{"offers", json::array({{{"mpn", "X"}, {"breaks", json::array({5})}}})}}}});
    CHECK(bad["error"]["code"] == -32602);
    CHECK(bad["error"]["message"].get<std::string>().find("[quantity, unit price]") != std::string::npos);
}

TEST_CASE("A pour is named, given its own clearance, priority and hatching, and changed through the server") {
    Server server;
    TempFolder folder;
    setUp(server, folder);
    json zones = call(server, "zone_add", {{"net", "GND"}, {"layer", "B.Cu"}, {"name", "GND back"}, {"priority", 2}, {"clearance", 0.5},
                                           {"hatched", true}, {"hatch_width", 0.4}, {"hatch_gap", 0.8}, {"hatch_angle", 45}, {"edge_clearance", 1}, {"keep_islands", true}});
    REQUIRE(zones.size() == 1);
    CHECK(zones[0]["name"] == "GND back");
    CHECK(zones[0]["priority"] == 2);
    CHECK(zones[0]["clearance"].get<double>() == 0.5);
    CHECK(zones[0]["hatched"]["gap"].get<double>() == 0.8);
    CHECK(zones[0]["hatched"]["angle"].get<double>() == 45);
    CHECK(zones[0]["edge_clearance"].get<double>() == 1);
    CHECK(zones[0]["keep_islands"] == true);
    // Changed: solid again, an outline of its own, another net; then the whole board again.
    zones = call(server, "zone_set", {{"index", 0}, {"hatched", false}, {"outline", {{2, 2}, {20, 2}, {20, 15}}}, {"net", "VCC"}});
    CHECK(!zones[0].contains("hatched"));
    CHECK(zones[0]["outline"].size() == 3);
    CHECK(zones[0]["net"] == "VCC");
    CHECK(zones[0]["name"] == "GND back");   // what was not given stays
    zones = call(server, "zone_set", {{"index", 0}, {"whole_board", true}, {"layer", "F.Cu"}});
    CHECK(zones[0]["outline"].empty());
    CHECK(zones[0]["layer"] == "F.Cu");
    CHECK(callExpectingToolError(server, "zone_set", {{"index", 3}}).find("no zone") != std::string::npos);
    CHECK(rpc(server, "tools/call", {{"name", "zone_set"}, {"arguments", {{"index", 0}, {"priority", 1.5}}}})["error"]["code"] == -32602);
}

TEST_CASE("Arguments are checked against the declared schema before a tool runs", "[mcp]") {
    Server server;
    call(server, "board_new", {{"name", "a"}, {"width", 50}, {"height", 40}});
    const std::string before = call(server, "board_info").dump();
    using Catch::Matchers::ContainsSubstring;
    // The kind, at the top and inside.
    CHECK_THAT(callExpectingParamError(server, "board_new", {{"name", 5}, {"width", 50}, {"height", 40}}), ContainsSubstring("'name' must be a string, not a whole number"));
    CHECK_THAT(callExpectingParamError(server, "board_new", {{"name", "b"}, {"width", "50"}, {"height", 40}}), ContainsSubstring("'width' must be a number"));
    CHECK_THAT(callExpectingParamError(server, "sch_find", {{"text", "x"}, {"in", {"values", 3}}}), ContainsSubstring("'in[1]'"));
    CHECK_THAT(callExpectingParamError(server, "sch_find", {{"text", "x"}, {"whole", "yes"}}), ContainsSubstring("true or false"));
    CHECK_THAT(callExpectingParamError(server, "footprint_define", {{"name", "X"}, {"pads", {{{"name", "1"}, {"x", 0}, {"y", 0}, {"width", 1}}}}}), ContainsSubstring("'pads[0]' needs 'height'"));
    // One that is needed.
    CHECK_THAT(callExpectingParamError(server, "board_new", {{"name", "b"}}), ContainsSubstring("is required"));
    // null stands for not given; for one that is needed that is not enough.
    CHECK_THAT(callExpectingParamError(server, "board_new", {{"name", "b"}, {"width", nullptr}, {"height", 40}}), ContainsSubstring("is required"));
    call(server, "sch_find", {{"text", "x"}, {"whole", nullptr}});
    // Nothing of all this touched the board.
    CHECK(call(server, "board_info").dump() == before);
}

TEST_CASE("A length that cannot be is refused, not held to the largest there may be", "[mcp]") {
    Server server;
    call(server, "board_new", {{"name", "a"}, {"width", 50}, {"height", 40}});
    using Catch::Matchers::ContainsSubstring;
    for (const double wrong : {1e6, -1e6, 1e18, 1e300, 1.7976931348623157e308}) {
        CAPTURE(wrong);
        CHECK_THAT(callExpectingParamError(server, "board_new", {{"name", "b"}, {"width", std::abs(wrong)}, {"height", 40}}), ContainsSubstring("too far"));
        CHECK_THAT(callExpectingParamError(server, "drawing_add", {{"kind", "line"}, {"x1", wrong}, {"y1", 0}, {"x2", 1}, {"y2", 1}}), ContainsSubstring("too far"));
        CHECK_THAT(callExpectingParamError(server, "cutout_add", {{"outline", {{0, 0}, {wrong, 0}, {1, 1}}}}), ContainsSubstring("too far"));
    }
    // JSON knows no such numbers; the text that would be one is no JSON.
    for (const std::string wrong : {"NaN", "Infinity", "-Infinity", "1e999"}) {
        CAPTURE(wrong);
        const json response = json::parse(server.handleMessage(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"board_new","arguments":{"name":"b","width":)" + wrong + R"(,"height":4}}})"));
        CHECK(response["error"]["code"] == -32700);
    }
    const json kept = call(server, "board_info");
    CHECK(kept["name"] == "a");
    CHECK(kept["cutouts"].empty());
}

TEST_CASE("Whatever the message, the server answers and goes on", "[mcp]") {
    Server server;
    const auto code = [&](const std::string& message) { return json::parse(server.handleMessage(message))["error"]["code"].get<int>(); };
    bool unreadable = false;
    server.handleMessage("{\"jsonrpc\":", &unreadable);
    CHECK(unreadable);
    server.handleMessage(R"({"jsonrpc":"2.0","id":1,"method":"ping"})", &unreadable);
    CHECK_FALSE(unreadable);
    CHECK(code("") == -32700);
    CHECK(code("{") == -32700);
    CHECK(code("\xff\xfe") == -32700);
    for (const char* wrong : {"5", "\"x\"", "null", "[]", "{}", R"({"jsonrpc":2.0,"id":1,"method":"ping"})", R"({"jsonrpc":{},"id":1,"method":"ping"})", R"({"jsonrpc":"2.0","id":1})",
                              R"({"jsonrpc":"2.0","id":1,"method":5})", R"({"jsonrpc":"2.0","id":{"a":1},"method":"ping"})", R"({"jsonrpc":"2.0","id":[1],"method":"ping"})"}) {
        CAPTURE(wrong);
        CHECK(code(wrong) == -32600);
    }
    CHECK(code(R"({"jsonrpc":"2.0","id":1,"method":"nothing"})") == -32601);
    CHECK(code(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":[]})") == -32602);
    CHECK(code(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"board_info","arguments":[1]}})") == -32602);
    // Deeper than any call: copying or writing it would use up the stack.
    const std::string deep = std::string(3'000'000, '[') + std::string(3'000'000, ']');
    CHECK(code(deep) == -32600);
    const std::string deepArguments = R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"board_info","arguments":{"a":)" + deep + "}}}";
    CHECK(code(deepArguments) == -32600);
    // Brackets within a text are no depth.
    const json bracketed = {{"jsonrpc", "2.0"}, {"id", "a"}, {"method", "ping"}, {"params", {{"x", std::string(500, '[')}}}};
    CHECK(json::parse(server.handleMessage(bracketed.dump()))["id"] == "a");
    // Several at once: each has its answer, a notification none, what is no message is said to be none.
    const json batch = json::parse(server.handleMessage(R"([{"jsonrpc":"2.0","id":1,"method":"ping"},7,{"jsonrpc":"2.0","method":"notifications/initialized"},{"jsonrpc":"2.0","id":2,"method":"nothing"}])"));
    REQUIRE(batch.size() == 3);
    CHECK(batch[0]["result"] == json::object());
    CHECK(batch[1]["error"]["code"] == -32600);
    CHECK(batch[2]["error"]["code"] == -32601);
    CHECK(server.handleMessage(R"([{"jsonrpc":"2.0","method":"notifications/initialized"}])").empty());
    std::string many = "[1";
    for (int i = 0; i < 1000; ++i) many += ",1";
    CHECK(code(many + "]") == -32600);
    call(server, "board_new", {{"name", "a"}, {"width", 50}, {"height", 40}});
}

// Every tool with arguments of every wrong kind and of extreme size: refused or done, never a crash, and never
// an error of the server itself.
TEST_CASE("Every tool answers to extreme arguments", "[mcp]") {
    Server server;
    const json tools = rpc(server, "tools/list")["result"]["tools"];
    const std::vector<json> values = {json::array(), json::object(), "", "x", true, -1, 0, 2147483648LL, -9223372036854775807LL - 1, 1e300, -1e300, json::array({json::array({1e300, 0})}), std::string(5000, 'x')};
    TempFolder folder;
    int answered = 0;
    for (const json& tool : tools) {
        const std::string name = tool["name"].get<std::string>();
        if (name == "simulate_monte_carlo") continue;   // thousands of runs are what it is for
        INFO(name);
        for (const json& value : values) {
            if (answered % 40 == 0) call(server, "board_new", {{"name", "a"}, {"width", 50}, {"height", 40}});
            json args = json::object();
            for (const auto& [key, schema] : tool["inputSchema"]["properties"].items()) {
                // Nothing is written to where a tool would by chance be let.
                const bool file = key.find("path") != std::string::npos || key.find("folder") != std::string::npos || key.find("file") != std::string::npos || key == "output";
                args[key] = file && value.is_string() ? json((folder.path / "none" / "x").string()) : value;
            }
            const json response = rpc(server, "tools/call", {{"name", name}, {"arguments", args}});
            CAPTURE(value.dump().substr(0, 80));
            REQUIRE((response.contains("result") || response["error"]["code"] == -32602));
            ++answered;
        }
    }
    CHECK(answered > 1500);
}
