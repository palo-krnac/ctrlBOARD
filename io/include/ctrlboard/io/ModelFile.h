#pragma once

#include <cstdint>
#include <fstream>
#include <map>
#include <memory>
#include <string>

#include "ctrlboard/core/Mechanical.h"

// A .ctrlmodels file: the 3D models of a library, beside its .ctrllib file.
// It is compact (corners are shared and stored as 16-bit steps of the size
// of the model) and a model is read only when a part that uses it is placed:
// a library of thousands of parts costs nothing until then.

namespace ctrlboard::io {

// Writes the models under their names. Throws std::runtime_error.
void writeModelFile(const std::string& path, const std::map<std::string, std::shared_ptr<const core::Mesh3>>& models);

// Puts such a file together one model at a time, so that thousands of models need not be in memory at once: each is
// packed and set aside in a file beside `path` (with the ending .part, gone when the work is done).
class ModelFileWriter {
public:
    explicit ModelFileWriter(const std::string& path);
    ~ModelFileWriter();
    ModelFileWriter(const ModelFileWriter&) = delete;
    ModelFileWriter& operator=(const ModelFileWriter&) = delete;

    // Sets the model aside. What comes back stands for it: its source and size, without triangles.
    std::shared_ptr<const core::Mesh3> add(const core::Mesh3& mesh);
    // Writes the file with the models under their names, each one that add() gave. Throws std::runtime_error.
    void write(const std::map<std::string, std::shared_ptr<const core::Mesh3>>& models);

private:
    struct Place {
        std::shared_ptr<const core::Mesh3> stands;  // kept, so that its address stays its own
        std::uint64_t offset = 0;
        std::uint32_t size = 0;
    };
    std::string m_path;
    std::fstream m_aside;
    std::uint64_t m_end = 0;
    std::map<const core::Mesh3*, Place> m_places;
};

class ModelFile {
public:
    // Reads the list of models of the file. Throws std::runtime_error.
    explicit ModelFile(const std::string& path);

    bool has(const std::string& name) const { return m_entries.count(name) > 0; }
    std::size_t size() const { return m_entries.size(); }
    // The model, read from the file the first time it is asked for; nothing
    // when the file has no model of that name or cannot be read any more.
    std::shared_ptr<const core::Mesh3> load(const std::string& name);

private:
    struct Entry {
        std::uint64_t offset = 0;
        std::uint32_t size = 0;
        std::weak_ptr<const core::Mesh3> loaded;  // shared while something uses it
    };
    std::string m_path;
    std::map<std::string, Entry> m_entries;
};

}  // namespace ctrlboard::io
