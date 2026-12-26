#include "ctrleda/io/ModelFile.h"

#include "ctrleda/core/Checked.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

namespace ctrleda::io {
namespace {

constexpr char kMagic[] = "CTRLMDL1";

// Numbers are written low byte first, whatever the computer.
template <typename T>
void put(std::string& out, T value) {
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        out += static_cast<char>((static_cast<std::uint64_t>(value) >> (8 * i)) & 0xff);
    }
}
void putFloat(std::string& out, float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    put<std::uint32_t>(out, bits);
}

struct Cursor {
    const std::string& data;
    std::size_t at = 0;
    template <typename T>
    T get() {
        if (at + sizeof(T) > data.size()) {
            throw std::runtime_error("The model file is cut short");
        }
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            value |= static_cast<std::uint64_t>(static_cast<unsigned char>(data[at + i])) << (8 * i);
        }
        at += sizeof(T);
        return static_cast<T>(value);
    }
    float getFloat() {
        const std::uint32_t bits = get<std::uint32_t>();
        float value;
        std::memcpy(&value, &bits, 4);
        return value;
    }
};

std::string pack(const core::Mesh3& mesh) {
    std::string out;
    float span[3];
    for (int i = 0; i < 3; ++i) {
        span[i] = std::max(mesh.max[i] - mesh.min[i], 1e-9f);
    }
    // Corners shared by triangles are stored once.
    std::unordered_map<std::uint64_t, std::uint32_t> known;
    std::vector<std::uint16_t> corners;
    std::vector<std::uint32_t> indices;
    indices.reserve(mesh.vertices.size() / 3);
    for (std::size_t i = 0; i + 2 < mesh.vertices.size(); i += 3) {
        std::uint16_t q[3];
        for (int k = 0; k < 3; ++k) {
            q[k] = static_cast<std::uint16_t>(std::lround(std::clamp((mesh.vertices[i + k] - mesh.min[k]) / span[k], 0.0f, 1.0f) * 65535.0f));
        }
        const std::uint64_t key = (static_cast<std::uint64_t>(q[0]) << 32) | (static_cast<std::uint64_t>(q[1]) << 16) | q[2];
        const auto found = known.find(key);
        if (found != known.end()) {
            indices.push_back(found->second);
        } else {
            const std::uint32_t index = static_cast<std::uint32_t>(corners.size() / 3);
            known.emplace(key, index);
            corners.insert(corners.end(), {q[0], q[1], q[2]});
            indices.push_back(index);
        }
    }
    const std::uint32_t cornerCount = static_cast<std::uint32_t>(corners.size() / 3);
    put<std::uint32_t>(out, static_cast<std::uint32_t>(mesh.triangles()));
    put<std::uint32_t>(out, cornerCount);
    for (int i = 0; i < 3; ++i) putFloat(out, mesh.min[i]);
    for (int i = 0; i < 3; ++i) putFloat(out, mesh.max[i]);
    for (std::uint16_t value : corners) put<std::uint16_t>(out, value);
    for (std::uint32_t index : indices) {
        if (cornerCount <= 65536) {
            put<std::uint16_t>(out, static_cast<std::uint16_t>(index));
        } else {
            put<std::uint32_t>(out, index);
        }
    }
    // Colours as runs: most models have a handful.
    std::string runs;
    std::uint32_t count = 0;
    for (std::size_t i = 0; i < mesh.colours.size();) {
        std::size_t end = i;
        while (end < mesh.colours.size() && mesh.colours[end] == mesh.colours[i]) ++end;
        put<std::uint32_t>(runs, static_cast<std::uint32_t>(end - i));
        put<std::uint32_t>(runs, mesh.colours[i]);
        ++count;
        i = end;
    }
    put<std::uint32_t>(out, count);
    out += runs;
    return out;
}

