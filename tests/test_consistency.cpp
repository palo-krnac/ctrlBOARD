// The schematic, the board, what goes between them, and undo and redo: whatever an agent does in whatever order.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "ctrlboard/core/Checked.h"
#include "ctrlboard/core/Copper.h"
#include "ctrlboard/core/Schematic.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/KicadImport.h"
#include "ctrlboard/mcp/Server.h"
#include "ctrlboard/mcp/Session.h"

using namespace ctrlboard;
using nlohmann::json;

namespace {

// An agent that does things at random, most of them possible, some not.
class Agent {
public:
    Agent(mcp::Session& session, unsigned seed) : m_session(session), m_server(session), m_random(seed) {}

    // Whether it was done. `text` is what came back.
    bool call(const std::string& tool, const json& args, json* result = nullptr) {
        const json request = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", tool}, {"arguments", args}}}};
        const json answer = json::parse(m_server.handleMessage(request.dump()));
        last = tool + " " + args.dump() + " -> " + answer.dump().substr(0, 400);
        if (answer.contains("error")) {
            INFO(last);
            REQUIRE(answer["error"]["code"] == -32602);
            return false;
        }
        if (result) *result = answer["result"]["structuredContent"];
        return !answer["result"]["isError"].get<bool>();
    }
    int any(int low, int high) { return std::uniform_int_distribution<int>(low, high)(m_random); }
    template <typename T>
    T one(const std::vector<T>& of) { return of[static_cast<std::size_t>(any(0, static_cast<int>(of.size()) - 1))]; }

    double grid(int most) { return 2.54 * any(0, most); }
    json point() { return {grid(24), grid(18)}; }
    std::string netName() { return one<std::string>({"A", "B", "GND", "VCC", "D[0..3]", "D0", "D1", "~{RST}"}); }
    std::string partName() {
        std::vector<std::string> names{"R99"};
        const std::function<void(const core::Schematic&)> look = [&](const core::Schematic& sheet) {
            for (const core::SchSymbol& symbol : sheet.symbols) {
                if (!symbol.symbol.power) names.push_back(symbol.reference);
            }
            for (const core::Schematic& child : sheet.children) look(child);
        };
        look(m_session.board.schematic);
        return one(names);
    }
    std::string footprintName() {
        std::vector<std::string> names{"R99"};
        for (const core::Footprint& footprint : m_session.board.footprints) names.push_back(footprint.reference);
        return one(names);
    }
    std::string sheetName() { return one<std::string>({"power", "usb", "leds", "power2"}); }
    std::string sheetPath() {
        std::vector<std::string> names{"", "nowhere"};
        for (const std::vector<int>& path : core::sheetPaths(m_session.board.schematic)) names.push_back(core::sheetPathName(m_session.board.schematic, path));
        return one(names);
    }

