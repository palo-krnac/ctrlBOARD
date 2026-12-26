#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <tuple>

#include "ctrleda/core/BasicLibrary.h"
#include "ctrleda/core/Model3d.h"
#include "ctrleda/io/BoardFile.h"
#include "ctrleda/io/KicadImport.h"
#include "ctrleda/io/ModelFile.h"
#include "ctrleda/mcp/Session.h"
#include "ctrleda/io/Stl.h"
#include "ctrleda/io/View3d.h"
#include "ctrleda/step/Step.h"
#include "helpers.h"

using namespace ctrleda::core;
using namespace ctrleda;
using Catch::Approx;

namespace {

Board smallBoard() {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    const auto library = basicFootprints();
    Footprint r = library.at("R_0603");
    r.reference = "R1";
    r.position = {fromMm(10), fromMm(10)};
    r.model = test::blockModel(1.6, 0.8, 0.45);
    board.footprints.push_back(r);
    Footprint u = library.at("SOIC-8_3.9mm_P1.27mm");
    u.reference = "U1";
    u.position = {fromMm(25), fromMm(15)};
    u.model = test::blockModel(5, 4, 1.0);
    board.footprints.push_back(u);
    return board;
}

DimAnchor boardEdge(const char* edge) { return {DimAnchor::Kind::Board, "", edge}; }
DimAnchor part(const char* name, const char* edge) { return {DimAnchor::Kind::Footprint, name, edge}; }

// A binary STL of one triangle.
std::string oneTriangleStl() {
    std::string bytes(80, ' ');
    const std::uint32_t count = 1;
    bytes.append(reinterpret_cast<const char*>(&count), 4);
    const float numbers[12] = {0, 0, 1, 0, 0, 0, 10, 0, 0, 0, 10, 0};
    bytes.append(reinterpret_cast<const char*>(numbers), 48);
    bytes.append(2, '\0');
    return bytes;
}

}  // namespace

