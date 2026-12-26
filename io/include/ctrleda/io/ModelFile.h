#pragma once

#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "ctrleda/core/Mechanical.h"

// A .ctrlmodels file: the 3D models of a library, beside its .ctrllib file.
// It is compact (corners are shared and stored as 16-bit steps of the size
// of the model) and a model is read only when a part that uses it is placed:
// a library of thousands of parts costs nothing until then.

namespace ctrleda::io {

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

// A model file that lies on the net: here is only its list of models, and each model once it was fetched. The library
// has a file <name>.ctrlfar (a small JSON: the address, the size and the mark of the version there) and beside it the
// folder <name>.ctrlfar.d with the file "list" - the beginning of the model file - and the models, named by their places.
struct FarModel {
    std::string url;
    std::string version;      // the ETag of the file the list is from
    std::uint64_t whole = 0;  // size of the file there
    std::uint64_t offset = 0;
    std::uint32_t size = 0;
    std::string path;         // where the fetched bytes belong
};

// How many bytes of the beginning of a model file its list takes: 0 when these bytes are not enough to tell. Throws
// std::runtime_error when it is no model file.
std::uint64_t modelListSize(const std::string& beginning);
// Writes the .ctrlfar file and its folder. Throws std::runtime_error.
void writeFarModelFile(const std::string& path, const std::string& url, const std::string& version, std::uint64_t whole, const std::string& list);

class ModelFile {
public:
    // Reads the list of models of the file, a .ctrlmodels or a .ctrlfar. Throws std::runtime_error.
    explicit ModelFile(const std::string& path);

    // Called when a model of a far file is wanted and not here yet; load() gives nothing then, and gives the model when it
    // is asked again after the bytes were put where the call says. Set once at the start, before libraries are read.
    static std::function<void(const FarModel&)> wanted;
    // Whether the model is in this file but not here yet.
    bool coming(const std::string& name) const;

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
    void readList(std::istream& in, std::uint64_t whole);

    std::string m_path;
    std::string m_far;       // the folder of a far file; empty for one that is here
    std::string m_url, m_version;
    std::uint64_t m_whole = 0;
    std::map<std::string, Entry> m_entries;
};

}  // namespace ctrleda::io
