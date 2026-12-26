#include "ctrlboard/step/Step.h"

#include "ctrlboard/core/Model3d.h"

#include <algorithm>
#include <vector>
#include <string>
#include <map>
#include <iterator>
#include <fstream>
#include <cstdlib>
#include <cstdio>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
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
#include <Message.hxx>
#include <Message_Messenger.hxx>
#include <Message_Printer.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <Interface_Check.hxx>
#include <StepData_StepModel.hxx>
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

namespace {
// The kernel writes its messages to the standard output, where the answers of the MCP server go: a client could not
// read them any more. What is wrong with a file is said by the errors thrown here.
void quiet() {
    static const bool done = [] {
        Message::DefaultMessenger()->RemovePrinters(STANDARD_TYPE(Message_Printer));
        return true;
    }();
    (void)done;
}
}  // namespace

bool available() { return true; }

namespace {
std::shared_ptr<const core::Mesh3> readStepFile(const std::string& path, const Placement& placement);
}  // namespace

std::shared_ptr<const core::Mesh3> readStep(const std::string& path, const Placement& placement) {
    quiet();
    // The kernel reports a file it cannot cope with by an error of its own kind.
    try {
        return readStepFile(path, placement);
    } catch (const Standard_Failure& failure) {
        throw std::runtime_error("Cannot read the STEP file " + path + ": " + failure.GetMessageString());
    }
}