    // One edit, or a try at one.
    bool step() {
        switch (any(0, 38)) {
        case 0: case 1: case 2: case 3: {
            json args = {{"symbol", one<std::string>({"R", "C", "LED", "GND", "VCC", "R"})}, {"x", grid(24)}, {"y", grid(18)}, {"rotation", 90 * any(0, 3)}};
            if (any(0, 1)) args["footprint"] = one<std::string>({"R_0603", "C_0402", "LED_0603", "NONE_SUCH"});
            if (any(0, 3) == 0) args["mirror"] = true;
            if (any(0, 5) == 0) args["reference"] = "R" + std::to_string(any(1, 6));
            if (any(0, 3) == 0) args["fields"] = {{"mpn", "X" + std::to_string(any(1, 3))}};
            return call("sch_place", args);
        }
        case 4: case 5: case 6: case 7: return call("sch_wire", {{"points", {point(), point()}}, {"bus", any(0, 9) == 0}});
        case 8: case 9: return call("sch_label", {{"net", netName()}, {"x", grid(24)}, {"y", grid(18)}, {"kind", one<std::string>({"plain", "global", "hierarchical"})}});
        case 10: {
            json args = {{"reference", partName()}, {"x", grid(24)}, {"y", grid(18)}};
            if (any(0, 2) == 0) args["value"] = one<std::string>({"10k", "4k7", ""});
            if (any(0, 3) == 0) args["new_reference"] = "R" + std::to_string(any(1, 9));
            if (any(0, 3) == 0) args["footprint"] = one<std::string>({"R_0402", "R_0603", ""});
            if (any(0, 3) == 0) args["do_not_place"] = any(0, 1) == 1;
            return call("sch_update", args);
        }
        case 11: return call("sch_remove", {{"reference", partName()}});
        case 12: case 13: case 34: case 35: case 36: case 37: case 38: return call("sch_connect", {{"net", netName()}, {"pins", {partName() + one<std::string>({".1", ".2"}), partName() + one<std::string>({".1", ".2"})}}});
        case 14: return call("sch_erase", {{one<std::string>({"wires", "labels"}), {any(0, 5)}}});
        case 15: return call("sch_annotate", {{"all", any(0, 1) == 1}});
        case 16: {
            json args = {{"name", sheetName()}, {"x", grid(24)}, {"y", grid(18)}, {"pins", {{{"name", netName()}}, {{"name", "OUT"}, {"side", "right"}}}}};
            if (any(0, 2) == 0) args["repeats"] = sheetName();
            return call("sch_sheet_add", args);
        }
        case 17: case 18: call("sch_sheet_enter", {{"sheet", sheetPath()}}); return false;
        case 19: return call("sch_sheet_rename", {{"name", sheetName()}, {"new_name", sheetName()}});
        case 20: return call("sch_sheet_sync", {{"name", sheetName()}});
        case 21: return any(0, 2) == 0 && call("sch_sheet_remove", {{"name", sheetName()}});
        case 22: return call("sch_no_connect", {{"pins", {partName() + ".1"}}});
        case 23: return call("sch_find", {{"text", one<std::string>({"R", "A", "10k"})}, {"replace", one<std::string>({"Q", "B", ""})}});
        case 24: return call("sch_bus_alias", {{"name", "BUS"}, {"members", one<std::string>({"D0 D1", "A B", ""})}});
        case 25: case 26: return call("sch_to_board", json::object());
        case 27: return call("board_to_sch", json::object());
        case 28: {
            json args = {{"reference", footprintName()}, {"x", any(2, 45)}, {"y", any(2, 35)}, {"rotation", 90 * any(0, 3)}};
            if (any(0, 2) == 0) args["value"] = "board" + std::to_string(any(0, 2));
            if (any(0, 4) == 0) args["side"] = one<std::string>({"front", "back"});
            return call("footprint_update", args);
        }
        case 29: return call("footprint_remove", {{"reference", footprintName()}});
        case 30: return call("track_add", {{"net", netName()}, {"layer", one<std::string>({"F.Cu", "B.Cu", "In9.Cu"})}, {"points", {{any(1, 48), any(1, 38)}, {any(1, 48), any(1, 38)}}}});
        case 31: return call("via_add", {{"net", netName()}, {"x", any(1, 48)}, {"y", any(1, 38)}});
        case 32: return any(0, 3) == 0 ? call("zone_add", {{"net", netName()}, {"layer", "B.Cu"}}) : call("net_connect", {{"net", netName()}, {"pads", {footprintName() + ".1"}}});
        default: return call("variant_set", {{"name", "basic"}, {"not_placed", {footprintName()}}});
        }
    }

    std::string last;

private:
    mcp::Session& m_session;
    mcp::Server m_server;
    std::mt19937 m_random;
};

std::string state(const mcp::Session& session) { return io::writeBoard(session.board); }

// In words what is not the same in two files; empty when all is.
std::string changed(const std::string& before, const std::string& after) {
    if (before == after) return {};
    const json changes = json::diff(json::parse(before), json::parse(after));
    std::string text = changes.empty() ? "the same, written in another way" : "";
    for (std::size_t i = 0; i < changes.size() && i < 6; ++i) text += changes[i].dump().substr(0, 200) + "\n";
    return text;
}

}  // namespace

