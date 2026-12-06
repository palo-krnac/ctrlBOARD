#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "ctrlboard/mcp/Server.h"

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
    REQUIRE(response.contains("result"));
    INFO(response["result"]["content"][0]["text"].get<std::string>());
    REQUIRE_FALSE(response["result"]["isError"].get<bool>());
    return response["result"]["structuredContent"];
}

std::string callExpectingToolError(Server& server, const std::string& tool, json args = json::object()) {
    const json response = rpc(server, "tools/call", {{"name", tool}, {"arguments", args}});
    REQUIRE(response.contains("result"));
    REQUIRE(response["result"]["isError"].get<bool>());
    return response["result"]["content"][0]["text"].get<std::string>();
}

// A folder for the files of one test, removed afterwards.
struct TempFolder {
    std::filesystem::path path;
    TempFolder() {
        path = std::filesystem::temp_directory_path() / "ctrlboard_test_mcp";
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
    for (const json& net : call(server, "board_info")["nets"]) {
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
    REQUIRE(bom.find("R1,10k,R_Demo,,,,,DNP") != std::string::npos);

    call(server, "export_placement", {{"path", folder.file("placement.csv")}});
    std::ifstream file(folder.file("placement.csv"));
    std::stringstream placement;
    placement << file.rdbuf();
    REQUIRE(placement.str().find("R4,,R_Demo,25,15,0,back") != std::string::npos);
    REQUIRE(placement.str().find("R1,") == std::string::npos);

    // The library goes to ctrlBOARD's own format and back.
    call(server, "library_save", {{"path", folder.file("demo.ctrllib")}});
    Server other;
    REQUIRE(call(other, "library_open", {{"path", folder.file("demo.ctrllib")}})["footprints"][0] == "R_Demo");
    REQUIRE(call(other, "library_list")["footprints"][0]["pads"].size() == 2);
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
    REQUIRE(fabrication["files"].size() == 13);
    for (const char* name : {"net_demo-F_Cu.gbr", "net_demo-PTH.drl", "net_demo-bom.csv", "net_demo-top.pos",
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
    for (const json& violation : call(server, "drc_check")["violations"]) {
        INFO(violation.dump());
        REQUIRE(violation["message"].get<std::string>().find("zone") == std::string::npos);
    }

    // A zone on a layer the board does not have, and a missing zone.
    callExpectingToolError(server, "zone_add", {{"net", "GND"}, {"layer", "In1.Cu"}});
    callExpectingToolError(server, "zone_remove", {{"index", 3}});
    REQUIRE(call(server, "zone_remove", {{"index", 0}}).empty());
    REQUIRE(call(server, "undo")["zones"].size() == 1);
}