namespace {

// Entities that could not be read whole, in a file cut short or changed on the way. The kernel goes on with what is
// missing as a null pointer when it builds the shapes, and the program would end with it. Units are left out: some
// programs write them with a parameter less, and the kernel copes with that.
struct Damage {
    bool shapes = false, colours = false;
};
Damage damageOf(const Handle(StepData_StepModel)& model) {
    Damage damage;
    if (model.IsNull()) return {true, true};
    for (int i = 1; i <= model->NbEntities(); ++i) {
        const Handle(Interface_Check) check = model->Check(i, true);
        if (!check->HasFailed()) continue;
        const std::string kind = model->Value(i)->DynamicType()->Name();
        // A relation of two parts without a name ($ for its text), as Autodesk Inventor writes it, says all the same.
        bool nameless = kind.rfind("StepRepr_", 0) == 0;
        for (int f = 1; f <= check->NbFails() && nameless; ++f) {
            const std::string words = check->CFail(f);
            nameless = words.find("not a quoted String") != std::string::npos && (words.find("name)") != std::string::npos || words.find("description)") != std::string::npos);
        }
        if (nameless) continue;
        if (kind.rfind("StepVisual_", 0) == 0) damage.colours = true;
        else if (kind.rfind("StepBasic_", 0) != 0 || kind.find("Unit") == std::string::npos) damage.shapes = true;
    }
    return damage;
}

std::shared_ptr<const core::Mesh3> readStepFile(const std::string& path, const Placement& placement) {
    Handle(TDocStd_Document) document = new TDocStd_Document("ctrlboard");
    // Brackets in brackets without an end would run the kernel out of stack.
    {
        std::ifstream in(path, std::ios::binary);
        std::vector<char> part(1 << 16);
        int depth = 0;
        bool words = false;
        while (in.read(part.data(), static_cast<std::streamsize>(part.size())), in.gcount() > 0) {
            for (std::streamsize i = 0; i < in.gcount(); ++i) {
                const char c = part[static_cast<std::size_t>(i)];
                if (c == '\'') words = !words;
                else if (c == ';' && !words) depth = 0;
                else if (!words && c == '(' && ++depth > 200) throw std::runtime_error("The STEP file is damaged: " + path);
                else if (!words && c == ')') --depth;
            }
        }
    }
    STEPCAFControl_Reader reader;
    reader.SetColorMode(true);
    reader.SetNameMode(false);
    if (reader.ReadFile(path.c_str()) != IFSelect_RetDone) throw std::runtime_error("Cannot read the STEP file " + path);
    const Damage damage = damageOf(reader.Reader().StepModel());
    if (damage.shapes) throw std::runtime_error("The STEP file is damaged: " + path);
    if (damage.colours) reader.SetColorMode(false);
    if (!reader.Transfer(document)) throw std::runtime_error("Cannot read the STEP file " + path);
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

namespace {
// The components as their models: the triangles of each model once, as a part of planar faces (each face a
// triangle on its plane), and each component as an occurrence of its part in an assembly, placed and named by
// its reference. Written by hand after the board: Open CASCADE turns every triangle into a full face with
// edges (2.5 kB each); a face bounded by a poly loop takes a tenth of that. Returns how many were written.
int appendComponents(const core::Board& board, const std::string& path) {
    using namespace ctrlboard::core;
    std::string text;
    {
        std::ifstream in(path, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    // Things of the file Open CASCADE wrote: the highest entity number, an application context and a
    // representation context in millimetres.
    long next = 0;
    for (std::size_t at = text.find("\n#"); at != std::string::npos; at = text.find("\n#", at + 1)) {
        next = std::max(next, std::strtol(text.c_str() + at + 2, nullptr, 10));
    }
    const auto idOf = [&](const std::string& marker) -> long {
        const std::size_t found = text.find(marker);
        if (found == std::string::npos) return 0;
        const std::size_t hash = text.rfind("\n#", found);
        return hash == std::string::npos ? 0 : std::strtol(text.c_str() + hash + 2, nullptr, 10);
    };
    const long application = idOf("APPLICATION_CONTEXT(");
    const long context = idOf("GEOMETRIC_REPRESENTATION_CONTEXT(3)");
    const std::size_t data = text.rfind("ENDSEC;");
    if (!application || !context || data == std::string::npos) return 0;

    std::string out;
    out.reserve(1 << 20);
    const auto entity = [&](const std::string& body) {
        ++next;
        out += '#' + std::to_string(next) + '=' + body + ";\n";
        return next;
    };
    const auto ref = [](long id) { return '#' + std::to_string(id); };
    const auto number = [](double value) {
        if (std::abs(value) < 1e-9) value = 0;
        // STEP wants a point in every real and no exponent of its own form here: fixed digits, trailing zeros off.
        char buffer[48];
        std::snprintf(buffer, sizeof buffer, "%.6f", value);
        std::string s = buffer;
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (s == "-0.") s = "0.";
        return s;
    };
    const auto point = [&](double x, double y, double z) {
        return entity("CARTESIAN_POINT('',(" + number(x) + ',' + number(y) + ',' + number(z) + "))");
    };
    const auto direction = [&](double x, double y, double z) {
        return entity("DIRECTION('',(" + number(x) + ',' + number(y) + ',' + number(z) + "))");
    };
    const auto placement = [&](double x, double y, double z, double zx, double zy, double zz, double xx, double xy, double xz) {
        const long at = point(x, y, z), axis = direction(zx, zy, zz), across = direction(xx, xy, xz);
        return entity("AXIS2_PLACEMENT_3D(''," + ref(at) + ',' + ref(axis) + ',' + ref(across) + ')');
    };
    const auto product = [&](const std::string& name, long& definition) {
        const long productContext = entity("PRODUCT_CONTEXT(''," + ref(application) + ",'mechanical')");
        const long item = entity("PRODUCT('" + name + "','" + name + "',''," + "(" + ref(productContext) + "))");
        const long formation = entity("PRODUCT_DEFINITION_FORMATION('',''," + ref(item) + ')');
        const long definitionContext = entity("PRODUCT_DEFINITION_CONTEXT('part definition'," + ref(application) + ",'design')");
        definition = entity("PRODUCT_DEFINITION('design',''," + ref(formation) + ',' + ref(definitionContext) + ')');
        return entity("PRODUCT_DEFINITION_SHAPE('',''," + ref(definition) + ')');
    };
    const auto clean = [](std::string name) {
        for (char& c : name) {
            if (c == '\'' || c == '\\' || static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) c = '_';
        }
        return name;
    };
    std::vector<long> styled;
    const auto style = [&](long item, std::uint32_t rgb) {
        const long colour = entity("COLOUR_RGB(''," + number(((rgb >> 16) & 0xff) / 255.0) + ',' + number(((rgb >> 8) & 0xff) / 255.0) + ',' +
                                   number((rgb & 0xff) / 255.0) + ')');
        const long fill = entity("FILL_AREA_STYLE_COLOUR(''," + ref(colour) + ')');
        const long area = entity("FILL_AREA_STYLE('',(" + ref(fill) + "))");
        const long surface = entity("SURFACE_STYLE_FILL_AREA(" + ref(area) + ')');
        const long side = entity("SURFACE_SIDE_STYLE('',(" + ref(surface) + "))");
        const long usage = entity("SURFACE_STYLE_USAGE(.BOTH.," + ref(side) + ')');
        const long assignment = entity("PRESENTATION_STYLE_ASSIGNMENT((" + ref(usage) + "))");
        styled.push_back(entity("STYLED_ITEM('color',(" + ref(assignment) + ")," + ref(item) + ')'));
    };

    // The parts: one for each model.
    struct Part {
        long definition = 0, representation = 0, origin = 0;
    };
    std::map<const Mesh3*, Part> parts;
    const auto partOf = [&](const Mesh3& mesh, const std::string& name) {
        const auto known = parts.find(&mesh);
        if (known != parts.end()) return known->second;
        Part part;
        const long shape = product(clean(name), part.definition);
        part.origin = placement(0, 0, 0, 0, 0, 1, 1, 0, 0);
        // The faces by colour: a surface model each, so that each can carry its colour.
        std::map<std::uint32_t, std::vector<std::size_t>> byColour;
        for (std::size_t t = 0; t < mesh.triangles(); ++t) byColour[mesh.colours[t]].push_back(t);
        std::map<std::array<float, 3>, long> points;
        std::map<std::array<long, 4>, long> planes;
        std::vector<long> models;
        for (const auto& [colour, triangles] : byColour) {
            std::string faces;
            for (const std::size_t t : triangles) {
                const float* v = &mesh.vertices[t * 9];
                long corner[3];
                for (int k = 0; k < 3; ++k) {
                    const std::array<float, 3> key{v[k * 3], v[k * 3 + 1], v[k * 3 + 2]};
                    auto found = points.find(key);
                    if (found == points.end()) found = points.emplace(key, point(key[0], key[1], key[2])).first;
                    corner[k] = found->second;
                }
                if (corner[0] == corner[1] || corner[1] == corner[2] || corner[0] == corner[2]) continue;
                const double ux = v[3] - v[0], uy = v[4] - v[1], uz = v[5] - v[2], wx = v[6] - v[0], wy = v[7] - v[1], wz = v[8] - v[2];
                double nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx;
                const double area = std::sqrt(nx * nx + ny * ny + nz * nz), along = std::sqrt(ux * ux + uy * uy + uz * uz);
                if (area < 1e-12 || along < 1e-9) continue;
                nx /= area, ny /= area, nz /= area;
                // Triangles on one plane share it (the flat sides of a body are a few planes).
                const double offset = nx * v[0] + ny * v[1] + nz * v[2];
                const std::array<long, 4> planeKey{std::lround(nx * 1e5), std::lround(ny * 1e5), std::lround(nz * 1e5), std::lround(offset * 1e4)};
                auto plane = planes.find(planeKey);
                if (plane == planes.end()) {
                    const long axis = direction(nx, ny, nz), across = direction(ux / along, uy / along, uz / along);
                    const long frame = entity("AXIS2_PLACEMENT_3D(''," + ref(corner[0]) + ',' + ref(axis) + ',' + ref(across) + ')');
                    plane = planes.emplace(planeKey, entity("PLANE(''," + ref(frame) + ')')).first;
                }
                const long loop = entity("POLY_LOOP('',(" + ref(corner[0]) + ',' + ref(corner[1]) + ',' + ref(corner[2]) + "))");
                const long bound = entity("FACE_OUTER_BOUND(''," + ref(loop) + ",.T.)");
                const long face = entity("FACE_SURFACE('',(" + ref(bound) + ")," + ref(plane->second) + ",.T.)");
                faces += (faces.empty() ? "" : ",") + ref(face);
            }
            if (faces.empty()) continue;
            const long shell = entity("OPEN_SHELL('',(" + faces + "))");
            const long model = entity("SHELL_BASED_SURFACE_MODEL('',(" + ref(shell) + "))");
            style(model, colour);
            models.push_back(model);
        }
        std::string items;
        for (const long model : models) items += ref(model) + ',';
        part.representation = entity("SHAPE_REPRESENTATION('" + clean(name) + "',(" + items + ref(part.origin) + ")," + ref(context) + ')');
        entity("SHAPE_DEFINITION_REPRESENTATION(" + ref(shape) + ',' + ref(part.representation) + ')');
        parts.emplace(&mesh, part);
        return part;
    };

    // The assembly of the components, each placed as on the board (on the back turned over about the Y axis).
    long assembly = 0;
    const long assemblyShape = product("components", assembly);
    const long assemblyOrigin = placement(0, 0, 0, 0, 0, 1, 1, 0, 0);
    struct Occurrence {
        const Footprint* footprint;
        Part part;
        long at;
    };
    std::vector<Occurrence> occurrences;
    for (const Footprint& footprint : board.footprints) {
        if (!footprint.model || footprint.doNotPlace || footprint.model->vertices.empty()) continue;
        const Part part = partOf(*footprint.model, footprint.model->source.empty() ? footprint.name : footprint.model->source);
        const double a = footprint.rotation * 3.14159265358979323846 / 180.0, c = std::cos(a), s = std::sin(a);
        const bool front = footprint.side == Side::Front;
        const long at = placement(toMm(footprint.position.x), toMm(footprint.position.y), front ? toMm(board.thickness) : 0, 0, 0,
                                  front ? 1 : -1, front ? c : -c, front ? s : -s, 0);
        occurrences.push_back({&footprint, part, at});
    }
    if (occurrences.empty()) return 0;
    std::string items;
    for (const Occurrence& o : occurrences) items += ref(o.at) + ',';
    const long assemblyRepresentation =
        entity("SHAPE_REPRESENTATION('components',(" + items + ref(assemblyOrigin) + ")," + ref(context) + ')');
    entity("SHAPE_DEFINITION_REPRESENTATION(" + ref(assemblyShape) + ',' + ref(assemblyRepresentation) + ')');
    for (const Occurrence& o : occurrences) {
        const std::string name = clean(o.footprint->reference.empty() ? o.footprint->name : o.footprint->reference);
        const long transformation = entity("ITEM_DEFINED_TRANSFORMATION(''," + std::string("''") + ',' + ref(o.part.origin) + ',' + ref(o.at) + ')');
        const long relation = entity("( REPRESENTATION_RELATIONSHIP(''," + std::string("''") + ',' + ref(o.part.representation) + ',' +
                                     ref(assemblyRepresentation) + ") REPRESENTATION_RELATIONSHIP_WITH_TRANSFORMATION(" + ref(transformation) +
                                     ") SHAPE_REPRESENTATION_RELATIONSHIP() )");
        const long usage = entity("NEXT_ASSEMBLY_USAGE_OCCURRENCE('" + name + "','" + name + "',''," + ref(assembly) + ',' +
                                  ref(o.part.definition) + ",$)");
        const long shape = entity("PRODUCT_DEFINITION_SHAPE('Placement','Placement of an item'," + ref(usage) + ')');
        entity("CONTEXT_DEPENDENT_SHAPE_REPRESENTATION(" + ref(relation) + ',' + ref(shape) + ')');
    }
    std::string styles;
    for (const long s : styled) styles += (styles.empty() ? "" : ",") + ref(s);
    if (!styles.empty()) entity("MECHANICAL_DESIGN_GEOMETRIC_PRESENTATION_REPRESENTATION('',(" + styles + ")," + ref(context) + ')');

    text.insert(data, out);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    if (!file) throw std::runtime_error("Cannot write the STEP file " + path);
    return static_cast<int>(occurrences.size());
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
        // The components with their true shapes, after the board.
        if (parts) result.parts += appendComponents(board, path);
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
    fs::recursive_directory_iterator at(folder, fs::directory_options::skip_permission_denied, error);
    for (; !error && at != fs::recursive_directory_iterator(); at.increment(error)) {
        const fs::directory_entry& entry = *at;
        if (entry.path().filename() == ".git") {   // thousands of files of its own, no models
            at.disable_recursion_pending();
            continue;
        }
        const std::string ending = lower(entry.path().extension().string());
        if (entry.is_regular_file(error) && (ending == ".step" || ending == ".stp")) {
            m_files.emplace(lower(entry.path().stem().string()), entry.path().string());
        } else if (ending == ".wrl" && entry.is_regular_file(error)) {
            m_vrml.emplace(lower(entry.path().stem().string()), entry.path().string());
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
    if (!m_files.count(name) && !m_vrml.count(name)) {
        // Named as in an older KiCad: version 10 gave some of its models other names.
        std::string newer = name;
        for (const auto& [was, is] : {std::pair<const char*, const char*>{"kathode", "cathode"}, {"_male_", "_pins_"}, {"_female_", "_socket_"}}) {
            if (const std::size_t at = newer.find(was); at != std::string::npos) newer.replace(at, std::string(was).size(), is);
        }
        if (m_files.count(newer) || m_vrml.count(newer)) name = newer;
    }
    const auto solid = m_files.find(name), drawn = m_vrml.find(name);
    if (solid == m_files.end() && drawn == m_vrml.end()) {
        ++m_missing;
        return nullptr;
    }
    std::string key = solid != m_files.end() ? solid->second : drawn->second;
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
    if (solid != m_files.end()) {
        try {
            model = readStep(solid->second, placement);
        } catch (const std::exception&) {
        }
    }
    if (!model && drawn != m_vrml.end()) {
        try {
            std::ifstream file(drawn->second, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            core::ModelPlacement placed;
            std::copy(placement.offset, placement.offset + 3, placed.offset);
            std::copy(placement.rotate, placement.rotate + 3, placed.rotate);
            std::copy(placement.scale, placement.scale + 3, placed.scale);
            const auto read = readVrml(text);
            if (read->triangles() > 0) {
                auto named = std::make_shared<core::Mesh3>(*core::placedMesh(*read, placed));
                named->source = drawn->second.substr(drawn->second.find_last_of("/\\") + 1);
                model = named;
            }
        } catch (const std::exception&) {
        }
    }
    if (!model) ++m_unreadable;
    if (model && m_keep) model = m_keep(*model);
    m_read[key] = model;
    return model;
}

std::vector<std::string> kicadModelFolders() {
    std::vector<std::string> folders;
    const auto add = [&](const std::string& folder) {
        std::error_code error;
        if (!folder.empty() && std::filesystem::is_directory(folder, error) && std::find(folders.begin(), folders.end(), folder) == folders.end()) {
            folders.push_back(folder);
        }
    };
    for (const char* variable : {"KICAD10_3DMODEL_DIR", "KICAD9_3DMODEL_DIR", "KICAD8_3DMODEL_DIR", "KICAD7_3DMODEL_DIR", "KICAD6_3DMODEL_DIR", "KISYS3DMOD"}) {
        if (const char* value = std::getenv(variable)) add(value);
    }
#ifdef _WIN32
    for (const char* version : {"10.0", "9.0", "8.0", "7.0", "6.0"}) add(std::string("C:/Program Files/KiCad/") + version + "/share/kicad/3dmodels");
#elif defined(__APPLE__)
    add("/Applications/KiCad/KiCad.app/Contents/SharedSupport/3dmodels");
    if (const char* home = std::getenv("HOME")) add(std::string(home) + "/Library/Application Support/kicad/3dmodels");
#else
    add("/usr/share/kicad/3dmodels");
    add("/usr/local/share/kicad/3dmodels");
    add("/usr/share/kicad-packages3D");
    if (const char* home = std::getenv("HOME")) add(std::string(home) + "/.local/share/kicad/3dmodels");
#endif
    return folders;
}

bool namesKicadModel(const std::string& modelName) {
    if (modelName.find("${") != std::string::npos || modelName.find('/') != std::string::npos || modelName.find('\\') != std::string::npos) return true;
    std::string lowered = modelName;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char* ending : {".wrl", ".wrz"}) {
        const std::string tail = ending;
        if (lowered.size() > tail.size() && lowered.compare(lowered.size() - tail.size(), tail.size(), tail) == 0) return true;
    }
    return false;
}

int kicadModels(core::Board& board, const std::vector<std::string>& folders) {
    bool wanted = false;
    for (const core::Footprint& footprint : board.footprints) wanted = wanted || (!footprint.model && namesKicadModel(footprint.modelName));
    if (!wanted || folders.empty()) return 0;
    ModelFinder finder(folders.front());
    for (std::size_t i = 1; i < folders.size(); ++i) finder.addFolder(folders[i]);
    return kicadModels(board, finder);
}

int kicadModels(core::Board& board, ModelFinder& finder) {
    if (finder.filesFound() == 0) return 0;
    int given = 0;
    std::map<std::vector<std::shared_ptr<const core::Mesh3>>, std::shared_ptr<const core::Mesh3>> together;   // parts alike share it
    std::map<const core::Mesh3*, std::shared_ptr<const core::Mesh3>> turned;   // one turned copy for all the parts on the back alike
    for (core::Footprint& footprint : board.footprints) {
        if (footprint.model || !namesKicadModel(footprint.modelName)) continue;
        Placement placement;
        std::copy(footprint.modelPlacement.offset, footprint.modelPlacement.offset + 3, placement.offset);
        std::copy(footprint.modelPlacement.rotate, footprint.modelPlacement.rotate + 3, placement.rotate);
        std::copy(footprint.modelPlacement.scale, footprint.modelPlacement.scale + 3, placement.scale);
        std::shared_ptr<const core::Mesh3> model = finder.find(footprint.modelName, placement);
        // The others it names, the chip in its socket: one solid with the first.
        std::vector<std::shared_ptr<const core::Mesh3>> all;
        if (model) all.push_back(model);
        for (const core::Footprint::FurtherModel& further : footprint.furtherModels) {
            Placement there;
            std::copy(further.placement.offset, further.placement.offset + 3, there.offset);
            std::copy(further.placement.rotate, further.placement.rotate + 3, there.rotate);
            std::copy(further.placement.scale, further.placement.scale + 3, there.scale);
            if (auto one = finder.find(further.name, there)) all.push_back(std::move(one));
        }
        if (all.empty()) continue;
        if (all.size() == 1) {
            model = all.front();
        } else {
            auto& joined = together[all];
            if (!joined) {
                core::Mesh3 mesh;
                for (const auto& one : all) {
                    mesh.vertices.insert(mesh.vertices.end(), one->vertices.begin(), one->vertices.end());
                    mesh.colours.insert(mesh.colours.end(), one->colours.begin(), one->colours.end());
                    mesh.source += (mesh.source.empty() ? "" : " + ") + one->source;
                }
                joined = core::finishMesh(std::move(mesh));
            }
            model = joined;
        }
        if (footprint.side == core::Side::Back) {
            auto& copy = turned[model.get()];
            if (!copy) copy = core::fittedMesh(*model, 180, false);
            model = copy;
        }
        footprint.model = model;
        footprint.modelName.clear();   // its own model now, kept with the board
        footprint.furtherModels.clear();
        ++given;
    }
    return given;
}

}  // namespace ctrlboard::step
