#include <algorithm>
#include <filesystem>
#include <map>
#include <mutex>

#include "ctrlboard/core/BoardShape.h"
#include "ctrlboard/core/Mechanical.h"
#include "ctrlboard/io/BoardFile.h"
#include "ctrlboard/io/View3d.h"

// Boards that share one enclosure: each is in a file of its own and shows the others as 3D models.

namespace ctrlboard::io {

using namespace ctrlboard::core;

std::shared_ptr<const Mesh3> boardMesh(const Board& board) {
    Board bare = board;
    const int box = enclosureFootprint(board);
    Vec3 middle{0, 0, toMm(board.thickness)};
    if (box >= 0) {
        const Point at = board.footprints[static_cast<std::size_t>(box)].position;
        middle.x = toMm(at.x), middle.y = toMm(at.y);
    } else if (!board.outline.empty()) {
        const OutlineSize size = outlineSize(board.outline);
        middle.x = toMm(size.low.x + size.high.x) / 2, middle.y = toMm(size.low.y + size.high.y) / 2;
    }
    // The enclosure itself and what else is in it are drawn by the board that asks.
    for (Footprint& footprint : bare.footprints) {
        if (isEnclosure(footprint)) footprint.model.reset(), footprint.neighbours.clear();
    }
    SceneOptions options;
    options.dimensions = options.labels = options.parts = false;
    const Scene scene = buildScene(bare, options);
    Mesh3 mesh;
    mesh.source = "board";
    mesh.vertices.reserve(scene.triangles.size() * 9);
    mesh.normals.reserve(scene.triangles.size() * 9);
    mesh.colours.reserve(scene.triangles.size());
    for (const Triangle& t : scene.triangles) {
        for (const Vec3& p : {t.a, t.b, t.c}) {
            mesh.vertices.push_back(static_cast<float>(p.x - middle.x));
            mesh.vertices.push_back(static_cast<float>(p.y - middle.y));
            mesh.vertices.push_back(static_cast<float>(p.z - middle.z));
        }
        const Vec3 u{t.b.x - t.a.x, t.b.y - t.a.y, t.b.z - t.a.z}, v{t.c.x - t.a.x, t.c.y - t.a.y, t.c.z - t.a.z};
        const Vec3 face{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        const auto none = [](Vec3 n) { return n.x == 0 && n.y == 0 && n.z == 0; };
        const bool smooth = !none(t.na) && !none(t.nb) && !none(t.nc);
        for (const Vec3& n : {smooth ? t.na : face, smooth ? t.nb : face, smooth ? t.nc : face}) {
            mesh.normals.push_back(static_cast<float>(n.x)), mesh.normals.push_back(static_cast<float>(n.y)), mesh.normals.push_back(static_cast<float>(n.z));
        }
        mesh.colours.push_back(t.colour);
    }
    for (int k = 0; k < 3; ++k) mesh.min[k] = 1e9f, mesh.max[k] = -1e9f;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        mesh.min[i % 3] = std::min(mesh.min[i % 3], mesh.vertices[i]);
        mesh.max[i % 3] = std::max(mesh.max[i % 3], mesh.vertices[i]);
    }
    return std::make_shared<const Mesh3>(std::move(mesh));
}

std::vector<std::string> readNeighbours(Board& board, const std::string& folder) {
    struct Kept {
        std::filesystem::file_time_type time;
        std::shared_ptr<const Mesh3> mesh;
    };
    static std::mutex lock;
    static std::map<std::string, Kept> kept;
    std::vector<std::string> missing;
    for (Footprint& footprint : board.footprints) {
        for (EnclosureNeighbour& other : footprint.neighbours) {
            const std::filesystem::path given = std::filesystem::path(other.file);
            const std::filesystem::path path = (given.is_absolute() ? given : std::filesystem::path(folder) / given).lexically_normal();
            std::error_code error;
            const auto time = std::filesystem::last_write_time(path, error);
            const std::lock_guard<std::mutex> hold(lock);
            if (!error) {
                if (const auto found = kept.find(path.string()); found != kept.end() && found->second.time == time) {
                    other.mesh = found->second.mesh;
                    continue;
                }
            }
            try {
                if (error) throw std::runtime_error("missing");
                other.mesh = boardMesh(loadBoard(path.string()));
                kept[path.string()] = {time, other.mesh};
            } catch (const std::exception&) {
                other.mesh.reset();
                missing.push_back(other.file);
            }
        }
    }
    return missing;
}

}  // namespace ctrlboard::io