std::shared_ptr<const core::Mesh3> unpack(const std::string& blob, const std::string& name) {
    Cursor in{blob};
    const std::uint32_t triangles = in.get<std::uint32_t>();
    const std::uint32_t cornerCount = in.get<std::uint32_t>();
    float low[3], high[3];
    for (float& v : low) v = in.getFloat();
    for (float& v : high) v = in.getFloat();
    for (int k = 0; k < 3; ++k) {
        constexpr float most = static_cast<float>(core::kFurthest / core::kNmPerMm);
        if (!(low[k] >= -most && low[k] <= high[k] && high[k] <= most)) throw std::runtime_error("The model file is damaged");
    }
    if (static_cast<std::uint64_t>(cornerCount) * 6 + static_cast<std::uint64_t>(triangles) * 6 > blob.size()) {
        throw std::runtime_error("The model file is damaged");
    }
    std::vector<float> corners(static_cast<std::size_t>(cornerCount) * 3);
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const int k = static_cast<int>(i % 3);
        corners[i] = low[k] + in.get<std::uint16_t>() / 65535.0f * (high[k] - low[k]);
    }
    core::Mesh3 mesh;
    mesh.source = name;
    mesh.vertices.reserve(static_cast<std::size_t>(triangles) * 9);
    for (std::size_t i = 0; i < static_cast<std::size_t>(triangles) * 3; ++i) {
        const std::uint32_t index = cornerCount <= 65536 ? in.get<std::uint16_t>() : in.get<std::uint32_t>();
        if (index >= cornerCount) {
            throw std::runtime_error("The model file is damaged");
        }
        mesh.vertices.insert(mesh.vertices.end(), {corners[index * 3], corners[index * 3 + 1], corners[index * 3 + 2]});
    }
    const std::uint32_t runs = in.get<std::uint32_t>();
    if (static_cast<std::uint64_t>(runs) * 8 > blob.size() - in.at) throw std::runtime_error("The model file is damaged");
    for (std::uint32_t r = 0; r < runs; ++r) {
        const std::uint32_t length = in.get<std::uint32_t>();
        const std::uint32_t colour = in.get<std::uint32_t>();
        if (mesh.colours.size() + length > triangles) {
            throw std::runtime_error("The model file is damaged");
        }
        mesh.colours.insert(mesh.colours.end(), length, colour);
    }
    return core::finishMesh(std::move(mesh));
}

}  // namespace

void writeModelFile(const std::string& path, const std::map<std::string, std::shared_ptr<const core::Mesh3>>& models) {
    ModelFileWriter writer(path);
    std::map<std::string, std::shared_ptr<const core::Mesh3>> named;
    for (const auto& [name, mesh] : models) named[name] = writer.add(*mesh);
    writer.write(named);
}

ModelFileWriter::ModelFileWriter(const std::string& path)
    : m_path(path), m_aside(path + ".part", std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc) {
    if (!m_aside) throw std::runtime_error("Cannot write " + path);
}

ModelFileWriter::~ModelFileWriter() {
    m_aside.close();
    std::remove((m_path + ".part").c_str());
}

std::shared_ptr<const core::Mesh3> ModelFileWriter::add(const core::Mesh3& mesh) {
    const std::string packed = pack(mesh);
    m_aside.write(packed.data(), static_cast<std::streamsize>(packed.size()));
    if (!m_aside) throw std::runtime_error("Cannot write " + m_path);
    auto stands = std::make_shared<core::Mesh3>();
    stands->source = mesh.source;
    std::copy(mesh.min, mesh.min + 3, stands->min);
    std::copy(mesh.max, mesh.max + 3, stands->max);
    m_places[stands.get()] = {stands, m_end, static_cast<std::uint32_t>(packed.size())};
    m_end += packed.size();
    return stands;
}

void ModelFileWriter::write(const std::map<std::string, std::shared_ptr<const core::Mesh3>>& models) {
    std::uint64_t offset = 8 + 4;
    for (const auto& [name, mesh] : models) offset += 2 + name.size() + 8 + 4;
    std::string head(kMagic, 8);
    put<std::uint32_t>(head, static_cast<std::uint32_t>(models.size()));
    for (const auto& [name, mesh] : models) {
        const std::uint32_t size = m_places.at(mesh.get()).size;
        put<std::uint16_t>(head, static_cast<std::uint16_t>(name.size()));
        head += name;
        put<std::uint64_t>(head, offset);
        put<std::uint32_t>(head, size);
        offset += size;
    }
    std::ofstream out(m_path, std::ios::binary);
    out << head;
    m_aside.flush();
    std::string blob;
    for (const auto& [name, mesh] : models) {
        const Place& place = m_places.at(mesh.get());
        blob.resize(place.size);
        m_aside.seekg(static_cast<std::streamoff>(place.offset));
        m_aside.read(blob.data(), static_cast<std::streamsize>(blob.size()));
        out.write(blob.data(), static_cast<std::streamsize>(blob.size()));
    }
    m_aside.seekp(0, std::ios::end);
    out.close();
    if (!m_aside || !out) throw std::runtime_error("Cannot write " + m_path);
}

namespace {

// An entry takes 14 bytes and its name.
constexpr std::uint64_t kSmallestEntry = 2 + 8 + 4;

}  // namespace

std::function<void(const FarModel&)> ModelFile::wanted;

std::uint64_t modelListSize(const std::string& beginning) {
    if (beginning.size() < 12) return 0;
    if (beginning.compare(0, 8, kMagic, 8) != 0) throw std::runtime_error("Not a ctrlEDA model file");
    Cursor cursor{beginning, 8};
    const std::uint32_t count = cursor.get<std::uint32_t>();
    std::uint64_t at = 12;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (at + 2 > beginning.size()) return 0;
        cursor.at = static_cast<std::size_t>(at);
        at += kSmallestEntry + cursor.get<std::uint16_t>();
    }
    return at <= beginning.size() ? at : 0;
}