TEST_CASE("A model is put on its footprint by offset, rotation and scale, and the numbers are kept", "[3d]") {
    // A slab 4 x 2 x 1 mm lying along X with a corner at the origin.
    Mesh3 slab;
    const float c[8][3] = {{0, 0, 0}, {4, 0, 0}, {4, 2, 0}, {0, 2, 0}, {0, 0, 1}, {4, 0, 1}, {4, 2, 1}, {0, 2, 1}};
    const int faces[12][3] = {{0, 1, 2}, {0, 2, 3}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
    for (const auto& face : faces) {
        for (int corner : face) slab.vertices.insert(slab.vertices.end(), {c[corner][0], c[corner][1], c[corner][2]});
    }
    slab.source = "slab.step";
    const auto model = finishMesh(std::move(slab));

    ModelPlacement placement;
    CHECK(placement.identity());
    CHECK(placedMesh(*model, placement)->vertices == model->vertices);

    // Moved: every point by the offset.
    placement.offset[0] = 1.5, placement.offset[2] = 0.2;
    auto placed = placedMesh(*model, placement);
    CHECK(placed->min[0] == Approx(1.5));
    CHECK(placed->max[0] == Approx(5.5));
    CHECK(placed->min[2] == Approx(0.2));
    CHECK(placed->source == "slab.step");
    CHECK(placed->colours == model->colours);

    // Turned a quarter around Z: what lay along X lies along Y, as in KiCad +X goes to -Y.
    placement = {};
    placement.rotate[2] = 90;
    placed = placedMesh(*model, placement);
    CHECK(placed->max[0] - placed->min[0] == Approx(2).margin(1e-5));
    CHECK(placed->max[1] - placed->min[1] == Approx(4).margin(1e-5));
    CHECK(placed->min[1] == Approx(-4).margin(1e-5));
    CHECK(placed->max[2] == Approx(1).margin(1e-5));
    // Turned around X it stands on its long edge: 2 mm tall.
    placement = {};
    placement.rotate[0] = -90;
    placed = placedMesh(*model, placement);
    CHECK(placed->max[2] - placed->min[2] == Approx(2).margin(1e-5));

    // Scaled, turned and moved at once, and back again: the model as it was.
    placement.scale[0] = 2, placement.scale[1] = 0.5, placement.scale[2] = 3;
    placement.rotate[0] = 30, placement.rotate[1] = -45, placement.rotate[2] = 110;
    placement.offset[0] = -3, placement.offset[1] = 7, placement.offset[2] = 0.4;
    CHECK(!placement.identity());
    placed = placedMesh(*model, placement);
    const auto back = unplacedMesh(*placed, placement);
    REQUIRE(back->vertices.size() == model->vertices.size());
    for (std::size_t i = 0; i < back->vertices.size(); ++i) {
        CHECK(back->vertices[i] == Approx(model->vertices[i]).margin(1e-4));
    }

    // The numbers go into the board file with the footprint and come back.
    Board board = smallBoard();
    board.footprints[0].modelPlacement = placement;
    const Board read = ctrleda::io::readBoard(ctrleda::io::writeBoard(board));
    CHECK(read.footprints[0].modelPlacement == placement);
    CHECK(read.footprints[1].modelPlacement.identity());
    CHECK(ctrleda::io::writeBoard(smallBoard()).find("model_placement") == std::string::npos);   // nothing is written for none
}

TEST_CASE("A component is its 3D model, standing on its side of the board", "[3d]") {
    Board board = smallBoard();
    Box3 box;
    REQUIRE(bodyBox(board, board.footprints[0], box));
    CHECK(box.centre.x == Approx(10));
    CHECK(box.centre.z - box.half.z == Approx(1.6));
    board.footprints[0].side = Side::Back;
    REQUIRE(bodyBox(board, board.footprints[0], box));
    CHECK(box.centre.z + box.half.z == Approx(0));

    // Nothing is made up: a part without a model has no body, is not drawn and cannot collide.
    board.footprints[0].side = Side::Front;
    board.footprints[1].position = board.footprints[0].position;
    CHECK(findCollisions(board).size() == 1);
    board.footprints[1].model.reset();
    CHECK_FALSE(bodyBox(board, board.footprints[1], box));
    CHECK(findCollisions(board).empty());
    const io::Scene scene = io::buildScene(board);
    bool drawn = false;
    for (const io::Triangle& triangle : scene.triangles) {
        // Its pads are still there, on the board; nothing stands above them.
        drawn = drawn || (triangle.id == io::pickId(io::Pick::Footprint, 1) && triangle.a.z > 1.7);
    }
    CHECK_FALSE(drawn);
}

TEST_CASE("A dimension measures, and setting it moves the part", "[3d]") {
    Board board = smallBoard();
    Dimension d{"D1", boardEdge("min"), part("U1", "centre"), 'x'};
    CHECK(measure(board, d) == Approx(25));
    setDimension(board, d, 12.5);
    CHECK(board.footprints[1].position.x == fromMm(12.5));
    CHECK(measure(board, d) == Approx(12.5));

    // Edge to edge: the body of U1 ends 2 mm before the right board edge.
    Dimension gap{"D2", part("U1", "max"), boardEdge("max"), 'x'};
    setDimension(board, gap, 2.0);
    Box3 box;
    REQUIRE(bodyBox(board, board.footprints[1], box));
    CHECK(boxBounds(box).max.x == Approx(38.0));

    // Between two parts the one at the 'to' end moves.
    Dimension between{"D3", part("R1", "centre"), part("U1", "centre"), 'y'};
    setDimension(board, between, 8);
    CHECK(board.footprints[0].position.y == fromMm(10));
    CHECK(board.footprints[1].position.y == fromMm(18));

    CHECK_THROWS(setDimension(board, {"D4", boardEdge("min"), boardEdge("max"), 'x'}, 5));
    CHECK_THROWS(measure(board, {"D5", boardEdge("min"), part("X9", "centre"), 'x'}));
    CHECK_THROWS(setDimension(board, {"D6", boardEdge("max"), part("U1", "max"), 'z'}, 5));
}

TEST_CASE("A dimension to the copper or the hole of a pad", "[3d]") {
    Board board = smallBoard();
    // A mounting hole: a pad 3 mm across with a 2 mm hole, its footprint at x 10.
    Footprint mount;
    mount.reference = "H1";
    mount.position = {fromMm(10), fromMm(10)};
    Pad ring;
    ring.name = "1";
    ring.shape = PadShape::Circle;
    ring.width = ring.height = fromMm(3);
    ring.drill = fromMm(2);
    ring.type = PadType::ThroughHole;
    ring.offset = {fromMm(1), 0};
    mount.pads.push_back(ring);
    board.footprints.push_back(mount);
    const auto pad = [](const char* name, const char* edge) {
        DimAnchor anchor;
        anchor.kind = DimAnchor::Kind::Pad;
        anchor.name = name;
        anchor.edge = edge;
        return anchor;
    };
    CHECK(measure(board, {"P1", boardEdge("min"), pad("H1.1", "centre"), 'x'}) == Approx(11));
    CHECK(measure(board, {"P2", boardEdge("min"), pad("H1.1", "min"), 'x'}) == Approx(9.5));
    CHECK(measure(board, {"P3", boardEdge("min"), pad("H1.1", "hole_min"), 'x'}) == Approx(10));
    CHECK(measure(board, {"P4", pad("H1.1", "hole_min"), pad("H1.1", "hole_max"), 'y'}) == Approx(2));
    // Set: the footprint of the pad moves.
    setDimension(board, {"P5", boardEdge("min"), pad("H1.1", "hole_min"), 'x'}, 4);
    CHECK(board.footprints.back().position.x == fromMm(4));
    // No such pad, no hole, a hole edge of something else.
    CHECK_THROWS(measure(board, {"P6", boardEdge("min"), pad("H1.9", "centre"), 'x'}));
    CHECK_THROWS(measure(board, {"P7", boardEdge("min"), pad("H1", "centre"), 'x'}));
    board.footprints.back().pads[0].drill = 0;
    CHECK_THROWS(measure(board, {"P8", boardEdge("min"), pad("H1.1", "hole_min"), 'x'}));
    CHECK_THROWS(measure(board, {"P9", boardEdge("min"), part("U1", "hole_min"), 'x'}));
    // Kept in the file; gone with its footprint.
    board.dimensions.push_back({"P1", boardEdge("min"), pad("H1.1", "centre"), 'x'});
    const Board read = io::readBoard(io::writeBoard(board));
    REQUIRE(read.dimensions.size() == 1);
    CHECK(read.dimensions[0].to.kind == DimAnchor::Kind::Pad);
    CHECK(read.dimensions[0].to.name == "H1.1");
    board.footprints.pop_back();
    dropBrokenDimensions(board);
    CHECK(board.dimensions.empty());
}

TEST_CASE("An enclosure is made around the board and takes dimensions to its walls", "[3d]") {
    Board board = smallBoard();
    board.parts.push_back(makeEnclosure(board, "box", fromMm(0.5), fromMm(2), fromMm(20), fromMm(3)));
    const MechPart& box = board.parts[0];
    CHECK(box.sizeX == fromMm(45));
    CHECK(box.z == fromMm(-5));
    CHECK(partBoxes(box).size() == 5);
    CHECK(findCollisions(board).empty());

    // Board edge to the inside of the wall.
    Dimension wall{"D1", {DimAnchor::Kind::Part, "box", "inner_min"}, boardEdge("min"), 'x'};
    CHECK(measure(board, wall) == Approx(0.5));
    // Room above the tallest part to the rim of the enclosure.
    Dimension rim{"D2", part("U1", "max"), {DimAnchor::Kind::Part, "box", "max"}, 'z'};
    CHECK(measure(board, rim) == Approx(15 - 1.6 - 1.0));
    // Moving the enclosure by a dimension.
    setDimension(board, {"D3", boardEdge("min"), {DimAnchor::Kind::Part, "box", "inner_min"}, 'x'}, -1.0);
    CHECK(measure(board, wall) == Approx(1.0));
}

TEST_CASE("The opening a connector needs is worked out for the wall it is nearest to", "[3d]") {
    Board board = smallBoard();
    board.parts.push_back(makeEnclosure(board, "box", fromMm(0.5), fromMm(2), fromMm(20), fromMm(3)));
    // A connector 9 x 7 x 3.2 mm on the right edge: its body reaches 1.5 mm past the board, into the wall.
    Footprint j = basicFootprints().at("R_0603");
    j.reference = "J1";
    j.position = {fromMm(37), fromMm(15)};
    j.model = test::blockModel(9, 7, 3.2);
    board.footprints.push_back(j);
    REQUIRE_FALSE(findCollisions(board).empty());

    MechPart::Opening opening;
    REQUIRE(openingFor(board, board.parts[0], board.footprints[2], fromMm(0.3), opening));
    CHECK(opening.side == "right");
    CHECK(toMm(opening.along) == Approx(0).margin(1e-6));
    CHECK(toMm(opening.width) == Approx(7.6));
    CHECK(toMm(opening.up) == Approx(1.6 + 5 + 1.6));   // the middle of the body above the base of the tray
    CHECK(toMm(opening.height) == Approx(3.8));
    // Cut through the wall, the connector no longer runs into it.
    board.parts[0].openings.push_back(opening);
    CHECK(findCollisions(board).empty());

    // Turned by 90 degrees on the near edge it wants the near wall, as wide as its turned body.
    board.footprints[2].position = {fromMm(20), fromMm(2)};
    board.footprints[2].rotation = 90;
    REQUIRE(openingFor(board, board.parts[0], board.footprints[2], fromMm(0.3), opening));
    CHECK(opening.side == "near");
    CHECK(toMm(opening.along) == Approx(0).margin(1e-6));
    CHECK(toMm(opening.width) == Approx(7.6));

    // The walls are named in the frame of the enclosure: turned half round, the right of the board is its left
    // wall and "along" runs the other way.
    board.parts[0].rotation = 180;
    board.footprints[2].position = {fromMm(37), fromMm(18)};
    board.footprints[2].rotation = 0;
    REQUIRE(openingFor(board, board.parts[0], board.footprints[2], 0, opening));
    CHECK(opening.side == "left");
    CHECK(toMm(opening.along) == Approx(-3.0));
    CHECK(toMm(opening.width) == Approx(7.0));
    CHECK(toMm(opening.height) == Approx(3.2));

    // Without a 3D model the height is not known; a solid block has no wall to cut.
    board.footprints[2].model.reset();
    CHECK_FALSE(openingFor(board, board.parts[0], board.footprints[2], 0, opening));
    board.parts[0].wall = 0;
    CHECK_FALSE(openingFor(board, board.parts[0], board.footprints[1], 0, opening));
}

TEST_CASE("Collisions are found between bodies, parts and the board", "[3d]") {
    Board board = smallBoard();
    CHECK(findCollisions(board).empty());

    SECTION("two components on each other") {
        board.footprints[0].position = board.footprints[1].position;
        const auto found = findCollisions(board);
        REQUIRE(found.size() == 1);
        CHECK(found[0].first == "R1");
        CHECK(found[0].second == "U1");
        board.footprints[0].side = Side::Back;  // on the other side there is room
        CHECK(findCollisions(board).empty());
    }
    SECTION("a component is taken by the shape of its model, not by the box around it") {
        // An L of two arms, 10 x 2 and 2 x 10 mm, 3 mm high; a block stands in the corner the L leaves free.
        Mesh3 shape;
        for (const auto& arm : {std::array<float, 4>{0, 0, 10, 2}, std::array<float, 4>{0, 0, 2, 10}}) {
            const std::shared_ptr<const Mesh3> block = test::blockModel(arm[2], arm[3], 3);
            for (std::size_t i = 0; i < block->vertices.size(); i += 3) {
                shape.vertices.push_back(block->vertices[i] + arm[2] / 2);
                shape.vertices.push_back(block->vertices[i + 1] + arm[3] / 2);
                shape.vertices.push_back(block->vertices[i + 2]);
            }
            shape.colours.insert(shape.colours.end(), block->colours.begin(), block->colours.end());
        }
        board.footprints[1].model = finishMesh(std::move(shape));
        board.footprints[1].position = {fromMm(20), fromMm(10)};
        MechPart post;
        post.name = "post";
        post.kind = MechPart::Kind::Box;
        post.position = {fromMm(26), fromMm(16)};   // in the free corner, inside the box around the L
        post.z = fromMm(1.6);
        post.sizeX = post.sizeY = fromMm(3);
        post.sizeZ = fromMm(2);
        board.parts.push_back(post);
        CHECK(findCollisions(board).empty());
        board.parts[0].position = {fromMm(26), fromMm(11)};   // on the arm along x
        REQUIRE(findCollisions(board).size() == 1);
        CHECK(findCollisions(board)[0].first == "U1");
    }
    SECTION("a component too tall for the lid") {
        MechPart lid;
        lid.name = "lid";
        lid.position = {fromMm(20), fromMm(15)};
        lid.sizeX = fromMm(40), lid.sizeY = fromMm(30), lid.sizeZ = fromMm(1);
        lid.z = fromMm(1.6 + 2.0);
        board.parts.push_back(lid);
        CHECK(findCollisions(board).empty());
        board.footprints[1].model = test::blockModel(5, 4, 2.5);
        const auto found = findCollisions(board);
        REQUIRE(found.size() == 1);
        CHECK(found[0].first == "U1");
        CHECK(found[0].second == "lid");
    }
    SECTION("a board that does not fit its enclosure") {
        board.parts.push_back(makeEnclosure(board, "box", fromMm(0.5), fromMm(2), fromMm(20), fromMm(3)));
        board.parts[0].position.x += fromMm(1.0);
        const auto found = findCollisions(board);
        REQUIRE(found.size() == 1);
        CHECK(found[0].first == "board");
    }
    SECTION("a mesh through a component") {
        MechPart mesh;
        mesh.name = "fin";
        mesh.kind = MechPart::Kind::Mesh;
        // An upright triangle through U1.
        mesh.mesh = std::make_shared<std::vector<float>>(std::vector<float>{-5, 0, 0, 5, 0, 0, 0, 0, 8});
        mesh.position = {fromMm(25), fromMm(15)};
        board.parts.push_back(mesh);
        const auto found = findCollisions(board);
        REQUIRE(found.size() == 2);  // the board and U1
        board.parts[0].z = fromMm(10);
        CHECK(findCollisions(board).empty());
    }
}

TEST_CASE("STL files are read, binary and text", "[3d]") {
    const std::vector<float> binary = io::readStl(oneTriangleStl(), 2.0);
    REQUIRE(binary.size() == 9);
    CHECK(binary[3] == Approx(20));
    const std::vector<float> text = io::readStl(
        "solid t\n facet normal 0 0 1\n outer loop\n vertex 0 0 0\n vertex 1.5 0 0\n vertex 0 2 0\n endloop\n endfacet\nendsolid t\n");
    REQUIRE(text.size() == 9);
    CHECK(text[3] == Approx(1.5));
    CHECK_THROWS(io::readStl("hello"));
    CHECK(io::fromBase64(io::toBase64(std::string("a\0bcd", 5))) == std::string("a\0bcd", 5));
}

TEST_CASE("Mechanical parts and dimensions are kept in the board file", "[3d]") {
    Board board = smallBoard();
    board.thickness = fromMm(1.0);
    board.footprints[1].model = test::blockModel(5, 4, 2.2, 0xc8ccd0);
    board.parts.push_back(makeEnclosure(board, "box", fromMm(0.5), fromMm(2), fromMm(20), fromMm(3)));
    MechPart mesh;
    mesh.name = "fin";
    mesh.kind = MechPart::Kind::Mesh;
    mesh.mesh = std::make_shared<std::vector<float>>(std::vector<float>{0, 0, 0, 1.25f, 0, 0, 0, 2, 3});
    board.parts.push_back(mesh);
    board.dimensions.push_back({"D1", boardEdge("min"), part("U1", "centre"), 'y'});

    const Board read = io::readBoard(io::writeBoard(board));
    CHECK(read.thickness == fromMm(1.0));
    REQUIRE(read.footprints[1].model);
    CHECK(read.footprints[1].model->vertices == board.footprints[1].model->vertices);
    CHECK(read.footprints[1].model->colours[0] == 0xc8ccd0u);
    CHECK(read.footprints[1].model->max[2] == Approx(2.2));
    CHECK(read.footprints[1].model->source == "block.step");
    CHECK(read.footprints[0].model != read.footprints[1].model);  // two models, not one
    // A library keeps the models of its footprints too, each written once.
    Footprint twin = board.footprints[1];
    twin.name = "twin";
    const std::vector<Footprint> again = io::readLibrary(io::writeLibrary({board.footprints[1], twin}));
    REQUIRE(again.size() == 2);
    REQUIRE(again[0].model);
    CHECK(again[0].model == again[1].model);
    REQUIRE(read.parts.size() == 2);
    CHECK(read.parts[0].wall == fromMm(2));
    CHECK(read.parts[0].opacity == Approx(0.45));
    REQUIRE(read.parts[1].mesh);
    CHECK(*read.parts[1].mesh == *mesh.mesh);
    REQUIRE(read.dimensions.size() == 1);
    CHECK(read.dimensions[0].axis == 'y');
    CHECK(measure(read, read.dimensions[0]) == Approx(15));

    Board without = read;
    without.footprints.pop_back();
    dropBrokenDimensions(without);
    CHECK(without.dimensions.empty());
}

TEST_CASE("The 3D picture shows the board, and a point of it tells what is there", "[3d]") {
    Board board = smallBoard();
    board.parts.push_back(makeEnclosure(board, "box", fromMm(0.5), fromMm(2), fromMm(20), fromMm(3)));
    board.dimensions.push_back({"D1", boardEdge("min"), part("U1", "centre"), 'x'});
    const io::Scene scene = io::buildScene(board);
    io::Camera camera = io::fitCamera(scene, 400, 300, 0, 90);

    // From straight above the picture is the 2D view: X to the right, Y up.
    const Vec3 left = camera.project({0, 15, 1.6}), right = camera.project({40, 15, 1.6});
    CHECK(left.y == Approx(right.y));
    CHECK(right.x > left.x);
    const Vec3 back = camera.unproject(right.x, right.y, 1.6);
    CHECK(back.x == Approx(40));
    CHECK(back.y == Approx(15));

    const io::Frame frame = io::render(scene, camera, 0x101010, 1);
    REQUIRE(frame.rgb.size() == 400u * 300u * 3u);
    const auto idAt = [&](Vec3 world) {
        const Vec3 p = camera.project(world);
        return frame.ids[static_cast<std::size_t>(p.y) * frame.width + static_cast<std::size_t>(p.x)];
    };
    CHECK(io::pickKind(idAt({25.8, 16, 2.6})) == io::Pick::Footprint);
    CHECK(io::pickIndex(idAt({25.8, 16, 2.6})) == 1);
    CHECK(io::pickKind(idAt({3, 3, 1.6})) == io::Pick::Board);
    CHECK(io::pickKind(idAt({-1.5, 15, 1.6})) == io::Pick::Part);  // the wall of the enclosure

    // Tilted, the same point is still found, and the picture is a valid PNG.
    camera = io::fitCamera(scene, 400, 300, -30, 45);
    const io::Frame tilted = io::render(scene, camera, 0x101010);
    const Vec3 p = camera.project({25, 15, 2.6});
    CHECK(io::pickKind(tilted.ids[static_cast<std::size_t>(p.y) * tilted.width + static_cast<std::size_t>(p.x)]) == io::Pick::Footprint);
    const std::string png = io::encodePng(tilted);
    CHECK(png.substr(1, 3) == "PNG");
    CHECK(png.size() < tilted.rgb.size());

    const io::DimensionDrawing drawing = io::dimensionDrawing(board, 0);
    REQUIRE(drawing.valid);
    CHECK(drawing.text == "25.00");
    CHECK(drawing.to.x - drawing.from.x == Approx(25));
}

TEST_CASE("A STEP file becomes a model with the colours of the file", "[3d][step]") {
    if (!step::available()) {
        SUCCEED("This build has no Open CASCADE: nothing to check");
        return;
    }
    const std::string file = std::string(CTRLEDA_TEST_DATA) + "/R_0603.step";
    const std::shared_ptr<const Mesh3> model = step::readStep(file);
    // A chip resistor: three blocks, twelve triangles each.
    CHECK(model->triangles() == 36);
    CHECK(model->min[0] == Approx(-0.8));
    CHECK(model->max[0] == Approx(0.8));
    CHECK(model->max[1] == Approx(0.4));
    CHECK(model->min[2] == Approx(0).margin(1e-6));
    CHECK(model->max[2] == Approx(0.45));
    CHECK(model->source == "R_0603.step");
    int dark = 0, bright = 0;
    for (std::uint32_t colour : model->colours) {
        dark += (colour & 0xff) < 0x40;
        bright += (colour & 0xff) > 0xb0;
    }
    CHECK(dark == 12);    // the body
    CHECK(bright == 24);  // the two tinned ends

    // Turned a quarter and lifted, as a footprint may ask.
    step::Placement placement;
    placement.rotate[2] = 90;
    placement.offset[2] = 0.1;
    const std::shared_ptr<const Mesh3> turned = step::readStep(file, placement);
    CHECK(turned->max[1] == Approx(0.8));
    CHECK(turned->max[0] == Approx(0.4));
    CHECK(turned->max[2] == Approx(0.55));

    // Footprints name their models the KiCad way; the file is found by its name.
    step::ModelFinder finder(CTRLEDA_TEST_DATA);
    CHECK(finder.find("${KICAD8_3DMODEL_DIR}/Resistor_SMD.3dshapes/R_0603.wrl"));
    CHECK(finder.find("${KICAD8_3DMODEL_DIR}/Resistor_SMD.3dshapes/R_0603.wrl") == finder.find("r_0603.STEP"));
    CHECK_FALSE(finder.find("${KICAD8_3DMODEL_DIR}/nothing.step"));
    CHECK(finder.nameStartingWith("R_06") == "r_0603");
    CHECK_FALSE(finder.find("R_0603.54mm_Vertical"));  // dots in a name are not an ending
    CHECK(finder.missing() == 2);
    CHECK_THROWS(step::readStep(std::string(CTRLEDA_TEST_DATA) + "/missing.step"));

    const io::KicadModel named = io::kicadFootprintModel(
        "(footprint \"R\" (pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\"))"
        " (model \"${KICAD8_3DMODEL_DIR}/Resistor_SMD.3dshapes/R_0603.wrl\" (offset (xyz 0 0 0.2)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 -90))))");
    CHECK(named.file == "${KICAD8_3DMODEL_DIR}/Resistor_SMD.3dshapes/R_0603.wrl");
    CHECK(named.offset[2] == Approx(0.2));
    CHECK(named.rotate[2] == Approx(-90));
}

TEST_CASE("The models of a library live in a file beside it and are read when a part needs one", "[3d]") {
    struct Folder {
        std::filesystem::path path = std::filesystem::temp_directory_path() / "ctrleda_test_models";
        Folder() {
            std::filesystem::remove_all(path);
            std::filesystem::create_directories(path);
        }
        ~Folder() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } folder;
    const std::string models = (folder.path / "Parts.ctrlmodels").string();
    const std::shared_ptr<const Mesh3> small = test::blockModel(1.6, 0.8, 0.45, 0x202020);
    const std::shared_ptr<const Mesh3> tall = test::blockModel(5, 4, 8.5, 0xd6ad3c);
    io::writeModelFile(models, {{"R_0603.step", small}, {"header.step", tall}});

    io::ModelFile file(models);
    CHECK(file.size() == 2);
    CHECK(file.has("header.step"));
    CHECK_FALSE(file.load("missing.step"));
    const std::shared_ptr<const Mesh3> read = file.load("header.step");
    REQUIRE(read);
    CHECK(read->triangles() == 12);
    CHECK(read->colours[0] == 0xd6ad3cu);
    CHECK(read->max[2] == Approx(8.5));
    CHECK(read->min[0] == Approx(-2.5));
    // Corners come back to a thousandth of a millimetre or better.
    for (std::size_t i = 0; i < read->vertices.size(); ++i) {
        CHECK(read->vertices[i] == Approx(tall->vertices[i]).margin(0.001));
    }
    CHECK(file.load("header.step") == read);  // read once while it is in use
    CHECK_THROWS(io::ModelFile((folder.path / "nothing.ctrlmodels").string()));

    // A library beside it: its footprints only name their models.
    Footprint part = basicFootprints().at("R_0603");
    part.name = "MY_R";
    part.modelName = "R_0603.step";
    io::writeTextFile((folder.path / "Parts.ctrllib").string(), io::writeLibrary({part}, {}, false));

    mcp::Session session;
    REQUIRE(session.loadLibraries(folder.path.string()) == 1);
    REQUIRE(session.modelFiles.size() == 1);
    CHECK_FALSE(session.library.at("MY_R").model);  // nothing is read yet
    session.board.setRectangularOutline(fromMm(20), fromMm(20));
    session.board.footprints.push_back(session.library.at("MY_R"));
    session.board.footprints.back().reference = "R1";
    session.notify();
    REQUIRE(session.board.footprints[0].model);     // read when the part is on a board
    CHECK(session.board.footprints[0].model->max[2] == Approx(0.45));

    // The board file carries the model; it opens without the library.
    const Board alone = io::readBoard(io::writeBoard(session.board));
    REQUIRE(alone.footprints[0].model);
    CHECK(alone.footprints[0].model->triangles() == 12);
}

TEST_CASE("Models of a pack on the net come one by one, when a part needs them", "[3d]") {
    struct Folder {
        std::filesystem::path path = std::filesystem::temp_directory_path() / "ctrleda_test_far";
        Folder() {
            std::filesystem::remove_all(path);
            std::filesystem::create_directories(path / "pack");
        }
        ~Folder() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
            io::ModelFile::wanted = nullptr;
        }
    } folder;
    const std::string there = (folder.path / "there.ctrlmodels").string();
    io::writeModelFile(there, {{"small.step", test::blockModel(3, 1, 0.45, 0x202020)}, {"tall.step", test::blockModel(5, 4, 8.5, 0xd6ad3c)}});
    const std::string whole = io::readTextFile(there);

    // The list alone; how much of the file it takes is told only when it is there whole.
    const std::uint64_t list = io::modelListSize(whole);
    REQUIRE(list == 12 + 2 * 14 + 10 + 9);
    for (std::size_t cut = 0; cut < list; ++cut) CHECK(io::modelListSize(whole.substr(0, cut)) == 0);
    CHECK_THROWS(io::modelListSize("something else altogether"));
    const std::string note = (folder.path / "pack" / "Far.ctrlfar").string();
    CHECK_THROWS(io::writeFarModelFile(note, "https://x/y", "\"1\"", whole.size(), whole.substr(0, 20)));
    io::writeFarModelFile(note, "https://x/y", "\"1\"", whole.size(), whole.substr(0, static_cast<std::size_t>(list) + 3));

    std::vector<io::FarModel> asked;
    io::ModelFile::wanted = [&](const io::FarModel& model) { asked.push_back(model); };
    const auto arrive = [&](const io::FarModel& model) { io::writeTextFile(model.path, whole.substr(static_cast<std::size_t>(model.offset), model.size)); };

    // The library's part, one on the board as it is and one with its pads turned by a quarter.
    Footprint part = basicFootprints().at("R_0603");
    part.name = "FAR_R";
    part.model.reset();
    part.modelName = "small.step";
    io::writeTextFile((folder.path / "pack" / "Far.ctrllib").string(), io::writeLibrary({part}, {}, false));
    mcp::Session session;
    REQUIRE(session.loadLibraries((folder.path / "pack").string()) == 1);
    CHECK(asked.empty());
    session.board.setRectangularOutline(fromMm(20), fromMm(20));
    session.board.footprints = {part, part, part};
    session.board.footprints[0].reference = "R1", session.board.footprints[1].reference = "R2", session.board.footprints[2].reference = "R3";
    for (Pad& pad : session.board.footprints[1].pads) {
        pad.offset = {-pad.offset.y, pad.offset.x};
        std::swap(pad.width, pad.height);
    }
    // The third has another name and names no model: it takes that of the like package.
    session.board.footprints[2].name = "far-r";
    session.board.footprints[2].modelName.clear();
    session.notify();
    CHECK_FALSE(session.board.footprints[0].model);
    CHECK(session.modelComing("small.step", "FAR_R"));
    CHECK_FALSE(session.modelComing("other.step"));
    CHECK(session.modelsOfLikePackages() == 0);
    REQUIRE_FALSE(asked.empty());
    CHECK(asked[0].url == "https://x/y");
    CHECK(asked[0].whole == whole.size());
    CHECK(session.modelsArrived() == 0);   // something else came
    arrive(asked[0]);
    CHECK_FALSE(session.modelComing("small.step", "FAR_R"));
    CHECK(session.modelsArrived() == 3);
    CHECK(session.board.footprints[0].model->max[0] == Approx(1.5));
    CHECK(session.board.footprints[1].model->max[0] == Approx(0.5));   // turned with its pads
    CHECK(session.board.footprints[1].model->max[1] == Approx(1.5));
    CHECK(session.board.footprints[2].model->max[0] == Approx(1.5));

    // Damage is told, not read.
    io::writeTextFile(note, "{\"url\":5}");
    CHECK_THROWS(io::ModelFile(note));
    io::writeTextFile(note, "{\"url\":\"https://x/y\",\"size\":60}");
    CHECK_THROWS(io::ModelFile(note));
}