TEST_CASE("Whatever is done to a board and its schematic, undo and redo give back exactly what was, and nothing falls apart", "[consistency]") {
    const int rounds = std::getenv("ROUNDS") ? std::atoi(std::getenv("ROUNDS")) : 25;
    const int first = std::getenv("SEED") ? std::atoi(std::getenv("SEED")) : 1;
    int done = 0, refused = 0;
    for (int round = first; round < first + rounds; ++round) {
        mcp::Session session;
        Agent agent(session, static_cast<unsigned>(round));
        REQUIRE(agent.call("board_new", {{"name", "x"}, {"width", 50}, {"height", 40}}));
        for (int k = 0; k < 60; ++k) {
            const std::string before = state(session);
            const std::size_t steps = session.undoStack.size();
            const bool edited = agent.step();
            const std::string told = agent.last;
            INFO("round " << round << " step " << k << " " << told);
            const std::string after = state(session);
            if (!edited) {
                ++refused;
                REQUIRE(changed(before, after) == "");
                REQUIRE(session.undoStack.size() == steps);
                continue;
            }
            ++done;
            REQUIRE_NOTHROW(core::checkBoard(session.board));
            // The file says all there is to say.
            REQUIRE(changed(after, io::writeBoard(io::readBoard(after))) == "");
            REQUIRE(agent.call("undo", json::object()));
            REQUIRE(changed(before, state(session)) == "");
            REQUIRE(agent.call("redo", json::object()));
            REQUIRE(changed(after, state(session)) == "");
            // No two parts of one name on the board.
            std::set<std::string> names;
            for (const core::Footprint& footprint : session.board.footprints) REQUIRE(names.insert(footprint.reference).second);
        }
        // Back to the start and forth to the end, all at once.
        const std::string end = state(session);
        int back = 0;
        while (session.undoStack.size() > 0 && agent.call("undo", json::object())) ++back;
        for (int k = 0; k < back; ++k) REQUIRE(agent.call("redo", json::object()));
        REQUIRE(changed(end, state(session)) == "");
    }
    CHECK(done > rounds * 20);
    CHECK(refused > rounds);
}

TEST_CASE("After the board is brought in line with the schematic, both say the same", "[consistency]") {
    const int rounds = std::getenv("ROUNDS") ? std::atoi(std::getenv("ROUNDS")) : 25;
    const int first = std::getenv("SEED") ? std::atoi(std::getenv("SEED")) : 1;
    int joined = 0;
    for (int round = first; round < first + rounds; ++round) {
        mcp::Session session;
        Agent agent(session, 1000u + static_cast<unsigned>(round));
        REQUIRE(agent.call("board_new", {{"name", "x"}, {"width", 50}, {"height", 40}}));
        for (int k = 0; k < 60; ++k) {
            agent.step();
            if (k % 10 != 9) continue;
            json report;
            REQUIRE(agent.call("sch_to_board", json::object(), &report));
            INFO("round " << round << " step " << k << " " << report.dump());
            const io::Netlist netlist = io::schematicNetlist(session.board.schematic);
            std::map<std::pair<std::string, std::string>, std::string> wanted;
            for (const io::NetlistNet& net : netlist.nets) {
                for (const auto& pin : net.pins) {
                    CAPTURE(net.name, pin.first, pin.second);
                    const auto [had, fresh] = wanted.emplace(pin, net.name);
                    CHECK((fresh || had->second == net.name));   // a pin in two nets
                }
            }
            std::map<std::string, const io::NetlistComponent*> parts;
            for (const io::NetlistComponent& part : netlist.components) parts[part.reference] = &part;
            for (const core::Footprint& footprint : session.board.footprints) {
                const auto part = parts.find(footprint.reference);
                if (part == parts.end()) continue;
                CAPTURE(footprint.reference);
                CHECK(footprint.value == part->second->value);
                if (session.library.count(part->second->footprint)) CHECK(footprint.name == part->second->footprint);
                for (const core::Pad& pad : footprint.pads) {
                    const auto net = wanted.find({footprint.reference, pad.name});
                    const std::string has = pad.net > 0 ? session.board.nets[static_cast<std::size_t>(pad.net)].name : std::string();
                    CAPTURE(pad.name);
                    CHECK(has == (net == wanted.end() ? std::string() : net->second));
                    joined += !has.empty();
                }
            }
            // Once more changes nothing, there or back.
            const std::string same = state(session);
            REQUIRE(agent.call("sch_to_board", json::object()));
            CHECK(changed(same, state(session)) == "");
            REQUIRE(agent.call("board_to_sch", json::object(), &report));
            INFO(report.dump());
            // Only a part whose footprint in the schematic is none, or not in the library, gets the one it has on the board.
            const bool open = std::any_of(netlist.components.begin(), netlist.components.end(), [&](const io::NetlistComponent& part) {
                return !session.library.count(part.footprint) && session.board.findFootprint(part.reference) >= 0;
            });
            if (!open) CHECK(changed(same, state(session)) == "");
            const std::string settled = state(session);
            REQUIRE(agent.call("board_to_sch", json::object()));
            REQUIRE(agent.call("sch_to_board", json::object()));
            CHECK(changed(settled, state(session)) == "");
        }
    }
    CHECK(joined > rounds * 5);
}

