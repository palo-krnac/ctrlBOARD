// Writes the STEP model of a two-part snap-together enclosure: a base with standoffs, slots and a cable punch-out, and a
// cover with sloping walls, a rounded top edge and vents. Without the latches, the snap rim and the lettering.
//
//   enclosure3d <input.txt> <output.step> <name>
//
// Input, millimetres, X to the right, Y up, seen from above into the base; Z = 0 is the top of the board:
//   size    width height radius            outside at the bottom (round: width = height = 2 radius)
//   top     width height radius            outside at the top, before its edge is rounded
//   inner   width height radius  width height radius       room at the bottom of the cover, and under its ceiling
//   levels  base floor split ceiling top   heights: underside, inside floor, base/cover, inside ceiling, top
//   edge    radius                         of the top edge
//   post    x y diameter height hole depth
//   slot    x y length width angle         through the floor
//   punch   x y diameter                   the ring of the cable punch-out
//   vent    x y angle width depth low      a cut from outside towards the inside: its middle on the wall
//   colour  r g b                          0 to 1
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <Quantity_Color.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;

struct Shape { double w = 0, h = 0, r = 0; };

TopoDS_Wire ring(const Shape& s, double z) {
    const double x = s.w / 2, y = s.h / 2, r = s.r;
    if (r >= x - 1e-6 && r >= y - 1e-6) return BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(gp_Pnt(0, 0, z), gp::DZ()), r)).Edge()).Wire();
    BRepBuilderAPI_MakeWire wire;
    const auto line = [&](double ax, double ay, double bx, double by) { wire.Add(BRepBuilderAPI_MakeEdge(gp_Pnt(ax, ay, z), gp_Pnt(bx, by, z)).Edge()); };
    const auto arc = [&](double cx, double cy, double from) {
        const auto at = [&](double turn) { return gp_Pnt(cx + r * std::cos(turn), cy + r * std::sin(turn), z); };
        wire.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(at(from), at(from + kPi / 4), at(from + kPi / 2)).Value()).Edge());
    };
    line(-x + r, -y, x - r, -y), arc(x - r, -y + r, -kPi / 2);
    line(x, -y + r, x, y - r), arc(x - r, y - r, 0);
    line(x - r, y, -x + r, y), arc(-x + r, y - r, kPi / 2);
    line(-x, y - r, -x, -y + r), arc(-x + r, -y + r, kPi);
    return wire.Wire();
}

TopoDS_Shape body(const Shape& low, double z0, const Shape& high, double z1) {
    BRepOffsetAPI_ThruSections made(true, true);
    made.AddWire(ring(low, z0));
    made.AddWire(ring(high, z1));
    made.Build();
    return made.Shape();
}

TopoDS_Shape turned(const TopoDS_Shape& shape, double x, double y, double degrees) {
    gp_Trsf turn, move;
    turn.SetRotation(gp::OZ(), degrees * kPi / 180);
    move.SetTranslation(gp_Vec(x, y, 0));
    return BRepBuilderAPI_Transform(shape, move * turn, true).Shape();
}

TopoDS_Shape rod(double x, double y, double z0, double z1, double diameter) {
    return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(x, y, z0), gp::DZ()), diameter / 2, z1 - z0).Shape();
}

// The edges all round the highest or the lowest face are rounded; as it was when the kernel cannot.
TopoDS_Shape rounded(const TopoDS_Shape& shape, double z, double radius) {
    BRepFilletAPI_MakeFillet fillet(shape);
    for (TopExp_Explorer e(shape, TopAbs_EDGE); e.More(); e.Next()) {
        const TopoDS_Edge edge = TopoDS::Edge(e.Current());
        const gp_Pnt a = BRep_Tool::Pnt(TopExp::FirstVertex(edge)), b = BRep_Tool::Pnt(TopExp::LastVertex(edge));
        if (std::abs(a.Z() - z) < 1e-6 && std::abs(b.Z() - z) < 1e-6) fillet.Add(radius, edge);
    }
    fillet.Build();
    if (!fillet.IsDone()) throw std::runtime_error("the edge could not be rounded");
    return fillet.Shape();
}