TEST_CASE("Two clicks make a dimension: the nearest edges, along the wider way", "[3d]") {
    Board board = smallBoard();  // R1 at 10,10 (1.6 x 0.8), U1 at 25,15 (5 x 4), board 40 x 30
    board.parts.push_back(makeEnclosure(board, "box", fromMm(0.5), fromMm(2), fromMm(20), fromMm(3)));
    const DimAnchor edge{DimAnchor::Kind::Board, "", ""};
    const DimAnchor u1{DimAnchor::Kind::Footprint, "U1", ""};
    const DimAnchor r1{DimAnchor::Kind::Footprint, "R1", ""};
    const DimAnchor box{DimAnchor::Kind::Part, "box", ""};

    // Near the left board edge, then on the left side of U1: across, edge to edge.
    Dimension d = dimensionBetween(board, edge, {0.5, 14, 1.6}, u1, {22.8, 15, 2.6});
    CHECK(d.axis == 'x');
    CHECK(d.from.edge == "min");
    CHECK(d.to.edge == "min");
    CHECK(measure(board, d) == Approx(22.5));

    // Middle of R1 to the middle of U1, mostly upwards on the screen... still wider across.
    d = dimensionBetween(board, r1, {10, 10, 2}, u1, {25.1, 15.2, 2.6});
    CHECK(d.axis == 'x');
    CHECK(d.from.edge == "centre");
    CHECK(d.to.edge == "centre");
    CHECK(measure(board, d) == Approx(15));

    // Top edge of the board down to the top side of U1: along Y.
    d = dimensionBetween(board, edge, {24, 29.6, 1.6}, u1, {25, 16.8, 2.6});
    CHECK(d.axis == 'y');
    CHECK(d.from.edge == "max");
    CHECK(d.to.edge == "max");
    CHECK(measure(board, d) == Approx(-13));

    // The inside of the enclosure wall to the board edge beside it.
    d = dimensionBetween(board, box, {-0.6, 15, 1.6}, edge, {0.2, 15, 1.6});
    CHECK(d.from.edge == "inner_min");
    CHECK(d.to.edge == "min");
    CHECK(measure(board, d) == Approx(0.5));

    // With Shift: a height, from the top of U1 to the rim of the enclosure.
    d = dimensionBetween(board, u1, {25, 15, 2.6}, box, {25, 33, 14.5}, true);
    CHECK(d.axis == 'z');
    CHECK(d.from.edge == "max");
    CHECK(d.to.edge == "max");
    CHECK(measure(board, d) == Approx(15 - 2.6));

    CHECK_THROWS(dimensionBetween(board, edge, {0, 0, 0}, DimAnchor{DimAnchor::Kind::Footprint, "X9", ""}, {5, 5, 0}));
}

