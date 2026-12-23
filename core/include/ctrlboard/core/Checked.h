#pragma once

// What every file that comes from somewhere else goes through, whatever format it has: numbers that must be numbers,
// places that must be on a board, sizes that must fit the memory, and at the end the whole board or model. A file
// that fails is refused with words that say why (std::runtime_error); nothing of it is kept.

#include <cstddef>
#include <string>
#include <vector>

#include "ctrlboard/core/Geometry.h"

namespace ctrlboard::core {

class Board;
struct Mesh3;
struct Schematic;

// More than any real design has by ten times or so, less than what brings a computer to its knees.
struct ImportLimits {
    static constexpr std::size_t fileBytes = std::size_t{1} << 30;       // of one file
    static constexpr std::size_t unpackedBytes = std::size_t{1} << 30;   // of all files in an archive
    static constexpr std::size_t xmlBytes = std::size_t{256} << 20;
    static constexpr std::size_t xmlElements = 5'000'000;
    static constexpr std::size_t xmlAttributes = 25'000'000;             // of all elements together
    static constexpr std::size_t xmlDepth = 1000;
    static constexpr std::size_t meshTriangles = 20'000'000;
};

// Throws when a file is larger than that. `name` is what it is called.
void checkFileSize(std::size_t bytes, std::size_t most, const std::string& name);

// The number a text begins with, `otherwise` when it begins with none. Infinity, "nan" and a number too large to be
// held are refused.
double checkedNumber(const std::string& text, double otherwise = 0);
// The same for a text that must be a number and nothing else; empty: `otherwise`.
double checkedWholeNumber(const std::string& text, double otherwise = 0);

// Nanometres as the board keeps them; refused when it is no number, or further than a board reaches (kFurthest).
Coord checkedCoord(double nm);

// Refuses a board with places out of reach, nets or layers it does not have, or numbers that are none. What only
// breaks a rule of making boards is not looked at: the rule check tells of that.
void checkBoard(const Board& board);
void checkSchematic(const Schematic& schematic);

// Refuses a model with corners that are no numbers or further than a board reaches, or with too many triangles.
void checkMesh(const Mesh3& mesh);
void checkCorners(const std::vector<float>& vertices);   // the same for bare triangles, nine numbers each

}  // namespace ctrlboard::core