namespace {

// Two resistors joined by the net MID, laid on the board with a track and a via on it.
struct Joined {
    mcp::Session session;
    Agent agent{session, 1};
    Joined() {
        REQUIRE(agent.call("board_new", {{"name", "x"}, {"width", 50}, {"height", 40}}));
        REQUIRE(agent.call("sch_place", {{"symbol", "R"}, {"reference", "R1"}, {"x", 25.4}, {"y", 25.4}, {"footprint", "R_0603"}, {"value", "1k"}}));
        REQUIRE(agent.call("sch_place", {{"symbol", "R"}, {"reference", "R2"}, {"x", 50.8}, {"y", 25.4}, {"footprint", "R_0603"}, {"value", "2k"}}));
        REQUIRE(agent.call("sch_connect", {{"net", "MID"}, {"pins", {"R1.2", "R2.1"}}}));
        REQUIRE(agent.call("sch_connect", {{"net", "IN"}, {"pins", {"R1.1"}}}));
        REQUIRE(agent.call("sch_to_board", json::object()));
        REQUIRE(agent.call("footprint_update", {{"reference", "R1"}, {"x", 10}, {"y", 20}}));
        REQUIRE(agent.call("footprint_update", {{"reference", "R2"}, {"x", 30}, {"y", 20}, {"rotation", 0}}));
        const auto at = [&](const char* part, const char* pad) {
            const core::Footprint& footprint = session.board.footprints[static_cast<std::size_t>(session.board.findFootprint(part))];
            for (const core::Pad& one : footprint.pads) {
                if (one.name == pad) return json{core::toMm(core::padPosition(footprint, one).x), core::toMm(core::padPosition(footprint, one).y)};
            }
            return json();
        };
        REQUIRE(agent.call("track_add", {{"net", "MID"}, {"layer", "F.Cu"}, {"points", {at("R1", "2"), {20, 20}, at("R2", "1")}}}));
        REQUIRE(agent.call("via_add", {{"net", "MID"}, {"x", 20}, {"y", 20}}));
        REQUIRE(agent.call("zone_add", {{"net", "MID"}, {"layer", "B.Cu"}}));
        REQUIRE(core::findAirwires(session.board).empty());
    }
    std::string net(int index) const { return session.board.nets[static_cast<std::size_t>(index)].name; }
};

}  // namespace