TEST_CASE("A damaged STEP file is refused and does not end the program", "[3d][step]") {
    if (!step::available()) return;
    const std::filesystem::path good = std::filesystem::path(CTRLEDA_TEST_DATA) / "R_0603.step";
    std::ifstream in(good, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    REQUIRE(text.size() > 1000);
    const std::filesystem::path bad = std::filesystem::temp_directory_path() / "ctrleda-damaged.step";
    const auto read = [&](const std::string& content) {
        std::ofstream(bad, std::ios::binary | std::ios::trunc) << content;
        try {
            (void)step::readStep(bad.string());
        } catch (const std::runtime_error&) {
        }
    };
    // Cut short; a direction and a point without what they are made of; brackets without an end.
    for (int part = 1; part < 8; ++part) read(text.substr(0, text.size() * static_cast<std::size_t>(part) / 8));
    for (const char* kind : {"DIRECTION(", "CARTESIAN_POINT(", "VERTEX_POINT("}) {
        std::string changed = text;
        const std::size_t at = changed.find(kind, changed.size() / 2);
        if (at == std::string::npos) continue;
        changed.erase(at, changed.find(';', at) - at);
        read(changed);
    }
    CHECK_THROWS(step::readStep((std::filesystem::temp_directory_path() / "no such file.step").string()));
    read("ISO-10303-21;\nHEADER;\nENDSEC;\nDATA;\n#1=A(" + std::string(200'000, '(') + ");\nENDSEC;\nEND-ISO-10303-21;\n");
    std::filesystem::remove(bad);
    CHECK_FALSE(step::readStep(good.string())->vertices.empty());
}

TEST_CASE("A STEP file whose relations have no name is read", "[3d][step]") {
    if (!step::available()) return;
    // Autodesk Inventor writes $ where the name of a relation between two parts should be.
    std::ifstream in(std::filesystem::path(CTRLEDA_TEST_DATA) / "R_0603.step", std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), {}};
    const std::string named = "PRODUCT_DEFINITION_SHAPE('',''";
    int changed = 0;
    for (std::size_t at; (at = text.find(named)) != std::string::npos; ++changed) text.replace(at, named.size(), "PRODUCT_DEFINITION_SHAPE($,$");
    REQUIRE(changed == 3);
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "ctrleda-nameless.step";
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
    const auto mesh = step::readStep(file.string());
    CHECK(mesh->vertices.size() == step::readStep(std::string(CTRLEDA_TEST_DATA) + "/R_0603.step")->vertices.size());
    std::filesystem::remove(file);
}

TEST_CASE("The board written as a STEP file comes back as a solid of its size") {
    if (!step::available()) {
        SUCCEED("This build has no Open CASCADE");
        return;
    }
    Board board;
    board.name = "plate";
    board.setRectangularOutline(fromMm(30), fromMm(20));
    board.cutouts.push_back({{fromMm(5), fromMm(5)}, {fromMm(10), fromMm(5)}, {fromMm(10), fromMm(9)}, {fromMm(5), fromMm(9)}});
    board.vias.push_back({0, {fromMm(20), fromMm(10)}, fromMm(0.8), fromMm(0.4)});
    Footprint part = test::chip("J1", 25, 15);
    part.pads[0].type = PadType::ThroughHole;
    part.pads[0].drill = fromMm(1);
    board.footprints.push_back(part);
    board.parts.push_back(makeEnclosure(board, "enclosure", fromMm(0.5), fromMm(2), fromMm(25), fromMm(3)));
    const std::string path = (std::filesystem::temp_directory_path() / "ctrleda-board.step").string();
    const step::BoardStepResult written = step::writeBoardStep(board, path, false);
    CHECK(written.holes == 3);
    CHECK(written.parts == 0);
    // Read back: the bare board is 30 x 20 x 1.6 mm.
    const std::shared_ptr<const Mesh3> bare = step::readStep(path);
    CHECK(bare->min[0] == Catch::Approx(0).margin(0.01));
    CHECK(bare->max[0] == Catch::Approx(30).margin(0.01));
    CHECK(bare->max[1] == Catch::Approx(20).margin(0.01));
    CHECK(bare->max[2] == Catch::Approx(1.6).margin(0.01));
    CHECK(bare->triangles() > 40);  // the walls of the holes are there
    // With the enclosure around it the model is as large as the enclosure.
    const step::BoardStepResult whole = step::writeBoardStep(board, path, true);
    CHECK(whole.parts == 5);  // a floor and four walls
    const std::shared_ptr<const Mesh3> boxed = step::readStep(path);
    CHECK(boxed->min[0] == Catch::Approx(-2.5).margin(0.01));
    CHECK(boxed->max[2] - boxed->min[2] == Catch::Approx(25).margin(0.01));
}

TEST_CASE("A block in the notch of an L-shaped board, or through a cut-out, does not hit the board") {
    Board board;
    // An L: 40 x 30 with the upper right quarter cut away.
    board.outline = {{0, 0}, {fromMm(40), 0}, {fromMm(40), fromMm(15)}, {fromMm(20), fromMm(15)}, {fromMm(20), fromMm(30)}, {0, fromMm(30)}};
    board.cutouts.push_back({{fromMm(4), fromMm(4)}, {fromMm(12), fromMm(4)}, {fromMm(12), fromMm(12)}, {fromMm(4), fromMm(12)}});
    const auto block = [](const char* name, double x, double y, double size) {
        MechPart part;
        part.name = name;
        part.position = {fromMm(x), fromMm(y)};
        part.z = -fromMm(2);  // through the board
        part.sizeX = part.sizeY = fromMm(size);
        part.sizeZ = fromMm(6);
        return part;
    };
    board.parts = {block("in the notch", 30, 22, 6), block("through the window", 8, 8, 4), block("in the board", 30, 7, 6), block("on the edge of the window", 12, 8, 4)};
    std::vector<std::string> hits;
    for (const Collision& collision : findCollisions(board)) hits.push_back(collision.first == "board" ? collision.second : collision.first);
    std::sort(hits.begin(), hits.end());
    CHECK(hits == std::vector<std::string>{"in the board", "on the edge of the window"});
}

TEST_CASE("A model of a library footprint is fitted to a copy of the footprint whose pads lie turned or mirrored", "[3d]") {
    // Two pads at (0, 0) and (2, 0) mm and one at (0, 1) mm; a slab over the first two, 3 mm long along X.
    Footprint library;
    for (const auto& [name, x, y] : {std::tuple{"1", 0.0, 0.0}, std::tuple{"2", 2.0, 0.0}, std::tuple{"3", 0.0, 1.0}}) {
        Pad pad;
        pad.name = name;
        pad.offset = {fromMm(x), fromMm(y)};
        pad.width = pad.height = fromMm(0.5);
        library.pads.push_back(pad);
    }
    Mesh3 slab;
    const float c[3][3] = {{-0.5f, -0.5f, 0}, {2.5f, -0.5f, 0}, {2.5f, 0.5f, 1}};
    for (const auto& corner : c) slab.vertices.insert(slab.vertices.end(), {corner[0], corner[1], corner[2]});
    const auto model = finishMesh(std::move(slab));

    CHECK(padFit(library, library).identity());
    // The copy turned a quarter counter-clockwise (Y goes up): pad 2 at (0, 2).
    Footprint turned = library;
    for (Pad& pad : turned.pads) pad.offset = {-pad.offset.y, pad.offset.x};
    PadFit fit = padFit(library, turned);
    CHECK(fit.turn == 90);
    CHECK_FALSE(fit.mirrored);
    auto fitted = fittedMesh(*model, fit.turn, fit.mirrored);
    CHECK(fitted->min[1] == Approx(-0.5).margin(1e-5));
    CHECK(fitted->max[1] == Approx(2.5).margin(1e-5));
    CHECK(fitted->min[0] == Approx(-0.5).margin(1e-5));

    // The copy mirrored left to right, as a part on the back imported from KiCad: pad 2 at (-2, 0).
    Footprint mirrored = library;
    for (Pad& pad : mirrored.pads) pad.offset.x = -pad.offset.x;
    fit = padFit(library, mirrored);
    CHECK(fit.turn == 0);
    CHECK(fit.mirrored);
    fitted = fittedMesh(*model, fit.turn, fit.mirrored);
    CHECK(fitted->min[0] == Approx(-2.5).margin(1e-5));
    CHECK(fitted->max[0] == Approx(0.5).margin(1e-5));
    // The triangle still faces up after mirroring (counter-clockwise seen from above).
    const auto& v = fitted->vertices;
    const double cross = (v[3] - v[0]) * (v[7] - v[1]) - (v[4] - v[1]) * (v[6] - v[0]);
    const double crossBefore = (model->vertices[3] - model->vertices[0]) * (model->vertices[7] - model->vertices[1]) -
                               (model->vertices[4] - model->vertices[1]) * (model->vertices[6] - model->vertices[0]);
    CHECK((cross > 0) == (crossBefore > 0));

    // Pads named once on each side go by name even when other pads share a name (two pads "5" of an
    // exposed pad): a mirrored square part is mirrored, not left as it is.
    Footprint square;
    for (const auto& [name, x, y] : {std::tuple{"1", -1.0, 1.0}, std::tuple{"2", -1.0, -1.0}, std::tuple{"3", 1.0, -1.0},
                                     std::tuple{"4", 1.0, 1.0}, std::tuple{"5", 0.0, 0.3}, std::tuple{"5", 0.0, -0.3}}) {
        Pad pad;
        pad.name = name;
        pad.offset = {fromMm(x), fromMm(y)};
        square.pads.push_back(pad);
    }
    Footprint squareBack = square;
    for (Pad& pad : squareBack.pads) pad.offset.x = -pad.offset.x;
    fit = padFit(square, squareBack);
    CHECK(fit.turn == 0);
    CHECK(fit.mirrored);
    // The copy without one of them (its exposed pad drawn as one pad): still found, either way round.
    squareBack.pads.pop_back();
    fit = padFit(square, squareBack);
    CHECK(fit.turn == 0);
    CHECK(fit.mirrored);
    squareBack = square;
    for (Pad& pad : squareBack.pads) pad.offset = {-pad.offset.y, pad.offset.x};  // a quarter turn
    square.pads.pop_back();
    fit = padFit(square, squareBack);
    CHECK(fit.turn == 90);
    CHECK_FALSE(fit.mirrored);

    // Pads that do not fit in any way.
    Footprint other = library;
    other.pads[2].offset = {fromMm(1), fromMm(1)};
    CHECK(padFit(library, other).turn == -1);
}

TEST_CASE("A curved surface is lit smoothly across its triangles, a sharp edge stays sharp", "[3d]") {
    // Two triangles meeting at 20° (a piece of a cylinder) and a third standing up at 90° on the far edge.
    Mesh3 mesh;
    const float s = std::sin(20.0f * 3.14159265f / 180), c = std::cos(20.0f * 3.14159265f / 180);
    const float triangles[3][9] = {{0, 0, 0, 1, 0, 0, 0, 1, 0},
                                   {1, 0, 0, 1 + c, 0, s, 0, 1, 0},
                                   {1, 0, 0, 0, 1, 0, 1, 0, 1}};
    for (const auto& t : triangles) mesh.vertices.insert(mesh.vertices.end(), t, t + 9);
    const auto done = finishMesh(std::move(mesh));
    REQUIRE(done->normals.size() == done->vertices.size());
    // The shared corner (1, 0, 0) of the first two faces one way on both, between their own two ways.
    const float* first = &done->normals[3];
    const float* second = &done->normals[9];
    for (int k = 0; k < 3; ++k) CHECK(first[k] == Catch::Approx(second[k]).margin(1e-5));
    CHECK(first[2] > 0.05f);
    CHECK(first[2] < 0.99f);
    // The upright face keeps its own way at that corner: the edge between it and the others is sharp.
    const float* upright = &done->normals[18];
    CHECK(std::abs(upright[2]) < 0.01f);
}

TEST_CASE("Components go into the STEP file with the shapes of their models, placed as on the board") {
    if (!step::available()) {
        SUCCEED("This build has no Open CASCADE");
        return;
    }
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    // A model: one triangle standing off the origin, 2 mm along X and 1 mm high, so that a turn or a flip shows.
    Mesh3 mesh;
    mesh.vertices = {1, 0, 0, 3, 0, 0, 3, 1, 1};
    mesh.source = "wedge.step";
    const auto model = finishMesh(std::move(mesh));
    Footprint top = test::chip("U1", 10, 10);
    top.model = model;
    top.rotation = 90;  // +X of the model points to +Y of the board
    Footprint bottom = test::chip("U2", 30, 20);
    bottom.model = model;
    bottom.side = Side::Back;  // turned over: +X of the model points to -X, up points down
    board.footprints = {top, bottom};
    const std::string path = (std::filesystem::temp_directory_path() / "ctrleda-parts.step").string();
    const step::BoardStepResult written = step::writeBoardStep(board, path, true);
    CHECK(written.parts == 2);
    const std::shared_ptr<const Mesh3> back = step::readStep(path);
    // The two placed triangles, besides the board (0..40 x 0..30 x 0..1.6).
    bool topFound = false, bottomFound = false;
    for (std::size_t t = 0; t < back->triangles(); ++t) {
        const float* v = &back->vertices[t * 9];
        for (int k = 0; k < 3; ++k) {
            const double x = v[k * 3], y = v[k * 3 + 1], z = v[k * 3 + 2];
            // U1: model (3, 1, 1) turned a quarter -> (-1, 3) + (10, 10), 1 mm above the top of the board.
            if (std::abs(x - 9) < 0.01 && std::abs(y - 13) < 0.01 && std::abs(z - 2.6) < 0.01) topFound = true;
            // U2: model (3, 1, 1) mirrored -> (-3, 1) + (30, 20), 1 mm below the bottom.
            if (std::abs(x - 27) < 0.01 && std::abs(y - 21) < 0.01 && std::abs(z + 1) < 0.01) bottomFound = true;
        }
    }
    CHECK(topFound);
    CHECK(bottomFound);
    std::ifstream in(path);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(text.find("NEXT_ASSEMBLY_USAGE_OCCURRENCE('U1'") != std::string::npos);
    CHECK(text.find("NEXT_ASSEMBLY_USAGE_OCCURRENCE('U2'") != std::string::npos);
    CHECK(text.find("PRODUCT('wedge.step'") != std::string::npos);
}

TEST_CASE("A board from KiCad gets the STEP models its footprints name, those on the back turned as their pads", "[3d][step]") {
    if (!step::available()) {
        SUCCEED("This build has no Open CASCADE: nothing to check");
        return;
    }
    // Two chip resistors, one on each side, whose footprints name a model in KiCad's folder, 1 mm off along x.
    const std::string text = R"((kicad_pcb (version 20240108)
      (net 0 "")
      (footprint "Resistor_SMD:R_0603" (layer "F.Cu") (at 10 10)
        (pad "1" smd rect (at -0.8 0) (size 0.8 0.9) (layers "F.Cu"))
        (pad "2" smd rect (at 0.8 0) (size 0.8 0.9) (layers "F.Cu"))
        (model "${KICAD8_3DMODEL_DIR}/Resistor_SMD.3dshapes/R_0603.wrl" (offset (xyz 1 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0))))
      (footprint "Resistor_SMD:R_0603" (layer "B.Cu") (at 20 10)
        (pad "1" smd rect (at 0.8 0 180) (size 0.8 0.9) (layers "B.Cu"))
        (pad "2" smd rect (at -0.8 0 180) (size 0.8 0.9) (layers "B.Cu"))
        (model "${KICAD8_3DMODEL_DIR}/Resistor_SMD.3dshapes/R_0603.wrl" (offset (xyz 1 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0))))
      (footprint "Unknown:Part" (layer "F.Cu") (at 30 10)
        (pad "1" smd rect (at 0 0) (size 1 1) (layers "F.Cu"))
        (model "${KIPRJMOD}/models/nothing_like_it.step"))))";
    Board board;
    io::KicadProjectReport report;
    io::importKicadBoard(text, board, &report);
    REQUIRE(board.footprints.size() == 3);
    CHECK(board.footprints[0].modelName == "${KICAD8_3DMODEL_DIR}/Resistor_SMD.3dshapes/R_0603.wrl");
    CHECK(board.footprints[0].modelPlacement.offset[0] == Approx(1));
    CHECK(step::namesKicadModel(board.footprints[0].modelName));
    CHECK_FALSE(step::namesKicadModel("R_0603.step"));
    // KiCad's model folder: here the test data with the STEP file of the same name.
    CHECK(step::kicadModels(board, {std::string(CTRLEDA_TEST_DATA)}) == 2);
    REQUIRE(board.footprints[0].model);
    REQUIRE(board.footprints[1].model);
    CHECK_FALSE(board.footprints[2].model);
    // Moved 1 mm along x on the front; the one on the back is turned half round, as its pads are.
    CHECK(board.footprints[0].model->min[0] == Approx(0.2));
    CHECK(board.footprints[0].model->max[0] == Approx(1.8));
    CHECK(board.footprints[1].model->min[0] == Approx(-1.8));
    CHECK(board.footprints[1].model->max[0] == Approx(-0.2));
    // Kept with the board when it is saved.
    const Board again = io::readBoard(io::writeBoard(board));
    CHECK(again.footprints[0].model);
    CHECK(again.footprints[0].model->max[0] == Approx(1.8));
}

TEST_CASE("A board from a repository finds its 3D models beside another revision, by the footprint and by the package", "[3d][kicad]") {
    namespace fs = std::filesystem;
    const fs::path place = fs::temp_directory_path() / "ctrleda-models-test";
    fs::remove_all(place);
    fs::create_directories(place / ".git");
    fs::create_directories(place / "rev-1" / "3d");
    fs::create_directories(place / "rev-2");
    // A square on z = 0 .. 0.1 inch, red, as KiCad writes such files (a unit is a tenth of an inch).
    std::ofstream(place / "rev-1" / "3d" / "odd_part.wrl") << "#VRML V2.0 utf8\nShape { appearance Appearance { material Material { diffuseColor 1 0 0 } }\n"
        "geometry IndexedFaceSet { coord Coordinate { point [ 0 0 0, 1 0 0, 1 1 1, 0 1 1 ] } coordIndex [ 0 1 2 3 -1 ] } }\n";
    const auto part = [](const std::string& name, const std::string& reference, const std::string& model) {
        return "(footprint \"x:" + name + "\" (layer \"F.Cu\") (at 10 10) (fp_text reference \"" + reference + "\" (at 0 0) (layer \"F.SilkS\"))"
               " (pad \"1\" smd rect (at -0.5 0) (size 0.5 0.5) (layers \"F.Cu\")) (pad \"2\" smd rect (at 0.5 0) (size 0.5 0.5) (layers \"F.Cu\"))" +
               (model.empty() ? "" : " (model \"" + model + "\" (offset (xyz 1 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))") + ")\n";
    };
    const std::string head = "(kicad_pcb (version 20221018) (layers (0 \"F.Cu\" signal) (31 \"B.Cu\" signal))\n";
    std::ofstream(place / "rev-1" / "old.kicad_pcb") << head << part("ODD", "U9", "${KIPRJMOD}/3d/odd_part.wrl") << ")\n";

    mcp::Session session;
    // In the library a real model of the 0402 resistor, its pads a little nearer to each other.
    Footprint chip = test::chip("R1", 0, 0);
    chip.name = "R_0402";
    chip.pads[0].offset.x = fromMm(-0.45);
    chip.pads[1].offset.x = fromMm(0.45);
    chip.model = test::blockModel(1.0, 0.5, 0.35);
    session.library["R_0402"] = chip;
    io::importKicadBoard(head + part("ODD", "U1", "") + part("ODD", "U2", "${KIPRJMOD}/lost/odd_part.step") + part("R_0402_5MIL_DWS", "R1", "") + part("LOGO", "G1", "") + ")\n", session.board);
    CHECK(session.modelsForKicadBoard((place / "rev-2").string()) == 3);
    REQUIRE(session.board.footprints.size() == 4);
    REQUIRE(session.board.footprints[0].model);   // named by the other board only
    CHECK(session.board.footprints[0].model->min[0] == Approx(1));
    CHECK(session.board.footprints[0].model->max[0] == Approx(3.54));
    CHECK(session.board.footprints[0].model->colours.front() == 0xff0000);
    CHECK(session.board.footprints[1].model);     // the path is gone, the file lies elsewhere in the repository
    CHECK(session.board.footprints[2].model == chip.model);
    CHECK_FALSE(session.board.footprints[3].model);   // nothing is made up
    fs::remove_all(place);
}

TEST_CASE("Without the graphics card the 3D picture is lit as the card lights it, a block throwing its shadow", "[3d]") {
    // A grey floor, 40 mm square, and a block 4 mm high standing on its middle.
    io::Scene scene;
    const auto quad = [&](io::Vec3 a, io::Vec3 b, io::Vec3 c, io::Vec3 d, std::uint32_t colour, std::uint32_t id) {
        scene.triangles.push_back({a, b, c, colour, 1, id});
        scene.triangles.push_back({a, c, d, colour, 1, id});
    };
    quad({-20, -20, 0}, {20, -20, 0}, {20, 20, 0}, {-20, 20, 0}, 0x808080, 1);
    const double h = 4, r = 3;
    quad({-r, -r, h}, {r, -r, h}, {r, r, h}, {-r, r, h}, 0x404040, 2);
    quad({-r, -r, 0}, {r, -r, 0}, {r, -r, h}, {-r, -r, h}, 0x404040, 2);
    quad({r, -r, 0}, {r, r, 0}, {r, r, h}, {r, -r, h}, 0x404040, 2);
    quad({r, r, 0}, {-r, r, 0}, {-r, r, h}, {r, r, h}, 0x404040, 2);
    quad({-r, r, 0}, {-r, -r, 0}, {-r, -r, h}, {-r, r, h}, 0x404040, 2);
    scene.bounds = {{-20, -20, 0}, {20, 20, h}};
    const io::Camera camera = io::fitCamera(scene, 400, 400, -30, 50);
    const io::Frame flat = io::render(scene, camera, 0x101010, 1, false);
    const io::Frame lit = io::render(scene, camera, 0x101010, 1, true);
    REQUIRE(flat.ids == lit.ids);  // what is where does not depend on the light

    // On the floor, the light is the same everywhere flat; lit, a part of it lies in the block's shadow.
    const auto brightness = [](const io::Frame& f, std::size_t at) { return f.rgb[at * 3] + f.rgb[at * 3 + 1] + f.rgb[at * 3 + 2]; };
    int darkest = 1000, brightest = 0, flatLow = 1000, flatHigh = 0;
    for (std::size_t at = 0; at < lit.ids.size(); ++at) {
        if (lit.ids[at] != 1) continue;
        darkest = std::min(darkest, brightness(lit, at)), brightest = std::max(brightest, brightness(lit, at));
        flatLow = std::min(flatLow, brightness(flat, at)), flatHigh = std::max(flatHigh, brightness(flat, at));
    }
    CHECK(flatHigh - flatLow <= 3);
    CHECK(darkest < brightest * 0.8);  // a quarter of the key light, seen through the gamma of the screen
}

TEST_CASE("A blind via is a hole on the face it starts on only, a buried one is not seen", "[3d]") {
    Board board;
    board.copperLayers = 4;
    board.setRectangularOutline(fromMm(40), fromMm(20));
    const int net = board.addNet("A");
    const auto holes = [&](double x) {
        // The dark discs of drilled holes, above and below the board, near x.
        std::pair<bool, bool> found{false, false};
        for (const io::Triangle& triangle : io::buildScene(board).triangles) {
            if (triangle.colour != 0x0c0f14 || std::abs(triangle.a.x - x) > 1) continue;
            (triangle.a.z > 0 ? found.first : found.second) = true;
        }
        return found;
    };
    const auto add = [&](double x, int first, int last) {
        Via via{net, {fromMm(x), fromMm(10)}, fromMm(0.6), fromMm(0.3)};
        setViaLayers(board, via, first, last);
        board.vias.push_back(via);
    };
    add(5, 0, 1);
    add(15, 2, 3);
    add(25, 1, 2);
    board.vias.push_back({net, {fromMm(35), fromMm(10)}, fromMm(0.6), fromMm(0.3)});
    CHECK(holes(5) == std::pair{true, false});
    CHECK(holes(15) == std::pair{false, true});
    CHECK(holes(25) == std::pair{false, false});
    CHECK(holes(35) == std::pair{true, true});
}

TEST_CASE("The name of a part under a taller one, or on the side turned away, is not written in 3D") {
    Board board = smallBoard();
    io::Camera camera;
    const auto names = [&](double pitch) {
        camera.pitch = pitch;
        std::string all;
        for (const io::PartName& name : io::partNamesInSight(board, camera)) all += board.footprints[static_cast<std::size_t>(name.footprint)].reference + " ";
        return all;
    };
    CHECK(names(50) == "R1 U1 ");
    CHECK(names(-50) == "");
    // A connector standing over the resistor hides its name, from above as from the side.
    board.footprints[1].position = {fromMm(10), fromMm(10)};
    board.footprints[1].model = test::blockModel(12, 12, 8);
    CHECK(names(90) == "U1 ");
    CHECK(names(35) == "U1 ");
    board.footprints[1].rotation = 45;
    CHECK(names(90) == "U1 ");
    // On the back the resistor is read from below.
    board.footprints[0].side = Side::Back;
    CHECK(names(50) == "U1 ");
    CHECK(names(-50) == "R1 ");
}

TEST_CASE("A KiCad footprint with several models gets all that are shown", "[3d][step][io]") {
    if (!step::available()) return;
    Board board;
    io::importKicadBoard(R"((kicad_pcb (version 20240108) (net 0 "")
      (gr_rect (start 0 0) (end 40 20) (layer "Edge.Cuts"))
      (footprint "Package_DIP:X" (layer "F.Cu") (at 10 10) (property "Reference" "U1" (at 0 0) (layer "F.SilkS"))
        (pad "1" smd rect (at 0 0) (size 1 1) (layers "F.Cu"))
        (model "${KICAD6_3DMODEL_DIR}/a/R_0603.wrl" (hide yes) (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))
        (model "${KICAD6_3DMODEL_DIR}/a/R_0603.wrl" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))
        (model "${KICAD6_3DMODEL_DIR}/a/R_0603.wrl" (offset (xyz 0 0 5)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0))))))", board);
    REQUIRE(board.footprints.size() == 1);
    REQUIRE(board.footprints[0].furtherModels.size() == 1);
    // Kept through a file while the models are not found.
    Board read = io::readBoard(io::writeBoard(board));
    REQUIRE(read.footprints[0].furtherModels == board.footprints[0].furtherModels);
    REQUIRE(step::kicadModels(read, {std::string(CTRLEDA_TEST_DATA)}) == 1);
    const Footprint& part = read.footprints[0];
    const auto single = step::readStep(std::string(CTRLEDA_TEST_DATA) + "/R_0603.step");
    REQUIRE(part.model);
    CHECK(part.furtherModels.empty());
    CHECK(part.model->triangles() == 2 * single->triangles());
    CHECK(std::abs(part.model->max[2] - single->max[2] - 5) < 1e-4);
}

