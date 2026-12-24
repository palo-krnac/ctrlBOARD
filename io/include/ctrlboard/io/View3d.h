#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ctrlboard/core/Board.h"
#include "ctrlboard/core/Model3d.h"
#include "ctrlboard/io/Style.h"

// The 3D picture of a board. It is drawn by the program itself, point by
// point, without a graphics card: the window, the MCP server and the tests
// get exactly the same picture, on any computer.

namespace ctrlboard::io {

using core::Vec3;

// Where the board is looked at from. Parallel projection: equal lengths stay
// equal on the screen, as in a drawing.
struct Camera {
    Vec3 target;        // the point at the middle of the picture, mm
    double yaw = -30;   // degrees around the vertical axis
    double pitch = 50;  // degrees above the board; 90 = straight from above, like the 2D view
    double scale = 10;  // pixels per millimetre
    int width = 800;
    int height = 500;

    // Screen position (pixels) and depth (mm, larger = farther) of a point.
    Vec3 project(Vec3 point) const;
    // The point seen at a screen position at this depth (Frame::depth).
    Vec3 pointAt(double x, double y, double depth) const;
    // The point of the level plane at height `z` that is seen at a screen position.
    Vec3 unproject(double x, double y, double z) const;
};

// What a point of the picture belongs to.
enum class Pick : std::uint32_t { None = 0, Footprint = 1, Part = 2, Board = 3, Dimension = 4 };
inline std::uint32_t pickId(Pick kind, int index) {
    return (static_cast<std::uint32_t>(kind) << 24) | static_cast<std::uint32_t>(index);
}
inline Pick pickKind(std::uint32_t id) { return static_cast<Pick>(id >> 24); }
inline int pickIndex(std::uint32_t id) { return static_cast<int>(id & 0xffffff); }

// What a surface is made of, for how it shines when drawn by the graphics card.
enum class Material : std::uint8_t { Matte = 0, Mask = 1, Metal = 2, Plastic = 3 };

struct Triangle {
    Vec3 a, b, c;
    std::uint32_t colour = 0;  // 0xrrggbb
    float opacity = 1;
    std::uint32_t id = 0;
    // The way the surface faces at each corner, for a curved surface lit smoothly across its triangles;
    // all zero for a flat triangle, lit by its own face.
    Vec3 na, nb, nc;
    Material material = Material::Matte;
};

struct Line {
    Vec3 a, b;
    std::uint32_t colour = 0;
    float width = 1;  // pixels
    std::uint32_t id = 0;
};

// A number written into the picture (the value of a dimension).
struct Label {
    Vec3 at;
    std::string text;  // digits, '.', '-'
    std::uint32_t colour = 0;
    std::uint32_t id = 0;
};

struct Scene {
    std::vector<Triangle> triangles;
    std::vector<Line> lines;
    std::vector<Label> labels;
    core::Bounds3 bounds;
};

struct SceneOptions {
    DrawingStyle style = drawingStyle();
    // Green board, tinned pads, white print and components in the colours
    // they have in real life. Off: the colours of the 2D drawing and plain blocks.
    bool realistic = true;
    bool parts = true;         // mechanical parts
    bool dimensions = true;
    bool labels = true;        // write the values of the dimensions into the picture
    std::uint32_t selected = 0;  // drawn in the accent colour
};

Scene buildScene(const core::Board& board, const SceneOptions& options = {});

// A dimension as it is drawn: the measured line, the two lines leading to
// it and its text ("12.50").
struct DimensionDrawing {
    Vec3 from, to;          // ends of the measured line
    Vec3 fromRef, toRef;    // where the leading lines start
    std::string text;
    bool valid = false;     // false when a thing it names is gone
};
DimensionDrawing dimensionDrawing(const core::Board& board, int index);

// The directions of the camera in the board's millimetres: to the right of the picture, up in it, and
// into it (the way it looks).
void cameraAxes(const Camera& camera, Vec3& right, Vec3& up, Vec3& forward);

// A camera that shows the whole scene.
// Where the name of each part is written in the 3D picture: on the side of its body away from the board, and only
// when that place is in sight - not under a taller part and not on the side of the board that is turned away.
struct PartName {
    int footprint = 0;
    Vec3 at;
};
std::vector<PartName> partNamesInSight(const core::Board& board, const Camera& camera);
Camera fitCamera(const Scene& scene, int width, int height, double yaw = -30, double pitch = 50);

struct Frame {
    int width = 0, height = 0;
    std::vector<unsigned char> rgb;    // three bytes per point
    std::vector<std::uint32_t> ids;    // what each point belongs to (pickId)
    std::vector<float> depth;          // how far each point is (Camera::project), infinite where nothing is
};

// `samples` 2 smooths the edges (four times the work), 1 is for while the view moves. `lit`: lit as the
// graphics card lights it (two lights, the shine of each material, shadows from the key light); without it
// each surface is lit flat by one light (quicker, for what only needs the ids).
Frame render(const Scene& scene, const Camera& camera, std::uint32_t background, int samples = 2, bool lit = true);

std::string encodePng(const Frame& frame);

std::uint32_t colourOf(const std::string& text);  // "#rrggbb"

}  // namespace ctrlboard::io