TEST_CASE("Tracks, vias and pours go with their pads when a net is called otherwise", "[consistency]") {
    Joined joined;
    core::Board& board = joined.session.board;
    board.nets[static_cast<std::size_t>(board.findNet("MID"))].trackWidth = core::fromMm(0.7);
    board.lengthGroups.push_back({"bus", {"MID", "IN"}});
    json report;
    REQUIRE(joined.agent.call("sch_find", {{"text", "MID"}, {"replace", "SENSE"}}));
    REQUIRE(joined.agent.call("sch_to_board", json::object(), &report));
    CHECK(report["copper_moved_to_new_nets"] == 3);
    for (const core::Track& track : board.tracks) CHECK(joined.net(track.net) == "SENSE");
    CHECK(joined.net(board.vias[0].net) == "SENSE");
    CHECK(joined.net(board.zones[0].net) == "SENSE");
    CHECK(core::findAirwires(board).empty());
    CHECK(board.nets[static_cast<std::size_t>(board.findNet("SENSE"))].trackWidth == core::fromMm(0.7));
    CHECK(board.lengthGroups[0].nets == std::vector<std::string>{"SENSE", "IN"});
    REQUIRE(joined.agent.call("undo", json::object()));
    CHECK(joined.net(board.tracks[0].net) == "MID");
}

TEST_CASE("Copper between pads that went to different nets stays, for the rule check to show", "[consistency]") {
    Joined joined;
    core::Board& board = joined.session.board;
    // R1.2 on another net now, R2.1 as it was: which end of the track is wrong only the user knows.
    REQUIRE(joined.agent.call("sch_erase", {{"all", true}}));
    REQUIRE(joined.agent.call("sch_connect", {{"net", "OTHER"}, {"pins", {"R1.2"}}}));
    REQUIRE(joined.agent.call("sch_connect", {{"net", "MID"}, {"pins", {"R2.1"}}}));
    json report;
    REQUIRE(joined.agent.call("sch_to_board", json::object(), &report));
    CHECK(report["copper_moved_to_new_nets"] == 0);
    for (const core::Track& track : board.tracks) CHECK(joined.net(track.net) == "MID");
}

TEST_CASE("A part with another footprint in the schematic gets it on the board, in the same place", "[consistency]") {
    Joined joined;
    core::Board& board = joined.session.board;
    REQUIRE(joined.agent.call("footprint_update", {{"reference", "R1"}, {"rotation", 90}, {"side", "back"}}));
    const core::Point place = board.footprints[static_cast<std::size_t>(board.findFootprint("R1"))].position;
    REQUIRE(joined.agent.call("sch_update", {{"reference", "R1"}, {"footprint", "R_0402"}, {"fields", {{"mpn", "X"}}}}));
    json report;
    REQUIRE(joined.agent.call("sch_to_board", json::object(), &report));
    CHECK(report["replaced_footprints"] == json::array({"R1: R_0603 -> R_0402"}));
    const core::Footprint& now = board.footprints[static_cast<std::size_t>(board.findFootprint("R1"))];
    CHECK(now.name == "R_0402");
    CHECK(now.position == place);
    CHECK(now.rotation == 90);
    CHECK(now.side == core::Side::Back);
    CHECK(now.value == "1k");
    CHECK(now.fields.at("mpn") == "X");
    CHECK(joined.net(now.pads[1].net) == "MID");
    // One the library does not have: said, and the part stays as it is.
    REQUIRE(joined.agent.call("sch_update", {{"reference", "R1"}, {"footprint", "NONE_SUCH"}}));
    REQUIRE(joined.agent.call("sch_to_board", json::object(), &report));
    CHECK(report["missing_footprints"].size() == 1);
    CHECK(board.footprints[static_cast<std::size_t>(board.findFootprint("R1"))].name == "R_0402");
}

TEST_CASE("What a footprint says of itself does not get into the schematic", "[consistency]") {
    Joined joined;
    core::Board& board = joined.session.board;
    REQUIRE(joined.agent.call("footprint_update", {{"reference", "R1"}, {"fields", {{"mpn", "NEW"}}}}));
    REQUIRE(joined.agent.call("board_to_sch", json::object()));
    for (const core::SchSymbol& symbol : board.schematic.symbols) {
        CHECK(symbol.fields.count("license") == 0);
        CHECK(symbol.fields.count("note") == 0);
        CHECK(symbol.fields.count("source") == 0);
        CHECK(symbol.fields.count("mpn") == (symbol.reference == "R1" ? 1u : 0u));
    }
}