TEST_CASE("Models KiCad 10 gave another name are found by the old one", "[3d][step]") {
    if (!step::available()) return;
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "ctrleda-renamed-models";
    fs::remove_all(folder);
    fs::create_directories(folder);
    fs::copy_file(std::string(CTRLEDA_TEST_DATA) + "/R_0603.step", folder / "DSUB-9_Pins_Horizontal.step");
    fs::copy_file(std::string(CTRLEDA_TEST_DATA) + "/R_0603.step", folder / "D_DO-15_Vertical_CathodeUp.step");
    step::ModelFinder finder(folder.string());
    CHECK(finder.find("${KICAD6_3DMODEL_DIR}/Connector_Dsub.3dshapes/DSUB-9_Male_Horizontal.wrl"));
    CHECK(finder.find("D_DO-15_Vertical_KathodeUp.wrl"));
    CHECK_FALSE(finder.find("DSUB-9_Female_Horizontal.wrl"));
    fs::remove_all(folder);
}

TEST_CASE("Filled shapes of the silkscreen are filled in 3D", "[3d]") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    FootprintGraphic shape;
    shape.kind = FootprintGraphic::Kind::Polygon;
    shape.width = fromMm(0.01);
    // A U: its corners do not go round one middle.
    for (const auto& [x, y] : {std::pair{10, 10}, {30, 10}, {30, 20}, {25, 20}, {25, 15}, {15, 15}, {15, 20}, {10, 20}}) shape.points.push_back({fromMm(x), fromMm(y)});
    board.drawings.push_back(shape);
    const auto ink = [&] {
        double sum = 0;
        for (const io::Triangle& t : io::buildScene(board).triangles) {
            if (std::abs(t.a.z - toMm(board.thickness) - 0.025) > 1e-6 || std::abs(t.b.z - t.a.z) > 1e-6 || std::abs(t.c.z - t.a.z) > 1e-6) continue;
            sum += std::abs((t.b.x - t.a.x) * (t.c.y - t.a.y) - (t.b.y - t.a.y) * (t.c.x - t.a.x)) / 2;
        }
        return sum;
    };
    const double outline = ink();
    CHECK(outline < 12);
    board.drawings[0].filled = true;
    CHECK(ink() - outline == Approx(150));
}

