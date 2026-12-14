#include "ctrlboard/step/Step.h"

#include "ctrlboard/core/Model3d.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <stdexcept>

#ifdef CTRLBOARD_HAVE_OCCT
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <Message.hxx>
#include <Message_Messenger.hxx>
#include <Message_PrinterOStream.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <TDataStd_Name.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <gp_Circ.hxx>
#include <gp_Trsf.hxx>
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
        // Angular deflection 0.2 rad: a round body (capacitor, connector shell) has 32 sides, not 13.
        BRepMesh_IncrementalMesh mesher(shape, std::clamp(size * 0.004, 0.01, 0.2), false, 0.2, true);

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

BoardStepResult writeBoardStep(const core::Board& board, const std::string& path, bool parts) {
    using namespace ctrlboard::core;
    BoardStepResult result;
    if (board.outline.size() < 3) throw std::runtime_error("The board has no outline to write");
    try {
        const auto wireOf = [](const std::vector<Point>& corners) {
            BRepBuilderAPI_MakePolygon polygon;
            for (Point p : corners) polygon.Add(gp_Pnt(toMm(p.x), toMm(p.y), 0));
            polygon.Close();
            return polygon.Wire();
        };
        // The way round a polygon: holes must run against the outline.
        const auto turnsLeft = [](const std::vector<Point>& corners) {
            double twice = 0;
            for (std::size_t i = 0; i < corners.size(); ++i) {
                const Point a = corners[i], b = corners[(i + 1) % corners.size()];
                twice += static_cast<double>(a.x) * static_cast<double>(b.y) - static_cast<double>(b.x) * static_cast<double>(a.y);
            }
            return twice > 0;
        };
        std::vector<Point> outline = board.outline;
        if (!turnsLeft(outline)) std::reverse(outline.begin(), outline.end());
        BRepBuilderAPI_MakeFace face(wireOf(outline), true);
        for (std::vector<Point> cutout : board.cutouts) {
            if (cutout.size() < 3) continue;
            if (turnsLeft(cutout)) std::reverse(cutout.begin(), cutout.end());
            face.Add(wireOf(cutout));
            ++result.holes;
        }
        const auto drill = [&](Point at, Coord diameter) {
            if (diameter <= 0) return;
            gp_Circ circle(gp_Ax2(gp_Pnt(toMm(at.x), toMm(at.y), 0), gp_Dir(0, 0, 1)), toMm(diameter) / 2);
            TopoDS_Wire wire = BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(circle).Edge()).Wire();
            wire.Reverse();
            face.Add(wire);
            ++result.holes;
        };
        // A slot: two half circles joined by its long sides.
        const auto mill = [&](Point a, Point b, Coord width) {
            const double ax = toMm(a.x), ay = toMm(a.y), bx = toMm(b.x), by = toMm(b.y), r = toMm(width) / 2;
            const double len = std::hypot(bx - ax, by - ay), nx = -(by - ay) / len * r, ny = (bx - ax) / len * r;
            const gp_Pnt a1(ax + nx, ay + ny, 0), a2(ax - nx, ay - ny, 0), b1(bx + nx, by + ny, 0), b2(bx - nx, by - ny, 0);
            const gp_Pnt aEnd(ax - (bx - ax) / len * r, ay - (by - ay) / len * r, 0), bEnd(bx + (bx - ax) / len * r, by + (by - ay) / len * r, 0);
            BRepBuilderAPI_MakeWire wire;
            wire.Add(BRepBuilderAPI_MakeEdge(a2, b2).Edge());
            wire.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(b2, bEnd, b1).Value()).Edge());
            wire.Add(BRepBuilderAPI_MakeEdge(b1, a1).Edge());
            wire.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(a1, aEnd, a2).Value()).Edge());
            TopoDS_Wire hole = wire.Wire();
            hole.Reverse();
            face.Add(hole);
            ++result.holes;
        };
        for (const Footprint& footprint : board.footprints) {
            for (const Pad& pad : footprint.pads) {
                if (pad.drill <= 0) continue;
                const PadHole hole = padHole(footprint, pad);
                if (hole.slot()) {
                    mill(hole.a, hole.b, hole.width);
                } else {
                    drill(hole.a, hole.width);
                }
            }
        }
        for (const Via& via : board.vias) {
            if (viaIsThrough(board, via)) drill(via.position, via.drill);  // a blind or buried via is not a hole through the board
        }
        if (!face.IsDone()) throw std::runtime_error("The outline of the board does not make a face");
        const TopoDS_Shape body = BRepPrimAPI_MakePrism(face.Face(), gp_Vec(0, 0, toMm(board.thickness))).Shape();

        Handle(TDocStd_Document) document = new TDocStd_Document("ctrlboard");
        Handle(XCAFDoc_ShapeTool) shapes = XCAFDoc_DocumentTool::ShapeTool(document->Main());
        Handle(XCAFDoc_ColorTool) colours = XCAFDoc_DocumentTool::ColorTool(document->Main());
        const auto add = [&](const TopoDS_Shape& shape, const std::string& name, double r, double g, double b) {
            const TDF_Label label = shapes->AddShape(shape, false);
            TDataStd_Name::Set(label, TCollection_ExtendedString(name.c_str(), true));
            colours->SetColor(label, Quantity_Color(r, g, b, Quantity_TOC_RGB), XCAFDoc_ColorSurf);
        };
        add(body, board.name.empty() ? "board" : board.name, 0.05, 0.35, 0.15);
        const auto block = [&](const Box3& box, const std::string& name, double r, double g, double b) {
            if (box.half.x <= 0 || box.half.y <= 0 || box.half.z <= 0) return;
            const TopoDS_Shape made = BRepPrimAPI_MakeBox(gp_Pnt(-box.half.x, -box.half.y, -box.half.z), gp_Pnt(box.half.x, box.half.y, box.half.z)).Shape();
            gp_Trsf turn, move;
            turn.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), box.rotation * 3.14159265358979323846 / 180.0);
            move.SetTranslation(gp_Vec(box.centre.x, box.centre.y, box.centre.z));
            add(BRepBuilderAPI_Transform(made, move * turn, true).Shape(), name, r, g, b);
            ++result.parts;
        };
        if (parts) {
            for (const Footprint& footprint : board.footprints) {
                Box3 box;
                if (!footprint.doNotPlace && bodyBox(board, footprint, box)) block(box, footprint.reference, 0.25, 0.25, 0.27);
            }
            for (const MechPart& part : board.parts) {
                if (part.kind != MechPart::Kind::Box) continue;
                int piece = 0;
                for (const Box3& box : partBoxes(part)) block(box, part.name + (piece++ ? " " + std::to_string(piece) : ""), 0.55, 0.6, 0.66);
            }
        }
        // Open CASCADE reports the transfer on standard output, where the MCP server speaks: silence it.
        Message::DefaultMessenger()->RemovePrinters(STANDARD_TYPE(Message_PrinterOStream));
        STEPCAFControl_Writer writer;
        writer.SetColorMode(true);
        writer.SetNameMode(true);
        if (!writer.Transfer(document, STEPControl_AsIs) || writer.Write(path.c_str()) != IFSelect_RetDone) {
            throw std::runtime_error("Cannot write the STEP file " + path);
        }
    } catch (const Standard_Failure& failure) {
        throw std::runtime_error(std::string("The board could not be made into a solid: ") + failure.GetMessageString());
    }
    return result;
}

#else

bool available() { return false; }

BoardStepResult writeBoardStep(const core::Board&, const std::string& path, bool) {
    throw std::runtime_error("This build of ctrlBOARD cannot write STEP files (it was made without Open CASCADE): " + path);
}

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
