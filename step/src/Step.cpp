#include "ctrlboard/step/Step.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <stdexcept>

#ifdef CTRLBOARD_HAVE_OCCT
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Poly_Triangulation.hxx>
#include <Quantity_Color.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <Standard_Failure.hxx>
#include <TDF_ChildIterator.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_DataMapOfShapeInteger.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#endif

namespace ctrlboard::step {

#ifdef CTRLBOARD_HAVE_OCCT

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::uint32_t kNoColour = 0xff000000;  // "not said": the colour comes from above
constexpr std::uint32_t kPlain = 0x9aa3ad;

std::uint32_t pack(const Quantity_Color& colour) {
    // The file's colours are for the screen; the kernel keeps them linear.
    const NCollection_Vec3<float> rgb = Quantity_Color::Convert_LinearRGB_To_sRGB(colour.Rgb());
    const auto channel = [](float v) { return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    return (channel(rgb.r()) << 16) | (channel(rgb.g()) << 8) | channel(rgb.b());
}

struct Reader {
    Handle(XCAFDoc_ShapeTool) shapes;
    Handle(XCAFDoc_ColorTool) colours;
    core::Mesh3 mesh;

    std::uint32_t colourOf(const TDF_Label& label) const {
        Quantity_Color colour;
        if (colours->GetColor(label, XCAFDoc_ColorSurf, colour) || colours->GetColor(label, XCAFDoc_ColorGen, colour)) {
            return pack(colour);
        }
        return kNoColour;
    }

    // Walks the structure of the file: assemblies, parts placed in them, and the solids themselves.
    void walk(const TDF_Label& label, const TopLoc_Location& location, std::uint32_t inherited) {
        std::uint32_t colour = colourOf(label);
        if (colour == kNoColour) {
            colour = inherited;
        }
        TDF_Label referred;
        if (XCAFDoc_ShapeTool::IsReference(label) && XCAFDoc_ShapeTool::GetReferredShape(label, referred)) {
            walk(referred, location * XCAFDoc_ShapeTool::GetLocation(label), colour);
            return;
        }
        if (XCAFDoc_ShapeTool::IsAssembly(label)) {
            TDF_LabelSequence parts;
            XCAFDoc_ShapeTool::GetComponents(label, parts);
            for (int i = 1; i <= parts.Length(); ++i) {
                walk(parts.Value(i), location, colour);
            }
            return;
        }
        const TopoDS_Shape shape = XCAFDoc_ShapeTool::GetShape(label);
        if (shape.IsNull()) {
            return;
        }
        // Faces and solids inside may have colours of their own.
        TopTools_DataMapOfShapeInteger own;
        TDF_LabelSequence subs;
        XCAFDoc_ShapeTool::GetSubShapes(label, subs);
        for (int i = 1; i <= subs.Length(); ++i) {
            const std::uint32_t sub = colourOf(subs.Value(i));
            if (sub == kNoColour) {
                continue;
            }
            for (TopExp_Explorer face(XCAFDoc_ShapeTool::GetShape(subs.Value(i)), TopAbs_FACE); face.More(); face.Next()) {
                own.Bind(face.Current(), static_cast<int>(sub));
            }
        }

        // Small parts get fine triangles, large ones coarser: the size decides.
        Bnd_Box box;
        BRepBndLib::Add(shape, box);
        double size = 1;
        if (!box.IsVoid()) {
            double x0, y0, z0, x1, y1, z1;
            box.Get(x0, y0, z0, x1, y1, z1);
            size = std::max({x1 - x0, y1 - y0, z1 - z0, 0.1});
        }
        BRepMesh_IncrementalMesh mesher(shape, std::clamp(size * 0.004, 0.01, 0.2), false, 0.5, true);

        for (TopExp_Explorer explorer(shape, TopAbs_FACE); explorer.More(); explorer.Next()) {
            const TopoDS_Face face = TopoDS::Face(explorer.Current());
            TopLoc_Location faceLocation;
            const Handle(Poly_Triangulation) triangles = BRep_Tool::Triangulation(face, faceLocation);
            if (triangles.IsNull()) {
                continue;
            }
            const std::uint32_t paint = own.IsBound(face) ? static_cast<std::uint32_t>(own.Find(face)) : colour == kNoColour ? kPlain : colour;
            const gp_Trsf transform = (location * faceLocation).Transformation();
            for (int t = 1; t <= triangles->NbTriangles(); ++t) {
                int a, b, c;
                triangles->Triangle(t).Get(a, b, c);
                for (int node : {a, b, c}) {
                    const gp_Pnt p = triangles->Node(node).Transformed(transform);
                    mesh.vertices.push_back(static_cast<float>(p.X()));
                    mesh.vertices.push_back(static_cast<float>(p.Y()));
                    mesh.vertices.push_back(static_cast<float>(p.Z()));
                }
                mesh.colours.push_back(paint);
            }
        }
    }
};

}  // namespace

bool available() { return true; }

namespace {
std::shared_ptr<const core::Mesh3> readStepFile(const std::string& path, const Placement& placement);
}  // namespace

std::shared_ptr<const core::Mesh3> readStep(const std::string& path, const Placement& placement) {
    // The kernel reports a file it cannot cope with by an error of its own kind.
    try {
        return readStepFile(path, placement);
    } catch (const Standard_Failure& failure) {
        throw std::runtime_error("Cannot read the STEP file " + path + ": " + failure.GetMessageString());
    }
}

namespace {

std::shared_ptr<const core::Mesh3> readStepFile(const std::string& path, const Placement& placement) {
    Handle(TDocStd_Document) document = new TDocStd_Document("ctrlboard");
    STEPCAFControl_Reader reader;
    reader.SetColorMode(true);
    reader.SetNameMode(false);
    if (reader.ReadFile(path.c_str()) != IFSelect_RetDone || !reader.Transfer(document)) {
        throw std::runtime_error("Cannot read the STEP file " + path);
    }
    Reader work;
    work.shapes = XCAFDoc_DocumentTool::ShapeTool(document->Main());
    work.colours = XCAFDoc_DocumentTool::ColorTool(document->Main());
    TDF_LabelSequence roots;
    work.shapes->GetFreeShapes(roots);
    for (int i = 1; i <= roots.Length(); ++i) {
        work.walk(roots.Value(i), TopLoc_Location(), kNoColour);
    }
    if (work.mesh.vertices.empty()) {
        throw std::runtime_error("The STEP file has no solids: " + path);
    }

    // Turned around X, then Y, then Z, scaled and moved, as the footprint asks.
    const double rx = -placement.rotate[0] * kPi / 180, ry = -placement.rotate[1] * kPi / 180, rz = -placement.rotate[2] * kPi / 180;
    for (std::size_t i = 0; i + 2 < work.mesh.vertices.size(); i += 3) {
        double x = work.mesh.vertices[i] * placement.scale[0], y = work.mesh.vertices[i + 1] * placement.scale[1],
               z = work.mesh.vertices[i + 2] * placement.scale[2];
        double t = y * std::cos(rx) - z * std::sin(rx);
        z = y * std::sin(rx) + z * std::cos(rx), y = t;
        t = x * std::cos(ry) + z * std::sin(ry);
        z = -x * std::sin(ry) + z * std::cos(ry), x = t;
        t = x * std::cos(rz) - y * std::sin(rz);
        y = x * std::sin(rz) + y * std::cos(rz), x = t;
        work.mesh.vertices[i] = static_cast<float>(x + placement.offset[0]);
        work.mesh.vertices[i + 1] = static_cast<float>(y + placement.offset[1]);
        work.mesh.vertices[i + 2] = static_cast<float>(z + placement.offset[2]);
    }
    work.mesh.source = std::filesystem::path(path).filename().string();
    return core::finishMesh(std::move(work.mesh));
}

}  // namespace

#else

bool available() { return false; }

std::shared_ptr<const core::Mesh3> readStep(const std::string& path, const Placement&) {
    throw std::runtime_error("This build of ctrlBOARD cannot read STEP files (it was made without Open CASCADE): " + path);
}

#endif

namespace {

std::string lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

}  // namespace

ModelFinder::ModelFinder(const std::string& folder) { addFolder(folder); }

void ModelFinder::addFolder(const std::string& folder) {
    namespace fs = std::filesystem;
    std::error_code error;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(folder, error)) {
        const std::string ending = lower(entry.path().extension().string());
        if (entry.is_regular_file(error) && (ending == ".step" || ending == ".stp")) {
            m_files.emplace(lower(entry.path().stem().string()), entry.path().string());
        }
    }
}