TEST_CASE("The 3D picture is cut by a plane and its cut faces are closed", "[3d]") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    Footprint part = basicFootprints().at("R_0603");
    part.reference = "U1", part.position = {fromMm(20), fromMm(15)};
    // A closed box 10 x 10 x 6 mm, each side of two triangles.
    Mesh3 mesh;
    const float p[8][3] = {{-5, -5, 0}, {5, -5, 0}, {-5, 5, 0}, {5, 5, 0}, {-5, -5, 6}, {5, -5, 6}, {-5, 5, 6}, {5, 5, 6}};
    const int faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
    for (const auto& f : faces) {
        for (int k : {0, 1, 2, 0, 2, 3}) mesh.vertices.insert(mesh.vertices.end(), {p[f[k]][0], p[f[k]][1], p[f[k]][2]});
    }
    mesh.colours.assign(mesh.vertices.size() / 9, 0x202020);
    part.model = finishMesh(mesh);
    board.footprints.push_back(part);
    const io::Scene whole = io::buildScene(board);
    io::Cutter cutter(whole, board);
    // The area of what lies in the plane itself, of one part and of the board.
    const auto closed = [](const io::Scene& scene, const io::Section& section, io::Pick kind) {
        double sum = 0;
        for (const io::Triangle& t : scene.triangles) {
            const auto at = [&](Vec3 v) { return section.axis == 0 ? v.x : section.axis == 1 ? v.y : v.z; };
            if (io::pickKind(t.id) != kind || std::abs(at(t.a) - section.at) > 1e-9 || std::abs(at(t.b) - section.at) > 1e-9 || std::abs(at(t.c) - section.at) > 1e-9) continue;
            const Vec3 u{t.b.x - t.a.x, t.b.y - t.a.y, t.b.z - t.a.z}, v{t.c.x - t.a.x, t.c.y - t.a.y, t.c.z - t.a.z};
            sum += std::sqrt(std::pow(u.y * v.z - u.z * v.y, 2) + std::pow(u.z * v.x - u.x * v.z, 2) + std::pow(u.x * v.y - u.y * v.x, 2)) / 2;
        }
        return sum;
    };
    const double thick = toMm(board.thickness);
    for (int axis = 0; axis < 3; ++axis) {
        for (bool flip : {false, true}) {
            CAPTURE(axis, flip);
            io::Section section{true, axis, axis == 0 ? 21.0 : axis == 1 ? 16.0 : thick + 2, flip};
            const io::Scene cut = cutter.cut(section);
            for (const io::Triangle& t : cut.triangles) {
                for (Vec3 v : {t.a, t.b, t.c}) {
                    const double d = (axis == 0 ? v.x : axis == 1 ? v.y : v.z) - section.at;
                    REQUIRE(((axis == 1) != flip ? d : -d) >= -1e-9);
                }
            }
            CHECK(closed(cut, section, io::Pick::Footprint) == Approx(axis == 2 ? 100 : 60).epsilon(0.001));
            CHECK(closed(cut, section, io::Pick::Board) == Approx(axis == 0 ? 30 * thick : axis == 1 ? 40 * thick : 0).epsilon(0.001));
        }
    }
    // Through a hole: the board is missing there. In the board itself its laminate is seen, less the hole.
    Footprint hole = part;
    hole.model.reset();
    hole.reference = "H1", hole.position = {fromMm(5), fromMm(15)};
    hole.pads.clear();
    Pad drilled;
    drilled.type = PadType::Mechanical, drilled.shape = PadShape::Circle;
    drilled.width = drilled.height = drilled.drill = fromMm(4);
    hole.pads.push_back(drilled);
    board.footprints.push_back(hole);
    const io::Scene drilledScene = io::buildScene(board);
    io::Cutter second(drilledScene, board);
    const io::Section across{true, 1, 15, false}, level{true, 2, thick / 2, false};
    CHECK(closed(second.cut(across), across, io::Pick::Board) == Approx(36 * thick).epsilon(0.001));
    CHECK(closed(second.cut(level), level, io::Pick::Board) == Approx(40 * 30 - 3.14159 * 4).epsilon(0.001));
    CHECK(second.cut({}).triangles.size() == drilledScene.triangles.size());
}