TopoDS_Shape cutBy(const TopoDS_Shape& shape, const std::vector<TopoDS_Shape>& tools) {
    TopoDS_Shape left = shape;
    for (const TopoDS_Shape& tool : tools) {
        BRepAlgoAPI_Cut cut(left, tool);
        if (!cut.IsDone()) throw std::runtime_error("a cut failed");
        left = cut.Shape();
    }
    return left;
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc < 4) return 2;
    Shape size, top, innerLow, innerHigh;
    double zBase = 0, zFloor = 0, zSplit = 0, zCeiling = 0, zTop = 0, edge = 0, r = 0.1, g = 0.1, b = 0.1;
    struct Post { double x, y, d, h, hole, depth; };
    struct Slot { double x, y, length, width, angle; };
    struct Punch { double x, y, d; };
    struct Vent { double x, y, angle, width, depth, low; };
    std::vector<Post> posts;
    std::vector<Slot> slots;
    std::vector<Punch> punches;
    std::vector<Vent> vents;
    std::ifstream in(argv[1]);
    for (std::string text; std::getline(in, text);) {
        std::istringstream s(text);
        std::string kind;
        s >> kind;
        if (kind == "size") s >> size.w >> size.h >> size.r;
        else if (kind == "top") s >> top.w >> top.h >> top.r;
        else if (kind == "inner") s >> innerLow.w >> innerLow.h >> innerLow.r >> innerHigh.w >> innerHigh.h >> innerHigh.r;
        else if (kind == "levels") s >> zBase >> zFloor >> zSplit >> zCeiling >> zTop;
        else if (kind == "edge") s >> edge;
        else if (kind == "colour") s >> r >> g >> b;
        else if (kind == "post") { Post p{}; s >> p.x >> p.y >> p.d >> p.h >> p.hole >> p.depth; posts.push_back(p); }
        else if (kind == "slot") { Slot p{}; s >> p.x >> p.y >> p.length >> p.width >> p.angle; slots.push_back(p); }
        else if (kind == "punch") { Punch p{}; s >> p.x >> p.y >> p.d; punches.push_back(p); }
        else if (kind == "vent") { Vent p{}; s >> p.x >> p.y >> p.angle >> p.width >> p.depth >> p.low; vents.push_back(p); }
        if (s.fail()) throw std::runtime_error("cannot read: " + text);
    }

    TopoDS_Shape base = rounded(body(size, zBase, size, zSplit), zBase, 0.6);
    std::vector<TopoDS_Shape> holes;
    for (const Post& p : posts) {
        BRepAlgoAPI_Fuse with(base, rod(p.x, p.y, zFloor - 0.2, zFloor + p.h, p.d));
        base = with.Shape();
        holes.push_back(rod(p.x, p.y, zFloor + p.h - p.depth, zFloor + p.h + 1, p.hole));
    }
    for (const Slot& p : slots) {
        const double straight = p.length - p.width, low = zBase - 1, high = zFloor + 1;
        holes.push_back(turned(BRepPrimAPI_MakeBox(gp_Pnt(-straight / 2, -p.width / 2, low), gp_Pnt(straight / 2, p.width / 2, high)).Shape(), p.x, p.y, p.angle));
        for (const double end : {-straight / 2, straight / 2}) holes.push_back(turned(rod(end, 0, low, high, p.width), p.x, p.y, p.angle));
    }
    for (const Punch& p : punches) {
        // A groove as deep as a knock-out has: the plate still holds.
        holes.push_back(cutBy(rod(p.x, p.y, zFloor - 1.7, zFloor + 1, p.d), {rod(p.x, p.y, zFloor - 2, zFloor + 2, p.d - 1.2)}));
    }
    base = cutBy(base, holes);

    TopoDS_Shape cover = rounded(body(size, zSplit, top, zTop), zTop, edge);
    std::vector<TopoDS_Shape> room = {body(innerLow, zSplit - 0.001, innerHigh, zCeiling)};
    for (const Vent& p : vents) {
        // From a little outside the wall towards the inside, up to the ceiling's height through the rounded edge.
        room.push_back(turned(BRepPrimAPI_MakeBox(gp_Pnt(-p.depth, -p.width / 2, p.low), gp_Pnt(2, p.width / 2, zTop + 1)).Shape(), p.x, p.y, p.angle));
    }
    cover = cutBy(cover, room);

    Handle(TDocStd_Document) doc = new TDocStd_Document("XmlXCAF");
    Handle(XCAFDoc_ShapeTool) shapes = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    Handle(XCAFDoc_ColorTool) colours = XCAFDoc_DocumentTool::ColorTool(doc->Main());
    const TDF_Label whole = shapes->NewShape();
    TDataStd_Name::Set(whole, TCollection_ExtendedString(argv[3]));
    const auto part = [&](const TopoDS_Shape& shape, const char* name) {
        const TDF_Label label = shapes->AddShape(shape, false);
        TDataStd_Name::Set(label, TCollection_ExtendedString(name));
        colours->SetColor(label, Quantity_Color(r, g, b, Quantity_TOC_sRGB), XCAFDoc_ColorSurf);
        shapes->AddComponent(whole, label, TopLoc_Location());
    };
    part(base, "base");
    part(cover, "cover");
    shapes->UpdateAssemblies();
    STEPCAFControl_Writer writer;
    writer.SetColorMode(true), writer.SetNameMode(true);
    writer.Transfer(doc, STEPControl_AsIs);
    return writer.Write(argv[2]) == IFSelect_RetDone ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (const Standard_Failure& failure) {
    std::cerr << failure.GetMessageString() << '\n';
    return 1;
}
