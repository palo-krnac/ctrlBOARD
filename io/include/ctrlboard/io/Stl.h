#pragma once

#include <string>
#include <vector>

namespace ctrlboard::io {

// Reads an STL file (binary or text) into nine numbers per triangle.
// `scale` turns the file's unit into millimetres (STL files carry no unit).
// Throws std::runtime_error with a message for the user.
std::vector<float> readStl(const std::string& bytes, double scale = 1.0);

std::string toBase64(const std::string& bytes);
std::string fromBase64(const std::string& text);

}  // namespace ctrlboard::io