TEST_CASE("Each kind of thing in the 3D picture is made as clear as wanted", "[3d]") {
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(30));
    io::Scene scene = io::buildScene(board);
    io::Opacity opacity;
    opacity.board = 0;
    io::setOpacity(scene, opacity);
    const io::Camera camera = io::fitCamera(scene, 200, 150);
    const auto seen = [&] {
        const io::Frame frame = io::render(scene, camera, 0, 1);
        return std::count_if(frame.ids.begin(), frame.ids.end(), [](std::uint32_t id) { return id != 0; });
    };
    CHECK(seen() == 0);
    io::setOpacity(scene, {});
    CHECK(seen() > 1000);
    // Past straight above the board goes on turning over: at 130 degrees it is upside down, seen from behind.
    io::Camera over = camera;
    over.pitch = 130;
    Vec3 right, up, forward;
    io::cameraAxes(over, right, up, forward);
    CHECK(forward.z < 0);
    CHECK(up.z < 0);
}

TEST_CASE("Two components collide by their shapes, not by the boxes around them") {
    // An L lying on its back and a block in its corner: the boxes overlap, the shapes do not.
    const auto block = [](std::vector<float>& to, float x0, float y0, float z0, float x1, float y1, float z1) {
        const float p[8][3] = {{x0, y0, z0}, {x1, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {x0, y0, z1}, {x1, y0, z1}, {x0, y1, z1}, {x1, y1, z1}};
        const int faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (const auto& f : faces) for (int k : {0, 1, 2, 0, 2, 3}) to.insert(to.end(), {p[f[k]][0], p[f[k]][1], p[f[k]][2]});
    };
    Board board;
    board.setRectangularOutline(fromMm(40), fromMm(40));
    Mesh3 corner, cube;
    block(corner.vertices, -5, -5, 0, 5, 5, 1);
    block(corner.vertices, -5, -5, 1, -3, 5, 10);
    block(cube.vertices, -2, -2, 0, 2, 2, 4);
    for (Mesh3* mesh : {&corner, &cube}) mesh->colours.assign(mesh->vertices.size() / 9, 0x808080);
    Footprint a = basicFootprints().at("R_0603"), b = a;
    a.reference = "A", a.position = {fromMm(20), fromMm(20)}, a.model = std::make_shared<Mesh3>(*finishMesh(corner));
    b.reference = "B", b.position = {fromMm(20), fromMm(20)}, b.model = std::make_shared<Mesh3>(*finishMesh(cube));
    board.footprints = {a, b};
    REQUIRE(findCollisions(board).size() == 1);   // it stands in the floor of the corner
    Mesh3 raised;
    block(raised.vertices, -2, -2, 1.5f, 2, 2, 5.5f);
    raised.colours.assign(raised.vertices.size() / 9, 0x808080);
    board.footprints[1].model = std::make_shared<Mesh3>(*finishMesh(raised));
    REQUIRE(findCollisions(board).empty());
    board.footprints[1].position.x = fromMm(18.5);   // into the upright leg
    REQUIRE(findCollisions(board).size() == 1);
}