TEST_CASE("A part called otherwise in the schematic keeps its place on the board", "[consistency]") {
    Joined joined;
    core::Board& board = joined.session.board;
    REQUIRE(joined.agent.call("variant_set", {{"name", "basic"}, {"not_placed", {"R1"}}, {"values", {{"R1", "5k"}}}}));
    const core::Point place = board.footprints[static_cast<std::size_t>(board.findFootprint("R1"))].position;
    REQUIRE(joined.agent.call("sch_update", {{"reference", "R1"}, {"new_reference", "R7"}}));
    json report;
    REQUIRE(joined.agent.call("sch_to_board", json::object(), &report));
    CHECK(report["added"].empty());
    CHECK(report["not_in_schematic"].empty());
    REQUIRE(board.findFootprint("R7") >= 0);
    CHECK(board.findFootprint("R1") < 0);
    CHECK(board.footprints[static_cast<std::size_t>(board.findFootprint("R7"))].position == place);
    CHECK(board.variants[0].notPlaced == std::set<std::string>{"R7"});
    CHECK(board.variants[0].values.at("R7") == "5k");
    CHECK(core::findAirwires(board).empty());
    // By find and replace too, but never two of one name.
    REQUIRE(joined.agent.call("sch_find", {{"text", "7"}, {"replace", "2"}, {"in", {"references"}}}));
    CHECK(board.findFootprint("R7") >= 0);
    REQUIRE(joined.agent.call("sch_find", {{"text", "7"}, {"replace", "8"}, {"in", {"references"}}}));
    CHECK(board.findFootprint("R8") >= 0);
}

TEST_CASE("Numbering the parts anew gives no two parts of the board one name", "[consistency]") {
    Joined joined;
    core::Board& board = joined.session.board;
    // R1 leaves the schematic and stays on the board; R2 is to become R1.
    const core::Point first = board.footprints[static_cast<std::size_t>(board.findFootprint("R1"))].position;
    const core::Point second = board.footprints[static_cast<std::size_t>(board.findFootprint("R2"))].position;
    REQUIRE(joined.agent.call("sch_remove", {{"reference", "R1"}}));
    REQUIRE(joined.agent.call("sch_annotate", {{"all", true}}));
    CHECK(board.footprints[static_cast<std::size_t>(board.findFootprint("R1"))].position == second);
    REQUIRE(board.footprints.size() == 2);
    for (const core::Footprint& footprint : board.footprints) CHECK((footprint.reference == "R1") == (footprint.position == second));
    CHECK_FALSE(first == second);
}

TEST_CASE("A field taken out of the schematic leaves the board, one set on the board stays", "[consistency]") {
    Joined joined;
    core::Board& board = joined.session.board;
    const auto fields = [&] { return board.footprints[static_cast<std::size_t>(board.findFootprint("R1"))].fields; };
    REQUIRE(joined.agent.call("sch_update", {{"reference", "R1"}, {"fields", {{"mpn", "OLD"}}}}));
    REQUIRE(joined.agent.call("sch_to_board", json::object()));
    REQUIRE(joined.agent.call("footprint_update", {{"reference", "R1"}, {"fields", {{"supplier", "Mine"}}}}));
    CHECK(fields().at("mpn") == "OLD");
    REQUIRE(joined.agent.call("sch_update", {{"reference", "R1"}, {"fields", {{"mpn", ""}}}}));
    // It holds when the board is saved and opened between.
    board = io::readBoard(io::writeBoard(board));
    REQUIRE(joined.agent.call("sch_to_board", json::object()));
    CHECK(fields().count("mpn") == 0);
    CHECK(fields().at("supplier") == "Mine");
}