void writeFarModelFile(const std::string& path, const std::string& url, const std::string& version, std::uint64_t whole, const std::string& list) {
    const std::uint64_t size = modelListSize(list);
    if (size == 0 || whole < size) throw std::runtime_error("The list of models is cut short");
    const std::filesystem::path folder = std::filesystem::path(path + ".d");
    std::error_code error;
    std::filesystem::remove_all(folder, error);
    std::filesystem::create_directories(folder);
    std::ofstream out(folder / "list", std::ios::binary);
    out.write(list.data(), static_cast<std::streamsize>(size));
    std::ofstream note(path, std::ios::binary);
    note << nlohmann::json{{"url", url}, {"version", version}, {"size", whole}}.dump(1) << '\n';
    out.close();
    note.close();
    if (!out || !note) throw std::runtime_error("Cannot write " + path);
}

ModelFile::ModelFile(const std::string& path) : m_path(path) {
    if (std::filesystem::path(path).extension() == ".ctrlfar") {
        std::ifstream note(path, std::ios::binary);
        const nlohmann::json told = nlohmann::json::parse(note, nullptr, false);
        if (!told.is_object() || !told.contains("url") || !told["url"].is_string() || !told.contains("size") || !told["size"].is_number_unsigned()) {
            throw std::runtime_error("The note of a far model file is damaged: " + path);
        }
        m_far = path + ".d";
        m_url = told["url"].get<std::string>();
        m_version = told.contains("version") && told["version"].is_string() ? told["version"].get<std::string>() : std::string();
        m_whole = told["size"].get<std::uint64_t>();
        std::ifstream list(std::filesystem::path(m_far) / "list", std::ios::binary);
        readList(list, m_whole);
        return;
    }
    std::ifstream in(path, std::ios::binary);
    in.seekg(0, std::ios::end);
    const std::uint64_t whole = static_cast<std::uint64_t>(std::max<std::streamoff>(in.tellg(), 0));
    in.seekg(0);
    readList(in, whole);
}

void ModelFile::readList(std::istream& in, std::uint64_t whole) {
    const std::string& path = m_path;
    std::string head(12, '\0');
    if (!in.read(head.data(), 12) || head.compare(0, 8, kMagic, 8) != 0 || whole < 12) {
        throw std::runtime_error("Not a ctrlEDA model file: " + path);
    }
    Cursor start{head, 8};
    const std::uint32_t count = start.get<std::uint32_t>();
    // What more it promises than the file has cannot be there.
    if (count > (whole - 12) / kSmallestEntry) throw std::runtime_error("The model file is damaged: " + path);
    std::uint64_t indexEnd = 12;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string size(2, '\0');
        in.read(size.data(), 2);
        Cursor sizeCursor{size};
        std::string name(sizeCursor.get<std::uint16_t>(), '\0');
        std::string rest(12, '\0');
        if (!in.read(name.data(), static_cast<std::streamsize>(name.size())) || !in.read(rest.data(), 12)) {
            throw std::runtime_error("The model file is cut short: " + path);
        }
        Cursor cursor{rest};
        Entry entry;
        entry.offset = cursor.get<std::uint64_t>();
        entry.size = cursor.get<std::uint32_t>();
        indexEnd += kSmallestEntry + name.size();
        if (entry.offset > whole || entry.size > whole - entry.offset) throw std::runtime_error("The model file is damaged: " + path);
        m_entries[name] = entry;
    }
    // A model lies behind the list, never in it.
    for (const auto& [name, entry] : m_entries) {
        if (entry.offset < indexEnd) throw std::runtime_error("The model file is damaged: " + path);
    }
}

bool ModelFile::coming(const std::string& name) const {
    const auto found = m_entries.find(name);
    std::error_code error;
    return !m_far.empty() && found != m_entries.end() && !std::filesystem::exists(std::filesystem::path(m_far) / std::to_string(found->second.offset), error);
}

std::shared_ptr<const core::Mesh3> ModelFile::load(const std::string& name) {
    const auto found = m_entries.find(name);
    if (found == m_entries.end()) {
        return nullptr;
    }
    if (std::shared_ptr<const core::Mesh3> alive = found->second.loaded.lock()) {
        return alive;
    }
    try {
        const std::string path = m_far.empty() ? m_path : (std::filesystem::path(m_far) / std::to_string(found->second.offset)).string();
        std::ifstream in(path, std::ios::binary);
        if (!m_far.empty() && !in) {
            if (wanted) wanted({m_url, m_version, m_whole, found->second.offset, found->second.size, path});
            return nullptr;
        }
        std::string blob(found->second.size, '\0');
        if (m_far.empty()) in.seekg(static_cast<std::streamoff>(found->second.offset));
        if (!in.read(blob.data(), static_cast<std::streamsize>(blob.size()))) {
            return nullptr;
        }
        const std::shared_ptr<const core::Mesh3> mesh = unpack(blob, name);
        found->second.loaded = mesh;
        return mesh;
    } catch (const std::exception&) {
        return nullptr;
    }
}

}  // namespace ctrleda::io