std::string ModelFinder::nameStartingWith(const std::string& start) const {
    const auto found = m_files.lower_bound(lower(start));
    return found != m_files.end() && found->first.rfind(lower(start), 0) == 0 ? found->first : std::string();
}

std::shared_ptr<const core::Mesh3> ModelFinder::find(const std::string& named, const Placement& placement) {
    if (named.empty()) {
        return nullptr;
    }
    std::string name = named;
    std::replace(name.begin(), name.end(), '\\', '/');
    name = lower(name.substr(name.rfind('/') + 1));
    // The ending is dropped only when it is one: "PinHeader_1x04_P2.54mm_Vertical" has dots of its own.
    for (const char* ending : {".step", ".stp", ".wrl", ".wrz", ".stpz", ".igs", ".iges"}) {
        const std::string tail = ending;
        if (name.size() > tail.size() && name.compare(name.size() - tail.size(), tail.size(), tail) == 0) {
            name.erase(name.size() - tail.size());
            break;
        }
    }
    const auto file = m_files.find(name);
    if (file == m_files.end()) {
        ++m_missing;
        return nullptr;
    }
    std::string key = file->second;
    for (const double* values : {placement.offset, placement.rotate, placement.scale}) {
        for (int i = 0; i < 3; ++i) {
            key += '|' + std::to_string(values[i]);
        }
    }
    const auto known = m_read.find(key);
    if (known != m_read.end()) {
        return known->second;
    }
    std::shared_ptr<const core::Mesh3> model;
    try {
        model = readStep(file->second, placement);
    } catch (const std::exception&) {
        ++m_unreadable;
    }
    m_read[key] = model;
    return model;
}

}  // namespace ctrlboard::step
